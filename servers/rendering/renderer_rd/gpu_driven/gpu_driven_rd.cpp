/**************************************************************************/
/*  gpu_driven_rd.cpp                                                     */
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

#include "gpu_driven_rd.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_compositor.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/renderer_rd/virtual_geometry/virtual_geometry_rd.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererRD;

GpuDrivenRD *GpuDrivenRD::singleton = nullptr;

GpuDrivenRD::GpuDrivenRD() {
	singleton = this;

	Vector<String> shader_modes;
	shader_modes.push_back(""); // MODE_TEST
	shader_modes.push_back("\n#define MODE_BUILD\n");
	shader_modes.push_back("\n#define MODE_MULTIMESH\n");
	shader.initialize(shader_modes);
	// Only a device that can read a draw count from a buffer runs this, so a web export never bakes it.
	shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_DRAW_INDIRECT_COUNT);
	shader_version = shader.version_create();
	test_pipeline = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, 0));
	build_pipeline = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, 1));
	multimesh_pipeline = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, 2));

	print_statistics = OS::get_singleton()->has_environment("GODOT_GPU_DRIVEN_STATS");
	max_commands_per_draw = MAX(1024, (int)GLOBAL_GET("rendering/gpu_driven/max_instances_per_draw"));

	for (int i = 0; i < CONTEXT_MAX; i++) {
		buffers[i].stats_buffer = RD::get_singleton()->storage_buffer_create(8 * sizeof(uint32_t));
	}
}

GpuDrivenRD::~GpuDrivenRD() {
	for (int i = 0; i < CONTEXT_MAX; i++) {
		const Buffers &b = buffers[i];
		for (const RID &rid : { b.view_buffer, b.stats_buffer, b.item_buffer, b.visible_buffer, b.run_buffer, b.command_buffer, b.count_buffer }) {
			if (rid.is_valid()) {
				RD::get_singleton()->free_rid(rid);
			}
		}
		for (const Buffers::Packed &p : b.packed) {
			if (p.buffer.is_valid()) {
				RD::get_singleton()->free_rid(p.buffer);
			}
		}
	}
	shader.version_free(shader_version);
	singleton = nullptr;
}

void GpuDrivenRD::_grow(RID &r_buffer, uint32_t &r_capacity, uint32_t p_needed, uint32_t p_element_size, bool p_indirect) {
	if (p_needed <= r_capacity && r_buffer.is_valid()) {
		return;
	}
	if (r_buffer.is_valid()) {
		RD::get_singleton()->free_rid(r_buffer);
	}
	r_capacity = MAX(p_needed, MAX(r_capacity * 2, 1024u));
	r_buffer = RD::get_singleton()->storage_buffer_create(r_capacity * p_element_size, Span<uint8_t>(), p_indirect ? RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT : 0);
}

void GpuDrivenRD::_stats_readback_done(const PackedByteArray &p_data, int64_t p_context, int64_t p_runs, int64_t p_items, int64_t p_multimeshes) {
	if (!singleton || p_data.size() < (int64_t)(5 * sizeof(uint32_t))) {
		return;
	}
	const uint32_t *st = reinterpret_cast<const uint32_t *>(p_data.ptr());
	static uint32_t printed[CONTEXT_MAX] = {};
	static const bool every = OS::get_singleton()->get_environment("GODOT_GPU_DRIVEN_STATS") == "every";
	if (++printed[p_context] % (every ? 1 : 120) == 0) {
		static const char *const names[CONTEXT_MAX] = { "camera", "motion", "shadow" };
		print_line(vformat("GPU driven %s: %d runs, %d elements, %d multimeshes; %d instances tested, %d outside the view, %d occluded, %d too small, %d drawn", names[p_context], (int)p_runs, (int)p_items, (int)p_multimeshes, (int)st[0], (int)st[1], (int)st[2], (int)st[3], (int)st[4]));
	}
}

void GpuDrivenRD::cull(Context p_context, const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, Result &r_result) {
	r_result.draws.clear();
	r_result.draw_for_element.resize(p_list_count);
	for (uint32_t i = 0; i < p_list_count; i++) {
		r_result.draw_for_element[i] = -1;
	}
	if ((p_runs.is_empty() && p_multimeshes.is_empty()) || p_views.is_empty()) {
		return;
	}
	Buffers &buffer = buffers[p_context];
	RD *rd = RD::get_singleton();

	// Regions: a run's commands are the streaks of its drawn elements, at most as many as it has elements.
	uint32_t total_commands = 0;
	uint32_t total_items = 0;
	LocalVector<RunGPU> gpu_runs;
	gpu_runs.resize(p_runs.size());
	r_result.draws.reserve(p_runs.size() + p_multimeshes.size());
	for (uint32_t r = 0; r < p_runs.size(); r++) {
		const Run &run = p_runs[r];
		RunGPU &g = gpu_runs[r];
		g.index_count = run.index_count;
		g.region_offset = total_commands;
		g.count_slot = r;
		g.view_index = run.view_index;
		g.item_count = run.item_count;
		g.pad[0] = g.pad[1] = g.pad[2] = 0;

		Draw d;
		d.command_offset = total_commands * COMMAND_STRIDE;
		d.count_offset = r * sizeof(uint32_t);
		d.max_draw_count = run.item_count;
		r_result.draw_for_element[run.list_index] = r_result.draws.size();
		r_result.draws.push_back(d);
		total_commands += run.item_count;
		total_items += run.item_count;
	}
	// A MultiMesh's draw is one command at the end.
	const uint32_t single_base = total_commands;
	LocalVector<uint32_t> single_commands;
	single_commands.resize(p_multimeshes.size() * 5);
	for (uint32_t m = 0; m < p_multimeshes.size(); m++) {
		const MultiMeshDraw &mm = p_multimeshes[m];
		single_commands[m * 5 + 0] = mm.index_count;
		single_commands[m * 5 + 1] = 0; // The instance count: the cull counts the survivors into it.
		single_commands[m * 5 + 2] = 0;
		single_commands[m * 5 + 3] = 0;
		single_commands[m * 5 + 4] = 0;

		Draw d;
		d.command_offset = (single_base + m) * COMMAND_STRIDE;
		d.single = true;
		r_result.draw_for_element[mm.list_index] = r_result.draws.size();
		r_result.draws.push_back(d);
	}
	total_commands += p_multimeshes.size();

	_grow(buffer.item_buffer, buffer.item_buffer_capacity, total_items, sizeof(ItemGPU), false);
	_grow(buffer.visible_buffer, buffer.visible_buffer_capacity, total_items, sizeof(uint32_t), false);
	_grow(buffer.run_buffer, buffer.run_buffer_capacity, p_runs.size(), sizeof(RunGPU), false);
	_grow(buffer.command_buffer, buffer.command_buffer_capacity, total_commands, COMMAND_STRIDE, true);
	_grow(buffer.count_buffer, buffer.count_buffer_capacity, p_runs.size(), sizeof(uint32_t), true);
	_grow(buffer.view_buffer, buffer.view_buffer_capacity, p_views.size(), sizeof(ViewGPU), false);
	for (Draw &d : r_result.draws) {
		d.command_buffer = buffer.command_buffer;
		d.count_buffer = buffer.count_buffer;
	}

	// The views. Only those that ask for it are tested against last frame's depth, and only if there is a usable one.
	LocalVector<ViewGPU> gpu_views;
	gpu_views.resize(p_views.size());
	RID hzb_texture;
	for (uint32_t vi = 0; vi < p_views.size(); vi++) {
		const View &view = p_views[vi];
		ViewGPU &v = gpu_views[vi];
		memset(&v, 0, sizeof(ViewGPU));
		if (view.use_occlusion && p_render_buffers.is_valid() && VirtualGeometryRD::get_singleton()) {
			uint32_t mips = 1;
			Size2i size;
			hzb_texture = VirtualGeometryRD::get_singleton()->build_depth_pyramid(p_render_buffers, p_view_projection, v.prev_viewproj, mips, size);
			for (int c = 0; c < 4; c++) {
				for (int r = 0; r < 4; r++) {
					v.viewproj[c * 4 + r] = p_view_projection.columns[c][r];
				}
			}
			if (print_statistics && OS::get_singleton()->get_environment("GODOT_GPU_DRIVEN_STATS") == "every") {
				print_line(vformat("GPU driven pyramid: frame %d valid %d mips %d size %dx%d", (int)RSG::rasterizer->get_frame_number(), (int)hzb_texture.is_valid(), (int)mips, size.x, size.y));
			}
			v.hzb[0] = hzb_texture.is_valid() ? 1.0f : 0.0f;
			v.hzb[1] = mips;
			v.hzb[2] = size.x;
			v.hzb[3] = size.y;
		}
		for (int i = 0; i < 6; i++) {
			// The shader's convention is dot(n, p) + w > extent when outside; Plane's is dot(n, p) - d.
			v.planes[i][0] = view.planes[i].normal.x;
			v.planes[i][1] = view.planes[i].normal.y;
			v.planes[i][2] = view.planes[i].normal.z;
			v.planes[i][3] = -view.planes[i].d;
		}
		v.camera_near[0] = view.camera_position.x;
		v.camera_near[1] = view.camera_position.y;
		v.camera_near[2] = view.camera_position.z;
		v.camera_near[3] = view.near;
		v.params[0] = view.min_pixels;
		v.params[1] = view.pixel_scale;
		v.params[2] = view.orthogonal ? 1.0f : 0.0f;
		v.params[3] = 0.0f;
	}
	if (hzb_texture.is_null()) {
		hzb_texture = TextureStorage::get_singleton()->texture_rd_get_default(TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
	}

	LocalVector<ItemGPU> gpu_items;
	gpu_items.resize(total_items);
	uint32_t item_cursor = 0;
	for (uint32_t r = 0; r < p_runs.size(); r++) {
		const Run &run = p_runs[r];
		for (uint32_t k = 0; k < run.item_count; k++) {
			const AABB &b = p_bounds[run.list_index + k];
			ItemGPU &g = gpu_items[item_cursor++];
			g.aabb_min[0] = b.position.x;
			g.aabb_min[1] = b.position.y;
			g.aabb_min[2] = b.position.z;
			g.aabb_max[0] = b.position.x + b.size.x;
			g.aabb_max[1] = b.position.y + b.size.y;
			g.aabb_max[2] = b.position.z + b.size.z;
			g.run = r;
			g.first_instance = k;
		}
	}

	if (!gpu_items.is_empty()) {
		rd->buffer_update(buffer.item_buffer, 0, gpu_items.size() * sizeof(ItemGPU), gpu_items.ptr());
		rd->buffer_update(buffer.run_buffer, 0, gpu_runs.size() * sizeof(RunGPU), gpu_runs.ptr());
	}
	if (!single_commands.is_empty()) {
		rd->buffer_update(buffer.command_buffer, single_base * COMMAND_STRIDE, single_commands.size() * sizeof(uint32_t), single_commands.ptr());
	}
	rd->buffer_update(buffer.view_buffer, 0, gpu_views.size() * sizeof(ViewGPU), gpu_views.ptr());
	if (!p_runs.is_empty()) {
		rd->buffer_clear(buffer.count_buffer, 0, p_runs.size() * sizeof(uint32_t));
	}
	rd->buffer_clear(buffer.stats_buffer, 0, 8 * sizeof(uint32_t));

	// A MultiMesh's packed survivors: a buffer for each draw, the size of the MultiMesh's own.
	if (buffer.packed.size() < p_multimeshes.size()) {
		buffer.packed.resize(p_multimeshes.size());
	}
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	for (uint32_t m = 0; m < p_multimeshes.size(); m++) {
		const MultiMeshDraw &mm = p_multimeshes[m];
		const uint32_t floats = MAX(mm.first_float, mm.prev_float) + mm.instance_count * mm.stride;
		Buffers::Packed &packed = buffer.packed[m];
		if (packed.buffer.is_null() || packed.floats < floats) {
			if (packed.buffer.is_valid()) {
				rd->free_rid(packed.buffer);
			}
			packed.floats = MAX(floats, packed.floats + packed.floats / 4);
			packed.buffer = rd->storage_buffer_create(packed.floats * sizeof(float));
		}
		r_result.draws[r_result.draw_for_element[mm.list_index]].transforms_set = cache->get_cache(p_transforms_shader, p_transforms_set, RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, packed.buffer));
	}

	// Nearest, but with the mips: a sampler without them reads level 0 whatever the shader asks for.
	RID hzb_sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);

	RD::Uniform u_views(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, buffer.view_buffer);
	RD::Uniform u_counts(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, buffer.count_buffer);
	RD::Uniform u_commands(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, buffer.command_buffer);
	RD::Uniform u_stats(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, buffer.stats_buffer);
	RD::Uniform u_hzb(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 4, Vector<RID>({ hzb_sampler, hzb_texture }));
	RD::Uniform u_items(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, buffer.item_buffer);
	RD::Uniform u_runs(RD::UNIFORM_TYPE_STORAGE_BUFFER, 6, buffer.run_buffer);
	RD::Uniform u_visible(RD::UNIFORM_TYPE_STORAGE_BUFFER, 7, buffer.visible_buffer);

	RD::ComputeListID list = rd->compute_list_begin();
	if (!gpu_items.is_empty()) {
		ElementsPushConstant pc;
		pc.item_count = gpu_items.size();
		pc.pad[0] = pc.pad[1] = pc.pad[2] = 0;

		rd->compute_list_bind_compute_pipeline(list, test_pipeline);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader.version_get_shader(shader_version, 0), 0, u_views, u_counts, u_commands, u_stats, u_hzb, u_items, u_runs, u_visible), 0);
		rd->compute_list_set_push_constant(list, &pc, sizeof(ElementsPushConstant));
		rd->compute_list_dispatch_threads(list, pc.item_count, 1, 1);
		rd->compute_list_add_barrier(list);

		rd->compute_list_bind_compute_pipeline(list, build_pipeline);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader.version_get_shader(shader_version, 1), 0, u_views, u_counts, u_commands, u_stats, u_hzb, u_items, u_runs, u_visible), 0);
		rd->compute_list_set_push_constant(list, &pc, sizeof(ElementsPushConstant));
		rd->compute_list_dispatch_threads(list, pc.item_count, 1, 1);
	}
	if (!p_multimeshes.is_empty()) {
		RID shader_rid = shader.version_get_shader(shader_version, 2);
		rd->compute_list_bind_compute_pipeline(list, multimesh_pipeline);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader_rid, 0, u_views, u_counts, u_commands, u_stats, u_hzb), 0);
		for (uint32_t m = 0; m < p_multimeshes.size(); m++) {
			const MultiMeshDraw &mm = p_multimeshes[m];
			RD::Uniform u_source(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, mm.buffer);
			RD::Uniform u_destination(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, buffer.packed[m].buffer);
			rd->compute_list_bind_uniform_set(list, cache->get_cache(shader_rid, 1, u_source, u_destination), 1);

			MultiMeshPushConstant pc;
			const Transform3D &t = mm.owner;
			pc.owner[0] = t.basis.rows[0][0];
			pc.owner[1] = t.basis.rows[0][1];
			pc.owner[2] = t.basis.rows[0][2];
			pc.owner[3] = t.origin.x;
			pc.owner[4] = t.basis.rows[1][0];
			pc.owner[5] = t.basis.rows[1][1];
			pc.owner[6] = t.basis.rows[1][2];
			pc.owner[7] = t.origin.y;
			pc.owner[8] = t.basis.rows[2][0];
			pc.owner[9] = t.basis.rows[2][1];
			pc.owner[10] = t.basis.rows[2][2];
			pc.owner[11] = t.origin.z;
			const Vector3 center = mm.aabb.position + mm.aabb.size * 0.5f;
			const Vector3 half = mm.aabb.size * 0.5f;
			pc.aabb_center[0] = center.x;
			pc.aabb_center[1] = center.y;
			pc.aabb_center[2] = center.z;
			pc.aabb_center[3] = 0.0f;
			pc.aabb_half[0] = half.x;
			pc.aabb_half[1] = half.y;
			pc.aabb_half[2] = half.z;
			pc.aabb_half[3] = 0.0f;
			pc.instance_count = mm.instance_count;
			pc.stride = mm.stride;
			pc.first_float = mm.first_float;
			pc.prev_float = mm.prev_float;
			pc.command_slot = single_base + m;
			pc.view_index = mm.view_index;
			pc.pad[0] = pc.pad[1] = 0;
			rd->compute_list_set_push_constant(list, &pc, sizeof(MultiMeshPushConstant));
			rd->compute_list_dispatch_threads(list, mm.instance_count, 1, 1);
		}
	}
	rd->compute_list_end();

	if (print_statistics) {
		rd->buffer_get_data_async(buffer.stats_buffer, callable_mp_static(&GpuDrivenRD::_stats_readback_done).bind((int64_t)p_context, (int64_t)p_runs.size(), (int64_t)total_items, (int64_t)p_multimeshes.size()), 0, 8 * sizeof(uint32_t));
	}
}
