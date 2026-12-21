// Contact-hardening 2D shadows (SHADOW_FILTER_CONTACT; webgpu_site/LIGHTING_2D_DESIGN.md phase 3, board task 541), the
// Compatibility port of servers/rendering/renderer_rd/shaders/canvas_shadow_contact_inc.glsl (read it for how it works). OpenGL ES 3.0
// has no textureGather, so the blocker search is 5 single taps (the RD version reads 2 texels at each) and the 7 filter taps are
// nearest, where the RD version's are bilinear.
//
// Needs light_array, shadow_atlas_texture and SHADOW_DEPTH().

float contact_shadow_noise() {
	return fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
}

// p_uv: u, row, normalized axis distance of the receiver. 0 lit, 1 in shadow.
float contact_shadow(uint p_light, vec3 p_uv) {
	vec2 source = unpackHalf2x16(floatBitsToUint(light_array[p_light].shadow_pixel_size));
	float texel = 1.0 / float(textureSize(shadow_atlas_texture, 0).x);
	float row = p_uv.y;
	float receiver = p_uv.z;
	if (source.x <= 0.0 || source.y <= 0.0) {
		return step(SHADOW_DEPTH(vec2(p_uv.x, row)), receiver);
	}

	float z_far = 1.0 / light_array[p_light].shadow_zfar_inv;
	float uv_per_unit = 0.125 / max(receiver * z_far, 1.0);
	float sector = floor(p_uv.x * 4.0) * 0.25;
	float u_min = sector + texel;
	float u_max = sector + 0.25 - 2.0 * texel;

	float max_width = min(source.y, 4.0 * source.x);
	float search = max(max_width * uv_per_unit, texel);
	float bias = receiver - light_array[p_light].shadow_zfar_inv;
	float blocker = 0.0; // the blocker nearest to the receiver in depth
	float blocker_count = 0.0;
	for (int i = 0; i < 5; i++) {
		float depth = SHADOW_DEPTH(vec2(clamp(p_uv.x + search * (float(i) - 2.0) * 0.5, u_min, u_max), row));
		if (depth < bias) {
			blocker = max(blocker, depth);
			blocker_count += 1.0;
		}
	}
	if (blocker_count < 0.5) {
		return 0.0;
	}
	if (blocker_count > 4.5) {
		return 1.0;
	}

	float half_width = min(source.x * (receiver - blocker) / blocker, max_width) * uv_per_unit;
	if (half_width < 0.5 * texel) {
		return step(SHADOW_DEPTH(vec2(p_uv.x, row)), receiver);
	}

	float step_u = half_width * (2.0 / 7.0);
	float jitter = (contact_shadow_noise() - 0.5) * step_u * clamp(step_u / texel - 1.0, 0.0, 1.0);
	float shadow = 0.0;
	for (int i = -3; i <= 3; i++) {
		shadow += step(SHADOW_DEPTH(vec2(clamp(p_uv.x + step_u * float(i) + jitter, u_min, u_max), row)), receiver);
	}
	return shadow / 7.0;
}
