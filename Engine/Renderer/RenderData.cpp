#include "Renderer/RenderData.h"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Strata::Rendering
{
	Bounds Bounds::Transform(const glm::mat4& model) const
	{
		// |M| e is the exact world-space extent of the transformed box, including nonuniform scales.
		return { glm::vec3(model * glm::vec4(Center, 1.0f)),
			glm::abs(glm::vec3(model[0])) * Extent.x + glm::abs(glm::vec3(model[1])) * Extent.y +
			glm::abs(glm::vec3(model[2])) * Extent.z };
	}

	Frustum::Frustum(const glm::mat4& projection)
	{
		// Vulkan clips depth to [0,w]. The near plane is row 2 on its own.
		const auto rows = glm::transpose(projection);
		m_Planes = { rows[3] + rows[0], rows[3] - rows[0], rows[3] + rows[1], rows[3] - rows[1],
			rows[2], rows[3] - rows[2] };
	}

	bool Frustum::Intersects(const Bounds& bounds) const
	{
		for (const auto& plane : m_Planes)
		{
			const glm::vec3 normal(plane);
			if (glm::dot(normal, bounds.Center) + plane.w + glm::dot(glm::abs(normal), bounds.Extent) < 0)
				return false;
		}
		return true;
	}

	static void CollectLights(const Scene& scene, FrameData& frame)
	{
		Frustum frustum(frame.ViewProjection);
		for (const auto& [id, entity] : scene.Entities)
		{
			if (!entity.Light || entity.Light->Intensity <= 0.0f)
				continue;

			const auto& light = *entity.Light;
			const auto parent = scene.WorldMatrix(entity.Parent);
			auto direction = glm::mat3(parent) * light.Direction;
			if (light.Type != LightType::Point && glm::length(direction) < 1e-12f)
				continue;
			if (light.Type == LightType::Directional)
			{
				if (frame.Options.x < int(frame.Lights.size()))
				{
					auto& output = frame.Lights[frame.Options.x++];
					output.Direction = glm::vec4(-glm::normalize(direction), 0.0f);
					output.Radiance = glm::vec4(light.Color * light.Intensity, 0.0f);
				}
				continue;
			}

			const glm::vec3 center(parent * glm::vec4(entity.Transform.Position, 1));
			if (frame.Grid.x == int(frame.Locals.size()) || !frustum.Intersects({ center, glm::vec3(light.Range) }))
				continue;

			auto& output = frame.Locals[frame.Grid.x++];
			const bool spot = light.Type == LightType::Spot;
			output.Position = glm::vec4(center, light.Range);
			output.Direction = glm::vec4(spot ? glm::normalize(direction) : glm::vec3(0),
				spot ? std::cos(glm::radians(light.OuterAngle)) : -1.0f);
			output.Radiance = glm::vec4(light.Color * light.Intensity, std::cos(glm::radians(light.InnerAngle)));
		}
		frame.Grid.y = (frame.Grid.x + 31) / 32;
	}

	void BuildLightTiles(const FrameData& frame, uint32_t width, uint32_t height, std::vector<uint32_t>& masks)
	{
		if (!width || !height || frame.Grid.x < 0 || frame.Grid.x > int(LocalLightLimit) ||
			frame.Grid.y != (frame.Grid.x + 31) / 32 || frame.Grid.z != int(1 + (width - 1) / LightTileSize) ||
			frame.Grid.w != int(LightTileSize))
			throw std::invalid_argument("Invalid light grid or render dimensions");
		const auto columns = uint32_t(frame.Grid.z);
		const auto rows = 1 + (height - 1) / LightTileSize;
		const auto words = uint32_t(frame.Grid.y);
		masks.assign(size_t(columns) * rows * words, 0);
		const glm::vec2 halfExtent = glm::vec2(width, height) * 0.5f;
		for (int index = 0; index < frame.Grid.x; ++index)
		{
			const auto& position = frame.Locals[index].Position;
			const float radius = position.w;
			auto clip = frame.ViewProjection * glm::vec4(glm::vec3(position), 1.0f);
			glm::uvec2 first(0), last(columns - 1, rows - 1);

			// Project a camera-aligned cube enclosing the sphere. A sphere crossing the eye plane
			// uses all tiles. Overestimating coverage costs work but never drops a contribution.
			if (clip.w > radius)
			{
				glm::vec2 center = glm::vec2(clip.x, -clip.y) * halfExtent;
				glm::vec2 delta(radius * frame.Eye.w);
				glm::vec2 lo = glm::min((center - delta) / (clip.w - radius), (center - delta) / (clip.w + radius));
				glm::vec2 hi = glm::max((center + delta) / (clip.w - radius), (center + delta) / (clip.w + radius));
				auto tile = [&](glm::vec2 offset)
				{
					return glm::uvec2(glm::clamp((halfExtent + offset) / float(LightTileSize),
						glm::vec2(0), glm::vec2(columns - 1, rows - 1)));
				};
				if (std::isfinite(lo.x) && std::isfinite(lo.y) && std::isfinite(hi.x) && std::isfinite(hi.y))
				{
					first = tile(lo - 1.0f);
					last = tile(hi + 1.0f);
				}
			}

			for (uint32_t y = first.y; y <= last.y; ++y)
				for (uint32_t x = first.x; x <= last.x; ++x)
					masks[(size_t(y) * columns + x) * words + index / 32] |= 1u << (index % 32);
		}
	}

	static void BuildShadows(const ViewCamera& camera, float viewScale, bool cascades, FrameData& frame)
	{
		// Nested orthographic projections share a camera focus. Stabilize each projection independently
		// at its own texel pitch. Increasing the radius 3x keeps a wide transition on all four sides.
		glm::vec3 toLight(frame.Lights.front().Direction);
		glm::vec3 up = std::abs(toLight.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
		const auto basis = glm::lookAtRH(toLight, glm::vec3(0.0f), up);
		const glm::vec3 focus(basis * glm::vec4(camera.Target, 1.0f));
		float distance = glm::distance(camera.Position, camera.Target);
		float radius = std::max(8.0f, std::ceil(1.3f * distance * viewScale));
		frame.Environment.w = (2.0f * radius) / ShadowResolution;
		frame.Options.y = cascades ? int(ShadowLevels) : 1;
		for (int i = 0; i < frame.Options.y; ++i)
		{
			auto view = basis;
			float texel = (2.0f * radius) / ShadowResolution;
			view[3] -= glm::vec4(std::round(focus.x / texel) * texel,
				std::round(focus.y / texel) * texel, focus.z + radius * 4.0f, 0.0f);
			frame.LightViewProjection[i] = glm::orthoRH_ZO(-radius, radius, -radius, radius, 0.0f, radius * 8.0f) * view;
			radius *= 3.0f;
		}
	}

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
		frame.Post = { environment.Bloom, environment.BloomThreshold, environment.ShadowSoftness, 0.0f };
		frame.Fog = { environment.FogColor, environment.FogDensity };
		frame.Grid.z = int(1 + (width - 1) / LightTileSize);
		frame.Grid.w = int(LightTileSize);
		CollectLights(scene, frame);
		if (environment.Shadows && frame.Options.x > 0)
			BuildShadows(camera, std::max(aspect, 1.0f) / projection[1][1], environment.Cascades, frame);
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
