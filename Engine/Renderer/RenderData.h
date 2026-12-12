#pragma once

#include "Assets/Model.h"
#include "Scene/Scene.h"

#include <array>
#include <vector>

namespace Strata::Rendering
{
	inline constexpr uint32_t ShadowResolution = 2048;
	inline constexpr uint32_t SpecularLevels = 6;
	inline constexpr uint32_t ShadowLevels = 4;
	inline constexpr uint32_t LocalLightLimit = 256;
	inline constexpr uint32_t LightTileSize = 32;

	struct Bounds
	{
		glm::vec3 Center{};
		glm::vec3 Extent{};

		Bounds Transform(const glm::mat4& model) const;
	};

	class Frustum
	{
	public:
		explicit Frustum(const glm::mat4& projection);
		bool Intersects(const Bounds& bounds) const;

	private:
		std::array<glm::vec4, 6> m_Planes;
	};

	struct DirectionalLight
	{
		glm::vec4 Direction{};
		glm::vec4 Radiance{};
	};

	struct LocalLight
	{
		glm::vec4 Position{};
		glm::vec4 Direction{};
		glm::vec4 Radiance{};
	};

	// GPU layout shared with Shaders/Frame.glsl. Vulkan guarantees at least 16 KiB per uniform block.
	struct alignas(16) FrameData
	{
		glm::mat4 ViewProjection{ 1.0f };
		glm::mat4 InverseViewProjection{ 1.0f };
		std::array<glm::mat4, ShadowLevels> LightViewProjection{};
		glm::vec4 Eye{};
		glm::vec4 Background{};
		glm::vec4 Environment{};
		glm::ivec4 Options{};
		glm::vec4 Post{};
		glm::vec4 Fog{};
		glm::ivec4 Grid{};
		std::array<DirectionalLight, 8> Lights{};
		std::array<LocalLight, LocalLightLimit> Locals{};
	};

	static_assert(sizeof(FrameData) == 13040);

	FrameData BuildFrame(const Scene& scene, const ViewCamera& camera, uint32_t width, uint32_t height);
	void BuildLightTiles(const FrameData& frame, uint32_t width, uint32_t height, std::vector<uint32_t>& masks);
	Image NextMip(const Image& image, bool sRGB);
}
