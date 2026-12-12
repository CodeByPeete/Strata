#pragma once

#include <nlohmann/json_fwd.hpp>

namespace Strata
{
	struct Project;
	struct Scene;

	int RunControl(const Project& project, Scene& scene, bool mcp);
	void CheckProject(const Project& project, const Scene& scene);
}
