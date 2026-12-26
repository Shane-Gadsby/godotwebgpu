/* clang-format off */
#[modes]

// Depth of field (CameraAttributes), the Compatibility renderer's copy of Forward+'s
// servers/rendering/renderer_rd/shaders/effects/bokeh_dof.glsl (and bokeh_dof_inc.glsl): keep the two in step.
// The circle of confusion goes into the alpha of a full-resolution copy of the frame, a gather pass blurs it in linear
// light (box and hexagon in two directions, the circle in one spiral), and the result goes back into the frame.
// Bokeh single pass implementation based on https://tuxedolabs.blogspot.com/2018/05/bokeh-depth-of-field-in-single-pass.html

mode_coc = #define MODE_COC
mode_box = #define MODE_BOX
mode_hexagon = #define MODE_HEXAGON
mode_circle = #define MODE_CIRCLE
mode_composite = #define MODE_COMPOSITE

#[specializations]

USE_MULTIVIEW = false
ENCODED_BUFFERS = false
OUTPUT_SOURCE = false
USE_APERTURE = false

#[vertex]
layout(location = 0) in vec2 vertex_attrib;

/* clang-format on */

out vec2 uv_interp;

void main() {
	uv_interp = vertex_attrib * 0.5 + 0.5;
	gl_Position = vec4(vertex_attrib, 1.0, 1.0);
}

/* clang-format off */
#[fragment]
/* clang-format on */

#include "../srgb_inc.glsl"

in vec2 uv_interp;

layout(location = 0) out highp vec4 frag_color;

// How the frame (the internal buffer) holds its light: linear, or sRGB-encoded and scaled by the luminance multiplier.
uniform float source_linear;
uniform float luminance_multiplier;
// Half the range of the blur sizes an 8-bit buffer's alpha holds (ENCODED_BUFFERS).
uniform float coc_range;

vec3 from_source(vec3 p_color) {
	return source_linear > 0.5 ? p_color : srgb_to_linear(p_color / luminance_multiplier);
}

vec3 to_source(vec3 p_color) {
	return source_linear > 0.5 ? p_color : linear_to_srgb(max(p_color, vec3(0.0))) * luminance_multiplier;
}

// The DOF's own buffers: linear light and the signed blur size in pixels (negative in front of the focus). Without a
// float colour buffer they are 8-bit, encoded as the frame is.
highp vec4 from_buffer(highp vec4 p_texel) {
#ifdef ENCODED_BUFFERS
	return vec4(from_source(p_texel.rgb), (p_texel.a * 255.0 - 128.0) / 127.0 * coc_range);
#else
	return p_texel;
#endif
}

highp vec4 to_buffer(highp vec4 p_value) {
#ifdef ENCODED_BUFFERS
	return vec4(to_source(p_value.rgb), (clamp(p_value.a / coc_range, -1.0, 1.0) * 127.0 + 128.0) / 255.0);
#else
	return p_value;
#endif
}

// The pixel's final form: into the frame (OUTPUT_SOURCE) or into a DOF buffer.
highp vec4 to_output(highp vec4 p_value) {
#ifdef OUTPUT_SOURCE
	return vec4(to_source(p_value.rgb), 1.0);
#else
	return to_buffer(p_value);
#endif
}

#ifdef USE_APERTURE
// 1 where the buffer's rows run from the top of the image down (as in Forward+), -1 upside down.
uniform float y_sign;
// Red and blue blur offset and scale (longitudinal chromatic aberration).
uniform vec2 longitudinal_ca;

float blur_red_blue(float p_blur) {
	return p_blur - longitudinal_ca.x - longitudinal_ca.y * abs(p_blur);
}
#endif // USE_APERTURE

#ifdef MODE_COC

#ifdef USE_MULTIVIEW
uniform highp sampler2DArray source_color; // texunit:0
uniform highp sampler2DArray depth_buffer; // texunit:1
uniform float view;
#else
uniform highp sampler2D source_color; // texunit:0
uniform highp sampler2D depth_buffer; // texunit:1
#endif

uniform highp mat4 inv_projection;
// x: enabled, y: the distance it begins at, z: the distance it is full at, w: the physically-based model's blur size.
uniform highp vec4 near_blur;
uniform highp vec4 far_blur;
// x: the physically-based model for the near side, y: for the far side.
uniform vec2 physical_model;
uniform float blur_size;

#ifdef USE_APERTURE
// Tilt-shift. The view ray through a pixel: scale in xy, offset in zw. The plane of focus: its normal in xy, the focal
// length in z, enabled in w.
uniform highp vec4 view_ray;
uniform highp vec4 tilt_plane;

float tilt_focus_distance(vec2 p_uv, float p_focus_distance, out float r_size_scale) {
	vec2 ndc = vec2(p_uv.x * 2.0 - 1.0, (1.0 - p_uv.y * 2.0) * y_sign);
	vec3 ray = vec3(ndc * view_ray.xy + view_ray.zw, -1.0);
	vec3 n = vec3(tilt_plane.xy, sqrt(max(1.0 - dot(tilt_plane.xy, tilt_plane.xy), 0.0)));
	float denom = dot(n, ray);
	float focus = denom < -1e-6 ? -p_focus_distance * n.z / denom : 1e7;
	r_size_scale = (p_focus_distance - tilt_plane.z) / max(focus - tilt_plane.z, 1e-4);
	return focus;
}
#endif // USE_APERTURE

float get_blur_size(float depth) {
	float near_begin = near_blur.y;
	float far_begin = far_blur.y;
	float size_near = near_blur.w;
	float size_far = far_blur.w;
#ifdef USE_APERTURE
	if (tilt_plane.w > 0.5) {
		float scale;
		far_begin = tilt_focus_distance(uv_interp, far_blur.y, scale);
		near_begin = far_begin;
		size_near *= scale;
		size_far *= scale;
	}
#endif
	if (near_blur.x > 0.5 && depth < near_begin) {
		if (physical_model.x > 0.5) {
			float d = abs(near_begin - depth);
			return -(d / (near_begin - d)) * size_near;
		}
		return -(1.0 - smoothstep(near_blur.z, near_blur.y, depth)) * blur_size;
	}
	if (far_blur.x > 0.5 && depth > far_begin) {
		if (physical_model.y > 0.5) {
			float d = abs(far_begin - depth);
			return (d / (far_begin + d)) * size_far;
		}
		return smoothstep(far_blur.y, far_blur.z, depth) * blur_size;
	}
	return 0.0;
}

void main() {
	ivec2 texel = ivec2(gl_FragCoord.xy);
#ifdef USE_MULTIVIEW
	highp float depth = texelFetch(depth_buffer, ivec3(texel, int(view)), 0).r;
	vec3 color = texelFetch(source_color, ivec3(texel, int(view)), 0).rgb;
#else
	highp float depth = texelFetch(depth_buffer, texel, 0).r;
	vec3 color = texelFetch(source_color, texel, 0).rgb;
#endif
	highp vec4 position = inv_projection * vec4(vec3(uv_interp, depth) * 2.0 - 1.0, 1.0);
	color = from_source(color);
	// The gathers weight samples with mix(), and NaN * 0 is still NaN: one bad pixel would blank all around it.
	if (any(isnan(color)) || any(isinf(color))) {
		color = vec3(0.0);
	}
	frag_color = to_buffer(vec4(color, get_blur_size(-position.z / position.w)));
}

#else // !MODE_COC

uniform highp sampler2D source_buffer; // texunit:0

highp vec4 fetch_buffer(vec2 p_uv) {
	return from_buffer(textureLod(source_buffer, p_uv, 0.0));
}

#endif // MODE_COC

#if defined(MODE_BOX) || defined(MODE_HEXAGON) || defined(MODE_CIRCLE)

// Of the gather's steps: a full-resolution pixel for the circle, a pixel of the target for box and hexagon.
uniform vec2 pixel_size;
// Where the first sample is, from the target pixel's centre.
uniform vec2 uv_offset;
uniform float reach_size;

float gather_reach() {
#ifdef USE_APERTURE
	// Red and blue can blur more than green in front of the focus, so the reach grows with them.
	return reach_size * (1.0 + longitudinal_ca.y) + max(longitudinal_ca.x, 0.0);
#else
	return reach_size;
#endif
}

#endif

#if defined(MODE_BOX) || defined(MODE_HEXAGON)

uniform int blur_steps;
// The blur sizes are in full-resolution pixels; a half-size gather that converts them scales by 0.5.
uniform float limit_scale;
// CameraAttributesPhysical.dof_physical_blur_size (see bokeh_physical_size_resolve() in bokeh_dof_inc.glsl).
uniform float physical_size;
// x: the jitter's seed, y: enabled.
uniform vec2 jitter;

// Uniform pdf rand [0;1[
float hash12n(highp vec2 p) {
	p = fract(p * vec2(5.3987, 5.4421));
	p += dot(p.yx, p.xy + vec2(21.5351, 14.3137));
	return fract(p.x * p.y * 95.4307);
}

vec4 weighted_filter_dir(vec2 dir, vec2 uv) {
	dir *= pixel_size;
	highp vec4 color = fetch_buffer(uv);

	highp vec4 accum = color;
	float total = 1.0;

	float spacing = gather_reach() / float(blur_steps);
	highp vec4 dev = vec4(0.0);
	float largest_blur = abs(color.a) * limit_scale;

	if (jitter.y > 0.5) {
		uv += dir * (hash12n(uv + jitter.x) - 0.5);
	}

	for (int i = -blur_steps; i <= blur_steps; i++) {
		if (i == 0) {
			continue;
		}
		float radius = float(i) * spacing;
		vec2 suv = uv + dir * radius;
		radius = abs(radius);

		highp vec4 sample_color = fetch_buffer(suv);
		float limit = (sample_color.a < color.a ? abs(sample_color.a) : abs(color.a)) * limit_scale;

		float m = smoothstep(radius - 0.5, radius + 0.5, limit);
		if (m > 0.0) {
			largest_blur = max(largest_blur, limit);
		}

#ifdef USE_APERTURE
		float sample_rb = blur_red_blue(sample_color.a);
		float color_rb = blur_red_blue(color.a);
		float limit_rb = abs(sample_rb < color_rb ? sample_rb : color_rb) * limit_scale;
		float m_rb = smoothstep(radius - 0.5, radius + 0.5, limit_rb);
		if (m_rb > 0.0) {
			largest_blur = max(largest_blur, limit_rb);
		}
		highp vec4 mv = vec4(m_rb, m, m_rb, m);
		accum += mix(color, sample_color, mv);
		dev += mv * (sample_color - color);
#else
		accum += mix(color, sample_color, m);
		dev += m * (sample_color - color);
#endif
		total += 1.0;
	}

	if (physical_size > 0.5) {
		float positions = 2.0 * min(float(blur_steps), floor((largest_blur + 0.5) / spacing));
		return color + dev / (1.0 + positions);
	}
	return accum / total;
}

#endif // MODE_BOX || MODE_HEXAGON

#ifdef MODE_BOX
// (1, 0), then (0, 1).
uniform vec2 direction;

void main() {
	frag_color = to_output(weighted_filter_dir(direction, uv_interp + uv_offset));
}
#endif

#ifdef MODE_HEXAGON
// The second pass takes the darker of two diagonal blurs of the first, vertical one.
uniform float second_pass;

void main() {
	vec2 uv = uv_interp + uv_offset;
	bool second = second_pass > 0.5;
	highp vec4 color = weighted_filter_dir(second ? normalize(vec2(1.0, 0.577350269189626)) : vec2(0.0, 1.0), uv);
	if (second) {
		highp vec4 color2 = weighted_filter_dir(normalize(vec2(-1.0, 0.577350269189626)), uv);
		color.rgb = min(color.rgb, color2.rgb);
		color.a = (color.a + color2.a) * 0.5;
	}
	frag_color = to_output(color);
}
#endif

#ifdef MODE_CIRCLE

// The radius the spiral starts at, and what it grows by over its radius: smaller is more samples (the quality).
uniform float radius_step;

#ifdef USE_APERTURE
// CameraAttributes' aperture: see bokeh_shape_extent() in bokeh_dof_inc.glsl and
// RendererCameraAttributes::camera_attributes_get_bokeh_shape(). x: custom shape, y: cat's eye.
uniform vec2 aperture_flags;
uniform float blade_count;
// Curvature, rotation (radians).
uniform vec2 blade_shape;
// Barrel offset per frame unit, barrel radius (in aperture radii).
uniform vec2 cats_eye;
uniform vec2 frame_half_extent;
uniform float squeeze;

float shape_extent_at(vec2 p_dir, vec2 p_source_uv, bool p_near) {
	// The aperture's angles run counterclockwise on screen.
	vec2 d = vec2(p_dir.x, -p_dir.y * y_sign);
	if (p_near) {
		d = -d;
	}
	vec2 a = vec2(d.x * squeeze, d.y);
	float scale = length(a);
	vec2 u = a / scale;

	float extent = 1.0;
	if (blade_count >= 3.0) {
		float sector = 6.28318530718 / blade_count;
		float angle = atan(u.y, u.x) - blade_shape.y;
		float phi = angle - sector * floor(angle / sector) - 0.5 * sector;
		extent = mix(cos(0.5 * sector) / cos(phi), 1.0, blade_shape.x);
	}
	if (aperture_flags.y > 0.5) {
		vec2 q = (p_source_uv * 2.0 - 1.0) * frame_half_extent;
		q.y *= -y_sign;
		vec2 c = -cats_eye.x * q;
		float uc = dot(u, c);
		float disc = uc * uc - dot(c, c) + cats_eye.y * cats_eye.y;
		extent = min(extent, disc > 0.0 ? max(uc + sqrt(disc), 0.0) : 0.0);
	}
	return extent / scale;
}
#endif // USE_APERTURE

void main() {
	const float golden_angle = 2.39996323;
	vec2 uv = uv_interp + uv_offset;

	highp vec4 color = fetch_buffer(uv);
	float initial_blur = color.a;
#ifdef USE_APERTURE
	float initial_blur_rb = blur_red_blue(initial_blur);
#endif
	float accum = 1.0;
	float radius = radius_step;
	float reach = gather_reach();

	for (float ang = 0.0; radius < reach; ang += golden_angle) {
		vec2 suv = uv + vec2(cos(ang), sin(ang)) * pixel_size * radius;
		highp vec4 sample_color = fetch_buffer(suv);
		float sample_size = abs(sample_color.a);
		if (sample_color.a > initial_blur) {
			sample_size = clamp(sample_size, 0.0, abs(initial_blur) * 2.0);
		}

#ifdef USE_APERTURE
		float shape_extent = 1.0;
		if (aperture_flags.x > 0.5) {
			// The sample's bokeh reaches this pixel only if it lies inside the aperture's shape.
			shape_extent = shape_extent_at(-vec2(cos(ang), sin(ang)), suv, sample_color.a < 0.0);
			sample_size *= shape_extent;
		}
		float m = smoothstep(radius - 0.5, radius + 0.5, sample_size);
		float sample_rb = blur_red_blue(sample_color.a);
		float sample_size_rb = abs(sample_rb);
		if (sample_rb > initial_blur_rb) {
			sample_size_rb = clamp(sample_size_rb, 0.0, abs(initial_blur_rb) * 2.0);
		}
		float m_rb = smoothstep(radius - 0.5, radius + 0.5, sample_size_rb * shape_extent);
		color += mix(color / accum, sample_color, vec4(m_rb, m, m_rb, m));
#else
		float m = smoothstep(radius - 0.5, radius + 0.5, sample_size);
		color += mix(color / accum, sample_color, m);
#endif
		accum += 1.0;
		radius += radius_step / radius;
	}

	frag_color = to_output(color / accum);
}
#endif // MODE_CIRCLE

#ifdef MODE_COMPOSITE

uniform highp sampler2D bokeh_buffer; // texunit:1

float blend_amount(float p_full, float p_half) {
	return clamp(p_half < p_full ? max(abs(p_full), abs(p_half)) : abs(p_full), 0.0, 1.0);
}

void main() {
	highp vec4 color = from_buffer(texelFetch(source_buffer, ivec2(gl_FragCoord.xy), 0));
	highp vec4 bokeh = from_buffer(textureLod(bokeh_buffer, uv_interp, 0.0));

	float mix_amount = blend_amount(color.a, bokeh.a);
#ifdef USE_APERTURE
	float mix_rb = blend_amount(blur_red_blue(color.a), blur_red_blue(bokeh.a));
	if (max(mix_amount, mix_rb) <= 0.0) {
		discard; // In focus: the frame keeps its pixel.
	}
	color.rgb = mix(color.rgb, bokeh.rgb, vec3(mix_rb, mix_amount, mix_rb));
#else
	if (mix_amount <= 0.0) {
		discard; // In focus: the frame keeps its pixel.
	}
	color.rgb = mix(color.rgb, bokeh.rgb, mix_amount);
#endif
	frag_color = to_output(color);
}
#endif // MODE_COMPOSITE
