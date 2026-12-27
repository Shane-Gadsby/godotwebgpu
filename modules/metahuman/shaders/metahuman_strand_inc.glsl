// Shared by the strand raster and resolve shaders (MetaHumanStrandEffect, which fills these).

#define SLICES 4
// Near coverage that hides what is behind it: 1 - exp(-4.6) is 99%, in steps of 1 / 4096 of a pixel.
#define SOLID_COVERAGE 18842u

// One head's hair on screen.
struct Instance {
	mat4 clip_from_object; // Y up, w the view depth.
	mat4 world_from_object;
	mat4 motion_from_object; // Clip without the jitter, Y up, this frame and last.
	mat4 previous_motion_from_object;
	uvec4 ids; // First point of its groom, first segment id, points drawn, points of the groom.
	vec4 shape; // Width scale (decimation included), slice depth scale, root width scale, tip width scale.
	vec4 atlas_offset; // Density atlas uvw of the grid's origin; w: root darkening.
	vec4 atlas_scale; // Density atlas uvw per object unit; w: scatter.
	vec4 grid_origin; // Object space; w: roughness.
	vec4 grid_extent; // w: specular.
	vec4 head_center; // Object space; w: share of greyed strands.
	vec4 root_color; // Linear, as are the colors below.
	vec4 tip_color;
	vec4 variation_a;
	vec4 variation_b;
	vec4 hair_color;
	vec4 white_color;
};
