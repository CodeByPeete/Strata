#include "Environment.glsl"

layout(set = LIGHT_SET, binding = 5) uniform texture2D u_Shadow;
layout(set = LIGHT_SET, binding = 6) uniform texture2D u_Panorama;
layout(set = LIGHT_SET, binding = 7) uniform texture2D u_Diffuse;
layout(set = LIGHT_SET, binding = 8) uniform texture2D u_Specular;
layout(set = LIGHT_SET, binding = 128) uniform sampler u_Point;
layout(set = LIGHT_SET, binding = 129) uniform samplerShadow u_Compare;
layout(set = LIGHT_SET, binding = 130) uniform sampler u_PanoramaSampler;

layout(std430, set = LIGHT_SET, binding = 9) readonly buffer TileMasks
{
	uint u_Masks[];
};

const vec2 Disk[16] = vec2[](
	vec2(0.13, 0.06), vec2(-0.25, 0.17), vec2(0.04, -0.39), vec2(0.28, 0.36),
	vec2(-0.54, -0.09), vec2(0.51, -0.32), vec2(-0.17, 0.62), vec2(-0.30, -0.62),
	vec2(0.68, 0.24), vec2(-0.72, 0.30), vec2(0.35, -0.74), vec2(0.24, 0.83),
	vec2(-0.73, -0.53), vec2(0.92, -0.11), vec2(-0.60, 0.74), vec2(-0.08, -0.96));

// Orthographic z is linear over eight radii. One radius spans 1024 texels.
// Estimate blocker distance in world units, then project a variable penumbra.
float SoftShadow(vec3 uvz, vec2 stepUV, float softness)
{
	float total = 0.0, count = 0.0;
	for (int i = 0; i < 16; ++i)
	{
		float depth = textureLod(sampler2D(u_Shadow, u_Point), uvz.xy + Disk[i] * stepUV * 7.0, 0.0).r;
		if (depth < uvz.z)
		{
			total += depth;
			count += 1.0;
		}
	}
	float gap = count > 0.0 ? max(0.0, uvz.z - total / count) : 0.0;
	float radius = clamp(8192.0 * gap * softness, 1.25, 12.0);
	float visibility = 0.0;
	for (int i = 0; i < 16; ++i)
	{
		vec2 tap = uvz.xy + Disk[i] * stepUV * radius;
		visibility += textureLod(sampler2DShadow(u_Shadow, u_Compare), vec3(tap, uvz.z), 0.0);
	}
	return visibility / 16.0;
}

float SampleShadow(vec3 shadow, int level)
{
	vec2 uv = shadow.xy * vec2(0.5, -0.5) + 0.5;
	if (u_Frame.Options.y > 1)
		uv = (uv + vec2(level % 2, level / 2)) * 0.5;
	vec2 stepUV = 1.0 / vec2(textureSize(sampler2DShadow(u_Shadow, u_Compare), 0));
	if (u_Frame.Post.z > 0.0)
		return SoftShadow(vec3(uv, shadow.z), stepUV, u_Frame.Post.z);

	float visibility = 0.0;
	for (int y = -1; y <= 1; y++)
	{
		for (int x = -1; x <= 1; x++)
		{
			float weight = float((2 - abs(x)) * (2 - abs(y)));
			vec2 tap = uv + 1.6 * stepUV * vec2(x, y);
			visibility += weight * textureLod(sampler2DShadow(u_Shadow, u_Compare), vec3(tap, shadow.z), 0.0);
		}
	}
	return visibility / 16.0;
}

float ShadowVisibility(vec3 position, vec3 normal, float nDotL)
{
	float texelSize = u_Frame.Environment.w;
	float remaining = 1.0;
	float visibility = 0.0;
	for (int i = 0; i < u_Frame.Options.y; ++i)
	{
		vec3 biased = position + normal * texelSize * (0.25 + 2.0 * (1.0 - nDotL));
		vec3 shadow = (u_Frame.LightViewProjection[i] * vec4(biased, 1.0)).xyz;
		float edge = max(max(abs(shadow.x), abs(shadow.y)), abs(shadow.z * 2.0 - 1.0));
		texelSize *= 3.0;
		// Stop at 98% so the widest PCSS tap cannot touch a neighboring atlas tile.
		if (edge >= 0.98)
			continue;

		float blend = smoothstep(0.86, 0.98, edge);
		visibility += remaining * (1.0 - blend) * SampleShadow(shadow, i);
		remaining *= blend;
		if (remaining == 0.0)
			break;
	}
	return visibility + remaining;
}

vec3 Fresnel(vec3 f0, float cosine)
{
	return f0 + (1.0 - f0) * pow(1.0 - clamp(cosine, 0.0, 1.0), 5.0);
}

vec3 DirectBRDF(vec3 n, vec3 v, vec3 l, float nDotV, float nDotL, vec3 f0, vec3 diffuse, float roughness)
{
	vec3 h = normalize(v + l);
	float nDotH = clamp(dot(n, h), 0.0, 1.0);
	float alpha = roughness * roughness;
	float a2 = alpha * alpha;
	float d = nDotH * nDotH * (a2 - 1.0) + 1.0;
	float distribution = a2 / (PI * d * d);
	// Height-correlated Smith visibility, including the BRDF denominator.
	float gv = nDotL * sqrt(nDotV * nDotV * (1.0 - a2) + a2);
	float gl = nDotV * sqrt(nDotL * nDotL * (1.0 - a2) + a2);
	float visibility = 0.5 / max(gv + gl, 1e-5);
	vec3 f = Fresnel(f0, dot(v, h));
	return (1.0 - f) * diffuse / PI + f * (distribution * visibility);
}

vec3 EnvironmentBRDF(vec3 f0, float nDotV, float roughness)
{
	// Lazarov's analytic approximation to the split-sum GGX integration LUT.
	vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
	float a = min(r.x * r.x, exp2(-9.28 * nDotV)) * r.x + r.y;
	vec2 ab = vec2(-1.04, 1.04) * a + r.zw;
	return max(f0 * ab.x + ab.y, vec3(0.0));
}

vec3 Radiance(vec3 direction)
{
	if (u_Frame.Options.w == 0)
		return mix(vec3(0.10, 0.08, 0.07), vec3(0.45, 0.55, 0.75), direction.y * 0.5 + 0.5);
	return textureLod(sampler2D(u_Panorama, u_PanoramaSampler), PanoramaUV(direction), 0.0).rgb;
}

vec3 ShadeSurface(vec3 position, vec3 n, float roughness, vec4 base, vec3 color, float ao)
{
	vec3 v = normalize(u_Frame.Eye.xyz - position);
	float intensity = u_Frame.Environment.x;
	float nDotV = clamp(dot(n, v), 0.001, 1.0);
	vec3 f0 = mix(vec3(0.04), base.rgb, base.a);
	vec3 diffuse = (1.0 - base.a) * base.rgb;

	for (int i = 0; i < u_Frame.Options.x; ++i)
	{
		vec3 l = u_Frame.Lights[i].Direction.xyz;
		float nDotL = max(dot(n, l), 0.0);
		if (nDotL > 0.0)
		{
			float shadow = 1.0;
			if (i == 0 && u_Frame.Options.y != 0)
				shadow = ShadowVisibility(position, n, nDotL);
			color += DirectBRDF(n, v, l, nDotV, nDotL, f0, diffuse, roughness)
				* u_Frame.Lights[i].Radiance.rgb * (nDotL * shadow);
		}
	}

	ivec2 tile = ivec2(gl_FragCoord.xy) / u_Frame.Grid.w;
	int start = (tile.y * u_Frame.Grid.z + tile.x) * u_Frame.Grid.y;
	for (int word = 0; word < u_Frame.Grid.y; ++word)
	{
		uint mask = u_Masks[start + word];
		while (mask != 0u)
		{
			int index = word * 32 + findLSB(mask);
			mask &= mask - 1u;
			LocalLight light = u_Frame.Locals[index];
			vec3 delta = light.Position.xyz - position;
			float distanceSquared = dot(delta, delta);
			float rangeSquared = light.Position.w * light.Position.w;
			if (distanceSquared >= rangeSquared || distanceSquared < 1e-10)
				continue;
			vec3 l = delta * inversesqrt(distanceSquared);
			float nDotL = dot(n, l);
			if (nDotL <= 0.0)
				continue;

			float ratio = distanceSquared / rangeSquared;
			float window = 1.0 - ratio * ratio;
			float falloff = window * window / max(0.01, distanceSquared);
			if (light.Direction.w >= 0.0)
			{
				float angle = dot(light.Direction.xyz, -l);
				float width = max(1e-6, light.Radiance.w - light.Direction.w);
				falloff *= smoothstep(0.0, width, angle - light.Direction.w);
			}
			color += DirectBRDF(n, v, l, nDotV, nDotL, f0, diffuse, roughness)
				* light.Radiance.rgb * (nDotL * falloff);
		}
	}

	vec3 reflection = reflect(-v, n);
	vec3 irradiance, specular;
	if (u_Frame.Options.w != 0)
	{
		irradiance = textureLod(sampler2D(u_Diffuse, u_PanoramaSampler), PanoramaUV(n), 0.0).rgb;
		float lod = roughness * u_Frame.Environment.z;
		specular = textureLod(sampler2D(u_Specular, u_PanoramaSampler), PanoramaUV(reflection), lod).rgb;
	}
	else
	{
		irradiance = Radiance(n);
		specular = Radiance(reflection);
	}

	vec3 brdf = EnvironmentBRDF(f0, nDotV, roughness);
	color += intensity * ao * (diffuse * (1.0 - brdf) * irradiance + brdf * specular);
	float transmittance = exp(-u_Frame.Fog.w * length(position - u_Frame.Eye.xyz));
	return mix(u_Frame.Fog.rgb, color, transmittance);
}
