#pragma once

#include "Scene/Scene.h"

#include <memory>
#include <set>

struct lua_State;

namespace Strata
{
	class AudioSystem;
	class PhysicsWorld;

	struct ScriptContext
	{
		Scene& World;
		std::filesystem::path Root;
		AudioSystem& Audio;
		PhysicsWorld& Physics;
		std::set<int> Held;
		std::set<int> Pressed;
		bool Connected = false;
		std::map<EntityID, bool> SoundChanges;
		bool PhysicsPaused = false;
	};

	class ScriptInstance
	{
	public:
		ScriptInstance(ScriptContext& context, const std::string& source, EntityID id, uint32_t seed);
		// Lua's allocator stores the address of m_Bytes.
		ScriptInstance(const ScriptInstance&) = delete;
		ScriptInstance& operator=(const ScriptInstance&) = delete;
		void Invoke(EntityID self, float timestep);
		const std::string& GetSource() const { return m_Source; }

	private:
		void Check(int status);

		std::string m_Source;
		size_t m_Bytes = 0;
		std::unique_ptr<lua_State, void (*)(lua_State*)> m_State;
	};
}
