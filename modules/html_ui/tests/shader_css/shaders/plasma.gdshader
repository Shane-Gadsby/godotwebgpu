// A background that is drawn, not loaded: background-image: shader(url(res://shaders/plasma.gdshader)).
// The tile is html_size px; colours and speed come from --shader-* properties; TIME moves it.
shader_type canvas_item;

uniform vec4 color_a : source_color = vec4(0.1, 0.0, 0.4, 1.0);
uniform vec4 color_b : source_color = vec4(0.1, 0.8, 0.9, 1.0);
uniform float scale = 24.0; // px per ripple
uniform float phase = 0.0;
uniform float speed = 0.0; // radians a second: 0 keeps it still, which is what the goldens need
uniform vec2 html_size;

void fragment() {
	vec2 p = UV * html_size / scale;
	float t = phase + TIME * speed;
	float v = sin(p.x * 1.3 + t) + sin(p.y * 1.7 - t * 0.7) + sin((p.x + p.y) * 0.9 + t * 0.5) + sin(length(p - html_size / scale * 0.5) * 2.0 - t);
	COLOR = vec4(mix(color_a.rgb, color_b.rgb, 0.5 + 0.25 * v), 1.0);
}
