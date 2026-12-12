#version 450

layout(location = 0) in vec2 v_UV;
layout(location = 0) out vec4 o_Color;
layout(binding = 0) uniform texture2D u_Source;
layout(binding = 1) uniform texture2D u_Detail;
layout(binding = 128) uniform sampler u_Linear;

// The first step takes a linear HDR threshold. Negative values select later steps.
layout(push_constant) uniform Bloom
{
	float Threshold;
} u_Bloom;

vec3 Sample(vec2 offset)
{
	return textureLod(sampler2D(u_Source, u_Linear), v_UV + offset, 0.0).rgb;
}

vec3 Diagonal(vec2 offset)
{
	vec2 mirrored = vec2(offset.x, -offset.y);
	return Sample(offset) + Sample(-offset) + Sample(mirrored) + Sample(-mirrored);
}

vec3 Tent(vec2 d)
{
	vec3 axis = Sample(vec2(d.x, 0)) + Sample(vec2(-d.x, 0))
		+ Sample(vec2(0, d.y)) + Sample(vec2(0, -d.y));
	return Sample(vec2(0)) * 0.25 + axis * 0.125 + Diagonal(d) * 0.0625;
}

void main()
{
	vec2 pixel = 1.0 / vec2(textureSize(sampler2D(u_Source, u_Linear), 0));
	vec3 color;
	if (u_Bloom.Threshold == -2.0)
	{
		// Blend instead of adding so constant radiance is preserved at every resolution.
		vec3 detail = textureLod(sampler2D(u_Detail, u_Linear), v_UV, 0.0).rgb;
		color = mix(detail, Tent(pixel), 0.7);
	}
	else
	{
		// Thirteen taps cover five overlapping boxes. Limit subpixel flicker before thresholding.
		color = Tent(pixel * 2.0) * 0.5 + Diagonal(pixel) * 0.125;
		if (u_Bloom.Threshold > 0.0)
		{
			float peak = max(color.r, max(color.g, color.b));
			float knee = 0.5 * u_Bloom.Threshold;
			float excess = peak - u_Bloom.Threshold;
			float soft = clamp(excess + knee, 0.0, 2.0 * knee);
			float contribution = max(excess, soft * soft / max(4.0 * knee, 1e-6));
			color *= contribution / max(peak, 1e-6);
		}
	}
	o_Color = vec4(color, 1.0);
}
