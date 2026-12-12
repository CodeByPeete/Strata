#include "Renderer/RenderData.h"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Strata::Rendering
{
	FrameData BuildFrame(const Scene& scene, const ViewCamera& camera, uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0)
			throw std::invalid_argument("Render dimensions must be positive");

		FrameData frame;
		float aspect = static_cast<float>(width) / static_cast<float>(height);
		glm::mat4 projection = camera.Projection(aspect);
		frame.ViewProjection = projection * camera.View();
		frame.InverseViewProjection = glm::inverse(frame.ViewProjection);
		frame.Eye = glm::vec4(camera.Position, projection[1][1] * 0.5f * static_cast<float>(height));

		const auto& environment = scene.Environment;
		frame.Background = glm::vec4(environment.Background, environment.Sky ? 1.0f : (environment.Gradient ? -1.0f : 0.0f));
		frame.Environment = { environment.Intensity, environment.Exposure, float(SpecularLevels - 1), 0.0f };
		frame.Options = { 0, 0, environment.SSAO, !environment.HDRI.empty() };

		for (const auto& [id, entity] : scene.Entities)
		{
			if (!entity.Light || entity.Light->Intensity <= 0.0f || glm::length(entity.Light->Direction) < 1e-6f)
				continue;

			const auto& light = *entity.Light;
			auto& output = frame.Lights[frame.Options.x++];
			output.Direction = glm::vec4(-glm::normalize(light.Direction), 0.0f);
			output.Radiance = glm::vec4(light.Color * light.Intensity, 0.0f);
			if (frame.Options.x == static_cast<int>(frame.Lights.size()))
				break;
		}

		if (environment.Shadows && frame.Options.x > 0)
		{
			// Center one directional map on the camera focus. Quantize the focus in the
			// light basis so translating the editor camera doesn't make shadows crawl.
			glm::vec3 toLight(frame.Lights.front().Direction);
			glm::vec3 up = std::abs(toLight.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
			glm::mat4 view = glm::lookAtRH(toLight, glm::vec3(0.0f), up);
			float distance = glm::distance(camera.Position, camera.Target);
			float radius = std::max(8.0f, std::ceil(1.3f * distance * std::max(aspect, 1.0f) / projection[1][1]));
			float texel = (2.0f * radius) / ShadowResolution;
			glm::vec3 focus(view * glm::vec4(camera.Target, 1.0f));
			view[3] -= glm::vec4(std::round(focus.x / texel) * texel,
				std::round(focus.y / texel) * texel, focus.z + radius * 4.0f, 0.0f);
			frame.LightViewProjection = glm::orthoRH_ZO(-radius, radius, -radius, radius, 0.0f, radius * 8.0f) * view;
			frame.Environment.w = texel;
			frame.Options.y = 1;
		}

		return frame;
	}

	static float Decode(uint8_t value)
	{
		float x = float(value) / 255.0f;
		return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f);
	}

	static float Encode(float x)
	{
		return x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;
	}

	Image NextMip(const Image& image, bool sRGB)
	{
		if (image.Width < 1 || image.Height < 1 || image.Pixels.size() != size_t(image.Width) * image.Height * 4)
			throw std::invalid_argument("Expected nonempty RGBA8 image data");

		static const auto linear = []
		{
			std::array<float, 256> values{};
			for (size_t i = 0; i < values.size(); ++i)
				values[i] = Decode(static_cast<uint8_t>(i));
			return values;
		}();

		Image mip;
		mip.Width = std::max(image.Width / 2, 1);
		mip.Height = std::max(image.Height / 2, 1);
		mip.Pixels.resize(size_t(mip.Width) * mip.Height * 4);
		for (int y = 0; y < mip.Height; ++y)
		{
			for (int x = 0; x < mip.Width; ++x)
			{
				// Include the trailing texel on odd dimensions. Filter only RGB through
				// the sRGB transfer, as alpha and material maps already store linear data.
				int endX = (x + 1 == mip.Width) ? image.Width : 2 * x + 2;
				int endY = (y + 1 == mip.Height) ? image.Height : 2 * y + 2;
				float sum[4]{};
				for (int sy = 2 * y; sy < endY; ++sy)
				{
					for (int sx = 2 * x; sx < endX; ++sx)
					{
						const uint8_t* src = image.Pixels.data() + (size_t(sy) * image.Width + sx) * 4;
						for (int c = 0; c < 4; ++c)
							sum[c] += sRGB && c < 3 ? linear[src[c]] : float(src[c]) / 255.0f;
					}
				}

				for (int c = 0; c < 4; ++c)
				{
					float value = sum[c] / float((endX - 2 * x) * (endY - 2 * y));
					if (sRGB && c < 3)
						value = Encode(value);
					mip.Pixels[(size_t(y) * mip.Width + x) * 4 + c] = static_cast<uint8_t>(std::lround(255.0f * value));
				}
			}
		}
		return mip;
	}
}
