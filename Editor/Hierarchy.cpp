#include "Editor.h"
#include "UI.h"

#include <algorithm>
#include <cctype>

namespace Strata
{
	namespace
	{
		std::pair<const char*, ImU32> EntityIcon(const Entity& entity)
		{
			if (entity.Camera) return { Icons::VideoCamera, UI::Purple };
			if (entity.Light) return { Icons::Sun, UI::Yellow };
			if (entity.Mesh)
			{
				if (entity.Mesh->Source == "Cube") return { Icons::Cube, UI::Blue };
				if (entity.Mesh->Source == "Sphere") return { Icons::Sphere, UI::Blue };
				if (entity.Mesh->Source == "Cylinder") return { Icons::Cylinder, UI::Blue };
				return { Icons::CubeTransparent, UI::Accent };
			}
			if (entity.Audio) return { Icons::SpeakerHigh, UI::Green };
			if (entity.Script) return { Icons::FileCode, UI::Purple };
			return { Icons::BoundingBox, UI::Muted };
		}
	}

	void Editor::Duplicate(Scene& scene)
	{
		if (auto* selected = scene.Find(m_Selection))
		{
			BeginEdit(scene);
			auto& entity = scene.Create(selected->Name);
			m_Selection = entity.ID;
			entity = *selected;
			entity.ID = m_Selection;
			entity.Name += " copy";
			entity.Transform.Position.x += 1;
			if (entity.Camera)
			{
				entity.Camera->Primary = false;
				entity.Camera->Target.x += 1;
			}
		}
	}

	void Editor::Delete(Scene& scene)
	{
		if (scene.Find(m_Selection))
		{
			BeginEdit(scene);
			scene.Destroy(m_Selection);
			m_Selection = 0;
		}
	}

	void Editor::SavePrefab(const Scene& scene)
	{
		if (auto* entity = scene.Find(m_Selection))
		{
			try
			{
				std::string name = entity->Name;
				for (char& ch : name)
					if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '-')
						ch = '_';
				std::filesystem::create_directories(ResolveAsset(m_ProjectRoot, "Prefabs"));
				auto destination = [&](int number)
				{
					std::string suffix = number == 1 ? "" : "_" + std::to_string(number);
					return ResolveAsset(m_ProjectRoot, "Prefabs/" + name + suffix + ".prefab.json");
				};
				auto path = destination(1);
				for (int i = 2; std::filesystem::exists(path); ++i)
					path = destination(i);
				Scene::SavePrefab(*entity, path);
				Status = "Saved " + path.filename().string();
				ScanAssets();
			}
			catch (const std::exception& error)
			{
				Status = error.what();
			}
		}
	}

	void Editor::NewEntityMenu(Scene& scene)
	{
		auto add = [&](const char* name) -> Entity&
		{
			BeginEdit(scene);
			auto& entity = scene.Create(name);
			m_Selection = entity.ID;
			m_ShowEnvironment = false;
			m_EntityFilter.clear();
			return entity;
		};
		if (ImGui::MenuItem("Empty entity"))
			add("Entity");
		for (auto* shape : { "Cube", "Sphere", "Cylinder" })
			if (ImGui::MenuItem(shape))
				add(shape).Mesh.emplace().Source = shape;
		if (ImGui::MenuItem("Camera from view"))
		{
			auto& entity = add("Camera");
			entity.Transform.Position = Camera.Position;
			entity.Camera = { Camera.Target, Camera.FOV, false };
			entity.Camera->Primary = std::none_of(scene.Entities.begin(), scene.Entities.end(),
				[](const auto& pair) { return pair.second.Camera && pair.second.Camera->Primary; });
		}
		if (ImGui::MenuItem("Directional light"))
			add("Sun").Light.emplace();
	}

	void Editor::DrawHierarchy(Scene& scene)
	{
		const float width = ImGui::GetWindowWidth();
		UI::Heading(Icons::TreeStructure, "Hierarchy", m_Bold);
		ImGui::SetCursorPos({ width - 38, 6 });
		if (UI::Button(Icons::Plus, "Create entity"))
			ImGui::OpenPopup("Create");
		if (ImGui::BeginPopup("Create"))
		{
			NewEntityMenu(scene);
			ImGui::EndPopup();
		}
		ImGui::SetCursorPos({ 11, 51 });
		UI::Search("Find entity", m_EntityFilter, width - 22);

		ImGui::SetCursorPos({ 7, 86 });
		ImGui::BeginChild("Entity list", { width - 10, -1 });
		const float rowWidth = ImGui::GetContentRegionAvail().x - 3;
		bool remove = false, duplicate = false;
		auto row = [&](const std::string& name, const char* icon, ImU32 color, bool selected, float indent)
		{
			float y = ImGui::GetCursorPosY();
			bool clicked = ImGui::InvisibleButton("Row", { rowWidth, 29 });
			bool hovered = ImGui::IsItemHovered();
			auto* draw = ImGui::GetWindowDrawList();
			if (hovered || selected)
				draw->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), selected ? UI::Selected : UI::Hover, 5);
			UI::Tooltip(name.c_str());
			ImGui::SetCursorPos({ indent, y + 6 });
			UI::Label(icon, selected ? UI::Accent : color);
			ImGui::SetCursorPos({ indent + 25, y + 6 });
			UI::Truncate(name, selected ? UI::Accent : UI::Text, rowWidth - indent - 57);
			ImGui::SetCursorPos({ 0, y + 31 });
			return clicked;
		};
		ImGui::PushID("Scene root");
		if (row(scene.Name + (IsDirty() ? " *" : ""), Icons::Stack, UI::Muted, m_ShowEnvironment, 6))
			m_ShowEnvironment = true;
		ImGui::SetCursorPos({ rowWidth - 30, 6 });
		ImGui::TextDisabled("%zu", scene.Entities.size());
		ImGui::SetCursorPos({ 0, 32 });
		ImGui::PopID();

		for (auto& [id, entity] : scene.Entities)
		{
			if (!UI::Matches(entity.Name, m_EntityFilter))
				continue;
			ImGui::PushID(static_cast<int>(id));
			auto [icon, color] = EntityIcon(entity);
			float y = ImGui::GetCursorPosY();
			const bool selected = m_Selection == id && !m_ShowEnvironment;
			ImVec2 p = ImGui::GetCursorScreenPos();
			bool overRow = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p, { p.x + rowWidth, p.y + 29 });
			if (overRow && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
			{
				m_Selection = id;
				m_ShowEnvironment = false;
				ImGui::OpenPopup("Entity options");
			}
			if (ImGui::BeginPopup("Entity options"))
			{
				if (ImGui::MenuItem("Frame selected", "F")) Frame(entity);
				duplicate = ImGui::MenuItem("Duplicate", "Ctrl+D");
				if (ImGui::MenuItem("Save as prefab")) SavePrefab(scene);
				remove = ImGui::MenuItem("Delete", "Del");
				ImGui::EndPopup();
			}

			bool overEye = entity.Mesh && overRow && ImGui::GetIO().MousePos.x >= p.x + rowWidth - 31;
			if (row(entity.Name, icon, color, selected, 23))
			{
				if (overEye)
				{
					BeginEdit(scene);
					entity.Mesh->Visible = !entity.Mesh->Visible;
				}
				else
				{
					m_Selection = id;
					m_ShowEnvironment = false;
				}
			}
			if (overRow && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !overEye)
				Frame(entity);

			auto* draw = ImGui::GetWindowDrawList();
			draw->AddLine({ p.x + 14, p.y }, { p.x + 14, p.y + 31 }, UI::Border);
			if (entity.Mesh)
				draw->AddText({ p.x + rowWidth - 24, p.y + 6 }, overEye ? UI::Accent : UI::Muted,
					entity.Mesh->Visible ? Icons::Eye : Icons::EyeSlash);
			ImGui::SetCursorPos({ 0, y + 31 });
			ImGui::PopID();
		}
		ImGui::Dummy({ 1, 1 });
		ImGui::EndChild();
		if (remove) Delete(scene);
		if (duplicate) Duplicate(scene);
	}
}
