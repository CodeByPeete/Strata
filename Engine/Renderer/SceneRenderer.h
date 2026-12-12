#pragma once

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

	class SceneRenderer
	{
	public:
		SceneRenderer(nvrhi::IDevice* device, const std::filesystem::path& shaderDirectory,
			const std::filesystem::path& projectRoot);
		~SceneRenderer();

		// Submits to the graphics queue. The RGBA8_UNORM target must enable automatic
		// state tracking and returns to its initial state for presentation or readback.
		void Render(const Scene& scene, const ViewCamera& camera, nvrhi::ITexture* output);
		void ClearAssetCache();
		static void ValidatePanorama(const std::filesystem::path& path);

	private:
		struct Data;
		std::unique_ptr<Data> m_Data;
	};
}
