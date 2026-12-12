#include "Simulation/WaveRecorder.h"
#include "Simulation/Simulation.h"
#include "Platform/Files.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace Strata
{
	namespace
	{
		constexpr uint32_t BytesPerFrame = 4;
		constexpr uint32_t BytesPerTick = Simulation::AudioFramesPerTick * BytesPerFrame;

		void WriteHeader(std::ostream& output, uint32_t size)
		{
			auto littleEndian = [&](uint32_t value, int bytes)
			{
				for (int i = 0; i < bytes; ++i)
					output.put(static_cast<char>((value >> (8 * i)) & 0xff));
			};
			output.write("RIFF", 4);
			littleEndian(36 + size, 4);
			output.write("WAVEfmt ", 8);
			littleEndian(16, 4);
			littleEndian(1, 2); // PCM
			littleEndian(2, 2);
			littleEndian(Simulation::SampleRate, 4);
			littleEndian(Simulation::SampleRate * BytesPerFrame, 4);
			littleEndian(BytesPerFrame, 2);
			littleEndian(16, 2);
			output.write("data", 4);
			littleEndian(size, 4);
		}

		void WriteTick(std::ostream& output, std::span<const float> samples)
		{
			if (samples.size() != Simulation::AudioFramesPerTick * 2)
				throw std::runtime_error("Expected one complete tick of stereo audio");
			std::array<char, BytesPerTick> pcm;
			for (size_t i = 0; i < samples.size(); ++i)
			{
				if (!std::isfinite(samples[i]))
					throw std::runtime_error("Non-finite audio sample");
				auto value = static_cast<uint16_t>(std::lround(32767 * std::clamp(samples[i], -1.0f, 1.0f)));
				pcm[2 * i] = static_cast<char>(value & 0xff);
				pcm[2 * i + 1] = static_cast<char>(value >> 8);
			}
			output.write(pcm.data(), pcm.size());
		}
	}

	void RecordWave(const std::filesystem::path& path, int ticks, const AudioTick& advance)
	{
		if (path.extension() != ".wav")
			throw std::runtime_error("--audio-out requires a .wav output path");
		if (ticks < 1 || static_cast<uint32_t>(ticks) > (UINT32_MAX - 36) / BytesPerTick)
			throw std::runtime_error("Audio capture duration exceeds RIFF/WAVE limits");

		WriteAtomicStream(path, [&](std::ostream& output)
		{
			WriteHeader(output, static_cast<uint32_t>(ticks) * BytesPerTick);
			for (int tick = 0; tick < ticks; ++tick)
				WriteTick(output, advance(tick));
		});
	}
}
