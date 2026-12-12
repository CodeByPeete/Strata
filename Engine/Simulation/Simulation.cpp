#include "Simulation/Simulation.h"

#include "Simulation/AudioSystem.h"
#include "Simulation/PhysicsWorld.h"
#include "Simulation/ScriptInstance.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace Strata
{
	namespace
	{
		constexpr int TickRate = 60;
		constexpr double FixedStep = 1.0 / TickRate;
	}

	struct Simulation::State
	{
		AudioSystem Audio;
		PhysicsWorld Physics;
		ScriptContext Context;
		std::map<EntityID, ScriptInstance> Scripts;
		double Elapsed = 0.0;
		bool Paused = false;
		enum class Phase { Ready, Running, Failed };
		Phase Status = Phase::Ready;

		State(Scene& scene, const std::filesystem::path& root, bool enableAudio)
			: Audio(root, enableAudio), Context{ scene, root, Audio, Physics, {}, {} }
		{
		}

		void RunScripts(float timestep)
		{
			// A callback may delete itself, replace another script or spawn a new
			// entity. The snapshot fixes the roster and order for this tick.
			auto& scene = Context.World;
			std::vector<EntityID> roster;
			for (const auto& [id, entity] : scene.Entities)
			{
				if (entity.Script)
					roster.push_back(id);
			}

			for (EntityID id : roster)
			{
				auto* entity = scene.Find(id);
				if (!entity || !entity->Script)
					continue;

				auto script = Scripts.find(id);
				if (script != Scripts.end() && script->second.GetSource() != entity->Script->Source)
					Scripts.erase(script);
				auto [it, added] = Scripts.try_emplace(id, Context, entity->Script->Source);
				// Loading a chunk can itself mutate the scene before on_create.
				auto active = [&]
				{
					const auto* current = scene.Find(id);
					return current && current->Script && current->Script->Source == it->second.GetSource();
				};
				if (added && active())
					it->second.Invoke(id, 0.0f);
				if (timestep > 0.0f && active())
					it->second.Invoke(id, timestep);
			}

			std::erase_if(Scripts, [&](const auto& pair)
			{
				auto* entity = scene.Find(pair.first);
				return !entity || !entity->Script || entity->Script->Source != pair.second.GetSource();
			});
		}
	};

	Simulation::Simulation(Scene& scene, const std::filesystem::path& projectRoot, bool enableAudio)
		: m_State(std::make_unique<State>(scene, projectRoot, enableAudio))
	{
	}

	Simulation::~Simulation() = default;

	void Simulation::Start()
	{
		auto& state = *m_State;
		if (state.Status != State::Phase::Ready)
			throw std::logic_error("Simulation has already started");

		// Failed callbacks can leave a partially changed world. Do not retry
		// initialization with stale script instances or replay failed ticks.
		state.Status = State::Phase::Failed;
		state.Context.World.Validate();
		state.Audio.Sync(state.Context.World);
		state.RunScripts(0.0f);
		state.Audio.Sync(state.Context.World);
		state.Status = State::Phase::Running;
	}

	void Simulation::SetPaused(bool paused)
	{
		if (m_State->Paused == paused)
			return;
		m_State->Audio.SetPaused(paused);
		m_State->Paused = paused;
		m_State->Context.Pressed.clear();
	}

	void Simulation::SetKey(int glfwKey, bool down)
	{
		if (glfwKey < GLFW_KEY_SPACE || glfwKey > GLFW_KEY_LAST)
			return;
		auto& context = m_State->Context;
		if (!down)
			context.Held.erase(glfwKey);
		else if (context.Held.insert(glfwKey).second && !m_State->Paused)
			context.Pressed.insert(glfwKey);
	}

	void Simulation::Update(float deltaSeconds)
	{
		auto& state = *m_State;
		if (state.Status == State::Phase::Ready)
			throw std::logic_error("Call Start before Update");
		if (state.Status == State::Phase::Failed)
			throw std::logic_error("Create a new simulation after a failed session");
		if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0f)
			throw std::invalid_argument("Invalid simulation timestep");

		if (state.Paused)
			return;

		// Cap the debt after a debugger stop or window drag.
		state.Elapsed += std::min<double>(deltaSeconds, 0.25);
		while (state.Elapsed >= FixedStep)
		{
			state.Status = State::Phase::Failed;
			state.Elapsed -= FixedStep;
			state.RunScripts(static_cast<float>(FixedStep));
			state.Context.Pressed.clear();
			state.Physics.Step(state.Context.World, static_cast<float>(FixedStep));
			state.Audio.Sync(state.Context.World);
			state.Audio.MixOffline(48000 / TickRate);
			state.Status = State::Phase::Running;
		}
	}
}
