#include "Assets/Model.h"
#include "Scene/Scene.h"
#include "Simulation/Simulation.h"
#include "Renderer/SceneRenderer.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

namespace
{
	namespace fs = std::filesystem;
	using namespace Strata;
	using Json = nlohmann::json;

	struct Scratch
	{
		fs::path Path = "ModelTest-" + std::to_string(std::random_device{}());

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

	void Check(bool condition, const char* message)
	{
		if (!condition)
			throw std::runtime_error(message);
	}

	template<typename Function>
	void Reject(Function action, const char* context)
	{
		try
		{
			action();
		}
		catch (const std::runtime_error&)
		{
			return;
		}
		throw std::runtime_error(std::string("Accepted invalid input: ") + context);
	}

	void TestBuiltins(const fs::path& root)
	{
		for (const char* name : { "Cube", "Sphere", "Cylinder" })
		{
			Model model = LoadModel(root, name);
			Check(model.Primitives.size() == 1, "Expected one primitive");
			const auto& mesh = model.Primitives.front();
			Check(!mesh.Vertices.empty() && mesh.Indices.size() % 3 == 0 && !mesh.Indices.empty(),
				"Builtin must contain indexed triangles");
			glm::vec3 min(1.0f), max(-1.0f);
			for (const auto& vertex : mesh.Vertices)
			{
				min = glm::min(min, vertex.Position);
				max = glm::max(max, vertex.Position);
				Check(std::abs(glm::length(vertex.Normal) - 1.0f) < 0.0001f, "Non-unit builtin normal");
				Check(glm::all(glm::greaterThanEqual(vertex.UV, glm::vec2(0))) &&
					glm::all(glm::lessThanEqual(vertex.UV, glm::vec2(1))), "Builtin UV outside [0,1]");
			}
			Check(glm::distance(min, glm::vec3(-0.5f)) < 0.0001f && glm::distance(max, glm::vec3(0.5f)) < 0.0001f,
				"Builtin must fit its unit collider");
			for (size_t i = 0; i < mesh.Indices.size(); i += 3)
			{
				const auto& a = mesh.Vertices.at(mesh.Indices[i]);
				const auto& b = mesh.Vertices.at(mesh.Indices[i + 1]);
				const auto& c = mesh.Vertices.at(mesh.Indices[i + 2]);
				glm::vec3 normal = glm::cross(b.Position - a.Position, c.Position - a.Position);
				Check(glm::dot(normal, a.Normal) > 0.0f, "Degenerate or reversed builtin triangle");
			}
		}
	}

	// A triangular primitive, an indexed data URI, three UVs, and a one-pixel PNG.
	Json Triangle()
	{
		return Json::parse(R"({
			"asset": {"version": "2.0"},
			"buffers": [
				{"byteLength": 36, "uri": "vertices.bin"},
				{"byteLength": 6, "uri": "data:application/octet-stream;base64,AAABAAIA"},
				{"byteLength": 24, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/"}
			],
			"bufferViews": [
				{"buffer": 0, "byteLength": 36},
				{"buffer": 1, "byteLength": 6},
				{"buffer": 2, "byteLength": 24}
			],
			"accessors": [
				{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0]},
				{"bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR"},
				{"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC2"}
			],
			"images": [{"uri": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII="}],
			"textures": [{"source": 0}],
			"materials": [{
				"pbrMetallicRoughness": {
					"baseColorFactor": [0.25, 0.5, 1, 1], "baseColorTexture": {"index": 0},
					"metallicFactor": 0.75, "roughnessFactor": 0.125, "metallicRoughnessTexture": {"index": 0}
				},
				"normalTexture": {"index": 0}, "emissiveFactor": [0, 0.5, 0]
			}],
			"meshes": [{"primitives": [{"attributes": {"POSITION": 0, "TEXCOORD_0": 2}, "indices": 1, "material": 0}]}],
			"nodes": [{"translation": [5,1,0], "children": [1]}, {"mesh": 0, "scale": [-2,1,1]}],
			"scenes": [{"nodes": [0]}],
			"scene": 0
		})");
	}

	void TestAnimation(const fs::path& root)
	{
		auto tower = LoadModel(root, "Models/Lighthouse.glb");
		Check(tower.Rig.Nodes.size() == 7 && tower.Rig.Joints.size() == 5 && tower.Rig.Clips.size() == 2,
			"Pennant rig layout changed");
		const auto& flag = tower.Primitives.back();
		Check(flag.Influences.size() == flag.Vertices.size(), "Missing skin weights");
		Check(flag.Influences.at(12).Weights == glm::vec4(0.5f, 0.5f, 0, 0), "Expected two blended joints");
		AnimationPose pose;
		auto sample = [&](const char* name, float time, bool loop)
		{
			pose.Evaluate(tower.Rig, name, time, loop);
			return pose.Skin(flag.Influences.back(), flag.Vertices.back().Position);
		};
		auto rest = sample("", 0, false);
		Check(glm::distance(rest, flag.Vertices.back().Position) < 1e-5f, "Inverse bind did not restore rest pose");
		auto flutter = sample("Breeze", 0.25f, true);
		Check(glm::distance(rest, flutter) > 0.01f, "Skeletal clip did not deform geometry");
		auto duration = tower.Rig.FindClip("Breeze").Duration;
		Check(glm::distance(sample("Breeze", duration + 0.25f, true), flutter) < 1e-5f, "Animation failed to wrap");
		Check(glm::distance(sample("Breeze", 0.25f - duration, true), flutter) < 1e-5f, "Negative playhead did not wrap");
		Check(glm::distance(sample("Breeze", duration, false), sample("Breeze", 99, false)) < 1e-5f,
			"Non-looping clip failed to hold its final key");
		Reject([&] { sample("Missing", 0, true); }, "unknown clip");

		auto clouds = LoadModel(root, "Models/Clouds.glb");
		pose.Evaluate(clouds.Rig, "Drift", 2, true);
		Check(std::abs(pose.World[0][3].x - 0.21f) < 1e-5f, "Node translation not applied");
		AnimationTrack track{ 0, AnimationTrack::Target::Translation, AnimationTrack::Interpolation::Step,
			{ 1, 3 }, { glm::vec4(1), glm::vec4(2) } };
		Check(track.Sample(2).x == 1 && track.Sample(3).x == 2, "Step interpolation crossed key prematurely");
		track.Mode = AnimationTrack::Interpolation::Cubic;
		track.Samples = { {}, glm::vec4(1), glm::vec4(2), {}, glm::vec4(2), {} };
		Check(std::abs(track.Sample(2).x - 2.0f) < 1e-5f, "Hermite tangents did not scale with key duration");

		Scene scene;
		auto& mesh = scene.Create("Clouds").Mesh.emplace();
		mesh.SetSource("Models/Clouds.glb");
		mesh.Animation = "Drift";
		mesh.AnimationSpeed = -2.0f;
		Simulation simulation(scene, root, false);
		simulation.Start();
		simulation.SetPaused(true);
		simulation.Update(0.1f);
		Check(mesh.AnimationTime == 0, "Paused animation advanced");
		simulation.Step();
		Check(std::abs(mesh.AnimationTime + 2.0f / 60.0f) < 1e-6f, "Animation missed fixed step");
		mesh.AnimationTime = 86400;
		simulation.Step();
		Check(std::abs(mesh.AnimationTime - (86400 - 2.0 / 60)) < 1e-9, "Long-running animation clock drift");
		mesh.SetSource("Cube");
		Check(mesh.Animation.empty() && mesh.AnimationTime == 0 && mesh.AnimationSpeed == 1,
			"Changing mesh source retained stale animation");
	}

	void TestGLTF(const fs::path& directory)
	{
		const float positions[] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
		std::ofstream(directory / "vertices.bin", std::ios::binary)
			.write(reinterpret_cast<const char*>(positions), sizeof(positions));
		auto load = [&](const Json& data)
		{
			std::ofstream(directory / "triangle.gltf") << data;
			return LoadModel(directory, "triangle.gltf");
		};

		auto model = load(Triangle());
		const auto& mesh = model.Primitives.at(0);
		Check(mesh.Vertices.size() == 3 && mesh.Indices == std::vector<uint32_t>{ 1, 0, 2 }, "Mirrored index winding");
		Check(mesh.Vertices[1].Position == glm::vec3(3, 1, 0), "Nested glTF node transform");
		Check(mesh.Vertices[1].Normal == glm::vec3(0, 0, 1), "Generated mirrored normal");
		Check(mesh.Vertices[2].UV == glm::vec2(0, 1), "Decoded UV data");
		Check(mesh.BaseColor == glm::vec4(0.25f, 0.5f, 1, 1) && mesh.Metallic == 0.75f && mesh.Roughness == 0.125f,
			"Metallic and roughness factors");
		Check(mesh.Emission == glm::vec3(0, 0.5f, 0), "Emissive factor");
		Check(mesh.Albedo && mesh.Albedo->Width == 1 && mesh.Albedo->Height == 1 && mesh.Albedo->Pixels.size() == 4,
			"Embedded texture decode");
		Check(mesh.Albedo == mesh.NormalMap && mesh.Albedo == mesh.MetallicRoughness, "Shared texture was decoded repeatedly");

		auto tiny = Triangle();
		tiny["nodes"][0]["translation"] = { 0, 0, 0 };
		tiny["nodes"][1]["scale"] = { 0.0001, 0.0001, 0.0001 };
		auto scaled = load(tiny);
		Check(scaled.Primitives.at(0).Vertices[0].Normal.z > 0.999f, "Small area destroyed a valid normal");

		auto unbound = Triangle();
		unbound["skins"] = Json::parse(R"([{"joints":[0]}])");
		unbound["nodes"][1]["skin"] = 0;
		Reject([&] { load(unbound); }, "skinned primitive without weights");

		auto animated = Triangle();
		animated["animations"] = Json::parse(R"([{
			"samplers":[{"input":3,"output":0}],
			"channels":[{"sampler":0,"target":{"node":1,"path":"translation"}}]
		}])");
		animated["bufferViews"].push_back({ { "buffer", 0 }, { "byteLength", 12 } });
		animated["accessors"].push_back({ { "bufferView", 3 }, { "componentType", 5126 },
			{ "count", 3 }, { "type", "SCALAR" } });
		Reject([&] { load(animated); }, "non-increasing animation keys");
		animated["buffers"].push_back({ { "byteLength", 12 },
			{ "uri", "data:application/octet-stream;base64,AAAAAAAAgD8AAABA" } });
		animated["bufferViews"][3]["buffer"] = 3;
		Check(load(animated).Rig.Clips[0].Duration == 2, "Valid translation channel rejected");
		animated["nodes"][0]["rotation"] = { 0, 0, 0, 0 };
		Reject([&] { load(animated); }, "zero rest quaternion");
		animated["nodes"][0].erase("rotation");
		animated["accessors"][3]["normalized"] = true;
		Reject([&] { load(animated); }, "normalized sample time");
		animated["accessors"][3].erase("normalized");
		animated["bufferViews"][3] = { { "buffer", 0 }, { "byteLength", 12 }, { "byteOffset", 1 } };
		Reject([&] { load(animated); }, "misaligned animation input");
		animated["bufferViews"][3] = { { "buffer", 3 }, { "byteLength", 12 } };
		auto translations = animated["accessors"][0];
		translations["componentType"] = 5125;
		animated["accessors"].push_back(translations);
		animated["animations"][0]["samplers"][0]["output"] = 4;
		Reject([&] { load(animated); }, "unsigned integer translation channel");

		auto mask = Triangle();
		mask["materials"][0]["alphaMode"] = "MASK";
		mask["materials"][0]["alphaCutoff"] = 0.125;
		Check(load(mask).Primitives[0].AlphaCutoff == 0.125f && mesh.AlphaCutoff < 0, "Alpha handling");
		auto glass = Triangle();
		glass["materials"][0]["alphaMode"] = "BLEND";
		glass["materials"][0]["doubleSided"] = true;
		glass["materials"][0]["pbrMetallicRoughness"]["baseColorFactor"][3] = 0.25;
		auto panel = load(glass).Primitives[0];
		Check(panel.AlphaBlend && panel.DoubleSided && panel.BaseColor.a == 0.25f && !mesh.AlphaBlend,
			"Alpha blend material flags or opacity");
		auto absent = Triangle();
		absent["buffers"][1].erase("uri");
		Reject([&] { load(absent); }, "unresolved binary indices");

		auto unindexed = Triangle();
		unindexed["meshes"][0]["primitives"][0].erase("indices");
		unindexed["nodes"][1].erase("scale");
		Check(load(unindexed).Primitives[0].Indices == std::vector<uint32_t>{ 0, 1, 2 }, "Non-indexed triangle");

		// Encode the same model as a binary glTF with a four-byte aligned JSON chunk.
		auto packed = Triangle();
		packed["buffers"][0].erase("uri");
		auto json = packed.dump();
		while (json.size() % 4)
			json += ' ';
		uint32_t length = static_cast<uint32_t>(json.size());
		const uint32_t header[] = { 0x46546C67, 2, length + 28 + uint32_t(sizeof(positions)), length, 0x4E4F534A };
		const uint32_t binary[] = { sizeof(positions), 0x004E4942 };
		std::ofstream(directory / "triangle.glb", std::ios::binary)
			.write(reinterpret_cast<const char*>(header), sizeof(header)).write(json.data(), length)
			.write(reinterpret_cast<const char*>(binary), sizeof(binary))
			.write(reinterpret_cast<const char*>(positions), sizeof(positions));
		Check(LoadModel(directory, "triangle.glb").Primitives[0].Vertices[1].Position == mesh.Vertices[1].Position,
			"Binary glTF buffer");

		auto rejectField = [&](const char* path, const Json& value)
		{
			auto data = Triangle();
			data[Json::json_pointer(path)] = value;
			Reject([&] { load(data); }, path);
		};
		rejectField("/buffers/0/uri", "missing.bin");
		rejectField("/materials/0/pbrMetallicRoughness/baseColorFactor/3", 1.25);
		rejectField("/buffers/1/uri", "data:application/octet-stream;base64,AAABAAkA");
		rejectField("/bufferViews/0/byteLength", 24);
		rejectField("/bufferViews/1/byteOffset", 1);
		rejectField("/accessors/0/count", 0);
		rejectField("/accessors/0/type", "VEC2");
		rejectField("/meshes/0/primitives/0/mode", 1);
		rejectField("/images/0/uri", "data:image/png;base64,bm90LWFuLWltYWdl");
		rejectField("/materials/0/normalTexture/texCoord", 1);
		Reject([&] { load(Json{ { "asset", { { "version", "2.0" } } } }); }, "empty model");
		Reject([&] { SceneRenderer::ValidatePanorama(directory / "triangle.glb"); }, "glTF as HDRI");
	}
}

int main(int argc, char** argv)
{
	try
	{
		Check(argc == 2, "Expected project root");
		Scratch scratch;
		TestBuiltins(argv[1]);
		TestAnimation(argv[1]);
		TestGLTF(scratch.Path);
		SceneRenderer::ValidatePanorama(fs::path(argv[1]) / "Environments/Kloppenheim.hdr");
		std::cout << "Builtin model, glTF and panorama tests passed\n";
		return 0;
	}
	catch (const std::exception& error)
	{
		std::cerr << error.what() << '\n';
		return 1;
	}
}
