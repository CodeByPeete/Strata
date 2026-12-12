struct DirectionalLight
{
	vec4 Direction;
	vec4 Radiance;
};

// std140 mirror of FrameData in RenderData.h. All coordinates are world space.
layout(std140, binding = 256) uniform Frame
{
	mat4 ViewProjection;
	mat4 InverseViewProjection;
	mat4 LightViewProjection;
	vec4 Eye;           // xyz position, w focal length in pixels
	vec4 Background;    // rgb linear, w backdrop mode (-1 gradient, 0 flat, 1 sky)
	vec4 Environment;   // intensity, exposure, specular max LOD, shadow texel size in meters
	ivec4 Options;      // number of lights, shadows, SSAO, panorama loaded
	DirectionalLight Lights[8];
} u_Frame;

vec3 WorldPosition(vec2 uv, float depth)
{
	vec4 p = u_Frame.InverseViewProjection * vec4(uv * vec2(2.0, -2.0) + vec2(-1.0, 1.0), depth, 1.0);
	return p.xyz / p.w;
}
