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

#include "core/templates/hashfuncs.h"
#include "servers/rendering/gpu_driven_profile.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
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
	view.z_near = projection.get_z_near();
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

bool RenderForwardClustered::_gpu_driven_shadow_candidate(const GeometryInstanceSurfaceDataCache *p_surface) const {
	// What the shadow pass draws of a surface is its shadow variant: its own vertex buffers, index array and shader.
	if (!p_surface->surface_shadow || p_surface->primitive == RSE::PRIMITIVE_POINTS || (p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS)) {
		return false;
	}
	const GeometryInstanceForwardClustered *owner = p_surface->owner;
	if (owner->mesh_instance.is_valid() || owner->instance_count != 1 || (owner->base_flags & (INSTANCE_DATA_FLAG_MULTIMESH | INSTANCE_DATA_FLAG_PARTICLES))) {
		return false;
	}
	if (!p_surface->shader_shadow || p_surface->shader_shadow->uses_point_size) {
		return false;
	}
	// Virtualized geometry has its own cull, in the shadow passes too.
	if (virtual_geometry != nullptr && virtual_geometry->is_enabled() && RendererRD::MeshStorage::get_singleton()->mesh_surface_has_virtual_geometry(p_surface->surface)) {
		return false;
	}
	return true;
}

void RenderForwardClustered::_gpu_driven_add_shadow_view(RID p_framebuffer, const Rect2i &p_rect, bool p_flip_y, const Projection &p_projection, const Transform3D &p_transform, uint32_t p_from, uint32_t p_count) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	const RenderList &list = render_list[RENDER_LIST_SECONDARY];
	const uint32_t view_index = gpu_driven_shadow_views.size();
	const uint32_t pass_index = scene_state.shadow_passes.size(); // The pass _render_shadow_append() is about to add.

	// The map's own depth, for the two-phase cull to build a pyramid from: a region of one of the two shadow atlases. (A
	// cube map face and the like are not one, and keep to the light's frustum.)
	RID depth_texture;
	if (p_framebuffer.is_valid() && p_framebuffer == light_storage->direction_shadow_get_fb()) {
		depth_texture = light_storage->directional_shadow_get_texture();
	} else if (p_framebuffer.is_valid() && gpu_driven_shadow_atlas.is_valid() && light_storage->owns_shadow_atlas(gpu_driven_shadow_atlas) && p_framebuffer == light_storage->shadow_atlas_get_fb(gpu_driven_shadow_atlas)) {
		depth_texture = light_storage->shadow_atlas_get_texture(gpu_driven_shadow_atlas);
	}
	// What stays the same from frame to frame for one map: the atlas's framebuffer and the map's place in it.
	uint32_t key_hash[2] = {};
	for (uint32_t h = 0; h < 2; h++) {
		uint32_t k = hash_murmur3_one_64(p_framebuffer.get_id(), h == 0 ? HASH_MURMUR3_SEED : 0x9E3779B9u);
		k = hash_murmur3_one_64(((uint64_t)(uint32_t)p_rect.position.x << 32) | (uint32_t)p_rect.position.y, k);
		key_hash[h] = hash_murmur3_one_64(((uint64_t)(uint32_t)p_rect.size.x << 32) | (uint32_t)p_rect.size.y, k);
	}
	const uint64_t key = ((uint64_t)key_hash[0] << 32) | key_hash[1];
	const uint64_t pass_key = (key & ~(1ULL << 63)) | (1ULL << 62); // Apart from the viewports' (their render buffers' object ids).
	// A map the pyramid has been seen to hide next to nothing of is left to the CPU's cull (see GpuDrivenRD::shadow_occlusion_wanted()).
	const bool two_phase = gpu_driven->shadows_use_two_phase() && depth_texture.is_valid() && p_rect.size.x > 1 && p_rect.size.y > 1 && gpu_driven->shadow_occlusion_wanted(pass_key);

	LocalVector<RendererRD::GpuDrivenRD::MultiMeshDraw> casters;
	LocalVector<RendererRD::GpuDrivenRD::Run> runs;
	if (two_phase && gpu_driven_shadow_bounds.size() < p_from + p_count) {
		gpu_driven_shadow_bounds.resize(p_from + p_count);
		gpu_driven_shadow_ids.resize(p_from + p_count);
	}
	for (uint32_t i = p_from; i < p_from + p_count;) {
		GeometryInstanceSurfaceDataCache *surf = list.elements[i];
		const RenderElementInfo &info = list.element_info[i];
		const uint32_t repeat = MAX(1u, info.repeat);
		// A shadow pass draws the shadow variant of a surface.
		if (surf->surface_shadow && surf->owner->instance_count != 0) {
			if (_gpu_driven_multimesh_candidate(surf)) {
				RendererRD::GpuDrivenRD::MultiMeshDraw draw;
				_gpu_driven_fill_multimesh(surf, info.lod_index, i, view_index, draw);
				// The shadow pass draws the shadow variant of the surface.
				draw.index_count = mesh_storage->mesh_surface_get_index_count_at_lod(surf->surface_shadow, info.lod_index);
				draw.id = _gpu_driven_id(surf);
				if (draw.index_count > 0) {
					casters.push_back(draw);
				}
			} else if (two_phase && _gpu_driven_shadow_candidate(surf)) {
				const uint32_t index_count = mesh_storage->mesh_surface_get_index_count_at_lod(surf->surface_shadow, info.lod_index);
				if (index_count > 0) {
					RendererRD::GpuDrivenRD::Run run;
					run.list_index = i;
					run.index_count = index_count;
					run.view_index = view_index;
					run.item_count = repeat;
					runs.push_back(run);
					for (uint32_t k = 0; k < repeat; k++) {
						gpu_driven_shadow_bounds[i + k] = list.elements[i + k]->owner->transformed_aabb;
						gpu_driven_shadow_ids[i + k] = _gpu_driven_id(list.elements[i + k]);
					}
				}
			}
		}
		i += repeat;
	}
	if (casters.is_empty() && runs.is_empty()) {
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
	view.z_near = p_projection.get_z_near();
	if (two_phase) {
		// The matrix the map was drawn through (RenderSceneDataRD::update_ubo()).
		Projection correction;
		correction.set_depth_correction(p_flip_y);
		view.own_depth = true;
		view.use_occlusion = true;
		view.view_projection = (correction * p_projection) * Projection(p_transform.affine_inverse());
		view.depth_size = p_rect.size;
		// A margin on top of the nearest depth of a caster, for the depth buffer's own steps (16 bits in the directional atlas).
		view.depth_margin = 0.001f;
	}
	gpu_driven_shadow_views.push_back(view);

	RendererRD::GpuDrivenRD::ShadowPass pass;
	pass.key = pass_key;
	pass.view_index = view_index;
	pass.first_run = gpu_driven_shadow_runs.size();
	pass.run_count = runs.size();
	pass.first_multimesh = gpu_driven_shadow_multimeshes.size();
	pass.multimesh_count = casters.size();
	pass.two_phase = two_phase;
	pass.depth_texture = depth_texture;
	pass.rect = p_rect;
	for (const RendererRD::GpuDrivenRD::Run &run : runs) {
		gpu_driven_shadow_runs.push_back(run);
	}
	for (const RendererRD::GpuDrivenRD::MultiMeshDraw &draw : casters) {
		gpu_driven_shadow_multimeshes.push_back(draw);
	}
	while (gpu_driven_shadow_pass_for.size() < pass_index) {
		gpu_driven_shadow_pass_for.push_back(-1);
	}
	gpu_driven_shadow_pass_for.push_back(gpu_driven_shadow_passes.size());
	gpu_driven_shadow_passes.push_back(pass);
}

void RenderForwardClustered::_gpu_driven_shadow_cull() {
	gpu_driven_shadow_result.draws.clear();
	gpu_driven_shadow_result.draws_2.clear();
	gpu_driven_shadow_result.draws_all.clear();
	gpu_driven_shadow_result.draw_for_element.clear();
	if (gpu_driven == nullptr || gpu_driven_shadow_passes.is_empty()) {
		return;
	}
	GPU_DRIVEN_STAGE(STAGE_GPU_DRIVEN_CULL);
	RD::get_singleton()->draw_command_begin_label("GPU Driven Shadow Cull");
	RENDER_TIMESTAMP("GPU Driven Shadow Cull");
	gpu_driven->shadow_cull_begin(gpu_driven_shadow_views, gpu_driven_shadow_runs, gpu_driven_shadow_bounds.ptr(), gpu_driven_shadow_ids.ptr(), gpu_driven_shadow_multimeshes, render_list[RENDER_LIST_SECONDARY].elements.size(), scene_shader.default_shader_rd, TRANSFORMS_UNIFORM_SET, gpu_driven_shadow_passes, gpu_driven_shadow_result);
	RENDER_TIMESTAMP("GPU Driven Shadow Cull Done");
	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardClustered::_gpu_driven_shadow_finish() {
	if (gpu_driven == nullptr || gpu_driven_shadow_passes.is_empty()) {
		return;
	}
	GPU_DRIVEN_STAGE(STAGE_GPU_DRIVEN_CULL);
	// A pyramid of each map as its first phase drew it, and the second phase's choice of casters.
	RD::get_singleton()->draw_command_begin_label("GPU Driven Shadow Cull, Second Phase");
	RENDER_TIMESTAMP("GPU Driven Shadow Cull Second Phase");
	gpu_driven->shadow_cull_finish();
	RENDER_TIMESTAMP("GPU Driven Shadow Cull Second Phase Done");
	RD::get_singleton()->draw_command_end_label();
	if (!gpu_driven_shadow_result.is_two_phase()) {
		return;
	}
	// The casters that turned up are drawn into the maps on top of the first phase's (the depth is loaded, not cleared).
	for (uint32_t i = 0; i < scene_state.shadow_passes.size(); i++) {
		if (i >= gpu_driven_shadow_pass_for.size() || gpu_driven_shadow_pass_for[i] < 0 || !gpu_driven_shadow_passes[gpu_driven_shadow_pass_for[i]].two_phase) {
			continue;
		}
		SceneState::ShadowPass &shadow_pass = scene_state.shadow_passes[i];
		RenderListParameters render_list_parameters(render_list[RENDER_LIST_SECONDARY].elements.ptr() + shadow_pass.element_from, render_list[RENDER_LIST_SECONDARY].element_info.ptr() + shadow_pass.element_from, shadow_pass.element_count, shadow_pass.flip_cull, shadow_pass.pass_mode, 0, true, false, shadow_pass.rp_uniform_set, false, Vector2(), shadow_pass.lod_distance_multiplier, shadow_pass.screen_mesh_lod_threshold, 1, shadow_pass.element_from);
		render_list_parameters.gpu_driven = &gpu_driven_shadow_result;
		render_list_parameters.gpu_driven_phases = 2;
		render_list_parameters.gpu_driven_only = true;
		_render_list_with_draw_list(&render_list_parameters, shadow_pass.framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 0.0f, 0, shadow_pass.rect);
	}
}

void RenderForwardClustered::_gpu_driven_clear_shadow() {
	gpu_driven_shadow_views.clear();
	gpu_driven_shadow_multimeshes.clear();
	gpu_driven_shadow_runs.clear();
	gpu_driven_shadow_passes.clear();
	gpu_driven_shadow_pass_for.clear();
	gpu_driven_shadow_result.draws.clear();
	gpu_driven_shadow_result.draws_2.clear();
	gpu_driven_shadow_result.draws_all.clear();
	gpu_driven_shadow_result.draw_for_element.clear();
}
