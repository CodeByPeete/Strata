#pragma once

#include "Icons.h"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <string>

namespace Strata::UI
{
	inline constexpr ImU32 Base = IM_COL32(19, 20, 24, 255);
	inline constexpr ImU32 Panel = IM_COL32(31, 33, 39, 255);
	inline constexpr ImU32 Header = IM_COL32(37, 39, 46, 255);
	inline constexpr ImU32 Field = IM_COL32(24, 26, 31, 255);
	inline constexpr ImU32 Border = IM_COL32(54, 57, 65, 255);
	inline constexpr ImU32 Hover = IM_COL32(50, 54, 63, 255);
	inline constexpr ImU32 Selected = IM_COL32(28, 72, 70, 255);
	inline constexpr ImU32 Accent = IM_COL32(93, 227, 194, 255);
	inline constexpr ImU32 Text = IM_COL32(236, 237, 241, 255);
	inline constexpr ImU32 Muted = IM_COL32(161, 168, 183, 255);
	inline constexpr ImU32 Red = IM_COL32(255, 115, 129, 255);
	inline constexpr ImU32 Green = IM_COL32(129, 218, 145, 255);
	inline constexpr ImU32 Blue = IM_COL32(121, 177, 255, 255);
	inline constexpr ImU32 Yellow = IM_COL32(246, 191, 105, 255);
	inline constexpr ImU32 Purple = IM_COL32(185, 153, 249, 255);
	inline constexpr float HeaderHeight = 40.0f;

	void Theme();
	void Tooltip(const char* hint);
	void Label(const char* text, ImU32 color = Text);
	void Heading(const char* icon, const char* text, ImFont* font);
	void Search(const char* hint, std::string& text, float width);
	bool Matches(const std::string& value, const std::string& filter);
	bool Button(const char* icon, const char* hint, bool selected = false, ImVec2 size = { 28.0f, 28.0f });
	bool Action(const char* icon, const char* label, bool primary = false, float width = 0.0f);
	void Truncate(const std::string& text, ImU32 color, float width, bool centered = false);
}
