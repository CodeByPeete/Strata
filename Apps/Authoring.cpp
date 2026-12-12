#include "Application.h"
#include "Assets/Model.h"
#include "Renderer/SceneRenderer.h"
#include "Simulation/Simulation.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <random>
#include <set>

namespace fs = std::filesystem;

namespace Strata
{
	void ValidateAssets(const Project& project, const Scene& scene)
	{
		scene.Validate();
		auto requireFile = [&](const std::string& path)
		{
			if (!fs::is_regular_file(ResolveAsset(project.Root, path)))
				throw std::runtime_error("Missing asset " + path);
		};
		if (!scene.Environment.HDRI.empty())
			SceneRenderer::ValidatePanorama(ResolveAsset(project.Root, scene.Environment.HDRI));
		std::map<std::string, std::set<std::string>> clips;
		for (const auto& [id, entity] : scene.Entities)
		{
			if (const auto& mesh = entity.Mesh)
			{
				auto [model, added] = clips.try_emplace(mesh->Source);
				if (added)
				{
					auto asset = LoadModel(project.Root, mesh->Source);
					for (const auto& clip : asset.Rig.Clips)
						model->second.insert(clip.Name);
				}
				if (!mesh->Animation.empty() && !model->second.contains(mesh->Animation))
					throw std::runtime_error("Missing clip '" + mesh->Animation + "' on " + mesh->Source);
			}
			if (entity.Script)
				requireFile(entity.Script->Source);
			if (entity.Audio)
				requireFile(entity.Audio->Source);
		}
	}

	static bool IsGameAsset(const fs::path& path)
	{
		static const std::set<std::string> extensions{
			".glb", ".gltf", ".bin", ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".hdr",
			".wav", ".flac", ".mp3", ".lua"
		};
		auto name = path.filename().string();
		std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
		return extensions.contains(fs::path(name).extension().string()) || name.ends_with(".prefab.json") ||
			name == "license" || name == "license.txt" || name == "credits.md" || name == "credits.txt";
	}

	void Export(const Project& project, const Scene& scene, const fs::path& destination)
	{
		ValidateAssets(project, scene);
		auto out = fs::weakly_canonical(fs::absolute(destination));
		if (out.filename().empty() && out != out.root_path())
			out = out.parent_path();
		auto relative = out.lexically_relative(project.Root);
		if (fs::exists(out) || (!relative.empty() && *relative.begin() != ".."))
			throw std::runtime_error("Choose a new export directory outside the project");

		// Copy into a sibling first. A failed export must never leave a playable
		// directory with missing shaders, stale scripts or a half-written scene.
		fs::create_directories(out.parent_path());
		auto stage = out;
		stage += ".staging-" + std::to_string(std::random_device{}());
		if (!fs::create_directory(stage))
			throw std::runtime_error("Could not stage export");
		try
		{
			const auto assets = stage / "Project";
			fs::create_directory(assets);
			for (auto it = fs::recursive_directory_iterator(project.Root); it != fs::recursive_directory_iterator(); ++it)
			{
				auto& entry = *it;
				if (entry.path().filename().string().starts_with('.') ||
					(entry.is_directory() && (entry.path().filename() == "node_modules" ||
						fs::exists(entry.path() / "CMakeCache.txt"))))
				{
					it.disable_recursion_pending();
					continue;
				}
				if (entry.is_symlink())
					throw std::runtime_error("Cannot export symlink: " + entry.path().string());
				auto target = assets / entry.path().lexically_relative(project.Root);
				if (entry.is_directory())
					fs::create_directory(target);
				else if (entry.is_regular_file() && IsGameAsset(entry.path()))
					fs::copy_file(entry.path(), target);
			}
			auto scenePath = project.ScenePath.lexically_relative(project.Root);
			scene.Save(assets / scenePath);
			std::ofstream manifest;
			manifest.exceptions(std::ios::badbit | std::ios::failbit);
			manifest.open(assets / "Game.json");
			manifest << nlohmann::json{ { "Scene", scenePath.generic_string() } }.dump(2) << '\n';
			manifest.close();

			auto staged = project;
			staged.Root = assets;
			staged.ScenePath = assets / scenePath;
			ValidateAssets(staged, scene);
			auto copy = scene;
			Simulation smoke(copy, assets, false, project.Seed);
			smoke.Start();
			smoke.Update(1.0f / 60.0f);
			ValidateAssets(staged, copy);
			for (auto name : { "Shaders", "Licenses", "Fonts" })
				fs::copy(project.Bin / name, stage / name, fs::copy_options::recursive);
#ifdef _WIN32
			fs::copy_file(project.Bin / "StrataPlayer.exe", stage / "Game.exe");
#else
			fs::copy_file(project.Bin / "StrataPlayer", stage / "Game");
#endif
			fs::rename(stage, out);
		}
		catch (...)
		{
			std::error_code ignored;
			fs::remove_all(stage, ignored);
			throw;
		}
	}
}
