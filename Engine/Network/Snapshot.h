#pragma once

#include "Scene/Scene.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace Strata::Network
{
	inline constexpr size_t MaxPacketSize = 128 * 1024;

	// Each delta has the same baseline. Losing one packet cannot invalidate
	// later snapshots. Clip IDs resolve exclusively against local game files.
	class SnapshotCodec
	{
	public:
		SnapshotCodec(const Scene& initial, const std::filesystem::path& projectRoot);
		uint32_t Signature() const { return m_Signature; }
		std::vector<uint8_t> Encode(const Scene& frame) const;
		Scene Decode(std::span<const uint8_t> bytes) const;

		const Scene Initial;

	private:
		std::map<std::string, std::vector<std::string>> m_Clips;
		uint32_t m_Signature = 2166136261u;
	};
}
