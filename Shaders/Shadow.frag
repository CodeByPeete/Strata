#version 450
#extension GL_GOOGLE_include_directive : require

layout(location = 0) in vec2 v_UV;
layout(location = 3) flat in vec4 v_BaseColor;
layout(location = 4) flat in vec4 v_Properties;
layout(binding = 0) uniform texture2D u_BaseColor;
layout(binding = 128) uniform sampler u_Wrap;

void main()
{
	if (texture(sampler2D(u_BaseColor, u_Wrap), v_UV).a * v_BaseColor.a < v_Properties.w)
		discard;
}
