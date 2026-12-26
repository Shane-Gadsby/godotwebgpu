// What a material reads from the 3D screen texture. Materials here work in sRGB-encoded color, which is what the frame
// holds, scaled by the luminance multiplier. With OUTPUT_LINEAR and no APPLY_TONEMAPPING the frame holds linear light
// (the post pass tonemaps it), so it is encoded for them. It also holds the exposure already, which the material that
// reads it gets again, so a stage that has it (SCREEN_TEXTURE_UNEXPOSE) takes it out.
vec4 screen_texture_value(vec4 p_color) {
#if defined(OUTPUT_LINEAR) && !defined(APPLY_TONEMAPPING)
#ifdef SCREEN_TEXTURE_UNEXPOSE
	p_color.rgb /= max(exposure, 0.0001);
#endif
	return vec4(linear_to_srgb(max(p_color.rgb, vec3(0.0))), p_color.a);
#else
	return p_color / vec4(vec3(scene_data_block.data.luminance_multiplier), 1.0);
#endif
}
