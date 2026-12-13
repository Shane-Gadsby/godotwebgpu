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
	// The screen texture holds the element's picture premultiplied, and COLOR is straight: the outline goes under the picture
	// (premultiplied: what the element drew plus the outline where it is not covered), then the result is divided by its alpha.
	// mix(outline, c.rgb, c.a) would weigh the picture's colour by its alpha twice and darken every antialiased edge.
	float alpha = c.a + edge * (1.0 - c.a);
	COLOR = vec4(alpha > 0.0001 ? (c.rgb + outline_color.rgb * edge * (1.0 - c.a)) / alpha : outline_color.rgb, alpha);
}
