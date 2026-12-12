#version 450

layout(binding = 0) uniform texture2D u_Font;
layout(binding = 128) uniform sampler u_Linear;
layout(location = 0) in vec2 v_Coord;
layout(location = 1) flat in vec3 v_Shape;
layout(location = 2) flat in vec4 v_Color;
layout(location = 0) out vec4 o_Color;

// Overlay colors are in display space. The target has already been tone mapped.
void main()
{
	float coverage;
	if (v_Shape.z < 0.0)
		coverage = textureLod(sampler2D(u_Font, u_Linear), v_Coord, 0.0).r;
	else
	{
		vec2 q = abs(v_Coord) - v_Shape.xy + v_Shape.z;
		float distance = length(max(q, vec2(0))) + min(max(q.x, q.y), 0.0) - v_Shape.z;
		coverage = clamp(0.5 - distance / max(fwidth(distance), 1e-5), 0.0, 1.0);
	}
	o_Color = vec4(v_Color.rgb, coverage * v_Color.a);
}
