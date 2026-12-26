// Sharpening for 3D that is rendered below the output resolution (the FSR scaling modes): AMD FidelityFX Super
// Resolution 1.0's RCAS (thirdparty/amd-fsr/ffx_fsr1.h, FsrRcasF, MIT), run on the bilinear upscale itself. The four
// neighbors are bilinear reads one output pixel away, so it is what RCAS would see after a bilinear upscale, with no
// pass or target of its own. It returns the change to add to the pixel.

// The step is one output pixel in UV; the amount is 2 to the power of minus fsr_sharpness, as in FsrRcasCon().
uniform vec2 sharpen_step;
uniform float sharpen_amount;

vec3 upscale_sharpen_fetch(vec2 p_uv) {
#ifdef USE_MULTIVIEW
	vec3 c = textureLod(source_color, vec3(p_uv, view), 0.0).rgb;
#else
	vec3 c = textureLod(source_color, p_uv, 0.0).rgb;
#endif
#ifdef USE_LUMINANCE_MULTIPLIER
	c /= luminance_multiplier;
#endif
	return ENCODE_SOURCE(c);
}

vec3 upscale_sharpen_delta(vec2 p_uv, vec3 e) {
	vec3 b = upscale_sharpen_fetch(p_uv - vec2(0.0, sharpen_step.y));
	vec3 d = upscale_sharpen_fetch(p_uv - vec2(sharpen_step.x, 0.0));
	vec3 f = upscale_sharpen_fetch(p_uv + vec2(sharpen_step.x, 0.0));
	vec3 h = upscale_sharpen_fetch(p_uv + vec2(0.0, sharpen_step.y));
	vec3 mn4 = min(min(b, d), min(f, h));
	vec3 mx4 = max(max(b, d), max(f, h));
	// The most the source can hold: above 1 where the frame is drawn at a fraction of the range (glow).
#ifdef USE_LUMINANCE_MULTIPLIER
	float peak = 1.0 / luminance_multiplier;
#else
	float peak = 1.0;
#endif
	// The strongest negative lobe that cannot clip either end.
	vec3 hit_min = min(mn4, e) / max(4.0 * mx4, vec3(1e-4));
	vec3 hit_max = (peak - min(max(mx4, e), vec3(peak))) / min(4.0 * mn4 - 4.0 * peak, vec3(-1e-4));
	vec3 lobes = max(-hit_min, hit_max);
	float lobe = max(-(0.25 - 1.0 / 16.0), min(max(lobes.r, max(lobes.g, lobes.b)), 0.0)) * sharpen_amount;
	return (lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0) - e;
}
