#[vertex]

#version 450

#VERSION_DEFINES

// The LightOccluder2Ds of a canvas drawn into the 2D global illumination capture (board task 592), so they block the indirect light
// as they shadow the direct. They are merged into one vertex buffer in canvas space, drawn with one call (board task 928): a closed
// polygon as its triangles, an open one as quads along its lines, two GI pixels wide, so that no ray slips between the texels of a
// one pixel line.

layout(location = 0) in highp vec2 vertex; // a line's first end
layout(location = 1) in highp vec2 other; // a line's second end
layout(location = 2) in highp vec4 color; // premultiplied: rgb what the surface sends back, a how much it blocks
layout(location = 3) in highp float corner; // a line quad's corner, 0 to 3; negative for a triangle's vertex

layout(location = 0) flat out highp vec4 color_interp;

layout(push_constant, std430) uniform Params {
	mat2x4 modelview; // canvas to clip space, as two rows
	vec2 width; // half a line quad's width in clip space, per axis
	vec2 pad;
}
params;

void main() {
	mat4 to_clip = mat4(params.modelview[0], params.modelview[1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
	vec2 pos = (vec4(vertex, 0.0, 1.0) * to_clip).xy;
	if (corner >= 0.0) {
		vec2 a = pos;
		vec2 b = (vec4(other, 0.0, 1.0) * to_clip).xy;
		// Built in GI pixels (clip / width), where the quad is two pixels wide whatever the target's shape.
		vec2 along = (b - a) / params.width;
		vec2 dir = dot(along, along) > 0.0 ? normalize(along) : vec2(1.0, 0.0);
		vec2 side = vec2(-dir.y, dir.x);
		// The ends are stretched by the half width, so corners join.
		int index = int(corner);
		vec2 end = (index & 2) != 0 ? b + dir * params.width : a - dir * params.width;
		pos = end + ((index & 1) != 0 ? side : -side) * params.width;
	}
	color_interp = color;
	gl_Position = vec4(pos, 0.0, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

layout(location = 0) flat in highp vec4 color_interp;

layout(location = 0) out vec4 frag_color;

void main() {
	frag_color = color_interp;
}
