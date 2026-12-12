#pragma once

#include <glm/glm.hpp>
#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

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

		void SetSource(const std::string& source)
		{
			Source = source;
			const bool primitive = source == "Cube" || source == "Sphere" || source == "Cylinder";
			Metallic = primitive ? 0.0f : 1.0f;
			Roughness = primitive ? 0.55f : 1.0f;
		}
	};

	struct CameraComponent
	{
		glm::vec3 Target{ 0.0f };
		float FOV = 45.0f;
		bool Primary = true;
	};

	struct LightComponent
	{
		glm::vec3 Color{ 1.0f };
		float Intensity = 4.0f;
		glm::vec3 Direction{ -0.5f, -1.0f, -0.3f };
	};

	struct RigidBodyComponent
	{
		bool Dynamic = true;
		bool Sphere = false;
		float Mass = 1.0f;
		float Friction = 0.5f;
		float Restitution = 0.25f;
		glm::vec3 Velocity{ 0.0f };
	};

	struct ScriptComponent
	{
		std::string Source;
	};

	struct AudioComponent
	{
		std::string Source;
		float Volume = 1.0f;
		bool Loop = false;
		bool PlayOnStart = false;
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
	};

	struct Scene
	{
		std::string Name = "Untitled";
		EnvironmentSettings Environment;
		std::map<EntityID, Entity> Entities;

		Entity& Create(const std::string& name);
		Entity& Instantiate(const std::filesystem::path& prefab);
		bool Destroy(EntityID id);
		Entity* Find(EntityID id);
		const Entity* Find(EntityID id) const;
		void Validate() const;
		static Scene Load(const std::filesystem::path& path);
		void Save(const std::filesystem::path& path) const;
		static void SavePrefab(const Entity& entity, const std::filesystem::path& path);

	private:
		friend Scene Deserialize(const nlohmann::json& data);
		EntityID m_NextID = 1;
	};

	struct ViewCamera
	{
		glm::vec3 Position{ 6.0f, 4.0f, 8.0f };
		glm::vec3 Target{ 0.0f, 1.0f, 0.0f };
		float FOV = 45.0f;
		glm::mat4 View() const;
		glm::mat4 Projection(float aspect) const; // Vulkan zero to one, positive Y up
		static ViewCamera FromScene(const Scene& scene);
	};

	void ValidateEntity(const Entity& entity);
	std::filesystem::path ResolveAsset(const std::filesystem::path& root, const std::string& relativePath);
}
