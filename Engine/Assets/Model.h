#pragma once

#include "Animation.h"

#include <filesystem>
#include <cstdint>
#include <string>
#include <memory>
#include <vector>

namespace Strata
{
	struct Vertex
	{
		glm::vec3 Position;
		glm::vec3 Normal;
		glm::vec2 UV;
	};

	struct Image
	{
		int Width = 0, Height = 0;
		std::vector<unsigned char> Pixels; // RGBA8
	};

	struct Primitive
	{
		std::vector<Vertex> Vertices;
		std::vector<uint32_t> Indices;
		glm::vec4 BaseColor{ 1.0f };
		float AlphaCutoff = -1.0f;
		bool AlphaBlend = false;
		bool DoubleSided = false;
		float Metallic = 1.0f;
		float Roughness = 1.0f;
		glm::vec3 Emission{ 0.0f };
		std::shared_ptr<Image> Albedo;
		std::shared_ptr<Image> MetallicRoughness;
		std::shared_ptr<Image> NormalMap;
		uint32_t Node = UINT32_MAX;
		uint32_t FirstJoint = 0;
		uint32_t JointCount = 0;
		std::vector<Influence> Influences;
	};

	struct Model
	{
		std::vector<Primitive> Primitives;
		AnimationRig Rig;
	};

	Model LoadModel(const std::filesystem::path& projectRoot, const std::string& source);
}
