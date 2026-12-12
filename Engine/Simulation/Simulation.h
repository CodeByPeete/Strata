#pragma once

#include <filesystem>
#include <cstdint>
#include <map>
#include <memory>
#include <span>

namespace Strata
{
	struct Scene;

	// The scene must outlive this session. Play a copy to preserve authored data.
	class Simulation
	{
	public:
		static constexpr int TickRate = 60;
		static constexpr int SampleRate = 48000;
		static constexpr int AudioFramesPerTick = SampleRate / TickRate;

		Simulation(Scene& scene, const std::filesystem::path& projectRoot, bool enableAudio, uint32_t seed = 1);
		~Simulation();

		void Start();
		void Update(float deltaSeconds);
		// Advance exactly once, preserving pause state and the fractional time accumulator.
		void Step();
		void SetKey(int glfwKey, bool down);
		void SetRemoteConnected(bool connected);
		std::map<uint32_t, bool> TakeSoundChanges();
		void SyncRemoteAudio(const std::map<uint32_t, bool>& changes);
		void SetPaused(bool paused);
		// Interleaved stereo from the latest complete tick. Read before the next Step or Update.
		// Empty until the first tick and when a real device owns the mix.
		std::span<const float> GetOfflineAudio() const;

	private:
		struct State;
		std::unique_ptr<State> m_State;
	};
}
