#[vertex]

#version 450

#VERSION_DEFINES

// The LightOccluder2Ds of a canvas drawn into the 2D global illumination capture (board task 592), so they block the indirect light
// as they shadow the direct. A closed polygon is drawn from the triangles the SDF is made of; an open one as quads along its lines,
// two GI pixels wide, so that no ray slips between the texels of a one pixel line.

#ifndef MODE_SEGMENT
layout(location = 0) in highp vec2 vertex;
#endif

layout(push_constant, std430) uniform Params {
	mat2x4 modelview; // occluder to clip space, as two rows
	vec4 color; // premultiplied: rgb what the surface sends back, a how much it blocks
	vec4 segment; // MODE_SEGMENT: the two ends, in clip space
	vec2 width; // MODE_SEGMENT: half the quad's width in clip space, per axis
	vec2 pad;
}
params;

void main() {
#ifdef MODE_SEGMENT
	vec2 a = params.segment.xy;
	vec2 b = params.segment.zw;
	// Built in GI pixels (clip / width), where the quad is two pixels wide whatever the target's shape.
	vec2 along = (b - a) / params.width;
	vec2 dir = dot(along, along) > 0.0 ? normalize(along) : vec2(1.0, 0.0);
	vec2 side = vec2(-dir.y, dir.x);
	// Six vertices of two triangles: the ends are stretched by the half width, so corners join.
	int corner = int[](0, 1, 2, 2, 1, 3)[gl_VertexIndex % 6];
	vec2 end = (corner & 2) != 0 ? b + dir * params.width : a - dir * params.width;
	vec2 pos = end + ((corner & 1) != 0 ? side : -side) * params.width;
#else
	vec2 pos = (vec4(vertex, 0.0, 1.0) * mat4(params.modelview[0], params.modelview[1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0))).xy;
#endif
	gl_Position = vec4(pos, 0.0, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

layout(push_constant, std430) uniform Params {
	mat2x4 modelview;
	vec4 color;
	vec4 segment;
	vec2 width;
	vec2 pad;
}
params;

layout(location = 0) out vec4 frag_color;

void main() {
	frag_color = params.color;
}
