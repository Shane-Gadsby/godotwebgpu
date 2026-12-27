// Reading the 2D SDF, a distance in [-1, 1] that canvas_sdf.glsl stores. Where a half float can be drawn to (desktop
// OpenGL, EXT_color_buffer_float) it is an R16F texture, filtered by the sampler. Otherwise (SDF_PACKED) it is packed into
// the four channels of an RGBA8 texture, whose channels must not be filtered on their own: a channel rounded or truncated to
// 8 bits between two texels on either side of a carry is off by a whole step of the next channel, which is 128 pixels in the
// highest (llvmpipe does this, and a lowp or mediump sampler may). Each of the four texels is then read exactly and
// unpacked before the interpolation.

#ifdef SDF_PACKED

float vec4_to_float(highp vec4 p_vec) {
	return dot(p_vec, vec4(1.0 / (255.0 * 255.0 * 255.0), 1.0 / (255.0 * 255.0), 1.0 / 255.0, 1.0)) * 2.0 - 1.0;
}

#endif

// A linear, clamped sample of the SDF.
float sample_sdf(highp sampler2D p_sdf_texture, vec2 p_uv) {
#ifdef SDF_PACKED
	highp ivec2 last = textureSize(p_sdf_texture, 0) - 1;
	highp vec2 pos = p_uv * vec2(last + 1) - 0.5;
	highp vec2 weight = fract(pos);
	highp ivec2 low = ivec2(floor(pos));
	highp ivec2 high = clamp(low + 1, ivec2(0), last);
	low = clamp(low, ivec2(0), last);

	highp float top = mix(vec4_to_float(texelFetch(p_sdf_texture, low, 0)), vec4_to_float(texelFetch(p_sdf_texture, ivec2(high.x, low.y), 0)), weight.x);
	highp float bottom = mix(vec4_to_float(texelFetch(p_sdf_texture, ivec2(low.x, high.y), 0)), vec4_to_float(texelFetch(p_sdf_texture, high, 0)), weight.x);
	return mix(top, bottom, weight.y);
#else
	highp float d = textureLod(p_sdf_texture, p_uv, 0.0).r;
	return d;
#endif
}
