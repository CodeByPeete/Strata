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
	};

	class ScriptInstance
	{
	public:
		ScriptInstance(ScriptContext& context, const std::string& source);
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
