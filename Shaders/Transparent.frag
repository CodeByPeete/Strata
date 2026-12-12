#version 450
#extension GL_GOOGLE_include_directive : require

#include "Material.glsl"

#include "Frame.glsl"
#define LIGHT_SET 2
#include "Lighting.glsl"

layout(location = 0) out vec4 o_Color;

void main()
{
	vec4 base, surface;
	float opacity = SampleMaterial(base, surface);
	// The otherwise unused cutoff holds the transform handedness, doubled for two-sided glass.
	bool front = gl_FrontFacing == (v_Properties.w > 0.0);
	if (opacity <= 0.0 || (!front && abs(v_Properties.w) < 1.5))
		discard;
	vec3 normal = front ? surface.xyz : -surface.xyz;
	vec3 color = ShadeSurface(v_World, normal, surface.w, base, v_Emission.rgb, 1.0);
	o_Color = vec4(clamp(color, 0.0, 65504.0), opacity);
}
