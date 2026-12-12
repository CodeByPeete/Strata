#pragma once

#include "Platform/Graphics.h"

#include <cstring>
#include <stdexcept>

namespace Strata::Test
{
	using Pixels = std::vector<uint8_t>;

	inline void Check(bool condition, const char* message)
	{
		if (!condition)
			throw std::runtime_error(message);
	}

	inline Pixels Readback(Graphics& graphics, nvrhi::ITexture* texture)
	{
		const auto& desc = texture->getDesc();
		auto& device = graphics.RHI;
		auto staging = device->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
		auto commands = device->createCommandList();
		Check(staging && commands, "Staging allocation failed");
		commands->open();
		commands->copyTexture(staging, {}, texture, {});
		commands->close();
		device->executeCommandList(commands);
		graphics.Wait();

		const size_t rowSize = size_t(desc.width) * 4;
		Pixels pixels(rowSize * desc.height);
		size_t pitch;
		auto source = static_cast<uint8_t*>(device->mapStagingTexture(staging, {}, nvrhi::CpuAccessMode::Read, &pitch));
		Check(source && pitch >= rowSize, "Invalid staging map");
		for (uint32_t y = 0; y < desc.height; ++y)
			std::memcpy(&pixels[y * rowSize], source + y * pitch, rowSize);
		device->unmapStagingTexture(staging);
		for (size_t i = 3; i < pixels.size(); i += 4)
			Check(pixels[i] == 255, "Output alpha must be opaque");
		return pixels;
	}
}
