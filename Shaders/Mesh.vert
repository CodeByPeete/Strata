#version 450
#extension GL_GOOGLE_include_directive : require
#include "Frame.glsl"
#include "Surface.glsl"

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec2 a_UV;
layout(location = 0) out vec3 v_World;
layout(location = 1) out vec3 v_Normal;
layout(location = 2) out vec2 v_UV;

void main()
{
	vec4 world = u_Surface.Model * vec4(a_Position, 1.0);
	gl_Position = u_Frame.ViewProjection * world;
	v_World = world.xyz;
	v_Normal = transpose(inverse(mat3(u_Surface.Model))) * a_Normal;
	v_UV = a_UV;
}
