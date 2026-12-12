#include "Editor.h"
#include "UI.h"
#include "Renderer/SceneRenderer.h"

#include <algorithm>
#include <cmath>

namespace Strata
{
	void Editor::ScanAssets()
	{
		namespace fs = std::filesystem;
		m_PickingModels.clear();
		m_Assets.clear();
		try
		{
			for (auto it = fs::recursive_directory_iterator(m_ProjectRoot, fs::directory_options::skip_permission_denied);
				it != fs::recursive_directory_iterator(); ++it)
			{
				const auto& entry = *it;
				if (entry.path().filename().string().starts_with('.'))
				{
					it.disable_recursion_pending();
					continue;
				}
				if (entry.is_symlink() || !entry.is_regular_file())
					continue;
				auto source = entry.path().lexically_relative(m_ProjectRoot).generic_string();
				auto extension = entry.path().extension().string();
				auto name = entry.path().stem().string();
				if (extension == ".gltf" || extension == ".glb")
					m_Assets.push_back({ AssetType::Mesh, source, name });
				else if (source.ends_with(".prefab.json"))
					m_Assets.push_back({ AssetType::Prefab, source, entry.path().stem().stem().string() });
				else if (extension == ".lua")
					m_Assets.push_back({ AssetType::Script, source, name });
				else if (extension == ".mp3" || extension == ".wav" || extension == ".flac")
					m_Assets.push_back({ AssetType::Audio, source, name });
				else if (extension == ".hdr")
					m_Assets.push_back({ AssetType::Environment, source, name });
			}
			std::sort(m_Assets.begin(), m_Assets.end(), [](const Asset& a, const Asset& b)
			{
				return a.Type != b.Type ? a.Type < b.Type : a.Source < b.Source;
			});
		}
		catch (const std::exception& error)
		{
			Status = error.what();
		}
		for (auto* name : { "Cube", "Sphere", "Cylinder" })
			m_Assets.push_back({ AssetType::Mesh, name, name });
	}

	bool Editor::ValidateAsset(AssetType type, const std::string& source)
	{
		try
		{
			if (type == AssetType::Mesh)
			{
				auto model = LoadModel(m_ProjectRoot, source);
				m_PickingModels.insert_or_assign(source, std::move(model));
			}
			else
			{
				auto file = ResolveAsset(m_ProjectRoot, source);
				if (!std::filesystem::is_regular_file(file))
					throw std::runtime_error("Missing asset " + source);
				if (type == AssetType::Environment)
					SceneRenderer::ValidatePanorama(file);
			}
			return true;
		}
		catch (const std::exception& error)
		{
			Status = error.what();
			return false;
		}
	}

	void Editor::UseAsset(Scene& scene, const Asset& asset)
	{
		if (!ValidateAsset(asset.Type, asset.Source))
			return;
		try
		{
			if (asset.Type == AssetType::Prefab)
			{
				Scene updated = scene;
				const EntityID root = updated.Instantiate(ResolveAsset(m_ProjectRoot, asset.Source), false).ID;
				std::unordered_set<std::string> loaded;
				for (const auto& [id, entity] : updated.Entities)
				{
					if (scene.Find(id))
						continue;
					if (entity.Mesh)
					{
						const auto& mesh = *entity.Mesh;
						if (loaded.insert(mesh.Source).second && !ValidateAsset(AssetType::Mesh, mesh.Source))
							return;
						if (!mesh.Animation.empty())
							m_PickingModels.at(mesh.Source).Rig.FindClip(mesh.Animation);
					}
					if ((entity.Script && !ValidateAsset(AssetType::Script, entity.Script->Source)) ||
						(entity.Audio && !ValidateAsset(AssetType::Audio, entity.Audio->Source)))
						return;
				}
				updated.Validate();
				BeginEdit(scene);
				m_Selection = root;
				m_EntityFilter.clear();
				scene = std::move(updated);
			}
			else if (asset.Type == AssetType::Mesh)
			{
				BeginEdit(scene);
				auto& entity = scene.Create(asset.Name);
				entity.Mesh.emplace().SetSource(asset.Source);
				m_Selection = entity.ID;
			}
			else if (asset.Type == AssetType::Environment)
			{
				BeginEdit(scene);
				scene.Environment.HDRI = asset.Source;
				m_ShowEnvironment = true;
				return;
			}
			else if (auto* selected = scene.Find(m_Selection))
			{
				BeginEdit(scene);
				if (asset.Type == AssetType::Audio)
				{
					if (!selected->Audio) selected->Audio.emplace();
					selected->Audio->Source = asset.Source;
				}
				else
					selected->Script = { asset.Source };
			}
			else
			{
				Status = "Select an entity to attach " + asset.Name;
				return;
			}
			m_ShowEnvironment = false;
		}
		catch (const std::exception& error)
		{
			Status = error.what();
		}
	}

	void Editor::DrawAssets(Scene& scene, bool playing)
	{
		float width = ImGui::GetWindowWidth();
		ImVec2 start = ImGui::GetWindowPos();
		auto* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(start, { start.x + width, start.y + UI::HeaderHeight }, UI::Header);
		ImGui::SetCursorPos({ 8, 6 });
		ImGui::PushFont(m_Bold);
		if (UI::Button((std::string(Icons::FolderOpen) + "  Assets").c_str(), "Project files", false, { 93, 28 }))
			m_ShowConsole = false;
		ImGui::SameLine(0, 5);
		if (UI::Button((std::string(Icons::TerminalWindow) + "  Console").c_str(), "Editor messages", false, { 104, 28 }))
			m_ShowConsole = true;
		ImGui::PopFont();
		float x = start.x + (m_ShowConsole ? 113 : 16);
		draw->AddRectFilled({ x, start.y + 38 }, { x + 80, start.y + 40 }, UI::Accent);
		if (m_ShowConsole)
		{
			ImGui::SetCursorPos({ 13, 51 });
			ImGui::BeginChild("Messages", { -1, -1 });
			if (m_Messages.empty()) UI::Label("No messages", UI::Muted);
			for (auto it = m_Messages.rbegin(); it != m_Messages.rend(); ++it)
				ImGui::TextWrapped("%s", it->c_str());
			ImGui::EndChild();
			return;
		}

		ImGui::SetCursorPos({ width - 241, 6 });
		UI::Search("Search assets", m_AssetFilter, 193);
		ImGui::SameLine();
		if (UI::Button(Icons::ArrowsClockwise, "Rescan project assets"))
		{
			ScanAssets();
			RefreshRequested = true;
		}

		ImGui::SetCursorPos({ 10, 48 });
		ImGui::BeginChild("Browser", { width - 14, ImGui::GetWindowHeight() - 51 },
			ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
		if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0)
			ImGui::SetScrollX(ImGui::GetScrollX() - ImGui::GetIO().MouseWheel * 90);

		// Keep one row visible. Short names leave room for longer neighbors before scrolling.
		auto tileSize = [](const std::string& name)
		{
			return std::clamp(ImGui::CalcTextSize(name.c_str()).x + 14.0f, 77.0f, 122.0f);
		};
		float usedWidth = 0.0f;
		size_t visible = 0;
		for (const auto& asset : m_Assets)
		{
			if (UI::Matches(asset.Source, m_AssetFilter))
			{
				usedWidth += tileSize(asset.Name);
				++visible;
			}
		}
		float extra = visible ? std::clamp((width - 18 - usedWidth) / float(visible), 0.0f, 20.0f) : 0.0f;
		float left = 0.0f;
		constexpr float top = 0.0f;
		for (size_t i = 0; i < m_Assets.size(); ++i)
		{
			const auto& asset = m_Assets[i];
			if (!UI::Matches(asset.Source, m_AssetFilter))
				continue;
			ImGui::PushID(static_cast<int>(i));
			ImGui::SetCursorPos({ left, top });
			float tileWidth = std::floor(tileSize(asset.Name) + extra) - 6;
			ImGui::InvisibleButton("Asset", { tileWidth, 91 });
			bool hovered = ImGui::IsItemHovered();
			if (hovered && !playing && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				UseAsset(scene, asset);
			UI::Tooltip(asset.Source.c_str());
			if (!playing && ImGui::BeginDragDropSource())
			{
				ImGui::SetDragDropPayload("STRATA_ASSET", &i, sizeof(i));
				ImGui::TextUnformatted(asset.Name.c_str());
				ImGui::EndDragDropSource();
			}
			const char* icon = Icons::CubeTransparent;
			ImU32 color = UI::Blue;
			switch (asset.Type)
			{
				case AssetType::Mesh:
					if (asset.Source == "Cube") icon = Icons::Cube;
					if (asset.Source == "Sphere") icon = Icons::Sphere;
					if (asset.Source == "Cylinder") icon = Icons::Cylinder;
					break;
				case AssetType::Prefab: icon = Icons::Package; color = UI::Purple; break;
				case AssetType::Script: icon = Icons::FileCode; color = UI::Accent; break;
				case AssetType::Audio: icon = Icons::Waveform; color = UI::Red; break;
				case AssetType::Environment: icon = Icons::Mountains; color = UI::Yellow; break;
			}
			auto* tile = ImGui::GetWindowDrawList();
			ImVec2 p = ImGui::GetItemRectMin();
			tile->AddRectFilled(p, { p.x + tileWidth, p.y + 61 }, hovered ? UI::Hover : UI::Field, 6);
			ImGui::SetCursorPos({ left, top + 11 });
			ImGui::PushFont(m_FileIcon);
			UI::Truncate(icon, color, tileWidth, true);
			ImGui::PopFont();
			ImGui::SetCursorPos({ left, top + 68 });
			UI::Truncate(asset.Name, hovered ? UI::Accent : UI::Text, tileWidth, true);
			left += tileWidth + 6;
			ImGui::PopID();
		}
		if (!visible)
			UI::Label("No matching assets", UI::Muted);
		ImGui::EndChild();
	}
}
