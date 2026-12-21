// Contact-hardening 2D shadows (SHADOW_FILTER_CONTACT; webgpu_site/LIGHTING_2D_DESIGN.md phase 3, board task 541).
//
// The shadow atlas row of a light holds, for each of 4 x 512 angles, the distance of the nearest occluder along the sector's axis
// (so the atlas depth is already "distance along the axis", normalized by the light's far plane). A receiver at axis distance d_r
// whose ray crosses a blocker at axis distance d_b sees a light of radius R as a disc, and the penumbra it sits in is
// R * (d_r - d_b) / d_b wide on each side of the geometric edge (the lateral distance, in the light's local units). In a box-projected
// sector the angle coordinate is lateral / axis distance, so a lateral width w is 0.125 * w / d_r in atlas u (a sector is 0.25 wide
// and spans lateral / axis from -1 to 1). This is percentage-closer soft shadows with a continuous filter (below), and the filter
// leaves one sector for the next across the 45 degree edge, as a real light's penumbra does.
//
// Needs canvas_data, light_array, shadow_atlas_texture, shadow_sampler and texture_shadow().

// The two depths one gather reads: the texel to the left and the one to the right of the (texel aligned) position.
vec2 contact_shadow_depths(vec2 p) {
	vec2 unit_p = floor(p / canvas_data.shadow_pixel_size) * canvas_data.shadow_pixel_size;
	return textureGather(sampler2D(shadow_atlas_texture, shadow_sampler), unit_p).wz;
}

#define CONTACT_UV_TYPE vec4
#define CONTACT_LIGHT light_array.data[p_light]
#define CONTACT_TEST(m_uv) texture_shadow(m_uv)
// The two floats of LightUniform::shadow_pixel_size (see CanvasLighting2D::pack_contact_shadow_params()).
#define CONTACT_PARAMS \
	vec2 source = unpackHalf2x16(floatBitsToUint(light_array.data[p_light].shadow_pixel_size)); \
	float texel = canvas_data.shadow_pixel_size;

// Where a receiver at (p_axis, p_lat) in sector p_sector's frame sits in the atlas after moving sideways: a point past the sector's
// 45 degree edge is in the next sector's frame, turned a quarter (frame s + 1 is (lateral, -axis) of frame s). Returns (u, axis in
// the frame that holds it, lateral / axis there, which neighbour it fell in: -1, 0 or 1), so a filter crosses a sector's edge as it
// does anywhere else, with no seam on the diagonals.
vec4 contact_locate(float p_sector, float p_axis, float p_lat, float p_texel) {
	float sector = p_sector;
	float axis = p_axis;
	float lat = p_lat;
	float wrap = 0.0;
	if (lat > axis) {
		sector += 1.0;
		float turned = lat;
		lat = -axis;
		axis = turned;
		wrap = 1.0;
	} else if (lat < -axis) {
		sector -= 1.0;
		float turned = -lat;
		lat = axis;
		axis = turned;
		wrap = -1.0;
	}
	sector = mod(sector + 4.0, 4.0) * 0.25;
	float ratio = lat / axis;
	float u = clamp(sector + 0.125 * (1.0 + ratio), sector + p_texel, sector + 0.25 - 2.0 * p_texel);
	return vec4(u, axis, ratio, wrap);
}

// A blocker's axis distance (in units) in the receiver's own frame, from its distance in the frame the tap fell in.
float contact_blocker_axis(float p_depth_units, vec4 p_loc) {
	return p_loc.w == 0.0 ? p_depth_units : (p_loc.w > 0.0 ? -p_depth_units * p_loc.z : p_depth_units * p_loc.z);
}

// How much of the light the receiver at p_uv (u, row, normalized axis distance) is shadowed from: 0 lit, 1 in shadow.
//
// The penumbra is the average of the shadow test over a window of lateral half width W = R * (d_r - d_b) / d_b around the receiver.
// It is built to be a continuous function of the pixel, with no noise to hide and no seams:
//  - the blocker search reads 7 positions (14 texels) across the widest penumbra, weights them with a tent and takes a soft maximum
//    of their depths, so a blocker coming into the window or one tap changing does not step the estimate;
//  - the window is cut into 8 equal intervals and the shadow test (bilinear, so a ramp between two texels) is integrated across each
//    as a trapezoid; where an interval holds an edge, 4 bisection steps place the edge to a fraction of a texel, and the interval is integrated as the one
//    texel wide ramp the test makes there. A window with one edge in it gets its exact coverage, however wide it is.
float contact_shadow(uint p_light, CONTACT_UV_TYPE p_uv) {
	CONTACT_PARAMS
	if (source.x <= 0.0 || source.y <= 0.0) {
		return CONTACT_TEST(vec4(p_uv.xyz, 1.0)); // a point source: hard edges, one tap
	}

	float z_far_inv = CONTACT_LIGHT.shadow_zfar_inv;
	float z_far = 1.0 / z_far_inv;
	float row = p_uv.y;
	float axis = max(p_uv.z * z_far, 1.0); // the receiver's distance along its sector's axis, in units
	float sector = floor(p_uv.x * 4.0);
	float lat = (fract(p_uv.x * 4.0) * 2.0 - 1.0) * axis; // lateral offset, in units
	float uv_per_unit = 0.125 / axis;

	// The widest penumbra there can be is limited to 4 times the light's size as well as to its softness_max (a blocker closer to
	// the light than a fifth of the receiver's distance has no wider one), so the search taps are never far apart.
	float max_width = min(source.y, 4.0 * source.x);
	float soft_sum = 0.0;
	float soft_weight = 0.0;
	float blocked_weight = 0.0;
	for (int i = -3; i <= 3; i++) {
		vec4 loc = contact_locate(sector, axis, lat + float(i) * (max_width / 3.0), texel);
		vec2 depths = contact_shadow_depths(vec2(loc.x, row));
		float tent = 1.0 - abs(float(i)) * 0.25;
		float right = fract(loc.x / texel); // the gather's two texels weigh in as the shadow test's bilinear does, so none pops in
		for (int j = 0; j < 2; j++) {
			float depth = j == 0 ? depths.x : depths.y;
			float b = contact_blocker_axis(depth * z_far, loc);
			float blocked = depth < 0.9999 ? clamp((axis - b) * 4.0, 0.0, 1.0) : 0.0;
			float weight = tent * (j == 0 ? 1.0 - right : right) * blocked;
			float r = clamp(b / axis, 0.0, 1.0); // (a far plane read would overflow the powers below, and weighs 0)
			float r2 = r * r;
			float r4 = r2 * r2;
			float r16 = r4 * r4 * r4 * r4; // a soft maximum: the blocker nearest the receiver in depth dominates
			soft_sum += weight * r16 * r;
			soft_weight += weight * r16;
			blocked_weight += weight;
		}
	}
	if (blocked_weight < 0.002) {
		return 0.0; // nothing between the light and the receiver anywhere in the window
	}
	if (blocked_weight > 3.998) {
		return 1.0; // the whole window is blocked: deep in the umbra
	}

	float blocker = max(soft_sum / max(soft_weight, 1e-30), 1e-3) * axis;
	// The penumbra's half width, in units. It is never narrower than 2 texels (what PCF5 blurs): a hard edge of the shadow map is a
	// texel aliased staircase that shows as specks along an occluder's face, and the filter is what smooths it.
	float texel_units = texel / uv_per_unit; // a texel's width, in units
	float width = max(min(source.x * (axis - blocker) / blocker, max_width), 2.0 * texel_units);

	// The shadow test is a ramp one texel wide where it crosses an edge, so an interval that holds (or ends in) one is integrated as a
	// ramp whose centre is placed from the end values: the area then follows the edge continuously instead of in steps.
	float step_width = width * 0.25; // an interval is 2 * width / 8
	float x = lat - width;
	vec4 loc = contact_locate(sector, axis, x, texel);
	float previous = CONTACT_TEST(vec4(loc.x, row, loc.y * z_far_inv, 1.0));
	float total = 0.0;
	for (int i = 0; i < 8; i++) {
		loc = contact_locate(sector, axis, x + step_width, texel);
		float next = CONTACT_TEST(vec4(loc.x, row, loc.y * z_far_inv, 1.0));
		float area = previous; // of the interval, 0 to 1
		if (abs(next - previous) > 1e-4) {
			float rising = next > previous ? 1.0 : -1.0;
			float centre; // where the ramp crosses 0.5, in units
			if (previous > 0.0 && previous < 1.0) {
				centre = x + rising * (0.5 - previous) * texel_units;
			} else if (next > 0.0 && next < 1.0) {
				centre = x + step_width + rising * (0.5 - next) * texel_units;
			} else {
				float lo = 0.0;
				float hi = 1.0;
				for (int k = 0; k < 4; k++) {
					float mid = 0.5 * (lo + hi);
					vec4 mid_loc = contact_locate(sector, axis, x + step_width * mid, texel);
					float f_mid = CONTACT_TEST(vec4(mid_loc.x, row, mid_loc.y * z_far_inv, 1.0));
					if ((f_mid > 0.5) == (previous > 0.5)) {
						lo = mid;
					} else {
						hi = mid;
					}
				}
				centre = x + step_width * 0.5 * (lo + hi);
				// one of the two ends of what is left lies on the ramp: it places the centre more exactly
				vec4 lo_loc = contact_locate(sector, axis, x + step_width * lo, texel);
				float f_lo = CONTACT_TEST(vec4(lo_loc.x, row, lo_loc.y * z_far_inv, 1.0));
				if (f_lo > 0.0 && f_lo < 1.0) {
					centre = x + step_width * lo + rising * (0.5 - f_lo) * texel_units;
				}
			}
			float z0 = (x - centre) / texel_units;
			float z1 = (x + step_width - centre) / texel_units;
			float p0 = z0 < -0.5 ? 0.0 : (z0 > 0.5 ? z0 : (z0 + 0.5) * (z0 + 0.5) * 0.5);
			float p1 = z1 < -0.5 ? 0.0 : (z1 > 0.5 ? z1 : (z1 + 0.5) * (z1 + 0.5) * 0.5);
			float rise = clamp((p1 - p0) * texel_units / step_width, 0.0, 1.0);
			area = rising > 0.0 ? rise : 1.0 - rise;
		}
		total += area;
		previous = next;
		x += step_width;
	}
	return total * 0.125;
}
