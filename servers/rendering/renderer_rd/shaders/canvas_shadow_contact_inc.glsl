// Contact-hardening 2D shadows (SHADOW_FILTER_CONTACT; webgpu_site/LIGHTING_2D_DESIGN.md phase 3, board task 541).
//
// The shadow atlas row of a light holds, for each of 4 x 512 angles, the distance of the nearest occluder along the sector's axis
// (so the atlas depth is already "distance along the axis", normalized by the light's far plane). A receiver at axis distance d_r
// whose ray crosses a blocker at axis distance d_b sees a light of radius R as a disc, and the penumbra it sits in is
// R * (d_r - d_b) / d_b wide on each side of the geometric edge (the lateral distance, in the light's local units). This is
// percentage-closer soft shadows: a blocker search estimates d_b from a few taps across the angle, the penumbra's width follows
// from it, and a filter of that width averages the shadow test. The blocker depth is the one nearest to the receiver's (the largest
// that is in front of it) rather than the mean, which is the usual choice: an occluder seen at an angle is nearer to the light on
// one side, the mean over a wide window then mistakes it for a blocker far in front of the receiver and softens the shadow where it
// is sharp (the leak of light at contact this filter exists to avoid). In a box-projected sector the angle coordinate is lateral / axis
// distance, so a lateral width w is 0.125 * w / d_r in atlas u (a sector is 0.25 wide and spans lateral / axis from -1 to 1).
//
// Needs canvas_data, light_array, shadow_atlas_texture, shadow_sampler and texture_shadow().

// The two depths one gather reads: the texel to the left and the one to the right of the (texel aligned) position.
vec2 contact_shadow_depths(vec2 p) {
	vec2 unit_p = floor(p / canvas_data.shadow_pixel_size) * canvas_data.shadow_pixel_size;
	return textureGather(sampler2D(shadow_atlas_texture, shadow_sampler), unit_p).wz;
}

// A different value for each pixel and the same one on every frame (interleaved gradient noise), so a filter with fewer taps than
// texels in its width swaps its steps for grain that does not crawl.
float contact_shadow_noise() {
	return fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
}

// How much of the light the receiver at p_uv (u, row, normalized axis distance) is shadowed from: 0 lit, 1 in shadow.
float contact_shadow(uint p_light, vec4 p_uv) {
	// The two floats of LightUniform::shadow_pixel_size (see CanvasLighting2D::pack_contact_shadow_params()).
	vec2 source = unpackHalf2x16(floatBitsToUint(light_array.data[p_light].shadow_pixel_size));
	float texel = canvas_data.shadow_pixel_size;
	if (source.x <= 0.0 || source.y <= 0.0) {
		return texture_shadow(p_uv); // a point source: hard edges, one tap
	}

	float z_far = 1.0 / light_array.data[p_light].shadow_zfar_inv;
	float receiver = p_uv.z;
	float receiver_distance = max(receiver * z_far, 1.0);
	float uv_per_unit = 0.125 / receiver_distance;

	// Taps stay inside the receiver's sector: the next one holds the depths along another axis.
	float sector = floor(p_uv.x * 4.0) * 0.25;
	float u_min = sector + texel;
	float u_max = sector + 0.25 - 2.0 * texel;

	// Blocker search: 5 gathers (10 texels) across the widest penumbra there can be, the middle one at the receiver itself.
	// The widest penumbra is limited to 4 times the light's size as well as to its softness_max (a blocker closer to the light than
	// a fifth of the receiver's distance has no wider one), so the taps are never further apart than a few times the light's size and
	// do not step over an occluder that is that wide.
	float max_width = min(source.y, 4.0 * source.x);
	float search = max(max_width * uv_per_unit, texel);
	float bias = receiver - light_array.data[p_light].shadow_zfar_inv; // a unit of distance
	float blocker = 0.0; // the blocker nearest to the receiver in depth
	float blocker_count = 0.0;
	for (int i = 0; i < 5; i++) {
		float search_offset = (float(i) - 2.0) * 0.5; // -1, -0.5, 0, 0.5, 1
		vec2 depths = contact_shadow_depths(vec2(clamp(p_uv.x + search * search_offset, u_min, u_max), p_uv.y));
		vec2 blocked = vec2(lessThan(depths, vec2(bias)));
		blocker = max(blocker, max(blocked.x * depths.x, blocked.y * depths.y));
		blocker_count += blocked.x + blocked.y;
	}
	if (blocker_count < 0.5) {
		return 0.0; // nothing between the light and the receiver
	}
	if (blocker_count > 9.5) {
		return 1.0; // the whole search window is blocked: deep in the umbra
	}

	float half_width = min(source.x * (receiver - blocker) / blocker, max_width) * uv_per_unit; // atlas u
	if (half_width < 0.5 * texel) {
		return texture_shadow(p_uv); // sharp: at the foot of the occluder
	}

	// Filter: 7 taps, each standing for a seventh of the penumbra's width (2 * half_width), shifted by up to half a tap per pixel
	// once the taps are further apart than a texel.
	float step_u = half_width * (2.0 / 7.0);
	float jitter = (contact_shadow_noise() - 0.5) * step_u * clamp(step_u / texel - 1.0, 0.0, 1.0);
	float shadow = 0.0;
	for (int i = -3; i <= 3; i++) {
		shadow += texture_shadow(vec4(clamp(p_uv.x + step_u * float(i) + jitter, u_min, u_max), p_uv.yzw));
	}
	return shadow / 7.0;
}
