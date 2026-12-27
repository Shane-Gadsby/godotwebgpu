/* clang-format off */
#[vertex]

#version 450

#VERSION_DEFINES

/* clang-format on */

void main() {
	// One triangle over the whole target.
	vec2 base_arr[3] = vec2[](vec2(-1.0, -1.0), vec2(-1.0, 3.0), vec2(3.0, -1.0));
	gl_Position = vec4(base_arr[gl_VertexIndex], 0.0, 1.0);
}

/* clang-format off */
#[fragment]

#version 450

#VERSION_DEFINES

// Lays the strand hair over the frame (RendererRD::StrandHairComposite).
/* clang-format on */

layout(set = 0, binding = 0) uniform sampler2D hair_color; // Premultiplied; a is the coverage.
layout(set = 0, binding = 1) uniform sampler2D hair_surface; // Motion vector, depth of the nearest hair.

#ifdef MODE_COLOR
layout(location = 0) out vec4 frag_color;
#endif
#ifdef MODE_VELOCITY
layout(location = 0) out vec2 velocity;
#endif

// A pixel takes the hair's motion where hair is a visible part of it, and its depth where it is most of it.
#define VELOCITY_COVERAGE 0.05
#define DEPTH_COVERAGE 0.5

void main() {
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	vec4 hair = texelFetch(hair_color, pixel, 0);
#ifdef MODE_COLOR
	if (hair.a <= 0.0) {
		discard;
	}
	frag_color = hair;
#endif
#ifdef MODE_VELOCITY
	if (hair.a < VELOCITY_COVERAGE) {
		discard;
	}
	velocity = texelFetch(hair_surface, pixel, 0).xy;
#endif
#ifdef MODE_DEPTH
	if (hair.a <= DEPTH_COVERAGE) {
		discard;
	}
	gl_FragDepth = texelFetch(hair_surface, pixel, 0).z;
#endif
}
