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

bool OceanGPU::device_supported(int p_resolution) {
	RD *rd = RD::get_singleton();
	if (rd == nullptr || OS::get_singleton()->get_current_rendering_method() != "forward_plus") {
		return false;
	}
	// The same test the atmosphere uses: a native driver. WebGPU (and the shader baker's web target) answers false.
	if (!rd->has_feature(RD::SUPPORTS_TEXTURE_ARRAY_BINDINGS)) {
		return false;
	}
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
		// Only created where device_supported() holds, which no web target does: the baker leaves the group out there.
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

OceanGPU::~OceanGPU() {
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
