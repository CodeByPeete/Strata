#version 450
#extension GL_GOOGLE_include_directive : require
#include "Frame.glsl"
#include "Environment.glsl"

layout(location = 0) in vec2 v_UV;
layout(location = 0) out vec4 o_Color;
layout(binding = 0) uniform texture2D u_Depth;
layout(binding = 1) uniform texture2D u_Normal;
layout(binding = 2) uniform texture2D u_Base;
layout(binding = 3) uniform texture2D u_Emission;
layout(binding = 4) uniform texture2D u_Occlusion;
layout(binding = 5) uniform texture2D u_Shadow;
layout(binding = 6) uniform texture2D u_Panorama;
layout(binding = 7) uniform texture2D u_Diffuse;
layout(binding = 8) uniform texture2D u_Specular;
layout(binding = 128) uniform sampler u_Point;
layout(binding = 129) uniform samplerShadow u_Compare;
layout(binding = 130) uniform sampler u_PanoramaSampler;

float ShadowVisibility(vec3 position, vec3 normal, float nDotL)
{
	float texelSize = u_Frame.Environment.w;
	vec3 biased = position + normal * texelSize * (0.25 + 2.0 * (1.0 - nDotL));
	vec3 shadow = (u_Frame.LightViewProjection * vec4(biased, 1.0)).xyz;
	float edge = max(abs(shadow.x), abs(shadow.y));
	if (edge >= 1.0 || shadow.z <= 0.0 || shadow.z >= 1.0)
		return 1.0;

	vec2 uv = shadow.xy * vec2(0.5, -0.5) + 0.5;
	vec2 stepUV = 1.0 / vec2(textureSize(sampler2DShadow(u_Shadow, u_Compare), 0));

	// Nine bilinear PCF taps with separable tent weights soften the light's edges.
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
	return mix(visibility / 16.0, 1.0, smoothstep(0.9, 1.0, edge));
}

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
	float nDotV = clamp(dot(n, v), 0.001, 1.0);
	vec3 f0 = mix(vec3(0.04), base.rgb, base.a);
	vec3 diffuse = (1.0 - base.a) * base.rgb;
	vec3 color = textureLod(sampler2D(u_Emission, u_Point), v_UV, 0.0).rgb;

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

	float ao = u_Frame.Options.z != 0 ? AmbientVisibility(length(position - u_Frame.Eye.xyz)) : 1.0;
	vec3 brdf = EnvironmentBRDF(f0, nDotV, roughness);
	return color + intensity * ao * (diffuse * (1.0 - brdf) * irradiance + brdf * specular);
}

void main()
{
	o_Color = vec4(clamp(Shade(), 0.0, 65504.0), 1.0);
}
