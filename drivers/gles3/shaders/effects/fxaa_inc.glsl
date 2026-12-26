// FXAA 3.11 as Forward+ and Mobile run it in their tonemap pass (renderer_rd/shaders/effects/tonemap.glsl), which is
// Simon Rodriguez's compact version (MIT, Copyright (c) 2017, https://github.com/kosua20/Rendu) of NVIDIA's FXAA 3.11
// by Timothy Lottes (BSD 3-Clause, Copyright (c) 2014-2015, NVIDIA CORPORATION); both license texts are in that file.
//
// Changed here: the Compatibility renderer's buffers hold sRGB-encoded color, so luma is taken from it as it is, where
// the other renderers take the square root of the luma of linear light. The other renderers blend by reading between
// two texels of linear light; reading between two encoded texels darkens a bright edge, so the two are mixed here in
// linear light instead, from the neighbors already read. FXAA_FETCH(uv) reads the source, decoded from the luminance
// multiplier. 5 fetches for a pixel away from edges (the pass's own one included), and at most 31 on one.

#define FXAA_EDGE_THRESHOLD_MIN 0.0312
#define FXAA_EDGE_THRESHOLD_MAX 0.125
#define FXAA_ITERATIONS 12
#define FXAA_SUBPIXEL_QUALITY 0.75

float fxaa_luma(vec3 p_rgb) {
	return dot(p_rgb, vec3(0.299, 0.587, 0.114));
}

// How many texels the edge search steps at its p_step-th fetch: 1, 1, 1, 1, 1, 1.5, 2, 2, 2, 2, 4, 8.
float fxaa_quality(int p_step) {
	if (p_step < 5) {
		return 1.0;
	}
	if (p_step == 5) {
		return 1.5;
	}
	if (p_step < 10) {
		return 2.0;
	}
	return p_step < 11 ? 4.0 : 8.0;
}

// The exact sRGB curve: tonemap_inc.glsl's approximations do not invert each other near black.
vec3 fxaa_decode(vec3 p_color) {
	return mix(pow((max(p_color, vec3(0.0)) + 0.055) / 1.055, vec3(2.4)), p_color / 12.92, lessThan(p_color, vec3(0.04045)));
}

vec3 fxaa_encode(vec3 p_color) {
	return mix(1.055 * pow(p_color, vec3(1.0 / 2.4)) - 0.055, p_color * 12.92, lessThan(p_color, vec3(0.0031308)));
}

// p_color is the pixel at p_uv; r_uv is where the returned color was blended from, p_uv when there is no edge.
vec3 do_fxaa(vec3 p_color, vec2 p_uv, out vec2 r_uv) {
	vec2 pixel_size = 1.0 / vec2(textureSize(source_color, 0).xy);
	r_uv = p_uv;

	vec3 color_up = FXAA_FETCH(p_uv + vec2(0.0, pixel_size.y));
	vec3 color_down = FXAA_FETCH(p_uv - vec2(0.0, pixel_size.y));
	vec3 color_left = FXAA_FETCH(p_uv - vec2(pixel_size.x, 0.0));
	vec3 color_right = FXAA_FETCH(p_uv + vec2(pixel_size.x, 0.0));
	float luma_up = fxaa_luma(color_up);
	float luma_down = fxaa_luma(color_down);
	float luma_left = fxaa_luma(color_left);
	float luma_right = fxaa_luma(color_right);
	float luma_center = fxaa_luma(p_color);

	float luma_min = min(luma_center, min(min(luma_up, luma_down), min(luma_left, luma_right)));
	float luma_max = max(luma_center, max(max(luma_up, luma_down), max(luma_left, luma_right)));
	float luma_range = luma_max - luma_min;
	if (luma_range < max(FXAA_EDGE_THRESHOLD_MIN, luma_max * FXAA_EDGE_THRESHOLD_MAX)) {
		return p_color;
	}

	float luma_down_left = fxaa_luma(FXAA_FETCH(p_uv + vec2(-pixel_size.x, -pixel_size.y)));
	float luma_up_right = fxaa_luma(FXAA_FETCH(p_uv + vec2(pixel_size.x, pixel_size.y)));
	float luma_up_left = fxaa_luma(FXAA_FETCH(p_uv + vec2(-pixel_size.x, pixel_size.y)));
	float luma_down_right = fxaa_luma(FXAA_FETCH(p_uv + vec2(pixel_size.x, -pixel_size.y)));

	float luma_down_up = luma_down + luma_up;
	float luma_left_right = luma_left + luma_right;
	float luma_left_corners = luma_down_left + luma_up_left;
	float luma_down_corners = luma_down_left + luma_down_right;
	float luma_right_corners = luma_down_right + luma_up_right;
	float luma_up_corners = luma_up_right + luma_up_left;

	float edge_horizontal = abs(-2.0 * luma_left + luma_left_corners) + abs(-2.0 * luma_center + luma_down_up) * 2.0 + abs(-2.0 * luma_right + luma_right_corners);
	float edge_vertical = abs(-2.0 * luma_up + luma_up_corners) + abs(-2.0 * luma_center + luma_left_right) * 2.0 + abs(-2.0 * luma_down + luma_down_corners);
	bool is_horizontal = edge_horizontal >= edge_vertical;

	float step_length = is_horizontal ? pixel_size.y : pixel_size.x;
	float luma1 = is_horizontal ? luma_down : luma_left;
	float luma2 = is_horizontal ? luma_up : luma_right;
	float gradient1 = luma1 - luma_center;
	float gradient2 = luma2 - luma_center;
	bool is_1_steepest = abs(gradient1) >= abs(gradient2);
	float gradient_scaled = 0.25 * max(abs(gradient1), abs(gradient2));

	float luma_local_average;
	if (is_1_steepest) {
		step_length = -step_length;
		luma_local_average = 0.5 * (luma1 + luma_center);
	} else {
		luma_local_average = 0.5 * (luma2 + luma_center);
	}

	// Half a texel onto the edge, then along it both ways until it ends.
	vec2 current_uv = p_uv;
	if (is_horizontal) {
		current_uv.y += step_length * 0.5;
	} else {
		current_uv.x += step_length * 0.5;
	}
	vec2 offset = is_horizontal ? vec2(pixel_size.x, 0.0) : vec2(0.0, pixel_size.y);
	vec2 uv1 = current_uv - offset * fxaa_quality(0);
	vec2 uv2 = current_uv + offset * fxaa_quality(0);
	float luma_end1 = fxaa_luma(FXAA_FETCH(uv1)) - luma_local_average;
	float luma_end2 = fxaa_luma(FXAA_FETCH(uv2)) - luma_local_average;
	bool reached1 = abs(luma_end1) >= gradient_scaled;
	bool reached2 = abs(luma_end2) >= gradient_scaled;

	if (!reached1) {
		uv1 -= offset * fxaa_quality(1);
	}
	if (!reached2) {
		uv2 += offset * fxaa_quality(1);
	}

	if (!(reached1 && reached2)) {
		for (int i = 2; i < FXAA_ITERATIONS; i++) {
			if (!reached1) {
				luma_end1 = fxaa_luma(FXAA_FETCH(uv1)) - luma_local_average;
			}
			if (!reached2) {
				luma_end2 = fxaa_luma(FXAA_FETCH(uv2)) - luma_local_average;
			}
			reached1 = abs(luma_end1) >= gradient_scaled;
			reached2 = abs(luma_end2) >= gradient_scaled;
			if (!reached1) {
				uv1 -= offset * fxaa_quality(i);
			}
			if (!reached2) {
				uv2 += offset * fxaa_quality(i);
			}
			if (reached1 && reached2) {
				break;
			}
		}
	}

	float distance1 = is_horizontal ? (p_uv.x - uv1.x) : (p_uv.y - uv1.y);
	float distance2 = is_horizontal ? (uv2.x - p_uv.x) : (uv2.y - p_uv.y);
	bool is_direction1 = distance1 < distance2;
	float pixel_offset = -min(distance1, distance2) / (distance1 + distance2) + 0.5;

	bool is_luma_center_smaller = luma_center < luma_local_average;
	bool correct_variation = ((is_direction1 ? luma_end1 : luma_end2) < 0.0) != is_luma_center_smaller;
	float final_offset = correct_variation ? pixel_offset : 0.0;

	float luma_average = (1.0 / 12.0) * (2.0 * (luma_down_up + luma_left_right) + luma_left_corners + luma_right_corners);
	float sub_pixel_offset1 = clamp(abs(luma_average - luma_center) / luma_range, 0.0, 1.0);
	float sub_pixel_offset2 = (-2.0 * sub_pixel_offset1 + 3.0) * sub_pixel_offset1 * sub_pixel_offset1;
	final_offset = max(final_offset, sub_pixel_offset2 * sub_pixel_offset2 * FXAA_SUBPIXEL_QUALITY);

	if (final_offset <= 0.0) {
		return p_color;
	}
	if (is_horizontal) {
		r_uv.y += final_offset * step_length;
	} else {
		r_uv.x += final_offset * step_length;
	}
	vec3 neighbor = is_horizontal ? (is_1_steepest ? color_down : color_up) : (is_1_steepest ? color_left : color_right);
	return fxaa_encode(mix(fxaa_decode(p_color), fxaa_decode(neighbor), final_offset));
}
