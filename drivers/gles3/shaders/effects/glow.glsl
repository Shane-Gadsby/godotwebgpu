/* clang-format off */
#[modes]

// Forward+'s glow (effects/copy.glsl) in fragment passes, all in linear light: a threshold on the first level after its
// blur, then for each level a halving and a 9 tap gaussian, split in a horizontal and a vertical pass.

mode_filter = #define MODE_FILTER
mode_downsample = #define MODE_DOWNSAMPLE
mode_blur = #define MODE_BLUR
mode_threshold = #define MODE_BLUR\n#define MODE_THRESHOLD
mode_upsample = #define MODE_UPSAMPLE

#[specializations]

USE_MULTIVIEW = false
ENCODED_BUFFERS = false
SOURCE_LINEAR = false
USE_AUTO_EXPOSURE = false

#[vertex]
layout(location = 0) in vec2 vertex_attrib;

/* clang-format on */

out vec2 uv_interp;

void main() {
	uv_interp = vertex_attrib * 0.5 + 0.5;
	gl_Position = vec4(vertex_attrib, 1.0, 1.0);
}

/* clang-format off */
#[fragment]
/* clang-format on */

#ifdef MODE_FILTER
#ifdef USE_MULTIVIEW
uniform sampler2DArray source_color; // texunit:0
#else
uniform sampler2D source_color; // texunit:0
#endif // USE_MULTIVIEW
uniform float view;
uniform float luminance_multiplier;
uniform float glow_luminance_cap;
#ifdef USE_AUTO_EXPOSURE
uniform highp sampler2D source_luminance; // texunit:1
uniform float auto_exposure_scale;
#endif
#else
uniform sampler2D source_color; // texunit:0
#endif // MODE_FILTER

#if defined(MODE_DOWNSAMPLE) || defined(MODE_BLUR)
// One texel of the destination along the blurred axis, zero on the other.
uniform vec2 pixel_step;
#endif

#ifdef MODE_BLUR
uniform float glow_strength;
#endif

#ifdef MODE_THRESHOLD
uniform float glow_bloom;
uniform float glow_hdr_threshold;
uniform float glow_hdr_scale;
uniform float glow_luminance_cap;
#endif

#ifdef MODE_UPSAMPLE
uniform sampler2D coarser_color; // texunit:1
uniform float level_weight;
uniform float coarser_weight;
#endif // MODE_UPSAMPLE

in vec2 uv_interp;

layout(location = 0) out vec4 frag_color;

// Level buffers hold linear light, in a float format. Where the device can render to none, 10 bits hold the square root
// of up to 32.
vec3 level_decode(vec3 p_color) {
#ifdef ENCODED_BUFFERS
	return p_color * p_color * 32.0;
#else
	return p_color;
#endif
}

vec4 level_encode(vec3 p_color) {
#ifdef ENCODED_BUFFERS
	return vec4(sqrt(max(p_color, vec3(0.0)) / 32.0), 1.0);
#else
	return vec4(p_color, 1.0);
#endif
}

vec3 level_fetch(sampler2D p_source, vec2 p_uv) {
	return level_decode(textureLod(p_source, p_uv, 0.0).rgb);
}

#ifdef MODE_FILTER
// With SOURCE_LINEAR the scene is linear light. Otherwise it is sRGB-encoded, and above 1.0 where it is brighter than
// white: decode it as it was encoded, or the bright values that make the glow would be off.
vec3 scene_fetch(ivec2 p_pos) {
#ifdef USE_MULTIVIEW
	vec3 color = texelFetch(source_color, ivec3(p_pos, int(view)), 0).rgb;
#else
	vec3 color = texelFetch(source_color, p_pos, 0).rgb;
#endif
	color = max(color / luminance_multiplier, vec3(0.0));
#ifdef SOURCE_LINEAR
	return color;
#else
	return mix(pow((color + 0.055) / 1.055, vec3(2.4)), color / 12.92, lessThan(color, vec3(0.04045)));
#endif
}
#endif // MODE_FILTER

void main() {
#ifdef MODE_FILTER
	// The mean of the four scene pixels under this one, in linear light, weighted down where it is bright so that single
	// pixels do not flicker; the threshold pass undoes the weight after the blur.
#ifdef USE_MULTIVIEW
	ivec2 last_pixel = textureSize(source_color, 0).xy - 1;
#else
	ivec2 last_pixel = textureSize(source_color, 0) - 1;
#endif
	ivec2 pos = ivec2(gl_FragCoord.xy) * 2;
	vec3 color = scene_fetch(min(pos, last_pixel));
	color += scene_fetch(min(pos + ivec2(1, 0), last_pixel));
	color += scene_fetch(min(pos + ivec2(0, 1), last_pixel));
	color += scene_fetch(min(pos + ivec2(1, 1), last_pixel));
	color *= 0.25;
#ifdef USE_AUTO_EXPOSURE
	// The frame as the camera exposes it, so the threshold sees what Forward+'s does.
	color *= auto_exposure_scale / max(texelFetch(source_luminance, ivec2(0), 0).r, 0.000001);
#endif
	color /= 1.0 + dot(color, vec3(0.299, 0.587, 0.114) / max(glow_luminance_cap, 6.0));
	frag_color = level_encode(color);
#endif // MODE_FILTER

#ifdef MODE_DOWNSAMPLE
	// Half the resolution of the source: each tap is the mean of four of its texels.
	vec3 color = level_fetch(source_color, uv_interp) * 0.2024;
	color += (level_fetch(source_color, uv_interp - pixel_step) + level_fetch(source_color, uv_interp + pixel_step)) * 0.1790;
	color += (level_fetch(source_color, uv_interp - pixel_step * 2.0) + level_fetch(source_color, uv_interp + pixel_step * 2.0)) * 0.1240;
	color += (level_fetch(source_color, uv_interp - pixel_step * 3.0) + level_fetch(source_color, uv_interp + pixel_step * 3.0)) * 0.0672;
	color += (level_fetch(source_color, uv_interp - pixel_step * 4.0) + level_fetch(source_color, uv_interp + pixel_step * 4.0)) * 0.0285;
	frag_color = level_encode(color);
#endif // MODE_DOWNSAMPLE

#ifdef MODE_BLUR
	// The same nine taps at the source's own resolution, two at a time through the linear filter.
	vec3 color = level_fetch(source_color, uv_interp) * 0.2024;
	color += (level_fetch(source_color, uv_interp - pixel_step * 1.40924) + level_fetch(source_color, uv_interp + pixel_step * 1.40924)) * 0.3030;
	color += (level_fetch(source_color, uv_interp - pixel_step * 3.29781) + level_fetch(source_color, uv_interp + pixel_step * 3.29781)) * 0.0957;
	color *= glow_strength;
#ifdef MODE_THRESHOLD
	// The first level: undo the first pass's weight, then keep what is bright enough, as Forward+ does.
	color /= 1.0 - dot(color, vec3(0.299, 0.587, 0.114) / max(glow_luminance_cap, 6.0));
	float max_value = max(color.r, max(color.g, color.b));
	float feedback = max(smoothstep(glow_hdr_threshold, glow_hdr_threshold + glow_hdr_scale, max_value), glow_bloom);
	color = min(color * feedback, vec3(glow_luminance_cap));
#endif // MODE_THRESHOLD
	frag_color = level_encode(color);
#endif // MODE_BLUR

#ifdef MODE_UPSAMPLE
	vec3 color = level_fetch(source_color, uv_interp) * level_weight;
	color += level_fetch(coarser_color, uv_interp) * coarser_weight;
	frag_color = level_encode(color);
#endif // MODE_UPSAMPLE
}
