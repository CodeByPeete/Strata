#version 450
#extension GL_GOOGLE_include_directive : require
#include "Frame.glsl"
#define LIGHT_SET 0
#include "Lighting.glsl"

layout(location = 0) in vec2 v_UV;
layout(location = 0) out vec4 o_Color;
layout(binding = 0) uniform texture2D u_Depth;
layout(binding = 1) uniform texture2D u_Normal;
layout(binding = 2) uniform texture2D u_Base;
layout(binding = 3) uniform texture2D u_Emission;
layout(binding = 4) uniform texture2D u_Occlusion;

float AmbientVisibility(float distanceToEye)
{
	vec2 pixel = 1.0 / vec2(textureSize(sampler2D(u_Occlusion, u_Point), 0));
	float sum = 0.0, weights = 0.0;
	for (int y = -1; y <= 1; y++)
	{
		for (int x = -1; x <= 1; x++)
		{
			vec2 sampleAO = textureLod(sampler2D(u_Occlusion, u_Point), v_UV + vec2(x, y) * pixel, 0.0).rg;
			float weight = exp2(-abs(distanceToEye - sampleAO.g) * 18.0);
			sum += sampleAO.r * weight;
			weights += weight;
		}
	}
	return sum / max(weights, 1e-5);
}

vec3 Shade()
{
	float depth = texture(sampler2D(u_Depth, u_Point), v_UV).r;
	vec3 position = WorldPosition(v_UV, depth);
	vec3 v = normalize(u_Frame.Eye.xyz - position);
	float intensity = u_Frame.Environment.x;
	if (depth >= 1.0)
	{
		if (u_Frame.Background.w > 0.0)
			return intensity * Radiance(-v);
		vec3 background = u_Frame.Background.rgb;
		if (u_Frame.Background.w < 0.0)
		{
			float height = smoothstep(-0.2, 1.1, v_UV.y);
			background *= mix(vec3(0.39, 0.55, 0.85), vec3(2.4, 1.87, 1.4), height);
		}
		return background;
	}

	vec4 base = textureLod(sampler2D(u_Base, u_Point), v_UV, 0.0);
	vec4 surface = textureLod(sampler2D(u_Normal, u_Point), v_UV, 0.0);
	vec3 n = normalize(surface.xyz);
	float roughness = surface.w;
	vec3 color = textureLod(sampler2D(u_Emission, u_Point), v_UV, 0.0).rgb;
	float ao = u_Frame.Options.z != 0 ? AmbientVisibility(length(position - u_Frame.Eye.xyz)) : 1.0;
	return ShadeSurface(position, n, roughness, base, color, ao);
}

void main()
{
	o_Color = vec4(clamp(Shade(), 0.0, 65504.0), 1.0);
}
