#version 450
#extension GL_GOOGLE_include_directive : require
#include "Frame.glsl"

layout(location = 0) in vec2 v_UV;
layout(location = 0) out vec2 o_Occlusion;
layout(binding = 0) uniform texture2D u_Depth;
layout(binding = 1) uniform texture2D u_Normal;
layout(binding = 128) uniform sampler u_Point;

void main()
{
	float depth = texture(sampler2D(u_Depth, u_Point), v_UV).r;
	if (depth >= 1.0)
	{
		o_Occlusion = vec2(1.0, 0.0);
		return;
	}

	vec3 p = WorldPosition(v_UV, depth);
	vec3 normal = texture(sampler2D(u_Normal, u_Point), v_UV).xyz;
	float distanceToEye = length(p - u_Frame.Eye.xyz);
	const float radius = 0.65;
	const int samples = 20;
	float projectedRadius = clamp(radius * u_Frame.Eye.w / distanceToEye, 2.0, 120.0);
	vec2 size = textureSize(sampler2D(u_Depth, u_Point), 0);
	float angle = 6.283185 * fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));

	// A rotated golden-angle disk avoids rings and preferential screen directions.
	// Snap offsets to texel centers before unprojecting the sampled depths.
	float occlusion = 0.0;
	for (int i = 0; i < samples; i++)
	{
		float t = (float(i) + 0.5) / float(samples);
		vec2 offset = round(vec2(cos(angle), sin(angle)) * (1.0 + projectedRadius * t * t));
		angle += 2.399963;
		vec2 uv = v_UV + offset / size;
		if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))))
			continue;

		float z = textureLod(sampler2D(u_Depth, u_Point), uv, 0.0).r;
		vec3 delta = WorldPosition(uv, z) - p;
		float rSquared = dot(delta, delta);
		float cosine = dot(normal, delta) * inversesqrt(max(rSquared, 1e-8));
		float falloff = max(1.0 - rSquared / (radius * radius), 0.0);
		occlusion += max(cosine - 0.06, 0.0) * falloff;
	}

	// Carry linear distance to the bilateral reconstruction in the lighting pass.
	o_Occlusion = vec2(max(1.0 - 2.8 * occlusion / float(samples), 0.08), distanceToEye);
}
