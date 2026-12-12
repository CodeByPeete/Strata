#version 450
#extension GL_GOOGLE_include_directive : require
#include "Frame.glsl"
#include "Surface.glsl"

layout(location = 0) in vec3 a_Position;
layout(location = 2) in vec2 a_UV;
layout(location = 0) out vec2 v_UV;

layout(location = 3) flat out vec4 v_BaseColor;
layout(location = 4) flat out vec4 v_Properties;
layout(push_constant) uniform Cascade { uint u_Level; };

void main()
{
	gl_Position = u_Frame.LightViewProjection[u_Level] * ModelMatrix() * vec4(a_Position, 1.0);
	v_UV = a_UV;
	v_Properties = a_Properties;
	v_BaseColor = a_BaseColor;
}
