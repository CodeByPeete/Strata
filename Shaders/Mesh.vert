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

layout(location = 3) flat out vec4 v_BaseColor;
layout(location = 4) flat out vec4 v_Properties;
layout(location = 5) flat out vec4 v_Emission;

vec3 TransformNormal(mat3 model, vec3 normal)
{
	// The cofactor matrix is det(M) * inverse(transpose(M)), even as one scale goes to zero.
	mat3 cofactor = mat3(cross(model[1], model[2]), cross(model[2], model[0]), cross(model[0], model[1]));
	vec3 result = cofactor * normal;
	if (dot(model[0], cofactor[0]) < 0.0)
		result = -result;
	float size = dot(result, result);
	return size > 1e-30 && !isinf(size) ? result * inversesqrt(size) : normal;
}

void main()
{
	mat4 model = ModelMatrix();
	vec4 world = model * vec4(a_Position, 1.0);
	gl_Position = u_Frame.ViewProjection * world;
	v_World = world.xyz;
	v_Normal = TransformNormal(mat3(model), a_Normal);
	v_UV = a_UV;
	v_Emission = a_Emission;
	v_Properties = a_Properties;
	v_BaseColor = a_BaseColor;
}
