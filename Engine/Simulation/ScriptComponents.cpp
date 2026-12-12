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

		void Read(lua_State* state, double& value)
		{
			luaL_checktype(state, -1, LUA_TNUMBER);
			value = lua_tonumber(state, -1);
			if (!std::isfinite(value))
				luaL_error(state, "Expected a finite number");
		}

		void Read(lua_State* state, LightType& value)
		{
			luaL_checktype(state, -1, LUA_TSTRING);
			value = ParseLightType({ lua_tostring(state, -1), lua_rawlen(state, -1) });
		}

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

		void Read(lua_State* state, ScriptProperties& properties)
		{
			luaL_checktype(state, -1, LUA_TTABLE);
			lua_pushnil(state);
			while (lua_next(state, -2))
			{
				luaL_checktype(state, -2, LUA_TSTRING);
				std::string key(lua_tostring(state, -2), lua_rawlen(state, -2));
				ScriptProperty value;
				switch (lua_type(state, -1))
				{
					case LUA_TNUMBER: value = lua_tonumber(state, -1); break;
					case LUA_TBOOLEAN: value = lua_toboolean(state, -1) != 0; break;
					case LUA_TSTRING: value = std::string(lua_tostring(state, -1), lua_rawlen(state, -1)); break;
					default: throw std::runtime_error("Expected a number, boolean or string in script property '" + key + "'");
				}
				auto current = properties.find(key);
				if (current != properties.end() && current->second.index() != value.index())
					throw std::runtime_error("Type mismatch for script property '" + key + "'");
				properties.insert_or_assign(key, std::move(value));
				if (properties.size() > ScriptComponent::MaxProperties)
					throw std::runtime_error("Too many script properties");
				lua_pop(state, 1);
			}
		}

		void Push(lua_State* state, double value) { lua_pushnumber(state, value); }
		void Push(lua_State* state, LightType value) { lua_pushstring(state, LightTypeName(value)); }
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

		void Push(lua_State* state, const ScriptProperties& properties)
		{
			lua_createtable(state, 0, static_cast<int>(properties.size()));
			for (const auto& [key, property] : properties)
			{
				std::visit([&](const auto& value) { Push(state, value); }, property);
				lua_setfield(state, -2, key.c_str());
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
				field("animation", entity.Mesh->Animation);
				field("animation_time", entity.Mesh->AnimationTime);
				field("animation_speed", entity.Mesh->AnimationSpeed);
				field("animation_loop", entity.Mesh->AnimationLoop);
			}
			else if (name == "camera")
			{
				if (!field.Visit(entity.Camera))
					return false;
				field("target", entity.Camera->Target);
				field("fov", entity.Camera->FOV);
				field("min_aspect", entity.Camera->MinAspect);
				field("primary", entity.Camera->Primary);
			}
			else if (name == "light")
			{
				if (!field.Visit(entity.Light))
					return false;
				field("color", entity.Light->Color);
				field("intensity", entity.Light->Intensity);
				field("direction", entity.Light->Direction);
				field("type", entity.Light->Type);
				field("range", entity.Light->Range);
				field("inner_angle", entity.Light->InnerAngle);
				field("outer_angle", entity.Light->OuterAngle);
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
				field("angular_velocity", entity.RigidBody->AngularVelocity);
				field("gravity", entity.RigidBody->Gravity);
				field("trigger", entity.RigidBody->Trigger);
				field("lock_rotation", entity.RigidBody->LockRotation);
			}
			else if (name == "script")
			{
				if (!field.Visit(entity.Script))
					return false;
				auto source = entity.Script->Source;
				field("source", entity.Script->Source);
				if (source != entity.Script->Source)
					entity.Script->Properties.clear();
				field("properties", entity.Script->Properties);
			}
			else if (name == "audio")
			{
				if (!field.Visit(entity.Audio))
					return false;
				field("source", entity.Audio->Source);
				field("volume", entity.Audio->Volume);
				field("loop", entity.Audio->Loop);
				field("play_on_start", entity.Audio->PlayOnStart);
				field("spatial", entity.Audio->Spatial);
				field("min_distance", entity.Audio->MinDistance);
				field("max_distance", entity.Audio->MaxDistance);
			}
			else
				throw std::runtime_error("Unknown component: " + std::string(name));
			return true;
		}
	}

	glm::vec3 ReadVector(lua_State* state, int index)
	{
		lua_pushvalue(state, index);
		glm::vec3 result;
		Read(state, result);
		lua_pop(state, 1);
		return result;
	}

	void PushVector(lua_State* state, const glm::vec3& value)
	{
		Push(state, value);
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
