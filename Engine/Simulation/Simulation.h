#pragma once

#include <filesystem>
#include <memory>

namespace Strata
{
	struct Scene;

	// The scene must outlive this session. Play a copy to preserve authored data.
	class Simulation
	{
	public:
		Simulation(Scene& scene, const std::filesystem::path& projectRoot, bool enableAudio);
		~Simulation();

		void Start();
		void Update(float deltaSeconds);
		void SetKey(int glfwKey, bool down);
		void SetPaused(bool paused);

	private:
		struct State;
		std::unique_ptr<State> m_State;
	};
}
