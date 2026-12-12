#version 450
#extension GL_GOOGLE_include_directive : require
#include "Frame.glsl"
#include "Surface.glsl"

layout(location = 0) in vec3 a_Position;
layout(location = 2) in vec2 a_UV;
layout(location = 0) out vec2 v_UV;

void main()
{
	gl_Position = u_Frame.LightViewProjection * u_Surface.Model * vec4(a_Position, 1.0);
	v_UV = a_UV;
}
