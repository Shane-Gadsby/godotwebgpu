/* clang-format off */
#[modes]

mode_requests = #define MODE_REQUESTS
mode_free = #define MODE_FREE
mode_reduce = #define MODE_REDUCE

#[specializations]

#[vertex]

// Sums over particles, four to one a level, so a sub-emitter's shader can find the k-th free particle and the k-th request
// without atomics. A level is some rows of the target; the viewport is set to them.

		/* clang-format on */
		void main() {
	gl_Position = vec4(vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0, 0.0, 1.0);
}

/* clang-format off */
#[fragment]

uniform highp usampler2D source; //texunit:0
// The values this level sums up: particles at the first level, then the texels of the level below.
uniform uint count;
// The pyramid's width.
uniform uint target_width;
// The first level: where particle `i`'s record is in `source`.
uniform uint record_stride;
uniform uint records_per_row;
// Where the level below starts.
uniform int source_row;
// The first row of the viewport.
uniform int target_row;

layout(location = 0) out highp uint sum;

void main() {
	ivec2 at = ivec2(gl_FragCoord.xy) - ivec2(0, target_row);
	uint index = uint(at.y) * target_width + uint(at.x);
	sum = 0u;
#ifdef MODE_REDUCE
	for (uint i = index * 4u; i < min(index * 4u + 4u, count); i++) {
		sum += texelFetch(source, ivec2(int(i % target_width), source_row + int(i / target_width)), 0).r;
	}
#else
	if (index < count) {
		// The record's second attribute: velocity and flags.
		uint w = texelFetch(source, ivec2(int((index % records_per_row) * record_stride) + 1, int(index / records_per_row)), 0).w;
#ifdef MODE_REQUESTS
		sum = uint(uintBitsToFloat(w)) / 32u;
#else
		sum = (w & 1u) == 0u ? 1u : 0u;
#endif
	}
#endif // MODE_REDUCE
}
/* clang-format on */
