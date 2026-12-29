/* clang-format off */
#[vertex]

#version 450

#VERSION_DEFINES

#include "bokeh_dof_inc.glsl"

layout(location = 0) out vec2 uv_interp;
/* clang-format on */

void main() {
	// old code, ARM driver bug on Mali-GXXx GPUs and Vulkan API 1.3.xxx
	// https://github.com/godotengine/godot/pull/92817#issuecomment-2168625982
	//vec2 base_arr[3] = vec2[](vec2(-1.0, -1.0), vec2(-1.0, 3.0), vec2(3.0, -1.0));
	//gl_Position = vec4(base_arr[gl_VertexIndex], 0.0, 1.0);
	//uv_interp = clamp(gl_Position.xy, vec2(0.0, 0.0), vec2(1.0, 1.0)) * 2.0; // saturate(x) * 2.0

	vec2 vertex_base;
	if (gl_VertexIndex == 0) {
		vertex_base = vec2(-1.0, -1.0);
	} else if (gl_VertexIndex == 1) {
		vertex_base = vec2(-1.0, 3.0);
	} else {
		vertex_base = vec2(3.0, -1.0);
	}
	gl_Position = vec4(vertex_base, 0.0, 1.0);
	uv_interp = clamp(vertex_base, vec2(0.0, 0.0), vec2(1.0, 1.0)) * 2.0; // saturate(x) * 2.0
}

/* clang-format off */
#[fragment]

#version 450

#VERSION_DEFINES

#include "bokeh_dof_inc.glsl"

layout(location = 0) in vec2 uv_interp;
/* clang-format on */

#ifdef MODE_GEN_BLUR_SIZE
layout(location = 0) out float weight;

layout(set = 0, binding = 0) uniform sampler2D source_depth;
#elif defined(MODE_TILE_MAX) || defined(MODE_TILE_DILATE)
layout(location = 0) out vec4 frag_color;

layout(set = 0, binding = 0) uniform sampler2D source_tiles;
#else
layout(location = 0) out vec4 frag_color;
#ifdef OUTPUT_WEIGHT
layout(location = 1) out float weight;
#endif

layout(set = 0, binding = 0) uniform sampler2D source_color;
layout(set = 1, binding = 0) uniform sampler2D source_weight;
#ifdef MODE_COMPOSITE_BOKEH
layout(set = 2, binding = 0) uniform sampler2D original_weight;
#endif
#ifdef MODE_BOKEH_CIRCULAR
layout(set = 2, binding = 0) uniform sampler2D tile_reach_texture;
#endif
#endif

//DOF
// Bokeh single pass implementation based on https://tuxedolabs.blogspot.com/2018/05/bokeh-depth-of-field-in-single-pass.html

#ifdef MODE_GEN_BLUR_SIZE

float get_depth_at_pos(vec2 uv) {
	float depth = textureLod(source_depth, uv, 0.0).x * 2.0 - 1.0;
	if (params.orthogonal) {
		depth = -(depth * (params.z_far - params.z_near) - (params.z_far + params.z_near)) / 2.0;
	} else {
		depth = 2.0 * params.z_near * params.z_far / (params.z_far + params.z_near + depth * (params.z_far - params.z_near));
	}
	return depth;
}

float get_blur_size(float depth, vec2 uv) {
	float near_begin = params.blur_near_begin;
	float far_begin = params.blur_far_begin;
	float size_near = params.blur_size_near;
	float size_far = params.blur_size_far;
	if ((params.shape_flags & BOKEH_SHAPE_TILT) != 0u) {
		// Tilt-shift: every pixel has its own focus distance (bokeh_dof_inc.glsl).
		float scale;
		far_begin = bokeh_tilt_focus_distance(uv, params.blur_far_begin, scale);
		near_begin = far_begin;
		size_near *= scale;
		size_far *= scale;
	}
	if (params.blur_near_active && depth < near_begin) {
		if (params.use_physical_near) {
			// Physically-based.
			float d = abs(near_begin - depth);
			return -(d / (near_begin - d)) * size_near - DEPTH_GAP; // Near blur is negative.
		} else {
			// Non-physically-based.
			return -(1.0 - smoothstep(params.blur_near_end, params.blur_near_begin, depth)) * params.blur_size - DEPTH_GAP; // Near blur is negative.
		}
	}

	if (params.blur_far_active && depth > far_begin) {
		if (params.use_physical_far) {
			// Physically-based.
			float d = abs(far_begin - depth);
			return (d / (far_begin + d)) * size_far + DEPTH_GAP;
		} else {
			// Non-physically-based.
			return smoothstep(params.blur_far_begin, params.blur_far_end, depth) * params.blur_size + DEPTH_GAP;
		}
	}

	return 0.0;
}

// A far-blurred pixel partly covered by something in focus keeps the in-focus blur size (bokeh_edge_coverage()).
float keep_in_focus_edge(float p_size, float p_depth, vec2 p_uv, vec2 p_pixel_size) {
	if (p_size < 1.0) {
		return p_size;
	}
	float near_depth = p_depth;
	float far_depth = p_depth;
	for (int y = -1; y <= 1; y++) {
		for (int x = -1; x <= 1; x++) {
			float depth = get_depth_at_pos(p_uv + vec2(x, y) * p_pixel_size);
			near_depth = min(near_depth, depth);
			far_depth = max(far_depth, depth);
		}
	}
	float near_size = get_blur_size(near_depth, p_uv);
	if (abs(near_size) >= 1.0 || get_blur_size(far_depth, p_uv) - near_size < 2.0) {
		return p_size;
	}
	return bokeh_edge_coverage(p_depth, near_depth, far_depth) > 0.1 ? near_size : p_size;
}

#endif

#if defined(MODE_BOKEH_BOX) || defined(MODE_BOKEH_HEXAGONAL)

vec4 weighted_filter_dir(vec2 dir, vec2 uv, vec2 pixel_size) {
	dir *= pixel_size;
	// The raster path has no pass that rewrites the scene color, so each read is sanitized.
	vec4 color = vec4(finite_or_zero3(texture(source_color, uv).rgb), texture(source_weight, uv).r);

	vec4 accum = color;
	float total = 1.0;

	float blur_scale = bokeh_gather_reach(params.blur_size) / float(params.blur_steps);
	bool physical_size = (params.shape_flags & BOKEH_PHYSICAL_SIZE) != 0u;
	float limit_scale = bokeh_physical_size_limit_scale();
	vec4 dev = vec4(0.0);
	float largest_blur = abs(color.a) * limit_scale;

	if (params.use_jitter) {
		uv += dir * (hash12n(uv + params.jitter_seed) - 0.5);
	}

	for (int i = -params.blur_steps; i <= params.blur_steps; i++) {
		if (i == 0) {
			continue;
		}
		float radius = float(i) * blur_scale;
		vec2 suv = uv + dir * radius;
		radius = abs(radius);

		vec4 sample_color = vec4(finite_or_zero3(texture(source_color, suv).rgb), texture(source_weight, suv).r);
		float limit;

		if (sample_color.a < color.a) {
			limit = abs(sample_color.a);
		} else {
			limit = abs(color.a);
		}

		limit -= DEPTH_GAP;
		limit *= limit_scale;

		float m = smoothstep(radius - 0.5, radius + 0.5, limit);
		if (m > 0.0) {
			largest_blur = max(largest_blur, limit);
		}

		if ((params.shape_flags & BOKEH_LONGITUDINAL_CA) != 0u) {
			// Red and blue have their own circles of confusion (longitudinal chromatic aberration).
			float sample_rb = bokeh_blur_red_blue(sample_color.a);
			float color_rb = bokeh_blur_red_blue(color.a);
			float limit_rb = (abs(sample_rb < color_rb ? sample_rb : color_rb) - DEPTH_GAP) * limit_scale;
			float m_rb = smoothstep(radius - 0.5, radius + 0.5, limit_rb);
			if (m_rb > 0.0) {
				largest_blur = max(largest_blur, limit_rb);
			}
			vec4 mv = vec4(m_rb, m, m_rb, m);
			accum += mix(color, sample_color, mv);
			dev += mv * (sample_color - color);
		} else {
			accum += mix(color, sample_color, m);
			dev += m * (sample_color - color);
		}

		total += 1.0;
	}

	if (physical_size) {
		return bokeh_physical_size_resolve(color, dev, largest_blur, blur_scale);
	}
	return accum / total;
}

#endif

void main() {
	vec2 pixel_size = 1.0 / vec2(params.size);
	vec2 uv = uv_interp;

#ifdef MODE_GEN_BLUR_SIZE
	// uv_interp is already the pixel's center (the compute path adds the half pixel to its corner): adding it again read
	// the depth between four pixels, and the gathers below the color, which softened everything in focus.
	float center_depth = get_depth_at_pos(uv);
	weight = keep_in_focus_edge(get_blur_size(center_depth, uv), center_depth, uv, pixel_size);
#endif

#ifdef MODE_BOKEH_BOX
	//pixel_size*=0.5; //resolution is doubled
	if (!params.second_pass && params.half_size) {
		uv += pixel_size * 0.25; //half pixel to read centers from full res
	}

	float alpha = texture(source_color, uv).a; // retain this
	vec2 dir = (params.second_pass ? vec2(0.0, 1.0) : vec2(1.0, 0.0));

	vec4 color = weighted_filter_dir(dir, uv, pixel_size);

	frag_color = color;
	frag_color.a = alpha; // attempt to retain this in case we have a transparent background, ignored if half_size
#ifdef OUTPUT_WEIGHT
	weight = color.a;
#endif

#endif

#ifdef MODE_BOKEH_HEXAGONAL

	//pixel_size*=0.5; //resolution is doubled
	if (!params.second_pass && params.half_size) {
		uv += pixel_size * 0.25; //half pixel to read centers from full res
	}

	float alpha = texture(source_color, uv).a; // retain this

	vec2 dir = (params.second_pass ? normalize(vec2(1.0, 0.577350269189626)) : vec2(0.0, 1.0));

	vec4 color = weighted_filter_dir(dir, uv, pixel_size);

	if (params.second_pass) {
		dir = normalize(vec2(-1.0, 0.577350269189626));

		vec4 color2 = weighted_filter_dir(dir, uv, pixel_size);

		color.rgb = min(color.rgb, color2.rgb);
		color.a = (color.a + color2.a) * 0.5;
	}

	frag_color = color;
	frag_color.a = alpha; // attempt to retain this in case we have a transparent background, ignored if half_size
#ifdef OUTPUT_WEIGHT
	weight = color.a;
#endif

#endif

#ifdef MODE_BOKEH_CIRCULAR
	if (params.half_size) {
		pixel_size *= 0.5; //resolution is doubled
	}

	uv += pixel_size * 0.5; //half pixel to read centers

	vec4 color = texture(source_color, uv);
	float alpha = color.a; // retain this
	color.rgb = finite_or_zero3(color.rgb);
	color.a = texture(source_weight, uv).r;

	vec4 color_accum = color;
	float color_rb = bokeh_blur_red_blue(color.a);
	float accum = 1.0;
	// The colors are a mean weighted by bokeh_spread_weight(); the blur size in alpha is a plain mean.
	vec3 weight_sum = vec3(1.0);

	float radius = params.blur_scale;
	float reach = bokeh_tile_gather_reach(tile_reach_texture, uv, textureSize(source_color, 0), color.a);
	for (float ang = 0.0; radius < reach; ang += GOLDEN_ANGLE) {
		vec2 uv_adj = uv + vec2(cos(ang), sin(ang)) * pixel_size * radius;

		vec4 sample_color = vec4(finite_or_zero3(texture(source_color, uv_adj).rgb), texture(source_weight, uv_adj).r);

		float limit = abs(sample_color.a);
		if (sample_color.a > color.a) {
			limit = clamp(limit, 0.0, abs(color.a) * 2.0);
		}

		limit -= DEPTH_GAP;

		float shape_extent = 1.0;
		if ((params.shape_flags & BOKEH_SHAPE_CUSTOM) != 0u) {
			// The sample's bokeh reaches this pixel only if it lies inside the aperture's shape.
			shape_extent = bokeh_shape_extent(-vec2(cos(ang), sin(ang)), uv_adj, sample_color.a < 0.0);
			limit *= shape_extent;
		}
		float m = smoothstep(radius - 0.5, radius + 0.5, limit);
		float spread = bokeh_spread_weight(color.a, sample_color.a);
		if (spread > 1.02 && m > 0.0 && bokeh_spread_mixed(textureGather(source_weight, uv_adj, 0))) {
			spread = 1.0;
		}
		if ((params.shape_flags & BOKEH_LONGITUDINAL_CA) != 0u) {
			// Red and blue have their own circles of confusion (longitudinal chromatic aberration).
			float sample_rb = bokeh_blur_red_blue(sample_color.a);
			float limit_rb = abs(sample_rb);
			if (sample_rb > color_rb) {
				limit_rb = clamp(limit_rb, 0.0, abs(color_rb) * 2.0);
			}
			float m_rb = smoothstep(radius - 0.5, radius + 0.5, (limit_rb - DEPTH_GAP) * shape_extent);
			vec3 mask = vec3(m_rb, m, m_rb);
			vec3 weight = mix(vec3(1.0), vec3(spread), mask);
			color_accum.rgb += weight * mix(color_accum.rgb / weight_sum, sample_color.rgb, mask);
			color_accum.a += mix(color_accum.a / accum, sample_color.a, m);
			weight_sum += weight;
		} else {
			float weight = mix(1.0, spread, m);
			color_accum.rgb += weight * mix(color_accum.rgb / weight_sum, sample_color.rgb, m);
			color_accum.a += mix(color_accum.a / accum, sample_color.a, m);
			weight_sum += weight;
		}
		accum += 1.0;

		radius += params.blur_scale / radius;
	}

	color_accum.rgb /= weight_sum;
	color_accum.a /= accum;

	frag_color.rgb = color_accum.rgb;
	frag_color.a = alpha; // attempt to retain this in case we have a transparent background, ignored if half_size
#ifdef OUTPUT_WEIGHT
	weight = color_accum.a;
#endif

#endif

#ifdef MODE_TILE_MAX
	// The blur sizes are in the weight texture; a fragment is a tile.
	frag_color = vec4(bokeh_tile_max(source_tiles, 0, ivec2(gl_FragCoord.xy)), 0.0, 0.0);
#endif

#ifdef MODE_TILE_DILATE
	frag_color = vec4(bokeh_tile_dilate(source_tiles, ivec2(gl_FragCoord.xy), params.size), 0.0, 0.0);
#endif

#ifdef MODE_COMPOSITE_BOKEH
	frag_color.rgb = texture(source_color, uv).rgb;

	float center_weight = texture(source_weight, uv).r;
	float sample_weight = texture(original_weight, uv).r;

	// center_weight is the half-size gather's blur size at this pixel, sample_weight the pixel's own.
	if (sample_weight >= 1.0) {
		// The bilinear footprint again, without the texels of sharp surfaces (bokeh_upsample_weight()). A pixel
		// whose whole footprint is such texels stays as it is.
		ivec2 last = textureSize(source_weight, 0) - 1;
		vec2 at = uv * vec2(last + 1) - 0.5;
		ivec2 base = ivec2(floor(at));
		vec2 f = at - vec2(base);
		vec3 sum = vec3(0.0);
		float weight_sum = 0.0;
		float total = 0.0;
		for (int i = 0; i < 4; i++) {
			ivec2 offset = ivec2(i & 1, i >> 1);
			ivec2 at_texel = clamp(base + offset, ivec2(0), last);
			float texel_weight = texelFetch(source_weight, at_texel, 0).r;
			float w = mix(1.0 - f.x, f.x, float(offset.x)) * mix(1.0 - f.y, f.y, float(offset.y)) * bokeh_upsample_weight(texel_weight, sample_weight);
			sum += texelFetch(source_color, at_texel, 0).rgb * w;
			weight_sum += texel_weight * w;
			total += w;
		}
		if (total > 1e-4) {
			frag_color.rgb = sum / total;
			center_weight = weight_sum / total;
		} else {
			center_weight = 0.0;
			sample_weight = 0.0;
		}
	}

	float mix_amount;
	// The larger of the two only where the blur gathered here is in front of the pixel (as the compute path): the other
	// way round, a pixel in focus beside a blurred background was replaced by it (board task 1179).
	if (center_weight < sample_weight) {
		mix_amount = min(1.0, max(0.0, max(abs(center_weight), abs(sample_weight)) - DEPTH_GAP));
	} else {
		mix_amount = min(1.0, max(0.0, abs(sample_weight) - DEPTH_GAP));
	}

	if ((params.shape_flags & BOKEH_LONGITUDINAL_CA) != 0u) {
		// Red and blue have their own circles of confusion (longitudinal chromatic aberration), but the blend takes one
		// amount: the larger, so neither channel keeps the sharp full-resolution color where its blur reaches.
		float center_rb = bokeh_blur_red_blue(center_weight);
		float sample_rb = bokeh_blur_red_blue(sample_weight);
		float mix_rb;
		if (center_rb < sample_rb) {
			mix_rb = min(1.0, max(0.0, max(abs(center_rb), abs(sample_rb)) - DEPTH_GAP));
		} else {
			mix_rb = min(1.0, max(0.0, abs(sample_rb) - DEPTH_GAP));
		}
		mix_amount = max(mix_amount, mix_rb);
	}

	// let alpha blending take care of mixing
	frag_color.a = mix_amount;
#endif
}
