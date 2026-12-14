// A static picture with an alpha, for the places that sample pixels (a mask, a border image): coloured rings with clear between them.
shader_type canvas_item;

void fragment() {
	float d = length((UV - vec2(0.5)) * vec2(1.0, 0.76)) * 2.0;
	float ring = step(0.5, fract(d * 4.0));
	vec3 col = mix(vec3(0.95, 0.4, 0.1), vec3(0.1, 0.6, 0.95), UV.x);
	COLOR = vec4(col, ring);
}
