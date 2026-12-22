// Shared by the 2D global illumination passes (canvas_gi_jfa.glsl, canvas_gi_cascade.glsl; board task 545,
// webgpu_site/LIGHTING_2D_DESIGN.md section 6.5). The texture layouts are in renderer_rd/effects/canvas_gi.h.
//
// The capture holds, per GI pixel, premultiplied radiance (rgb: the light the pixel sends back) and opacity (a). One push constant
// block for every pass.

layout(push_constant, std430) uniform Params {
	ivec2 size; // texture size, padded so that every cascade tiles it exactly
	ivec2 content; // the GI resolution the scene is captured in (size minus padding)
	int cascade; // cascade pass: the cascade this dispatch computes. Jump flood pass: the jump
	int num_cascades;
	float l0; // length of cascade 0's ray interval, in GI pixels
	int steps; // trace iterations per interval, at most
	int bilinear_fix; // 0: hardware bilinear merge, 1: four reprojected rays per merge
	int mode; // jump flood pass: 0 seeds from the capture, 1 jumps
	ivec2 pad;
}
params;

const float TAU = 6.28318530718;

// A jump flood seed is stored as (x / 64, x mod 64, y / 64, y mod 64), so that the coordinate is exact in half floats up to 131072
// where a half float alone loses the units past 2048. Nothing there: x / 64 below zero.
const vec4 SEED_NONE = vec4(-1.0, 0.0, 0.0, 0.0);

vec4 seed_encode(ivec2 p_texel) {
	vec2 hi = floor(vec2(p_texel) / 64.0);
	vec2 lo = vec2(p_texel) - hi * 64.0;
	return vec4(hi.x, lo.x, hi.y, lo.y);
}

bool seed_valid(vec4 p_seed) {
	return p_seed.x >= 0.0;
}

vec2 seed_decode(vec4 p_seed) {
	return vec2(p_seed.x * 64.0 + p_seed.y, p_seed.z * 64.0 + p_seed.w);
}
