/* clang-format off */
#[modes]

// Forward+'s average metering (luminance_reduce.glsl) in fragment passes: the frame's brightest channel, averaged in
// blocks of 8x8 until at most 8x8 values are left, then the adaptation over time into one texel. Each level holds the
// mean of its block and how many pixels of the frame it covers, so the last average is exact for any frame size.

mode_first = #define MODE_FIRST
mode_reduce = #define MODE_REDUCE
mode_adapt = #define MODE_ADAPT

#[specializations]

USE_MULTIVIEW = false
USE_LOG_AVERAGE = false

#[vertex]
layout(location = 0) in vec2 vertex_attrib;

/* clang-format on */

void main() {
	gl_Position = vec4(vertex_attrib, 1.0, 1.0);
}

/* clang-format off */
#[fragment]
/* clang-format on */

#if defined(MODE_FIRST) && defined(USE_MULTIVIEW)
uniform highp sampler2DArray source; // texunit:0
#else
uniform highp sampler2D source; // texunit:0
#endif

#ifdef MODE_ADAPT
uniform highp sampler2D previous; // texunit:1
uniform highp float min_luminance;
uniform highp float max_luminance;
uniform highp float adjust;
uniform highp float up_stops;
uniform highp float down_stops;
// The exposure is in the frame already, and is not part of what is metered.
uniform highp float exposure;
uniform float immediate;
#endif

layout(location = 0) out highp vec4 frag_color;

void main() {
	highp float sum = 0.0;
	highp float count = 0.0;
	ivec2 base = ivec2(gl_FragCoord.xy) * 8;

#ifdef MODE_FIRST
	// The first level: 4x4 bilinear fetches, each between four pixels of the frame, cover the 8x8 block.
	ivec2 size = textureSize(source, 0).xy;
	for (int y = 0; y < 4; y++) {
		for (int x = 0; x < 4; x++) {
			ivec2 pos = base + ivec2(x, y) * 2;
			// Fewer than two pixels in an axis at the far edge: read the middle of those there are.
			ivec2 pixels = clamp(size - pos, ivec2(0), ivec2(2));
			if (pixels.x == 0 || pixels.y == 0) {
				continue;
			}
			vec2 uv = (vec2(pos) + 0.5 * vec2(pixels)) / vec2(size);
#ifdef USE_MULTIVIEW
			highp vec3 color = textureLod(source, vec3(uv, 0.0), 0.0).rgb;
#else
			highp vec3 color = textureLod(source, uv, 0.0).rgb;
#endif
			highp float value = max(color.r, max(color.g, color.b));
			if (!(value >= 0.0 && value < 1e30)) {
				value = 0.0; // A non-finite pixel counts as black, or the exposure of every later frame is lost.
			}
#ifdef USE_LOG_AVERAGE
			value = log(value + 0.0001);
#endif
			highp float weight = float(pixels.x * pixels.y);
			sum += value * weight;
			count += weight;
		}
	}
#else
	ivec2 size = textureSize(source, 0);
	for (int y = 0; y < 8; y++) {
		for (int x = 0; x < 8; x++) {
			ivec2 pos = base + ivec2(x, y);
#ifdef MODE_ADAPT
			pos = ivec2(x, y);
#endif
			if (pos.x >= size.x || pos.y >= size.y) {
				continue;
			}
			highp vec2 value = texelFetch(source, pos, 0).rg;
			sum += value.r * value.g;
			count += value.g;
		}
	}
#endif // MODE_FIRST

	highp float average = sum / max(count, 1.0);

#ifdef MODE_ADAPT
#ifdef USE_LOG_AVERAGE
	average = exp(average);
#endif
	average /= max(exposure, 0.000001);
	highp float last = texelFetch(previous, ivec2(0), 0).r;
	// As Forward+: the first frame takes what it sees, later ones move towards it and stay inside the limits.
	if (immediate < 0.5 && last >= 0.0 && last < 1e30) {
		// auto_exposure_adapt(): see servers/rendering/renderer_rd/shaders/effects/auto_exposure_adapt_inc.glsl.
		highp float limit = average > last ? up_stops : down_stops;
		highp float next = last + (average - last) * adjust;
		if (limit >= 0.0) {
			highp float from = max(last, 2.44140625e-4);
			next = from * exp2(clamp(log2(max(average, 2.44140625e-4) / from), -limit, limit));
		}
		average = clamp(next, min_luminance, max_luminance);
	}
#endif // MODE_ADAPT

	frag_color = vec4(average, count, 0.0, 1.0);
}
