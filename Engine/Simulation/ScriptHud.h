#pragma once

struct lua_State;

namespace Strata
{
	struct ScriptContext;
	int DrawText(lua_State* state, ScriptContext& context);
	int DrawRectangle(lua_State* state, ScriptContext& context);
	int DrawCircle(lua_State* state, ScriptContext& context);
	int DrawLine(lua_State* state, ScriptContext& context);
}
