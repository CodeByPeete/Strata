struct DirectionalLight
{
	vec4 Direction;
	vec4 Radiance;
};

struct LocalLight
{
	vec4 Position;      // xyz world position, w range
	vec4 Direction;     // xyz light forward, w outer cosine (-1 for point lights)
	vec4 Radiance;      // rgb color * intensity, w inner cosine
};

// std140 mirror of FrameData in RenderData.h. All coordinates are world space.
layout(std140, binding = 256) uniform Frame
{
	mat4 ViewProjection;
	mat4 InverseViewProjection;
	mat4 LightViewProjection[4];
	vec4 Eye;           // xyz position, w focal length in pixels
	vec4 Background;    // rgb linear, w backdrop mode (-1 gradient, 0 flat, 1 sky)
	vec4 Environment;   // intensity, exposure, specular max LOD, shadow texel size in meters
	ivec4 Options;      // directional count, shadow levels, SSAO, panorama loaded
	vec4 Post;          // bloom strength, bloom threshold, shadow softness, unused
	vec4 Fog;           // linear RGB and exponential density in 1/m
	ivec4 Grid;         // local count, mask words per tile, tile columns, tile size
	DirectionalLight Lights[8];
	LocalLight Locals[256];
} u_Frame;

vec3 WorldPosition(vec2 uv, float depth)
{
	vec4 p = u_Frame.InverseViewProjection * vec4(uv * vec2(2.0, -2.0) + vec2(-1.0, 1.0), depth, 1.0);
	return p.xyz / p.w;
}
