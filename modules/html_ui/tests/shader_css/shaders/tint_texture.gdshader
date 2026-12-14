// A texture uniform from CSS: --shader-tex: url(res://art/noise.png). The texture tiles over the element at html_size.
shader_type canvas_item;

uniform sampler2D tex : repeat_enable, filter_nearest;
uniform vec4 tint : source_color = vec4(1.0);
uniform float tiles = 4.0;

void fragment() {
	COLOR = texture(tex, UV * tiles) * tint;
}
