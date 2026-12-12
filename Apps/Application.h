#pragma once

#include "Scene/Scene.h"

namespace Strata
{
	struct Project
	{
		std::filesystem::path Bin, Root, ScenePath;
		bool Audio = true;
		int Frames = 0;
		uint32_t Width = 1440, Height = 900;
	};

	void ValidateAssets(const Project& project, const Scene& scene);
	void Export(const Project& project, const Scene& scene, const std::filesystem::path& destination);
	int RunWindow(const Project& project, Scene& scene);
}
