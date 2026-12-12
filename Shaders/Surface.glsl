layout(push_constant) uniform Surface
{
	mat4 Model;
	vec4 BaseColor;
	vec4 Properties; // metalness, roughness, normal texture enabled
	vec4 Emission;
} u_Surface;
