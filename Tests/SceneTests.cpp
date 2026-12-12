#include "Scene/Serialization.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>

namespace fs = std::filesystem;
using namespace Strata;
using Json = nlohmann::json;

namespace
{
	struct Scratch
	{
		fs::path Path = "SceneTest-" + std::to_string(std::random_device{}());

		Scratch()
		{
			if (!fs::create_directory(Path))
				throw std::runtime_error("Cannot create isolated test directory");
		}

		~Scratch()
		{
			std::error_code ignored;
			fs::remove_all(Path, ignored);
		}
	};

	void Expect(bool condition, std::string_view message)
	{
		if (!condition)
			throw std::runtime_error(std::string(message));
	}

	template<typename Function>
	void Reject(Function action, const std::string& context)
	{
		try
		{
			action();
		}
		catch (const std::exception&)
		{
			return;
		}
		throw std::runtime_error("Accepted invalid input: " + context);
	}

	void EntityLifetime()
	{
		Scene world;
		auto id = world.Create("First").ID;
		auto other = world.Create("Second").ID;
		const Scene& readOnly = world;
		Expect(id != 0 && id != other && readOnly.Find(id)->Name == "First", "Unstable entity IDs");
		Expect(world.Destroy(id) && !world.Destroy(id) && !readOnly.Find(id), "Destroyed entity still exists");
		Expect(world.Create("Third").ID != id && world.Find(other), "Recycled stale handle");
		auto copy = world;
		copy.Find(other)->Name = "Changed";
		Expect(world.Find(other)->Name == "Second", "Scene copy modified the source");
		world.Find(other)->ID = 0;
		Reject([&] { world.Validate(); }, "map key and entity ID disagree");
	}

	void RoundTrip(const fs::path& directory)
	{
		auto source = Json::parse(R"({
			"Version": 1,
			"Name": "Whole scene",
			"Environment": {
				"HDRI": "Studio.hdr", "Intensity": 2, "Exposure": 3,
				"Shadows": false, "SSAO": false, "Sky": false, "Gradient": false, "Background": [0.25, 0.125, 0]
			},
			"Entities": [
				{
					"ID": 3, "Name": "All components",
					"Transform": {"Position": [1, 2, 3], "Rotation": [0, 90, 0], "Scale": [1, 2, 1]},
					"Mesh": {"Source": "Sphere", "Color": [0, 1, 0], "Roughness": 0.25, "Metallic": 0.5,
						"Emission": [1, 2, 4], "Visible": false},
					"RigidBody": {"Dynamic": false, "Sphere": true, "Mass": 2, "Friction": 0.25,
						"Restitution": 0.125, "Velocity": [1, 0, 0]},
					"Camera": {"Target": [0, 1, 0], "Primary": true, "FOV": 60},
					"Light": {"Direction": [0, -1, 0], "Color": [1, 1, 0], "Intensity": 5},
					"Script": {"Source": "Game.lua"},
					"Audio": {"Source": "Test.wav", "Loop": true, "PlayOnStart": true, "Volume": 0.25}
				},
				{"ID": 10, "Name": "Only transform",
					"Transform": {"Position": [0, 0, 0], "Rotation": [0, 0, 0], "Scale": [1, 1, 1]}}
			]
		})");
		auto world = Deserialize(source);
		Expect(Serialize(world) == source, "Lossy in-memory component serialization");

		auto scenePath = directory / "RoundTrip.scene.json";
		world.Save(scenePath);
		auto loaded = Scene::Load(scenePath);
		Expect(Deserialize(source).Create("New").ID > 10, "Sparse IDs were reused");
		Expect(Serialize(loaded) == source, "Lossy disk serialization");
		Expect(loaded.Create("New").ID > 10, "Loaded scene did not advance ID counter");
		loaded.Name = "Edited";
		loaded.Save(scenePath);
		Expect(Scene::Load(scenePath).Name == "Edited", "Could not replace existing scene");
		loaded.Find(3)->Mesh->Metallic = std::numeric_limits<float>::quiet_NaN();
		Reject([&] { loaded.Save(scenePath); }, "NaN material");
		Expect(Scene::Load(scenePath).Name == "Edited", "Failed save overwrote previous scene");

		auto prefabPath = directory / "RoundTrip.prefab.json";
		Scene::SavePrefab(*world.Find(3), prefabPath);
		auto prefab = Json::parse(std::ifstream(prefabPath));
		Expect(!prefab.contains("ID"), "Prefab captured a live ID");
		Scene target;
		auto& clone = target.Instantiate(prefabPath);
		auto expected = source.at("Entities").at(0);
		expected["ID"] = clone.ID;
		Expect(Serialize(target).at("Entities").at(0) == expected, "Prefab round trip lost fields");
		std::ofstream(prefabPath) << "{";
		Reject([&] { target.Instantiate(prefabPath); }, "malformed prefab");
		Expect(target.Entities.size() == 1, "Failed instantiation leaked an entity");
	}

	void Validation()
	{
		const auto valid = Json::parse(R"({"Version":1,"Name":"Scene","Entities":[{"ID":1,"Name":"Object"}]})");
		auto defaults = Deserialize(valid);
		Expect(defaults.Find(1)->Transform.Scale == glm::vec3(1) && !defaults.Find(1)->Camera, "Wrong defaults");
		const std::pair<const char*, Json> invalid[] = {
			{ "/Version", 2 }, { "/Entities/0/Transform/Scale", { true, 1, 1 } },
			{ "/Entities/0/RigidBody/Mass", true }, { "/Entities/0/Mesh", nullptr }, { "/Name", "" }, { "/Unrecognized", true },
			{ "/Environment/Exposure", 0 }, { "/Environment/Intensity", -1 }, { "/Environment/Missing", 0 },
			{ "/Entities", Json::object() }, { "/Entities/1", valid.at("Entities").at(0) },
			{ "/Entities/0/ID", 0 }, { "/Entities/0/ID", -1 }, { "/Entities/0/ID", 1.5 },
			{ "/Entities/0/ID", UINT32_MAX }, { "/Entities/0/ID", 1ull << 40 }, { "/Entities/0/Name", "" },
			{ "/Entities/0/Transform/Scale", { 1, 0, 1 } }, { "/Entities/0/Transform/Position", { 1, 2 } },
			{ "/Entities/0/Mesh/Color", { -1, 0, 0 } }, { "/Entities/0/Mesh/Roughness", 2 },
			{ "/Entities/0/Mesh/Colour", { 1, 1, 1 } }, { "/Entities/0/Mesh/Source", "" },
			{ "/Entities/0/Camera/Target", { 0, 0, 0 } }, { "/Entities/0/Light/Direction", { 0, 0, 0 } },
			{ "/Entities/0/RigidBody/Mass", 0 }, { "/Entities/0/RigidBody/Restitution", -1 },
			{ "/Entities/0/RigidBody/Friction", -0.5 }, { "/Entities/0/Script/Source", "" },
			{ "/Entities/0/Audio/Source", "" }, { "/Entities/0/Audio", { { "Source", "a.wav" }, { "Volume", -1 } } }
		};
		for (const auto& [pointer, value] : invalid)
		{
			auto data = valid;
			data[Json::json_pointer(pointer)] = value;
			Reject([&] { Deserialize(data); }, pointer);
		}
		auto& first = *defaults.Find(1);
		first.Camera.emplace().Target.y = 1;
		defaults.Create("Camera").Camera.emplace().Target.z = 1;
		Reject([&] { defaults.Validate(); }, "duplicate primary camera");
		first.Camera->Primary = false;
		defaults.Validate();
		Expect(ViewCamera::FromScene(defaults).Target.z == 1, "Inactive camera selected");
	}

	void Matrices()
	{
		TransformComponent transform;
		transform.Position = { 1, 2, 3 };
		transform.Scale = { 2, 1, 1 };
		transform.Rotation.z = 90;
		auto point = transform.Matrix() * glm::vec4(1, 0, 0, 1);
		Expect(glm::distance(point, glm::vec4(1, 4, 3, 1)) < 1e-5f, "Wrong transform order or angle units");

		ViewCamera camera;
		for (auto offset : { glm::vec3(0), glm::vec3(0, 1, 0), glm::vec3(0, -1, 0) })
		{
			camera.Target = camera.Position + offset;
			auto view = camera.View();
			auto eye = view * glm::vec4(camera.Position, 1);
			Expect(glm::distance(eye, glm::vec4(0, 0, 0, 1)) < 1e-5f, "Degenerate camera view");
		}
		auto projection = camera.Projection(1.5f);
		auto nearPlane = projection * glm::vec4(0, 0, -0.05f, 1);
		auto farPlane = projection * glm::vec4(0, 0, -500, 1);
		Expect(std::abs(nearPlane.z / nearPlane.w) < 1e-5f && std::abs(farPlane.z / farPlane.w - 1) < 1e-5f,
			"Projection depth is outside Vulkan clip space");
	}

	void Assets(const fs::path& directory, const fs::path& sandbox)
	{
		auto root = directory / "Project";
		fs::create_directory(root);
		auto path = ResolveAsset(root, "Assets/../Model.glb");
		Expect(path == fs::canonical(root) / "Model.glb", "Unnormalized paths");
		Reject([&] { ResolveAsset(root, "/Absolute"); }, "absolute path");
		Reject([&] { ResolveAsset(root, "../Sibling"); }, "parent traversal");
		Reject([&] { ResolveAsset(root, ""); }, "empty path");
		Reject([&] { ResolveAsset(root, "."); }, "project root as asset");
		Reject([&] { ResolveAsset(root, std::string("a\0b", 3)); }, "NUL in asset path");

		std::error_code error;
		fs::create_directory_symlink(fs::absolute(directory), root / "External", error);
		if (!error)
			Reject([&] { ResolveAsset(root, "External/other"); }, "symlink traversal");

		Scene world;
		auto prefab = ResolveAsset(sandbox, "Prefabs/Orb.prefab.json");
		auto& first = world.Instantiate(prefab);
		auto& second = world.Instantiate(prefab);
		Expect(first.ID != second.ID && first.Mesh && second.Mesh, "Prefab IDs are shared or mesh missing");
		first.Mesh->Visible = false;
		Expect(second.Mesh->Visible, "Prefab instances share mutable components");
	}
}

int main(int argc, char** argv)
{
	try
	{
		Expect(argc == 2, "Usage: SceneTests <sandbox>");
		Scratch scratch;
		EntityLifetime();
		RoundTrip(scratch.Path);
		Validation();
		Matrices();
		Assets(scratch.Path, argv[1]);
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
