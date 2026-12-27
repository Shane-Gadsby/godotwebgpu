/**************************************************************************/
/*  particles_storage.cpp                                                 */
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

#include "particles_storage.h"

#ifdef GLES3_ENABLED

#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/config.h"
#include "drivers/gles3/storage/material_storage.h"
#include "drivers/gles3/storage/mesh_storage.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace GLES3;

ParticlesStorage *ParticlesStorage::singleton = nullptr;

ParticlesStorage *ParticlesStorage::get_singleton() {
	return singleton;
}

ParticlesStorage::ParticlesStorage() {
	singleton = this;
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();

	{
		String global_defines;
		global_defines += "#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT " + itos(GLES3::GlobalShaderUniforms::TEXTURE_WIDTH_SHIFT) + "\n";
		if (!GLES3::Config::get_singleton()->float_texture_supported) {
			global_defines += "#define SDF_PACKED\n"; // See sdf_inc.glsl.
		}
		material_storage->shaders.particles_process_shader.initialize(global_defines, 1);
	}
	{
		// default material and shader for particles shader
		particles_shader.default_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(particles_shader.default_shader);
		material_storage->shader_set_code(particles_shader.default_shader, R"(
// Default particles shader.

shader_type particles;

void process() {
	COLOR = vec4(1.0);
}
)");
		particles_shader.default_material = material_storage->material_allocate();
		material_storage->material_initialize(particles_shader.default_material);
		material_storage->material_set_shader(particles_shader.default_material, particles_shader.default_shader);
	}
	{
		particles_shader.copy_shader.initialize();
		particles_shader.copy_shader_version = particles_shader.copy_shader.version_create();
		particles_shader.sort_keys_shader.initialize();
		particles_shader.sort_keys_shader_version = particles_shader.sort_keys_shader.version_create();
		particles_shader.pyramid_shader.initialize();
		particles_shader.pyramid_shader_version = particles_shader.pyramid_shader.version_create();
		glGenVertexArrays(1, &particles_shader.fetch_vertex_array);

		// Above every unit a material's textures or the globals use.
		GLint units = 0;
		glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &units);
		particles_shader.field_texture_unit = units - 1;
		particles_shader.request_texture_unit = units - 1 - ParticlesFrameParams::MAX_3D_TEXTURES;
		const GLint globals_unit = GLES3::Config::get_singleton()->renderer_texture_unit_end - 2;
		if (globals_unit >= particles_shader.request_texture_unit - 4) {
			particles_shader.field_texture_unit = globals_unit - 1;
			particles_shader.request_texture_unit = globals_unit - 1 - ParticlesFrameParams::MAX_3D_TEXTURES;
		}
		particles_shader.sub_record_unit = particles_shader.request_texture_unit - 1;
		particles_shader.trail_head_unit = particles_shader.sub_record_unit - 3;
	}
}

ParticlesStorage::~ParticlesStorage() {
	singleton = nullptr;
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();

	material_storage->material_free(particles_shader.default_material);
	material_storage->shader_free(particles_shader.default_shader);
	particles_shader.copy_shader.version_free(particles_shader.copy_shader_version);
	particles_shader.sort_keys_shader.version_free(particles_shader.sort_keys_shader_version);
	particles_shader.pyramid_shader.version_free(particles_shader.pyramid_shader_version);
	glDeleteVertexArrays(1, &particles_shader.fetch_vertex_array);
	for (PositionReadback &readback : position_readbacks) {
		if (readback.fence) {
			glDeleteSync(readback.fence);
		}
		if (readback.buffer != 0) {
			GLES3::Utilities::get_singleton()->buffer_free_data(readback.buffer);
		}
	}
}

/* PARTICLES */

RID ParticlesStorage::particles_allocate() {
	return particles_owner.allocate_rid();
}

void ParticlesStorage::particles_initialize(RID p_rid) {
	particles_owner.initialize_rid(p_rid);
	particles_owner.get_or_null(p_rid)->self = p_rid;
}

void ParticlesStorage::particles_free(RID p_rid) {
	Particles *particles = particles_owner.get_or_null(p_rid);

	particles->dependency.deleted_notify(p_rid);
	particles->update_list.remove_from_list();

	_particles_free_data(particles);
	particles_owner.free(p_rid);
}

void ParticlesStorage::particles_set_mode(RID p_particles, RSE::ParticlesMode p_mode) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	if (particles->mode == p_mode) {
		return;
	}

	_particles_free_data(particles);

	particles->mode = p_mode;
}

void ParticlesStorage::particles_set_emitting(RID p_particles, bool p_emitting) {
	ERR_FAIL_COND_MSG(GLES3::Config::get_singleton()->disable_particles_workaround, "Due to driver bugs, GPUParticles are not supported on Adreno 3XX devices. Please use CPUParticles instead.");

	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->emitting = p_emitting;
}

bool ParticlesStorage::particles_get_emitting(RID p_particles) {
	if (GLES3::Config::get_singleton()->disable_particles_workaround) {
		return false;
	}

	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, false);

	return particles->emitting;
}

void ParticlesStorage::_particles_free_data(Particles *particles) {
	particles->userdata_count = 0;
	particles->userdata_mask = 0;
	particles->instance_buffer_size_cache = 0;
	particles->instance_buffer_stride_cache = 0;
	particles->num_attrib_arrays_cache = 0;
	particles->process_buffer_stride_cache = 0;
	particles->emission_requests.reset();
	particles->emission_cursor = 0;
	particles->trail_size = 1;
	particles->frame_history.reset();
	particles->history_newest = 0;
	for (GLuint *texture : { &particles->trail_head_texture, &particles->trail_data_texture }) {
		if (*texture != 0) {
			GLES3::Utilities::get_singleton()->texture_free_data(*texture);
			*texture = 0;
		}
	}
	if (particles->trail_bind_pose_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(particles->trail_bind_pose_buffer);
		particles->trail_bind_pose_buffer = 0;
	}
	if (particles->sub_record_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(particles->sub_record_buffer);
		particles->sub_record_buffer = 0;
	}
	if (particles->sub_record_texture != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(particles->sub_record_texture);
		particles->sub_record_texture = 0;
	}
	_particles_free_pyramid(particles->sub_requests);
	_particles_free_pyramid(particles->sub_free);
	if (particles->emission_texture != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(particles->emission_texture);
		particles->emission_texture = 0;
	}

	if (particles->front_process_buffer != 0) {
		glDeleteVertexArrays(1, &particles->front_vertex_array);
		GLES3::Utilities::get_singleton()->buffer_free_data(particles->front_process_buffer);
		particles->front_vertex_array = 0;
		particles->front_process_buffer = 0;

		glDeleteVertexArrays(1, &particles->back_vertex_array);
		GLES3::Utilities::get_singleton()->buffer_free_data(particles->back_process_buffer);
		particles->back_vertex_array = 0;
		particles->back_process_buffer = 0;
	}

	for (GLuint *buffer : { &particles->instance_buffer, &particles->prev_instance_buffer }) {
		if (*buffer != 0) {
			GLES3::MeshStorage::get_singleton()->instance_buffer_freed(*buffer);
			GLES3::Utilities::get_singleton()->buffer_free_data(*buffer);
			*buffer = 0;
		}
	}

#ifndef WEB_ENABLED
	if (particles->sort_buffer != 0) {
		for (GLuint *buffer : { &particles->last_frame_buffer, &particles->sort_buffer }) {
			GLES3::MeshStorage::get_singleton()->instance_buffer_freed(*buffer);
			GLES3::Utilities::get_singleton()->buffer_free_data(*buffer);
			*buffer = 0;
		}
		particles->sort_buffer_filled = false;
		particles->last_frame_buffer_filled = false;
	}

#endif // !WEB_ENABLED
	if (particles->source_texture != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(particles->source_texture);
		particles->source_texture = 0;
	}

	particles->sort_positions.reset();
	particles->sorted_version = 0;
	if (particles->sort_index_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(particles->sort_index_buffer);
		particles->sort_index_buffer = 0;
	}

	if (particles->frame_params_ubo != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(particles->frame_params_ubo);
		particles->frame_params_ubo = 0;
	}
}

void ParticlesStorage::particles_set_amount(RID p_particles, int p_amount) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	if (particles->amount == p_amount) {
		return;
	}

	_particles_free_data(particles);

	particles->amount = p_amount;

	particles->prev_ticks = 0;
	particles->phase = 0;
	particles->prev_phase = 0;
	particles->clear = true;

	particles->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_PARTICLES);
}

void ParticlesStorage::particles_set_amount_ratio(RID p_particles, float p_amount_ratio) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->amount_ratio = p_amount_ratio;
}

void ParticlesStorage::particles_set_lifetime(RID p_particles, double p_lifetime) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->lifetime = p_lifetime;
}

void ParticlesStorage::particles_set_one_shot(RID p_particles, bool p_one_shot) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->one_shot = p_one_shot;
}

void ParticlesStorage::particles_set_pre_process_time(RID p_particles, double p_time) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->pre_process_time = p_time;
}

void ParticlesStorage::particles_request_process_time(RID p_particles, real_t p_request_process_time, real_t p_request_process_time_residual) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->request_process_time = p_request_process_time;
	particles->request_process_time_residual = p_request_process_time_residual;
}

void ParticlesStorage::particles_set_seed(RID p_particles, uint32_t p_seed) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->random_seed = p_seed;
}

void ParticlesStorage::particles_set_explosiveness_ratio(RID p_particles, real_t p_ratio) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->explosiveness = p_ratio;
}
void ParticlesStorage::particles_set_randomness_ratio(RID p_particles, real_t p_ratio) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->randomness = p_ratio;
}

void ParticlesStorage::particles_set_custom_aabb(RID p_particles, const AABB &p_aabb) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->custom_aabb = p_aabb;
	particles->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

void ParticlesStorage::particles_set_speed_scale(RID p_particles, double p_scale) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->speed_scale = p_scale;
}
void ParticlesStorage::particles_set_use_local_coordinates(RID p_particles, bool p_enable) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->use_local_coords = p_enable;
	particles->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_PARTICLES);
}

void ParticlesStorage::particles_set_fixed_fps(RID p_particles, int p_fps) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->fixed_fps = p_fps;

	_particles_free_data(particles);

	particles->prev_ticks = 0;
	particles->phase = 0;
	particles->prev_phase = 0;
	particles->clear = true;

	particles->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_PARTICLES);
}

void ParticlesStorage::particles_set_interpolate(RID p_particles, bool p_enable) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->interpolate = p_enable;
}

void ParticlesStorage::particles_set_emission_interpolation(RID p_particles, bool p_enabled) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->interpolate_emission = p_enabled;
	particles->prev_emission_origin_valid = false;
}

void ParticlesStorage::particles_set_fractional_delta(RID p_particles, bool p_enable) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->fractional_delta = p_enable;
}

void ParticlesStorage::particles_set_trails(RID p_particles, bool p_enable, double p_length) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	ERR_FAIL_COND(p_length < 0.01 - CMP_EPSILON);

	const bool had_trails = particles->trails_enabled;
	particles->trails_enabled = p_enable;
	particles->trail_lifetime = MIN(10.0, p_length);
	if (!had_trails && !p_enable) {
		return; // Nothing changes for a system without trails.
	}

	// As Forward+, which starts the system again.
	_particles_free_data(particles);
	particles->prev_ticks = 0;
	particles->phase = 0;
	particles->prev_phase = 0;
	particles->clear = true;

	particles->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_PARTICLES);
}

void ParticlesStorage::particles_set_trail_bind_poses(RID p_particles, const Vector<Transform3D> &p_bind_poses) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	if (particles->trail_bind_poses == p_bind_poses) {
		return;
	}
	particles->trail_bind_poses = p_bind_poses;
	particles->trail_bind_poses_dirty = true; // A different number of them is seen by _particles_update_buffers().
	particles->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_PARTICLES);
}

uint32_t ParticlesStorage::particles_get_trail_size(RID p_particles) const {
	const Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, 1);
	return _particles_get_wanted_trail_size(particles);
}

// The segments a particle should be drawn with: 1 without trails. As in Forward+, one for each bind pose of the trail mesh.
uint32_t ParticlesStorage::_particles_get_wanted_trail_size(const Particles *particles) const {
	const uint32_t poses = particles->trail_bind_poses.size();
	if (!particles->trails_enabled || poses <= 1 || particles->amount <= 0) {
		return 1;
	}
	if (poses > MAX_TRAIL_BIND_POSES) {
		WARN_PRINT_ONCE("The Compatibility renderer draws particle trails of at most 256 bind poses (trail mesh sections).");
		return 1;
	}
	// The records are also held in textures.
	const uint32_t max_texture_size = GLES3::Config::get_singleton()->max_texture_size;
	const uint32_t max_records = MIN(256u, max_texture_size / 12u) * max_texture_size;
	if (uint64_t(particles->amount) * poses > max_records) {
		WARN_PRINT_ONCE("Too many particles and trail sections for the Compatibility renderer on this device: drawn without trails.");
		return 1;
	}
	return poses;
}

void ParticlesStorage::particles_set_collision_base_size(RID p_particles, real_t p_size) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->collision_base_size = p_size;
}

void ParticlesStorage::particles_set_transform_align(RID p_particles, RSE::ParticlesTransformAlign p_transform_align) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->transform_align = p_transform_align;
}

void ParticlesStorage::particles_set_transform_align_channel_filter(RID p_particles, RSE::ParticlesTransformAlignCustomSrc p_channel_filter) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->transform_align_channel_filter = p_channel_filter;
}

void ParticlesStorage::particles_set_transform_align_axis(RID p_particles, RSE::ParticlesTransformAlignAxis p_rotation_axis) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->transform_align_axis = p_rotation_axis;
}

void ParticlesStorage::particles_set_process_material(RID p_particles, RID p_material) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->process_material = p_material;
	particles->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_PARTICLES); //the instance buffer may have changed
}

RID ParticlesStorage::particles_get_process_material(RID p_particles) const {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, RID());

	return particles->process_material;
}

void ParticlesStorage::particles_set_draw_order(RID p_particles, RSE::ParticlesDrawOrder p_order) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->draw_order = p_order;
}

void ParticlesStorage::particles_set_draw_passes(RID p_particles, int p_passes) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->draw_passes.resize(p_passes);
}

void ParticlesStorage::particles_set_draw_pass_mesh(RID p_particles, int p_pass, RID p_mesh) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	ERR_FAIL_INDEX(p_pass, particles->draw_passes.size());
	particles->draw_passes.write[p_pass] = p_mesh;
	particles->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_PARTICLES);
}

void ParticlesStorage::particles_restart(RID p_particles) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->restart_request = true;
}

void ParticlesStorage::particles_set_subemitter(RID p_particles, RID p_subemitter_particles) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	ERR_FAIL_COND(p_particles == p_subemitter_particles);
	particles->sub_emitter = p_subemitter_particles;
}

void ParticlesStorage::particles_set_lights(RID p_particles, int p_count, float p_range, float p_energy, const Color &p_color) {
	if (p_count > 0) {
		WARN_PRINT_ONCE("The Compatibility renderer does not support particle lights: only Forward+ does.");
	}
}

void ParticlesStorage::particles_emit(RID p_particles, const Transform3D &p_transform, const Vector3 &p_velocity, const Color &p_color, const Color &p_custom, uint32_t p_emit_flags) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	ERR_FAIL_COND(particles->amount == 0);

	if (particles->emitting) {
		particles->clear = true;
		particles->emitting = false;
	}

	particles->inactive = false;
	particles->inactive_time = 0;

	if (particles->emission_requests.size() >= uint32_t(particles->amount)) {
		return; // More than there are particles: dropped, as in Forward+.
	}

	EmissionRequest request;
	GLES3::MaterialStorage::store_transform(p_transform, request.xform);
	request.velocity[0] = p_velocity.x;
	request.velocity[1] = p_velocity.y;
	request.velocity[2] = p_velocity.z;
	request.flags = p_emit_flags; // A float: the bits of a small integer read as a float would be a denormal.
	request.color[0] = p_color.r;
	request.color[1] = p_color.g;
	request.color[2] = p_color.b;
	request.color[3] = p_color.a;
	request.custom[0] = p_custom.r;
	request.custom[1] = p_custom.g;
	request.custom[2] = p_custom.b;
	request.custom[3] = p_custom.a;
	particles->emission_requests.push_back(request);
}

// The waiting requests into the particle's request texture, bound to the request unit.
void ParticlesStorage::_particles_upload_emission_requests(Particles *particles) {
	glActiveTexture(GL_TEXTURE0 + particles_shader.request_texture_unit);
	const uint32_t width = EMISSION_REQUEST_TEXELS * EMISSION_REQUESTS_PER_ROW;
	if (particles->emission_texture == 0) {
		const uint32_t rows = Math::division_round_up(uint32_t(particles->amount), uint32_t(EMISSION_REQUESTS_PER_ROW));
		glGenTextures(1, &particles->emission_texture);
		glBindTexture(GL_TEXTURE_2D, particles->emission_texture);
		// Not glTexStorage2D(), which desktop OpenGL 3.3 does not have.
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, width, rows, 0, GL_RGBA, GL_FLOAT, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		GLES3::Utilities::get_singleton()->texture_allocated_data(particles->emission_texture, width * rows * 4 * sizeof(float), "Particles emission requests");
	} else {
		glBindTexture(GL_TEXTURE_2D, particles->emission_texture);
	}

	const uint32_t count = particles->emission_requests.size();
	const EmissionRequest *requests = particles->emission_requests.ptr();
	const uint32_t full_rows = count / EMISSION_REQUESTS_PER_ROW;
	if (full_rows > 0) {
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, full_rows, GL_RGBA, GL_FLOAT, requests);
	}
	const uint32_t rest = count % EMISSION_REQUESTS_PER_ROW;
	if (rest > 0) {
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, full_rows, rest * EMISSION_REQUEST_TEXELS, 1, GL_RGBA, GL_FLOAT, requests + full_rows * EMISSION_REQUESTS_PER_ROW);
	}
}

void ParticlesStorage::particles_request_process(RID p_particles) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	if (!particles->dirty) {
		particles->dirty = true;

		if (!particles->update_list.in_list()) {
			particle_update_list.add(&particles->update_list);
		}
	}
}

AABB ParticlesStorage::particles_get_current_aabb(RID p_particles) {
	const Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, AABB());

	int total_amount = particles->amount * particles->trail_size;

	Vector<uint8_t> buffer = Utilities::buffer_get_data(GL_ARRAY_BUFFER, particles->instance_buffer, total_amount * sizeof(ParticleInstanceData3D));
	ERR_FAIL_COND_V(buffer.size() != (int)(total_amount * sizeof(ParticleInstanceData3D)), AABB());

	Transform3D inv = particles->emission_transform.affine_inverse();

	AABB aabb;
	if (buffer.size()) {
		bool first = true;

		const uint8_t *data_ptr = (const uint8_t *)buffer.ptr();
		uint32_t particle_data_size = sizeof(ParticleInstanceData3D);

		for (int i = 0; i < total_amount; i++) {
			const ParticleInstanceData3D &particle_data = *(const ParticleInstanceData3D *)&data_ptr[particle_data_size * i];
			// If scale is 0.0, we assume the particle is inactive.
			if (particle_data.xform[0] > 0.0) {
				Vector3 pos = Vector3(particle_data.xform[3], particle_data.xform[7], particle_data.xform[11]);
				if (!particles->use_local_coords) {
					pos = inv.xform(pos);
				}
				if (first) {
					aabb.position = pos;
					first = false;
				} else {
					aabb.expand_to(pos);
				}
			}
		}
	}

	float longest_axis_size = 0;
	for (int i = 0; i < particles->draw_passes.size(); i++) {
		if (particles->draw_passes[i].is_valid()) {
			AABB maabb = MeshStorage::get_singleton()->mesh_get_aabb(particles->draw_passes[i], RID());
			longest_axis_size = MAX(maabb.get_longest_axis_size(), longest_axis_size);
		}
	}

	aabb.grow_by(longest_axis_size);

	return aabb;
}

AABB ParticlesStorage::particles_get_aabb(RID p_particles) const {
	const Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, AABB());

	return particles->custom_aabb;
}

void ParticlesStorage::particles_set_emission_transform(RID p_particles, const Transform3D &p_transform) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->emission_transform = p_transform;
}

void ParticlesStorage::particles_set_emitter_velocity(RID p_particles, const Vector3 &p_velocity) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->emitter_velocity = p_velocity;
}

void ParticlesStorage::particles_set_interp_to_end(RID p_particles, float p_interp) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	particles->interp_to_end = p_interp;
}

int ParticlesStorage::particles_get_draw_passes(RID p_particles) const {
	const Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, 0);

	return particles->draw_passes.size();
}

RID ParticlesStorage::particles_get_draw_pass_mesh(RID p_particles, int p_pass) const {
	const Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, RID());
	ERR_FAIL_INDEX_V(p_pass, particles->draw_passes.size(), RID());

	return particles->draw_passes[p_pass];
}

void ParticlesStorage::particles_add_collision(RID p_particles, RID p_particles_collision_instance) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->collisions.insert(p_particles_collision_instance);
}

void ParticlesStorage::particles_remove_collision(RID p_particles, RID p_particles_collision_instance) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->collisions.erase(p_particles_collision_instance);
}

void ParticlesStorage::particles_set_canvas_sdf_collision(RID p_particles, bool p_enable, const Transform2D &p_xform, const Rect2 &p_to_screen, GLuint p_texture) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);
	particles->has_sdf_collision = p_enable;
	particles->sdf_collision_transform = p_xform;
	particles->sdf_collision_to_screen = p_to_screen;
	particles->sdf_collision_texture = p_texture;
}

// Does one step of processing particles by reading from back_process_buffer and writing to front_process_buffer.
void ParticlesStorage::_particles_process(Particles *p_particles, double p_delta) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();

	double new_phase = Math::fmod(p_particles->phase + (p_delta / p_particles->lifetime), 1.0);

	//update current frame
	ParticlesFrameParams frame_params;

	// Sub-emitter. As in Forward+, a system with a parent only spawns what the parent asks for.
	Particles *sub_emitter = particles_owner.get_or_null(p_particles->sub_emitter);
	const bool spawns = sub_emitter && sub_emitter != p_particles && sub_emitter->amount > 0 && sub_emitter->mode == p_particles->mode;
	if (spawns) {
		if (sub_emitter->emitting) {
			sub_emitter->emitting = false;
			sub_emitter->clear = true;
		}
		sub_emitter->inactive = false;
		sub_emitter->inactive_time = 0;
	}

	if (p_particles->clear) {
		p_particles->cycle_number = 0;
	} else if (new_phase < p_particles->phase) {
		if (p_particles->one_shot) {
			p_particles->emitting = false;
		}
		p_particles->cycle_number++;
	}

	frame_params.emitting = p_particles->emitting;
	frame_params.system_phase = new_phase;
	frame_params.prev_system_phase = p_particles->phase;

	p_particles->phase = new_phase;

	// Motion-interpolated emission, as in Forward+: how fast the emitter moved since the previous step, so a particle born
	// part way through this one can start where the emitter was at that moment.
	Vector3 emission_motion;
	if (p_particles->interpolate_emission && !p_particles->use_local_coords && p_particles->mode == RSE::PARTICLES_MODE_3D) {
		const Vector3 origin = p_particles->emission_transform.origin;
		if (p_particles->prev_emission_origin_valid && !p_particles->clear && p_delta > 0.0) {
			const Vector3 moved = origin - p_particles->prev_emission_origin;
			// A teleport is not motion.
			const real_t max_motion = 256.0;
			if (moved.length_squared() < max_motion * max_motion) {
				emission_motion = moved / real_t(p_delta);
			}
		}
		p_particles->prev_emission_origin = origin;
		p_particles->prev_emission_origin_valid = true;
	}

	frame_params.time = RSG::rasterizer->get_total_time();
	frame_params.delta = p_delta;
	frame_params.random_seed = p_particles->random_seed;
	frame_params.explosiveness = p_particles->explosiveness;
	frame_params.randomness = p_particles->randomness;

	if (p_particles->use_local_coords) {
		GLES3::MaterialStorage::store_transform(Transform3D(), frame_params.emission_transform);
	} else {
		GLES3::MaterialStorage::store_transform(p_particles->emission_transform, frame_params.emission_transform);
	}

	frame_params.cycle = p_particles->cycle_number;
	frame_params.frame = p_particles->frame_counter++;
	frame_params.amount_ratio = p_particles->amount_ratio;
	frame_params.pad1 = 0;
	frame_params.pad2 = 0;
	frame_params.interp_to_end = p_particles->interp_to_end;
	frame_params.emitter_velocity[0] = p_particles->emitter_velocity.x;
	frame_params.emitter_velocity[1] = p_particles->emitter_velocity.y;
	frame_params.emitter_velocity[2] = p_particles->emitter_velocity.z;

	uint32_t field_texture_count = 0;
	GLuint heightmap = 0;

	{ //collision and attractors

		frame_params.collider_count = 0;
		frame_params.attractor_count = 0;
		frame_params.particle_size = p_particles->collision_base_size;

		GLuint collision_heightmap_texture = 0;
		RID field_textures[ParticlesFrameParams::MAX_3D_TEXTURES];

		Transform3D to_particles;
		if (p_particles->use_local_coords) {
			to_particles = p_particles->emission_transform.affine_inverse();
		}

		if (p_particles->has_sdf_collision && p_particles->sdf_collision_texture != 0) {
			//2D collision

			Transform2D xform = p_particles->sdf_collision_transform; //will use dotproduct manually so invert beforehand

			if (!p_particles->use_local_coords) {
				Transform2D emission;
				emission.columns[0] = Vector2(p_particles->emission_transform.basis.get_column(0).x, p_particles->emission_transform.basis.get_column(0).y);
				emission.columns[1] = Vector2(p_particles->emission_transform.basis.get_column(1).x, p_particles->emission_transform.basis.get_column(1).y);
				emission.set_origin(Vector2(p_particles->emission_transform.origin.x, p_particles->emission_transform.origin.y));
				xform = xform * emission.affine_inverse();
			}

			Transform2D revert = xform.affine_inverse();
			frame_params.collider_count = 1;
			frame_params.colliders[0].transform[0] = xform.columns[0][0];
			frame_params.colliders[0].transform[1] = xform.columns[0][1];
			frame_params.colliders[0].transform[2] = 0;
			frame_params.colliders[0].transform[3] = xform.columns[2][0];

			frame_params.colliders[0].transform[4] = xform.columns[1][0];
			frame_params.colliders[0].transform[5] = xform.columns[1][1];
			frame_params.colliders[0].transform[6] = 0;
			frame_params.colliders[0].transform[7] = xform.columns[2][1];

			frame_params.colliders[0].transform[8] = revert.columns[0][0];
			frame_params.colliders[0].transform[9] = revert.columns[0][1];
			frame_params.colliders[0].transform[10] = 0;
			frame_params.colliders[0].transform[11] = revert.columns[2][0];

			frame_params.colliders[0].transform[12] = revert.columns[1][0];
			frame_params.colliders[0].transform[13] = revert.columns[1][1];
			frame_params.colliders[0].transform[14] = 0;
			frame_params.colliders[0].transform[15] = revert.columns[2][1];

			frame_params.colliders[0].extents[0] = p_particles->sdf_collision_to_screen.size.x;
			frame_params.colliders[0].extents[1] = p_particles->sdf_collision_to_screen.size.y;
			frame_params.colliders[0].extents[2] = p_particles->sdf_collision_to_screen.position.x;
			frame_params.colliders[0].scale = p_particles->sdf_collision_to_screen.position.y;
			frame_params.colliders[0].type = ParticlesFrameParams::COLLISION_TYPE_2D_SDF;

			collision_heightmap_texture = p_particles->sdf_collision_texture;
		}

		for (const RID &E : p_particles->collisions) {
			ParticlesCollisionInstance *pci = particles_collision_instance_owner.get_or_null(E);
			if (!pci || !pci->active) {
				continue;
			}
			ParticlesCollision *pc = particles_collision_owner.get_or_null(pci->collision);
			ERR_CONTINUE(!pc);

			Transform3D to_collider = pci->transform;
			if (p_particles->use_local_coords) {
				to_collider = to_particles * to_collider;
			}
			Vector3 scale = to_collider.basis.get_scale();
			to_collider.basis.orthonormalize();

			if (pc->type <= RSE::PARTICLES_COLLISION_TYPE_VECTOR_FIELD_ATTRACT) {
				//attractor
				if (frame_params.attractor_count >= ParticlesFrameParams::MAX_ATTRACTORS) {
					continue;
				}

				ParticlesFrameParams::Attractor &attr = frame_params.attractors[frame_params.attractor_count];

				GLES3::MaterialStorage::store_transform(to_collider, attr.transform);
				attr.strength = pc->attractor_strength;
				attr.attenuation = pc->attractor_attenuation;
				attr.directionality = pc->attractor_directionality;

				switch (pc->type) {
					case RSE::PARTICLES_COLLISION_TYPE_SPHERE_ATTRACT: {
						attr.type = ParticlesFrameParams::ATTRACTOR_TYPE_SPHERE;
						float radius = pc->radius;
						radius *= (scale.x + scale.y + scale.z) / 3.0;
						attr.extents[0] = radius;
						attr.extents[1] = radius;
						attr.extents[2] = radius;
					} break;
					case RSE::PARTICLES_COLLISION_TYPE_BOX_ATTRACT: {
						attr.type = ParticlesFrameParams::ATTRACTOR_TYPE_BOX;
						Vector3 extents = pc->extents * scale;
						attr.extents[0] = extents.x;
						attr.extents[1] = extents.y;
						attr.extents[2] = extents.z;
					} break;
					case RSE::PARTICLES_COLLISION_TYPE_VECTOR_FIELD_ATTRACT: {
						if (field_texture_count >= ParticlesFrameParams::MAX_3D_TEXTURES) {
							continue;
						}
						attr.type = ParticlesFrameParams::ATTRACTOR_TYPE_VECTOR_FIELD;
						Vector3 extents = pc->extents * scale;
						attr.extents[0] = extents.x;
						attr.extents[1] = extents.y;
						attr.extents[2] = extents.z;
						attr.extents[3] = field_texture_count;
						field_textures[field_texture_count++] = pc->field_texture;
					} break;
					default: {
					}
				}

				frame_params.attractor_count++;
			} else {
				//collider
				if (frame_params.collider_count >= ParticlesFrameParams::MAX_COLLIDERS) {
					continue;
				}

				ParticlesFrameParams::Collider &col = frame_params.colliders[frame_params.collider_count];

				GLES3::MaterialStorage::store_transform(to_collider, col.transform);
				switch (pc->type) {
					case RSE::PARTICLES_COLLISION_TYPE_SPHERE_COLLIDE: {
						col.type = ParticlesFrameParams::COLLISION_TYPE_SPHERE;
						float radius = pc->radius;
						radius *= (scale.x + scale.y + scale.z) / 3.0;
						col.extents[0] = radius;
						col.extents[1] = radius;
						col.extents[2] = radius;
					} break;
					case RSE::PARTICLES_COLLISION_TYPE_BOX_COLLIDE: {
						col.type = ParticlesFrameParams::COLLISION_TYPE_BOX;
						Vector3 extents = pc->extents * scale;
						col.extents[0] = extents.x;
						col.extents[1] = extents.y;
						col.extents[2] = extents.z;
					} break;
					case RSE::PARTICLES_COLLISION_TYPE_SDF_COLLIDE: {
						if (field_texture_count >= ParticlesFrameParams::MAX_3D_TEXTURES) {
							continue;
						}
						col.type = ParticlesFrameParams::COLLISION_TYPE_SDF;
						Vector3 extents = pc->extents * scale;
						col.extents[0] = extents.x;
						col.extents[1] = extents.y;
						col.extents[2] = extents.z;
						col.texture_index = field_texture_count;
						col.scale = (scale.x + scale.y + scale.z) * 0.333333333333; // Non uniform scale is not supported.
						field_textures[field_texture_count++] = pc->field_texture;
					} break;
					case RSE::PARTICLES_COLLISION_TYPE_HEIGHTFIELD_COLLIDE: {
						if (collision_heightmap_texture != 0) { //already taken
							continue;
						}

						col.type = ParticlesFrameParams::COLLISION_TYPE_HEIGHT_FIELD;
						Vector3 extents = pc->extents * scale;
						col.extents[0] = extents.x;
						col.extents[1] = extents.y;
						col.extents[2] = extents.z;
						collision_heightmap_texture = pc->heightfield_texture;
					} break;
					default: {
					}
				}

				frame_params.collider_count++;
			}
		}

		// Bind heightmap or SDF texture.
		heightmap = collision_heightmap_texture;
		if (heightmap == 0) {
			GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_BLACK));
			heightmap = tex->tex_id;
		}
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, heightmap);

		for (uint32_t i = 0; i < field_texture_count; i++) {
			GLES3::Texture *field = texture_storage->get_texture(field_textures[i]);
			if (!field || field->target != GL_TEXTURE_3D) {
				field = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_3D_WHITE));
			}
			glActiveTexture(GL_TEXTURE0 + particles_shader.field_texture_unit - i);
			field->gl_bind(GL_TEXTURE_3D, RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
		}
	}

	const uint32_t trail_size = p_particles->trail_size;
	if (trail_size > 1) {
		const int fps = p_particles->fixed_fps > 0 ? p_particles->fixed_fps : TRAIL_FPS;
		const uint32_t history_size = MAX(1, int(p_particles->trail_lifetime * fps));
		if (p_particles->frame_history.size() != history_size) {
			p_particles->frame_history.resize(history_size);
			memset((void *)p_particles->frame_history.ptr(), 0, sizeof(ParticlesFrameParams) * history_size);
			// A step that has not happened must not look like step 0.
			for (ParticlesFrameParams &past : p_particles->frame_history) {
				past.frame = UINT32_MAX;
			}
			p_particles->history_newest = 0;
		}
		p_particles->history_newest = (p_particles->history_newest + history_size - 1) % history_size;
		p_particles->frame_history[p_particles->history_newest] = frame_params;
		// The canvas' SDF moves with the screen: every age collides with the one there is now, as in Forward+.
		if (p_particles->has_sdf_collision && frame_params.collider_count > 0 && frame_params.colliders[0].type == ParticlesFrameParams::COLLISION_TYPE_2D_SDF) {
			for (ParticlesFrameParams &past : p_particles->frame_history) {
				if (past.frame != UINT32_MAX) {
					past.collider_count = 1;
					past.colliders[0] = frame_params.colliders[0];
				}
			}
		}
	}

	if (p_particles->frame_params_ubo == 0) {
		glGenBuffers(1, &p_particles->frame_params_ubo);
		glBindBufferBase(GL_UNIFORM_BUFFER, PARTICLES_FRAME_UNIFORM_LOCATION, p_particles->frame_params_ubo);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, p_particles->frame_params_ubo, sizeof(ParticlesFrameParams), &frame_params, GL_STREAM_DRAW, "Particle Frame UBO");
	} else {
		// Only the header and the attractors and colliders in use: the shader reads nothing past the counts.
		glBindBufferBase(GL_UNIFORM_BUFFER, PARTICLES_FRAME_UNIFORM_LOCATION, p_particles->frame_params_ubo);
		glBufferSubData(GL_UNIFORM_BUFFER, 0, offsetof(ParticlesFrameParams, attractors) + frame_params.attractor_count * sizeof(ParticlesFrameParams::Attractor), &frame_params);
		if (frame_params.collider_count > 0) {
			glBufferSubData(GL_UNIFORM_BUFFER, offsetof(ParticlesFrameParams, colliders), frame_params.collider_count * sizeof(ParticlesFrameParams::Collider), frame_params.colliders);
		}
	}

	// Get shader and set shader uniforms;
	ParticleProcessMaterialData *m = static_cast<ParticleProcessMaterialData *>(material_storage->material_get_data(p_particles->process_material, RSE::SHADER_PARTICLES));
	if (!m) {
		m = static_cast<ParticleProcessMaterialData *>(material_storage->material_get_data(particles_shader.default_material, RSE::SHADER_PARTICLES));
	}

	ERR_FAIL_NULL(m);

	ParticlesShaderGLES3::ShaderVariant variant = ParticlesShaderGLES3::MODE_DEFAULT;

	uint32_t specialization = 0;
	for (uint32_t i = 0; i < PARTICLES_MAX_USERDATAS; i++) {
		if (m->shader_data->userdatas_used[i]) {
			specialization |= ParticlesShaderGLES3::USERDATA1_USED << i;
		}
	}

	if (p_particles->mode == RSE::ParticlesMode::PARTICLES_MODE_3D) {
		specialization |= ParticlesShaderGLES3::MODE_3D;
	}
	// Variants only systems that use these pay for.
	if (field_texture_count > 0) {
		specialization |= ParticlesShaderGLES3::FIELD_TEXTURES;
	}
	// What a parent asked for, once. Forward+ keeps what did not fit until the parent's next step replaces it; here a
	// system takes from one set of requests in one step.
	Particles *parent = p_particles->sub_pending ? particles_owner.get_or_null(p_particles->sub_parent) : nullptr;
	const bool takes = !frame_params.emitting && parent && parent->sub_emitter == p_particles->self && parent->sub_record_buffer != 0 && parent->mode == p_particles->mode;
	p_particles->sub_pending = false;
	// As in Forward+, requests are only taken while not emitting.
	const bool manual = !takes && !frame_params.emitting && !p_particles->emission_requests.is_empty();
	if (manual) {
		specialization |= ParticlesShaderGLES3::MANUAL_EMISSION;
	}
	if (takes) {
		specialization |= ParticlesShaderGLES3::SUB_EMIT_CHILD;
	}
	if (spawns) {
		specialization |= ParticlesShaderGLES3::SUB_EMITTER;
	}
	const bool interpolating = p_particles->fractional_delta && frame_params.emitting && !emission_motion.is_zero_approx();
	if (interpolating) {
		specialization |= ParticlesShaderGLES3::INTERPOLATE_EMISSION;
	}

	RID version = particles_shader.default_shader_version;
	if (m->shader_data->version.is_valid() && m->shader_data->valid) {
		// Bind material uniform buffer and textures.
		m->bind_uniforms();
		version = m->shader_data->version;
	}

	if (takes) {
		if (parent->sub_record_stale) {
			_particles_copy_records(parent->sub_record_buffer, parent->num_attrib_arrays_cache, parent->amount, parent->sub_record_texture, "Particles sub-emitter records");
			parent->sub_record_stale = false;
		}
		const uint32_t stride = parent->num_attrib_arrays_cache;
		const uint32_t per_row = _particles_records_per_row(parent);
		_particles_build_pyramid(p_particles->sub_requests, ParticlesPyramidShaderGLES3::MODE_REQUESTS, parent->sub_record_texture, stride, per_row, parent->amount);
		if (!p_particles->clear) {
			_particles_copy_to_source_texture(p_particles);
			_particles_build_pyramid(p_particles->sub_free, ParticlesPyramidShaderGLES3::MODE_FREE, p_particles->source_texture, p_particles->num_attrib_arrays_cache, p_particles->source_per_row, p_particles->amount);
		}
		glActiveTexture(GL_TEXTURE0 + particles_shader.sub_record_unit);
		glBindTexture(GL_TEXTURE_2D, parent->sub_record_texture);
		glActiveTexture(GL_TEXTURE0 + particles_shader.sub_record_unit - 1);
		glBindTexture(GL_TEXTURE_2D, p_particles->sub_requests.texture);
		glActiveTexture(GL_TEXTURE0 + particles_shader.sub_record_unit - 2);
		// Not read after a clear, but it must be an unsigned integer texture for the draw to be allowed.
		glBindTexture(GL_TEXTURE_2D, p_particles->sub_free.texture != 0 ? p_particles->sub_free.texture : p_particles->sub_requests.texture);
		// Building the pyramids used texture unit 0: the heightfield or SDF goes back on it.
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, heightmap);
	}

	const uint32_t manual_count = manual ? p_particles->emission_requests.size() : 0;
	const uint32_t manual_start = p_particles->emission_cursor;
	if (manual) {
		_particles_upload_emission_requests(p_particles);
		p_particles->emission_cursor = (p_particles->emission_cursor + manual_count) % uint32_t(p_particles->amount);
	}
	if (!takes) {
		p_particles->emission_requests.clear();
	}

	// Binds the step's shader variant and sets its uniforms.
	auto bind_shader = [&](uint32_t p_specialization) {
		if (!material_storage->shaders.particles_process_shader.version_bind_shader(version, variant, p_specialization)) {
			return false;
		}
		ParticlesShaderGLES3 &shader = material_storage->shaders.particles_process_shader;
		shader.version_set_uniform(ParticlesShaderGLES3::LIFETIME, p_particles->lifetime, version, variant, p_specialization);
		shader.version_set_uniform(ParticlesShaderGLES3::CLEAR, p_particles->clear, version, variant, p_specialization);
		shader.version_set_uniform(ParticlesShaderGLES3::TOTAL_PARTICLES, uint32_t(p_particles->amount), version, variant, p_specialization);
		shader.version_set_uniform(ParticlesShaderGLES3::USE_FRACTIONAL_DELTA, p_particles->fractional_delta, version, variant, p_specialization);

		if (field_texture_count > 0) {
			// All of them: one left on unit 0 would share it with the 2D heightfield, which WebGL rejects the draw for.
			for (uint32_t i = 0; i < ParticlesFrameParams::MAX_3D_TEXTURES; i++) {
				shader.version_set_uniform(ParticlesShaderGLES3::Uniforms(ParticlesShaderGLES3::FIELD_TEXTURE_0 + i), int(particles_shader.field_texture_unit - i), version, variant, p_specialization);
			}
		}
		if (interpolating) {
			shader.version_set_uniform(ParticlesShaderGLES3::EMISSION_MOTION, emission_motion, version, variant, p_specialization);
		}
		if (manual) {
			shader.version_set_uniform(ParticlesShaderGLES3::EMISSION_REQUESTS, int(particles_shader.request_texture_unit), version, variant, p_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::EMISSION_START, manual_start, version, variant, p_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::EMISSION_COUNT, manual_count, version, variant, p_specialization);
		}
		if (takes) {
			shader.version_set_uniform(ParticlesShaderGLES3::SUB_RECORDS, int(particles_shader.sub_record_unit), version, variant, p_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::SUB_REQUESTS, int(particles_shader.sub_record_unit - 1), version, variant, p_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::SUB_FREE, int(particles_shader.sub_record_unit - 2), version, variant, p_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::SUB_RECORD_COUNT, uint32_t(parent->amount), version, variant, p_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::SUB_RECORD_STRIDE, parent->num_attrib_arrays_cache, version, variant, p_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::SUB_RECORD_PER_ROW, _particles_records_per_row(parent), version, variant, p_specialization);
		}
		return true;
	};

	if (!bind_shader(specialization)) {
		return;
	}

	p_particles->has_collision_cache = m->shader_data->uses_collision;

	glBindVertexArray(p_particles->back_vertex_array);

	glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, p_particles->front_process_buffer);

	glBeginTransformFeedback(GL_POINTS);
	glDrawArrays(GL_POINTS, 0, p_particles->amount);
	glEndTransformFeedback();

	glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
	glBindVertexArray(0);

	// The same step again, writing what each particle asks of the sub-emitter instead of the particle.
	if (spawns && bind_shader(specialization | ParticlesShaderGLES3::SUB_EMIT_PASS)) {
		if (p_particles->sub_record_buffer == 0) {
			const uint32_t size = p_particles->process_buffer_stride_cache * p_particles->amount;
			glGenBuffers(1, &p_particles->sub_record_buffer);
			glBindBuffer(GL_ARRAY_BUFFER, p_particles->sub_record_buffer);
			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, p_particles->sub_record_buffer, size, nullptr, GL_STREAM_COPY, "Particles sub-emitter buffer");
			glBindBuffer(GL_ARRAY_BUFFER, 0);
		}
		glBindVertexArray(p_particles->back_vertex_array);
		glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, p_particles->sub_record_buffer);
		glBeginTransformFeedback(GL_POINTS);
		glDrawArrays(GL_POINTS, 0, p_particles->amount);
		glEndTransformFeedback();
		glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
		glBindVertexArray(0);
		p_particles->sub_record_stale = true;
		sub_emitter->sub_parent = p_particles->self;
		sub_emitter->sub_pending = true;
	}

	// The trails' segments, one after the other: each reads the heads as just written (from a copy of them in a texture,
	// there being no storage buffers) and its own last step, with the frame parameters of its age.
	if (trail_size > 1) {
		const uint32_t amount = p_particles->amount;
		_particles_copy_records(p_particles->front_process_buffer, p_particles->num_attrib_arrays_cache, amount, p_particles->trail_head_texture, "Particles trail heads");
		glActiveTexture(GL_TEXTURE0 + particles_shader.trail_head_unit);
		glBindTexture(GL_TEXTURE_2D, p_particles->trail_head_texture);
		// The copy used texture unit 0: the heightfield or SDF goes back on it.
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, heightmap);

		const uint32_t segment_specialization = (specialization & ~(ParticlesShaderGLES3::MANUAL_EMISSION | ParticlesShaderGLES3::SUB_EMIT_CHILD | ParticlesShaderGLES3::INTERPOLATE_EMISSION)) | ParticlesShaderGLES3::TRAIL_SEGMENT;
		if (bind_shader(segment_specialization)) {
			ParticlesShaderGLES3 &shader = material_storage->shaders.particles_process_shader;
			shader.version_set_uniform(ParticlesShaderGLES3::TRAIL_HEADS, int(particles_shader.trail_head_unit), version, variant, segment_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::TRAIL_HEAD_STRIDE, p_particles->num_attrib_arrays_cache, version, variant, segment_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::TRAIL_HEAD_PER_ROW, _particles_records_per_row(p_particles), version, variant, segment_specialization);
			shader.version_set_uniform(ParticlesShaderGLES3::TRAIL_FRAME, frame_params.frame, version, variant, segment_specialization);

			glBindVertexArray(p_particles->back_vertex_array);
			const uint32_t history_size = p_particles->frame_history.size();
			const GLsizeiptr segment_bytes = GLsizeiptr(p_particles->process_buffer_stride_cache) * amount;
			for (uint32_t segment = 1; segment < trail_size; segment++) {
				// A stopped system's trails stop too.
				const uint32_t age = p_particles->speed_scale <= 0.0 ? 0 : segment * history_size / trail_size;
				const ParticlesFrameParams &past = p_particles->frame_history[(p_particles->history_newest + age) % history_size];
				glBindBuffer(GL_UNIFORM_BUFFER, p_particles->frame_params_ubo);
				glBufferSubData(GL_UNIFORM_BUFFER, 0, offsetof(ParticlesFrameParams, attractors) + past.attractor_count * sizeof(ParticlesFrameParams::Attractor), &past);
				if (past.collider_count > 0) {
					glBufferSubData(GL_UNIFORM_BUFFER, offsetof(ParticlesFrameParams, colliders), past.collider_count * sizeof(ParticlesFrameParams::Collider), past.colliders);
				}
				glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, p_particles->front_process_buffer, segment_bytes * segment, segment_bytes);
				glBeginTransformFeedback(GL_POINTS);
				glDrawArrays(GL_POINTS, amount * segment, amount);
				glEndTransformFeedback();
			}
			glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
			glBindVertexArray(0);
		}
	}
	p_particles->clear = false;

	SWAP(p_particles->front_process_buffer, p_particles->back_process_buffer);
	SWAP(p_particles->front_vertex_array, p_particles->back_vertex_array);
	p_particles->source_stale = true;
}

void ParticlesStorage::particles_set_view_axis(RID p_particles, const Vector3 &p_axis, const Vector3 &p_up_axis) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL(particles);

	if (!_particles_need_camera(particles)) {
		return;
	}

	if (particles->front_process_buffer == 0) {
		return; //particles have not processed yet
	}

	Vector3 axis = -p_axis; // cameras look to z negative

	if (particles->use_local_coords) {
		axis = particles->emission_transform.basis.xform_inv(axis).normalized();
	}

	if (particles->draw_order == RSE::PARTICLES_DRAW_ORDER_VIEW_DEPTH) {
#ifdef WEB_ENABLED
		_particles_sort_by_depth(particles, axis);
#else
		_particles_sort_history(particles, axis);
#endif // WEB_ENABLED
	}

	glEnable(GL_RASTERIZER_DISCARD);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::get_feedback_fbo());
	_particles_update_instance_buffer(particles, axis, p_up_axis);
	glDisable(GL_RASTERIZER_DISCARD);
}

// The process shader's inputs, for the process buffer bound as the array buffer. Particle data is at locations 0 to 5,
// `USERDATAn` at 5 + n, whatever the buffer holds before it: without a location of their own, userdata inputs could be
// given the location of an input the compiler found unused (NVIDIA: `color`, when the shader overwrites `COLOR`) and then
// read it (task 1000).
void ParticlesStorage::_particles_set_process_attributes(const Particles *particles) {
	uint32_t userdata = 0;
	const uint32_t first_userdata = particles->num_attrib_arrays_cache - particles->userdata_count;
	for (uint32_t j = 0; j < particles->num_attrib_arrays_cache; j++) {
		uint32_t location = j;
		if (j >= first_userdata) {
			while (!(particles->userdata_mask & (1 << userdata))) {
				userdata++;
			}
			location = 6 + userdata++;
		}
		glEnableVertexAttribArray(location);
		glVertexAttribPointer(location, 4, GL_FLOAT, GL_FALSE, particles->process_buffer_stride_cache, CAST_INT_TO_UCHAR_PTR(sizeof(float) * 4 * j));
	}
}

void ParticlesStorage::_particles_update_buffers(Particles *particles) {
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	uint32_t userdata_count = 0;
	uint32_t userdata_mask = 0; // Which of `USERDATA1` to `USERDATA6` the shader uses.

	if (particles->process_material.is_valid()) {
		GLES3::ParticleProcessMaterialData *material_data = static_cast<GLES3::ParticleProcessMaterialData *>(material_storage->material_get_data(particles->process_material, RSE::SHADER_PARTICLES));
		if (material_data && material_data->shader_data->version.is_valid() && material_data->shader_data->valid) {
			userdata_count = material_data->shader_data->userdata_count;
			for (uint32_t i = 0; i < PARTICLES_MAX_USERDATAS; i++) {
				userdata_mask |= uint32_t(material_data->shader_data->userdatas_used[i]) << i;
			}
		}
	}

	const uint32_t trail_size = _particles_get_wanted_trail_size(particles);
	if (userdata_mask != particles->userdata_mask || (particles->front_process_buffer != 0 && trail_size != particles->trail_size)) {
		// Mismatch userdata or trail, re-create buffers. What `emit_particle()` asked for so far is still wanted.
		LocalVector<EmissionRequest> requests(particles->emission_requests);
		_particles_free_data(particles);
		particles->emission_requests = requests;
		particles->restart_request = true;
	}

	if (particles->amount > 0 && particles->front_process_buffer == 0) {
		particles->trail_size = trail_size;
		int total_amount = particles->amount * trail_size;

		particles->userdata_count = userdata_count;
		particles->userdata_mask = userdata_mask;

		uint32_t xform_size = particles->mode == RSE::PARTICLES_MODE_2D ? 2 : 3;
		particles->instance_buffer_stride_cache = sizeof(float) * 4 * (xform_size + 1);
		particles->instance_buffer_size_cache = particles->instance_buffer_stride_cache * total_amount;
		particles->num_attrib_arrays_cache = 5 + userdata_count + (xform_size - 2);
		particles->process_buffer_stride_cache = sizeof(float) * 4 * particles->num_attrib_arrays_cache;

		// The buffers start zeroed. WebGL does that itself for a store made without data, OpenGL leaves it undefined.
		const uint8_t *process_zeros = nullptr;
		const uint8_t *instance_zeros = nullptr;
#ifndef WEB_ENABLED
		PackedByteArray data;
		data.resize_initialized(particles->process_buffer_stride_cache * total_amount);
		process_zeros = data.ptr();

		PackedByteArray instance_data;
		instance_data.resize_initialized(particles->instance_buffer_size_cache);
		instance_zeros = instance_data.ptr();
#endif

		{
			glGenVertexArrays(1, &particles->front_vertex_array);
			glBindVertexArray(particles->front_vertex_array);
			glGenBuffers(1, &particles->front_process_buffer);
			glGenBuffers(1, &particles->instance_buffer);

			glBindBuffer(GL_ARRAY_BUFFER, particles->front_process_buffer);
			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, particles->front_process_buffer, particles->process_buffer_stride_cache * total_amount, process_zeros, GL_DYNAMIC_COPY, "Particles front process buffer");

			_particles_set_process_attributes(particles);
			glBindVertexArray(0);

			glBindBuffer(GL_ARRAY_BUFFER, particles->instance_buffer);
			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, particles->instance_buffer, particles->instance_buffer_size_cache, instance_zeros, GL_DYNAMIC_COPY, "Particles instance buffer");
		}

		{
			glGenVertexArrays(1, &particles->back_vertex_array);
			glBindVertexArray(particles->back_vertex_array);
			glGenBuffers(1, &particles->back_process_buffer);

			glBindBuffer(GL_ARRAY_BUFFER, particles->back_process_buffer);
			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, particles->back_process_buffer, particles->process_buffer_stride_cache * total_amount, process_zeros, GL_DYNAMIC_COPY, "Particles back process buffer");

			_particles_set_process_attributes(particles);
			glBindVertexArray(0);
		}
		glBindBuffer(GL_ARRAY_BUFFER, 0);
	}
}

// Whether the instance data depends on the camera, so it is written for each camera as it draws.
bool ParticlesStorage::_particles_need_camera(const Particles *particles) const {
	if (particles->mode != RSE::PARTICLES_MODE_3D) {
		return false; // 2D particles are never given a view axis.
	}
	return particles->draw_order == RSE::PARTICLES_DRAW_ORDER_VIEW_DEPTH || particles->transform_align == RSE::PARTICLES_TRANSFORM_ALIGN_Z_BILLBOARD || particles->transform_align == RSE::PARTICLES_TRANSFORM_ALIGN_Z_BILLBOARD_Y_TO_VELOCITY || particles->transform_align == RSE::PARTICLES_TRANSFORM_ALIGN_LOCAL_BILLBOARD;
}

GLuint ParticlesStorage::particles_get_prev_gl_buffer(RID p_particles) {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, 0);

	if (particles->prev_instance_buffer == 0 && particles->instance_buffer != 0) {
		glGenBuffers(1, &particles->prev_instance_buffer);
		glBindBuffer(GL_COPY_WRITE_BUFFER, particles->prev_instance_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_COPY_WRITE_BUFFER, particles->prev_instance_buffer, particles->instance_buffer_size_cache, nullptr, GL_DYNAMIC_COPY, "Particles previous instance buffer");
		glBindBuffer(GL_COPY_READ_BUFFER, particles->instance_buffer);
		glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, particles->instance_buffer_size_cache);
		glBindBuffer(GL_COPY_READ_BUFFER, 0);
		glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
	}
	return particles->prev_instance_buffer;
}

uint32_t ParticlesStorage::_particles_records_per_row(const Particles *particles) const {
	return MIN(256u, uint32_t(GLES3::Config::get_singleton()->max_texture_size) / particles->num_attrib_arrays_cache);
}

// Copies a buffer of process records into `r_texture`, made on first use, on the GPU. Binds texture unit 0.
void ParticlesStorage::_particles_copy_records(GLuint p_buffer, uint32_t p_stride, uint32_t p_count, GLuint &r_texture, const char *p_name) {
	const uint32_t stride = p_stride;
	const uint32_t amount = p_count;
	const uint32_t per_row = MIN(256u, uint32_t(GLES3::Config::get_singleton()->max_texture_size) / stride);

	glActiveTexture(GL_TEXTURE0);
	if (r_texture == 0) {
		const uint32_t width = per_row * stride;
		const uint32_t height = Math::division_round_up(amount, per_row);
		glGenTextures(1, &r_texture);
		glBindTexture(GL_TEXTURE_2D, r_texture);
#ifdef WEB_ENABLED
		// Immutable, so the browser has the image before the first upload and copies that on the GPU too.
		glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32UI, width, height);
#else
		// Desktop OpenGL 3.3 has no glTexStorage2D.
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32UI, width, height, 0, GL_RGBA_INTEGER, GL_UNSIGNED_INT, nullptr);
#endif
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		GLES3::Utilities::get_singleton()->texture_allocated_data(r_texture, width * height * sizeof(uint32_t) * 4, p_name);
	} else {
		glBindTexture(GL_TEXTURE_2D, r_texture);
	}

	// The buffer's records fill whole rows, then part of one.
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, p_buffer);
	const uint32_t full_rows = amount / per_row;
	const uint32_t rest = amount % per_row;
	if (full_rows > 0) {
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, per_row * stride, full_rows, GL_RGBA_INTEGER, GL_UNSIGNED_INT, nullptr);
	}
	if (rest > 0) {
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, full_rows, rest * stride, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, CAST_INT_TO_UCHAR_PTR(full_rows * per_row * stride * sizeof(float) * 4));
	}
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
}

void ParticlesStorage::_particles_copy_to_source_texture(Particles *particles) {
	particles->source_per_row = _particles_records_per_row(particles);
	if (particles->source_texture != 0 && !particles->source_stale) {
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, particles->source_texture);
		return;
	}
	_particles_copy_records(particles->back_process_buffer, particles->num_attrib_arrays_cache, particles->amount * particles->trail_size, particles->source_texture, "Particles source texture");
	particles->source_stale = false;
}

// Sums `p_count` particles' values, four to one a level, down to one: each level is some rows of one texture, the first at
// the top. `p_first` says what a particle's value is, from its record in `p_records`. Leaves the framebuffer and the
// rasterizer as transform feedback passes want them, and binds texture unit 0.
void ParticlesStorage::_particles_build_pyramid(SumPyramid &r_pyramid, ParticlesPyramidShaderGLES3::ShaderVariant p_first, GLuint p_records, uint32_t p_stride, uint32_t p_per_row, uint32_t p_count) {
	const uint32_t width = MIN(uint32_t(1024), Math::next_power_of_2(p_count));

	glActiveTexture(GL_TEXTURE0);
	if (r_pyramid.count != p_count) {
		_particles_free_pyramid(r_pyramid);
		r_pyramid.count = p_count;

		uint32_t rows = 0;
		uint32_t scratch_rows = 1;
		for (uint32_t size = p_count; true; size = (size + 3) / 4) {
			const uint32_t level_rows = Math::division_round_up(size, width);
			if (rows > 0) {
				scratch_rows = MAX(scratch_rows, level_rows);
			}
			rows += level_rows;
			if (size <= 1) {
				break;
			}
		}

		const uint32_t heights[2] = { rows, scratch_rows };
		GLuint *textures[2] = { &r_pyramid.texture, &r_pyramid.scratch_texture };
		GLuint *framebuffers[2] = { &r_pyramid.framebuffer, &r_pyramid.scratch_framebuffer };
		for (int i = 0; i < 2; i++) {
			glGenTextures(1, textures[i]);
			glBindTexture(GL_TEXTURE_2D, *textures[i]);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R32UI, width, heights[i], 0, GL_RED_INTEGER, GL_UNSIGNED_INT, nullptr);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			GLES3::Utilities::get_singleton()->texture_allocated_data(*textures[i], width * heights[i] * sizeof(uint32_t), "Particles sub-emitter sums");
			glGenFramebuffers(1, framebuffers[i]);
			glBindFramebuffer(GL_FRAMEBUFFER, *framebuffers[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *textures[i], 0);
		}
	}

	glDisable(GL_RASTERIZER_DISCARD);
	glDisable(GL_BLEND);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_SCISSOR_TEST);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glBindVertexArray(particles_shader.fetch_vertex_array);

	uint32_t size = p_count;
	int row = 0; // Where the level of `size` values is.
	ParticlesPyramidShaderGLES3::ShaderVariant variant = p_first;
	RID version = particles_shader.pyramid_shader_version;
	ParticlesPyramidShaderGLES3 &shader = particles_shader.pyramid_shader;
	if (shader.version_bind_shader(version, variant)) {
		shader.version_set_uniform(ParticlesPyramidShaderGLES3::COUNT, p_count, version, variant);
		shader.version_set_uniform(ParticlesPyramidShaderGLES3::TARGET_WIDTH, width, version, variant);
		shader.version_set_uniform(ParticlesPyramidShaderGLES3::RECORD_STRIDE, p_stride, version, variant);
		shader.version_set_uniform(ParticlesPyramidShaderGLES3::RECORDS_PER_ROW, p_per_row, version, variant);
		shader.version_set_uniform(ParticlesPyramidShaderGLES3::TARGET_ROW, 0, version, variant);
		glBindFramebuffer(GL_FRAMEBUFFER, r_pyramid.framebuffer);
		glViewport(0, 0, width, Math::division_round_up(size, width));
		glBindTexture(GL_TEXTURE_2D, p_records);
		glDrawArrays(GL_TRIANGLES, 0, 3);
	}

	variant = ParticlesPyramidShaderGLES3::MODE_REDUCE;
	if (size > 1 && shader.version_bind_shader(version, variant)) {
		shader.version_set_uniform(ParticlesPyramidShaderGLES3::TARGET_WIDTH, width, version, variant);
		shader.version_set_uniform(ParticlesPyramidShaderGLES3::TARGET_ROW, 0, version, variant);
		glBindFramebuffer(GL_FRAMEBUFFER, r_pyramid.scratch_framebuffer);
		glBindTexture(GL_TEXTURE_2D, r_pyramid.texture);
		while (size > 1) {
			const int next_row = row + Math::division_round_up(size, width);
			const uint32_t next_size = (size + 3) / 4;
			const uint32_t next_rows = Math::division_round_up(next_size, width);
			shader.version_set_uniform(ParticlesPyramidShaderGLES3::COUNT, size, version, variant);
			shader.version_set_uniform(ParticlesPyramidShaderGLES3::SOURCE_ROW, row, version, variant);
			glViewport(0, 0, width, next_rows);
			glDrawArrays(GL_TRIANGLES, 0, 3);
			glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, next_row, 0, 0, width, next_rows);
			size = next_size;
			row = next_row;
		}
	}

	glBindVertexArray(0);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::get_feedback_fbo());
	glEnable(GL_RASTERIZER_DISCARD);
}

void ParticlesStorage::_particles_free_pyramid(SumPyramid &r_pyramid) {
	if (r_pyramid.texture != 0) {
		glDeleteFramebuffers(1, &r_pyramid.framebuffer);
		glDeleteFramebuffers(1, &r_pyramid.scratch_framebuffer);
		GLES3::Utilities::get_singleton()->texture_free_data(r_pyramid.texture);
		GLES3::Utilities::get_singleton()->texture_free_data(r_pyramid.scratch_texture);
	}
	r_pyramid = SumPyramid();
}

// Orders the particles by the depth of `sort_positions` along `p_axis`, into `sort_index_buffer`.
void ParticlesStorage::_particles_sort_by_depth(Particles *particles, const Vector3 &p_axis) {
	const uint32_t amount = particles->amount;
	if (particles->sort_positions.size() != amount * 3) {
		return; // Nothing has arrived yet: drawn in index order.
	}
	if (particles->sorted_version == particles->sort_positions_version && particles->sorted_axis == p_axis) {
		return;
	}

	LocalVector<ParticleSortKey> &keys = particles_shader.sort_keys;
	LocalVector<uint32_t> &order = particles_shader.sort_order;
	keys.resize(amount);
	order.resize(amount);
	const float *position = particles->sort_positions.ptr();
	const float axis[3] = { float(p_axis.x), float(p_axis.y), float(p_axis.z) };
	for (uint32_t i = 0; i < amount; i++) {
		const float depth = position[i * 3] * axis[0] + position[i * 3 + 1] * axis[1] + position[i * 3 + 2] * axis[2];
		keys[i] = { Math::is_nan(depth) ? 0.0f : depth, i };
	}
	SortArray<ParticleSortKey> sorter;
	sorter.sort(keys.ptr(), amount);
	for (uint32_t i = 0; i < amount; i++) {
		order[i] = keys[i].index;
	}

	if (particles->sort_index_buffer == 0) {
		glGenBuffers(1, &particles->sort_index_buffer);
		glBindBuffer(GL_ARRAY_BUFFER, particles->sort_index_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, particles->sort_index_buffer, amount * sizeof(uint32_t), order.ptr(), GL_STREAM_DRAW, "Particles draw order");
	} else {
		glBindBuffer(GL_ARRAY_BUFFER, particles->sort_index_buffer);
		glBufferSubData(GL_ARRAY_BUFFER, 0, amount * sizeof(uint32_t), order.ptr());
	}
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	particles->sorted_version = particles->sort_positions_version;
	particles->sorted_axis = p_axis;
}

// View depth order is sorted on the CPU (there are no compute shaders). On the web a mapped or read back buffer costs a
// round trip to the browser's GPU process, so only positions come back, once a frame for all systems. Native GL maps a
// copy of the instance data instead, which was measured cheaper there than a second pass and a texture copy per system.
#ifdef WEB_ENABLED
void ParticlesStorage::_particles_request_positions() {
	if (position_requests.is_empty()) {
		return;
	}
	if (readback_pending == POSITION_READBACKS || !particles_shader.sort_keys_shader.version_bind_shader(particles_shader.sort_keys_shader_version, ParticlesSortKeysShaderGLES3::MODE_DEFAULT)) {
		position_requests.clear(); // The GPU is behind: the order stays until a read-back is free.
		return;
	}
	PositionReadback &readback = position_readbacks[(readback_first + readback_pending) % POSITION_READBACKS];
	const uint32_t stride = sizeof(float) * 3;

	readback.entries.clear();
	readback.used = 0;
	for (const Particles *particles : position_requests) {
		readback.entries.push_back({ particles->self, readback.used, uint32_t(particles->amount) });
		readback.used += particles->amount;
	}

	if (readback.capacity < readback.used || readback.capacity / 2 > readback.used) {
		if (readback.buffer != 0) {
			GLES3::Utilities::get_singleton()->buffer_free_data(readback.buffer);
		}
		readback.capacity = readback.used;
		glGenBuffers(1, &readback.buffer);
		glBindBuffer(GL_COPY_WRITE_BUFFER, readback.buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_COPY_WRITE_BUFFER, readback.buffer, readback.capacity * stride, nullptr, GL_STREAM_READ, "Particles position readback");
	} else {
		// A new store for every write. Chrome warns ("written, then fenced, but written again before being read back")
		// about each write to a READ buffer it has made a readback copy of, even one that has been read.
		glBindBuffer(GL_COPY_WRITE_BUFFER, readback.buffer);
		glBufferData(GL_COPY_WRITE_BUFFER, readback.capacity * stride, nullptr, GL_STREAM_READ);
	}
	glBindBuffer(GL_COPY_WRITE_BUFFER, 0);

	for (uint32_t i = 0; i < position_requests.size(); i++) {
		const PositionReadback::Entry &entry = readback.entries[i];
		glBindVertexArray(position_requests[i]->back_vertex_array);
		glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, readback.buffer, entry.offset * stride, entry.amount * stride);
		glBeginTransformFeedback(GL_POINTS);
		// A trail is sorted by its middle segment, as in Forward+.
		glDrawArrays(GL_POINTS, entry.amount * (position_requests[i]->trail_size / 2), entry.amount);
		glEndTransformFeedback();
	}
	glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0, 0, 0);
	glBindVertexArray(0);

	readback.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
	readback_pending++;
	position_requests.clear();
}

// Takes what has arrived. Each buffer is read only once the GPU is done with it, and before it is written again.
void ParticlesStorage::_particles_poll_positions() {
	while (readback_pending > 0) {
		PositionReadback &readback = position_readbacks[readback_first];
		// A timeout of zero only: WebGL does not allow the main thread to wait.
		const GLenum status = glClientWaitSync(readback.fence, 0, 0);
		if (status == GL_TIMEOUT_EXPIRED) {
			return;
		}
		if (status != GL_WAIT_FAILED) {
			position_scratch.resize(readback.used * 3);
			glBindBuffer(GL_COPY_READ_BUFFER, readback.buffer);
			godot_webgl2_glGetBufferSubData(GL_COPY_READ_BUFFER, 0, readback.used * sizeof(float) * 3, position_scratch.ptr());
			glBindBuffer(GL_COPY_READ_BUFFER, 0);
			for (const PositionReadback::Entry &entry : readback.entries) {
				Particles *particles = particles_owner.get_or_null(entry.particles);
				if (!particles || uint32_t(particles->amount) != entry.amount) {
					continue; // Freed or resized since.
				}
				particles->sort_positions.resize(entry.amount * 3);
				memcpy(particles->sort_positions.ptr(), position_scratch.ptr() + entry.offset * 3, entry.amount * sizeof(float) * 3);
				particles->sort_positions_version++;
			}
		}
		glDeleteSync(readback.fence);
		readback.fence = nullptr;
		readback_first = (readback_first + 1) % POSITION_READBACKS;
		readback_pending--;
	}
}

#else
void ParticlesStorage::_particles_copy_history(Particles *particles) {
	// With trails the order is one of particles, not of instance records: what is kept is the process records of the
	// middle segment, which are in particle order.
	const bool trails = particles->trail_size > 1;
	const GLsizeiptr size = trails ? GLsizeiptr(particles->process_buffer_stride_cache) * particles->amount : GLsizeiptr(particles->instance_buffer_size_cache);
	if (particles->sort_buffer == 0) {
		for (GLuint *buffer : { &particles->last_frame_buffer, &particles->sort_buffer }) {
			glGenBuffers(1, buffer);
			glBindBuffer(GL_ARRAY_BUFFER, *buffer);
			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, *buffer, size, nullptr, GL_DYNAMIC_READ, "Particles sort buffer");
		}
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		particles->sort_buffer_filled = false;
		particles->last_frame_buffer_filled = false;
	}

	SWAP(particles->last_frame_buffer, particles->sort_buffer);
	glBindBuffer(GL_COPY_READ_BUFFER, trails ? particles->back_process_buffer : particles->instance_buffer);
	glBindBuffer(GL_COPY_WRITE_BUFFER, particles->last_frame_buffer);
	glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, trails ? size * (particles->trail_size / 2) : 0, 0, size);
	glBindBuffer(GL_COPY_READ_BUFFER, 0);
	glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
	particles->sort_buffer_filled = particles->last_frame_buffer_filled;
	particles->last_frame_buffer_filled = true;
}

void ParticlesStorage::_particles_sort_history(Particles *particles, const Vector3 &p_axis) {
	if (!particles->sort_buffer_filled) {
		return;
	}
	glBindBuffer(GL_ARRAY_BUFFER, particles->sort_buffer);
	if (particles->trail_size > 1) {
		const uint32_t stride = particles->process_buffer_stride_cache / sizeof(float);
		const float *records = static_cast<const float *>(glMapBufferRange(GL_ARRAY_BUFFER, 0, GLsizeiptr(particles->process_buffer_stride_cache) * particles->amount, GL_MAP_READ_BIT));
		ERR_FAIL_NULL(records);
		particles->sort_positions.resize(particles->amount * 3);
		for (int i = 0; i < particles->amount; i++) {
			// The origin is the last column of the transform's three rows, which start at the record's fourth vec4.
			for (int axis = 0; axis < 3; axis++) {
				particles->sort_positions[i * 3 + axis] = records[i * stride + 15 + axis * 4];
			}
		}
		glUnmapBuffer(GL_ARRAY_BUFFER);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		particles->sort_positions_version++;
		_particles_sort_by_depth(particles, p_axis);
		return;
	}
	ParticleInstanceData3D *particle_array = static_cast<ParticleInstanceData3D *>(glMapBufferRange(GL_ARRAY_BUFFER, 0, particles->amount * sizeof(ParticleInstanceData3D), GL_MAP_READ_BIT | GL_MAP_WRITE_BIT));
	ERR_FAIL_NULL(particle_array);
	SortArray<ParticleInstanceData3D, ParticlesViewSort> sorter;
	sorter.compare.z_dir = p_axis;
	sorter.sort(particle_array, particles->amount);
	glUnmapBuffer(GL_ARRAY_BUFFER);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}
#endif // WEB_ENABLED

void ParticlesStorage::_particles_update_instance_buffer(Particles *particles, const Vector3 &p_axis, const Vector3 &p_up_axis) {
	ParticlesCopyShaderGLES3::ShaderVariant variant = ParticlesCopyShaderGLES3::MODE_DEFAULT;

	uint64_t specialization = 0;
	if (particles->mode == RSE::ParticlesMode::PARTICLES_MODE_3D) {
		specialization |= ParticlesCopyShaderGLES3::MODE_3D;
	}

	// The first write of a frame: what was drawn last frame becomes the previous one, if it is kept.
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (particles->prev_instance_buffer != 0 && particles->last_change != frame) {
		SWAP(particles->instance_buffer, particles->prev_instance_buffer);
	}
	particles->last_change = frame;

	const bool sorted = particles->draw_order == RSE::PARTICLES_DRAW_ORDER_VIEW_DEPTH && particles->mode == RSE::PARTICLES_MODE_3D && particles->sorted_version != 0;
	const uint32_t trail_size = particles->trail_size;
	const bool fetch = trail_size > 1 || sorted || particles->draw_order == RSE::PARTICLES_DRAW_ORDER_REVERSE_LIFETIME;
	if (trail_size > 1) {
		specialization |= ParticlesCopyShaderGLES3::TRAILS;
	}
	if (fetch) {
		specialization |= ParticlesCopyShaderGLES3::FETCH_SOURCE;
		if (sorted) {
			specialization |= ParticlesCopyShaderGLES3::SORTED_INDEX;
		}
		_particles_copy_to_source_texture(particles);
	}

	bool success = particles_shader.copy_shader.version_bind_shader(particles_shader.copy_shader_version, variant, specialization);
	if (!success) {
		return;
	}

	// Affect 2D only.
	if (particles->use_local_coords) {
		// In local mode, particle positions are calculated locally (relative to the node position)
		// and they're also drawn locally.
		// It works as expected, so we just pass an identity transform.
		particles_shader.copy_shader.version_set_uniform(ParticlesCopyShaderGLES3::INV_EMISSION_TRANSFORM, Transform3D(), particles_shader.copy_shader_version, variant, specialization);
	} else {
		// In global mode, particle positions are calculated globally (relative to the canvas origin)
		// but they're drawn locally.
		// So, we need to pass the inverse of the emission transform to bring the
		// particles to local coordinates before drawing.
		Transform3D inv = particles->emission_transform.affine_inverse();
		particles_shader.copy_shader.version_set_uniform(ParticlesCopyShaderGLES3::INV_EMISSION_TRANSFORM, inv, particles_shader.copy_shader_version, variant, specialization);
	}

	particles_shader.copy_shader.version_set_uniform(ParticlesCopyShaderGLES3::FRAME_REMAINDER, particles->interpolate ? particles->frame_remainder : 0.0, particles_shader.copy_shader_version, variant, specialization);
	particles_shader.copy_shader.version_set_uniform(ParticlesCopyShaderGLES3::ALIGN_MODE, uint32_t(particles->transform_align), particles_shader.copy_shader_version, variant, specialization);
	particles_shader.copy_shader.version_set_uniform(ParticlesCopyShaderGLES3::ALIGN_UP, p_up_axis, particles_shader.copy_shader_version, variant, specialization);
	particles_shader.copy_shader.version_set_uniform(ParticlesCopyShaderGLES3::SORT_DIRECTION, p_axis, particles_shader.copy_shader_version, variant, specialization);
	particles_shader.copy_shader.version_set_uniform(ParticlesCopyShaderGLES3::ALIGN_AXIS, uint32_t(particles->transform_align_axis), particles_shader.copy_shader_version, variant, specialization);
	particles_shader.copy_shader.version_set_uniform(ParticlesCopyShaderGLES3::ALIGN_CHANNEL_FILTER, uint32_t(particles->transform_align_channel_filter), particles_shader.copy_shader_version, variant, specialization);

	if (fetch) {
		ParticlesCopyShaderGLES3 &shader = particles_shader.copy_shader;
		shader.version_set_uniform(ParticlesCopyShaderGLES3::SOURCE_PER_ROW, particles->source_per_row, particles_shader.copy_shader_version, variant, specialization);
		shader.version_set_uniform(ParticlesCopyShaderGLES3::SOURCE_STRIDE, particles->num_attrib_arrays_cache, particles_shader.copy_shader_version, variant, specialization);
		shader.version_set_uniform(ParticlesCopyShaderGLES3::SOURCE_TOTAL, uint32_t(particles->amount), particles_shader.copy_shader_version, variant, specialization);
		const uint32_t lifetime_split = (MIN(int(particles->amount * particles->phase), particles->amount - 1) + 1) % particles->amount;
		shader.version_set_uniform(ParticlesCopyShaderGLES3::LIFETIME_SPLIT, lifetime_split, particles_shader.copy_shader_version, variant, specialization);

		glBindVertexArray(particles_shader.fetch_vertex_array);
		if (sorted) {
			glBindBuffer(GL_ARRAY_BUFFER, particles->sort_index_buffer);
			glEnableVertexAttribArray(0);
			glVertexAttribIPointer(0, 1, GL_UNSIGNED_INT, 0, nullptr);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
		} else {
			glDisableVertexAttribArray(0);
		}
	} else {
		glBindVertexArray(particles->back_vertex_array);
	}
	glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, particles->instance_buffer, 0, particles->instance_buffer_size_cache);

	if (trail_size > 1) {
		if (particles->trail_bind_pose_buffer == 0) {
			glGenBuffers(1, &particles->trail_bind_pose_buffer);
			glBindBuffer(GL_UNIFORM_BUFFER, particles->trail_bind_pose_buffer);
			// The whole block, which WebGL wants backed even where the shader reads nothing.
			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, particles->trail_bind_pose_buffer, MAX_TRAIL_BIND_POSES * 16 * sizeof(float), nullptr, GL_DYNAMIC_DRAW, "Particles trail bind poses");
			particles->trail_bind_poses_dirty = true;
		}
		glBindBufferBase(GL_UNIFORM_BUFFER, TRAIL_BIND_POSES_UNIFORM_LOCATION, particles->trail_bind_pose_buffer);
		if (particles->trail_bind_poses_dirty) {
			LocalVector<float> poses;
			poses.resize(trail_size * 16);
			for (uint32_t i = 0; i < trail_size; i++) {
				GLES3::MaterialStorage::store_transform(particles->trail_bind_poses[i], &poses[i * 16]);
			}
			glBufferSubData(GL_UNIFORM_BUFFER, 0, poses.size() * sizeof(float), poses.ptr());
			particles->trail_bind_poses_dirty = false;
		}

		ParticlesCopyShaderGLES3 &shader = particles_shader.copy_shader;
		uint32_t order = 0;
		if (particles->draw_order == RSE::PARTICLES_DRAW_ORDER_REVERSE_LIFETIME) {
			order = 1;
		} else if (particles->draw_order == RSE::PARTICLES_DRAW_ORDER_LIFETIME) {
			order = 2;
		}
		shader.version_set_uniform(ParticlesCopyShaderGLES3::TRAIL_ORDER, order, particles_shader.copy_shader_version, variant, specialization);

		// The segments' ages do not fall exactly on the history's steps: each is moved back by what is left over.
		const int fps = particles->fixed_fps > 0 ? particles->fixed_fps : TRAIL_FPS;
		const uint32_t history_size = particles->frame_history.size();
		glBeginTransformFeedback(GL_POINTS);
		for (uint32_t segment = 0; segment < trail_size; segment++) {
			const float steps = float(segment) / float(trail_size) * float(history_size);
			shader.version_set_uniform(ParticlesCopyShaderGLES3::TRAIL_SEGMENT, segment, particles_shader.copy_shader_version, variant, specialization);
			shader.version_set_uniform(ParticlesCopyShaderGLES3::TRAIL_LAG, (steps - Math::floor(steps)) / float(fps), particles_shader.copy_shader_version, variant, specialization);
			glDrawArrays(GL_POINTS, 0, particles->amount);
		}
	} else if (particles->draw_order == RSE::PARTICLES_DRAW_ORDER_LIFETIME) {
		glBeginTransformFeedback(GL_POINTS);
		uint32_t lifetime_split = (MIN(int(particles->amount * particles->phase), particles->amount - 1) + 1) % particles->amount;
		uint32_t stride = particles->process_buffer_stride_cache;

		glBindBuffer(GL_ARRAY_BUFFER, particles->back_process_buffer);

		// Offset VBO so you render starting at the newest particle.
		if (particles->amount - lifetime_split > 0) {
			glEnableVertexAttribArray(0); // Color.
			glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, stride, CAST_INT_TO_UCHAR_PTR(stride * lifetime_split + sizeof(float) * 4 * 0));
			glEnableVertexAttribArray(1); // .xyz: velocity. .z: flags.
			glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, CAST_INT_TO_UCHAR_PTR(stride * lifetime_split + sizeof(float) * 4 * 1));
			glEnableVertexAttribArray(2); // Custom.
			glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, CAST_INT_TO_UCHAR_PTR(stride * lifetime_split + sizeof(float) * 4 * 2));
			glEnableVertexAttribArray(3); // Xform1.
			glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, CAST_INT_TO_UCHAR_PTR(stride * lifetime_split + sizeof(float) * 4 * 3));
			glEnableVertexAttribArray(4); // Xform2.
			glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, CAST_INT_TO_UCHAR_PTR(stride * lifetime_split + sizeof(float) * 4 * 4));
			if (particles->mode == RSE::PARTICLES_MODE_3D) {
				glEnableVertexAttribArray(5); // Xform3.
				glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, CAST_INT_TO_UCHAR_PTR(stride * lifetime_split + sizeof(float) * 4 * 5));
			}

			uint32_t to_draw = particles->amount - lifetime_split;
			glDrawArrays(GL_POINTS, 0, to_draw);
		}

		// Then render from index 0 up intil the newest particle.
		if (lifetime_split > 0) {
			glEndTransformFeedback();
			// Now output to the second portion of the instance buffer.
			glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, particles->instance_buffer, particles->instance_buffer_stride_cache * (particles->amount - lifetime_split), particles->instance_buffer_stride_cache * (lifetime_split));
			glBeginTransformFeedback(GL_POINTS);
			// Reset back to normal.
			for (uint32_t j = 0; j < particles->num_attrib_arrays_cache; j++) {
				glEnableVertexAttribArray(j);
				glVertexAttribPointer(j, 4, GL_FLOAT, GL_FALSE, stride, CAST_INT_TO_UCHAR_PTR(sizeof(float) * 4 * j));
			}

			glDrawArrays(GL_POINTS, 0, lifetime_split);
		}
	} else {
		glBeginTransformFeedback(GL_POINTS);
		glDrawArrays(GL_POINTS, 0, particles->amount);
	}

	glEndTransformFeedback();
	glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0, 0, 0);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	if (fetch) {
		glBindTexture(GL_TEXTURE_2D, 0); // An integer texture: not left for another shader's sampler.
	}
	if (trail_size > 1) {
		// The trail mesh's vertex shader blends between segments, so it fetches them from a texture.
		const uint32_t stride = particles->instance_buffer_stride_cache / (sizeof(float) * 4);
		particles->trail_data_per_row = MIN(256u, uint32_t(GLES3::Config::get_singleton()->max_texture_size) / stride);
		_particles_copy_records(particles->instance_buffer, stride, particles->amount * trail_size, particles->trail_data_texture, "Particles trail instances");
		glBindTexture(GL_TEXTURE_2D, 0);
	}
}

void ParticlesStorage::update_particles() {
	GLSamplers::Scope samplers; // Release any this pass bound.
	if (!particle_update_list.first()) {
		// Return early to avoid unnecessary state changes.
		return;
	}

	RENDER_TIMESTAMP("Update GPUParticles");
#ifdef WEB_ENABLED
	// First thing in the frame: reading waits (in a browser) for the GL commands already sent, which are fewest now.
	_particles_poll_positions();
#endif // WEB_ENABLED
	glEnable(GL_RASTERIZER_DISCARD);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::get_feedback_fbo());

	glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 2);
	glBindTexture(GL_TEXTURE_2D, GLES3::MaterialStorage::get_singleton()->global_shader_parameters_get_texture());

	while (particle_update_list.first()) {
		// Use transform feedback to process particles.

		Particles *particles = particle_update_list.first()->self();

		particles->update_list.remove_from_list();
		particles->dirty = false;

		_particles_update_buffers(particles);

		if (particles->restart_request) {
			particles->prev_ticks = 0;
			particles->phase = 0;
			particles->prev_phase = 0;
			particles->clear = true;
			particles->restart_request = false;
			particles->frame_remainder = 0.0;
		}

		if (particles->inactive && !particles->emitting) {
			//go next
			continue;
		}

		if (particles->emitting) {
			if (particles->inactive) {
				//restart system from scratch
				particles->prev_ticks = 0;
				particles->phase = 0;
				particles->prev_phase = 0;
				particles->clear = true;
			}
			particles->inactive = false;
			particles->inactive_time = 0;
		} else {
			particles->inactive_time += particles->speed_scale * RSG::rasterizer->get_frame_delta_time();
			if (particles->inactive_time > particles->lifetime * 1.2) {
				particles->inactive = true;
				continue;
			}
		}

#ifndef WEB_ENABLED
		// Before this update writes: keep what was last drawn from, to sort a frame from now.
		if (particles->draw_order == RSE::PARTICLES_DRAW_ORDER_VIEW_DEPTH && particles->mode == RSE::PARTICLES_MODE_3D && particles->instance_buffer != 0) {
			_particles_copy_history(particles);
		}
#endif // !WEB_ENABLED

		int fixed_fps = 0;
		if (particles->fixed_fps > 0) {
			fixed_fps = particles->fixed_fps;
		} else if (particles->trail_size > 1) {
			fixed_fps = TRAIL_FPS; // As Forward+: a trail's history is counted in steps.
		}

		// Request process and pre-process block
		{
			float todo = particles->clear ? particles->pre_process_time : 0;
			todo = todo > particles->request_process_time ? todo : particles->request_process_time;
			todo = todo > particles->request_process_time_residual ? todo : particles->request_process_time_residual;

			if (todo > 0.0) {
				real_t frame_time;
				if (fixed_fps > 0) {
					frame_time = 1.0 / fixed_fps;
				} else {
					frame_time = 1.0 / 30.0;
				}

				float tmp_scale = particles->speed_scale;
				// We need this otherwise the speed scale of the particle system influences the `todo`.
				particles->speed_scale = 1.0;
				if (particles->clear) {
					todo = particles->pre_process_time;
					while (todo > 0.00001) {
						_particles_process(particles, frame_time > todo ? todo : frame_time);
						todo -= frame_time;
					}
				}
				if (particles->request_process_time > 0.0) {
					todo = particles->request_process_time;
					while (todo > 0.0) {
						_particles_process(particles, frame_time > todo ? todo : frame_time);
						todo -= frame_time;
					}
				}
				if (particles->request_process_time_residual > 0.0) {
					particles->emitting = false;
					todo = particles->request_process_time_residual;
					while (todo > 0.0) {
						_particles_process(particles, frame_time > todo ? todo : frame_time);
						todo -= frame_time;
					}
				}
				particles->speed_scale = tmp_scale;
			}

			particles->request_process_time = 0.0;
			particles->request_process_time_residual = 0.0;
		}

		double time_scale = MAX(particles->speed_scale, 0.0);

		if (fixed_fps > 0) {
			double frame_time = 1.0 / fixed_fps;
			double delta = RSG::rasterizer->get_frame_delta_time();
			if (delta > 0.1) { //avoid recursive stalls if fps goes below 10
				delta = 0.1;
			} else if (delta < 0.0) {
				delta = 0.0;
			}
			double todo = particles->frame_remainder + delta * time_scale;

			// As in Forward+, a new sub-emitter takes a step with its parent's first requests: left until its own time, the
			// parent's next step would have replaced them.
			while (todo >= frame_time || (particles->clear && particles->sub_pending)) {
				_particles_process(particles, frame_time);
				todo -= frame_time;
			}

			particles->frame_remainder = todo;

		} else {
			_particles_process(particles, RSG::rasterizer->get_frame_delta_time() * time_scale);
		}

		if (particles->request_process_time > 0.0) {
			double frame_time;
			if (fixed_fps > 0) {
				frame_time = 1.0 / fixed_fps;
			} else {
				frame_time = 1.0 / 30.0;
			}
			float tmp_scale = particles->speed_scale;
			particles->speed_scale = 1.0;
			double todo = particles->request_process_time;
			while (todo >= 0) {
				_particles_process(particles, frame_time);
				todo -= frame_time;
			}
			particles->speed_scale = tmp_scale;
			particles->request_process_time = 0.0;
		}

		// Copy particles to instance buffer and pack Color/Custom.
		// We don't have camera information here, so don't copy here if we need camera information for view depth or align mode.
		if (!_particles_need_camera(particles)) {
			_particles_update_instance_buffer(particles, Vector3(0.0, 0.0, 0.0), Vector3(0.0, 0.0, 0.0));
		} else if (particles->draw_order == RSE::PARTICLES_DRAW_ORDER_VIEW_DEPTH && particles->front_process_buffer != 0) {
#ifdef WEB_ENABLED
			position_requests.push_back(particles);
#endif // WEB_ENABLED
		}

		particles->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
	}

#ifdef WEB_ENABLED
	_particles_request_positions();
#endif // WEB_ENABLED
	glDisable(GL_RASTERIZER_DISCARD);
}

Dependency *ParticlesStorage::particles_get_dependency(RID p_particles) const {
	Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, nullptr);

	return &particles->dependency;
}

bool ParticlesStorage::particles_is_inactive(RID p_particles) const {
	const Particles *particles = particles_owner.get_or_null(p_particles);
	ERR_FAIL_NULL_V(particles, false);
	return !particles->emitting && particles->inactive;
}

/* PARTICLES COLLISION API */

RID ParticlesStorage::particles_collision_allocate() {
	return particles_collision_owner.allocate_rid();
}
void ParticlesStorage::particles_collision_initialize(RID p_rid) {
	particles_collision_owner.initialize_rid(p_rid, ParticlesCollision());
}

void ParticlesStorage::particles_collision_free(RID p_rid) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_rid);

	if (particles_collision->heightfield_texture != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(particles_collision->heightfield_texture);
		particles_collision->heightfield_texture = 0;
		glDeleteFramebuffers(1, &particles_collision->heightfield_fb);
		particles_collision->heightfield_fb = 0;
	}
	particles_collision->dependency.deleted_notify(p_rid);
	particles_collision_owner.free(p_rid);
}

GLuint ParticlesStorage::particles_collision_get_heightfield_framebuffer(RID p_particles_collision) const {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL_V(particles_collision, 0);
	ERR_FAIL_COND_V(particles_collision->type != RSE::PARTICLES_COLLISION_TYPE_HEIGHTFIELD_COLLIDE, 0);

	if (particles_collision->heightfield_texture == 0) {
		//create
		const int resolutions[RSE::PARTICLES_COLLISION_HEIGHTFIELD_RESOLUTION_MAX] = { 256, 512, 1024, 2048, 4096, 8192 };
		Size2i size;
		if (particles_collision->extents.x > particles_collision->extents.z) {
			size.x = resolutions[particles_collision->heightfield_resolution];
			size.y = int32_t(particles_collision->extents.z / particles_collision->extents.x * size.x);
		} else {
			size.y = resolutions[particles_collision->heightfield_resolution];
			size.x = int32_t(particles_collision->extents.x / particles_collision->extents.z * size.y);
		}

		glGenTextures(1, &particles_collision->heightfield_texture);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, particles_collision->heightfield_texture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, size.x, size.y, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);

		// OpenGL ES calls a depth texture with linear filtering and no compare mode incomplete (it reads 0), so it is
		// filtered in particles.glsl there instead.
		const GLint filter = RasterizerUtilGLES3::is_gles_over_gl() ? GL_LINEAR : GL_NEAREST;
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 1);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);

		glGenFramebuffers(1, &particles_collision->heightfield_fb);
		glBindFramebuffer(GL_FRAMEBUFFER, particles_collision->heightfield_fb);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, particles_collision->heightfield_texture, 0);
#ifdef DEBUG_ENABLED
		GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (status != GL_FRAMEBUFFER_COMPLETE) {
			WARN_PRINT("Could not create heightmap texture, status: " + GLES3::TextureStorage::get_singleton()->get_framebuffer_error(status));
		}
#endif
		GLES3::Utilities::get_singleton()->texture_allocated_data(particles_collision->heightfield_texture, size.x * size.y * 4, "Particles collision heightfield texture");

		particles_collision->heightfield_fb_size = size;

		glBindTexture(GL_TEXTURE_2D, 0);
		glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	}

	return particles_collision->heightfield_fb;
}

void ParticlesStorage::particles_collision_set_collision_type(RID p_particles_collision, RSE::ParticlesCollisionType p_type) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);

	if (p_type == particles_collision->type) {
		return;
	}

	if (particles_collision->heightfield_texture != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(particles_collision->heightfield_texture);
		particles_collision->heightfield_texture = 0;
		glDeleteFramebuffers(1, &particles_collision->heightfield_fb);
		particles_collision->heightfield_fb = 0;
	}

	particles_collision->type = p_type;
	particles_collision->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

void ParticlesStorage::particles_collision_set_cull_mask(RID p_particles_collision, uint32_t p_cull_mask) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);
	particles_collision->cull_mask = p_cull_mask;
	particles_collision->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_CULL_MASK);
}

uint32_t ParticlesStorage::particles_collision_get_cull_mask(RID p_particles_collision) const {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL_V(particles_collision, 0);
	return particles_collision->cull_mask;
}

void ParticlesStorage::particles_collision_set_sphere_radius(RID p_particles_collision, real_t p_radius) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);

	particles_collision->radius = p_radius;
	particles_collision->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

void ParticlesStorage::particles_collision_set_box_extents(RID p_particles_collision, const Vector3 &p_extents) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);

	particles_collision->extents = p_extents;
	particles_collision->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

void ParticlesStorage::particles_collision_set_attractor_strength(RID p_particles_collision, real_t p_strength) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);

	particles_collision->attractor_strength = p_strength;
}

void ParticlesStorage::particles_collision_set_attractor_directionality(RID p_particles_collision, real_t p_directionality) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);

	particles_collision->attractor_directionality = p_directionality;
}

void ParticlesStorage::particles_collision_set_attractor_attenuation(RID p_particles_collision, real_t p_curve) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);

	particles_collision->attractor_attenuation = p_curve;
}

void ParticlesStorage::particles_collision_set_field_texture(RID p_particles_collision, RID p_texture) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);

	particles_collision->field_texture = p_texture;
}

void ParticlesStorage::particles_collision_height_field_update(RID p_particles_collision) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);
	particles_collision->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

void ParticlesStorage::particles_collision_set_height_field_resolution(RID p_particles_collision, RSE::ParticlesCollisionHeightfieldResolution p_resolution) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);
	ERR_FAIL_INDEX(p_resolution, RSE::PARTICLES_COLLISION_HEIGHTFIELD_RESOLUTION_MAX);

	if (particles_collision->heightfield_resolution == p_resolution) {
		return;
	}

	particles_collision->heightfield_resolution = p_resolution;

	if (particles_collision->heightfield_texture != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(particles_collision->heightfield_texture);
		particles_collision->heightfield_texture = 0;
		glDeleteFramebuffers(1, &particles_collision->heightfield_fb);
		particles_collision->heightfield_fb = 0;
	}
}

AABB ParticlesStorage::particles_collision_get_aabb(RID p_particles_collision) const {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL_V(particles_collision, AABB());

	switch (particles_collision->type) {
		case RSE::PARTICLES_COLLISION_TYPE_SPHERE_ATTRACT:
		case RSE::PARTICLES_COLLISION_TYPE_SPHERE_COLLIDE: {
			AABB aabb;
			aabb.position = -Vector3(1, 1, 1) * particles_collision->radius;
			aabb.size = Vector3(2, 2, 2) * particles_collision->radius;
			return aabb;
		}
		default: {
			AABB aabb;
			aabb.position = -particles_collision->extents;
			aabb.size = particles_collision->extents * 2;
			return aabb;
		}
	}
}

Vector3 ParticlesStorage::particles_collision_get_extents(RID p_particles_collision) const {
	const ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL_V(particles_collision, Vector3());
	return particles_collision->extents;
}

bool ParticlesStorage::particles_collision_is_heightfield(RID p_particles_collision) const {
	const ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL_V(particles_collision, false);
	return particles_collision->type == RSE::PARTICLES_COLLISION_TYPE_HEIGHTFIELD_COLLIDE;
}

uint32_t ParticlesStorage::particles_collision_get_height_field_mask(RID p_particles_collision) const {
	const ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL_V(particles_collision, false);
	return particles_collision->heightfield_mask;
}

void ParticlesStorage::particles_collision_set_height_field_mask(RID p_particles_collision, uint32_t p_heightfield_mask) {
	ParticlesCollision *particles_collision = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL(particles_collision);
	particles_collision->heightfield_mask = p_heightfield_mask;
}

Dependency *ParticlesStorage::particles_collision_get_dependency(RID p_particles_collision) const {
	ParticlesCollision *pc = particles_collision_owner.get_or_null(p_particles_collision);
	ERR_FAIL_NULL_V(pc, nullptr);

	return &pc->dependency;
}

/* Particles collision instance */

RID ParticlesStorage::particles_collision_instance_create(RID p_collision) {
	ParticlesCollisionInstance pci;
	pci.collision = p_collision;
	return particles_collision_instance_owner.make_rid(pci);
}

void ParticlesStorage::particles_collision_instance_free(RID p_rid) {
	particles_collision_instance_owner.free(p_rid);
}

void ParticlesStorage::particles_collision_instance_set_transform(RID p_collision_instance, const Transform3D &p_transform) {
	ParticlesCollisionInstance *pci = particles_collision_instance_owner.get_or_null(p_collision_instance);
	ERR_FAIL_NULL(pci);
	pci->transform = p_transform;
}

void ParticlesStorage::particles_collision_instance_set_active(RID p_collision_instance, bool p_active) {
	ParticlesCollisionInstance *pci = particles_collision_instance_owner.get_or_null(p_collision_instance);
	ERR_FAIL_NULL(pci);
	pci->active = p_active;
}

#endif // GLES3_ENABLED
