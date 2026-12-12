// An outline round whatever the element drew, text included: filter: shader(url(res://shaders/outline.gdshader)).
// --shader-width is in CSS px; give the element -godot-material-margin at least as wide, or the outline is cut.
shader_type canvas_item;

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear;
uniform vec4 outline_color : source_color = vec4(1.0, 0.85, 0.1, 1.0);
uniform float width = 2.0;
uniform float html_scale = 1.0;

void fragment() {
	vec4 c = texture(screen_texture, SCREEN_UV);
	vec2 step_px = SCREEN_PIXEL_SIZE * width * html_scale;
	float a = 0.0;
	for (int i = 0; i < 24; i++) {
		float ang = float(i) / 24.0 * 6.2831853;
		a = max(a, texture(screen_texture, SCREEN_UV + vec2(cos(ang), sin(ang)) * step_px).a);
		a = max(a, texture(screen_texture, SCREEN_UV + vec2(cos(ang), sin(ang)) * step_px * 0.5).a);
	}
	float edge = a * outline_color.a;
	COLOR = vec4(mix(outline_color.rgb, c.rgb, c.a), max(c.a, edge));
}
