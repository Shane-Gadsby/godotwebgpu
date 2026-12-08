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
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/templates/sort_array.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/rendering_streaming_budget.h"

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
	streaming = GLOBAL_GET("rendering/virtual_geometry/streaming/enabled");
	stream_vertices = GLOBAL_GET("rendering/virtual_geometry/streaming/vertices");
	budget_bytes = (uint64_t)MAX((int64_t)GLOBAL_GET("rendering/virtual_geometry/streaming/budget_mb"), (int64_t)2) * 1024 * 1024;
	upload_bytes_per_frame = (uint64_t)(MAX(0.0, (double)GLOBAL_GET("rendering/virtual_geometry/streaming/upload_mb_per_frame")) * 1024.0 * 1024.0);
	// Environment overrides, for the test tier and for trying budgets without editing the project.
	if (OS::get_singleton()->has_environment("GODOT_VG_STREAMING")) {
		streaming = OS::get_singleton()->get_environment("GODOT_VG_STREAMING") != "0";
	}
	if (OS::get_singleton()->has_environment("GODOT_VG_STREAM_VERTICES")) {
		stream_vertices = OS::get_singleton()->get_environment("GODOT_VG_STREAM_VERTICES") != "0";
	}
	if (OS::get_singleton()->has_environment("GODOT_VG_STREAM_BUDGET_MB")) {
		budget_bytes = (uint64_t)(MAX(0.25, OS::get_singleton()->get_environment("GODOT_VG_STREAM_BUDGET_MB").to_float()) * 1024.0 * 1024.0);
	}
	if (OS::get_singleton()->has_environment("GODOT_VG_STREAM_UPLOAD_MB")) {
		upload_bytes_per_frame = (uint64_t)(MAX(0.0, (double)OS::get_singleton()->get_environment("GODOT_VG_STREAM_UPLOAD_MB").to_float()) * 1024.0 * 1024.0);
	}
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
	if (gather_group != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(gather_group);
	}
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
	for (KeyValue<uint64_t, Pool *> &kv : pools) {
		_free_pool_buffers(kv.value);
		memdelete(kv.value);
	}
	pools.clear();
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
	if (singleton) {
		singleton->_release_surface(s);
	}
	RD *rd = RD::get_singleton();
	if (rd) {
		for (const RID &rid : { s->clusters, s->tasks, s->page_table, s->feedback, s->dedicated_pool }) {
			if (rid.is_valid()) {
				rd->free_rid(rid);
			}
		}
	}
	memdelete(s);
}

void VirtualGeometryRD::_release_surface(SurfaceGPU *p_surface) {
	if (p_surface->id) {
		surfaces_by_id.erase(p_surface->id);
	}
	_finish_gathers();
	for (uint32_t i = 0; i < pending_gathers.size();) {
		if (pending_gathers[i].surface == p_surface) {
			pending_gathers.remove_at(i);
		} else {
			i++;
		}
	}
	if (p_surface->streamed && p_surface->pool) {
		Pool *pool = p_surface->pool;
		for (uint32_t i = 0; i < pool->slots.size(); i++) {
			if (pool->slots[i].surface == p_surface) {
				pool->slots[i].surface = nullptr;
				pool->free_slots.push_back(i);
			}
		}
		pool->victim_queue.clear(); // It may name the slots just freed.
	}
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

	gpu->blob = blob;
	VirtualGeometry::View &view = gpu->view;
	if (!VirtualGeometry::parse(gpu->blob, view) || !view.is_valid() || view.header.page_count == 0) {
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
	gpu->page_count = view.header.page_count;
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
	gpu->task_count = view.header.task_count;
	if (view.header.task_count) {
		gpu->tasks = rd->storage_buffer_create(view.header.task_count * sizeof(VirtualGeometry::Task), Span<uint8_t>((const uint8_t *)view.tasks, view.header.task_count * sizeof(VirtualGeometry::Task)));
	} else {
		// A blob without tasks: the cull tests every cluster, as the fallback does.
		gpu->tasks = rd->storage_buffer_create(sizeof(VirtualGeometry::Task));
	}

	// The pages. Streaming off: every page goes into a pool of this surface's own, now. Streaming on: the pinned pages go
	// into the shared pool now (the mesh cannot draw without its coarsest levels) and the rest as the cull asks for them.
	gpu->streamed = streaming;
	gpu->mesh_surface = p_surface;
	gpu->page_file = mesh_storage->mesh_surface_get_virtual_geometry_page_file(p_surface);
	if (gpu->page_file && (view.has_payload() || gpu->page_file->header.page_count != view.header.page_count)) {
		WARN_PRINT_ONCE("Virtual geometry data does not match its page file; it is drawn as an ordinary mesh.");
		return nullptr;
	}
	if (gpu->streamed) {
		// The vertices stream with the pages when the mesh storage kept them for it (and made no buffers of the surface's):
		// from its own data, or, with a page file, from the file.
		const uint8_t *vertex_data = nullptr;
		const uint8_t *attribute_data = nullptr;
		const bool vertices = stream_vertices && (gpu->page_file ? mesh_storage->mesh_surface_streams_virtual_geometry_vertices(p_surface) : mesh_storage->mesh_surface_get_virtual_geometry_vertex_source(p_surface, vertex_data, attribute_data));
		if (vertices && !gpu->page_file) {
			// The pages' vertex lists are read on the CPU to copy the vertices out: every index must be in the surface.
			for (uint32_t i = 0; i < view.header.page_count; i++) {
				const uint32_t *list = view.payload + view.pages[i].offset_words;
				for (uint32_t k = 0; k < view.pages[i].vertex_count; k++) {
					if (list[k] >= view.header.source_vertex_count) {
						WARN_PRINT_ONCE("Virtual geometry data names a vertex its mesh surface does not have; it is drawn as an ordinary mesh.");
						return nullptr;
					}
				}
			}
		}
		gpu->pool = _get_pool(mesh_storage->mesh_surface_get_format(p_surface), vertices);
		if (gpu->page_file && vertices && (gpu->pool->position_stride != gpu->page_file->header.position_stride || gpu->pool->normal_stride != gpu->page_file->header.normal_stride || gpu->pool->attribute_stride != gpu->page_file->header.attribute_stride)) {
			WARN_PRINT_ONCE("Virtual geometry: a page file's vertex layout does not match its mesh surface; it is drawn as an ordinary mesh.");
			return nullptr;
		}
	}
	gpu->table.resize(gpu->page_count);
	gpu->dependents.resize(gpu->page_count);
	for (uint32_t i = 0; i < gpu->page_count; i++) {
		gpu->table[i] = NO_SLOT;
		gpu->dependents[i] = 0;
	}
	gpu->feedback_cpu.resize(gpu->page_count * 2);
	for (uint32_t i = 0; i < gpu->feedback_cpu.size(); i++) {
		gpu->feedback_cpu[i] = 0;
	}
	gpu->feedback = rd->storage_buffer_create(gpu->page_count * 2 * sizeof(uint32_t), Span<uint8_t>((const uint8_t *)gpu->feedback_cpu.ptr(), gpu->feedback_cpu.size() * sizeof(uint32_t)));
	gpu->id = next_surface_id++;
	surfaces_by_id.insert(gpu->id, gpu);

	if (!gpu->streamed) {
		LocalVector<uint32_t> file_payload;
		const uint32_t *payload = view.payload;
		if (gpu->page_file) {
			if (!gpu->page_file->read_payload(view, file_payload)) {
				WARN_PRINT_ONCE("Virtual geometry: a page file could not be read; the mesh is drawn as an ordinary mesh.");
				_release_surface(gpu);
				return nullptr;
			}
			payload = file_payload.ptr();
		}
		LocalVector<uint8_t> pool_data;
		pool_data.resize_initialized((size_t)gpu->page_count * PAGE_BYTES);
		for (uint32_t i = 0; i < gpu->page_count; i++) {
			const VirtualGeometry::PageInfo &page = view.pages[i];
			memcpy(pool_data.ptr() + (size_t)i * PAGE_BYTES, payload + page.offset_words, (size_t)page.size_words * 4);
			gpu->table[i] = i;
		}
		gpu->dedicated_pool = rd->storage_buffer_create(pool_data.size(), Span<uint8_t>(pool_data.ptr(), pool_data.size()));
		gpu->resident_pages = gpu->page_count;
	}
	gpu->page_table = rd->storage_buffer_create(gpu->page_count * sizeof(uint32_t), Span<uint8_t>((const uint8_t *)gpu->table.ptr(), gpu->table.size() * sizeof(uint32_t)));
	if (gpu->streamed) {
		const uint64_t frame = RSG::rasterizer->get_frame_number();
		for (uint32_t i = 0; i < gpu->page_count; i++) {
			if (view.pages[i].is_pinned() && !_load_closure(gpu, i, frame, true)) {
				WARN_PRINT_ONCE("Virtual geometry: the streaming budget (rendering/virtual_geometry/streaming/budget_mb) cannot hold the coarsest pages of a mesh; it is drawn as an ordinary mesh.");
				_release_surface(gpu);
				return nullptr;
			}
		}
		_start_gathers();
		_finish_gathers();
		for (uint32_t i = 0; i < gpu->page_count; i++) {
			if (view.pages[i].is_pinned() && gpu->table[i] == NO_SLOT) {
				WARN_PRINT_ONCE("Virtual geometry: a page file could not be read; the mesh is drawn as an ordinary mesh.");
				_release_surface(gpu);
				return nullptr;
			}
		}
	}
	_update_partial(gpu);
	gpu->valid = true;
	return gpu;
}

void VirtualGeometryRD::_update_partial(SurfaceGPU *p_surface) {
	p_surface->partial = p_surface->resident_pages < p_surface->page_count;
}

VirtualGeometryRD::StreamingStats VirtualGeometryRD::get_streaming_stats() const {
	StreamingStats st;
	for (const KeyValue<uint64_t, SurfaceGPU *> &kv : surfaces_by_id) {
		st.total_pages += kv.value->page_count;
		st.resident_pages += kv.value->resident_pages;
	}
	for (const KeyValue<uint64_t, Pool *> &kv : pools) {
		const Pool *pool = kv.value;
		const uint64_t used = pool->slot_count - pool->free_slots.size();
		st.pool_slots += pool->slot_count;
		st.pool_slots_used += used;
		st.pool_bytes += pool->get_bytes();
		st.pool_bytes_used += used * pool->slot_bytes;
		if (pool->vertices) {
			st.vertex_pool_bytes += pool->get_bytes();
			st.vertex_capacity += (uint64_t)pool->slot_count * VirtualGeometry::PAGE_VERTICES;
			for (uint32_t i = 0; i < pool->slots.size(); i++) {
				if (pool->slots[i].surface) {
					st.vertices_used += pool->slots[i].surface->view.pages[pool->slots[i].page].vertex_count;
				}
			}
		}
	}
	if (stat_samples) {
		st.utilisation_mean = stat_utilisation_sum / stat_samples;
		st.resident_mean = stat_resident_sum / stat_samples;
	}
	st.pools = pools.size();
	st.budget_bytes = budget_bytes;
	st.upload_bytes_per_frame = upload_bytes_per_frame;
	st.loads = stat_loads;
	st.evictions = stat_evictions;
	st.disk_reads = stat_disk_reads;
	st.disk_bytes = stat_disk_bytes;
	st.disk_failures = stat_disk_failures;
	st.cache_bytes = gather_scratch.size();
	return st;
}

// The vertex pools' use of their vertex space after a streaming step (the statistics keep the mean, from the first frames
// on, so a run that churns reads as it does at length, not as at the one frame it is printed).
void VirtualGeometryRD::_sample_utilisation() {
	uint64_t capacity = 0;
	uint64_t used = 0;
	uint64_t resident = 0;
	for (const KeyValue<uint64_t, Pool *> &kv : pools) {
		const Pool *pool = kv.value;
		if (!pool->vertices) {
			continue;
		}
		capacity += (uint64_t)pool->slot_count * VirtualGeometry::PAGE_VERTICES;
		for (uint32_t i = 0; i < pool->slots.size(); i++) {
			if (pool->slots[i].surface) {
				used += pool->slots[i].surface->view.pages[pool->slots[i].page].vertex_count;
				resident++;
			}
		}
	}
	if (capacity) {
		stat_utilisation_sum += (double)used / (double)capacity;
		stat_resident_sum += (double)resident;
		stat_samples++;
	}
}

void VirtualGeometryRD::set_streaming_budget(uint64_t p_bytes) {
	budget_bytes = MAX(p_bytes, (uint64_t)PAGE_BYTES);
	warned_pool_full = false;
	if (_get_pools_bytes() > budget_bytes) {
		budget_changed = true;
	}
}

uint64_t VirtualGeometryRD::_get_pools_bytes() const {
	uint64_t total = 0;
	for (const KeyValue<uint64_t, Pool *> &kv : pools) {
		total += kv.value->get_bytes();
	}
	return total;
}

VirtualGeometryRD::Pool *VirtualGeometryRD::_get_pool(uint64_t p_format, bool p_vertices) {
	const uint64_t key = p_vertices ? p_format : 0;
	HashMap<uint64_t, Pool *>::Iterator found = pools.find(key);
	if (found) {
		return found->value;
	}
	Pool *pool = memnew(Pool);
	pool->format = key;
	pool->vertices = p_vertices;
	if (p_vertices) {
		RenderingServer *rs = RenderingServer::get_singleton();
		pool->position_stride = rs->mesh_surface_get_format_vertex_stride(p_format, 1);
		pool->normal_stride = rs->mesh_surface_get_format_normal_tangent_stride(p_format, 1);
		pool->attribute_stride = rs->mesh_surface_get_format_attribute_stride(p_format, 1);
		pool->slot_bytes = PAGE_BYTES + (uint64_t)VirtualGeometry::PAGE_VERTICES * (pool->position_stride + pool->normal_stride + pool->attribute_stride);
	}
	pools.insert(key, pool);
	return pool;
}

void VirtualGeometryRD::_free_pool_buffers(Pool *p_pool) {
	RD *rd = RD::get_singleton();
	MutexLock lock(p_pool->arrays_mutex);
	p_pool->arrays.clear(); // Freed with the vertex buffer they read.
	for (RID *rid : { &p_pool->pages, &p_pool->vertex_buffer, &p_pool->attribute_buffer }) {
		if (rid->is_valid()) {
			rd->free_rid(*rid);
			*rid = RID();
		}
	}
}

// Makes the pool's buffers p_slots slots long. Without a remap the slots keep their numbers (the pool grows); with one,
// p_remap gives each old slot's new number, or NO_SLOT for a slot whose page has gone (the pool is compacted).
void VirtualGeometryRD::_resize_pool(Pool *p_pool, uint32_t p_slots, const LocalVector<uint32_t> *p_remap) {
	RD *rd = RD::get_singleton();
	const uint64_t vertices_new = (uint64_t)p_slots * VirtualGeometry::PAGE_VERTICES;
	const uint64_t vertices_old = (uint64_t)p_pool->slot_count * VirtualGeometry::PAGE_VERTICES;
	const uint64_t ps = p_pool->position_stride;
	const uint64_t ns = p_pool->normal_stride;
	const uint64_t as = p_pool->attribute_stride;

	RID pages = rd->storage_buffer_create((uint64_t)p_slots * PAGE_BYTES);
	RID vertex_buffer;
	RID attribute_buffer;
	if (p_pool->vertices) {
		// An uncompressed normal without a tangent is read as four components (see MeshStorage::mesh_add_surface), so the
		// last one reads 4 bytes past the end.
		vertex_buffer = rd->vertex_buffer_create(vertices_new * (ps + ns) + 4);
		if (as) {
			attribute_buffer = rd->vertex_buffer_create(vertices_new * as);
		}
	}
	// The normals and tangents follow the positions of every slot, so their block moves when the pool's size changes.
	auto copy_slots = [&](uint32_t p_from, uint32_t p_to, uint32_t p_count) {
		const uint64_t vf = (uint64_t)p_from * VirtualGeometry::PAGE_VERTICES;
		const uint64_t vt = (uint64_t)p_to * VirtualGeometry::PAGE_VERTICES;
		const uint64_t vc = (uint64_t)p_count * VirtualGeometry::PAGE_VERTICES;
		rd->buffer_copy(p_pool->pages, pages, (uint64_t)p_from * PAGE_BYTES, (uint64_t)p_to * PAGE_BYTES, (uint64_t)p_count * PAGE_BYTES);
		if (p_pool->vertices) {
			rd->buffer_copy(p_pool->vertex_buffer, vertex_buffer, vf * ps, vt * ps, vc * ps);
			if (ns) {
				rd->buffer_copy(p_pool->vertex_buffer, vertex_buffer, vertices_old * ps + vf * ns, vertices_new * ps + vt * ns, vc * ns);
			}
			if (as) {
				rd->buffer_copy(p_pool->attribute_buffer, attribute_buffer, vf * as, vt * as, vc * as);
			}
		}
	};
	LocalVector<Slot> slots;
	slots.resize(p_slots);
	if (p_pool->pages.is_valid() && p_pool->slot_count) {
		if (!p_remap) {
			const uint32_t kept = MIN(p_pool->slot_count, p_slots);
			copy_slots(0, 0, kept);
			for (uint32_t i = 0; i < kept; i++) {
				slots[i] = p_pool->slots[i];
			}
		} else {
			for (uint32_t i = 0; i < p_pool->slot_count; i++) {
				const uint32_t to = (*p_remap)[i];
				if (to == NO_SLOT) {
					continue;
				}
				copy_slots(i, to, 1);
				slots[to] = p_pool->slots[i];
				const Slot &slot = slots[to];
				if (slot.surface && to != i) {
					_set_table_entry(slot.surface, slot.page, to);
				}
			}
		}
	}
	_free_pool_buffers(p_pool);
	p_pool->pages = pages;
	p_pool->vertex_buffer = vertex_buffer;
	p_pool->attribute_buffer = attribute_buffer;
	p_pool->slots = slots;
	p_pool->slot_count = p_slots;
	p_pool->victim_queue.clear();
	// The free slots, the lowest numbers on the end, so they are used first.
	p_pool->free_slots.clear();
	for (uint32_t i = p_slots; i > 0; i--) {
		if (p_pool->slots[i - 1].surface == nullptr) {
			p_pool->free_slots.push_back(i - 1);
		}
	}
}

void VirtualGeometryRD::_grow_pool(Pool *p_pool, uint32_t p_slots) {
	const uint64_t others = _get_pools_bytes() - p_pool->get_bytes();
	const uint64_t room = budget_bytes > others ? budget_bytes - others : 0;
	p_slots = (uint32_t)MIN((uint64_t)p_slots, MIN(room / p_pool->slot_bytes, (uint64_t)(1 << 20)));
	if (p_slots <= p_pool->slot_count) {
		return;
	}
	_resize_pool(p_pool, p_slots, nullptr);
}

// The pools over a lowered budget: each shrinks in proportion. The unused pages go first, the finest of them first,
// then the rest move down into the slots kept. Pages in use, the coarsest pages and the pages others depend on stay.
void VirtualGeometryRD::_shrink_pools() {
	const uint64_t total = _get_pools_bytes();
	if (total <= budget_bytes || total == 0) {
		return;
	}
	const double ratio = (double)budget_bytes / (double)total;
	for (KeyValue<uint64_t, Pool *> &kv : pools) {
		Pool *pool = kv.value;
		const uint32_t target = (uint32_t)((double)pool->slot_count * ratio);
		struct Candidate {
			uint32_t level;
			uint64_t last_used;
			uint32_t slot;
			bool operator<(const Candidate &p_other) const {
				if (level != p_other.level) {
					return level < p_other.level;
				}
				return last_used != p_other.last_used ? last_used < p_other.last_used : slot < p_other.slot;
			}
		};
		// Evicting a page can free the pages it depended on, so go round until nothing more goes.
		bool progress = true;
		while (progress && pool->slot_count - pool->free_slots.size() > target) {
			progress = false;
			LocalVector<Candidate> candidates;
			for (uint32_t i = 0; i < pool->slot_count; i++) {
				const Slot &slot = pool->slots[i];
				if (_can_evict(slot, stream_frame)) {
					candidates.push_back({ slot.surface->view.pages[slot.page].min_level, slot.last_used, i });
				}
			}
			candidates.sort();
			for (const Candidate &c : candidates) {
				if (pool->slot_count - pool->free_slots.size() <= target) {
					break;
				}
				const Slot &slot = pool->slots[c.slot];
				if (_can_evict(slot, stream_frame)) {
					_evict_page(slot.surface, slot.page);
					progress = true;
				}
			}
		}
		const uint32_t used = pool->slot_count - pool->free_slots.size();
		const uint32_t keep = MAX(target, used);
		if (keep >= pool->slot_count) {
			continue;
		}
		LocalVector<uint32_t> remap;
		remap.resize(pool->slot_count);
		uint32_t next = 0;
		for (uint32_t i = 0; i < pool->slot_count; i++) {
			remap[i] = pool->slots[i].surface ? next++ : NO_SLOT;
		}
		_resize_pool(pool, keep, &remap);
	}
}

bool VirtualGeometryRD::_can_evict(const Slot &p_slot, uint64_t p_frame) const {
	// A page a cull of this frame may have drawn from stays until the frame's draws have read its vertices.
	return p_slot.surface && p_slot.protect_frame != p_frame && p_slot.surface->culled_frame != p_frame && !p_slot.surface->view.pages[p_slot.page].is_pinned() && p_slot.surface->dependents[p_slot.page] == 0;
}

// A slot for a page: a free one, a bigger pool, or the least recently used page that nothing resident depends on.
uint32_t VirtualGeometryRD::_acquire_slot(Pool *p_pool, uint64_t p_frame) {
	if (p_pool->free_slots.is_empty()) {
		const uint32_t first = (uint32_t)MAX((uint64_t)8, (uint64_t)(4 * 1024 * 1024) / p_pool->slot_bytes);
		_grow_pool(p_pool, MAX(p_pool->slot_count * 2, first));
	}
	if (p_pool->free_slots.is_empty() && p_pool->slot_count == 0) {
		_grow_pool(p_pool, 1); // A budget smaller than the first allocation still gets what fits.
	}
	if (!p_pool->free_slots.is_empty()) {
		const uint32_t slot = p_pool->free_slots[p_pool->free_slots.size() - 1];
		p_pool->free_slots.resize(p_pool->free_slots.size() - 1);
		return slot;
	}
	// The least recently used pages that can go: found for a whole batch with one pass over the slots, then handed out one at
	// a time (each checked again, since the loads in between change what depends on what), so the loads of a frame do not
	// each scan the pool.
	uint32_t victim = NO_SLOT;
	for (int attempt = 0; attempt < 2 && victim == NO_SLOT; attempt++) {
		while (!p_pool->victim_queue.is_empty() && victim == NO_SLOT) {
			const uint32_t candidate = p_pool->victim_queue[p_pool->victim_queue.size() - 1];
			p_pool->victim_queue.resize(p_pool->victim_queue.size() - 1);
			if (candidate < p_pool->slot_count && _can_evict(p_pool->slots[candidate], p_frame)) {
				victim = candidate;
			}
		}
		if (victim == NO_SLOT && attempt == 0) {
			struct Candidate {
				uint64_t last_used;
				uint32_t slot;
				bool operator<(const Candidate &p_other) const { return last_used != p_other.last_used ? last_used < p_other.last_used : slot < p_other.slot; }
			};
			LocalVector<Candidate> candidates;
			for (uint32_t i = 0; i < p_pool->slot_count; i++) {
				const Slot &slot = p_pool->slots[i];
				if (_can_evict(slot, p_frame)) {
					candidates.push_back({ slot.last_used, i });
				}
			}
			const uint32_t keep = MIN(candidates.size(), 256u);
			if (keep == 0) {
				break;
			}
			SortArray<Candidate> sorter;
			sorter.partial_sort(0, candidates.size(), keep, candidates.ptr());
			// The queue is popped from the end: the oldest last.
			for (uint32_t i = keep; i > 0; i--) {
				p_pool->victim_queue.push_back(candidates[i - 1].slot);
			}
		}
	}
	if (victim == NO_SLOT) {
		return NO_SLOT;
	}
	_evict_page(p_pool->slots[victim].surface, p_pool->slots[victim].page);
	const uint32_t slot = p_pool->free_slots[p_pool->free_slots.size() - 1];
	p_pool->free_slots.resize(p_pool->free_slots.size() - 1);
	return slot;
}

void VirtualGeometryRD::_set_table_entry(SurfaceGPU *p_surface, uint32_t p_page, uint32_t p_slot) {
	p_surface->table[p_page] = p_slot;
	RD::get_singleton()->buffer_update(p_surface->page_table, p_page * sizeof(uint32_t), sizeof(uint32_t), &p_slot);
}

void VirtualGeometryRD::_evict_page(SurfaceGPU *p_surface, uint32_t p_page) {
	const uint32_t slot = p_surface->table[p_page];
	if (slot == NO_SLOT) {
		return;
	}
	const VirtualGeometry::PageInfo &info = p_surface->view.pages[p_page];
	for (uint32_t d = 0; d < info.dep_count; d++) {
		p_surface->dependents[p_surface->view.deps[info.dep_first + d]]--;
	}
	_set_table_entry(p_surface, p_page, NO_SLOT);
	p_surface->resident_pages--;
	p_surface->pool->slots[slot].surface = nullptr;
	p_surface->pool->free_slots.push_back(slot);
	stat_evictions++;
	_update_partial(p_surface);
}

// Evicts a page and every resident page that depends on it.
void VirtualGeometryRD::_evict_closure(SurfaceGPU *p_surface, uint32_t p_page) {
	LocalVector<uint32_t> stack;
	stack.push_back(p_page);
	while (!stack.is_empty()) {
		const uint32_t page = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		if (p_surface->table[page] == NO_SLOT) {
			continue;
		}
		if (p_surface->dependents[page] > 0) {
			// Its dependents first: they are found by looking for the pages that list it.
			bool found = false;
			for (uint32_t q = 0; q < p_surface->page_count; q++) {
				if (p_surface->table[q] == NO_SLOT) {
					continue;
				}
				const VirtualGeometry::PageInfo &info = p_surface->view.pages[q];
				for (uint32_t d = 0; d < info.dep_count; d++) {
					if (p_surface->view.deps[info.dep_first + d] == page) {
						if (!found) {
							stack.push_back(page); // Back for it once they are gone.
							found = true;
						}
						stack.push_back(q);
						break;
					}
				}
			}
			if (found) {
				continue;
			}
		}
		_evict_page(p_surface, page);
	}
}

// Loads a page whose dependencies are resident. False when there is no room or (unless forced) no upload allowance left.
bool VirtualGeometryRD::_load_page(SurfaceGPU *p_surface, uint32_t p_page, uint64_t p_frame, bool p_force) {
	if (p_surface->table[p_page] != NO_SLOT) {
		return true;
	}
	Pool *pool = p_surface->pool;
	const VirtualGeometry::PageInfo &info = p_surface->view.pages[p_page];
	for (uint32_t d = 0; d < info.dep_count; d++) {
		const uint32_t dep = p_surface->view.deps[info.dep_first + d];
		if (p_surface->table[dep] == NO_SLOT) {
			return false;
		}
		pool->slots[p_surface->table[dep]].protect_frame = p_frame; // Evicting it now would orphan this page.
	}
	// With the vertices in the pool, the page's vertex list stays behind (the cull does not read it) and its vertices go.
	const uint32_t skipped_words = pool->vertices ? info.vertex_count : 0;
	const uint64_t bytes = (uint64_t)(info.size_words - skipped_words) * 4 + (pool->vertices ? (uint64_t)info.vertex_count * (pool->position_stride + pool->normal_stride + pool->attribute_stride) : 0);
	if (!p_force) {
		// The streaming's own allowance for the frame (at least one page always goes), then the engine's shared one.
		if (upload_bytes_per_frame > 0 && stream_upload_used > 0 && stream_upload_used + bytes > upload_bytes_per_frame) {
			return false;
		}
		RenderingStreamingBudget *budget = RenderingStreamingBudget::get_singleton();
		if (budget && !budget->try_consume_upload(bytes)) {
			return false;
		}
	}
	const uint32_t slot = _acquire_slot(pool, p_frame);
	if (slot == NO_SLOT) {
		if (!warned_pool_full) {
			warned_pool_full = true;
			WARN_PRINT("Virtual geometry: the streaming budget (rendering/virtual_geometry/streaming/budget_mb) is full of pages that are in use; detail will stay coarse until pages free up. Raise the budget.");
		}
		return false;
	}
	const bool from_file = p_surface->page_file != nullptr;
	if (!from_file) {
		RD::get_singleton()->buffer_update(pool->pages, (uint64_t)slot * PAGE_BYTES + skipped_words * 4, (uint64_t)(info.size_words - skipped_words) * 4, p_surface->view.payload + info.offset_words + skipped_words);
	}
	if (pool->vertices || from_file) {
		_gather_page_vertices(p_surface, p_page, slot);
	}
	stream_upload_used += bytes;
	Slot &s = pool->slots[slot];
	s.surface = p_surface;
	s.page = p_page;
	s.last_used = p_frame + 1;
	s.protect_frame = p_frame;
	for (uint32_t d = 0; d < info.dep_count; d++) {
		p_surface->dependents[p_surface->view.deps[info.dep_first + d]]++;
	}
	if (pool->vertices || from_file) {
		p_surface->table[p_page] = slot; // The GPU's entry is written when the vertices (or the page's record) land (_finish_gathers()).
	} else {
		_set_table_entry(p_surface, p_page, slot);
	}
	p_surface->resident_pages++;
	stat_loads++;
	_update_partial(p_surface);
	return true;
}

// Copies the vertices a page lists out of the surface's vertex data into the page's slot of the vertex pool. The copies of a
// frame's loads are queued, started together on the worker threads at the end of the streaming step (_start_gathers()) and
// uploaded at the start of the next one (_finish_gathers()), so the frame never waits for them. Until then the page is
// resident on the CPU side (its slot is taken, the loader counts it) but not in the GPU's page table, so the cull draws its
// stand-in for that frame.
template <uint32_t S>
static void _gather_fixed(uint8_t *r_out, const uint8_t *p_source, const uint32_t *p_list, uint32_t p_count) {
	for (uint32_t i = 0; i < p_count; i++) {
		memcpy(r_out + (size_t)i * S, p_source + (size_t)p_list[i] * S, S);
	}
}

// The common strides as fixed-size copies (a copy of a size the compiler knows is a load and a store, a call otherwise); the
// list is in ascending order, so the reads go forwards through the arrays.
static void _gather_stream(uint8_t *r_out, const uint8_t *p_source, uint32_t p_stride, const uint32_t *p_list, uint32_t p_count) {
	switch (p_stride) {
		case 4:
			_gather_fixed<4>(r_out, p_source, p_list, p_count);
			break;
		case 8:
			_gather_fixed<8>(r_out, p_source, p_list, p_count);
			break;
		case 12:
			_gather_fixed<12>(r_out, p_source, p_list, p_count);
			break;
		case 16:
			_gather_fixed<16>(r_out, p_source, p_list, p_count);
			break;
		case 20:
			_gather_fixed<20>(r_out, p_source, p_list, p_count);
			break;
		case 24:
			_gather_fixed<24>(r_out, p_source, p_list, p_count);
			break;
		default:
			for (uint32_t i = 0; i < p_count; i++) {
				memcpy(r_out + (size_t)i * p_stride, p_source + (size_t)p_list[i] * p_stride, p_stride);
			}
	}
}

void VirtualGeometryRD::_gather_page_vertices(SurfaceGPU *p_surface, uint32_t p_page, uint32_t p_slot) {
	PendingGather g;
	g.surface = p_surface;
	g.page = p_page;
	g.slot = p_slot;
	g.from_file = p_surface->page_file != nullptr;
	pending_gathers.push_back(g);
}

void VirtualGeometryRD::_gather_one(void *p_userdata, uint32_t p_index) {
	const VirtualGeometryRD *self = static_cast<const VirtualGeometryRD *>(p_userdata);
	PendingGather &g = const_cast<PendingGather &>(self->inflight_gathers[p_index]);
	if (g.from_file) {
		// The page's record: its words, then the vertices it lists in the pool's layout. Each read opens the file itself,
		// which checks again that it is the one the section was read from.
		const VirtualGeometry::PageFile *file = g.surface->page_file;
		Ref<FileAccess> f = file->open_for_read();
		g.read_ok = f.is_valid() && file->read_record(f, g.page, g.read_bytes, self->gather_out + g.scratch_offset);
		return;
	}
	if (g.vertex_data == nullptr) {
		return;
	}
	const Pool *pool = g.surface->pool;
	const VirtualGeometry::PageInfo &info = g.surface->view.pages[g.page];
	const uint32_t *list = g.surface->view.payload + info.offset_words;
	uint8_t *out = self->gather_out + g.scratch_offset;
	_gather_stream(out, g.vertex_data, pool->position_stride, list, info.vertex_count);
	out += (size_t)info.vertex_count * pool->position_stride;
	if (pool->normal_stride) {
		_gather_stream(out, g.vertex_data + (size_t)g.surface->view.header.source_vertex_count * pool->position_stride, pool->normal_stride, list, info.vertex_count);
		out += (size_t)info.vertex_count * pool->normal_stride;
	}
	if (pool->attribute_stride && g.attribute_data) {
		_gather_stream(out, g.attribute_data, pool->attribute_stride, list, info.vertex_count);
	}
}

void VirtualGeometryRD::_start_gathers() {
	_finish_gathers(); // One batch at a time: the scratch memory and the order of the table writes depend on it.
	if (pending_gathers.is_empty()) {
		return;
	}
	SWAP(inflight_gathers, pending_gathers);
	MeshStorage *mesh_storage = MeshStorage::get_singleton();
	size_t total = 0;
	for (PendingGather &g : inflight_gathers) {
		if (g.from_file) {
			// A page of a pool without vertices is just its words; with them, the whole record.
			const VirtualGeometry::PageFile *file = g.surface->page_file;
			g.read_bytes = g.surface->pool->vertices ? file->get_record_size(g.page) : (uint64_t)file->entries[g.page].payload_words * 4;
			g.scratch_offset = total;
			total += (size_t)g.read_bytes;
			stat_disk_reads++;
			stat_disk_bytes += g.read_bytes;
			continue;
		}
		if (!mesh_storage->mesh_surface_get_virtual_geometry_vertex_source(g.surface->mesh_surface, g.vertex_data, g.attribute_data)) {
			g.vertex_data = nullptr;
			continue;
		}
		const Pool *pool = g.surface->pool;
		g.scratch_offset = total;
		total += (size_t)g.surface->view.pages[g.page].vertex_count * (pool->position_stride + pool->normal_stride + pool->attribute_stride);
	}
	gather_scratch.resize(total);
	gather_out = gather_scratch.ptr();
	// The copies read scattered vertices out of arrays far bigger than the caches, so they go to the worker threads.
	gather_group = WorkerThreadPool::get_singleton()->add_native_group_task(&VirtualGeometryRD::_gather_one, this, inflight_gathers.size(), -1, false, "VirtualGeometryGather");
}

void VirtualGeometryRD::_finish_gathers() {
	if (inflight_gathers.is_empty()) {
		return;
	}
	if (gather_group != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(gather_group);
		gather_group = WorkerThreadPool::INVALID_TASK_ID;
	}
	// The uploads, in the order the pages were loaded (a slot loaded twice ends up with the later page's vertices), then the
	// page table entries of the pages still in their slots, in the same order, so a page never shows on the GPU before the
	// pages it depends on (they were loaded first, in this batch or an earlier one).
	RD *rd = RD::get_singleton();
	bool failed = false;
	for (const PendingGather &g : inflight_gathers) {
		if (g.from_file) {
			if (!g.read_ok) {
				failed = true;
				continue;
			}
			const Pool *pool = g.surface->pool;
			const VirtualGeometry::PageInfo &info = g.surface->view.pages[g.page];
			const uint8_t *data = gather_scratch.ptr() + g.scratch_offset;
			// With the vertices in the pool, the page's own vertex list stays behind (the cull does not read it).
			const uint32_t skipped_words = pool->vertices ? info.vertex_count : 0;
			rd->buffer_update(pool->pages, (uint64_t)g.slot * PAGE_BYTES + skipped_words * 4, (uint64_t)(info.size_words - skipped_words) * 4, data + (size_t)skipped_words * 4);
			const uint64_t n = info.vertex_count;
			if (pool->vertices && n) {
				const uint64_t first = (uint64_t)g.slot * VirtualGeometry::PAGE_VERTICES;
				const uint64_t pool_vertices = (uint64_t)pool->slot_count * VirtualGeometry::PAGE_VERTICES;
				data += (size_t)info.size_words * 4;
				rd->buffer_update(pool->vertex_buffer, first * pool->position_stride, n * pool->position_stride, data);
				data += n * pool->position_stride;
				if (pool->normal_stride) {
					rd->buffer_update(pool->vertex_buffer, pool_vertices * pool->position_stride + first * pool->normal_stride, n * pool->normal_stride, data);
					data += n * pool->normal_stride;
				}
				if (pool->attribute_stride) {
					rd->buffer_update(pool->attribute_buffer, first * pool->attribute_stride, n * pool->attribute_stride, data);
				}
			}
			continue;
		}
		if (g.vertex_data == nullptr) {
			continue;
		}
		const Pool *pool = g.surface->pool;
		const uint64_t n = g.surface->view.pages[g.page].vertex_count;
		if (n == 0) {
			continue;
		}
		const uint64_t first = (uint64_t)g.slot * VirtualGeometry::PAGE_VERTICES;
		const uint64_t pool_vertices = (uint64_t)pool->slot_count * VirtualGeometry::PAGE_VERTICES;
		const uint8_t *data = gather_scratch.ptr() + g.scratch_offset;
		rd->buffer_update(pool->vertex_buffer, first * pool->position_stride, n * pool->position_stride, data);
		data += n * pool->position_stride;
		if (pool->normal_stride) {
			rd->buffer_update(pool->vertex_buffer, pool_vertices * pool->position_stride + first * pool->normal_stride, n * pool->normal_stride, data);
			data += n * pool->normal_stride;
		}
		if (pool->attribute_stride && g.attribute_data) {
			rd->buffer_update(pool->attribute_buffer, first * pool->attribute_stride, n * pool->attribute_stride, data);
		}
	}
	if (failed) {
		// A page that could not be read leaves its slot, and so does every resident page that depends on it, however far down
		// (they are drawn from their stand-ins until the pages are asked for again).
		WARN_PRINT_ONCE("Virtual geometry: a page could not be read from its page file (the file changed or is damaged); the detail it holds stays coarse. Reimport the scene.");
		for (const PendingGather &g : inflight_gathers) {
			if (g.from_file && !g.read_ok) {
				stat_disk_failures++;
				if (g.surface->table[g.page] == g.slot) {
					_evict_closure(g.surface, g.page);
				}
			}
		}
	}
	for (const PendingGather &g : inflight_gathers) {
		if (g.surface->table[g.page] == g.slot) {
			_set_table_entry(g.surface, g.page, g.slot);
		}
	}
	inflight_gathers.clear();
}

void VirtualGeometryRD::get_vertex_array(const Draw &p_draw, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, RID &r_vertex_array, RD::VertexFormatID &r_vertex_format) {
	Pool *pool = p_draw.vertex_pool;
	ERR_FAIL_NULL(pool);
	MutexLock lock(pool->arrays_mutex);
	for (const Pool::ArrayVersion &v : pool->arrays) {
		if (v.input_mask == p_input_mask && v.motion_vectors == p_input_motion_vectors && v.point_size == p_point_size_emulated) {
			r_vertex_array = v.array;
			r_vertex_format = v.format;
			return;
		}
	}
	Pool::ArrayVersion v;
	v.input_mask = p_input_mask;
	v.motion_vectors = p_input_motion_vectors;
	v.point_size = p_point_size_emulated;
	v.array = MeshStorage::get_singleton()->mesh_format_vertex_array_create(pool->format, pool->vertex_buffer, pool->attribute_buffer, pool->slot_count * VirtualGeometry::PAGE_VERTICES, p_input_mask, p_input_motion_vectors, p_point_size_emulated, v.format);
	pool->arrays.push_back(v);
	r_vertex_array = v.array;
	r_vertex_format = v.format;
}

void VirtualGeometryRD::_feedback_done(const PackedByteArray &p_data, int64_t p_surface_id, int64_t p_frame) {
	if (!singleton) {
		return;
	}
	HashMap<uint64_t, SurfaceGPU *>::Iterator found = singleton->surfaces_by_id.find((uint64_t)p_surface_id);
	if (!found) {
		return;
	}
	SurfaceGPU *s = found->value;
	if ((uint64_t)p_frame < s->feedback_frame || p_data.size() != (int64_t)(s->feedback_cpu.size() * sizeof(uint32_t))) {
		return;
	}
	memcpy(s->feedback_cpu.ptr(), p_data.ptr(), p_data.size());
	s->feedback_frame = (uint64_t)p_frame;
}

// Reads the report that came back for this surface: which pages the cull asked for and which it drew from.
void VirtualGeometryRD::_stream_surface(SurfaceGPU *p_surface, uint64_t p_frame) {
	if (!p_surface->streamed || p_surface->feedback_frame == p_surface->feedback_read_frame) {
		return;
	}
	p_surface->feedback_read_frame = p_surface->feedback_frame;
	const uint32_t pages = p_surface->page_count;
	const uint32_t *requests = p_surface->feedback_cpu.ptr();
	const uint32_t *uses = requests + pages;
	const uint32_t window = 12;
	const uint32_t now = (uint32_t)p_frame + 1;

	// Which pages were drawn from lately, for the eviction order.
	for (uint32_t i = 0; i < pages; i++) {
		const uint32_t slot = p_surface->table[i];
		if (slot != NO_SLOT && uses[i]) {
			Slot &s = p_surface->pool->slots[slot];
			s.last_used = MAX(s.last_used, (uint64_t)uses[i]);
		}
	}

	// The pages asked for and not here, with the ones they need first, coarsest first.
	LocalVector<uint32_t> wanted;
	for (uint32_t i = 0; i < pages; i++) {
		if (requests[i] && now - requests[i] <= window && p_surface->table[i] == NO_SLOT) {
			wanted.push_back(i);
		}
	}
	if (wanted.is_empty()) {
		return;
	}
	struct ByLevel {
		const VirtualGeometry::PageInfo *pages = nullptr;
		bool operator()(uint32_t a, uint32_t b) const {
			return pages[a].max_level != pages[b].max_level ? pages[a].max_level > pages[b].max_level : a < b;
		}
	};
	{
		SortArray<uint32_t, ByLevel> sorter;
		sorter.compare.pages = p_surface->view.pages;
		sorter.sort(wanted.ptr(), wanted.size());
	}
	for (uint32_t page : wanted) {
		if (!_load_closure(p_surface, page, p_frame, false)) {
			break;
		}
	}
}

// Loads a page and, before it, every page it needs that is not here.
bool VirtualGeometryRD::_load_closure(SurfaceGPU *p_surface, uint32_t p_page, uint64_t p_frame, bool p_force) {
	LocalVector<uint32_t> order;
	LocalVector<uint32_t> stack;
	LocalVector<uint8_t> queued;
	queued.resize_initialized(p_surface->page_count);
	stack.push_back(p_page);
	while (!stack.is_empty()) {
		const uint32_t page = stack[stack.size() - 1];
		if (queued[page] || p_surface->table[page] != NO_SLOT) {
			stack.resize(stack.size() - 1);
			continue;
		}
		const VirtualGeometry::PageInfo &info = p_surface->view.pages[page];
		bool pending = false;
		for (uint32_t d = 0; d < info.dep_count; d++) {
			const uint32_t dep = p_surface->view.deps[info.dep_first + d];
			if (!queued[dep] && p_surface->table[dep] == NO_SLOT) {
				stack.push_back(dep);
				pending = true;
			}
		}
		if (!pending) {
			queued[page] = 1;
			order.push_back(page);
			stack.resize(stack.size() - 1);
		}
	}
	for (uint32_t page : order) {
		if (!_load_page(p_surface, page, p_frame, p_force)) {
			return false;
		}
	}
	return true;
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
		const float distance = p_view.orthogonal ? 1.0f : MAX((p_instance.transform.origin - p_view.camera_position).length() - radius, p_view.z_near);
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
	const float near_distance = MAX(distance - radius, p_view.z_near);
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

	// Streaming: act on what the GPU reported a few frames ago, before this frame's cull looks at the page tables.
	const uint64_t frame_now = RSG::rasterizer->get_frame_number();
	if (stream_frame != frame_now) {
		stream_frame = frame_now;
		stream_upload_used = 0;
		_finish_gathers();
		if (budget_changed) {
			budget_changed = false;
			_shrink_pools();
		}
		for (const KeyValue<uint64_t, SurfaceGPU *> &kv : surfaces_by_id) {
			_stream_surface(kv.value, frame_now);
		}
		_start_gathers();
		if (print_statistics) {
			_sample_utilisation();
		}
	}

	struct Item {
		SurfaceGPU *surface;
		uint32_t instance;
	};
	LocalVector<Item> items;
	for (uint32_t i = 0; i < p_instances.size(); i++) {
		SurfaceGPU *s = _get_surface(p_instances[i].surface);
		if (s && p_instances[i].view_index < p_views.size()) {
			s->culled_frame = frame_now; // Its pages stay until this frame's draws have read them.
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
	uint64_t estimated_triangles = 0;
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
		if (s->partial) {
			// A coarse cluster can stand in for finer ones that are not resident, so the level run does not hold.
			g.cluster_first = 0;
			g.cluster_count = s->cluster_count;
		}
		// A cut holds no more clusters than the levels it can come from do.
		g.region_capacity = MAX(1u, MIN(_region_capacity(p_context, s, ci, g.max_scale, p_views[ci.view_index]), g.cluster_count));
		g.count_slot = k;
		g.view_index = ci.view_index;
		{
			// What the instance can need of the transient index buffer: about two triangles for each pixel it covers (at
			// most all of the mesh), so the first frame, before the GPU's own count is known, has room.
			const View &v = p_views[ci.view_index];
			const float radius = s->radius * g.max_scale;
			const float distance = v.orthogonal ? 1.0f : MAX((ci.transform.origin - v.camera_position).length() - radius, v.z_near);
			const float pixels = radius * v.pixel_scale / distance;
			const float area = 3.1416f * pixels * pixels / MAX(v.error_threshold * v.error_threshold, 0.01f);
			estimated_triangles += (uint64_t)MIN(2.0f * area, (float)s->source_triangle_count);
		}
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
		d.vertex_pool = (s->streamed && s->pool->vertices) ? s->pool : nullptr;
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
	buffer.index_wanted = MAX(buffer.index_wanted, (uint32_t)MIN(estimated_triangles * 3 + estimated_triangles * 3 / 4, (uint64_t)max_visible_indices));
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
		v.camera_near[3] = view.z_near;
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
				RD::Uniform u_pool(RD::UNIFORM_TYPE_STORAGE_BUFFER, 10, s->streamed ? s->pool->pages : s->dedicated_pool);
				RD::Uniform u_index(RD::UNIFORM_TYPE_STORAGE_BUFFER, 11, buffer.index_buffer);
				RD::Uniform u_table(RD::UNIFORM_TYPE_STORAGE_BUFFER, 12, s->page_table);
				RD::Uniform u_feedback(RD::UNIFORM_TYPE_STORAGE_BUFFER, 13, s->feedback);
				rd->compute_list_bind_uniform_set(list, cache->get_cache(shader_rid, 0, u_clusters, u_instances, u_commands, u_counts, u_view, u_stats, u_hzb, u_tasks, u_work, u_args, u_pool, u_index, u_table, u_feedback), 0);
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
			pc.frame = (uint32_t)frame_now + 1;
			pc.partial = s->partial ? 1 : 0;
			pc.page_count = s->page_count;
			pc.pooled_vertices = (s->streamed && s->pool->vertices) ? 1 : 0;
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

	// What the cull wanted and drew, page by page, for the surfaces that are not wholly resident: it comes back a few frames
	// later and drives the loads. The camera's cull reads it, after the shadow views that came before it in the frame.
	if (p_context == CONTEXT_CAMERA) {
		SurfaceGPU *last = nullptr;
		for (const Item &item : items) {
			if (item.surface != last && item.surface->streamed && item.surface->partial) {
				last = item.surface;
				rd->buffer_get_data_async(item.surface->feedback, callable_mp_static(&VirtualGeometryRD::_feedback_done).bind((int64_t)item.surface->id, (int64_t)frame_now), 0, item.surface->page_count * 2 * sizeof(uint32_t));
			}
			last = item.surface;
		}
	}

	// What was drawn comes back a few frames later, for the rendering info and the statistics.
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	rd->buffer_get_data_async(buffer.stats_buffer, callable_mp_static(&VirtualGeometryRD::_stats_readback_done).bind((int64_t)p_stats_key, (int64_t)p_context, (int64_t)frame, (int64_t)items.size()), 0, STATS_WORDS * sizeof(uint32_t));
	frame_counter++;
	if (print_statistics && frame_counter % 120 == 0) {
		const StreamingStats ss = get_streaming_stats();
		print_line(vformat("VG streaming: %d of %d pages resident, %d of %d pool slots used (%d of %d KB, %d KB of vertices, budget %d KB, %d pools), %d loads, %d evictions", (int)ss.resident_pages, (int)ss.total_pages, (int)ss.pool_slots_used, (int)ss.pool_slots, (int)(ss.pool_bytes_used / 1024), (int)(ss.pool_bytes / 1024), (int)(ss.vertex_pool_bytes / 1024), (int)(ss.budget_bytes / 1024), (int)ss.pools, (int)ss.loads, (int)ss.evictions));
		print_line(vformat("VG vertices: %d of %d in use (%.1f%%), mean use %.1f%%, mean %.1f pages resident", (int)ss.vertices_used, (int)ss.vertex_capacity, ss.vertex_capacity ? 100.0 * ss.vertices_used / ss.vertex_capacity : 0.0, 100.0 * ss.utilisation_mean, ss.resident_mean));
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
		if (d.vertex_pool) {
			get_vertex_array(d, 1, false, false, vertex_array, vertex_format);
		} else {
			mesh_storage->mesh_surface_get_vertex_arrays_and_format(d.surface, 1, false, false, vertex_array, vertex_format);
		}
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
