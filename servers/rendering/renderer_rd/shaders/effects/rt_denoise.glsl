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
			imageStore(output_signal, pixel, history);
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

	imageStore(output_signal, pixel, result);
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
	float pad0;
	ivec2 rect_offset;
}
params;

void main() {
	ivec2 pixel = ivec2(gl_GlobalInvocationID.xy) + params.rect_offset;
	if (any(greaterThanEqual(pixel, ivec2(rt_scene.size.xy)))) {
		return;
	}

	vec4 center = texelFetch(input_signal, pixel, 0);
	vec2 center_depth_count = texelFetch(input_depth, pixel, 0).xy;
	float center_depth = center_depth_count.x;
	float center_count = center_depth_count.y;

	if (center_depth <= 0.0) {
		imageStore(output_signal, pixel, center);
		return;
	}

	vec3 center_normal = normalize(texelFetch(normal_roughness_buffer, pixel, 0).xyz * 2.0 - 1.0);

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
			if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, ivec2(rt_scene.size.xy)))) {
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

			vec3 tap_normal = normalize(texelFetch(normal_roughness_buffer, p, 0).xyz * 2.0 - 1.0);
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
	imageStore(output_signal, pixel, result);
}

#endif // MODE_ATROUS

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
	float pad0;
	float pad1;
	float pad2;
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
#ifdef MODE_MIX_RAW
	float roughness = rt_decode_roughness(texelFetch(normal_roughness_buffer, pixel, 0).w);
	current = mix(current, imageLoad(output_signal, pixel), smoothstep(params.rough_low, params.rough_high, roughness));
#endif
	imageStore(output_signal, pixel, current);
}

#endif // MODE_COPY
