/**************************************************************************/
/*  virtual_geometry_rd.h                                                 */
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

#pragma once

#include "core/math/plane.h"
#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/virtual_geometry/virtual_geometry_cull.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/virtual_geometry/virtual_geometry_debug.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/virtual_geometry/virtual_geometry_hzb.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/virtual_geometry_data.h"
#include "servers/rendering/virtual_geometry_ranges.h"

namespace RendererRD {

// Virtualized geometry on the RenderingDevice renderers (native Vulkan Forward+ only; see TASKS.md 2.72).
//
// A mesh surface that carries a cluster DAG (servers/rendering/virtual_geometry_data.h) stays an ordinary element of
// the scene's opaque render list, so its material and lighting are the normal ones. Before the passes, cull() runs a
// compute shader over every (instance, cluster) pair and writes the clusters to draw as indirect commands, one region
// per instance, with a count the draw reads on the GPU. The scene renderer then draws that region instead of the
// surface's normal index buffer, from the same vertex buffers.
//
// The same cull serves the shadow maps. Each instance names the view it is drawn in (the camera, or the light of one
// shadow map), so every shadow view of a frame goes through a single call. The camera and the shadow views keep
// separate buffers (CONTEXT_*), because the shadow passes draw between the camera's cull and the camera's draws.
class VirtualGeometryRD {
public:
	struct Pool;

	// The GPU copy of one surface's DAG. Owned by the mesh surface (freed by free_surface_data()).
	struct SurfaceGPU {
		bool valid = false;
		RID clusters;
		RID tasks; // The groups of clusters the cull tests as a whole first.
		RID page_table; // Per page, the slot of the pool it is in, or NO_SLOT.
		RID feedback; // Per page, the frame the cull last asked for it (first half) and last drew from it (second half).
		RID dedicated_pool; // Where the pages are when streaming is off (the page table is then the identity).
		bool streamed = false; // Its pages live in a shared pool and come and go.
		Pool *pool = nullptr; // The pool its pages live in when streamed.
		void *mesh_surface = nullptr; // RendererRD::MeshStorage::Mesh::Surface *, for the vertex data of its pages.
		// The page file its pages are read from (owned by the mesh surface), or null when the blob holds them. `view.payload`
		// is then null: a page's words, and the vertices it lists, come out of its record in the file (see _start_gathers()).
		const VirtualGeometry::PageFile *page_file = nullptr;
		uint64_t culled_frame = UINT64_MAX; // The last frame a cull drew from its pages: none of them may go before the frame ends.
		bool partial = false; // Some pages are not resident: coarser clusters may stand in for finer ones.
		uint64_t id = 0;
		Vector<uint8_t> blob; // Keeps the data `view` points into alive.
		VirtualGeometry::View view;
		LocalVector<uint32_t> table; // The page table as the CPU knows it.
		LocalVector<uint32_t> dependents; // Per page, how many resident pages depend on it.
		uint32_t resident_pages = 0;
		LocalVector<uint32_t> feedback_cpu; // The latest report that came back.
		uint64_t feedback_frame = 0;
		uint64_t feedback_read_frame = 0;
		uint32_t page_count = 0;
		uint32_t task_count = 0;
		uint32_t cluster_count = 0;
		uint32_t leaf_cluster_count = 0;
		uint32_t level_count = 0;
		uint32_t source_triangle_count = 0;
		float radius = 0.0f; // Around the surface's origin, in object space, of every sphere the clusters carry.

		// The clusters of a level sit together in the array (the builder appends level by level). What a level's
		// errors span tells, for an instance and a view, which levels can hold a cluster that is drawn at all.
		struct LevelRange {
			uint32_t first = 0;
			uint32_t count = 0;
			float min_self_error = 0.0f;
			float max_parent_error = 0.0f; // FLT_MAX for a level that has a cluster nothing replaces.
		};
		LocalVector<LevelRange> levels;
	};

	struct CullInstance {
		void *surface = nullptr; // RendererRD::MeshStorage::Mesh::Surface *
		Transform3D transform;
		uint32_t list_index = 0; // The element's index in the render list.
		uint32_t base_index = 0; // Its index in the scene's instance data (the draw's firstInstance).
		uint32_t view_index = 0; // The view it is drawn in, in the array given to cull().
		// Skinned or blend-shaped: the surface is drawn from the vertex buffer its mesh instance deforms, so the clusters' bounds,
		// which are the bind pose's, say nothing sure about where they are (see TASKS.md 2.72, phase 3g).
		bool deformed = false;
		// The same from frame to frame for the same instance and surface (0: the surface's pointer stands in). Its region's size
		// is learnt under this key, with the view and the viewport (see RegionNeed).
		uint64_t key = 0;
	};

	// Which set of buffers a cull works in.
	enum Context {
		CONTEXT_CAMERA,
		CONTEXT_SHADOW,
		CONTEXT_MOTION, // The moving surfaces, drawn in a pass of their own after the camera's.
		CONTEXT_MAX,
	};

	struct View {
		Plane planes[6]; // Outward normals, as Projection::get_projection_planes() returns them.
		Vector3 camera_position;
		float z_near = 0.05f; // Not "near": a macro on Windows.
		float pixel_scale = 1.0f; // Pixels per unit at distance 1 (per unit when orthographic).
		bool orthogonal = false;
		float error_threshold = 1.0f; // Pixels.
	};

	struct Draw {
		RID index_array;
		RID command_buffer;
		RID count_buffer;
		uint32_t command_offset = 0; // Bytes.
		uint32_t count_offset = 0; // Bytes.
		uint32_t max_draw_count = 0;
		uint32_t cluster_count = 0; // In the surface's DAG: for statistics.
		// For the debug view, which draws the elements itself.
		void *surface = nullptr;
		Transform3D transform;
		RID clusters;
		uint32_t level_count = 0;
		// When the cull's indices point into a vertex pool rather than the surface's own vertex buffer (the vertices are
		// streamed too): the pool, for get_vertex_array().
		Pool *vertex_pool = nullptr;
	};

	struct Result {
		LocalVector<int32_t> draw_for_element; // By render list index, -1 when the element draws normally.
		LocalVector<Draw> draws;
		bool is_empty() const { return draws.is_empty(); }
	};

	static constexpr uint32_t COMMAND_STRIDE = 20; // VkDrawIndexedIndirectCommand.
	static constexpr float DEFORMED_MARGIN = 0.5f; // Of the surface's radius: see CullInstance::deformed.
	static constexpr uint32_t STATS_WORDS = 24; // The cull's counters (see the shader).

private:
	struct InstanceGPU {
		float xform[12];
		float max_scale;
		uint32_t base_index;
		uint32_t region_offset;
		uint32_t region_capacity;
		uint32_t count_slot;
		uint32_t view_index;
		uint32_t cluster_first; // The clusters this instance tests: those of the levels that can be drawn in its view.
		uint32_t cluster_count;
		float margin; // Deformed: how much nearer to the camera than the bind pose a cluster may be (world units).
		uint32_t flags; // FLAG_*
		float error_scale; // The view's error threshold is this many times bigger for this instance (see RegionNeed).
		uint32_t pad1;
	};
	static_assert(sizeof(InstanceGPU) == 96, "Must match the shader.");
	enum InstanceFlags {
		INSTANCE_FLAG_DEFORMED = 1, // No frustum or depth pyramid test of a cluster's bind pose bounds; distances are shortened by the margin.
	};

	struct ViewGPU {
		float planes[6][4];
		float camera_near[4];
		float params[4];
		float prev_viewproj[16];
		float hzb[4];
	};
	static_assert(sizeof(ViewGPU) == 208, "Must match the shader.");

	struct HZBPushConstant {
		int32_t dest_size[2];
		int32_t source_size[2];
		uint32_t copy;
		uint32_t pad[3];
	};

	// What the culling of a viewport left for the next frame: the depth buffer it renders holds this frame's depth
	// at the next frame's start, seen through this matrix.
	struct HZBState {
		uint64_t frame = 0;
		float viewproj[16];
		Size2i size;
		// The pyramid built this frame, for whoever asks next (a frame builds it once).
		uint64_t built_frame = UINT64_MAX;
		RID built_texture;
		float built_prev_viewproj[16];
		uint32_t built_mips = 1;
		Size2i built_size;
	};
	HashMap<ObjectID, HZBState> hzb_states;
	VirtualGeometryHzbShaderRD hzb_shader;
	RID hzb_shader_version;
	RID hzb_pipeline;
	void _dispatch_depth_pyramid(RenderSceneBuffersRD *rb, const Size2i &size, const Size2i &pyramid, uint32_t mips);
	bool occlusion_enabled = true;

	struct PushConstant {
		uint32_t instance_first;
		uint32_t instance_count;
		uint32_t task_first; // The first task this dispatch covers,
		uint32_t task_total; // and how many tasks the surface has in all.
		uint32_t debug; // 1: the draw's firstInstance is the cluster's index, for the debug view.
		uint32_t mode; // 0: test the tasks, 1: test the clusters of the tasks that passed, 2: test every cluster (no tasks).
		uint32_t work_offset; // Where this dispatch's list of passing tasks starts, and which dispatch-argument entry counts them.
		uint32_t args_index;
		uint32_t index_capacity; // The size of the transient index buffer, in indices.
		uint32_t frame; // A stamp for the feedback (never 0).
		uint32_t partial; // 1 when some pages of the surface are not resident.
		uint32_t page_count;
		uint32_t pooled_vertices; // 1 when the surface's vertices are in the vertex pool (see Pool).
		uint32_t histogram; // 1: the cull counts triangles by estimated size into the statistics (GODOT_VG_STATS).
		uint32_t pad[2];
	};
	static_assert(sizeof(PushConstant) == 64, "Must match the shader.");

	struct DebugPushConstant {
		float projection[16];
		float xform[12];
		uint32_t mode;
		uint32_t level_count;
		uint32_t pad[2];
	};
	static_assert(sizeof(DebugPushConstant) == 128, "Must match the debug shader.");

	static VirtualGeometryRD *singleton;

	VirtualGeometryCullShaderRD shader;
	RID shader_version;
	RID pipeline;
	bool shaders_ready = false; // The shader groups are on and the pipelines made.
	void _ensure_shaders();

	VirtualGeometryDebugShaderRD debug_shader;
	RID debug_shader_version;
	PipelineCacheRD debug_pipeline;

	struct Buffers {
		RID instance_buffer;
		uint32_t instance_buffer_capacity = 0; // In instances.
		RID command_buffer;
		uint32_t command_buffer_capacity = 0; // In commands.
		uint32_t command_low_culls = 0; // Culls in a row that used under a third of it.
		uint32_t command_used = 0; // What the latest cull used of it.
		RID count_buffer;
		uint32_t count_buffer_capacity = 0; // In counts.
		RID view_buffer;
		uint32_t view_buffer_capacity = 0; // In views.
		RID work_buffer; // The tasks that passed the first pass of the cull.
		uint32_t work_buffer_capacity = 0; // In entries.
		RID args_buffer; // The indirect dispatch of the second pass, one per first pass.
		uint32_t args_buffer_capacity = 0; // In dispatches.
		RID stats_buffer;
		RID index_buffer; // The 32-bit indices of the clusters drawn this frame, written by the cull, read by the draws.
		RID index_array;
		uint32_t index_capacity = 0; // In indices.
		uint32_t index_wanted = 0; // What the GPU's last report says it needed.
		RID dummy_buffer; // Stands in for the dispatch arguments in the second pass, which reads them as an indirect dispatch instead.
	};
	Buffers buffers[CONTEXT_MAX];

	// The ceilings of a region (the project settings): a region grows to what the GPU counted, up to these.
	uint32_t max_clusters_per_instance = 65536;
	uint32_t max_clusters_per_shadow_view = 65536;
	// The room a region starts with, before the GPU has said what it needs: the estimate from the instance's size in the
	// view, up to this. Rocks that came into a shadow cascade overflowed every few frames at 2048.
	static constexpr uint32_t INITIAL_CLUSTERS = 8192;
	// How long a region keeps the most it needed before it may shrink to what it needs now, in frames.
	static constexpr uint64_t REGION_NEED_HOLD_FRAMES = 120;
	static constexpr uint32_t COMMAND_SHRINK_CULLS = 240; // Culls in a row under a third of the command buffer before it shrinks.

	// What one instance's region in one view needed, from the GPU's own count (the count buffer, read back a few frames
	// later). Which clusters a full region leaves out depends on the order of the GPU's atomics, so they flicker: the region
	// grows to the count, and past the ceiling the instance's error threshold is raised until its cut fits, so it draws a
	// little coarser rather than with holes.
	struct RegionNeed {
		uint32_t need = 0; // The most clusters it wanted lately (0: no count has come back yet).
		uint64_t need_frame = 0; // The frame of that count.
		uint64_t seen_frame = 0; // The last frame it was culled.
		float error_scale = 1.0f;
	};
	HashMap<uint64_t, RegionNeed> region_needs[CONTEXT_MAX];
	// A cull's count readback on its way: which region each count is for, and the error scale it was counted at.
	struct PendingCounts {
		uint32_t context = 0;
		uint64_t frame = 0;
		LocalVector<uint64_t> keys;
		LocalVector<float> error_scales;
	};
	HashMap<uint64_t, PendingCounts> pending_counts;
	uint64_t pending_counts_serial = 0;
	static void _counts_readback_done(const PackedByteArray &p_data, int64_t p_serial);
	static uint64_t _region_key(const CullInstance &p_instance, uint64_t p_stats_key);
	uint32_t _region_ceiling(Context p_context) const { return p_context == CONTEXT_SHADOW ? max_clusters_per_shadow_view : max_clusters_per_instance; }
	uint32_t max_visible_indices = 48000000;
	void _ensure_index_buffer(Buffers &r_buffers);

	// Streaming. The pages of the surfaces that stream share pools: storage buffers that grow by doubling while the budget
	// allows. A page is loaded when the cull asks for it (the report comes back from the GPU a few frames late), after the
	// pages it depends on, and an unused page nothing depends on is evicted to make room.
	//
	// A page takes only what it needs. Its words (the clusters' tables and triangles) are a run of the pool's page buffer, and,
	// for a surface whose vertices stream too (MeshStorage keeps its vertex data in system memory and makes no buffers of its
	// own), the vertices it lists are a run of the pool's vertex buffers, laid out as the surface's are. A
	// VirtualGeometryRanges allocator hands out each kind of run, so a page of 600 vertices does not hold the room of 2048
	// (phase 3f; a page with fixed sized slots, as before, is GODOT_VG_FIXED_SLOTS). The page table gives the cull each
	// resident page's runs, its indices then point into the pool, and the draw binds the pool's vertex array instead of the
	// surface's. Every other surface uses the pool without vertices (key 0), and its indices point into its own vertex buffer.
	static constexpr uint32_t NO_SLOT = 0xffffffffu;
	static constexpr uint32_t PAGE_BYTES = VirtualGeometry::PAGE_WORDS * 4;
	struct Slot {
		SurfaceGPU *surface = nullptr;
		uint32_t page = 0;
		uint32_t word_run = 0; // Its run of the page buffer: where it starts and how long it is, in words.
		uint32_t word_count = 0;
		uint32_t word_lead = 0; // Where the page's words start in the run: the vertex list's words are not stored (see _load_page()).
		uint32_t vertex_base = 0; // Its run of the vertex pool, in vertices (a pool with vertices only).
		uint32_t vertex_count = 0;
		bool words_ready = false; // What is in the pool buffers for it: the words (written when it loads, or with its vertices
		bool vertices_ready = false; // from a page file), the vertices (written a frame later), and its page table entry.
		bool on_gpu = false;
		uint64_t last_used = 0;
		uint64_t protect_frame = 0; // Not to be evicted in this frame: loaded, or a page the loads of this frame need.
	};

public:
	struct Pool {
		uint64_t format = 0; // The vertex format of its surfaces; 0 for the pool without vertices.
		bool vertices = false;
		uint32_t position_stride = 0; // Bytes per vertex, in the position block, the normal and tangent block (both in
		uint32_t normal_stride = 0; // the vertex buffer, one after the other) and the attribute buffer.
		uint32_t attribute_stride = 0;
		uint32_t vertex_stride = 0; // The three strides together: what a vertex takes in the pool.
		// What the pool holds and what is taken of it. A slot is only a handle for a resident page (the memory is in the runs),
		// so the handles are made as pages need them.
		uint32_t word_capacity = 0;
		uint32_t vertex_capacity = 0;
		VirtualGeometryRanges word_ranges;
		VirtualGeometryRanges vertex_ranges;
		// The pages' averages (words, vertices) of the surfaces using the pool: the proportions it grows in.
		double demand_words = 0.0;
		double demand_vertices = 0.0;
		uint64_t demand_pages = 0;
		uint64_t compactions = 0; // Times the runs of a buffer were packed together to make room for a page.
		uint64_t compacted_frame = UINT64_MAX; // The frame that last did one.
		RID pages; // The slots of pages (the cull's binding 10).
		RID vertex_buffer;
		RID attribute_buffer;
		LocalVector<Slot> slots;
		LocalVector<uint32_t> free_slots;
		LocalVector<uint32_t> victim_queue; // Slots to evict next, the least recently used last.
		// The vertex arrays over the vertex buffers, one per input mask the draws ask for; remade when the pool grows.
		struct ArrayVersion {
			uint64_t input_mask = 0;
			bool motion_vectors = false;
			bool point_size = false;
			RID array;
			RD::VertexFormatID format = RD::INVALID_ID;
		};
		LocalVector<ArrayVersion> arrays;
		Mutex arrays_mutex;
		uint64_t get_bytes() const { return (uint64_t)word_capacity * 4 + (uint64_t)vertex_stride * vertex_capacity; }
		uint32_t get_resident_count() const { return slots.size() - free_slots.size(); }
	};

private:
	bool streaming = true;
	bool stream_vertices = true;
	bool deformed_enabled = true;
	bool deformed_bind_bounds = false; // GODOT_VG_DEFORMED_BOUNDS=1: test a deformed instance's clusters against the bind pose's bounds, as a static one (the test tier's control).
	uint64_t budget_bytes = 256 * 1024 * 1024;
	uint64_t upload_bytes_per_frame = 4 * 1024 * 1024;
	HashMap<uint64_t, Pool *> pools;
	uint64_t _get_pools_bytes() const;
	Pool *_get_pool(uint64_t p_format, bool p_vertices);
	void _free_pool_buffers(Pool *p_pool);
	HashMap<uint64_t, SurfaceGPU *> surfaces_by_id;
	uint64_t next_surface_id = 1;
	uint64_t stream_frame = UINT64_MAX; // The frame the streaming was last updated for.
	uint64_t stat_loads = 0;
	uint64_t stat_evictions = 0;
	double stat_utilisation_sum = 0.0; // Over the streaming steps with a vertex pool, for the statistics.
	double stat_resident_sum = 0.0;
	uint64_t stat_samples = 0;
	void _sample_utilisation();
	uint64_t stat_disk_reads = 0;
	uint64_t stat_disk_bytes = 0;
	uint64_t stat_disk_failures = 0;
	void _evict_closure(SurfaceGPU *p_surface, uint32_t p_page);
	bool warned_pool_full = false;
	bool budget_changed = false; // A smaller budget waits for the next frame's streaming step to shrink the pools.
	void _shrink_pools();
	void _resize_words(Pool *p_pool, uint32_t p_capacity, bool p_repack);
	void _resize_vertices(Pool *p_pool, uint32_t p_capacity, bool p_repack);
	void _compact_words(Pool *p_pool);
	void _compact_vertices(Pool *p_pool);
	void _note_pool_demand(Pool *p_pool, const VirtualGeometry::View &p_view);
	void _get_pool_unit(const Pool *p_pool, double &r_words, double &r_vertices, double &r_bytes) const;
	double pool_headroom = 1.0; // GODOT_VG_POOL_HEADROOM: how much more room than the pages' average a pool grows each slot's worth by.
	uint64_t stat_compactions = 0;
	bool _grow_pool(Pool *p_pool, uint32_t p_pages, uint32_t p_min_words, uint32_t p_min_vertices);
	uint32_t _acquire_slot(Pool *p_pool, uint64_t p_frame, uint32_t p_words, uint32_t p_vertices, uint32_t &r_word_run, uint32_t &r_vertex_base);
	uint32_t _pick_victim(Pool *p_pool, uint64_t p_frame, uint32_t p_min_words, uint32_t p_min_vertices);
	void _release_slot_runs(Pool *p_pool, uint32_t p_slot);
	bool fixed_words = false; // GODOT_VG_FIXED_SLOTS: a page takes a whole slot's words, or a whole slot's vertices (as before phase 3f).
	bool fixed_vertices = false;
	uint32_t _words_for(const Pool *p_pool, const VirtualGeometry::PageInfo &p_info) const;
	uint32_t _vertices_for(const Pool *p_pool, const VirtualGeometry::PageInfo &p_info) const;
	// A page whose vertices are still to be copied into its slot (see _start_gathers()).
	struct PendingGather {
		SurfaceGPU *surface = nullptr;
		uint32_t page = 0;
		uint32_t slot = 0;
		size_t scratch_offset = 0;
		const uint8_t *vertex_data = nullptr;
		const uint8_t *attribute_data = nullptr;
		// A page of a page file: the worker reads its whole record into the scratch memory (the page's words, then its
		// vertices in the pool's layout), and _finish_gathers() uploads both.
		bool from_file = false;
		uint64_t read_bytes = 0;
		bool read_ok = false;
	};
	LocalVector<PendingGather> pending_gathers; // Queued by this frame's loads.
	LocalVector<PendingGather> inflight_gathers; // Being copied by the worker threads (read by them: never resized meanwhile).
	WorkerThreadPool::GroupID gather_group = WorkerThreadPool::INVALID_TASK_ID;
	uint8_t *gather_out = nullptr;
	void _gather_page_vertices(SurfaceGPU *p_surface, uint32_t p_page, uint32_t p_slot);
	void _start_gathers();
	void _finish_gathers();
	static void _gather_one(void *p_userdata, uint32_t p_index);
	LocalVector<uint8_t> gather_scratch;
	bool _load_page(SurfaceGPU *p_surface, uint32_t p_page, uint64_t p_frame, bool p_force);
	bool _load_closure(SurfaceGPU *p_surface, uint32_t p_page, uint64_t p_frame, bool p_force);
	uint64_t stream_upload_used = 0; // Bytes uploaded in the frame being streamed.
	void _evict_page(SurfaceGPU *p_surface, uint32_t p_page);
	bool _can_evict(const Slot &p_slot, uint64_t p_frame) const;
	void _set_table_entry(SurfaceGPU *p_surface, uint32_t p_page, uint32_t p_slot);
	void _stream_surface(SurfaceGPU *p_surface, uint64_t p_frame);
	void _release_surface(SurfaceGPU *p_surface);
	void _update_partial(SurfaceGPU *p_surface);
	static void _feedback_done(const PackedByteArray &p_data, int64_t p_surface_id, int64_t p_frame);
	bool print_statistics = false;
	// Measurement only (GODOT_VG_DROP_TINY=<square pixels>, GODOT_VG_DROP_CTX=<mask of camera 1, shadow 2, motion 4>): the cull leaves out
	// clusters whose triangles average under this area, to read off what a software rasteriser of them could save.
	float drop_tiny_area = 0.0f;
	uint32_t drop_tiny_contexts = 7;
	bool use_hierarchy = true;
	uint64_t frame_counter = 0;

	bool enabled = true;
	float error_threshold = 1.0f;
	float shadow_error_threshold = 2.0f;

	// What the GPU says it drew: the cull counts clusters and triangles into a small buffer, read back a few frames
	// late. A viewport's key (its render info) finds the totals of its last frames.
	struct StatsCounter {
		uint64_t frame = 0; // The frame being summed.
		uint64_t accum = 0; // Its triangles so far (a context can cull more than once in a frame).
		uint64_t last = 0; // The frame before's.
	};
	struct ViewportStats {
		StatsCounter counters[CONTEXT_MAX];
	};
	HashMap<uint64_t, ViewportStats> viewport_stats;
	static void _stats_readback_done(const PackedByteArray &p_data, int64_t p_key, int64_t p_context, int64_t p_frame, int64_t p_instances);

	SurfaceGPU *_get_surface(void *p_surface);
	// How many commands an instance's region holds: all a cut can need in the camera's view, an estimate from the
	// instance's size on the shadow map for a shadow view (memory would be wasted on the many small ones).
	uint32_t _region_capacity(Context p_context, const SurfaceGPU *p_surface, const CullInstance &p_instance, float p_max_scale, const View &p_view, float p_margin) const;
	// The clusters worth testing for an instance in a view: a run of levels (empty when nothing of it can be drawn).
	static void _cluster_range(const SurfaceGPU *p_surface, const CullInstance &p_instance, float p_max_scale, const View &p_view, float p_margin, uint32_t &r_first, uint32_t &r_count);
	static void _grow(RID &r_buffer, uint32_t &r_capacity, uint32_t p_needed, uint32_t p_element_size, bool p_indirect);

public:
	// What the streaming holds right now: pages resident and the slots in the pool, loads and evictions so far.
	struct StreamingStats {
		uint64_t resident_pages = 0;
		uint64_t total_pages = 0;
		uint64_t pool_slots = 0;
		uint64_t pool_slots_used = 0;
		uint64_t pool_bytes = 0; // Video memory the pools hold, and how much of it holds resident pages.
		uint64_t pool_bytes_used = 0;
		uint64_t vertex_pool_bytes = 0; // The part of pool_bytes in vertex pools.
		uint64_t budget_bytes = 0;
		uint64_t upload_bytes_per_frame = 0;
		uint64_t pools = 0;
		uint64_t loads = 0;
		uint64_t evictions = 0;
		uint64_t disk_reads = 0; // Pages read from a page file so far, and the bytes of their records.
		uint64_t disk_bytes = 0;
		uint64_t disk_failures = 0; // Reads that failed (the page stays unloaded).
		uint64_t cache_bytes = 0; // System memory the reads and vertex copies stage through.
		uint64_t vertex_capacity = 0; // Vertices the vertex pools' buffers hold, and how many belong to resident pages.
		uint64_t vertices_used = 0;
		uint64_t word_capacity = 0; // The same for the page buffers, in words.
		uint64_t words_used = 0;
		uint64_t vertex_largest_free = 0; // The longest run of free vertices in a vertex pool, and how many free runs there are.
		uint64_t vertex_free_runs = 0;
		uint64_t compactions = 0; // Times the runs of a buffer were packed together to make room for a page.
		double utilisation_mean = 0.0; // The mean of vertices_used / vertex_capacity over the streaming steps so far.
		double resident_mean = 0.0; // The mean number of resident pages over the same steps.
	};
	StreamingStats get_streaming_stats() const;

	// The budget of the pools, in bytes. A smaller one than the pools hold evicts the pages not in use, finest first, and
	// moves the rest together, at the start of the next frame; pages in use (and the coarsest) stay, so the pools may
	// stay over a budget too small for them.
	void set_streaming_budget(uint64_t p_bytes);
	uint64_t get_streaming_budget() const { return budget_bytes; }
	// How many bytes of pages (and their vertices) a frame may upload; 0 for no limit of its own (the engine's shared
	// streaming budget still applies). At least one page loads each frame.
	void set_streaming_upload_rate(uint64_t p_bytes_per_frame) { upload_bytes_per_frame = p_bytes_per_frame; }
	uint64_t get_streaming_upload_rate() const { return upload_bytes_per_frame; }
	bool is_streaming() const { return streaming; }
	// Whether a surface's vertices stream as well (decided when the surface is added to the mesh storage).
	bool is_streaming_vertices() const { return streaming && stream_vertices; }
	// The vertex array a draw from a vertex pool binds in place of the surface's (Draw::vertex_pool).
	void get_vertex_array(const Draw &p_draw, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, RID &r_vertex_array, RD::VertexFormatID &r_vertex_format);
	static VirtualGeometryRD *get_singleton() { return singleton; }
	// Loads the shaders and makes the pipelines now, which otherwise wait for the first pass. The shader baker calls it so that a bake holds them.
	void enable_on_demand_shaders();
	// True when this device can run it (the singleton exists only then).
	static bool is_supported() { return singleton != nullptr; }
	// Releases the GPU copy of a surface (a SurfaceGPU * kept as the surface's void *).
	static void free_surface_data(void *p_data);

	// Per viewport settings, set before each viewport renders.
	void set_settings(bool p_enabled, float p_error_threshold, float p_shadow_error_threshold) {
		enabled = p_enabled;
		error_threshold = p_error_threshold;
		shadow_error_threshold = p_shadow_error_threshold;
	}
	// Builds last frame's depth pyramid for this viewport if it is usable and returns its texture (all mips), with the
	// previous frame's view projection (to look into it) and its size. Built once a frame, whoever asks first (the
	// virtual geometry cull, the GPU-driven cull). An invalid RID when there is none: nothing is known about last
	// frame's depth (the first frame, a resize, MSAA, multiview).
	RID build_depth_pyramid(const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, float r_prev_viewproj[16], uint32_t &r_mips, Size2i &r_size);
	// The pyramid of the depth buffer as it is right now (two-phase occlusion builds it between its two passes), under the
	// same conditions on the buffers (no MSAA, one view). Does not look at, or disturb, the last-frame bookkeeping above;
	// both write one texture, so what built it last is what it holds.
	bool can_build_current_depth_pyramid(const Ref<RenderSceneBuffersRD> &p_render_buffers) const;
	RID build_current_depth_pyramid(const Ref<RenderSceneBuffersRD> &p_render_buffers, uint32_t &r_mips, Size2i &r_size);
	// Occlusion culling against the previous frame's depth (on by default).
	void set_occlusion_enabled(bool p_enabled) { occlusion_enabled = p_enabled; }
	bool is_enabled() const { return enabled; }
	// Whether skinned and blend-shaped surfaces draw through the cull (GODOT_VG_DEFORMED=0 leaves them out, for A/B runs).
	bool is_deformed_enabled() const { return deformed_enabled; }
	float get_error_threshold() const { return error_threshold; }
	// In shadow map texels.
	float get_shadow_error_threshold() const { return shadow_error_threshold; }

	// Whether a surface can be drawn this way (a valid DAG for its current vertex count).
	bool surface_is_usable(void *p_surface);

	// Chooses the clusters to draw for these instances, each in the view it names (an index into p_views).
	// p_debug makes the commands carry cluster indices for draw_debug(), which then replaces the normal draw.
	// p_render_buffers and p_view_projection (the depth corrected projection times the camera's inverse transform) let
	// it cull view 0 against the previous frame's depth; leave the buffers empty to skip occlusion culling.
	// p_stats_key names the viewport the triangle counts are kept for (see get_triangles_drawn()).
	void cull(Context p_context, const LocalVector<View> &p_views, const LocalVector<CullInstance> &p_instances, uint32_t p_list_count, bool p_debug, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, uint64_t p_stats_key, Result &r_result);

	// The triangles the GPU drew for a viewport in a context, as of a few frames ago (the counts come back
	// asynchronously). 0 until the first one has.
	uint64_t get_triangles_drawn(Context p_context, uint64_t p_stats_key) const;

	// The debug view: every culled element drawn with a flat colour per cluster (p_mode 0) or per level (1).
	// p_view_projection is the depth corrected projection times the camera's inverse transform.
	void draw_debug(RD::DrawListID p_list, RD::FramebufferFormatID p_framebuffer_format, const Result &p_result, const Projection &p_view_projection, uint32_t p_mode);

	VirtualGeometryRD();
	~VirtualGeometryRD();
};

} // namespace RendererRD
