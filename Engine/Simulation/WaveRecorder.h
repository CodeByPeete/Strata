#pragma once

#include <filesystem>
#include <functional>
#include <span>

namespace Strata
{
	using AudioTick = std::function<std::span<const float>(int)>;

	// Requests one stereo block per simulation tick and publishes only a complete RIFF/WAVE file.
	void RecordWave(const std::filesystem::path& path, int ticks, const AudioTick& advance);
}
