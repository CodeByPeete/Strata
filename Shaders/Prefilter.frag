#version 450
#extension GL_GOOGLE_include_directive : require
#include "Environment.glsl"

layout(location = 0) in vec2 v_UV;
layout(location = 0) out vec4 o_Color;
layout(binding = 0) uniform texture2D u_Panorama;
layout(binding = 128) uniform sampler u_Linear;
layout(push_constant) uniform Prefilter
{
	float Roughness;
} u_Filter;

void main()
{
	vec2 angle = (v_UV - 0.5) * vec2(2.0, -1.0) * PI;
	vec3 normal = vec3(cos(angle.x) * cos(angle.y), sin(angle.y), sin(angle.x) * cos(angle.y));
	vec3 tangent = vec3(-sin(angle.x), 0.0, cos(angle.x));
	mat3 basis = mat3(tangent, cross(normal, tangent), normal);

	bool diffuse = u_Filter.Roughness < 0.0;
	float alpha = u_Filter.Roughness * u_Filter.Roughness;
	// Hammersley points sample a cosine hemisphere or the GGX half-vector distribution.
	uint count = diffuse ? 256u : 96u;
	vec4 sum = vec4(0.0);
	for (uint i = 0u; i < count; ++i)
	{
		float phi = (float(i) + 0.5) * (2.0 * PI / float(count));
		float xi = float(bitfieldReverse(i)) * 2.3283064365386963e-10;
		float cosTheta = diffuse ? sqrt(1.0 - xi) : sqrt((1.0 - xi) / (1.0 + (alpha * alpha - 1.0) * xi));
		float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
		vec3 sampleVector = basis * vec3(vec2(cos(phi), sin(phi)) * sinTheta, cosTheta);
		vec3 light = diffuse ? sampleVector : reflect(-normal, sampleVector);
		float weight = diffuse ? 1.0 : max(dot(normal, light), 0.0);
		vec3 radiance = textureLod(sampler2D(u_Panorama, u_Linear), PanoramaUV(light), 0.0).rgb;
		// Limit isolated sun texels. The direct light models the sun separately.
		sum += vec4(min(radiance, vec3(24.0)), 1.0) * weight;
	}

	o_Color = vec4(sum.rgb / max(sum.a, 1e-5), 1.0);
}
