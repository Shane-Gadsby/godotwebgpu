#[compute]

#version 450

#VERSION_DEFINES

// Particle lights: one thread a light. Each thread owns a window of an emitter's particles, picks the brightest active
// one and writes a clustered omni light for it (the light's data and the cluster builder's render element), straight
// into the buffers the Forward+ renderer reads, so no particle data ever reaches the CPU.
// See servers/rendering/renderer_rd/particle_lights_rd.cpp and webgpu_notes/TASKS.md section 2.78.

layout(local_size_x = 32, local_size_y = 1, local_size_z = 1) in;

#include "light_data_inc.glsl"

// A particle in the particle buffer (particles.glsl's ParticleData, without its USERDATA tail), in floats:
// 0-15 transform, 16-18 velocity, 19 flags, 20-23 color, 24-27 custom.
#define PARTICLE_FLOAT_POSITION 12
#define PARTICLE_FLOAT_FLAGS 19
#define PARTICLE_FLOAT_COLOR 20
#define PARTICLE_FLAG_ACTIVE 1u

layout(set = 0, binding = 0, std430) restrict readonly buffer Particles {
	float data[];
}
particles;

layout(set = 0, binding = 1, std430) restrict writeonly buffer Lights {
	LightData data[];
}
lights;

// cluster_render.glsl's RenderElement; cluster_builder_rd.h's RenderElementData.
struct RenderElement {
	uint type;
	uint touches_near;
	uint touches_far;
	uint original_index;
	mat3x4 transform_inv;
	vec3 scale;
	uint pad;
};

layout(set = 0, binding = 2, std430) restrict writeonly buffer RenderElements {
	RenderElement data[];
}
render_elements;

layout(push_constant, std430) uniform Params {
	mat4 particle_to_view;

	vec3 color; // The emitter's light colour, linear, times the energy.
	float energy;

	uint amount;
	uint trail_size;
	uint particle_floats;
	uint light_count;

	uint first_light;
	uint first_element;
	float range;
	float sphere_overfit;

	float z_near;
	float z_far;
	uint orthogonal;
	uint pad;
}
params;

#define MAX_SCAN 192u // Particles one thread looks at; a bigger window is sampled at a stride.

void main() {
	uint k = gl_GlobalInvocationID.x;
	if (k >= params.light_count) {
		return;
	}

	uint window = (params.amount + params.light_count - 1u) / params.light_count;
	uint begin = k * window;
	uint end = min(begin + window, params.amount);
	uint step = max(1u, window / MAX_SCAN);

	// The brightest active particle in the window; its alpha is how much of the light it carries.
	float best_alpha = 0.0;
	uint best = 0xFFFFFFFFu;
	for (uint i = begin; i < end; i += step) {
		uint base = i * params.trail_size * params.particle_floats;
		if ((floatBitsToUint(particles.data[base + PARTICLE_FLOAT_FLAGS]) & PARTICLE_FLAG_ACTIVE) == 0u) {
			continue;
		}
		float alpha = particles.data[base + PARTICLE_FLOAT_COLOR + 3];
		if (alpha > best_alpha) {
			best_alpha = alpha;
			best = base;
		}
	}

	bool valid = best != 0xFFFFFFFFu;
	vec3 pos = vec3(0.0);
	vec3 col = vec3(0.0);
	if (valid) {
		vec3 world = vec3(particles.data[best + PARTICLE_FLOAT_POSITION], particles.data[best + PARTICLE_FLOAT_POSITION + 1], particles.data[best + PARTICLE_FLOAT_POSITION + 2]);
		pos = (params.particle_to_view * vec4(world, 1.0)).xyz;
		vec3 pcol = vec3(particles.data[best + PARTICLE_FLOAT_COLOR], particles.data[best + PARTICLE_FLOAT_COLOR + 1], particles.data[best + PARTICLE_FLOAT_COLOR + 2]);
		col = params.color * pcol * best_alpha;
		// A particle drawn with a colour ramp that fades to nothing carries no light: leave the slot empty.
		valid = max(col.r, max(col.g, col.b)) > 0.0;
	}
	if (!valid) {
		col = vec3(0.0);
	}

	// The light, as LightStorage::update_light_buffers() writes an omni light with no shadows.
	LightData l;
	l.position = pos;
	l.inv_radius = 1.0 / params.range;
	l.direction = vec3(0.0, 0.0, -1.0);
	l.size = 0.0;
	l.color = col;
	l.attenuation = 1.0;
	l.area_width = vec3(0.0);
	l.cone_attenuation = 1.0;
	l.area_height = vec3(0.0);
	l.cone_angle = 0.0;
	l.specular_amount = 1.0;
	l.shadow_opacity = 0.0;
	l.specular_size = 0.0;
	l.flicker_pulse_frequency = 0.0;
	l.flicker_depth = 0.0;
	l.flicker_phase = 0.0;
	l.rt_shadow_index = 0xFFFFFFFFu;
	l.sscs_index = 0xFFFFFFFFu;
	l.atlas_rect = vec4(0.0);
	l.shadow_matrix = mat4(0.0);
	l.shadow_bias = 0.0;
	l.shadow_normal_bias = 0.0;
	l.transmittance_bias = 0.0;
	l.soft_shadow_size = 0.0;
	l.soft_shadow_scale = 0.0;
	l.mask = 0xFFFFFFFFu;
	l.volumetric_fog_energy = 0.0;
	l.bake_mode = LIGHT_BAKE_DISABLED;
	l.projector_rect = vec4(0.0);
	lights.data[params.first_light + k] = l;

	// The cluster builder's element for it, as ClusterBuilderRD::add_light() writes an omni light. An empty slot has no
	// size, so rasterising it marks no cluster.
	float radius = valid ? params.range * params.sphere_overfit : 0.0;
	float depth = -pos.z;

	RenderElement e;
	e.type = 0u; // ELEMENT_TYPE_OMNI_LIGHT
	if (params.orthogonal != 0u) {
		e.touches_near = (depth - radius) < params.z_near ? 1u : 0u;
	} else {
		float outer = radius * params.sphere_overfit;
		e.touches_near = dot(pos, pos) < outer * outer ? 1u : 0u;
	}
	e.touches_far = (depth + radius) > params.z_far ? 1u : 0u;
	e.original_index = params.first_light + k;
	e.transform_inv = mat3x4(vec4(1.0, 0.0, 0.0, pos.x), vec4(0.0, 1.0, 0.0, pos.y), vec4(0.0, 0.0, 1.0, pos.z));
	e.scale = vec3(radius);
	e.pad = 0u;
	render_elements.data[params.first_element + k] = e;
}
