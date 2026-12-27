/* clang-format off */
#[modes]

mode_default =

#[specializations]

MODE_3D = false
USERDATA1_USED = false
USERDATA2_USED = false
USERDATA3_USED = false
USERDATA4_USED = false
USERDATA5_USED = false
USERDATA6_USED = false
FIELD_TEXTURES = false
MANUAL_EMISSION = false
INTERPOLATE_EMISSION = false
SUB_EMITTER = false
SUB_EMIT_PASS = false
SUB_EMIT_CHILD = false
TRAIL_SEGMENT = false

#[vertex]

#define SDF_MAX_LENGTH 16384.0

uniform highp sampler2D global_shader_parameters_texture; //texunit:-2

#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK ((1 << GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT) - 1)
#define global_shader_uniforms(m_index) texelFetch(global_shader_parameters_texture, ivec2(int(m_index) & GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK, int(m_index) >> GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT), 0)

// This needs to be outside clang-format so the ubo comment is in the right place
#ifdef MATERIAL_UNIFORMS_USED
layout(std140) uniform MaterialUniforms{ //ubo:1

#MATERIAL_UNIFORMS

};
#endif

/* clang-format on */

#define MAX_ATTRACTORS 32

#define ATTRACTOR_TYPE_SPHERE uint(0)
#define ATTRACTOR_TYPE_BOX uint(1)
#define ATTRACTOR_TYPE_VECTOR_FIELD uint(2)

struct Attractor {
	mat4 transform;
	vec4 extents; // Extents or radius. w-channel is the texture index of a vector field.

	uint type;
	float strength;
	float attenuation;
	float directionality;
};

#define MAX_COLLIDERS 32

#define COLLIDER_TYPE_SPHERE uint(0)
#define COLLIDER_TYPE_BOX uint(1)
#define COLLIDER_TYPE_SDF uint(2)
#define COLLIDER_TYPE_HEIGHT_FIELD uint(3)
#define COLLIDER_TYPE_2D_SDF uint(4)

struct Collider {
	mat4 transform;
	vec4 extents; // Extents or radius. w-channel is padding.

	uint type;
	float scale;
	uint texture_index;
	float pad1;
};

layout(std140) uniform FrameData { //ubo:0
	bool emitting;
	uint cycle;
	float system_phase;
	float prev_system_phase;

	float explosiveness;
	float randomness;
	float time;
	float delta;

	float particle_size;
	float amount_ratio;
	float pad1;
	float pad2;

	uint random_seed;
	uint attractor_count;
	uint collider_count;
	uint frame;

	mat4 emission_transform;

	vec3 emitter_velocity;
	float interp_to_end;

	Attractor attractors[MAX_ATTRACTORS];
	Collider colliders[MAX_COLLIDERS];
};

#define PARTICLE_FLAG_ACTIVE uint(1)
#define PARTICLE_FLAG_STARTED uint(2)
#define PARTICLE_FLAG_TRAILED uint(4)
#define PARTICLE_FRAME_MASK uint(0xFFFF)
#define PARTICLE_FRAME_SHIFT uint(16)

// ParticleData
layout(location = 0) in highp vec4 color;
layout(location = 1) in highp vec4 velocity_flags;
layout(location = 2) in highp vec4 custom;
layout(location = 3) in highp vec4 xform_1;
layout(location = 4) in highp vec4 xform_2;
#ifdef MODE_3D
layout(location = 5) in highp vec4 xform_3;
#endif
#ifdef USERDATA1_USED
layout(location = 6) in highp vec4 userdata1;
#endif
#ifdef USERDATA2_USED
layout(location = 7) in highp vec4 userdata2;
#endif
#ifdef USERDATA3_USED
layout(location = 8) in highp vec4 userdata3;
#endif
#ifdef USERDATA4_USED
layout(location = 9) in highp vec4 userdata4;
#endif
#ifdef USERDATA5_USED
layout(location = 10) in highp vec4 userdata5;
#endif
#ifdef USERDATA6_USED
layout(location = 11) in highp vec4 userdata6;
#endif

out highp vec4 out_color; //tfb:
out highp vec4 out_velocity_flags; //tfb:
out highp vec4 out_custom; //tfb:
out highp vec4 out_xform_1; //tfb:
out highp vec4 out_xform_2; //tfb:
#ifdef MODE_3D
out highp vec4 out_xform_3; //tfb:MODE_3D
#endif
#ifdef USERDATA1_USED
out highp vec4 out_userdata1; //tfb:USERDATA1_USED
#endif
#ifdef USERDATA2_USED
out highp vec4 out_userdata2; //tfb:USERDATA2_USED
#endif
#ifdef USERDATA3_USED
out highp vec4 out_userdata3; //tfb:USERDATA3_USED
#endif
#ifdef USERDATA4_USED
out highp vec4 out_userdata4; //tfb:USERDATA4_USED
#endif
#ifdef USERDATA5_USED
out highp vec4 out_userdata5; //tfb:USERDATA5_USED
#endif
#ifdef USERDATA6_USED
out highp vec4 out_userdata6; //tfb:USERDATA6_USED
#endif

uniform sampler2D height_field_texture; //texunit:0

// The collision heightfield, linearly filtered. OpenGL ES cannot filter a depth texture, so it is done here there.
float height_field(vec2 p_uv) {
#ifdef USE_GLES_OVER_GL
	return texture(height_field_texture, p_uv).r;
#else
	ivec2 size = textureSize(height_field_texture, 0);
	vec2 at = p_uv * vec2(size) - 0.5;
	ivec2 base = ivec2(floor(at));
	vec2 weight = fract(at);
	ivec2 low = clamp(base, ivec2(0), size - 1);
	ivec2 high = clamp(base + 1, ivec2(0), size - 1);
	float top = mix(texelFetch(height_field_texture, low, 0).r, texelFetch(height_field_texture, ivec2(high.x, low.y), 0).r, weight.x);
	float bottom = mix(texelFetch(height_field_texture, ivec2(low.x, high.y), 0).r, texelFetch(height_field_texture, high, 0).r, weight.x);
	return mix(top, bottom, weight.y);
#endif
}

uniform float lifetime;
uniform bool clear;
uniform uint total_particles;
uniform bool use_fractional_delta;

#ifdef FIELD_TEXTURES
// Vector fields and SDF colliders. Seven samplers, as a sampler array can only be indexed by a constant.
uniform highp sampler3D field_texture_0;
uniform highp sampler3D field_texture_1;
uniform highp sampler3D field_texture_2;
uniform highp sampler3D field_texture_3;
uniform highp sampler3D field_texture_4;
uniform highp sampler3D field_texture_5;
uniform highp sampler3D field_texture_6;

vec4 sample_field(uint p_index, vec3 p_uvw) {
	if (p_index == 0u) {
		return textureLod(field_texture_0, p_uvw, 0.0);
	} else if (p_index == 1u) {
		return textureLod(field_texture_1, p_uvw, 0.0);
	} else if (p_index == 2u) {
		return textureLod(field_texture_2, p_uvw, 0.0);
	} else if (p_index == 3u) {
		return textureLod(field_texture_3, p_uvw, 0.0);
	} else if (p_index == 4u) {
		return textureLod(field_texture_4, p_uvw, 0.0);
	} else if (p_index == 5u) {
		return textureLod(field_texture_5, p_uvw, 0.0);
	}
	return textureLod(field_texture_6, p_uvw, 0.0);
}
#endif

#ifdef TRAIL_SEGMENT
// A step of one trail segment: a particle that replays what its head (segment 0) did, some steps ago. The segments are
// run one at a time after the heads, each with the frame parameters of its age (the trail_frame is the newest step's).
// The heads' records as this step left them, laid out as a process buffer.
uniform highp usampler2D trail_heads;
uniform uint trail_head_stride;
uniform uint trail_head_per_row;
uniform uint trail_frame;

uvec4 trail_head(uint p_index, int p_attribute) {
	ivec2 at = ivec2(int((p_index % trail_head_per_row) * trail_head_stride) + p_attribute, int(p_index / trail_head_per_row));
	return texelFetch(trail_heads, at, 0);
}
#endif // TRAIL_SEGMENT

#define EMISSION_FLAG_HAS_POSITION uint(1)
#define EMISSION_FLAG_HAS_ROTATION_SCALE uint(2)
#define EMISSION_FLAG_HAS_VELOCITY uint(4)
#define EMISSION_FLAG_HAS_COLOR uint(8)
#define EMISSION_FLAG_HAS_CUSTOM uint(16)

#ifdef MANUAL_EMISSION
// What `emit_particle()` asked for: seven texels a request. Transform feedback has no atomics to hand them out with, so
// request `k` of this step is offered to particle `emission_start + k`, which takes it if it is not active.
uniform highp sampler2D emission_requests;
uniform uint emission_start;
uniform uint emission_count;

#define EMISSION_REQUEST_TEXELS 7
vec4 emission_texel(uint p_request, int p_texel) {
	int per_row = textureSize(emission_requests, 0).x / EMISSION_REQUEST_TEXELS;
	int request = int(p_request);
	return texelFetch(emission_requests, ivec2((request % per_row) * EMISSION_REQUEST_TEXELS + p_texel, request / per_row), 0);
}
#endif

#ifdef INTERPOLATE_EMISSION
uniform vec3 emission_motion;
#endif

#ifdef SUB_EMIT_CHILD
// Spawned by a parent system's `emit_subparticle()`. There are no atomics to hand its requests out with, so two pyramids of
// sums (see particles_pyramid.glsl) do it: the k-th free particle of this system takes the k-th request.
// The parent's requests, one record a parent particle, laid out as a process buffer.
uniform highp usampler2D sub_records;
// Sums of the requests each parent particle made.
uniform highp usampler2D sub_requests;
// Sums of this system's free particles.
uniform highp usampler2D sub_free;
// The parent's amount.
uniform uint sub_record_count;
uniform uint sub_record_stride;
uniform uint sub_record_per_row;

#define SUB_MAX_LEVELS 12

uint sub_sum(highp usampler2D p_pyramid, int p_row, uint p_index) {
	uint width = uint(textureSize(p_pyramid, 0).x);
	return texelFetch(p_pyramid, ivec2(int(p_index % width), p_row + int(p_index / width)), 0).r;
}

// The number of free particles before this one.
uint sub_free_rank(uint p_index, uint p_count) {
	uint width = uint(textureSize(sub_free, 0).x);
	uint rank = 0u;
	uint index = p_index;
	uint size = p_count;
	int row = 0;
	for (int level = 0; level < SUB_MAX_LEVELS && size > 1u; level++) {
		for (uint i = index & ~3u; i < index; i++) {
			rank += sub_sum(sub_free, row, i);
		}
		row += int((size + width - 1u) / width);
		size = (size + 3u) / 4u;
		index /= 4u;
	}
	return rank;
}

// The parent particle that made request `p_request`, or `sub_record_count` if there were not that many.
uint sub_find_request(uint p_request) {
	uint width = uint(textureSize(sub_requests, 0).x);
	int rows[SUB_MAX_LEVELS];
	uint sizes[SUB_MAX_LEVELS];
	int top = 0;
	int row = 0;
	uint size = sub_record_count;
	for (int level = 0; level < SUB_MAX_LEVELS; level++) {
		rows[level] = row;
		sizes[level] = size;
		top = level;
		if (size <= 1u) {
			break;
		}
		row += int((size + width - 1u) / width);
		size = (size + 3u) / 4u;
	}
	uint left = p_request;
	if (left >= sub_sum(sub_requests, rows[top], 0u)) {
		return sub_record_count;
	}
	uint index = 0u;
	for (int level = top - 1; level >= 0; level--) {
		index *= 4u;
		for (int i = 0; i < 3 && index + 1u < sizes[level]; i++) {
			uint sum = sub_sum(sub_requests, rows[level], index);
			if (left < sum) {
				break;
			}
			left -= sum;
			index++;
		}
	}
	return index;
}

vec4 sub_record(uint p_index, int p_attribute) {
	ivec2 at = ivec2(int((p_index % sub_record_per_row) * sub_record_stride) + p_attribute, int(p_index / sub_record_per_row));
	return uintBitsToFloat(texelFetch(sub_records, at, 0));
}
#endif // SUB_EMIT_CHILD

#include "matrix_store_inc.glsl"

#ifdef SUB_EMIT_PASS
// What this particle asked a sub-emitter for in this step. Written out instead of the particle: see the end of `main()`.
// Every request of one step takes the first one's values (`ParticleProcessMaterial` only ever repeats them).
uint sub_emit_count = 0u;
uint sub_emit_flags = 0u;
mat4 sub_emit_xform; // Set in `main()`: a global initialiser cannot call a function.
vec3 sub_emit_velocity = vec3(0.0);
vec4 sub_emit_color = vec4(0.0);
vec4 sub_emit_custom = vec4(0.0);
#endif // SUB_EMIT_PASS

bool emit_subparticle(mat4 p_xform, vec3 p_velocity, vec4 p_color, vec4 p_custom, uint p_flags) {
#ifdef SUB_EMIT_PASS
	if (sub_emit_count == 0u) {
		sub_emit_flags = p_flags & 31u;
		sub_emit_xform = godot_matrix_store(p_xform);
		sub_emit_velocity = p_velocity;
		sub_emit_color = p_color;
		sub_emit_custom = p_custom;
	}
	sub_emit_count = min(sub_emit_count + 1u, 65536u);
#endif // SUB_EMIT_PASS
#ifdef SUB_EMITTER
	return true;
#else
	return false;
#endif
}

#if defined(MANUAL_EMISSION) || defined(SUB_EMIT_CHILD)
#define TAKES_REQUESTS
#endif

uint hash(uint x) {
	x = ((x >> uint(16)) ^ x) * uint(0x45d9f3b);
	x = ((x >> uint(16)) ^ x) * uint(0x45d9f3b);
	x = (x >> uint(16)) ^ x;
	return x;
}

vec3 safe_normalize(vec3 direction) {
	const float EPSILON = 0.001;
	if (length(direction) < EPSILON) {
		return vec3(0.0);
	}
	return normalize(direction);
}

// Needed whenever 2D sdf texture is read from as it is packed in RGBA8.
float vec4_to_float(vec4 p_vec) {
	return dot(p_vec, vec4(1.0 / (255.0 * 255.0 * 255.0), 1.0 / (255.0 * 255.0), 1.0 / 255.0, 1.0)) * 2.0 - 1.0;
}

#GLOBALS

void main() {
	bool apply_forces = true;
	bool apply_velocity = true;
	float local_delta = delta;

	float mass = 1.0;

	bool restart = false;

	bool restart_position = false;
	bool restart_rotation_scale = false;
	bool restart_velocity = false;
	bool restart_color = false;
	bool restart_custom = false;

	mat4 xform = godot_matrix_store(mat4(1.0));
#ifdef SUB_EMIT_PASS
	sub_emit_xform = godot_matrix_store(mat4(1.0));
#endif
	uint flags = 0u;

	if (clear) {
		out_color = vec4(1.0);
		out_custom = vec4(0.0);
		out_velocity_flags = vec4(0.0);
	} else {
		out_color = color;
		out_velocity_flags = velocity_flags;
		out_custom = custom;
		xform[0] = xform_1;
		xform[1] = xform_2;
#ifdef MODE_3D
		xform[2] = xform_3;
#endif
		xform = godot_matrix_store(transpose(xform));
		flags = floatBitsToUint(velocity_flags.w);
#ifdef USERDATA1_USED
		out_userdata1 = userdata1;
#endif
#ifdef USERDATA2_USED
		out_userdata2 = userdata2;
#endif
#ifdef USERDATA3_USED
		out_userdata3 = userdata3;
#endif
#ifdef USERDATA4_USED
		out_userdata4 = userdata4;
#endif
#ifdef USERDATA5_USED
		out_userdata5 = userdata5;
#endif
#ifdef USERDATA6_USED
		out_userdata6 = userdata6;
#endif
	}

#ifdef TRAIL_SEGMENT
	// As Forward+'s second dispatch.
	uint head_index = uint(gl_VertexID) % total_particles;
	uvec4 head_velocity_flags = trail_head(head_index, 1);
	uint head_flags = head_velocity_flags.w;
	bool trail_step_done = false;
	if (bool(head_flags & PARTICLE_FLAG_STARTED)) {
		// Keep where the head started, and the frame it did.
		out_color = uintBitsToFloat(trail_head(head_index, 0));
		out_custom = uintBitsToFloat(trail_head(head_index, 2));
		out_velocity_flags.xyz = uintBitsToFloat(head_velocity_flags.xyz);
		flags = PARTICLE_FLAG_TRAILED | ((trail_frame & PARTICLE_FRAME_MASK) << PARTICLE_FRAME_SHIFT);
		xform[0] = uintBitsToFloat(trail_head(head_index, 3));
		xform[1] = uintBitsToFloat(trail_head(head_index, 4));
#ifdef MODE_3D
		xform[2] = uintBitsToFloat(trail_head(head_index, 5));
		int userdata_at = 6;
#else
		xform[2] = vec4(0.0, 0.0, 1.0, 0.0);
		int userdata_at = 5;
#endif
		xform[3] = vec4(0.0, 0.0, 0.0, 1.0);
		xform = godot_matrix_store(transpose(xform));
#ifdef USERDATA1_USED
		out_userdata1 = uintBitsToFloat(trail_head(head_index, userdata_at++));
#endif
#ifdef USERDATA2_USED
		out_userdata2 = uintBitsToFloat(trail_head(head_index, userdata_at++));
#endif
#ifdef USERDATA3_USED
		out_userdata3 = uintBitsToFloat(trail_head(head_index, userdata_at++));
#endif
#ifdef USERDATA4_USED
		out_userdata4 = uintBitsToFloat(trail_head(head_index, userdata_at++));
#endif
#ifdef USERDATA5_USED
		out_userdata5 = uintBitsToFloat(trail_head(head_index, userdata_at++));
#endif
#ifdef USERDATA6_USED
		out_userdata6 = uintBitsToFloat(trail_head(head_index, userdata_at++));
#endif
	}
	if (!bool(head_flags & PARTICLE_FLAG_ACTIVE)) {
		// The whole trail goes with its head.
		flags = 0u;
		trail_step_done = true;
	} else if (bool(flags & PARTICLE_FLAG_TRAILED) && (flags >> PARTICLE_FRAME_SHIFT) == (frame & PARTICLE_FRAME_MASK)) {
		// This segment is now as old as its trail's start: from here on it does what the head did.
		flags = PARTICLE_FLAG_ACTIVE | (head_flags & (PARTICLE_FRAME_MASK << PARTICLE_FRAME_SHIFT));
		trail_step_done = true;
	}
	if (trail_step_done) {
		xform = godot_matrix_store(transpose(xform));
		out_xform_1 = xform[0];
		out_xform_2 = xform[1];
#ifdef MODE_3D
		out_xform_3 = xform[2];
#endif
		out_velocity_flags.w = uintBitsToFloat(flags);
		return;
	}
#else
	//clear started flag if set
	flags &= ~PARTICLE_FLAG_STARTED;
#endif // TRAIL_SEGMENT

	bool collided = false;
	vec3 collision_normal = vec3(0.0);
	float collision_depth = 0.0;

	vec3 attractor_force = vec3(0.0);

#if !defined(DISABLE_VELOCITY)

	if (bool(flags & PARTICLE_FLAG_ACTIVE)) {
		xform[3].xyz += out_velocity_flags.xyz * local_delta;
	}
#endif
#ifdef TRAIL_SEGMENT
	uint index = head_index;
#else
	uint index = uint(gl_VertexID);
#endif
#ifdef TAKES_REQUESTS
	bool taken = false;
	uint emit_flags = 0u;
	mat4 asked = godot_matrix_store(mat4(1.0));
	vec3 asked_velocity = vec3(0.0);
	vec4 asked_color = vec4(1.0);
	vec4 asked_custom = vec4(0.0);
#ifdef SUB_EMIT_CHILD
	if (!bool(flags & PARTICLE_FLAG_ACTIVE)) {
		// After a clear every particle is free, whatever the buffer holds.
		uint rank = clear ? index : sub_free_rank(index, total_particles);
		uint parent = sub_find_request(rank);
		if (parent < sub_record_count) {
			taken = true;
			vec4 velocity_and_flags = sub_record(parent, 1);
			emit_flags = uint(velocity_and_flags.w) % 32u;
			asked_velocity = velocity_and_flags.xyz;
			asked_color = sub_record(parent, 0);
			asked_custom = sub_record(parent, 2);
#ifdef MODE_3D
			vec4 third = sub_record(parent, 5);
#else
			vec4 third = vec4(0.0, 0.0, 1.0, 0.0);
#endif
			asked = godot_matrix_store(transpose(mat4(sub_record(parent, 3), sub_record(parent, 4), third, vec4(0.0, 0.0, 0.0, 1.0))));
		}
	}
#else
	// Offered from the last back, so that when too few particles are free the ones asked for last are made, as in Forward+.
	uint offset = (index + total_particles - emission_start) % total_particles;
	uint request = emission_count - uint(1) - offset;
	if (!bool(flags & PARTICLE_FLAG_ACTIVE) && offset < emission_count) {
		taken = true;
		vec4 velocity_and_flags = emission_texel(request, 4);
		emit_flags = uint(velocity_and_flags.w);
		asked_velocity = velocity_and_flags.xyz;
		asked = godot_matrix_store(mat4(emission_texel(request, 0), emission_texel(request, 1), emission_texel(request, 2), emission_texel(request, 3)));
		asked_color = emission_texel(request, 5);
		asked_custom = emission_texel(request, 6);
	}
#endif // SUB_EMIT_CHILD
	if (taken) {
		flags = PARTICLE_FLAG_ACTIVE | PARTICLE_FLAG_STARTED | (cycle << PARTICLE_FRAME_SHIFT);
		restart = true;

		if (bool(emit_flags & EMISSION_FLAG_HAS_POSITION)) {
			xform[3] = asked[3];
		} else {
			xform[3] = vec4(0.0, 0.0, 0.0, 1.0);
			restart_position = true;
		}
		if (bool(emit_flags & EMISSION_FLAG_HAS_ROTATION_SCALE)) {
			xform[0] = asked[0];
			xform[1] = asked[1];
			xform[2] = asked[2];
		} else {
			xform[0] = vec4(1.0, 0.0, 0.0, 0.0);
			xform[1] = vec4(0.0, 1.0, 0.0, 0.0);
			xform[2] = vec4(0.0, 0.0, 1.0, 0.0);
			restart_rotation_scale = true;
		}
		if (bool(emit_flags & EMISSION_FLAG_HAS_VELOCITY)) {
			out_velocity_flags.xyz = asked_velocity;
		} else {
			out_velocity_flags.xyz = vec3(0.0);
			restart_velocity = true;
		}
		if (bool(emit_flags & EMISSION_FLAG_HAS_COLOR)) {
			out_color = asked_color;
		} else {
			out_color = vec4(1.0);
			restart_color = true;
		}
		if (bool(emit_flags & EMISSION_FLAG_HAS_CUSTOM)) {
			out_custom = asked_custom;
		} else {
			out_custom = vec4(0.0);
			restart_custom = true;
		}
	}
#elif !defined(TRAIL_SEGMENT)
	if (emitting) {
		float restart_phase = float(index) / float(total_particles);

		if (randomness > 0.0) {
			uint seed = cycle;
			if (restart_phase >= system_phase) {
				seed -= uint(1);
			}
			seed *= uint(total_particles);
			seed += index;
			float random = float(hash(seed) % uint(65536)) / 65536.0;
			restart_phase += randomness * random * 1.0 / float(total_particles);
		}

		restart_phase *= (1.0 - explosiveness);

		if (system_phase > prev_system_phase) {
			// restart_phase >= prev_system_phase is used so particles emit in the first frame they are processed

			if (restart_phase >= prev_system_phase && restart_phase < system_phase) {
				restart = true;
				if (use_fractional_delta) {
					local_delta = (system_phase - restart_phase) * lifetime;
				}
			}

		} else if (delta > 0.0) {
			if (restart_phase >= prev_system_phase) {
				restart = true;
				if (use_fractional_delta) {
					local_delta = (1.0 - restart_phase + system_phase) * lifetime;
				}

			} else if (restart_phase < system_phase) {
				restart = true;
				if (use_fractional_delta) {
					local_delta = (system_phase - restart_phase) * lifetime;
				}
			}
		}

		if (restart) {
			flags = emitting ? (PARTICLE_FLAG_ACTIVE | PARTICLE_FLAG_STARTED | (cycle << PARTICLE_FRAME_SHIFT)) : 0u;
			restart_position = true;
			restart_rotation_scale = true;
			restart_velocity = true;
			restart_color = true;
			restart_custom = true;
		}
	}
#endif // TAKES_REQUESTS

	bool particle_active = bool(flags & PARTICLE_FLAG_ACTIVE);

	uint particle_number = (flags >> PARTICLE_FRAME_SHIFT) * uint(total_particles) + index;

	if (restart && particle_active) {
#CODE : START
#ifdef INTERPOLATE_EMISSION
		// START put the particle at the emitter's position at the end of the step, but it was born `local_delta` seconds
		// earlier, when the emitter was further back along its path.
		xform[3].xyz -= emission_motion * local_delta;
#endif
	}

	if (particle_active) {
		for (uint i = 0u; i < attractor_count; i++) {
			vec3 dir;
			float amount;
			vec3 rel_vec = xform[3].xyz - attractors[i].transform[3].xyz;
			vec3 local_pos = rel_vec * mat3(attractors[i].transform);

			if (attractors[i].type == ATTRACTOR_TYPE_SPHERE) {
				dir = safe_normalize(rel_vec);
				float d = length(local_pos) / attractors[i].extents.x;
				if (d > 1.0) {
					continue;
				}
				amount = max(0.0, 1.0 - d);
			} else if (attractors[i].type == ATTRACTOR_TYPE_BOX) {
				dir = safe_normalize(rel_vec);

				vec3 abs_pos = abs(local_pos / attractors[i].extents.xyz);
				float d = max(abs_pos.x, max(abs_pos.y, abs_pos.z));
				if (d > 1.0) {
					continue;
				}
				amount = max(0.0, 1.0 - d);
			} else if (attractors[i].type == ATTRACTOR_TYPE_VECTOR_FIELD) {
#ifdef FIELD_TEXTURES
				vec3 uvw_pos = (local_pos / attractors[i].extents.xyz + 1.0) * 0.5;
				if (any(lessThan(uvw_pos, vec3(0.0))) || any(greaterThan(uvw_pos, vec3(1.0)))) {
					continue;
				}
				vec3 s = sample_field(uint(attractors[i].extents.w), uvw_pos).xyz * -2.0 + 1.0;
				dir = mat3(attractors[i].transform) * safe_normalize(s); //revert direction
				amount = length(s);
#endif
			}
			mediump float attractor_attenuation = attractors[i].attenuation;
			amount = pow(amount, attractor_attenuation);
			dir = safe_normalize(mix(dir, attractors[i].transform[2].xyz, attractors[i].directionality));
			attractor_force -= mass * amount * dir * attractors[i].strength;
		}

		float particle_size = particle_size;

#ifdef USE_COLLISION_SCALE

		particle_size *= dot(vec3(length(xform[0].xyz), length(xform[1].xyz), length(xform[2].xyz)), vec3(0.33333333333));

#endif

		if (collider_count == 1u && colliders[0].type == COLLIDER_TYPE_2D_SDF) {
			//2D collision

			vec2 pos = xform[3].xy;
			vec4 to_sdf_x = colliders[0].transform[0];
			vec4 to_sdf_y = colliders[0].transform[1];
			vec2 sdf_pos = vec2(dot(vec4(pos, 0, 1), to_sdf_x), dot(vec4(pos, 0, 1), to_sdf_y));

			vec4 sdf_to_screen = vec4(colliders[0].extents.xyz, colliders[0].scale);

			vec2 uv_pos = sdf_pos * sdf_to_screen.xy + sdf_to_screen.zw;

			if (all(greaterThan(uv_pos, vec2(0.0))) && all(lessThan(uv_pos, vec2(1.0)))) {
				vec2 pos2 = pos + vec2(0, particle_size);
				vec2 sdf_pos2 = vec2(dot(vec4(pos2, 0, 1), to_sdf_x), dot(vec4(pos2, 0, 1), to_sdf_y));
				float sdf_particle_size = distance(sdf_pos, sdf_pos2);

				float d = vec4_to_float(texture(height_field_texture, uv_pos)) * SDF_MAX_LENGTH;

				d -= sdf_particle_size;

				// Only a particle inside, as in Forward+: the normal below is the direction it was pushed out in, which has no
				// length for a particle exactly touching (d == 0), and normalizing that loses the particle.
				if (d < 0.0) {
					const float EPSILON = 0.001;
					vec2 n = normalize(vec2(
							vec4_to_float(texture(height_field_texture, uv_pos + vec2(EPSILON, 0.0))) - vec4_to_float(texture(height_field_texture, uv_pos - vec2(EPSILON, 0.0))),
							vec4_to_float(texture(height_field_texture, uv_pos + vec2(0.0, EPSILON))) - vec4_to_float(texture(height_field_texture, uv_pos - vec2(0.0, EPSILON)))));

					collided = true;
					sdf_pos2 = sdf_pos + n * d;
					pos2 = vec2(dot(vec4(sdf_pos2, 0, 1), colliders[0].transform[2]), dot(vec4(sdf_pos2, 0, 1), colliders[0].transform[3]));

					n = pos - pos2;

					collision_normal = normalize(vec3(n, 0.0));
					collision_depth = length(n);
				}
			}

		} else {
			for (uint i = 0u; i < collider_count; i++) {
				vec3 normal;
				float depth;
				bool col = false;

				vec3 rel_vec = xform[3].xyz - colliders[i].transform[3].xyz;
				vec3 local_pos = rel_vec * mat3(colliders[i].transform);

				// Allowing for a small epsilon to allow particle just touching colliders to count as collided
				const float EPSILON = 0.001;
				if (colliders[i].type == COLLIDER_TYPE_SPHERE) {
					float d = length(rel_vec) - (particle_size + colliders[i].extents.x);

					if (d < EPSILON) {
						col = true;
						depth = -d;
						normal = normalize(rel_vec);
					}
				} else if (colliders[i].type == COLLIDER_TYPE_BOX) {
					vec3 abs_pos = abs(local_pos);
					vec3 sgn_pos = sign(local_pos);

					if (any(greaterThan(abs_pos, colliders[i].extents.xyz))) {
						//point outside box

						vec3 closest = min(abs_pos, colliders[i].extents.xyz);
						vec3 rel = abs_pos - closest;
						depth = length(rel) - particle_size;
						if (depth < EPSILON) {
							col = true;
							normal = mat3(colliders[i].transform) * (normalize(rel) * sgn_pos);
							depth = -depth;
						}
					} else {
						//point inside box
						vec3 axis_len = colliders[i].extents.xyz - abs_pos;
						// there has to be a faster way to do this?
						if (all(lessThan(axis_len.xx, axis_len.yz))) {
							normal = vec3(1, 0, 0);
						} else if (all(lessThan(axis_len.yy, axis_len.xz))) {
							normal = vec3(0, 1, 0);
						} else {
							normal = vec3(0, 0, 1);
						}

						col = true;
						depth = dot(normal * axis_len, vec3(1)) + particle_size;
						normal = mat3(colliders[i].transform) * (normal * sgn_pos);
					}
				} else if (colliders[i].type == COLLIDER_TYPE_SDF) {
#ifdef FIELD_TEXTURES
					vec3 apos = abs(local_pos);
					float extra_dist = 0.0;
					if (any(greaterThan(apos, colliders[i].extents.xyz))) { //outside
						vec3 mpos = min(apos, colliders[i].extents.xyz);
						extra_dist = distance(mpos, apos);
					}

					if (extra_dist > particle_size) {
						continue;
					}

					vec3 uvw_pos = (local_pos / colliders[i].extents.xyz) * 0.5 + 0.5;
					uint field = colliders[i].texture_index;
					float s = sample_field(field, uvw_pos).r;
					s *= colliders[i].scale;
					s += extra_dist;
					if (s <= particle_size + EPSILON) {
						col = true;
						depth = particle_size - s;

						normal = mat3(colliders[i].transform) *
								normalize(vec3(
										sample_field(field, uvw_pos + vec3(EPSILON, 0.0, 0.0)).r - sample_field(field, uvw_pos - vec3(EPSILON, 0.0, 0.0)).r,
										sample_field(field, uvw_pos + vec3(0.0, EPSILON, 0.0)).r - sample_field(field, uvw_pos - vec3(0.0, EPSILON, 0.0)).r,
										sample_field(field, uvw_pos + vec3(0.0, 0.0, EPSILON)).r - sample_field(field, uvw_pos - vec3(0.0, 0.0, EPSILON)).r));
					}
#endif
				} else if (colliders[i].type == COLLIDER_TYPE_HEIGHT_FIELD) {
					vec3 local_pos_bottom = local_pos;
					local_pos_bottom.y -= particle_size;

					if (any(greaterThan(abs(local_pos_bottom), colliders[i].extents.xyz))) {
						continue;
					}
					const float DELTA = 1.0 / 8192.0;

					vec3 uvw_pos = vec3(local_pos_bottom / colliders[i].extents.xyz) * 0.5 + 0.5;

					float y = height_field(uvw_pos.xz);

					if (y + EPSILON > uvw_pos.y) {
						//inside heightfield

						vec3 pos1 = (vec3(uvw_pos.x, y, uvw_pos.z) * 2.0 - 1.0) * colliders[i].extents.xyz;
						vec3 pos2 = (vec3(uvw_pos.x + DELTA, height_field(uvw_pos.xz + vec2(DELTA, 0)), uvw_pos.z) * 2.0 - 1.0) * colliders[i].extents.xyz;
						vec3 pos3 = (vec3(uvw_pos.x, height_field(uvw_pos.xz + vec2(0, DELTA)), uvw_pos.z + DELTA) * 2.0 - 1.0) * colliders[i].extents.xyz;

						normal = normalize(cross(pos1 - pos2, pos1 - pos3));
						float local_y = (vec3(local_pos / colliders[i].extents.xyz) * 0.5 + 0.5).y;

						col = true;
						depth = dot(normal, pos1) - dot(normal, local_pos_bottom);
					}
				}

				if (col) {
					if (!collided) {
						collided = true;
						collision_normal = normal;
						collision_depth = depth;
					} else {
						vec3 c = collision_normal * collision_depth;
						c += normal * max(0.0, depth - dot(normal, c));
						collision_normal = normalize(c);
						collision_depth = length(c);
					}
				}
			}
		}
	}

	if (particle_active) {
#CODE : PROCESS
	}

	flags &= ~PARTICLE_FLAG_ACTIVE;
	if (particle_active) {
		flags |= PARTICLE_FLAG_ACTIVE;
	}

	xform = godot_matrix_store(transpose(xform));
	out_xform_1 = xform[0];
	out_xform_2 = xform[1];
#ifdef MODE_3D
	out_xform_3 = xform[2];
#endif
	out_velocity_flags.w = uintBitsToFloat(flags);

#ifdef SUB_EMIT_PASS
	// The request, where the particle's own color, velocity, custom and transform go: the same layout, so it is copied to a
	// texture the same way. The count shares a component with the flags, as a number (they are small), not as bits.
	mat4 rows = godot_matrix_store(transpose(sub_emit_xform));
	out_color = sub_emit_color;
	out_velocity_flags = vec4(sub_emit_velocity, float(sub_emit_flags + 32u * sub_emit_count));
	out_custom = sub_emit_custom;
	out_xform_1 = rows[0];
	out_xform_2 = rows[1];
#ifdef MODE_3D
	out_xform_3 = rows[2];
#endif
#endif // SUB_EMIT_PASS
}

/* clang-format off */
#[fragment]

void main() {
}
/* clang-format on */
