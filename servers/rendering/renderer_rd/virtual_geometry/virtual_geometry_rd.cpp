/**************************************************************************/
/*  virtual_geometry_rd.cpp                                               */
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

#include "virtual_geometry_rd.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"

#include <float.h>

using namespace RendererRD;

VirtualGeometryRD *VirtualGeometryRD::singleton = nullptr;

VirtualGeometryRD::VirtualGeometryRD() {
	singleton = this;

	Vector<String> shader_modes;
	shader_modes.push_back("");
	shader.initialize(shader_modes);
	// Only a device that can read a draw count from a buffer runs these, so a web export never bakes them.
	shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_DRAW_INDIRECT_COUNT);
	shader_version = shader.version_create();
	pipeline = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, 0));

	{
		Vector<String> hzb_modes;
		hzb_modes.push_back("");
		hzb_shader.initialize(hzb_modes);
		hzb_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_DRAW_INDIRECT_COUNT);
		hzb_shader_version = hzb_shader.version_create();
		hzb_pipeline = RD::get_singleton()->compute_pipeline_create(hzb_shader.version_get_shader(hzb_shader_version, 0));
	}

	{
		Vector<String> debug_modes;
		debug_modes.push_back("");
		debug_shader.initialize(debug_modes);
		debug_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_DRAW_INDIRECT_COUNT);
		debug_shader_version = debug_shader.version_create();

		RD::PipelineRasterizationState rs;
		rs.cull_mode = RD::POLYGON_CULL_DISABLED;
		RD::PipelineDepthStencilState ds;
		ds.enable_depth_test = true;
		ds.enable_depth_write = true;
		ds.depth_compare_operator = RD::COMPARE_OP_GREATER_OR_EQUAL;
		debug_pipeline.setup(debug_shader.version_get_shader(debug_shader_version, 0), RD::RENDER_PRIMITIVE_TRIANGLES, rs, RD::PipelineMultisampleState(), ds, RD::PipelineColorBlendState::create_disabled(1), 0);
	}

	max_clusters_per_instance = MAX(1, (int)GLOBAL_GET("rendering/virtual_geometry/max_clusters_per_instance"));
	max_clusters_per_shadow_view = MAX(1, (int)GLOBAL_GET("rendering/virtual_geometry/max_clusters_per_shadow_view"));
	max_visible_indices = (uint32_t)MIN((int64_t)MAX(1000, (int)GLOBAL_GET("rendering/virtual_geometry/max_visible_triangles")) * 3, (int64_t)UINT32_MAX / 2);
	print_statistics = OS::get_singleton()->has_environment("GODOT_VG_STATS");
	use_hierarchy = GLOBAL_GET("rendering/virtual_geometry/use_hierarchy") && !OS::get_singleton()->has_environment("GODOT_VG_FLAT");
	occlusion_enabled = !OS::get_singleton()->has_environment("GODOT_VG_NO_HZB");

	for (int i = 0; i < CONTEXT_MAX; i++) {
		buffers[i].stats_buffer = RD::get_singleton()->storage_buffer_create(STATS_WORDS * sizeof(uint32_t));
		buffers[i].dummy_buffer = RD::get_singleton()->storage_buffer_create(4 * sizeof(uint32_t));
	}
}

VirtualGeometryRD::~VirtualGeometryRD() {
	for (int i = 0; i < CONTEXT_MAX; i++) {
		const Buffers &b = buffers[i];
		if (b.index_array.is_valid()) {
			RD::get_singleton()->free_rid(b.index_array);
		}
		for (const RID &rid : { b.view_buffer, b.stats_buffer, b.instance_buffer, b.command_buffer, b.count_buffer, b.work_buffer, b.args_buffer, b.dummy_buffer, b.index_buffer }) {
			if (rid.is_valid()) {
				RD::get_singleton()->free_rid(rid);
			}
		}
	}
	shader.version_free(shader_version);
	debug_pipeline.clear();
	hzb_shader.version_free(hzb_shader_version);
	debug_shader.version_free(debug_shader_version);
	singleton = nullptr;
}

void VirtualGeometryRD::free_surface_data(void *p_data) {
	SurfaceGPU *s = static_cast<SurfaceGPU *>(p_data);
	if (!s) {
		return;
	}
	RD *rd = RD::get_singleton();
	if (rd) {
		if (s->payload.is_valid()) {
			rd->free_rid(s->payload);
		}
		if (s->clusters.is_valid()) {
			rd->free_rid(s->clusters);
		}
		if (s->tasks.is_valid()) {
			rd->free_rid(s->tasks);
		}
	}
	memdelete(s);
}

VirtualGeometryRD::SurfaceGPU *VirtualGeometryRD::_get_surface(void *p_surface) {
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	void *&gpu_slot = mesh_storage->mesh_surface_get_virtual_geometry_gpu(p_surface);
	if (gpu_slot) {
		SurfaceGPU *existing = static_cast<SurfaceGPU *>(gpu_slot);
		return existing->valid ? existing : nullptr;
	}
	const Vector<uint8_t> &blob = mesh_storage->mesh_surface_get_virtual_geometry_data(p_surface);
	if (blob.is_empty()) {
		return nullptr;
	}

	// First use: upload. A DAG that does not fit the surface is kept as an invalid marker, so it is not parsed again.
	SurfaceGPU *gpu = memnew(SurfaceGPU);
	gpu_slot = gpu;

	VirtualGeometry::View view;
	if (!VirtualGeometry::parse(blob, view) || !view.is_valid()) {
		WARN_PRINT_ONCE("Virtual geometry data on a mesh surface is not valid; it is drawn as an ordinary mesh.");
		return nullptr;
	}
	if (view.header.source_vertex_count != mesh_storage->mesh_surface_get_vertex_count(p_surface) || mesh_storage->mesh_surface_get_primitive_type(p_surface) != RSE::PRIMITIVE_TRIANGLES) {
		WARN_PRINT_ONCE("Virtual geometry data does not match its mesh surface (the surface changed after it was built); it is drawn as an ordinary mesh.");
		return nullptr;
	}

	RD *rd = RD::get_singleton();
	gpu->cluster_count = view.header.cluster_count;
	gpu->leaf_cluster_count = view.header.leaf_cluster_count;
	gpu->level_count = view.header.level_count;
	gpu->source_triangle_count = view.header.source_triangle_count;
	{
		bool ordered = true;
		for (uint32_t i = 0; i < view.header.cluster_count; i++) {
			const VirtualGeometry::Cluster &c = view.clusters[i];
			gpu->radius = MAX(gpu->radius, Vector3(c.bounds_center[0], c.bounds_center[1], c.bounds_center[2]).length() + c.bounds_radius);
			gpu->radius = MAX(gpu->radius, Vector3(c.lod_center[0], c.lod_center[1], c.lod_center[2]).length() + c.lod_radius);
			if (c.parent_error < FLT_MAX) {
				gpu->radius = MAX(gpu->radius, Vector3(c.parent_center[0], c.parent_center[1], c.parent_center[2]).length() + c.parent_radius);
			}

			const uint32_t level = c.get_level();
			if (level + 1 < gpu->levels.size()) {
				ordered = false;
				break;
			}
			if (level > view.header.level_count) {
				ordered = false;
				break;
			}
			while (level >= gpu->levels.size()) {
				SurfaceGPU::LevelRange fresh;
				fresh.first = i;
				fresh.min_self_error = FLT_MAX;
				gpu->levels.push_back(fresh);
			}
			SurfaceGPU::LevelRange &range = gpu->levels[level];
			range.count++;
			range.min_self_error = MIN(range.min_self_error, c.self_error);
			range.max_parent_error = MAX(range.max_parent_error, c.parent_error);
		}
		if (!ordered) {
			// Not what the builder writes; test every cluster.
			gpu->levels.clear();
		}
	}
	gpu->clusters = rd->storage_buffer_create(view.header.cluster_count * sizeof(VirtualGeometry::Cluster), Span<uint8_t>((const uint8_t *)view.clusters, view.header.cluster_count * sizeof(VirtualGeometry::Cluster)));
	gpu->payload = rd->storage_buffer_create(MAX(view.header.payload_words, 1u) * sizeof(uint32_t), view.header.payload_words ? Span<uint8_t>((const uint8_t *)view.payload, view.header.payload_words * sizeof(uint32_t)) : Span<uint8_t>());
	gpu->task_count = view.header.task_count;
	if (view.header.task_count) {
		gpu->tasks = rd->storage_buffer_create(view.header.task_count * sizeof(VirtualGeometry::Task), Span<uint8_t>((const uint8_t *)view.tasks, view.header.task_count * sizeof(VirtualGeometry::Task)));
	} else {
		// A blob without tasks: the cull tests every cluster, as the fallback does.
		gpu->tasks = rd->storage_buffer_create(sizeof(VirtualGeometry::Task));
	}
	gpu->valid = true;
	return gpu;
}

bool VirtualGeometryRD::surface_is_usable(void *p_surface) {
	return _get_surface(p_surface) != nullptr;
}

void VirtualGeometryRD::_grow(RID &r_buffer, uint32_t &r_capacity, uint32_t p_needed, uint32_t p_element_size, bool p_indirect) {
	if (p_needed <= r_capacity && r_buffer.is_valid()) {
		return;
	}
	if (r_buffer.is_valid()) {
		RD::get_singleton()->free_rid(r_buffer);
	}
	r_capacity = MAX(p_needed, MAX(r_capacity * 2, 1024u));
	r_buffer = RD::get_singleton()->storage_buffer_create(r_capacity * p_element_size, Span<uint8_t>(), p_indirect ? RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT : 0);
}

void VirtualGeometryRD::_dispatch_depth_pyramid(RenderSceneBuffersRD *rb, const Size2i &size, const Size2i &pyramid, uint32_t mips) {
	static const StringName context = SNAME("virtual_geometry");
	static const StringName hzb_name = SNAME("hzb");

	RenderingDevice *rd = RD::get_singleton();
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	RID sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RID shader_rid = hzb_shader.version_get_shader(hzb_shader_version, 0);
	RID depth = rb->get_depth_texture();

	rd->draw_command_begin_label("Virtual Geometry Depth Pyramid");
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, hzb_pipeline);
	for (uint32_t m = 0; m < mips; m++) {
		const Size2i dest_size = Size2i(MAX(pyramid.x >> m, 1), MAX(pyramid.y >> m, 1));
		const Size2i source_size = m == 0 ? size : Size2i(MAX(pyramid.x >> (m - 1), 1), MAX(pyramid.y >> (m - 1), 1));
		RID source = m == 0 ? depth : rb->get_texture_slice(context, hzb_name, 0, m - 1, 1, 1);
		RID dest = rb->get_texture_slice(context, hzb_name, 0, m, 1, 1);

		RD::Uniform u_source(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ sampler, source }));
		RD::Uniform u_dest(RD::UNIFORM_TYPE_IMAGE, 0, dest);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader_rid, 0, u_source), 0);
		rd->compute_list_bind_uniform_set(list, cache->get_cache(shader_rid, 1, u_dest), 1);

		HZBPushConstant pc;
		pc.dest_size[0] = dest_size.x;
		pc.dest_size[1] = dest_size.y;
		pc.source_size[0] = source_size.x;
		pc.source_size[1] = source_size.y;
		pc.copy = m == 0 ? 1 : 0;
		pc.pad[0] = pc.pad[1] = pc.pad[2] = 0;
		rd->compute_list_set_push_constant(list, &pc, sizeof(HZBPushConstant));
		rd->compute_list_dispatch_threads(list, dest_size.x, dest_size.y, 1);
		rd->compute_list_add_barrier(list);
	}
	rd->compute_list_end();
	rd->draw_command_end_label();
}

RID VirtualGeometryRD::build_depth_pyramid(const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, float r_prev_viewproj[16], uint32_t &r_mips, Size2i &r_size) {
	static const StringName context = SNAME("virtual_geometry");
	static const StringName hzb_name = SNAME("hzb");

	RenderSceneBuffersRD *rb = p_render_buffers.ptr();
	const Size2i size = rb->get_internal_size();
	const uint64_t frame = RSG::rasterizer->get_frame_number();

	HZBState &state = hzb_states[rb->get_instance_id()];
	if (state.built_frame == frame) {
		// Built already this frame (and state.frame says so, which is why it would not look usable a second time).
		memcpy(r_prev_viewproj, state.built_prev_viewproj, sizeof(float) * 16);
		r_mips = state.built_mips;
		r_size = state.built_size;
		return state.built_texture;
	}
	// Usable when this viewport culled last frame at this size (so its depth buffer is that frame's), and the depth
	// buffer is a plain one (multisampled depth is only resolved when something else needs it).
	const bool usable = state.frame + 1 == frame && state.size == size && rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && rb->get_view_count() == 1 && size.x > 1 && size.y > 1;
	const bool had_texture = rb->has_texture(context, hzb_name);

	RID result;
	if (usable && had_texture) {
		memcpy(r_prev_viewproj, state.viewproj, sizeof(float) * 16);
		const Size2i pyramid = Size2i(Math::next_power_of_2((uint32_t)size.x), Math::next_power_of_2((uint32_t)size.y));
		r_size = pyramid;
		uint32_t mips = 1;
		while ((pyramid.x >> mips) > 0 || (pyramid.y >> mips) > 0) {
			mips++;
		}
		r_mips = mips;

		_dispatch_depth_pyramid(rb, size, pyramid, mips);
		result = rb->get_texture(context, hzb_name);
	} else if (!had_texture && size.x > 1 && size.y > 1) {
		const Size2i pyramid = Size2i(Math::next_power_of_2((uint32_t)size.x), Math::next_power_of_2((uint32_t)size.y));
		uint32_t mips = 1;
		while ((pyramid.x >> mips) > 0 || (pyramid.y >> mips) > 0) {
			mips++;
		}
		rb->create_texture(context, hzb_name, RD::DATA_FORMAT_R32_SFLOAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT, RD::TEXTURE_SAMPLES_1, pyramid, 1, mips);
	}

	state.built_frame = frame;
	state.built_texture = result;
	if (result.is_valid()) {
		memcpy(state.built_prev_viewproj, r_prev_viewproj, sizeof(float) * 16);
		state.built_mips = r_mips;
		state.built_size = r_size;
	}

	// Whatever happens, this frame's depth is what the next one finds.
	state.frame = frame;
	state.size = size;
	for (int i = 0; i < 4; i++) {
		for (int j = 0; j < 4; j++) {
			state.viewproj[i * 4 + j] = p_view_projection.columns[i][j];
		}
	}

	// Entries of viewports that went away stay small, but do not let them pile up.
	if (hzb_states.size() > 64) {
		LocalVector<ObjectID> stale;
		for (const KeyValue<ObjectID, HZBState> &kv : hzb_states) {
			if (kv.value.frame + 600 < frame) {
				stale.push_back(kv.key);
			}
		}
		for (const ObjectID &id : stale) {
			hzb_states.erase(id);
		}
	}
	return result;
}

bool VirtualGeometryRD::can_build_current_depth_pyramid(const Ref<RenderSceneBuffersRD> &p_render_buffers) const {
	const RenderSceneBuffersRD *rb = p_render_buffers.ptr();
	const Size2i size = rb->get_internal_size();
	return rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && rb->get_view_count() == 1 && size.x > 1 && size.y > 1;
}

RID VirtualGeometryRD::build_current_depth_pyramid(const Ref<RenderSceneBuffersRD> &p_render_buffers, uint32_t &r_mips, Size2i &r_size) {
	static const StringName context = SNAME("virtual_geometry");
	static const StringName hzb_name = SNAME("hzb");

	ERR_FAIL_COND_V(!can_build_current_depth_pyramid(p_render_buffers), RID());
	RenderSceneBuffersRD *rb = p_render_buffers.ptr();
	const Size2i size = rb->get_internal_size();
	const Size2i pyramid = Size2i(Math::next_power_of_2((uint32_t)size.x), Math::next_power_of_2((uint32_t)size.y));
	uint32_t mips = 1;
	while ((pyramid.x >> mips) > 0 || (pyramid.y >> mips) > 0) {
		mips++;
	}
	if (!rb->has_texture(context, hzb_name)) {
		rb->create_texture(context, hzb_name, RD::DATA_FORMAT_R32_SFLOAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT, RD::TEXTURE_SAMPLES_1, pyramid, 1, mips);
	}
	r_mips = mips;
	r_size = pyramid;
	_dispatch_depth_pyramid(rb, size, pyramid, mips);
	return rb->get_texture(context, hzb_name);
}

uint32_t VirtualGeometryRD::_region_capacity(Context p_context, const SurfaceGPU *p_surface, const CullInstance &p_instance, float p_max_scale, const View &p_view) const {
	// The most clusters a cut can hold is the number at the finest level.
	uint32_t capacity = MIN(p_surface->leaf_cluster_count, p_context == CONTEXT_SHADOW ? max_clusters_per_shadow_view : max_clusters_per_instance);
	if (p_context == CONTEXT_SHADOW) {
		// A shadow map sees an instance at the size it has there: clusters about a few texels across, so the cut holds
		// about the instance's area in texels over a constant. Most instances are small in most views, and a region
		// each at the full size would cost memory a frame's worth of shadow views cannot spare. Generous on purpose: a
		// cut that outgrows its region loses clusters (counted by the cull and warned about).
		const float radius = p_surface->radius * p_max_scale;
		const float distance = p_view.orthogonal ? 1.0f : MAX((p_instance.transform.origin - p_view.camera_position).length() - radius, p_view.near);
		const float diameter = 2.0f * radius * p_view.pixel_scale / distance / MAX(p_view.error_threshold, 0.1f);
		const float estimate = 256.0f + diameter * diameter * 0.25f;
		capacity = MIN(capacity, (uint32_t)MIN(estimate, 1.0e9f));
	}
	return MAX(capacity, 1u);
}

void VirtualGeometryRD::_cluster_range(const SurfaceGPU *p_surface, const CullInstance &p_instance, float p_max_scale, const View &p_view, uint32_t &r_first, uint32_t &r_count) {
	r_first = 0;
	r_count = p_surface->cluster_count;
	if (p_surface->levels.is_empty()) {
		return;
	}
	// How far the instance's clusters can be from the camera, and how much one unit of error is in pixels there.
	const float radius = p_surface->radius * p_max_scale;
	const float distance = (p_instance.transform.origin - p_view.camera_position).length();
	const float far_distance = distance + radius;
	const float near_distance = MAX(distance - radius, p_view.near);
	const float pixels = p_max_scale * p_view.pixel_scale;
	// A hair of room each way for the float differences between here and the shader.
	const float threshold = p_view.error_threshold;
	const float below = threshold * 1.002f;
	const float above = threshold * 0.998f;

	int first_level = -1;
	int last_level = -1;
	for (uint32_t l = 0; l < p_surface->levels.size(); l++) {
		const SurfaceGPU::LevelRange &level = p_surface->levels[l];
		// A cluster is drawn when its error is within the threshold (the least any of this level's can have, from the
		// farthest) and its parent's is not (the most any of them has, from the nearest).
		const float self_pixels = level.min_self_error * pixels / (p_view.orthogonal ? 1.0f : far_distance);
		const float parent_pixels = level.max_parent_error >= FLT_MAX ? FLT_MAX : level.max_parent_error * pixels / (p_view.orthogonal ? 1.0f : near_distance);
		if (self_pixels <= below && parent_pixels > above) {
			if (first_level < 0) {
				first_level = l;
			}
			last_level = l;
		}
	}
	if (first_level < 0) {
		r_count = 0;
		return;
	}
	r_first = p_surface->levels[first_level].first;
	r_count = p_surface->levels[last_level].first + p_surface->levels[last_level].count - r_first;
}

void VirtualGeometryRD::_stats_readback_done(const PackedByteArray &p_data, int64_t p_key, int64_t p_context, int64_t p_frame, int64_t p_instances) {
	if (!singleton || p_data.size() < (int64_t)(STATS_WORDS * sizeof(uint32_t)) || p_context < 0 || p_context >= CONTEXT_MAX) {
		return;
	}
	const uint32_t *st = reinterpret_cast<const uint32_t *>(p_data.ptr());
	StatsCounter &counter = singleton->viewport_stats[(uint64_t)p_key].counters[p_context];
	if (counter.frame != (uint64_t)p_frame) {
		counter.last = counter.accum;
		counter.accum = 0;
		counter.frame = p_frame;
	}
	counter.accum += st[2];
	{
		// The index buffer grows to what the cull asked for (and then some), for the frames to come.
		Buffers &b = singleton->buffers[p_context];
		if (st[4] > b.index_capacity / 2 || st[3] > 0) {
			uint64_t wanted = MAX((uint64_t)st[4] + (uint64_t)st[4] / 2, (uint64_t)b.index_capacity + (st[3] > 0 ? (uint64_t)b.index_capacity : 0));
			b.index_wanted = (uint32_t)MIN(wanted, (uint64_t)singleton->max_visible_indices);
		}
	}
	if (st[3] > 0) {
		WARN_PRINT_ONCE(vformat("Virtual geometry: %d clusters did not fit the buffer region of their instance or the transient index buffer and were not drawn (holes in the mesh for a few frames while the index buffer grows). If it persists raise rendering/virtual_geometry/%s or rendering/virtual_geometry/max_visible_triangles.", (int)st[3], p_context == CONTEXT_SHADOW ? "max_clusters_per_shadow_view" : "max_clusters_per_instance"));
	}
	if (singleton->print_statistics) {
		static uint32_t printed[CONTEXT_MAX] = {};
		if (++printed[p_context] % 120 == 0) {
			static const char *const names[CONTEXT_MAX] = { "", "shadow ", "motion " };
			print_line(vformat("VG %sstats: %d instances, %d clusters drawn, %d triangles drawn", names[p_context], (int)p_instances, (int)st[1], (int)st[2]));
			print_line(vformat("VG %scull work: %d tasks and clusters tested", names[p_context], (int)st[0]));
		}
	}

	// Entries of viewports that went away stay small, but do not let them pile up.
	if (singleton->viewport_stats.size() > 64) {
		LocalVector<uint64_t> stale;
		for (const KeyValue<uint64_t, ViewportStats> &kv : singleton->viewport_stats) {
			bool old = true;
			for (int i = 0; i < CONTEXT_MAX; i++) {
				old = old && kv.value.counters[i].frame + 600 < (uint64_t)p_frame;
			}
			if (old) {
				stale.push_back(kv.key);
			}
		}
		for (const uint64_t &key : stale) {
			singleton->viewport_stats.erase(key);
		}
	}
}

void VirtualGeometryRD::_ensure_index_buffer(Buffers &r_buffers) {
	// Room for 2 million triangles to begin with; the cull's report makes it bigger when a scene needs it.
	const uint32_t initial = 2000000u * 3u;
	const uint32_t wanted = MIN(MAX(r_buffers.index_wanted, initial), max_visible_indices);
	if (r_buffers.index_buffer.is_valid() && r_buffers.index_capacity >= wanted) {
		return;
	}
	RD *rd = RD::get_singleton();
	if (r_buffers.index_array.is_valid()) {
		rd->free_rid(r_buffers.index_array);
		r_buffers.index_array = RID();
	}
	if (r_buffers.index_buffer.is_valid()) {
		rd->free_rid(r_buffers.index_buffer);
	}
	// A whole number of clusters' worth, so a draw never reads past what the cull wrote.
	r_buffers.index_capacity = ((wanted + 383u) / 384u) * 384u;
	r_buffers.index_buffer = rd->index_buffer_create(r_buffers.index_capacity, RD::INDEX_BUFFER_FORMAT_UINT32, Span<uint8_t>(), false, RD::BUFFER_CREATION_AS_STORAGE_BIT);
	r_buffers.index_array = rd->index_array_create(r_buffers.index_buffer, 0, r_buffers.index_capacity);
}

uint64_t VirtualGeometryRD::get_triangles_drawn(Context p_context, uint64_t p_stats_key) const {
	const ViewportStats *stats = viewport_stats.getptr(p_stats_key);
	if (!stats) {
		return 0;
	}
	// The camera and the moving surfaces cull once a frame, so what has arrived of the latest frame is all of it. The
	// shadow views come in several batches, and the latest frame is only partly here: take the one before.
	const StatsCounter &counter = stats->counters[p_context];
	return p_context == CONTEXT_SHADOW ? counter.last : counter.accum;
}

void VirtualGeometryRD::cull(Context p_context, const LocalVector<View> &p_views, const LocalVector<CullInstance> &p_instances, uint32_t p_list_count, bool p_debug, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, uint64_t p_stats_key, Result &r_result) {
	r_result.draws.clear();
	r_result.draw_for_element.resize(p_list_count);
	for (uint32_t i = 0; i < p_list_count; i++) {
		r_result.draw_for_element[i] = -1;
	}
	if (p_instances.is_empty() || p_views.is_empty()) {
		return;
	}
	Buffers &buffer = buffers[p_context];

	struct Item {
		SurfaceGPU *surface;
		uint32_t instance;
	};
	LocalVector<Item> items;
	for (uint32_t i = 0; i < p_instances.size(); i++) {
		SurfaceGPU *s = _get_surface(p_instances[i].surface);
		if (s && p_instances[i].view_index < p_views.size()) {
			items.push_back({ s, i });
		}
	}
	if (items.is_empty()) {
		return;
	}
	// Instances of the same surface together: one dispatch each.
	struct ItemOrder {
		bool operator()(const Item &a, const Item &b) const { return a.surface != b.surface ? a.surface < b.surface : a.instance < b.instance; }
	};
	items.sort_custom<ItemOrder>();

	LocalVector<InstanceGPU> gpu_instances;
	gpu_instances.resize(items.size());
	uint32_t total_commands = 0;
	uint64_t tested = 0; // The clusters the instances test, against all they have.
	uint64_t possible = 0;
	for (uint32_t k = 0; k < items.size(); k++) {
		const CullInstance &ci = p_instances[items[k].instance];
		const SurfaceGPU *s = items[k].surface;
		InstanceGPU &g = gpu_instances[k];

		const Transform3D &t = ci.transform;
		g.xform[0] = t.basis.rows[0][0];
		g.xform[1] = t.basis.rows[0][1];
		g.xform[2] = t.basis.rows[0][2];
		g.xform[3] = t.origin.x;
		g.xform[4] = t.basis.rows[1][0];
		g.xform[5] = t.basis.rows[1][1];
		g.xform[6] = t.basis.rows[1][2];
		g.xform[7] = t.origin.y;
		g.xform[8] = t.basis.rows[2][0];
		g.xform[9] = t.basis.rows[2][1];
		g.xform[10] = t.basis.rows[2][2];
		g.xform[11] = t.origin.z;
		const Vector3 scale = t.basis.get_scale_abs();
		g.max_scale = MAX(scale.x, MAX(scale.y, scale.z));
		g.base_index = ci.base_index;
		g.region_offset = total_commands;
		// A draw's offset must be known on the CPU, so each instance owns a fixed-size region.
		_cluster_range(s, ci, g.max_scale, p_views[ci.view_index], g.cluster_first, g.cluster_count);
		// A cut holds no more clusters than the levels it can come from do.
		g.region_capacity = MAX(1u, MIN(_region_capacity(p_context, s, ci, g.max_scale, p_views[ci.view_index]), g.cluster_count));
		g.count_slot = k;
		g.view_index = ci.view_index;
		total_commands += g.region_capacity;
		tested += g.cluster_count;
		possible += s->cluster_count;

		Draw d;
		d.command_offset = g.region_offset * COMMAND_STRIDE;
		d.count_offset = k * sizeof(uint32_t);
		d.max_draw_count = g.region_capacity;
		d.cluster_count = s->cluster_count;
		d.surface = ci.surface;
		d.transform = ci.transform;
		d.clusters = s->clusters;
		d.level_count = s->level_count;
		r_result.draw_for_element[ci.list_index] = r_result.draws.size();
		r_result.draws.push_back(d);
	}

	// The dispatches. A surface's instances are handled in chunks small enough that a chunk's tasks fit the grid and the work
	// list; each chunk lists its passing tasks in a region of the work list of its own, so no chunk waits for another's.
	struct Iteration {
		uint32_t surface_first; // The surface's first item.
		uint32_t first; // The chunk's first item and its size.
		uint32_t count;
		uint32_t work_offset;
		uint32_t args_index;
	};
	LocalVector<Iteration> iterations;
	uint32_t work_total = 0;
	uint32_t args_total = 0;
	{
		const uint32_t max_work_groups = RD::get_singleton()->limit_get(RD::LIMIT_MAX_COMPUTE_WORKGROUP_COUNT_X);
		uint32_t group_start = 0;
		while (group_start < items.size()) {
			const SurfaceGPU *s = items[group_start].surface;
			uint32_t group_end = group_start;
			while (group_end < items.size() && items[group_end].surface == s) {
				group_end++;
			}
			const bool hierarchy = use_hierarchy && s->task_count > 0;
			// The grid of the first pass is (tasks / 64, instances) and the second is as long as the passing tasks.
			const uint32_t per_chunk = hierarchy ? MAX(1u, MIN(MIN(65535u, max_work_groups / s->task_count), 4194304u / s->task_count)) : 65535u;
			for (uint32_t first = group_start; first < group_end; first += per_chunk) {
				Iteration it;
				it.surface_first = group_start;
				it.first = first;
				it.count = MIN(group_end - first, per_chunk);
				it.work_offset = work_total;
				it.args_index = args_total;
				if (hierarchy) {
					work_total += it.count * s->task_count;
					args_total++;
				}
				iterations.push_back(it);
			}
			group_start = group_end;
		}
	}

	RD *rd = RD::get_singleton();
	_grow(buffer.instance_buffer, buffer.instance_buffer_capacity, items.size(), sizeof(InstanceGPU), false);
	_grow(buffer.command_buffer, buffer.command_buffer_capacity, total_commands, COMMAND_STRIDE, true);
	_grow(buffer.count_buffer, buffer.count_buffer_capacity, items.size(), sizeof(uint32_t), true);
	_grow(buffer.view_buffer, buffer.view_buffer_capacity, p_views.size(), sizeof(ViewGPU), false);
	_grow(buffer.work_buffer, buffer.work_buffer_capacity, MAX(work_total, 1u), 2 * sizeof(uint32_t), false);
	_grow(buffer.args_buffer, buffer.args_buffer_capacity, MAX(args_total, 1u), 4 * sizeof(uint32_t), true);
	_ensure_index_buffer(buffer);
	for (Draw &d : r_result.draws) {
		d.index_array = buffer.index_array;
		d.command_buffer = buffer.command_buffer;
		d.count_buffer = buffer.count_buffer;
	}

	// The views. Only the first can be tested against last frame's depth, and only if there is a usable one.
	LocalVector<ViewGPU> gpu_views;
	gpu_views.resize(p_views.size());
	RID hzb_texture;
	uint32_t hzb_mips = 1;
	Size2i hzb_size;
	for (uint32_t vi = 0; vi < p_views.size(); vi++) {
		const View &view = p_views[vi];
		ViewGPU &v = gpu_views[vi];
		memset(&v, 0, sizeof(ViewGPU));
		if (vi == 0 && p_render_buffers.is_valid() && occlusion_enabled) {
			hzb_texture = build_depth_pyramid(p_render_buffers, p_view_projection, v.prev_viewproj, hzb_mips, hzb_size);
			v.hzb[0] = hzb_texture.is_valid() ? 1.0f : 0.0f;
			v.hzb[1] = hzb_mips;
			v.hzb[2] = hzb_size.x;
			v.hzb[3] = hzb_size.y;
		}
		for (int i = 0; i < 6; i++) {
			// The shader's convention is dot(n, p) + w > radius when outside; Plane's is dot(n, p) - d.
			v.planes[i][0] = view.planes[i].normal.x;
			v.planes[i][1] = view.planes[i].normal.y;
			v.planes[i][2] = view.planes[i].normal.z;
			v.planes[i][3] = -view.planes[i].d;
		}
		v.camera_near[0] = view.camera_position.x;
		v.camera_near[1] = view.camera_position.y;
		v.camera_near[2] = view.camera_position.z;
		v.camera_near[3] = view.near;
		v.params[0] = view.pixel_scale;
		v.params[1] = view.error_threshold;
		v.params[2] = view.orthogonal ? 1.0f : 0.0f;
		v.params[3] = 0.0f;
	}
	if (hzb_texture.is_null()) {
		hzb_texture = TextureStorage::get_singleton()->texture_rd_get_default(TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
	}

	rd->buffer_update(buffer.instance_buffer, 0, items.size() * sizeof(InstanceGPU), gpu_instances.ptr());
	rd->buffer_update(buffer.view_buffer, 0, gpu_views.size() * sizeof(ViewGPU), gpu_views.ptr());
	rd->buffer_clear(buffer.count_buffer, 0, items.size() * sizeof(uint32_t));
	rd->buffer_clear(buffer.stats_buffer, 0, STATS_WORDS * sizeof(uint32_t));
	if (args_total) {
		// Each dispatch of the second pass starts at no workgroups, and the first pass counts them up.
		LocalVector<uint32_t> args;
		args.resize(args_total * 4);
		for (uint32_t i = 0; i < args_total; i++) {
			args[i * 4 + 0] = 0;
			args[i * 4 + 1] = 1;
			args[i * 4 + 2] = 1;
			args[i * 4 + 3] = 0;
		}
		rd->buffer_update(buffer.args_buffer, 0, args.size() * sizeof(uint32_t), args.ptr());
	}

	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	RID shader_rid = shader.version_get_shader(shader_version, 0);
	// Nearest, but with the mips: a sampler without them reads level 0 whatever the shader asks for.
	RID hzb_sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);

	// The first pass of the tasks writes the dispatch arguments of the second, which an indirect dispatch can only read
	// from a compute list after the one that wrote them (the barrier inside a list does not cover that read), so they
	// are two lists.
	auto run = [&](bool p_first_pass) {
		RD::ComputeListID list = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(list, pipeline);
		uint32_t bound_surface = UINT32_MAX;
		for (const Iteration &it : iterations) {
			SurfaceGPU *s = items[it.surface_first].surface;
			const bool hierarchy = use_hierarchy && s->task_count > 0;
			if (p_first_pass && !hierarchy) {
				continue;
			}
			uint32_t widest = 0;
			if (!hierarchy) {
				// Each instance tests its own run of clusters; the grid is as wide as the longest.
				for (uint32_t k = it.first; k < it.first + it.count; k++) {
					widest = MAX(widest, gpu_instances[k].cluster_count);
				}
				if (widest == 0) {
					continue;
				}
			}
			if (bound_surface != it.surface_first) {
				bound_surface = it.surface_first;
				RD::Uniform u_clusters(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, s->clusters);
				RD::Uniform u_instances(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, buffer.instance_buffer);
				RD::Uniform u_commands(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, buffer.command_buffer);
				RD::Uniform u_counts(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, buffer.count_buffer);
				RD::Uniform u_view(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, buffer.view_buffer);
				RD::Uniform u_stats(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, buffer.stats_buffer);
				RD::Uniform u_hzb(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 6, Vector<RID>({ hzb_sampler, hzb_texture }));
				RD::Uniform u_tasks(RD::UNIFORM_TYPE_STORAGE_BUFFER, 7, s->tasks);
				RD::Uniform u_work(RD::UNIFORM_TYPE_STORAGE_BUFFER, 8, buffer.work_buffer);
				RD::Uniform u_args(RD::UNIFORM_TYPE_STORAGE_BUFFER, 9, p_first_pass ? buffer.args_buffer : buffer.dummy_buffer);
				RD::Uniform u_payload(RD::UNIFORM_TYPE_STORAGE_BUFFER, 10, s->payload);
				RD::Uniform u_index(RD::UNIFORM_TYPE_STORAGE_BUFFER, 11, buffer.index_buffer);
				rd->compute_list_bind_uniform_set(list, cache->get_cache(shader_rid, 0, u_clusters, u_instances, u_commands, u_counts, u_view, u_stats, u_hzb, u_tasks, u_work, u_args, u_payload, u_index), 0);
			}

			PushConstant pc;
			pc.instance_first = it.first;
			pc.instance_count = it.count;
			pc.task_first = 0;
			pc.task_total = s->task_count;
			pc.debug = p_debug ? 1 : 0;
			pc.work_offset = it.work_offset;
			pc.args_index = it.args_index;
			pc.index_capacity = buffer.index_capacity;
			pc.pad[0] = pc.pad[1] = pc.pad[2] = 0;
			if (hierarchy) {
				// First pass: a thread per task of every instance. Second: a workgroup per task that passed.
				pc.mode = p_first_pass ? 0 : 1;
				rd->compute_list_set_push_constant(list, &pc, sizeof(PushConstant));
				if (p_first_pass) {
					rd->compute_list_dispatch(list, (s->task_count + 63) / 64, pc.instance_count, 1);
				} else {
					rd->compute_list_dispatch_indirect(list, buffer.args_buffer, it.args_index * 4 * sizeof(uint32_t));
				}
			} else {
				pc.mode = 2;
				rd->compute_list_set_push_constant(list, &pc, sizeof(PushConstant));
				rd->compute_list_dispatch(list, (widest + 63) / 64, pc.instance_count, 1);
			}
		}
		rd->compute_list_end();
	};
	if (args_total) {
		run(true);
	}
	run(false);

	// What was drawn comes back a few frames later, for the rendering info and the statistics.
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	rd->buffer_get_data_async(buffer.stats_buffer, callable_mp_static(&VirtualGeometryRD::_stats_readback_done).bind((int64_t)p_stats_key, (int64_t)p_context, (int64_t)frame, (int64_t)items.size()), 0, STATS_WORDS * sizeof(uint32_t));
	frame_counter++;
	if (print_statistics && frame_counter % 120 == 0) {
		print_line(vformat("VG cull %d: %d instances in %d views test %d of %d clusters, %d command slots", (int)p_context, (int)items.size(), (int)p_views.size(), (int)tested, (int)possible, (int)total_commands));
	}
}

void VirtualGeometryRD::draw_debug(RD::DrawListID p_list, RD::FramebufferFormatID p_framebuffer_format, const Result &p_result, const Projection &p_view_projection, uint32_t p_mode) {
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	RID shader_rid = debug_shader.version_get_shader(debug_shader_version, 0);
	RD *rd = RD::get_singleton();

	DebugPushConstant pc;
	for (int i = 0; i < 4; i++) {
		for (int j = 0; j < 4; j++) {
			pc.projection[i * 4 + j] = p_view_projection.columns[i][j];
		}
	}
	pc.mode = p_mode;
	pc.pad[0] = pc.pad[1] = 0;

	for (const Draw &d : p_result.draws) {
		RID vertex_array;
		RD::VertexFormatID vertex_format = RD::INVALID_ID;
		// Positions are all it needs (attribute 0).
		mesh_storage->mesh_surface_get_vertex_arrays_and_format(d.surface, 1, false, false, vertex_array, vertex_format);
		RID pipeline_rid = debug_pipeline.get_render_pipeline(vertex_format, p_framebuffer_format);
		if (pipeline_rid.is_null()) {
			continue;
		}

		const Transform3D &t = d.transform;
		pc.xform[0] = t.basis.rows[0][0];
		pc.xform[1] = t.basis.rows[0][1];
		pc.xform[2] = t.basis.rows[0][2];
		pc.xform[3] = t.origin.x;
		pc.xform[4] = t.basis.rows[1][0];
		pc.xform[5] = t.basis.rows[1][1];
		pc.xform[6] = t.basis.rows[1][2];
		pc.xform[7] = t.origin.y;
		pc.xform[8] = t.basis.rows[2][0];
		pc.xform[9] = t.basis.rows[2][1];
		pc.xform[10] = t.basis.rows[2][2];
		pc.xform[11] = t.origin.z;
		pc.level_count = d.level_count;

		RD::Uniform u_clusters(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, d.clusters);
		rd->draw_list_bind_render_pipeline(p_list, pipeline_rid);
		rd->draw_list_bind_vertex_array(p_list, vertex_array);
		rd->draw_list_bind_index_array(p_list, d.index_array);
		rd->draw_list_bind_uniform_set(p_list, cache->get_cache(shader_rid, 0, u_clusters), 0);
		rd->draw_list_set_push_constant(p_list, &pc, sizeof(DebugPushConstant));
		rd->draw_list_draw_indexed_indirect_count(p_list, d.command_buffer, d.command_offset, d.count_buffer, d.count_offset, d.max_draw_count, COMMAND_STRIDE);
	}
}
