#version 450
#extension GL_GOOGLE_include_directive : require
#include "Surface.glsl"

layout(location = 0) in vec3 v_World;
layout(location = 1) in vec3 v_Normal;
layout(location = 2) in vec2 v_UV;
layout(location = 0) out vec4 o_BaseMetallic;
layout(location = 1) out vec4 o_NormalRoughness;
layout(location = 2) out vec4 o_Emission;
layout(binding = 0) uniform texture2D u_BaseColor;
layout(binding = 1) uniform texture2D u_MetallicRoughness;
layout(binding = 2) uniform texture2D u_NormalMap;
layout(binding = 128) uniform sampler u_Wrap;

vec3 MapNormal(vec3 normal)
{
	// Derive the cotangent frame per fragment, including mirrored UVs.
	vec3 dx = dFdx(v_World);
	vec3 dy = dFdy(v_World);
	vec2 du = dFdx(v_UV);
	vec2 dv = dFdy(v_UV);
	vec3 perpendicularX = cross(dy, normal);
	vec3 perpendicularY = cross(normal, dx);
	vec3 t = perpendicularX * du.x + perpendicularY * dv.x;
	vec3 b = perpendicularX * du.y + perpendicularY * dv.y;
	float scale = max(dot(t, t), dot(b, b));
	if (scale < 1e-20)
		return normal;
	vec3 map = texture(sampler2D(u_NormalMap, u_Wrap), v_UV).xyz * 2.0 - 1.0;
	return normalize((map.x * t + map.y * b) * inversesqrt(scale) + map.z * normal);
}

void main()
{
	vec4 albedo = texture(sampler2D(u_BaseColor, u_Wrap), v_UV) * u_Surface.BaseColor;
	vec2 factors = texture(sampler2D(u_MetallicRoughness, u_Wrap), v_UV).bg * u_Surface.Properties.xy;
	vec3 normal = normalize(v_Normal);
	if (u_Surface.Properties.z > 0.0)
		normal = MapNormal(normal);

	if (albedo.a < u_Surface.Properties.w)
		discard;

	o_BaseMetallic = vec4(albedo.rgb, clamp(factors.x, 0.0, 1.0));
	o_NormalRoughness = vec4(normal, clamp(factors.y, 0.06, 1.0));
	o_Emission = vec4(u_Surface.Emission.rgb, 1.0);
}
