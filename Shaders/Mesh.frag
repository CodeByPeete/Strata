#version 450
#extension GL_GOOGLE_include_directive : require

#include "Material.glsl"

layout(location = 0) out vec4 o_BaseMetallic;
layout(location = 1) out vec4 o_NormalRoughness;
layout(location = 2) out vec4 o_Emission;

void main()
{
	float opacity = SampleMaterial(o_BaseMetallic, o_NormalRoughness);
	if (opacity < v_Properties.w)
		discard;
	o_Emission = vec4(v_Emission.rgb, 1.0);
}
