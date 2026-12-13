// rings.gdshader with the number of rings a uniform (--shader-rings), so a picture can change after it was first drawn.
shader_type canvas_item;

uniform float rings = 4.0;

void fragment() {
	float d = length((UV - vec2(0.5)) * vec2(1.0, 0.76)) * 2.0;
	float ring = step(0.5, fract(d * rings));
	vec3 col = mix(vec3(0.95, 0.4, 0.1), vec3(0.1, 0.6, 0.95), UV.x);
	COLOR = vec4(col, ring);
}
