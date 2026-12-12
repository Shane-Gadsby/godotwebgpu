shader_type canvas_item;

// Inverts the colour of the picture: what Chrome's invert(1) does. Used by the filter_chain fixture, whose Chrome twin says invert(1).
uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_nearest;

void fragment() {
	vec4 c = textureLod(screen_texture, SCREEN_UV, 0.0);
	if (c.a > 0.0001) {
		c.rgb /= c.a;
	}
	c.rgb = vec3(1.0) - c.rgb;
	COLOR *= c;
}
