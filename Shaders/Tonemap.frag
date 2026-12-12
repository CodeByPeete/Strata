#version 450
#extension GL_GOOGLE_include_directive : require
#include "Frame.glsl"

layout(location = 0) in vec2 v_UV;
layout(location = 0) out vec4 o_Color;
layout(binding = 0) uniform texture2D u_HDR;
layout(binding = 1) uniform texture2D u_Bloom;
layout(binding = 128) uniform sampler u_Linear;

vec3 Filmic(vec2 uv)
{
	vec3 radiance = textureLod(sampler2D(u_HDR, u_Linear), uv, 0.0).rgb;
	if (u_Frame.Post.x > 0.0)
		radiance += u_Frame.Post.x * textureLod(sampler2D(u_Bloom, u_Linear), uv, 0.0).rgb;
	vec3 x = clamp(radiance * u_Frame.Environment.y, 0.0, 1000.0);
	// ACES fitted curve followed by the sRGB transfer into a UNORM target.
	vec3 mapped = clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
	return mix(12.92 * mapped, 1.055 * pow(mapped, vec3(1.0 / 2.4)) - 0.055, greaterThan(mapped, vec3(0.0031308)));
}

float Luma(vec3 color)
{
	return dot(color, vec3(0.299, 0.587, 0.114));
}

void main()
{
	vec2 pixel = 1.0 / vec2(textureSize(sampler2D(u_HDR, u_Linear), 0));
	vec3 center = Filmic(v_UV);
	float nw = Luma(Filmic(v_UV + pixel * vec2(-1, -1)));
	float ne = Luma(Filmic(v_UV + pixel * vec2( 1, -1)));
	float sw = Luma(Filmic(v_UV + pixel * vec2(-1,  1)));
	float se = Luma(Filmic(v_UV + pixel * vec2( 1,  1)));
	float low = min(Luma(center), min(min(nw, ne), min(sw, se)));
	float high = max(Luma(center), max(max(nw, ne), max(sw, se)));

	// Resolve high-contrast edges along the local luma tangent.
	if (high - low > max(0.04, high * 0.125))
	{
		vec2 tangent = vec2(sw + se - nw - ne, nw + sw - ne - se);
		float reduction = max((nw + ne + sw + se) * 0.03125, 0.008);
		tangent /= min(abs(tangent.x), abs(tangent.y)) + reduction;
		tangent = clamp(tangent, -6.0, 6.0) * pixel;
		vec3 inner = 0.5 * (Filmic(v_UV + tangent / 6.0) + Filmic(v_UV - tangent / 6.0));
		vec3 outer = 0.5 * inner + 0.25 * (Filmic(v_UV + tangent * 0.5) + Filmic(v_UV - tangent * 0.5));
		center = Luma(outer) < low || Luma(outer) > high ? inner : outer;
	}
	o_Color = vec4(center, 1.0);
}
