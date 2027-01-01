/* clang-format off */
#[modes]

mode_default =

#[specializations]

MODE_3D = false
FETCH_SOURCE = false
SORTED_INDEX = false
TRAILS = false

#[vertex]

#include "stdlib_inc.glsl"

#ifdef FETCH_SOURCE
// Draw orders that are not the order of the process buffer: each particle is fetched from a copy of it in a texture.
#ifdef SORTED_INDEX
layout(location = 0) in highp uint sorted_index; // View depth order.
#endif

uniform highp usampler2D source_data; // texunit:0
uniform highp uint source_per_row;
// In vec4s, one particle.
uniform highp uint source_stride;
uniform highp uint source_total;
// Reverse lifetime order: newest first, from this one down.
uniform highp uint lifetime_split;
#ifdef TRAILS
// The process buffer holds `source_total` particles once for every trail segment, all the heads first. One draw writes one
// segment's instances, in the draw order of the particles.
#define MAX_TRAIL_BIND_POSES 256
layout(std140) uniform TrailBindPoses { //ubo:20
	highp mat4 trail_bind_poses[MAX_TRAIL_BIND_POSES];
};
uniform highp uint trail_segment;
// TRAIL_ORDER_*, unless the order is by view depth. Then how far back along its velocity this segment belongs, in seconds.
uniform highp uint trail_order;
uniform highp float trail_lag;
#define TRAIL_ORDER_REVERSE uint(1)
#define TRAIL_ORDER_LIFETIME uint(2)
#endif // TRAILS
#else
// ParticleData
layout(location = 0) in highp vec4 color;
layout(location = 1) in highp vec4 velocity_flags;
layout(location = 2) in highp vec4 custom;
layout(location = 3) in highp vec4 xform_1;
layout(location = 4) in highp vec4 xform_2;
#ifdef MODE_3D
layout(location = 5) in highp vec4 xform_3;
#endif
#endif // FETCH_SOURCE

/* clang-format on */
out highp vec4 out_xform_1; //tfb:
out highp vec4 out_xform_2; //tfb:
#ifdef MODE_3D
out highp vec4 out_xform_3; //tfb:MODE_3D
#endif
flat out highp uvec4 instance_color_custom_data; //tfb:

uniform lowp vec3 sort_direction;
uniform highp float frame_remainder;

uniform highp vec3 align_up;
uniform highp uint align_mode;

uniform highp mat4 inv_emission_transform;

uniform uint align_channel_filter;
uniform uint align_axis;

#define ALIGN_DISABLED uint(0)
#define ALIGN_BILLBOARD uint(1)
#define ALIGN_Y_TO_VELOCITY uint(2)
#define ALIGN_Z_BILLBOARD_Y_TO_VELOCITY uint(3)
#define ALIGN_LOCAL_BILLBOARD uint(4)

#define CHANNEL_FILTER_NONE uint(0)
#define CHANNEL_FILTER_X uint(1)
#define CHANNEL_FILTER_Y uint(2)
#define CHANNEL_FILTER_Z uint(3)
#define CHANNEL_FILTER_W uint(4)

#define ALIGN_AXIS_X uint(0)
#define ALIGN_AXIS_Y uint(1)
#define ALIGN_AXIS_Z uint(2)

#define PARTICLE_FLAG_ACTIVE uint(1)
#define PARTICLE_FLAG_TRAILED uint(4)

#define FLT_MAX float(3.402823466e+38)

void main() {
#ifdef FETCH_SOURCE
#ifdef SORTED_INDEX
	uint source = sorted_index;
#else
	uint id = uint(gl_VertexID);
#ifdef TRAILS
	uint source = id;
	if (trail_order == TRAIL_ORDER_REVERSE) {
		source = id < lifetime_split ? lifetime_split - 1u - id : source_total - 1u - (id - lifetime_split);
	} else if (trail_order == TRAIL_ORDER_LIFETIME) {
		source = (lifetime_split + id) % source_total;
	}
#else
	uint source = id < lifetime_split ? lifetime_split - 1u - id : source_total - 1u - (id - lifetime_split);
#endif // TRAILS
#endif
#ifdef TRAILS
	source += trail_segment * source_total;
#endif
	ivec2 at = ivec2(int((source % source_per_row) * source_stride), int(source / source_per_row));
	// The texture holds the bits: flags would not survive a float texture.
	vec4 color = uintBitsToFloat(texelFetch(source_data, at, 0));
	uvec4 velocity_bits = texelFetch(source_data, at + ivec2(1, 0), 0);
	vec4 velocity_flags = vec4(uintBitsToFloat(velocity_bits.xyz), 0.0);
	uint particle_flags = velocity_bits.w;
	vec4 custom = uintBitsToFloat(texelFetch(source_data, at + ivec2(2, 0), 0));
	vec4 xform_1 = uintBitsToFloat(texelFetch(source_data, at + ivec2(3, 0), 0));
	vec4 xform_2 = uintBitsToFloat(texelFetch(source_data, at + ivec2(4, 0), 0));
#ifdef MODE_3D
	vec4 xform_3 = uintBitsToFloat(texelFetch(source_data, at + ivec2(5, 0), 0));
#endif
#else
	uint particle_flags = floatBitsToUint(velocity_flags.w);
#endif // FETCH_SOURCE

	// Set scale to zero and translate to -INF so particle will be invisible
	// even for materials that ignore rotation/scale (i.e. billboards).
	mat4 txform = mat4(vec4(0.0), vec4(0.0), vec4(0.0), vec4(-FLT_MAX, -FLT_MAX, -FLT_MAX, 0.0));
#ifdef TRAILS
	// Segments that are waiting to start are drawn where the trail began.
	if (bool(particle_flags & (PARTICLE_FLAG_ACTIVE | PARTICLE_FLAG_TRAILED))) {
#else
	if (bool(particle_flags & PARTICLE_FLAG_ACTIVE)) {
#endif
#ifdef MODE_3D
		txform = transpose(mat4(xform_1, xform_2, xform_3, vec4(0.0, 0.0, 0.0, 1.0)));
#else
		txform = transpose(mat4(xform_1, xform_2, vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0)));
#endif

#ifdef TRAILS
		// The steps do not fall exactly on the history's frames.
		txform[3].xyz -= velocity_flags.xyz * trail_lag;
#endif

		if (align_mode == ALIGN_DISABLED) {
			// nothing
		} else if (align_mode == ALIGN_BILLBOARD) {
			float angle = 0.;
			if (align_channel_filter == CHANNEL_FILTER_NONE) {
				mat3 local = mat3(normalize(cross(align_up, sort_direction)), align_up, sort_direction);
				local = local * mat3(txform);
				txform[0].xyz = local[0];
				txform[1].xyz = local[1];
				txform[2].xyz = local[2];
			} else {
				if (align_channel_filter == CHANNEL_FILTER_X) {
					angle = custom.x;

				} else if (align_channel_filter == CHANNEL_FILTER_Y) {
					angle = custom.y;

				} else if (align_channel_filter == CHANNEL_FILTER_Z) {
					angle = custom.z;

				} else if (align_channel_filter == CHANNEL_FILTER_W) {
					angle = custom.w;
				}

				vec3 axis = normalize(sort_direction);
				float s = sin(angle);
				float c = cos(angle);
				float oc = 1.0 - c;
				mat3 rotated = mat3(
						oc * axis.x * axis.x + c, oc * axis.x * axis.y - axis.z * s, oc * axis.z * axis.x + axis.y * s,
						oc * axis.x * axis.y + axis.z * s, oc * axis.y * axis.y + c, oc * axis.y * axis.z - axis.x * s,
						oc * axis.z * axis.x - axis.y * s, oc * axis.y * axis.z + axis.x * s, oc * axis.z * axis.z + c);
				vec3 new_up = rotated * align_up;
				mat3 local = mat3(normalize(cross(new_up, sort_direction)), new_up, sort_direction);

				vec3 len = vec3(
						length(txform[0].xyz),
						length(txform[1].xyz),
						length(txform[2].xyz));
				txform[0].xyz = local[0] * len.x;
				txform[1].xyz = local[1] * len.y;
				txform[2].xyz = local[2] * len.z;
			}
		} else if (align_mode == ALIGN_Y_TO_VELOCITY) {
			vec3 v = velocity_flags.xyz;
			float s = (length(txform[0]) + length(txform[1]) + length(txform[2])) / 3.0;
			if (length(v) > 0.0) {
				txform[1].xyz = normalize(v);
			} else {
				txform[1].xyz = normalize(txform[1].xyz);
			}

			txform[0].xyz = normalize(cross(txform[1].xyz, txform[2].xyz));
			txform[2].xyz = vec3(0.0, 0.0, 1.0) * s;
			txform[0].xyz *= s;
			txform[1].xyz *= s;
		} else if (align_mode == ALIGN_Z_BILLBOARD_Y_TO_VELOCITY) {
			vec3 sv = velocity_flags.xyz - sort_direction * dot(sort_direction, velocity_flags.xyz); //screen velocity

			if (length(sv) == 0.0) {
				sv = align_up;
			}

			sv = normalize(sv);

			txform[0].xyz = normalize(cross(sv, sort_direction)) * length(txform[0]);
			txform[1].xyz = sv * length(txform[1]);
			txform[2].xyz = sort_direction * length(txform[2]);
		} else if (align_mode == ALIGN_LOCAL_BILLBOARD) {
			if (align_axis == ALIGN_AXIS_X) {
				vec3 len = vec3(
						length(txform[0].xyz),
						length(txform[1].xyz),
						length(txform[2].xyz));
				txform[0].xyz = normalize(txform[0].xyz);
				txform[1].xyz = normalize(cross(sort_direction, txform[0].xyz));
				txform[2].xyz = cross(txform[0].xyz, txform[1].xyz);

				txform[0].xyz *= len.x;
				txform[1].xyz *= len.y;
				txform[2].xyz *= len.z;
			} else if (align_axis == ALIGN_AXIS_Y) {
				vec3 len = vec3(
						length(txform[0].xyz),
						length(txform[1].xyz),
						length(txform[2].xyz));
				txform[1].xyz = normalize(txform[1].xyz);
				txform[0].xyz = normalize(cross(txform[1].xyz, sort_direction));
				txform[2].xyz = cross(txform[0].xyz, txform[1].xyz);

				txform[0].xyz *= len.x;
				txform[1].xyz *= len.y;
				txform[2].xyz *= len.z;
			}
		}

		txform[3].xyz += velocity_flags.xyz * frame_remainder;
#ifdef TRAILS
		txform = txform * trail_bind_poses[trail_segment];
#endif

#ifndef MODE_3D
		// In global mode, bring 2D particles to local coordinates
		// as they will be drawn with the node position as origin.
		txform = inv_emission_transform * txform;
#endif
	}
	txform = transpose(txform);

	instance_color_custom_data.x = packHalf2x16(color.xy);
	instance_color_custom_data.y = packHalf2x16(color.zw);
	instance_color_custom_data.z = packHalf2x16(custom.xy);
	instance_color_custom_data.w = packHalf2x16(custom.zw);
	out_xform_1 = txform[0];
	out_xform_2 = txform[1];
#ifdef MODE_3D
	out_xform_3 = txform[2];
#endif
}

/* clang-format off */
#[fragment]

void main() {
}
/* clang-format on */
