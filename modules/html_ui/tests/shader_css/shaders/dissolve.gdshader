// A dissolve: filter: shader(url(res://shaders/dissolve.gdshader)) burns the element away along a noise field.
// --shader-progress 0 is whole, 1 is gone; --shader-edge-color glows along the burning edge.
shader_type canvas_item;

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear;
uniform float progress : hint_range(0.0, 1.0) = 0.0;
uniform vec4 edge_color : source_color = vec4(1.0, 0.45, 0.1, 1.0);
uniform float edge_width = 0.08;
uniform float cell = 10.0; // px of the coarse noise
uniform vec2 html_size;

float hash(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}

void fragment() {
	vec4 c = texture(screen_texture, SCREEN_UV);
	vec2 px = UV * html_size;
	float n = noise(px / cell) * 0.65 + noise(px / (cell * 0.35)) * 0.35;
	float t = progress * (1.0 + edge_width);
	float alive = step(t, n);
	float band = alive * (1.0 - smoothstep(t, t + edge_width, n));
	vec3 rgb = mix(c.rgb, edge_color.rgb, band * 0.9);
	COLOR = vec4(rgb, c.a * alive);
}
