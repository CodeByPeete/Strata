#pragma once

#include "Scene/Scene.h"

#include <string_view>

struct lua_State;

namespace Strata
{
	// The Lua binding passes the component name separately. Argument three is
	// the patch when setting a component. Nil removes an optional component.
	int ReadComponent(lua_State* state, Entity& entity, std::string_view name);
	Entity PatchComponent(lua_State* state, Entity changed, std::string_view name);
	glm::vec3 ReadVector(lua_State* state, int index);
	void PushVector(lua_State* state, const glm::vec3& value);
}
