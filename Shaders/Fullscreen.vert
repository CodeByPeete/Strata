#version 450

layout(location = 0) out vec2 v_UV;

void main()
{
	// NVRHI's viewport has a negative Vulkan height. UV (0,0) is top left.
	v_UV = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	gl_Position = vec4(v_UV * vec2(2.0, -2.0) + vec2(-1.0, 1.0), 0.0, 1.0);
}
