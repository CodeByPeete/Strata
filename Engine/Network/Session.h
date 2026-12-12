#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace Strata
{
	struct Scene;
	class Simulation;

	namespace Network
	{
		enum class Mode { Offline, Host, Join };

		struct Config
		{
			Mode Role = Mode::Offline;
			std::string Address;
			uint16_t Port = 0;
		};

		Config ParseEndpoint(Mode role, std::string_view endpoint);

		// Host controls simulation. A guest only renders snapshots and sends arrows.
		// Construct after Simulation::Start. Both scene and simulation must outlive us.
		class Session
		{
		public:
			Session(const Config& config, Scene& scene, Simulation& simulation, const std::filesystem::path& projectRoot);
			~Session();

			void SetKey(int key, bool down);
			void Update(float deltaSeconds);
			bool Connected() const;
			uint16_t Port() const;

		private:
			struct State;
			std::unique_ptr<State> m_State;
		};
	}
}
