/* clang-format off */
#[modes]

mode_noise_reduction = #define MODE_NOISE_REDUCTION
mode_noise_reduction_h = #define MODE_NOISE_REDUCTION_H
mode_noise_reduction_v = #define MODE_NOISE_REDUCTION_V
mode_sharpen = #define MODE_SHARPEN
mode_sharpen_h = #define MODE_SHARPEN_H
mode_sharpen_v = #define MODE_SHARPEN_V
mode_overlay = #define MODE_OVERLAY

#[vertex]
layout(location = 0) in vec2 vertex_attrib;

/* clang-format on */

void main() {
	gl_Position = vec4(vertex_attrib, 1.0, 1.0);
}

/* clang-format off */
#[fragment]
/* clang-format on */

// The camera finish pass for Compatibility (GLES3::CameraFinish): the RD pass's noise reduction, sharpening and
// overlays, without the histogram, which needs compute. See servers/rendering/renderer_rd/shaders/effects/camera_finish.glsl.

#define FLAG_NR_CHROMA_ONLY 2
#define FLAG_ZEBRAS 4
#define FLAG_ZEBRAS_SECOND 8
#define FLAG_FOCUS_PEAKING 16
#define FLAG_FALSE_COLOR 32

uniform sampler2D source_color; // texunit:0
uniform sampler2D pass_h; // texunit:1
uniform float pack_levels;
uniform vec2 pixel_size;
uniform int flags;
uniform float nr_spatial_sigma;
uniform float nr_range_sigma;
uniform float sharpen_amount;
uniform float sharpen_sigma;
uniform float sharpen_halo;
uniform float time;
uniform float zebras_level;
uniform float zebras_second_level;
uniform float stripe_period;
uniform float peaking_threshold;
uniform vec3 peaking_color;
uniform vec3 zebras_color;
uniform vec3 zebras_second_color;

layout(location = 0) out vec4 frag_color;

#define CF_SOURCE source_color
#define CF_PIXEL_SIZE pixel_size
// The Compatibility renderer's render targets hold sRGB-encoded color, HDR 2D ones too.
#define CF_LINEAR_INPUT false

#include "camera_finish_inc.glsl"

// The square kernels of camera_finish_inc.glsl are used at one tap per side (9 fetches). Wider ones are drawn here as a
// horizontal pass into pass_h and a vertical pass over it, with the same taps (cf_taps and the spacing).

#if defined(MODE_SHARPEN_H) || defined(MODE_SHARPEN_V)
// The Gaussian of the unsharp mask separates exactly: exp(-(x^2 + y^2)) = exp(-x^2) exp(-y^2).
float cf_blur_1d(sampler2D p_source, vec2 p_pos, vec2 p_axis, float p_sigma) {
	int taps = cf_taps(p_sigma);
	float step_px = 2.0 * p_sigma / float(taps);
	float inv_2ss = 1.0 / (2.0 * p_sigma * p_sigma);
	float sum = 0.0;
	float weight = 0.0;
	for (int i = -taps; i <= taps; i++) {
		float offset = float(i) * step_px;
		float w = exp(-offset * offset * inv_2ss);
		vec4 tap = textureLod(p_source, (p_pos + p_axis * offset) * CF_PIXEL_SIZE, 0.0);
#ifdef MODE_SHARPEN_H
		sum += dot(cf_to_display(tap.rgb), CF_LUMA_709) * w;
#else
		sum += (tap.r + tap.g / pack_levels) * w;
#endif
		weight += w;
	}
	return sum / weight;
}
#endif

#if defined(MODE_NOISE_REDUCTION_H) || defined(MODE_NOISE_REDUCTION_V)
// A bilateral filter does not separate exactly. The second pass filters the first pass's result and measures its range
// differences against the unfiltered center, with a narrower range sigma to make up for the values it sees being less
// noisy than the square kernel's. CF_NR_V_RANGE is the factor that came closest to the square kernel (task 897).
#define CF_NR_V_RANGE 0.8
// pass_h holds Y'CbCr with the chroma moved into [0, 1], so an unsigned target keeps it.
const vec3 CF_CHROMA_BIAS = vec3(0.0, 0.5, 0.5);

vec3 cf_bilateral_1d(vec3 p_center, vec2 p_pos, vec2 p_axis, float p_spatial_sigma, float p_range_sigma, bool p_chroma_only) {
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
#ifdef MODE_NOISE_REDUCTION_H
		// The center tap is the one already fetched.
		vec3 tap = i == 0 ? p_center : cf_rgb_to_ycc(cf_fetch(p_pos + p_axis * offset));
#else
		vec3 tap = textureLod(pass_h, (p_pos + p_axis * offset) * CF_PIXEL_SIZE, 0.0).rgb - CF_CHROMA_BIAS;
#endif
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
#endif

void main() {
	vec2 pos = gl_FragCoord.xy;
#ifndef MODE_SHARPEN_H
	vec4 source = textureLod(source_color, pos * pixel_size, 0.0);
#endif

#ifdef MODE_NOISE_REDUCTION_H
	vec3 center = cf_rgb_to_ycc(cf_to_display(source.rgb));
	frag_color = vec4(cf_bilateral_1d(center, pos, vec2(1.0, 0.0), nr_spatial_sigma, nr_range_sigma, (flags & FLAG_NR_CHROMA_ONLY) != 0) + CF_CHROMA_BIAS, 1.0);
#endif

#ifdef MODE_NOISE_REDUCTION_V
	vec3 center = cf_rgb_to_ycc(cf_to_display(source.rgb));
	vec3 c = cf_ycc_to_rgb(cf_bilateral_1d(center, pos, vec2(0.0, 1.0), nr_spatial_sigma, nr_range_sigma * CF_NR_V_RANGE, (flags & FLAG_NR_CHROMA_ONLY) != 0));
	frag_color = vec4(cf_from_display(c), source.a);
#endif

#ifdef MODE_SHARPEN_H
	// The horizontal blur of luma, split over two channels: pack_levels is 255 or 1023 for an 8- or 10-bit target (so
	// 16 or 20 bits are kept) and 1 for a float one. Filtering between texels stays right, the split being linear.
	float blur = cf_blur_1d(source_color, pos, vec2(1.0, 0.0), sharpen_sigma);
	float high = floor(blur * pack_levels) / pack_levels;
	frag_color = vec4(high, blur * pack_levels - floor(blur * pack_levels), 0.0, 1.0);
#endif

#ifdef MODE_SHARPEN_V
	// cf_sharpen(), with the blur's second half from pass_h and the center shared with the 3x3 neighborhood.
	vec3 center = cf_to_display(source.rgb);
	float y = dot(center, CF_LUMA_709);
	float blur = cf_blur_1d(pass_h, pos, vec2(0.0, 1.0), sharpen_sigma);
	float reach = max(1.0, sharpen_sigma);
	float lo = y;
	float hi = y;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			if (i == 0 && j == 0) {
				continue;
			}
			float n = dot(cf_fetch(pos + vec2(float(i), float(j)) * reach), CF_LUMA_709);
			lo = min(lo, n);
			hi = max(hi, n);
		}
	}
	float range = hi - lo;
	float sharpened = clamp(y + sharpen_amount * (y - blur), lo - sharpen_halo * range, hi + sharpen_halo * range);
	frag_color = vec4(cf_from_display(center + vec3(sharpened - y)), source.a);
#endif

#ifdef MODE_NOISE_REDUCTION
	vec3 c = cf_noise_reduction(pos, nr_spatial_sigma, nr_range_sigma, (flags & FLAG_NR_CHROMA_ONLY) != 0);
	frag_color = vec4(cf_from_display(c), source.a);
#endif

#ifdef MODE_SHARPEN
	vec3 c = cf_sharpen(pos, sharpen_amount, sharpen_sigma, sharpen_halo);
	frag_color = vec4(cf_from_display(c), source.a);
#endif

#ifdef MODE_OVERLAY
	vec3 display = cf_to_display(source.rgb);
	float luma = dot(clamp(display, vec3(0.0), vec3(1.0)), CF_LUMA_709);
	vec3 result = display;

	if ((flags & FLAG_FALSE_COLOR) != 0) {
		result = cf_false_color(luma * 100.0);
	}
	// GL's window origin is the bottom left: flip y so the stripes run the same way as in the RD renderers.
	vec2 stripe_pos = vec2(pos.x, 1.0 / pixel_size.y - pos.y);
	if ((flags & FLAG_ZEBRAS_SECOND) != 0 && abs(luma - zebras_second_level) <= 0.05 && cf_zebra_stripe(stripe_pos, stripe_period, time, -1.0)) {
		result = zebras_second_color;
	}
	if ((flags & FLAG_ZEBRAS) != 0 && luma >= zebras_level && cf_zebra_stripe(stripe_pos, stripe_period, time, 1.0)) {
		result = zebras_color;
	}
	if ((flags & FLAG_FOCUS_PEAKING) != 0 && cf_peaking_gradient(pos) >= peaking_threshold) {
		result = peaking_color;
	}
	frag_color = vec4(cf_from_display(result), source.a);
#endif
}
