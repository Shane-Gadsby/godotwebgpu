#[vertex]

#version 450

#VERSION_DEFINES

void main() {
	vec2 base_arr[3] = vec2[](vec2(-1.0, -1.0), vec2(-1.0, 3.0), vec2(3.0, -1.0));
	gl_Position = vec4(base_arr[gl_VertexIndex], 0.0, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

// Keep in sync with CameraFinish::FinishPushConstant (camera_finish.h).
#define MODE_NOISE_REDUCTION 0
#define MODE_SHARPEN 1
#define MODE_OVERLAY 2
#define MODE_SHARPEN_H 3
#define MODE_SHARPEN_V 4
#define MODE_NOISE_REDUCTION_H 5
#define MODE_NOISE_REDUCTION_V 6

#define FLAG_LINEAR_INPUT (1 << 0)
#define FLAG_NR_CHROMA_ONLY (1 << 1)
#define FLAG_ZEBRAS (1 << 2)
#define FLAG_ZEBRAS_SECOND (1 << 3)
#define FLAG_FOCUS_PEAKING (1 << 4)
#define FLAG_FALSE_COLOR (1 << 5)
#define FLAG_HISTOGRAM (1 << 6)
#define FLAG_HISTOGRAM_RGB (1 << 7)

layout(push_constant, std430) uniform Params {
	vec2 pixel_size;
	uint mode;
	uint flags;

	float nr_spatial_sigma;
	float nr_range_sigma;
	float sharpen_amount;
	float sharpen_sigma;

	float sharpen_halo;
	float time;
	float zebras_level; // Luma, 0-1.
	float zebras_second_level;

	float stripe_period; // Pixels.
	float peaking_threshold;
	float histogram_opacity;
	float pad;

	vec4 peaking_color;
	vec4 histogram_rect; // x0, y0, x1, y1 in pixels, y down.

	vec4 zebras_color; // Display-encoded; .a unused.
	vec4 zebras_second_color;
}
params;

layout(set = 0, binding = 0) uniform sampler2D source_color;

// Written by camera_histogram.glsl: 256 bins of R', G', B' and Y' interleaved, then the largest bin of each.
layout(set = 0, binding = 1, std430) restrict readonly buffer Histogram {
	uint data[];
}
histogram;

// The first of a separable effect's two passes, read by the second. A white texture in the other modes.
layout(set = 0, binding = 2) uniform sampler2D pass_h;

layout(location = 0) out vec4 frag_color;

#define CF_SOURCE source_color
#define CF_PIXEL_SIZE params.pixel_size
#define CF_LINEAR_INPUT bool(params.flags & FLAG_LINEAR_INPUT)

#include "camera_finish_inc.glsl"

// The square kernels of camera_finish_inc.glsl are used at one tap per side (9 fetches). Wider ones are drawn as a
// horizontal pass into pass_h and a vertical pass over it, with the same taps (cf_taps and the spacing), as
// Compatibility does (drivers/gles3/shaders/effects/camera_finish.glsl).

// The unsharp mask's Gaussian separates exactly: exp(-(x^2 + y^2)) = exp(-x^2) exp(-y^2). The first pass keeps the
// horizontal blur of luma in a float target (R16F); the second blurs that vertically.
float cf_blur_1d(sampler2D p_source, vec2 p_pos, vec2 p_axis, float p_sigma, bool p_luma_in_red) {
	int taps = cf_taps(p_sigma);
	float step_px = 2.0 * p_sigma / float(taps);
	float inv_2ss = 1.0 / (2.0 * p_sigma * p_sigma);
	float sum = 0.0;
	float weight = 0.0;
	for (int i = -taps; i <= taps; i++) {
		float offset = float(i) * step_px;
		float w = exp(-offset * offset * inv_2ss);
		vec4 tap = textureLod(p_source, (p_pos + p_axis * offset) * CF_PIXEL_SIZE, 0.0);
		sum += (p_luma_in_red ? tap.r : dot(cf_to_display(tap.rgb), CF_LUMA_709)) * w;
		weight += w;
	}
	return sum / weight;
}

// cf_sharpen(), with the blur's second half from pass_h and the center shared with the 3x3 neighborhood.
vec3 cf_sharpen_v(vec3 p_center, vec2 p_pos, float p_amount, float p_sigma, float p_halo) {
	float y = dot(p_center, CF_LUMA_709);
	float blur = cf_blur_1d(pass_h, p_pos, vec2(0.0, 1.0), p_sigma, true);
	float reach = max(1.0, p_sigma);
	float lo = y;
	float hi = y;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			if (i == 0 && j == 0) {
				continue;
			}
			float n = dot(cf_fetch(p_pos + vec2(float(i), float(j)) * reach), CF_LUMA_709);
			lo = min(lo, n);
			hi = max(hi, n);
		}
	}
	float range = hi - lo;
	float sharpened = clamp(y + p_amount * (y - blur), lo - p_halo * range, hi + p_halo * range);
	return p_center + vec3(sharpened - y);
}

// A bilateral filter does not separate exactly. The second pass filters the first pass's result and measures its range
// differences against the unfiltered center, with a narrower range sigma to make up for the values it sees being less
// noisy than the square kernel's. CF_NR_V_RANGE is the factor that came closest to the square kernel (task 897).
#define CF_NR_V_RANGE 0.8
// pass_h holds Y'CbCr with the chroma moved into [0, 1], so an unsigned target keeps it.
const vec3 CF_CHROMA_BIAS = vec3(0.0, 0.5, 0.5);

// p_first: the horizontal pass over the image; otherwise the vertical one over pass_h.
vec3 cf_bilateral_1d(vec3 p_center, vec2 p_pos, vec2 p_axis, float p_spatial_sigma, float p_range_sigma, bool p_chroma_only, bool p_first) {
	int taps = cf_taps(p_spatial_sigma);
	float step_px = 2.0 * p_spatial_sigma / float(taps);
	float inv_2ss = 1.0 / (2.0 * p_spatial_sigma * p_spatial_sigma);
	float inv_2rl = 1.0 / (2.0 * p_range_sigma * p_range_sigma);
	float inv_2rc = inv_2rl * 0.25; // Chroma range sigma is twice the luma's.

	float luma_sum = 0.0;
	float luma_weight = 0.0;
	vec2 chroma_sum = vec2(0.0);
	float chroma_weight = 0.0;
	for (int i = -taps; i <= taps; i++) {
		float offset = float(i) * step_px;
		vec3 tap;
		if (!p_first) {
			tap = textureLod(pass_h, (p_pos + p_axis * offset) * CF_PIXEL_SIZE, 0.0).rgb - CF_CHROMA_BIAS;
		} else if (i == 0) {
			tap = p_center; // Already fetched.
		} else {
			tap = cf_rgb_to_ycc(cf_fetch(p_pos + p_axis * offset));
		}
		vec3 d = tap - p_center;
		float ws = exp(-offset * offset * inv_2ss);
		float wl = ws * exp(-d.x * d.x * inv_2rl);
		float wc = ws * exp(-dot(d, d) * inv_2rc);
		luma_sum += tap.x * wl;
		luma_weight += wl;
		chroma_sum += tap.yz * wc;
		chroma_weight += wc;
	}
	return vec3(p_chroma_only ? p_center.x : luma_sum / luma_weight, chroma_sum / chroma_weight);
}

void main() {
	vec2 pos = gl_FragCoord.xy;
	vec4 source = textureLod(source_color, pos * params.pixel_size, 0.0);

	if (params.mode == MODE_NOISE_REDUCTION) {
		vec3 c = cf_noise_reduction(pos, params.nr_spatial_sigma, params.nr_range_sigma, bool(params.flags & FLAG_NR_CHROMA_ONLY));
		frag_color = vec4(cf_from_display(c), source.a);
		return;
	}
	if (params.mode == MODE_SHARPEN) {
		vec3 c = cf_sharpen(pos, params.sharpen_amount, params.sharpen_sigma, params.sharpen_halo);
		frag_color = vec4(cf_from_display(c), source.a);
		return;
	}

	if (params.mode == MODE_SHARPEN_H) {
		frag_color = vec4(cf_blur_1d(source_color, pos, vec2(1.0, 0.0), params.sharpen_sigma, false), 0.0, 0.0, 1.0);
		return;
	}
	if (params.mode == MODE_SHARPEN_V) {
		vec3 c = cf_sharpen_v(cf_to_display(source.rgb), pos, params.sharpen_amount, params.sharpen_sigma, params.sharpen_halo);
		frag_color = vec4(cf_from_display(c), source.a);
		return;
	}

	if (params.mode == MODE_NOISE_REDUCTION_H) {
		vec3 center = cf_rgb_to_ycc(cf_to_display(source.rgb));
		frag_color = vec4(cf_bilateral_1d(center, pos, vec2(1.0, 0.0), params.nr_spatial_sigma, params.nr_range_sigma, bool(params.flags & FLAG_NR_CHROMA_ONLY), true) + CF_CHROMA_BIAS, 1.0);
		return;
	}
	if (params.mode == MODE_NOISE_REDUCTION_V) {
		vec3 center = cf_rgb_to_ycc(cf_to_display(source.rgb));
		vec3 c = cf_ycc_to_rgb(cf_bilateral_1d(center, pos, vec2(0.0, 1.0), params.nr_spatial_sigma, params.nr_range_sigma * CF_NR_V_RANGE, bool(params.flags & FLAG_NR_CHROMA_ONLY), false));
		frag_color = vec4(cf_from_display(c), source.a);
		return;
	}

	// Overlays, measured on the display-encoded image as a camera's monitor measures its video signal.
	vec3 display = cf_to_display(source.rgb);
	float luma = dot(clamp(display, vec3(0.0), vec3(1.0)), CF_LUMA_709);
	vec3 result = display;

	if (bool(params.flags & FLAG_FALSE_COLOR)) {
		result = cf_false_color(luma * 100.0);
	}
	if (bool(params.flags & FLAG_ZEBRAS_SECOND) && abs(luma - params.zebras_second_level) <= 0.05 && cf_zebra_stripe(pos, params.stripe_period, params.time, -1.0)) {
		result = params.zebras_second_color.rgb;
	}
	if (bool(params.flags & FLAG_ZEBRAS) && luma >= params.zebras_level && cf_zebra_stripe(pos, params.stripe_period, params.time, 1.0)) {
		result = params.zebras_color.rgb;
	}
	if (bool(params.flags & FLAG_FOCUS_PEAKING) && cf_peaking_gradient(pos) >= params.peaking_threshold) {
		result = params.peaking_color.rgb;
	}

	if (bool(params.flags & FLAG_HISTOGRAM)) {
		vec4 rect = params.histogram_rect;
		if (pos.x >= rect.x && pos.x < rect.z && pos.y >= rect.y && pos.y < rect.w) {
			uint bin = min(uint((pos.x - rect.x) / (rect.z - rect.x) * 256.0), 255u);
			// Bar height as a fraction of the rect, measured up from its bottom edge at pixel centers.
			float height = (rect.w - pos.y) / (rect.w - rect.y);
			vec3 bars;
			if (bool(params.flags & FLAG_HISTOGRAM_RGB)) {
				for (uint c = 0u; c < 3u; c++) {
					float value = float(histogram.data[bin * 4u + c]) / float(max(histogram.data[1024u + c], 1u));
					bars[c] = height <= value ? 1.0 : 0.0;
				}
			} else {
				float value = float(histogram.data[bin * 4u + 3u]) / float(max(histogram.data[1027u], 1u));
				bars = vec3(height <= value ? 0.9 : 0.0);
			}
			result = mix(result, bars, params.histogram_opacity);
		}
	}

	frag_color = vec4(cf_from_display(result), source.a);
}
