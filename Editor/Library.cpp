#include "Editor.h"
#include "UI.h"

#include <algorithm>
#include <cmath>

namespace Strata
{
	void Editor::DrawLibrary(bool playing)
	{
		auto& io = ImGui::GetIO();
		if (m_ShowLibrary)
		{
			ImGui::OpenPopup("Game library");
			m_ShowLibrary = false;
		}

		const float width = std::min(io.DisplaySize.x - 42, 904.0f);
		const float column = std::floor((width - 72) * 0.5f);
		const float imageHeight = column * 9 / 16;
		const float height = std::min(io.DisplaySize.y - 36, 302 + 2 * imageHeight);
		ImGui::SetNextWindowPos({ io.DisplaySize.x * .5f, io.DisplaySize.y * .5f }, ImGuiCond_Always, { .5f, .5f });
		ImGui::SetNextWindowSize({ width, height });
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 24, 21 });
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14);
		bool open = true;
		if (ImGui::BeginPopupModal("Game library", &open,
			ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
		{
			ImGui::PushFont(m_Title);
			UI::Label("Game library");
			ImGui::PopFont();
			ImGui::SameLine(width - 62);
			if (UI::Button("X", "Close") || ImGui::IsKeyPressed(ImGuiKey_Escape))
				ImGui::CloseCurrentPopup();
			bool blocked = playing || IsDirty();
			UI::Label(playing ? "Stop play to change projects." : IsDirty() ? "Save or reload before switching games." :
				"Open a project to edit it, or play directly from a copy.", blocked ? UI::Yellow : UI::Muted);
			ImGui::Dummy({ 0, 7 });
			ImGui::BeginDisabled(blocked);
			for (size_t i = 0; i < Games.size(); ++i)
			{
				auto& game = Games[i];
				if (i % 2)
					ImGui::SameLine(0, 14);
				ImGui::PushID(int(i));
				ImGui::BeginGroup();
				auto position = ImGui::GetCursorScreenPos();
				auto* draw = ImGui::GetWindowDrawList();
				const ImVec2 end{ position.x + column, position.y + imageHeight };
				if (game.Preview)
					draw->AddImageRounded(game.Preview, position, end, { 0, 0 }, { 1, 1 }, IM_COL32_WHITE, 10);
				else
					draw->AddRectFilled(position, end, UI::Header, 10);
				if (ImGui::InvisibleButton("Open", { column, imageHeight }))
				{
					OpenRequested = game.Name;
					ImGui::CloseCurrentPopup();
				}
				if (ImGui::IsItemHovered())
					draw->AddRect(position, end, UI::Accent, 10, 0, 2);
				UI::Tooltip("Open in editor");

				ImGui::Dummy({ 0, 1 });
				ImGui::BeginGroup();
				ImGui::PushFont(m_Bold);
				UI::Label(game.Name);
				ImGui::PopFont();
				UI::Label(game.Description, UI::Muted);
				ImGui::EndGroup();
				ImGui::SameLine();
				ImGui::SetCursorScreenPos({ end.x - 84, end.y + 16 });
				if (UI::Action(Icons::Play, "Play", true, 84))
				{
					OpenRequested = game.Name;
					PlayRequested = true;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndGroup();
				ImGui::PopID();
				if (i % 2)
					ImGui::Dummy({ 0, 6 });
			}
			if (UI::Action(Icons::FolderOpen, "Open Skywatch Observatory", false, 296))
			{
				OpenRequested = "Sandbox";
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::EndPopup();
		}
		ImGui::PopStyleVar(2);
	}
}
