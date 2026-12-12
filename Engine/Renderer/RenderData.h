#pragma once

#include "Assets/Model.h"
#include "Scene/Scene.h"

#include <array>

namespace Strata::Rendering
{
	inline constexpr uint32_t ShadowResolution = 2048;
	inline constexpr uint32_t SpecularLevels = 6;

	struct DirectionalLight
	{
		glm::vec4 Direction{};
		glm::vec4 Radiance{};
	};

	// GPU layout shared with Shaders/Frame.glsl.
	struct alignas(16) FrameData
	{
		glm::mat4 ViewProjection{ 1.0f };
		glm::mat4 InverseViewProjection{ 1.0f };
		glm::mat4 LightViewProjection{ 1.0f };
		glm::vec4 Eye{};
		glm::vec4 Background{};
		glm::vec4 Environment{};
		glm::ivec4 Options{};
		std::array<DirectionalLight, 8> Lights{};
	};

	static_assert(sizeof(FrameData) == 512);

	FrameData BuildFrame(const Scene& scene, const ViewCamera& camera, uint32_t width, uint32_t height);
	Image NextMip(const Image& image, bool sRGB);
}
