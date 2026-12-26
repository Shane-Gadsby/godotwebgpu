// The sRGB conversions the Compatibility renderer's shaders share.

// The sRGB curve, its linear toe included. This approximation expects non-negative input; negative input is undefined
// behavior.
vec3 linear_to_srgb(vec3 color) {
	return mix(vec3(1.055) * pow(color, vec3(0.416666667)) - vec3(0.055), color * 12.92, lessThan(color, vec3(0.0031308)));
}

// An approximation of the inverse: linear_to_srgb() gives a value back within half a step of 8 bits (up to 1.0), at the
// cost of no pow(). The cubic is from http://chilliant.blogspot.com/2012/08/srgb-approximations-for-hlsl.html; alone it
// is up to 5 steps out near black, which the two other slopes make up (they are below it from about 0.5 up, so colors
// above 1.0 decode as they always have).
// This approximation expects non-negative input; negative input behaves poorly.
vec3 srgb_to_linear(vec3 color) {
	vec3 cubic = color * (color * 0.305306011 + 0.682171111) + 0.012522878;
	return color * max(cubic, max(color * 0.63 + 0.039, vec3(0.081)));
}
