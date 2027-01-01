layout(push_constant, std430) uniform Params {
	ivec2 size;
	float z_far;
	float z_near;

	bool orthogonal;
	float blur_size;
	float blur_scale;
	int blur_steps;

	bool blur_near_active;
	float blur_near_begin;
	float blur_near_end;
	bool blur_far_active;

	float blur_far_begin;
	float blur_far_end;
	bool second_pass;
	bool half_size;

	bool use_jitter;
	float jitter_seed;
	bool use_physical_near;
	bool use_physical_far;

	float blur_size_near;
	float blur_size_far;

	// CameraAttributes aperture, cat's eye and tilt-shift (BokehDOF::_setup_bokeh_shape()); half floats in pairs.
	uint shape_flags; // Bits 0-7: blade count (0 = circular); BOKEH_SHAPE_* above.
	uint blade_shape; // Blade curvature, rotation (radians).
	uint cats_eye; // Barrel offset per frame unit, barrel radius (in aperture radii).
	uint frame_half_extent;
	uint squeeze_focal_length; // Anamorphic squeeze, focal length (meters).
	uint view_ray_scale;
	uint view_ray_offset;
	float tilt_normal_x;
	float tilt_normal_y;
	uint longitudinal_ca; // Red and blue blur offset, scale (BokehDOF::_setup_longitudinal_ca()); half floats.
}
params;

#define BOKEH_SHAPE_CUSTOM (1u << 8u)
#define BOKEH_SHAPE_CATS_EYE (1u << 9u)
#define BOKEH_SHAPE_TILT (1u << 10u)
#define BOKEH_LONGITUDINAL_CA (1u << 11u)
#define BOKEH_PHYSICAL_SIZE (1u << 12u)

// The silhouettes of things in focus against a blurred background (board task 1179). MSAA averages the samples' depths, so a partly covered pixel on such a silhouette has a blur size between
// the object's and the background's: blurring it by that would throw away its anti-aliasing. The
// blur size pass gives it the object's size instead. In 1 / distance (what the depth buffer holds, up to a scale), the
// averaged depth is linear in coverage, so this is the share of the pixel the near surface covers.
float bokeh_edge_coverage(float p_depth, float p_near_depth, float p_far_depth) {
	float d = params.orthogonal ? -p_depth : 1.0 / p_depth;
	float near_d = params.orthogonal ? -p_near_depth : 1.0 / p_near_depth;
	float far_d = params.orthogonal ? -p_far_depth : 1.0 / p_far_depth;
	return (d - far_d) / max(near_d - far_d, 1e-9);
}

// The half-size blur is upsampled bilinearly into the full-size pixels. A half-size texel in focus (or blurred much less
// than the pixel, and not in front of it) holds that sharp surface's color, not light that reaches the pixel, so it
// would bleed around the silhouette in half-size blocks. This weighs such texels down.
float bokeh_upsample_weight(float p_texel_size, float p_pixel_size) {
	if (p_pixel_size <= 0.0) {
		return 1.0;
	}
	// A texel blurred in front of the focus spreads over the pixel. One under a pixel is sharp, whichever its sign (a
	// surface a fraction of a millimeter in front of the focus has a tiny negative blur size).
	return clamp(p_texel_size < 0.0 ? -p_texel_size : p_texel_size / p_pixel_size, 0.0, 1.0);
}

// The box and hexagon gathers with CameraAttributesPhysical.dof_physical_blur_size (BOKEH_PHYSICAL_SIZE). Upstream's
// gather adds the pixel's own color for every sample outside the blur and divides by all 2 * steps + 1 samples, so it
// is a box of the blur's width only when the blur fills the gather's reach; the physical blur's reach is fixed (32
// pixels), so a smaller blur was mostly the sharp pixel (a 5 pixel blur kept 4 of 25 samples). This divides by the
// sample positions inside the largest blur that reaches the pixel (its own, or a sample's that spreads over it): the
// same estimator with the reach per pixel, identical to upstream's where that blur fills the reach. p_dev is the sum of
// the samples' m * (sample - center).
vec4 bokeh_physical_size_resolve(vec4 p_color, vec4 p_dev, float p_largest_blur, float p_sample_spacing) {
	float positions = 2.0 * min(float(params.blur_steps), floor((p_largest_blur + 0.5) / p_sample_spacing));
	return p_color + p_dev / (1.0 + positions);
}

// The blur sizes in the color's alpha are in full-resolution pixels; a half-size gather steps in half-size pixels.
// Upstream compares the two directly (a half-size blur twice as wide); BOKEH_PHYSICAL_SIZE converts.
float bokeh_physical_size_limit_scale() {
	return ((params.shape_flags & BOKEH_PHYSICAL_SIZE) != 0u && params.half_size) ? 0.5 : 1.0;
}

// Longitudinal chromatic aberration: red and blue focus behind green, so their signed blur (negative in front of the
// focus) is green's minus a constant offset (physical lens) or scaled away from the focus (no physical lens).
// RendererCameraAttributes::camera_attributes_get_longitudinal_chromatic_aberration() has the model.
float bokeh_blur_red_blue(float p_blur) {
	vec2 ca = unpackHalf2x16(params.longitudinal_ca);
	return p_blur - ca.x - ca.y * abs(p_blur);
}

// How far the gathers reach: red and blue can blur more than green in front of the focus, so the reach grows with them.
float bokeh_gather_reach(float p_blur_size) {
	if ((params.shape_flags & BOKEH_LONGITUDINAL_CA) == 0u) {
		return p_blur_size;
	}
	vec2 ca = unpackHalf2x16(params.longitudinal_ca);
	return p_blur_size * (1.0 + ca.y) + max(ca.x, 0.0);
}

// How far the bokeh of a defocused point at p_source_uv reaches in direction p_dir (unit, in pixels, from the point
// toward the pixel that gathers it), relative to its blur radius: 1 for the round default. The aperture is a polygon
// with its corners on the unit circle and its edges bowed out by the blade curvature; an anamorphic lens makes it an
// oval taller than wide by the squeeze; the cat's eye clips it with the barrel's circle. Near-field bokeh are the
// aperture point-reflected. RendererCameraAttributes::camera_attributes_get_bokeh_shape() has the models.
float bokeh_shape_extent(vec2 p_dir, vec2 p_source_uv, bool p_near) {
	// Pixel directions have y down; the aperture's angles run counterclockwise on screen.
	vec2 d = vec2(p_dir.x, -p_dir.y);
	if (p_near) {
		d = -d;
	}
	// The anamorphic oval: x in the round aperture's frame is the screen's x times the squeeze.
	float squeeze = unpackHalf2x16(params.squeeze_focal_length).x;
	vec2 a = vec2(d.x * squeeze, d.y);
	float scale = length(a);
	vec2 u = a / scale;

	float extent = 1.0;
	uint blades = params.shape_flags & 0xFFu;
	if (blades >= 3u) {
		vec2 shape = unpackHalf2x16(params.blade_shape); // Curvature, rotation.
		float sector = 6.28318530718 / float(blades);
		float angle = atan(u.y, u.x) - shape.y;
		float phi = angle - sector * floor(angle / sector) - 0.5 * sector;
		extent = mix(cos(0.5 * sector) / cos(phi), 1.0, shape.x);
	}
	if ((params.shape_flags & BOKEH_SHAPE_CATS_EYE) != 0u) {
		vec2 cats_eye = unpackHalf2x16(params.cats_eye); // Offset per frame unit, barrel radius.
		vec2 q = (p_source_uv * 2.0 - 1.0) * unpackHalf2x16(params.frame_half_extent);
		q.y = -q.y;
		// The barrel's circle sits toward the frame's center, clipping the side of the aperture that faces the edge.
		vec2 c = -cats_eye.x * q;
		// The ray t u leaves the circle |x - c| = R at t = u.c + sqrt((u.c)^2 - |c|^2 + R^2).
		float uc = dot(u, c);
		float disc = uc * uc - dot(c, c) + cats_eye.y * cats_eye.y;
		extent = min(extent, disc > 0.0 ? max(uc + sqrt(disc), 0.0) : 0.0);
	}
	return extent / scale;
}

// Tilt-shift: the distance at which the plane of sharp focus crosses the view ray through p_uv, along -Z, and the blur
// sizes rescaled for it. The circle of confusion at infinity is A f / (s - f) for focus distance s, so a pixel focused
// at s' has (s - f) / (s' - f) times the untilted lens's.
float bokeh_tilt_focus_distance(vec2 p_uv, float p_focus_distance, out float r_size_scale) {
	vec2 ndc = vec2(p_uv.x * 2.0 - 1.0, 1.0 - p_uv.y * 2.0);
	vec3 ray = vec3(ndc * unpackHalf2x16(params.view_ray_scale) + unpackHalf2x16(params.view_ray_offset), -1.0);
	vec3 n = vec3(params.tilt_normal_x, params.tilt_normal_y, 0.0);
	n.z = sqrt(max(1.0 - dot(n.xy, n.xy), 0.0));
	// The plane holds (0, 0, -s): n.(t ray) = n.(0, 0, -s) gives t = -s n.z / n.ray; t is the depth, as ray.z = -1.
	float denom = dot(n, ray);
	float focus = denom < -1e-6 ? -p_focus_distance * n.z / denom : 1e7;
	float f = unpackHalf2x16(params.squeeze_focal_length).y;
	r_size_scale = (p_focus_distance - f) / max(focus - f, 1e-4);
	return focus;
}

// The circle gather reaches only as far as the blur around it needs (board task 1184): a tile maximum of the blur size,
// dilated to the tiles whose blur can spread into each tile (Jimenez, "Next Generation Post Processing in Call of Duty:
// Advanced Warfare", SIGGRAPH 2014). The samples left out are all ones the gather would reject, and a rejected sample
// does not change its mean, so the picture is the same. A tile holds the largest blur size (r) and the largest near
// (negative) blur size (g), in pixels.
#define BOKEH_TILE_SIZE 16

// How far a blur of p_blur_size can reach: red and blue (longitudinal chromatic aberration) and a custom aperture
// narrower across than upright (an anamorphic squeeze under 1) reach past it.
float bokeh_tile_reach(float p_blur_size) {
	if ((params.shape_flags & BOKEH_LONGITUDINAL_CA) != 0u) {
		vec2 ca = unpackHalf2x16(params.longitudinal_ca);
		p_blur_size = p_blur_size * (1.0 + abs(ca.y)) + abs(ca.x);
	}
	if ((params.shape_flags & BOKEH_SHAPE_CUSTOM) != 0u) {
		p_blur_size *= max(1.0, 1.0 / unpackHalf2x16(params.squeeze_focal_length).x);
	}
	return p_blur_size;
}

// The largest blur sizes of one tile of the blur size image.
vec2 bokeh_tile_max(sampler2D p_blur_sizes, int p_channel, ivec2 p_tile) {
	ivec2 from = p_tile * BOKEH_TILE_SIZE;
	ivec2 to = min(from + BOKEH_TILE_SIZE, textureSize(p_blur_sizes, 0));
	vec2 largest = vec2(0.0);
	for (int y = from.y; y < to.y; y++) {
		for (int x = from.x; x < to.x; x++) {
			float size = texelFetch(p_blur_sizes, ivec2(x, y), 0)[p_channel];
			largest = max(largest, vec2(abs(size), -size));
		}
	}
	return largest;
}

// The maxima of the tiles around p_tile whose blur reaches it (within the gather's own reach, params.blur_size).
vec2 bokeh_tile_dilate(sampler2D p_tiles, ivec2 p_tile, ivec2 p_tile_count) {
	float reach = bokeh_gather_reach(params.blur_size);
	// 2 pixels: a sample reads the texels around it, so it can see a tile it does not land in.
	int tiles = int(ceil((reach + 2.0) / float(BOKEH_TILE_SIZE)));
	vec2 largest = vec2(0.0);
	for (int y = max(p_tile.y - tiles, 0); y <= min(p_tile.y + tiles, p_tile_count.y - 1); y++) {
		for (int x = max(p_tile.x - tiles, 0); x <= min(p_tile.x + tiles, p_tile_count.x - 1); x++) {
			vec2 other = texelFetch(p_tiles, ivec2(x, y), 0).rg;
			float gap = length(vec2(max(abs(ivec2(x, y) - p_tile) - 1, ivec2(0)) * BOKEH_TILE_SIZE));
			if (gap <= min(bokeh_tile_reach(other.r), reach) + 2.0) {
				largest.r = max(largest.r, other.r);
			}
			if (gap <= min(bokeh_tile_reach(other.g), reach) + 2.0) {
				largest.g = max(largest.g, other.g);
			}
		}
	}
	return largest;
}

// How far the circle gather of a pixel with blur size p_blur_size, at p_uv, has to go. A sample counts only where its
// blur size passes its distance less half a pixel, and a farther sample's counts as at most twice the pixel's own.
float bokeh_tile_gather_reach(sampler2D p_tiles, vec2 p_uv, ivec2 p_full_size, float p_blur_size) {
	ivec2 tile = clamp(ivec2(p_uv * vec2(p_full_size)), ivec2(0), p_full_size - 1) / BOKEH_TILE_SIZE;
	vec2 largest = texelFetch(p_tiles, tile, 0).rg;
	float needed = largest.r;
	if ((params.shape_flags & BOKEH_LONGITUDINAL_CA) == 0u) {
		needed = min(needed, max(2.0 * abs(p_blur_size), largest.g));
	}
	return min(bokeh_gather_reach(params.blur_size), bokeh_tile_reach(needed) + 0.55);
}

// Where the light of a small bright point goes (board task 1185): a lens spreads it over the point's own blur disc, so a
// sample counts for its share of that disc. A gather averages its accepted samples alike, over the largest disc that
// reaches the pixel, so a point blurred less than what surrounds it (a lamp before a farther background or the sky) lost
// light by the ratio of the two discs' areas. This weighs a sample behind the focus by the pixel's disc area over its own
// (bounded, so a sample almost in focus cannot take over). Samples blurred like the pixel weigh 1, so evenly blurred
// areas are unchanged, and a flat color keeps its value whatever the weights, as the gather divides by their sum. Only
// for physically-sized blur behind the focus: elsewhere the weight is 1.
float bokeh_spread_weight(float p_pixel_size, float p_sample_size) {
	if ((params.shape_flags & BOKEH_PHYSICAL_SIZE) == 0u || p_pixel_size < 1.0 || p_sample_size <= 0.0) {
		return 1.0;
	}
	float reach = bokeh_gather_reach(params.blur_size);
	float ratio = min(p_pixel_size, reach) / clamp(p_sample_size, 0.5, reach);
	return clamp(ratio * ratio, 0.25, 4.0);
}

// Whether a sample that would count for more than 1 reads across the silhouette of something in focus (or in front of
// it): one of the four texels around it is not blurred behind the focus. Its blur size is then a mix that is no disc of
// its own, and weighing by it would carry the object's color into the background.
bool bokeh_spread_mixed(vec4 p_texel_sizes) {
	return any(lessThan(p_texel_sizes, vec4(1.0)));
}

//used to work around downsampling filter
#define DEPTH_GAP 0.0

const float GOLDEN_ANGLE = 2.39996323;

//note: uniform pdf rand [0;1[
float hash12n(vec2 p) {
	p = fract(p * vec2(5.3987, 5.4421));
	p += dot(p.yx, p.xy + vec2(21.5351, 14.3137));
	return fract(p.x * p.y * 95.4307);
}

// The filters weight each sample with mix(color, sample, m), and NaN * 0 is still NaN, so one
// non-finite scene color would blank every pixel within the blur radius, in the bokeh shape. They
// read the scene color through finite_or_zero3() (finite_inc.glsl), which counts it as black.
#include "finite_inc.glsl"
