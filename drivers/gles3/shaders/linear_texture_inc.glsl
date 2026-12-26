// What the shader compiler puts around a read of a source_color texture. 3D shaders take those as sRGB encoded: an HDR 2D
// viewport holds linear light, so it is encoded here (the flag, from source_color_mask, says it is one).
uniform highp uint source_color_mask;
#ifdef USE_LINEAR_TEXTURES
vec4 source_color_decode(vec4 p_color, bool p_linear) {
	vec3 color = max(p_color.rgb, vec3(0.0));
	return p_linear ? vec4(mix(vec3(1.055) * pow(color, vec3(0.416666667)) - vec3(0.055), color * 12.92, lessThan(color, vec3(0.0031308))), p_color.a) : p_color;
}
#else
#define source_color_decode(m_color, m_linear) (m_color)
#endif
