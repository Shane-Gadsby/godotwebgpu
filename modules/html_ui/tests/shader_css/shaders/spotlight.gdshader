// The pointer: html_pointer is the pointer in UV of the element, html_hover says it is over it.
shader_type canvas_item;

uniform vec4 base : source_color = vec4(0.12, 0.12, 0.2, 1.0);
uniform vec4 glow : source_color = vec4(1.0, 0.8, 0.3, 1.0);
uniform float radius = 60.0;
uniform vec2 html_size;
uniform vec2 html_pointer = vec2(-1.0);
uniform bool html_hover = false;

void fragment() {
	float d = length((UV - html_pointer) * html_size);
	float k = html_hover ? 1.0 - smoothstep(0.0, radius, d) : 0.0;
	COLOR = vec4(mix(base.rgb, glow.rgb, k), 1.0);
}
