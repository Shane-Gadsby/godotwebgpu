// The Custom tonemapper's curve: Unreal Engine's Film tonemapper parameters (slope, toe, shoulder, black clip, white
// clip) on a straight line in log(x) joined to a tanh toe and shoulder. The model, its sources and the constants'
// derivation are in RendererEnvironmentStorage::tonemap_custom_compute_curve() (servers/rendering/storage/
// environment_storage.cpp); this evaluates it from those constants, in log2(x):
//   p0 = (toe end, shoulder start, line offset, slope), p1 = (toe end value, toe scale, shoulder start value,
//   shoulder scale), p2 = (blend scale, blend offset, slope / toe scale, slope / shoulder scale).
// A copy for the Compatibility renderer is in drivers/gles3/shaders/tonemap_custom_inc.glsl (SDR only).
//
// HDR output: p_max is the output's maximum linear value (1.0 on an SDR display, where nothing below changes). The SDR
// curve is unchanged up to its output value TONEMAP_CUSTOM_HDR_KNEE; above it the rest of the SDR range, up to 1.0, is
// stretched to the display's peak by an S curve (smooth at the knee, held back until the SDR curve is nearly white)
// that reaches p_max where the SDR curve reaches white. That input is also the `white`
// the CPU reports for glow (RendererEnvironmentStorage::tonemap_custom_compute_curve()), so nothing there depends on
// p_max.
#define TONEMAP_CUSTOM_HDR_KNEE 0.5

vec3 tonemap_custom_curve(vec3 x, vec4 p0, vec4 p1, vec4 p2, float p_max) {
	// 1e-10 is far below anything a color buffer holds; it keeps log2() finite, and the toe is at its floor there.
	vec3 l = log2(max(x, vec3(1e-10)));
	vec3 line = p0.w * (l + p0.z);
	// tanh() of a clamped argument: |tanh(10)| rounds to 1.0 in single precision, and some implementations of tanh()
	// overflow to NaN for large arguments.
	vec3 toe = p1.x + p1.y * tanh(clamp(p2.z * (l - p0.x), vec3(-10.0), vec3(10.0)));
	vec3 shoulder = p1.z + p1.w * tanh(clamp(p2.w * (l - p0.y), vec3(-10.0), vec3(10.0)));
	toe = mix(toe, line, greaterThanEqual(l, vec3(p0.x)));
	shoulder = mix(line, shoulder, greaterThan(l, vec3(p0.y)));
	vec3 t = clamp(l * p2.x + p2.y, vec3(0.0), vec3(1.0));
	vec3 y = clamp(mix(toe, shoulder, t * t * (3.0 - 2.0 * t)), vec3(0.0), vec3(1.0));
	if (p_max > 1.0) {
		// u runs 0 to 1 over the SDR range above the knee k, and the output is a cubic Hermite from k to the peak. At
		// the knee its slope is the SDR curve's own, so it leaves the SDR curve smoothly. At the top it is as steep as a
		// monotonic cubic can be (3), which keeps the SDR range's upper half near SDR brightness and spends the headroom
		// where the SDR curve is nearly white; an end slope of 1 (SDR's own) would put scene value 1.0 at twice the
		// display's reference white. It is max at u = 1, where the SDR curve reaches white.
		const float k = TONEMAP_CUSTOM_HDR_KNEE;
		vec3 u = max(y - k, vec3(0.0)) / (1.0 - k);
		float edge_slope = (1.0 - k) / (p_max - k);
		vec3 e = 3.0 * u * u - 2.0 * u * u * u + edge_slope * u * (1.0 - u) * (1.0 - 2.0 * u) - 3.0 * u * u * (1.0 - u);
		y = mix(y, k + (p_max - k) * e, greaterThan(y, vec3(k)));
	}
	return y;
}

// The curve in ACEScg (AP1), the working space the film curve was designed in, so that over-bright coloured light rolls to
// a pale tint of its colour instead of staying a flat saturated shape. The chain, per pixel:
//   linear sRGB -> AP1; blue correction; AP0, where the ACES Reference Rendering Transform's glow module
//   and red modifier apply; AP1; saturation before the curve; the curve per channel; saturation after it; inverse blue
//   correction; linear sRGB, clamped to the output's range.
// Sources, all public: the Academy's ACES reference implementation (aces-dev: the AP0/AP1 matrices, RRT.ctl's glow module,
// red modifier and saturation factors 0.96/0.93, LMT.Academy.BlueLightArtifactFix.ctl's matrix, here in AP1); Rec.709/D65
// to AP1/D60 by Bradford adaptation.
// p_grade = (saturation before, saturation after, blue correction, unused), p_sweeteners = (on, glow, red).
const mat3 TONEMAP_SRGB_AP1 = mat3(
		vec3(0.6130974024, 0.0701937225, 0.0206155929),
		vec3(0.3395231462, 0.9163538791, 0.1095697729),
		vec3(0.0473794514, 0.0134523985, 0.8698146342));
const mat3 TONEMAP_AP1_SRGB = mat3(
		vec3(1.7050509927, -0.1302564175, -0.0240033568),
		vec3(-0.6217921207, 1.1408047366, -0.1289689761),
		vec3(-0.0832588720, -0.0105483191, 1.1529723329));
const mat3 TONEMAP_AP1_AP0 = mat3(
		vec3(0.6954522414, 0.0447945634, -0.0055258826),
		vec3(0.1406786965, 0.8596711185, 0.0040252103),
		vec3(0.1638690622, 0.0955343182, 1.0015006723));
const mat3 TONEMAP_AP0_AP1 = mat3(
		vec3(1.4514393161, -0.0765537734, 0.0083161484),
		vec3(-0.2365107469, 1.1762296998, -0.0060324498),
		vec3(-0.2149285693, -0.0996759264, 0.9977163014));
const mat3 TONEMAP_BLUE_AP1 = mat3(
		vec3(0.9386393778, 0.0, 0.0),
		vec3(0.0, 0.8307941329, 0.0),
		vec3(0.0613606221, 0.1692058671, 1.0));
const mat3 TONEMAP_BLUE_AP1_INV = mat3(
		vec3(1.0653718815, 0.0, 0.0),
		vec3(0.0, 1.2036676240, 0.0),
		vec3(-0.0653718814, -0.2036676240, 1.0));
const vec3 TONEMAP_AP1_LUMINANCE = vec3(0.2722287168, 0.6740817658, 0.0536895174);

// ACES rgb_2_saturation().
float tonemap_aces_saturation(vec3 c) {
	float hi = max(c.r, max(c.g, c.b));
	float lo = min(c.r, min(c.g, c.b));
	return (max(hi, 1e-10) - max(lo, 1e-10)) / max(hi, 1e-2);
}

// The ACES RRT's glow module: brightens saturated shadows and midtones a little.
vec3 tonemap_aces_glow(vec3 ap0) {
	float saturation = tonemap_aces_saturation(ap0);
	float chroma = sqrt(max(ap0.b * (ap0.b - ap0.g) + ap0.g * (ap0.g - ap0.r) + ap0.r * (ap0.r - ap0.b), 0.0));
	float yc = (ap0.r + ap0.g + ap0.b + 1.75 * chroma) / 3.0;
	// sigmoid_shaper((saturation - 0.4) / 0.2).
	float x = (saturation - 0.4) / 0.2;
	float t = max(1.0 - abs(x * 0.5), 0.0);
	float gain = 0.05 * 0.5 * (1.0 + sign(x) * (1.0 - t * t));
	const float mid = 0.08;
	if (yc >= 2.0 * mid) {
		gain = 0.0;
	} else if (yc > 2.0 / 3.0 * mid) {
		gain *= mid / yc - 0.5;
	}
	return ap0 * (1.0 + gain);
}

// The ACES RRT's red modifier: compresses bright saturated reds.
vec3 tonemap_aces_red_modifier(vec3 ap0) {
	float x = 2.0 * ap0.r - ap0.g - ap0.b;
	float y = sqrt(3.0) * (ap0.g - ap0.b);
	// Hue in degrees, -180 to 180, centred on red (0). Grey has none, and its weight does not matter (no saturation).
	float hue = (x == 0.0 && y == 0.0) ? 0.0 : degrees(atan(y, x));
	// cubic_basis_shaper(hue, 135): a cubic B-spline bump, 1 at the centre, 0 outside +-67.5 degrees.
	float k = (hue + 67.5) * (4.0 / 135.0);
	if (k <= 0.0 || k >= 4.0) {
		return ap0;
	}
	float j = floor(k);
	float u = k - j;
	float w;
	if (j < 0.5) {
		w = u * u * u;
	} else if (j < 1.5) {
		w = ((-3.0 * u + 3.0) * u + 3.0) * u + 1.0;
	} else if (j < 2.5) {
		w = (3.0 * u - 6.0) * u * u + 4.0;
	} else {
		w = (1.0 - u) * (1.0 - u) * (1.0 - u);
	}
	w *= 1.5 / 6.0;
	ap0.r += w * tonemap_aces_saturation(ap0) * (0.03 - ap0.r) * (1.0 - 0.82);
	return ap0;
}

vec3 tonemap_custom_acescg_curve(vec3 x, vec4 p0, vec4 p1, vec4 p2, vec4 p_grade, vec4 p_sweeteners, float p_max) {
	vec3 ap1 = TONEMAP_SRGB_AP1 * x;
	ap1 = mix(ap1, TONEMAP_BLUE_AP1 * ap1, p_grade.z);
	vec3 ap0 = max(TONEMAP_AP1_AP0 * ap1, vec3(0.0));
	if (p_sweeteners.y > 0.5) {
		ap0 = tonemap_aces_glow(ap0);
	}
	if (p_sweeteners.z > 0.5) {
		ap0 = tonemap_aces_red_modifier(ap0);
	}
	ap1 = max(TONEMAP_AP0_AP1 * ap0, vec3(0.0));
	ap1 = max(mix(vec3(dot(ap1, TONEMAP_AP1_LUMINANCE)), ap1, p_grade.x), vec3(0.0));
	vec3 y = tonemap_custom_curve(ap1, p0, p1, p2, p_max);
	y = max(mix(vec3(dot(y, TONEMAP_AP1_LUMINANCE)), y, p_grade.y), vec3(0.0));
	y = mix(y, TONEMAP_BLUE_AP1_INV * y, p_grade.z);
	return clamp(TONEMAP_AP1_SRGB * y, vec3(0.0), vec3(max(p_max, 1.0)));
}
