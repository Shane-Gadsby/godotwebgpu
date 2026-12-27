#[compute]

#version 450

#VERSION_DEFINES

// Two passes over the ray march's result (screen_space_contact_shadows.glsl), run when shadow_contact_shadows_blur is
// above 0, each only mixing pixels of the same surface:
// - resolve: a 4x4 average that removes the noise of the jittered ray starts, which would otherwise stay on screen as a
//   checkerboard without temporal antialiasing;
// - SOFTEN: widens the shadow's edge with the distance from the pixel to what casts it, as a light with a size does
//   (percentage-closer soft shadows' blocker search and filter, Fernando 2005, on the screen). Contact stays sharp.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D depth_buffer;
layout(set = 0, binding = 1) uniform sampler2D input_shadow; // Shadow in red, occluder distance (pixels / 255) in green.
#ifdef SOFTEN
layout(r8, set = 0, binding = 2) uniform restrict writeonly image2D output_shadow;
#else
layout(rgba8, set = 0, binding = 2) uniform restrict writeonly image2D output_shadow;
#endif

layout(push_constant, std430) uniform Params {
	ivec2 screen_size;
	float surface_thickness;
	float blur;
}
params;

// Penumbra radius per pixel of occluder distance at a blur of 1, and the largest radius, in pixels of a 1080p image.
#define PENUMBRA_PER_DISTANCE 0.2
#define MAX_RADIUS 12.0
#define SEARCH_TAPS 16
#define FILTER_TAPS 32
#define GOLDEN_ANGLE 2.39996323

float depth;
vec2 slope;
float tolerance;

// 1 for a tap on the same surface as this pixel, falling to 0 for one that is not.
float same_surface(ivec2 pos, ivec2 tap) {
	float expected = depth + dot(slope, vec2(tap - pos));
	float difference = abs(texelFetch(depth_buffer, tap, 0).x - expected);
	return clamp(2.0 - difference / tolerance, 0.0, 1.0);
}

// Tap i of count, evenly spread over a disk (Vogel's spiral).
ivec2 disk_tap(ivec2 pos, int i, int count, float radius) {
	float r = sqrt((float(i) + 0.5) / float(count)) * radius;
	float a = float(i) * GOLDEN_ANGLE;
	return clamp(pos + ivec2(round(vec2(cos(a), sin(a)) * r)), ivec2(0), params.screen_size - ivec2(1));
}

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.screen_size))) {
		return;
	}

	depth = texelFetch(depth_buffer, pos, 0).x;
	if (depth <= 0.0) { // Sky.
		imageStore(output_shadow, pos, vec4(1.0, 0.0, 0.0, 0.0));
		return;
	}

	// Depth along x and y, so that a slanted surface is not rejected as another one. The smaller step of each side is
	// used: at a silhouette the other one belongs to what is behind.
	ivec2 limit = params.screen_size - ivec2(1);
	float left = depth - texelFetch(depth_buffer, max(pos - ivec2(1, 0), ivec2(0)), 0).x;
	float right = texelFetch(depth_buffer, min(pos + ivec2(1, 0), limit), 0).x - depth;
	float up = depth - texelFetch(depth_buffer, max(pos - ivec2(0, 1), ivec2(0)), 0).x;
	float down = texelFetch(depth_buffer, min(pos + ivec2(0, 1), limit), 0).x - depth;
	slope = vec2(abs(left) < abs(right) ? left : right, abs(up) < abs(down) ? up : down);

	// Depth is reverse-Z, so a difference relative to it is a relative difference in distance, as in the ray march.
	tolerance = depth * params.surface_thickness;

#ifdef SOFTEN
	vec2 center = texelFetch(input_shadow, pos, 0).xy;
	float max_radius = MAX_RADIUS * float(params.screen_size.y) / 1080.0;

	// How far off are the occluders that shadow this surface around here?
	float distance_sum = center.x < 0.999 ? center.y : 0.0;
	float distance_weight = center.x < 0.999 ? 1.0 : 0.0;
	for (int i = 0; i < SEARCH_TAPS; i++) {
		ivec2 tap = disk_tap(pos, i, SEARCH_TAPS, max_radius);
		vec2 value = texelFetch(input_shadow, tap, 0).xy;
		if (value.x < 0.999) {
			float weight = same_surface(pos, tap);
			distance_sum += value.y * weight;
			distance_weight += weight;
		}
	}

	float shadow = center.x;
	if (distance_weight > 0.0) {
		float radius = min(params.blur * PENUMBRA_PER_DISTANCE * 255.0 * distance_sum / distance_weight, max_radius);
		if (radius > 2.0) { // Closer than that the resolve's own width is the edge.
			float sum = center.x;
			float weight_sum = 1.0;
			for (int i = 0; i < FILTER_TAPS; i++) {
				ivec2 tap = disk_tap(pos, i, FILTER_TAPS, radius);
				float weight = same_surface(pos, tap);
				sum += texelFetch(input_shadow, tap, 0).x * weight;
				weight_sum += weight;
			}
			shadow = sum / weight_sum;
		}
	}
	imageStore(output_shadow, pos, vec4(shadow, 0.0, 0.0, 0.0));
#else
	// Five taps with halved ends: a box four pixels wide, centred on the pixel. The pixel itself always counts.
	const float tap_weights[5] = float[](0.5, 1.0, 1.0, 1.0, 0.5);
	float sum = 0.0;
	float weight_sum = 0.0;
	float distance_sum = 0.0;
	float distance_weight = 0.0;
	for (int y = -2; y <= 2; y++) {
		for (int x = -2; x <= 2; x++) {
			ivec2 tap = clamp(pos + ivec2(x, y), ivec2(0), limit);
			float weight = tap_weights[x + 2] * tap_weights[y + 2] * same_surface(pos, tap);
			vec2 value = texelFetch(input_shadow, tap, 0).xy;
			sum += value.x * weight;
			weight_sum += weight;
			if (value.x < 0.999) {
				distance_sum += value.y * weight;
				distance_weight += weight;
			}
		}
	}
	imageStore(output_shadow, pos, vec4(sum / weight_sum, distance_weight > 0.0 ? distance_sum / distance_weight : 0.0, 0.0, 0.0));
#endif
}
