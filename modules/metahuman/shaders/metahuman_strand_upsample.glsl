#[compute]

#version 450

#VERSION_DEFINES

// Brings hair drawn at a lower resolution (rendering/hair/strand_quality Reduced, or a screen too large for
// the slice buffer on the web) to the screen's. Each screen pixel takes the four hair pixels around it,
// bilinearly, but only those in front of its own scene depth, so that hair behind an edge of the scene does
// not bleed over it (a depth aware upsample, as in Yang, Sander and Lawrence, "Geometry-Aware Framebuffer
// Level of Detail", EGSR 2008). The raster draws a hair pixel wherever the farthest scene depth it covers
// lets hair through, so nothing is missing behind an edge either.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0) uniform sampler2D hair_color; // Premultiplied; a is the coverage.
layout(set = 0, binding = 1) uniform sampler2D hair_surface; // Motion vector, depth of the nearest hair.
layout(set = 0, binding = 2) uniform sampler2D scene_depth;
layout(set = 0, binding = 3, rgba16f) uniform restrict writeonly image2D color_image;
layout(set = 0, binding = 4, rgba32f) uniform restrict writeonly image2D surface_image;

layout(push_constant, std430) uniform Params {
	ivec2 size; // The screen's.
	ivec2 hair_size;
	uint scale; // Screen pixels to a hair pixel, along each axis.
	uint pad[3];
}
params;

void main() {
	ivec2 pix = ivec2(gl_GlobalInvocationID.xy);
	if (pix.x >= params.size.x || pix.y >= params.size.y) {
		return;
	}
	vec2 at = (vec2(pix) + 0.5) / float(params.scale) - 0.5;
	ivec2 base = ivec2(floor(at));
	vec2 f = at - vec2(base);
	float depth = texelFetch(scene_depth, pix, 0).r;
	vec4 color = vec4(0.0);
	vec3 surface = vec3(0.0);
	float most = 0.0;
	for (int i = 0; i < 4; i++) {
		ivec2 offset = ivec2(i & 1, i >> 1);
		ivec2 from = clamp(base + offset, ivec2(0), params.hair_size - 1);
		vec4 hair = texelFetch(hair_color, from, 0);
		if (hair.a <= 0.0) {
			continue;
		}
		vec3 at_hair = texelFetch(hair_surface, from, 0).xyz;
		// Reverse depth: nearer is larger.
		if (at_hair.z < depth) {
			continue;
		}
		float weight = (offset.x == 1 ? f.x : 1.0 - f.x) * (offset.y == 1 ? f.y : 1.0 - f.y);
		color += hair * weight;
		if (hair.a * weight > most) {
			most = hair.a * weight;
			surface = at_hair;
		}
	}
	imageStore(color_image, pix, color);
	imageStore(surface_image, pix, vec4(surface, 0.0));
}
