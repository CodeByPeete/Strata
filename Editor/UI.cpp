#include "UI.h"

#include <algorithm>
#include <cctype>

namespace Strata::UI
{
	void Theme()
	{
		auto& style = ImGui::GetStyle();
		ImGui::StyleColorsDark();
		style.FrameRounding = 5.0f;
		style.GrabRounding = 4.0f;
		style.ScrollbarRounding = 4.0f;
		style.PopupRounding = 7.0f;
		style.ScrollbarSize = 9.0f;
		style.WindowMinSize = { 12, 12 };
		style.WindowBorderSize = 0.0f;
		style.ChildBorderSize = 0.0f;
		style.WindowPadding = { 12, 12 };
		style.ItemSpacing = { 7, 7 };
		style.FramePadding = { 8, 5 };
		style.IndentSpacing = 16.0f;
		auto set = [&](ImGuiCol index, ImU32 color) { style.Colors[index] = ImGui::ColorConvertU32ToFloat4(color); };
		set(ImGuiCol_WindowBg, Panel);
		set(ImGuiCol_PopupBg, Header);
		set(ImGuiCol_Text, Text);
		set(ImGuiCol_TextDisabled, Muted);
		set(ImGuiCol_Border, Border);
		set(ImGuiCol_Separator, Border);
		set(ImGuiCol_FrameBg, Field);
		set(ImGuiCol_FrameBgHovered, Hover);
		set(ImGuiCol_FrameBgActive, Selected);
		set(ImGuiCol_Header, Selected);
		set(ImGuiCol_HeaderHovered, Hover);
		set(ImGuiCol_HeaderActive, Selected);
		set(ImGuiCol_Button, Border);
		set(ImGuiCol_ButtonHovered, IM_COL32(67, 71, 82, 255));
		set(ImGuiCol_ButtonActive, Selected);
		set(ImGuiCol_CheckMark, Accent);
		set(ImGuiCol_SliderGrab, Accent);
		set(ImGuiCol_SliderGrabActive, Green);
		set(ImGuiCol_ScrollbarBg, Panel);
		set(ImGuiCol_ScrollbarGrab, Border);
		set(ImGuiCol_DragDropTarget, Accent);
		set(ImGuiCol_TextSelectedBg, Selected);
		set(ImGuiCol_TitleBg, Header);
		set(ImGuiCol_TitleBgActive, Header);
		set(ImGuiCol_TitleBgCollapsed, Header);
	}

	void Tooltip(const char* hint)
	{
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
			ImGui::SetTooltip("%s", hint);
	}

	void Label(const char* text, ImU32 color)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		ImGui::TextUnformatted(text);
		ImGui::PopStyleColor();
	}

	void Heading(const char* icon, const char* text, ImFont* font)
	{
		float width = ImGui::GetWindowWidth();
		ImVec2 p = ImGui::GetWindowPos();
		auto* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(p, { p.x + width, p.y + HeaderHeight }, Header);
		draw->AddLine({ p.x, p.y + HeaderHeight }, { p.x + width, p.y + HeaderHeight }, Border);
		ImGui::SetCursorPos({ 13, 11 });
		Label(icon, Muted);
		ImGui::SameLine(0, 8);
		ImGui::PushFont(font);
		Label(text);
		ImGui::PopFont();
		ImGui::SetCursorPos({ 12, HeaderHeight + 10 });
	}

	void Search(const char* hint, std::string& text, float width)
	{
		ImGui::PushID(hint);
		ImVec2 p = ImGui::GetCursorScreenPos();
		float height = ImGui::GetFrameHeight();
		ImGui::GetWindowDrawList()->AddRectFilled(p, { p.x + width, p.y + height }, Field, 5.0f);
		ImGui::GetWindowDrawList()->AddText({ p.x + 7, p.y + 5 }, Muted, Icons::MagnifyingGlass);
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 24);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 4, 5 });
		ImGui::SetNextItemWidth(std::max(24.0f, width - 24));
		ImGui::InputTextWithHint("##Search", hint, &text);
		ImGui::PopStyleVar();
		ImGui::PopID();
	}

	bool Matches(const std::string& value, const std::string& filter)
	{
		return filter.empty() || std::search(value.begin(), value.end(), filter.begin(), filter.end(),
			[](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); }) != value.end();
	}

	bool Button(const char* icon, const char* hint, bool selected, ImVec2 size)
	{
		ImGui::PushID(hint);
		ImGui::PushStyleColor(ImGuiCol_Button, selected ? Selected : IM_COL32(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_Text, selected ? Accent : Text);
		bool clicked = ImGui::Button(icon, size);
		ImGui::PopStyleColor(2);
		Tooltip(hint);
		ImGui::PopID();
		return clicked;
	}

	bool Action(const char* icon, const char* label, bool primary, float width)
	{
		if (primary)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, Accent);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(128, 237, 212, 255));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(68, 195, 164, 255));
			ImGui::PushStyleColor(ImGuiCol_Text, Base);
		}
		bool clicked = ImGui::Button((std::string(icon) + "  " + label).c_str(), { width, 30 });
		if (primary)
			ImGui::PopStyleColor(4);
		return clicked;
	}

	void Truncate(const std::string& text, ImU32 color, float width, bool centered)
	{
		std::string caption = text;
		if (ImGui::CalcTextSize(caption.c_str()).x > width)
		{
			float available = width - ImGui::CalcTextSize("...").x;
			const char* end = nullptr;
			ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), std::max(0.0f, available), 0.0f, text.c_str(), nullptr, &end);
			caption.assign(text.c_str(), end);
			caption += "...";
		}
		if (centered)
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (width - ImGui::CalcTextSize(caption.c_str()).x) / 2));
		Label(caption.c_str(), color);
	}
}
