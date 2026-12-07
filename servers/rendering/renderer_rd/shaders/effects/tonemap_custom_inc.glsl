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
