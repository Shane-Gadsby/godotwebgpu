// A wave through the element: filter: shader(url(res://shaders/wave.gdshader)). --shader-phase moves it, --shader-amplitude is in px.
shader_type canvas_item;

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear;
uniform float amplitude = 6.0;
uniform float wavelength = 40.0;
uniform float phase = 0.0;
uniform vec2 html_size;
uniform float html_scale = 1.0;

void fragment() {
	vec2 px = UV * html_size;
	float dy = sin(px.x / wavelength * 6.2831853 + phase) * amplitude;
	float dx = cos(px.y / wavelength * 6.2831853 + phase) * amplitude * 0.5;
	COLOR = texture(screen_texture, SCREEN_UV + vec2(dx, dy) * SCREEN_PIXEL_SIZE * html_scale);
}
