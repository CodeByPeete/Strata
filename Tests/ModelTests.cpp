#include "Assets/Model.h"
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

		auto mask = Triangle();
		mask["materials"][0]["alphaMode"] = "MASK";
		mask["materials"][0]["alphaCutoff"] = 0.125;
		Check(load(mask).Primitives[0].AlphaCutoff == 0.125f && mesh.AlphaCutoff < 0, "Alpha handling");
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
		rejectField("/materials/0/alphaMode", "BLEND");
		rejectField("/buffers/1/uri", "data:application/octet-stream;base64,AAABAAkA");
		rejectField("/bufferViews/0/byteLength", 24);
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
