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
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/shaders/gpu_driven/gpu_driven_cull.glsl.gen.h"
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
		float near = 0.05f;
		float pixel_scale = 1.0f; // Pixels per unit at distance 1 (per unit when orthographic).
		bool orthogonal = false;
		bool use_occlusion = false; // Only the camera's first view can (last frame's depth).
		float min_pixels = 0.0f; // Draw nothing smaller than this on screen (0: no size test).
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
		LocalVector<Draw> draws;
		bool is_empty() const { return draws.is_empty(); }
	};

	static constexpr uint32_t COMMAND_STRIDE = 20; // VkDrawIndexedIndirectCommand.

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
	};
	static_assert(sizeof(ItemGPU) == 32, "Must match the shader.");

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
		uint32_t pad[3];
	};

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
		uint32_t pad[2];
	};
	static_assert(sizeof(MultiMeshPushConstant) == 112, "Must match the shader.");

	static GpuDrivenRD *singleton;

	GpuDrivenCullShaderRD shader;
	RID shader_version;
	RID test_pipeline;
	RID build_pipeline;
	RID multimesh_pipeline;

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
	};
	Buffers buffers[CONTEXT_MAX];

	bool enabled = false;
	int quality = 1;
	bool print_statistics = false;
	uint32_t max_commands_per_draw = 262144;

	static void _grow(RID &r_buffer, uint32_t &r_capacity, uint32_t p_needed, uint32_t p_element_size, bool p_indirect);
	static void _stats_readback_done(const PackedByteArray &p_data, int64_t p_context, int64_t p_runs, int64_t p_items, int64_t p_multimeshes);

public:
	static GpuDrivenRD *get_singleton() { return singleton; }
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
	// The size in pixels under which an instance is not drawn (the highest quality).
	float get_min_pixels() const { return quality >= 2 ? 0.75f : 0.0f; }
	// MultiMeshes with more instances than this draw normally (their packed copy would be too large).
	uint32_t get_max_commands_per_draw() const { return max_commands_per_draw; }

	// Chooses the instances to draw. p_render_buffers and p_view_projection (the depth corrected projection times the
	// camera's inverse transform) let it cull a view that asks for it against the previous frame's depth; leave the
	// buffers empty to skip occlusion culling. p_bounds are the world space bounds of the render list's elements, by list
	// index; p_transforms_shader and p_transforms_set say where the scene shader reads a MultiMesh's transforms.
	void cull(Context p_context, const LocalVector<View> &p_views, const LocalVector<Run> &p_runs, const AABB *p_bounds, const LocalVector<MultiMeshDraw> &p_multimeshes, uint32_t p_list_count, RID p_transforms_shader, uint32_t p_transforms_set, const Ref<RenderSceneBuffersRD> &p_render_buffers, const Projection &p_view_projection, Result &r_result);

	GpuDrivenRD();
	~GpuDrivenRD();
};

} // namespace RendererRD
