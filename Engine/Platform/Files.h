#pragma once

#include <filesystem>
#include <fstream>
#include <random>
#include <span>

namespace Strata
{
	// Commit the complete file with a same-directory rename. A failed write must
	// leave the last known-good scene or screenshot untouched.
	template<typename Writer>
	void WriteAtomicStream(const std::filesystem::path& path, Writer write)
	{
		namespace fs = std::filesystem;
		if (fs::is_symlink(path) || (fs::exists(path) && !fs::is_regular_file(path)))
			throw std::runtime_error("Expected regular output file: " + path.string());
		auto temporary = path;
		temporary += ".tmp-" + std::to_string(std::random_device{}());
		try
		{
			std::ofstream stream;
			stream.exceptions(std::ios::badbit | std::ios::failbit);
			stream.open(temporary, std::ios::binary);
			write(stream);
			stream.close();
			fs::rename(temporary, path);
		}
		catch (...)
		{
			std::error_code ignored;
			fs::remove(temporary, ignored);
			throw;
		}
	}

	inline void WriteAtomic(const std::filesystem::path& path, std::span<const char> bytes)
	{
		WriteAtomicStream(path, [&](std::ostream& stream)
		{
			stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		});
	}
}
