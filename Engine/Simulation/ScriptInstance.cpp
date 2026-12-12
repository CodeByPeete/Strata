#include "Simulation/ScriptInstance.h"

#include "Simulation/ScriptHud.h"
#include "Simulation/AudioSystem.h"
#include "Simulation/PhysicsWorld.h"
#include "Simulation/ScriptComponents.h"

#include <lauxlib.h>
#include <lualib.h>
#include <GLFW/glfw3.h>

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace Strata
{
	namespace
	{
		constexpr size_t MaxScriptBytes = 16 * 1024 * 1024;
		constexpr int MaxInstructions = 1'000'000;

		void* Allocate(void* context, void* pointer, size_t oldSize, size_t newSize)
		{
			auto& bytes = *static_cast<size_t*>(context);
			// Lua passes a type tag instead of an old size on first allocation.
			size_t previous = pointer ? oldSize : 0;
			if (!newSize)
			{
				bytes -= previous;
				std::free(pointer);
				return nullptr;
			}
			if (newSize > MaxScriptBytes - (bytes - previous))
				return nullptr;
			auto* result = std::realloc(pointer, newSize);
			if (result)
				bytes = bytes - previous + newSize;
			return result;
		}

		void TimeLimit(lua_State* state, lua_Debug*)
		{
			luaL_error(state, "Script instruction budget exceeded");
		}

		std::string_view String(lua_State* state, int index)
		{
			luaL_checktype(state, index, LUA_TSTRING);
			std::string_view result(lua_tostring(state, index), lua_rawlen(state, index));
			if (result.empty() || result.find('\0') != std::string_view::npos)
				luaL_error(state, "Expected a non-empty string without null bytes");
			return result;
		}

		EntityID ID(lua_State* state, int index = 1)
		{
			luaL_checktype(state, index, LUA_TNUMBER);
			lua_Integer id = luaL_checkinteger(state, index);
			if (id <= 0 || id >= std::numeric_limits<EntityID>::max())
				luaL_error(state, "Invalid entity ID");
			return static_cast<EntityID>(id);
		}

		Entity& RequireEntity(lua_State* state, ScriptContext& context)
		{
			auto* entity = context.World.Find(ID(state));
			if (!entity)
				luaL_error(state, "Entity no longer exists");
			return *entity;
		}

		int Find(lua_State* state, ScriptContext& context)
		{
			auto name = String(state, 1);
			for (const auto& [id, entity] : context.World.Entities)
			{
				if (entity.Name == name)
				{
					lua_pushinteger(state, id);
					return 1;
				}
			}
			lua_pushnil(state);
			return 1;
		}

		int Entities(lua_State* state, ScriptContext& context)
		{
			lua_newtable(state);
			lua_Integer index = 1;
			for (const auto& [id, entity] : context.World.Entities)
			{
				lua_pushinteger(state, id);
				lua_rawseti(state, -2, index++);
			}
			return 1;
		}

		int Parent(lua_State* state, ScriptContext& context)
		{
			if (auto id = RequireEntity(state, context).Parent)
				lua_pushinteger(state, id);
			else
				lua_pushnil(state);
			return 1;
		}

		int Children(lua_State* state, ScriptContext& context)
		{
			auto parent = RequireEntity(state, context).ID;
			lua_newtable(state);
			lua_Integer index = 1;
			for (const auto& [id, entity] : context.World.Entities)
			{
				if (entity.Parent != parent)
					continue;
				lua_pushinteger(state, id);
				lua_rawseti(state, -2, index++);
			}
			return 1;
		}

		int Reparent(lua_State* state, ScriptContext& context)
		{
			auto id = RequireEntity(state, context).ID;
			context.World.Reparent(id, lua_isnil(state, 2) ? 0 : ID(state, 2));
			return 0;
		}

		int WorldPosition(lua_State* state, ScriptContext& context)
		{
			PushVector(state, context.World.WorldMatrix(ID(state))[3]);
			return 1;
		}

		int Duplicate(lua_State* state, ScriptContext& context)
		{
			lua_pushinteger(state, context.World.Duplicate(ID(state)).ID);
			return 1;
		}

		int Exists(lua_State* state, ScriptContext& context)
		{
			lua_pushboolean(state, context.World.Find(ID(state)) != nullptr);
			return 1;
		}

		int Create(lua_State* state, ScriptContext& context)
		{
			auto& entity = context.World.Create(std::string(String(state, 1)));
			lua_pushinteger(state, entity.ID);
			return 1;
		}

		bool CameraConflict(const Scene& scene, const Entity& entity)
		{
			if (entity.Camera && entity.Camera->Primary)
			{
				for (const auto& [id, other] : scene.Entities)
				{
					if (id != entity.ID && other.Camera && other.Camera->Primary)
						return true;
				}
			}
			return false;
		}

		int Spawn(lua_State* state, ScriptContext& context)
		{
			auto path = ResolveAsset(context.Root, std::string(String(state, 1)));
			auto& entity = context.World.Instantiate(path);
			lua_pushinteger(state, entity.ID);
			return 1;
		}

		int Destroy(lua_State* state, ScriptContext& context)
		{
			lua_pushboolean(state, context.World.Destroy(ID(state)));
			return 1;
		}

		int Get(lua_State* state, ScriptContext& context)
		{
			return ReadComponent(state, RequireEntity(state, context), String(state, 2));
		}

		int Set(lua_State* state, ScriptContext& context)
		{
			auto& entity = RequireEntity(state, context);
			auto name = String(state, 2);
			auto changed = PatchComponent(state, entity, name);
			if (name == "camera" && CameraConflict(context.World, changed))
				luaL_error(state, "Multiple primary cameras");
			entity = std::move(changed);
			return 0;
		}

		int Raycast(lua_State* state, ScriptContext& context)
		{
			auto from = ReadVector(state, 1);
			auto to = ReadVector(state, 2);
			EntityID ignore = lua_isnoneornil(state, 3) ? 0 : ID(state, 3);
			if (!lua_isnoneornil(state, 4))
				luaL_checktype(state, 4, LUA_TBOOLEAN);
			auto hit = context.Physics.Raycast(context.World, from, to, ignore, lua_toboolean(state, 4) != 0);
			if (!hit)
			{
				lua_pushnil(state);
				return 1;
			}
			lua_createtable(state, 0, 4);
			lua_pushinteger(state, hit->ID);
			lua_setfield(state, -2, "id");
			lua_pushnumber(state, hit->Fraction);
			lua_setfield(state, -2, "fraction");
			PushVector(state, hit->Point);
			lua_setfield(state, -2, "point");
			PushVector(state, hit->Normal);
			lua_setfield(state, -2, "normal");
			return 1;
		}

		int Contacts(lua_State* state, ScriptContext& context)
		{
			auto& entity = RequireEntity(state, context);
			lua_newtable(state);
			if (entity.RigidBody)
			{
				lua_Integer index = 1;
				for (EntityID id : context.Physics.Contacts(context.World, entity.ID))
				{
					lua_pushinteger(state, id);
					lua_rawseti(state, -2, index++);
				}
			}
			return 1;
		}

		int Entered(lua_State* state, ScriptContext& context)
		{
			auto a = ID(state, 1);
			auto b = ID(state, 2);
			auto* first = context.World.Find(a);
			auto* second = context.World.Find(b);
			lua_pushboolean(state, first && second && first->RigidBody && second->RigidBody
				&& context.Physics.Entered(a, b));
			return 1;
		}

		int Exited(lua_State* state, ScriptContext& context)
		{
			// A recently deleted collider can still have an exit event.
			lua_pushboolean(state, context.Physics.Exited(ID(state, 1), ID(state, 2)));
			return 1;
		}

		int PausePhysics(lua_State* state, ScriptContext& context)
		{
			luaL_checktype(state, 1, LUA_TBOOLEAN);
			context.PhysicsPaused = lua_toboolean(state, 1) != 0;
			return 0;
		}

		int Impulse(lua_State* state, ScriptContext& context)
		{
			auto& body = RequireEntity(state, context).RigidBody;
			if (!body || !body->Dynamic)
				luaL_error(state, "Impulse requires a dynamic body");

			glm::vec3 velocity = body->Velocity;
			for (int axis = 0; axis < 3; ++axis)
			{
				luaL_checktype(state, axis + 2, LUA_TNUMBER);
				velocity[axis] += static_cast<float>(lua_tonumber(state, axis + 2)) / body->Mass;
				if (!std::isfinite(velocity[axis]))
					luaL_error(state, "Invalid impulse");
			}
			body->Velocity = velocity;
			return 0;
		}

		int Overlaps(lua_State* state, ScriptContext& context)
		{
			auto a = ID(state, 1);
			auto b = ID(state, 2);
			auto* first = context.World.Find(a);
			auto* second = context.World.Find(b);
			lua_pushboolean(state, first && second && first->RigidBody && second->RigidBody
				&& context.Physics.Overlaps(a, b));
			return 1;
		}

		int Play(lua_State* state, ScriptContext& context)
		{
			auto& entity = RequireEntity(state, context);
			context.Audio.Play(context.World, entity);
			if (context.Connected)
				context.SoundChanges[entity.ID] = true;
			return 0;
		}

		int Stop(lua_State* state, ScriptContext& context)
		{
			auto& entity = RequireEntity(state, context);
			context.Audio.Stop(entity.ID);
			if (context.Connected && entity.Audio)
				context.SoundChanges[entity.ID] = false;
			return 0;
		}

		int Key(lua_State* state)
		{
			if (lua_isinteger(state, 1))
			{
				auto code = lua_tointeger(state, 1);
				if (code >= GLFW_KEY_SPACE && code <= GLFW_KEY_LAST)
					return static_cast<int>(code);
			}
			else
			{
				auto key = String(state, 1);
				if (key.size() == 1 && ((key[0] >= 'A' && key[0] <= 'Z') || (key[0] >= '0' && key[0] <= '9')))
					return key.front();
				static const std::map<std::string_view, int> keys{
					{ "Left", GLFW_KEY_LEFT }, { "Right", GLFW_KEY_RIGHT }, { "Up", GLFW_KEY_UP }, { "Down", GLFW_KEY_DOWN },
					{ "Space", GLFW_KEY_SPACE }, { "Enter", GLFW_KEY_ENTER }, { "Escape", GLFW_KEY_ESCAPE },
					{ "Tab", GLFW_KEY_TAB }, { "Shift", GLFW_KEY_LEFT_SHIFT }, { "Control", GLFW_KEY_LEFT_CONTROL }
				};
				if (auto it = keys.find(key); it != keys.end())
					return it->second;
			}
			return luaL_error(state, "Unknown key");
		}

		int Down(lua_State* state, ScriptContext& context)
		{
			lua_pushboolean(state, context.Held.contains(Key(state)));
			return 1;
		}

		int Pressed(lua_State* state, ScriptContext& context)
		{
			lua_pushboolean(state, context.Pressed.contains(Key(state)));
			return 1;
		}

		int Connected(lua_State* state, ScriptContext& context)
		{
			lua_pushboolean(state, context.Connected);
			return 1;
		}

		template<int (*Func)(lua_State*, ScriptContext&)>
		int Bound(lua_State* state)
		{
			auto& context = *static_cast<ScriptContext*>(lua_touserdata(state, lua_upvalueindex(1)));
			try
			{
				return Func(state, context);
			}
			catch (const std::exception& error)
			{
				return luaL_error(state, "%s", error.what());
			}
		}

		int Print(lua_State* state)
		{
			// Stdout belongs to the machine-readable host protocol.
			int count = lua_gettop(state);
			for (int i = 1; i <= count; i++)
			{
				size_t size;
				const char* text = luaL_tolstring(state, i, &size);
				if (i > 1)
					std::fputc('\t', stderr);
				std::fwrite(text, 1, size, stderr);
				lua_pop(state, 1);
			}
			std::fputc('\n', stderr);
			return 0;
		}

		int Register(lua_State* state)
		{
			static const luaL_Reg libraries[] = {
				{ LUA_GNAME, luaopen_base }, { LUA_TABLIBNAME, luaopen_table },
				{ LUA_STRLIBNAME, luaopen_string }, { LUA_MATHLIBNAME, luaopen_math },
				{ LUA_UTF8LIBNAME, luaopen_utf8 }, { nullptr, nullptr }
			};
			for (auto* library = libraries; library->name; ++library)
			{
				luaL_requiref(state, library->name, library->func, 1);
				lua_pop(state, 1);
			}

			// Seed before even top-level chunk code runs. Each entity has its own stream.
			lua_getglobal(state, LUA_MATHLIBNAME);
			lua_getfield(state, -1, "randomseed");
			lua_pushvalue(state, 2);
			lua_pushvalue(state, 3);
			lua_call(state, 2, 0);
			lua_pop(state, 1);

			// Prevent loading files or bytecode, installing unbounded finalizers,
			// or trapping an instruction-limit error to resume a runaway loop.
			for (auto* name : { "load", "dofile", "loadfile", "pcall", "xpcall", "setmetatable", "getmetatable" })
			{
				lua_pushnil(state);
				lua_setglobal(state, name);
			}

			lua_register(state, "print", Print);

			static const luaL_Reg scene[] = {
				{ "find", Bound<Find> }, { "entities", Bound<Entities> }, { "exists", Bound<Exists> },
				{ "create", Bound<Create> }, { "spawn", Bound<Spawn> }, { "destroy", Bound<Destroy> },
				{ "parent", Bound<Parent> }, { "children", Bound<Children> }, { "reparent", Bound<Reparent> },
				{ "world_position", Bound<WorldPosition> }, { "duplicate", Bound<Duplicate> },
				{ "pause_physics", Bound<PausePhysics> },
				{ "get", Bound<Get> }, { "set", Bound<Set> }, { "impulse", Bound<Impulse> },
				{ "overlaps", Bound<Overlaps> }, { "play", Bound<Play> }, { "stop", Bound<Stop> },
				{ "contacts", Bound<Contacts> }, { "entered", Bound<Entered> }, { "exited", Bound<Exited> },
				{ "raycast", Bound<Raycast> },
				{ nullptr, nullptr }
			};
			static const luaL_Reg input[] = {
				{ "down", Bound<Down> }, { "pressed", Bound<Pressed> }, { "connected", Bound<Connected> },
				{ nullptr, nullptr }
			};
			static const luaL_Reg hud[] = {
				{ "text", Bound<DrawText> }, { "rect", Bound<DrawRectangle> },
				{ "circle", Bound<DrawCircle> }, { "line", Bound<DrawLine> }, { nullptr, nullptr }
			};
			for (auto* functions : { scene, input, hud })
			{
				lua_newtable(state);
				lua_pushvalue(state, 1);
				luaL_setfuncs(state, functions, 1);
				lua_setglobal(state, functions == scene ? "scene" : functions == hud ? "hud" : "input");
			}
			return 0;
		}

		int CallHook(lua_State* state)
		{
			bool creating = lua_tonumber(state, 2) == 0.0;
			const char* name = creating ? "on_create" : "on_update";
			if (lua_getglobal(state, name) == LUA_TNIL)
				return 0;
			if (!lua_isfunction(state, -1))
				return luaL_error(state, "%s must be a function", name);
			lua_pushvalue(state, 1);
			if (!creating)
				lua_pushvalue(state, 2);
			lua_call(state, creating ? 1 : 2, 0);
			return 0;
		}
	}

	ScriptInstance::ScriptInstance(ScriptContext& context, const std::string& source, EntityID id, uint32_t seed)
		: m_Source(source), m_State(lua_newstate(Allocate, &m_Bytes), lua_close)
	{
		auto* state = m_State.get();
		if (!state)
			throw std::runtime_error("Unable to create Lua VM for " + m_Source);
		lua_pushcfunction(state, Register);
		lua_pushlightuserdata(state, &context);
		lua_pushinteger(state, seed);
		lua_pushinteger(state, id);
		Check(lua_pcall(state, 3, 0, 0));

		auto path = ResolveAsset(context.Root, m_Source);
		std::ifstream stream(path, std::ios::binary | std::ios::ate);
		std::streamoff size = stream.tellg();
		if (size < 0 || size > static_cast<std::streamoff>(MaxScriptBytes))
			throw std::runtime_error("Cannot read script or script exceeds size limit: " + m_Source);
		std::string text(static_cast<size_t>(size), '\0');
		if (!stream.seekg(0).read(text.data(), size))
			throw std::runtime_error("Cannot read script: " + m_Source);
		Check(luaL_loadbufferx(state, text.data(), text.size(), ("@" + m_Source).c_str(), "t"));
		lua_sethook(state, TimeLimit, LUA_MASKCOUNT, MaxInstructions);
		Check(lua_pcall(state, 0, 0, 0));
	}

	void ScriptInstance::Invoke(EntityID self, float timestep)
	{
		auto* state = m_State.get();
		lua_sethook(state, TimeLimit, LUA_MASKCOUNT, MaxInstructions);
		lua_pushcfunction(state, CallHook);
		lua_pushinteger(state, self);
		lua_pushnumber(state, timestep);
		Check(lua_pcall(state, 2, 0, 0));
	}

	void ScriptInstance::Check(int status)
	{
		if (status == LUA_OK)
			return;
		auto* state = m_State.get();
		const char* error = lua_type(state, -1) == LUA_TSTRING ? lua_tostring(state, -1) : "Lua error";
		std::string message = m_Source + ": " + error;
		lua_pop(state, 1);
		throw std::runtime_error(message);
	}
}
