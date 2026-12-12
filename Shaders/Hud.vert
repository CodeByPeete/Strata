#version 450

layout(location = 0) in vec2 a_Position;
layout(location = 1) in vec2 a_Coord;
layout(location = 2) in vec3 a_Shape;
layout(location = 3) in vec4 a_Color;
layout(location = 0) out vec2 v_Coord;
layout(location = 1) flat out vec3 v_Shape;
layout(location = 2) flat out vec4 v_Color;

void main()
{
	gl_Position = vec4(a_Position, 0.0, 1.0);
	v_Coord = a_Coord;
	v_Shape = a_Shape;
	v_Color = a_Color;
}
