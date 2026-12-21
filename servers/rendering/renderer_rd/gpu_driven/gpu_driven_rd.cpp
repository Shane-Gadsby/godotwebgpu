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

	// The shaders stay off until a pass first runs (_ensure_shaders()), so a game that never uses the GPU driven path holds none of their modules.
	Vector<ShaderRD::VariantDefine> shader_modes;
	shader_modes.push_back(ShaderRD::VariantDefine(0, "", false)); // MODE_TEST
	shader_modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_BUILD\n", false));
	shader_modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_MULTIMESH\n", false));
	shader.initialize(shader_modes);
	// Only a device that can read a draw count from a buffer runs this, so a web export never bakes it.
	shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_DRAW_INDIRECT_COUNT);
	shader_version = shader.version_create();
	// Sets the version up with its group off, which enable_group() needs to find it in.
	shader.version_get_shader(shader_version, 0);

	{
		Vector<ShaderRD::VariantDefine> hzb_modes;
		hzb_modes.push_back(ShaderRD::VariantDefine(0, "", false));
		hzb_shader.initialize(hzb_modes);
		hzb_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_DRAW_INDIRECT_COUNT);
		hzb_shader_version = hzb_shader.version_create();
		hzb_shader.version_get_shader(hzb_shader_version, 0);
	}

	print_statistics = OS::get_singleton()->has_environment("GODOT_GPU_DRIVEN_STATS");
	shadow_always = OS::get_singleton()->has_environment("GODOT_GPU_DRIVEN_SHADOW_ALWAYS");
	no_shadow_occlusion = OS::get_singleton()->has_environment("GODOT_GPU_DRIVEN_NO_SHADOW_OCCLUSION");
	shadow_fault = OS::get_singleton()->get_environment("GODOT_GPU_DRIVEN_FAULT") == "shadow";
	one_phase_only = OS::get_singleton()->has_environment("GODOT_GPU_DRIVEN_ONE_PHASE");
	max_commands_per_draw = MAX(1024, (int)GLOBAL_GET("rendering/gpu_driven/max_instances_per_draw"));

	for (int i = 0; i < CONTEXT_MAX; i++) {
		buffers[i].stats_buffer = RD::get_singleton()->storage_buffer_create((8 + 2 * STATS_VIEWS) * sizeof(uint32_t));
	}
	// Bound where a mode does not use a binding its source declares.
	dummy_buffer = RD::get_singleton()->storage_buffer_create(16 * sizeof(uint32_t));
}

void GpuDrivenRD::_ensure_shaders() {
	if (shaders_ready) {
		return;
	}
	shaders_ready = true;
	shader.enable_group(0);
	hzb_shader.enable_group(0);
	test_pipeline = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, 0));
	build_pipeline = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, 1));
	multimesh_pipeline = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, 2));
	hzb_pipeline = RD::get_singleton()->compute_pipeline_create(hzb_shader.version_get_shader(hzb_shader_version, 0));
}

void GpuDrivenRD::enable_on_demand_shaders() {
	_ensure_shaders();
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
	for (const KeyValue<uint64_t, Visibility> &kv : visibility) {
		if (kv.value.items.is_valid()) {
			RD::get_singleton()->free_rid(kv.value.items);
		}
		for (const KeyValue<uint32_t, Visibility::MultiMeshBits> &bits : kv.value.multimeshes) {
			RD::get_singleton()->free_rid(bits.value.buffer);
		}
	}
	for (const ShadowPyramid &p : shadow_pyramids) {
		if (p.texture.is_valid()) {
			RD::get_singleton()->free_rid(p.texture); // Its views go with it.
		}
	}
	RD::get_singleton()->free_rid(dummy_buffer);
	hzb_shader.version_free(hzb_shader_version);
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
	if (!singleton || p_data.size() < (int64_t)(8 * sizeof(uint32_t))) {
		return;
	}
	const uint32_t *st = reinterpret_cast<const uint32_t *>(p_data.ptr());
	static uint32_t printed[CONTEXT_MAX] = {};
	static const bool every = OS::get_singleton()->get_environment("GODOT_GPU_DRIVEN_STATS") == "every";
	if (++printed[p_context] % (every ? 1 : 120) == 0) {
		static const char *const names[CONTEXT_MAX] = { "camera", "motion", "shadow" };
		String detail;
		if (st[5] != 0 || st[6] != 0 || st[7] != 0) {
			// The two-phase cull: how many were drawn before the depth pre-pass, how many turned up after, how many of the
			// first were hidden after all.
			detail = vformat(" (%d in phase 1, %d in phase 2, %d of phase 1 occluded)", (int)st[5], (int)st[6], (int)st[7]);
		}
		print_line(vformat("GPU driven %s: %d runs, %d elements, %d multimeshes; %d instances tested, %d outside the view, %d occluded, %d too small%s, %d drawn", names[p_context], (int)p_runs, (int)p_items, (int)p_multimeshes, (int)st[0], (int)st[1], (int)st[2], (int)st[3], detail, (int)st[4]));
	}
}

bool GpuDrivenRD::shadow_occlusion_wanted(uint64_t p_key) {
	MutexLock lock(shadow_history_mutex);
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (shadow_history.size() > 64) {
		LocalVector<uint64_t> gone;
		for (const KeyValue<uint64_t, ShadowHistory> &kv : shadow_history) {
			if (kv.value.frame + 600 < frame) {
				gone.push_back(kv.key);
			}
		}
		for (uint64_t key : gone) {
			shadow_history.erase(key);
		}
	}
	ShadowHistory &h = shadow_history[p_key];
	h.frame = frame;
	if (shadow_always || !h.measured || (h.hidden >= SHADOW_MIN_HIDDEN && h.hidden_count >= SHADOW_MIN_HIDDEN_COUNT)) {
		h.idle = 0;
		return true;
	}
	return (h.idle++ % SHADOW_PROBE_PERIOD) < 2;
}

void GpuDrivenRD::_shadow_feedback_done(const PackedByteArray &p_data) {
	if (!singleton || singleton->shadow_feedback.is_empty()) {
		return;
	}
	MutexLock lock(singleton->shadow_history_mutex);
	const ShadowFeedback entry = singleton->shadow_feedback[0];
	singleton->shadow_feedback.remove_at(0);
	if (p_data.size() < (int64_t)(2 * STATS_VIEWS * sizeof(uint32_t))) {
		return;
	}
	const uint32_t *counts = reinterpret_cast<const uint32_t *>(p_data.ptr());
	for (uint32_t i = 0; i < entry.keys.size(); i++) {
		const uint32_t tested = counts[entry.views[i] * 2];
		const uint32_t hidden = counts[entry.views[i] * 2 + 1];
		ShadowHistory *h = singleton->shadow_history.getptr(entry.keys[i]);
		if (h != nullptr && tested > 0) {
			h->hidden = float(hidden) / float(tested);
			h->hidden_count = hidden;
			h->measured = true;
		}
	}
}

uint32_t GpuDrivenRD::acquire_id() {
	MutexLock lock(id_mutex);
	if (!free_ids.is_empty()) {
		const uint32_t id = free_ids[free_ids.size() - 1];
		free_ids.resize(free_ids.size() - 1);
		return id;
	}
	return next_id++;
}

void GpuDrivenRD::release_id(uint32_t p_id) {
	MutexLock lock(id_mutex);
	free_ids.push_back(p_id);
}

GpuDrivenRD::Visibility &GpuDrivenRD::_get_visibility(uint64_t p_key) {
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	Visibility &vis = visibility[p_key];
	vis.frame = frame;

	// What the viewports that are gone, and the MultiMeshes that are not drawn any more, left behind.
	LocalVector<uint32_t> stale;
	for (const KeyValue<uint32_t, Visibility::MultiMeshBits> &kv : vis.multimeshes) {
		if (kv.value.frame + 120 < frame) {
			stale.push_back(kv.key);
		}
	}
	for (uint32_t id : stale) {
		RD::get_singleton()->free_rid(vis.multimeshes[id].buffer);
		vis.multimeshes.erase(id);
	}
	if (visibility.size() > 64) {
		LocalVector<uint64_t> gone;
		for (const KeyValue<uint64_t, Visibility> &kv : visibility) {
			if (kv.value.frame + 600 < frame) {
				gone.push_back(kv.key);
			}
		}
		for (const uint64_t &id : gone) {
			Visibility &v = visibility[id];
			if (v.items.is_valid()) {
				RD::get_singleton()->free_rid(v.items);
			}
			for (const KeyValue<uint32_t, Visibility::MultiMeshBits> &kv : v.multimeshes) {
				RD::get_singleton()->free_rid(kv.value.buffer);
			}
			visibility.erase(id);
		}
	}
	return visibility[p_key];
}

void GpuDrivenRD::_make_multimesh_push(const MultiMeshDraw &p_draw, uint32_t p_command_slot, uint32_t p_phase, MultiMeshPushConstant &r_push) {
	const Transform3D &t = p_draw.owner;
	r_push.owner[0] = t.basis.rows[0][0];
	r_push.owner[1] = t.basis.rows[0][1];
	r_push.owner[2] = t.basis.rows[0][2];
	r_push.owner[3] = t.origin.x;
	r_push.owner[4] = t.basis.rows[1][0];
	r_push.owner[5] = t.basis.rows[1][1];
	r_push.owner[6] = t.basis.rows[1][2];
	r_push.owner[7] = t.origin.y;
	r_push.owner[8] = t.basis.rows[2][0];
	r_push.owner[9] = t.basis.rows[2][1];
	r_push.owner[10] = t.basis.rows[2][2];
	r_push.owner[11] = t.origin.z;
	const Vector3 center = p_draw.aabb.position + p_draw.aabb.size * 0.5f;
	const Vector3 half = p_draw.aabb.size * 0.5f;
	r_push.aabb_center[0] = center.x;
	r_push.aabb_center[1] = center.y;
	r_push.aabb_center[2] = center.z;
	r_push.aabb_center[3] = 0.0f;
	r_push.aabb_half[0] = half.x;
	r_push.aabb_half[1] = half.y;
	r_push.aabb_half[2] = half.z;
	r_push.aabb_half[3] = 0.0f;
	r_push.instance_count = p_draw.instance_count;
	r_push.stride = p_draw.stride;
	r_push.first_float = p_draw.first_float;
	r_push.prev_float = p_draw.prev_float;
	r_push.command_slot = p_command_slot;
	r_push.view_index = p_draw.view_index;
	r_push.phase = p_phase;
	r_push.fault = 0;
}

// The mips of a pyramid over a buffer of this size, as VirtualGeometryRD builds it.
static void pyramid_dimensions(const Size2i &p_size, Size2i &r_pyramid, uint32_t &r_mips) {
	r_pyramid = Size2i(Math::next_power_of_2((uint32_t)p_size.x), Math::next_power_of_2((uint32_t)p_size.y));
	r_mips = 1;
	while ((r_pyramid.x >> r_mips) > 0 || (r_pyramid.y >> r_mips) > 0) {
		r_mips++;
	}
}

// A shadow map's pyramid starts no larger than this a side: its first level takes several texels of the map to one of its own,
// which is all that testing a box against it needs, and keeps the chain short.
static constexpr int SHADOW_PYRAMID_BASE = 512;

static void shadow_pyramid_dimensions(const Size2i &p_size, Size2i &r_pyramid, uint32_t &r_mips) {
	pyramid_dimensions(p_size, r_pyramid, r_mips);
	r_pyramid.x = MIN(r_pyramid.x, SHADOW_PYRAMID_BASE);
	r_pyramid.y = MIN(r_pyramid.y, SHADOW_PYRAMID_BASE);
	r_mips = 1;
	while ((r_pyramid.x >> r_mips) > 0 || (r_pyramid.y >> r_mips) > 0) {
		r_mips++;
	}
}

void GpuDrivenRD::cull(Context p_context, DepthSource p_depth, const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, Result &r_result) {
	_cull(p_context, false, p_depth, p_views, p_runs, p_bounds, nullptr, p_multimeshes, p_list_count, p_transforms_shader, p_transforms_set, p_render_buffers, p_view_projection, nullptr, r_result);
}

bool GpuDrivenRD::cull_begin(Context p_context, const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const uint32_t *p_ids, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, Result &r_result) {
	return _cull(p_context, true, DEPTH_LAST_FRAME, p_views, p_runs, p_bounds, p_ids, p_multimeshes, p_list_count, p_transforms_shader, p_transforms_set, p_render_buffers, p_view_projection, nullptr, r_result);
}

void GpuDrivenRD::shadow_cull_begin(const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const uint32_t *p_ids, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const LocalVector<ShadowPass> &p_passes, Result &r_result) {
	bool two_phase = false;
	for (const ShadowPass &pass : p_passes) {
		two_phase = two_phase || pass.two_phase;
	}
	_cull(CONTEXT_SHADOW, two_phase, DEPTH_LAST_FRAME, p_views, p_runs, p_bounds, p_ids, p_multimeshes, p_list_count, p_transforms_shader, p_transforms_set, Ref<RenderSceneBuffersRD>(), Projection(), &p_passes, r_result);
}

bool GpuDrivenRD::_cull(Context p_context, bool p_two_phase, DepthSource p_depth, const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const uint32_t *p_ids, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, const LocalVector<ShadowPass> *p_shadow_passes, Result &r_result) {
	r_result.draws.clear();
	r_result.draws_2.clear();
	r_result.draws_all.clear();
	r_result.draw_for_element.resize(p_list_count);
	for (uint32_t i = 0; i < p_list_count; i++) {
		r_result.draw_for_element[i] = -1;
	}
	Buffers &buffer = buffers[p_context];
	buffer.pending.active = false;
	if ((p_runs.is_empty() && p_multimeshes.is_empty()) || p_views.is_empty()) {
		return p_two_phase; // Nothing to draw either way.
	}
	const bool shadow = p_shadow_passes != nullptr;
	VirtualGeometryRD *virtual_geometry = VirtualGeometryRD::get_singleton();
	if (p_two_phase) {
		if (!shadow) {
			// It needs a pyramid of the depth this frame is about to draw, and one view that asks for it.
			if (p_views.size() != 1 || !p_views[0].use_occlusion || p_render_buffers.is_null() || virtual_geometry == nullptr || !virtual_geometry->can_build_current_depth_pyramid(p_render_buffers)) {
				return false;
			}
		}
		for (const MultiMeshDraw &mm : p_multimeshes) {
			if (mm.id == UINT32_MAX) {
				return false;
			}
		}
	}
	RD *rd = RD::get_singleton();

	// Regions: a run's commands are the streaks of its drawn elements, at most as many as it has elements. The two-phase cull
	// has a second set of them for what phase 2 draws.
	uint32_t total_items = 0;
	for (const Run &run : p_runs) {
		total_items += run.item_count;
	}
	const uint32_t phases = p_two_phase ? 2 : 1;
	const uint32_t run_count = p_runs.size();
	uint32_t region_cursor = 0;
	LocalVector<RunGPU> gpu_runs;
	gpu_runs.resize(run_count);
	r_result.draws.reserve(run_count + p_multimeshes.size());
	if (p_two_phase) {
		r_result.draws_2.reserve(run_count + p_multimeshes.size());
		r_result.draws_all.reserve(run_count + p_multimeshes.size());
	}
	for (uint32_t r = 0; r < run_count; r++) {
		const Run &run = p_runs[r];
		RunGPU &g = gpu_runs[r];
		g.index_count = run.index_count;
		g.region_offset = region_cursor;
		g.count_slot = r;
		g.view_index = run.view_index;
		g.item_count = run.item_count;
		g.pad[0] = g.pad[1] = g.pad[2] = 0;

		Draw d;
		d.command_offset = region_cursor * COMMAND_STRIDE;
		d.count_offset = r * sizeof(uint32_t);
		d.max_draw_count = run.item_count;
		r_result.draw_for_element[run.list_index] = r_result.draws.size();
		r_result.draws.push_back(d);
		if (p_two_phase) {
			Draw d2 = d;
			d2.command_offset = (total_items + region_cursor) * COMMAND_STRIDE;
			d2.count_offset = (run_count + r) * sizeof(uint32_t);
			r_result.draws_2.push_back(d2);
			r_result.draws_all.push_back(Draw());
		}
		region_cursor += run.item_count;
	}
	// A MultiMesh's draw is one command at the end; the two-phase cull has three of them: phase 1's, phase 2's and both.
	const uint32_t single_base = total_items * phases;
	const uint32_t commands_per_single = p_two_phase ? 3 : 1;
	LocalVector<uint32_t> single_commands;
	single_commands.resize(p_multimeshes.size() * commands_per_single * 5);
	for (uint32_t m = 0; m < p_multimeshes.size(); m++) {
		const MultiMeshDraw &mm = p_multimeshes[m];
		for (uint32_t c = 0; c < commands_per_single; c++) {
			const uint32_t at = (m * commands_per_single + c) * 5;
			single_commands[at + 0] = mm.index_count;
			single_commands[at + 1] = 0; // The instance count: the cull counts the survivors into it.
			single_commands[at + 2] = 0;
			single_commands[at + 3] = 0;
			single_commands[at + 4] = 0;
		}

		Draw d;
		d.command_offset = (single_base + m * commands_per_single) * COMMAND_STRIDE;
		d.single = true;
		r_result.draw_for_element[mm.list_index] = r_result.draws.size();
		r_result.draws.push_back(d);
		if (p_two_phase) {
			Draw d2 = d;
			d2.command_offset += COMMAND_STRIDE;
			r_result.draws_2.push_back(d2);
			Draw all = d;
			all.command_offset += 2 * COMMAND_STRIDE;
			r_result.draws_all.push_back(all);
		}
	}
	const uint32_t total_commands = single_base + p_multimeshes.size() * commands_per_single;

	_grow(buffer.item_buffer, buffer.item_buffer_capacity, total_items, sizeof(ItemGPU), false);
	_grow(buffer.visible_buffer, buffer.visible_buffer_capacity, total_items * 2, sizeof(uint32_t), false);
	_grow(buffer.run_buffer, buffer.run_buffer_capacity, run_count, sizeof(RunGPU), false);
	_grow(buffer.command_buffer, buffer.command_buffer_capacity, total_commands, COMMAND_STRIDE, true);
	_grow(buffer.count_buffer, buffer.count_buffer_capacity, run_count * phases, sizeof(uint32_t), true);
	_grow(buffer.view_buffer, buffer.view_buffer_capacity, p_views.size(), sizeof(ViewGPU), false);
	for (uint32_t d = 0; d < r_result.draws.size(); d++) {
		r_result.draws[d].command_buffer = buffer.command_buffer;
		r_result.draws[d].count_buffer = buffer.count_buffer;
		if (p_two_phase) {
			r_result.draws_2[d].command_buffer = buffer.command_buffer;
			r_result.draws_2[d].count_buffer = buffer.count_buffer;
			r_result.draws_all[d].command_buffer = buffer.command_buffer;
			r_result.draws_all[d].count_buffer = buffer.count_buffer;
		}
	}

	// The views. Only those that ask for it are tested against a depth pyramid, and only if there is a usable one.
	LocalVector<ViewGPU> gpu_views;
	gpu_views.resize(p_views.size());
	RID hzb_texture;
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	for (uint32_t vi = 0; vi < p_views.size(); vi++) {
		const View &view = p_views[vi];
		ViewGPU &v = gpu_views[vi];
		memset(&v, 0, sizeof(ViewGPU));
		if (view.use_occlusion && view.own_depth) {
			// A shadow map: tested in phase 2 against the pyramid of its own depth, seen through its own matrix.
			Size2i size;
			uint32_t mips = 1;
			shadow_pyramid_dimensions(view.depth_size, size, mips);
			for (int c = 0; c < 4; c++) {
				for (int r = 0; r < 4; r++) {
					v.viewproj[c * 4 + r] = view.view_projection.columns[c][r];
				}
			}
			memcpy(v.prev_viewproj, v.viewproj, sizeof(v.viewproj));
			v.hzb[0] = p_two_phase ? 1.0f : 0.0f;
			v.hzb[1] = mips;
			v.hzb[2] = size.x;
			v.hzb[3] = size.y;
		} else if (view.use_occlusion && p_render_buffers.is_valid() && virtual_geometry) {
			uint32_t mips = 1;
			Size2i size;
			bool usable = false;
			for (int c = 0; c < 4; c++) {
				for (int r = 0; r < 4; r++) {
					v.viewproj[c * 4 + r] = p_view_projection.columns[c][r];
				}
			}
			if (p_two_phase) {
				// Phase 2's pyramid is built from this frame's depth, seen through this frame's matrix: nothing moved.
				pyramid_dimensions(p_render_buffers->get_internal_size(), size, mips);
				memcpy(v.prev_viewproj, v.viewproj, sizeof(v.viewproj));
				usable = true;
			} else if (p_depth == DEPTH_THIS_FRAME) {
				if (current_pyramid.frame == frame && current_pyramid.render_buffers == p_render_buffers->get_instance_id() && current_pyramid.texture.is_valid()) {
					hzb_texture = current_pyramid.texture;
					mips = current_pyramid.mips;
					size = current_pyramid.size;
					memcpy(v.prev_viewproj, v.viewproj, sizeof(v.viewproj));
					usable = true;
				}
			} else {
				hzb_texture = virtual_geometry->build_depth_pyramid(p_render_buffers, p_view_projection, v.prev_viewproj, mips, size);
				usable = hzb_texture.is_valid();
				if (print_statistics && OS::get_singleton()->get_environment("GODOT_GPU_DRIVEN_STATS") == "every") {
					print_line(vformat("GPU driven pyramid: frame %d valid %d mips %d size %dx%d", (int)frame, (int)hzb_texture.is_valid(), (int)mips, size.x, size.y));
				}
			}
			v.hzb[0] = usable ? 1.0f : 0.0f;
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
		v.camera_near[3] = view.z_near;
		v.params[0] = view.min_pixels;
		v.params[1] = view.pixel_scale;
		v.params[2] = view.orthogonal ? 1.0f : 0.0f;
		v.params[3] = view.depth_margin;
	}

	// What was visible the last time, for the two-phase cull.
	RID items_visibility = dummy_buffer;
	Visibility *vis = nullptr;
	uint64_t visibility_key = 0;
	auto prepare_visibility = [&](Visibility &p_vis, uint32_t p_ids_needed, uint32_t p_first_multimesh, uint32_t p_multimesh_count) {
		if (p_ids_needed > p_vis.item_capacity || p_vis.items.is_null()) {
			const uint32_t capacity = MAX(MAX(p_ids_needed, p_vis.item_capacity * 2), 1024u);
			RID grown = rd->storage_buffer_create(capacity * sizeof(uint32_t));
			rd->buffer_clear(grown, 0, capacity * sizeof(uint32_t));
			if (p_vis.items.is_valid()) {
				rd->buffer_copy(p_vis.items, grown, 0, 0, p_vis.item_capacity * sizeof(uint32_t));
				rd->free_rid(p_vis.items);
			}
			p_vis.items = grown;
			p_vis.item_capacity = capacity;
		}
		for (uint32_t m = p_first_multimesh; m < p_first_multimesh + p_multimesh_count; m++) {
			const MultiMeshDraw &mm = p_multimeshes[m];
			Visibility::MultiMeshBits &bits = p_vis.multimeshes[mm.id];
			if (bits.buffer.is_null() || bits.count < mm.instance_count) {
				if (bits.buffer.is_valid()) {
					rd->free_rid(bits.buffer);
				}
				bits.count = mm.instance_count;
				bits.buffer = rd->storage_buffer_create(bits.count * sizeof(uint32_t));
				rd->buffer_clear(bits.buffer, 0, bits.count * sizeof(uint32_t));
			}
			bits.frame = frame;
		}
	};
	LocalVector<uint32_t> shadow_item_begin;
	LocalVector<uint32_t> shadow_item_count;
	if (shadow) {
		for (const ShadowPass &pass : *p_shadow_passes) {
			uint32_t begin = 0;
			uint32_t count = 0;
			uint32_t ids_needed = 0;
			if (pass.run_count > 0) {
				begin = gpu_runs[pass.first_run].region_offset;
			}
			for (uint32_t r = pass.first_run; r < pass.first_run + pass.run_count; r++) {
				count += p_runs[r].item_count;
				for (uint32_t k = 0; k < p_runs[r].item_count; k++) {
					ids_needed = MAX(ids_needed, p_ids[p_runs[r].list_index + k] + 1);
				}
			}
			shadow_item_begin.push_back(begin);
			shadow_item_count.push_back(count);
			if (p_two_phase && pass.two_phase) {
				prepare_visibility(_get_visibility(pass.key), ids_needed, pass.first_multimesh, pass.multimesh_count);
			}
		}
	} else if (p_two_phase) {
		visibility_key = p_render_buffers->get_instance_id();
		vis = &_get_visibility(visibility_key);
		uint32_t ids_needed = 0;
		for (const Run &run : p_runs) {
			for (uint32_t k = 0; k < run.item_count; k++) {
				ids_needed = MAX(ids_needed, p_ids[run.list_index + k] + 1);
			}
		}
		prepare_visibility(*vis, ids_needed, 0, p_multimeshes.size());
		items_visibility = vis->items;
	}

	LocalVector<ItemGPU> gpu_items;
	gpu_items.resize(total_items);
	uint32_t item_cursor = 0;
	for (uint32_t r = 0; r < run_count; r++) {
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
			g.id = p_two_phase ? p_ids[run.list_index + k] : 0;
			g.pad[0] = g.pad[1] = g.pad[2] = 0;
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
	if (run_count > 0) {
		rd->buffer_clear(buffer.count_buffer, 0, run_count * phases * sizeof(uint32_t));
	}
	rd->buffer_clear(buffer.stats_buffer, 0, (8 + 2 * STATS_VIEWS) * sizeof(uint32_t));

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
		const RD::Uniform u_packed(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, packed.buffer);
		const RID transforms_set = cache->get_cache(p_transforms_shader, p_transforms_set, u_packed);
		r_result.draws[r_result.draw_for_element[mm.list_index]].transforms_set = transforms_set;
		if (p_two_phase) {
			r_result.draws_2[r_result.draw_for_element[mm.list_index]].transforms_set = transforms_set;
			r_result.draws_all[r_result.draw_for_element[mm.list_index]].transforms_set = transforms_set;
		}
	}

	Buffers::Pending &pending = buffer.pending;
	pending.active = p_two_phase;
	pending.render_buffers = p_render_buffers.is_valid() ? p_render_buffers->get_instance_id() : ObjectID();
	pending.visibility_key = visibility_key;
	pending.run_count = run_count;
	pending.item_count = total_items;
	pending.region_offset_2 = total_items;
	pending.single_base = single_base;
	pending.commands_per_single = commands_per_single;
	pending.multimeshes = p_multimeshes;
	pending.items_visibility = items_visibility;
	pending.stats_runs = run_count;
	pending.stats_multimeshes = p_multimeshes.size();
	pending.shadow_passes.clear();
	if (shadow) {
		pending.shadow_passes = *p_shadow_passes;
		pending.shadow_item_begin = shadow_item_begin;
		pending.shadow_item_count = shadow_item_count;
	}

	if (hzb_texture.is_null()) {
		hzb_texture = TextureStorage::get_singleton()->texture_rd_get_default(TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
	}
	if (shadow) {
		// Phase 1 of each map that has one; the rest of its casters wait for the pyramid, in shadow_cull_finish().
		for (uint32_t i = 0; i < p_shadow_passes->size(); i++) {
			const ShadowPass &pass = (*p_shadow_passes)[i];
			if (pass.two_phase) {
				Visibility *pass_vis = visibility.getptr(pass.key);
				_dispatch(p_context, 1, hzb_texture, shadow_item_begin[i], shadow_item_count[i], pass.first_multimesh, pass.multimesh_count, pass_vis->items, pass_vis);
			} else if (pass.multimesh_count > 0) {
				_dispatch(p_context, 0, hzb_texture, 0, 0, pass.first_multimesh, pass.multimesh_count, dummy_buffer, nullptr);
			}
		}
	} else {
		_dispatch(p_context, p_two_phase ? 1 : 0, hzb_texture, 0, total_items, 0, p_multimeshes.size(), items_visibility, vis);
	}
	if (!p_two_phase) {
		_stats_request(p_context);
	}
	return true;
}

void GpuDrivenRD::_dispatch(Context p_context, uint32_t p_phase, RID p_hzb_texture, uint32_t p_item_begin, uint32_t p_item_count, uint32_t p_multimesh_begin, uint32_t p_multimesh_count, RID p_items_visibility, Visibility *p_visibility) {
	_ensure_shaders();
	Buffers &buffer = buffers[p_context];
	const Buffers::Pending &pending = buffer.pending;
	RD *rd = RD::get_singleton();
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	const uint32_t fault = (shadow_fault && p_context == CONTEXT_SHADOW) ? 1 : 0;

	// Nearest, but with the mips: a sampler without them reads level 0 whatever the shader asks for.
	RID hzb_sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);

	RD::Uniform u_views(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, buffer.view_buffer);
	RD::Uniform u_counts(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, buffer.count_buffer);
	RD::Uniform u_commands(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, buffer.command_buffer);
	RD::Uniform u_stats(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, buffer.stats_buffer);
	RD::Uniform u_hzb(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 4, Vector<RID>({ hzb_sampler, p_hzb_texture }));
	RD::Uniform u_items(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, buffer.item_buffer);
	RD::Uniform u_runs(RD::UNIFORM_TYPE_STORAGE_BUFFER, 6, buffer.run_buffer);
	RD::Uniform u_visible(RD::UNIFORM_TYPE_STORAGE_BUFFER, 7, buffer.visible_buffer);
	RD::Uniform u_visibility(RD::UNIFORM_TYPE_STORAGE_BUFFER, 8, p_items_visibility);

	RD::ComputeListID list = rd->compute_list_begin();
	if (p_item_count > 0) {
		ElementsPushConstant pc;
		pc.item_count = p_item_count;
		pc.phase = p_phase;
		pc.region_offset_2 = pending.region_offset_2;
		pc.count_offset_2 = pending.run_count;
		pc.item_begin = p_item_begin;
		pc.fault = fault;
		pc.pad[0] = pc.pad[1] = 0;

		rd->compute_list_bind_compute_pipeline(list, test_pipeline);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader.version_get_shader(shader_version, 0), 0, u_views, u_counts, u_commands, u_stats, u_hzb, u_items, u_runs, u_visible, u_visibility), 0);
		rd->compute_list_set_push_constant(list, &pc, sizeof(ElementsPushConstant));
		rd->compute_list_dispatch_threads(list, pc.item_count, 1, 1);
		rd->compute_list_add_barrier(list);

		rd->compute_list_bind_compute_pipeline(list, build_pipeline);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader.version_get_shader(shader_version, 1), 0, u_views, u_counts, u_commands, u_stats, u_hzb, u_items, u_runs, u_visible, u_visibility), 0);
		rd->compute_list_set_push_constant(list, &pc, sizeof(ElementsPushConstant));
		rd->compute_list_dispatch_threads(list, pc.item_count, 1, 1);
	}
	if (p_multimesh_count > 0) {
		RID shader_rid = shader.version_get_shader(shader_version, 2);
		rd->compute_list_bind_compute_pipeline(list, multimesh_pipeline);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader_rid, 0, u_views, u_counts, u_commands, u_stats, u_hzb), 0);
		for (uint32_t m = p_multimesh_begin; m < p_multimesh_begin + p_multimesh_count; m++) {
			const MultiMeshDraw &mm = pending.multimeshes[m];
			RD::Uniform u_source(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, mm.buffer);
			RD::Uniform u_destination(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, buffer.packed[m].buffer);
			RID bits = dummy_buffer;
			if (p_visibility != nullptr) {
				const Visibility::MultiMeshBits *b = p_visibility->multimeshes.getptr(mm.id);
				if (b != nullptr) {
					bits = b->buffer;
				}
			}
			RD::Uniform u_bits(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, bits);
			rd->compute_list_bind_uniform_set(list, cache->get_cache(shader_rid, 1, u_source, u_destination, u_bits), 1);

			MultiMeshPushConstant pc;
			_make_multimesh_push(mm, pending.single_base + m * pending.commands_per_single, p_phase, pc);
			pc.fault = fault;
			rd->compute_list_set_push_constant(list, &pc, sizeof(MultiMeshPushConstant));
			rd->compute_list_dispatch_threads(list, mm.instance_count, 1, 1);
		}
	}
	rd->compute_list_end();
}

void GpuDrivenRD::_stats_request(Context p_context) {
	if (print_statistics) {
		const Buffers &buffer = buffers[p_context];
		RD::get_singleton()->buffer_get_data_async(buffer.stats_buffer, callable_mp_static(&GpuDrivenRD::_stats_readback_done).bind((int64_t)p_context, (int64_t)buffer.pending.stats_runs, (int64_t)buffer.pending.item_count, (int64_t)buffer.pending.stats_multimeshes), 0, 8 * sizeof(uint32_t));
	}
}

void GpuDrivenRD::cull_finish(Context p_context, const Ref<RenderSceneBuffersRD> &p_render_buffers) {
	Buffers &buffer = buffers[p_context];
	if (!buffer.pending.active) {
		return;
	}
	buffer.pending.active = false;
	ERR_FAIL_COND(p_render_buffers.is_null() || buffer.pending.render_buffers != p_render_buffers->get_instance_id());
	VirtualGeometryRD *virtual_geometry = VirtualGeometryRD::get_singleton();
	ERR_FAIL_NULL(virtual_geometry);

	// The pyramid of what phase 1 drew, for phase 2 to test against.
	uint32_t mips = 1;
	Size2i size;
	RID pyramid = virtual_geometry->build_current_depth_pyramid(p_render_buffers, mips, size);
	current_pyramid.frame = RSG::rasterizer->get_frame_number();
	current_pyramid.render_buffers = p_render_buffers->get_instance_id();
	current_pyramid.texture = pyramid;
	current_pyramid.mips = mips;
	current_pyramid.size = size;
	if (pyramid.is_null()) {
		// Phase 2 then has nothing to test against and draws everything phase 1 did not that the frustum lets through.
		pyramid = TextureStorage::get_singleton()->texture_rd_get_default(TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
	}
	Visibility *vis = visibility.getptr(buffer.pending.visibility_key);
	_dispatch(p_context, 2, pyramid, 0, buffer.pending.item_count, 0, buffer.pending.multimeshes.size(), buffer.pending.items_visibility, vis);
	_stats_request(p_context);
}

void GpuDrivenRD::shadow_cull_finish() {
	Buffers &buffer = buffers[CONTEXT_SHADOW];
	if (!buffer.pending.active) {
		return;
	}
	buffer.pending.active = false;
	_ensure_shaders();
	RD *rd = RD::get_singleton();
	const LocalVector<ShadowPass> &passes = buffer.pending.shadow_passes;
	RID black = TextureStorage::get_singleton()->texture_rd_get_default(TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
	RID sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	RID hzb_shader_rid = hzb_shader.version_get_shader(hzb_shader_version, 0);

	// A pyramid of each map as phase 1 drew it, all the levels of every pyramid between two barriers.
	LocalVector<RID> pyramid_texture;
	pyramid_texture.resize(passes.size());
	LocalVector<uint32_t> pyramid_slot;
	pyramid_slot.resize(passes.size());
	uint32_t slots = 0;
	uint32_t max_mips = 0;
	for (uint32_t i = 0; i < passes.size(); i++) {
		pyramid_texture[i] = RID();
		pyramid_slot[i] = UINT32_MAX;
		if (!passes[i].two_phase) {
			continue;
		}
		Size2i size;
		uint32_t mips = 1;
		shadow_pyramid_dimensions(passes[i].rect.size, size, mips);
		if (shadow_pyramids.size() <= slots) {
			shadow_pyramids.resize(slots + 1);
		}
		ShadowPyramid &sp = shadow_pyramids[slots];
		if (sp.texture.is_null() || sp.size != size || sp.mips.size() != mips) {
			if (sp.texture.is_valid()) {
				rd->free_rid(sp.texture);
			}
			RD::TextureFormat tf;
			tf.format = RD::DATA_FORMAT_R32_SFLOAT;
			tf.width = size.x;
			tf.height = size.y;
			tf.mipmaps = mips;
			tf.texture_type = RD::TEXTURE_TYPE_2D;
			tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT;
			sp.texture = rd->texture_create(tf, RD::TextureView());
			sp.size = size;
			sp.mips.clear();
			for (uint32_t m = 0; m < mips; m++) {
				sp.mips.push_back(rd->texture_create_shared_from_slice(RD::TextureView(), sp.texture, 0, m, 1, RD::TEXTURE_SLICE_2D));
			}
		}
		pyramid_texture[i] = sp.texture;
		pyramid_slot[i] = slots++;
		max_mips = MAX(max_mips, mips);
	}
	if (slots > 0) {
		rd->draw_command_begin_label("GPU Driven Shadow Pyramids");
		RD::ComputeListID list = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(list, hzb_pipeline);
		for (uint32_t m = 0; m < max_mips; m++) {
			for (uint32_t i = 0; i < passes.size(); i++) {
				if (pyramid_slot[i] == UINT32_MAX) {
					continue;
				}
				const ShadowPyramid &sp = shadow_pyramids[pyramid_slot[i]];
				if (m >= sp.mips.size()) {
					continue;
				}
				const Size2i dest_size = Size2i(MAX(sp.size.x >> m, 1), MAX(sp.size.y >> m, 1));
				const Size2i source_size = m == 0 ? passes[i].rect.size : Size2i(MAX(sp.size.x >> (m - 1), 1), MAX(sp.size.y >> (m - 1), 1));
				RID source = m == 0 ? passes[i].depth_texture : sp.mips[m - 1];
				RD::Uniform u_source(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ sampler, source }));
				RD::Uniform u_dest(RD::UNIFORM_TYPE_IMAGE, 0, sp.mips[m]);
				rd->compute_list_bind_uniform_set(list, cache->get_cache(hzb_shader_rid, 0, u_source), 0);
				rd->compute_list_bind_uniform_set(list, cache->get_cache(hzb_shader_rid, 1, u_dest), 1);

				HzbPushConstant pc;
				pc.dest_size[0] = dest_size.x;
				pc.dest_size[1] = dest_size.y;
				pc.source_size[0] = source_size.x;
				pc.source_size[1] = source_size.y;
				pc.source_offset[0] = m == 0 ? passes[i].rect.position.x : 0;
				pc.source_offset[1] = m == 0 ? passes[i].rect.position.y : 0;
				pc.copy = m == 0 ? 1 : 0;
				pc.pad = 0;
				rd->compute_list_set_push_constant(list, &pc, sizeof(HzbPushConstant));
				rd->compute_list_dispatch_threads(list, dest_size.x, dest_size.y, 1);
			}
			rd->compute_list_add_barrier(list);
		}
		rd->compute_list_end();
		rd->draw_command_end_label();
	}

	// Phase 2 of each of them: what the pyramid does not hide, and was not drawn already.
	for (uint32_t i = 0; i < passes.size(); i++) {
		const ShadowPass &pass = passes[i];
		if (!pass.two_phase) {
			continue;
		}
		Visibility *pass_vis = visibility.getptr(pass.key);
		_dispatch(CONTEXT_SHADOW, 2, pyramid_texture[i].is_valid() ? pyramid_texture[i] : black, buffer.pending.shadow_item_begin[i], buffer.pending.shadow_item_count[i], pass.first_multimesh, pass.multimesh_count, pass_vis->items, pass_vis);
	}
	_stats_request(CONTEXT_SHADOW);

	// What the pyramids hid, for the next frames to decide by.
	ShadowFeedback feedback;
	for (const ShadowPass &pass : passes) {
		if (pass.two_phase && pass.view_index < STATS_VIEWS) {
			feedback.keys.push_back(pass.key);
			feedback.views.push_back(pass.view_index);
		}
	}
	if (!feedback.keys.is_empty()) {
		shadow_feedback.push_back(feedback);
		rd->buffer_get_data_async(buffer.stats_buffer, callable_mp_static(&GpuDrivenRD::_shadow_feedback_done), 8 * sizeof(uint32_t), 2 * STATS_VIEWS * sizeof(uint32_t));
	}
}
