/**************************************************************************/
/*  particle_lights_rd.cpp                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "particle_lights_rd.h"

#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h" // IWYU pragma: keep. RENDER_TIMESTAMP macro uses RSG.

namespace RendererRD {

bool ParticleLightsRD::device_supported() {
	// Every driver, WebGPU included: the pass is one compute shader over three storage buffers, and it binds no texture.
	// (It used to ask for SUPPORTS_TEXTURE_ARRAY_BINDINGS, which only stood in for "not WebGPU".)
	return RD::get_singleton() != nullptr;
}

ParticleLightsRD::ParticleLightsRD() {
	// The shader stays off until a frame has an emitter with lights (_ensure_shader()), so a game with none holds no module of it.
	Vector<ShaderRD::VariantDefine> modes;
	modes.push_back(ShaderRD::VariantDefine(0, "", false));
	shader.initialize(modes);
	// A bake for a target with no compute shaders would leave the group out; none exists today.
	shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_PARTICLE_LIGHTS);
	shader_version = shader.version_create();
	// Sets the version up with its group off, which enable_group() needs to find it in.
	shader.version_get_shader(shader_version, 0);
}

void ParticleLightsRD::_ensure_shader() {
	if (shader_ready) {
		return;
	}
	shader_ready = true;
	shader.enable_group(0);
	pipeline = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, 0));
}

void ParticleLightsRD::enable_on_demand_shaders() {
	_ensure_shader();
}

ParticleLightsRD::~ParticleLightsRD() {
	shader.version_free(shader_version);
}

uint32_t ParticleLightsRD::add_to_cluster(ClusterBuilderRD *p_builder, RID p_omni_light_buffer, uint32_t p_max_lights, float p_exposure_normalization, bool p_physical_light_units) {
	ParticlesStorage *particles_storage = ParticlesStorage::get_singleton();
	if (particles_storage == nullptr || p_builder == nullptr) {
		return 0;
	}

	const Transform3D &view = p_builder->get_view_transform();
	particles_storage->get_light_emitters(view.affine_inverse().origin, emitters);
	if (emitters.is_empty()) {
		return 0;
	}

	_ensure_shader();

	uint32_t budget = particles_storage->particle_lights_get_max_lights();
	uint32_t made = 0;

	RD *rd = RD::get_singleton();
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	RID shader_rid = shader.version_get_shader(shader_version, 0);
	RD::Uniform u_lights(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, p_omni_light_buffer);
	RD::Uniform u_elements(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, p_builder->get_element_buffer());

	RD::ComputeListID compute_list = RD::INVALID_ID;

	for (const ParticlesStorage::LightEmitter &emitter : emitters) {
		if (budget == 0) {
			break;
		}
		const ClusterBuilderRD::GPUElementRange range = p_builder->reserve_gpu_omni_lights(MIN(emitter.count, budget), p_max_lights);
		if (range.count == 0) {
			break; // The cluster is full of lights.
		}
		budget -= range.count;
		made += range.count;

		PushConstant pc = {};
		RendererRD::MaterialStorage::store_transform(view * emitter.xform, pc.particle_to_view);

		// What LightStorage::update_light_buffers() does to an omni light's energy.
		float energy = emitter.energy;
		if (p_physical_light_units) {
			energy *= 1.0 / (Math::PI * 4.0);
		} else {
			energy *= Math::PI;
		}
		energy *= p_exposure_normalization;
		const Color linear = emitter.color.srgb_to_linear();
		pc.color[0] = linear.r * energy;
		pc.color[1] = linear.g * energy;
		pc.color[2] = linear.b * energy;
		pc.energy = 1.0;
		pc.amount = emitter.amount;
		pc.trail_size = emitter.trail_size;
		pc.particle_floats = emitter.particle_floats;
		pc.light_count = range.count;
		pc.first_light = range.first_light;
		pc.first_element = range.first_element;
		pc.range = MAX(emitter.range, 0.01f);
		pc.sphere_overfit = p_builder->get_sphere_overfit();
		pc.z_near = p_builder->get_z_near();
		pc.z_far = p_builder->get_z_far();
		pc.orthogonal = p_builder->is_camera_orthogonal() ? 1 : 0;

		if (compute_list == RD::INVALID_ID) {
			RENDER_TIMESTAMP("Particle Lights"); // The interval up to the next stamp, which is the cluster bake's.
			compute_list = rd->compute_list_begin();
			rd->compute_list_bind_compute_pipeline(compute_list, pipeline);
		}
		RD::Uniform u_particles(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, emitter.particle_buffer);
		rd->compute_list_bind_uniform_set(compute_list, cache->get_cache(shader_rid, 0, u_particles, u_lights, u_elements), 0);
		rd->compute_list_set_push_constant(compute_list, &pc, sizeof(PushConstant));
		rd->compute_list_dispatch_threads(compute_list, range.count, 1, 1);
	}

	if (compute_list != RD::INVALID_ID) {
		rd->compute_list_end();
	}
	return made;
}

} // namespace RendererRD
