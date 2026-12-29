#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#include "rt_common_inc.glsl"

layout(set = 0, binding = 1) uniform sampler2D depth_buffer;
layout(set = 0, binding = 2) uniform sampler2D normal_roughness_buffer;

// The denoiser works on RGBA16F signals (shadows and ambient occlusion use r, and g for the hit distance; reflections and
// global illumination use rgb, and a for how much of the pixel the traced result covers). A second RG32F image keeps the
// linear depth each history texel was valid at in x and how many frames have been blended into it in y.

// Ambient occlusion's signal is the visibility its rays found (r) and the distance fade (b): the Environment's power and
// intensity turn it into what the scene shader reads here, in the pass that writes the R8 target, after the history and
// the filter have averaged it. Curved per frame instead, a pixel's one sample is 0 or 1, which a power leaves as it is, so
// Low and Medium never darkened the way High did. p_power 0: the signal as it is (shadows).
float rt_ao_curve(vec4 p_signal, float p_power, float p_intensity) {
	if (p_power <= 0.0) {
		return p_signal.r;
	}
	float visibility = pow(clamp(p_signal.r, 0.0, 1.0), p_power);
	return 1.0 - clamp((1.0 - visibility) * p_intensity, 0.0, 0.98) * p_signal.b;
}

// Alpha (how much of the pixel the traced result covers) has to reach 1 exactly where the rays say so: the scene shader
// adds the ambient light times what is left, and in a room with no sky 0.5% of that is as much as all its bounce light.
// Just under 1 an RGBA16F holds steps of 1/2048, and the hardware may round a write towards zero: a sum of weights that
// comes to 0.9999999 is stored as 0.9995, and a history blended by 1/32 a frame stops moving 0.008 short of 1, since each
// step is lost in the rounding. So every write puts alpha on those steps itself. p_offset in [0, 1) says which way:
// random each frame in the history, which keeps its average right, and fixed for each pixel (rt_alpha_dither()) in the
// spatial passes, so a slow gradient of alpha is fine grain and not bands.
vec4 rt_store_alpha(vec4 p_signal, float p_offset) {
	p_signal.a = min(floor(p_signal.a * 2048.0 + p_offset) / 2048.0, 1.0);
	return p_signal;
}

// Interleaved gradient noise (Jimenez, "Next Generation Post Processing in Call of Duty: Advanced Warfare", SIGGRAPH
// 2014), in [0.01, 0.99] so that an alpha of 1 short by a rounding of the arithmetic still stores as 1.
float rt_alpha_dither(ivec2 p_pixel) {
	return 0.01 + 0.98 * fract(52.9829189 * fract(dot(vec2(p_pixel), vec2(0.06711056, 0.00583715))));
}

#ifdef MODE_TEMPORAL

layout(set = 1, binding = 0) uniform sampler2D noisy_signal;
layout(set = 1, binding = 1) uniform sampler2D history_signal;
layout(set = 1, binding = 2) uniform sampler2D history_depth;
layout(rgba16f, set = 1, binding = 3) uniform restrict writeonly image2D output_signal;
layout(rg32f, set = 1, binding = 4) uniform restrict writeonly image2D output_depth;

layout(push_constant, std430) uniform Params {
	float max_history; // Frames the history is averaged over at most.
	float depth_tolerance; // Relative depth difference past which a history texel is rejected.
	uint history_valid; // 0 when the history is stale (first frame, feature just switched on).
	uint clamp_history; // Clamp the history to the range of the neighbourhood, against ghosting.
	ivec2 rect_offset; // The dispatch covers a rectangle of the image starting here.
	uint interleave; // The trace pass only traced every this many pixels' worth this frame (see rt_pixel_traced()).
	float firefly; // 0 leaves the sample as it is; above 0, a sample brighter than this many times its brightest neighbour is cut down to that.
}
params;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) + params.rect_offset;
	if (any(greaterThanEqual(pixel, ivec2(rt_scene.size.xy)))) {
		return;
	}

	float depth = texelFetch(depth_buffer, pixel, 0).x;
	vec4 current = texelFetch(noisy_signal, pixel, 0);

	if (depth <= 0.0) {
		imageStore(output_signal, pixel, current);
		imageStore(output_depth, pixel, vec4(0.0, 1.0, 0.0, 0.0));
		return;
	}

	if (params.firefly > 0.0) {
		// One ray in a thousand finds a very bright spot (a sun glint, a lamp), and the edge stopping filter then keeps
		// that pixel as it is, a speckle that outlives the frame. A sample far brighter than anything around it is
		// brought down to just above its brightest neighbour before it goes anywhere.
		float neighbour_max = 0.0;
		for (int y = -1; y <= 1; y++) {
			for (int x = -1; x <= 1; x++) {
				if (x == 0 && y == 0) {
					continue;
				}
				ivec2 p = clamp(pixel + ivec2(x, y), ivec2(0), ivec2(rt_scene.size.xy) - 1);
				neighbour_max = max(neighbour_max, rt_luminance(texelFetch(noisy_signal, p, 0).rgb));
			}
		}
		float limit = neighbour_max * params.firefly + 0.05;
		float luma = rt_luminance(current.rgb);
		if (luma > limit) {
			current.rgb *= limit / luma;
		}
	}

	vec2 uv = (vec2(pixel) + 0.5) * rt_scene.size.zw;
	vec3 view_pos = rt_view_position(uv, depth);
	vec3 world_pos = (rt_scene.view_to_world * vec4(view_pos, 1.0)).xyz;
	float linear_depth = rt_view_depth(view_pos);

	float dither = float(rt_pcg(uint(pixel.x) + rt_pcg(uint(pixel.y) + rt_pcg(uint(rt_scene.camera_world.w))))) * (1.0 / 4294967296.0);
	dither = 0.01 + 0.98 * dither;

	vec4 history = vec4(0.0);
	float history_count = 0.0;
	float history_weight = 0.0;

	if (params.history_valid != 0u) {
		vec4 prev_clip = rt_scene.prev_world_to_clip * vec4(world_pos, 1.0);
		if (prev_clip.w > 0.0) {
			vec2 prev_uv = prev_clip.xy / prev_clip.w * 0.5 + 0.5;
			float expected_depth = -(rt_scene.prev_world_to_view * vec4(world_pos, 1.0)).z;
			vec2 prev_pixel = prev_uv * rt_scene.size.xy - 0.5;
			ivec2 base = ivec2(floor(prev_pixel));
			vec2 f = prev_pixel - vec2(base);

			for (int i = 0; i < 4; i++) {
				ivec2 tap = base + ivec2(i & 1, i >> 1);
				if (any(lessThan(tap, ivec2(0))) || any(greaterThanEqual(tap, ivec2(rt_scene.size.xy)))) {
					continue;
				}
				vec2 tap_depth_count = texelFetch(history_depth, tap, 0).xy;
				float tap_depth = tap_depth_count.x;
				if (abs(tap_depth - expected_depth) > params.depth_tolerance * expected_depth) {
					continue;
				}
				float w = ((i & 1) != 0 ? f.x : 1.0 - f.x) * ((i >> 1) != 0 ? f.y : 1.0 - f.y);
				history += texelFetch(history_signal, tap, 0) * w;
				history_count += tap_depth_count.y * w;
				history_weight += w;
			}
		}
	}

	vec4 result;
	float count = 1.0;
	if (history_weight > 0.01) {
		history /= history_weight;
		history_count /= history_weight;

		if (!rt_pixel_traced(pixel, uint(rt_scene.camera_world.w), params.interleave)) {
			// Not traced this frame: the reprojected history stands in.
			imageStore(output_signal, pixel, rt_store_alpha(history, dither));
			imageStore(output_depth, pixel, vec4(linear_depth, history_count, 0.0, 0.0));
			return;
		}

		if (params.clamp_history != 0u) {
			vec3 lo = current.rgb;
			vec3 hi = current.rgb;
			for (int y = -1; y <= 1; y++) {
				for (int x = -1; x <= 1; x++) {
					ivec2 p = clamp(pixel + ivec2(x, y), ivec2(0), ivec2(rt_scene.size.xy) - 1);
					vec3 s = texelFetch(noisy_signal, p, 0).rgb;
					lo = min(lo, s);
					hi = max(hi, s);
				}
			}
			// Let the history out of the neighbourhood's range by a margin, or one noisy frame pulls it too far.
			vec3 margin = (hi - lo) * 0.5 + 0.05;
			history.rgb = clamp(history.rgb, lo - margin, hi + margin);
		}

		count = min(history_count + 1.0, params.max_history);
		result = mix(history, current, 1.0 / count);
		result.rgb = mix(history.rgb, current.rgb, 1.0 / count);
	} else {
		result = current;
	}

	imageStore(output_signal, pixel, rt_store_alpha(result, dither));
	imageStore(output_depth, pixel, vec4(linear_depth, count, 0.0, 0.0));
}

#endif // MODE_TEMPORAL

#if defined(MODE_ATROUS) || defined(MODE_ATROUS_R8)

layout(set = 1, binding = 0) uniform sampler2D input_signal;
layout(set = 1, binding = 1) uniform sampler2D input_depth;
#ifdef MODE_ATROUS_R8
layout(r8, set = 1, binding = 2) uniform restrict writeonly image2D output_signal;
#else
layout(rgba16f, set = 1, binding = 2) uniform restrict writeonly image2D output_signal;
#endif

layout(push_constant, std430) uniform Params {
	int step_size;
	float depth_sigma; // Relative depth difference that halves a tap's weight.
	float normal_power;
	float signal_sigma; // Signal difference that halves a tap's weight; 0 turns the signal term off.
	float young_history; // Frames of history under which the filter widens.
	int guide_scale; // 1: the signal is at the render's size; 2: at half of it (DenoiseSettings::half_res_filter), each texel standing for the top left pixel of its 2x2 block.
	ivec2 rect_offset;
	float ao_power; // MODE_ATROUS_R8: rt_ao_curve()'s.
	float ao_intensity;
	float skip_rough_above; // Up to 1: a pixel at least this rough is passed through (reflections: it has no ray traced signal).
	float pad;
}
params;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) + params.rect_offset;
	ivec2 size = (ivec2(rt_scene.size.xy) + params.guide_scale - 1) / params.guide_scale;
	if (any(greaterThanEqual(pixel, size))) {
		return;
	}

	vec4 center = texelFetch(input_signal, pixel, 0);
	vec2 center_depth_count = texelFetch(input_depth, pixel, 0).xy;
	float center_depth = center_depth_count.x;
	float center_count = center_depth_count.y;

	bool skip = false;
	if (params.skip_rough_above <= 1.0) {
		skip = rt_decode_roughness(texelFetch(normal_roughness_buffer, pixel * params.guide_scale, 0).w) >= params.skip_rough_above;
	}

	if (center_depth <= 0.0 || skip) {
#ifdef MODE_ATROUS_R8
		center.r = rt_ao_curve(center, params.ao_power, params.ao_intensity);
#endif
		imageStore(output_signal, pixel, center);
		return;
	}

	vec3 center_normal = normalize(texelFetch(normal_roughness_buffer, pixel * params.guide_scale, 0).xyz * 2.0 - 1.0);

	// Where the history is short the signal is noisy, so the kernel takes in more.
	int step_size = params.step_size;
	if (center_count < params.young_history) {
		step_size = max(step_size, 1) * 2;
	}

	// B3 spline 5x5 kernel (1 4 6 4 1 / 16).
	const float kernel[3] = float[](1.0, 2.0 / 3.0, 1.0 / 6.0);

	vec4 sum = vec4(0.0);
	float weight_sum = 0.0;

	for (int y = -2; y <= 2; y++) {
		for (int x = -2; x <= 2; x++) {
			ivec2 p = pixel + ivec2(x, y) * step_size;
			if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, size))) {
				continue;
			}

			vec4 tap = texelFetch(input_signal, p, 0);
			float tap_depth = texelFetch(input_depth, p, 0).x;
			if (tap_depth <= 0.0) {
				continue;
			}

			float w = kernel[abs(x)] * kernel[abs(y)];

			float depth_diff = abs(tap_depth - center_depth) / max(center_depth, 0.001);
			w *= exp2(-depth_diff / params.depth_sigma);

			vec3 tap_normal = normalize(texelFetch(normal_roughness_buffer, p * params.guide_scale, 0).xyz * 2.0 - 1.0);
			w *= pow(max(dot(center_normal, tap_normal), 0.0), params.normal_power);

			if (params.signal_sigma > 0.0) {
				// Edges in the signal (a shadow's border) stay sharp once the history is long enough to trust it.
				float sigma = params.signal_sigma * (1.0 + 8.0 / max(center_count, 1.0));
				float d = length(tap.rgb - center.rgb);
				w *= exp2(-d / sigma);
			}

			sum += tap * w;
			weight_sum += w;
		}
	}

	vec4 result = weight_sum > 0.0 ? sum / weight_sum : center;
#ifdef MODE_ATROUS_R8
	result.r = rt_ao_curve(result, params.ao_power, params.ao_intensity);
#endif
	imageStore(output_signal, pixel, rt_store_alpha(result, rt_alpha_dither(pixel)));
}

#endif // MODE_ATROUS

#if defined(MODE_DOWNSAMPLE) || defined(MODE_UPSAMPLE) || defined(MODE_UPSAMPLE_R8)

// The spatial filter at half resolution (DenoiseSettings::half_res_filter), for a signal as smooth as diffuse bounce
// light: the temporal pass's output goes down to half size (MODE_DOWNSAMPLE), the a trous filter runs there on a quarter
// of the pixels, and MODE_UPSAMPLE brings it back up guided by each pixel's own depth and normal. A half size texel
// stands for the top left pixel of its 2x2 block: its depth and normal are that pixel's, and the other three only add to
// it where they lie on the same surface. MODE_UPSAMPLE_R8 is the same upsample into an R8 target (ambient occlusion).

layout(push_constant, std430) uniform Params {
	float depth_sigma; // Relative depth difference that halves a texel's weight.
	float normal_power;
	uint nearest; // MODE_UPSAMPLE: 1 takes the half size texel the pixel falls in, blind to edges (the tests' control).
	float signal_sigma; // MODE_UPSAMPLE: above 0, a texel also weighs less the further its signal is from the pixel's own accumulated one.
	float ao_power; // MODE_UPSAMPLE_R8: rt_ao_curve()'s.
	float ao_intensity;
}
params;

vec3 rt_guide_normal(ivec2 p_pixel) {
	return normalize(texelFetch(normal_roughness_buffer, p_pixel, 0).xyz * 2.0 - 1.0);
}

float rt_guide_weight(float p_depth, vec3 p_normal, float p_tap_depth, vec3 p_tap_normal) {
	float depth_diff = abs(p_tap_depth - p_depth) / max(p_depth, 0.001);
	return exp2(-depth_diff / params.depth_sigma) * pow(max(dot(p_normal, p_tap_normal), 0.0), params.normal_power);
}

#endif

#ifdef MODE_DOWNSAMPLE

layout(set = 1, binding = 0) uniform sampler2D input_signal; // The temporal pass's output, full size.
layout(set = 1, binding = 1) uniform sampler2D input_depth; // Its linear depth and history length.
layout(rgba16f, set = 1, binding = 2) uniform restrict writeonly image2D output_signal; // Half size, in the top left.
layout(rg32f, set = 1, binding = 3) uniform restrict writeonly image2D output_depth;

void main() {
	ivec2 half_pixel = ivec2(gl_GlobalInvocationID.xy);
	ivec2 full_size = ivec2(rt_scene.size.xy);
	if (any(greaterThanEqual(half_pixel, (full_size + 1) / 2))) {
		return;
	}
	ivec2 anchor = half_pixel * 2;
	vec2 anchor_depth_count = texelFetch(input_depth, anchor, 0).xy;
	vec4 anchor_signal = texelFetch(input_signal, anchor, 0);
	if (anchor_depth_count.x <= 0.0 || texelFetch(depth_buffer, anchor, 0).x <= 0.0) {
		imageStore(output_signal, half_pixel, anchor_signal);
		imageStore(output_depth, half_pixel, vec4(0.0, 1.0, 0.0, 0.0));
		return;
	}
	vec3 anchor_normal = rt_guide_normal(anchor);
	vec4 sum = anchor_signal;
	float weight_sum = 1.0;
	for (int i = 1; i < 4; i++) {
		ivec2 p = anchor + ivec2(i & 1, i >> 1);
		if (any(greaterThanEqual(p, full_size))) {
			continue;
		}
		float d = texelFetch(input_depth, p, 0).x;
		if (d <= 0.0) {
			continue;
		}
		float w = rt_guide_weight(anchor_depth_count.x, anchor_normal, d, rt_guide_normal(p));
		sum += texelFetch(input_signal, p, 0) * w;
		weight_sum += w;
	}
	imageStore(output_signal, half_pixel, rt_store_alpha(sum / weight_sum, rt_alpha_dither(half_pixel)));
	imageStore(output_depth, half_pixel, vec4(anchor_depth_count, 0.0, 0.0));
}

#endif // MODE_DOWNSAMPLE

#if defined(MODE_UPSAMPLE) || defined(MODE_UPSAMPLE_R8)

layout(set = 1, binding = 0) uniform sampler2D half_signal; // The filtered half size signal, in the top left.
layout(set = 1, binding = 1) uniform sampler2D half_depth;
#ifdef MODE_UPSAMPLE_R8
layout(r8, set = 1, binding = 2) uniform restrict writeonly image2D output_signal; // Full size: the scene shader's texture.
#else
layout(rgba16f, set = 1, binding = 2) uniform restrict writeonly image2D output_signal; // Full size: the scene shader's texture.
#endif
layout(set = 1, binding = 3) uniform sampler2D full_signal; // The temporal pass's output: where no half size texel matches.
layout(set = 1, binding = 4) uniform sampler2D full_depth;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	ivec2 full_size = ivec2(rt_scene.size.xy);
	if (any(greaterThanEqual(pixel, full_size))) {
		return;
	}
	ivec2 half_size = (full_size + 1) / 2;
	ivec2 base = pixel / 2;
	vec2 depth_count = texelFetch(full_depth, pixel, 0).xy;
	float depth = depth_count.x;
	if (depth <= 0.0 || texelFetch(depth_buffer, pixel, 0).x <= 0.0) {
		vec4 own = texelFetch(full_signal, pixel, 0);
#ifdef MODE_UPSAMPLE_R8
		own.r = rt_ao_curve(own, params.ao_power, params.ao_intensity);
#endif
		imageStore(output_signal, pixel, own);
		return;
	}
	if (params.nearest != 0u) {
		vec4 nearest = texelFetch(half_signal, base, 0);
#ifdef MODE_UPSAMPLE_R8
		nearest.r = rt_ao_curve(nearest, params.ao_power, params.ao_intensity);
#endif
		imageStore(output_signal, pixel, nearest);
		return;
	}
	vec3 normal = rt_guide_normal(pixel);
	vec4 own = texelFetch(full_signal, pixel, 0);
	// The pixel's own accumulated signal as a guide too: a contact shadow lies within one surface, where depth and normals
	// see no edge, and a texel across its border is told apart by its value. Wider where the history is short and noisy.
	float signal_sigma = params.signal_sigma * (1.0 + 8.0 / max(depth_count.y, 1.0));
	vec4 sum = vec4(0.0);
	float weight_sum = 0.0;
	for (int y = -1; y <= 1; y++) {
		for (int x = -1; x <= 1; x++) {
			ivec2 q = base + ivec2(x, y);
			if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, half_size))) {
				continue;
			}
			// A tent over the full size pixels between this pixel and the texel's anchor: 1 on it, 0 at 2.5 pixels.
			vec2 offset = abs(vec2(q * 2 - pixel));
			float w = max(0.0, 1.0 - offset.x / 2.5) * max(0.0, 1.0 - offset.y / 2.5);
			float tap_depth = texelFetch(half_depth, q, 0).x;
			if (w <= 0.0 || tap_depth <= 0.0) {
				continue;
			}
			w *= rt_guide_weight(depth, normal, tap_depth, rt_guide_normal(min(q * 2, full_size - 1)));
			vec4 tap = texelFetch(half_signal, q, 0);
			if (params.signal_sigma > 0.0) {
#ifdef MODE_UPSAMPLE_R8
				w *= exp2(-abs(tap.r - own.r) / signal_sigma); // Ambient occlusion: g is the hit distance, not signal.
#else
				w *= exp2(-length(tap.rgb - own.rgb) / signal_sigma);
#endif
			}
			sum += tap * w;
			weight_sum += w;
		}
	}
	// No texel on this surface nearby (a pole thinner than two pixels): the pixel keeps its own accumulated signal.
	vec4 result = weight_sum > 0.0 ? sum / weight_sum : own;
	result = mix(own, result, clamp(weight_sum / 0.2, 0.0, 1.0));
#ifdef MODE_UPSAMPLE_R8
	result.r = rt_ao_curve(result, params.ao_power, params.ao_intensity);
#endif
	imageStore(output_signal, pixel, rt_store_alpha(result, rt_alpha_dither(pixel)));
}

#endif // MODE_UPSAMPLE

#if defined(MODE_COPY) || defined(MODE_COPY_R8) || defined(MODE_MIX_RAW)

// No denoising: the noisy signal goes to the texture the scene shader reads, as it is, for a denoiser that comes later
// (DLSS Ray Reconstruction works on the lit image).
layout(set = 1, binding = 0) uniform sampler2D input_signal;
#ifdef MODE_COPY_R8
layout(r8, set = 1, binding = 1) uniform restrict writeonly image2D output_signal;
#elif defined(MODE_MIX_RAW)
// In place: the target holds the denoised signal, and the noisy one is mixed back into it by roughness.
layout(rgba16f, set = 1, binding = 1) uniform restrict image2D output_signal;
#else
layout(rgba16f, set = 1, binding = 1) uniform restrict writeonly image2D output_signal;
#endif

layout(push_constant, std430) uniform Params {
	ivec2 rect_offset;
	float firefly; // As the temporal pass's: a sample this many times brighter than its brightest neighbour is cut down (0: off).
	float rough_low; // MODE_MIX_RAW: the noisy signal below this roughness...
	float rough_high; // ...and the denoised one from this roughness up.
	float ao_power; // MODE_COPY_R8: rt_ao_curve()'s.
	float ao_intensity;
	float pad0;
}
params;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) + params.rect_offset;
	if (any(greaterThanEqual(pixel, ivec2(rt_scene.size.xy)))) {
		return;
	}
	// Set 0 is shared with the other modes: reading it keeps both bindings in this mode's layout too.
	if (texelFetch(depth_buffer, pixel, 0).x < -1.0 || texelFetch(normal_roughness_buffer, pixel, 0).x < -1.0) {
		return;
	}
	vec4 current = texelFetch(input_signal, pixel, 0);
#ifndef MODE_COPY_R8
	if (params.firefly > 0.0) {
		// One ray in a thousand finds a very bright spot: left in, the network keeps it as a detail and it shows as a speck.
		float neighbour_max = 0.0;
		for (int y = -1; y <= 1; y++) {
			for (int x = -1; x <= 1; x++) {
				if (x == 0 && y == 0) {
					continue;
				}
				ivec2 p = clamp(pixel + ivec2(x, y), ivec2(0), ivec2(rt_scene.size.xy) - 1);
				neighbour_max = max(neighbour_max, rt_luminance(texelFetch(input_signal, p, 0).rgb));
			}
		}
		float limit = neighbour_max * params.firefly + 0.05;
		float luma = rt_luminance(current.rgb);
		if (luma > limit) {
			current.rgb *= limit / luma;
		}
	}
#endif
#ifdef MODE_COPY_R8
	current.r = rt_ao_curve(current, params.ao_power, params.ao_intensity);
#endif
#ifdef MODE_MIX_RAW
	float roughness = rt_decode_roughness(texelFetch(normal_roughness_buffer, pixel, 0).w);
	current = mix(current, imageLoad(output_signal, pixel), smoothstep(params.rough_low, params.rough_high, roughness));
#endif
	imageStore(output_signal, pixel, current);
}

#endif // MODE_COPY
