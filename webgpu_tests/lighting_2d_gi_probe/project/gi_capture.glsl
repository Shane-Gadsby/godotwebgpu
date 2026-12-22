#[compute]
#version 450
// Stands in for the capture pass: draws the fixture straight into the GI target (rgb = radiance sent back, a = opacity).
// In the engine this is a canvas draw of the marked items at GI resolution; here it is a procedural scene so the probe
// needs no engine feature. Its cost is therefore not the engine's capture cost, see the notes.
#include "gi_common.inc"

layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0, rgba16f) uniform restrict writeonly image2D cap_img;

float hash(vec2 p) {
	return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

// Coverage from a signed distance in reference (960 x 540) pixels, anti-aliased over one GI pixel.
float cov(float sd, float scale) {
	return clamp(0.5 - sd * scale, 0.0, 1.0);
}

float sd_box(vec2 p, vec2 c, vec2 h) {
	vec2 q = abs(p - c) - h;
	return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}

void put(inout vec4 col, vec3 rgb, float c) {
	col.rgb = mix(col.rgb, rgb, c);
	col.a = mix(col.a, 1.0, c);
}

void main() {
	ivec2 t = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(t, pc.size))) {
		return;
	}
	vec4 col = vec4(0.0);
	if (all(lessThan(t, pc.content))) {
		float scale = float(pc.content.x) / 960.0; // GI pixels per reference pixel
		vec2 q = (vec2(t) + 0.5) / scale;
		if (pc.scene == 1) {
			put(col, vec3(6.0, 4.0, 2.0), cov(length(q - vec2(480.0, 270.0)) - 8.0, scale));
		} else {
			// The room: a wall all round the screen.
			float inner = max(abs(q.x - 480.0) - 474.0, abs(q.y - 270.0) - 264.0);
			put(col, vec3(0.05, 0.05, 0.06), cov(-inner, scale));
			// A thin wall, 2 reference pixels thick: the leak test.
			put(col, vec3(0.04, 0.04, 0.05), cov(sd_box(q, vec2(480.0, 230.0), vec2(1.0, 170.0)), scale));
			// A pillar 3 pixels wide.
			put(col, vec3(0.04, 0.04, 0.05), cov(sd_box(q, vec2(360.0, 290.0), vec2(1.5, 25.0)), scale));
			// A big red occluder.
			put(col, vec3(0.20, 0.05, 0.05), cov(length(q - vec2(240.0, 110.0)) - 40.0, scale));
			// Pixel art blocks.
			if (q.x > 560.0 && q.x < 900.0 && q.y > 300.0 && q.y < 460.0) {
				vec2 cell = floor(q / 16.0);
				float h = hash(cell);
				if (h < 0.18) {
					put(col, vec3(h * 4.0, 0.5, 1.0 - h * 4.0) * 0.15, cov(sd_box(q, (cell + 0.5) * 16.0, vec2(8.0)), scale));
				}
			}
			// The emitters: warm, cyan, and a green strip under the thin wall.
			put(col, vec3(6.0, 4.0, 2.0), cov(length(q - vec2(240.0, 270.0)) - 10.0, scale));
			put(col, vec3(1.2, 4.0, 6.0), cov(length(q - vec2(720.0, 150.0)) - 7.0, scale));
			put(col, vec3(1.5, 5.0, 1.5), cov(sd_box(q, vec2(700.0, 480.0), vec2(60.0, 2.0)), scale));
		}
	}
	imageStore(cap_img, t, col);
}
