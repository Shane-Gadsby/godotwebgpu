/**************************************************************************/
/*  rasterizer_scene_gles3.cpp                                            */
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

#include "rasterizer_scene_gles3.h"

#ifdef GLES3_ENABLED

#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "core/templates/sort_array.h"
#include "drivers/gles3/effects/copy_effects.h"
#include "drivers/gles3/effects/cubemap_filter.h"
#include "drivers/gles3/effects/feed_effects.h"
#include "drivers/gles3/effects/post_effects.h"
#include "drivers/gles3/environment/fog.h"
#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/config.h"
#include "drivers/gles3/storage/mesh_storage.h"
#include "drivers/gles3/storage/particles_storage.h"
#include "drivers/gles3/storage/render_scene_buffers_gles3.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"
#include "servers/camera/camera_feed.h"
#include "servers/camera/camera_server.h"
#include "servers/rendering/rendering_server_default.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/storage/ltc_lut.gen.h"

// An object that shows less than this is drawn blended, as in Forward+.
static constexpr float FADE_ALPHA_PASS_THRESHOLD = 0.999f;

#ifdef WEB_ENABLED
// From Emscripten's WebGL library; no header declares it under this name.
extern "C" void glMultiDrawElementsWEBGL(GLenum p_mode, const GLsizei *p_counts, GLenum p_type, const void *const *p_offsets, GLsizei p_draw_count);
#endif

RasterizerSceneGLES3 *RasterizerSceneGLES3::singleton = nullptr;

RenderGeometryInstance *RasterizerSceneGLES3::geometry_instance_create(RID p_base) {
	RSE::InstanceType type = RSG::utilities->get_base_type(p_base);
	ERR_FAIL_COND_V(!((1 << type) & RSE::INSTANCE_GEOMETRY_MASK), nullptr);

	GeometryInstanceGLES3 *ginstance = geometry_instance_alloc.alloc();
	ginstance->data = memnew(GeometryInstanceGLES3::Data);

	ginstance->data->base = p_base;
	ginstance->data->base_type = type;
	ginstance->data->dependency_tracker.userdata = ginstance;
	ginstance->data->dependency_tracker.changed_callback = _geometry_instance_dependency_changed;
	ginstance->data->dependency_tracker.deleted_callback = _geometry_instance_dependency_deleted;

	ginstance->_mark_dirty();

	return ginstance;
}

uint32_t RasterizerSceneGLES3::geometry_instance_get_pair_mask() {
	return ((1 << RSE::INSTANCE_LIGHT) | (1 << RSE::INSTANCE_REFLECTION_PROBE) | (1 << RSE::INSTANCE_DECAL));
}

uint32_t RasterizerSceneGLES3::get_max_lights_total() {
	return (uint32_t)GLES3::Config::get_singleton()->max_renderable_lights;
}

uint32_t RasterizerSceneGLES3::get_max_lights_per_mesh() {
	return (uint32_t)GLES3::Config::get_singleton()->max_lights_per_object;
}

// The radius, in shadow texels, of the disk Forward+ samples at each soft shadow quality, for a shadow_blur of 1.
static const float SHADOW_FILTER_RADIUS[RSE::SHADOW_QUALITY_MAX] = { 1.0, 1.5, 2.0, 2.0, 3.0, 4.0 };

// How far apart, in shadow texels, the soft filters of scene.glsl (sample_shadow()) place their lookups. The constants give
// their grids the variance of Forward+'s disk.
static float _shadow_filter_step(RSE::ShadowQuality p_quality, float p_blur) {
	const float grid = p_quality >= RSE::SHADOW_QUALITY_SOFT_MEDIUM ? 0.1936492f : 0.2236068f; // sqrt(3 / 80), 1 / sqrt(20).
	return SHADOW_FILTER_RADIUS[p_quality] * p_blur * grid;
}

// A wider filter reaches further along a sloping receiver, so the depth bias of sun and spot lights grows with it, as in Forward+.
// Both are applied in the shadow matrices, when the map is looked up.
static float _shadow_filter_bias_scale(RSE::ShadowQuality p_quality, float p_blur) {
	return p_quality == RSE::SHADOW_QUALITY_HARD ? 1.0f : MAX(SHADOW_FILTER_RADIUS[p_quality] * p_blur, 1.0f);
}

void RasterizerSceneGLES3::GeometryInstanceGLES3::clear_light_instances() {
	paired_omni_light_count = 0;
	paired_spot_light_count = 0;
	paired_area_light_count = 0;
	paired_omni_lights.clear();
	paired_spot_lights.clear();
	paired_area_lights.clear();
	light_list_version = 0;
}

void RasterizerSceneGLES3::GeometryInstanceGLES3::pair_light_instance(
		const RID p_light_instance, RSE::LightType light_type, uint32_t placement_idx) {
	light_list_version = 0;
	if (placement_idx < GLES3::Config::get_singleton()->max_lights_per_object) {
		switch (light_type) {
			case RSE::LIGHT_OMNI: {
				if (placement_idx >= paired_omni_light_count) {
					paired_omni_lights.push_back(p_light_instance);
					++paired_omni_light_count;
				} else {
					paired_omni_lights[placement_idx] = p_light_instance;
				}
			} break;
			case RSE::LIGHT_SPOT: {
				if (placement_idx >= paired_spot_light_count) {
					paired_spot_lights.push_back(p_light_instance);
					++paired_spot_light_count;
				} else {
					paired_spot_lights[placement_idx] = p_light_instance;
				}
			} break;
			case RSE::LIGHT_AREA: {
				if (placement_idx >= paired_area_light_count) {
					paired_area_lights.push_back(p_light_instance);
					++paired_area_light_count;
				} else {
					paired_area_lights[placement_idx] = p_light_instance;
				}
			} break;
			default:
				break;
		}
	}
}

void RasterizerSceneGLES3::GeometryInstanceGLES3::pair_reflection_probe_instances(const RID *p_reflection_probe_instances, uint32_t p_reflection_probe_instance_count) {
	paired_reflection_probes.clear();
	probe_list_key = 0;

	for (uint32_t i = 0; i < p_reflection_probe_instance_count; i++) {
		paired_reflection_probes.push_back(p_reflection_probe_instances[i]);
	}
}

void RasterizerSceneGLES3::GeometryInstanceGLES3::pair_decal_instances(const RID *p_decal_instances, uint32_t p_decal_instance_count) {
	decals_count = p_decal_instance_count < (uint32_t)MAX_DECAL_CULL ? p_decal_instance_count : (uint32_t)MAX_DECAL_CULL;
	for (uint32_t i = 0; i < decals_count; i++) {
		decals[i] = GLES3::TextureStorage::get_singleton()->decal_instance_get_decal_id(p_decal_instances[i]);
	}
}

void RasterizerSceneGLES3::geometry_instance_free(RenderGeometryInstance *p_geometry_instance) {
	GeometryInstanceGLES3 *ginstance = static_cast<GeometryInstanceGLES3 *>(p_geometry_instance);
	ERR_FAIL_NULL(ginstance);
	GeometryInstanceSurface *surf = ginstance->surface_caches;
	while (surf) {
		GeometryInstanceSurface *next = surf->next;
		geometry_instance_surface_alloc.free(surf);
		surf = next;
	}
	memdelete(ginstance->data);
	geometry_instance_alloc.free(ginstance);
}

void RasterizerSceneGLES3::GeometryInstanceGLES3::set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) {
	RenderGeometryInstanceBase::set_transform(p_transform, p_aabb, p_transformed_aabb);
	// Also how moved bones, blend shapes and multimesh bounds arrive. The first call only places the instance.
	shadow_changed_since_made = shadow_change != 0;
	shadow_change = ++RasterizerSceneGLES3::get_singleton()->shadow_change_count;
	if (paired_reflection_probes.size() > 2) {
		probe_list_key = 0; // Which two are the nearest may have changed.
	}
}

// A number that differs when the casters of a split that have ever changed are others, or changed again: moved, hidden, freed or
// gone from the split. Casters that never changed are left out, as a turning camera brings them in and out of the cull. False
// when a caster animates on its own, and the split has to be drawn every frame.
bool RasterizerSceneGLES3::_shadow_casters_signature(const PagedArray<RenderGeometryInstance *> &p_instances, uint64_t &r_signature) const {
	GLES3::MeshStorage *mesh_storage = GLES3::MeshStorage::get_singleton();
	r_signature = 0;
	for (uint64_t i = 0; i < p_instances.size(); i++) {
		const GeometryInstanceGLES3 *inst = static_cast<const GeometryInstanceGLES3 *>(p_instances[i]);
		if (inst->shadow_animated) {
			return false;
		}
		if (inst->shadow_changed_since_made) {
			r_signature += hash_one_uint64(inst->shadow_change);
		}
		if (inst->data->base_type == RSE::INSTANCE_MULTIMESH) {
			// With custom bounds, new instance data reaches no instance.
			const uint64_t version = mesh_storage->multimesh_get_data_version(inst->data->base);
			if (version > 1) {
				r_signature += hash_one_uint64(inst->data->base.get_id() ^ (version << 40));
			}
		}
	}
	return true;
}

void RasterizerSceneGLES3::GeometryInstanceGLES3::_mark_dirty() {
	// A new mesh or material on an instance that was placed.
	if (shadow_change != 0) {
		shadow_changed_since_made = true;
		shadow_change = ++RasterizerSceneGLES3::get_singleton()->shadow_change_count;
	}
	if (dirty_list_element.in_list()) {
		return;
	}

	//clear surface caches
	GeometryInstanceSurface *surf = surface_caches;

	while (surf) {
		GeometryInstanceSurface *next = surf->next;
		RasterizerSceneGLES3::get_singleton()->geometry_instance_surface_alloc.free(surf);
		surf = next;
	}

	surface_caches = nullptr;

	RasterizerSceneGLES3::get_singleton()->geometry_instance_dirty_list.add(&dirty_list_element);
}

void RasterizerSceneGLES3::GeometryInstanceGLES3::set_use_lightmap(RID p_lightmap_instance, const Rect2 &p_lightmap_uv_scale, int p_lightmap_slice_index) {
	lightmap_instance = p_lightmap_instance;
	lightmap_uv_scale = p_lightmap_uv_scale;
	lightmap_slice_index = p_lightmap_slice_index;

	_mark_dirty();
}

void RasterizerSceneGLES3::GeometryInstanceGLES3::set_lightmap_capture(const Color *p_sh9) {
	if (p_sh9) {
		if (lightmap_sh == nullptr) {
			lightmap_sh = memnew(GeometryInstanceLightmapSH);
		}

		memcpy(lightmap_sh->sh, p_sh9, sizeof(Color) * 9);
	} else {
		if (lightmap_sh != nullptr) {
			memdelete(lightmap_sh);
			lightmap_sh = nullptr;
		}
	}
	_mark_dirty();
}

void RasterizerSceneGLES3::_update_dirty_geometry_instances() {
	while (geometry_instance_dirty_list.first()) {
		_geometry_instance_update(geometry_instance_dirty_list.first()->self());
	}
}

void RasterizerSceneGLES3::_geometry_instance_dependency_changed(Dependency::DependencyChangedNotification p_notification, DependencyTracker *p_tracker) {
	switch (p_notification) {
		case Dependency::DEPENDENCY_CHANGED_MATERIAL:
		case Dependency::DEPENDENCY_CHANGED_MESH:
		case Dependency::DEPENDENCY_CHANGED_PARTICLES:
		case Dependency::DEPENDENCY_CHANGED_MULTIMESH:
		case Dependency::DEPENDENCY_CHANGED_SKELETON_DATA: {
			static_cast<RenderGeometryInstance *>(p_tracker->userdata)->_mark_dirty();
			static_cast<GeometryInstanceGLES3 *>(p_tracker->userdata)->data->dirty_dependencies = true;
		} break;
		case Dependency::DEPENDENCY_CHANGED_MULTIMESH_VISIBLE_INSTANCES: {
			GeometryInstanceGLES3 *ginstance = static_cast<GeometryInstanceGLES3 *>(p_tracker->userdata);
			if (ginstance->data->base_type == RSE::INSTANCE_MULTIMESH) {
				ginstance->instance_count = GLES3::MeshStorage::get_singleton()->multimesh_get_instances_to_draw(ginstance->data->base);
			}
		} break;
		default: {
			//rest of notifications of no interest
		} break;
	}
}

void RasterizerSceneGLES3::_geometry_instance_dependency_deleted(const RID &p_dependency, DependencyTracker *p_tracker) {
	static_cast<RenderGeometryInstance *>(p_tracker->userdata)->_mark_dirty();
	static_cast<GeometryInstanceGLES3 *>(p_tracker->userdata)->data->dirty_dependencies = true;
}

void RasterizerSceneGLES3::_geometry_instance_add_surface_with_material(GeometryInstanceGLES3 *ginstance, uint32_t p_surface, GLES3::SceneMaterialData *p_material, uint32_t p_material_id, uint32_t p_shader_id, RID p_mesh) {
	GLES3::MeshStorage *mesh_storage = GLES3::MeshStorage::get_singleton();

	bool has_read_screen_alpha = p_material->shader_data->uses_screen_texture || p_material->shader_data->uses_depth_texture || p_material->shader_data->uses_normal_texture;
	bool has_base_alpha = ((p_material->shader_data->uses_alpha && (!p_material->shader_data->uses_alpha_clip || p_material->shader_data->uses_alpha_antialiasing)) || has_read_screen_alpha);
	bool has_blend_alpha = p_material->shader_data->uses_blend_alpha;
	bool has_alpha = has_base_alpha || has_blend_alpha;

	uint32_t flags = 0;

	if (p_material->shader_data->uses_screen_texture) {
		flags |= GeometryInstanceSurface::FLAG_USES_SCREEN_TEXTURE;
	}

	if (p_material->shader_data->uses_depth_texture) {
		flags |= GeometryInstanceSurface::FLAG_USES_DEPTH_TEXTURE;
	}

	if (p_material->shader_data->uses_normal_texture) {
		flags |= GeometryInstanceSurface::FLAG_USES_NORMAL_TEXTURE;
	}

	if (ginstance->data->cast_double_sided_shadows) {
		flags |= GeometryInstanceSurface::FLAG_USES_DOUBLE_SIDED_SHADOWS;
	}

	if (p_material->shader_data->stencil_enabled) {
		flags |= GeometryInstanceSurface::FLAG_USES_STENCIL;
	}

	if (has_alpha || has_read_screen_alpha || p_material->shader_data->depth_draw == GLES3::SceneShaderData::DEPTH_DRAW_DISABLED || p_material->shader_data->depth_test != GLES3::SceneShaderData::DEPTH_TEST_ENABLED) {
		//material is only meant for alpha pass
		flags |= GeometryInstanceSurface::FLAG_PASS_ALPHA;
		if ((p_material->shader_data->uses_depth_prepass_alpha || p_material->shader_data->uses_alpha_antialiasing) && !(p_material->shader_data->depth_draw == GLES3::SceneShaderData::DEPTH_DRAW_DISABLED || p_material->shader_data->depth_test != GLES3::SceneShaderData::DEPTH_TEST_ENABLED)) {
			flags |= GeometryInstanceSurface::FLAG_PASS_DEPTH;
			flags |= GeometryInstanceSurface::FLAG_PASS_SHADOW;
		}
	} else {
		flags |= GeometryInstanceSurface::FLAG_PASS_OPAQUE;
		flags |= GeometryInstanceSurface::FLAG_PASS_DEPTH;
		flags |= GeometryInstanceSurface::FLAG_PASS_SHADOW;
	}

	if (p_material->shader_data->stencil_enabled) {
		if (p_material->shader_data->stencil_flags & GLES3::SceneShaderData::STENCIL_FLAG_READ) {
			// Stencil materials which read from the stencil buffer must be in the alpha pass.
			// This is critical to preserve compatibility once we'll have the compositor.
			if (!(flags & GeometryInstanceSurface::FLAG_PASS_ALPHA)) {
				String shader_path = p_material->shader_data->path.is_empty() ? "" : "(" + p_material->shader_data->path + ")";
				ERR_PRINT_ED(vformat("Attempting to use a shader %s that reads stencil but is not in the alpha queue. Ensure the material uses alpha blending or has depth_draw disabled or depth_test disabled.", shader_path));
			}
		}
	}

	GLES3::SceneMaterialData *material_shadow = nullptr;
	void *surface_shadow = nullptr;
	if (p_material->shader_data->uses_shared_shadow_material()) {
		flags |= GeometryInstanceSurface::FLAG_USES_SHARED_SHADOW_MATERIAL;
		material_shadow = static_cast<GLES3::SceneMaterialData *>(GLES3::MaterialStorage::get_singleton()->material_get_data(scene_globals.default_material, RSE::SHADER_SPATIAL));

		if ((flags & GeometryInstanceSurface::FLAG_PASS_OPAQUE) && p_material->shader_data->uses_shared_depth_material()) {
			flags |= GeometryInstanceSurface::FLAG_USES_SHARED_DEPTH_MATERIAL;
		}

		RID shadow_mesh = mesh_storage->mesh_get_shadow_mesh(p_mesh);

		if (shadow_mesh.is_valid()) {
			surface_shadow = mesh_storage->mesh_get_surface(shadow_mesh, p_surface);
		}

	} else {
		material_shadow = p_material;
	}

	GeometryInstanceSurface *sdcache = geometry_instance_surface_alloc.alloc();

	sdcache->flags = flags;

	sdcache->shader = p_material->shader_data;
	sdcache->material = p_material;
	sdcache->surface = mesh_storage->mesh_get_surface(p_mesh, p_surface);
	sdcache->primitive = mesh_storage->mesh_surface_get_primitive(sdcache->surface);
	sdcache->surface_index = p_surface;

	if (ginstance->data->dirty_dependencies) {
		RSG::utilities->base_update_dependency(p_mesh, &ginstance->data->dependency_tracker);
	}

	//shadow
	sdcache->shader_shadow = material_shadow->shader_data;
	sdcache->material_shadow = material_shadow;

	sdcache->surface_shadow = surface_shadow ? surface_shadow : sdcache->surface;

	sdcache->owner = ginstance;

	sdcache->next = ginstance->surface_caches;
	ginstance->surface_caches = sdcache;

	//sortkey

	sdcache->sort.sort_key1 = 0;
	sdcache->sort.sort_key2 = 0;

	sdcache->sort.surface_index = p_surface;
	sdcache->sort.material_id_low = p_material_id & 0x0000FFFF;
	sdcache->sort.material_id_hi = p_material_id >> 16;
	sdcache->sort.shader_id = p_shader_id;
	sdcache->sort.geometry_id = p_mesh.get_local_index();
	sdcache->sort.priority = p_material->priority;

	GLES3::Mesh::Surface *s = reinterpret_cast<GLES3::Mesh::Surface *>(sdcache->surface);
	if (p_material->shader_data->uses_tangent && !p_material->shader_data->writes_tangent && !(s->format & RSE::ARRAY_FORMAT_TANGENT)) {
		String shader_path = p_material->shader_data->path.is_empty() ? "" : "(" + p_material->shader_data->path + ")";
		String mesh_path = mesh_storage->mesh_get_path(p_mesh).is_empty() ? "" : "(" + mesh_storage->mesh_get_path(p_mesh) + ")";
		WARN_PRINT_ED(vformat("Attempting to use a shader %s that requires tangents with a mesh %s that doesn't contain tangents. Ensure that meshes are imported with the 'ensure_tangents' option. If creating your own meshes, add an `ARRAY_TANGENT` array (when using ArrayMesh) or call `generate_tangents()` (when using SurfaceTool).", shader_path, mesh_path));
	}
}

void RasterizerSceneGLES3::_geometry_instance_add_surface_with_material_chain(GeometryInstanceGLES3 *ginstance, uint32_t p_surface, GLES3::SceneMaterialData *p_material_data, RID p_mat_src, RID p_mesh) {
	GLES3::SceneMaterialData *material_data = p_material_data;
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();

	_geometry_instance_add_surface_with_material(ginstance, p_surface, material_data, p_mat_src.get_local_index(), material_storage->material_get_shader_id(p_mat_src), p_mesh);

	while (material_data->next_pass.is_valid()) {
		RID next_pass = material_data->next_pass;
		material_data = static_cast<GLES3::SceneMaterialData *>(material_storage->material_get_data(next_pass, RSE::SHADER_SPATIAL));
		if (!material_data || !material_data->shader_data->valid) {
			break;
		}
		if (ginstance->data->dirty_dependencies) {
			material_storage->material_update_dependency(next_pass, &ginstance->data->dependency_tracker);
		}
		_geometry_instance_add_surface_with_material(ginstance, p_surface, material_data, next_pass.get_local_index(), material_storage->material_get_shader_id(next_pass), p_mesh);
	}
}

void RasterizerSceneGLES3::_geometry_instance_add_surface(GeometryInstanceGLES3 *ginstance, uint32_t p_surface, RID p_material, RID p_mesh) {
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	RID m_src;

	m_src = ginstance->data->material_override.is_valid() ? ginstance->data->material_override : p_material;

	GLES3::SceneMaterialData *material_data = nullptr;

	if (m_src.is_valid()) {
		material_data = static_cast<GLES3::SceneMaterialData *>(material_storage->material_get_data(m_src, RSE::SHADER_SPATIAL));
		if (!material_data || !material_data->shader_data->valid) {
			material_data = nullptr;
		}
	}

	if (material_data) {
		if (ginstance->data->dirty_dependencies) {
			material_storage->material_update_dependency(m_src, &ginstance->data->dependency_tracker);
		}
	} else {
		material_data = static_cast<GLES3::SceneMaterialData *>(material_storage->material_get_data(scene_globals.default_material, RSE::SHADER_SPATIAL));
		m_src = scene_globals.default_material;
	}

	ERR_FAIL_NULL(material_data);

	_geometry_instance_add_surface_with_material_chain(ginstance, p_surface, material_data, m_src, p_mesh);

	if (ginstance->data->material_overlay.is_valid()) {
		m_src = ginstance->data->material_overlay;

		material_data = static_cast<GLES3::SceneMaterialData *>(material_storage->material_get_data(m_src, RSE::SHADER_SPATIAL));
		if (material_data && material_data->shader_data->valid) {
			if (ginstance->data->dirty_dependencies) {
				material_storage->material_update_dependency(m_src, &ginstance->data->dependency_tracker);
			}

			_geometry_instance_add_surface_with_material_chain(ginstance, p_surface, material_data, m_src, p_mesh);
		}
	}
}

void RasterizerSceneGLES3::_geometry_instance_update(RenderGeometryInstance *p_geometry_instance) {
	GLES3::MeshStorage *mesh_storage = GLES3::MeshStorage::get_singleton();
	GLES3::ParticlesStorage *particles_storage = GLES3::ParticlesStorage::get_singleton();

	GeometryInstanceGLES3 *ginstance = static_cast<GeometryInstanceGLES3 *>(p_geometry_instance);

	if (ginstance->data->dirty_dependencies) {
		ginstance->data->dependency_tracker.update_begin();
	}

	//add geometry for drawing
	switch (ginstance->data->base_type) {
		case RSE::INSTANCE_MESH: {
			const RID *materials = nullptr;
			uint32_t surface_count;
			RID mesh = ginstance->data->base;

			materials = mesh_storage->mesh_get_surface_count_and_materials(mesh, surface_count);
			if (materials) {
				//if no materials, no surfaces.
				const RID *inst_materials = ginstance->data->surface_materials.ptr();
				uint32_t surf_mat_count = ginstance->data->surface_materials.size();

				for (uint32_t j = 0; j < surface_count; j++) {
					RID material = (j < surf_mat_count && inst_materials[j].is_valid()) ? inst_materials[j] : materials[j];
					_geometry_instance_add_surface(ginstance, j, material, mesh);
				}
			}

			ginstance->instance_count = -1;

		} break;

		case RSE::INSTANCE_MULTIMESH: {
			RID mesh = mesh_storage->multimesh_get_mesh(ginstance->data->base);
			if (mesh.is_valid()) {
				const RID *materials = nullptr;
				uint32_t surface_count;

				materials = mesh_storage->mesh_get_surface_count_and_materials(mesh, surface_count);
				if (materials) {
					for (uint32_t j = 0; j < surface_count; j++) {
						_geometry_instance_add_surface(ginstance, j, materials[j], mesh);
					}
				}

				ginstance->instance_count = mesh_storage->multimesh_get_instances_to_draw(ginstance->data->base);
			}

		} break;
		case RSE::INSTANCE_PARTICLES: {
			int draw_passes = particles_storage->particles_get_draw_passes(ginstance->data->base);

			for (int j = 0; j < draw_passes; j++) {
				RID mesh = particles_storage->particles_get_draw_pass_mesh(ginstance->data->base, j);
				if (!mesh.is_valid()) {
					continue;
				}

				const RID *materials = nullptr;
				uint32_t surface_count;

				materials = mesh_storage->mesh_get_surface_count_and_materials(mesh, surface_count);
				if (materials) {
					for (uint32_t k = 0; k < surface_count; k++) {
						_geometry_instance_add_surface(ginstance, k, materials[k], mesh);
					}
				}
			}

			ginstance->instance_count = particles_storage->particles_get_amount(ginstance->data->base);
		} break;

		default: {
		}
	}

	bool store_transform = true;
	ginstance->base_flags = 0;

	if (ginstance->data->base_type == RSE::INSTANCE_MULTIMESH) {
		ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH;
		if (mesh_storage->multimesh_get_transform_format(ginstance->data->base) == RSE::MULTIMESH_TRANSFORM_2D) {
			ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D;
		}
		if (mesh_storage->multimesh_uses_colors(ginstance->data->base)) {
			ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR;
		}
		if (mesh_storage->multimesh_uses_custom_data(ginstance->data->base)) {
			ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA;
		}

	} else if (ginstance->data->base_type == RSE::INSTANCE_PARTICLES) {
		ginstance->base_flags |= INSTANCE_DATA_FLAG_PARTICLES;
		ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH;

		ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR;
		ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA;

		if (!particles_storage->particles_is_using_local_coords(ginstance->data->base)) {
			store_transform = false;
		}

	} else if (ginstance->data->base_type == RSE::INSTANCE_MESH) {
		if (mesh_storage->skeleton_is_valid(ginstance->data->skeleton)) {
			if (ginstance->data->dirty_dependencies) {
				mesh_storage->skeleton_update_dependency(ginstance->data->skeleton, &ginstance->data->dependency_tracker);
			}
		}
	}

	ginstance->store_transform_cache = store_transform;

	// GPU particles move on the card, and a shader that shapes its own shadow (VERTEX, POSITION, POINT_SIZE) or cuts it
	// out by TIME can change it by itself.
	ginstance->shadow_animated = ginstance->data->base_type == RSE::INSTANCE_PARTICLES;
	for (GeometryInstanceSurface *surf = ginstance->surface_caches; surf; surf = surf->next) {
		if (surf->shader_shadow && (surf->shader_shadow->uses_vertex || surf->shader_shadow->uses_position || surf->shader_shadow->uses_point_size || surf->shader_shadow->is_animated())) {
			ginstance->shadow_animated = true;
		}
	}

	if (ginstance->data->dirty_dependencies) {
		ginstance->data->dependency_tracker.update_end();
		ginstance->data->dirty_dependencies = false;
	}

	ginstance->dirty_list_element.remove_from_list();
}

/* SKY API */

void RasterizerSceneGLES3::_free_sky_data(Sky *p_sky) {
	if (p_sky->radiance != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(p_sky->radiance);
		p_sky->radiance = 0;
		if (p_sky->raw_radiance != 0) {
			GLES3::Utilities::get_singleton()->texture_free_data(p_sky->raw_radiance);
			p_sky->raw_radiance = 0;
		}
		glDeleteFramebuffers(1, &p_sky->radiance_framebuffer);
		p_sky->radiance_framebuffer = 0;
		GLES3::Utilities::get_singleton()->buffer_free_data(p_sky->irradiance_sh_buffer);
		p_sky->irradiance_sh_buffer = 0;
		for (GLuint &texture : p_sky->pass_radiance) {
			if (texture != 0) {
				GLES3::Utilities::get_singleton()->texture_free_data(texture);
				texture = 0;
			}
		}
	}
}

RID RasterizerSceneGLES3::sky_allocate() {
	return sky_owner.allocate_rid();
}

void RasterizerSceneGLES3::sky_initialize(RID p_rid) {
	sky_owner.initialize_rid(p_rid);
}

void RasterizerSceneGLES3::sky_set_radiance_size(RID p_sky, int p_radiance_size) {
	Sky *sky = sky_owner.get_or_null(p_sky);
	ERR_FAIL_NULL(sky);
	ERR_FAIL_COND_MSG(p_radiance_size < 32 || p_radiance_size > 2048, "Sky radiance size must be between 32 and 2048");

	if (sky->radiance_size == p_radiance_size) {
		return; // No need to update
	}

	sky->radiance_size = p_radiance_size;

	_free_sky_data(sky);
	_invalidate_sky(sky);
}

void RasterizerSceneGLES3::sky_set_mode(RID p_sky, RSE::SkyMode p_mode) {
	Sky *sky = sky_owner.get_or_null(p_sky);
	ERR_FAIL_NULL(sky);

	if (sky->mode == p_mode) {
		return;
	}

	sky->mode = p_mode;
	_invalidate_sky(sky);
}

void RasterizerSceneGLES3::sky_set_material(RID p_sky, RID p_material) {
	Sky *sky = sky_owner.get_or_null(p_sky);
	ERR_FAIL_NULL(sky);

	if (sky->material == p_material) {
		return;
	}

	sky->material = p_material;
	_invalidate_sky(sky);
}

float RasterizerSceneGLES3::sky_get_baked_exposure(RID p_sky) const {
	Sky *sky = sky_owner.get_or_null(p_sky);
	ERR_FAIL_NULL_V(sky, 1.0);

	return sky->baked_exposure;
}

void RasterizerSceneGLES3::_invalidate_sky(Sky *p_sky) {
	if (!p_sky->dirty) {
		p_sky->dirty = true;
		p_sky->dirty_list = dirty_sky_list;
		dirty_sky_list = p_sky;
	}
}

GLuint _init_radiance_texture(int p_size, int p_mipmaps, String p_name) {
	const GLES3::Config *config = GLES3::Config::get_singleton();
	GLuint radiance_id = 0;

	glGenTextures(1, &radiance_id);
	glBindTexture(GL_TEXTURE_CUBE_MAP, radiance_id);
#ifdef GL_API_ENABLED
	if (RasterizerUtilGLES3::is_gles_over_gl()) {
		//TODO, on low-end compare this to allocating each face of each mip individually
		// see: https://www.khronos.org/registry/OpenGL-Refpages/es3.0/html/glTexStorage2D.xhtml
		for (int i = 0; i < 6; i++) {
			glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, config->radiance.internal_format, p_size, p_size, 0, config->radiance.format, config->radiance.type, nullptr);
		}

		glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
	}
#endif // GL_API_ENABLED
#ifdef GLES_API_ENABLED
	if (!RasterizerUtilGLES3::is_gles_over_gl()) {
		glTexStorage2D(GL_TEXTURE_CUBE_MAP, p_mipmaps, config->radiance.internal_format, p_size, p_size);
	}
#endif // GLES_API_ENABLED
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, p_mipmaps - 1);

	GLES3::Utilities::get_singleton()->texture_allocated_data(radiance_id, Image::get_image_data_size(p_size, p_size, config->radiance.pixel_size == 8 ? Image::FORMAT_RGBAH : Image::FORMAT_RGBA8, true), p_name);
	return radiance_id;
}

// A cubemap a sky shader's half or quarter resolution pass is kept in, for the radiance map. It holds the color as
// the shader wrote it, with the alpha.
static GLuint _init_sky_pass_radiance_texture(int p_size, const String &p_name) {
	const bool hdr = !GLES3::Config::get_singleton()->radiance.encoded;
	GLuint texture = 0;

	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
	for (int i = 0; i < 6; i++) {
		glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, hdr ? GL_RGBA16F : GL_RGBA8, p_size, p_size, 0, GL_RGBA, hdr ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, nullptr);
	}
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, 0);

	GLES3::Utilities::get_singleton()->texture_allocated_data(texture, p_size * p_size * 6 * (hdr ? 8 : 4), p_name);
	return texture;
}

void RasterizerSceneGLES3::_update_dirty_skys() {
	Sky *sky = dirty_sky_list;

	while (sky) {
		if (sky->radiance == 0) {
			sky->mipmap_count = _sky_get_mipmap_count(sky->radiance_size);
			// Left uninitialized, will attach a texture at render time
			glGenFramebuffers(1, &sky->radiance_framebuffer);
			sky->radiance = _init_radiance_texture(sky->radiance_size, sky->mipmap_count, "Sky radiance texture");
			sky->irradiance_sh_buffer = GLES3::CubemapFilter::get_singleton()->create_irradiance_buffer();
		}

		sky->reflection_dirty = true;
		sky->processing_layer = 0;

		Sky *next = sky->dirty_list;
		sky->dirty_list = nullptr;
		sky->dirty = false;
		sky = next;
	}

	dirty_sky_list = nullptr;
}

GLES3::SkyMaterialData *RasterizerSceneGLES3::_get_flat_color_sky_material_data(RID p_env) {
	ERR_FAIL_COND_V(p_env.is_null(), nullptr);

	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();

	GLES3::SkyMaterialData *material_data = nullptr;
	RID sky_material = sky_globals.fog_material;

	material_data = static_cast<GLES3::SkyMaterialData *>(material_storage->material_get_data(sky_material, RSE::SHADER_SKY));

	if (!material_data) {
		sky_material = sky_globals.default_material;
		material_data = static_cast<GLES3::SkyMaterialData *>(material_storage->material_get_data(sky_material, RSE::SHADER_SKY));
	}

	return material_data;
}

GLES3::SkyMaterialData *RasterizerSceneGLES3::_get_sky_material_data(RID p_env) {
	ERR_FAIL_COND_V(p_env.is_null(), nullptr);

	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	Sky *sky = sky_owner.get_or_null(environment_get_sky(p_env));

	GLES3::SkyMaterialData *material_data = nullptr;
	RID sky_material;

	if (sky) {
		sky_material = sky->material;

		if (sky_material.is_valid()) {
			material_data = static_cast<GLES3::SkyMaterialData *>(material_storage->material_get_data(sky_material, RSE::SHADER_SKY));
			if (!material_data || !material_data->shader_data->valid) {
				material_data = nullptr;
			}
		}
	}

	if (!material_data) {
		sky_material = sky_globals.default_material;
		material_data = static_cast<GLES3::SkyMaterialData *>(material_storage->material_get_data(sky_material, RSE::SHADER_SKY));
	}

	return material_data;
}

bool RasterizerSceneGLES3::_sky_lights_differ(const DirectionalLightData *p_a, uint32_t p_a_count, const DirectionalLightData *p_b, uint32_t p_b_count) {
	if (p_a_count != p_b_count) {
		return true;
	}
	for (uint32_t i = 0; i < p_a_count; i++) {
		if (p_a[i].direction[0] != p_b[i].direction[0] ||
				p_a[i].direction[1] != p_b[i].direction[1] ||
				p_a[i].direction[2] != p_b[i].direction[2] ||
				p_a[i].energy != p_b[i].energy ||
				p_a[i].color[0] != p_b[i].color[0] ||
				p_a[i].color[1] != p_b[i].color[1] ||
				p_a[i].color[2] != p_b[i].color[2] ||
				p_a[i].enabled != p_b[i].enabled ||
				p_a[i].size != p_b[i].size) {
			return true;
		}
	}
	return false;
}

void RasterizerSceneGLES3::_setup_sky(const RenderDataGLES3 *p_render_data, const PagedArray<RID> &p_lights, const Projection &p_projection, const Transform3D &p_transform, const Size2i p_screen_size) {
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
	ERR_FAIL_COND(p_render_data->environment.is_null());

	GLES3::SkyMaterialData *material_data = _get_sky_material_data(p_render_data->environment);
	ERR_FAIL_NULL(material_data);

	GLES3::SkyShaderData *shader_data = material_data->shader_data;
	ERR_FAIL_NULL(shader_data);

	Sky *sky = sky_owner.get_or_null(environment_get_sky(p_render_data->environment));
	if (sky) {
		RSE::SkyMode sky_mode = sky->mode;

		if (sky_mode == RSE::SKY_MODE_AUTOMATIC) {
			bool sun_scatter_enabled = environment_get_fog_enabled(p_render_data->environment) && environment_get_fog_sun_scatter(p_render_data->environment) > 0.001;

			if (shader_data->uses_time || shader_data->uses_position) {
				sky_mode = RSE::SKY_MODE_REALTIME;
			} else if (shader_data->uses_light || sun_scatter_enabled || shader_data->ubo_size > 0) {
				sky_mode = RSE::SKY_MODE_INCREMENTAL;
			} else {
				sky_mode = RSE::SKY_MODE_QUALITY;
			}
		}
		sky->internal_mode = sky_mode;

		if (shader_data->uses_time && time - sky->prev_time > 0.00001) {
			sky->prev_time = time;
			sky->reflection_dirty = true;
			RenderingServerDefault::redraw_request();
		}

		if (environment_get_fog_aerial_perspective(p_render_data->environment) != sky->prev_fog_aerial_perspective) {
			sky->prev_fog_aerial_perspective = environment_get_fog_aerial_perspective(p_render_data->environment);
			sky->reflection_dirty = true;
			RenderingServerDefault::redraw_request();
		}

		if (environment_get_fog_light_color(p_render_data->environment) != sky->prev_fog_light_color) {
			sky->prev_fog_light_color = environment_get_fog_light_color(p_render_data->environment);
			sky->reflection_dirty = true;
			RenderingServerDefault::redraw_request();
		}

		if (environment_get_fog_sun_scatter(p_render_data->environment) != sky->prev_fog_sun_scatter) {
			sky->prev_fog_sun_scatter = environment_get_fog_sun_scatter(p_render_data->environment);
			sky->reflection_dirty = true;
			RenderingServerDefault::redraw_request();
		}

		if (environment_get_fog_enabled(p_render_data->environment) != sky->prev_fog_enabled) {
			sky->prev_fog_enabled = environment_get_fog_enabled(p_render_data->environment);
			sky->reflection_dirty = true;
			RenderingServerDefault::redraw_request();
		}

		if (environment_get_fog_density(p_render_data->environment) != sky->prev_fog_density) {
			sky->prev_fog_density = environment_get_fog_density(p_render_data->environment);
			sky->reflection_dirty = true;
			RenderingServerDefault::redraw_request();
		}

		if (environment_get_fog_sky_affect(p_render_data->environment) != sky->prev_fog_sky_affect) {
			sky->prev_fog_sky_affect = environment_get_fog_sky_affect(p_render_data->environment);
			sky->reflection_dirty = true;
			RenderingServerDefault::redraw_request();
		}

		if (environment_get_fog_light_energy(p_render_data->environment) != sky->prev_fog_light_energy) {
			sky->prev_fog_light_energy = environment_get_fog_light_energy(p_render_data->environment);
			sky->reflection_dirty = true;
			RenderingServerDefault::redraw_request();
		}

		if (material_data != sky->prev_material) {
			sky->prev_material = material_data;
			sky->reflection_dirty = true;
		}

		if (material_data->uniform_set_updated) {
			material_data->uniform_set_updated = false;
			sky->reflection_dirty = true;
		}

		if (!p_transform.origin.is_equal_approx(sky->prev_position) && shader_data->uses_position) {
			sky->prev_position = p_transform.origin;
			sky->reflection_dirty = true;
		}
	}

	bool sun_scatter_enabled = environment_get_fog_enabled(p_render_data->environment) && environment_get_fog_sun_scatter(p_render_data->environment) > 0.001;
	glBindBufferBase(GL_UNIFORM_BUFFER, SKY_DIRECTIONAL_LIGHT_UNIFORM_LOCATION, sky_globals.directional_light_buffer);

	glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 4);
	glBindTexture(GL_TEXTURE_2D, GLES3::MaterialStorage::get_singleton()->global_shader_parameters_get_texture());
	if (shader_data->uses_light || sun_scatter_enabled) {
		sky_globals.directional_light_count = 0;
		for (int i = 0; i < (int)p_lights.size(); i++) {
			GLES3::LightInstance *li = GLES3::LightStorage::get_singleton()->get_light_instance(p_lights[i]);
			if (!li) {
				continue;
			}
			RID base = li->light;

			ERR_CONTINUE(base.is_null());

			RSE::LightType type = light_storage->light_get_type(base);
			if (type == RSE::LIGHT_DIRECTIONAL && light_storage->light_directional_get_sky_mode(base) != RSE::LIGHT_DIRECTIONAL_SKY_MODE_LIGHT_ONLY) {
				DirectionalLightData &sky_light_data = sky_globals.directional_lights[sky_globals.directional_light_count];
				Transform3D light_transform = li->transform;
				Vector3 world_direction = light_transform.basis.xform(Vector3(0, 0, 1)).normalized();

				sky_light_data.direction[0] = world_direction.x;
				sky_light_data.direction[1] = world_direction.y;
				sky_light_data.direction[2] = world_direction.z;

				float sign = light_storage->light_is_negative(base) ? -1 : 1;
				sky_light_data.energy = sign * light_storage->light_get_param(base, RSE::LIGHT_PARAM_ENERGY);

				if (is_using_physical_light_units()) {
					sky_light_data.energy *= light_storage->light_get_param(base, RSE::LIGHT_PARAM_INTENSITY);
				}

				if (p_render_data->camera_attributes.is_valid()) {
					sky_light_data.energy *= RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
				}

				// LIGHTn_COLOR is linear, as in Forward+.
				Color linear_col = light_storage->light_get_color(base).srgb_to_linear();
				sky_light_data.color[0] = linear_col.r;
				sky_light_data.color[1] = linear_col.g;
				sky_light_data.color[2] = linear_col.b;

				sky_light_data.enabled = true;

				float angular_diameter = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SIZE);
				sky_light_data.size = Math::deg_to_rad(angular_diameter);
				sky_globals.directional_light_count++;
				if (sky_globals.directional_light_count >= sky_globals.max_directional_lights) {
					break;
				}
			}
		}
		// Check whether the directional_light_buffer changes
		bool light_data_dirty = false;

		// Light buffer is dirty if we have fewer or more lights
		// If we have fewer lights, make sure that old lights are disabled
		if (sky_globals.directional_light_count != sky_globals.last_frame_directional_light_count) {
			light_data_dirty = true;
			for (uint32_t i = sky_globals.directional_light_count; i < sky_globals.max_directional_lights; i++) {
				sky_globals.directional_lights[i].enabled = false;
				sky_globals.last_frame_directional_lights[i].enabled = false;
			}
		}

		// The buffer holds the lights of the last view, whichever sky it had. Whether this sky changed is another matter:
		// compare with the lights it was baked for, or views with different lights make each other's skies bake again.
		if (sky && _sky_lights_differ(sky->lights, sky->light_count, sky_globals.directional_lights, sky_globals.directional_light_count)) {
			for (uint32_t i = 0; i < sky_globals.directional_light_count; i++) {
				sky->lights[i] = sky_globals.directional_lights[i];
			}
			sky->light_count = sky_globals.directional_light_count;
			sky->reflection_dirty = true;
		}

		light_data_dirty = light_data_dirty || _sky_lights_differ(sky_globals.last_frame_directional_lights, sky_globals.last_frame_directional_light_count, sky_globals.directional_lights, sky_globals.directional_light_count);

		if (light_data_dirty) {
			glBufferData(GL_UNIFORM_BUFFER, sizeof(DirectionalLightData) * sky_globals.max_directional_lights, sky_globals.directional_lights, GL_STREAM_DRAW);
			glBindBuffer(GL_UNIFORM_BUFFER, 0);

			DirectionalLightData *temp = sky_globals.last_frame_directional_lights;
			sky_globals.last_frame_directional_lights = sky_globals.directional_lights;
			sky_globals.directional_lights = temp;
			sky_globals.last_frame_directional_light_count = sky_globals.directional_light_count;
		}
	}

	if (p_render_data->view_count > 1) {
		glBindBufferBase(GL_UNIFORM_BUFFER, SKY_MULTIVIEW_UNIFORM_LOCATION, scene_state.multiview_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, 0);
	}

	if (sky && !sky->radiance) {
		_invalidate_sky(sky);
		_update_dirty_skys();
	}
}

// What the Compatibility renderer stores for a plain color background (sRGB encoded, before the luminance multiplier),
// so that the clear can write it: the color as linear light with the background energy, behind fog without sun scatter
// (sky.glsl) if p_fog, and with the exposure. A tone curve or white balance is left to the sky pass. p_color is the
// background color, sRGB encoded.
Color RasterizerSceneGLES3::_get_plain_background_color(RID p_env, const Color &p_color, float p_bg_energy_multiplier, float p_exposure, bool p_fog) const {
	Color color = p_color.srgb_to_linear();
	for (int i = 0; i < 3; i++) {
		color[i] *= p_bg_energy_multiplier;
	}

	if (p_fog) {
		const Color light_color = environment_get_fog_light_color(p_env).srgb_to_linear() * environment_get_fog_light_energy(p_env);
		const Color fog_color = light_color.lerp(color, environment_get_fog_aerial_perspective(p_env));
		color = color.lerp(fog_color, environment_get_fog_sky_affect(p_env));
	}

	for (int i = 0; i < 3; i++) {
		color[i] = MAX(color[i] * p_exposure, 0.0f);
	}
	Color result = color.linear_to_srgb();
	result.a = p_color.a;
	return result;
}

void RasterizerSceneGLES3::_bind_sky_pass_textures(const GLES3::SkyShaderData *p_shader_data, const GLuint *p_passes, GLenum p_target, GLES3::DefaultGLTexture p_default) {
	const bool used[2] = { p_shader_data->uses_half_res_color, p_shader_data->uses_quarter_res_color };
	const int units[2] = { 3, 5 }; // Below the last unit, as sky.glsl has them.
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	const GLES3::Texture *fallback = texture_storage->get_texture(texture_storage->texture_gl_get_default(p_default));
	for (int i = 0; i < 2; i++) {
		if (!used[i]) {
			continue;
		}
		glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - units[i]);
		glBindTexture(p_target, p_passes[i] != 0 ? p_passes[i] : fallback->tex_id);
	}
}

bool RasterizerSceneGLES3::_draw_sky_passes(RID p_env, const Projection &p_projection, const Transform3D &p_transform, float p_sky_energy_multiplier, const Ref<RenderSceneBuffersGLES3> &p_render_buffers, bool p_flip_y) {
	GLES3::SkyMaterialData *material_data = _get_sky_material_data(p_env);
	ERR_FAIL_NULL_V(material_data, true);
	const GLES3::SkyShaderData *shader_data = material_data->shader_data;
	ERR_FAIL_NULL_V(shader_data, true);

	const bool uses[2] = { shader_data->uses_half_res, shader_data->uses_quarter_res };
	if (!uses[0] && !uses[1]) {
		return true;
	}

	const bool multiview = p_render_buffers->get_view_count() > 1;
	const uint32_t layers = p_render_buffers->emulate_multiview ? p_render_buffers->get_view_count() : 1;
	const uint64_t pass_specs[2] = { SkyShaderGLES3::USE_HALF_RES_PASS, SkyShaderGLES3::USE_QUARTER_RES_PASS };
	bool drawn = true;

	scene_state.reset_gl_state();
	scene_state.enable_gl_depth_test(false);
	scene_state.enable_gl_blend(false);
	scene_state.enable_gl_scissor_test(false);
	scene_state.set_gl_cull_mode(RSE::CULL_MODE_DISABLED);

	// The quarter resolution pass first: the half resolution one may read it.
	for (int pass = 1; pass >= 0; pass--) {
		if (!uses[pass]) {
			continue;
		}
		const GLuint fbo = p_render_buffers->ensure_sky_pass_fbo(pass);
		if (fbo == 0) {
			continue;
		}
		const Size2i size = p_render_buffers->get_sky_pass_size(pass);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0, 0, size.x, size.y);
		for (uint32_t layer = 0; layer < layers; layer++) {
			if (p_render_buffers->emulate_multiview) {
				glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, p_render_buffers->get_sky_pass_texture(pass), 0, layer);
				scene_state.multiview_data.view_index = layer;
				_update_scene_ubo(scene_state.multiview_buffer, SCENE_MULTIVIEW_UNIFORM_LOCATION, sizeof(SceneState::MultiviewUBO), &scene_state.multiview_data, "Multiview UBO");
			}
			drawn = _draw_sky(p_env, p_projection, p_transform, p_sky_energy_multiplier, 1.0, multiview, p_flip_y, true, false, false, p_render_buffers, pass_specs[pass]) && drawn;
		}
	}

	if (p_render_buffers->emulate_multiview) {
		scene_state.multiview_data.view_index = 0;
		_update_scene_ubo(scene_state.multiview_buffer, SCENE_MULTIVIEW_UNIFORM_LOCATION, sizeof(SceneState::MultiviewUBO), &scene_state.multiview_data, "Multiview UBO");
	}
	return drawn;
}

bool RasterizerSceneGLES3::_draw_sky(RID p_env, const Projection &p_projection, const Transform3D &p_transform, float p_sky_energy_multiplier, float p_luminance_multiplier, bool p_use_multiview, bool p_flip_y, bool p_apply_environment_effects_in_post, bool p_output_linear, bool p_linear_scene, const Ref<RenderSceneBuffersGLES3> &p_render_buffers, uint64_t p_pass_spec, bool p_hold) {
	ERR_FAIL_COND_V(p_env.is_null(), false);

	RSE::EnvironmentBG background = environment_get_background(p_env);
	GLES3::SkyMaterialData *material_data = (background == RSE::ENV_BG_CLEAR_COLOR || background == RSE::ENV_BG_COLOR) ? _get_flat_color_sky_material_data(p_env) : _get_sky_material_data(p_env);
	ERR_FAIL_NULL_V(material_data, false);
	material_data->bind_uniforms();

	GLES3::SkyShaderData *shader_data = material_data->shader_data;
	ERR_FAIL_NULL_V(shader_data, false);

	uint64_t spec_constants = p_use_multiview ? (uint64_t)SkyShaderGLES3::USE_MULTIVIEW : 0;
	if (p_flip_y) {
		spec_constants |= SkyShaderGLES3::USE_INVERTED_Y;
	}
	// OUTPUT_LINEAR with APPLY_TONEMAPPING is a reflection probe's light as it is, without it a linear scene frame.
	if (!p_apply_environment_effects_in_post || p_output_linear) {
		spec_constants |= SkyShaderGLES3::APPLY_TONEMAPPING;
	}
	if (p_output_linear || p_linear_scene) {
		spec_constants |= SkyShaderGLES3::OUTPUT_LINEAR;
	}
	if (p_pass_spec != 0) {
		// These passes keep the color as written: one program whatever the output is.
		spec_constants &= ~uint64_t(SkyShaderGLES3::APPLY_TONEMAPPING | SkyShaderGLES3::OUTPUT_LINEAR);
		spec_constants |= p_pass_spec;
	}

	// Camera
	Projection camera;

	if (environment_get_sky_custom_fov(p_env)) {
		float near_plane = p_projection.get_z_near();
		float far_plane = p_projection.get_z_far();
		float aspect = p_projection.get_aspect();

		camera.set_perspective(environment_get_sky_custom_fov(p_env), aspect, near_plane, far_plane);
	} else {
		camera = p_projection;
	}

	Projection correction;
	correction.set_depth_correction(p_flip_y, true, false);
	camera = correction * camera;

	Basis sky_transform = environment_get_sky_orientation(p_env);
	sky_transform.invert();
	sky_transform = sky_transform * p_transform.basis;

	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	if (p_hold) {
		// Not drawn without its passes, but compiled alongside them.
		material_storage->shaders.sky_shader.version_is_ready(shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
		return false;
	}
	const bool volumetric = p_pass_spec == 0 && scene_state.volumetric_fog_texture != 0 && environment_get_volumetric_fog_sky_affect(p_env) > 0.0;
	if (volumetric) {
		spec_constants |= SkyShaderGLES3::USE_VOLUMETRIC_FOG;
	}
	bool success = material_storage->shaders.sky_shader.version_bind_or_hold(shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	if (!success) {
		return false;
	}

	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::ORIENTATION, sky_transform, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::PROJECTION, camera.columns[2][0], camera.columns[0][0], camera.columns[2][1], camera.columns[1][1], shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::POSITION, p_transform.origin, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::TIME, time, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::SKY_ENERGY_MULTIPLIER, p_sky_energy_multiplier, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::LUMINANCE_MULTIPLIER, p_luminance_multiplier, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::SOURCE_COLOR_MASK, material_data->source_color_mask, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);

	Color fog_color = environment_get_fog_light_color(p_env).srgb_to_linear() * environment_get_fog_light_energy(p_env);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_ENABLED, environment_get_fog_enabled(p_env), shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_AERIAL_PERSPECTIVE, environment_get_fog_aerial_perspective(p_env), shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_LIGHT_COLOR, fog_color, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_SUN_SCATTER, environment_get_fog_sun_scatter(p_env), shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_DENSITY, environment_get_fog_density(p_env), shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_SKY_AFFECT, environment_get_fog_sky_affect(p_env), shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
	material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::DIRECTIONAL_LIGHT_COUNT, sky_globals.directional_light_count, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);

	if (volumetric) {
		const Vector4 frustum(scene_state.data.volumetric_fog_frustum[2], scene_state.data.volumetric_fog_frustum[3], environment_get_volumetric_fog_length(p_env), environment_get_volumetric_fog_sky_affect(p_env));
		const Vector4 grid(scene_state.data.volumetric_fog_grid[0], scene_state.data.volumetric_fog_grid[1], scene_state.data.volumetric_fog_grid[2], scene_state.data.volumetric_fog_grid[3]);
		material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::VOLUMETRIC_FOG_END, frustum, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
		material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::VOLUMETRIC_FOG_GRID, grid, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
		const Vector2 end_center(scene_state.data.volumetric_fog_center[2], scene_state.data.volumetric_fog_center[3]);
		material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::VOLUMETRIC_FOG_END_CENTER, end_center, shader_data->version, SkyShaderGLES3::MODE_BACKGROUND, spec_constants);
		glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 13);
		glBindTexture(GL_TEXTURE_2D, scene_state.volumetric_fog_texture);
	}

	if (p_use_multiview) {
		glBindBufferBase(GL_UNIFORM_BUFFER, SKY_MULTIVIEW_UNIFORM_LOCATION, scene_state.multiview_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, 0);
	}

	// Global shader uniforms: what the scene's draws left on this unit is something else.
	glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 4);
	glBindTexture(GL_TEXTURE_2D, material_storage->global_shader_parameters_get_texture());

	// The quarter resolution pass reads neither, the half resolution one the quarter's.
	GLuint passes[2] = {};
	if (p_render_buffers.is_valid()) {
		if (p_pass_spec == 0 && shader_data->uses_half_res) {
			passes[0] = p_render_buffers->get_sky_pass_texture(0);
		}
		if ((p_pass_spec & SkyShaderGLES3::USE_QUARTER_RES_PASS) == 0 && shader_data->uses_quarter_res) {
			passes[1] = p_render_buffers->get_sky_pass_texture(1);
		}
	}
	_bind_sky_pass_textures(shader_data, passes, p_use_multiview ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, p_use_multiview ? GLES3::DEFAULT_GL_TEXTURE_2D_ARRAY_WHITE : GLES3::DEFAULT_GL_TEXTURE_WHITE);

	glBindVertexArray(sky_globals.screen_triangle_array);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	return true;
}

void RasterizerSceneGLES3::_update_sky_radiance(RID p_env, const Projection &p_projection, const Transform3D &p_transform, float p_sky_energy_multiplier, float p_baked_exposure) {
	GLES3::CubemapFilter *cubemap_filter = GLES3::CubemapFilter::get_singleton();
	ERR_FAIL_COND(p_env.is_null());

	Sky *sky = sky_owner.get_or_null(environment_get_sky(p_env));
	ERR_FAIL_NULL(sky);
	if (sky->reflection_dirty && sky->raw_radiance == 0) {
		// Before the material binds its textures.
		glActiveTexture(GL_TEXTURE0);
		sky->raw_radiance = _init_radiance_texture(sky->radiance_size, sky->mipmap_count, "Sky raw radiance texture");
	}

	GLES3::SkyMaterialData *material_data = _get_sky_material_data(p_env);
	ERR_FAIL_NULL(material_data);
	material_data->bind_uniforms();

	GLES3::SkyShaderData *shader_data = material_data->shader_data;
	ERR_FAIL_NULL(shader_data);

	RSE::SkyMode sky_mode = sky->internal_mode;
	bool update_single_frame = sky_mode == RSE::SKY_MODE_REALTIME || sky_mode == RSE::SKY_MODE_QUALITY;

	if (sky->processing_layer == 0 && sky_mode == RSE::SKY_MODE_INCREMENTAL) {
		// On the first frame after creating sky, rebuild in single frame
		update_single_frame = true;
		sky_mode = RSE::SKY_MODE_QUALITY;
	}

	const int roughness_levels = cubemap_filter->get_roughness_levels(sky->mipmap_count);
	int max_processing_layer = roughness_levels;

	// Every view that shows the sky comes here. An incremental one takes one step a frame, not one a view.
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (sky_mode == RSE::SKY_MODE_INCREMENTAL && sky->step_frame == frame) {
		if (sky->processing_layer < max_processing_layer) {
			RenderingServerDefault::redraw_request();
		}
		return;
	}

	// Update radiance cubemap
	if (sky->reflection_dirty && (sky->processing_layer >= max_processing_layer || update_single_frame)) {
		static const Vector3 view_normals[6] = {
			Vector3(+1, 0, 0),
			Vector3(-1, 0, 0),
			Vector3(0, +1, 0),
			Vector3(0, -1, 0),
			Vector3(0, 0, +1),
			Vector3(0, 0, -1)
		};
		static const Vector3 view_up[6] = {
			Vector3(0, -1, 0),
			Vector3(0, -1, 0),
			Vector3(0, 0, +1),
			Vector3(0, 0, -1),
			Vector3(0, -1, 0),
			Vector3(0, -1, 0)
		};

		Projection cm;
		cm.set_perspective(90, 1, 0.01, 10.0);
		Projection correction;
		correction.set_depth_correction(false, true, false);
		cm = correction * cm;

		GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
		const uint64_t face_spec = SkyShaderGLES3::USE_INVERTED_Y | SkyShaderGLES3::APPLY_TONEMAPPING;
		// HALF_RES_COLOR and QUARTER_RES_COLOR in the faces: the passes of the same directions, black without one.
		GLuint passes[2] = {};
		const bool uses_pass[2] = { shader_data->uses_half_res, shader_data->uses_quarter_res };

		// The six faces, with one of the shader's passes, into a cubemap.
		auto draw_faces = [&](uint64_t spec, GLuint p_texture, int p_size) -> bool {
			if (!material_storage->shaders.sky_shader.version_bind_shader(shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec)) {
				return false;
			}

			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::POSITION, p_transform.origin, shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::TIME, time, shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::PROJECTION, cm.columns[2][0], cm.columns[0][0], cm.columns[2][1], cm.columns[1][1], shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::SKY_ENERGY_MULTIPLIER, p_sky_energy_multiplier, shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::LUMINANCE_MULTIPLIER, 1.0, shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::SOURCE_COLOR_MASK, material_data->source_color_mask, shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);

			Color fog_color = environment_get_fog_light_color(p_env).srgb_to_linear() * environment_get_fog_light_energy(p_env);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_ENABLED, environment_get_fog_enabled(p_env), shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_AERIAL_PERSPECTIVE, environment_get_fog_aerial_perspective(p_env), shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_LIGHT_COLOR, fog_color, shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_SUN_SCATTER, environment_get_fog_sun_scatter(p_env), shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_DENSITY, environment_get_fog_density(p_env), shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::FOG_SKY_AFFECT, environment_get_fog_sky_affect(p_env), shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
			material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::DIRECTIONAL_LIGHT_COUNT, sky_globals.directional_light_count, shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);

			_bind_sky_pass_textures(shader_data, passes, GL_TEXTURE_CUBE_MAP, GLES3::DEFAULT_GL_TEXTURE_CUBEMAP_BLACK);

			glBindVertexArray(sky_globals.screen_triangle_array);
			glViewport(0, 0, p_size, p_size);
			glBindFramebuffer(GL_FRAMEBUFFER, sky->radiance_framebuffer);
			for (int i = 0; i < 6; i++) {
				Basis local_view = Basis::looking_at(view_normals[i], view_up[i]);
				material_storage->shaders.sky_shader.version_set_uniform(SkyShaderGLES3::ORIENTATION, local_view, shader_data->version, SkyShaderGLES3::MODE_CUBEMAP, spec);
				glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, p_texture, 0);
				glDrawArrays(GL_TRIANGLES, 0, 3);
			}
			return true;
		};

		scene_state.reset_gl_state();
		scene_state.set_gl_cull_mode(RSE::CULL_MODE_DISABLED);
		scene_state.enable_gl_blend(false);

		// The quarter resolution pass first: the half resolution one may read it.
		for (int pass = 1; pass >= 0; pass--) {
			if (!uses_pass[pass]) {
				continue;
			}
			const int size = MAX(sky->radiance_size >> (pass + 1), 1);
			if (sky->pass_radiance[pass] == 0) {
				sky->pass_radiance[pass] = _init_sky_pass_radiance_texture(size, pass == 0 ? "Sky half resolution radiance" : "Sky quarter resolution radiance");
			}
			if (!draw_faces(face_spec | (pass == 0 ? SkyShaderGLES3::USE_HALF_RES_PASS : SkyShaderGLES3::USE_QUARTER_RES_PASS), sky->pass_radiance[pass], size)) {
				return;
			}
			passes[pass] = sky->pass_radiance[pass];
		}

		if (!draw_faces(face_spec, sky->raw_radiance, sky->radiance_size)) {
			return;
		}

		if (update_single_frame) {
			// A real-time sky is filtered again every frame: with fewer samples, unless the project asks for all of them.
			const bool fast = sky_mode == RSE::SKY_MODE_REALTIME && !GLOBAL_GET_CACHED(bool, "rendering/reflections/sky_reflections/fast_filter_high_quality");
			for (int i = 0; i < max_processing_layer; i++) {
				cubemap_filter->filter_radiance(sky->raw_radiance, sky->radiance, sky->radiance_framebuffer, sky->radiance_size, roughness_levels, i, fast);
			}
		} else {
			cubemap_filter->filter_radiance(sky->raw_radiance, sky->radiance, sky->radiance_framebuffer, sky->radiance_size, roughness_levels, 0); // Just copy over the first mipmap.
		}
		// The ambient light follows at once, from the mipmaps the filtering made.
		cubemap_filter->project_irradiance(sky->raw_radiance, sky->radiance_size, sky->irradiance_sh_buffer);
		// An incremental sky has only copied level 0: the others follow.
		sky->processing_layer = update_single_frame ? max_processing_layer : 1;
		sky->changing = sky->bake_frame != 0 && frame - sky->bake_frame <= 2;
		sky->bake_frame = frame;
		sky->step_frame = frame;
		sky->baked_exposure = p_baked_exposure;
		sky->reflection_dirty = false;
	} else {
		if (sky_mode == RSE::SKY_MODE_INCREMENTAL && sky->processing_layer < max_processing_layer) {
			scene_state.reset_gl_state();
			scene_state.set_gl_cull_mode(RSE::CULL_MODE_DISABLED);
			scene_state.enable_gl_blend(false);

			cubemap_filter->filter_radiance(sky->raw_radiance, sky->radiance, sky->radiance_framebuffer, sky->radiance_size, roughness_levels, sky->processing_layer);
			sky->processing_layer++;
			sky->step_frame = frame;
		}
	}
	// The filter's source is as big as the radiance map: freed once a sky that does not keep changing is filtered.
	if (sky->raw_radiance != 0 && sky->processing_layer >= max_processing_layer && !sky->reflection_dirty && sky_mode != RSE::SKY_MODE_REALTIME && (!sky->changing || frame - sky->bake_frame > 2)) {
		GLES3::Utilities::get_singleton()->texture_free_data(sky->raw_radiance);
		sky->raw_radiance = 0;
	}
	if (sky_mode == RSE::SKY_MODE_INCREMENTAL && sky->processing_layer < max_processing_layer) {
		// The other layers are filtered one a frame.
		RenderingServerDefault::redraw_request();
	}
}

Ref<Image> RasterizerSceneGLES3::sky_bake_panorama(RID p_sky, float p_energy, bool p_bake_irradiance, const Size2i &p_size) {
	GLSamplers::Scope samplers; // Release any this pass bound.
	Sky *sky = sky_owner.get_or_null(p_sky);
	ERR_FAIL_NULL_V(sky, Ref<Image>());

	_update_dirty_skys();

	if (sky->radiance == 0) {
		return Ref<Image>();
	}

	GLES3::CopyEffects *copy_effects = GLES3::CopyEffects::get_singleton();
	GLES3::Config *config = GLES3::Config::get_singleton();

	GLuint rad_tex = 0;
	glGenTextures(1, &rad_tex);
	glBindTexture(GL_TEXTURE_2D, rad_tex);
	if (config->float_texture_supported) {
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, p_size.width, p_size.height, 0, GL_RGBA, GL_FLOAT, nullptr);
		GLES3::Utilities::get_singleton()->texture_allocated_data(rad_tex, p_size.width * p_size.height * 16, "Temp sky panorama");
	} else {
		// Fallback to RGBA8 on devices that don't support rendering to floating point textures. This will look bad, but we have no choice.
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, p_size.width, p_size.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		GLES3::Utilities::get_singleton()->texture_allocated_data(rad_tex, p_size.width * p_size.height * 4, "Temp sky panorama");
	}

	GLuint rad_fbo = 0;
	glGenFramebuffers(1, &rad_fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, rad_fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rad_tex, 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_CUBE_MAP, sky->radiance);
	glViewport(0, 0, p_size.width, p_size.height);

	glClearColor(0.0, 0.0, 0.0, 1.0);
	glClear(GL_COLOR_BUFFER_BIT);

	copy_effects->copy_cube_to_panorama(p_bake_irradiance ? float(GLES3::CubemapFilter::get_singleton()->get_roughness_levels(sky->mipmap_count) - 1) : 0.0);

	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	glDeleteFramebuffers(1, &rad_fbo);
	// Create a dummy texture so we can use texture_2d_get.
	RID tex_rid = GLES3::TextureStorage::get_singleton()->texture_allocate();
	{
		GLES3::Texture texture;
		texture.width = p_size.width;
		texture.height = p_size.height;
		texture.alloc_width = p_size.width;
		texture.alloc_height = p_size.height;
		texture.format = Image::FORMAT_RGBAF;
		texture.real_format = Image::FORMAT_RGBAF;
		texture.gl_format_cache = GL_RGBA;
		texture.gl_type_cache = GL_FLOAT;
		texture.type = GLES3::Texture::TYPE_2D;
		texture.target = GL_TEXTURE_2D;
		texture.active = true;
		texture.tex_id = rad_tex;
		texture.is_render_target = true; // HACK: Prevent TextureStorage from retaining a cached copy of the texture.
		GLES3::TextureStorage::get_singleton()->texture_2d_initialize_from_texture(tex_rid, texture);
	}

	Ref<Image> img = GLES3::TextureStorage::get_singleton()->texture_2d_get(tex_rid);
	GLES3::Utilities::get_singleton()->texture_free_data(rad_tex);

	GLES3::Texture &texture = *GLES3::TextureStorage::get_singleton()->get_texture(tex_rid);
	texture.is_render_target = false; // HACK: Avoid an error when freeing the texture.
	texture.tex_id = 0;
	GLES3::TextureStorage::get_singleton()->texture_free(tex_rid);

	for (int i = 0; i < p_size.width; i++) {
		for (int j = 0; j < p_size.height; j++) {
			Color c = img->get_pixel(i, j);
			c.r *= p_energy;
			c.g *= p_energy;
			c.b *= p_energy;
			img->set_pixel(i, j, c);
		}
	}
	return img;
}

/* ENVIRONMENT API */

void RasterizerSceneGLES3::environment_glow_set_use_bicubic_upscale(bool p_enable) {
	glow_bicubic_upscale = p_enable;
}

void RasterizerSceneGLES3::environment_set_ssr_half_size(bool p_half_size) {
}

void RasterizerSceneGLES3::environment_set_ssr_roughness_quality(RSE::EnvironmentSSRRoughnessQuality p_quality) {
}

void RasterizerSceneGLES3::environment_set_ssao_quality(RSE::EnvironmentSSAOQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) {
	ssao_quality = p_quality;
	ssao_half_size = p_half_size;
	ssao_adaptive_target = p_adaptive_target;
	ssao_blur_passes = p_blur_passes;
	ssao_fadeout_from = p_fadeout_from;
	ssao_fadeout_to = p_fadeout_to;
}

void RasterizerSceneGLES3::environment_set_ssil_quality(RSE::EnvironmentSSILQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) {
}

void RasterizerSceneGLES3::environment_set_sdfgi_ray_count(RSE::EnvironmentSDFGIRayCount p_ray_count) {
}

void RasterizerSceneGLES3::environment_set_sdfgi_frames_to_converge(RSE::EnvironmentSDFGIFramesToConverge p_frames) {
}

void RasterizerSceneGLES3::environment_set_sdfgi_frames_to_update_light(RSE::EnvironmentSDFGIFramesToUpdateLight p_update) {
}

void RasterizerSceneGLES3::environment_set_volumetric_fog_volume_size(int p_size, int p_depth) {
	volumetric_fog_size = p_size;
	volumetric_fog_depth = p_depth;
}

void RasterizerSceneGLES3::environment_set_volumetric_fog_filter_active(bool p_enable) {
	volumetric_fog_filter = p_enable;
}

Ref<Image> RasterizerSceneGLES3::environment_bake_panorama(RID p_env, bool p_bake_irradiance, const Size2i &p_size) {
	ERR_FAIL_COND_V(p_env.is_null(), Ref<Image>());

	RSE::EnvironmentBG environment_background = environment_get_background(p_env);

	if (environment_background == RSE::ENV_BG_CAMERA_FEED || environment_background == RSE::ENV_BG_CANVAS || environment_background == RSE::ENV_BG_KEEP) {
		return Ref<Image>(); // Nothing to bake.
	}

	RSE::EnvironmentAmbientSource ambient_source = environment_get_ambient_source(p_env);

	bool use_ambient_light = false;
	bool use_cube_map = false;
	if (ambient_source == RSE::ENV_AMBIENT_SOURCE_BG && (environment_background == RSE::ENV_BG_CLEAR_COLOR || environment_background == RSE::ENV_BG_COLOR)) {
		use_ambient_light = true;
	} else {
		use_cube_map = (ambient_source == RSE::ENV_AMBIENT_SOURCE_BG && environment_background == RSE::ENV_BG_SKY) || ambient_source == RSE::ENV_AMBIENT_SOURCE_SKY;
		use_ambient_light = use_cube_map || ambient_source == RSE::ENV_AMBIENT_SOURCE_COLOR;
	}

	use_cube_map = use_cube_map || (environment_background == RSE::ENV_BG_SKY && environment_get_sky(p_env).is_valid());

	Color ambient_color;
	float ambient_color_sky_mix = 0.0;
	if (use_ambient_light) {
		ambient_color_sky_mix = environment_get_ambient_sky_contribution(p_env);
		const float ambient_energy = environment_get_ambient_light_energy(p_env);
		ambient_color = environment_get_ambient_light(p_env);
		ambient_color = ambient_color.srgb_to_linear();
		ambient_color.r *= ambient_energy;
		ambient_color.g *= ambient_energy;
		ambient_color.b *= ambient_energy;
	}

	if (use_cube_map) {
		Ref<Image> panorama = sky_bake_panorama(environment_get_sky(p_env), environment_get_bg_energy_multiplier(p_env), p_bake_irradiance, p_size);
		if (use_ambient_light) {
			for (int x = 0; x < p_size.width; x++) {
				for (int y = 0; y < p_size.height; y++) {
					panorama->set_pixel(x, y, ambient_color.lerp(panorama->get_pixel(x, y), ambient_color_sky_mix));
				}
			}
		}
		return panorama;
	} else {
		const float bg_energy_multiplier = environment_get_bg_energy_multiplier(p_env);
		Color panorama_color = ((environment_background == RSE::ENV_BG_CLEAR_COLOR) ? RSG::texture_storage->get_default_clear_color() : environment_get_bg_color(p_env));
		panorama_color = panorama_color.srgb_to_linear();
		panorama_color.r *= bg_energy_multiplier;
		panorama_color.g *= bg_energy_multiplier;
		panorama_color.b *= bg_energy_multiplier;

		if (use_ambient_light) {
			panorama_color = ambient_color.lerp(panorama_color, ambient_color_sky_mix);
		}

		Ref<Image> panorama = Image::create_empty(p_size.width, p_size.height, false, Image::FORMAT_RGBAF);
		panorama->fill(panorama_color);
		return panorama;
	}
}

void RasterizerSceneGLES3::positional_soft_shadow_filter_set_quality(RSE::ShadowQuality p_quality) {
	if (scene_state.positional_shadow_quality != p_quality) {
		scene_state.positional_shadow_quality = p_quality;
		GLES3::LightStorage::get_singleton()->shadow_filter_changed();
	}
}

void RasterizerSceneGLES3::directional_soft_shadow_filter_set_quality(RSE::ShadowQuality p_quality) {
	if (scene_state.directional_shadow_quality != p_quality) {
		scene_state.directional_shadow_quality = p_quality;
		GLES3::LightStorage::get_singleton()->shadow_filter_changed();
	}
}

RID RasterizerSceneGLES3::fog_volume_instance_create(RID p_fog_volume) {
	FogVolumeInstance instance;
	instance.volume = p_fog_volume;
	return fog_volume_instance_owner.make_rid(instance);
}

void RasterizerSceneGLES3::fog_volume_instance_set_transform(RID p_fog_volume_instance, const Transform3D &p_transform) {
	FogVolumeInstance *instance = fog_volume_instance_owner.get_or_null(p_fog_volume_instance);
	ERR_FAIL_NULL(instance);
	instance->transform = p_transform;
}

void RasterizerSceneGLES3::fog_volume_instance_set_active(RID p_fog_volume_instance, bool p_active) {
	FogVolumeInstance *instance = fog_volume_instance_owner.get_or_null(p_fog_volume_instance);
	ERR_FAIL_NULL(instance);
	instance->active = p_active;
}

RID RasterizerSceneGLES3::fog_volume_instance_get_volume(RID p_fog_volume_instance) const {
	const FogVolumeInstance *instance = fog_volume_instance_owner.get_or_null(p_fog_volume_instance);
	ERR_FAIL_NULL_V(instance, RID());
	return instance->volume;
}

Vector3 RasterizerSceneGLES3::fog_volume_instance_get_position(RID p_fog_volume_instance) const {
	const FogVolumeInstance *instance = fog_volume_instance_owner.get_or_null(p_fog_volume_instance);
	ERR_FAIL_NULL_V(instance, Vector3());
	return instance->transform.origin;
}

bool RasterizerSceneGLES3::_has_volumetric_fog(const RenderDataGLES3 *p_render_data) const {
	const GLES3::Config *config = GLES3::Config::get_singleton();
	if (p_render_data->environment.is_null() || !environment_get_volumetric_fog_enabled(p_render_data->environment) || p_render_data->reflection_probe.is_valid()) {
		return false;
	}
	// The grid holds light and density: it needs half float targets which blend.
	if (!config->float_texture_supported && !config->half_float_color_buffer_supported) {
		WARN_PRINT_ONCE("Volumetric fog is not shown: this device can't render to 16-bit float textures.");
		return false;
	}
	return get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_UNSHADED && get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW;
}

void RasterizerSceneGLES3::_update_volumetric_fog(const RenderDataGLES3 *p_render_data, const PagedArray<RID> &p_fog_volumes) {
	const RID env = p_render_data->environment;
	Ref<RenderSceneBuffersGLES3> rb = p_render_data->render_buffers;
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	GLES3::Fog *fog_storage = GLES3::Fog::get_singleton();

	if (!volumetric_fog) {
		volumetric_fog = memnew(GLES3::VolumetricFog);
	}
	RENDER_TIMESTAMP("Volumetric Fog");

	GLES3::VolumetricFog::Parameters params;
	params.grid = GLES3::VolumetricFog::get_grid(volumetric_fog_size, volumetric_fog_depth, rb->get_internal_size());
	params.cam_projection = p_render_data->cam_projection;
	params.cam_transform = p_render_data->cam_transform;
	params.frame = RSG::rasterizer->get_frame_number();
	params.time = time;

	params.density = environment_get_volumetric_fog_density(env);
	params.albedo = environment_get_volumetric_fog_scattering(env).srgb_to_linear();
	params.emission = environment_get_volumetric_fog_emission(env).srgb_to_linear() * environment_get_volumetric_fog_emission_energy(env);
	params.anisotropy = environment_get_volumetric_fog_anisotropy(env);
	params.length = environment_get_volumetric_fog_length(env);
	params.detail_spread = environment_get_volumetric_fog_detail_spread(env);
	params.temporal_reprojection = environment_get_volumetric_fog_temporal_reprojection(env);
	params.temporal_amount = environment_get_volumetric_fog_temporal_reprojection_amount(env);
	params.filter = volumetric_fog_filter;

	params.ambient_inject = environment_get_volumetric_fog_ambient_inject(env) * environment_get_ambient_light_energy(env);
	params.ambient_color = environment_get_ambient_light(env).srgb_to_linear();
	params.sky_contribution = environment_get_ambient_sky_contribution(env);
	const Sky *sky = sky_owner.get_or_null(environment_get_sky(env));
	if (sky && sky->radiance != 0) {
		params.radiance = sky->radiance;
		params.radiance_max_lod = sky->mipmap_count - 1;
		params.radiance_basis = environment_get_sky_orientation(env).inverse() * p_render_data->cam_transform.basis;
	}

	// The lights: their colors already hold their energy, so the fog's share of it goes in there too. Omni and spot
	// lights with shadow maps come after the others and are drawn one at a time, with their maps.
	fog_omni_lights.clear();
	fog_spot_lights.clear();
	fog_area_lights.clear();
	fog_shadowed_lights.clear();
	for (int kind = 0; kind < 2; kind++) {
		const bool omni = kind == 0;
		const InstanceSort<GLES3::LightInstance> *sorted = omni ? scene_state.omni_light_sort.ptr() : scene_state.spot_light_sort.ptr();
		const uint32_t count = omni ? p_render_data->omni_light_count : p_render_data->spot_light_count;
		const LightData *light_data = omni ? scene_state.omni_lights : scene_state.spot_lights;
		LocalVector<GLES3::VolumetricFog::Light> &lights = omni ? fog_omni_lights : fog_spot_lights;

		for (int pass = 0; pass < 2; pass++) {
			for (uint32_t i = 0; i < count && lights.size() < GLES3::VolumetricFog::MAX_LIGHTS; i++) {
				const GLES3::LightInstance *li = sorted[i].instance;
				const float energy = light_storage->light_get_param(li->light, RSE::LIGHT_PARAM_VOLUMETRIC_FOG_ENERGY);
				const bool has_shadow = light_storage->light_has_shadow(li->light) && li->shadow_id >= 0 && light_storage->light_instance_has_shadow_atlas(li->self, p_render_data->shadow_atlas);
				if (energy <= 0.001 || has_shadow != (pass == 1)) {
					continue;
				}
				const LightData &source = light_data[i];
				GLES3::VolumetricFog::Light light;
				for (int j = 0; j < 3; j++) {
					light.position_inv_radius[j] = source.position[j];
					light.color_attenuation[j] = source.color[j] * energy;
					light.direction_spot_attenuation[j] = source.direction[j];
				}
				light.position_inv_radius[3] = source.inv_radius;
				light.color_attenuation[3] = source.attenuation;
				light.direction_spot_attenuation[3] = source.inv_spot_attenuation;
				light.cos_angle_shadow_opacity[0] = source.cos_spot_angle;
				light.cos_angle_shadow_opacity[1] = source.shadow_opacity;
				if (has_shadow) {
					GLES3::VolumetricFog::ShadowedLight shadowed;
					shadowed.omni = omni;
					shadowed.index = lights.size();
					shadowed.shadow_index = li->shadow_id;
					shadowed.texture = light_storage->light_instance_get_shadow_texture(li->self, p_render_data->shadow_atlas);
					fog_shadowed_lights.push_back(shadowed);
				}
				lights.push_back(light);
			}
			if (pass == 0) {
				(omni ? params.omni_count : params.spot_count) = lights.size();
			}
		}
	}
	params.omni_lights = fog_omni_lights.ptr();
	params.spot_lights = fog_spot_lights.ptr();
	params.omni_total = fog_omni_lights.size();
	params.spot_total = fog_spot_lights.size();
	params.shadowed_lights = fog_shadowed_lights.ptr();
	params.shadowed_count = fog_shadowed_lights.size();

	// Area lights: no shadows, which the Compatibility renderer does not draw for them.
	for (uint32_t i = 0; i < p_render_data->area_light_count && fog_area_lights.size() < GLES3::VolumetricFog::MAX_LIGHTS; i++) {
		const float energy = light_storage->light_get_param(scene_state.area_light_sort[i].instance->light, RSE::LIGHT_PARAM_VOLUMETRIC_FOG_ENERGY);
		if (energy <= 0.001) {
			continue;
		}
		const LightData &source = scene_state.area_lights[i];
		GLES3::VolumetricFog::AreaLight light;
		for (int j = 0; j < 3; j++) {
			light.position_inv_radius[j] = source.position[j];
			light.color_attenuation[j] = source.color[j] * energy;
			light.direction_inv_center_range[j] = source.direction[j];
			light.width[j] = source.area_width[j];
			light.height[j] = source.area_height[j];
		}
		light.position_inv_radius[3] = source.inv_radius;
		light.color_attenuation[3] = source.attenuation;
		light.direction_inv_center_range[3] = source.inv_spot_attenuation; // What an area light keeps there.
		fog_area_lights.push_back(light);
	}
	params.area_lights = fog_area_lights.ptr();
	params.area_count = fog_area_lights.size();

	// Directional lights: those without shadows are first in the array, those with shadows fill it from the end.
	GLES3::VolumetricFog::DirectionalLight directional[GLES3::VolumetricFog::MAX_DIRECTIONAL_LIGHTS];
	const uint32_t unshadowed = p_render_data->directional_light_count - p_render_data->directional_shadow_count;
	for (uint32_t i = 0; i < p_render_data->directional_light_count; i++) {
		const bool shadowed = i >= unshadowed;
		const int index = shadowed ? MAX_DIRECTIONAL_LIGHTS - 1 - (i - unshadowed) : i;
		const DirectionalLightData &source = scene_state.directional_lights[index];
		const float energy = source.energy * scene_state.directional_fog_energy[index];
		if (scene_state.directional_fog_energy[index] <= 0.001) {
			continue;
		}
		GLES3::VolumetricFog::DirectionalLight &light = directional[params.directional_count++];
		for (int j = 0; j < 3; j++) {
			light.direction_shadow_opacity[j] = source.direction[j];
			light.color_shadow_index[j] = source.color[j] * energy;
		}
		light.direction_shadow_opacity[3] = source.shadow_opacity;
		light.color_shadow_index[3] = shadowed ? index : -1;
		if (shadowed) {
			params.directional_shadow = light_storage->directional_shadow_get_texture();
		}
	}
	params.directional_lights = directional;

	fog_volumes.clear();
	for (int i = 0; i < (int)p_fog_volumes.size(); i++) {
		const FogVolumeInstance *instance = fog_volume_instance_owner.get_or_null(p_fog_volumes[i]);
		ERR_CONTINUE(!instance);
		const GLES3::FogVolume *fog_volume = fog_storage->get_fog_volume(instance->volume);
		ERR_CONTINUE(!fog_volume);

		GLES3::FogMaterialData *material = nullptr;
		if (fog_volume->material.is_valid()) {
			material = static_cast<GLES3::FogMaterialData *>(material_storage->material_get_data(fog_volume->material, RSE::SHADER_FOG));
		}
		if (!material || !material->shader_data->valid) {
			material = static_cast<GLES3::FogMaterialData *>(material_storage->material_get_data(fog_volume_defaults.material, RSE::SHADER_FOG));
		}
		GLES3::VolumetricFog::Volume volume;
		volume.material = material;
		volume.shape = fog_volume->shape;
		// A world volume has no size. Forward+ gives its shader the grid's cells, doubled, as SIZE, which FogMaterial's
		// edge fade reads: the same here keeps its density the same.
		volume.size = fog_volume->shape == RSE::FOG_VOLUME_SHAPE_WORLD ? Vector3(params.grid) * 2.0 : fog_volume->size;
		volume.transform = instance->transform;
		fog_volumes.push_back(volume);
		if (material && material->shader_data->uses_time) {
			RenderingServerDefault::redraw_request();
		}
	}
	params.volumes = fog_volumes.ptr();
	params.volume_count = fog_volumes.size();

	scene_state.volumetric_fog_texture = volumetric_fog->process(params, rb->volumetric_fog_buffers);
	scene_state.volumetric_fog_was_used = scene_state.volumetric_fog_was_used || scene_state.volumetric_fog_texture != 0;
}

RID RasterizerSceneGLES3::voxel_gi_instance_create(RID p_voxel_gi) {
	return RID();
}

void RasterizerSceneGLES3::voxel_gi_instance_set_transform_to_data(RID p_probe, const Transform3D &p_xform) {
}

bool RasterizerSceneGLES3::voxel_gi_needs_update(RID p_probe) const {
	return false;
}

void RasterizerSceneGLES3::voxel_gi_update(RID p_probe, bool p_update_light_instances, const Vector<RID> &p_light_instances, const PagedArray<RenderGeometryInstance *> &p_dynamic_objects) {
}

void RasterizerSceneGLES3::voxel_gi_set_quality(RSE::VoxelGIQuality) {
}

uint32_t RasterizerSceneGLES3::_indices_to_primitives(RSE::PrimitiveType p_primitive, uint32_t p_indices) const {
	static const uint32_t divisor[RSE::PRIMITIVE_MAX] = { 1, 2, 1, 3, 1 };
	static const uint32_t subtractor[RSE::PRIMITIVE_MAX] = { 0, 0, 1, 0, 2 };
	return (p_indices - subtractor[p_primitive]) / divisor[p_primitive];
}
// Until every shadowed light is lit in the base pass, each one costs an object a pass of its own. Keeps the passes of the lights that matter
// most to the object (nearest for their range and energy, the score lights are paired by) and lights it with the others unshadowed.
void RasterizerSceneGLES3::_cap_light_passes(GeometryInstanceGLES3 *p_instance) {
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
	const uint32_t cap = GLES3::Config::get_singleton()->max_shadowed_lights_per_object;
	const Vector3 center = p_instance->transformed_aabb.get_center();

	LocalVector<GeometryInstanceGLES3::LightPass> &passes = p_instance->light_passes;
	for (GeometryInstanceGLES3::LightPass &pass : passes) {
		const RID light = light_storage->light_instance_get_base_light(pass.light_instance_rid);
		const float reach = light_storage->light_get_param(light, RSE::LIGHT_PARAM_RANGE) * light_storage->light_get_param(light, RSE::LIGHT_PARAM_ENERGY);
		pass.score = center.distance_to(light_storage->get_light_instance(pass.light_instance_rid)->transform.origin) / MAX(0.01f, reach);
	}
	passes.sort();

	for (uint32_t i = cap; i < passes.size(); i++) {
		LocalVector<uint32_t> &base_pass_lights = passes[i].is_omni ? p_instance->omni_light_gl_cache : p_instance->spot_light_gl_cache;
		base_pass_lights.push_back(passes[i].light_id);
	}
	passes.resize(cap);
}

// Which kinds of light touch the object, and its lightmap. Objects with the same ones can be merged into a draw run (their
// light lists may be equal), so SortByKey orders them together among the objects of one mesh. It comes after the mesh there:
// lights, probes and decals are chosen for the view, and a mesh is not parted from its neighbours for them.
uint32_t RasterizerSceneGLES3::_get_program_key(const GeometryInstanceGLES3 *p_instance) {
	return uint32_t(!p_instance->omni_light_gl_cache.is_empty()) |
			uint32_t(!p_instance->spot_light_gl_cache.is_empty() || !p_instance->area_light_gl_cache.is_empty()) << 1 |
			uint32_t(!p_instance->reflection_probe_rid_cache.is_empty()) << 2 |
			uint32_t(p_instance->uses_lightmap || p_instance->lightmap_sh != nullptr) << 3;
}

// An object blends two probes, or up to "max_per_object". Forward+ and Mobile blend them per pixel, the smallest first,
// each filling what the ones before left uncovered: those taken here are those that would add the most to that at the object's centre.
// Among probes that add nothing there, the one with the most weight of its own, then the nearest, then the smallest: it
// fills in where the other one thins out, away from the centre.
void RasterizerSceneGLES3::_select_reflection_probes(GeometryInstanceGLES3 *p_instance) {
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();

	struct Candidate {
		RID instance;
		real_t distance = 0.0;
		real_t size = 0.0;
		real_t weight = 0.0;
		real_t added = 0.0;
		real_t intensity = 0.0;
		bool operator<(const Candidate &p_other) const { // Forward+'s blend order.
			return size != p_other.size ? size < p_other.size : instance < p_other.instance;
		}
		bool fills_more_than(const Candidate &p_other) const {
			if (added != p_other.added) {
				return added > p_other.added;
			}
			if (weight != p_other.weight) {
				return weight > p_other.weight;
			}
			return distance != p_other.distance ? distance < p_other.distance : size < p_other.size;
		}
	};
	LocalVector<Candidate> candidates;

	const Vector3 center = p_instance->transformed_aabb.get_center();
	for (const RID &probe_instance : p_instance->paired_reflection_probes) {
		const RID probe = light_storage->reflection_probe_instance_get_probe(probe_instance);
		if (!light_storage->reflection_probe_instance_is_ready(probe_instance) || !(p_instance->layer_mask & light_storage->reflection_probe_get_reflection_mask(probe))) {
			continue;
		}

		Candidate candidate;
		candidate.instance = probe_instance;
		candidate.size = light_storage->reflection_probe_get_size(probe).length_squared();
		candidate.intensity = light_storage->get_reflection_probe(probe)->intensity;
		light_storage->reflection_probe_instance_measure(probe_instance, center, candidate.distance, candidate.weight);
		candidates.push_back(candidate);
	}
	candidates.sort();

	const int max_probes = GLES3::Config::get_singleton()->max_reflection_probes_per_object;
	if (int(candidates.size()) > max_probes) {
		// What each probe adds after the smaller ones.
		real_t covered = 0.0;
		for (Candidate &candidate : candidates) {
			candidate.added = MAX(real_t(0.0), candidate.weight - covered) * candidate.intensity;
			covered += candidate.added;
		}
		LocalVector<bool> taken;
		taken.resize_initialized(candidates.size());
		for (int i = 0; i < max_probes; i++) {
			int best = -1;
			for (int j = 0; j < int(candidates.size()); j++) {
				if (!taken[j] && (best == -1 || candidates[j].fills_more_than(candidates[best]))) {
					best = j;
				}
			}
			taken[best] = true;
		}
		for (uint32_t i = 0; i < candidates.size(); i++) {
			if (taken[i]) {
				p_instance->reflection_probe_rid_cache.push_back(candidates[i].instance);
			}
		}
		return;
	}

	for (const Candidate &candidate : candidates) {
		p_instance->reflection_probe_rid_cache.push_back(candidate.instance);
	}
}

void RasterizerSceneGLES3::_add_reflection_probe_data(const RID &p_probe_instance, const Transform3D &p_inv_cam_transform) {
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
	int slot = 0;
	if (!light_storage->reflection_probe_instance_claim_data(p_probe_instance, scene_state.view_stamp, slot)) {
		return;
	}
	ERR_FAIL_INDEX(slot, GLES3::Config::MAX_REFLECTION_ARRAY_PROBES);
	const GLES3::ReflectionProbe *probe = light_storage->get_reflection_probe(light_storage->reflection_probe_instance_get_probe(p_probe_instance));

	ReflectionProbeData &data = reflection_probe_data[slot];
	GLES3::MaterialStorage::store_transform(light_storage->reflection_probe_instance_get_view_matrix(p_probe_instance, scene_state.view_stamp, p_inv_cam_transform), data.local_matrix);
	const Vector3 extents = probe->size * 0.5;
	const Color ambient = probe->ambient_color.srgb_to_linear() * probe->ambient_color_energy;
	for (int i = 0; i < 3; i++) {
		data.box_extents[i] = extents[i];
		data.box_offset[i] = probe->origin_offset[i];
		data.ambient_color[i] = ambient[i];
	}
	data.intensity = probe->intensity;
	data.blend_distance = probe->blend_distance;
	data.ambient_mode = float(probe->ambient_mode);
	data.box_project = probe->box_projection ? 1.0 : 0.0;
	reflection_probe_data_count = MAX(reflection_probe_data_count, uint32_t(slot) + 1);
}

void RasterizerSceneGLES3::_upload_reflection_probe_data() {
	const uint32_t buffer_size = GLES3::Config::MAX_REFLECTION_ARRAY_PROBES * sizeof(ReflectionProbeData);
	if (reflection_probe_buffer == 0) {
		glGenBuffers(1, &reflection_probe_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, reflection_probe_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, reflection_probe_buffer, buffer_size, nullptr, GL_STREAM_DRAW, "Reflection probe UBO");
	}
	glBindBufferBase(GL_UNIFORM_BUFFER, REFLECTION_PROBE_UNIFORM_LOCATION, reflection_probe_buffer);
	if (reflection_probe_data_count > 0) {
		glBufferSubData(GL_UNIFORM_BUFFER, 0, reflection_probe_data_count * sizeof(ReflectionProbeData), reflection_probe_data.ptr());
	}
	glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

void RasterizerSceneGLES3::_fill_render_list(RenderListType p_render_list, const RenderDataGLES3 *p_render_data, PassMode p_pass_mode, bool p_append) {
	GLES3::MeshStorage *mesh_storage = GLES3::MeshStorage::get_singleton();
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();

	if (p_render_list == RENDER_LIST_OPAQUE) {
		scene_state.used_screen_texture = false;
		scene_state.used_screen_texture_mipmaps = false;
		scene_state.used_normal_texture = false;
		scene_state.used_depth_texture = false;
		scene_state.used_opaque_stencil = false;
		scene_state.used_prepass_alpha = false;
	}

	Plane near_plane;
	if (p_render_data->cam_orthogonal) {
		near_plane = Plane(-p_render_data->cam_transform.basis.get_column(Vector3::AXIS_Z), p_render_data->cam_transform.origin);
		near_plane.d += p_render_data->cam_projection.get_z_near();
	}
	float z_max = p_render_data->cam_projection.get_z_far() - p_render_data->cam_projection.get_z_near();

	RenderList *rl = &render_list[p_render_list];

	// Parse any updates on our geometry, updates surface caches and such
	_update_dirty_geometry_instances();

	if (!p_append) {
		rl->clear();
		if (p_render_list == RENDER_LIST_OPAQUE) {
			render_list[RENDER_LIST_ALPHA].clear(); //opaque fills alpha too
		}
	}

	//fill list

	for (int i = 0; i < (int)p_render_data->instances->size(); i++) {
		GeometryInstanceGLES3 *inst = static_cast<GeometryInstanceGLES3 *>((*p_render_data->instances)[i]);

		Vector3 center = inst->transform.origin;
		if (p_render_data->cam_orthogonal) {
			if (inst->use_aabb_center) {
				center = inst->transformed_aabb.get_support(-near_plane.normal);
			}
			inst->depth = near_plane.distance_to(center) - inst->sorting_offset;
		} else {
			if (inst->use_aabb_center) {
				center = inst->transformed_aabb.position + (inst->transformed_aabb.size * 0.5);
			}
			inst->depth = p_render_data->cam_transform.origin.distance_to(center) - inst->sorting_offset;
		}
		// Coarse near to far ahead of state, for the color pass to skip what is hidden. A shadow pass writes depth only,
		// so it is sorted by state alone.
		uint32_t depth_layer = p_pass_mode == PASS_MODE_SHADOW ? 0 : CLAMP(int(inst->depth * 16 / z_max), 0, 15);

		uint32_t flags = inst->base_flags; //fill flags if appropriate

		if (inst->non_uniform_scale) {
			flags |= INSTANCE_DATA_FLAGS_NON_UNIFORM_SCALE;
		}

		// GeometryInstance3D.transparency and the visibility range fades, as in Forward+.
		float fade_alpha = inst->force_alpha * inst->parent_fade_alpha;
		if (inst->fade_near || inst->fade_far) {
			// A shadow pass measures from the camera too, not from the light.
			const Transform3D &fade_from = p_pass_mode == PASS_MODE_SHADOW ? p_render_data->main_cam_transform : p_render_data->cam_transform;
			const float fade_dist = inst->transformed_aabb.get_center().distance_to(fade_from.origin);
			if (inst->fade_far && fade_dist > inst->fade_far_begin) {
				fade_alpha *= Math::smoothstep(0.0f, 1.0f, 1.0f - (fade_dist - inst->fade_far_begin) / (inst->fade_far_end - inst->fade_far_begin));
			} else if (inst->fade_near && fade_dist < inst->fade_near_end) {
				fade_alpha *= Math::smoothstep(0.0f, 1.0f, (fade_dist - inst->fade_near_begin) / (inst->fade_near_end - inst->fade_near_begin));
			}
		}
		bool fading = fade_alpha < FADE_ALPHA_PASS_THRESHOLD;
		if (fading && p_pass_mode == PASS_MODE_SHADOW) {
			// The shared shadow material has no alpha, and flags that differ would split the draws merged for it.
			fading = false;
			for (const GeometryInstanceSurface *s = inst->surface_caches; s; s = s->next) {
				fading = fading || !(s->flags & GeometryInstanceSurface::FLAG_USES_SHARED_SHADOW_MATERIAL);
			}
		}
		if (fading && (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_SHADOW)) {
			flags |= (255 - uint32_t(CLAMP(fade_alpha, 0.0f, 1.0f) * 255.0f)) << INSTANCE_DATA_FLAGS_FADE_SHIFT;
		}

		// Sets the index values for lookup in the shader
		// This has to be done after _setup_lights was called this frame

		if (p_pass_mode == PASS_MODE_COLOR) {
			inst->uses_lightmap = false;
			if (inst->lightmap_instance.is_valid()) {
				for (uint32_t j = 0; j < p_render_data->lightmaps->size(); j++) {
					if ((*p_render_data->lightmaps)[j] == inst->lightmap_instance) {
						inst->uses_lightmap = true;
						break;
					}
				}
			}

			// The pairs only change when something moves, and a light's place in the buffers only when the view's lights do,
			// so the index lists are kept from one frame to the next.
			if (inst->light_list_version != scene_state.light_list_version) {
				inst->light_passes.clear();
				inst->spot_light_gl_cache.clear();
				inst->omni_light_gl_cache.clear();
				inst->area_light_gl_cache.clear();

				if (inst->paired_omni_light_count) {
					for (uint32_t j = 0; j < inst->paired_omni_light_count; j++) {
						RID light_instance = inst->paired_omni_lights[j];
						if (light_storage->light_instance_get_view_stamp(light_instance) != scene_state.view_stamp) {
							continue;
						}
						RID light = light_storage->light_instance_get_base_light(light_instance);
						int32_t shadow_id = light_storage->light_instance_get_shadow_id(light_instance);

						if (light_storage->light_has_shadow(light) && shadow_id >= 0) {
							GeometryInstanceGLES3::LightPass pass;
							pass.light_id = light_storage->light_instance_get_gl_id(light_instance);
							pass.shadow_id = shadow_id;
							pass.light_instance_rid = light_instance;
							pass.is_omni = true;
							inst->light_passes.push_back(pass);
						} else {
							// Lights without shadow can all go in base pass.
							inst->omni_light_gl_cache.push_back((uint32_t)light_storage->light_instance_get_gl_id(light_instance));
						}
					}
				}

				if (inst->paired_spot_light_count) {
					for (uint32_t j = 0; j < inst->paired_spot_light_count; j++) {
						RID light_instance = inst->paired_spot_lights[j];
						if (light_storage->light_instance_get_view_stamp(light_instance) != scene_state.view_stamp) {
							continue;
						}
						RID light = light_storage->light_instance_get_base_light(light_instance);
						int32_t shadow_id = light_storage->light_instance_get_shadow_id(light_instance);

						if (light_storage->light_has_shadow(light) && shadow_id >= 0) {
							GeometryInstanceGLES3::LightPass pass;
							pass.light_id = light_storage->light_instance_get_gl_id(light_instance);
							pass.shadow_id = shadow_id;
							pass.light_instance_rid = light_instance;
							inst->light_passes.push_back(pass);
						} else {
							// Lights without shadow can all go in base pass.
							inst->spot_light_gl_cache.push_back((uint32_t)light_storage->light_instance_get_gl_id(light_instance));
						}
					}
				}

				if (inst->paired_area_light_count) {
					for (uint32_t j = 0; j < inst->paired_area_light_count; j++) {
						RID light_instance = inst->paired_area_lights[j];
						if (light_storage->light_instance_get_view_stamp(light_instance) != scene_state.view_stamp) {
							continue;
						}
						RID light = light_storage->light_instance_get_base_light(light_instance);

						if (light_storage->light_has_shadow(light)) {
							ERR_FAIL_MSG("AreaLights don't support shadows in the Compatibility renderer.");
						} else {
							// Lights without shadow can all go in base pass.
							inst->area_light_gl_cache.push_back((uint32_t)light_storage->light_instance_get_gl_id(light_instance));
						}
					}
				}
				// Past the cap, the farther shadowed lamps light the object from the base pass (task 846). It runs with the
				// rebuild (task 849), so an object that moves without a change of pairs keeps its choice until the next one.
				if (inst->light_passes.size() > (uint32_t)GLES3::Config::get_singleton()->max_shadowed_lights_per_object) {
					_cap_light_passes(inst);
				}
				inst->light_list_version = scene_state.light_list_version;
			}

			// No probes while a probe itself is being rendered.
			const bool skip_probes = p_render_data->reflection_probe.is_valid();
			const uint64_t probe_key = (light_storage->reflection_probe_get_list_version() << 1) | uint64_t(skip_probes);
			if (inst->probe_list_key != probe_key || inst->probe_list_layer_mask != inst->layer_mask) {
				inst->reflection_probe_rid_cache.clear();
				if (!skip_probes && !inst->paired_reflection_probes.is_empty()) {
					_select_reflection_probes(inst);
				}
				inst->probe_list_key = probe_key;
				inst->probe_list_layer_mask = inst->layer_mask;
			}
			if (GLES3::Config::get_singleton()->max_reflection_probes_per_object > 2) {
				for (const RID &probe_instance : inst->reflection_probe_rid_cache) {
					_add_reflection_probe_data(probe_instance, p_render_data->inv_cam_transform);
				}
			}
		}

		inst->flags_cache = flags;

		GeometryInstanceSurface *surf = inst->surface_caches;

		float lod_distance = 0.0;

		if (p_render_data->cam_orthogonal) {
			lod_distance = 1.0;
		} else {
			Vector3 aabb_min = inst->transformed_aabb.position;
			Vector3 aabb_max = inst->transformed_aabb.position + inst->transformed_aabb.size;
			Vector3 camera_position = p_render_data->main_cam_transform.origin;
			Vector3 surface_distance = Vector3(0.0, 0.0, 0.0).max(aabb_min - camera_position).max(camera_position - aabb_max);

			lod_distance = surface_distance.length();
		}

		while (surf) {
			// LOD

			if (p_render_data->screen_mesh_lod_threshold > 0.0 && mesh_storage->mesh_surface_has_lod(surf->surface)) {
				uint32_t indices = 0;
				surf->lod_index = mesh_storage->mesh_surface_get_lod(surf->surface, inst->lod_model_scale * inst->lod_bias, lod_distance * p_render_data->lod_distance_multiplier, p_render_data->screen_mesh_lod_threshold, indices);
				surf->index_count = indices;

				if (p_render_data->render_info) {
					indices = _indices_to_primitives(surf->primitive, indices);
					if (p_render_list == RENDER_LIST_OPAQUE) { //opaque
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += indices;
					} else if (p_render_list == RENDER_LIST_SECONDARY) { //shadow
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += indices;
					}
				}

			} else {
				surf->lod_index = 0;

				if (p_render_data->render_info) {
					uint32_t to_draw = mesh_storage->mesh_surface_get_vertices_drawn_count(surf->surface);
					to_draw = _indices_to_primitives(surf->primitive, to_draw);
					to_draw *= inst->instance_count > 0 ? inst->instance_count : 1;
					if (p_render_list == RENDER_LIST_OPAQUE) { //opaque
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += to_draw;
					} else if (p_render_list == RENDER_LIST_SECONDARY) { //shadow
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += to_draw;
					}
				}
			}

			// ADD Element
			if (p_pass_mode == PASS_MODE_COLOR) {
#ifdef DEBUG_ENABLED
				bool force_alpha = unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW);
#else
				bool force_alpha = false;
#endif
				// A faded object blends, whatever its material.
				force_alpha = force_alpha || fading;
				if (!force_alpha && (surf->flags & (GeometryInstanceSurface::FLAG_PASS_DEPTH | GeometryInstanceSurface::FLAG_PASS_OPAQUE))) {
					rl->add_element(surf);
				}
				if (force_alpha || (surf->flags & GeometryInstanceSurface::FLAG_PASS_ALPHA)) {
					render_list[RENDER_LIST_ALPHA].add_element(surf);
					if (surf->flags & GeometryInstanceSurface::FLAG_PASS_DEPTH) {
						scene_state.used_prepass_alpha = true;
					}
				}

				if (surf->flags & GeometryInstanceSurface::FLAG_USES_SCREEN_TEXTURE) {
					scene_state.used_screen_texture = true;
					scene_state.used_screen_texture_mipmaps = scene_state.used_screen_texture_mipmaps || surf->shader->uses_screen_texture_mipmaps;
				}
				if (surf->flags & GeometryInstanceSurface::FLAG_USES_NORMAL_TEXTURE) {
					scene_state.used_normal_texture = true;
				}
				if (surf->flags & GeometryInstanceSurface::FLAG_USES_DEPTH_TEXTURE) {
					scene_state.used_depth_texture = true;
				}
				if ((surf->flags & GeometryInstanceSurface::FLAG_USES_STENCIL) && !force_alpha && (surf->flags & (GeometryInstanceSurface::FLAG_PASS_DEPTH | GeometryInstanceSurface::FLAG_PASS_OPAQUE))) {
					scene_state.used_opaque_stencil = true;
				}

			} else if (p_pass_mode == PASS_MODE_SHADOW) {
				if (surf->flags & GeometryInstanceSurface::FLAG_PASS_SHADOW) {
					rl->add_element(surf);
				}
			} else if (p_pass_mode == PASS_MODE_MATERIAL) {
				if (surf->flags & (GeometryInstanceSurface::FLAG_PASS_DEPTH | GeometryInstanceSurface::FLAG_PASS_OPAQUE | GeometryInstanceSurface::FLAG_PASS_ALPHA)) {
					rl->add_element(surf);
				}
			} else {
				if (surf->flags & (GeometryInstanceSurface::FLAG_PASS_DEPTH | GeometryInstanceSurface::FLAG_PASS_OPAQUE)) {
					rl->add_element(surf);
				}
			}

			surf->sort.depth_layer = depth_layer;
			surf->sort.program_key = 0;
			surf->sort.lod_index = surf->lod_index; // Keeps the surfaces of one LOD together, so they can share a draw.
			surf->finished_base_pass = false;
			surf->light_pass_index = 0;

			surf = surf->next;
		}
	}
}

void RasterizerSceneGLES3::_update_scene_ubo(GLuint &p_ubo_buffer, GLuint p_index, uint32_t p_size, const void *p_source_data, String p_name) {
	if (p_ubo_buffer == 0) {
		glGenBuffers(1, &p_ubo_buffer);
		glBindBufferBase(GL_UNIFORM_BUFFER, p_index, p_ubo_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, p_ubo_buffer, p_size, p_source_data, GL_STREAM_DRAW, p_name);
	} else {
		glBindBufferBase(GL_UNIFORM_BUFFER, p_index, p_ubo_buffer);
		glBufferData(GL_UNIFORM_BUFFER, p_size, p_source_data, GL_STREAM_DRAW);
	}

	glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

void RasterizerSceneGLES3::_bind_pass_texture(int p_from_last, GLenum p_target, GLuint p_texture) {
	glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - p_from_last);
	glBindTexture(p_target, p_texture);
}

void RasterizerSceneGLES3::_bind_global_shader_parameters() {
	_bind_pass_texture(1, GL_TEXTURE_2D, GLES3::MaterialStorage::get_singleton()->global_shader_parameters_get_texture());
}

bool RasterizerSceneGLES3::_uniform_data_changed(LocalVector<uint8_t> &r_sent, const void *p_data, uint32_t p_size) {
	// A partial write leaves the rest of the buffer as it was, so the copy keeps its longer tail too.
	if (p_size == 0 || (r_sent.size() >= p_size && memcmp(r_sent.ptr(), p_data, p_size) == 0)) {
		return false;
	}
	if (r_sent.size() < p_size) {
		r_sent.resize(p_size);
	}
	memcpy(r_sent.ptr(), p_data, p_size);
	return true;
}

// The sky radiance holds the background intensity and exposure it was drawn with. This only corrects for a change since
// then, so that exposure reaches sky reflections and sky ambient once, as in the RD renderers.
float RasterizerSceneGLES3::_get_ibl_exposure_normalization(RID p_env, float p_exposure) const {
	if (is_environment(p_env)) {
		RID sky_rid = environment_get_sky(p_env);
		if (sky_rid.is_valid()) {
			float baked_exposure = sky_get_baked_exposure(sky_rid);
			if (baked_exposure > 0.0) {
				return p_exposure * environment_get_bg_intensity(p_env) / baked_exposure;
			}
		}
	}
	return 1.0;
}

// Needs to be called after _setup_lights so that directional_light_count is accurate.
void RasterizerSceneGLES3::_setup_environment(const RenderDataGLES3 *p_render_data, bool p_no_fog, const Size2i &p_screen_size, bool p_flip_y, const Color &p_default_bg_color, bool p_pancake_shadows, float p_shadow_bias) {
	Projection correction;
	correction.set_depth_correction(p_flip_y, true, false);
	Projection projection = correction * p_render_data->cam_projection;
	//store camera into ubo
	GLES3::MaterialStorage::store_camera(projection, scene_state.data.projection_matrix);
	GLES3::MaterialStorage::store_camera(projection.inverse(), scene_state.data.inv_projection_matrix);
	GLES3::MaterialStorage::store_transform(p_render_data->cam_transform, scene_state.data.inv_view_matrix);
	GLES3::MaterialStorage::store_transform(p_render_data->inv_cam_transform, scene_state.data.view_matrix);
	GLES3::MaterialStorage::store_transform(p_render_data->main_cam_transform, scene_state.data.main_cam_inv_view_matrix);
	scene_state.data.camera_visible_layers = p_render_data->camera_visible_layers;

	if (_has_volumetric_fog(p_render_data)) {
		const RID env = p_render_data->environment;
		const float length = environment_get_volumetric_fog_length(env);
		Vector2 near_size;
		Vector2 far_size;
		Vector2 near_center;
		Vector2 far_center;
		GLES3::VolumetricFog::get_frustum(p_render_data->cam_projection, length, near_size, far_size, near_center, far_center);
		scene_state.data.volumetric_fog_center[0] = near_center.x;
		scene_state.data.volumetric_fog_center[1] = near_center.y;
		scene_state.data.volumetric_fog_center[2] = far_center.x;
		scene_state.data.volumetric_fog_center[3] = far_center.y;
		scene_state.data.volumetric_fog_frustum[0] = near_size.x;
		scene_state.data.volumetric_fog_frustum[1] = near_size.y;
		scene_state.data.volumetric_fog_frustum[2] = far_size.x;
		scene_state.data.volumetric_fog_frustum[3] = far_size.y;
		const Vector3i grid = GLES3::VolumetricFog::get_grid(volumetric_fog_size, volumetric_fog_depth, p_screen_size);
		scene_state.data.volumetric_fog_grid[0] = grid.x;
		scene_state.data.volumetric_fog_grid[1] = grid.y;
		scene_state.data.volumetric_fog_grid[2] = grid.z;
		scene_state.data.volumetric_fog_grid[3] = GLES3::VolumetricFog::get_columns(grid.z);
		scene_state.data.volumetric_fog_z[0] = 1.0f / MAX(0.001f, length);
		scene_state.data.volumetric_fog_z[1] = 1.0f / MAX(0.001f, environment_get_volumetric_fog_detail_spread(env));
	}

	if (p_render_data->view_count > 1) {
		scene_state.multiview_data.view_index = 0;
		for (uint32_t v = 0; v < p_render_data->view_count; v++) {
			projection = correction * p_render_data->view_projection[v];
			GLES3::MaterialStorage::store_camera(projection, scene_state.multiview_data.projection_matrix_view[v]);
			GLES3::MaterialStorage::store_camera(projection.inverse(), scene_state.multiview_data.inv_projection_matrix_view[v]);

			scene_state.multiview_data.eye_offset[v][0] = p_render_data->view_eye_offset[v].x;
			scene_state.multiview_data.eye_offset[v][1] = p_render_data->view_eye_offset[v].y;
			scene_state.multiview_data.eye_offset[v][2] = p_render_data->view_eye_offset[v].z;
			scene_state.multiview_data.eye_offset[v][3] = 0.0;
		}
	}

	// Only render the lights without shadows in the base pass.
	scene_state.data.directional_light_count = p_render_data->directional_light_count - p_render_data->directional_shadow_count;

	// Lights with shadows still need to be applied to fog sun scatter.
	scene_state.data.directional_shadow_count = p_render_data->directional_shadow_count;

	scene_state.data.z_far = p_render_data->z_far;
	scene_state.data.z_near = p_render_data->z_near;

	scene_state.data.viewport_size[0] = p_screen_size.x;
	scene_state.data.viewport_size[1] = p_screen_size.y;

	Size2 screen_pixel_size = Vector2(1.0, 1.0) / Size2(p_screen_size);
	scene_state.data.screen_pixel_size[0] = screen_pixel_size.x;
	scene_state.data.screen_pixel_size[1] = screen_pixel_size.y;

	scene_state.data.luminance_multiplier = p_render_data->luminance_multiplier;

	scene_state.data.shadow_bias = p_shadow_bias;
	scene_state.data.pancake_shadows = p_pancake_shadows;

	/* Roughness levels (task 889) */
	const Sky *sky = is_environment(p_render_data->environment) ? sky_owner.get_or_null(environment_get_sky(p_render_data->environment)) : nullptr;
	const uint32_t sky_max_lod = sky ? GLES3::CubemapFilter::get_singleton()->get_roughness_levels(_sky_get_mipmap_count(sky->radiance_size)) - 1 : 0;
	const uint32_t probe_max_lod = GLES3::LightStorage::get_singleton()->reflection_atlas_get_roughness_max_lod(p_render_data->reflection_atlas);
	scene_state.data.roughness_max_lods = sky_max_lod | (probe_max_lod << 16);

	/* Micro shadows */
	scene_state.data.micro_shadow_opacity = 0.0f;
	if (is_environment(p_render_data->environment) && environment_get_micro_shadows_enabled(p_render_data->environment)) {
		scene_state.data.micro_shadow_opacity = CLAMP(environment_get_micro_shadows_opacity(p_render_data->environment), 0.0f, 1.0f);
	}

	scene_state.data.roughness_limiter_amount = screen_space_roughness_limiter ? screen_space_roughness_limiter_amount : 0.0f;
	scene_state.data.roughness_limiter_limit = screen_space_roughness_limiter_limit;

	//time global variables
	scene_state.data.time = time;

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_UNSHADED) {
		scene_state.data.use_ambient_light = true;
		scene_state.data.ambient_light_color_energy[0] = 1;
		scene_state.data.ambient_light_color_energy[1] = 1;
		scene_state.data.ambient_light_color_energy[2] = 1;
		scene_state.data.ambient_light_color_energy[3] = 1.0;

		scene_state.data.reflection_color[0] = 0.0;
		scene_state.data.reflection_color[1] = 0.0;
		scene_state.data.reflection_color[2] = 0.0;
		scene_state.data.use_reflection_color = false;

		scene_state.data.use_ambient_cubemap = false;
		scene_state.data.use_reflection_cubemap = false;
	} else if (is_environment(p_render_data->environment)) {
		RSE::EnvironmentBG env_bg = environment_get_background(p_render_data->environment);
		RSE::EnvironmentAmbientSource ambient_src = environment_get_ambient_source(p_render_data->environment);

		float bg_energy_multiplier = environment_get_bg_energy_multiplier(p_render_data->environment);

		scene_state.data.ambient_light_color_energy[3] = bg_energy_multiplier;

		scene_state.data.ambient_color_sky_mix = environment_get_ambient_sky_contribution(p_render_data->environment);

		Basis sky_transform = environment_get_sky_orientation(p_render_data->environment);
		sky_transform = sky_transform.inverse() * p_render_data->cam_transform.basis;
		GLES3::MaterialStorage::store_transform_3x3(sky_transform, scene_state.data.radiance_inverse_xform);

		//ambient
		if (ambient_src == RSE::ENV_AMBIENT_SOURCE_BG && (env_bg == RSE::ENV_BG_CLEAR_COLOR || env_bg == RSE::ENV_BG_COLOR)) {
			Color color = env_bg == RSE::ENV_BG_CLEAR_COLOR ? p_default_bg_color : environment_get_bg_color(p_render_data->environment);
			color = color.srgb_to_linear();

			scene_state.data.ambient_light_color_energy[0] = color.r * bg_energy_multiplier;
			scene_state.data.ambient_light_color_energy[1] = color.g * bg_energy_multiplier;
			scene_state.data.ambient_light_color_energy[2] = color.b * bg_energy_multiplier;
			scene_state.data.use_ambient_light = true;
			scene_state.data.use_ambient_cubemap = false;
		} else {
			float energy = environment_get_ambient_light_energy(p_render_data->environment);
			Color color = environment_get_ambient_light(p_render_data->environment);
			color = color.srgb_to_linear();
			scene_state.data.ambient_light_color_energy[0] = color.r * energy;
			scene_state.data.ambient_light_color_energy[1] = color.g * energy;
			scene_state.data.ambient_light_color_energy[2] = color.b * energy;

			scene_state.data.use_ambient_cubemap = (ambient_src == RSE::ENV_AMBIENT_SOURCE_BG && env_bg == RSE::ENV_BG_SKY) || ambient_src == RSE::ENV_AMBIENT_SOURCE_SKY;
			scene_state.data.use_ambient_light = scene_state.data.use_ambient_cubemap || ambient_src == RSE::ENV_AMBIENT_SOURCE_COLOR;
		}

		// Specular.
		Color color = env_bg == RSE::ENV_BG_CLEAR_COLOR ? p_default_bg_color : environment_get_bg_color(p_render_data->environment);
		color = color.srgb_to_linear();
		scene_state.data.reflection_color[0] = color.r;
		scene_state.data.reflection_color[1] = color.g;
		scene_state.data.reflection_color[2] = color.b;

		const RSE::EnvironmentReflectionSource ref_src = environment_get_reflection_source(p_render_data->environment);
		scene_state.data.use_reflection_color = (ref_src == RSE::ENV_REFLECTION_SOURCE_BG && env_bg == RSE::ENV_BG_COLOR) || (ref_src == RSE::ENV_REFLECTION_SOURCE_BG && env_bg == RSE::ENV_BG_CLEAR_COLOR);
		scene_state.data.use_reflection_cubemap = (ref_src == RSE::ENV_REFLECTION_SOURCE_BG && env_bg == RSE::ENV_BG_SKY) || ref_src == RSE::ENV_REFLECTION_SOURCE_SKY;

		scene_state.data.fog_enabled = environment_get_fog_enabled(p_render_data->environment);
		scene_state.data.fog_mode = environment_get_fog_mode(p_render_data->environment);
		scene_state.data.fog_density = environment_get_fog_density(p_render_data->environment);
		scene_state.data.fog_height = environment_get_fog_height(p_render_data->environment);
		scene_state.data.fog_depth_curve = environment_get_fog_depth_curve(p_render_data->environment);
		scene_state.data.fog_depth_end = environment_get_fog_depth_end(p_render_data->environment) > 0.0 ? environment_get_fog_depth_end(p_render_data->environment) : scene_state.data.z_far;
		scene_state.data.fog_depth_begin = MIN(environment_get_fog_depth_begin(p_render_data->environment), scene_state.data.fog_depth_end - 0.001);
		scene_state.data.fog_height_density = environment_get_fog_height_density(p_render_data->environment);
		scene_state.data.fog_aerial_perspective = environment_get_fog_aerial_perspective(p_render_data->environment);

		Color fog_color = environment_get_fog_light_color(p_render_data->environment).srgb_to_linear();
		float fog_energy = environment_get_fog_light_energy(p_render_data->environment);

		scene_state.data.fog_light_color[0] = fog_color.r * fog_energy;
		scene_state.data.fog_light_color[1] = fog_color.g * fog_energy;
		scene_state.data.fog_light_color[2] = fog_color.b * fog_energy;

		scene_state.data.fog_sun_scatter = environment_get_fog_sun_scatter(p_render_data->environment);

	} else {
		// No environment: lit by the clear color, as in the RD renderers, except in an interior probe's capture.
		// Everything is set, or this viewport keeps what the one before it had.
		bool interior = false;
		if (p_render_data->reflection_probe.is_valid()) {
			GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
			interior = light_storage->get_reflection_probe(light_storage->reflection_probe_instance_get_probe(p_render_data->reflection_probe))->interior;
		}
		const Color color = p_default_bg_color.srgb_to_linear();
		scene_state.data.ambient_light_color_energy[0] = color.r;
		scene_state.data.ambient_light_color_energy[1] = color.g;
		scene_state.data.ambient_light_color_energy[2] = color.b;
		scene_state.data.ambient_light_color_energy[3] = 1.0;
		scene_state.data.ambient_color_sky_mix = 0.0;
		scene_state.data.use_ambient_light = !interior;
		scene_state.data.use_ambient_cubemap = false;
		scene_state.data.use_reflection_cubemap = false;
		scene_state.data.use_reflection_color = false;
		scene_state.data.fog_enabled = false;
	}

	if (p_render_data->camera_attributes.is_null() && scene_state.data.emissive_exposure_normalization > 0.0) {
		// This branch is triggered when using render_material().
		// Emissive is set outside the function, so don't set it.
		// IBL isn't used don't set it.
	} else {
		scene_state.data.emissive_exposure_normalization = 1.0;
		if (p_render_data->camera_attributes.is_valid()) {
			scene_state.data.emissive_exposure_normalization = RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
		}
		scene_state.data.IBL_exposure_normalization = _get_ibl_exposure_normalization(p_render_data->environment, scene_state.data.emissive_exposure_normalization);
	}

	_update_scene_ubo(scene_state.ubo_buffer, SCENE_DATA_UNIFORM_LOCATION, sizeof(SceneState::UBO), &scene_state.data, "Scene state UBO");
	if (p_render_data->view_count > 1) {
		_update_scene_ubo(scene_state.multiview_buffer, SCENE_MULTIVIEW_UNIFORM_LOCATION, sizeof(SceneState::MultiviewUBO), &scene_state.multiview_data, "Multiview UBO");
	}

	if (scene_state.prev_data_state != 0) {
		void *source_data = scene_state.prev_data_state == 1 ? &scene_state.data : &scene_state.prev_data;
		_update_scene_ubo(scene_state.prev_ubo_buffer, SCENE_PREV_DATA_UNIFORM_LOCATION, sizeof(SceneState::UBO), source_data, "Previous scene state UBO");

		if (p_render_data->view_count > 1) {
			source_data = scene_state.prev_data_state == 1 ? &scene_state.multiview_data : &scene_state.prev_multiview_data;
			_update_scene_ubo(scene_state.prev_multiview_buffer, SCENE_PREV_MULTIVIEW_UNIFORM_LOCATION, sizeof(SceneState::MultiviewUBO), source_data, "Previous multiview UBO");
		}
	}
}

// Puts lights into Uniform Buffers. Needs to be called before _fill_list as this caches the index of each light in the Uniform Buffer
void RasterizerSceneGLES3::_setup_lights(const RenderDataGLES3 *p_render_data, bool p_using_shadows, uint32_t &r_directional_light_count, uint32_t &r_omni_light_count, uint32_t &r_spot_light_count, uint32_t &r_area_light_count, uint32_t &r_directional_shadow_count) {
	// Flickering lights are averaged over this frame's exposure, from the engine clock.
	const double flicker_time = RSG::rasterizer->get_total_time();
	const double flicker_exposure = RSG::camera_attributes->camera_attributes_get_exposure_time(p_render_data->camera_attributes, RSG::rasterizer->get_frame_delta_time());
	// With a rolling shutter each row is exposed at its own time, so omni and spot lights flicker per pixel.
	const double flicker_readout = RSG::camera_attributes->camera_attributes_get_rolling_shutter_readout(p_render_data->camera_attributes);
	scene_state.using_light_projectors = false;
	scene_state.using_light_extras = false;
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
	GLES3::Config *config = GLES3::Config::get_singleton();

	const Transform3D inverse_transform = p_render_data->inv_cam_transform;

	const PagedArray<RID> &lights = *p_render_data->lights;

	r_directional_light_count = 0;
	r_omni_light_count = 0;
	r_spot_light_count = 0;
	r_area_light_count = 0;
	r_directional_shadow_count = 0;

	scene_state.view_stamp++;

	int num_lights = lights.size();

	scene_state.omni_light_sort.clear();
	scene_state.spot_light_sort.clear();
	scene_state.area_light_sort.clear();

	for (int i = 0; i < num_lights; i++) {
		GLES3::LightInstance *li = GLES3::LightStorage::get_singleton()->get_light_instance(lights[i]);
		if (!li) {
			continue;
		}
		RID base = li->light;

		ERR_CONTINUE(base.is_null());

		RSE::LightType type = light_storage->light_get_type(base);
		switch (type) {
			case RSE::LIGHT_DIRECTIONAL: {
				if (r_directional_light_count >= RendererSceneRender::MAX_DIRECTIONAL_LIGHTS || light_storage->light_directional_get_sky_mode(base) == RSE::LIGHT_DIRECTIONAL_SKY_MODE_SKY_ONLY) {
					continue;
				}

				// If a DirectionalLight has shadows, we will add it to the end of the array and work in.
				// Without shadows in this view, its cascades and the atlas are another view's.
				bool has_shadow = p_using_shadows && light_storage->light_has_shadow(base);

				int index = r_directional_light_count - r_directional_shadow_count;

				if (has_shadow) {
					// Lights with shadow are incremented from the end of the array.
					index = MAX_DIRECTIONAL_LIGHTS - 1 - r_directional_shadow_count;
				}
				DirectionalLightData &light_data = scene_state.directional_lights[index];

				Transform3D light_transform = li->transform;

				Vector3 direction = inverse_transform.basis.xform(light_transform.basis.xform(Vector3(0, 0, 1))).normalized();

				light_data.direction[0] = direction.x;
				light_data.direction[1] = direction.y;
				light_data.direction[2] = direction.z;

				light_data.bake_mode = light_storage->light_get_bake_mode(base);
				scene_state.directional_fog_energy[index] = light_storage->light_get_param(base, RSE::LIGHT_PARAM_VOLUMETRIC_FOG_ENERGY);

				float sign = light_storage->light_is_negative(base) ? -1 : 1;

				light_data.energy = sign * light_storage->light_get_param(base, RSE::LIGHT_PARAM_ENERGY) * light_storage->light_get_flicker_factor(base, flicker_time, flicker_exposure);

				if (is_using_physical_light_units()) {
					light_data.energy *= light_storage->light_get_param(base, RSE::LIGHT_PARAM_INTENSITY);
				} else {
					light_data.energy *= Math::PI;
				}

				if (p_render_data->camera_attributes.is_valid()) {
					light_data.energy *= RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
				}

				Color linear_col = light_storage->light_get_color(base).srgb_to_linear();
				light_data.color[0] = linear_col.r;
				light_data.color[1] = linear_col.g;
				light_data.color[2] = linear_col.b;

				float size = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SIZE);
				light_data.size = 1.0 - Math::cos(Math::deg_to_rad(size)); //angle to cosine offset

				light_data.specular = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SPECULAR);

				light_data.mask = light_storage->light_get_cull_mask(base);

				light_data.shadow_opacity = (p_using_shadows && light_storage->light_has_shadow(base))
						? light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_OPACITY)
						: 0.0;

				if (has_shadow) {
					DirectionalShadowData &shadow_data = scene_state.directional_shadows[MAX_DIRECTIONAL_LIGHTS - 1 - r_directional_shadow_count];

					RSE::LightDirectionalShadowMode shadow_mode = light_storage->light_directional_get_shadow_mode(base);

					int limit = shadow_mode == RSE::LIGHT_DIRECTIONAL_SHADOW_ORTHOGONAL ? 0 : (shadow_mode == RSE::LIGHT_DIRECTIONAL_SHADOW_PARALLEL_2_SPLITS ? 1 : 3);

					shadow_data.shadow_filter_step = _shadow_filter_step(scene_state.directional_shadow_quality, light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_BLUR)) / light_storage->directional_shadow_get_size();

					shadow_data.blend_splits = uint32_t((shadow_mode != RSE::LIGHT_DIRECTIONAL_SHADOW_ORTHOGONAL) && light_storage->light_directional_get_blend_splits(base));
					for (int j = 0; j < 4; j++) {
						Rect2 atlas_rect = li->shadow_transform[j].atlas_rect;
						Projection correction;
						correction.set_depth_correction(false, true, false);
						Projection matrix = correction * li->shadow_transform[j].camera;
						float split = li->shadow_transform[MIN(limit, j)].split;

						Projection bias;
						bias.set_light_bias();
						Projection rectm;
						rectm.set_light_atlas_rect(atlas_rect);

						Transform3D modelview = (inverse_transform * li->shadow_transform[j].transform).inverse();
						// The depth bias the wider filters need, as much as Forward+ gives them: the receiver moves towards the light.
						// (The bias of the depth pass is too weak this far from the light's camera to make up for it.)
						const float widening = _shadow_filter_bias_scale(scene_state.directional_shadow_quality, light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_BLUR));
						modelview.origin.z += light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_BIAS) / 100.0 * li->shadow_transform[j].bias_scale * (widening - 1.0f);

						shadow_data.direction[0] = light_data.direction[0];
						shadow_data.direction[1] = light_data.direction[1];
						shadow_data.direction[2] = light_data.direction[2];

						Projection shadow_mtx = rectm * bias * matrix * modelview;
						shadow_data.shadow_split_offsets[j] = split;
						shadow_data.shadow_normal_bias[j] = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_NORMAL_BIAS) * li->shadow_transform[j].shadow_texel_size;
						GLES3::MaterialStorage::store_camera(shadow_mtx, shadow_data.shadow_matrices[j]);
					}
					float fade_start = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_FADE_START);
					shadow_data.fade_from = -shadow_data.shadow_split_offsets[3] * MIN(fade_start, 0.999);
					shadow_data.fade_to = -shadow_data.shadow_split_offsets[3];

					r_directional_shadow_count++;
				}

				r_directional_light_count++;
				li->last_pass = RSG::rasterizer->get_frame_number();
			} break;
			case RSE::LIGHT_OMNI: {
				const real_t distance = p_render_data->cam_transform.origin.distance_to(li->transform.origin);

				if (light_storage->light_is_distance_fade_enabled(li->light)) {
					const float fade_begin = light_storage->light_get_distance_fade_begin(li->light);
					const float fade_length = light_storage->light_get_distance_fade_length(li->light);

					if (distance > fade_begin) {
						if (distance > fade_begin + fade_length) {
							// Out of range, don't draw this light to improve performance.
							continue;
						}
					}
				}

				scene_state.omni_light_sort.push_back({ float(distance), li });
			} break;
			case RSE::LIGHT_SPOT: {
				const real_t distance = p_render_data->cam_transform.origin.distance_to(li->transform.origin);

				if (light_storage->light_is_distance_fade_enabled(li->light)) {
					const float fade_begin = light_storage->light_get_distance_fade_begin(li->light);
					const float fade_length = light_storage->light_get_distance_fade_length(li->light);

					if (distance > fade_begin) {
						if (distance > fade_begin + fade_length) {
							// Out of range, don't draw this light to improve performance.
							continue;
						}
					}
				}

				scene_state.spot_light_sort.push_back({ float(distance), li });
			} break;
			case RSE::LIGHT_AREA: {
				const real_t distance = p_render_data->cam_transform.origin.distance_to(li->transform.origin);

				if (light_storage->light_is_distance_fade_enabled(li->light)) {
					const float fade_begin = light_storage->light_get_distance_fade_begin(li->light);
					const float fade_length = light_storage->light_get_distance_fade_length(li->light);

					if (distance > fade_begin) {
						if (distance > fade_begin + fade_length) {
							// Out of range, don't draw this light to improve performance.
							continue;
						}
					}
				}

				scene_state.area_light_sort.push_back({ float(distance), li });
			} break;
		}

		li->last_pass = RSG::rasterizer->get_frame_number();
	}

	scene_state.omni_light_sort.sort();
	r_omni_light_count = MIN(scene_state.omni_light_sort.size(), (uint32_t)config->max_renderable_lights);

	scene_state.spot_light_sort.sort();
	r_spot_light_count = MIN(scene_state.spot_light_sort.size(), (uint32_t)config->max_renderable_lights);

	scene_state.area_light_sort.sort();
	r_area_light_count = MIN(scene_state.area_light_sort.size(), (uint32_t)config->max_renderable_lights);
	scene_state.area_lights_were_used = scene_state.area_lights_were_used || r_area_light_count > 0;

	int num_positional_shadows = 0;

	for (uint32_t i = 0; i < (r_omni_light_count + r_spot_light_count + r_area_light_count); i++) {
		uint32_t index;
		LightData *light_data_ptr;
		RSE::LightType type;
		GLES3::LightInstance *li;
		real_t distance;

		if (i < r_omni_light_count) {
			index = i;
			light_data_ptr = &scene_state.omni_lights[index];
			type = RSE::LIGHT_OMNI;
			li = scene_state.omni_light_sort[index].instance;
			distance = scene_state.omni_light_sort[index].depth;
		} else if (i < r_omni_light_count + r_spot_light_count) {
			index = i - r_omni_light_count;
			light_data_ptr = &scene_state.spot_lights[index];
			type = RSE::LIGHT_SPOT;
			li = scene_state.spot_light_sort[index].instance;
			distance = scene_state.spot_light_sort[index].depth;
		} else { // area light
			index = i - r_omni_light_count - r_spot_light_count;
			light_data_ptr = &scene_state.area_lights[index];
			type = RSE::LIGHT_AREA;
			li = scene_state.area_light_sort[index].instance;
			distance = scene_state.area_light_sort[index].depth;
		}
		LightData &light_data = *light_data_ptr;
		GLES3::Light *light = light_storage->get_light(li->light);
		ERR_FAIL_NULL(light);

		RID base = li->light;

		li->gl_id = index;
		// Only lights with a place in this view's buffers: the object lists leave the others out, whose gl_id and shadow_id
		// are an earlier view's.
		li->view_stamp = scene_state.view_stamp;
		li->last_pass = RSG::rasterizer->get_frame_number();
		// Set below only if this view draws a shadow for it: an index left over from an earlier frame would cost a pass.
		li->shadow_id = -1;

		Transform3D light_transform = li->transform;
		Vector3 pos = inverse_transform.xform(light_transform.origin);
		Vector2 area_size = light->area_size;

		light_data.position[0] = pos.x;
		light_data.position[1] = pos.y;
		light_data.position[2] = pos.z;

		light_data.bake_mode = light_storage->light_get_bake_mode(base);

		float radius = MAX(0.001, light_storage->light_get_param(base, RSE::LIGHT_PARAM_RANGE));
		light_data.inv_radius = 1.0 / radius;

		Vector3 direction = inverse_transform.basis.xform(light_transform.basis.xform(Vector3(0, 0, -1))).normalized();

		light_data.direction[0] = direction.x;
		light_data.direction[1] = direction.y;
		light_data.direction[2] = direction.z;

		float size = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SIZE);

		light_data.size = size;

		float sign = light_storage->light_is_negative(base) ? -1 : 1;
		Color linear_col = light_storage->light_get_color(base).srgb_to_linear();

		// Reuse fade begin, fade length and distance for shadow LOD determination later.
		float fade_begin = 0.0;
		float fade_shadow = 0.0;
		float fade_length = 0.0;

		float fade = 1.0;
		float shadow_opacity_fade = 1.0;

		if (light_storage->light_is_distance_fade_enabled(base)) {
			fade_begin = light_storage->light_get_distance_fade_begin(base);
			fade_shadow = light_storage->light_get_distance_fade_shadow(base);
			fade_length = light_storage->light_get_distance_fade_length(base);

			if (distance > fade_begin) {
				// Use `smoothstep()` to make opacity changes more gradual and less noticeable to the player.
				fade = Math::smoothstep(0.0f, 1.0f, 1.0f - float(distance - fade_begin) / fade_length);
			}
			if (distance > fade_shadow) {
				shadow_opacity_fade = Math::smoothstep(0.0f, 1.0f, 1.0f - float(distance - fade_shadow) / fade_length);
			}
		}

		const bool row_flicker = flicker_readout > 0.0 && type != RSE::LIGHT_AREA && light->flicker_frequency > 0.0f && light->flicker_depth > 0.0f;
		float energy = sign * light_storage->light_get_param(base, RSE::LIGHT_PARAM_ENERGY) * fade;
		if (!row_flicker) {
			energy *= light_storage->light_get_flicker_factor(base, flicker_time, flicker_exposure);
		}
		if (light->flicker_frequency > 0.0f && light->flicker_depth > 0.0f) {
			// The brightness changes with nothing else changing: rendering/gl_compatibility/skip_unchanged_frames must draw.
			RenderingServerDefault::redraw_request();
		}

		if (is_using_physical_light_units()) {
			energy *= light_storage->light_get_param(base, RSE::LIGHT_PARAM_INTENSITY);

			// Convert from Luminous Power to Luminous Intensity
			if (type == RSE::LIGHT_OMNI) {
				energy *= 1.0 / (Math::PI * 4.0);
			} else if (type == RSE::LIGHT_AREA) {
				energy *= 1.0 / (Math::PI * 2.0);
			} else {
				// Spot Lights are not physically accurate, Luminous Intensity should change in relation to the cone angle.
				// We make this assumption to keep them easy to control.
				energy *= 1.0 / Math::PI;
			}
		} else {
			energy *= Math::PI;
		}

		if (p_render_data->camera_attributes.is_valid()) {
			energy *= RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
		}

		light_data.color[0] = linear_col.r * energy;
		light_data.color[1] = linear_col.g * energy;
		light_data.color[2] = linear_col.b * energy;

		light_data.attenuation = light_storage->light_get_param(base, RSE::LIGHT_PARAM_ATTENUATION);

		light_data.inv_spot_attenuation = 1.0f / light_storage->light_get_param(base, RSE::LIGHT_PARAM_SPOT_ATTENUATION);

		float spot_angle = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SPOT_ANGLE);
		light_data.cos_spot_angle = Math::cos(Math::deg_to_rad(spot_angle));

		light_data.specular_amount = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SPECULAR) * 2.0;

		if (type == RSE::LIGHT_AREA) {
			Vector3 area_vec_a = inverse_transform.basis.xform(light_transform.basis.xform(Vector3(1, 0, 0))).normalized() * area_size.x;
			Vector3 area_vec_b = inverse_transform.basis.xform(light_transform.basis.xform(Vector3(0, 1, 0))).normalized() * area_size.y;

			light_data.area_width[0] = area_vec_a.x;
			light_data.area_width[1] = area_vec_a.y;
			light_data.area_width[2] = area_vec_a.z;

			light_data.area_height[0] = area_vec_b.x;
			light_data.area_height[1] = area_vec_b.y;
			light_data.area_height[2] = area_vec_b.z;
			light_data.inv_spot_attenuation = 1.0f / (radius + area_size.length() / 2.0f); // center range

			if (light->area_normalize_energy) {
				// normalization to make larger lights output same amount of light as smaller lights with same energy
				float surface_area = area_size.x * area_size.y;
				light_data.color[0] /= surface_area;
				light_data.color[1] /= surface_area;
				light_data.color[2] /= surface_area;
			}
		}

		if (type != RSE::LIGHT_AREA) {
			// What an area light keeps its sides in holds the projector rect, the right axis and the specular size here.
			const Vector3 right = inverse_transform.basis.xform(light_transform.basis.get_column(0)).normalized();
			const float specular_size = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SPECULAR_SIZE);

			Rect2 rect;
			if (light->projector.is_valid()) {
				rect = GLES3::TextureStorage::get_singleton()->decal_atlas_get_texture_rect(light->projector);
			}
			if (rect.size.x != 0.0f) {
				if (type == RSE::LIGHT_SPOT) {
					// The top of the texture is the top of the light.
					rect.position.y += rect.size.y;
					rect.size.y = -rect.size.y;
				} else {
					rect.size.y *= 0.5f; // The two halves of the dual paraboloid.
				}
				scene_state.using_light_projectors = true;
				scene_state.light_projectors_were_used = true;
			}

			light_data.area_width[0] = rect.position.x;
			light_data.area_width[1] = rect.position.y;
			light_data.area_width[2] = rect.size.x;
			light_data.area_width[3] = rect.size.y;
			light_data.area_height[0] = right.x;
			light_data.area_height[1] = right.y;
			light_data.area_height[2] = right.z;
			light_data.area_height[3] = specular_size;

			light_data.flicker[0] = 0.0f;
			light_data.flicker[1] = 0.0f;
			light_data.flicker[2] = 0.0f;
			if (row_flicker) {
				// 1 + depth * cos(omega t + phase) averaged over the exposure is one cosine, so the shader needs no more.
				const double omega = Math::TAU * 2.0 * light->flicker_frequency;
				const double half_swept = omega * flicker_exposure * 0.5;
				const double average = half_swept < 1e-4 ? 1.0 : Math::sin(half_swept) / half_swept;
				light_data.flicker[0] = float(light->flicker_depth * average);
				light_data.flicker[1] = float(Math::fmod(omega * flicker_time + Math::deg_to_rad((double)light->flicker_phase) + half_swept, Math::TAU));
				// The sensor reads from the top of the frame, where SCREEN_UV's y is 0.
				light_data.flicker[2] = float(omega * flicker_readout);
			}
			if (specular_size > 0.0f || row_flicker) {
				scene_state.using_light_extras = true;
			}
		}

		// Setup shadows
		const bool needs_shadow =
				p_using_shadows &&
				light_storage->owns_shadow_atlas(p_render_data->shadow_atlas) &&
				light_storage->shadow_atlas_owns_light_instance(p_render_data->shadow_atlas, li->self) &&
				light_storage->light_has_shadow(base);

		bool in_shadow_range = true;
		if (needs_shadow && light_storage->light_is_distance_fade_enabled(base)) {
			if (distance > fade_shadow + fade_length) {
				// Out of range, don't draw shadows to improve performance.
				in_shadow_range = false;
			}
		}

		// Fill in the shadow information.
		if (needs_shadow && in_shadow_range) {
			if (num_positional_shadows >= config->max_renderable_lights) {
				continue;
			}
			ShadowData &shadow_data = scene_state.positional_shadows[num_positional_shadows];
			li->shadow_id = num_positional_shadows;
			num_positional_shadows++;

			light_data.shadow_opacity = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_OPACITY) * shadow_opacity_fade;

			float shadow_texel_size = light_storage->light_instance_get_shadow_texel_size(li->self, p_render_data->shadow_atlas);
			// A face of an omni light's cube is half the slot's size and spans 2 units of the ray's major axis.
			const float filter_texel = type == RSE::LIGHT_OMNI ? shadow_texel_size * 4.0f : shadow_texel_size;
			shadow_data.shadow_filter_step = filter_texel * _shadow_filter_step(scene_state.positional_shadow_quality, light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_BLUR));
			shadow_data.shadow_normal_bias = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_NORMAL_BIAS) * shadow_texel_size * 10.0;

			shadow_data.light_position[0] = light_data.position[0];
			shadow_data.light_position[1] = light_data.position[1];
			shadow_data.light_position[2] = light_data.position[2];

			if (type == RSE::LIGHT_OMNI) {
				Transform3D proj = (inverse_transform * light_transform).inverse();

				GLES3::MaterialStorage::store_transform(proj, shadow_data.shadow_matrix);

			} else if (type == RSE::LIGHT_SPOT) {
				Transform3D modelview = (inverse_transform * light_transform).inverse();
				Projection bias;
				bias.set_light_bias();

				Projection correction;
				correction.set_depth_correction(false, true, false);
				Projection cm = correction * li->shadow_transform[0].camera;
				Projection shadow_mtx = bias * cm * modelview;
				// Forward+'s depth bias, added to the pixel's depth when it is looked up (a wider filter needs more).
				shadow_mtx.columns[3][2] += light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_BIAS) / 100.0f *
						_shadow_filter_bias_scale(scene_state.positional_shadow_quality, light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_BLUR));
				GLES3::MaterialStorage::store_camera(shadow_mtx, shadow_data.shadow_matrix);
			} else if (type == RSE::LIGHT_AREA) {
				Transform3D proj = (inverse_transform * light_transform).inverse();

				GLES3::MaterialStorage::store_transform(proj, shadow_data.shadow_matrix);
			}
		}
	}

	// What the per object light lists are made from: which positional lights are in the buffers, in what order, and which
	// shadow each has. The lists are rebuilt when this differs from the last view's.
	scene_state.light_list_signature_next.clear();
	const InstanceSort<GLES3::LightInstance> *sorted_lights[3] = { scene_state.omni_light_sort.ptr(), scene_state.spot_light_sort.ptr(), scene_state.area_light_sort.ptr() };
	const uint32_t sorted_counts[3] = { r_omni_light_count, r_spot_light_count, r_area_light_count };
	uint32_t shadowed_counts[3] = {};
	for (int type = 0; type < 3; type++) {
		for (uint32_t i = 0; i < sorted_counts[type]; i++) {
			const GLES3::LightInstance *li = sorted_lights[type][i].instance;
			const bool has_shadow = light_storage->light_has_shadow(li->light);
			shadowed_counts[type] += has_shadow && li->shadow_id >= 0;
			scene_state.light_list_signature_next.push_back(li->self.get_id());
			scene_state.light_list_signature_next.push_back((uint64_t(has_shadow) << 32) | uint32_t(has_shadow ? li->shadow_id : -1));
		}
	}
	// A light with a shadow has a pass of its own, unless an object has more of them than the cap (_cap_light_passes()).
	const bool may_pass_cap = shadowed_counts[0] + shadowed_counts[1] > (uint32_t)config->max_shadowed_lights_per_object;
	scene_state.base_pass_has_omni = r_omni_light_count > shadowed_counts[0] || (may_pass_cap && shadowed_counts[0] > 0);
	scene_state.base_pass_has_spot = r_spot_light_count > shadowed_counts[1] || (may_pass_cap && shadowed_counts[1] > 0);

	bool lights_changed = scene_state.light_list_signature_next.size() != scene_state.light_list_signature.size();
	for (uint32_t i = 0; !lights_changed && i < scene_state.light_list_signature.size(); i++) {
		lights_changed = scene_state.light_list_signature_next[i] != scene_state.light_list_signature[i];
	}
	if (lights_changed) {
		scene_state.light_list_signature = scene_state.light_list_signature_next;
		scene_state.light_list_version++;
	}

	// The light and shadow blocks are only sent when their bytes differ from what the buffer already holds.
	glBindBufferBase(GL_UNIFORM_BUFFER, SCENE_OMNILIGHT_UNIFORM_LOCATION, scene_state.omni_light_buffer);
	if (_uniform_data_changed(scene_state.omni_lights_sent, scene_state.omni_lights, sizeof(LightData) * r_omni_light_count)) {
		glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(LightData) * r_omni_light_count, scene_state.omni_lights);
	}

	glBindBufferBase(GL_UNIFORM_BUFFER, SCENE_SPOTLIGHT_UNIFORM_LOCATION, scene_state.spot_light_buffer);
	if (_uniform_data_changed(scene_state.spot_lights_sent, scene_state.spot_lights, sizeof(LightData) * r_spot_light_count)) {
		glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(LightData) * r_spot_light_count, scene_state.spot_lights);
	}

	glBindBufferBase(GL_UNIFORM_BUFFER, SCENE_AREALIGHT_UNIFORM_LOCATION, scene_state.area_light_buffer);
	if (_uniform_data_changed(scene_state.area_lights_sent, scene_state.area_lights, sizeof(LightData) * r_area_light_count)) {
		glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(LightData) * r_area_light_count, scene_state.area_lights);
	}

	glBindBufferBase(GL_UNIFORM_BUFFER, SCENE_DIRECTIONAL_LIGHT_UNIFORM_LOCATION, scene_state.directional_light_buffer);
	if (r_directional_light_count && _uniform_data_changed(scene_state.directional_lights_sent, scene_state.directional_lights, sizeof(DirectionalLightData) * MAX_DIRECTIONAL_LIGHTS)) {
		glBufferData(GL_UNIFORM_BUFFER, sizeof(DirectionalLightData) * MAX_DIRECTIONAL_LIGHTS, scene_state.directional_lights, GL_STREAM_DRAW);
	}

	glBindBufferBase(GL_UNIFORM_BUFFER, SCENE_POSITIONAL_SHADOW_UNIFORM_LOCATION, scene_state.positional_shadow_buffer);
	if (_uniform_data_changed(scene_state.positional_shadows_sent, scene_state.positional_shadows, sizeof(ShadowData) * num_positional_shadows)) {
		glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(ShadowData) * num_positional_shadows, scene_state.positional_shadows);
	}

	glBindBufferBase(GL_UNIFORM_BUFFER, SCENE_DIRECTIONAL_SHADOW_UNIFORM_LOCATION, scene_state.directional_shadow_buffer);
	if (r_directional_shadow_count && _uniform_data_changed(scene_state.directional_shadows_sent, scene_state.directional_shadows, sizeof(DirectionalShadowData) * MAX_DIRECTIONAL_LIGHTS)) {
		glBufferData(GL_UNIFORM_BUFFER, sizeof(DirectionalShadowData) * MAX_DIRECTIONAL_LIGHTS, scene_state.directional_shadows, GL_STREAM_DRAW);
	}
	glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

// Render shadows
// Not in the editor: low processor mode draws only on change, so a kept split could stay on screen.
real_t RasterizerSceneGLES3::shadow_split_reuse_margin(RID p_light_instance, int p_split) const {
	if (!GLOBAL_GET_CACHED(bool, "rendering/gl_compatibility/stagger_far_shadow_splits") || OS::get_singleton()->is_in_low_processor_usage_mode()) {
		return 0.0;
	}
	// A split whose casters keep changing is drawn every frame, so it has no use for casters beyond the view.
	if (p_light_instance.is_valid() && GLES3::LightStorage::get_singleton()->light_instance_is_directional_split_restless(p_light_instance, p_split)) {
		return 0.0;
	}
	return Math::deg_to_rad(real_t(6.0));
}

void RasterizerSceneGLES3::_render_shadows(const RenderDataGLES3 *p_render_data, const Size2i &p_viewport_size) {
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();

	// Members, so that a frame with shadows allocates nothing for these lists.
	LocalVector<int> &cube_shadows = scene_state.cube_shadows_scratch;
	LocalVector<int> &shadows = scene_state.other_shadows_scratch;
	LocalVector<int> &directional_shadows = scene_state.directional_shadows_scratch;
	cube_shadows.clear();
	shadows.clear();
	directional_shadows.clear();

	float lod_distance_multiplier = p_render_data->cam_projection.get_lod_multiplier();

	// Put lights into buckets for omni (cube shadows), directional, spot, and area.
	{
		for (int i = 0; i < p_render_data->render_shadow_count; i++) {
			RID li = p_render_data->render_shadows[i].light;
			RID base = light_storage->light_instance_get_base_light(li);

			if (light_storage->light_get_type(base) == RSE::LIGHT_DIRECTIONAL) {
				directional_shadows.push_back(i);
			} else if (light_storage->light_get_type(base) == RSE::LIGHT_OMNI && light_storage->light_omni_get_shadow_mode(base) == RSE::LIGHT_OMNI_SHADOW_CUBE) {
				cube_shadows.push_back(i);
			} else {
				shadows.push_back(i);
			}
		}
	}

	// Far splits of a sun are not drawn every frame, except for a reflection probe, an orthogonal camera or a stereo view.
	const real_t reuse_margin = shadow_split_reuse_margin();
	const bool stagger = !directional_shadows.is_empty() && reuse_margin > 0.0 && p_render_data->reflection_probe.is_null() &&
			p_render_data->render_buffers.is_valid() && !p_render_data->cam_orthogonal && p_render_data->view_count == 1;
	if (!directional_shadows.is_empty()) {
		light_storage->update_directional_shadow_atlas(!stagger);
		light_storage->directional_shadow_begin_view(stagger ? uint64_t(p_render_data->render_buffers->get_instance_id()) : 0);
	}

	bool render_shadows = directional_shadows.size() || shadows.size() || cube_shadows.size();

	if (render_shadows) {
		RENDER_TIMESTAMP("Render Shadows");

		// What every shadow pass needs, set once for all of them.
		_bind_global_shader_parameters();
		scene_state.reset_gl_state();
		glColorMask(0, 0, 0, 0);
		RasterizerUtilGLES3::clear_depth(0.0);

		// Render cubemap shadows.
		for (const int &index : cube_shadows) {
			_render_shadow_pass(p_render_data->render_shadows[index].light, p_render_data->shadow_atlas, p_render_data->render_shadows[index].pass, p_render_data->render_shadows[index].instances, lod_distance_multiplier, p_render_data->screen_mesh_lod_threshold, p_render_data->render_info, p_viewport_size, p_render_data->cam_transform);
		}
		// Render directional shadows.
		for (uint32_t i = 0; i < directional_shadows.size(); i++) {
			const RenderShadowData &shadow = p_render_data->render_shadows[directional_shadows[i]];
			uint64_t casters = 0;
			bool casters_keepable = false;
			if (stagger) {
				const RSE::LightDirectionalShadowMode mode = light_storage->light_directional_get_shadow_mode(light_storage->light_instance_get_base_light(shadow.light));
				const int splits = mode == RSE::LIGHT_DIRECTIONAL_SHADOW_PARALLEL_4_SPLITS ? 4 : (mode == RSE::LIGHT_DIRECTIONAL_SHADOW_PARALLEL_2_SPLITS ? 2 : 1);
				casters_keepable = _shadow_casters_signature(shadow.instances, casters);
				if (casters_keepable && light_storage->light_instance_keep_directional_split(shadow.light, shadow.pass, splits, p_render_data->cam_transform, reuse_margin, casters)) {
					continue;
				}
			}
			const uint64_t held_before_split = ShaderGLES3::held_count;
			_render_shadow_pass(shadow.light, p_render_data->shadow_atlas, shadow.pass, shadow.instances, lod_distance_multiplier, p_render_data->screen_mesh_lod_threshold, p_render_data->render_info, p_viewport_size, p_render_data->cam_transform, stagger);
			// A split drawn without a caster whose program is still compiling is not kept.
			casters_keepable = casters_keepable && ShaderGLES3::held_count == held_before_split;
			if (stagger) {
				light_storage->light_instance_directional_split_drawn(shadow.light, shadow.pass, p_render_data->cam_transform, casters, casters_keepable);
			}
		}
		// Render positional shadows (Spotlight, Arealight, and Omnilight with dual-paraboloid).
		for (uint32_t i = 0; i < shadows.size(); i++) {
			_render_shadow_pass(p_render_data->render_shadows[shadows[i]].light, p_render_data->shadow_atlas, p_render_data->render_shadows[shadows[i]].pass, p_render_data->render_shadows[shadows[i]].instances, lod_distance_multiplier, p_render_data->screen_mesh_lod_threshold, p_render_data->render_info, p_viewport_size, p_render_data->cam_transform);
		}

		glColorMask(1, 1, 1, 1);
		scene_state.enable_gl_depth_test(false);
		scene_state.enable_gl_depth_draw(true);
		glDisable(GL_CULL_FACE);
		scene_state.cull_mode = RSE::CULL_MODE_DISABLED;
		glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	}
}

RSE::CullMode RasterizerSceneGLES3::_get_surface_cull_mode(const GeometryInstanceSurface *p_surf, const GLES3::SceneShaderData *p_shader, bool p_force_double_sided, bool p_reverse_cull) const {
	if (p_force_double_sided) {
		return RSE::CULL_MODE_DISABLED;
	}
	RSE::CullMode cull_mode = p_shader->cull_mode;
	bool mirror = p_surf->owner->mirror;
	if (p_reverse_cull) {
		mirror = !mirror;
	}
	if (cull_mode == RSE::CULL_MODE_FRONT && mirror) {
		return RSE::CULL_MODE_BACK;
	}
	if (cull_mode == RSE::CULL_MODE_BACK && mirror) {
		return RSE::CULL_MODE_FRONT;
	}
	return cull_mode;
}

// Moves the elements of the shadow render list that would each be a draw of their own, and can instead be part of a
// multi-draw call, into multi_draw_batches: static meshes drawn with the shared shadow material. Elements of a run of
// one mesh stay in the list, as one instanced draw does them without a copy of the mesh. The pass is depth only, so
// the order its elements are drawn in does not show.
// The runs are found here and left in draw_runs for _build_draw_runs(), so no element is tested for one twice.
void RasterizerSceneGLES3::_collect_shadow_multi_draws(const RenderDataGLES3 *p_render_data, bool p_reverse_cull) {
	GLES3::MeshStorage *mesh_storage = GLES3::MeshStorage::get_singleton();
	RenderList &list = render_list[RENDER_LIST_SECONDARY];

	_find_draw_runs<PASS_MODE_SHADOW>(list.elements.ptr(), p_render_data, 0, list.elements.size());
	uint32_t next_run = 0;
	uint32_t kept_runs = 0;
	uint32_t kept = 0;
	for (uint32_t i = 0; i < list.elements.size(); i++) {
		if (next_run < draw_runs.size() && draw_runs[next_run].first == i) {
			DrawRun run = draw_runs[next_run++];
			if (kept != i) {
				for (uint32_t j = 0; j < run.count; j++) {
					list.elements[kept + j] = list.elements[i + j];
				}
			}
			run.first = kept;
			kept += run.count;
			i += run.count - 1;

			// Two runs of one mesh can be neighbours once what was between them has left the list.
			if (kept_runs > 0) {
				DrawRun &last = draw_runs[kept_runs - 1];
				const GeometryInstanceSurface *first = list.elements[last.first];
				const GeometryInstanceSurface *next = list.elements[run.first];
				if (last.first + last.count == run.first && first->surface == next->surface && _is_same_draw_run<PASS_MODE_SHADOW>(first, next)) {
					last.count += run.count;
					continue;
				}
			}
			draw_runs[kept_runs++] = run;
			continue;
		}
		GeometryInstanceSurface *surf = list.elements[i];

		const GLES3::MultiDrawArena::Entry *entry = nullptr;
		if ((surf->flags & GeometryInstanceSurface::FLAG_USES_SHARED_SHADOW_MATERIAL) && surf->primitive == RSE::PRIMITIVE_TRIANGLES && _can_start_draw_run<PASS_MODE_SHADOW>(surf, p_render_data) && !surf->shader_shadow->uses_point_size && !surf->shader_shadow->wireframe) {
			entry = mesh_storage->mesh_surface_get_multi_draw(surf->surface_shadow);
		}
		if (entry == nullptr || surf->lod_index >= entry->indices.size()) {
			list.elements[kept++] = surf;
			continue;
		}

		const bool double_sided = surf->flags & GeometryInstanceSurface::FLAG_USES_DOUBLE_SIDED_SHADOWS;
		const RSE::CullMode cull_mode = _get_surface_cull_mode(surf, surf->shader, double_sided, p_reverse_cull);
		MultiDrawBatch &batch = multi_draw_batches[uint32_t(entry->stream) * 3 + uint32_t(cull_mode)];

		const GLES3::MultiDrawArena::Range &range = entry->indices[surf->lod_index];
		batch.elements.push_back(surf);
		batch.counts.push_back(range.count);
		batch.offsets.push_back(reinterpret_cast<const void *>(uintptr_t(range.offset) * sizeof(uint32_t)));

		const GeometryInstanceGLES3 *inst = surf->owner;
		MultiDrawData data = {};
		const Transform3D transform = inst->store_transform_cache ? inst->transform : Transform3D();
		for (int row = 0; row < 3; row++) {
			for (int column = 0; column < 3; column++) {
				data.world_rows[row * 4 + column] = transform.basis.rows[row][column];
			}
			data.world_rows[row * 4 + 3] = transform.origin[row];
		}
		const GLES3::Mesh::Surface *s = reinterpret_cast<const GLES3::Mesh::Surface *>(surf->surface_shadow);
		const bool compressed = entry->stream == GLES3::MultiDrawArena::STREAM_COMPRESSED;
		for (int axis = 0; axis < 3; axis++) {
			data.compressed_aabb_position[axis] = compressed ? float(s->aabb.position[axis]) : 0.0f;
			data.compressed_aabb_size[axis] = compressed ? float(s->aabb.size[axis]) : 1.0f;
		}
		batch.draws.push_back(data);
	}
	list.elements.resize(kept);
	draw_runs.resize(kept_runs);
	draw_runs_found = true;

	// A batch of one gains nothing.
	for (MultiDrawBatch &batch : multi_draw_batches) {
		if (batch.elements.size() == 1) {
			list.elements.push_back(batch.elements[0]);
			batch.clear();
		}
	}
}

// Binds a buffer that starts with these draws' data, uploading it only when none of them holds it yet.
void RasterizerSceneGLES3::_bind_multi_draw_buffer(const MultiDrawData *p_draws, uint32_t p_count) {
	const size_t size = p_count * sizeof(MultiDrawData);
	for (const MultiDrawBuffer &buffer : multi_draw_buffers) {
		if (p_count <= buffer.contents.size() && memcmp(buffer.contents.ptr(), p_draws, size) == 0) {
			glBindBufferBase(GL_UNIFORM_BUFFER, MULTI_DRAW_UNIFORM_LOCATION, buffer.ubo);
			return;
		}
	}

	MultiDrawBuffer &buffer = multi_draw_buffers[multi_draw_next_buffer];
	multi_draw_next_buffer = (multi_draw_next_buffer + 1) % std_size(multi_draw_buffers);
	if (buffer.ubo == 0) {
		glGenBuffers(1, &buffer.ubo);
		glBindBufferBase(GL_UNIFORM_BUFFER, MULTI_DRAW_UNIFORM_LOCATION, buffer.ubo);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, buffer.ubo, MULTI_DRAW_MAX_DRAWS * sizeof(MultiDrawData), nullptr, GL_STREAM_DRAW, "Multi-draw UBO");
	} else {
		glBindBufferBase(GL_UNIFORM_BUFFER, MULTI_DRAW_UNIFORM_LOCATION, buffer.ubo);
		// Orphan the buffer so the upload does not wait for the draws that read what it held.
		glBufferData(GL_UNIFORM_BUFFER, MULTI_DRAW_MAX_DRAWS * sizeof(MultiDrawData), nullptr, GL_STREAM_DRAW);
	}
	glBufferSubData(GL_UNIFORM_BUFFER, 0, size, p_draws);
	buffer.contents.resize(p_count);
	memcpy(buffer.contents.ptr(), p_draws, size);
}

// Draws the batches. If the shader for it cannot be built, their elements go back into the render list instead.
void RasterizerSceneGLES3::_render_shadow_multi_draws(uint64_t p_spec_constants, RenderingServerTypes::RenderInfo *p_render_info) {
#ifdef WEB_ENABLED
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	GLES3::SceneMaterialData *material = static_cast<GLES3::SceneMaterialData *>(material_storage->material_get_data(scene_globals.default_material, RSE::SHADER_SPATIAL));
	GLES3::SceneShaderData *shader = material->shader_data;

	const SceneShaderGLES3::ShaderVariant variant = SceneShaderGLES3::MODE_DEPTH;
	const uint64_t spec_constants = p_spec_constants | SceneShaderGLES3::USE_MULTI_DRAW;

	bool bound = false;
	for (uint32_t i = 0; i < std_size(multi_draw_batches); i++) {
		MultiDrawBatch &batch = multi_draw_batches[i];
		if (batch.elements.is_empty()) {
			continue;
		}
		if (!bound) {
			// Still compiling: the casters are drawn one by one meanwhile (or wait there, as any draw does).
			if (ShaderGLES3::hold_draws && !material_storage->shaders.scene_shader.version_is_ready(shader->version, variant, spec_constants)) {
				break;
			}
			if (!material_storage->shaders.scene_shader.version_bind_shader(shader->version, variant, spec_constants)) {
				GLES3::Config::get_singleton()->multi_draw_supported = false;
				break;
			}
			material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::OPAQUE_PREPASS_THRESHOLD, 0.1f, shader->version, variant, spec_constants);
			material->bind_uniforms();
			scene_state.enable_gl_blend(false);
			scene_state.set_gl_depth_func(shader->depth_test == GLES3::SceneShaderData::DEPTH_TEST_ENABLED_INVERTED ? GL_LESS : GL_GEQUAL);
			bound = true;
		}

		scene_state.set_gl_cull_mode(RSE::CullMode(i % 3));
		glBindVertexArray(GLES3::MeshStorage::get_singleton()->multi_draw_get_vertex_array(GLES3::MultiDrawArena::Stream(i / 3)));

		for (uint32_t from = 0; from < batch.elements.size(); from += MULTI_DRAW_MAX_DRAWS) {
			const uint32_t count = MIN(MULTI_DRAW_MAX_DRAWS, batch.elements.size() - from);
			_bind_multi_draw_buffer(batch.draws.ptr() + from, count);
			glMultiDrawElementsWEBGL(GL_TRIANGLES, batch.counts.ptr() + from, GL_UNSIGNED_INT, batch.offsets.ptr() + from, count);
			if (p_render_info) {
				p_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME]++;
			}
		}
		if (p_render_info) {
			p_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += batch.elements.size();
		}
		batch.clear();
	}

	if (bound) {
		glBindVertexArray(0);
	}
#endif // WEB_ENABLED

	// Only the batches that were not drawn still hold anything.
	for (MultiDrawBatch &batch : multi_draw_batches) {
		for (GeometryInstanceSurface *surf : batch.elements) {
			render_list[RENDER_LIST_SECONDARY].elements.push_back(surf);
		}
		batch.clear();
	}
}

void RasterizerSceneGLES3::_render_shadow_pass(RID p_light, RID p_shadow_atlas, int p_pass, const PagedArray<RenderGeometryInstance *> &p_instances, float p_lod_distance_multiplier, float p_screen_mesh_lod_threshold, RenderingServerTypes::RenderInfo *p_render_info, const Size2i &p_viewport_size, const Transform3D &p_main_cam_transform, bool p_clear_split) {
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();

	ERR_FAIL_COND(!light_storage->owns_light_instance(p_light));

	RID base = light_storage->light_instance_get_base_light(p_light);

	float zfar = 0.0;
	bool use_pancake = false;
	float shadow_bias = 0.0;
	bool reverse_cull = false;
	bool needs_clear = false;

	Projection light_projection;
	Transform3D light_transform;
	GLuint shadow_fb = 0;
	Rect2i atlas_rect;

	if (light_storage->light_get_type(base) == RSE::LIGHT_DIRECTIONAL) {
		// Set pssm stuff.
		uint64_t last_scene_shadow_pass = light_storage->light_instance_get_shadow_pass(p_light);
		if (last_scene_shadow_pass != get_scene_pass()) {
			light_storage->light_instance_set_directional_rect(p_light, light_storage->get_directional_shadow_rect());
			light_storage->directional_shadow_increase_current_light();
			light_storage->light_instance_set_shadow_pass(p_light, get_scene_pass());
		}

		atlas_rect = light_storage->light_instance_get_directional_rect(p_light);

		if (light_storage->light_directional_get_shadow_mode(base) == RSE::LIGHT_DIRECTIONAL_SHADOW_PARALLEL_4_SPLITS) {
			atlas_rect.size.width /= 2;
			atlas_rect.size.height /= 2;

			if (p_pass == 1) {
				atlas_rect.position.x += atlas_rect.size.width;
			} else if (p_pass == 2) {
				atlas_rect.position.y += atlas_rect.size.height;
			} else if (p_pass == 3) {
				atlas_rect.position += atlas_rect.size;
			}
		} else if (light_storage->light_directional_get_shadow_mode(base) == RSE::LIGHT_DIRECTIONAL_SHADOW_PARALLEL_2_SPLITS) {
			atlas_rect.size.height /= 2;

			if (p_pass == 0) {
			} else {
				atlas_rect.position.y += atlas_rect.size.height;
			}
		}

		use_pancake = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_PANCAKE_SIZE) > 0;
		light_projection = light_storage->light_instance_get_shadow_camera(p_light, p_pass);
		light_transform = light_storage->light_instance_get_shadow_transform(p_light, p_pass);

		float directional_shadow_size = light_storage->directional_shadow_get_size();
		Rect2 atlas_rect_norm = atlas_rect;
		atlas_rect_norm.position /= directional_shadow_size;
		atlas_rect_norm.size /= directional_shadow_size;
		light_storage->light_instance_set_directional_shadow_atlas_rect(p_light, p_pass, atlas_rect_norm);

		zfar = RSG::light_storage->light_get_param(base, RSE::LIGHT_PARAM_RANGE);
		shadow_fb = light_storage->direction_shadow_get_fb();
		reverse_cull = !light_storage->light_get_reverse_cull_face_mode(base);

		float bias_scale = light_storage->light_instance_get_shadow_bias_scale(p_light, p_pass);
		shadow_bias = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_BIAS) / 100.0 * bias_scale;

	} else {
		// Set from shadow atlas.

		ERR_FAIL_COND(!light_storage->owns_shadow_atlas(p_shadow_atlas));
		ERR_FAIL_COND(!light_storage->shadow_atlas_owns_light_instance(p_shadow_atlas, p_light));

		uint32_t key = light_storage->shadow_atlas_get_light_instance_key(p_shadow_atlas, p_light);

		uint32_t quadrant = (key >> GLES3::LightStorage::QUADRANT_SHIFT) & 0x3;
		uint32_t shadow = key & GLES3::LightStorage::SHADOW_INDEX_MASK;

		ERR_FAIL_INDEX((int)shadow, light_storage->shadow_atlas_get_quadrant_shadows_length(p_shadow_atlas, quadrant));

		int shadow_size = light_storage->shadow_atlas_get_quadrant_shadow_size(p_shadow_atlas, quadrant);

		shadow_fb = light_storage->shadow_atlas_get_quadrant_shadow_fb(p_shadow_atlas, quadrant, shadow);

		zfar = light_storage->light_get_param(base, RSE::LIGHT_PARAM_RANGE);
		reverse_cull = !light_storage->light_get_reverse_cull_face_mode(base);

		if (light_storage->light_get_type(base) == RSE::LIGHT_OMNI) {
			if (light_storage->light_omni_get_shadow_mode(base) == RSE::LIGHT_OMNI_SHADOW_CUBE) {
				GLuint shadow_texture = light_storage->shadow_atlas_get_quadrant_shadow_texture(p_shadow_atlas, quadrant, shadow);
				glBindFramebuffer(GL_FRAMEBUFFER, shadow_fb);

				static GLenum cube_map_faces[6] = {
					GL_TEXTURE_CUBE_MAP_POSITIVE_X,
					GL_TEXTURE_CUBE_MAP_NEGATIVE_X,
					// Flipped order for Y to match what the RD renderer expects
					// (and thus what is given to us by the Rendering Server).
					GL_TEXTURE_CUBE_MAP_NEGATIVE_Y,
					GL_TEXTURE_CUBE_MAP_POSITIVE_Y,
					GL_TEXTURE_CUBE_MAP_POSITIVE_Z,
					GL_TEXTURE_CUBE_MAP_NEGATIVE_Z
				};

				glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, cube_map_faces[p_pass], shadow_texture, 0);

				light_projection = light_storage->light_instance_get_shadow_camera(p_light, p_pass);
				light_transform = light_storage->light_instance_get_shadow_transform(p_light, p_pass);
				shadow_size = shadow_size / 2;
			} else {
				ERR_FAIL_MSG("Dual paraboloid shadow mode not supported in the Compatibility renderer. Please use CubeMap shadow mode instead.");
			}

			shadow_bias = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_BIAS);

		} else if (light_storage->light_get_type(base) == RSE::LIGHT_AREA) {
			// TODO: area light shadows also depend on dual paraboloid shadows at the moment, which are not available in the compatibility renderer
		} else if (light_storage->light_get_type(base) == RSE::LIGHT_SPOT) {
			light_projection = light_storage->light_instance_get_shadow_camera(p_light, 0);
			light_transform = light_storage->light_instance_get_shadow_transform(p_light, 0);
		}
		atlas_rect.size.x = shadow_size;
		atlas_rect.size.y = shadow_size;

		needs_clear = true;
	}

	RenderDataGLES3 render_data;
	render_data.cam_projection = light_projection;
	render_data.cam_transform = light_transform;
	render_data.inv_cam_transform = light_transform.affine_inverse();
	render_data.z_far = zfar; // Only used by OmniLights.
	render_data.z_near = 0.0;
	render_data.lod_distance_multiplier = p_lod_distance_multiplier;
	render_data.main_cam_transform = p_main_cam_transform;

	render_data.instances = &p_instances;
	render_data.render_info = p_render_info;

	_setup_environment(&render_data, true, p_viewport_size, false, Color(), use_pancake, shadow_bias);

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLE_LOD) {
		render_data.screen_mesh_lod_threshold = 0.0;
	} else {
		render_data.screen_mesh_lod_threshold = p_screen_mesh_lod_threshold;
	}

	_fill_render_list(RENDER_LIST_SECONDARY, &render_data, PASS_MODE_SHADOW);
	render_list[RENDER_LIST_SECONDARY].sort_by_key();

	glBindFramebuffer(GL_FRAMEBUFFER, shadow_fb);
	glViewport(atlas_rect.position.x, atlas_rect.position.y, atlas_rect.size.x, atlas_rect.size.y);

	// Whatever the last pass's materials changed (the rest was set by _render_shadows()).
	scene_state.enable_gl_blend(false);
	scene_state.set_gl_cull_mode(RSE::CULL_MODE_BACK);
	scene_state.enable_gl_depth_test(true);
	scene_state.enable_gl_depth_draw(true);
	scene_state.set_gl_depth_func(GL_GREATER);

	if (p_clear_split) {
		// The other splits of the atlas are kept, so only this one's rectangle is cleared.
		glEnable(GL_SCISSOR_TEST);
		glScissor(atlas_rect.position.x, atlas_rect.position.y, atlas_rect.size.x, atlas_rect.size.y);
		glClear(GL_DEPTH_BUFFER_BIT);
		glDisable(GL_SCISSOR_TEST);
	} else if (needs_clear) {
		glClear(GL_DEPTH_BUFFER_BIT);
	}

	uint64_t spec_constant_base_flags = SceneShaderGLES3::DISABLE_LIGHTMAP |
			SceneShaderGLES3::DISABLE_LIGHT_DIRECTIONAL |
			SceneShaderGLES3::DISABLE_LIGHT_OMNI |
			SceneShaderGLES3::DISABLE_LIGHT_AREA |
			SceneShaderGLES3::DISABLE_LIGHT_SPOT |
			SceneShaderGLES3::DISABLE_FOG |
			SceneShaderGLES3::RENDER_SHADOWS;

	if (light_storage->light_get_type(base) == RSE::LIGHT_OMNI) {
		spec_constant_base_flags |= SceneShaderGLES3::RENDER_SHADOWS_LINEAR;
	}

	const uint64_t held_before = ShaderGLES3::held_count;

	// False without WEBGL_multi_draw, and so outside the web.
	if (GLES3::Config::get_singleton()->multi_draw_supported) {
		_collect_shadow_multi_draws(&render_data, reverse_cull);
		_render_shadow_multi_draws(spec_constant_base_flags, p_render_info);
	}

	RenderListParameters render_list_params(render_list[RENDER_LIST_SECONDARY].elements.ptr(), render_list[RENDER_LIST_SECONDARY].elements.size(), reverse_cull, spec_constant_base_flags, false);

	_render_list_template<PASS_MODE_SHADOW>(&render_list_params, &render_data, 0, render_list[RENDER_LIST_SECONDARY].elements.size());
	// A positional light's shadow is kept until something moves: draw it again when a caster was left out of it.
	// (A directional split that may be kept is seen to by _render_shadows().)
	if (ShaderGLES3::held_count != held_before && light_storage->light_get_type(base) != RSE::LIGHT_DIRECTIONAL) {
		light_storage->shadow_atlas_redraw_light(p_shadow_atlas, p_light);
	}
}

// The GL texture of the camera attributes' LUT, or 0 when there is none or it is not a 3D texture.
GLuint RasterizerSceneGLES3::_get_camera_lut_texture(RID p_camera_attributes) const {
	if (RSG::camera_attributes->camera_attributes_get_lut_packed(p_camera_attributes) == 0) {
		return 0;
	}
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	const GLES3::Texture *texture = texture_storage->get_texture(RSG::camera_attributes->camera_attributes_get_lut_texture(p_camera_attributes));
	if (!texture || texture->type != GLES3::Texture::TYPE_3D) {
		return 0;
	}
	return texture->tex_id;
}

/* Color grading */

// The grading LUT of p_environment (a 33^3 RGBA16F 3D texture of lattice points), or 0 when grading is off.
GLuint RasterizerSceneGLES3::_get_color_grading_lut(RID p_environment) {
	// Textures of freed environments (RIDs are never reused).
	Vector<RID> stale;
	for (const KeyValue<RID, ColorGradingLUT> &E : color_grading_luts) {
		if (!is_environment(E.key)) {
			stale.push_back(E.key);
		}
	}
	for (const RID &rid : stale) {
		GLES3::Utilities::get_singleton()->texture_free_data(color_grading_luts[rid].texture);
		color_grading_luts.erase(rid);
	}

	if (p_environment.is_null() || !environment_get_color_grading_enabled(p_environment)) {
		return 0;
	}
	ColorGradingLUT &lut = color_grading_luts[p_environment];
	const uint64_t version = environment_get_color_grading_version(p_environment);
	if (lut.texture != 0 && lut.version == version) {
		return lut.texture;
	}
	const int size = RendererColorGrading::LUT_SIZE;
	const Vector<uint8_t> data = environment_bake_color_grading(p_environment);
	if (lut.texture == 0) {
		glGenTextures(1, &lut.texture);
		glBindTexture(GL_TEXTURE_3D, lut.texture);
		glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA16F, size, size, size, 0, GL_RGBA, GL_HALF_FLOAT, data.ptr());
		GLES3::Utilities::get_singleton()->texture_allocated_data(lut.texture, data.size(), "Color grading LUT");
	} else {
		glBindTexture(GL_TEXTURE_3D, lut.texture);
		glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, size, size, size, GL_RGBA, GL_HALF_FLOAT, data.ptr());
	}
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAX_LEVEL, 0);
	glBindTexture(GL_TEXTURE_3D, 0);
	lut.version = version;
	return lut.texture;
}

void RasterizerSceneGLES3::render_scene(const Ref<RenderSceneBuffers> &p_render_buffers, const CameraData *p_camera_data, const CameraData *p_prev_camera_data, const PagedArray<RenderGeometryInstance *> &p_instances, const PagedArray<RID> &p_lights, const PagedArray<RID> &p_reflection_probes, const PagedArray<RID> &p_voxel_gi_instances, const PagedArray<RID> &p_decals, const PagedArray<RID> &p_lightmaps, const PagedArray<RID> &p_fog_volumes, RID p_environment, RID p_camera_attributes, RID p_compositor, RID p_shadow_atlas, RID p_occluder_debug_tex, RID p_reflection_atlas, RID p_reflection_probe, int p_reflection_probe_pass, float p_screen_mesh_lod_threshold, const RenderShadowData *p_render_shadows, int p_render_shadow_count, const RenderSDFGIData *p_render_sdfgi_regions, int p_render_sdfgi_region_count, float p_window_output_max_value, const RenderSDFGIUpdateData *p_sdfgi_update_data, RenderingServerTypes::RenderInfo *r_render_info) {
	// A reflection probe's faces are rendered once and kept, so nothing may be left out of them.
	struct HoldScope {
		const bool was = ShaderGLES3::hold_draws;
		~HoldScope() { ShaderGLES3::hold_draws = was; }
	} hold_scope;
	if (p_reflection_probe.is_valid()) {
		ShaderGLES3::hold_draws = false;
	}

	GLSamplers::Scope samplers; // Release any this pass bound.
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::Config *config = GLES3::Config::get_singleton();
	RENDER_TIMESTAMP("Setup 3D Scene");

	bool apply_environment_effects_in_post = false;
	bool is_reflection_probe = p_reflection_probe.is_valid();

	Ref<RenderSceneBuffersGLES3> rb = p_render_buffers;
	ERR_FAIL_COND(rb.is_null());

	// View count of our render target must match our camera data.
	ERR_FAIL_COND(rb->get_view_count() != p_camera_data->view_count);

	if (rb->get_scaling_3d_mode() != RSE::VIEWPORT_SCALING_3D_MODE_OFF) {
		// If we're scaling, we apply tonemapping etc. in post, so disable it during rendering
		apply_environment_effects_in_post = true;
	}

	GLES3::RenderTarget *rt = nullptr; // No render target for reflection probe
	if (!is_reflection_probe) {
		rt = texture_storage->get_render_target(rb->render_target);
		ERR_FAIL_NULL(rt);
	}

	bool glow_enabled = false;
	bool use_bcs = false;
	if (p_environment.is_valid()) {
		// We apply tonemapping, etc. in post when any of these are true. In this
		// case, set apply_environment_effects_in_post to true to skip tonemapping during rendering.
		glow_enabled = environment_get_glow_enabled(p_environment);
		use_bcs = environment_get_adjustments_enabled(p_environment);
		bool canvas_tonemapping = environment_get_background(p_environment) == RSE::ENV_BG_CANVAS && environment_get_tone_mapper(p_environment) != RSE::ENV_TONE_MAPPER_LINEAR;
		// Color grading is applied by the post pass, as the adjustments are.
		bool use_color_grading = !is_reflection_probe && environment_get_color_grading_enabled(p_environment);
		const bool use_scene_grading = !is_reflection_probe && environment_is_scene_grading_active(p_environment);
		if (glow_enabled || use_bcs || canvas_tonemapping || use_color_grading || use_scene_grading) {
			apply_environment_effects_in_post = true;
		}
	}

	// Light shafts are added by the post pass, in linear light before the tone curve, so they need it to run; like
	// glow, they read the frame's highlights, so a 10-bit frame keeps a range of 4 for them (luminance multiplier).
	const bool light_shafts_enabled = !is_reflection_probe && environment_get_light_shafts(p_environment).enabled;
	if (light_shafts_enabled) {
		apply_environment_effects_in_post = true;
	}

	// Depth of field reads the frame and its depth and writes the frame back before the post pass, so it needs the frame
	// in a buffer of its own; like glow, it blurs the highlights, so a 10-bit frame keeps a range of 4 for them.
	bool use_dof = !is_reflection_probe && rb->get_target_size().x >= 8 && rb->get_target_size().y >= 8 && RSG::camera_attributes->camera_attributes_uses_dof(p_camera_attributes);
	if (use_dof && rt->is_transparent) {
		WARN_PRINT_ONCE("Depth of field is not supported in viewports with a transparent background. Disabling DoF in transparent viewport.");
		use_dof = false;
	}
	if (use_dof) {
		apply_environment_effects_in_post = true;
	}

	// Auto exposure meters linear light above 1.0 and keeps what it adapted to in a float texel, so it needs float color
	// buffers. The post pass applies it.
	bool use_auto_exposure = !is_reflection_probe && get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED &&
			rb->get_target_size().x >= 8 && rb->get_target_size().y >= 8 && RSG::camera_attributes->camera_attributes_uses_auto_exposure(p_camera_attributes) &&
			!(p_environment.is_valid() && environment_get_background(p_environment) == RSE::ENV_BG_CAMERA_FEED);
	if (use_auto_exposure && !config->float_texture_supported) {
		print_verbose("Auto exposure needs float color buffers, which this device lacks. It is not applied.");
		use_auto_exposure = false;
	}
	if (use_auto_exposure) {
		apply_environment_effects_in_post = true;
	}

	// Grain is drawn by the post pass, at the output resolution, and the camera LUT is applied there.
	const bool use_camera_effects = !is_reflection_probe && get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED;
	const bool use_grain = use_camera_effects && RSG::camera_attributes->camera_attributes_uses_grain(p_camera_attributes);
	const bool use_camera_lut = use_camera_effects && _get_camera_lut_texture(p_camera_attributes) != 0;
	// The lens optics of the CameraEffects buffer resample the image, which only the post pass can do.
	const bool use_camera_effects_buffer = use_camera_effects && RSG::camera_attributes->camera_attributes_uses_effects_buffer(p_camera_attributes);
	if (use_grain || use_camera_lut || use_camera_effects_buffer) {
		apply_environment_effects_in_post = true;
	}

	// The sRGB encoded frame is kept for a reflection probe, the camera feed (which is drawn encoded) and debug views,
	// and without a float color buffer.
	const bool can_be_linear = !is_reflection_probe && config->float_texture_supported &&
			get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED &&
			!(p_environment.is_valid() && environment_get_background(p_environment) == RSE::ENV_BG_CAMERA_FEED);

	// rendering/gl_compatibility/linear_blending runs the post pass for the linear frame alone.
	if (config->linear_blending && can_be_linear) {
		apply_environment_effects_in_post = true;
	}

	// Where the post pass tonemaps, the scene is drawn in linear light into a float frame, so that blending happens as in
	// the other renderers and nothing is clipped before the tone curve. Otherwise it stays sRGB encoded in the render
	// target's format.
	const bool linear_scene = apply_environment_effects_in_post && can_be_linear;

	// Assign render data
	// Use the format from rendererRD
	RenderDataGLES3 render_data;
	{
		render_data.render_buffers = rb;
		render_data.use_dof = use_dof;
		render_data.use_auto_exposure = use_auto_exposure;

		if (rt) {
			render_data.transparent_bg = rt->is_transparent;
			render_data.render_region = rt->render_region;
		}

		// Our first camera is used by default
		render_data.cam_transform = p_camera_data->main_transform;
		render_data.inv_cam_transform = render_data.cam_transform.affine_inverse();
		render_data.cam_projection = p_camera_data->main_projection;
		render_data.cam_orthogonal = p_camera_data->is_orthogonal;
		render_data.camera_visible_layers = p_camera_data->visible_layers;
		render_data.main_cam_transform = p_camera_data->main_transform;

		render_data.view_count = p_camera_data->view_count;
		for (uint32_t v = 0; v < p_camera_data->view_count; v++) {
			render_data.view_eye_offset[v] = p_camera_data->view_offset[v].origin;
			render_data.view_projection[v] = p_camera_data->view_projection[v];
		}

		render_data.z_near = p_camera_data->main_projection.get_z_near();
		render_data.z_far = p_camera_data->main_projection.get_z_far();

		render_data.instances = &p_instances;
		render_data.lights = &p_lights;
		render_data.reflection_probes = &p_reflection_probes;
		for (uint64_t i = 0; i < p_reflection_probes.size(); i++) {
			GLES3::LightStorage::get_singleton()->reflection_probe_instance_mark_used(p_reflection_probes[i]);
		}
		render_data.lightmaps = &p_lightmaps;
		render_data.environment = p_environment;
		render_data.camera_attributes = p_camera_attributes;
		render_data.shadow_atlas = p_shadow_atlas;
		render_data.reflection_atlas = p_reflection_atlas;
		render_data.reflection_probe = p_reflection_probe;
		render_data.reflection_probe_pass = p_reflection_probe_pass;

		// this should be the same for all cameras..
		render_data.lod_distance_multiplier = p_camera_data->main_projection.get_lod_multiplier();

		if (!linear_scene && rt != nullptr && rt->color_type == GL_UNSIGNED_INT_2_10_10_10_REV && (glow_enabled || light_shafts_enabled || use_dof)) {
			// As our output is in sRGB and we're using 10bit color space, we can fake a little HDR to do glow...
			render_data.luminance_multiplier = 0.25;
		} else {
			render_data.luminance_multiplier = 1.0;
		}

		if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLE_LOD) {
			render_data.screen_mesh_lod_threshold = 0.0;
		} else {
			render_data.screen_mesh_lod_threshold = p_screen_mesh_lod_threshold;
		}
		render_data.render_info = r_render_info;
		render_data.render_shadows = p_render_shadows;
		render_data.render_shadow_count = p_render_shadow_count;
	}

	PagedArray<RID> empty;

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_UNSHADED) {
		render_data.lights = &empty;
		render_data.reflection_probes = &empty;
	}

	bool reverse_cull = render_data.cam_transform.basis.determinant() < 0;

	///////////
	// Fill Light lists here
	//////////

	_bind_global_shader_parameters();

	Color clear_color;
	if (!is_reflection_probe && rb->render_target.is_valid()) {
		clear_color = texture_storage->render_target_get_clear_request_color(rb->render_target);
	} else {
		clear_color = texture_storage->get_default_clear_color();
	}

	bool fb_cleared = false;

	Size2i screen_size = rb->internal_size;

	bool use_wireframe = get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME;

	SceneState::TonemapUBO tonemap_ubo;
	if (render_data.environment.is_valid()) {
		tonemap_ubo.exposure = environment_get_exposure(render_data.environment);
		tonemap_ubo.tonemapper = int32_t(environment_get_tone_mapper(render_data.environment));
		RendererEnvironmentStorage::TonemapParameters params = environment_get_tonemap_parameters(render_data.environment, false, 1.0f);
		tonemap_ubo.tonemapper_params[0] = params.tonemapper_params[0];
		tonemap_ubo.tonemapper_params[1] = params.tonemapper_params[1];
		tonemap_ubo.tonemapper_params[2] = params.tonemapper_params[2];
		tonemap_ubo.tonemapper_params[3] = params.tonemapper_params[3];
		tonemap_ubo.brightness = environment_get_adjustments_brightness(render_data.environment);
		tonemap_ubo.contrast = environment_get_adjustments_contrast(render_data.environment);
		tonemap_ubo.saturation = environment_get_adjustments_saturation(render_data.environment);
		RendererEnvironmentStorage::EnvironmentEffectsUBO environment_effects;
		if (environment_fill_effects_buffer(render_data.environment, environment_effects)) {
			memcpy(tonemap_ubo.tonemap_custom, environment_effects.tonemap_custom, sizeof(tonemap_ubo.tonemap_custom));
			memcpy(tonemap_ubo.tonemap_custom_grade, environment_effects.tonemap_custom_grade, sizeof(tonemap_ubo.tonemap_custom_grade));
			memcpy(tonemap_ubo.tonemap_custom_sweeteners, environment_effects.tonemap_custom_sweeteners, sizeof(tonemap_ubo.tonemap_custom_sweeteners));
			memcpy(tonemap_ubo.scene_grading, environment_effects.scene_grading, sizeof(tonemap_ubo.scene_grading));
		}
	}
	if (RSG::camera_attributes->camera_attributes_uses_white_balance(render_data.camera_attributes)) {
		const Vector3 gains = RSG::camera_attributes->camera_attributes_get_white_balance_gains(render_data.camera_attributes);
		tonemap_ubo.white_balance[0] = gains.x;
		tonemap_ubo.white_balance[1] = gains.y;
		tonemap_ubo.white_balance[2] = gains.z;
		tonemap_ubo.white_balance[3] = 1.0;
	}
	if (use_grain) {
		tonemap_ubo.grain = RSG::camera_attributes->camera_attributes_get_grain_packed(render_data.camera_attributes, rb->get_target_size().y, RSG::rasterizer->get_frame_number());
	}
	if (use_camera_lut) {
		tonemap_ubo.camera_lut = RSG::camera_attributes->camera_attributes_get_lut_packed(render_data.camera_attributes);
	}

	if (scene_state.tonemap_buffer == 0) {
		// Only create if using 3D
		glGenBuffers(1, &scene_state.tonemap_buffer);
		glBindBufferBase(GL_UNIFORM_BUFFER, SCENE_TONEMAP_UNIFORM_LOCATION, scene_state.tonemap_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, scene_state.tonemap_buffer, sizeof(SceneState::TonemapUBO), &tonemap_ubo, GL_STREAM_DRAW, "Tonemap UBO");
	} else {
		glBindBufferBase(GL_UNIFORM_BUFFER, SCENE_TONEMAP_UNIFORM_LOCATION, scene_state.tonemap_buffer);
		// Most frames tone map as the one before did: upload only what changed.
		if (memcmp(&scene_state.tonemap_uploaded, &tonemap_ubo, sizeof(SceneState::TonemapUBO)) != 0) {
			glBufferData(GL_UNIFORM_BUFFER, sizeof(SceneState::TonemapUBO), &tonemap_ubo, GL_STREAM_DRAW);
		}
	}
	scene_state.tonemap_uploaded = tonemap_ubo;

	glBindBuffer(GL_UNIFORM_BUFFER, 0);

	scene_state.data.emissive_exposure_normalization = -1.0; // Use default exposure normalization.

	bool enough_vertex_attribs_for_motion_vectors = GLES3::Config::get_singleton()->max_vertex_attribs >= 22;
	if (rt && rt->overridden.velocity_fbo != 0 && enough_vertex_attribs_for_motion_vectors) {
		// First frame we render motion vectors? Use our current data!
		if (scene_state.prev_data_state == 0) {
			scene_state.prev_data_state = 1;
		}
	} else {
		// Not using motion vectors? We don't need to load our data.
		scene_state.prev_data_state = 0;
	}

	bool flip_y = !is_reflection_probe;

	if (rt && rt->overridden.color.is_valid()) {
		// If we've overridden the render target's color texture, then don't render upside down.
		// We're probably rendering directly to an XR device.
		flip_y = false;
	}
	if (!flip_y) {
		// If we're rendering right-side up, then we need to change the winding order.
		glFrontFace(GL_CW);
	}
	_render_shadows(&render_data, screen_size);

	texture_storage->update_decal_buffer(p_decals, render_data.cam_transform);
	scene_state.atlas_filter = p_decals.size() > 0 ? decals_filter : RSE::DecalFilter(int(light_projector_filter));

	// As in the RenderingDevice renderers: a reflection probe draws shadows only when it asks for them.
	const bool using_shadows = !is_reflection_probe || GLES3::LightStorage::get_singleton()->reflection_probe_renders_shadows(GLES3::LightStorage::get_singleton()->reflection_probe_instance_get_probe(p_reflection_probe));
	_setup_lights(&render_data, using_shadows, render_data.directional_light_count, render_data.omni_light_count, render_data.spot_light_count, render_data.area_light_count, render_data.directional_shadow_count);
	_setup_environment(&render_data, is_reflection_probe, screen_size, flip_y, clear_color, false);

	reflection_probe_data_count = 0;
	_fill_render_list(RENDER_LIST_OPAQUE, &render_data, PASS_MODE_COLOR);
	if (GLES3::Config::get_singleton()->max_reflection_probes_per_object > 2) {
		_upload_reflection_probe_data();
	}

	// Screen space ambient occlusion, computed from the depth pre-pass. Reflection probes and the debug views that show no
	// lighting go without.
	const bool use_ssao = !is_reflection_probe && render_data.environment.is_valid() && environment_get_ssao_enabled(render_data.environment) && get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW && get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_UNSHADED;

	// The depth pre-pass is off where it does not pay (the setting, and tile-based GPUs), unless something needs what only
	// it writes: opaque stencil, ambient occlusion, or a screen depth texture that is to hold the opaque parts of
	// depth_prepass_alpha surfaces.
	bool use_depth_prepass = GLES3::Config::get_singleton()->use_depth_prepass || scene_state.used_opaque_stencil || use_ssao;
	use_depth_prepass = use_depth_prepass || (scene_state.used_depth_texture && scene_state.used_prepass_alpha);
	// Don't do depth prepass we are rendering overdraw
	use_depth_prepass = use_depth_prepass && get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW;

	if (use_depth_prepass) {
		// Nothing hidden is left for the color pass to skip: sorted by state alone, it changes state least.
		for (GeometryInstanceSurface *surf : render_list[RENDER_LIST_OPAQUE].elements) {
			surf->sort.depth_layer = 0;
			surf->sort.program_key = _get_program_key(surf->owner);
		}
	}
	render_list[RENDER_LIST_OPAQUE].sort_by_key();
	render_list[RENDER_LIST_ALPHA].sort_by_reverse_depth_and_priority();

	bool draw_sky = false;
	bool draw_flat_color_sky = false;
	bool sky_passes_drawn = true;
	bool keep_color = false;
	bool draw_canvas = false;
	bool draw_feed = false;
	float sky_energy_multiplier = 1.0;
	int camera_feed_id = -1;
	bool apply_canvas_bg_exposure = false;

	if (unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW)) {
		clear_color = Color(0, 0, 0, 1); //in overdraw mode, BG should always be black
	} else if (render_data.environment.is_valid()) {
		RSE::EnvironmentBG bg_mode = environment_get_background(render_data.environment);
		float bg_energy_multiplier = environment_get_bg_energy_multiplier(render_data.environment);
		bg_energy_multiplier *= environment_get_bg_intensity(render_data.environment);
		RSE::EnvironmentReflectionSource reflection_source = environment_get_reflection_source(render_data.environment);
		RSE::EnvironmentAmbientSource ambient_source = environment_get_ambient_source(render_data.environment);

		if (render_data.camera_attributes.is_valid()) {
			bg_energy_multiplier *= RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(render_data.camera_attributes);
		}

		switch (bg_mode) {
			case RSE::ENV_BG_CLEAR_COLOR:
			case RSE::ENV_BG_COLOR: {
				if (bg_mode == RSE::ENV_BG_COLOR) {
					clear_color = environment_get_bg_color(render_data.environment);
				}

				// A plain color is one color all over, behind fog too, so it can be cleared to. The sky pass is only needed
				// when the sun scatters into the fog, or for a tone curve or white balance. As in the scene and sky
				// shaders, the exposure and white balance are applied here and the tone curve too, unless the post pass
				// applies it. A reflection probe holds linear light without them, which the clear below converts to, or
				// the sky pass writes behind fog.
				const bool fog = !render_data.transparent_bg && environment_get_fog_enabled(render_data.environment);
				const bool curve_here = !apply_environment_effects_in_post && environment_get_tone_mapper(render_data.environment) != RSE::ENV_TONE_MAPPER_LINEAR;
				const bool needs_curve = !is_reflection_probe && (curve_here || tonemap_ubo.white_balance[3] > 0.0f);
				// Volumetric fog's share of the sky is added by the sky pass.
				const bool volumetric = !render_data.transparent_bg && _has_volumetric_fog(&render_data) && environment_get_volumetric_fog_sky_affect(render_data.environment) > 0.0;
				const bool needs_sky_pass = volumetric || (fog ? (is_reflection_probe || needs_curve || environment_get_fog_sun_scatter(render_data.environment) > 0.001 || get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_UNSHADED) : (needs_curve && !render_data.transparent_bg && get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_UNSHADED));
				if (needs_sky_pass) {
					draw_flat_color_sky = true;
					GLES3::MaterialStorage::get_singleton()->material_set_param(sky_globals.fog_material, "clear_color", Variant(clear_color));
					// Now, not at the next frame: another viewport's color may be in the material.
					GLES3::MaterialStorage::get_singleton()->_update_queued_materials();
				}

				clear_color = _get_plain_background_color(render_data.environment, clear_color, bg_energy_multiplier, is_reflection_probe ? 1.0f : tonemap_ubo.exposure, fog && !needs_sky_pass);
				clear_color.r *= render_data.luminance_multiplier;
				clear_color.g *= render_data.luminance_multiplier;
				clear_color.b *= render_data.luminance_multiplier;
			} break;
			case RSE::ENV_BG_SKY: {
				draw_sky = !render_data.transparent_bg;
			} break;
			case RSE::ENV_BG_CANVAS: {
				draw_canvas = true;
				apply_canvas_bg_exposure = !Math::is_equal_approx(tonemap_ubo.exposure, 1.0f);
			} break;
			case RSE::ENV_BG_KEEP: {
				keep_color = true;
			} break;
			case RSE::ENV_BG_CAMERA_FEED: {
				camera_feed_id = environment_get_camera_feed_id(render_data.environment);
				draw_feed = true;
				keep_color = true;
			} break;
			default: {
			}
		}

		bool sky_reflections = reflection_source == RSE::ENV_REFLECTION_SOURCE_SKY;
		sky_reflections |= reflection_source == RSE::ENV_REFLECTION_SOURCE_BG && bg_mode == RSE::ENV_BG_SKY;
		bool sky_ambient = ambient_source == RSE::ENV_AMBIENT_SOURCE_SKY;
		sky_ambient |= ambient_source == RSE::ENV_AMBIENT_SOURCE_BG && bg_mode == RSE::ENV_BG_SKY;

		// Fog aerial perspective reads the radiance cubemap, whatever else does.
		const bool sky_fog = environment_get_fog_enabled(render_data.environment) && environment_get_fog_aerial_perspective(render_data.environment) > 0.0;

		// setup sky if used for ambient, reflections, fog, or background
		if (draw_sky || draw_flat_color_sky || sky_reflections || sky_ambient || sky_fog) {
			RENDER_TIMESTAMP("Setup Sky");
			Projection projection = render_data.cam_projection;

			sky_energy_multiplier *= bg_energy_multiplier;

			_setup_sky(&render_data, *render_data.lights, projection, render_data.cam_transform, screen_size);

			if (environment_get_sky(render_data.environment).is_valid()) {
				if (sky_reflections || sky_ambient || sky_fog) {
					float exposure = 1.0;
					if (render_data.camera_attributes.is_valid()) {
						exposure = RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(render_data.camera_attributes);
					}
					_update_sky_radiance(render_data.environment, projection, render_data.cam_transform, sky_energy_multiplier, environment_get_bg_intensity(render_data.environment) * exposure);
					// _setup_environment() ran before the sky was drawn again.
					const float ibl_exposure = _get_ibl_exposure_normalization(render_data.environment, exposure);
					if (ibl_exposure != scene_state.data.IBL_exposure_normalization) {
						scene_state.data.IBL_exposure_normalization = ibl_exposure;
						glBindBuffer(GL_UNIFORM_BUFFER, scene_state.ubo_buffer);
						glBufferSubData(GL_UNIFORM_BUFFER, offsetof(SceneState::UBO, IBL_exposure_normalization), sizeof(float), &ibl_exposure);
						glBindBuffer(GL_UNIFORM_BUFFER, 0);
					}
				}
				const Sky *sky = sky_owner.get_or_null(environment_get_sky(render_data.environment));
				if (scene_state.data.use_ambient_cubemap && sky && sky->irradiance_sh_buffer != 0) {
					// Into the scene data uploaded by _setup_environment(): on the GPU, so that nothing is read back.
					glBindBuffer(GL_COPY_READ_BUFFER, sky->irradiance_sh_buffer);
					glBindBuffer(GL_COPY_WRITE_BUFFER, scene_state.ubo_buffer);
					glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, offsetof(SceneState::UBO, sky_ambient_sh), sizeof(SceneState::UBO::sky_ambient_sh));
					glBindBuffer(GL_COPY_READ_BUFFER, 0);
					glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
				}
				if (draw_sky && rb.is_valid()) {
					// The sky shader's half and quarter resolution passes, before the scene is drawn.
					sky_passes_drawn = _draw_sky_passes(render_data.environment, projection, render_data.cam_transform, sky_energy_multiplier, rb, flip_y);
				}
			} else {
				// do not try to draw sky if invalid
				draw_sky = false;
			}
		}
	}

	// HDR 2D: what the canvas drew is linear light, and 3D works with sRGB-encoded colour. It is converted when 3D draws
	// over it (ENV_BG_CANVAS, ENV_BG_KEEP), and left encoded afterwards until 2D draws again.
	// A linear scene (the post pass tonemaps) takes it as it is, values above 1.0 included.
	const bool takes_linear = linear_scene && !apply_canvas_bg_exposure;
	if ((keep_color || draw_canvas) && !takes_linear && !is_reflection_probe && rb.is_valid() && rb->render_target.is_valid()) {
		texture_storage->render_target_set_color_linear(rb->render_target, false);
	}

	scene_state.volumetric_fog_texture = 0;
	if (_has_volumetric_fog(&render_data) && rb.is_valid()) {
		_update_volumetric_fog(&render_data, p_fog_volumes);
	} else if (rb.is_valid() && !is_reflection_probe) {
		rb->volumetric_fog_buffers.unref();
	}

	scene_state.reset_gl_state();

	if (!use_ssao && rb.is_valid()) {
		rb->ssao_buffers.unref();
		rb->clear_ssao_depth_buffer();
	}
	if (use_ssao) {
		scene_state.ssao_light_affect = environment_get_ssao_direct_light_affect(render_data.environment);
		scene_state.ssao_ao_channel_affect = environment_get_ssao_ao_channel_affect(render_data.environment);
	}

	GLuint motion_vectors_fbo = (rt && !rb->emulate_multiview) ? rt->overridden.velocity_fbo : 0;
	if (motion_vectors_fbo != 0 && enough_vertex_attribs_for_motion_vectors) {
		RENDER_TIMESTAMP("Motion Vectors Pass");
		glBindFramebuffer(GL_FRAMEBUFFER, motion_vectors_fbo);

		Size2i motion_vectors_target_size = rt->velocity_target_size;
		glViewport(0, 0, motion_vectors_target_size.x, motion_vectors_target_size.y);

		scene_state.enable_gl_depth_test(true);
		scene_state.enable_gl_depth_draw(true);
		scene_state.enable_gl_blend(false);
		glDepthFunc(GL_GEQUAL);
		scene_state.enable_gl_scissor_test(false);

		glColorMask(1, 1, 1, 1);
		RasterizerUtilGLES3::clear_depth(0.0);
		glClearColor(0.0, 0.0, 0.0, 0.0);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		GLuint db = GL_COLOR_ATTACHMENT0;
		glDrawBuffers(1, &db);

		uint64_t spec_constant = SceneShaderGLES3::DISABLE_FOG | SceneShaderGLES3::DISABLE_LIGHT_DIRECTIONAL |
				SceneShaderGLES3::DISABLE_LIGHTMAP | SceneShaderGLES3::DISABLE_LIGHT_OMNI |
				SceneShaderGLES3::DISABLE_LIGHT_SPOT;

		RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, spec_constant, use_wireframe);
		_render_list_template<PASS_MODE_MOTION_VECTORS>(&render_list_params, &render_data, 0, render_list[RENDER_LIST_OPAQUE].elements.size());

		// Copy our current scene data to our previous scene data for use in the next frame.
		scene_state.prev_data = scene_state.data;
		scene_state.prev_multiview_data = scene_state.multiview_data;
		scene_state.prev_data_state = 2;
	}

	// When the GPU doesn't support multiview, we emulate it by rendering the
	// scene once per view into each layer of the texture array. Otherwise this
	// loop runs a single time and GPU multiview renders all views at once.
	const uint32_t eye_passes = rb->emulate_multiview ? rb->view_count : 1;

	for (uint32_t eye = 0; eye < eye_passes; eye++) {
		if (rb->emulate_multiview && eye > 0) {
			// Change the view_index and re-upload the multiview UBO.
			scene_state.multiview_data.view_index = eye;
			_update_scene_ubo(scene_state.multiview_buffer, SCENE_MULTIVIEW_UNIFORM_LOCATION, sizeof(SceneState::MultiviewUBO), &scene_state.multiview_data, "Multiview UBO");

			if (!flip_y) {
				// Re-establish the winding order, which was changed at the end
				// of the previous loop.
				glFrontFace(GL_CW);
			}
		}

		// Each view clears and renders into its own texture-array layer.
		fb_cleared = false;

		GLuint fbo = 0;
		if (is_reflection_probe && GLES3::LightStorage::get_singleton()->reflection_probe_has_atlas_index(render_data.reflection_probe)) {
			fbo = GLES3::LightStorage::get_singleton()->reflection_probe_instance_get_framebuffer(render_data.reflection_probe, render_data.reflection_probe_pass);
		} else {
			rb->set_apply_environment_effects_in_post(apply_environment_effects_in_post);
			rb->set_linear_scene(linear_scene);
			rb->set_apply_canvas_bg_exposure(apply_canvas_bg_exposure);
			fbo = rb->get_render_fbo(rb->emulate_multiview ? (int)eye : -1);
		}

		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0, 0, rb->internal_size.x, rb->internal_size.y);

		uint64_t spec_constant_base_flags = 0;

		{
			// Specialization Constants that apply for entire rendering pass.
			if (render_data.directional_light_count == 0) {
				spec_constant_base_flags |= SceneShaderGLES3::DISABLE_LIGHT_DIRECTIONAL;
			}

			if (render_data.environment.is_null() || (render_data.environment.is_valid() && !environment_get_fog_enabled(render_data.environment)) || get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_UNSHADED) {
				spec_constant_base_flags |= SceneShaderGLES3::DISABLE_FOG;
			}

			if (render_data.environment.is_valid() && environment_get_fog_mode(render_data.environment) == RSE::EnvironmentFogMode::ENV_FOG_MODE_DEPTH) {
				spec_constant_base_flags |= SceneShaderGLES3::USE_DEPTH_FOG;
			}

			if (!(spec_constant_base_flags & SceneShaderGLES3::DISABLE_FOG) && render_data.environment.is_valid() && environment_get_fog_aerial_perspective(render_data.environment) > 0.0) {
				spec_constant_base_flags |= SceneShaderGLES3::USE_FOG_AERIAL_PERSPECTIVE;
			}

			// OUTPUT_LINEAR with APPLY_TONEMAPPING is a reflection probe's light as it is, without it a linear scene frame.
			if (!apply_environment_effects_in_post || is_reflection_probe) {
				spec_constant_base_flags |= SceneShaderGLES3::APPLY_TONEMAPPING;
			}

			if (is_reflection_probe || linear_scene) {
				spec_constant_base_flags |= SceneShaderGLES3::OUTPUT_LINEAR;
			}

			if (scene_state.volumetric_fog_texture != 0) {
				spec_constant_base_flags |= SceneShaderGLES3::USE_VOLUMETRIC_FOG;
			}

			if (scene_state.using_light_projectors) {
				spec_constant_base_flags |= SceneShaderGLES3::USE_LIGHT_PROJECTOR;
			}
			if (scene_state.using_light_extras) {
				spec_constant_base_flags |= SceneShaderGLES3::USE_LIGHT_EXTRAS;
			}
		}

		{
			// What the colour passes add to those themselves, for the depth pre-pass to ask about their programs.
			const Sky *sky = render_data.environment.is_valid() ? sky_owner.get_or_null(environment_get_sky(render_data.environment)) : nullptr;
			scene_state.color_pass_specialization = spec_constant_base_flags;
			if (sky && sky->radiance != 0) {
				scene_state.color_pass_specialization |= SceneShaderGLES3::USE_RADIANCE_MAP;
			}
			if (p_camera_data->view_count > 1) {
				scene_state.color_pass_specialization |= SceneShaderGLES3::USE_MULTIVIEW;
			}
			if (use_ssao) {
				scene_state.color_pass_specialization |= SceneShaderGLES3::USE_SSAO; // Opaque only: cleared after that pass.
				scene_state.ssao_was_used = true;
			}
		}

		if (use_depth_prepass) {
			RENDER_TIMESTAMP("Depth Prepass");
			//pre z pass

			if (render_data.render_region != Rect2i()) {
				glViewport(render_data.render_region.position.x, render_data.render_region.position.y, render_data.render_region.size.width, render_data.render_region.size.height);
			}

			scene_state.enable_gl_depth_test(true);
			scene_state.enable_gl_depth_draw(true);
			scene_state.enable_gl_blend(false);
			scene_state.set_gl_depth_func(GL_GEQUAL);
			scene_state.enable_gl_scissor_test(false);
			scene_state.enable_gl_stencil_test(false);

			glColorMask(0, 0, 0, 0);
			RasterizerUtilGLES3::clear_depth(0.0);
			RasterizerUtilGLES3::clear_stencil(0);
			glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
			// Some desktop GL implementations fall apart when using Multiview with GL_NONE.
			GLuint db = p_camera_data->view_count > 1 ? GL_COLOR_ATTACHMENT0 : GL_NONE;
			glDrawBuffers(1, &db);

			uint64_t spec_constant = SceneShaderGLES3::DISABLE_FOG | SceneShaderGLES3::DISABLE_LIGHT_DIRECTIONAL |
					SceneShaderGLES3::DISABLE_LIGHTMAP | SceneShaderGLES3::DISABLE_LIGHT_OMNI |
					SceneShaderGLES3::DISABLE_LIGHT_SPOT | SceneShaderGLES3::DISABLE_LIGHT_AREA;

			scene_state.depth_pass_specialization = spec_constant | (p_camera_data->view_count > 1 ? uint64_t(SceneShaderGLES3::USE_MULTIVIEW) : 0);
			// Known before the pass is drawn: it leaves out what the colour pass will.
			scene_state.used_depth_prepass = true;

			RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, spec_constant, use_wireframe);
			_render_list_template<PASS_MODE_DEPTH>(&render_list_params, &render_data, 0, render_list[RENDER_LIST_OPAQUE].elements.size());

			glColorMask(1, 1, 1, 1);

			fb_cleared = true;
			scene_state.used_depth_prepass = true;
		} else {
			scene_state.used_depth_prepass = false;
		}

		GLuint ssao_texture = 0;
		if (use_ssao && use_depth_prepass) {
			RENDER_TIMESTAMP("SSAO");
			ssao_texture = _render_ssao(&render_data, fbo, flip_y, eye);
		}
		if (ssao_texture == 0) {
			scene_state.color_pass_specialization &= ~uint64_t(SceneShaderGLES3::USE_SSAO);
		}

		glBlendEquation(GL_FUNC_ADD);
		if (render_data.transparent_bg) {
			glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
			scene_state.enable_gl_blend(true);
		} else {
			glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
			scene_state.enable_gl_blend(false);
		}
		scene_state.current_blend_mode = GLES3::SceneShaderData::BLEND_MODE_MIX;

		scene_state.enable_gl_scissor_test(false);
		scene_state.enable_gl_depth_test(true);
		scene_state.enable_gl_depth_draw(true);
		scene_state.set_gl_depth_func(GL_GEQUAL);

		{
			GLuint db = GL_COLOR_ATTACHMENT0;
			glDrawBuffers(1, &db);
		}

		scene_state.enable_gl_stencil_test(false);

		if (!fb_cleared) {
			RasterizerUtilGLES3::clear_depth(0.0);
			RasterizerUtilGLES3::clear_stencil(0);
			glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		}

		// Need to clear framebuffer unless:
		// a) We explicitly request not to (i.e. ENV_BG_KEEP).
		// b) We are rendering to a non-intermediate framebuffer with ENV_BG_CANVAS (shared between 2D and 3D).
		if (!keep_color && (!draw_canvas || (rt && fbo != rt->fbo))) {
			if (linear_scene) {
				clear_color = clear_color.srgb_to_linear();
			} else if (is_reflection_probe) {
				// A probe's faces hold linear light (radiance_inc.glsl).
				clear_color = clear_color.srgb_to_linear();
				if (config->radiance.encoded) {
					for (int c = 0; c < 3; c++) {
						clear_color[c] = Math::sqrt(CLAMP(clear_color[c] / 16.0f, 0.0f, 1.0f));
					}
				}
			}
			clear_color.a = render_data.transparent_bg ? 0.0f : 1.0f;
			glClearBufferfv(GL_COLOR, 0, clear_color.as_float4_buffer());
		}
		if ((keep_color || draw_canvas) && rt && fbo != rt->fbo) {
			// Need to copy our current contents to our intermediate/MSAA buffer
			GLES3::CopyEffects *copy_effects = GLES3::CopyEffects::get_singleton();

			scene_state.enable_gl_depth_test(false);
			scene_state.enable_gl_depth_draw(false);

			GLenum target = rt->view_count > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(target, rt->color);

			if (linear_scene && rt->holds_linear) {
				copy_effects->copy_screen(1.0);
			} else if (linear_scene) {
				copy_effects->copy_with_exposure(apply_canvas_bg_exposure ? tonemap_ubo.exposure : 1.0f, 1.0f, true);
			} else if (apply_canvas_bg_exposure) {
				copy_effects->copy_with_exposure(tonemap_ubo.exposure, render_data.luminance_multiplier);
			} else {
				copy_effects->copy_screen(render_data.luminance_multiplier);
			}

			glBindTexture(target, 0);

			scene_state.enable_gl_depth_test(true);
			scene_state.enable_gl_depth_draw(true);
		}

		RENDER_TIMESTAMP("Render Opaque Pass");

		if (render_data.render_region != Rect2i()) {
			glViewport(render_data.render_region.position.x, render_data.render_region.position.y, render_data.render_region.size.width, render_data.render_region.size.height);
		}

		if (draw_feed && camera_feed_id > -1) {
			RENDER_TIMESTAMP("Render Camera feed");

			scene_state.enable_gl_depth_draw(false);
			scene_state.enable_gl_depth_test(false);
			scene_state.enable_gl_blend(false);
			scene_state.set_gl_cull_mode(RSE::CULL_MODE_BACK);

			Ref<CameraFeed> feed = CameraServer::get_singleton()->get_feed_by_id(camera_feed_id);

			if (feed.is_valid()) {
				RID camera_YCBCR = feed->get_texture(CameraServer::FEED_YCBCR_IMAGE);
				GLES3::TextureStorage::get_singleton()->texture_bind(camera_YCBCR, 0);

				GLES3::FeedEffects *feed_effects = GLES3::FeedEffects::get_singleton();
				feed_effects->draw();
			}
			scene_state.enable_gl_depth_draw(true);
			scene_state.enable_gl_depth_test(true);
			scene_state.enable_gl_blend(true);
		}

		// Render Opaque Objects. Only they take ambient occlusion, as in the other renderers.
		uint64_t opaque_spec_constants = spec_constant_base_flags;
		if (ssao_texture != 0) {
			opaque_spec_constants |= SceneShaderGLES3::USE_SSAO;
			_bind_pass_texture(7, GL_TEXTURE_2D, ssao_texture);
		}
		RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, opaque_spec_constants, use_wireframe);

		_render_list_template<PASS_MODE_COLOR>(&render_list_params, &render_data, 0, render_list[RENDER_LIST_OPAQUE].elements.size());
		scene_state.color_pass_specialization &= ~uint64_t(SceneShaderGLES3::USE_SSAO); // Transparent surfaces take none.

		scene_state.enable_gl_depth_draw(false);
		scene_state.enable_gl_stencil_test(false);

		if (draw_sky || draw_flat_color_sky) {
			RENDER_TIMESTAMP("Render Sky");

			scene_state.enable_gl_depth_test(true);
			scene_state.set_gl_depth_func(GL_GEQUAL);
			scene_state.enable_gl_blend(false);
			scene_state.set_gl_cull_mode(RSE::CULL_MODE_BACK);

			Transform3D transform = render_data.cam_transform;
			Projection projection = render_data.cam_projection;

			_draw_sky(render_data.environment, projection, transform, sky_energy_multiplier, render_data.luminance_multiplier, p_camera_data->view_count > 1, flip_y, apply_environment_effects_in_post, is_reflection_probe, linear_scene, rb, 0, !sky_passes_drawn);
		}

		if (scene_state.used_screen_texture || scene_state.used_depth_texture) {
			// A probe's faces hold linear light and are drawn without levels, as in the other renderers.
			const bool need_mipmaps = scene_state.used_screen_texture_mipmaps && !is_reflection_probe;
			rb->check_backbuffer(scene_state.used_screen_texture, scene_state.used_depth_texture, need_mipmaps);
			scene_state.screen_texture_has_mipmaps = rb->has_backbuffer_mipmaps() && !is_reflection_probe;
			Size2i size = rb->get_internal_size();
			GLuint backbuffer_fbo = rb->get_backbuffer_fbo();
			GLuint backbuffer = rb->get_backbuffer();
			GLuint backbuffer_depth = rb->get_backbuffer_depth();

			if (rb->emulate_multiview) {
				rb->attach_backbuffer_layer(eye);
			}

			if (backbuffer_fbo != 0) {
				glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
				glReadBuffer(GL_COLOR_ATTACHMENT0);
				glBindFramebuffer(GL_DRAW_FRAMEBUFFER, backbuffer_fbo);
				if (scene_state.used_screen_texture) {
					glBlitFramebuffer(0, 0, size.x, size.y,
							0, 0, size.x, size.y,
							GL_COLOR_BUFFER_BIT, GL_NEAREST);
					_bind_pass_texture(6, GL_TEXTURE_2D, backbuffer);
				}
				if (scene_state.used_depth_texture) {
					glBlitFramebuffer(0, 0, size.x, size.y,
							0, 0, size.x, size.y,
							GL_DEPTH_BUFFER_BIT, GL_NEAREST);
					_bind_pass_texture(7, GL_TEXTURE_2D, backbuffer_depth);
				}
				if (need_mipmaps && rb->has_backbuffer_mipmaps()) {
					RENDER_TIMESTAMP("Screen Texture Mipmaps");
					scene_state.enable_gl_depth_test(false);
					scene_state.enable_gl_blend(false);
					scene_state.set_gl_cull_mode(RSE::CULL_MODE_DISABLED);
					const bool one_eye = rb->emulate_multiview;
					// A value scale of 0: the frame is linear.
					rb->generate_backbuffer_mipmaps(one_eye ? eye : 0, one_eye ? 1 : rb->get_view_count(), linear_scene ? 0.0f : render_data.luminance_multiplier);
					scene_state.enable_gl_depth_test(true);
					glViewport(0, 0, size.x, size.y);
				}
			}

			// Bound framebuffer may have changed, so change it back
			glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		}

		RENDER_TIMESTAMP("Render 3D Transparent Pass");
		scene_state.enable_gl_blend(true);

		//Render transparent pass
		RenderListParameters render_list_params_alpha(render_list[RENDER_LIST_ALPHA].elements.ptr(), render_list[RENDER_LIST_ALPHA].elements.size(), reverse_cull, spec_constant_base_flags, use_wireframe);

		_render_list_template<PASS_MODE_COLOR_TRANSPARENT>(&render_list_params_alpha, &render_data, 0, render_list[RENDER_LIST_ALPHA].elements.size(), true);

		scene_state.enable_gl_stencil_test(false);

		if (!flip_y) {
			// Restore the default winding order.
			glFrontFace(GL_CCW);
		}

		if (!is_reflection_probe && rb.is_valid()) {
			_render_buffers_debug_draw(rb, p_shadow_atlas, fbo);
		}
	}

	// Reset stuff that may trip up the next process.
	scene_state.reset_gl_state();
	ShaderGLES3::use_program(0);

	if (!is_reflection_probe) {
		_render_post_processing(&render_data);

		// The camera finish pass: last, on the finished 3D image (GLES3::CameraFinish).
		if (rb.is_valid()) {
			GLES3::CameraFinish::Settings finish;
			if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED) {
				finish.camera = RSG::camera_attributes->camera_attributes_get_finish(render_data.camera_attributes, rb->get_target_size().y);
			}
			finish.monitoring = p_camera_data->monitoring;
			finish.time = time;
			if (GLES3::CameraFinish::is_active(finish)) {
				camera_finish->process(rb->render_target, finish, rb->camera_finish_buffers);
			} else {
				rb->camera_finish_buffers.unref();
			}
		}

		texture_storage->render_target_disable_clear_request(rb->render_target);
		if (GLES3::RenderTarget *target = texture_storage->get_render_target(rb->render_target)) {
			target->holds_linear = false;
		}
	}

	glActiveTexture(GL_TEXTURE0);
}

void RasterizerSceneGLES3::_render_dof(const RenderDataGLES3 *p_render_data, GLuint p_color, GLuint p_depth, uint32_t p_view) {
	Ref<RenderSceneBuffersGLES3> rb = p_render_data->render_buffers;
	const GLES3::RenderTarget *rt = GLES3::TextureStorage::get_singleton()->get_render_target(rb->get_render_target());
	RENDER_TIMESTAMP("Depth of Field");
	if (!depth_of_field) {
		depth_of_field = memnew(GLES3::DepthOfField);
	}

	GLES3::DepthOfField::Parameters params;
	params.color = p_color;
	params.depth = p_depth;
	params.multiview = rb->get_view_count() > 1;
	params.view = p_view;
	params.size = rb->get_internal_size();
	params.camera_attributes = p_render_data->camera_attributes;
	params.view_projection = params.multiview ? p_render_data->view_projection[p_view] : p_render_data->cam_projection;
	// The projection the depth was drawn with (_setup_environment()).
	params.flip_y = !(rt && rt->overridden.color.is_valid());
	Projection correction;
	correction.set_depth_correction(params.flip_y, true, false);
	params.projection = correction * params.view_projection;
	params.orthogonal = p_render_data->cam_orthogonal;
	params.luminance_multiplier = p_render_data->luminance_multiplier;
	params.source_linear = rb->is_scene_linear();
	params.msaa = rb->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;
	depth_of_field->process(params, rb->dof_buffers);
}

void RasterizerSceneGLES3::_render_auto_exposure(const RenderDataGLES3 *p_render_data, GLuint p_color) {
	const Ref<RenderSceneBuffersGLES3> &rb = p_render_data->render_buffers;
	const RID camera_attributes = p_render_data->camera_attributes;
	if (!rb->is_scene_linear()) {
		return;
	}
	if (!auto_exposure) {
		auto_exposure = memnew(GLES3::AutoExposure);
	}
	GLES3::AutoExposure::Parameters params;
	params.color = p_color;
	params.multiview = rb->get_view_count() > 1;
	params.size = rb->get_internal_size();
	params.min_luminance = RSG::camera_attributes->camera_attributes_get_auto_exposure_min_sensitivity(camera_attributes);
	params.max_luminance = RSG::camera_attributes->camera_attributes_get_auto_exposure_max_sensitivity(camera_attributes);
	params.adjust = RSG::camera_attributes->camera_attributes_get_auto_exposure_adjust_speed(camera_attributes) * time_step;
	params.stops = RSG::camera_attributes->camera_attributes_get_auto_exposure_stop_steps(camera_attributes, time_step);
	params.exposure = p_render_data->environment.is_valid() ? environment_get_exposure(p_render_data->environment) : 1.0f;
	// Average metering, as Mobile does: the other metering modes are compute reductions of Forward+.
	params.log_average = RSG::camera_attributes->camera_attributes_get_auto_exposure_metering(camera_attributes, params.size).log_average;
	params.version = RSG::camera_attributes->camera_attributes_get_auto_exposure_version(camera_attributes);

	const GLuint luminance = auto_exposure->process(params, rb->auto_exposure_buffers);
	const float scale = RSG::camera_attributes->camera_attributes_get_auto_exposure_scale(camera_attributes);
	GLES3::PostEffects::get_singleton()->set_auto_exposure(luminance, scale);
	GLES3::Glow::get_singleton()->set_auto_exposure(luminance, scale);
	RenderingServerDefault::redraw_request(); // It adapts over time, whether or not anything else changes.
}

void RasterizerSceneGLES3::_render_light_shafts(const RenderDataGLES3 *p_render_data, GLuint p_color, GLuint p_depth) {
	// Single view only: the post pass's multiview path has no shafts (Environment.xml says so).
	const RendererEnvironmentStorage::LightShafts settings = environment_get_light_shafts(p_render_data->environment);
	if (!settings.enabled || settings.intensity <= 0.0f || p_render_data->lights == nullptr || get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_DISABLED) {
		return;
	}
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
	for (uint32_t i = 0; i < p_render_data->lights->size(); i++) {
		RID base = light_storage->light_instance_get_base_light((*p_render_data->lights)[i]);
		if (light_storage->light_get_type(base) != RSE::LIGHT_DIRECTIONAL || !light_storage->light_directional_get_light_shafts(base)) {
			continue;
		}
		// The first directional light that opts in is the sun. It shines along its -Z axis, so the sun is toward +Z.
		const Vector3 sun_direction = light_storage->light_instance_get_base_transform((*p_render_data->lights)[i]).basis.get_column(2).normalized();
		Ref<RenderSceneBuffersGLES3> rb = p_render_data->render_buffers;
		const Size2i internal_size = rb->get_internal_size();
		GLES3::LightShafts::Parameters params;
		params.color = p_color;
		params.depth = p_depth;
		params.color_size = internal_size;
		params.luminance_multiplier = p_render_data->luminance_multiplier;
		params.source_linear = rb->is_scene_linear();
		params.settings = settings;
		// The 3D image is stored upside down unless the render target's color is overridden (see render_scene()).
		GLES3::RenderTarget *rt = GLES3::TextureStorage::get_singleton()->get_render_target(rb->get_render_target());
		const bool flip_y = !(rt && rt->overridden.color.is_valid());
		params.sun = RendererEnvironmentStorage::light_shafts_compute_sun(sun_direction, p_render_data->cam_transform, p_render_data->cam_projection, p_render_data->cam_orthogonal, float(internal_size.x) / float(internal_size.y), flip_y);
		if (params.sun.fade <= 0.0f) {
			return;
		}
		if (!light_shafts) {
			light_shafts = memnew(GLES3::LightShafts);
		}
		GLuint shafts = light_shafts->process(params, rb->light_shafts_buffers);
		if (shafts != 0) {
			const float scale = settings.intensity * params.sun.fade / light_shafts->get_encode_scale();
			GLES3::PostEffects::get_singleton()->set_light_shafts(shafts, Color(settings.tint.r * scale, settings.tint.g * scale, settings.tint.b * scale));
		}
		return;
	}
}

GLuint RasterizerSceneGLES3::_render_ssao(const RenderDataGLES3 *p_render_data, GLuint p_fbo, bool p_flip_y, uint32_t p_eye) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	Ref<RenderSceneBuffersGLES3> rb = p_render_data->render_buffers;
	ERR_FAIL_COND_V(rb.is_null(), 0);

	const Size2i size = rb->get_internal_size();
	const RID environment = p_render_data->environment;

	// The depth the pre-pass just wrote, as a texture. Multisampled render buffers are resolved into one first.
	GLuint depth = 0;
	if (rb->get_msaa3d_fbo() != 0 && rb->get_msaa_needs_resolve()) {
		depth = rb->get_ssao_depth_buffer();
		if (depth == 0) {
			return 0;
		}
		glBindFramebuffer(GL_READ_FRAMEBUFFER, rb->get_msaa3d_fbo());
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rb->get_ssao_depth_fbo());
		glBlitFramebuffer(0, 0, size.x, size.y, 0, 0, size.x, size.y, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
	} else {
		rb->clear_ssao_depth_buffer();
		depth = rb->get_internal_fbo() != 0 ? rb->get_internal_depth() : texture_storage->render_target_get_depth(rb->get_render_target());
	}

	if (!ssao) {
		ssao = memnew(GLES3::SSAO);
	}

	GLES3::SSAO::Parameters params;
	params.depth = depth;
	params.depth_is_array = rb->get_view_count() > 1;
	params.size = size;
	params.half_size = ssao_half_size;
	params.view_count = rb->get_view_count();
	params.radius = environment_get_ssao_radius(environment);
	params.intensity = environment_get_ssao_intensity(environment);
	params.power = environment_get_ssao_power(environment);
	params.detail = environment_get_ssao_detail(environment);
	params.horizon = environment_get_ssao_horizon(environment);
	params.sharpness = environment_get_ssao_sharpness(environment);
	params.fadeout_from = ssao_fadeout_from;
	params.fadeout_to = ssao_fadeout_to;
	params.blur_passes = ssao_blur_passes;
	switch (ssao_quality) {
		case RSE::ENV_SSAO_QUALITY_VERY_LOW:
			params.sample_count = 4;
			break;
		case RSE::ENV_SSAO_QUALITY_LOW:
			params.sample_count = 6;
			break;
		case RSE::ENV_SSAO_QUALITY_HIGH:
			params.sample_count = 12;
			break;
		case RSE::ENV_SSAO_QUALITY_ULTRA:
			// The adaptive target picks between Medium's count and the most the kernel has.
			params.sample_count = int(Math::round(Math::lerp(8.0f, 20.0f, CLAMP(ssao_adaptive_target, 0.0f, 1.0f))));
			break;
		default:
			params.sample_count = 8;
			break;
	}

	// The projection the depth was drawn with (_setup_environment()).
	Projection correction;
	correction.set_depth_correction(p_flip_y, true, false);

	scene_state.enable_gl_depth_test(false);
	scene_state.enable_gl_depth_draw(false);
	scene_state.enable_gl_blend(false);
	scene_state.enable_gl_scissor_test(false);
	scene_state.enable_gl_stencil_test(false);
	scene_state.set_gl_cull_mode(RSE::CULL_MODE_DISABLED);
	glColorMask(1, 1, 1, 1);

	// Every view at once with multiview; this eye's when it is emulated.
	const uint32_t first_view = rb->emulate_multiview ? p_eye : 0;
	const uint32_t last_view = rb->emulate_multiview ? p_eye : params.view_count - 1;
	GLuint texture = 0;
	for (uint32_t v = first_view; v <= last_view; v++) {
		params.view = v;
		params.projection = correction * (params.view_count > 1 ? p_render_data->view_projection[v] : p_render_data->cam_projection);
		texture = ssao->process(params, rb->ssao_buffers);
	}

	scene_state.enable_gl_depth_test(true);
	scene_state.enable_gl_depth_draw(true);
	glBindFramebuffer(GL_FRAMEBUFFER, p_fbo);
	const Size2i viewport_size = p_render_data->render_region != Rect2i() ? p_render_data->render_region.size : size;
	const Point2i viewport_position = p_render_data->render_region != Rect2i() ? p_render_data->render_region.position : Point2i();
	glViewport(viewport_position.x, viewport_position.y, viewport_size.x, viewport_size.y);
	return texture;
}

void RasterizerSceneGLES3::_render_post_processing(const RenderDataGLES3 *p_render_data) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::Glow *glow = GLES3::Glow::get_singleton();
	GLES3::PostEffects *post_effects = GLES3::PostEffects::get_singleton();

	Ref<RenderSceneBuffersGLES3> rb = p_render_data->render_buffers;
	ERR_FAIL_COND(rb.is_null());

	RID render_target = rb->get_render_target();
	Size2i internal_size = rb->get_internal_size();
	Size2i target_size = rb->get_target_size();
	uint32_t view_count = rb->get_view_count();

	// bool msaa2d_needs_resolve = texture_storage->render_target_get_msaa(render_target) != RSE::VIEWPORT_MSAA_DISABLED && !GLES3::Config::get_singleton()->rt_msaa_supported;
	bool msaa3d_needs_resolve = rb->get_msaa_needs_resolve();
	GLuint fbo_msaa_3d = rb->get_msaa3d_fbo();
	GLuint fbo_int = rb->get_internal_fbo();
	GLuint fbo_rt = texture_storage->render_target_get_fbo(render_target); // TODO if MSAA 2D is enabled and we're not using rt_msaa, get 2D render target here.

	// Check if we have glow enabled and if so, check if our buffers were allocated
	bool glow_enabled = false;
	float glow_intensity = 1.0;
	float glow_bloom = 0.0;
	float glow_hdr_bleed_threshold = 1.0;
	float glow_hdr_bleed_scale = 2.0;
	float glow_hdr_luminance_cap = 12.0;
	float glow_strength = 1.0;
	Vector<float> glow_levels;
	GLES3::PostEffects::GlowSettings glow_settings;
	float glow_white = 1.0;
	if (p_render_data->environment.is_valid()) {
		glow_enabled = environment_get_glow_enabled(p_render_data->environment);
		glow_intensity = environment_get_glow_intensity(p_render_data->environment);
		glow_bloom = environment_get_glow_bloom(p_render_data->environment);
		glow_hdr_bleed_threshold = environment_get_glow_hdr_bleed_threshold(p_render_data->environment);
		glow_hdr_bleed_scale = environment_get_glow_hdr_bleed_scale(p_render_data->environment);
		glow_hdr_luminance_cap = environment_get_glow_hdr_luminance_cap(p_render_data->environment);
		glow_strength = environment_get_glow_strength(p_render_data->environment);
		glow_levels = environment_get_glow_levels(p_render_data->environment);
		glow_settings.blend_mode = environment_get_glow_blend_mode(p_render_data->environment);
		glow_settings.intensity = glow_settings.blend_mode == RSE::ENV_GLOW_BLEND_MODE_MIX ? environment_get_glow_mix(p_render_data->environment) : glow_intensity;
		glow_white = environment_get_white(p_render_data->environment, false, 1.0f);
	}

	if (glow_enabled) {
		rb->check_glow_buffers();

		RID glow_map = environment_get_glow_map(p_render_data->environment);
		float glow_map_strength = environment_get_glow_map_strength(p_render_data->environment);
		GLES3::Texture *map = glow_map.is_valid() && glow_map_strength > 0.001f ? texture_storage->get_texture(glow_map) : nullptr;
		if (map != nullptr && map->target == GL_TEXTURE_2D) {
			// Stretched over the screen with linear filtering, as the other renderers sample it.
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, map->tex_id);
			map->gl_set_filter(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR);
			map->gl_set_repeat(RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
			glBindTexture(GL_TEXTURE_2D, 0);
			glow_settings.map = map->tex_id;
			glow_settings.map_strength = glow_map_strength;
		}
	} else {
		rb->clear_glow_buffers();
	}

	uint64_t bcs_spec_constants = 0;
	if (p_render_data->environment.is_valid()) {
		bool use_bcs = environment_get_adjustments_enabled(p_render_data->environment);
		RID color_correction_texture = environment_get_color_correction(p_render_data->environment);
		if (use_bcs) {
			bcs_spec_constants |= PostShaderGLES3::USE_BCS;

			if (color_correction_texture.is_valid()) {
				bcs_spec_constants |= PostShaderGLES3::USE_COLOR_CORRECTION;

				bool use_1d_lut = environment_get_use_1d_color_correction(p_render_data->environment);
				GLenum texture_target = GL_TEXTURE_3D;
				if (use_1d_lut) {
					bcs_spec_constants |= PostShaderGLES3::USE_1D_LUT;
					texture_target = GL_TEXTURE_2D;
				}

				glActiveTexture(GL_TEXTURE2);
				glBindTexture(texture_target, texture_storage->texture_get_texid(color_correction_texture));
				glTexParameteri(texture_target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTexParameteri(texture_target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(texture_target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glTexParameteri(texture_target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
				glTexParameteri(texture_target, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
			}
		}
	}

	// Anti-aliasing and debanding (viewport settings), and whether the source still needs the Environment applied.
	if (p_render_data->render_buffers->get_use_fxaa()) {
		bcs_spec_constants |= PostShaderGLES3::USE_FXAA;
	}
	if (p_render_data->render_buffers->get_use_debanding()) {
		bcs_spec_constants |= PostShaderGLES3::USE_DEBANDING;
	}
	if (p_render_data->render_buffers->is_source_finished()) {
		bcs_spec_constants |= PostShaderGLES3::SOURCE_FINISHED;
	}
	if (rb->is_scene_linear()) {
		bcs_spec_constants |= PostShaderGLES3::SOURCE_LINEAR;
	}

	// The Environment's scene grade, before the tone curve (render_scene() forced this pass for it).
	if (p_render_data->environment.is_valid() && get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED && environment_is_scene_grading_active(p_render_data->environment)) {
		bcs_spec_constants |= PostShaderGLES3::USE_SCENE_GRADING;
	}

	// The Environment's color grading, before the color correction LUT (render_scene() forced this pass for it).
	if (p_render_data->environment.is_valid() && get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED) {
		const GLuint color_grading_lut = _get_color_grading_lut(p_render_data->environment);
		if (color_grading_lut != 0) {
			bcs_spec_constants |= PostShaderGLES3::USE_COLOR_GRADING;
			glActiveTexture(GL_TEXTURE5);
			glBindTexture(GL_TEXTURE_3D, color_grading_lut);
		}
	}

	// The camera LUT (render_scene() forced this pass for it). Debug draw modes and reflection probes do not get here
	// with one: render_scene() leaves it out of the Tonemap UBO for them.
	const GLuint camera_lut_texture = get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED ? _get_camera_lut_texture(p_render_data->camera_attributes) : 0;
	if (camera_lut_texture != 0) {
		bcs_spec_constants |= PostShaderGLES3::USE_CAMERA_LUT;
		glActiveTexture(GL_TEXTURE4);
		glBindTexture(GL_TEXTURE_3D, camera_lut_texture);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	}

	// The CameraEffects buffer (lens optics), for the pass that reads internal_size and writes target_size.
	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED && RSG::camera_attributes->camera_attributes_uses_effects_buffer(p_render_data->camera_attributes)) {
		CameraEffectsContext camera_effects_context;
		camera_effects_context.source_size = internal_size;
		camera_effects_context.output_size = target_size;
		camera_effects_context.frame = RSG::rasterizer->get_frame_number();
		// Panini projection: the camera's field of view, for a single perspective view only.
		if (!p_render_data->cam_orthogonal && p_render_data->view_count == 1) {
			camera_effects_context.projection_tan_half = Vector2(1.0 / p_render_data->cam_projection.columns[0][0], 1.0 / p_render_data->cam_projection.columns[1][1]);
		}
		CameraEffectsUBO camera_effects_ubo;
		if (RSG::camera_attributes->camera_attributes_fill_effects_buffer(p_render_data->camera_attributes, camera_effects_context, camera_effects_ubo)) {
			if (scene_state.camera_effects_buffer == 0) {
				glGenBuffers(1, &scene_state.camera_effects_buffer);
				glBindBufferBase(GL_UNIFORM_BUFFER, CAMERA_EFFECTS_UNIFORM_LOCATION, scene_state.camera_effects_buffer);
				GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, scene_state.camera_effects_buffer, sizeof(CameraEffectsUBO), &camera_effects_ubo, GL_STREAM_DRAW, "CameraEffects UBO");
			} else {
				glBindBufferBase(GL_UNIFORM_BUFFER, CAMERA_EFFECTS_UNIFORM_LOCATION, scene_state.camera_effects_buffer);
				glBufferData(GL_UNIFORM_BUFFER, sizeof(CameraEffectsUBO), &camera_effects_ubo, GL_STREAM_DRAW);
			}
			glBindBuffer(GL_UNIFORM_BUFFER, 0);
			bcs_spec_constants |= PostShaderGLES3::USE_CAMERA_EFFECTS;
		}
	}

	// Who reads depth after the 3D passes: light shafts from the internal buffer, and XR from the render target
	// when it provides the depth texture. Nobody else, so it is neither resolved nor copied otherwise.
	const bool rt_depth_read = texture_storage->render_target_get_override_depth(render_target).is_valid();
	bool shafts_enabled = false;
	if (view_count == 1 && p_render_data->environment.is_valid()) {
		const RendererEnvironmentStorage::LightShafts shafts = environment_get_light_shafts(p_render_data->environment);
		shafts_enabled = shafts.enabled && shafts.intensity > 0.0f;
	}
	if (!shafts_enabled) {
		rb->light_shafts_buffers.unref(); // Here: with every effect off, no internal buffer and so no shafts pass.
	}
	const bool use_dof = p_render_data->use_dof;
	if (!use_dof) {
		rb->dof_buffers.unref();
	}
	const bool use_auto_exposure = p_render_data->use_auto_exposure;
	if (!use_auto_exposure) {
		rb->auto_exposure_buffers.free();
	}
	glow->set_auto_exposure(0, 1.0); // _render_auto_exposure() sets it for this viewport.
	const bool internal_depth_read = rt_depth_read || shafts_enabled || use_dof;
	const bool resolve_depth = fbo_int != 0 ? internal_depth_read : rt_depth_read;

	// A tile-based GPU stores the depth of a pass when it ends. Say now, while the 3D pass is still the last one, that
	// nobody reads it, unless someone was just found above. The same framebuffer may get 2D drawn into it afterwards.
	const GLuint fbo_3d = fbo_msaa_3d != 0 ? fbo_msaa_3d : (fbo_int != 0 ? fbo_int : fbo_rt);
	if (!resolve_depth && fbo_3d != GLES3::TextureStorage::system_fbo) {
		glBindFramebuffer(GL_FRAMEBUFFER, fbo_3d);
		RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT);
	}

	if (view_count == 1) {
		// Resolve if needed.
		if (fbo_msaa_3d != 0 && msaa3d_needs_resolve) {
			// We can use blit to copy things over
			glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_msaa_3d);

			if (fbo_int != 0) {
				// We can't combine resolve and scaling, so resolve into our internal buffer
				glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_int);
			} else {
				glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_rt);
			}
			if (fbo_int != 0 || fbo_rt != GLES3::TextureStorage::system_fbo) {
				// The blit writes every pixel, so there is nothing to load first.
				RasterizerUtilGLES3::invalidate_framebuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0);
			}
			glBlitFramebuffer(0, 0, internal_size.x, internal_size.y, 0, 0, internal_size.x, internal_size.y, GL_COLOR_BUFFER_BIT | (resolve_depth ? GL_DEPTH_BUFFER_BIT : 0), GL_NEAREST);
			// The multisample buffers have been read for the last time.
			RasterizerUtilGLES3::invalidate_framebuffer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, resolve_depth ? GL_DEPTH_STENCIL_ATTACHMENT : 0);
		}

		// Rendered to intermediate buffer, must copy to our render target
		if (fbo_int != 0) {
			// Apply glow/bloom if requested? then populate our glow buffers
			GLuint color = fbo_int != 0 ? rb->get_internal_color() : texture_storage->render_target_get_color(render_target);

			// For the light shafts.
			GLuint depth_buffer = fbo_int != 0 ? rb->get_internal_depth() : texture_storage->render_target_get_depth(render_target);

			// First of the effects: glow and light shafts see the frame as the lens formed it.
			if (use_dof) {
				_render_dof(p_render_data, color, depth_buffer, 0);
			}

			// Meters the frame as the lens formed it, and before the glow, which is made from the exposed frame.
			if (use_auto_exposure) {
				_render_auto_exposure(p_render_data, color);
			}

			const GLES3::Glow::Level *glow_buffers = nullptr;
			if (glow_enabled) {
				glow_buffers = rb->get_glow_buffers();

				glow->set_luminance_multiplier(p_render_data->luminance_multiplier);
				glow->set_source_linear(rb->is_scene_linear());

				glow->set_intensity(glow_intensity);
				glow->set_glow_bloom(glow_bloom);
				glow->set_glow_hdr_bleed_threshold(glow_hdr_bleed_threshold);
				glow->set_glow_hdr_bleed_scale(glow_hdr_bleed_scale);
				glow->set_glow_hdr_luminance_cap(glow_hdr_luminance_cap);
				glow->set_glow_strength(glow_strength);
				glow->set_glow_levels(glow_levels);

				glow_settings.glow = glow->process_glow(color, internal_size, glow_buffers);
			}

			_render_light_shafts(p_render_data, color, depth_buffer);

			// Copy color buffer
			Point2i screen_origin;
			const bool upright = texture_storage->render_target_get_screen_upright(render_target, screen_origin);
			post_effects->post_copy(fbo_rt, target_size, color,
					internal_size, p_render_data->luminance_multiplier, glow_enabled ? &glow_settings : nullptr,
					glow_white, 0, false, bcs_spec_constants, p_render_data->render_buffers->scaling_3d_mode != RSE::VIEWPORT_SCALING_3D_MODE_NEAREST, rb->get_upscale_sharpness(),
					screen_origin, upright);

			if (rt_depth_read) {
				// Copy depth buffer
				glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_int);
				glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_rt);
				glBlitFramebuffer(0, 0, internal_size.x, internal_size.y, 0, 0, target_size.x, target_size.y, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
			}
		}

		glBindFramebuffer(GL_FRAMEBUFFER, fbo_rt);
	} else if ((fbo_msaa_3d != 0 && msaa3d_needs_resolve) || (fbo_int != 0)) {
		// TODO investigate if it's smarter to cache these FBOs
		GLuint fbos[3]; // read, write and post
		glGenFramebuffers(3, fbos);

		// Resolve if needed.
		if (fbo_msaa_3d != 0 && msaa3d_needs_resolve) {
			GLuint read_color = rb->get_msaa3d_color();
			GLuint read_depth = rb->get_msaa3d_depth();
			GLuint write_color = 0;
			GLuint write_depth = 0;

			if (fbo_int != 0) {
				write_color = rb->get_internal_color();
				write_depth = rb->get_internal_depth();
			} else {
				write_color = texture_storage->render_target_get_color(render_target);
				write_depth = texture_storage->render_target_get_depth(render_target);
			}

			glBindFramebuffer(GL_READ_FRAMEBUFFER, fbos[0]);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbos[1]);

			for (uint32_t v = 0; v < view_count; v++) {
				glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, read_color, 0, v);
				glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, write_color, 0, v);
				if (resolve_depth) {
					glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, read_depth, 0, v);
					glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, write_depth, 0, v);
				}
				glBlitFramebuffer(0, 0, internal_size.x, internal_size.y, 0, 0, internal_size.x, internal_size.y, GL_COLOR_BUFFER_BIT | (resolve_depth ? GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT : 0), GL_NEAREST);
				RasterizerUtilGLES3::invalidate_framebuffer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, resolve_depth ? GL_DEPTH_STENCIL_ATTACHMENT : 0);
			}
		}

		// Rendered to intermediate buffer, must copy to our render target
		if (fbo_int != 0) {
			// Apply glow/bloom if requested? then populate our glow buffers
			const GLES3::Glow::Level *glow_buffers = nullptr;
			GLuint source_color = fbo_int != 0 ? rb->get_internal_color() : texture_storage->render_target_get_color(render_target);

			GLuint read_depth = rb->get_internal_depth();

			if (glow_enabled) {
				glow_buffers = rb->get_glow_buffers();

				glow->set_luminance_multiplier(p_render_data->luminance_multiplier);
				glow->set_source_linear(rb->is_scene_linear());

				glow->set_intensity(glow_intensity);
				glow->set_glow_bloom(glow_bloom);
				glow->set_glow_hdr_bleed_threshold(glow_hdr_bleed_threshold);
				glow->set_glow_hdr_bleed_scale(glow_hdr_bleed_scale);
				glow->set_glow_hdr_luminance_cap(glow_hdr_luminance_cap);
				glow->set_glow_strength(glow_strength);
				glow->set_glow_levels(glow_levels);
			}

			GLuint write_color = texture_storage->render_target_get_color(render_target);

			for (uint32_t v = 0; v < view_count; v++) {
				if (use_dof) {
					_render_dof(p_render_data, source_color, read_depth, v);
				}
				if (use_auto_exposure) {
					// The first eye meters for both, as in Forward+.
					if (v == 0) {
						_render_auto_exposure(p_render_data, source_color);
					} else {
						post_effects->set_auto_exposure(rb->auto_exposure_buffers.valid ? rb->auto_exposure_buffers.history[rb->auto_exposure_buffers.current] : 0, RSG::camera_attributes->camera_attributes_get_auto_exposure_scale(p_render_data->camera_attributes));
					}
				}
				if (glow_enabled) {
					glow_settings.glow = glow->process_glow(source_color, internal_size, glow_buffers, v, true);
				}

				glBindFramebuffer(GL_FRAMEBUFFER, fbos[2]);
				glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, write_color, 0, v);
				post_effects->post_copy(fbos[2], target_size, source_color,
						internal_size, p_render_data->luminance_multiplier, glow_enabled ? &glow_settings : nullptr,
						glow_white, v, true, bcs_spec_constants, p_render_data->render_buffers->scaling_3d_mode != RSE::VIEWPORT_SCALING_3D_MODE_NEAREST, rb->get_upscale_sharpness());
			}

			// Copy depth
			GLuint write_depth = texture_storage->render_target_get_depth(render_target);

			glBindFramebuffer(GL_READ_FRAMEBUFFER, fbos[0]);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbos[1]);

			for (uint32_t v = 0; v < view_count && rt_depth_read; v++) {
				glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, read_depth, 0, v);
				glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, write_depth, 0, v);

				glBlitFramebuffer(0, 0, internal_size.x, internal_size.y, 0, 0, target_size.x, target_size.y, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
			}
		}

		glBindFramebuffer(GL_FRAMEBUFFER, fbo_rt);
		glDeleteFramebuffers(3, fbos);
	}

	glActiveTexture(GL_TEXTURE2);
	glBindTexture(GL_TEXTURE_2D, 0);
}

template <PassMode p_pass_mode>
void RasterizerSceneGLES3::_get_surface_pass_data(const GeometryInstanceSurface *p_surf, GLES3::SceneShaderData *&r_shader, GLES3::SceneMaterialData *&r_material_data, void *&r_mesh_surface) const {
	if constexpr (p_pass_mode == PASS_MODE_SHADOW) {
		r_shader = p_surf->shader_shadow;
		r_material_data = p_surf->material_shadow;
		r_mesh_surface = p_surf->surface_shadow;
	} else {
		if (unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW)) {
			r_material_data = overdraw_material_data_ptr;
			r_shader = r_material_data->shader_data;
		} else if (unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_LIGHTING)) {
			r_material_data = default_material_data_ptr;
			r_shader = r_material_data->shader_data;
		} else if (unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_PSSM_SPLITS)) {
			r_material_data = shadow_splits_material_data_ptr;
			r_shader = r_material_data->shader_data;
		} else {
			r_shader = p_surf->shader;
			r_material_data = p_surf->material;
		}
		r_mesh_surface = p_surf->surface;
	}
}

// Whether a surface may be drawn together with others at all.
template <PassMode p_pass_mode>
bool RasterizerSceneGLES3::_can_start_draw_run(const GeometryInstanceSurface *p_surf, const RenderDataGLES3 *p_render_data) const {
	const GeometryInstanceGLES3 *inst = p_surf->owner;
	// MultiMesh and particles are instanced already, and skinned or blended meshes have their own vertex buffers.
	if (inst->instance_count >= 0 || inst->mesh_instance.is_valid()) {
		return false;
	}

	GLES3::SceneShaderData *shader;
	GLES3::SceneMaterialData *material_data;
	void *mesh_surface;
	_get_surface_pass_data<p_pass_mode>(p_surf, shader, material_data, mesh_surface);
	if (!mesh_surface || shader->uses_per_draw_builtins) {
		return false;
	}

	if constexpr (p_pass_mode != PASS_MODE_SHADOW) {
		// The depth pre-pass and the color pass must merge the same surfaces, so their depths are computed the same way.
		// A surface drawn in the pre-pass and again in the transparent pass is left alone for the same reason.
		if (shader->uses_depth_prepass_alpha || inst->uses_lightmap || inst->lightmap_sh) {
			return false;
		}
		if constexpr (p_pass_mode != PASS_MODE_COLOR_TRANSPARENT) {
			if (!(p_surf->flags & GeometryInstanceSurface::FLAG_PASS_OPAQUE)) {
				return false;
			}
		} else {
			// Additive light passes blend in turn with each surface's base pass.
			if (inst->light_passes.size() + p_render_data->directional_shadow_count > 0) {
				return false;
			}
		}
	}
	return true;
}

// Reorders the depth pre-pass near to far. The list comes sorted for the color pass and its runs are found in that order:
// a run is moved as a whole, so both passes draw the same surfaces instanced and arrive at the same depth.
void RasterizerSceneGLES3::_order_near_to_far(RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element) {
	depth_order.clear();
	uint32_t next_run = 0;
	for (uint32_t i = p_from_element; i < p_to_element;) {
		DepthOrderUnit unit;
		unit.first = i;
		float depth = p_params->elements[i]->owner->depth;
		if (next_run < draw_runs.size() && draw_runs[next_run].first == i) {
			unit.run = next_run;
			unit.count = draw_runs[next_run++].count;
			for (uint32_t j = i + 1; j < i + unit.count; j++) {
				depth = MIN(depth, p_params->elements[j]->owner->depth);
			}
		}
		// Quarter octaves of distance: within one, the list's order stays, and its state changes stay few.
		unit.key = depth > 0.001f ? uint32_t(CLAMP(int(Math::log(depth) * float(4.0 / Math::LN2)) + 64, 1, 255)) : 0;
		depth_order.push_back(unit);
		i += unit.count;
	}

	struct UnitSort {
		_FORCE_INLINE_ bool operator()(const DepthOrderUnit &p_a, const DepthOrderUnit &p_b) const {
			return p_a.key == p_b.key ? p_a.first < p_b.first : p_a.key < p_b.key;
		}
	};
	SortArray<DepthOrderUnit, UnitSort> sorter;
	sorter.sort(depth_order.ptr(), depth_order.size());

	depth_elements.resize(p_to_element);
	depth_runs.clear();
	uint32_t at = p_from_element;
	for (const DepthOrderUnit &unit : depth_order) {
		if (unit.run >= 0) {
			DrawRun run = draw_runs[unit.run];
			run.first = at;
			depth_runs.push_back(run);
		}
		for (uint32_t j = 0; j < unit.count; j++) {
			depth_elements[at++] = p_params->elements[unit.first + j];
		}
	}
	draw_runs = depth_runs;
	p_params->elements = depth_elements.ptr();
}

// The shader whose program the depth pre-pass draws a surface with that has FLAG_USES_SHARED_DEPTH_MATERIAL: the default
// material's, one for all of them.
_FORCE_INLINE_ const GLES3::SceneShaderData *RasterizerSceneGLES3::_get_depth_shader(const GeometryInstanceSurface *p_surf, const GLES3::SceneShaderData *p_shader) const {
	// The debug views that replace every material replace it in this pass as well.
	return p_shader == p_surf->shader ? p_surf->shader_shadow : p_shader;
}

template <typename T>
static bool _local_vectors_equal(const LocalVector<T> &p_a, const LocalVector<T> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_a.size(); i++) {
		if (p_a[i] != p_b[i]) {
			return false;
		}
	}
	return true;
}

// Whether two surfaces, each of which passed _can_start_draw_run(), differ only in their transforms.
// Everything the draw loop takes from the first one's instance has to be compared here.
template <PassMode p_pass_mode>
bool RasterizerSceneGLES3::_is_same_draw_run(const GeometryInstanceSurface *p_first, const GeometryInstanceSurface *p_next) const {
	GLES3::SceneShaderData *shader_a;
	GLES3::SceneShaderData *shader_b;
	GLES3::SceneMaterialData *material_a;
	GLES3::SceneMaterialData *material_b;
	void *surface_a;
	void *surface_b;
	_get_surface_pass_data<p_pass_mode>(p_first, shader_a, material_a, surface_a);
	_get_surface_pass_data<p_pass_mode>(p_next, shader_b, material_b, surface_b);

	const GeometryInstanceGLES3 *a = p_first->owner;
	const GeometryInstanceGLES3 *b = p_next->owner;

	if (surface_a != surface_b || material_a != material_b || shader_a != shader_b ||
			p_first->primitive != p_next->primitive || p_first->lod_index != p_next->lod_index ||
			((p_first->flags ^ p_next->flags) & GeometryInstanceSurface::FLAG_USES_DOUBLE_SIDED_SHADOWS) ||
			a->mirror != b->mirror || a->flags_cache != b->flags_cache || a->shader_uniforms_offset != b->shader_uniforms_offset) {
		return false;
	}

	// Surfaces that share the shadow material may still differ in how their own materials are culled.
	if constexpr (p_pass_mode == PASS_MODE_SHADOW) {
		if (p_first->shader->cull_mode != p_next->shader->cull_mode) {
			return false;
		}
	}

	if constexpr (p_pass_mode != PASS_MODE_SHADOW) {
		if (a->layer_mask != b->layer_mask || a->decals_count != b->decals_count ||
				!_local_vectors_equal(a->omni_light_gl_cache, b->omni_light_gl_cache) ||
				!_local_vectors_equal(a->spot_light_gl_cache, b->spot_light_gl_cache) ||
				!_local_vectors_equal(a->area_light_gl_cache, b->area_light_gl_cache) ||
				!_local_vectors_equal(a->reflection_probe_rid_cache, b->reflection_probe_rid_cache) ||
				a->light_passes.size() != b->light_passes.size()) {
			return false;
		}
		for (uint32_t i = 0; i < a->decals_count; i++) {
			if (a->decals[i] != b->decals[i]) {
				return false;
			}
		}
		for (uint32_t i = 0; i < a->light_passes.size(); i++) {
			const GeometryInstanceGLES3::LightPass &pass_a = a->light_passes[i];
			const GeometryInstanceGLES3::LightPass &pass_b = b->light_passes[i];
			if (pass_a.light_instance_rid != pass_b.light_instance_rid || pass_a.light_id != pass_b.light_id || pass_a.shadow_id != pass_b.shadow_id || pass_a.is_omni != pass_b.is_omni) {
				return false;
			}
		}
	}
	return true;
}

// Fills draw_runs with the runs among these elements.
template <PassMode p_pass_mode>
void RasterizerSceneGLES3::_find_draw_runs(GeometryInstanceSurface *const *p_elements, const RenderDataGLES3 *p_render_data, uint32_t p_from_element, uint32_t p_to_element) {
	draw_runs.clear();
	uint32_t i = p_from_element;
	while (i < p_to_element) {
		const GeometryInstanceSurface *first = p_elements[i];
		uint32_t end = i + 1;
		// The mesh surface is compared first: it is all that a scene with nothing to merge has to pay for.
		if (end < p_to_element && p_elements[end]->surface == first->surface && _can_start_draw_run<p_pass_mode>(first, p_render_data)) {
			while (end < p_to_element && p_elements[end]->surface == first->surface && _can_start_draw_run<p_pass_mode>(p_elements[end], p_render_data) && _is_same_draw_run<p_pass_mode>(first, p_elements[end])) {
				end++;
			}
		}

		if (end - i >= DRAW_RUN_MIN_ELEMENTS) {
			DrawRun run;
			run.first = i;
			run.count = end - i;
			draw_runs.push_back(run);
		}
		i = end;
	}
}

// Finds the runs of the elements about to be drawn, unless _collect_shadow_multi_draws() has, and uploads their
// transforms in one buffer.
template <PassMode p_pass_mode>
void RasterizerSceneGLES3::_build_draw_runs(const RenderListParameters *p_params, const RenderDataGLES3 *p_render_data, uint32_t p_from_element, uint32_t p_to_element) {
	const bool found = draw_runs_found;
	draw_runs_found = false;
	draw_run_transforms.clear();
	draw_run_candidates.clear();
	draw_run_candidates.resize_initialized(p_to_element - p_from_element);

	if constexpr (p_pass_mode == PASS_MODE_MOTION_VECTORS || p_pass_mode == PASS_MODE_MATERIAL) {
		draw_runs.clear(); // Motion vectors need each instance's previous transform.
	} else {
		// Not by the lights: those move. By the color pass's material in every pass, so that the depth pre-pass picks the
		// same elements as the color pass.
		for (uint32_t j = p_from_element + 1; _chooses_variants_per_view() && j < p_to_element; j++) {
			const GeometryInstanceSurface *a = p_params->elements[j - 1];
			const GeometryInstanceSurface *b = p_params->elements[j];
			if (a->surface == b->surface && a->material == b->material && a->shader == b->shader && _can_start_draw_run<p_pass_mode>(a, p_render_data) && _can_start_draw_run<p_pass_mode>(b, p_render_data)) {
				draw_run_candidates[j - 1 - p_from_element] = true;
				draw_run_candidates[j - p_from_element] = true;
			}
		}

		if (!found) {
			_find_draw_runs<p_pass_mode>(p_params->elements, p_render_data, p_from_element, p_to_element);
		}

		for (DrawRun &run : draw_runs) {
			run.transform_offset = draw_run_transforms.size();
			draw_run_transforms.resize(run.transform_offset + run.count * DRAW_RUN_TRANSFORM_FLOATS);
			float *w = draw_run_transforms.ptr() + run.transform_offset;
			for (uint32_t j = run.first; j < run.first + run.count; j++) {
				const GeometryInstanceGLES3 *inst = p_params->elements[j]->owner;
				const Transform3D xform = inst->store_transform_cache ? inst->transform : Transform3D();
				for (int row = 0; row < 3; row++) {
					*w++ = xform.basis.rows[row].x;
					*w++ = xform.basis.rows[row].y;
					*w++ = xform.basis.rows[row].z;
					*w++ = xform.origin[row];
				}
			}
		}

		if (!draw_runs.is_empty()) {
			if (draw_run_buffer == 0) {
				glGenBuffers(1, &draw_run_buffer);
			}
			glBindBuffer(GL_ARRAY_BUFFER, draw_run_buffer);
			glBufferData(GL_ARRAY_BUFFER, draw_run_transforms.size() * sizeof(float), draw_run_transforms.ptr(), GL_STREAM_DRAW);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
		}
	}
}

static _FORCE_INLINE_ uint32_t _float_bits(float p_value) {
	uint32_t bits;
	memcpy(&bits, &p_value, sizeof(uint32_t));
	return bits;
}

uint64_t RasterizerSceneGLES3::_get_sun_shadow_specialization(uint32_t p_shadow_id) const {
	uint64_t spec_constants = 0;
	const DirectionalShadowData &sun = scene_state.directional_shadows[p_shadow_id];
	if (sun.shadow_split_offsets[0] == sun.shadow_split_offsets[1]) {
		// Orthogonal, do nothing.
	} else if (sun.shadow_split_offsets[1] == sun.shadow_split_offsets[2]) {
		spec_constants |= SceneShaderGLES3::LIGHT_USE_PSSM2;
	} else {
		spec_constants |= SceneShaderGLES3::LIGHT_USE_PSSM4;
	}

	if (sun.blend_splits) {
		spec_constants |= SceneShaderGLES3::LIGHT_USE_PSSM_BLEND;
	}

	if (scene_state.directional_shadow_quality >= RSE::SHADOW_QUALITY_SOFT_MEDIUM) {
		spec_constants |= SceneShaderGLES3::SUN_SHADOW_PCF_9;
	} else if (scene_state.directional_shadow_quality >= RSE::SHADOW_QUALITY_SOFT_VERY_LOW) {
		spec_constants |= SceneShaderGLES3::SUN_SHADOW_PCF_4;
	}
	return spec_constants;
}

void RasterizerSceneGLES3::_plan_base_pass_shadows(const GeometryInstanceGLES3 *inst, const GLES3::SceneShaderData *p_shader, int32_t p_light_passes, const RenderDataGLES3 *p_render_data, BasePassShadows &r_plan) const {
	r_plan = BasePassShadows();
	const GLES3::Config *config = GLES3::Config::get_singleton();
	// A vertex lit material takes one light's vertex lighting per pass. A shadow to opacity one wants all its lights here:
	// its alpha is the least any of them leaves, which a later pass cannot take out of what this one has blended.
	if (p_shader->unshaded || p_shader->uses_vertex_lighting || config->force_vertex_shading || get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_UNSHADED) {
		return;
	}

	if (p_render_data->directional_shadow_count > 0) {
		const DirectionalLightData &sun = scene_state.directional_lights[MAX_DIRECTIONAL_LIGHTS - 1];
		r_plan.sun = (sun.mask & inst->layer_mask) && !(inst->uses_lightmap && sun.bake_mode == RSE::LIGHT_BAKE_STATIC);
	}

	if (p_light_passes == 0) {
		return;
	}

	// A positional shadow map is a texture of its own, so each needs a texture unit that neither the material nor the rest
	// of the program samples. Units are counted down from the
	// end where the renderer keeps its own textures (Config::renderer_texture_unit_end), above the materials' units.
	int material_units = 0;
	for (const ShaderCompiler::GeneratedCode::Texture &texture : p_shader->texture_uniforms) {
		material_units += MAX(1, texture.array_size);
	}
	const int last = config->renderer_texture_unit_end;
	// Offsets from the end of the units. 1 and 2 are the global uniforms and the radiance map, 6 and 7 the screen and depth.
	uint64_t used = (1 << 1) | (1 << 2);
	if (p_shader->uses_screen_texture || p_shader->uses_depth_texture) {
		used |= (1 << 6) | (1 << 7);
	}
	// The occlusion texture's unit stays set aside once it has been on: with it off again, a USE_SSAO program stands in
	// until the other is compiled (_color_fallback()), and its 2D sampler there cannot share the unit with a cube map.
	if (scene_state.ssao_was_used) {
		used |= 1 << 7;
	}
	if (p_render_data->directional_shadow_count > 0) {
		used |= 1 << 3; // The sun's shadow.
	}
	if (inst->uses_lightmap) {
		used |= (1 << 4) | (1 << 5);
	}
	// What of probes, area lights and decals the program samples: see _get_color_specialization().
	const bool per_view = _chooses_variants_per_view();
	const uint32_t view_probes = per_view && !p_render_data->reflection_probe.is_valid() ? p_render_data->reflection_probes->size() : 0;
	const int probe_textures = MIN(MAX(view_probes, uint32_t(inst->reflection_probe_rid_cache.size())), 2u);
	const bool samples_area = per_view ? p_render_data->area_light_count > 0 : !inst->area_light_gl_cache.is_empty();
	const bool samples_decals = per_view ? GLES3::TextureStorage::get_singleton()->get_visible_decal_count() > 0 : inst->decals_count > 0;
	if (probe_textures > 0) {
		used |= (1 << 8) | (1 << 9);
	}
	// The area light tables' units stay set aside once there has been one, as with ambient occlusion: a program that
	// reads them stands in for one that does not, and two sampler types on a unit fail the draw.
	if (scene_state.area_lights_were_used) {
		used |= (1 << 10) | (1 << 11);
	}
	// The volumetric fog atlas, as with ambient occlusion.
	if (scene_state.volumetric_fog_was_used) {
		used |= 1 << 13;
	}
	// The decal atlas holds the light projectors too. With the last one gone, a program that reads it can still stand in.
	if (samples_decals || scene_state.light_projectors_were_used) {
		used |= 1 << 12;
	}

	// A stage also has a limit on how many textures it samples: the shadow maps get what this object's program leaves of
	// it. (`used` above holds more: units other programs, which may stand in for this one, keep to themselves.)
	int units_left = config->texture_sample_budget - p_shader->sampled_units;
	const Sky *sky = p_render_data->environment.is_valid() ? sky_owner.get_or_null(environment_get_sky(p_render_data->environment)) : nullptr;
	units_left -= sky && sky->radiance != 0 ? 1 : 0;
	units_left -= scene_state.color_pass_specialization & SceneShaderGLES3::USE_SSAO ? 1 : 0;
	units_left -= scene_state.color_pass_specialization & SceneShaderGLES3::USE_VOLUMETRIC_FOG ? 1 : 0;
	units_left -= inst->uses_lightmap ? 2 : 0;
	units_left -= probe_textures;
	units_left -= samples_area ? 2 : 0;
	units_left -= samples_decals || scene_state.using_light_projectors ? 1 : 0;
	units_left -= p_render_data->directional_shadow_count > 0 ? 1 : 0;

	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
	for (int32_t i = 0; i < p_light_passes && r_plan.omni_count + r_plan.spot_count < BasePassShadows::MAX_LIGHTS; i++) {
		const GeometryInstanceGLES3::LightPass &light = inst->light_passes[i];
		if (!light_storage->light_instance_has_shadow_atlas(light.light_instance_rid, p_render_data->shadow_atlas)) {
			r_plan.positional_end = i + 1; // No shadow map: it has no pass either.
			continue;
		}
		// Cube maps first take the units of the area light tables, the decals and the screen and depth textures, which are
		// 2D textures and stay bound for the whole view. A shadow map which is 2D too must not take their place.
		static const int order[] = { 6, 7, 10, 11, 12, 4, 5, 8, 9, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 3 };
		int offset = 0;
		for (int candidate : order) {
			const bool taken = used & (uint64_t(1) << candidate);
			const bool bound_2d = candidate == 6 || candidate == 7 || (candidate >= 10 && candidate <= 12);
			if (!taken && units_left > 0 && candidate <= last && last - candidate >= material_units && (light.is_omni || !bound_2d)) {
				offset = candidate;
				break;
			}
		}
		if (offset == 0) {
			break; // Out of units: this light and the ones after it keep a pass each.
		}
		used |= uint64_t(1) << offset;
		units_left--;
		if (light.is_omni) {
			r_plan.omni_units[r_plan.omni_count] = last - offset;
			r_plan.omni[r_plan.omni_count++] = i;
		} else {
			r_plan.spot_units[r_plan.spot_count] = last - offset;
			r_plan.spot[r_plan.spot_count++] = i;
		}
		r_plan.positional_end = i + 1;
	}
}

uint64_t RasterizerSceneGLES3::_get_color_specialization(uint64_t p_base, const GeometryInstanceGLES3 *inst, const GLES3::SceneShaderData *shader, int32_t pass, int32_t p_item, int32_t p_light_passes, bool uses_additive_lighting, const BasePassShadows &p_base_shadows, const RenderDataGLES3 *p_render_data) const {
	uint64_t spec_constants = p_base;

	if (pass == 0) {
		spec_constants |= SceneShaderGLES3::BASE_PASS;

		if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_UNSHADED) {
			spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_OMNI;
			spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_SPOT;
			spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_AREA;
			spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_DIRECTIONAL;
			spec_constants |= SceneShaderGLES3::DISABLE_LIGHTMAP;
			spec_constants |= SceneShaderGLES3::DISABLE_REFLECTION_PROBE;
		} else {
			// Per view, lights, probes and decals are chosen by what the view holds, never by what touches this object: an
			// object that nothing touches loops over a count of zero. So a light moving onto an object builds no program.
			// An unshaded material has no lighting code, so it takes one program whatever the view holds.
			const bool per_view = _chooses_variants_per_view();
			const bool unshaded = per_view && shader->unshaded;
			if (unshaded || (per_view ? !scene_state.base_pass_has_omni : inst->omni_light_gl_cache.is_empty())) {
				spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_OMNI;
			}

			if (unshaded || (per_view ? !scene_state.base_pass_has_spot : inst->spot_light_gl_cache.is_empty())) {
				spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_SPOT;
			}

			if (unshaded || (per_view ? p_render_data->area_light_count == 0 : inst->area_light_gl_cache.is_empty())) {
				spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_AREA;
			}

			if (p_render_data->directional_light_count == p_render_data->directional_shadow_count) {
				spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_DIRECTIONAL;
			}

			// No probes while a probe itself is being rendered. An object can use a probe the view culled, hence its own list.
			const uint32_t view_probes = per_view && !p_render_data->reflection_probe.is_valid() ? p_render_data->reflection_probes->size() : 0;
			if (unshaded || (view_probes == 0 && inst->reflection_probe_rid_cache.is_empty())) {
				spec_constants |= SceneShaderGLES3::DISABLE_REFLECTION_PROBE;
			} else if ((view_probes > 1 || inst->reflection_probe_rid_cache.size() > 1) && GLES3::Config::get_singleton()->max_reflection_probes_per_object <= 2) {
				spec_constants |= SceneShaderGLES3::SECOND_REFLECTION_PROBE;
			}

			if (inst->uses_lightmap) {
				spec_constants |= SceneShaderGLES3::USE_LIGHTMAP;

				GLES3::LightmapInstance *li = GLES3::LightStorage::get_singleton()->get_lightmap_instance(inst->lightmap_instance);
				GLES3::Lightmap *lm = GLES3::LightStorage::get_singleton()->get_lightmap(li->lightmap);

				if (lm->uses_spherical_harmonics) {
					spec_constants |= SceneShaderGLES3::USE_SH_LIGHTMAP;
					if (lm->specular_intensity > 0.0f) {
						spec_constants |= SceneShaderGLES3::USE_LIGHTMAP_SPECULAR;
					}
				}

				if (lightmap_bicubic_upscale) {
					spec_constants |= SceneShaderGLES3::LIGHTMAP_BICUBIC_FILTER;
				}
			} else if (inst->lightmap_sh) {
				spec_constants |= SceneShaderGLES3::USE_LIGHTMAP_CAPTURE;
			} else {
				spec_constants |= SceneShaderGLES3::DISABLE_LIGHTMAP;
			}

			if (p_render_data->directional_light_count > 0 && is_environment(p_render_data->environment) && environment_get_fog_sun_scatter(p_render_data->environment) > 0.001) {
				spec_constants |= SceneShaderGLES3::USE_SUN_SCATTER;
			}
		}
	} else {
		// Only base pass uses the radiance map.
		spec_constants &= ~SceneShaderGLES3::USE_RADIANCE_MAP;
		spec_constants &= ~SceneShaderGLES3::USE_FOG_AERIAL_PERSPECTIVE;
		spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_OMNI;
		spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_SPOT;
		spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_AREA;
		spec_constants |= SceneShaderGLES3::DISABLE_LIGHT_DIRECTIONAL;
		spec_constants |= SceneShaderGLES3::DISABLE_REFLECTION_PROBE;

		bool disable_lightmaps = true;

		// Additive directional passes may use shadowmasks, so enable lightmaps for them.
		if (p_item >= p_light_passes && inst->uses_lightmap) {
			GLES3::LightmapInstance *li = GLES3::LightStorage::get_singleton()->get_lightmap_instance(inst->lightmap_instance);
			GLES3::Lightmap *lm = GLES3::LightStorage::get_singleton()->get_lightmap(li->lightmap);

			if (lm->shadowmask_mode != RSE::SHADOWMASK_MODE_NONE) {
				spec_constants |= SceneShaderGLES3::USE_LIGHTMAP;
				disable_lightmaps = false;

				if (lm->uses_spherical_harmonics && lm->specular_intensity > 0.0f) {
					spec_constants |= SceneShaderGLES3::USE_LIGHTMAP_SPECULAR;
				}

				if (lightmap_bicubic_upscale) {
					spec_constants |= SceneShaderGLES3::LIGHTMAP_BICUBIC_FILTER;
				}
			}
		}

		if (disable_lightmaps) {
			spec_constants |= SceneShaderGLES3::DISABLE_LIGHTMAP;
		}
	}

	if (uses_additive_lighting) {
		spec_constants |= SceneShaderGLES3::USE_ADDITIVE_LIGHTING;

		if (p_item < p_light_passes) {
			// Rendering positional lights.
			if (inst->light_passes[p_item].is_omni) {
				spec_constants |= SceneShaderGLES3::ADDITIVE_OMNI;
			} else {
				spec_constants |= SceneShaderGLES3::ADDITIVE_SPOT;
			}

			if (scene_state.positional_shadow_quality >= RSE::SHADOW_QUALITY_SOFT_MEDIUM) {
				spec_constants |= SceneShaderGLES3::SHADOW_MODE_PCF_9;
			} else if (scene_state.positional_shadow_quality >= RSE::SHADOW_QUALITY_SOFT_VERY_LOW) {
				spec_constants |= SceneShaderGLES3::SHADOW_MODE_PCF_4;
			}
		} else {
			// Render directional lights.

			uint32_t shadow_id = MAX_DIRECTIONAL_LIGHTS - 1 - (p_item - p_light_passes);
			if (!(scene_state.directional_lights[shadow_id].mask & inst->layer_mask)) {
				// Disable additive lighting when masks are not overlapping.
				spec_constants &= ~SceneShaderGLES3::USE_ADDITIVE_LIGHTING;
			}
			if (p_item == 0 && inst->uses_lightmap && scene_state.directional_lights[shadow_id].bake_mode == RSE::LIGHT_BAKE_STATIC) {
				// Disable additive lighting with a static light and a lightmap.
				spec_constants &= ~SceneShaderGLES3::USE_ADDITIVE_LIGHTING;
			}
			spec_constants |= _get_sun_shadow_specialization(shadow_id);
		}
	}

	if (pass == 0 && !p_base_shadows.is_empty()) {
		for (uint32_t bit = 0; bit < 4; bit++) {
			if (p_base_shadows.omni_count & (1 << bit)) {
				spec_constants |= uint64_t(SceneShaderGLES3::BASE_OMNI_SHADOWS_1) << bit;
			}
			if (p_base_shadows.spot_count & (1 << bit)) {
				spec_constants |= uint64_t(SceneShaderGLES3::BASE_SPOT_SHADOWS_1) << bit;
			}
		}
		if (p_base_shadows.omni_count + p_base_shadows.spot_count > 0) {
			if (scene_state.positional_shadow_quality >= RSE::SHADOW_QUALITY_SOFT_MEDIUM) {
				spec_constants |= SceneShaderGLES3::SHADOW_MODE_PCF_9;
			} else if (scene_state.positional_shadow_quality >= RSE::SHADOW_QUALITY_SOFT_VERY_LOW) {
				spec_constants |= SceneShaderGLES3::SHADOW_MODE_PCF_4;
			}
		}
		if (p_base_shadows.sun) {
			spec_constants |= SceneShaderGLES3::BASE_SHADOW_SUN;
			spec_constants |= _get_sun_shadow_specialization(MAX_DIRECTIONAL_LIGHTS - 1);
		}
	}

	// Decals apply in all color passes.
	if (_chooses_variants_per_view() ? GLES3::TextureStorage::get_singleton()->get_visible_decal_count() > 0 : inst->decals_count > 0) {
		spec_constants |= SceneShaderGLES3::USE_DECALS;

		if (decals_filter == RSE::DECAL_FILTER_NEAREST_MIPMAPS || decals_filter == RSE::DECAL_FILTER_LINEAR_MIPMAPS || decals_filter == RSE::DECAL_FILTER_NEAREST_MIPMAPS_ANISOTROPIC || decals_filter == RSE::DECAL_FILTER_LINEAR_MIPMAPS_ANISOTROPIC) {
			spec_constants |= SceneShaderGLES3::USE_DECAL_MIPMAPS;
		}
	}

	// A program that lights with no omni or spot light reads neither the projectors nor the extras.
	const uint64_t no_omni_spot = SceneShaderGLES3::DISABLE_LIGHT_OMNI | SceneShaderGLES3::DISABLE_LIGHT_SPOT;
	// The base pass's shadowed lamps are not among those DISABLE_LIGHT_OMNI and DISABLE_LIGHT_SPOT speak of.
	const bool base_lamps = pass == 0 && p_base_shadows.omni_count + p_base_shadows.spot_count > 0;
	if (!base_lamps && !(spec_constants & (SceneShaderGLES3::ADDITIVE_OMNI | SceneShaderGLES3::ADDITIVE_SPOT)) && (spec_constants & no_omni_spot) == no_omni_spot) {
		spec_constants &= ~uint64_t(SceneShaderGLES3::USE_LIGHT_PROJECTOR | SceneShaderGLES3::USE_LIGHT_EXTRAS);
	}

	return spec_constants;
}

// Finished programs that stand in for ones still compiling. They are lit in the same passes and with no more features, so
// what is on screen does not lose a light it had. A later light's pass only differs in fog.
static const ShaderGLES3::Fallback BASE_PASS_FALLBACK = {
	SceneShaderGLES3::BASE_PASS | SceneShaderGLES3::APPLY_TONEMAPPING | SceneShaderGLES3::OUTPUT_LINEAR | SceneShaderGLES3::USE_MULTIVIEW | SceneShaderGLES3::RENDER_MOTION_VECTORS | SceneShaderGLES3::RENDER_MATERIAL | SceneShaderGLES3::USE_LIGHTMAP | SceneShaderGLES3::USE_SH_LIGHTMAP | SceneShaderGLES3::USE_LIGHTMAP_CAPTURE |
			SceneShaderGLES3::USE_ADDITIVE_LIGHTING | SceneShaderGLES3::ADDITIVE_OMNI | SceneShaderGLES3::ADDITIVE_SPOT | SceneShaderGLES3::LIGHT_USE_PSSM2 | SceneShaderGLES3::LIGHT_USE_PSSM4 |
			SceneShaderGLES3::BASE_SHADOW_SUN | SceneShaderGLES3::BASE_OMNI_SHADOWS_1 | SceneShaderGLES3::BASE_OMNI_SHADOWS_2 | SceneShaderGLES3::BASE_OMNI_SHADOWS_4 | SceneShaderGLES3::BASE_OMNI_SHADOWS_8 |
			SceneShaderGLES3::BASE_SPOT_SHADOWS_1 | SceneShaderGLES3::BASE_SPOT_SHADOWS_2 | SceneShaderGLES3::BASE_SPOT_SHADOWS_4 | SceneShaderGLES3::BASE_SPOT_SHADOWS_8,
	// A program with ambient occlusion stands in only for a draw that has it (but see the opaque pass's below).
	SceneShaderGLES3::USE_DECALS | SceneShaderGLES3::USE_DECAL_MIPMAPS | SceneShaderGLES3::SECOND_REFLECTION_PROBE | SceneShaderGLES3::USE_SSAO,
	SceneShaderGLES3::DISABLE_REFLECTION_PROBE,
};
static const ShaderGLES3::Fallback LIGHT_PASS_FALLBACK = {
	~uint64_t(SceneShaderGLES3::DISABLE_FOG | SceneShaderGLES3::USE_DEPTH_FOG | SceneShaderGLES3::USE_SUN_SCATTER),
	0,
	0,
};
// In the opaque pass a program with ambient occlusion also stands in for a draw without it, so that turning it off does not
// wait: the draw binds white for the occlusion and zeroes the affects, which changes nothing in the result. The texture
// shares its unit with the depth texture transparent materials read, and no opaque one does (such a material is drawn in
// the transparent pass), so the transparent pass, which keeps the lists above, is not touched.
static const ShaderGLES3::Fallback OPAQUE_BASE_PASS_FALLBACK = {
	BASE_PASS_FALLBACK.must_match,
	BASE_PASS_FALLBACK.not_added & ~uint64_t(SceneShaderGLES3::USE_SSAO),
	BASE_PASS_FALLBACK.not_removed,
};
static const ShaderGLES3::Fallback OPAQUE_LIGHT_PASS_FALLBACK = {
	LIGHT_PASS_FALLBACK.must_match & ~uint64_t(SceneShaderGLES3::USE_SSAO),
	0,
	0,
};

static const ShaderGLES3::Fallback *_color_fallback(int32_t p_pass, bool p_opaque) {
	if (p_pass == 0) {
		return p_opaque ? &OPAQUE_BASE_PASS_FALLBACK : &BASE_PASS_FALLBACK;
	}
	return p_opaque ? &OPAQUE_LIGHT_PASS_FALLBACK : &LIGHT_PASS_FALLBACK;
}

// The variants which, once drawn with a shader, mean an instance using it may be on screen already. A MultiMesh or particles
// are only ever drawn instanced, so theirs can be left out although the shader is on screen on a plain mesh.
static uint32_t _on_screen_variants(int p_instance_count) {
	return p_instance_count > 0 ? 1u << SceneShaderGLES3::MODE_COLOR_INSTANCING : UINT32_MAX;
}

// Whether every program that lights the instance with its first `p_light_passes` positional lights is there, and the
// plan of its base pass.
bool RasterizerSceneGLES3::_light_programs_ready(const GeometryInstanceGLES3 *inst, const GLES3::SceneShaderData *p_shader, int p_variant_offset, int32_t p_light_passes, const RenderDataGLES3 *p_render_data, bool p_opaque, BasePassShadows &r_plan) const {
	SceneShaderGLES3 &scene_shader = GLES3::MaterialStorage::get_singleton()->shaders.scene_shader;
	_plan_base_pass_shadows(inst, p_shader, p_light_passes, p_render_data, r_plan);
	const bool in_base = !r_plan.is_empty();
	const int32_t items = p_light_passes + p_render_data->directional_shadow_count;
	bool ready = true;
	// Every one is asked for, so that all start at once.
	for (int32_t pass = 0; pass < (in_base ? items + 1 : MAX(1, items)); pass++) {
		const int32_t item = in_base ? pass - 1 : pass;
		if (in_base && pass > 0 && r_plan.covers(item, p_light_passes)) {
			continue;
		}
		const bool additive = !in_base || pass > 0;
		const uint64_t spec = _get_color_specialization(scene_state.color_pass_specialization, inst, p_shader, pass, item, p_light_passes, additive && items > 0, r_plan, p_render_data);
		ready = scene_shader.version_is_ready(p_shader->version, SceneShaderGLES3::MODE_COLOR + p_variant_offset, spec, _color_fallback(pass, p_opaque)) && ready;
	}
	return ready;
}

// How many of the instance's positional lights light it this frame, or -1 to leave the surface out. A shadowed light that
// has just reached something on screen waits for its programs, and the surface is drawn without it (and those after it)
// until they are there. A pass that only has a new fog has a stand-in, so it stays. Something not on screen yet waits for
// all of them, so that it appears whole.
int32_t RasterizerSceneGLES3::_get_light_pass_count(const GeometryInstanceGLES3 *inst, const GLES3::SceneShaderData *p_shader, int p_variant_offset, const RenderDataGLES3 *p_render_data, bool p_opaque, BasePassShadows &r_plan) const {
	const int32_t count = inst->light_passes.size();
	_plan_base_pass_shadows(inst, p_shader, count, p_render_data, r_plan);
	if (!ShaderGLES3::hold_draws || p_shader->unshaded || (r_plan.is_empty() && count + int32_t(p_render_data->directional_shadow_count) < 2)) {
		return count; // At most one pass without a light in the base pass, which its bind looks after.
	}
	if (_light_programs_ready(inst, p_shader, p_variant_offset, count, p_render_data, p_opaque, r_plan)) {
		return count;
	}
	SceneShaderGLES3 &scene_shader = GLES3::MaterialStorage::get_singleton()->shaders.scene_shader;
	if (!scene_shader.version_was_drawn(p_shader->version, _on_screen_variants(inst->instance_count))) {
		return -1;
	}
	for (int32_t fewer = count - 1; fewer > 0; fewer--) {
		if (_light_programs_ready(inst, p_shader, p_variant_offset, fewer, p_render_data, p_opaque, r_plan)) {
			return fewer;
		}
	}
	_plan_base_pass_shadows(inst, p_shader, 0, p_render_data, r_plan);
	return 0;
}

// The depth pre-pass and the opaque colour pass leave the same surfaces out: depth without colour would be a hole.
bool RasterizerSceneGLES3::_can_draw_both_passes(const GeometryInstanceSurface *p_surf, const GLES3::SceneShaderData *p_shader, int p_variant_offset, const RenderDataGLES3 *p_render_data) const {
	SceneShaderGLES3 &scene_shader = GLES3::MaterialStorage::get_singleton()->shaders.scene_shader;
	const GeometryInstanceGLES3 *inst = p_surf->owner;
	// A surface with a depth pre-pass of its own is in this list, but its colour is drawn in the transparent pass.
	const bool opaque = p_surf->flags & GeometryInstanceSurface::FLAG_PASS_OPAQUE;
	BasePassShadows plan;
	const int32_t light_passes = _get_light_pass_count(inst, p_shader, p_variant_offset, p_render_data, opaque, plan);
	const bool in_base = !plan.is_empty();
	const bool uses_additive_lighting = !in_base && (light_passes + p_render_data->directional_shadow_count) > 0 && !p_shader->unshaded;
	const GLES3::SceneShaderData *depth_shader = p_shader;
	if (p_surf->flags & GeometryInstanceSurface::FLAG_USES_SHARED_DEPTH_MATERIAL) {
		depth_shader = _get_depth_shader(p_surf, p_shader);
	}
	const bool depth_ready = scene_shader.version_can_draw(depth_shader->version, SceneShaderGLES3::MODE_DEPTH + p_variant_offset, scene_state.depth_pass_specialization, nullptr, _on_screen_variants(inst->instance_count));
	if (light_passes < 0) {
		return false;
	}
	const uint64_t color = _get_color_specialization(scene_state.color_pass_specialization, inst, p_shader, 0, in_base ? -1 : 0, light_passes, uses_additive_lighting, plan, p_render_data);
	// Both are asked, so that both start at once.
	const bool color_ready = scene_shader.version_can_draw(p_shader->version, SceneShaderGLES3::MODE_COLOR + p_variant_offset, color, _color_fallback(0, opaque), _on_screen_variants(inst->instance_count));
	return depth_ready && color_ready;
}

template <PassMode p_pass_mode>
void RasterizerSceneGLES3::_render_list_template(RenderListParameters *p_params, const RenderDataGLES3 *p_render_data, uint32_t p_from_element, uint32_t p_to_element, bool p_alpha_pass) {
	GLES3::MeshStorage *mesh_storage = GLES3::MeshStorage::get_singleton();
	GLES3::ParticlesStorage *particles_storage = GLES3::ParticlesStorage::get_singleton();
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	GLES3::Config *config = GLES3::Config::get_singleton();

	GLuint prev_vertex_array_gl = 0;
	GLuint prev_index_array_gl = 0;

	GLES3::SceneMaterialData *prev_material_data = nullptr;
	const GLES3::SceneShaderData *prev_shader = nullptr;
	GeometryInstanceGLES3 *prev_inst = nullptr;
	SceneShaderGLES3::ShaderVariant prev_variant = SceneShaderGLES3::ShaderVariant::MODE_COLOR;
	SceneShaderGLES3::ShaderVariant shader_variant = SceneShaderGLES3::MODE_COLOR; // Assigned to silence wrong -Wmaybe-initialized
	uint64_t prev_spec_constants = 0;
	GLint object_data_location = -1;
	RID sent_probes[2]; // The probes the bound program and the two probe texture units hold.
	bool white_ssao_bound = false;
	Vector3i sent_probe_slots = Vector3i(-1, -1, -1); // The places the bound program holds, with more than two probes.

	// Specializations constants used by all instances in the scene.
	uint64_t base_spec_constants = p_params->spec_constant_base_flags;

	if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
		GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
		GLuint texture_to_bind = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_CUBEMAP_BLACK))->tex_id;
		if (p_render_data->environment.is_valid()) {
			Sky *sky = sky_owner.get_or_null(environment_get_sky(p_render_data->environment));
			if (sky && sky->radiance != 0) {
				texture_to_bind = sky->radiance;
				base_spec_constants |= SceneShaderGLES3::USE_RADIANCE_MAP;
			}
			_bind_pass_texture(2, GL_TEXTURE_CUBE_MAP, texture_to_bind);
		}
		if (scene_state.volumetric_fog_texture != 0) {
			_bind_pass_texture(13, GL_TEXTURE_2D, scene_state.volumetric_fog_texture);
		}

		if (scene_state.using_light_projectors) {
			// The projectors are in the decal atlas, on the decals' unit.
			_bind_pass_texture(12, GL_TEXTURE_2D, texture_storage->decal_atlas_get_texture());
			texture_storage->decal_atlas_set_filter(scene_state.atlas_filter);
		}

		// Area Light Lookup Tables
		{ // Lookup-table for Area Lights - Linearly transformed cosines (LTC)
			if (ltc.lut1_texture.is_null() || ltc.lut2_texture.is_null()) {
				Ref<Image> lut1_image;
				int dimensions = LTC_LUT_DIMENSIONS;
				int lut1_bytes = 4 * dimensions * dimensions;
				size_t lut1_size = lut1_bytes * 4; // float

				Vector<uint8_t> lut1_data;
				lut1_data.resize(lut1_size);

				memcpy(lut1_data.ptrw(), LTC_LUT1, lut1_size);
				lut1_image = Image::create_from_data(dimensions, dimensions, false, Image::FORMAT_RGBAF, lut1_data);

				ltc.lut1_texture = RS::get_singleton()->texture_2d_create(lut1_image);

				int lut2_bytes = 4 * dimensions * dimensions;
				size_t lut2_size = lut2_bytes * 4;

				Ref<Image> lut2_image;
				Vector<uint8_t> lut2_data;
				lut2_data.resize(lut2_size);

				memcpy(lut2_data.ptrw(), LTC_LUT2, lut2_size);
				lut2_image = Image::create_from_data(dimensions, dimensions, false, Image::FORMAT_RGBAF, lut2_data);

				ltc.lut2_texture = RS::get_singleton()->texture_2d_create(lut2_image);

				// The filter is the texture's own state and these two are used nowhere else: set it once.
				const RID luts[2] = { ltc.lut1_texture, ltc.lut2_texture };
				for (int i = 0; i < 2; i++) {
					glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 10 - i);
					glBindTexture(GL_TEXTURE_2D, GLES3::TextureStorage::get_singleton()->texture_get_texid(luts[i]));
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				}
			}
		}

		// Only a view with area lights compiles the shaders that sample the tables.
		if (p_render_data->area_light_count > 0) {
			_bind_pass_texture(10, GL_TEXTURE_2D, GLES3::TextureStorage::get_singleton()->texture_get_texid(ltc.lut1_texture));
			_bind_pass_texture(11, GL_TEXTURE_2D, GLES3::TextureStorage::get_singleton()->texture_get_texid(ltc.lut2_texture));
		}
	} else if constexpr (p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_SHADOW) {
		shader_variant = SceneShaderGLES3::MODE_DEPTH;
	} else if constexpr (p_pass_mode == PASS_MODE_MOTION_VECTORS) {
		base_spec_constants |= SceneShaderGLES3::RENDER_MOTION_VECTORS;
	}

	if (p_render_data->view_count > 1) {
		base_spec_constants |= SceneShaderGLES3::USE_MULTIVIEW;
	}

	bool should_request_redraw = false;
	if constexpr (p_pass_mode != PASS_MODE_DEPTH && p_pass_mode != PASS_MODE_MOTION_VECTORS) {
		// Don't count elements during depth pre-pass or motion vector pass to match the RD renderers.
		if (p_render_data->render_info) {
			p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += p_to_element - p_from_element;
		}
	}

	_build_draw_runs<p_pass_mode>(p_params, p_render_data, p_from_element, p_to_element);
	if constexpr (p_pass_mode == PASS_MODE_DEPTH) {
		_order_near_to_far(p_params, p_from_element, p_to_element);
	}
	uint32_t next_run = 0;

	for (uint32_t i = p_from_element, element_count = 1; i < p_to_element; i += element_count) {
		GeometryInstanceSurface *surf = p_params->elements[i];
		GeometryInstanceGLES3 *inst = surf->owner;

		// A run is drawn with the state of its first element, which the others share.
		const DrawRun *run = nullptr;
		element_count = 1;
		if (next_run < draw_runs.size() && draw_runs[next_run].first == i) {
			run = &draw_runs[next_run++];
			element_count = run->count;
		}
		const bool lone_instance = !run && draw_run_candidates[i - p_from_element];
		const bool instanced = inst->instance_count > 0 || run || lone_instance;

		if (p_pass_mode == PASS_MODE_COLOR && !(surf->flags & GeometryInstanceSurface::FLAG_PASS_OPAQUE)) {
			continue; // Objects with "Depth-prepass" transparency are included in both render lists, but should only be rendered in the transparent pass
		}

		if (inst->instance_count == 0) {
			continue;
		}

		GLES3::SceneShaderData *shader;
		GLES3::SceneMaterialData *material_data;
		void *mesh_surface;
		_get_surface_pass_data<p_pass_mode>(surf, shader, material_data, mesh_surface);

		if (!mesh_surface) {
			continue;
		}

		// `shader` says how the surface is drawn (culling, depth and stencil state), `program_shader` with what. They
		// differ only in the depth pre-pass, which needs none of most materials.
		const GLES3::SceneShaderData *program_shader = shader;
		if constexpr (p_pass_mode == PASS_MODE_DEPTH) {
			if (surf->flags & GeometryInstanceSurface::FLAG_USES_SHARED_DEPTH_MATERIAL) {
				program_shader = _get_depth_shader(surf, shader);
				if (program_shader != shader) {
					material_data = surf->material_shadow;
				}
			}
		}

		//request a redraw if one of the shaders uses TIME
		if (shader->uses_time) {
			should_request_redraw = true;
		}

		if constexpr (p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
			scene_state.enable_gl_depth_test(shader->depth_test != GLES3::SceneShaderData::DEPTH_TEST_DISABLED);
		}

		if (shader->depth_test == GLES3::SceneShaderData::DEPTH_TEST_ENABLED_INVERTED) {
			scene_state.set_gl_depth_func(GL_LESS);
		} else {
			scene_state.set_gl_depth_func(GL_GEQUAL);
		}

		if constexpr (p_pass_mode != PASS_MODE_SHADOW) {
			if (shader->depth_draw == GLES3::SceneShaderData::DEPTH_DRAW_OPAQUE) {
				// Alpha antialiased surfaces are drawn blended but still hide what is behind them, as in Forward+ and Mobile.
				const bool antialiased = p_pass_mode == PASS_MODE_COLOR_TRANSPARENT && shader->alpha_antialiasing_mode != GLES3::SceneShaderData::ALPHA_ANTIALIASING_OFF;
				scene_state.enable_gl_depth_draw((p_pass_mode == PASS_MODE_COLOR && !scene_state.used_depth_prepass) || p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_MOTION_VECTORS || antialiased);
			} else {
				scene_state.enable_gl_depth_draw(shader->depth_draw == GLES3::SceneShaderData::DEPTH_DRAW_ALWAYS);
			}
		}

		int32_t light_pass_count = inst->light_passes.size();
		BasePassShadows base_shadows;
		if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
			const int variant_offset = instanced ? 1 : 0;
			light_pass_count = _get_light_pass_count(inst, shader, variant_offset, p_render_data, p_pass_mode == PASS_MODE_COLOR, base_shadows);
		}
		const bool leave_out = light_pass_count < 0;
		light_pass_count = MAX(light_pass_count, 0);

		bool uses_additive_lighting = (light_pass_count + p_render_data->directional_shadow_count) > 0;
		uses_additive_lighting = uses_additive_lighting && !shader->unshaded;

		// TODOS
		/*
		 * Still a bug when atlas space is limited. Somehow need to evict light when it doesn't have a spot on the atlas, current check isn't enough
		 * Disable depth draw
		 */

		// With lights in the base pass it carries no light of its own, and the passes after it are one light's each.
		const bool in_base = !base_shadows.is_empty();
		const int32_t items = light_pass_count + p_render_data->directional_shadow_count;

		for (int32_t pass = 0; pass < (in_base ? items + 1 : MAX(1, items)); pass++) {
			const int32_t item = in_base ? pass - 1 : pass; // The light: positional ones first, then directional.
			const bool additive = in_base ? pass > 0 : uses_additive_lighting;
			if (in_base && pass > 0 && base_shadows.covers(item, light_pass_count)) {
				continue;
			}
			if (leave_out) {
				break;
			}
			if constexpr (p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_SHADOW || p_pass_mode == PASS_MODE_MOTION_VECTORS) {
				if (pass > 0) {
					// Don't render shadow passes when doing depth, shadow, or motion vector pass.
					break;
				}
			}

			// Stencil.
			if (p_pass_mode != PASS_MODE_DEPTH && shader->stencil_enabled) {
				static const GLenum stencil_compare_table[GLES3::SceneShaderData::STENCIL_COMPARE_MAX] = {
					GL_LESS,
					GL_EQUAL,
					GL_LEQUAL,
					GL_GREATER,
					GL_NOTEQUAL,
					GL_GEQUAL,
					GL_ALWAYS,
				};

				GLenum stencil_compare = stencil_compare_table[shader->stencil_compare];
				GLuint stencil_compare_mask = 0;
				GLuint stencil_write_mask = 0;
				GLenum stencil_op_dpfail = GL_KEEP;
				GLenum stencil_op_dppass = GL_KEEP;

				if (shader->stencil_flags & GLES3::SceneShaderData::STENCIL_FLAG_READ) {
					stencil_compare_mask = 255;
				}

				if (shader->stencil_flags & GLES3::SceneShaderData::STENCIL_FLAG_WRITE) {
					stencil_op_dppass = GL_REPLACE;
					stencil_write_mask = 255;
				}

				if (shader->stencil_flags & GLES3::SceneShaderData::STENCIL_FLAG_WRITE_DEPTH_FAIL) {
					stencil_op_dpfail = GL_REPLACE;
					stencil_write_mask = 255;
				}

				scene_state.enable_gl_stencil_test(true);
				scene_state.set_gl_stencil_func(stencil_compare, shader->stencil_reference, stencil_compare_mask);
				scene_state.set_gl_stencil_write_mask(stencil_write_mask);
				scene_state.set_gl_stencil_op(GL_KEEP, stencil_op_dpfail, stencil_op_dppass);
			} else {
				scene_state.enable_gl_stencil_test(false);
			}

			if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
				if (!additive && pass > 0) {
					// Don't render additive passes if not using additive lighting.
					break;
				}
				if (additive && pass > 0 && !p_render_data->transparent_bg) {
					// Enable blending if in opaque pass and not already enabled.
					scene_state.enable_gl_blend(true);
				}
				// A light has a pass of its own only when this view gave it a shadow, so the atlas holds it. Never skip pass 0.
				// With the lights in the base pass (in_base), pass 0 carries none of its own, and `item` is -1 there.
				if (pass > 0 && item >= light_pass_count) {
					uint32_t shadow_id = MAX_DIRECTIONAL_LIGHTS - 1 - (item - light_pass_count);
					if (inst->uses_lightmap && scene_state.directional_lights[shadow_id].bake_mode == RSE::LIGHT_BAKE_STATIC) {
						// Skip shadows for static lights on meshes with a lightmap.
						continue;
					}
					if (!(scene_state.directional_lights[shadow_id].mask & inst->layer_mask)) {
						// The light leaves this object out: its pass would add black.
						continue;
					}
				}
			}

			if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
				GLES3::SceneShaderData::BlendMode desired_blend_mode;
				if (pass > 0) {
					desired_blend_mode = GLES3::SceneShaderData::BLEND_MODE_ADD;
				} else {
					desired_blend_mode = shader->blend_mode;
				}

				if (pass > 0) {
					// The first pass has written this depth already.
					scene_state.enable_gl_depth_draw(false);
				}

				if (desired_blend_mode != scene_state.current_blend_mode) {
					switch (desired_blend_mode) {
						case GLES3::SceneShaderData::BLEND_MODE_MIX: {
							glBlendEquation(GL_FUNC_ADD);
							if (p_render_data->transparent_bg) {
								glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
							} else {
								glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
							}

						} break;
						case GLES3::SceneShaderData::BLEND_MODE_ADD: {
							glBlendEquation(GL_FUNC_ADD);
							if (p_render_data->transparent_bg) {
								glBlendFunc(p_pass_mode == PASS_MODE_COLOR_TRANSPARENT ? GL_SRC_ALPHA : GL_ONE, GL_ONE);
							} else {
								glBlendFuncSeparate(p_pass_mode == PASS_MODE_COLOR_TRANSPARENT ? GL_SRC_ALPHA : GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
							}

						} break;
						case GLES3::SceneShaderData::BLEND_MODE_SUB: {
							glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
							if (p_render_data->transparent_bg) {
								glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_SRC_ALPHA, GL_ONE);
							} else {
								glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
							}

						} break;
						case GLES3::SceneShaderData::BLEND_MODE_MUL: {
							glBlendEquation(GL_FUNC_ADD);
							if (p_render_data->transparent_bg) {
								glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_DST_ALPHA, GL_ZERO);
							} else {
								glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_ZERO, GL_ONE);
							}

						} break;
						case GLES3::SceneShaderData::BLEND_MODE_PREMULT_ALPHA: {
							glBlendEquation(GL_FUNC_ADD);
							glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

						} break;
					}
					scene_state.current_blend_mode = desired_blend_mode;
				}

				// Coverage from alpha only does anything with MSAA.
				scene_state.enable_gl_alpha_to_coverage(shader->alpha_antialiasing_mode != GLES3::SceneShaderData::ALPHA_ANTIALIASING_OFF);
				if constexpr (p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
					// WebGL 2 has no alpha to one. With MSAA, drawing the covered samples unblended gives the same colour.
					const bool alpha_to_one = shader->alpha_antialiasing_mode == GLES3::SceneShaderData::ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE_AND_TO_ONE && p_render_data->render_buffers.is_valid() && p_render_data->render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;
					scene_state.enable_gl_blend(!(alpha_to_one && pass == 0));
				}
			}

			// Find cull variant.
			const bool force_double_sided = p_pass_mode == PASS_MODE_MATERIAL || (p_pass_mode == PASS_MODE_SHADOW && (surf->flags & GeometryInstanceSurface::FLAG_USES_DOUBLE_SIDED_SHADOWS));
			// A shadow is culled as the surface's own material says, also when the default material's program draws it.
			const GLES3::SceneShaderData *cull_shader = p_pass_mode == PASS_MODE_SHADOW ? surf->shader : shader;
			RSE::CullMode cull_mode = _get_surface_cull_mode(surf, cull_shader, force_double_sided, p_params->reverse_cull);

			scene_state.set_gl_cull_mode(cull_mode);

			RSE::PrimitiveType primitive = surf->primitive;
			if (shader->uses_point_size) {
				primitive = RSE::PRIMITIVE_POINTS;
			}
			static const GLenum prim[5] = { GL_POINTS, GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP };
			GLenum primitive_gl = prim[int(primitive)];

			GLuint vertex_array_gl = 0;
			GLuint index_array_gl = 0;
			uint64_t vertex_input_mask = program_shader->vertex_input_mask;
			if (((p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) && inst->uses_lightmap) || p_pass_mode == PASS_MODE_MATERIAL) {
				vertex_input_mask |= 1 << RSE::ARRAY_TEX_UV2;
			}

			// Skeleton and blend shapes.
			if (surf->owner->mesh_instance.is_valid()) {
				mesh_storage->mesh_instance_surface_get_vertex_arrays_and_format(surf->owner->mesh_instance, surf->surface_index, vertex_input_mask, p_pass_mode == PASS_MODE_MOTION_VECTORS, vertex_array_gl);
			} else {
				mesh_storage->mesh_surface_get_vertex_arrays_and_format(mesh_surface, vertex_input_mask, p_pass_mode == PASS_MODE_MOTION_VECTORS, vertex_array_gl);
			}

			// MultiMesh and particles: a vertex array of the surface with the instance buffers attached.
			bool instance_buffers_ready = false;
			if (inst->instance_count > 0) {
				const bool is_particles = inst->flags_cache & INSTANCE_DATA_FLAG_PARTICLES;
				const bool motion_vectors = p_pass_mode == PASS_MODE_MOTION_VECTORS;
				GLuint instance_buffer = 0;
				GLuint prev_instance_buffer = 0;
				uint32_t stride = 0;
				if (is_particles) {
					instance_buffer = particles_storage->particles_get_gl_buffer(inst->data->base);
					stride = 16; // 12 bytes for instance transform and 4 bytes for packed color and custom.
				} else {
					instance_buffer = mesh_storage->multimesh_get_gl_buffer(inst->data->base);
					stride = mesh_storage->multimesh_get_stride(inst->data->base);
				}
				if (motion_vectors && instance_buffer != 0) {
					prev_instance_buffer = is_particles ? particles_storage->particles_get_prev_gl_buffer(inst->data->base) : mesh_storage->multimesh_get_prev_gl_buffer(inst->data->base);
					if (prev_instance_buffer != 0) {
						const uint64_t last_change = is_particles ? particles_storage->particles_get_last_change(inst->data->base) : mesh_storage->multimesh_get_last_change(inst->data->base);
						if (last_change != RSG::rasterizer->get_frame_number()) {
							prev_instance_buffer = instance_buffer;
						}
					}
				}
				// Not set up yet (nothing is drawn then).
				instance_buffers_ready = instance_buffer != 0 && (!motion_vectors || prev_instance_buffer != 0);
				if (instance_buffers_ready) {
					bool uses_format_2d = inst->flags_cache & INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D;
					bool has_color_or_custom_data = (inst->flags_cache & INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR) || (inst->flags_cache & INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA);
					GLuint instanced_vertex_array = mesh_storage->mesh_surface_get_instanced_vertex_array(mesh_surface, vertex_input_mask, motion_vectors, vertex_array_gl, instance_buffer, prev_instance_buffer, stride, uses_format_2d, has_color_or_custom_data);
					if (instanced_vertex_array != prev_vertex_array_gl) {
						glBindVertexArray(instanced_vertex_array);
						prev_vertex_array_gl = instanced_vertex_array;
						prev_index_array_gl = 0;
					}
					vertex_array_gl = instanced_vertex_array;
					if (!has_color_or_custom_data) {
						// Instance color 1.0 and custom data 0.0, packed as half floats. Not part of the vertex array.
						const GLuint white = (uint32_t(Math::make_half_float(1.0f)) << 16) | Math::make_half_float(1.0f);
						glVertexAttribI4ui(15, white, white, 0, 0);
						if (motion_vectors) {
							glVertexAttribI4ui(21, white, white, 0, 0);
						}
					}
				}
			}

			index_array_gl = mesh_storage->mesh_surface_get_index_buffer(mesh_surface, surf->lod_index);

			if (prev_vertex_array_gl != vertex_array_gl) {
				if (vertex_array_gl != 0) {
					glBindVertexArray(vertex_array_gl);
				}
				prev_vertex_array_gl = vertex_array_gl;

				// Invalidate the previous index array
				prev_index_array_gl = 0;
			}

			bool use_wireframe = false;
			if (p_params->force_wireframe || shader->wireframe) {
				GLuint wireframe_index_array_gl = mesh_storage->mesh_surface_get_index_buffer_wireframe(mesh_surface);
				if (wireframe_index_array_gl) {
					index_array_gl = wireframe_index_array_gl;
					use_wireframe = true;
				}
			}

			bool use_index_buffer = index_array_gl != 0;
			if (prev_index_array_gl != index_array_gl) {
				if (index_array_gl != 0) {
					// Bind index each time so we can use LODs
					glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_array_gl);
				}
				prev_index_array_gl = index_array_gl;
			}

			Transform3D world_transform;
			if (inst->store_transform_cache && !run && !lone_instance) { // Those transforms are instance attributes.
				world_transform = inst->transform;
			}

			if (prev_material_data != material_data) {
				material_data->bind_uniforms();
				prev_material_data = material_data;
				if constexpr (p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
					if (shader->uses_screen_texture) {
						GLSamplers::set(config->renderer_texture_unit_end - 6, GLES3::Texture::gl_get_sampler(shader->screen_texture_filter, shader->screen_texture_repeat, scene_state.screen_texture_has_mipmaps));
					}
				}
			}

			SceneShaderGLES3::ShaderVariant instance_variant = shader_variant;

			if (instanced) {
				// Will need to use instancing to draw (MultiMesh, Particles or a run of one mesh).
				instance_variant = SceneShaderGLES3::ShaderVariant(1 + int(instance_variant));
			}

			uint64_t spec_constants = base_spec_constants;

			// Set up spec constants for lighting.
			if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
				// Only check during color passes as light shader code is compiled out during depth-only pass anyway.

				spec_constants = _get_color_specialization(base_spec_constants, inst, shader, pass, item, light_pass_count, additive, base_shadows, p_render_data);
				if (unlikely(material_data->linear_texture_mask)) {
					spec_constants |= SceneShaderGLES3::USE_LINEAR_TEXTURES;
				}
			}

			if constexpr (p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_COLOR) {
				if (ShaderGLES3::hold_draws && scene_state.used_depth_prepass && pass == 0 && !_can_draw_both_passes(surf, shader, int(instance_variant) - int(shader_variant), p_render_data)) {
					break;
				}
			}

			if (prev_shader != program_shader || prev_variant != instance_variant || spec_constants != prev_spec_constants) {
				const bool stands_in = p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT;
				const ShaderGLES3::Fallback *fallback = stands_in ? _color_fallback(pass, p_pass_mode == PASS_MODE_COLOR) : nullptr;
				bool success = material_storage->shaders.scene_shader.version_bind_or_hold(program_shader->version, instance_variant, spec_constants, fallback, _on_screen_variants(inst->instance_count));
				if (!success) {
					// A later light's pass can be drawn without this one, but not without the base pass.
					if (pass > 0 && ShaderGLES3::hold_draws) {
						continue;
					}
					break;
				}

				float opaque_prepass_threshold = 0.0;
				if constexpr (p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_MOTION_VECTORS) {
					opaque_prepass_threshold = 0.99;
				} else if constexpr (p_pass_mode == PASS_MODE_SHADOW) {
					opaque_prepass_threshold = 0.1;
				}

				material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::OPAQUE_PREPASS_THRESHOLD, opaque_prepass_threshold, program_shader->version, instance_variant, spec_constants);
				object_data_location = material_storage->shaders.scene_shader.version_get_uniform(SceneShaderGLES3::OBJECT_DATA, program_shader->version, instance_variant, spec_constants);
				sent_probes[0] = RID();
				sent_probes[1] = RID();
				sent_probe_slots = Vector3i(-1, -1, -1);
				// Here, when the program is bound: the scene data block has no words to spare for these.
				if (spec_constants & SceneShaderGLES3::USE_SSAO) {
					// A stand-in for a draw without ambient occlusion (only the opaque pass takes one): white, and no
					// affect on direct light, leave the material's own occlusion as it is.
					const bool stand_in = !(base_spec_constants & SceneShaderGLES3::USE_SSAO);
					if (stand_in && !white_ssao_bound) {
						GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
						glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 7);
						glBindTexture(GL_TEXTURE_2D, texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE))->tex_id);
						white_ssao_bound = true;
					}
					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::SSAO_LIGHT_AFFECT, stand_in ? 0.0f : scene_state.ssao_light_affect, program_shader->version, instance_variant, spec_constants);
					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::SSAO_AO_CHANNEL_AFFECT, stand_in ? 0.0f : scene_state.ssao_ao_channel_affect, program_shader->version, instance_variant, spec_constants);
				}
			}

			// Pass in lighting uniforms.
			if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
				if (unlikely(spec_constants & SceneShaderGLES3::USE_LINEAR_TEXTURES)) {
					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::SOURCE_COLOR_MASK, material_data->linear_texture_mask, program_shader->version, instance_variant, spec_constants);
				}

				// Pass light and shadow index and bind shadow texture.
				auto bind_sun_shadow = [&](uint32_t shadow_id) {
					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::DIRECTIONAL_SHADOW_INDEX, shadow_id, shader->version, instance_variant, spec_constants);

					GLuint tex = GLES3::LightStorage::get_singleton()->directional_shadow_get_texture();
					glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 3);
					glBindTexture(GL_TEXTURE_2D, tex);

					if (inst->uses_lightmap) {
						// Use shadowmasks for directional light passes.
						GLES3::LightmapInstance *li = GLES3::LightStorage::get_singleton()->get_lightmap_instance(inst->lightmap_instance);
						GLES3::Lightmap *lm = GLES3::LightStorage::get_singleton()->get_lightmap(li->lightmap);

						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_SLICE, inst->lightmap_slice_index, shader->version, instance_variant, spec_constants);

						Vector4 uv_scale(inst->lightmap_uv_scale.position.x, inst->lightmap_uv_scale.position.y, inst->lightmap_uv_scale.size.x, inst->lightmap_uv_scale.size.y);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_UV_SCALE, uv_scale, shader->version, instance_variant, spec_constants);

						if (lightmap_bicubic_upscale) {
							Vector2 light_texture_size(lm->light_texture_size.x, lm->light_texture_size.y);
							material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_TEXTURE_SIZE, light_texture_size, shader->version, instance_variant, spec_constants);
						}

						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_SHADOWMASK_MODE, (uint32_t)lm->shadowmask_mode, shader->version, instance_variant, spec_constants);
						if (spec_constants & SceneShaderGLES3::USE_LIGHTMAP_SPECULAR) {
							material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_SPECULAR_INTENSITY, lm->specular_intensity, shader->version, instance_variant, spec_constants);
						}

						if (lm->shadow_texture.is_valid()) {
							tex = GLES3::TextureStorage::get_singleton()->texture_get_texid(lm->shadow_texture);
						} else {
							tex = GLES3::TextureStorage::get_singleton()->texture_get_texid(GLES3::TextureStorage::get_singleton()->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_2D_ARRAY_WHITE));
						}

						glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 5);
						glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
					}
				};
				if (in_base && pass == 0) {
					const bool rebind = prev_inst != inst || prev_shader != shader || prev_variant != instance_variant || prev_spec_constants != spec_constants;
					for (int kind = 0; kind < 2; kind++) {
						const bool omni = kind == 0;
						const uint32_t count = omni ? base_shadows.omni_count : base_shadows.spot_count;
						GLuint indices[BasePassShadows::MAX_LIGHTS * 2] = {};
						for (uint32_t slot = 0; slot < count; slot++) {
							const GeometryInstanceGLES3::LightPass &light = inst->light_passes[omni ? base_shadows.omni[slot] : base_shadows.spot[slot]];
							indices[slot * 2] = light.light_id;
							indices[slot * 2 + 1] = light.shadow_id;
							const int unit = omni ? base_shadows.omni_units[slot] : base_shadows.spot_units[slot];
							const SceneShaderGLES3::Uniforms sampler = SceneShaderGLES3::Uniforms((omni ? SceneShaderGLES3::BASE_OMNI_SHADOW_0 : SceneShaderGLES3::BASE_SPOT_SHADOW_0) + slot);
							material_storage->shaders.scene_shader.version_set_uniform(sampler, unit, shader->version, instance_variant, spec_constants);
							glActiveTexture(GL_TEXTURE0 + unit);
							glBindTexture(omni ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, GLES3::LightStorage::get_singleton()->light_instance_get_shadow_texture(light.light_instance_rid, p_render_data->shadow_atlas));
						}
						if (count > 0 && rebind) {
							glUniform2uiv(material_storage->shaders.scene_shader.version_get_uniform(omni ? SceneShaderGLES3::BASE_OMNI_SHADOW_LIGHTS : SceneShaderGLES3::BASE_SPOT_SHADOW_LIGHTS, shader->version, instance_variant, spec_constants), count, indices);
						}
					}
					if (base_shadows.sun) {
						bind_sun_shadow(MAX_DIRECTIONAL_LIGHTS - 1);
					}
				} else if (additive) {
					if (item < light_pass_count) {
						int32_t shadow_id = inst->light_passes[item].shadow_id;
						if (shadow_id >= 0) {
							uint32_t light_id = inst->light_passes[item].light_id;
							bool is_omni = inst->light_passes[item].is_omni;
							SceneShaderGLES3::Uniforms uniform_name = is_omni ? SceneShaderGLES3::OMNI_LIGHT_INDEX : SceneShaderGLES3::SPOT_LIGHT_INDEX;
							material_storage->shaders.scene_shader.version_set_uniform(uniform_name, uint32_t(light_id), shader->version, instance_variant, spec_constants);
							material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::POSITIONAL_SHADOW_INDEX, uint32_t(shadow_id), shader->version, instance_variant, spec_constants);

							glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 3);
							RID light_instance_rid = inst->light_passes[item].light_instance_rid;

							GLuint tex = GLES3::LightStorage::get_singleton()->light_instance_get_shadow_texture(light_instance_rid, p_render_data->shadow_atlas);
							if (is_omni) {
								glBindTexture(GL_TEXTURE_CUBE_MAP, tex);
							} else {
								glBindTexture(GL_TEXTURE_2D, tex);
							}
						}
					} else {
						bind_sun_shadow(MAX_DIRECTIONAL_LIGHTS - 1 - (item - light_pass_count));
					}
				}

				// Pass light count and array of light indices for base pass.
				if ((prev_inst != inst || prev_shader != shader || prev_variant != instance_variant || prev_spec_constants != spec_constants) && pass == 0) {
					if (inst->uses_lightmap) {
						GLES3::LightmapInstance *li = GLES3::LightStorage::get_singleton()->get_lightmap_instance(inst->lightmap_instance);
						GLES3::Lightmap *lm = GLES3::LightStorage::get_singleton()->get_lightmap(li->lightmap);

						GLuint tex = GLES3::TextureStorage::get_singleton()->texture_get_texid(lm->light_texture);
						glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 4);
						glBindTexture(GL_TEXTURE_2D_ARRAY, tex);

						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_SLICE, inst->lightmap_slice_index, shader->version, instance_variant, spec_constants);

						Vector4 uv_scale(inst->lightmap_uv_scale.position.x, inst->lightmap_uv_scale.position.y, inst->lightmap_uv_scale.size.x, inst->lightmap_uv_scale.size.y);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_UV_SCALE, uv_scale, shader->version, instance_variant, spec_constants);

						if (lightmap_bicubic_upscale) {
							Vector2 light_texture_size(lm->light_texture_size.x, lm->light_texture_size.y);
							material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_TEXTURE_SIZE, light_texture_size, shader->version, instance_variant, spec_constants);
						}

						float exposure_normalization = 1.0;
						if (p_render_data->camera_attributes.is_valid()) {
							float enf = RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
							exposure_normalization = enf / lm->baked_exposure;
						}
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_EXPOSURE_NORMALIZATION, exposure_normalization, shader->version, instance_variant, spec_constants);
						if (spec_constants & SceneShaderGLES3::USE_LIGHTMAP_SPECULAR) {
							material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::LIGHTMAP_SPECULAR_INTENSITY, lm->specular_intensity, shader->version, instance_variant, spec_constants);
						}

						if (lm->uses_spherical_harmonics) {
							Basis to_lm = li->transform.basis.inverse() * p_render_data->cam_transform.basis;
							to_lm = to_lm.inverse().transposed();
							GLfloat matrix[9] = {
								(GLfloat)to_lm.rows[0][0],
								(GLfloat)to_lm.rows[1][0],
								(GLfloat)to_lm.rows[2][0],
								(GLfloat)to_lm.rows[0][1],
								(GLfloat)to_lm.rows[1][1],
								(GLfloat)to_lm.rows[2][1],
								(GLfloat)to_lm.rows[0][2],
								(GLfloat)to_lm.rows[1][2],
								(GLfloat)to_lm.rows[2][2],
							};
							glUniformMatrix3fv(material_storage->shaders.scene_shader.version_get_uniform(SceneShaderGLES3::LIGHTMAP_NORMAL_XFORM, shader->version, instance_variant, spec_constants), 1, GL_FALSE, matrix);
						}

					} else if (inst->lightmap_sh) {
						// The captures are at exposure 1, so that the camera's applies once.
						Color captures[9];
						for (int j = 0; j < 9; j++) {
							captures[j] = inst->lightmap_sh->sh[j] * scene_state.data.emissive_exposure_normalization;
						}
						glUniform4fv(material_storage->shaders.scene_shader.version_get_uniform(SceneShaderGLES3::LIGHTMAP_CAPTURES, shader->version, instance_variant, spec_constants), 9, reinterpret_cast<const GLfloat *>(captures));
					}
					prev_inst = inst;
				}
			}

			prev_shader = program_shader;
			prev_variant = instance_variant;
			prev_spec_constants = spec_constants;

			// Pass in reflection probe data
			if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
				const bool has_probe_code = pass == 0 && !(spec_constants & SceneShaderGLES3::DISABLE_REFLECTION_PROBE);
				if (config->max_reflection_probes_per_object > 2) {
					if (has_probe_code) {
						// The places of its probes, a byte each, and their number. The probes are in the view's block.
						uint32_t packed[2] = {};
						const uint32_t count = MIN(inst->reflection_probe_rid_cache.size(), 8u);
						for (uint32_t j = 0; j < count; j++) {
							packed[j >> 2] |= uint32_t(GLES3::LightStorage::get_singleton()->reflection_probe_instance_get_slot(inst->reflection_probe_rid_cache[j])) << ((j & 3) * 8);
						}
						const Vector3i slots(packed[0], packed[1], count);
						if (slots != sent_probe_slots) {
							sent_probe_slots = slots;
							glUniform3ui(material_storage->shaders.scene_shader.version_get_uniform(SceneShaderGLES3::REFPROBE_SLOTS, shader->version, instance_variant, spec_constants), packed[0], packed[1], count);
							glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 8);
							glBindTexture(GL_TEXTURE_2D_ARRAY, GLES3::LightStorage::get_singleton()->reflection_atlas_get_array(p_render_data->reflection_atlas));
						}
					}
				} else if (has_probe_code && _chooses_variants_per_view()) {
					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE_COUNT, uint32_t(inst->reflection_probe_rid_cache.size()), shader->version, instance_variant, spec_constants);
				}
				if (has_probe_code && config->max_reflection_probes_per_object <= 2 && inst->reflection_probe_rid_cache.size() > 0 && (sent_probes[0] != inst->reflection_probe_rid_cache[0] || sent_probes[1] != (inst->reflection_probe_rid_cache.size() > 1 ? inst->reflection_probe_rid_cache[1] : RID()))) {
					GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
					sent_probes[0] = inst->reflection_probe_rid_cache[0];
					sent_probes[1] = inst->reflection_probe_rid_cache.size() > 1 ? inst->reflection_probe_rid_cache[1] : RID();

					// Setup first probe.
					{
						RID probe_rid = light_storage->reflection_probe_instance_get_probe(inst->reflection_probe_rid_cache[0]);
						GLES3::ReflectionProbe *probe = light_storage->get_reflection_probe(probe_rid);

						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE1_USE_BOX_PROJECT, probe->box_projection, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE1_BOX_EXTENTS, probe->size * 0.5, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE1_BOX_OFFSET, probe->origin_offset, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE1_INTENSITY, probe->intensity, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE1_AMBIENT_MODE, int(probe->ambient_mode), shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE1_AMBIENT_COLOR, probe->ambient_color.srgb_to_linear() * probe->ambient_color_energy, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE1_LOCAL_MATRIX, light_storage->reflection_probe_instance_get_view_matrix(inst->reflection_probe_rid_cache[0], scene_state.view_stamp, p_render_data->inv_cam_transform), shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE1_BLEND_DISTANCE, probe->blend_distance, shader->version, instance_variant, spec_constants);

						glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 8);
						glBindTexture(GL_TEXTURE_CUBE_MAP, light_storage->reflection_probe_instance_get_texture(inst->reflection_probe_rid_cache[0]));
					}

					if (inst->reflection_probe_rid_cache.size() > 1) {
						// Setup second probe.
						RID probe_rid = light_storage->reflection_probe_instance_get_probe(inst->reflection_probe_rid_cache[1]);
						GLES3::ReflectionProbe *probe = light_storage->get_reflection_probe(probe_rid);

						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE2_USE_BOX_PROJECT, probe->box_projection, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE2_BOX_EXTENTS, probe->size * 0.5, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE2_BOX_OFFSET, probe->origin_offset, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE2_INTENSITY, probe->intensity, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE2_AMBIENT_MODE, int(probe->ambient_mode), shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE2_AMBIENT_COLOR, probe->ambient_color.srgb_to_linear() * probe->ambient_color_energy, shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE2_LOCAL_MATRIX, light_storage->reflection_probe_instance_get_view_matrix(inst->reflection_probe_rid_cache[1], scene_state.view_stamp, p_render_data->inv_cam_transform), shader->version, instance_variant, spec_constants);
						material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::REFPROBE2_BLEND_DISTANCE, probe->blend_distance, shader->version, instance_variant, spec_constants);

						glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 9);
						glBindTexture(GL_TEXTURE_CUBE_MAP, light_storage->reflection_probe_instance_get_texture(inst->reflection_probe_rid_cache[1]));
					}
				}

				const bool has_decal_code = spec_constants & SceneShaderGLES3::USE_DECALS;
				if (has_decal_code && inst->decals_count == 0) {
					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::DECAL_COUNT, 0u, shader->version, instance_variant, spec_constants);
				} else if (has_decal_code) {
					GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
					uint32_t decals[2] = { 0xFFFFFFFF, 0xFFFFFFFF };

					uint32_t idx = 0;
					for (uint32_t d = 0; d < inst->decals_count; d++) {
						uint32_t ofs = idx < 4 ? 0 : 1;
						uint32_t shift = (idx & 0x3) << 3;
						uint32_t mask = ~(0xFF << shift);
						if (texture_storage->is_decal_in_view(inst->decals[d])) {
							decals[ofs] &= mask;
							decals[ofs] |= uint32_t(texture_storage->get_decal_map(inst->decals[d])) << shift;
							idx++;
						}
					}

					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::DECAL_COUNT, idx, shader->version, instance_variant, spec_constants);
					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::DECALS0, decals[0], shader->version, instance_variant, spec_constants);
					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::DECALS1, decals[1], shader->version, instance_variant, spec_constants);

					GLuint decal_atlas = texture_storage->decal_atlas_get_texture();
					if (decal_atlas == 0) {
						GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE));
						decal_atlas = tex->tex_id;
					}
					glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 12);
					glBindTexture(GL_TEXTURE_2D, decal_atlas);
					texture_storage->decal_atlas_set_filter(scene_state.atlas_filter);
				}
			}

			if constexpr (p_pass_mode == PASS_MODE_MOTION_VECTORS) {
				if (unlikely(!inst->is_prev_transform_stored)) {
					inst->prev_transform = world_transform;
					inst->is_prev_transform_stored = true;
				}

				material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::PREV_WORLD_TRANSFORM, inst->prev_transform, program_shader->version, instance_variant, spec_constants);
				inst->prev_transform = world_transform;
			}

			{
				// Everything else the shader needs of this object, in one call (see object_data_inc.glsl).
				uint32_t *words = scene_state.object_data.ptr();
				for (int row = 0; row < 3; row++) {
					for (int column = 0; column < 3; column++) {
						words[row * 4 + column] = _float_bits(world_transform.basis.rows[row][column]);
					}
					words[row * 4 + 3] = _float_bits(world_transform.origin[row]);
				}

				const GLES3::Mesh::Surface *s = reinterpret_cast<const GLES3::Mesh::Surface *>(surf->surface);
				const bool compressed = s->format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
				for (int axis = 0; axis < 3; axis++) {
					words[12 + axis] = _float_bits(compressed ? s->aabb.position[axis] : 0.0f);
					words[16 + axis] = _float_bits(compressed ? s->aabb.size[axis] : 1.0f);
				}
				for (int axis = 0; axis < 4; axis++) {
					words[20 + axis] = _float_bits(compressed ? s->uv_scale[axis] : 0.0f);
				}
				words[15] = inst->flags_cache;
				words[19] = uint32_t(inst->shader_uniforms_offset);
				words[24] = inst->layer_mask;

				// Only the base colour pass lights with these lists.
				uint32_t lights = 0;
				uint32_t counts[3] = {};
				if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
					if (pass == 0) {
						const LocalVector<uint32_t> *lists[3] = { &inst->omni_light_gl_cache, &inst->spot_light_gl_cache, &inst->area_light_gl_cache };
						for (int list = 0; list < 3; list++) {
							counts[list] = lists[list]->size();
							if (counts[list]) {
								memcpy(words + OBJECT_DATA_HEADER_ROWS * 4 + lights, lists[list]->ptr(), counts[list] * sizeof(uint32_t));
								lights += counts[list];
							}
						}
					}
				}
				words[25] = counts[0];
				words[26] = counts[1];
				words[27] = counts[2];
				glUniform4uiv(object_data_location, OBJECT_DATA_HEADER_ROWS + (lights + 3) / 4, words);
			}

			if (p_pass_mode == PASS_MODE_MATERIAL) {
				material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::UV_OFFSET, p_params->uv_offset, shader->version, instance_variant, spec_constants);
			}

			// Particle trails: the vertex shader blends the particle's segments, which are in a texture.
			bool set_bone_attributes = false;
			if (unlikely(program_shader->uses_particle_trails)) {
				GLuint trail_texture = 0;
				uint32_t trail_amount = 0;
				uint32_t trail_per_row = 0;
				if (inst->flags_cache & INSTANCE_DATA_FLAG_PARTICLES && particles_storage->particles_get_trail_data(inst->data->base, trail_texture, trail_amount, trail_per_row)) {
					glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 14);
					glBindTexture(GL_TEXTURE_2D, trail_texture);
					material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::PARTICLE_TRAIL_PER_ROW, trail_per_row, program_shader->version, instance_variant, spec_constants);
				}
				// Set every time: the same program may draw something without trails next.
				material_storage->shaders.scene_shader.version_set_uniform(SceneShaderGLES3::PARTICLE_TRAIL_AMOUNT, trail_amount, program_shader->version, instance_variant, spec_constants);
				// A mesh without bones leaves these inputs to the current value, whose type must be the shader's.
				set_bone_attributes = !(reinterpret_cast<const GLES3::Mesh::Surface *>(surf->surface)->format & RSE::ARRAY_FORMAT_BONES);
				if (set_bone_attributes) {
					glVertexAttribI4ui(RSE::ARRAY_BONES, 0, 0, 0, 0);
				}
			}

			// Can be index count or vertex count
			uint32_t count = 0;
			if (surf->lod_index > 0) {
				count = surf->index_count;
			} else {
				count = mesh_storage->mesh_surface_get_vertices_drawn_count(mesh_surface);
			}

			if (use_wireframe) {
				// In this case we are using index count, and we need double the indices for the wireframe mesh.
				count = count * 2;
			}

			if constexpr (p_pass_mode != PASS_MODE_DEPTH && p_pass_mode != PASS_MODE_MOTION_VECTORS) {
				// Don't count draw calls during depth pre-pass or motion vector pass to match the RD renderers.
				if (p_render_data->render_info) {
					p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME]++;
				}
			}

			if (inst->instance_count > 0) {
				// Using MultiMesh or Particles.
				if (!instance_buffers_ready) {
					break;
				}

				if (use_wireframe) {
					glDrawElementsInstanced(GL_LINES, count, GL_UNSIGNED_INT, nullptr, inst->instance_count);
				} else {
					if (use_index_buffer) {
						glDrawElementsInstanced(primitive_gl, count, mesh_storage->mesh_surface_get_index_type(mesh_surface), nullptr, inst->instance_count);
					} else {
						glDrawArraysInstanced(primitive_gl, 0, count, inst->instance_count);
					}
				}
			} else if (run) {
				// A run of one mesh: the same attributes as a 3D MultiMesh, from this run's part of the buffer.
				glBindBuffer(GL_ARRAY_BUFFER, draw_run_buffer);
				for (uint32_t row = 0; row < 3; row++) {
					glEnableVertexAttribArray(12 + row);
					glVertexAttribPointer(12 + row, 4, GL_FLOAT, GL_FALSE, DRAW_RUN_TRANSFORM_FLOATS * sizeof(float), CAST_INT_TO_UCHAR_PTR((run->transform_offset + row * 4) * sizeof(float)));
					glVertexAttribDivisor(12 + row, 1);
				}
				glBindBuffer(GL_ARRAY_BUFFER, 0);
				// No instance color (1.0) or custom data (0.0), packed as half floats.
				const GLuint white = (uint32_t(Math::make_half_float(1.0f)) << 16) | Math::make_half_float(1.0f);
				glVertexAttribI4ui(15, white, white, 0, 0);

				if (use_wireframe) {
					glDrawElementsInstanced(GL_LINES, count, GL_UNSIGNED_INT, nullptr, run->count);
				} else if (use_index_buffer) {
					glDrawElementsInstanced(primitive_gl, count, mesh_storage->mesh_surface_get_index_type(mesh_surface), nullptr, run->count);
				} else {
					glDrawArraysInstanced(primitive_gl, 0, count, run->count);
				}
			} else if (lone_instance) {
				// The instanced program with its attributes held constant, computing as a run of this one would.
				const Transform3D xform = inst->store_transform_cache ? inst->transform : Transform3D();
				for (int row = 0; row < 3; row++) {
					glVertexAttrib4f(12 + row, xform.basis.rows[row].x, xform.basis.rows[row].y, xform.basis.rows[row].z, xform.origin[row]);
				}
				const GLuint white = (uint32_t(Math::make_half_float(1.0f)) << 16) | Math::make_half_float(1.0f);
				glVertexAttribI4ui(15, white, white, 0, 0);

				if (use_wireframe) {
					glDrawElementsInstanced(GL_LINES, count, GL_UNSIGNED_INT, nullptr, 1);
				} else if (use_index_buffer) {
					glDrawElementsInstanced(primitive_gl, count, mesh_storage->mesh_surface_get_index_type(mesh_surface), nullptr, 1);
				} else {
					glDrawArraysInstanced(primitive_gl, 0, count, 1);
				}
			} else {
				// Using regular Mesh.
				if (use_wireframe) {
					glDrawElements(GL_LINES, count, GL_UNSIGNED_INT, nullptr);
				} else {
					if (use_index_buffer) {
						glDrawElements(primitive_gl, count, mesh_storage->mesh_surface_get_index_type(mesh_surface), nullptr);
					} else {
						glDrawArrays(primitive_gl, 0, count);
					}
				}
			}

			if (unlikely(set_bone_attributes)) {
				glVertexAttrib4f(RSE::ARRAY_BONES, 0.0f, 0.0f, 0.0f, 1.0f); // Back to what other shaders expect.
			}
			if (run) {
				glDisableVertexAttribArray(12);
				glDisableVertexAttribArray(13);
				glDisableVertexAttribArray(14);
				glDisableVertexAttribArray(15);
			}
		}
		if constexpr (p_pass_mode == PASS_MODE_COLOR) {
			if (uses_additive_lighting && !p_render_data->transparent_bg) {
				// Disable additive blending if enabled for additive lights.
				scene_state.enable_gl_blend(false);
			}
		}
	}

	if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT) {
		scene_state.enable_gl_alpha_to_coverage(false);
	}

	// Make the actual redraw request
	if (should_request_redraw) {
		RenderingServerDefault::redraw_request();
	}
}

void RasterizerSceneGLES3::render_material(const Transform3D &p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region) {
	// Nothing calls this: VoxelGI, its only user, is in the RD renderers and calls their own _render_material().
	// bake_render_uv2() below does its material pass in _render_uv2().
}

void RasterizerSceneGLES3::render_particle_collider_heightfield(RID p_collider, const Transform3D &p_transform, const PagedArray<RenderGeometryInstance *> &p_instances) {
	GLSamplers::Scope samplers; // Release any this pass bound.
	GLES3::ParticlesStorage *particles_storage = GLES3::ParticlesStorage::get_singleton();

	ERR_FAIL_COND(!particles_storage->particles_collision_is_heightfield(p_collider));
	Vector3 extents = particles_storage->particles_collision_get_extents(p_collider) * p_transform.basis.get_scale();
	Projection cm;
	cm.set_orthogonal(-extents.x, extents.x, -extents.z, extents.z, 0, extents.y * 2.0);

	Vector3 cam_pos = p_transform.origin;
	cam_pos.y += extents.y;

	Transform3D cam_xform;
	cam_xform.set_look_at(cam_pos, cam_pos - p_transform.basis.get_column(Vector3::AXIS_Y), -p_transform.basis.get_column(Vector3::AXIS_Z).normalized());

	GLuint fb = particles_storage->particles_collision_get_heightfield_framebuffer(p_collider);
	Size2i fb_size = particles_storage->particles_collision_get_heightfield_size(p_collider);

	RENDER_TIMESTAMP("Setup GPUParticlesCollisionHeightField3D");

	RenderDataGLES3 render_data;

	render_data.cam_projection = cm;
	render_data.cam_transform = cam_xform;
	render_data.view_projection[0] = cm;
	render_data.inv_cam_transform = render_data.cam_transform.affine_inverse();
	render_data.cam_orthogonal = true;
	render_data.z_near = 0.0;
	render_data.z_far = cm.get_z_far();
	render_data.main_cam_transform = cam_xform;

	render_data.instances = &p_instances;

	_setup_environment(&render_data, true, Vector2(fb_size), true, Color(), false);

	PassMode pass_mode = PASS_MODE_SHADOW;

	_fill_render_list(RENDER_LIST_SECONDARY, &render_data, pass_mode);
	render_list[RENDER_LIST_SECONDARY].sort_by_key();

	RENDER_TIMESTAMP("Render Collider Heightfield");

	glBindFramebuffer(GL_FRAMEBUFFER, fb);
	glViewport(0, 0, fb_size.width, fb_size.height);

	_bind_global_shader_parameters();

	scene_state.reset_gl_state();
	scene_state.enable_gl_depth_test(true);
	scene_state.enable_gl_depth_draw(true);
	scene_state.set_gl_depth_func(GL_GREATER);

	glDrawBuffers(0, nullptr);

	glColorMask(0, 0, 0, 0);
	RasterizerUtilGLES3::clear_depth(0.0);

	glClear(GL_DEPTH_BUFFER_BIT);

	RenderListParameters render_list_params(render_list[RENDER_LIST_SECONDARY].elements.ptr(), render_list[RENDER_LIST_SECONDARY].elements.size(), false, 31, false);

	_render_list_template<PASS_MODE_SHADOW>(&render_list_params, &render_data, 0, render_list[RENDER_LIST_SECONDARY].elements.size());

	glColorMask(1, 1, 1, 1);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
}

void RasterizerSceneGLES3::_render_uv2(const PagedArray<RenderGeometryInstance *> &p_instances, GLuint p_framebuffer, const Rect2i &p_region) {
	GLSamplers::Scope samplers; // Release any this pass bound.
	RENDER_TIMESTAMP("Setup Rendering UV2");

	RenderDataGLES3 render_data;
	render_data.instances = &p_instances;

	scene_state.data.emissive_exposure_normalization = -1.0; // Use default exposure normalization.

	_setup_environment(&render_data, true, Vector2(1, 1), true, Color(), false);

	PassMode pass_mode = PASS_MODE_MATERIAL;

	_fill_render_list(RENDER_LIST_SECONDARY, &render_data, pass_mode);
	render_list[RENDER_LIST_SECONDARY].sort_by_key();

	RENDER_TIMESTAMP("Render 3D Material");

	{
		glBindFramebuffer(GL_FRAMEBUFFER, p_framebuffer);
		glViewport(p_region.position.x, p_region.position.y, p_region.size.x, p_region.size.y);

		_bind_global_shader_parameters();

		scene_state.reset_gl_state();
		scene_state.enable_gl_depth_test(true);
		scene_state.enable_gl_depth_draw(true);
		scene_state.set_gl_depth_func(GL_GREATER);

		constexpr GLenum draw_buffers[]{
			GL_COLOR_ATTACHMENT0,
			GL_COLOR_ATTACHMENT1,
			GL_COLOR_ATTACHMENT2,
			GL_COLOR_ATTACHMENT3
		};
		glDrawBuffers(std_size(draw_buffers), draw_buffers);

		glClearColor(0.0, 0.0, 0.0, 0.0);
		RasterizerUtilGLES3::clear_depth(0.0);
		glClear(GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT);

		uint64_t base_spec_constant = 0;
		base_spec_constant |= SceneShaderGLES3::RENDER_MATERIAL;
		base_spec_constant |= SceneShaderGLES3::DISABLE_FOG;
		base_spec_constant |= SceneShaderGLES3::DISABLE_LIGHT_DIRECTIONAL;
		base_spec_constant |= SceneShaderGLES3::DISABLE_LIGHT_OMNI;
		base_spec_constant |= SceneShaderGLES3::DISABLE_LIGHT_SPOT;
		base_spec_constant |= SceneShaderGLES3::DISABLE_LIGHT_AREA;
		base_spec_constant |= SceneShaderGLES3::DISABLE_LIGHTMAP;

		RenderListParameters render_list_params(render_list[RENDER_LIST_SECONDARY].elements.ptr(), render_list[RENDER_LIST_SECONDARY].elements.size(), false, base_spec_constant, true, Vector2(0, 0));

		const int uv_offset_count = 9;
		static const Vector2 uv_offsets[uv_offset_count] = {
			Vector2(-1, 1),
			Vector2(1, 1),
			Vector2(1, -1),
			Vector2(-1, -1),
			Vector2(-1, 0),
			Vector2(1, 0),
			Vector2(0, -1),
			Vector2(0, 1),
			Vector2(0, 0),
		};

		for (int i = 0; i < uv_offset_count; i++) {
			Vector2 ofs = uv_offsets[i];
			ofs.x /= p_region.size.width;
			ofs.y /= p_region.size.height;
			render_list_params.uv_offset = ofs;
			_render_list_template<PASS_MODE_MATERIAL>(&render_list_params, &render_data, 0, render_list[RENDER_LIST_SECONDARY].elements.size());
		}

		render_list_params.uv_offset = Vector2(0, 0);
		render_list_params.force_wireframe = false;
		_render_list_template<PASS_MODE_MATERIAL>(&render_list_params, &render_data, 0, render_list[RENDER_LIST_SECONDARY].elements.size());

		GLuint db = GL_COLOR_ATTACHMENT0;
		glDrawBuffers(1, &db);
		glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	}
}

void RasterizerSceneGLES3::set_time(double p_time, double p_step) {
	time = p_time;
	time_step = p_step;
}

void RasterizerSceneGLES3::set_debug_draw_mode(RSE::ViewportDebugDraw p_debug_draw) {
	debug_draw = p_debug_draw;

	if (p_debug_draw == RSE::VIEWPORT_DEBUG_DRAW_PSSM_SPLITS && !shadow_splits_material_data_ptr) {
		GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
		scene_globals.shadow_splits_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(scene_globals.shadow_splits_shader);
		material_storage->shader_set_code(scene_globals.shadow_splits_shader, R"(
// 3D debug shadow splits mode shader (Compatibility).

shader_type spatial;

render_mode debug_shadow_splits, fog_disabled;

void fragment() {
	ALBEDO = vec3(1.0, 1.0, 1.0);
}
)");
		scene_globals.shadow_splits_material = material_storage->material_allocate();
		material_storage->material_initialize(scene_globals.shadow_splits_material);
		material_storage->material_set_shader(scene_globals.shadow_splits_material, scene_globals.shadow_splits_shader);
		shadow_splits_material_data_ptr = static_cast<GLES3::SceneMaterialData *>(material_storage->material_get_data(scene_globals.shadow_splits_material, RSE::SHADER_SPATIAL));
	}
}

Ref<RenderSceneBuffers> RasterizerSceneGLES3::render_buffers_create() {
	Ref<RenderSceneBuffersGLES3> rb;
	rb.instantiate();
	return rb;
}

void RasterizerSceneGLES3::_render_buffers_debug_draw(Ref<RenderSceneBuffersGLES3> p_render_buffers, RID p_shadow_atlas, GLuint p_fbo) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::LightStorage *light_storage = GLES3::LightStorage::get_singleton();
	GLES3::CopyEffects *copy_effects = GLES3::CopyEffects::get_singleton();

	ERR_FAIL_COND(p_render_buffers.is_null());

	RID render_target = p_render_buffers->render_target;
	GLES3::RenderTarget *rt = texture_storage->get_render_target(render_target);
	ERR_FAIL_NULL(rt);

	if (debug_draw == RSE::VIEWPORT_DEBUG_DRAW_DECAL_ATLAS) {
		const GLuint decal_atlas = texture_storage->decal_atlas_get_texture();
		if (decal_atlas != 0) {
			glBindFramebuffer(GL_FRAMEBUFFER, p_fbo);
			const Size2i size = p_render_buffers->get_internal_size();
			glViewport(0, 0, size.width, size.height);
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, decal_atlas);
			scene_state.enable_gl_depth_test(false);
			scene_state.enable_gl_depth_draw(false);
			copy_effects->copy_to_rect(Rect2(Vector2(), Vector2(0.5, 0.5)));
			glBindTexture(GL_TEXTURE_2D, 0);
			glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
		}
	}
	if (debug_draw == RSE::VIEWPORT_DEBUG_DRAW_SHADOW_ATLAS) {
		if (p_shadow_atlas.is_valid()) {
			// Get or create debug textures to display shadow maps as an atlas.
			GLuint shadow_atlas_texture = light_storage->shadow_atlas_get_debug_texture(p_shadow_atlas);
			GLuint shadow_atlas_fb = light_storage->shadow_atlas_get_debug_fb(p_shadow_atlas);

			uint32_t shadow_atlas_size = light_storage->shadow_atlas_get_size(p_shadow_atlas);
			uint32_t quadrant_size = shadow_atlas_size >> 1;

			glBindFramebuffer(GL_FRAMEBUFFER, shadow_atlas_fb);
			glViewport(0, 0, shadow_atlas_size, shadow_atlas_size);
			glActiveTexture(GL_TEXTURE0);
			scene_state.enable_gl_depth_draw(true);
			scene_state.set_gl_depth_func(GL_ALWAYS);
			scene_state.set_gl_cull_mode(RSE::CULL_MODE_DISABLED);

			// Loop through quadrants and copy shadows over.
			for (int quadrant = 0; quadrant < 4; quadrant++) {
				uint32_t subdivision = light_storage->shadow_atlas_get_quadrant_subdivision(p_shadow_atlas, quadrant);
				if (subdivision == 0) {
					continue;
				}

				Rect2i atlas_rect;
				Rect2 atlas_uv_rect;

				uint32_t shadow_size = (quadrant_size / subdivision);
				float size = float(shadow_size) / float(shadow_atlas_size);

				uint32_t length = light_storage->shadow_atlas_get_quadrant_shadows_allocated(p_shadow_atlas, quadrant);
				for (uint32_t shadow_idx = 0; shadow_idx < length; shadow_idx++) {
					bool is_omni = light_storage->shadow_atlas_get_quadrant_shadow_is_omni(p_shadow_atlas, quadrant, shadow_idx);

					// Calculate shadow's position in the debug atlas.
					atlas_rect.position.x = (quadrant & 1) * quadrant_size;
					atlas_rect.position.y = (quadrant >> 1) * quadrant_size;

					atlas_rect.position.x += (shadow_idx % subdivision) * shadow_size;
					atlas_rect.position.y += (shadow_idx / subdivision) * shadow_size;

					atlas_uv_rect.position = Vector2(atlas_rect.position) / float(shadow_atlas_size);

					atlas_uv_rect.size = Vector2(size, size);

					GLuint shadow_tex = light_storage->shadow_atlas_get_quadrant_shadow_texture(p_shadow_atlas, quadrant, shadow_idx);
					if (shadow_tex == 0) {
						continue; // Not taken, or given back.
					}
					// Copy from shadowmap to debug atlas.
					if (is_omni) {
						glBindTexture(GL_TEXTURE_CUBE_MAP, shadow_tex);
						glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_COMPARE_MODE, GL_NONE);

						copy_effects->copy_cube_to_rect(atlas_uv_rect);

						glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
						glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_COMPARE_FUNC, GL_GREATER);
					} else {
						glBindTexture(GL_TEXTURE_2D, shadow_tex);
						glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);

						copy_effects->copy_to_rect(atlas_uv_rect);

						glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
						glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_GREATER);
					}
				}
			}

			// Set back to FBO
			glBindFramebuffer(GL_FRAMEBUFFER, p_fbo);
			Size2i size = p_render_buffers->get_internal_size();
			glViewport(0, 0, size.width, size.height);
			glBindTexture(GL_TEXTURE_2D, shadow_atlas_texture);

			copy_effects->copy_to_rect(Rect2(Vector2(), Vector2(0.5, 0.5)));
			glBindTexture(GL_TEXTURE_2D, 0);
			glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
		}
	}
	if (debug_draw == RSE::VIEWPORT_DEBUG_DRAW_DIRECTIONAL_SHADOW_ATLAS) {
		if (light_storage->directional_shadow_get_texture() != 0) {
			GLuint shadow_atlas_texture = light_storage->directional_shadow_get_texture();
			glActiveTexture(GL_TEXTURE0);
			glBindTexture(GL_TEXTURE_2D, shadow_atlas_texture);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_RED);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_RED);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);

			scene_state.enable_gl_depth_test(false);
			scene_state.enable_gl_depth_draw(false);

			copy_effects->copy_to_rect(Rect2(Vector2(), Vector2(0.5, 0.5)));
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_RED);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_GREEN);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_BLUE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ALPHA);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_GREATER);
			glBindTexture(GL_TEXTURE_2D, 0);
		}
	}
}

void RasterizerSceneGLES3::gi_set_use_half_resolution(bool p_enable) {
}

void RasterizerSceneGLES3::screen_space_roughness_limiter_set_active(bool p_enable, float p_amount, float p_limit) {
	screen_space_roughness_limiter = p_enable;
	screen_space_roughness_limiter_amount = p_amount;
	screen_space_roughness_limiter_limit = p_limit;
}

void RasterizerSceneGLES3::camera_monitoring_free(RID p_camera) {
	RendererSceneRender::camera_monitoring_free(p_camera);
	camera_monitoring_clean_texture_free(p_camera);
}

void RasterizerSceneGLES3::camera_monitoring_clean_texture_free(RID p_camera) {
	if (camera_finish) {
		camera_finish->free_camera_clean_frame(p_camera);
	}
}

bool RasterizerSceneGLES3::screen_space_roughness_limiter_is_active() const {
	return screen_space_roughness_limiter;
}

void RasterizerSceneGLES3::sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality p_quality) {
}

void RasterizerSceneGLES3::sub_surface_scattering_set_scale(float p_scale, float p_depth_scale) {
}

TypedArray<Image> RasterizerSceneGLES3::bake_render_uv2(RID p_base, const TypedArray<RID> &p_material_overrides, const Size2i &p_image_size) {
	GLES3::Config *config = GLES3::Config::get_singleton();
	ERR_FAIL_COND_V_MSG(p_image_size.width <= 0, TypedArray<Image>(), "Image width must be greater than 0.");
	ERR_FAIL_COND_V_MSG(p_image_size.height <= 0, TypedArray<Image>(), "Image height must be greater than 0.");

	GLuint albedo_alpha_tex = 0;
	GLuint normal_tex = 0;
	GLuint orm_tex = 0;
	GLuint emission_tex = 0;
	GLuint depth_tex = 0;
	glGenTextures(1, &albedo_alpha_tex);
	glGenTextures(1, &normal_tex);
	glGenTextures(1, &orm_tex);
	glGenTextures(1, &emission_tex);
	glGenTextures(1, &depth_tex);

	glBindTexture(GL_TEXTURE_2D, albedo_alpha_tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, p_image_size.width, p_image_size.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	GLES3::Utilities::get_singleton()->texture_allocated_data(albedo_alpha_tex, p_image_size.width * p_image_size.height * 4, "Lightmap albedo texture");

	glBindTexture(GL_TEXTURE_2D, normal_tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, p_image_size.width, p_image_size.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	GLES3::Utilities::get_singleton()->texture_allocated_data(normal_tex, p_image_size.width * p_image_size.height * 4, "Lightmap normal texture");

	glBindTexture(GL_TEXTURE_2D, orm_tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, p_image_size.width, p_image_size.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	GLES3::Utilities::get_singleton()->texture_allocated_data(orm_tex, p_image_size.width * p_image_size.height * 4, "Lightmap ORM texture");

	// Consider rendering to RGBA8 encoded as RGBE, then manually convert to RGBAH on CPU.
	glBindTexture(GL_TEXTURE_2D, emission_tex);
	if (config->float_texture_supported) {
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, p_image_size.width, p_image_size.height, 0, GL_RGBA, GL_FLOAT, nullptr);
		GLES3::Utilities::get_singleton()->texture_allocated_data(emission_tex, p_image_size.width * p_image_size.height * 16, "Lightmap emission texture");
	} else {
		// Fallback to RGBA8 on devices that don't support rendering to floating point textures. This will look bad, but we have no choice.
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, p_image_size.width, p_image_size.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		GLES3::Utilities::get_singleton()->texture_allocated_data(emission_tex, p_image_size.width * p_image_size.height * 4, "Lightmap emission texture");
	}

	glBindTexture(GL_TEXTURE_2D, depth_tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, p_image_size.width, p_image_size.height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
	GLES3::Utilities::get_singleton()->texture_allocated_data(depth_tex, p_image_size.width * p_image_size.height * 3, "Lightmap depth texture");

	GLuint fbo = 0;
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);

	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, albedo_alpha_tex, 0);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, normal_tex, 0);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D, orm_tex, 0);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT3, GL_TEXTURE_2D, emission_tex, 0);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_tex, 0);

	GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		glDeleteFramebuffers(1, &fbo);
		GLES3::Utilities::get_singleton()->texture_free_data(albedo_alpha_tex);
		GLES3::Utilities::get_singleton()->texture_free_data(normal_tex);
		GLES3::Utilities::get_singleton()->texture_free_data(orm_tex);
		GLES3::Utilities::get_singleton()->texture_free_data(emission_tex);
		GLES3::Utilities::get_singleton()->texture_free_data(depth_tex);

		WARN_PRINT("Could not create render target, status: " + GLES3::TextureStorage::get_singleton()->get_framebuffer_error(status));
		return TypedArray<Image>();
	}

	RenderGeometryInstance *gi_inst = geometry_instance_create(p_base);
	ERR_FAIL_NULL_V(gi_inst, TypedArray<Image>());

	uint32_t sc = RSG::mesh_storage->mesh_get_surface_count(p_base);
	Vector<RID> materials;
	materials.resize(sc);

	for (uint32_t i = 0; i < sc; i++) {
		if (i < (uint32_t)p_material_overrides.size()) {
			materials.write[i] = p_material_overrides[i];
		}
	}

	gi_inst->set_surface_materials(materials);

	if (cull_argument.size() == 0) {
		cull_argument.push_back(nullptr);
	}
	cull_argument[0] = gi_inst;
	_render_uv2(cull_argument, fbo, Rect2i(0, 0, p_image_size.width, p_image_size.height));

	geometry_instance_free(gi_inst);

	TypedArray<Image> ret;

	// Create a dummy texture so we can use texture_2d_get.
	RID tex_rid = GLES3::TextureStorage::get_singleton()->texture_allocate();
	GLES3::Texture texture;
	texture.width = p_image_size.width;
	texture.height = p_image_size.height;
	texture.alloc_width = p_image_size.width;
	texture.alloc_height = p_image_size.height;
	texture.format = Image::FORMAT_RGBA8;
	texture.real_format = Image::FORMAT_RGBA8;
	texture.gl_format_cache = GL_RGBA;
	texture.gl_type_cache = GL_UNSIGNED_BYTE;
	texture.type = GLES3::Texture::TYPE_2D;
	texture.target = GL_TEXTURE_2D;
	texture.active = true;
	texture.is_render_target = true; // Enable this so the texture isn't cached in the editor.

	GLES3::TextureStorage::get_singleton()->texture_2d_initialize_from_texture(tex_rid, texture);
	GLES3::Texture *tex = GLES3::TextureStorage::get_singleton()->get_texture(tex_rid);

	{
		tex->tex_id = albedo_alpha_tex;
		Ref<Image> img = GLES3::TextureStorage::get_singleton()->texture_2d_get(tex_rid);
		GLES3::Utilities::get_singleton()->texture_free_data(albedo_alpha_tex);
		ret.push_back(img);
	}

	{
		tex->tex_id = normal_tex;
		Ref<Image> img = GLES3::TextureStorage::get_singleton()->texture_2d_get(tex_rid);
		GLES3::Utilities::get_singleton()->texture_free_data(normal_tex);
		ret.push_back(img);
	}

	{
		tex->tex_id = orm_tex;
		Ref<Image> img = GLES3::TextureStorage::get_singleton()->texture_2d_get(tex_rid);
		GLES3::Utilities::get_singleton()->texture_free_data(orm_tex);
		ret.push_back(img);
	}

	{
		tex->tex_id = emission_tex;
		if (config->float_texture_supported) {
			tex->format = Image::FORMAT_RGBAH;
			tex->real_format = Image::FORMAT_RGBAH;
			tex->gl_type_cache = GL_HALF_FLOAT;
		}
		Ref<Image> img = GLES3::TextureStorage::get_singleton()->texture_2d_get(tex_rid);
		GLES3::Utilities::get_singleton()->texture_free_data(emission_tex);
		ret.push_back(img);
	}

	tex->is_render_target = false;
	tex->tex_id = 0;
	GLES3::TextureStorage::get_singleton()->texture_free(tex_rid);

	GLES3::Utilities::get_singleton()->texture_free_data(depth_tex);
	glDeleteFramebuffers(1, &fbo);
	return ret;
}

bool RasterizerSceneGLES3::free(RID p_rid) {
	if (is_environment(p_rid)) {
		environment_free(p_rid);
	} else if (sky_owner.owns(p_rid)) {
		Sky *sky = sky_owner.get_or_null(p_rid);
		ERR_FAIL_NULL_V(sky, false);
		_free_sky_data(sky);
		sky_owner.free(p_rid);
	} else if (GLES3::LightStorage::get_singleton()->owns_light_instance(p_rid)) {
		GLES3::LightStorage::get_singleton()->light_instance_free(p_rid);
	} else if (RSG::camera_attributes->owns_camera_attributes(p_rid)) {
		//not much to delete, just free it
		RSG::camera_attributes->camera_attributes_free(p_rid);
	} else if (is_compositor(p_rid)) {
		compositor_free(p_rid);
	} else if (is_compositor_effect(p_rid)) {
		compositor_effect_free(p_rid);
	} else if (fog_volume_instance_owner.owns(p_rid)) {
		fog_volume_instance_owner.free(p_rid);
	} else {
		return false;
	}
	return true;
}

void RasterizerSceneGLES3::update() {
	_update_dirty_skys();
}

void RasterizerSceneGLES3::sdfgi_set_debug_probe_select(const Vector3 &p_position, const Vector3 &p_dir) {
}

void RasterizerSceneGLES3::decals_set_filter(RSE::DecalFilter p_filter) {
	decals_filter = p_filter;
}

void RasterizerSceneGLES3::light_projectors_set_filter(RSE::LightProjectorFilter p_filter) {
	light_projector_filter = p_filter;
}

void RasterizerSceneGLES3::lightmaps_set_bicubic_filter(bool p_enable) {
	lightmap_bicubic_upscale = p_enable;
}

void RasterizerSceneGLES3::material_set_use_debanding(bool p_enable) {
	// Material debanding not yet implemented.
}

RasterizerSceneGLES3::RasterizerSceneGLES3() {
	singleton = this;
	reflection_probe_data.resize_initialized(GLES3::Config::MAX_REFLECTION_ARRAY_PROBES);
	camera_finish = memnew(GLES3::CameraFinish);

	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	GLES3::Config *config = GLES3::Config::get_singleton();

	cull_argument.set_page_pool(&cull_argument_pool);

	// Quality settings.
	use_physical_light_units = GLOBAL_GET("rendering/lights_and_shadows/use_physical_light_units");

	positional_soft_shadow_filter_set_quality((RSE::ShadowQuality)(int)RenderingServer::get_shadow_setting("rendering/lights_and_shadows/positional_shadow/soft_shadow_filter_quality", RSE::SHADOW_QUALITY_HARD));
	directional_soft_shadow_filter_set_quality((RSE::ShadowQuality)(int)RenderingServer::get_shadow_setting("rendering/lights_and_shadows/directional_shadow/soft_shadow_filter_quality", RSE::SHADOW_QUALITY_HARD));
	lightmaps_set_bicubic_filter(GLOBAL_GET("rendering/lightmapping/lightmap_gi/use_bicubic_filter"));
	decals_set_filter(RSE::DecalFilter(int(GLOBAL_GET("rendering/textures/decals/filter"))));
	light_projectors_set_filter(RSE::LightProjectorFilter(int(GLOBAL_GET("rendering/textures/light_projectors/filter"))));
	screen_space_roughness_limiter_set_active(GLOBAL_GET("rendering/anti_aliasing/screen_space_roughness_limiter/enabled"), GLOBAL_GET("rendering/anti_aliasing/screen_space_roughness_limiter/amount"), GLOBAL_GET("rendering/anti_aliasing/screen_space_roughness_limiter/limit"));
	environment_set_light_shafts_quality(RSE::EnvironmentLightShaftsQuality(int(GLOBAL_GET("rendering/environment/light_shafts/quality"))));

	{ //decals
		config->max_decals = MIN(config->max_decals, config->max_uniform_buffer_size / (int)sizeof(GLES3::DecalData));
		GLES3::TextureStorage::get_singleton()->set_max_decals(config->max_decals);
	}

	{
		// Setup Lights

		config->max_renderable_lights = MIN(config->max_renderable_lights, config->max_uniform_buffer_size / (int)sizeof(RasterizerSceneGLES3::LightData));
		config->max_lights_per_object = MIN(config->max_lights_per_object, config->max_renderable_lights);

		uint32_t light_buffer_size = config->max_renderable_lights * sizeof(LightData);
		scene_state.omni_lights = memnew_arr(LightData, config->max_renderable_lights);
		glGenBuffers(1, &scene_state.omni_light_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, scene_state.omni_light_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, scene_state.omni_light_buffer, light_buffer_size, nullptr, GL_STREAM_DRAW, "OmniLight UBO");

		scene_state.spot_lights = memnew_arr(LightData, config->max_renderable_lights);
		glGenBuffers(1, &scene_state.spot_light_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, scene_state.spot_light_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, scene_state.spot_light_buffer, light_buffer_size, nullptr, GL_STREAM_DRAW, "SpotLight UBO");

		scene_state.area_lights = memnew_arr(LightData, config->max_renderable_lights);
		glGenBuffers(1, &scene_state.area_light_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, scene_state.area_light_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, scene_state.area_light_buffer, light_buffer_size, nullptr, GL_STREAM_DRAW, "AreaLight UBO");

		uint32_t directional_light_buffer_size = MAX_DIRECTIONAL_LIGHTS * sizeof(DirectionalLightData);
		scene_state.directional_lights = memnew_arr(DirectionalLightData, MAX_DIRECTIONAL_LIGHTS);
		glGenBuffers(1, &scene_state.directional_light_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, scene_state.directional_light_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, scene_state.directional_light_buffer, directional_light_buffer_size, nullptr, GL_STREAM_DRAW, "DirectionalLight UBO");

		uint32_t shadow_buffer_size = config->max_renderable_lights * sizeof(ShadowData) * 2;
		scene_state.positional_shadows = memnew_arr(ShadowData, config->max_renderable_lights * 2);
		glGenBuffers(1, &scene_state.positional_shadow_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, scene_state.positional_shadow_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, scene_state.positional_shadow_buffer, shadow_buffer_size, nullptr, GL_STREAM_DRAW, "Positional Shadow UBO");

		uint32_t directional_shadow_buffer_size = MAX_DIRECTIONAL_LIGHTS * sizeof(DirectionalShadowData);
		scene_state.directional_shadows = memnew_arr(DirectionalShadowData, MAX_DIRECTIONAL_LIGHTS);
		glGenBuffers(1, &scene_state.directional_shadow_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, scene_state.directional_shadow_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, scene_state.directional_shadow_buffer, directional_shadow_buffer_size, nullptr, GL_STREAM_DRAW, "Directional Shadow UBO");

		glBindBuffer(GL_UNIFORM_BUFFER, 0);
	}

	{
		sky_globals.max_directional_lights = 4;
		uint32_t directional_light_buffer_size = sky_globals.max_directional_lights * sizeof(DirectionalLightData);
		sky_globals.directional_lights = memnew_arr(DirectionalLightData, sky_globals.max_directional_lights);
		sky_globals.last_frame_directional_lights = memnew_arr(DirectionalLightData, sky_globals.max_directional_lights);
		sky_globals.last_frame_directional_light_count = sky_globals.max_directional_lights + 1;
		glGenBuffers(1, &sky_globals.directional_light_buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, sky_globals.directional_light_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, sky_globals.directional_light_buffer, directional_light_buffer_size, nullptr, GL_STREAM_DRAW, "Sky DirectionalLight UBO");

		glBindBuffer(GL_UNIFORM_BUFFER, 0);
	}

	{
		String global_defines;
		global_defines += "#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT " + itos(GLES3::GlobalShaderUniforms::TEXTURE_WIDTH_SHIFT) + "\n";
		global_defines += "\n#define MAX_LIGHT_DATA_STRUCTS " + itos(config->max_renderable_lights) + "\n";
		global_defines += "\n#define MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS " + itos(MAX_DIRECTIONAL_LIGHTS) + "\n";
		global_defines += "\n#define MAX_FORWARD_LIGHTS " + itos(config->max_lights_per_object) + "u\n";
		scene_state.object_data.resize((OBJECT_DATA_HEADER_ROWS + (3 * config->max_lights_per_object + 3) / 4) * 4);
		if (_chooses_variants_per_view()) {
			global_defines += "\n#define VARIANTS_PER_VIEW\n";
		}
		global_defines += "\n#define MAX_DECALS " + itos(config->max_decals) + "\n";
		if (config->max_reflection_probes_per_object > 2) {
			global_defines += "\n#define REFLECTION_PROBE_ARRAY\n";
			global_defines += "\n#define MAX_REFLECTION_ARRAY_PROBES " + itos(GLES3::Config::MAX_REFLECTION_ARRAY_PROBES) + "\n";
		}

		if (config->force_vertex_shading) {
			global_defines += "\n#define USE_VERTEX_LIGHTING\n";
		}
		if (!config->specular_occlusion) {
			global_defines += "\n#define SPECULAR_OCCLUSION_DISABLED\n";
		}
		if (config->radiance.encoded) {
			global_defines += "\n#define RADIANCE_ENCODED\n";
		}
		if (GLOBAL_GET("rendering/shading/diffuse_energy_preservation")) {
			global_defines += "\n#define DIFFUSE_ENERGY_PRESERVATION\n";
		}
		material_storage->shaders.scene_shader.initialize(global_defines);
		material_storage->shaders.scene_shader.shadow_specializations = SceneShaderGLES3::RENDER_SHADOWS;
	}

	{
		//default material and shader
		scene_globals.default_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(scene_globals.default_shader);
		material_storage->shader_set_code(scene_globals.default_shader, R"(
// Default 3D material shader (Compatibility).

shader_type spatial;

void vertex() {
	ROUGHNESS = 0.8;
}

void fragment() {
	ALBEDO = vec3(0.6);
	ROUGHNESS = 0.8;
	METALLIC = 0.2;
}
)");
		scene_globals.default_material = material_storage->material_allocate();
		material_storage->material_initialize(scene_globals.default_material);
		material_storage->material_set_shader(scene_globals.default_material, scene_globals.default_shader);
		default_material_data_ptr = static_cast<GLES3::SceneMaterialData *>(GLES3::MaterialStorage::get_singleton()->material_get_data(scene_globals.default_material, RSE::SHADER_SPATIAL));
	}

	{
		// Overdraw material and shader.
		scene_globals.overdraw_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(scene_globals.overdraw_shader);
		material_storage->shader_set_code(scene_globals.overdraw_shader, R"(
// 3D editor Overdraw debug draw mode shader (Compatibility).

shader_type spatial;

render_mode blend_add, unshaded, fog_disabled;

void fragment() {
	ALBEDO = vec3(0.4, 0.8, 0.8);
	ALPHA = 0.2;
}
)");
		scene_globals.overdraw_material = material_storage->material_allocate();
		material_storage->material_initialize(scene_globals.overdraw_material);
		material_storage->material_set_shader(scene_globals.overdraw_material, scene_globals.overdraw_shader);
		overdraw_material_data_ptr = static_cast<GLES3::SceneMaterialData *>(GLES3::MaterialStorage::get_singleton()->material_get_data(scene_globals.overdraw_material, RSE::SHADER_SPATIAL));
	}

	{
		// FogVolume materials' shader, and what a volume without one gets.
		String global_defines;
		global_defines += "#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT " + itos(GLES3::GlobalShaderUniforms::TEXTURE_WIDTH_SHIFT) + "\n";
		material_storage->shaders.fog_volume_shader.initialize(global_defines);

		fog_volume_defaults.shader = material_storage->shader_allocate();
		material_storage->shader_initialize(fog_volume_defaults.shader);
		material_storage->shader_set_code(fog_volume_defaults.shader, R"(
// Default FogVolume shader (Compatibility).

shader_type fog;

void fog() {
	DENSITY = 1.0;
	ALBEDO = vec3(1.0);
}
)");
		fog_volume_defaults.material = material_storage->material_allocate();
		material_storage->material_initialize(fog_volume_defaults.material);
		material_storage->material_set_shader(fog_volume_defaults.material, fog_volume_defaults.shader);
	}

	volumetric_fog_size = GLOBAL_GET("rendering/environment/volumetric_fog/volume_size");
	volumetric_fog_depth = GLOBAL_GET("rendering/environment/volumetric_fog/volume_depth");
	volumetric_fog_filter = int(GLOBAL_GET("rendering/environment/volumetric_fog/use_filter")) != 0;

	{
		// Initialize Sky stuff

		String global_defines;
		global_defines += "#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT " + itos(GLES3::GlobalShaderUniforms::TEXTURE_WIDTH_SHIFT) + "\n";
		global_defines += "\n#define MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS " + itos(sky_globals.max_directional_lights) + "\n";
		if (GLES3::Config::get_singleton()->radiance.encoded) {
			global_defines += "\n#define RADIANCE_ENCODED\n";
		}
		material_storage->shaders.sky_shader.initialize(global_defines);
		sky_globals.shader_default_version = material_storage->shaders.sky_shader.version_create();
	}

	{
		sky_globals.default_shader = material_storage->shader_allocate();

		material_storage->shader_initialize(sky_globals.default_shader);

		material_storage->shader_set_code(sky_globals.default_shader, R"(
// Default sky shader.

shader_type sky;

void sky() {
	COLOR = vec3(0.0);
}
)");
		sky_globals.default_material = material_storage->material_allocate();
		material_storage->material_initialize(sky_globals.default_material);

		material_storage->material_set_shader(sky_globals.default_material, sky_globals.default_shader);
	}
	{
		sky_globals.fog_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(sky_globals.fog_shader);

		material_storage->shader_set_code(sky_globals.fog_shader, R"(
// Default clear color sky shader.

shader_type sky;

uniform vec4 clear_color;

void sky() {
	COLOR = clear_color.rgb;
}
)");
		sky_globals.fog_material = material_storage->material_allocate();
		material_storage->material_initialize(sky_globals.fog_material);

		material_storage->material_set_shader(sky_globals.fog_material, sky_globals.fog_shader);
	}

	{
		glGenVertexArrays(1, &sky_globals.screen_triangle_array);
		glBindVertexArray(sky_globals.screen_triangle_array);
		glGenBuffers(1, &sky_globals.screen_triangle);
		glBindBuffer(GL_ARRAY_BUFFER, sky_globals.screen_triangle);

		const float qv[6] = {
			-1.0f,
			-1.0f,
			3.0f,
			-1.0f,
			-1.0f,
			3.0f,
		};

		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, sky_globals.screen_triangle, sizeof(float) * 6, qv, GL_STATIC_DRAW, "Screen triangle vertex buffer");

		glVertexAttribPointer(RSE::ARRAY_VERTEX, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
		glEnableVertexAttribArray(RSE::ARRAY_VERTEX);
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0); //unbind
	}

#ifdef GL_API_ENABLED
	if (RasterizerUtilGLES3::is_gles_over_gl()) {
		glEnable(_EXT_TEXTURE_CUBE_MAP_SEAMLESS);
	}
#endif // GL_API_ENABLED

	// MultiMesh may read from color when color is disabled, so make sure that the color defaults to white instead of black;
	glVertexAttrib4f(RSE::ARRAY_COLOR, 1.0, 1.0, 1.0, 1.0);
}

RasterizerSceneGLES3::~RasterizerSceneGLES3() {
	memdelete(camera_finish);
	if (auto_exposure) {
		memdelete(auto_exposure);
	}
	if (light_shafts) {
		memdelete(light_shafts);
	}
	if (depth_of_field) {
		memdelete(depth_of_field);
	}
	if (ssao) {
		memdelete(ssao);
	}
	if (volumetric_fog) {
		memdelete(volumetric_fog);
	}
	GLES3::MaterialStorage::get_singleton()->material_free(fog_volume_defaults.material);
	GLES3::MaterialStorage::get_singleton()->shader_free(fog_volume_defaults.shader);
	for (const KeyValue<RID, ColorGradingLUT> &E : color_grading_luts) {
		GLES3::Utilities::get_singleton()->texture_free_data(E.value.texture);
	}
	color_grading_luts.clear();
	if (ltc.lut1_texture.is_valid()) {
		RS::get_singleton()->free_rid(ltc.lut1_texture);
	}
	if (ltc.lut2_texture.is_valid()) {
		RS::get_singleton()->free_rid(ltc.lut2_texture);
	}

	if (draw_run_buffer != 0) {
		glDeleteBuffers(1, &draw_run_buffer);
	}
	GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.directional_light_buffer);
	GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.omni_light_buffer);
	GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.spot_light_buffer);
	GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.area_light_buffer);
	GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.positional_shadow_buffer);
	GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.directional_shadow_buffer);
	memdelete_arr(scene_state.directional_lights);
	memdelete_arr(scene_state.omni_lights);
	memdelete_arr(scene_state.spot_lights);
	memdelete_arr(scene_state.area_lights);
	memdelete_arr(scene_state.positional_shadows);
	memdelete_arr(scene_state.directional_shadows);

	// Scene Shader
	RSG::material_storage->material_free(scene_globals.default_material);
	RSG::material_storage->shader_free(scene_globals.default_shader);

	// Overdraw Shader
	RSG::material_storage->material_free(scene_globals.overdraw_material);
	RSG::material_storage->shader_free(scene_globals.overdraw_shader);
	if (scene_globals.shadow_splits_material.is_valid()) {
		RSG::material_storage->material_free(scene_globals.shadow_splits_material);
		RSG::material_storage->shader_free(scene_globals.shadow_splits_shader);
	}

	// Sky Shader
	GLES3::MaterialStorage::get_singleton()->shaders.sky_shader.version_free(sky_globals.shader_default_version);
	RSG::material_storage->material_free(sky_globals.default_material);
	RSG::material_storage->shader_free(sky_globals.default_shader);
	RSG::material_storage->material_free(sky_globals.fog_material);
	RSG::material_storage->shader_free(sky_globals.fog_shader);
	GLES3::Utilities::get_singleton()->buffer_free_data(sky_globals.screen_triangle);
	glDeleteVertexArrays(1, &sky_globals.screen_triangle_array);
	GLES3::Utilities::get_singleton()->buffer_free_data(sky_globals.directional_light_buffer);
	memdelete_arr(sky_globals.directional_lights);
	memdelete_arr(sky_globals.last_frame_directional_lights);

	// UBOs
	for (const MultiDrawBuffer &buffer : multi_draw_buffers) {
		if (buffer.ubo != 0) {
			GLES3::Utilities::get_singleton()->buffer_free_data(buffer.ubo);
		}
	}
	if (scene_state.ubo_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.ubo_buffer);
	}

	if (scene_state.prev_ubo_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.prev_ubo_buffer);
	}

	if (scene_state.multiview_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.multiview_buffer);
	}

	if (scene_state.prev_multiview_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.prev_multiview_buffer);
	}

	if (reflection_probe_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(reflection_probe_buffer);
	}
	if (scene_state.camera_effects_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.camera_effects_buffer);
	}
	if (scene_state.tonemap_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(scene_state.tonemap_buffer);
	}

	singleton = nullptr;
}

#endif // GLES3_ENABLED
