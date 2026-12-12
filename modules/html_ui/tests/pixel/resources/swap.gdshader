shader_type canvas_item;

// The picture of the element and what is inside it, read back and swizzled: a green box comes out blue.
uniform sampler2D screen_texture : hint_screen_texture, filter_nearest;
uniform float mix_amount = 1.0;

void fragment() {
	vec4 c = texture(screen_texture, SCREEN_UV);
	vec3 swapped = vec3(c.b, c.r, c.g);
	COLOR = vec4(mix(c.rgb, swapped, mix_amount), c.a);
}
