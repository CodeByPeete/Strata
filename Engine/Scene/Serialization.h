#pragma once

#include "Scene.h"
#include <nlohmann/json_fwd.hpp>

namespace Strata
{
	nlohmann::json Serialize(const Scene& scene);
	nlohmann::json Serialize(const Entity& entity);
	Scene Deserialize(const nlohmann::json& data);
}
