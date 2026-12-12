#include "Serialization.h"
#include "Platform/Files.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <vector>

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
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(MeshComponent, Source, Color, Metallic, Roughness,
		Emission, Visible, Animation, AnimationTime, AnimationSpeed, AnimationLoop)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(CameraComponent, Target, FOV, Primary, MinAspect)
	const char* LightTypeName(LightType type)
	{
		switch (type)
		{
			case LightType::Directional: return "Directional";
			case LightType::Point: return "Point";
			case LightType::Spot: return "Spot";
		}
		throw std::invalid_argument("Invalid light type");
	}

	LightType ParseLightType(std::string_view name)
	{
		for (auto type : { LightType::Directional, LightType::Point, LightType::Spot })
			if (LightTypeName(type) == name)
				return type;
		throw std::runtime_error("Light type must be Directional, Point or Spot");
	}

	void to_json(Json& data, LightType type)
	{
		data = LightTypeName(type);
	}

	void from_json(const Json& data, LightType& type)
	{
		type = ParseLightType(data.get_ref<const std::string&>());
	}

	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(LightComponent, Color, Intensity, Direction,
		Type, Range, InnerAngle, OuterAngle)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RigidBodyComponent, Dynamic, Sphere, Mass, Friction, Restitution,
		Velocity, AngularVelocity, Gravity, Trigger, LockRotation)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AudioComponent, Source, Volume, Loop, PlayOnStart,
		Spatial, MinDistance, MaxDistance)

	bool ScriptComponent::ValidKey(std::string_view key)
	{
		constexpr std::string_view alphabet = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
		if (key.empty() || key.size() > 64 || alphabet.find(key.front()) == std::string_view::npos)
			return false;
		for (char c : key)
			if (alphabet.find(c) == std::string_view::npos && !(c >= '0' && c <= '9'))
				return false;
		return true;
	}

	void to_json(Json& data, const ScriptComponent& script)
	{
		auto properties = Json::object();
		for (const auto& [key, property] : script.Properties)
			std::visit([&](const auto& value) { properties[key] = value; }, property);
		data = { { "Source", script.Source }, { "Properties", std::move(properties) } };
	}

	void from_json(const Json& data, ScriptComponent& script)
	{
		script.Source = data.at("Source");
		script.Properties.clear();
		if (!data.contains("Properties"))
			return;

		const auto& properties = data.at("Properties");
		if (!properties.is_object() || properties.size() > ScriptComponent::MaxProperties)
			throw std::runtime_error("Script.Properties must be an object with at most 128 fields");
		for (const auto& [key, value] : properties.items())
		{
			if (value.is_number())
				script.Properties[key] = value.get<double>();
			else if (value.is_boolean())
				script.Properties[key] = value.get<bool>();
			else if (value.is_string())
				script.Properties[key] = value.get<std::string>();
			else
				throw std::runtime_error("Expected a number, boolean or string in script property '" + key + "'");
		}
	}

	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(EnvironmentSettings, HDRI, Intensity, Exposure, Shadows,
		SSAO, Sky, Gradient, Background, Cascades, ShadowSoftness, Bloom, BloomThreshold, FogDensity, FogColor)
	void to_json(Json& data, const Entity& entity)
	{
		data = { { "ID", entity.ID }, { "Parent", entity.Parent }, { "Name", entity.Name }, { "Transform", entity.Transform } };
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
				// Script properties have per-instance keys checked by the script decoder.
				if (schema.at(key).is_object() && key != "Properties")
					CheckKeys(value, schema.at(key));
			}
		}

		Entity ReadEntity(const Json& data, bool prefab = false)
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
			static const Json prefabSchema = []()
			{
				auto result = schema;
				result["Children"] = Json::array();
				return result;
			}();
			CheckKeys(data, prefab ? prefabSchema : schema);
			if (data.contains("Parent"))
				Require(data.at("Parent").is_number_integer() && data.at("Parent") >= 0 &&
					data.at("Parent") < UINT32_MAX, "Invalid parent ID");
			if (data.contains("ID"))
				Require(data.at("ID").is_number_integer() && data.at("ID") > 0 &&
					data.at("ID") < UINT32_MAX, "Invalid entity ID");
			Entity entity;
			entity.ID = data.value("ID", 0u);
			entity.Parent = data.value("Parent", 0u);
			entity.Name = data.at("Name");
			entity.Transform = data.value("Transform", TransformComponent{});
			if (data.contains("Mesh"))
			{
				const auto& mesh = data.at("Mesh");
				auto& result = entity.Mesh.emplace(mesh.get<MeshComponent>());
				MeshComponent defaults;
				defaults.SetSource(result.Source);
				result.Metallic = mesh.value("Metallic", defaults.Metallic);
				result.Roughness = mesh.value("Roughness", defaults.Roughness);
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
		Require(!entity.Parent || !entity.RigidBody, error + "Rigid bodies must be on root entities");
		Require(Finite(t.Position) && Finite(t.Rotation) && Finite(t.Scale) &&
			glm::all(glm::greaterThan(t.Scale, glm::vec3(0))), error + "Transform");
		if (const auto& m = entity.Mesh)
		{
			Require(!m->Source.empty() && Color(m->Color) && Color(m->Emission) &&
				Unit(m->Metallic) && Unit(m->Roughness), error + "Mesh");
			Require(std::isfinite(m->AnimationTime) && std::isfinite(m->AnimationSpeed) &&
				m->Animation.find('\0') == std::string::npos, error + "Mesh animation");
		}
		if (const auto& c = entity.Camera)
			Require(Finite(c->Target) && c->FOV > 0 && c->FOV < 179 && c->MinAspect >= 0 && c->MinAspect <= 8 &&
				glm::distance(c->Target, t.Position) > 0.0001f, error + "Camera");
		if (const auto& l = entity.Light)
		{
			Require(Color(l->Color) && l->Intensity >= 0 && std::isfinite(l->Intensity) &&
				Finite(l->Direction) && (l->Type == LightType::Point || glm::length(l->Direction) > 0.0001f), error + "Light");
			Require(l->Range > 0 && std::isfinite(l->Range), error + "Light range must be positive");
			Require(l->InnerAngle >= 0 && l->OuterAngle < 90 && l->InnerAngle < l->OuterAngle,
				error + "Light cone needs 0 <= inner < outer < 90 degrees");
		}
		if (const auto& r = entity.RigidBody)
			Require(glm::all(glm::greaterThanEqual(t.Scale, glm::vec3(0.0001f))) &&
				glm::all(glm::lessThanEqual(t.Scale, glm::vec3(1e6f))) && Finite(r->Velocity) && r->Mass > 0 && std::isfinite(r->Mass) &&
				r->Friction >= 0 && std::isfinite(r->Friction) && Unit(r->Restitution) && Finite(r->AngularVelocity) &&
				(!r->LockRotation || r->AngularVelocity == glm::vec3(0)), error + "RigidBody");
		if (entity.Script)
		{
			Require(!entity.Script->Source.empty(), error + "Script");
			Require(entity.Script->Properties.size() <= ScriptComponent::MaxProperties, error + "Too many script properties");
			for (const auto& [key, property] : entity.Script->Properties)
			{
				Require(ScriptComponent::ValidKey(key), error + "Invalid script property name '" + key + "'");
				if (auto* number = std::get_if<double>(&property))
					Require(std::isfinite(*number), error + "Non-finite script property '" + key + "'");
				if (auto* text = std::get_if<std::string>(&property))
					Require(text->find('\0') == std::string::npos, error + "Null byte in script property '" + key + "'");
			}
		}
		if (const auto& a = entity.Audio)
			Require(!a->Source.empty() && a->Volume >= 0 && std::isfinite(a->Volume) && a->MinDistance > 0 &&
				a->MaxDistance > a->MinDistance && std::isfinite(a->MaxDistance), error + "Audio");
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

	namespace
	{
		using ChildLists = std::map<EntityID, std::vector<EntityID>>;

		ChildLists IndexChildren(const Scene& scene)
		{
			ChildLists children;
			for (const auto& [id, entity] : scene.Entities)
				if (entity.Parent)
					children[entity.Parent].push_back(id);
			return children;
		}

		Json PrefabNode(const Entity& entity)
		{
			ValidateEntity(entity);
			Json data = entity;
			data.erase("ID");
			data.erase("Parent");
			return data;
		}

		Json WriteTree(const Scene& scene, EntityID id, const ChildLists& children, size_t depth = 1)
		{
			Require(depth <= Scene::MaxDepth, "Cyclic or too deep prefab tree");
			const auto& entity = scene.Entities.at(id);
			Json node = PrefabNode(entity);
			if (auto found = children.find(id); found != children.end())
				for (EntityID child : found->second)
					node["Children"].push_back(WriteTree(scene, child, children, depth + 1));
			return node;
		}
	}

	Entity& Scene::ImportTree(const Json& tree, EntityID parent, bool activateCameras)
	{
		// Preallocate fresh IDs in a separate map. Even a bad last child leaves
		// the current roster, pointers and next ID intact.
		Scene pending;
		pending.m_NextID = m_NextID;
		auto append = [&](auto& self, const Json& node, EntityID owner, size_t depth) -> EntityID
		{
			Require(depth <= MaxDepth, "Prefab exceeds hierarchy depth limit");
			Require(!node.contains("ID") && !node.contains("Parent"), "Prefab nodes cannot reference live IDs");
			auto entity = ReadEntity(node, true);
			if (entity.Camera && !activateCameras)
				entity.Camera->Primary = false;
			while (pending.m_NextID < UINT32_MAX && Entities.contains(pending.m_NextID))
				++pending.m_NextID;
			auto& copy = pending.Create(entity.Name);
			entity.ID = copy.ID;
			entity.Parent = owner;
			copy = std::move(entity);
			if (node.contains("Children"))
			{
				const auto& children = node.at("Children");
				Require(children.is_array(), "Prefab Children must be an array");
				for (const auto& child : children)
					self(self, child, copy.ID, depth + 1);
			}
			return copy.ID;
		};

		EntityID root = append(append, tree, 0, 1);
		pending.Validate();
		for (const auto& [id, entity] : pending.Entities)
			if (entity.Camera && entity.Camera->Primary)
				for (const auto& [otherID, other] : Entities)
					Require(!other.Camera || !other.Camera->Primary, "Multiple primary cameras");
		pending.Entities.at(root).Parent = parent;
		Entities.merge(pending.Entities);
		m_NextID = pending.m_NextID;
		return Entities.at(root);
	}

	Entity& Scene::Instantiate(const fs::path& prefab, bool activateCameras)
	{
		return ImportTree(ReadFile(prefab), 0, activateCameras);
	}

	Entity& Scene::Duplicate(EntityID id)
	{
		return ImportTree(WriteTree(*this, id, IndexChildren(*this)), Entities.at(id).Parent, false);
	}

	void Scene::SaveSubtree(EntityID id, const fs::path& path) const
	{
		Validate();
		WriteFile(path, WriteTree(*this, id, IndexChildren(*this)));
	}

	glm::mat4 Scene::WorldMatrix(EntityID id) const
	{
		glm::mat4 world(1);
		size_t depth = 0;
		while (id)
		{
			if (++depth > MaxDepth)
				throw std::runtime_error("Hierarchy contains a cycle or exceeds 32 levels");
			auto* entity = Find(id);
			if (!entity)
				throw std::runtime_error("Missing entity or parent " + std::to_string(id));
			world = entity->Transform.Matrix() * world;
			id = entity->Parent;
		}
		return world;
	}

	void Scene::Reparent(EntityID id, EntityID parent)
	{
		auto& entity = Entities.at(id);
		EntityID old = entity.Parent;
		entity.Parent = parent;
		try
		{
			Validate();
		}
		catch (...)
		{
			entity.Parent = old;
			throw;
		}
	}

	bool Scene::Destroy(EntityID id)
	{
		if (!id || !Entities.contains(id))
			return false;
		auto children = IndexChildren(*this);
		std::vector<EntityID> pending{ id };
		for (size_t i = 0; i < pending.size(); ++i)
		{
			auto found = children.find(pending[i]);
			if (found == children.end())
				continue;
			pending.insert(pending.end(), found->second.begin(), found->second.end());
			children.erase(found);
		}
		for (auto it = pending.rbegin(); it != pending.rend(); ++it)
			Entities.erase(*it);
		return true;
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
		Require(Environment.ShadowSoftness >= 0 && Environment.ShadowSoftness <= 0.1f,
			"Shadow softness must be between 0 and 0.1");
		Require(Environment.Bloom >= 0 && std::isfinite(Environment.Bloom) &&
			Environment.BloomThreshold >= 0 && std::isfinite(Environment.BloomThreshold),
			"Bloom strength and threshold must be finite and nonnegative");
		Require(Environment.FogDensity >= 0 && std::isfinite(Environment.FogDensity) && Color(Environment.FogColor),
			"Fog density and color must be finite and nonnegative");
		int cameras = 0;
		for (const auto& [id, entity] : Entities)
		{
			Require(id && id < UINT32_MAX && id == entity.ID, "Invalid entity ID");
			ValidateEntity(entity);
			if (entity.Parent)
			{
				auto world = WorldMatrix(id);
				auto determinant = glm::determinant(glm::mat3(world));
				Require(Finite(world[3]) && std::isfinite(determinant) && determinant > 0,
					"Invalid world transform on '" + entity.Name + "'");
			}
			if (entity.Camera && entity.Camera->Primary)
				cameras++;
		}
		Require(cameras <= 1, "Multiple primary cameras");
	}

	Json Serialize(const Entity& entity)
	{
		ValidateEntity(entity);
		return Json(entity);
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
		WriteFile(path, PrefabNode(entity));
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
		if (!std::isfinite(aspect) || aspect <= 0)
			throw std::invalid_argument("Invalid camera aspect ratio");
		auto projection = glm::perspectiveRH_ZO(glm::radians(FOV), aspect, 0.05f, 500.0f);
		// Expand the vertical field of view to keep the authored width on narrow displays.
		if (aspect < MinAspect)
		{
			projection[0][0] *= aspect / MinAspect;
			projection[1][1] *= aspect / MinAspect;
		}
		return projection;
	}

	ViewCamera ViewCamera::FromScene(const Scene& scene)
	{
		for (const auto& [id, entity] : scene.Entities)
			if (entity.Camera && entity.Camera->Primary)
			{
				auto parent = scene.WorldMatrix(entity.Parent);
				return { parent * glm::vec4(entity.Transform.Position, 1), parent * glm::vec4(entity.Camera->Target, 1),
					entity.Camera->FOV, entity.Camera->MinAspect };
			}
		return {};
	}
}
