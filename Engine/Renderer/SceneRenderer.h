#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

namespace nvrhi
{
	class IDevice;
	class ITexture;
}

namespace Strata
{
	struct Scene;
	struct ViewCamera;

	struct RenderStats
	{
		uint32_t VisibleInstances = 0;
		uint32_t CulledInstances = 0;
		uint32_t DrawCalls = 0;
		uint32_t ShadowDrawCalls = 0;
		uint32_t ShadowInstances = 0;
		uint32_t DirectionalLights = 0;
		uint32_t LocalLights = 0;
		uint32_t BloomLevels = 0;
		uint64_t Triangles = 0;
	};

	class SceneRenderer
	{
	public:
		SceneRenderer(nvrhi::IDevice* device, const std::filesystem::path& shaderDirectory,
			const std::filesystem::path& projectRoot);
		~SceneRenderer();

		// Submits to the graphics queue. The RGBA8_UNORM target must enable automatic
		// state tracking and returns to its initial state for presentation or readback.
		void Render(const Scene& scene, const ViewCamera& camera, nvrhi::ITexture* output);
		RenderStats GetStats() const;
		void ClearAssetCache();
		static void ValidatePanorama(const std::filesystem::path& path);

	private:
		struct Data;
		std::unique_ptr<Data> m_Data;
	};
}
