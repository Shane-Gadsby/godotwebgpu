// Rings centred on the pointer, read against the tile the shader draws (html_pointer is in the UV of the tile, outside 0..1 when the
// pointer is over another tile), and a thin line on the tile's own edge. Tiles that read the pointer against themselves draw one set of
// rings that runs on from tile to tile; tiles that all read it against the first would each draw a copy of it.
shader_type canvas_item;

uniform vec2 html_size;
uniform vec2 html_pointer = vec2(-10.0);

void fragment() {
	vec2 px = UV * html_size;
	float d = length((UV - html_pointer) * html_size);
	float ring = step(0.5, fract(d / 14.0));
	vec3 col = mix(vec3(0.10, 0.12, 0.20), vec3(0.95, 0.72, 0.2), ring * (1.0 - smoothstep(40.0, 170.0, d)));
	if (px.x < 1.0 || px.y < 1.0 || px.x > html_size.x - 1.0 || px.y > html_size.y - 1.0) {
		col = vec3(0.3, 0.9, 1.0);
	}
	COLOR = vec4(col, 1.0);
}
