#pragma once

#include <filesystem>
#include <memory>

namespace nvrhi
{
	class IDevice;
	class ICommandList;
	class ITexture;
}

namespace Strata
{
	struct HudCanvas;

	class HudRenderer
	{
	public:
		HudRenderer();
		~HudRenderer();
		void Prepare(nvrhi::IDevice* device, nvrhi::ITexture* output, const HudCanvas& canvas,
			const std::filesystem::path& shaderDirectory);
		void Draw(nvrhi::ICommandList* commands, const HudCanvas& canvas);

	private:
		struct Data;
		std::unique_ptr<Data> m_Data;
	};
}
