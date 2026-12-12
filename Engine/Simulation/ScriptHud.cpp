#include "Simulation/ScriptHud.h"
#include "Simulation/ScriptInstance.h"

#include <lauxlib.h>

#include <cmath>
#include <string_view>

namespace Strata
{
	namespace
	{
		float Number(lua_State* state, int index, float low = -16384.0f, float high = 16384.0f)
		{
			luaL_checktype(state, index, LUA_TNUMBER);
			double value = lua_tonumber(state, index);
			if (!std::isfinite(value) || value < low || value > high)
				luaL_error(state, "HUD number out of range");
			return static_cast<float>(value);
		}

		glm::vec2 Position(lua_State* state, int index)
		{
			return { Number(state, index), Number(state, index + 1) };
		}

		glm::vec4 Color(lua_State* state, int index)
		{
			luaL_checktype(state, index, LUA_TTABLE);
			size_t count = lua_rawlen(state, index);
			if (count < 3 || count > 4)
				luaL_error(state, "Expected RGB or RGBA color");
			glm::vec4 color(1.0f);
			for (int i = 0; i < static_cast<int>(count); ++i)
			{
				lua_rawgeti(state, index, i + 1);
				color[i] = Number(state, -1, 0, 1);
				lua_pop(state, 1);
			}
			return color;
		}

		int Submit(lua_State* state, ScriptContext& context, HudCommand command)
		{
			auto& canvas = context.World.Hud;
			if (canvas.Commands.size() >= 2048 || canvas.TextBytes + command.Text.size() > 16384)
				return luaL_error(state, "HUD draw budget exceeded");
			canvas.TextBytes += command.Text.size();
			canvas.Commands.push_back(std::move(command));
			return 0;
		}
	}

	int DrawText(lua_State* state, ScriptContext& context)
	{
		HudCommand command{ HudShape::Text };
		command.Position = Position(state, 1);
		command.Radius = Number(state, 3, 1, 512);
		luaL_checktype(state, 4, LUA_TSTRING);
		command.Color = Color(state, 5);
		std::string_view align = luaL_optstring(state, 6, "left");
		if (align == "center")
			command.Align = TextAlign::Center;
		else if (align == "right")
			command.Align = TextAlign::Right;
		else if (align != "left")
			return luaL_error(state, "Expected left, center or right text alignment");
		if (lua_rawlen(state, 4) > 16384)
			return luaL_error(state, "HUD text exceeds 16384 bytes");
		command.Text.assign(lua_tostring(state, 4), lua_rawlen(state, 4));
		return Submit(state, context, std::move(command));
	}

	int DrawRectangle(lua_State* state, ScriptContext& context)
	{
		HudCommand command{ HudShape::Rectangle };
		command.Position = Position(state, 1);
		command.Size = { Number(state, 3, 0), Number(state, 4, 0) };
		command.Color = Color(state, 5);
		if (!lua_isnoneornil(state, 6))
			command.Radius = Number(state, 6, 0);
		return Submit(state, context, std::move(command));
	}

	int DrawCircle(lua_State* state, ScriptContext& context)
	{
		HudCommand command{ HudShape::Circle };
		command.Position = Position(state, 1);
		command.Radius = Number(state, 3, 0);
		command.Color = Color(state, 4);
		return Submit(state, context, std::move(command));
	}

	int DrawLine(lua_State* state, ScriptContext& context)
	{
		HudCommand command{ HudShape::Line };
		command.Position = Position(state, 1);
		command.Size = Position(state, 3);
		command.Radius = Number(state, 5, 0);
		command.Color = Color(state, 6);
		return Submit(state, context, std::move(command));
	}
}
