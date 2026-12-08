/**************************************************************************/
/*  ocean_gpu.cpp                                                         */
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

#include "ocean_gpu.h"

#include "core/os/os.h"

OceanGPU::Shared *OceanGPU::shared = nullptr;
OceanGPU::ShoreShared *OceanGPU::shore_shared = nullptr;

bool OceanGPU::device_supported(int p_resolution) {
	RD *rd = RD::get_singleton();
	if (rd == nullptr || OS::get_singleton()->get_current_rendering_method() != "forward_plus") {
		return false;
	}
	// What the FFT needs, and nothing that tells WebGPU apart from a native driver (the ocean binds no array of textures):
	// compute, one workgroup of N/2 invocations per row or column, and 4 lines of N complex numbers in workgroup memory
	// (32 N bytes: 16 KiB at N = 512). WebGPU's guaranteed minimums (16384 bytes, 256 invocations, 256 in x) fit every
	// quality, so the shader baker bakes the group for a web target without asking the adapter. The storage textures are
	// rgba32float (read only in the row pass) and rgba16float (written, and the foam read back in the column pass); both are
	// core WebGPU storage formats, and the driver binds the read-write one directly or through a shadow copy by itself.
	const uint64_t shared_bytes = (uint64_t)p_resolution * 4 * 8;
	return rd->limit_get(RD::LIMIT_MAX_COMPUTE_SHARED_MEMORY_SIZE) >= shared_bytes && rd->limit_get(RD::LIMIT_MAX_COMPUTE_WORKGROUP_INVOCATIONS) >= (uint64_t)p_resolution / 2 && rd->limit_get(RD::LIMIT_MAX_COMPUTE_WORKGROUP_SIZE_X) >= (uint64_t)p_resolution / 2;
}

OceanGPU *OceanGPU::create(int p_resolution, int p_cascades) {
	if (!device_supported(p_resolution)) {
		return nullptr;
	}
	OceanGPU *ocean = memnew(OceanGPU);
	if (!ocean->_create(p_resolution, p_cascades)) {
		memdelete(ocean);
		return nullptr;
	}
	return ocean;
}

bool OceanGPU::_create(int p_resolution, int p_cascades) {
	RD *rd = RD::get_singleton();
	resolution = p_resolution;
	cascades = p_cascades;
	size_index = resolution <= 128 ? 0 : (resolution <= 256 ? 1 : 2);

	if (shared == nullptr) {
		shared = memnew(Shared);
		Vector<ShaderRD::VariantDefine> variants;
		static const char *sizes[3] = { "7", "8", "9" };
		for (int s = 0; s < 3; s++) {
			variants.push_back(ShaderRD::VariantDefine(0, String("\n#define MODE_ROWS\n#define LOG2N ") + sizes[s] + "\n", true));
			variants.push_back(ShaderRD::VariantDefine(0, String("\n#define MODE_COLS\n#define LOG2N ") + sizes[s] + "\n", true));
		}
		shared->shader.initialize(variants);
		// Only created where device_supported() holds; the baker bakes it for the web too (its limits fit every quality).
		shared->shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_WATER);
		shared->version = shared->shader.version_create();
		for (int s = 0; s < 3; s++) {
			for (int pass = 0; pass < 2; pass++) {
				shared->pipelines[s][pass] = rd->compute_pipeline_create(shared->shader.version_get_shader(shared->version, s * 2 + pass));
			}
		}
	}
	shared->users++;

	RD::TextureFormat tf;
	tf.texture_type = RD::TEXTURE_TYPE_2D_ARRAY;
	tf.width = resolution;
	tf.height = resolution;

	tf.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
	tf.array_layers = cascades;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_UPDATE_BIT;
	h0_tex = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(h0_tex, "Ocean initial spectrum");

	tf.array_layers = cascades * 2;
	inter_tex = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(inter_tex, "Ocean row transforms");

	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.array_layers = cascades;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
	disp_tex = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(disp_tex, "Ocean displacement");
	norm_tex = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(norm_tex, "Ocean slopes and foam");
	rd->texture_clear(disp_tex, Color(0, 0, 0, 0), 0, 1, 0, cascades);
	rd->texture_clear(norm_tex, Color(0, 0, 0, 0), 0, 1, 0, cascades);

	RID rows_shader = shared->shader.version_get_shader(shared->version, size_index * 2);
	RID cols_shader = shared->shader.version_get_shader(shared->version, size_index * 2 + 1);
	{
		Vector<RD::Uniform> uniforms;
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, h0_tex));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, inter_tex));
		rows_set = rd->uniform_set_create(uniforms, rows_shader, 0);
	}
	{
		Vector<RD::Uniform> uniforms;
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, inter_tex));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, disp_tex));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 2, norm_tex));
		cols_set = rd->uniform_set_create(uniforms, cols_shader, 0);
	}
	return rows_set.is_valid() && cols_set.is_valid();
}

void OceanGPU::_free_textures() {
	RD *rd = RD::get_singleton();
	if (rd == nullptr) {
		return;
	}
	RID *rids[] = { &rows_set, &cols_set, &h0_tex, &inter_tex, &disp_tex, &norm_tex };
	for (RID *rid : rids) {
		if (rid->is_valid()) {
			rd->free_rid(*rid);
			*rid = RID();
		}
	}
}

void OceanGPU::_free_shore() {
	RD *rd = RD::get_singleton();
	if (rd == nullptr) {
		return;
	}
	// The gather set holds the capture viewport's depth texture, which goes first when the viewport does, and takes the set
	// with it.
	if (shore_gather_set.is_valid() && !rd->uniform_set_is_valid(shore_gather_set)) {
		shore_gather_set = RID();
	}
	RID *rids[] = { &shore_gather_set, &shore_sim_set, &shore_ground_tex, &shore_wave_tex, &shore_swash_tex, &shore_prev_wave_tex, &shore_prev_swash_tex, &shore_sampler_clamp, &shore_sampler_repeat };
	for (RID *rid : rids) {
		if (rid->is_valid()) {
			rd->free_rid(*rid);
			*rid = RID();
		}
	}
	if (shore_size > 0 && shore_shared != nullptr) {
		shore_shared->users--;
		if (shore_shared->users <= 0) {
			for (int i = 0; i < 2; i++) {
				if (shore_shared->pipelines[i].is_valid()) {
					rd->free_rid(shore_shared->pipelines[i]);
				}
			}
			shore_shared->shader.version_free(shore_shared->version);
			memdelete(shore_shared);
			shore_shared = nullptr;
		}
	}
	shore_size = 0;
	shore_has_ground = false;
}

bool OceanGPU::create_shore(int p_size) {
	RD *rd = RD::get_singleton();
	ERR_FAIL_COND_V(shore_size > 0, true);
	if (shore_shared == nullptr) {
		shore_shared = memnew(ShoreShared);
		Vector<ShaderRD::VariantDefine> variants;
		variants.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_GATHER\n", true));
		variants.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_SIM\n", true));
		shore_shared->shader.initialize(variants);
		shore_shared->shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_WATER);
		shore_shared->version = shore_shared->shader.version_create();
		for (int i = 0; i < 2; i++) {
			shore_shared->pipelines[i] = rd->compute_pipeline_create(shore_shared->shader.version_get_shader(shore_shared->version, i));
		}
	}
	shore_shared->users++;
	shore_size = p_size;

	RD::TextureFormat tf;
	tf.texture_type = RD::TEXTURE_TYPE_2D;
	tf.width = p_size;
	tf.height = p_size;
	tf.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
	shore_ground_tex = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(shore_ground_tex, "Water shore ground");
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	shore_wave_tex = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(shore_wave_tex, "Water shore waves");
	shore_swash_tex = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(shore_swash_tex, "Water shore swash");
	shore_prev_wave_tex = rd->texture_create(tf, RD::TextureView());
	shore_prev_swash_tex = rd->texture_create(tf, RD::TextureView());
	rd->texture_clear(shore_ground_tex, Color(-1.0e4, 0, 0, 0), 0, 1, 0, 1);
	rd->texture_clear(shore_wave_tex, Color(0, 0, 0, 0), 0, 1, 0, 1);
	rd->texture_clear(shore_swash_tex, Color(0, 0, 0, 0), 0, 1, 0, 1);
	rd->texture_clear(shore_prev_wave_tex, Color(0, 0, 0, 0), 0, 1, 0, 1);
	rd->texture_clear(shore_prev_swash_tex, Color(0, 0, 0, 0), 0, 1, 0, 1);

	RD::SamplerState ss;
	ss.mag_filter = RD::SAMPLER_FILTER_LINEAR;
	ss.min_filter = RD::SAMPLER_FILTER_LINEAR;
	ss.repeat_u = ss.repeat_v = ss.repeat_w = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
	shore_sampler_clamp = rd->sampler_create(ss);
	ss.repeat_u = ss.repeat_v = ss.repeat_w = RD::SAMPLER_REPEAT_MODE_REPEAT;
	shore_sampler_repeat = rd->sampler_create(ss);

	{
		RID sim_shader = shore_shared->shader.version_get_shader(shore_shared->version, 1);
		Vector<RD::Uniform> uniforms;
		{
			RD::Uniform u(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, shore_sampler_repeat);
			u.append_id(disp_tex);
			uniforms.push_back(u);
		}
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, shore_ground_tex));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 2, shore_wave_tex));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 3, shore_swash_tex));
		{
			RD::Uniform u(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 4, shore_sampler_clamp);
			u.append_id(shore_prev_wave_tex);
			uniforms.push_back(u);
		}
		{
			RD::Uniform u(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 5, shore_sampler_clamp);
			u.append_id(shore_prev_swash_tex);
			uniforms.push_back(u);
		}
		shore_sim_set = rd->uniform_set_create(uniforms, sim_shader, 0);
	}
	shore_origin = Vector2();
	shore_prev_origin = Vector2(1.0e9f, 1.0e9f);
	return shore_sim_set.is_valid();
}

void OceanGPU::shore_gather(RID p_depth, const Projection &p_projection, float p_camera_y, float p_near, float p_far, float p_texel, const Vector2 &p_origin) {
	if (shore_size <= 0 || !p_depth.is_valid()) {
		return;
	}
	RD *rd = RD::get_singleton();
	if (shore_gather_set.is_null() || shore_gather_depth != p_depth || !rd->uniform_set_is_valid(shore_gather_set)) {
		if (shore_gather_set.is_valid() && rd->uniform_set_is_valid(shore_gather_set)) {
			rd->free_rid(shore_gather_set);
		}
		RID shader = shore_shared->shader.version_get_shader(shore_shared->version, 0);
		Vector<RD::Uniform> uniforms;
		{
			RD::Uniform u(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, shore_sampler_clamp);
			u.append_id(p_depth);
			uniforms.push_back(u);
		}
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, shore_ground_tex));
		shore_gather_set = rd->uniform_set_create(uniforms, shader, 0);
		shore_gather_depth = p_depth;
	}
	ERR_FAIL_COND(shore_gather_set.is_null());

	ShoreGatherPush pc = {};
	const Projection inv = p_projection.inverse();
	for (int i = 0; i < 4; i++) {
		for (int j = 0; j < 4; j++) {
			pc.inv_proj[i * 4 + j] = inv.columns[i][j];
		}
	}
	pc.cam_y = p_camera_y;
	pc.near_d = p_near;
	pc.far_d = p_far;
	pc.texel = p_texel;
	pc.size = shore_size;

	// The window moves: what the waves and swash held is read back at the shifted position by the next simulation step.
	if (shore_has_ground && !(p_origin - shore_origin).is_zero_approx()) {
		rd->texture_copy(shore_wave_tex, shore_prev_wave_tex, Vector3(), Vector3(), Vector3(shore_size, shore_size, 1), 0, 0, 0, 0);
		rd->texture_copy(shore_swash_tex, shore_prev_swash_tex, Vector3(), Vector3(), Vector3(shore_size, shore_size, 1), 0, 0, 0, 0);
		shore_prev_origin = shore_origin;
		shore_reanchor = true;
	}
	shore_origin = p_origin;
	shore_texel = p_texel;
	shore_has_ground = true;

	rd->draw_command_begin_label("Water shore ground");
	RD::ComputeListID cl = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(cl, shore_shared->pipelines[0]);
	rd->compute_list_bind_uniform_set(cl, shore_gather_set, 0);
	rd->compute_list_set_push_constant(cl, &pc, sizeof(pc));
	rd->compute_list_dispatch(cl, (shore_size + 7) / 8, (shore_size + 7) / 8, 1);
	rd->compute_list_end();
	rd->draw_command_end_label();
}

void OceanGPU::shore_update(const ShoreParams &p_params) {
	if (shore_size <= 0 || !shore_has_ground) {
		return;
	}
	RD *rd = RD::get_singleton();
	ShoreSimPush pc = {};
	for (int c = 0; c < 4; c++) {
		pc.cascade_len[c] = p_params.tile_length[c];
	}
	pc.origin[0] = shore_origin.x;
	pc.origin[1] = shore_origin.y;
	pc.prev_origin[0] = shore_prev_origin.x;
	pc.prev_origin[1] = shore_prev_origin.y;
	pc.texel = shore_texel;
	pc.level = p_params.level;
	pc.time = p_params.time;
	pc.dt = p_params.dt;
	pc.wave_height = p_params.wave_height;
	pc.period = p_params.period;
	pc.gamma = p_params.breaker_index;
	pc.dry_rate = p_params.dry_rate;
	pc.foam_decay = p_params.foam_decay;
	pc.shore_amount = p_params.shore_amount;
	pc.fft_floor = p_params.fft_floor;
	pc.size = shore_size;
	pc.reanchor = shore_reanchor ? 1 : 0;
	pc.cascades = cascades;
	shore_reanchor = false;

	// A developer aid like the one in update(): GODOT_WATER_SHORE_BENCH_REPEAT=N runs the pass N times a frame.
	static const int bench_repeat = MAX(1, OS::get_singleton()->get_environment("GODOT_WATER_SHORE_BENCH_REPEAT").to_int());
	rd->draw_command_begin_label("Water shore waves");
	RD::ComputeListID cl = rd->compute_list_begin();
	for (int i = 0; i < bench_repeat; i++) {
		rd->compute_list_bind_compute_pipeline(cl, shore_shared->pipelines[1]);
		rd->compute_list_bind_uniform_set(cl, shore_sim_set, 0);
		rd->compute_list_set_push_constant(cl, &pc, sizeof(pc));
		rd->compute_list_dispatch(cl, (shore_size + 7) / 8, (shore_size + 7) / 8, 1);
		rd->compute_list_add_barrier(cl);
	}
	rd->compute_list_end();
	rd->draw_command_end_label();
}

OceanGPU::~OceanGPU() {
	_free_shore();
	_free_textures();
	if (shared != nullptr && cascades > 0) {
		shared->users--;
		if (shared->users <= 0) {
			RD *rd = RD::get_singleton();
			for (int s = 0; s < 3; s++) {
				for (int pass = 0; pass < 2; pass++) {
					if (rd != nullptr && shared->pipelines[s][pass].is_valid()) {
						rd->free_rid(shared->pipelines[s][pass]);
					}
				}
			}
			shared->shader.version_free(shared->version);
			memdelete(shared);
			shared = nullptr;
		}
	}
}

void OceanGPU::destroy(OceanGPU *p_ocean) {
	memdelete(p_ocean);
}

void OceanGPU::set_spectrum(const Vector<Vector<uint8_t>> &p_h0_layers) {
	RD *rd = RD::get_singleton();
	ERR_FAIL_COND(p_h0_layers.size() < cascades);
	for (int c = 0; c < cascades; c++) {
		rd->texture_update(h0_tex, c, p_h0_layers[c]);
	}
	rd->texture_clear(norm_tex, Color(0, 0, 0, 0), 0, 1, 0, cascades);
}

void OceanGPU::update(const FrameParams &p_params) {
	RD *rd = RD::get_singleton();
	PushConstant pc = {};
	for (int c = 0; c < 4; c++) {
		pc.tile_length[c] = p_params.tile_length[c];
	}
	pc.time = p_params.time;
	pc.choppiness = p_params.choppiness;
	pc.foam_bias = p_params.foam_bias;
	pc.foam_gain = p_params.foam_gain;
	pc.foam_decay = p_params.foam_decay;

	// A developer aid for measuring the passes: GODOT_WATER_BENCH_REPEAT=N runs them N times a frame, so the cost of
	// one run is (frame time at N=21 minus at N=1) / 20.
	static const int bench_repeat = MAX(1, OS::get_singleton()->get_environment("GODOT_WATER_BENCH_REPEAT").to_int());

	rd->draw_command_begin_label("Ocean FFT");
	RD::ComputeListID cl = rd->compute_list_begin();
	for (int i = 0; i < bench_repeat; i++) {
		rd->compute_list_bind_compute_pipeline(cl, shared->pipelines[size_index][0]);
		rd->compute_list_bind_uniform_set(cl, rows_set, 0);
		rd->compute_list_set_push_constant(cl, &pc, sizeof(pc));
		rd->compute_list_dispatch(cl, resolution, cascades, 1);
		rd->compute_list_add_barrier(cl);
		rd->compute_list_bind_compute_pipeline(cl, shared->pipelines[size_index][1]);
		rd->compute_list_bind_uniform_set(cl, cols_set, 0);
		rd->compute_list_set_push_constant(cl, &pc, sizeof(pc));
		rd->compute_list_dispatch(cl, resolution, cascades, 1);
		rd->compute_list_add_barrier(cl);
	}
	rd->compute_list_end();
	rd->draw_command_end_label();
}
