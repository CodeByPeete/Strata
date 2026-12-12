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

	void Hierarchy(const fs::path& directory)
	{
		Scene world;
		auto& crane = world.Create("Crane");
		crane.Transform.Position.x = 6;
		crane.Transform.Scale = glm::vec3(2);
		crane.Transform.Rotation.y = 90;
		crane.RigidBody.emplace();
		auto& boom = world.Create("Boom");
		boom.Transform.Position.z = 2;
		world.Reparent(boom.ID, crane.ID);
		auto& lens = world.Create("Lens");
		lens.Camera.emplace().Target.z = 1;
		world.Reparent(lens.ID, boom.ID);
		auto view = ViewCamera::FromScene(world);
		Expect(glm::distance(view.Position, glm::vec3(10, 0, 0)) < 1e-5f &&
			glm::distance(view.Target, glm::vec3(12, 0, 0)) < 1e-5f, "Camera lost parent motion");
		auto original = Serialize(world);
		Expect(Serialize(Deserialize(original)) == original, "Hierarchy lost in round trip");
		Reject([&] { world.Reparent(boom.ID, lens.ID); }, "cycle");
		Reject([&] { world.Reparent(boom.ID, 42); }, "missing parent");
		Reject([&] { world.Reparent(crane.ID, lens.ID); }, "child rigid body");
		Expect(original == Serialize(world), "Invalid edit partially changed parents");
		for (Json bad : { Json(-1), Json(0.1), Json(4294967296ULL), Json("1") })
		{
			auto invalid = original;
			invalid["Entities"][1]["Parent"] = bad;
			Reject([&] { Deserialize(invalid); }, "invalid parent type or range");
		}

		auto prefab = directory / "Crane.prefab.json";
		world.SaveSubtree(crane.ID, prefab);
		auto tree = Json::parse(std::ifstream(prefab));
		Expect(!tree.contains("ID") && !tree["Children"][0].contains("Parent"), "Prefab captured a live ID");
		Reject([&] { world.SaveSubtree(1234, prefab); }, "save missing node");
		Expect(Json::parse(std::ifstream(prefab)) == tree, "Failed write damaged existing tree");
		Reject([&] { world.Instantiate(prefab); }, "nested primary camera conflict");
		auto& copy = world.Duplicate(boom.ID);
		Expect(copy.ID == 4 && copy.Parent == crane.ID && world.Find(5)->Parent == copy.ID &&
			!world.Find(5)->Camera->Primary, "Duplicate reused IDs, parent or primary camera");
		auto clone = world.Instantiate(prefab, false).ID;
		auto root = crane.ID;
		Expect(world.Destroy(root) && world.Entities.size() == 3 && world.Find(clone), "Subtree deletion leaked or escaped");
		world.Validate();
		auto before = Serialize(world);
		for (auto bad : { R"({"Name":"Root","Children":[{"Name":"OK"},{"Name":"Bad","RigidBody":{}}]})",
			R"({"Name":"Root","Children":[{"Name":"Bad","Parent":1}]})",
			R"({"Name":"Root","Children":{}})" })
		{
			std::ofstream(prefab) << bad;
			Reject([&] { world.Instantiate(prefab); }, "invalid nested prefab");
			Expect(Serialize(world) == before, "Failed spawn published a partial tree");
		}

		Scene chain;
		EntityID parent = 0;
		for (size_t i = 0; i < Scene::MaxDepth; ++i)
		{
			auto& link = chain.Create("Link");
			link.Parent = parent;
			parent = link.ID;
		}
		chain.Validate();
		chain.Create("Excess").Parent = parent;
		Reject([&] { chain.Validate(); }, "over-deep tree");
	}

	void RoundTrip(const fs::path& directory)
	{
		auto source = Json::parse(R"({
			"Version": 1,
			"Name": "Whole scene",
			"Environment": {
				"HDRI": "Studio.hdr", "Intensity": 2, "Exposure": 3,
				"Cascades": true, "ShadowSoftness": 0.03125, "Bloom": 0.5, "BloomThreshold": 2,
				"FogDensity": 0.0625, "FogColor": [0.25, 0.5, 1],
				"Shadows": false, "SSAO": false, "Sky": false, "Gradient": false, "Background": [0.25, 0.125, 0]
			},
			"Entities": [
				{
					"ID": 3, "Parent": 0, "Name": "All components",
					"Transform": {"Position": [1, 2, 3], "Rotation": [0, 90, 0], "Scale": [1, 2, 1]},
					"Mesh": {"Source": "Sphere", "Color": [0, 1, 0], "Roughness": 0.25, "Metallic": 0.5,
						"Emission": [1, 2, 4], "Visible": false, "Animation": "", "AnimationTime": 0.25,
						"AnimationSpeed": 0.5, "AnimationLoop": false},
					"RigidBody": {"Dynamic": false, "Sphere": true, "Mass": 2, "Friction": 0.25,
						"Restitution": 0.125, "Velocity": [1, 0, 0], "AngularVelocity": [0, 2, 0],
						"Gravity": false, "Trigger": true, "LockRotation": false},
					"Camera": {"Target": [0, 1, 0], "Primary": true, "FOV": 60, "MinAspect": 1.5},
					"Light": {"Direction": [0, -1, 0], "Color": [1, 1, 0], "Intensity": 5,
						"Type": "Spot", "Range": 12, "InnerAngle": 15, "OuterAngle": 25},
					"Script": {"Source": "Game.lua", "Properties": {"speed": 0.5, "title": "Orb", "active": true}},
					"Audio": {"Source": "Test.wav", "Loop": true, "PlayOnStart": true, "Volume": 0.25,
						"Spatial": true, "MinDistance": 1.5, "MaxDistance": 10}
				},
				{"ID": 10, "Parent": 0, "Name": "Only transform",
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
			{ "/Environment/Bloom", -1 }, { "/Environment/BloomThreshold", -1 },
			{ "/Environment/FogColor", { -1, 0, 0 } }, { "/Environment/FogDensity", -1 },
			{ "/Environment/ShadowSoftness", 0.25 },
			{ "/Entities/0/Light/Type", "Disk" }, { "/Entities/0/Light/Type", 1 },
			{ "/Entities/0/Light/Range", 0 }, { "/Entities/0/Light/InnerAngle", 30 },
			{ "/Entities/0/Light/InnerAngle", -1 }, { "/Entities/0/Light/OuterAngle", 91 },
			{ "/Entities", Json::object() }, { "/Entities/1", valid.at("Entities").at(0) },
			{ "/Entities/0/ID", 0 }, { "/Entities/0/ID", -1 }, { "/Entities/0/ID", 1.5 },
			{ "/Entities/0/ID", UINT32_MAX }, { "/Entities/0/ID", 1ull << 40 }, { "/Entities/0/Name", "" },
			{ "/Entities/0/Transform/Scale", { 1, 0, 1 } }, { "/Entities/0/Transform/Position", { 1, 2 } },
			{ "/Entities/0/Mesh/Color", { -1, 0, 0 } }, { "/Entities/0/Mesh/Roughness", 2 },
			{ "/Entities/0/Mesh/Colour", { 1, 1, 1 } }, { "/Entities/0/Mesh/Source", "" },
			{ "/Entities/0/Mesh/AnimationSpeed", "fast" }, { "/Entities/0/Mesh/AnimationTime", false },
			{ "/Entities/0/Mesh/AnimationLoop", 2 }, { "/Entities/0/Mesh/Animation", std::string("a\0b", 3) },
			{ "/Entities/0/Camera/Target", { 0, 0, 0 } }, { "/Entities/0/Light/Direction", { 0, 0, 0 } },
			{ "/Entities/0/RigidBody/Mass", 0 }, { "/Entities/0/RigidBody/Restitution", -1 },
			{ "/Entities/0/RigidBody/Friction", -0.5 }, { "/Entities/0/Script/Source", "" },
			{ "/Entities/0/RigidBody/AngularVelocity", { 1, 2 } }, { "/Entities/0/RigidBody/Trigger", 1 },
			{ "/Entities/0/Script", { { "Source", "test.lua" }, { "Properties", 0 } } },
			{ "/Entities/0/Script", { { "Source", "test.lua" }, { "Properties", { { "bad key", 1 } } } } },
			{ "/Entities/0/Script", { { "Source", "test.lua" }, { "Properties", { { "key", nullptr } } } } },
			{ "/Entities/0/Audio", { { "Source", "a.wav" }, { "MinDistance", 0 } } },
			{ "/Entities/0/Audio", { { "Source", "a.wav" }, { "MaxDistance", 1 } } },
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
		first.Camera->MinAspect = 1.75f;
		Expect(ViewCamera::FromScene(Deserialize(Serialize(defaults))).MinAspect == 1.75f, "Lost minimum aspect");
		first.Camera->MinAspect = -1;
		Reject([&] { defaults.Validate(); }, "negative minimum aspect");
		first.Camera->MinAspect = 0;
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
		Hierarchy(scratch.Path);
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
