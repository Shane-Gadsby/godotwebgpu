// Environment scene grading (board task 1109): the artist's colour grade in scene-linear light, before the tone curve,
// for the whole image and separately for shadows, midtones and highlights. The working space follows the tone curve:
// ACEScg (AP1) with the Custom tonemapper set to it, linear Rec. 709 otherwise. Needs tonemap_custom_inc.glsl (its
// Rec. 709 / AP1 matrices and AP1 luminance) before it. The Compatibility renderer's copy of
// servers/rendering/renderer_rd/shaders/effects/scene_grading_inc.glsl; keep them equal.
//
// Per pixel, in this order:
// - Weights from the luminance Y of the ungraded colour: shadows 1 - smoothstep(0, shadows max, Y), highlights
//   smoothstep(highlights min, 1, Y), midtones the rest (smoothstep as the GLSL specification defines it; the two blend
//   points and their defaults 0.09 and 0.5 are those of Unreal Engine's documented Color Grading panel). Each
//   setting is the weighted sum of the three ranges' settings, which the CPU has already combined with the whole image's.
// - Contrast around 18% gray: (x / 0.18) ^ contrast * 0.18, OpenColorIO's ExposureContrastTransform, linear style.
// - Gain and offset, then a clamp at 0, then gamma as a power of 1 / gamma: the slope, offset and power of the
//   American Society of Cinematographers' Color Decision List (ASC CDL 1.2), without its upper clamp.
// - Saturation around the luminance: the ASC CDL's saturation, with the working space's luminance weights.
// p_grade holds, for each range in turn (shadows, midtones, highlights): saturation, contrast, power (1 / gamma), gain,
// offset. p_grade[0].w is the shadows max, p_grade[1].w the highlights min.

vec3 scene_grading_apply(vec3 color, bool p_acescg, vec4 p_grade[15]) {
	vec3 luminance_weights = vec3(0.2126, 0.7152, 0.0722);
	if (p_acescg) {
		color = TONEMAP_SRGB_AP1 * color;
		luminance_weights = TONEMAP_AP1_LUMINANCE;
	}

	float luminance = dot(color, luminance_weights);
	float shadows_max = max(p_grade[0].w, 1e-5);
	float highlights_min = p_grade[1].w;
	float shadows = 1.0 - smoothstep(0.0, shadows_max, luminance);
	float highlights = smoothstep(highlights_min, max(1.0, highlights_min + 1e-5), luminance);
	float midtones = max(1.0 - shadows - highlights, 0.0);
	// The sum is 1 unless the shadows and highlights overlap.
	vec3 weights = vec3(shadows, midtones, highlights) / (shadows + midtones + highlights);

	vec3 saturation = p_grade[0].rgb * weights.x + p_grade[5].rgb * weights.y + p_grade[10].rgb * weights.z;
	vec3 contrast = p_grade[1].rgb * weights.x + p_grade[6].rgb * weights.y + p_grade[11].rgb * weights.z;
	vec3 power = p_grade[2].rgb * weights.x + p_grade[7].rgb * weights.y + p_grade[12].rgb * weights.z;
	vec3 gain = p_grade[3].rgb * weights.x + p_grade[8].rgb * weights.y + p_grade[13].rgb * weights.z;
	vec3 offset = p_grade[4].rgb * weights.x + p_grade[9].rgb * weights.y + p_grade[14].rgb * weights.z;

	// pow() of 0 is undefined on some drivers, so raise a tiny number instead and select 0.
	vec3 v = max(color, vec3(0.0));
	v = pow(max(v / 0.18, vec3(1e-20)), contrast) * 0.18;
	v = max(v * gain + offset, vec3(0.0));
	v = mix(pow(max(v, vec3(1e-20)), power), vec3(0.0), lessThanEqual(v, vec3(0.0)));
	v = max(mix(vec3(dot(v, luminance_weights)), v, saturation), vec3(0.0));

	if (p_acescg) {
		v = TONEMAP_AP1_SRGB * v; // Not clamped: the ACEScg curve takes it back to AP1.
	}
	return v;
}
