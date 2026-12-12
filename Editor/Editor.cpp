#include "Editor.h"
#include "UI.h"

#include <ImGuizmo.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Strata
{
	namespace
	{
		ImFont* LoadFont(const std::filesystem::path& path, float size, bool icon = false, bool merge = false)
		{
			static constexpr ImWchar glyphs[] = { 0xe000, 0xee82, 0 };
			if (!std::filesystem::is_regular_file(path))
				throw std::runtime_error("Missing editor font " + path.string());

			ImFontConfig config;
			config.MergeMode = merge;
			config.OversampleH = 2;
			config.OversampleV = 2;
			config.GlyphOffset.y = merge ? 1.0f : 0.0f;
			ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path.string().c_str(), size, &config, icon ? glyphs : nullptr);
			if (!font)
				throw std::runtime_error("Cannot load editor font " + path.string());
			return font;
		}

		void BeginPanel(const char* id, ImVec2 position, ImVec2 size, ImU32 color = UI::Panel)
		{
			ImGui::SetNextWindowPos(position);
			ImGui::SetNextWindowSize(size);
			ImGui::PushStyleColor(ImGuiCol_WindowBg, color);
			ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
				ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
				ImGuiWindowFlags_NoScrollWithMouse);
			ImGui::PopStyleColor();
		}

		void Confirm(const char* id, const char* action, bool& requested, bool& confirmed)
		{
			if (requested)
			{
				ImGui::OpenPopup(id);
				requested = false;
			}
			if (ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			{
				ImGui::TextUnformatted("This will discard the unsaved changes in this scene.");
				if (ImGui::Button("Cancel", { 106, 30 }) || ImGui::IsKeyPressed(ImGuiKey_Escape))
					ImGui::CloseCurrentPopup();
				ImGui::SameLine();
				if (UI::Action(Icons::Warning, action))
				{
					confirmed = true;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}
		}

		void Help()
		{
			if (ImGui::BeginTable("Shortcuts", 2, ImGuiTableFlags_SizingFixedFit))
			{
				for (const auto& [keys, description] : {
					std::pair{ "Right drag", "Orbit the view" },
					{ "Middle drag", "Pan the view" },
					{ "Wheel", "Dolly toward the focus point" },
					{ "Q / W / E / R", "Select, translate, rotate, scale" },
					{ "Ctrl + drag", "Snap to 0.5 units, 15 degrees or 10% scale" },
					{ "Ctrl + O / F3", "Game library / frame profiler" },
					{ "F / Home", "Frame selection / return to the game camera" },
					{ "Ctrl + D / Delete", "Duplicate / remove selection" },
					{ "Ctrl + Z / Ctrl + Y", "Undo / redo" },
					{ "Ctrl + S", "Save scene" },
					{ "F5 / Esc", "Play / stop" },
					{ "F11", "Toggle expanded viewport" } })
				{
					ImGui::TableNextColumn();
					UI::Label(keys, UI::Accent);
					ImGui::TableNextColumn();
					UI::Label(description);
				}
				ImGui::EndTable();
			}
			ImGui::Separator();
			ImGui::TextUnformatted("Drag a model or prefab from Assets into the viewport.");
			ImGui::TextUnformatted("Double-click an audio file or script to attach it to the selection.");
		}
	}

	Editor::Editor(const std::filesystem::path& projectRoot, const std::filesystem::path& editorAssetsDirectory, const Scene& scene)
		: m_ProjectRoot(projectRoot)
	{
		UI::Theme();
		auto& style = ImGuizmo::GetStyle();
		style.Colors[ImGuizmo::DIRECTION_X] = ImGui::ColorConvertU32ToFloat4(UI::Red);
		style.Colors[ImGuizmo::DIRECTION_Y] = ImGui::ColorConvertU32ToFloat4(UI::Green);
		style.Colors[ImGuizmo::DIRECTION_Z] = ImGui::ColorConvertU32ToFloat4(UI::Blue);
		auto icons = editorAssetsDirectory / "Phosphor.ttf";
		auto semiBold = editorAssetsDirectory / "Inter-SemiBold.ttf";
		ImGui::GetIO().FontDefault = LoadFont(editorAssetsDirectory / "Inter-Medium.ttf", 17);
		LoadFont(icons, 18, true, true);
		m_Bold = LoadFont(semiBold, 17);
		LoadFont(icons, 18, true, true);
		m_Title = LoadFont(semiBold, 23);
		m_FileIcon = LoadFont(icons, 39, true);
		OnReloaded(scene);
	}

	void Editor::OpenProject(const std::filesystem::path& root, const Scene& scene)
	{
		m_ProjectRoot = root;
		m_EntityFilter.clear();
		m_AssetFilter.clear();
		m_Messages.clear();
		m_PrePlaySelection = 0;
		m_WasPlaying = false;
		Status.clear();
		OnReloaded(scene);
	}

	void Editor::OnReloaded(const Scene& scene)
	{
		Camera = ViewCamera::FromScene(scene);
		m_History = {};
		m_Collapsed.clear();
		m_Selection = 0;
		for (auto& [id, entity] : scene.Entities)
		{
			if (entity.Mesh && entity.Mesh->Visible)
			{
				if (!m_Selection)
					m_Selection = id;
				if (entity.Mesh->Emission != glm::vec3(0))
				{
					m_Selection = id;
					break;
				}
			}
		}
		m_Editing = false;
		m_ShowEnvironment = false;
		ScanAssets();
	}

	void Editor::OnSaved()
	{
		m_History.MarkSaved();
		m_Editing = false;
	}

	void Editor::BeginEdit(const Scene& scene, bool continuous)
	{
		if (continuous && m_Editing)
			return;
		m_History.Record(scene, m_Selection);
		m_Editing = continuous;
	}

	void Editor::HandleShortcuts(Scene& scene, bool playing)
	{
		auto& io = ImGui::GetIO();
		if (io.WantTextInput || ImGui::IsAnyItemActive() || ImGuizmo::IsUsing() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
			return;
		if (ImGui::IsKeyPressed(ImGuiKey_F3, false))
			m_ShowProfiler = !m_ShowProfiler;
		if (ImGui::IsKeyPressed(ImGuiKey_F11, false))
			m_FullViewport = !m_FullViewport;
		if (playing)
		{
			if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
				StopRequested = true;
			return;
		}

		if (io.KeyCtrl || io.KeySuper)
		{
			if (ImGui::IsKeyPressed(ImGuiKey_O, false))
				m_ShowLibrary = true;
			if (ImGui::IsKeyPressed(ImGuiKey_S, false))
				SaveRequested = true;
			if (ImGui::IsKeyPressed(ImGuiKey_D, false))
				Duplicate(scene);
			if (ImGui::IsKeyPressed(ImGuiKey_Z) && !io.KeyShift)
				m_History.Undo(scene, m_Selection);
			if (ImGui::IsKeyPressed(ImGuiKey_Y) || (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z)))
				m_History.Redo(scene, m_Selection);
			return;
		}

		if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
			Delete(scene);
		if (ImGui::IsKeyPressed(ImGuiKey_Home))
			Camera = ViewCamera::FromScene(scene);
		if (ImGui::IsKeyPressed(ImGuiKey_F) && scene.Find(m_Selection))
			Frame(scene, *scene.Find(m_Selection));
		if (ImGui::IsKeyPressed(ImGuiKey_Q)) m_Tool = Tool::Select;
		if (ImGui::IsKeyPressed(ImGuiKey_W)) m_Tool = Tool::Translate;
		if (ImGui::IsKeyPressed(ImGuiKey_E)) m_Tool = Tool::Rotate;
		if (ImGui::IsKeyPressed(ImGuiKey_R)) m_Tool = Tool::Scale;
		if (ImGui::IsKeyPressed(ImGuiKey_F5, false))
			PlayRequested = true;
	}

	void Editor::DrawToolbar(Scene& scene, bool playing)
	{
		float width = ImGui::GetWindowWidth();
		auto* draw = ImGui::GetWindowDrawList();
		for (int layer = 2; layer >= 0; --layer)
		{
			float y = 20.0f + layer * 6;
			ImU32 color[] = { UI::Accent, IM_COL32(53, 177, 154, 255), IM_COL32(34, 111, 106, 255) };
			draw->AddQuadFilled({ 28, y - 7 }, { 42, y }, { 28, y + 7 }, { 14, y }, color[layer]);
		}
		ImGui::SetCursorPos({ 50, 14 });
		ImGui::PushFont(m_Title);
		UI::Label("Strata");
		ImGui::PopFont();
		draw->AddLine({ 127, 14 }, { 127, 38 }, UI::Border);
		float x = 138;
		auto menu = [&](const char* title)
		{
			ImGui::SetCursorPos({ x, 12 });
			if (UI::Button(title, title, false, { 48, 28 }))
				ImGui::OpenPopup(title);
			x += 50;
			return ImGui::BeginPopup(title);
		};
		if (menu("File"))
		{
			ImGui::BeginDisabled(playing);
			if (ImGui::MenuItem("Game library", "Ctrl+O")) m_ShowLibrary = true;
			if (ImGui::MenuItem("Save scene", "Ctrl+S")) SaveRequested = true;
			if (ImGui::MenuItem("Reload scene")) (IsDirty() ? m_ConfirmReload : ReloadRequested) = true;
			if (ImGui::MenuItem("Export game")) ExportRequested = true;
			ImGui::EndDisabled();
			ImGui::Separator();
			if (ImGui::MenuItem("Exit")) RequestClose();
			ImGui::EndPopup();
		}
		if (menu("Edit"))
		{
			ImGui::BeginDisabled(playing);
			if (ImGui::MenuItem("Undo", "Ctrl+Z", false, m_History.CanUndo())) m_History.Undo(scene, m_Selection);
			if (ImGui::MenuItem("Redo", "Ctrl+Y", false, m_History.CanRedo())) m_History.Redo(scene, m_Selection);
			ImGui::Separator();
			if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, m_Selection != 0)) Duplicate(scene);
			if (ImGui::MenuItem("Delete", "Del", false, m_Selection != 0)) Delete(scene);
			ImGui::EndDisabled();
			ImGui::EndPopup();
		}
		if (menu("View"))
		{
			ImGui::MenuItem("Expand viewport", "F11", &m_FullViewport);
			ImGui::MenuItem("Frame profiler", "F3", &m_ShowProfiler);
			ImGui::MenuItem("Ground grid", nullptr, &m_Grid);
			if (ImGui::MenuItem("Frame selected", "F", false, scene.Find(m_Selection) && !playing))
				Frame(scene, *scene.Find(m_Selection));
			if (ImGui::MenuItem("Reset camera", "Home")) Camera = ViewCamera::FromScene(scene);
			if (ImGui::MenuItem("Controls")) m_ShowHelp = true;
			ImGui::EndPopup();
		}

		if (width >= 970)
		{
			ImGui::SetCursorPos({ x + 3, 11 });
			if (UI::Action(Icons::FolderOpen, "Games", false, 105))
				m_ShowLibrary = true;
		}
		DrawLibrary(playing);

		ImGui::SetCursorPos({ std::max(x + 4, std::floor(width / 2 - 60)), 11 });
		if (UI::Action(playing ? Icons::Stop : Icons::Play, playing ? "Stop" : "Play", true, 80))
			(playing ? StopRequested : PlayRequested) = true;
		UI::Tooltip(playing ? "Stop simulation (Esc)" : "Play scene (F5)");
		ImGui::SameLine(0, 4);
		ImGui::BeginDisabled(!playing);
		if (UI::Button(Icons::Pause, Paused ? "Resume simulation" : "Pause simulation", Paused, { 32, 30 }))
			PauseRequested = true;
		ImGui::EndDisabled();

		if (playing && Paused && width > 820)
		{
			ImGui::SameLine(0, 4);
			if (UI::Button("Step", "Advance by one simulation tick", false, { 56, 30 }))
				StepRequested = true;
		}

		ImGui::SetCursorPos({ width - 193, 11 });
		if (UI::Button(Icons::Question, "Controls"))
			m_ShowHelp = true;
		ImGui::SameLine();
		ImGui::BeginDisabled(playing);
		if (UI::Button(Icons::FloppyDisk, "Save scene (Ctrl+S)", IsDirty())) SaveRequested = true;
		ImGui::SameLine(0, 12);
		if (UI::Action(Icons::Export, "Export", false, 99)) ExportRequested = true;
		UI::Tooltip("Export the standalone game");
		ImGui::EndDisabled();

		Confirm("Reload scene?", "Reload", m_ConfirmReload, ReloadRequested);
		Confirm("Exit Strata?", "Discard and exit", m_ConfirmExit, ExitRequested);
		if (m_ShowHelp)
		{
			ImGui::OpenPopup("Editor controls");
			m_ShowHelp = false;
		}
		if (ImGui::BeginPopup("Editor controls"))
		{
			Help();
			ImGui::EndPopup();
		}
	}

	void Editor::DrawStatus(bool playing)
	{
		float width = ImGui::GetWindowWidth();
		ImGui::SetCursorPos({ 12, 5 });
		UI::Label(playing ? Icons::Play : Icons::CheckCircle, UI::Accent);
		ImGui::SameLine();
		const char* mode = playing ? (Paused ? "Paused" : "Playing") : (IsDirty() ? "Unsaved changes" : "Ready");
		UI::Truncate(Status.empty() ? mode : Status, UI::Muted, width - 305);
		if (!Status.empty())
			UI::Tooltip(Status.c_str());
		ImGui::SetCursorPos({ width - 236, 5 });
		UI::Label("Vulkan", UI::Muted);
		ImGui::SameLine(0, 18);
		ImGui::TextDisabled("%u x %u", ViewportSize.x, ViewportSize.y);
		ImGui::SameLine(0, 18);
		ImGui::TextDisabled("%.0f FPS", ImGui::GetIO().Framerate);
	}

	void Editor::Draw(Scene& scene, ImTextureID viewportTexture, bool playing, float dt)
	{
		ImGuizmo::BeginFrame();
		if (!ImGui::IsAnyItemActive() && !ImGuizmo::IsUsing())
			m_Editing = false;
		if (playing && !m_WasPlaying)
			m_PrePlaySelection = m_Selection;
		if (!playing && m_WasPlaying)
			m_Selection = m_PrePlaySelection;
		m_WasPlaying = playing;
		if (m_Selection && !scene.Find(m_Selection))
			m_Selection = 0;
		if (!Status.empty() && (m_Messages.empty() || m_Messages.back() != Status))
		{
			if (m_Messages.size() == 128) m_Messages.pop_front();
			m_Messages.push_back(Status);
		}
		HandleShortcuts(scene, playing);

		const auto [width, height] = ImGui::GetIO().DisplaySize;
		const bool expanded = m_FullViewport || width < 820 || height < 490;
		const float left = expanded ? 0 : std::clamp(std::floor(width * 0.185f), 202.0f, 304.0f);
		const float right = expanded ? 0 : std::clamp(std::floor(width * 0.24f), 291.0f, 382.0f);
		const float assets = expanded ? 0 : 158.0f;
		const float body = std::max(64.0f, height - 82);
		auto* background = ImGui::GetBackgroundDrawList();
		background->AddRectFilled({ 0, 0 }, { width, height }, UI::Base);

		BeginPanel("Toolbar", { 0, 0 }, { width, 52 }, UI::Panel);
		DrawToolbar(scene, playing);
		ImGui::End();
		if (!expanded)
		{
			BeginPanel("Hierarchy", { 0, 54 }, { left - 2, body - assets - 2 });
			ImGui::BeginDisabled(playing);
			DrawHierarchy(scene);
			ImGui::EndDisabled();
			ImGui::End();

			BeginPanel("Inspector", { width - right + 2, 54 }, { right - 2, body });
			ImGui::BeginDisabled(playing);
			DrawInspector(scene);
			ImGui::EndDisabled();
			ImGui::End();

			BeginPanel("Assets", { 0, 54 + body - assets }, { width - right, assets });
			DrawAssets(scene, playing);
			ImGui::End();
		}
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0, 0 });
		BeginPanel("Viewport", { left, 54 }, { width - left - right, body - assets - (expanded ? 0 : 2) }, UI::Base);
		DrawViewport(scene, viewportTexture, playing, dt);
		ImGui::End();
		ImGui::PopStyleVar();

		BeginPanel("Status", { 0, height - 26 }, { width, 26 }, UI::Panel);
		DrawStatus(playing);
		ImGui::End();
		DrawProfiler(dt);
	}
}
