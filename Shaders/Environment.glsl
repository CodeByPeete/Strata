const float PI = 3.14159265359;

vec2 PanoramaUV(vec3 direction)
{
	float azimuth = dot(direction.xz, direction.xz) > 1e-10 ? atan(direction.z, direction.x) : 0.0;
	return vec2(azimuth, asin(clamp(direction.y, -1.0, 1.0))) * vec2(0.5, -1.0) / PI + 0.5;
}
