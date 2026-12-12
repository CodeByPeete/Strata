#include "Simulation/Simulation.h"

#include "Simulation/AudioSystem.h"
#include "Simulation/PhysicsWorld.h"
#include "Simulation/ScriptInstance.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace Strata
{
	namespace
	{
		constexpr double FixedStep = 1.0 / Simulation::TickRate;
	}

	struct Simulation::State
	{
		AudioSystem Audio;
		std::array<float, AudioFramesPerTick * 2> Samples{};
		bool HasOfflineAudio = false;
		PhysicsWorld Physics;
		ScriptContext Context;
		std::map<EntityID, ScriptInstance> Scripts;
		uint32_t Seed;
		double Elapsed = 0.0;
		bool Paused = false;
		enum class Phase { Ready, Running, Failed };
		Phase Status = Phase::Ready;

		State(Scene& scene, const std::filesystem::path& root, bool enableAudio, uint32_t seed)
			: Audio(root, enableAudio), Context{ scene, root, Audio, Physics, {}, {} }, Seed(seed)
		{
		}

		void RequireRunning() const
		{
			if (Status == Phase::Ready)
				throw std::logic_error("Call Start before Update or Step");
			if (Status == Phase::Failed)
				throw std::logic_error("Create a new simulation after a failed session");
		}

		void RunScripts(float timestep)
		{
			Context.World.Hud.Clear();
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
				auto [it, added] = Scripts.try_emplace(id, Context, entity->Script->Source, id, Seed);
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

	Simulation::Simulation(Scene& scene, const std::filesystem::path& projectRoot, bool enableAudio, uint32_t seed)
		: m_State(std::make_unique<State>(scene, projectRoot, enableAudio, seed))
	{
	}

	Simulation::~Simulation() = default;

	std::span<const float> Simulation::GetOfflineAudio() const
	{
		if (!m_State->HasOfflineAudio)
			return {};
		return m_State->Samples;
	}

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

	void Simulation::SetRemoteConnected(bool connected)
	{
		auto& context = m_State->Context;
		for (int key : { GLFW_KEY_LEFT, GLFW_KEY_RIGHT, GLFW_KEY_UP, GLFW_KEY_DOWN })
		{
			context.Held.erase(key);
			context.Pressed.erase(key);
		}
		context.Connected = connected;
		context.SoundChanges.clear();
	}

	std::map<uint32_t, bool> Simulation::TakeSoundChanges()
	{
		std::map<uint32_t, bool> changes;
		changes.swap(m_State->Context.SoundChanges);
		return changes;
	}

	void Simulation::SyncRemoteAudio(const std::map<uint32_t, bool>& changes)
	{
		auto& state = *m_State;
		state.RequireRunning();
		auto& world = state.Context.World;
		state.Audio.Sync(world);
		for (auto [id, play] : changes)
		{
			auto* entity = world.Find(id);
			if (!entity || !entity->Audio)
				throw std::runtime_error("Remote sound requires an existing audio source");
			if (play)
				state.Audio.Play(world, *entity);
			else
				state.Audio.Stop(id);
		}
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

	void Simulation::Step()
	{
		auto& state = *m_State;
		state.RequireRunning();
		state.Status = State::Phase::Failed;
		state.RunScripts(static_cast<float>(FixedStep));
		state.Context.Pressed.clear();
		if (!state.Context.PhysicsPaused)
			state.Physics.Step(state.Context.World, static_cast<float>(FixedStep));
		for (auto& [id, entity] : state.Context.World.Entities)
		{
			if (auto& mesh = entity.Mesh; mesh && !mesh->Animation.empty())
			{
				mesh->AnimationTime += mesh->AnimationSpeed * FixedStep;
				if (!std::isfinite(mesh->AnimationTime))
					throw std::runtime_error("Animation clock overflow on " + entity.Name);
			}
		}
		state.Audio.Sync(state.Context.World);
		state.HasOfflineAudio = state.Audio.MixOffline(state.Samples);
		state.Status = State::Phase::Running;
	}

	void Simulation::Update(float deltaSeconds)
	{
		auto& state = *m_State;
		state.RequireRunning();
		if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0f)
			throw std::invalid_argument("Invalid simulation timestep");

		if (state.Paused)
			return;

		// Cap the debt after a debugger stop or window drag.
		state.Elapsed += std::min<double>(deltaSeconds, 0.25);
		while (state.Elapsed >= FixedStep)
		{
			state.Elapsed -= FixedStep;
			Step();
		}
	}
}
