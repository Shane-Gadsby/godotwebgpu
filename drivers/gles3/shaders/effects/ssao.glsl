/* clang-format off */
#[modes]

mode_ssao =
mode_blur = #define MODE_BLUR

#[specializations]

USE_MULTIVIEW = false

#[vertex]
layout(location = 0) in vec2 vertex_attrib;

/* clang-format on */

void main() {
	gl_Position = vec4(vertex_attrib, 1.0, 1.0);
}

/* clang-format off */
#[fragment]
/* clang-format on */

// The Compatibility renderer's ambient occlusion (GLES3::SSAO). mode_ssao reads the depth of the 3D pass and writes the
// visibility in r and the view depth in g and b (16 bits); mode_blur is one direction of a depth-aware 5-tap blur of it.
// scene.glsl applies the result to ambient light.

layout(location = 0) out highp vec4 frag_color;

// The view depth is stored as its square root over the fade out distance, so that near surfaces keep their precision.
highp vec2 ssao_pack_depth(highp float p_depth) {
	highp float v = floor(clamp(p_depth, 0.0, 1.0) * 65535.0 + 0.5);
	return vec2(floor(v / 256.0), mod(v, 256.0)) / 255.0;
}

highp float ssao_unpack_depth(highp vec2 p_packed) {
	return (floor(p_packed.x * 255.0 + 0.5) * 256.0 + floor(p_packed.y * 255.0 + 0.5)) / 65535.0;
}

#ifdef MODE_BLUR

uniform highp sampler2D source_ssao; // texunit:0
// The part of the textures that holds this view: its first and last column.
uniform highp vec2 column_range;
uniform highp vec2 blur_direction;
// The difference in depth, relative to the pixel's own, at which a neighbor no longer counts.
uniform highp float edge_threshold;

void main() {
	highp ivec2 position = ivec2(gl_FragCoord.xy);
	highp ivec2 first = ivec2(int(column_range.x), 0);
	highp ivec2 last = ivec2(int(column_range.y), textureSize(source_ssao, 0).y - 1);
	highp ivec2 direction = ivec2(blur_direction);

	highp vec4 center = texelFetch(source_ssao, position, 0);
	highp float center_root = ssao_unpack_depth(center.gb);
	highp float center_depth = center_root * center_root;
	highp float inv_range = 1.0 / max(center_depth * edge_threshold, 1e-6);

	highp float sum = center.r;
	highp float weight_sum = 1.0;
	for (int i = -2; i <= 2; i++) {
		if (i == 0) {
			continue;
		}
		highp vec4 tap = texelFetch(source_ssao, clamp(position + direction * i, first, last), 0);
		highp float tap_root = ssao_unpack_depth(tap.gb);
		// Half weight for the outer taps: every position of the 4x4 sampling pattern then counts once.
		highp float weight = (i == -2 || i == 2 ? 0.5 : 1.0) * max(1.0 - abs(tap_root * tap_root - center_depth) * inv_range, 0.0);
		sum += tap.r * weight;
		weight_sum += weight;
	}

	frag_color = vec4(sum / weight_sum, center.gb, 1.0);
}

#else // !MODE_BLUR

#ifdef USE_MULTIVIEW
uniform highp sampler2DArray depth_buffer_array; // texunit:0
#else
uniform highp sampler2D depth_buffer; // texunit:0
#endif

uniform highp float view;
uniform highp mat4 inv_projection;
// x and y: view space to UV at a clip w of 1. z and w: clip w = z * view depth + w.
uniform highp vec4 radius_info;
// The size of this view's part of the target, and its first column.
uniform highp vec2 target_size;
uniform highp float target_column;
uniform highp float radius;
uniform highp float intensity;
uniform highp float power;
uniform highp float horizon;
uniform highp float detail;
uniform highp float fade_from;
uniform highp float fade_to;
uniform highp int sample_count;
// Depth texels between a pixel and the neighbors its normal comes from.
uniform highp int normal_step;

// Unit vectors a golden angle apart: any first N of them cover the circle evenly.
const highp vec2 KERNEL[20] = vec2[20](
		vec2(1.0, 0.0), vec2(-0.737369, 0.675490), vec2(0.087426, -0.996171), vec2(0.608439, 0.793601),
		vec2(-0.984713, -0.174182), vec2(0.843755, -0.536729), vec2(-0.259604, 0.965715), vec2(-0.460907, -0.887449),
		vec2(0.939321, 0.343039), vec2(-0.924346, 0.381556), vec2(0.423846, -0.905734), vec2(0.299284, 0.954164),
		vec2(-0.865211, -0.501408), vec2(0.976676, -0.214719), vec2(-0.575129, 0.818062), vec2(-0.128511, -0.991708),
		vec2(0.764649, 0.644447), vec2(-0.999146, 0.041318), vec2(0.708829, -0.705380), vec2(-0.046192, 0.998933));

// The kernel's rotation for each pixel of a 4x4 tile: 16 angles over a full turn, ordered so neighbors differ.
const highp vec2 ROTATIONS[16] = vec2[16](
		vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.707107, 0.707107), vec2(-0.707107, -0.707107),
		vec2(0.0, 1.0), vec2(0.0, -1.0), vec2(-0.707107, 0.707107), vec2(0.707107, -0.707107),
		vec2(0.923880, 0.382683), vec2(-0.923880, -0.382683), vec2(0.382683, 0.923880), vec2(-0.382683, -0.923880),
		vec2(-0.382683, 0.923880), vec2(0.382683, -0.923880), vec2(-0.923880, 0.382683), vec2(0.923880, -0.382683));

highp ivec2 depth_size;

// Matches the darkness of Forward+ (ASSAO) at the same intensity, on creases and contacts.
const highp float STRENGTH = 0.65;

highp float fetch_depth(highp ivec2 p_texel) {
#ifdef USE_MULTIVIEW
	return texelFetch(depth_buffer_array, ivec3(p_texel, int(view)), 0).r;
#else
	return texelFetch(depth_buffer, p_texel, 0).r;
#endif
}

highp vec3 view_position(highp ivec2 p_texel) {
	highp vec2 uv = (vec2(p_texel) + 0.5) / vec2(depth_size);
	highp vec4 position = inv_projection * vec4(vec3(uv, fetch_depth(p_texel)) * 2.0 - 1.0, 1.0);
	return position.xyz / position.w;
}

// How much a surface at p_offset from the pixel occludes it.
highp float occlusion_of(highp vec3 p_offset, highp vec3 p_normal, highp float p_inv_radius_squared) {
	highp float distance_squared = dot(p_offset, p_offset) + 1e-8;
	highp float cosine = dot(p_normal, p_offset) * inversesqrt(distance_squared);
	return max(cosine - horizon, 0.0) * max(1.0 - distance_squared * p_inv_radius_squared, 0.0);
}

void main() {
#ifdef USE_MULTIVIEW
	depth_size = textureSize(depth_buffer_array, 0).xy;
#else
	depth_size = textureSize(depth_buffer, 0);
#endif
	highp ivec2 last = depth_size - 1;
	highp vec2 local = gl_FragCoord.xy - vec2(target_column, 0.0);
	highp ivec2 texel = clamp(ivec2(local / target_size * vec2(depth_size)), ivec2(0), last);

	if (fetch_depth(texel) == 0.0) { // The background (reversed Z).
		frag_color = vec4(1.0, 1.0, 1.0, 1.0);
		return;
	}

	highp vec3 position = view_position(texel);
	highp float view_depth = -position.z;

	// The normal from the depth: of the two neighbors on each axis, the one closer in depth.
	highp ivec2 step_x = ivec2(normal_step, 0);
	highp ivec2 step_y = ivec2(0, normal_step);
	highp vec3 left = view_position(clamp(texel - step_x, ivec2(0), last)) - position;
	highp vec3 right = view_position(clamp(texel + step_x, ivec2(0), last)) - position;
	highp vec3 down = view_position(clamp(texel - step_y, ivec2(0), last)) - position;
	highp vec3 up = view_position(clamp(texel + step_y, ivec2(0), last)) - position;
	highp vec3 dx = abs(right.z) < abs(left.z) ? right : -left;
	highp vec3 dy = abs(up.z) < abs(down.z) ? up : -down;
	highp vec3 normal = normalize(cross(dx, dy));
	highp vec3 to_camera = radius_info.z != 0.0 ? -position : vec3(0.0, 0.0, 1.0);
	if (dot(normal, to_camera) < 0.0) {
		normal = -normal;
	}

	// The radius on screen, at least two texels and at most a tenth of the screen's height (texture cache).
	highp float clip_w = radius_info.z * position.z + radius_info.w;
	highp vec2 radius_texels = radius * radius_info.xy / max(clip_w, 1e-4) * vec2(depth_size);
	highp float longest = 0.1 * float(depth_size.y);
	radius_texels *= min(1.0, longest / max(radius_texels.y, 1e-4));
	radius_texels = max(radius_texels, vec2(2.0));

	highp float inv_radius_squared = 1.0 / max(radius * radius, 1e-8);
	highp ivec2 tile = ivec2(local) & 3;
	highp vec2 rotation = ROTATIONS[tile.y * 4 + tile.x];
	highp mat2 rotate = mat2(rotation, vec2(-rotation.y, rotation.x));
	highp float inv_count = 1.0 / float(sample_count);

	highp float occlusion = 0.0;
	for (int i = 0; i < sample_count; i++) {
		highp vec2 offset = rotate * KERNEL[i] * sqrt((float(i) + 0.5) * inv_count) * radius_texels;
		highp ivec2 tap = clamp(ivec2(floor(vec2(texel) + 0.5 + offset)), ivec2(0), last);
		occlusion += occlusion_of(view_position(tap) - position, normal, inv_radius_squared);
	}
	occlusion *= inv_count;

	// Detail: the four neighbors again, for contact darkening finer than the kernel's spacing.
	highp float fine = occlusion_of(left, normal, inv_radius_squared) + occlusion_of(right, normal, inv_radius_squared) + occlusion_of(down, normal, inv_radius_squared) + occlusion_of(up, normal, inv_radius_squared);
	occlusion += detail * 0.25 * fine;

	highp float visibility = pow(clamp(1.0 - occlusion * intensity * STRENGTH, 0.0, 1.0), power);
	visibility = mix(visibility, 1.0, clamp((view_depth - fade_from) / max(fade_to - fade_from, 1e-4), 0.0, 1.0));

	frag_color = vec4(visibility, ssao_pack_depth(sqrt(clamp(view_depth / max(fade_to, 1e-4), 0.0, 1.0))), 1.0);
}

#endif // MODE_BLUR
