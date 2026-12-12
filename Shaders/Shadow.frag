#version 450
#extension GL_GOOGLE_include_directive : require
#include "Surface.glsl"

layout(location = 0) in vec2 v_UV;
layout(binding = 0) uniform texture2D u_BaseColor;
layout(binding = 128) uniform sampler u_Wrap;

void main()
{
	if (texture(sampler2D(u_BaseColor, u_Wrap), v_UV).a * u_Surface.BaseColor.a < u_Surface.Properties.w)
		discard;
}
