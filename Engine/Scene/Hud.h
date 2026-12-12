#pragma once

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace Strata
{
	enum class HudShape { Rectangle, Circle, Line, Text };
	enum class TextAlign { Left, Center, Right };

	struct HudCommand
	{
		HudShape Shape = HudShape::Rectangle;
		glm::vec2 Position{ 0.0f };
		glm::vec2 Size{ 0.0f }; // Line endpoint for a line.
		glm::vec4 Color{ 1.0f };
		float Radius = 0.0f; // Corner radius, stroke width or font size.
		TextAlign Align = TextAlign::Left;
		std::string Text;
	};

	// Ephemeral drawing instructions. Never serialized as authored scene data.
	struct HudCanvas
	{
		static constexpr float Width = 1280.0f, Height = 720.0f;
		std::vector<HudCommand> Commands;
		size_t TextBytes = 0;
		void Clear()
		{
			Commands.clear();
			TextBytes = 0;
		}
	};
}
