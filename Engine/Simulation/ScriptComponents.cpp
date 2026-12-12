#include "Simulation/ScriptComponents.h"

#include <lauxlib.h>

#include <cmath>
#include <stdexcept>

namespace Strata
{
	namespace
	{
		float Number(lua_State* state, int index)
		{
			luaL_checktype(state, index, LUA_TNUMBER);
			float value = static_cast<float>(lua_tonumber(state, index));
			if (!std::isfinite(value))
				luaL_error(state, "Expected a finite number");
			return value;
		}

		void Read(lua_State* state, float& value) { value = Number(state, -1); }

		void Read(lua_State* state, bool& value)
		{
			luaL_checktype(state, -1, LUA_TBOOLEAN);
			value = lua_toboolean(state, -1) != 0;
		}

		void Read(lua_State* state, std::string& value)
		{
			luaL_checktype(state, -1, LUA_TSTRING);
			value.assign(lua_tostring(state, -1), lua_rawlen(state, -1));
			if (value.find('\0') != std::string::npos)
				luaL_error(state, "Unexpected null byte");
		}

		void Read(lua_State* state, glm::vec3& value)
		{
			luaL_checktype(state, -1, LUA_TTABLE);
			if (lua_rawlen(state, -1) != 3)
				luaL_error(state, "Expected three vector coordinates");
			for (int i = 0; i < 3; ++i)
			{
				lua_rawgeti(state, -1, i + 1);
				value[i] = Number(state, -1);
				lua_pop(state, 1);
			}
		}

		void Push(lua_State* state, float value) { lua_pushnumber(state, value); }
		void Push(lua_State* state, bool value) { lua_pushboolean(state, value); }
		void Push(lua_State* state, const std::string& value) { lua_pushlstring(state, value.data(), value.size()); }

		void Push(lua_State* state, const glm::vec3& value)
		{
			lua_createtable(state, 3, 0);
			for (int i = 0; i < 3; ++i)
			{
				lua_pushnumber(state, value[i]);
				lua_rawseti(state, -2, i + 1);
			}
		}

		// One field list handles both exporting a table and patching a component.
		struct Fields
		{
			lua_State* State;
			bool Patching;
			int Recognized = 0;

			template<typename T>
			void operator()(const char* name, T& value)
			{
				if (!Patching)
				{
					Push(State, value);
					lua_setfield(State, -2, name);
					return;
				}

				lua_getfield(State, 3, name);
				if (!lua_isnil(State, -1))
				{
					Read(State, value);
					++Recognized;
				}
				lua_pop(State, 1);
			}

			template<typename T>
			bool Visit(std::optional<T>& component)
			{
				if (Patching && lua_isnil(State, 3))
				{
					component.reset();
					return false;
				}
				if (Patching && !component)
					component.emplace();
				return component.has_value();
			}
		};

		bool Transfer(std::string_view name, Entity& entity, Fields& field)
		{
			if (name == "transform")
			{
				if (field.Patching && lua_isnil(field.State, 3))
					throw std::runtime_error("Cannot remove transform");
				field("position", entity.Transform.Position);
				field("rotation", entity.Transform.Rotation);
				field("scale", entity.Transform.Scale);
			}
			else if (name == "mesh")
			{
				if (!field.Visit(entity.Mesh))
					return false;
				auto source = entity.Mesh->Source;
				field("source", source);
				if (entity.Mesh->Source != source)
					entity.Mesh->SetSource(source);
				field("color", entity.Mesh->Color);
				field("metallic", entity.Mesh->Metallic);
				field("roughness", entity.Mesh->Roughness);
				field("emission", entity.Mesh->Emission);
				field("visible", entity.Mesh->Visible);
			}
			else if (name == "camera")
			{
				if (!field.Visit(entity.Camera))
					return false;
				field("target", entity.Camera->Target);
				field("fov", entity.Camera->FOV);
				field("primary", entity.Camera->Primary);
			}
			else if (name == "light")
			{
				if (!field.Visit(entity.Light))
					return false;
				field("color", entity.Light->Color);
				field("intensity", entity.Light->Intensity);
				field("direction", entity.Light->Direction);
			}
			else if (name == "body")
			{
				if (!field.Visit(entity.RigidBody))
					return false;
				field("dynamic", entity.RigidBody->Dynamic);
				field("sphere", entity.RigidBody->Sphere);
				field("mass", entity.RigidBody->Mass);
				field("friction", entity.RigidBody->Friction);
				field("restitution", entity.RigidBody->Restitution);
				field("velocity", entity.RigidBody->Velocity);
			}
			else if (name == "script")
			{
				if (!field.Visit(entity.Script))
					return false;
				field("source", entity.Script->Source);
			}
			else if (name == "audio")
			{
				if (!field.Visit(entity.Audio))
					return false;
				field("source", entity.Audio->Source);
				field("volume", entity.Audio->Volume);
				field("loop", entity.Audio->Loop);
				field("play_on_start", entity.Audio->PlayOnStart);
			}
			else
				throw std::runtime_error("Unknown component: " + std::string(name));
			return true;
		}
	}

	int ReadComponent(lua_State* state, Entity& entity, std::string_view name)
	{
		lua_newtable(state);
		Fields fields{ state, false };
		if (!Transfer(name, entity, fields))
			lua_pushnil(state);
		return 1;
	}

	Entity PatchComponent(lua_State* state, Entity changed, std::string_view name)
	{
		if (!lua_isnil(state, 3))
			luaL_checktype(state, 3, LUA_TTABLE);

		// Validate the full candidate before mutating live state, including
		// constraints on fields that weren't part of this patch.
		Fields fields{ state, true };
		if (Transfer(name, changed, fields))
		{
			lua_pushnil(state);
			while (lua_next(state, 3) != 0)
			{
				--fields.Recognized;
				lua_pop(state, 1);
			}
			if (fields.Recognized != 0)
				throw std::runtime_error("Unknown field in " + std::string(name));
		}
		ValidateEntity(changed);
		return changed;
	}
}
