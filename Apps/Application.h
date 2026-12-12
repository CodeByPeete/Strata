#pragma once

#include "Scene/Scene.h"
#include "Network/Session.h"

namespace Strata
{
	struct Project
	{
		std::filesystem::path Bin, Root, ScenePath, Examples;
		bool Audio = true;
		int Frames = 0;
		uint32_t Seed = 1;
		uint32_t Width = 1440, Height = 900;
		Network::Config Multiplayer;
	};

	void LoadScene(Project& project, Scene& scene, std::string sceneName = {});
	void ValidateAssets(const Project& project, const Scene& scene);
	void Export(const Project& project, const Scene& scene, const std::filesystem::path& destination);
	int RunWindow(const Project& project, Scene& scene);
}
