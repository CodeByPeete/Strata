#include "Control.h"
#include "Application.h"
#include "EditHistory.h"
#include "Platform/Graphics.h"
#include "Renderer/SceneRenderer.h"
#include "Scene/Serialization.h"
#include "Simulation/Simulation.h"

#include <nlohmann/json.hpp>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>

namespace Strata
{
	namespace
	{
		using Json = nlohmann::json;
		namespace fs = std::filesystem;
		constexpr size_t MaxLineBytes = 4 * 1024 * 1024;

		struct ProtocolError : std::runtime_error
		{
			int Code;
			ProtocolError(int code, const std::string& message) : std::runtime_error(message), Code(code) {}
		};

		Json Tool(const char* name, const char* description, const Json& fields = Json::object())
		{
			Json properties = Json::object(), required = Json::array();
			for (auto& [key, type] : fields.items())
			{
				bool optional = key.ends_with('?');
				auto field = optional ? key.substr(0, key.size() - 1) : key;
				properties[field] = { { "type", type } };
				if (type == "array")
					properties[field]["items"] = { { "type", "object" } };
				if (!optional)
					required.push_back(field);
			}
			Json schema{ { "type", "object" }, { "properties", properties },
				{ "required", required }, { "additionalProperties", false } };
			return { { "name", name }, { "description", description }, { "inputSchema", schema } };
		}

		const Json& Tools()
		{
			static const Json tools = Json::array({
				Tool("project.info", "Scene, revision state, play tick and entity count."),
				Tool("project.check", "Validate the edited scene and run two ticks on a copy. Executes project scripts."),
				Tool("scene.get", "Return the current full scene in canonical ID order."),
				Tool("entity.list", "Return entity IDs and names, optionally filtering by case-sensitive name substring.", {{ "name?", "string" }}),
				Tool("entity.get", "Inspect components by stable numeric ID.", {{ "id", "integer" }}),
				Tool("entity.create", "Create a named entity in memory. Returns its assigned ID.", {{ "name", "string" }}),
				Tool("entity.duplicate", "Clone a subtree with fresh IDs and inactive cameras.", {{ "id", "integer" }}),
				Tool("entity.reparent", "Move a subtree, preserving local transforms. Parent 0 detaches.", {{ "id", "integer" }, { "parent", "integer" }}),
				Tool("prefab.save", "Write a new project-relative .prefab.json containing a subtree.", {{ "id", "integer" }, { "path", "string" }}),
				Tool("entity.delete", "Remove the entity and its descendants from the edited scene.", {{ "id", "integer" }}),
				Tool("prefab.spawn", "Instantiate a project-relative prefab into the edited scene.", {{ "path", "string" }}),
				Tool("scene.patch", "Apply RFC 6902 operations as one undoable change. Test the ID before editing a slot. Executes validation scripts.", {{ "operations", "array" }}),
				Tool("edit.undo", "Undo one authored change."),
				Tool("edit.redo", "Redo one authored change."),
				Tool("scene.save", "Validate and atomically replace the project scene if the disk version still matches."),
				Tool("scene.reload", "Load the disk scene. Pass discard=true to abandon unsaved changes.", {{ "discard?", "boolean" }}),
				Tool("play.start", "Run startup scripts on a private copy. Time advances only on play.step.", {{ "seed?", "integer" }}),
				Tool("play.step", "Advance 1 to 36000 ticks at 60 Hz. Optional events use relative Tick, integer GLFW Key and boolean Down.", {{ "ticks", "integer" }, { "events?", "array" }}),
				Tool("play.stop", "Drop the play session and restore the authored scene."),
				Tool("hud.read", "Return submitted HUD text and the number of submitted commands."),
				Tool("frame.capture", "Render the current game camera to a new PNG outside the project. Returns renderer statistics.", {{ "path", "string" }}),
				Tool("frame.profile", "Time a static offscreen Render plus Wait loop. 1 to 1000 samples after 10 warmups.", {{ "samples", "integer" }}),
				Tool("game.export", "Validate and export current authored state to a fresh directory outside the project.", {{ "path", "string" }})
			});
			return tools;
		}

		void CheckArguments(const std::string& method, const Json& params)
		{
			for (const auto& tool : Tools())
			{
				if (tool.at("name") != method)
					continue;
				auto& schema = tool.at("inputSchema");
				auto& properties = schema.at("properties");
				if (!params.is_object())
					throw ProtocolError(-32602, "Expected named arguments");
				for (const auto& key : schema.at("required"))
					if (!params.contains(key.get<std::string>()))
						throw ProtocolError(-32602, "Missing argument " + key.get<std::string>());
				for (auto& [key, value] : params.items())
				{
					if (!properties.contains(key))
						throw ProtocolError(-32602, "Unknown argument " + key);
					auto& type = properties.at(key).at("type");
					if (type == "integer" ? !value.is_number_integer() : type != value.type_name())
						throw ProtocolError(-32602, "Wrong type for " + key);
				}
				return;
			}
			throw ProtocolError(-32601, "Unknown method " + method);
		}

		uint32_t Integer(const Json& number, uint32_t minimum, uint32_t maximum)
		{
			if (!number.is_number_integer() || number < minimum || number > maximum)
				throw ProtocolError(-32602, "Expected an integer in [" + std::to_string(minimum) + ", " + std::to_string(maximum) + "]");
			return number.get<uint32_t>();
		}

		fs::path OutputPath(const Json& params)
		{
			auto path = params.at("path").get<std::string>();
			if (path.empty() || path.find('\0') != std::string::npos || fs::exists(path) || fs::is_symlink(path))
				throw ProtocolError(-32602, "Expected a new output path");
			auto resolved = fs::weakly_canonical(fs::absolute(path));
			if (fs::exists(resolved) || fs::is_symlink(resolved))
				throw ProtocolError(-32602, "Resolved output already exists");
			return resolved;
		}

		class Session
		{
		public:
			Session(const Project& project, Scene& scene)
				: m_Project(project), m_Authored(scene), m_Baseline(Serialize(scene)) {}

			Json Execute(const std::string& method, const Json& params);

		private:
			Scene& Current() { return m_Play ? m_Preview : m_Authored; }
			Json Status();
			Json Step(const Json& params);
			Json Frame(const Json& params);
			void Edit(const std::string& method, const Json& params);
			const Project& m_Project;
			Scene& m_Authored;
			Json m_Baseline;
			EditHistory m_History;
			EntityID m_Selection = 0;
			Scene m_Preview;
			std::unique_ptr<Simulation> m_Play;
			uint64_t m_Tick = 0;
		};

		Json Session::Status()
		{
			return { { "scene", Current().Name }, { "entities", Current().Entities.size() }, { "dirty", m_History.IsDirty() },
				{ "canUndo", m_History.CanUndo() }, { "canRedo", m_History.CanRedo() }, { "selected", m_Selection },
				{ "playing", bool(m_Play) }, { "tick", m_Tick } };
		}

		Json Session::Step(const Json& params)
		{
			if (!m_Play)
				throw std::runtime_error("Start a play session first");
			auto count = Integer(params.at("ticks"), 1, 36000);
			auto events = params.value("events", Json::array());
			uint32_t previous = 0;
			// Validate the full input batch before consuming even the first key.
			for (auto& event : events)
			{
				if (!event.is_object() || event.size() != 3 || !event.contains("Tick") ||
					!event.contains("Key") || !event.contains("Down") || !event.at("Down").is_boolean())
					throw ProtocolError(-32602, "Expected events with Tick, Key and Down");
				previous = Integer(event.at("Tick"), previous, count - 1);
				Integer(event.at("Key"), GLFW_KEY_SPACE, GLFW_KEY_LAST);
			}
			auto event = events.begin();
			try
			{
				for (uint32_t i = 0; i < count; ++i)
				{
					while (event != events.end() && event->at("Tick") == i)
					{
						m_Play->SetKey(event->at("Key").get<int>(), event->at("Down").get<bool>());
						++event;
					}
					m_Play->Step();
					++m_Tick;
				}
			}
			catch (...)
			{
				m_Play.reset();
				m_Preview = {};
				m_Tick = 0;
				throw;
			}
			return Status();
		}

		Json Session::Frame(const Json& params)
		{
			uint32_t count = 0;
			fs::path output;
			if (params.contains("path"))
			{
				output = OutputPath(params);
				auto relative = output.lexically_relative(m_Project.Root);
				if (output.extension() != ".png" || (!relative.empty() && *relative.begin() != ".."))
					throw ProtocolError(-32602, "Choose a new PNG outside the project");
			}
			else
				count = Integer(params.at("samples"), 1, 1000);

			Graphics graphics;
			SceneRenderer renderer(graphics.RHI, m_Project.Bin / "Shaders", m_Project.Root);
			auto target = graphics.CreateTarget(m_Project.Width, m_Project.Height);
			auto camera = ViewCamera::FromScene(Current());
			auto render = [&]()
			{
				renderer.Render(Current(), camera, target);
				graphics.Wait();
			};
			Json result{ { "width", m_Project.Width }, { "height", m_Project.Height } };
			if (count)
			{
				using Clock = std::chrono::steady_clock;
				std::vector<double> samples;
				for (int i = 0; i < 10; ++i)
					render();
				for (uint32_t i = 0; i < count; ++i)
				{
					auto start = Clock::now();
					render();
					samples.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
				}
				std::sort(samples.begin(), samples.end());
				result["samples"] = count;
				result["p50Ms"] = samples[(count - 1) / 2];
				result["p95Ms"] = samples[size_t(std::ceil(count * 0.95)) - 1];
				result["maxMs"] = samples.back();
			}
			else
			{
				render();
				graphics.SavePNG(target, output);
				result["path"] = output.generic_string();
			}
			auto stats = renderer.GetStats();
			result["draws"] = stats.DrawCalls;
			result["shadowDraws"] = stats.ShadowDrawCalls;
			result["instances"] = stats.VisibleInstances;
			result["culled"] = stats.CulledInstances;
			result["triangles"] = stats.Triangles;
			result["localLights"] = stats.LocalLights;
			result["bloomLevels"] = stats.BloomLevels;
			return result;
		}

		void Session::Edit(const std::string& method, const Json& params)
		{
			auto next = m_Authored;
			auto selection = m_Selection;
			if (method == "entity.create")
				selection = next.Create(params.at("name").get<std::string>()).ID;
			else if (method == "entity.duplicate")
				selection = next.Duplicate(Integer(params.at("id"), 1, UINT32_MAX - 1)).ID;
			else if (method == "entity.reparent")
			{
				selection = Integer(params.at("id"), 1, UINT32_MAX - 1);
				next.Reparent(selection, Integer(params.at("parent"), 0, UINT32_MAX - 1));
			}
			else if (method == "entity.delete")
			{
				auto id = Integer(params.at("id"), 1, UINT32_MAX - 1);
				if (!next.Destroy(id))
					throw std::runtime_error("Unknown entity");
			}
			else if (method == "prefab.spawn")
				selection = next.Instantiate(ResolveAsset(m_Project.Root, params.at("path").get<std::string>())).ID;
			else
				next = Deserialize(Serialize(next).patch(params.at("operations")));
			CheckProject(m_Project, next);
			m_History.Record(m_Authored, m_Selection);
			m_Authored = std::move(next);
			m_Selection = m_Authored.Find(selection) ? selection : 0;
		}

		Json Session::Execute(const std::string& method, const Json& params)
		{
			CheckArguments(method, params);
			if (method == "project.info")
				return Status();
			if (method == "scene.get")
				return Serialize(Current());
			if (method == "entity.list")
			{
				Json list = Json::array();
				auto filter = params.value("name", std::string());
				for (auto& [id, entity] : Current().Entities)
					if (entity.Name.find(filter) != std::string::npos)
						list.push_back({ { "ID", id }, { "Name", entity.Name } });
				return list;
			}
			if (method == "entity.get")
			{
				auto id = Integer(params.at("id"), 1, UINT32_MAX - 1);
				if (auto* entity = Current().Find(id))
					return Serialize(*entity);
				throw std::runtime_error("Unknown entity");
			}
			if (method == "hud.read")
			{
				Json labels = Json::array();
				for (auto& draw : Current().Hud.Commands)
					if (draw.Shape == HudShape::Text)
						labels.push_back(draw.Text);
				return { { "commands", Current().Hud.Commands.size() }, { "labels", labels } };
			}
			if (method == "frame.capture" || method == "frame.profile")
				return Frame(params);
			if (method == "play.step")
				return Step(params);
			if (method == "play.stop")
			{
				m_Play.reset();
				m_Preview = {};
				m_Tick = 0;
				return Status();
			}
			if (m_Play)
				throw std::runtime_error("Stop play before modifying the project");
			if (method == "play.start")
			{
				ValidateAssets(m_Project, m_Authored);
				m_Preview = m_Authored;
				auto seed = params.contains("seed") ? Integer(params.at("seed"), 1, INT32_MAX) : m_Project.Seed;
				auto play = std::make_unique<Simulation>(m_Preview, m_Project.Root, false, seed);
				play->Start();
				m_Play = std::move(play);
			}
			else if (method == "edit.undo" || method == "edit.redo")
			{
				if (method == "edit.undo")
					m_History.Undo(m_Authored, m_Selection);
				else
					m_History.Redo(m_Authored, m_Selection);
			}
			else if (method == "scene.save")
			{
				CheckProject(m_Project, m_Authored);
				if (Serialize(Scene::Load(m_Project.ScenePath)) != m_Baseline)
					throw std::runtime_error("Scene changed on disk. Reload before saving");
				auto baseline = Serialize(m_Authored);
				m_Authored.Save(m_Project.ScenePath);
				m_Baseline = std::move(baseline);
				m_History.MarkSaved();
			}
			else if (method == "scene.reload")
			{
				if (m_History.IsDirty() && !params.value("discard", false))
					throw std::runtime_error("Reload would discard unsaved changes");
				auto loaded = Scene::Load(m_Project.ScenePath);
				ValidateAssets(m_Project, loaded);
				m_Baseline = Serialize(loaded);
				m_Authored = std::move(loaded);
				m_History = {};
				m_Selection = 0;
			}
			else if (method == "prefab.save")
			{
				auto path = ResolveAsset(m_Project.Root, params.at("path").get<std::string>());
				if (!path.filename().string().ends_with(".prefab.json") || std::filesystem::exists(path) ||
					std::filesystem::is_symlink(path) || !std::filesystem::is_directory(path.parent_path()))
					throw std::runtime_error("Choose a fresh .prefab.json path in an existing project directory");
				m_Authored.SaveSubtree(Integer(params.at("id"), 1, UINT32_MAX - 1), path);
			}
			else if (method == "game.export")
				Export(m_Project, m_Authored, OutputPath(params));
			else if (method == "project.check")
				CheckProject(m_Project, m_Authored);
			else
				Edit(method, params);
			return Status();
		}

		class Endpoint
		{
		public:
			Endpoint(Session& session, bool mcp) : m_Session(session), m_MCP(mcp) {}

			Json Dispatch(const std::string& method, const Json& params)
			{
				if (!m_MCP)
				{
					if (method == "rpc.discover")
						return Tools();
					return m_Session.Execute(method, params);
				}

				if (method == "ping")
					return Json::object();
				if (method == "initialize")
				{
					if (m_Initialized || !params.contains("protocolVersion") || !params.at("protocolVersion").is_string())
						throw ProtocolError(-32602, "Expected protocolVersion in first initialize request");
					m_Initialized = true;
					return { { "protocolVersion", "2025-06-18" },
						{ "capabilities", { { "tools", Json::object() } } },
						{ "serverInfo", { { "name", "StrataEditor" }, { "version", STRATA_VERSION } } } };
				}
				if (method == "notifications/initialized" && m_Initialized)
				{
					m_Ready = true;
					return nullptr;
				}
				if (!m_Ready)
					throw ProtocolError(-32002, "Initialize the MCP session first");
				if (method == "tools/list")
					return { { "tools", Tools() } };
				if (method != "tools/call")
					throw ProtocolError(-32601, "Unknown MCP method");
				if (!params.contains("name") || !params.at("name").is_string())
					throw ProtocolError(-32602, "Expected a tool name");
				std::string text;
				bool failed = false;
				try
				{
					text = m_Session.Execute(params.at("name").get<std::string>(),
						params.value("arguments", Json::object())).dump();
				}
				catch (const ProtocolError&)
				{
					throw;
				}
				catch (const std::exception& e)
				{
					failed = true;
					text = e.what();
				}
				return { { "isError", failed }, { "content", Json::array({ { { "type", "text" }, { "text", text } } }) } };
			}

			Json Handle(const Json& request)
			{
				Json reply{ { "jsonrpc", "2.0" }, { "id", nullptr } };
				bool notification = false;
				try
				{
					if (!request.is_object() || !request.contains("jsonrpc") || request.at("jsonrpc") != "2.0" ||
						!request.contains("method") || !request.at("method").is_string())
						throw ProtocolError(-32600, "Invalid JSON-RPC request");
					notification = !request.contains("id");
					if (!notification)
					{
						const auto& id = request.at("id");
						if (!id.is_string() && !id.is_number() && !id.is_null())
							throw ProtocolError(-32600, "Invalid request ID");
						reply["id"] = id;
					}
					auto method = request.at("method").get<std::string>();
					auto params = request.value("params", Json::object());
					if (!params.is_object())
						throw ProtocolError(-32602, "Expected named parameters");
					reply["result"] = Dispatch(method, params);
				}
				catch (const ProtocolError& error)
				{
					reply["error"] = { { "code", error.Code }, { "message", error.what() } };
				}
				catch (const std::exception& error)
				{
					reply["error"] = { { "code", -32000 }, { "message", error.what() } };
				}
				return notification ? Json(nullptr) : reply;
			}

		private:
			Session& m_Session;
			bool m_MCP;
			bool m_Initialized = false;
			bool m_Ready = false;
		};

		Json ProcessLine(Endpoint& endpoint, const std::string& line)
		{
			if (line.size() > MaxLineBytes)
				return { { "jsonrpc", "2.0" }, { "id", nullptr }, { "error", { { "code", -32600 }, { "message", "Request exceeds 4 MiB" } } } };
			auto data = Json::parse(line, nullptr, false);
			if (data.is_discarded())
				return { { "jsonrpc", "2.0" }, { "id", nullptr }, { "error", { { "code", -32700 }, { "message", "Invalid JSON" } } } };
			if (!data.is_array() || data.empty())
				return endpoint.Handle(data);
			Json results = Json::array();
			for (const auto& request : data)
			{
				auto result = endpoint.Handle(request);
				if (!result.is_null())
					results.push_back(std::move(result));
			}
			return results.empty() ? Json(nullptr) : results;
		}
	}

	void CheckProject(const Project& project, const Scene& scene)
	{
		ValidateAssets(project, scene);
		Scene sandbox = scene;
		Simulation smoke(sandbox, project.Root, false, project.Seed);
		smoke.Start();
		smoke.Step();
		smoke.Step();
		ValidateAssets(project, sandbox);
	}

	int RunControl(const Project& project, Scene& scene, bool mcp)
	{
		Session session(project, scene);
		Endpoint endpoint(session, mcp);
		std::string line;
		std::cin.tie(nullptr);
		while (std::cin)
		{
			line.clear();
			char ch;
			while (std::cin.get(ch) && ch != '\n')
				if (line.size() <= MaxLineBytes)
					line.push_back(ch);
			if (!std::cin && line.empty())
				break;
			auto reply = ProcessLine(endpoint, line);
			if (!reply.is_null())
			{
				std::cout << reply.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n' << std::flush;
				if (!std::cout)
					throw std::runtime_error("Cannot write control response");
			}
		}
		return std::cin.bad() ? 1 : 0;
	}
}
