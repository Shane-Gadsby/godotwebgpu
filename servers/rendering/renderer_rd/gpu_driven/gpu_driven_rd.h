/**************************************************************************/
/*  gpu_driven_rd.h                                                       */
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

#include "core/math/aabb.h"
#include "core/math/plane.h"
#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/shaders/gpu_driven/gpu_driven_cull.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/gpu_driven/gpu_driven_hzb.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/rendering_device.h"

namespace RendererRD {

// GPU-driven instance culling for the RenderingDevice renderers (native Vulkan Forward+ only; see TASKS.md 2.76).
//
// The scene renderer still builds and sorts its render list on the CPU, so every draw keeps its material, its pipeline
// and its place in the batching order. What the GPU decides is which instances of a draw are drawn: a compute shader
// tests each one against the view (frustum, last frame's depth, a smallest size) and the draw is told the survivors
// through a buffer the CPU never reads, so it does not know how many were drawn.
//
// Two kinds of draw. A run of mesh instances, which the renderer batches into one instanced draw: the survivors become
// the streaks of neighbours they form, one indexed indirect command each, in a multi draw indirect with the count read
// from a buffer. And one MultiMesh: the survivors' data is packed into a buffer of its own that the draw reads instead of
// the MultiMesh's, and the draw is a single indirect command whose instance count the cull wrote.
//
// Occlusion has two forms. The one-phase cull tests against the depth of the last frame, so something a moving camera
// uncovers appears a frame late. The two-phase cull (cull_begin(), then cull_finish() once the depth pre-pass has drawn what
// was visible last frame) tests against the depth of this frame instead: it draws the instances that were visible last
// frame, builds the pyramid from that depth, and draws the rest of the survivors that the pyramid does not hide.
//
// A shadow map gets the same two phases of its own (shadow_cull_begin(), shadow_cull_finish()): the casters that cast into
// the map last time are drawn first, a pyramid is built from the map's depth, and the casters that pyramid does not hide
// are drawn on top. A caster entirely behind what the map already holds changes nothing in it, so the map is the same as
// the CPU's, with fewer casters drawn. The CPU's per light frustum cull has already taken out what the light cannot see,
// which is all that the frustum would have told the GPU.
class GpuDrivenRD {
public:
	enum Context {
		CONTEXT_CAMERA, // The opaque list: the depth pre-pass and the opaque colour pass.
		CONTEXT_MOTION, // The moving surfaces, drawn in a pass of their own after the camera's.
		CONTEXT_SHADOW, // Every shadow pass of a batch of lights.
		CONTEXT_MAX,
	};

	struct View {
		Plane planes[6]; // Outward normals, as Projection::get_projection_planes() returns them.
		Vector3 camera_position;
		float z_near = 0.05f; // Not "near": a macro on Windows.
		float pixel_scale = 1.0f; // Pixels per unit at distance 1 (per unit when orthographic).
		bool orthogonal = false;
		bool use_occlusion = false; // Only the camera's first view can (last frame's depth).
		float min_pixels = 0.0f; // Draw nothing smaller than this on screen (0: no size test).
		// A shadow map: its own matrix (the depth corrected projection times the light's inverse transform) and the size of the
		// region of the atlas the pyramid is built from; use_occlusion then tests against that pyramid, a depth_margin away.
		bool own_depth = false;
		Projection view_projection;
		Size2i depth_size;
		float depth_margin = 0.0f;
	};

	// The casters of one shadow map: a range of the runs and of the multimeshes handed to shadow_cull_begin().
	struct ShadowPass {
		uint64_t key = 0; // Stable across frames: what was drawn into the map last time is remembered by it.
		uint32_t view_index = 0; // Its view among the cull's views.
		uint32_t first_run = 0;
		uint32_t run_count = 0;
		uint32_t first_multimesh = 0;
		uint32_t multimesh_count = 0;
		bool two_phase = false; // Else the pass's multimeshes are tested against the light's frustum alone, and it has no runs.
		RID depth_texture; // The atlas the map is in,
		Rect2i rect; // and where in it.
	};

	// A run of mesh instances that one draw call covers.
	struct Run {
		uint32_t list_index = 0; // Of the run's first element in the render list.
		uint32_t index_count = 0; // Of the index array the draw binds.
		uint32_t view_index = 0;
		uint32_t item_count = 0; // The elements of the run are the list's, from list_index on; their bounds come with cull().
	};

	struct MultiMeshDraw {
		uint32_t list_index = 0;
		RID buffer; // The MultiMesh's own transform buffer.
		Transform3D owner; // The MultiMesh node's transform.
		AABB aabb; // Of one instance's mesh surface.
		uint32_t instance_count = 0;
		uint32_t stride = 0; // Floats per instance.
		uint32_t first_float = 0; // Where instance 0 starts (an interpolated MultiMesh keeps two copies).
		uint32_t prev_float = 0; // The previous frame's copy; the same as first_float when there is none.
		uint32_t index_count = 0;
		uint32_t view_index = 0;
		uint32_t id = UINT32_MAX; // Stable across frames, for the two-phase cull's record of what was visible (see acquire_id()).
	};

	struct Draw {
		RID command_buffer;
		uint32_t command_offset = 0; // Bytes.
		// A run: a multi draw indirect, its count in a buffer.
		RID count_buffer;
		uint32_t count_offset = 0; // Bytes.
		uint32_t max_draw_count = 0;
		// A MultiMesh: one indirect command, over the packed survivors in this transform set, bound in place of its own.
		bool single = false;
		RID transforms_set;
	};

	struct Result {
		LocalVector<int32_t> draw_for_element; // By render list index, -1 when the element draws normally.
		// The draws, by the index draw_for_element gives. With the two-phase cull these are phase 1's (what was visible last
		// frame); draws_2 are the instances that turned up after the depth pre-pass drew phase 1's, and draws_all, for a
		// MultiMesh only, one command for both, which the colour pass uses.
		LocalVector<Draw> draws;
		LocalVector<Draw> draws_2;
		LocalVector<Draw> draws_all;
		bool is_empty() const { return draws.is_empty(); }
		bool is_two_phase() const { return !draws_2.is_empty(); }
	};

	// Where the one-phase cull gets the depth to test against.
	enum DepthSource {
		DEPTH_LAST_FRAME, // The pyramid of the previous frame's depth.
		DEPTH_THIS_FRAME, // The pyramid cull_finish() built (call it first).
	};

	static constexpr uint32_t COMMAND_STRIDE = 20; // VkDrawIndexedIndirectCommand.
	static constexpr uint32_t STATS_VIEWS = 32; // Views whose phase 2 counters the stats buffer holds (after its 8 counters).
	// A shadow pass keeps the pyramid while it hides at least this share of its casters and at least this many of them: the pyramid
	// and the second render pass cost about the same however many casters there are (0.08 ms of 4 cascades on the 4080), and
	// a few hundred hidden casters do not pay for them.
	static constexpr float SHADOW_MIN_HIDDEN = 0.15f;
	static constexpr uint32_t SHADOW_MIN_HIDDEN_COUNT = 256;
	static constexpr uint32_t SHADOW_PROBE_PERIOD = 24;

private:
	struct ViewGPU {
		float planes[6][4];
		float camera_near[4];
		float params[4];
		float prev_viewproj[16];
		float viewproj[16];
		float hzb[4];
	};
	static_assert(sizeof(ViewGPU) == 272, "Must match the shader.");

	struct ItemGPU {
		float aabb_min[3];
		uint32_t run;
		float aabb_max[3];
		uint32_t first_instance;
		uint32_t id;
		uint32_t pad[3];
	};
	static_assert(sizeof(ItemGPU) == 48, "Must match the shader.");

	struct RunGPU {
		uint32_t index_count;
		uint32_t region_offset;
		uint32_t count_slot;
		uint32_t view_index;
		uint32_t item_count;
		uint32_t pad[3];
	};
	static_assert(sizeof(RunGPU) == 32, "Must match the shader.");

	struct ElementsPushConstant {
		uint32_t item_count;
		uint32_t phase;
		uint32_t region_offset_2;
		uint32_t count_offset_2;
		uint32_t item_begin;
		uint32_t fault;
		uint32_t pad[2];
	};
	static_assert(sizeof(ElementsPushConstant) == 32, "Must match the shader.");

	struct HzbPushConstant {
		int32_t dest_size[2];
		int32_t source_size[2];
		int32_t source_offset[2];
		uint32_t copy;
		uint32_t pad;
	};
	static_assert(sizeof(HzbPushConstant) == 32, "Must match the shader.");

	struct MultiMeshPushConstant {
		float owner[12];
		float aabb_center[4];
		float aabb_half[4];
		uint32_t instance_count;
		uint32_t stride;
		uint32_t first_float;
		uint32_t prev_float;
		uint32_t command_slot;
		uint32_t view_index;
		uint32_t phase;
		uint32_t fault;
	};
	static_assert(sizeof(MultiMeshPushConstant) == 112, "Must match the shader.");

	static GpuDrivenRD *singleton;

	GpuDrivenCullShaderRD shader;
	RID shader_version;
	RID test_pipeline;
	RID build_pipeline;
	RID multimesh_pipeline;
	GpuDrivenHzbShaderRD hzb_shader;
	RID hzb_shader_version;
	RID hzb_pipeline;
	bool shaders_ready = false; // The shader groups are on and the pipelines made.
	void _ensure_shaders();

	struct Buffers {
		RID item_buffer;
		uint32_t item_buffer_capacity = 0; // In items.
		RID visible_buffer;
		uint32_t visible_buffer_capacity = 0; // In items.
		RID run_buffer;
		uint32_t run_buffer_capacity = 0; // In runs.
		RID command_buffer;
		uint32_t command_buffer_capacity = 0; // In commands.
		RID count_buffer;
		uint32_t count_buffer_capacity = 0; // In counts.
		RID view_buffer;
		uint32_t view_buffer_capacity = 0; // In views.
		RID stats_buffer;
		// The packed survivors of each MultiMesh draw of the context, by draw.
		struct Packed {
			RID buffer;
			uint32_t floats = 0;
		};
		LocalVector<Packed> packed;
		// A two-phase cull between cull_begin() and cull_finish().
		struct Pending {
			bool active = false;
			ObjectID render_buffers;
			uint32_t run_count = 0;
			uint32_t item_count = 0;
			uint32_t region_offset_2 = 0;
			uint32_t single_base = 0;
			uint32_t commands_per_single = 1;
			LocalVector<MultiMeshDraw> multimeshes;
			RID items_visibility;
			uint64_t visibility_key = 0;
			uint32_t stats_runs = 0;
			uint32_t stats_multimeshes = 0;
			// A shadow batch: its passes, and where each one's items are in the item buffer.
			LocalVector<ShadowPass> shadow_passes;
			LocalVector<uint32_t> shadow_item_begin;
			LocalVector<uint32_t> shadow_item_count;
		} pending;
	};
	Buffers buffers[CONTEXT_MAX];

	// What each viewport drew the last time, one flag per instance, for the two-phase cull: by item id for mesh instances
	// (one buffer), and one buffer per MultiMesh draw.
	struct Visibility {
		RID items;
		uint32_t item_capacity = 0;
		struct MultiMeshBits {
			RID buffer;
			uint32_t count = 0;
			uint64_t frame = 0;
		};
		HashMap<uint32_t, MultiMeshBits> multimeshes;
		uint64_t frame = 0;
	};
	HashMap<uint64_t, Visibility> visibility; // By viewport (its render buffers' object id), or by shadow pass key.
	// The pyramid cull_finish() built this frame.
	struct CurrentPyramid {
		uint64_t frame = UINT64_MAX;
		ObjectID render_buffers;
		RID texture;
		uint32_t mips = 1;
		Size2i size;
	} current_pyramid;
	RID dummy_buffer;

	// The pyramid of each shadow pass's map, by its place in the batch (the texture and a view of each mip).
	struct ShadowPyramid {
		RID texture;
		LocalVector<RID> mips;
		Size2i size;
	};
	LocalVector<ShadowPyramid> shadow_pyramids;

	// What each shadow pass's pyramid hid the last times it was built, by pass key. A map whose casters it hides next to nothing
	// of (a sparse town under a high sun, or a small one) is not worth the second render pass and the pyramid, and goes back to the CPU's cull,
	// with a look at it now and then (two frames in every kShadowProbePeriod) in case that changed.
	struct ShadowHistory {
		float hidden = 1.0f; // The fraction of the pass's casters the pyramid found hidden, as of the last reading,
		uint32_t hidden_count = UINT32_MAX; // and how many that was.
		bool measured = false;
		uint32_t idle = 0; // Frames spent not culling.
		uint64_t frame = 0;
	};
	HashMap<uint64_t, ShadowHistory> shadow_history;
	// The passes whose counters a readback in flight carries, oldest first (the readbacks arrive in order).
	struct ShadowFeedback {
		LocalVector<uint64_t> keys;
		LocalVector<uint32_t> views; // Which pair of counters is each one's.
	};
	LocalVector<ShadowFeedback> shadow_feedback;
	Mutex shadow_history_mutex;
	static void _shadow_feedback_done(const PackedByteArray &p_data);

	Mutex id_mutex;
	LocalVector<uint32_t> free_ids;
	uint32_t next_id = 0;

	bool enabled = false;
	int quality = 1;
	bool print_statistics = false;
	bool one_phase_only = false;
	bool shadow_always = false; // GODOT_GPU_DRIVEN_SHADOW_ALWAYS=1: every shadow pass keeps the pyramid, hiding much or little.
	bool no_shadow_occlusion = false; // GODOT_GPU_DRIVEN_NO_SHADOW_OCCLUSION=1: mesh instance casters are left to the CPU's cull, to measure what this costs and saves.
	bool shadow_fault = false; // GODOT_GPU_DRIVEN_FAULT=shadow: the shadow cull drops casters wrongly, to show that the tests notice.
	uint32_t max_commands_per_draw = 262144;

	static void _grow(RID &r_buffer, uint32_t &r_capacity, uint32_t p_needed, uint32_t p_element_size, bool p_indirect);
	static void _stats_readback_done(const PackedByteArray &p_data, int64_t p_context, int64_t p_runs, int64_t p_items, int64_t p_multimeshes);
	static void _make_multimesh_push(const MultiMeshDraw &p_draw, uint32_t p_command_slot, uint32_t p_phase, MultiMeshPushConstant &r_push);
	Visibility &_get_visibility(uint64_t p_key);
	void _dispatch(Context p_context, uint32_t p_phase, RID p_hzb_texture, uint32_t p_item_begin, uint32_t p_item_count, uint32_t p_multimesh_begin, uint32_t p_multimesh_count, RID p_items_visibility, Visibility *p_visibility);
	void _stats_request(Context p_context);
	bool _cull(Context p_context, bool p_two_phase, DepthSource p_depth, const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const uint32_t *p_ids, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, const LocalVector<ShadowPass> *p_shadow_passes, Result &r_result);

public:
	static GpuDrivenRD *get_singleton() { return singleton; }
	// Loads the shaders and makes the pipelines now, which otherwise wait for the first pass. The shader baker calls it so that a bake holds them.
	void enable_on_demand_shaders();
	// True when this device can run it (the singleton exists only then).
	static bool is_supported() { return singleton != nullptr; }

	// Per viewport settings, set before each viewport renders. The quality is Viewport.GPUDrivenQuality.
	void set_settings(bool p_enabled, int p_quality) {
		enabled = p_enabled;
		quality = p_quality;
	}
	bool is_enabled() const { return enabled; }
	int get_quality() const { return quality; }
	// Whether the quality tests against last frame's depth.
	bool uses_occlusion() const { return quality >= 1; }
	// Whether occlusion culling is done in two phases (GODOT_GPU_DRIVEN_ONE_PHASE=1 turns that off, to compare against the
	// one-phase cull that tests last frame's depth).
	bool uses_two_phase() const { return !one_phase_only; }
	// The size in pixels under which an instance is not drawn (the highest quality).
	float get_min_pixels() const { return quality >= 2 ? 0.75f : 0.0f; }
	// MultiMeshes with more instances than this draw normally (their packed copy would be too large).
	uint32_t get_max_commands_per_draw() const { return max_commands_per_draw; }

	// Ids for the two-phase cull's record of what was visible: one per mesh instance surface, kept for as long as it lives
	// (a surface that is rebuilt gets a new one and is drawn by phase 2 once). Thread safe.
	uint32_t acquire_id();
	void release_id(uint32_t p_id);

	// Chooses the instances to draw in one phase. p_render_buffers and p_view_projection (the depth corrected projection
	// times the camera's inverse transform) let it cull a view that asks for it against a depth pyramid (p_depth says
	// whose); leave the buffers empty to skip occlusion culling. p_bounds are the world space bounds of the render list's
	// elements, by list index; p_transforms_shader and p_transforms_set say where the scene shader reads a MultiMesh's
	// transforms.
	void cull(Context p_context, DepthSource p_depth, const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, Result &r_result);

	// The two-phase cull. cull_begin() chooses phase 1's instances (what was visible the last time, and is in the view) and
	// puts them in r_result.draws; it returns false, doing nothing, when this view cannot (multisampled or multiview depth, no
	// virtual geometry singleton to build the pyramid, or the view does not use occlusion): cull() then. Otherwise draw
	// phase 1, in the depth pre-pass, and call cull_finish(): it builds the depth pyramid from what was drawn, chooses the
	// instances phase 1 did not draw and the pyramid does not hide, and puts them in r_result.draws_2 (and draws_all). Draw
	// those in a second depth pre-pass, and phase 1's and 2's in the colour pass. p_ids are the stable ids of the mesh
	// instances, by list index (acquire_id()); a MultiMeshDraw carries its own. p_view_projection is the camera's.
	bool cull_begin(Context p_context, const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const uint32_t *p_ids, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, Result &r_result);
	void cull_finish(Context p_context, const Ref<RenderSceneBuffersRD> &p_render_buffers);

	// The shadow passes of a batch of lights. p_views holds a view per pass, which the runs and multimeshes name; p_ids and
	// p_bounds are by index in the shadow render list, as for the camera. A pass that is two_phase has its runs and multimeshes culled in two phases: this chooses phase 1's (what was in the map
	// last time and is still in the light's frustum), to be drawn in the pass at once, and shadow_cull_finish() builds a
	// pyramid of each such map as drawn so far, chooses phase 2's (r_result.draws_2) and returns, for those to be drawn into the
	// map after it (the render pass is continued, not cleared). A pass that is not two_phase has multimeshes only, drawn once.
	void shadow_cull_begin(const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const uint32_t *p_ids, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const LocalVector<ShadowPass> &p_passes, Result &r_result);
	void shadow_cull_finish();
	// Whether the shadow pass with this key should cull its mesh instance casters in two phases this frame: yes until it has been
	// seen to hide too few of them to pay for it (then only now and then, to see whether that changed).
	bool shadow_occlusion_wanted(uint64_t p_key);
	// Whether the shadow casters are culled in two phases (the quality asks for occlusion).
	bool shadows_use_two_phase() const { return uses_occlusion() && uses_two_phase() && !no_shadow_occlusion; }

	GpuDrivenRD();
	~GpuDrivenRD();
};

} // namespace RendererRD
