/**************************************************************************/
/*  render_forward_clustered_gpu_driven.cpp                               */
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

// GPU-driven culling in the Forward+ renderer (native Vulkan; TASKS.md 2.76): the glue between the render lists and
// RendererRD::GpuDrivenRD. The lists stay as they are (built and sorted on the CPU, one draw per run of equal elements,
// so material and pipeline batching are untouched); this finds the draws whose instances the GPU can choose among
// (runs of mesh instances, MultiMeshes), hands the cull their bounds, and gives the passes the commands it wrote.

#include "servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.h"

#include "servers/rendering/gpu_driven_profile.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"

using namespace RendererSceneRenderImplementation;

RenderForwardClustered::GeometryInstanceSurfaceDataCache::~GeometryInstanceSurfaceDataCache() {
	if (gpu_driven_id != UINT32_MAX) {
		RenderForwardClustered *renderer = RenderForwardClustered::get_singleton();
		if (renderer != nullptr && renderer->gpu_driven != nullptr) {
			renderer->gpu_driven->release_id(gpu_driven_id);
		}
	}
}

uint32_t RenderForwardClustered::_gpu_driven_id(GeometryInstanceSurfaceDataCache *p_surface) {
	if (p_surface->gpu_driven_id == UINT32_MAX) {
		p_surface->gpu_driven_id = gpu_driven->acquire_id();
	}
	return p_surface->gpu_driven_id;
}

bool RenderForwardClustered::_gpu_driven_active(bool p_is_reflection_probe, bool p_is_multiview) const {
	// The index of an instance rides in the push constant (gl_InstanceIndex adds the command's firstInstance to it);
	// the firstInstance path of the web drivers has no room for the second part. A probe renders from other places than
	// the camera and has no depth of the last frame; multiview (XR) needs one pyramid per eye.
	return gpu_driven != nullptr && gpu_driven->is_enabled() && !use_first_instance && !p_is_reflection_probe && !p_is_multiview;
}

bool RenderForwardClustered::_gpu_driven_candidate(const GeometryInstanceSurfaceDataCache *p_surface) const {
	if (!p_surface->surface || p_surface->primitive == RSE::PRIMITIVE_POINTS || (p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS)) {
		return false;
	}
	const GeometryInstanceForwardClustered *owner = p_surface->owner;
	if (owner->mesh_instance.is_valid() || owner->instance_count > 1 || (owner->base_flags & (INSTANCE_DATA_FLAG_MULTIMESH | INSTANCE_DATA_FLAG_PARTICLES))) {
		return false;
	}
	// A material that draws points (emulated with quads) is not a plain indexed draw.
	if (p_surface->shader && p_surface->shader->uses_point_size) {
		return false;
	}
	// Virtualized geometry has its own cull.
	if (virtual_geometry != nullptr && virtual_geometry->is_enabled() && RendererRD::MeshStorage::get_singleton()->mesh_surface_has_virtual_geometry(p_surface->surface)) {
		return false;
	}
	return true;
}

bool RenderForwardClustered::_gpu_driven_multimesh_candidate(const GeometryInstanceSurfaceDataCache *p_surface) const {
	if (!p_surface->surface || p_surface->primitive == RSE::PRIMITIVE_POINTS || (p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS)) {
		return false;
	}
	const GeometryInstanceForwardClustered *owner = p_surface->owner;
	if (!(owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) || (owner->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT | INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D))) {
		return false;
	}
	if (owner->mesh_instance.is_valid() || owner->instance_count < 16 || owner->instance_count > gpu_driven->get_max_commands_per_draw()) {
		return false;
	}
	if (p_surface->shader && (p_surface->shader->uses_point_size || p_surface->shader->uses_instance_id)) {
		return false;
	}
	// The shadow pass draws the shadow variant's shader.
	if (p_surface->shader_shadow && p_surface->shader_shadow->uses_instance_id) {
		return false;
	}
	return true;
}

void RenderForwardClustered::_gpu_driven_fill_multimesh(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod, uint32_t p_list_index, uint32_t p_view_index, RendererRD::GpuDrivenRD::MultiMeshDraw &r_draw) const {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const GeometryInstanceForwardClustered *owner = p_surface->owner;
	const RID multimesh = owner->data->base;

	uint32_t current_offset = 0;
	uint32_t previous_offset = 0;
	mesh_storage->_multimesh_get_motion_vectors_offsets(multimesh, current_offset, previous_offset);

	r_draw.list_index = p_list_index;
	r_draw.buffer = mesh_storage->_multimesh_get_buffer_rd_rid(multimesh);
	r_draw.owner = owner->transform;
	r_draw.aabb = mesh_storage->mesh_surface_get_aabb(p_surface->surface);
	r_draw.instance_count = owner->instance_count;
	r_draw.stride = mesh_storage->_multimesh_get_stride(multimesh);
	r_draw.first_float = current_offset * r_draw.stride;
	r_draw.prev_float = previous_offset * r_draw.stride;
	r_draw.view_index = p_view_index;
	r_draw.index_count = mesh_storage->mesh_surface_get_index_count_at_lod(p_surface->surface, p_lod);
}

bool RenderForwardClustered::_gpu_driven_cull(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_render_buffers, RenderListType p_list, RendererRD::GpuDrivenRD::Context p_context, RendererRD::GpuDrivenRD::Result &r_result, bool p_use_occlusion, bool p_two_phase, bool p_this_frame_depth) {
	GPU_DRIVEN_STAGE(STAGE_GPU_DRIVEN_CULL);
	r_result.draws.clear();
	r_result.draws_2.clear();
	r_result.draws_all.clear();
	r_result.draw_for_element.clear();

	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RenderList &list = render_list[p_list];

	LocalVector<RendererRD::GpuDrivenRD::Run> runs;
	LocalVector<RendererRD::GpuDrivenRD::MultiMeshDraw> multimeshes;
	const LocalVector<AABB> &bounds = gpu_driven_bounds[p_list];
	ERR_FAIL_COND_V(bounds.size() < list.elements.size(), false);
	if (p_two_phase) {
		gpu_driven_ids.resize(list.elements.size());
	}

	for (uint32_t i = 0; i < list.elements.size();) {
		const GeometryInstanceSurfaceDataCache *surf = list.elements[i];
		const RenderElementInfo &info = list.element_info[i];
		const uint32_t repeat = MAX(1u, info.repeat);
		const uint32_t lod = info.lod_index;

		if (surf->owner->instance_count != 0) {
			if (_gpu_driven_multimesh_candidate(surf)) {
				RendererRD::GpuDrivenRD::MultiMeshDraw draw;
				_gpu_driven_fill_multimesh(surf, lod, i, 0, draw);
				if (p_two_phase) {
					draw.id = _gpu_driven_id(list.elements[i]);
				}
				if (draw.index_count > 0) {
					multimeshes.push_back(draw);
				}
			} else if (_gpu_driven_candidate(surf)) {
				const uint32_t index_count = mesh_storage->mesh_surface_get_index_count_at_lod(surf->surface, lod);
				if (index_count > 0) {
					RendererRD::GpuDrivenRD::Run run;
					run.list_index = i;
					run.index_count = index_count;
					run.view_index = 0;
					run.item_count = repeat;
					runs.push_back(run);
					if (p_two_phase) {
						for (uint32_t k = 0; k < repeat; k++) {
							gpu_driven_ids[i + k] = _gpu_driven_id(list.elements[i + k]);
						}
					}
				}
			}
		}
		i += repeat;
	}
	if (runs.is_empty() && multimeshes.is_empty()) {
		return false;
	}

	const Projection &projection = p_render_data->scene_data->cam_projection;
	const Transform3D &transform = p_render_data->scene_data->cam_transform;
	LocalVector<RendererRD::GpuDrivenRD::View> views;
	views.resize(1);
	RendererRD::GpuDrivenRD::View &view = views[0];
	Vector<Plane> planes = projection.get_projection_planes(transform);
	ERR_FAIL_COND_V(planes.size() != 6, false);
	for (int i = 0; i < 6; i++) {
		view.planes[i] = planes[i];
	}
	view.camera_position = transform.origin;
	view.near = projection.get_z_near();
	view.orthogonal = projection.is_orthogonal();
	view.pixel_scale = 0.5f * p_render_buffers->get_internal_size().y * Math::abs(projection.columns[1][1]);
	view.use_occlusion = p_use_occlusion && gpu_driven->uses_occlusion();
	view.min_pixels = gpu_driven->get_min_pixels();

	RD::get_singleton()->draw_command_begin_label("GPU Driven Cull");
	RENDER_TIMESTAMP("GPU Driven Cull");
	Projection depth_correction;
	depth_correction.set_depth_correction(true);
	const Projection view_projection = (depth_correction * projection) * Projection(transform.affine_inverse());
	bool two_phase = false;
	if (p_two_phase) {
		two_phase = gpu_driven->cull_begin(p_context, views, runs, bounds.ptr(), gpu_driven_ids.ptr(), multimeshes, list.elements.size(), scene_shader.default_shader_rd, TRANSFORMS_UNIFORM_SET, p_render_buffers, view_projection, r_result);
	}
	if (!two_phase) {
		gpu_driven->cull(p_context, p_this_frame_depth ? RendererRD::GpuDrivenRD::DEPTH_THIS_FRAME : RendererRD::GpuDrivenRD::DEPTH_LAST_FRAME, views, runs, bounds.ptr(), multimeshes, list.elements.size(), scene_shader.default_shader_rd, TRANSFORMS_UNIFORM_SET, p_render_buffers, view_projection, r_result);
	}
	RENDER_TIMESTAMP("GPU Driven Cull Done");
	RD::get_singleton()->draw_command_end_label();
	return two_phase;
}

void RenderForwardClustered::_gpu_driven_cull_finish(const Ref<RenderSceneBuffersRD> &p_render_buffers) {
	GPU_DRIVEN_STAGE(STAGE_GPU_DRIVEN_CULL);
	RD::get_singleton()->draw_command_begin_label("GPU Driven Cull, Second Phase");
	RENDER_TIMESTAMP("GPU Driven Cull Second Phase");
	gpu_driven->cull_finish(RendererRD::GpuDrivenRD::CONTEXT_CAMERA, p_render_buffers);
	RENDER_TIMESTAMP("GPU Driven Cull Second Phase Done");
	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardClustered::_gpu_driven_add_shadow_view(const Projection &p_projection, const Transform3D &p_transform, uint32_t p_from, uint32_t p_count) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RenderList &list = render_list[RENDER_LIST_SECONDARY];
	LocalVector<RendererRD::GpuDrivenRD::MultiMeshDraw> casters;
	const uint32_t view_index = gpu_driven_shadow_views.size();
	for (uint32_t i = p_from; i < p_from + p_count; i++) {
		const GeometryInstanceSurfaceDataCache *surf = list.elements[i];
		// A shadow pass draws the shadow variant of a surface.
		if (!surf->surface_shadow || surf->owner->instance_count == 0 || !_gpu_driven_multimesh_candidate(surf)) {
			continue;
		}
		RendererRD::GpuDrivenRD::MultiMeshDraw draw;
		_gpu_driven_fill_multimesh(surf, list.element_info[i].lod_index, i, view_index, draw);
		// The shadow pass draws the shadow variant of the surface.
		draw.index_count = mesh_storage->mesh_surface_get_index_count_at_lod(surf->surface_shadow, list.element_info[i].lod_index);
		if (draw.index_count > 0) {
			casters.push_back(draw);
		}
	}
	if (casters.is_empty()) {
		return;
	}
	Vector<Plane> planes = p_projection.get_projection_planes(p_transform);
	ERR_FAIL_COND(planes.size() != 6);

	RendererRD::GpuDrivenRD::View view;
	for (int i = 0; i < 6; i++) {
		view.planes[i] = planes[i];
	}
	view.orthogonal = p_projection.is_orthogonal();
	if (view.orthogonal) {
		// A directional light's casters can stand between it and the near plane, and still shade what is in the map.
		view.planes[Projection::PLANE_NEAR] = Plane(Vector3(0.0f, 1.0f, 0.0f), 1.0e30f);
	}
	view.camera_position = p_transform.origin;
	view.near = p_projection.get_z_near();
	gpu_driven_shadow_views.push_back(view);
	for (const RendererRD::GpuDrivenRD::MultiMeshDraw &draw : casters) {
		gpu_driven_shadow_multimeshes.push_back(draw);
	}
}

void RenderForwardClustered::_gpu_driven_shadow_cull() {
	gpu_driven_shadow_result.draws.clear();
	gpu_driven_shadow_result.draw_for_element.clear();
	if (gpu_driven == nullptr || gpu_driven_shadow_multimeshes.is_empty()) {
		return;
	}
	GPU_DRIVEN_STAGE(STAGE_GPU_DRIVEN_CULL);
	RD::get_singleton()->draw_command_begin_label("GPU Driven Shadow Cull");
	RENDER_TIMESTAMP("GPU Driven Shadow Cull");
	LocalVector<RendererRD::GpuDrivenRD::Run> runs;
	gpu_driven->cull(RendererRD::GpuDrivenRD::CONTEXT_SHADOW, RendererRD::GpuDrivenRD::DEPTH_LAST_FRAME, gpu_driven_shadow_views, runs, nullptr, gpu_driven_shadow_multimeshes, render_list[RENDER_LIST_SECONDARY].elements.size(), scene_shader.default_shader_rd, TRANSFORMS_UNIFORM_SET, Ref<RenderSceneBuffersRD>(), Projection(), gpu_driven_shadow_result);
	RENDER_TIMESTAMP("GPU Driven Shadow Cull Done");
	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardClustered::_gpu_driven_clear_shadow() {
	gpu_driven_shadow_views.clear();
	gpu_driven_shadow_multimeshes.clear();
	gpu_driven_shadow_result.draws.clear();
	gpu_driven_shadow_result.draw_for_element.clear();
}
