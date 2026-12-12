#pragma once

#include "Scene/Hud.h"
#include <glm/glm.hpp>
#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace Strata
{
	using EntityID = uint32_t;

	struct TransformComponent
	{
		glm::vec3 Position{ 0.0f };
		glm::vec3 Rotation{ 0.0f }; // Euler angles in degrees
		glm::vec3 Scale{ 1.0f };

		glm::mat4 Matrix() const;
	};

	struct MeshComponent
	{
		std::string Source = "Cube"; // Cube, Sphere, Cylinder or project-relative glTF
		glm::vec3 Color{ 1.0f }; // Linear tint
		float Metallic = 0.0f;
		float Roughness = 0.55f;
		glm::vec3 Emission{ 0.0f };
		bool Visible = true;
		std::string Animation;
		double AnimationTime = 0;
		float AnimationSpeed = 1.0f;
		bool AnimationLoop = true;

		void SetSource(const std::string& source)
		{
			Source = source;
			const bool primitive = source == "Cube" || source == "Sphere" || source == "Cylinder";
			Metallic = primitive ? 0.0f : 1.0f;
			Roughness = primitive ? 0.55f : 1.0f;
			Animation.clear();
			AnimationTime = 0;
			AnimationSpeed = 1.0f;
			AnimationLoop = true;
		}
	};

	struct CameraComponent
	{
		glm::vec3 Target{ 0.0f };
		float FOV = 45.0f;
		bool Primary = true;
		float MinAspect = 0.0f;
	};

	enum class LightType
	{
		Directional, Point, Spot
	};

	const char* LightTypeName(LightType type);
	LightType ParseLightType(std::string_view name);

	struct LightComponent
	{
		glm::vec3 Color{ 1.0f };
		float Intensity = 4.0f;
		glm::vec3 Direction{ -0.5f, -1.0f, -0.3f };
		LightType Type = LightType::Directional;
		float Range = 10.0f;
		float InnerAngle = 20.0f;
		float OuterAngle = 30.0f;
	};

	struct RigidBodyComponent
	{
		bool Dynamic = true;
		bool Sphere = false;
		float Mass = 1.0f;
		float Friction = 0.5f;
		float Restitution = 0.25f;
		glm::vec3 Velocity{ 0.0f };
		glm::vec3 AngularVelocity{ 0.0f }; // World radians per second
		bool Gravity = true;
		bool Trigger = false;
		bool LockRotation = false;
	};

	using ScriptProperty = std::variant<double, bool, std::string>;
	using ScriptProperties = std::map<std::string, ScriptProperty>;

	struct ScriptComponent
	{
		std::string Source;
		ScriptProperties Properties;

		static constexpr size_t MaxProperties = 128;
		static bool ValidKey(std::string_view key);
	};

	struct AudioComponent
	{
		std::string Source;
		float Volume = 1.0f;
		bool Loop = false;
		bool PlayOnStart = false;
		bool Spatial = false;
		float MinDistance = 1.0f;
		float MaxDistance = 30.0f;

		bool operator==(const AudioComponent&) const = default;
	};

	struct Entity
	{
		EntityID ID = 0;
		std::string Name;
		TransformComponent Transform;
		std::optional<MeshComponent> Mesh;
		std::optional<CameraComponent> Camera;
		std::optional<LightComponent> Light;
		std::optional<RigidBodyComponent> RigidBody;
		std::optional<ScriptComponent> Script;
		std::optional<AudioComponent> Audio;
		EntityID Parent = 0; // Zero denotes a root. Transforms are local to the parent.
	};

	struct EnvironmentSettings
	{
		std::string HDRI;
		float Intensity = 1.0f;
		float Exposure = 1.0f;
		bool Shadows = true;
		bool SSAO = true;
		bool Sky = true;
		bool Gradient = false;
		glm::vec3 Background{ 0.08f, 0.12f, 0.18f };
		bool Cascades = false;
		float ShadowSoftness = 0.0f;
		float Bloom = 0.0f;
		float BloomThreshold = 1.0f;
		float FogDensity = 0.0f;
		glm::vec3 FogColor{ 0.45f, 0.55f, 0.75f };
	};

	struct Scene
	{
		std::string Name = "Untitled";
		EnvironmentSettings Environment;
		HudCanvas Hud;
		std::map<EntityID, Entity> Entities;

		Entity& Create(const std::string& name);
		Entity& Instantiate(const std::filesystem::path& prefab, bool activateCameras = true);
		Entity& Duplicate(EntityID id);
		void SaveSubtree(EntityID id, const std::filesystem::path& path) const;
		void Reparent(EntityID id, EntityID parent);
		glm::mat4 WorldMatrix(EntityID id) const;
		static constexpr size_t MaxDepth = 32;
		bool Destroy(EntityID id);
		Entity* Find(EntityID id);
		const Entity* Find(EntityID id) const;
		void Validate() const;
		static Scene Load(const std::filesystem::path& path);
		void Save(const std::filesystem::path& path) const;
		static void SavePrefab(const Entity& entity, const std::filesystem::path& path);

	private:
		friend Scene Deserialize(const nlohmann::json& data);
		Entity& ImportTree(const nlohmann::json& tree, EntityID parent, bool activateCameras);
		EntityID m_NextID = 1;
	};

	struct ViewCamera
	{
		glm::vec3 Position{ 6.0f, 4.0f, 8.0f };
		glm::vec3 Target{ 0.0f, 1.0f, 0.0f };
		float FOV = 45.0f;
		float MinAspect = 0.0f;
		glm::mat4 View() const;
		glm::mat4 Projection(float aspect) const; // Vulkan zero to one, positive Y up
		static ViewCamera FromScene(const Scene& scene);
	};

	void ValidateEntity(const Entity& entity);
	std::filesystem::path ResolveAsset(const std::filesystem::path& root, const std::string& relativePath);
}
