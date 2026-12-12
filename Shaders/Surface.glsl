// Vertex stream 1 advances once per instance. Keep the four transform columns
// and three material vectors in sync with SurfaceData in SceneRenderer.cpp.
layout(location = 3) in mat4 a_Model;
layout(location = 7) in vec4 a_BaseColor;
layout(location = 8) in vec4 a_Properties;
layout(location = 9) in vec4 a_Emission;

struct Influence
{
	uvec4 Joints;
	vec4 Weights;
};

layout(std430, binding = 3) readonly buffer Skin
{
	Influence u_Skin[];
};

layout(std430, set = 1, binding = 0) readonly buffer Palettes
{
	mat4 u_Palette[];
};

mat4 ModelMatrix()
{
	// w = 0 for a rigid instance, otherwise one plus its palette start.
	if (a_Emission.w == 0.0)
		return a_Model;
	uint first = uint(a_Emission.w) - 1u;
	Influence vertex = u_Skin[gl_VertexIndex];
	mat4 skin = mat4(0.0);
	for (int i = 0; i < 4; ++i)
		skin += u_Palette[first + vertex.Joints[i]] * vertex.Weights[i];
	return a_Model * skin;
}
