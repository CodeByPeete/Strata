#include "Serialization.h"
#include "Platform/Files.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace nlohmann
{
	template<> struct adl_serializer<glm::vec3>
	{
		static void to_json(Json& data, const glm::vec3& value)
		{
			data = { value.x, value.y, value.z };
		}

		static void from_json(const Json& data, glm::vec3& value)
		{
			if (!data.is_array() || data.size() != 3)
				throw std::runtime_error("Expected a three-element vector");
			for (int i = 0; i < 3; i++)
			{
				if (!data.at(i).is_number())
					throw std::runtime_error("Expected a numeric vector component");
				value[i] = data.at(i).get<float>();
			}
		}
	};
}

namespace Strata
{
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(TransformComponent, Position, Rotation, Scale)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(MeshComponent, Source, Color, Metallic, Roughness, Emission, Visible)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(CameraComponent, Target, FOV, Primary)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(LightComponent, Color, Intensity, Direction)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RigidBodyComponent, Dynamic, Sphere, Mass, Friction, Restitution, Velocity)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ScriptComponent, Source)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AudioComponent, Source, Volume, Loop, PlayOnStart)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(EnvironmentSettings, HDRI, Intensity, Exposure, Shadows, SSAO, Sky, Gradient, Background)
	void to_json(Json& data, const Entity& entity)
	{
		data = { { "ID", entity.ID }, { "Name", entity.Name }, { "Transform", entity.Transform } };
		if (entity.Mesh) data["Mesh"] = *entity.Mesh;
		if (entity.Camera) data["Camera"] = *entity.Camera;
		if (entity.Light) data["Light"] = *entity.Light;
		if (entity.RigidBody) data["RigidBody"] = *entity.RigidBody;
		if (entity.Script) data["Script"] = *entity.Script;
		if (entity.Audio) data["Audio"] = *entity.Audio;
	}

	namespace
	{
		void Require(bool valid, const std::string& message)
		{
			if (!valid)
				throw std::runtime_error(message);
		}

		void CheckKeys(const Json& data, const Json& schema)
		{
			Require(data.is_object(), "Expected an object");
			for (const auto& [key, value] : data.items())
			{
				Require(schema.contains(key), "Unknown field '" + key + "'");
				if (schema.at(key).is_number())
					Require(value.is_number(), "Expected number in field '" + key + "'");
				if (schema.at(key).is_object())
					CheckKeys(value, schema.at(key));
			}
		}

		Entity ReadEntity(const Json& data)
		{
			static const Json schema = []()
			{
				Entity entity;
				entity.Mesh.emplace();
				entity.Camera.emplace();
				entity.Light.emplace();
				entity.RigidBody.emplace();
				entity.Script.emplace();
				entity.Audio.emplace();
				return Json(entity);
			}();
			CheckKeys(data, schema);
			if (data.contains("ID"))
				Require(data.at("ID").is_number_integer() && data.at("ID") > 0 &&
					data.at("ID") < UINT32_MAX, "Invalid entity ID");
			Entity entity;
			entity.ID = data.value("ID", 0u);
			entity.Name = data.at("Name");
			entity.Transform = data.value("Transform", TransformComponent{});
			if (data.contains("Mesh"))
			{
				const auto& mesh = data.at("Mesh");
				auto& result = entity.Mesh.emplace(mesh.get<MeshComponent>());
				result.SetSource(result.Source);
				result.Metallic = mesh.value("Metallic", result.Metallic);
				result.Roughness = mesh.value("Roughness", result.Roughness);
			}
			if (data.contains("Camera")) entity.Camera = data.at("Camera").get<CameraComponent>();
			if (data.contains("Light")) entity.Light = data.at("Light").get<LightComponent>();
			if (data.contains("RigidBody")) entity.RigidBody = data.at("RigidBody").get<RigidBodyComponent>();
			if (data.contains("Script")) entity.Script = data.at("Script").get<ScriptComponent>();
			if (data.contains("Audio")) entity.Audio = data.at("Audio").get<AudioComponent>();
			return entity;
		}

		Json ReadFile(const fs::path& path)
		{
			std::ifstream stream(path, std::ios::binary);
			Require(stream.good(), "Cannot open " + path.string());
			return Json::parse(stream);
		}

		void WriteFile(const fs::path& path, const Json& data)
		{
			WriteAtomic(path, data.dump(2) + "\n");
		}

		bool Finite(glm::vec3 v)
		{
			return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
		}

		bool Color(glm::vec3 v)
		{
			return Finite(v) && glm::all(glm::greaterThanEqual(v, glm::vec3(0)));
		}

		bool Unit(float value)
		{
			return value >= 0.0f && value <= 1.0f;
		}

	}

	void ValidateEntity(const Entity& entity)
	{
		const auto& t = entity.Transform;
		const auto error = "Invalid component on '" + entity.Name + "' - ";
		Require(!entity.Name.empty(), "Entity name is empty");
		Require(Finite(t.Position) && Finite(t.Rotation) && Finite(t.Scale) &&
			glm::all(glm::greaterThan(t.Scale, glm::vec3(0))), error + "Transform");
		if (const auto& m = entity.Mesh)
			Require(!m->Source.empty() && Color(m->Color) && Color(m->Emission) &&
				Unit(m->Metallic) && Unit(m->Roughness), error + "Mesh");
		if (const auto& c = entity.Camera)
			Require(Finite(c->Target) && c->FOV > 0 && c->FOV < 179 &&
				glm::distance(c->Target, t.Position) > 0.0001f, error + "Camera");
		if (const auto& l = entity.Light)
			Require(Color(l->Color) && l->Intensity >= 0 && std::isfinite(l->Intensity) &&
				Finite(l->Direction) && glm::length(l->Direction) > 0.0001f, error + "Light");
		if (const auto& r = entity.RigidBody)
			Require(glm::all(glm::greaterThanEqual(t.Scale, glm::vec3(0.0001f))) &&
				glm::all(glm::lessThanEqual(t.Scale, glm::vec3(1e6f))) && Finite(r->Velocity) && r->Mass > 0 && std::isfinite(r->Mass) &&
				r->Friction >= 0 && std::isfinite(r->Friction) && Unit(r->Restitution), error + "RigidBody");
		if (entity.Script)
			Require(!entity.Script->Source.empty(), error + "Script");
		if (const auto& a = entity.Audio)
			Require(!a->Source.empty() && a->Volume >= 0 && std::isfinite(a->Volume), error + "Audio");
	}

	fs::path ResolveAsset(const fs::path& root, const std::string& relativePath)
	{
		const fs::path path(relativePath);
		Require(!relativePath.empty() && relativePath.find('\0') == std::string::npos && !path.has_root_path(),
			"Expected a relative asset path");
		auto base = fs::canonical(root);
		auto result = fs::weakly_canonical(base / path);
		auto relative = result.lexically_relative(base);
		Require(!relative.empty() && *relative.begin() != ".." && relative != ".", "Asset outside project: " + relativePath);
		return result;
	}

	glm::mat4 TransformComponent::Matrix() const
	{
		return glm::translate(glm::mat4(1), Position) * glm::mat4_cast(glm::quat(glm::radians(Rotation))) *
			glm::scale(glm::mat4(1), Scale);
	}

	Entity& Scene::Create(const std::string& name)
	{
		while (m_NextID < UINT32_MAX && Entities.contains(m_NextID))
			m_NextID++;
		Require(m_NextID < UINT32_MAX, "Entity ID space exhausted");
		auto& entity = Entities[m_NextID];
		entity.ID = m_NextID++;
		entity.Name = name;
		return entity;
	}

	Entity& Scene::Instantiate(const fs::path& prefab)
	{
		auto source = ReadEntity(ReadFile(prefab));
		ValidateEntity(source);
		auto& entity = Create(source.Name);
		source.ID = entity.ID;
		entity = std::move(source);
		return entity;
	}

	bool Scene::Destroy(EntityID id)
	{
		return Entities.erase(id) == 1;
	}

	Entity* Scene::Find(EntityID id)
	{
		auto it = Entities.find(id);
		return it == Entities.end() ? nullptr : &it->second;
	}

	const Entity* Scene::Find(EntityID id) const
	{
		auto it = Entities.find(id);
		return it == Entities.end() ? nullptr : &it->second;
	}

	void Scene::Validate() const
	{
		Require(!Name.empty(), "Scene name is empty");
		Require(Color(Environment.Background) && Environment.Intensity >= 0 &&
			std::isfinite(Environment.Intensity) && Environment.Exposure > 0 &&
			std::isfinite(Environment.Exposure), "Invalid environment");
		int cameras = 0;
		for (const auto& [id, entity] : Entities)
		{
			Require(id && id < UINT32_MAX && id == entity.ID, "Invalid entity ID");
			ValidateEntity(entity);
			if (entity.Camera && entity.Camera->Primary)
				cameras++;
		}
		Require(cameras <= 1, "Multiple primary cameras");
	}

	Json Serialize(const Scene& scene)
	{
		scene.Validate();
		Json entities = Json::array();
		for (const auto& [id, entity] : scene.Entities)
			entities.push_back(entity);
		return { { "Version", 1 }, { "Name", scene.Name }, { "Environment", scene.Environment },
			{ "Entities", std::move(entities) } };
	}

	Scene Deserialize(const Json& data)
	{
		Scene scene;
		CheckKeys(data, Serialize(scene));
		Require(data.at("Version") == 1, "Unsupported scene version");
		scene.Name = data.at("Name");
		scene.Environment = data.value("Environment", EnvironmentSettings{});
		Require(data.at("Entities").is_array(), "Entities must be an array");
		for (const auto& item : data.at("Entities"))
		{
			Entity entity = ReadEntity(item);
			Require(scene.Entities.emplace(entity.ID, std::move(entity)).second, "Duplicate entity ID");
		}
		scene.Validate();
		if (!scene.Entities.empty())
			scene.m_NextID = scene.Entities.rbegin()->first + 1;
		return scene;
	}

	Scene Scene::Load(const fs::path& path)
	{
		return Deserialize(ReadFile(path));
	}

	void Scene::Save(const fs::path& path) const
	{
		WriteFile(path, Serialize(*this));
	}

	void Scene::SavePrefab(const Entity& entity, const fs::path& path)
	{
		ValidateEntity(entity);
		Json data = entity;
		data.erase("ID");
		WriteFile(path, data);
	}

	glm::mat4 ViewCamera::View() const
	{
		auto direction = Target - Position;
		if (glm::length(direction) < 0.0001f)
			direction = { 0, 0, -1 };
		const glm::vec3 up = std::abs(glm::normalize(direction).y) > 0.999f ?
			glm::vec3(0, 0, -1) : glm::vec3(0, 1, 0);
		return glm::lookAtRH(Position, Position + direction, up);
	}

	glm::mat4 ViewCamera::Projection(float aspect) const
	{
		return glm::perspectiveRH_ZO(glm::radians(FOV), aspect, 0.05f, 500.0f);
	}

	ViewCamera ViewCamera::FromScene(const Scene& scene)
	{
		for (const auto& [id, entity] : scene.Entities)
			if (entity.Camera && entity.Camera->Primary)
				return { entity.Transform.Position, entity.Camera->Target, entity.Camera->FOV };
		return {};
	}
}
