#include "Application.h"
#include "Platform/Graphics.h"
#include "Renderer/SceneRenderer.h"
#include "Scene/Serialization.h"
#include "Simulation/Simulation.h"

#include <nlohmann/json.hpp>
#include <GLFW/glfw3.h>

#include <charconv>
#include <fstream>
#include <iostream>

#ifdef _WIN32
#include <windows.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

namespace Strata
{
	namespace
	{
		fs::path BinaryDirectory(const char* executable)
		{
#ifdef _WIN32
			std::wstring path(32768, 0);
			path.resize(GetModuleFileNameW(nullptr, path.data(), DWORD(path.size())));
			return fs::canonical(path).parent_path();
#elif defined(__APPLE__)
			uint32_t size = 0;
			_NSGetExecutablePath(nullptr, &size);
			std::string path(size, '\0');
			if (_NSGetExecutablePath(path.data(), &size) == 0)
				return fs::canonical(path.c_str()).parent_path();
#elif defined(__linux__)
			if (fs::is_symlink("/proc/self/exe"))
				return fs::canonical("/proc/self/exe").parent_path();
#endif
			return fs::canonical(executable).parent_path();
		}

		nlohmann::json ReadJSON(const fs::path& path)
		{
			std::ifstream stream(path);
			if (!stream)
				throw std::runtime_error("Cannot read " + path.string());
			return nlohmann::json::parse(stream);
		}

		struct KeyEvent
		{
			int Tick;
			int Key;
			bool Down;
		};

		std::vector<KeyEvent> ReadInput(const fs::path& path, int ticks)
		{
			if (path.empty())
				return {};
			auto data = ReadJSON(path);
			if (!data.is_array() || !ticks)
				throw std::runtime_error("--input requires an array and --simulate TICKS");
			std::vector<KeyEvent> result;
			for (const auto& event : data)
			{
				const auto& key = event.at("Key");
				const auto& tick = event.at("Tick");
				if (!key.is_number_integer() || key < GLFW_KEY_SPACE || key > GLFW_KEY_LAST ||
					!tick.is_number_integer() || tick < 0 || tick >= ticks || !event.at("Down").is_boolean() ||
					(!result.empty() && tick < result.back().Tick))
					throw std::runtime_error("Expected ordered input events with valid Tick, Key and Down");
				result.push_back({ tick.get<int>(), key.get<int>(), event.at("Down").get<bool>() });
			}
			return result;
		}

		int ParseNumber(const std::string& value, int max)
		{
			int number = 0;
			auto end = value.data() + value.size();
			auto result = std::from_chars(value.data(), end, number);
			if (result.ec != std::errc{} || result.ptr != end || number < 1 || number > max)
				throw std::runtime_error("Invalid argument " + value);
			return number;
		}
	}

	int Main(int argc, char** argv)
	{
		Project project;
		project.Bin = BinaryDirectory(argv[0]);
		project.Root = project.Bin / "Sandbox";
#ifdef STRATA_EDITOR
		fs::path patch, destination;
		bool check = false, create = false;
#else
		if (fs::exists(project.Bin / "Project"))
			project.Root = project.Bin / "Project";
#endif
		// Dev builds edit the source project directly. Installed and exported
		// distributions find resources beside the binary and can be relocated.
		if (!fs::exists(project.Root))
		{
			std::ifstream location(project.Bin / "DevelopmentProject.txt");
			std::string path;
			if (std::getline(location, path))
				project.Root = path;
		}
		fs::path render, input;
		std::string sceneName;
		bool inspect = false;
		int simulate = 0;
		for (int i = 1; i < argc; i++)
		{
			std::string option = argv[i];
			auto next = [&]() -> std::string
			{
				if (++i >= argc)
					throw std::runtime_error("Missing value after " + option);
				return argv[i];
			};
			if (option == "--help")
			{
				std::cout << "Strata [--project DIR] [--scene FILE] [--width N] [--height N] [--mute]\n"
					"       [--simulate TICKS] [--input EVENTS.json] [--inspect] [--render PNG] [--frames N]\n"
#ifdef STRATA_EDITOR
					"       [--new] [--patch JSON_FILE] [--check] [--export NEW_DIR]\n"
#endif
					"Without a headless command, open a window. Paths to scenes are relative to the project.\n";
				return 0;
			}
			if (option == "--project") project.Root = next();
			else if (option == "--scene") sceneName = next();
			else if (option == "--width") project.Width = ParseNumber(next(), 8192);
			else if (option == "--height") project.Height = ParseNumber(next(), 8192);
			else if (option == "--frames") project.Frames = ParseNumber(next(), 10000000);
			else if (option == "--simulate") simulate = ParseNumber(next(), 10000000);
			else if (option == "--input") input = next();
			else if (option == "--inspect") inspect = true;
			else if (option == "--render") render = next();
			else if (option == "--mute") project.Audio = false;
#ifdef STRATA_EDITOR
			else if (option == "--patch") patch = next();
			else if (option == "--export") destination = next();
			else if (option == "--check") check = true;
			else if (option == "--new") create = true;
#endif
			else throw std::runtime_error("Unknown option " + option);
		}

		if (!render.empty() && (render.extension() != ".png" || fs::is_symlink(render) ||
			(fs::exists(render) && !fs::is_regular_file(render))))
			throw std::runtime_error("--render requires a regular .png output path");
		auto events = ReadInput(input, simulate);
#ifdef STRATA_EDITOR
		if (create)
		{
			if (fs::exists(project.Root))
				throw std::runtime_error("--new requires --project pointing to a new directory");
			for (auto name : { "Scenes", "Scripts", "Prefabs", "Models", "Audio", "Environments" })
				fs::create_directories(project.Root / name);
			Scene scene;
			auto& camera = scene.Create("Camera");
			camera.Transform.Position = { 5, 3, 6 };
			camera.Camera.emplace();
			scene.Create("Sun").Light.emplace();
			scene.Create("Cube").Mesh.emplace();
			scene.Save(project.Root / "Scenes/Main.scene.json");
			std::ofstream manifest;
			manifest.exceptions(std::ios::badbit | std::ios::failbit);
			manifest.open(project.Root / "Game.json");
			manifest << "{\"Scene\":\"Scenes/Main.scene.json\"}\n";
			manifest.close();
		}
#endif
		project.Root = fs::canonical(project.Root);
		if (sceneName.empty())
			sceneName = ReadJSON(ResolveAsset(project.Root, "Game.json")).at("Scene").get<std::string>();
		project.ScenePath = ResolveAsset(project.Root, sceneName);
		Scene scene = Scene::Load(project.ScenePath);
		bool headless = inspect || simulate || !render.empty();
#ifdef STRATA_EDITOR
		headless |= create || !patch.empty() || !destination.empty() || check;
		if (!patch.empty())
			scene = Deserialize(Serialize(scene).patch(ReadJSON(patch)));
		if (check || !patch.empty())
		{
			ValidateAssets(project, scene);
			Scene sandbox = scene;
			Simulation smoke(sandbox, project.Root, false);
			smoke.Start();
			smoke.Update(2.0f / 60.0f);
			ValidateAssets(project, sandbox);
		}
		if (!patch.empty())
			scene.Save(project.ScenePath);
		if (!destination.empty())
			Export(project, scene, destination);
#endif
		if (!headless)
			return RunWindow(project, scene);

		if (simulate > 0)
		{
			Simulation simulation(scene, project.Root, false);
			simulation.Start();
			auto event = events.begin();
			for (int i = 0; i < simulate; i++)
			{
				while (event != events.end() && event->Tick == i)
				{
					simulation.SetKey(event->Key, event->Down);
					++event;
				}
				simulation.Update(1.0f / 60.0f);
			}
		}
		if (!render.empty())
		{
			Graphics graphics;
			SceneRenderer renderer(graphics.RHI, project.Bin / "Shaders", project.Root);
			auto output = graphics.CreateTarget(project.Width, project.Height);
			renderer.Render(scene, ViewCamera::FromScene(scene), output);
			graphics.SavePNG(output, render);
		}
		if (inspect || simulate)
			std::cout << Serialize(scene).dump(2) << '\n';
		else
			std::cout << scene.Name << " (" << scene.Entities.size() << " entities)\n";
		return 0;
	}
}

int main(int argc, char** argv)
{
	try
	{
		return Strata::Main(argc, argv);
	}
	catch (const std::exception& e)
	{
		std::cerr << "Strata: " << e.what() << '\n';
		return 1;
	}
}
