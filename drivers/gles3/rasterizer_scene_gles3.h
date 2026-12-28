/**************************************************************************/
/*  rasterizer_scene_gles3.h                                              */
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

#ifdef GLES3_ENABLED

#include "core/math/projection.h"
#include "core/templates/paged_allocator.h"
#include "core/templates/rid_owner.h"
#include "core/templates/self_list.h"
#include "drivers/gles3/effects/auto_exposure.h"
#include "drivers/gles3/effects/camera_finish.h"
#include "drivers/gles3/effects/cubemap_filter.h"
#include "drivers/gles3/effects/depth_of_field.h"
#include "drivers/gles3/effects/light_shafts.h"
#include "drivers/gles3/effects/ssao.h"
#include "drivers/gles3/effects/volumetric_fog.h"
#include "drivers/gles3/storage/light_storage.h"
#include "drivers/gles3/storage/material_storage.h"
#include "drivers/gles3/storage/multi_draw_arena.h"
#include "servers/rendering/renderer_scene_render.h"
#include "servers/rendering/rendering_server_enums.h"
#include "servers/rendering/rendering_server_types.h"

class RenderSceneBuffersGLES3;

enum RenderListType {
	RENDER_LIST_OPAQUE, //used for opaque objects
	RENDER_LIST_ALPHA, //used for transparent objects
	RENDER_LIST_SECONDARY, //used for shadows and other objects
	RENDER_LIST_MAX
};

enum PassMode {
	PASS_MODE_COLOR,
	PASS_MODE_COLOR_TRANSPARENT,
	PASS_MODE_SHADOW,
	PASS_MODE_DEPTH,
	PASS_MODE_MATERIAL,
	PASS_MODE_MOTION_VECTORS,
};

// These should share as much as possible with SkyUniform Location
enum SceneUniformLocation {
	SCENE_TONEMAP_UNIFORM_LOCATION,
	SCENE_EMPTY3, // Unused, but free to be used by a new one. Left here to avoid renumbering everything in the shader
	SCENE_DATA_UNIFORM_LOCATION,
	SCENE_MATERIAL_UNIFORM_LOCATION,
	SCENE_EMPTY1, // Unused, put here to avoid conflicts with SKY_DIRECTIONAL_LIGHT_UNIFORM_LOCATION.
	SCENE_OMNILIGHT_UNIFORM_LOCATION,
	SCENE_SPOTLIGHT_UNIFORM_LOCATION,
	SCENE_AREALIGHT_UNIFORM_LOCATION,
	SCENE_DIRECTIONAL_LIGHT_UNIFORM_LOCATION,
	SCENE_MULTIVIEW_UNIFORM_LOCATION,
	SCENE_POSITIONAL_SHADOW_UNIFORM_LOCATION,
	SCENE_DIRECTIONAL_SHADOW_UNIFORM_LOCATION,
	SCENE_EMPTY2, // Unused, put here to avoid conflicts with SKY_MULTIVIEW_UNIFORM_LOCATION.
	SCENE_PREV_DATA_UNIFORM_LOCATION,
	SCENE_PREV_MULTIVIEW_UNIFORM_LOCATION,
	SCENE_DECAL_DATA,
};

// The post pass's CameraEffects buffer (effects/camera_effects_inc.glsl): past every scene, sky and canvas binding, so
// nothing else ever rebinds it.
static constexpr GLuint CAMERA_EFFECTS_UNIFORM_LOCATION = 16;
// The view's reflection probes, where an object blends more than two (17 is the multi-draw block).
static constexpr GLuint REFLECTION_PROBE_UNIFORM_LOCATION = 18;

enum SkyUniformLocation {
	SKY_TONEMAP_UNIFORM_LOCATION,
	SKY_EMPTY12, // Unused, but free to be used by a new one. Left here to avoid renumbering everything in the shader
	SKY_EMPTY1, // Unused, put here to avoid conflicts with SCENE_DATA_UNIFORM_LOCATION.
	SKY_MATERIAL_UNIFORM_LOCATION,
	SKY_DIRECTIONAL_LIGHT_UNIFORM_LOCATION,
	SKY_EMPTY2, // Unused, put here to avoid conflicts with SCENE_OMNILIGHT_UNIFORM_LOCATION.
	SKY_EMPTY3, // Unused, put here to avoid conflicts with SCENE_SPOTLIGHT_UNIFORM_LOCATION.
	SKY_EMPTY4, // Unused, put here to avoid conflicts with SCENE_AREALIGHT_UNIFORM_LOCATION.
	SKY_EMPTY5, // Unused, put here to avoid conflicts with SCENE_DIRECTIONAL_LIGHT_UNIFORM_LOCATION.
	SKY_EMPTY6, // Unused, put here to avoid conflicts with SCENE_MULTIVIEW_UNIFORM_LOCATION.
	SKY_EMPTY7, // Unused, put here to avoid conflicts with SCENE_POSITIONAL_SHADOW_UNIFORM_LOCATION.
	SKY_EMPTY8, // Unused, put here to avoid conflicts with SCENE_DIRECTIONAL_SHADOW_UNIFORM_LOCATION.
	SKY_MULTIVIEW_UNIFORM_LOCATION,
	SKY_EMPTY9, // Unused, put here to avoid conflicts with SCENE_PREV_DATA_UNIFORM_LOCATION.
	SKY_EMPTY10, // Unused, put here to avoid conflicts with SCENE_PREV_MULTIVIEW_UNIFORM_LOCATION.
	SKY_EMPTY11, // Unused, put here to avoid conflicts with SCENE_DECAL_DATA.
};

struct RenderDataGLES3 {
	Ref<RenderSceneBuffersGLES3> render_buffers;
	bool transparent_bg = false;
	bool use_dof = false;
	bool use_auto_exposure = false;
	Rect2i render_region;

	Transform3D cam_transform;
	Transform3D inv_cam_transform;
	Projection cam_projection;
	bool cam_orthogonal = false;
	uint32_t camera_visible_layers = 0xFFFFFFFF;

	// For billboards to cast correct shadows.
	Transform3D main_cam_transform;

	// For stereo rendering
	uint32_t view_count = 1;
	Vector3 view_eye_offset[RendererSceneRender::MAX_RENDER_VIEWS];
	Projection view_projection[RendererSceneRender::MAX_RENDER_VIEWS];

	float z_near = 0.0;
	float z_far = 0.0;

	const PagedArray<RenderGeometryInstance *> *instances = nullptr;
	const PagedArray<RID> *lights = nullptr;
	const PagedArray<RID> *reflection_probes = nullptr;
	const PagedArray<RID> *lightmaps = nullptr;
	RID environment;
	RID camera_attributes;
	RID shadow_atlas;
	RID reflection_atlas;
	RID reflection_probe;
	int reflection_probe_pass = 0;

	float lod_distance_multiplier = 0.0;
	float screen_mesh_lod_threshold = 0.0;

	uint32_t directional_light_count = 0;
	uint32_t directional_shadow_count = 0;

	uint32_t spot_light_count = 0;
	uint32_t omni_light_count = 0;
	uint32_t area_light_count = 0;

	float luminance_multiplier = 1.0;

	RenderingServerTypes::RenderInfo *render_info = nullptr;

	/* Shadow data */
	const RendererSceneRender::RenderShadowData *render_shadows = nullptr;
	int render_shadow_count = 0;
};

class RasterizerCanvasGLES3;

class RasterizerSceneGLES3 : public RendererSceneRender {
private:
	// In a browser where a program cannot be left compiling in the background (ShaderGLES3::compile_ahead is false: no
	// KHR_parallel_shader_compile, as in Firefox, or wait_for_shaders), a program built when a light first reaches an object
	// stalls the frame: lights, probes and decals are then chosen by what the view holds. Elsewhere, native drivers
	// included, each object takes the program for what touches it (where programs compile in the background, a stand-in
	// draws it meanwhile). Choosing by view runs the lighting code on every pixel, which only the browser stall pays for.
	static _FORCE_INLINE_ bool _chooses_variants_per_view() {
#ifdef WEB_ENABLED
		return !ShaderGLES3::compile_ahead;
#else
		return false;
#endif
	}

	static RasterizerSceneGLES3 *singleton;
	RSE::ViewportDebugDraw debug_draw = RSE::VIEWPORT_DEBUG_DRAW_DISABLED;
	uint64_t scene_pass = 0;

	template <typename T>
	struct InstanceSort {
		float depth;
		T *instance = nullptr;
		bool operator<(const InstanceSort &p_sort) const {
			return depth < p_sort.depth;
		}
	};

	struct SceneGlobals {
		RID default_material;
		RID default_shader;
		RID overdraw_material;
		RID overdraw_shader;
		// Made the first time the "PSSM splits" debug view is used.
		RID shadow_splits_material;
		RID shadow_splits_shader;
	} scene_globals;

	GLES3::SceneMaterialData *default_material_data_ptr = nullptr;
	GLES3::SceneMaterialData *overdraw_material_data_ptr = nullptr;
	GLES3::SceneMaterialData *shadow_splits_material_data_ptr = nullptr;

	struct LTC {
		RID lut1_texture;
		RID lut2_texture;
	} ltc;

	/* LIGHT INSTANCE */

	struct LightData {
		float position[3];
		float inv_radius;

		float direction[3]; // Only used by SpotLight
		float size;

		float color[3];
		float attenuation;

		float inv_spot_attenuation;
		float cos_spot_angle;
		float specular_amount;
		float shadow_opacity;

		float flicker[3]; // Omni and spot only, for a rolling shutter: swing, phase, phase across the frame.
		uint32_t bake_mode;

		// Area lights: the sides (4th is padding). Omni and spot lights: the projector's rect in the decal atlas, then
		// the light's right axis in view space and its specular size.
		float area_width[4];
		float area_height[4];
	};
	static_assert(sizeof(LightData) % 16 == 0, "LightData size must be a multiple of 16 bytes");

	struct DirectionalLightData {
		float direction[3];
		float energy;

		float color[3];
		float size;

		uint32_t enabled : 1; // For use by SkyShaders
		uint32_t bake_mode : 2;
		float shadow_opacity;
		float specular;
		uint32_t mask;
	};
	static_assert(sizeof(DirectionalLightData) % 16 == 0, "DirectionalLightData size must be a multiple of 16 bytes");

	struct ShadowData {
		float shadow_matrix[16];

		float light_position[3];
		float shadow_normal_bias;

		float pad[3];
		float shadow_filter_step; // In UV of the shadow map, or on the face of an omni light's cube.
	};
	static_assert(sizeof(ShadowData) % 16 == 0, "ShadowData size must be a multiple of 16 bytes");

	struct DirectionalShadowData {
		float direction[3];
		float shadow_filter_step; // In UV of the shadow map, or on the face of an omni light's cube.
		float shadow_normal_bias[4];
		float shadow_split_offsets[4];
		float shadow_matrices[4][16];
		float fade_from;
		float fade_to;
		uint32_t blend_splits; // Not exposed to the shader.
		uint32_t pad;
	};
	static_assert(sizeof(DirectionalShadowData) % 16 == 0, "DirectionalShadowData size must be a multiple of 16 bytes");

	class GeometryInstanceGLES3;

	// Cached data for drawing surfaces
	struct GeometryInstanceSurface {
		enum {
			FLAG_PASS_DEPTH = 1,
			FLAG_PASS_OPAQUE = 2,
			FLAG_PASS_ALPHA = 4,
			FLAG_PASS_SHADOW = 8,
			// The depth pre-pass may draw it with the default material too: see _get_depth_shader().
			FLAG_USES_SHARED_DEPTH_MATERIAL = 16,
			FLAG_USES_SHARED_SHADOW_MATERIAL = 128,
			FLAG_USES_SCREEN_TEXTURE = 2048,
			FLAG_USES_DEPTH_TEXTURE = 4096,
			FLAG_USES_NORMAL_TEXTURE = 8192,
			FLAG_USES_DOUBLE_SIDED_SHADOWS = 16384,
			FLAG_USES_STENCIL = 32768,
		};

		union {
			struct {
				uint64_t sort_key1;
				uint64_t sort_key2;
			};
			struct {
				uint64_t lod_index : 8;
				uint64_t surface_index : 8;
				uint64_t geometry_id : 32;
				uint64_t material_id_low : 16;

				uint64_t material_id_hi : 16;
				uint64_t shader_id : 32;
				// What touches the object: see _get_program_key(). Zero without a depth pre-pass.
				// SortByKey compares it last.
				uint64_t program_key : 4;
				uint64_t depth_layer : 4;
				uint64_t priority : 8;
			};
		} sort;

		RSE::PrimitiveType primitive = RSE::PRIMITIVE_MAX;
		uint32_t flags = 0;
		uint32_t surface_index = 0;
		uint32_t lod_index = 0;
		uint32_t index_count = 0;
		int32_t light_pass_index = -1;
		bool finished_base_pass = false;

		void *surface = nullptr;
		GLES3::SceneShaderData *shader = nullptr;
		GLES3::SceneMaterialData *material = nullptr;

		void *surface_shadow = nullptr;
		GLES3::SceneShaderData *shader_shadow = nullptr;
		GLES3::SceneMaterialData *material_shadow = nullptr;

		GeometryInstanceSurface *next = nullptr;
		GeometryInstanceGLES3 *owner = nullptr;
	};

	struct GeometryInstanceLightmapSH {
		Color sh[9];
	};

	class GeometryInstanceGLES3 : public RenderGeometryInstanceBase {
	public:
		//used during rendering
		bool store_transform_cache = true;

		// For a sun's kept far splits, which must be drawn again when a caster in them changes.
		uint64_t shadow_change = 0; // Unique to the last change.
		bool shadow_changed_since_made = false;
		bool shadow_animated = false; // Its shadow can change without the instance being told.

		// Used for generating motion vectors.
		Transform3D prev_transform;
		bool is_prev_transform_stored = false;

		int32_t instance_count = 0;

		bool can_sdfgi = false;
		bool using_projectors = false;
		bool using_softshadows = false;

		struct LightPass {
			int32_t light_id = -1; // Position in the light uniform buffer.
			int32_t shadow_id = -1; // Position in the shadow uniform buffer.
			RID light_instance_rid;
			bool is_omni = false;
			float score = 0.0; // Lower matters more; only set when the passes are capped.

			bool operator<(const LightPass &p_other) const {
				return score < p_other.score || (score == p_other.score && light_id < p_other.light_id);
			}
		};

		LocalVector<LightPass> light_passes;

		uint32_t paired_omni_light_count = 0;
		uint32_t paired_spot_light_count = 0;
		uint32_t paired_area_light_count = 0;
		LocalVector<RID> paired_omni_lights;
		LocalVector<RID> paired_spot_lights;
		LocalVector<RID> paired_area_lights;
		LocalVector<uint32_t> omni_light_gl_cache;
		LocalVector<uint32_t> spot_light_gl_cache;
		LocalVector<uint32_t> area_light_gl_cache;

		LocalVector<RID> paired_reflection_probes;
		LocalVector<RID> reflection_probe_rid_cache;
		// What the lists above were built from; 0 after new pairs.
		uint64_t light_list_version = 0;
		uint64_t probe_list_key = 0;
		uint32_t probe_list_layer_mask = 0;

		uint32_t decals_count = 0;
		int32_t decals[MAX_DECAL_CULL];

		RID lightmap_instance;
		bool uses_lightmap = false;
		Rect2 lightmap_uv_scale;
		uint32_t lightmap_slice_index;
		GeometryInstanceLightmapSH *lightmap_sh = nullptr;

		// Used during setup.
		GeometryInstanceSurface *surface_caches = nullptr;
		SelfList<GeometryInstanceGLES3> dirty_list_element;

		GeometryInstanceGLES3() :
				dirty_list_element(this) {}

		virtual void _mark_dirty() override;
		virtual void set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) override;
		virtual void set_use_lightmap(RID p_lightmap_instance, const Rect2 &p_lightmap_uv_scale, int p_lightmap_slice_index) override;
		virtual void set_lightmap_capture(const Color *p_sh9) override;

		virtual void clear_light_instances() override;
		virtual void pair_light_instance(const RID p_light_instance, RSE::LightType light_type, uint32_t placement_idx) override;
		virtual void pair_reflection_probe_instances(const RID *p_reflection_probe_instances, uint32_t p_reflection_probe_instance_count) override;
		virtual void pair_decal_instances(const RID *p_decal_instances, uint32_t p_decal_instance_count) override;
		virtual void pair_voxel_gi_instances(const RID *p_voxel_gi_instances, uint32_t p_voxel_gi_instance_count) override {}

		virtual void set_softshadow_projector_pairing(bool p_softshadow, bool p_projector) override {}
	};

	virtual uint32_t get_max_lights_total() override;
	virtual uint32_t get_max_lights_per_mesh() override;

	enum {
		INSTANCE_DATA_FLAGS_DYNAMIC = 1 << 3,
		INSTANCE_DATA_FLAGS_NON_UNIFORM_SCALE = 1 << 4,
		INSTANCE_DATA_FLAG_USE_GI_BUFFERS = 1 << 5,
		INSTANCE_DATA_FLAG_USE_LIGHTMAP_CAPTURE = 1 << 7,
		INSTANCE_DATA_FLAG_USE_LIGHTMAP = 1 << 8,
		INSTANCE_DATA_FLAG_USE_SH_LIGHTMAP = 1 << 9,
		INSTANCE_DATA_FLAG_USE_VOXEL_GI = 1 << 10,
		INSTANCE_DATA_FLAG_PARTICLES = 1 << 11,
		INSTANCE_DATA_FLAG_MULTIMESH = 1 << 12,
		INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D = 1 << 13,
		INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR = 1 << 14,
		INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA = 1 << 15,
		// How much of the object a fade takes away, so one that isn't fading keeps the flags it had. scene.glsl reads it.
		INSTANCE_DATA_FLAGS_FADE_SHIFT = 24,
	};

	static void _geometry_instance_dependency_changed(Dependency::DependencyChangedNotification p_notification, DependencyTracker *p_tracker);
	static void _geometry_instance_dependency_deleted(const RID &p_dependency, DependencyTracker *p_tracker);

	SelfList<GeometryInstanceGLES3>::List geometry_instance_dirty_list;

	// Use PagedAllocator instead of RID to maximize performance
	PagedAllocator<GeometryInstanceGLES3> geometry_instance_alloc;
	PagedAllocator<GeometryInstanceSurface> geometry_instance_surface_alloc;

	void _geometry_instance_add_surface_with_material(GeometryInstanceGLES3 *ginstance, uint32_t p_surface, GLES3::SceneMaterialData *p_material, uint32_t p_material_id, uint32_t p_shader_id, RID p_mesh);
	void _geometry_instance_add_surface_with_material_chain(GeometryInstanceGLES3 *ginstance, uint32_t p_surface, GLES3::SceneMaterialData *p_material, RID p_mat_src, RID p_mesh);
	void _geometry_instance_add_surface(GeometryInstanceGLES3 *ginstance, uint32_t p_surface, RID p_material, RID p_mesh);
	void _geometry_instance_update(RenderGeometryInstance *p_geometry_instance);
	void _update_dirty_geometry_instances();

	struct SceneState {
		// The `object_data` words of the draw being sent, sized for the most lights a draw can have.
		LocalVector<uint32_t> object_data;

		struct UBO {
			float projection_matrix[16];
			float inv_projection_matrix[16];
			float inv_view_matrix[16];
			float view_matrix[16];

			float main_cam_inv_view_matrix[16];

			float viewport_size[2];
			float screen_pixel_size[2];

			float ambient_light_color_energy[4];

			float reflection_color[3];
			uint32_t use_reflection_color = 0;

			float ambient_color_sky_mix;
			uint32_t directional_shadow_count;
			float emissive_exposure_normalization;
			uint32_t use_ambient_light = 0;

			uint32_t use_ambient_cubemap = 0;
			uint32_t use_reflection_cubemap = 0;
			float fog_aerial_perspective;
			float time;

			float radiance_inverse_xform[12];

			uint32_t directional_light_count;
			float z_far;
			float z_near;
			float IBL_exposure_normalization;

			uint32_t fog_enabled;
			uint32_t fog_mode;
			float fog_density;
			float fog_height;

			float fog_height_density;
			float fog_depth_curve;
			float fog_sun_scatter;
			float fog_depth_begin;

			float fog_light_color[3];
			float fog_depth_end;

			float shadow_bias;
			float luminance_multiplier;
			uint32_t camera_visible_layers;
			bool pancake_shadows;

			// Micro shadows (Environment.micro_shadows_*): opacity, 0 when off.
			float micro_shadow_opacity;
			// Screen-space roughness limiter; the amount is 0 when it is off.
			float roughness_limiter_amount;
			float roughness_limiter_limit;
			// The mipmap holding the roughest reflections (task 889): of the sky's radiance in the low 16 bits, of the
			// reflection probes' in the high 16 bits. One word, as the block has no other to spare.
			uint32_t roughness_max_lods;

			// The sky's ambient light as spherical harmonics. Zero here: copied in on the GPU from the sky's buffer.
			float sky_ambient_sh[GLES3::CubemapFilter::IRRADIANCE_SH_COUNT][4] = {};

			float volumetric_fog_frustum[4] = {};
			float volumetric_fog_grid[4] = {};
			float volumetric_fog_z[4] = {};
			float volumetric_fog_center[4] = {};
		};
		static_assert(sizeof(UBO) % 16 == 0, "Scene UBO size must be a multiple of 16 bytes");
		static_assert(sizeof(UBO) < 16384, "Scene UBO size must be 16384 bytes or smaller");

		struct MultiviewUBO {
			float projection_matrix_view[RendererSceneRender::MAX_RENDER_VIEWS][16];
			float inv_projection_matrix_view[RendererSceneRender::MAX_RENDER_VIEWS][16];
			float eye_offset[RendererSceneRender::MAX_RENDER_VIEWS][4];
			// Current view being rendered. Used when emulating multiview by
			// rendering once per view (when the GPU doesn't support multiview).
			uint32_t view_index = 0;
			uint32_t pad[3];
		};
		static_assert(sizeof(MultiviewUBO) % 16 == 0, "Multiview UBO size must be a multiple of 16 bytes");
		static_assert(sizeof(MultiviewUBO) < 16384, "MultiviewUBO size must be 16384 bytes or smaller");

		struct TonemapUBO {
			float exposure = 1.0;
			int32_t tonemapper = 0;
			int32_t pad = 0;
			int32_t pad2 = 0;
			float tonemapper_params[4] = { 0.0, 0.0, 0.0, 0.0 };
			float brightness = 1.0;
			float contrast = 1.0;
			float saturation = 1.0;
			int32_t pad3 = 0;
			float white_balance[4] = { 1.0, 1.0, 1.0, 0.0 }; // xyz: Bradford cone gains; w: 1.0 when enabled.
			uint32_t grain = 0; // Packed CameraAttributes grain (RendererCameraAttributes::camera_attributes_get_grain_packed()).
			uint32_t camera_lut = 0; // Packed CameraAttributes LUT (RendererCameraAttributes::camera_attributes_get_lut_packed()).
			int32_t pad5 = 0;
			int32_t pad6 = 0;
			// The Custom tonemapper's curve (RendererEnvironmentStorage::tonemap_custom_compute_curve()).
			float tonemap_custom[3][4] = {};
			float tonemap_custom_grade[4] = {};
			float tonemap_custom_sweeteners[4] = {};
			float scene_grading[15][4] = {}; // The Environment's scene grade (scene_grading_inc.glsl).
		};
		static_assert(sizeof(TonemapUBO) % 16 == 0, "Tonemap UBO size must be a multiple of 16 bytes");

		UBO data;
		UBO prev_data;
		GLuint ubo_buffer = 0;
		GLuint prev_ubo_buffer = 0;
		MultiviewUBO multiview_data;
		MultiviewUBO prev_multiview_data;
		GLuint multiview_buffer = 0;
		GLuint prev_multiview_buffer = 0;
		GLuint tonemap_buffer = 0;
		TonemapUBO tonemap_uploaded; // What tonemap_buffer holds.
		// _render_shadows' lists of indices into the frame's shadows, kept between calls for their memory.
		LocalVector<int> cube_shadows_scratch;
		LocalVector<int> other_shadows_scratch;
		LocalVector<int> directional_shadows_scratch;
		GLuint camera_effects_buffer = 0; // CameraEffectsUBO, for the post pass (effects/camera_effects_inc.glsl).

		int prev_data_state = 0; // 0 = Motion vectors not used, 1 = use data (first frame only), 2 = use previous data

		bool used_depth_prepass = false;
		// What this frame's depth pre-pass and base colour passes are specialised with before anything of an instance.
		uint64_t depth_pass_specialization = 0;
		uint64_t color_pass_specialization = 0;
		// Set by _setup_lights() for the view: an omni or spot light in it has a projector texture, and one has a specular
		// size or a flicker seen by a rolling shutter.
		bool using_light_projectors = false;
		bool light_projectors_were_used = false; // Set for good by the first view with one.
		bool using_light_extras = false;
		// The decal atlas holds the projectors too: with decals in the view their filter is used, else the projectors'.
		RSE::DecalFilter atlas_filter = RSE::DECAL_FILTER_LINEAR_MIPMAPS;

		// Environment.ssao_light_affect and ssao_ao_channel_affect, for the USE_SSAO programs of this frame.
		float ssao_light_affect = 0.0f;
		// This view's volumetric fog atlas (0 without), for the scene and sky programs.
		GLuint volumetric_fog_texture = 0;
		bool volumetric_fog_was_used = false; // Set for good by the first frame with it, as with ambient occlusion.
		float directional_fog_energy[RendererSceneRender::MAX_DIRECTIONAL_LIGHTS] = {};
		bool area_lights_were_used = false; // Set for good by the first view with one.
		bool ssao_was_used = false; // Set for good by the first frame with ambient occlusion.
		float ssao_ao_channel_affect = 0.0f;

		GLES3::SceneShaderData::BlendMode current_blend_mode = GLES3::SceneShaderData::BLEND_MODE_MIX;
		RSE::CullMode cull_mode = RSE::CULL_MODE_BACK;
		GLenum current_depth_function = GL_GEQUAL;

		bool current_blend_enabled = false;
		bool current_alpha_to_coverage_enabled = false;
		bool current_depth_draw_enabled = false;
		bool current_depth_test_enabled = false;
		bool current_scissor_test_enabled = false;

		void reset_gl_state() {
			glDisable(GL_BLEND);
			current_blend_enabled = false;

			glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
			current_alpha_to_coverage_enabled = false;

			glDisable(GL_SCISSOR_TEST);
			current_scissor_test_enabled = false;

			glCullFace(GL_BACK);
			glEnable(GL_CULL_FACE);
			cull_mode = RSE::CULL_MODE_BACK;

			glDepthMask(GL_FALSE);
			current_depth_draw_enabled = false;
			glDisable(GL_DEPTH_TEST);
			current_depth_test_enabled = false;

			glDepthFunc(GL_GEQUAL);
			current_depth_function = GL_GEQUAL;

			glDisable(GL_STENCIL_TEST);
			current_stencil_test_enabled = false;
			glStencilMask(255);
			current_stencil_write_mask = 255;
			glStencilFunc(GL_ALWAYS, 0, 255);
			current_stencil_compare = GL_ALWAYS;
			current_stencil_reference = 0;
			current_stencil_compare_mask = 255;
		}

		void set_gl_cull_mode(RSE::CullMode p_mode) {
			if (cull_mode != p_mode) {
				if (p_mode == RSE::CULL_MODE_DISABLED) {
					glDisable(GL_CULL_FACE);
				} else {
					if (cull_mode == RSE::CULL_MODE_DISABLED) {
						// Last time was disabled, so enable and set proper face.
						glEnable(GL_CULL_FACE);
					}
					glCullFace(p_mode == RSE::CULL_MODE_FRONT ? GL_FRONT : GL_BACK);
				}
				cull_mode = p_mode;
			}
		}

		void enable_gl_blend(bool p_enabled) {
			if (current_blend_enabled != p_enabled) {
				if (p_enabled) {
					glEnable(GL_BLEND);
				} else {
					glDisable(GL_BLEND);
				}
				current_blend_enabled = p_enabled;
			}
		}

		void enable_gl_alpha_to_coverage(bool p_enabled) {
			if (current_alpha_to_coverage_enabled != p_enabled) {
				if (p_enabled) {
					glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
				} else {
					glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
				}
				current_alpha_to_coverage_enabled = p_enabled;
			}
		}

		void enable_gl_scissor_test(bool p_enabled) {
			if (current_scissor_test_enabled != p_enabled) {
				if (p_enabled) {
					glEnable(GL_SCISSOR_TEST);
				} else {
					glDisable(GL_SCISSOR_TEST);
				}
				current_scissor_test_enabled = p_enabled;
			}
		}

		void enable_gl_depth_draw(bool p_enabled) {
			if (current_depth_draw_enabled != p_enabled) {
				glDepthMask(p_enabled ? GL_TRUE : GL_FALSE);
				current_depth_draw_enabled = p_enabled;
			}
		}

		void enable_gl_depth_test(bool p_enabled) {
			if (current_depth_test_enabled != p_enabled) {
				if (p_enabled) {
					glEnable(GL_DEPTH_TEST);
				} else {
					glDisable(GL_DEPTH_TEST);
				}
				current_depth_test_enabled = p_enabled;
			}
		}

		void set_gl_depth_func(GLenum p_depth_func) {
			if (current_depth_function != p_depth_func) {
				glDepthFunc(p_depth_func);
				current_depth_function = p_depth_func;
			}
		}

		void enable_gl_stencil_test(bool p_enabled) {
			if (current_stencil_test_enabled != p_enabled) {
				if (p_enabled) {
					glEnable(GL_STENCIL_TEST);
				} else {
					glDisable(GL_STENCIL_TEST);
				}
				current_stencil_test_enabled = p_enabled;
			}
		}

		void set_gl_stencil_func(GLenum p_compare, GLint p_reference, GLenum p_compare_mask) {
			if (current_stencil_compare != p_compare || current_stencil_reference != p_reference || current_stencil_compare_mask != p_compare_mask) {
				glStencilFunc(p_compare, p_reference, p_compare_mask);
				current_stencil_compare = p_compare;
				current_stencil_reference = p_reference;
				current_stencil_compare_mask = p_compare_mask;
			}
		}

		void set_gl_stencil_write_mask(GLuint p_mask) {
			if (current_stencil_write_mask != p_mask) {
				glStencilMask(p_mask);
				current_stencil_write_mask = p_mask;
			}
		}

		void set_gl_stencil_op(GLenum p_op_fail, GLenum p_op_dpfail, GLenum p_op_dppass) {
			if (current_stencil_op_fail != p_op_fail || current_stencil_op_dpfail != p_op_dpfail || current_stencil_op_dppass != p_op_dppass) {
				glStencilOp(p_op_fail, p_op_dpfail, p_op_dppass);
				current_stencil_op_fail = p_op_fail;
				current_stencil_op_dpfail = p_op_dpfail;
				current_stencil_op_dppass = p_op_dppass;
			}
		}

		GLenum current_stencil_compare = GL_ALWAYS;
		GLuint current_stencil_compare_mask = 255;
		GLuint current_stencil_write_mask = 255;
		GLint current_stencil_reference = 0;
		GLenum current_stencil_op_fail = GL_KEEP;
		GLenum current_stencil_op_dpfail = GL_KEEP;
		GLenum current_stencil_op_dppass = GL_KEEP;
		bool current_stencil_test_enabled = false;

		bool texscreen_copied = false;
		bool used_screen_texture = false;

		bool used_screen_texture_mipmaps = false; // By a visible material, so the copy's levels are drawn.
		bool screen_texture_has_mipmaps = false; // The bound copy has levels to sample.
		bool used_normal_texture = false;
		bool used_depth_texture = false;
		bool used_opaque_stencil = false;
		bool used_prepass_alpha = false; // A surface of the transparent pass that the depth pre-pass draws too.

		LightData *omni_lights = nullptr;
		LightData *spot_lights = nullptr;
		LightData *area_lights = nullptr;
		ShadowData *positional_shadows = nullptr;

		LocalVector<InstanceSort<GLES3::LightInstance>> omni_light_sort;
		LocalVector<InstanceSort<GLES3::LightInstance>> spot_light_sort;
		LocalVector<InstanceSort<GLES3::LightInstance>> area_light_sort;
		GLuint omni_light_buffer = 0;
		GLuint spot_light_buffer = 0;
		GLuint area_light_buffer = 0;
		GLuint positional_shadow_buffer = 0;
		uint32_t omni_light_count = 0;
		uint32_t spot_light_count = 0;
		uint32_t area_light_count = 0;
		// Whether the view being drawn has omni and spot lights that the base pass loops over (area lights always are).
		bool base_pass_has_omni = false;
		bool base_pass_has_spot = false;
		RSE::ShadowQuality positional_shadow_quality = RSE::ShadowQuality::SHADOW_QUALITY_SOFT_LOW;

		DirectionalLightData *directional_lights = nullptr;
		GLuint directional_light_buffer = 0;
		DirectionalShadowData *directional_shadows = nullptr;
		GLuint directional_shadow_buffer = 0;
		RSE::ShadowQuality directional_shadow_quality = RSE::ShadowQuality::SHADOW_QUALITY_SOFT_LOW;

		uint64_t view_stamp = 0; // One per _setup_lights() call.
		uint64_t light_list_version = 1; // Moves on when light_list_signature changes.
		LocalVector<uint64_t> light_list_signature;
		LocalVector<uint64_t> light_list_signature_next;

		// The bytes last written to each light and shadow buffer.
		LocalVector<uint8_t> omni_lights_sent;
		LocalVector<uint8_t> spot_lights_sent;
		LocalVector<uint8_t> area_lights_sent;
		LocalVector<uint8_t> positional_shadows_sent;
		LocalVector<uint8_t> directional_lights_sent;
		LocalVector<uint8_t> directional_shadows_sent;
	} scene_state;

	struct RenderListParameters {
		GeometryInstanceSurface **elements = nullptr;
		int element_count = 0;
		bool reverse_cull = false;
		uint64_t spec_constant_base_flags = 0;
		bool force_wireframe = false;
		Vector2 uv_offset = Vector2(0, 0);

		RenderListParameters(GeometryInstanceSurface **p_elements, int p_element_count, bool p_reverse_cull, uint64_t p_spec_constant_base_flags, bool p_force_wireframe = false, Vector2 p_uv_offset = Vector2()) {
			elements = p_elements;
			element_count = p_element_count;
			reverse_cull = p_reverse_cull;
			spec_constant_base_flags = p_spec_constant_base_flags;
			force_wireframe = p_force_wireframe;
			uv_offset = p_uv_offset;
		}
	};

	struct RenderList {
		LocalVector<GeometryInstanceSurface *> elements;

		void clear() {
			elements.clear();
		}

		//should eventually be replaced by radix

		struct SortByKey {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurface *A, const GeometryInstanceSurface *B) const {
				if (!_chooses_variants_per_view()) {
					// The object picks the program: the program key is above the mesh, so that programs change less often.
					return (A->sort.sort_key2 == B->sort.sort_key2) ? (A->sort.sort_key1 < B->sort.sort_key1) : (A->sort.sort_key2 < B->sort.sort_key2);
				}
				// The program key comes last: objects with the same mesh and material stay next to each other, where
				// _build_draw_runs() looks for them, and among them those lit alike.
				const uint64_t mask = ~(uint64_t(0xF) << 48); // sort.program_key.
				const uint64_t a2 = A->sort.sort_key2 & mask;
				const uint64_t b2 = B->sort.sort_key2 & mask;
				if (a2 != b2) {
					return a2 < b2;
				}
				return (A->sort.sort_key1 == B->sort.sort_key1) ? (A->sort.program_key < B->sort.program_key) : (A->sort.sort_key1 < B->sort.sort_key1);
			}
		};

		void sort_by_key() {
			SortArray<GeometryInstanceSurface *, SortByKey> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		void sort_by_key_range(uint32_t p_from, uint32_t p_size) {
			SortArray<GeometryInstanceSurface *, SortByKey> sorter;
			sorter.sort(elements.ptr() + p_from, p_size);
		}

		struct SortByDepth {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurface *A, const GeometryInstanceSurface *B) const {
				return (A->owner->depth < B->owner->depth);
			}
		};

		void sort_by_depth() { //used for shadows

			SortArray<GeometryInstanceSurface *, SortByDepth> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		struct SortByReverseDepthAndPriority {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurface *A, const GeometryInstanceSurface *B) const {
				return (A->sort.priority == B->sort.priority) ? (A->owner->depth > B->owner->depth) : (A->sort.priority < B->sort.priority);
			}
		};

		void sort_by_reverse_depth_and_priority() { //used for alpha

			SortArray<GeometryInstanceSurface *, SortByReverseDepthAndPriority> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		_FORCE_INLINE_ void add_element(GeometryInstanceSurface *p_element) {
			elements.push_back(p_element);
		}
	};

	RenderList render_list[RENDER_LIST_MAX];

	RSE::DecalFilter decals_filter = RSE::DECAL_FILTER_LINEAR_MIPMAPS;
	RSE::LightProjectorFilter light_projector_filter = RSE::LIGHT_PROJECTOR_FILTER_LINEAR_MIPMAPS;

	void _update_scene_ubo(GLuint &p_ubo_buffer, GLuint p_index, uint32_t p_size, const void *p_source_data, String p_name = "");

	void _setup_lights(const RenderDataGLES3 *p_render_data, bool p_using_shadows, uint32_t &r_directional_light_count, uint32_t &r_omni_light_count, uint32_t &r_spot_light_count, uint32_t &r_area_light_count, uint32_t &r_directional_shadow_count);
	void _bind_global_shader_parameters();
	void _bind_pass_texture(int p_from_last, GLenum p_target, GLuint p_texture);
	static bool _uniform_data_changed(LocalVector<uint8_t> &r_sent, const void *p_data, uint32_t p_size);
	void _setup_environment(const RenderDataGLES3 *p_render_data, bool p_no_fog, const Size2i &p_screen_size, bool p_flip_y, const Color &p_default_bg_color, bool p_pancake_shadows, float p_shadow_bias = 0.0);
	void _cap_light_passes(GeometryInstanceGLES3 *p_instance);
	void _select_reflection_probes(GeometryInstanceGLES3 *p_instance);

	// One probe of the view's uniform block, at its place in the atlas array (std140, scene.glsl's ReflectionProbeData).
	struct ReflectionProbeData {
		float local_matrix[16];
		float box_extents[3];
		float intensity;
		float box_offset[3];
		float blend_distance;
		float ambient_color[3];
		float ambient_mode;
		float box_project;
		float pad[3];
	};
	static_assert(sizeof(ReflectionProbeData) == 128);
	LocalVector<ReflectionProbeData> reflection_probe_data;
	uint32_t reflection_probe_data_count = 0; // One past the highest place the view wrote.
	GLuint reflection_probe_buffer = 0;
	void _add_reflection_probe_data(const RID &p_probe_instance, const Transform3D &p_inv_cam_transform);
	void _upload_reflection_probe_data();
	void _fill_render_list(RenderListType p_render_list, const RenderDataGLES3 *p_render_data, PassMode p_pass_mode, bool p_append = false);
	void _render_shadows(const RenderDataGLES3 *p_render_data, const Size2i &p_viewport_size = Size2i(1, 1));
	void _render_shadow_pass(RID p_light, RID p_shadow_atlas, int p_pass, const PagedArray<RenderGeometryInstance *> &p_instances, float p_lod_distance_multiplier = 0, float p_screen_mesh_lod_threshold = 0.0, RenderingServerTypes::RenderInfo *p_render_info = nullptr, const Size2i &p_viewport_size = Size2i(1, 1), const Transform3D &p_main_cam_transform = Transform3D(), bool p_clear_split = false);
	void _render_post_processing(const RenderDataGLES3 *p_render_data);
	void _render_light_shafts(const RenderDataGLES3 *p_render_data, GLuint p_color, GLuint p_depth);
	// Computes the occlusion of one view (p_eye when multiview is emulated, else every view) from the depth pre-pass, and
	// leaves p_fbo bound. Returns the texture for scene.glsl, or 0.
	GLuint _render_ssao(const RenderDataGLES3 *p_render_data, GLuint p_fbo, bool p_flip_y, uint32_t p_eye);
	GLuint _get_camera_lut_texture(RID p_camera_attributes) const;

	/* Color grading */
	// The Environment's color grading LUT per environment, rebaked when its grading changes (RendererColorGrading).
	struct ColorGradingLUT {
		uint64_t version = 0;
		GLuint texture = 0;
	};
	HashMap<RID, ColorGradingLUT> color_grading_luts;
	GLuint _get_color_grading_lut(RID p_environment);

	// Rows of `object_data` before the light indices, see object_data_inc.glsl.
	static constexpr uint32_t OBJECT_DATA_HEADER_ROWS = 7;

	// Size of the DrawDataBlock array in scene.glsl: 16000 bytes, within the 16384 every driver gives a uniform block.
	static constexpr uint32_t MULTI_DRAW_MAX_DRAWS = 200;
	static constexpr GLuint MULTI_DRAW_UNIFORM_LOCATION = 17;

	struct MultiDrawData {
		float world_rows[12];
		float compressed_aabb_position[4];
		float compressed_aabb_size[4];
	};

	struct MultiDrawBatch {
		LocalVector<GeometryInstanceSurface *> elements;
		LocalVector<GLsizei> counts;
		LocalVector<const void *> offsets;
		LocalVector<MultiDrawData> draws;

		void clear() {
			elements.clear();
			counts.clear();
			offsets.clear();
			draws.clear();
		}
	};

	// One batch per vertex stream and cull mode.
	MultiDrawBatch multi_draw_batches[GLES3::MultiDrawArena::STREAM_MAX * 3];
	// The buffers of the last uploads and what each holds. A still scene draws the same batches every frame (one per split
	// of a directional light, each sorted its own way), so it uploads nothing.
	struct MultiDrawBuffer {
		GLuint ubo = 0;
		LocalVector<MultiDrawData> contents;
	};
	MultiDrawBuffer multi_draw_buffers[16];
	uint32_t multi_draw_next_buffer = 0;

	void _bind_multi_draw_buffer(const MultiDrawData *p_draws, uint32_t p_count);

	RSE::CullMode _get_surface_cull_mode(const GeometryInstanceSurface *p_surf, const GLES3::SceneShaderData *p_shader, bool p_force_double_sided, bool p_reverse_cull) const;
	void _collect_shadow_multi_draws(const RenderDataGLES3 *p_render_data, bool p_reverse_cull);
	void _render_shadow_multi_draws(uint64_t p_spec_constants, RenderingServerTypes::RenderInfo *p_render_info);

	// The shadowed lights an object is lit by in its base pass. Any others get an additive pass each, as all of them did
	// before (vertex lit materials, a second sun, or more lights than there are texture units for).
	struct BasePassShadows {
		static constexpr uint32_t MAX_LIGHTS = 8;
		int32_t positional_end = 0; // None of `light_passes` before this one has a pass of its own.
		uint32_t omni_count = 0;
		uint32_t spot_count = 0;
		bool sun = false; // The first shadowed directional light.
		uint32_t omni[MAX_LIGHTS] = {}; // Indices into `light_passes`.
		uint32_t spot[MAX_LIGHTS] = {};
		int omni_units[MAX_LIGHTS] = {}; // The texture unit each shadow map is bound to.
		int spot_units[MAX_LIGHTS] = {};

		bool is_empty() const { return !sun && omni_count == 0 && spot_count == 0; }
		// Whether the light of pass `p_item` (positional lights first, then directional ones) is lit by the base pass.
		bool covers(int32_t p_item, int32_t p_light_passes) const { return p_item < positional_end || (sun && p_item == p_light_passes); }
	};
	void _plan_base_pass_shadows(const GeometryInstanceGLES3 *inst, const GLES3::SceneShaderData *p_shader, int32_t p_light_passes, const RenderDataGLES3 *p_render_data, BasePassShadows &r_plan) const;
	uint64_t _get_sun_shadow_specialization(uint32_t p_shadow_id) const;
	uint64_t _get_color_specialization(uint64_t p_base, const GeometryInstanceGLES3 *inst, const GLES3::SceneShaderData *shader, int32_t pass, int32_t p_item, int32_t p_light_passes, bool uses_additive_lighting, const BasePassShadows &p_base_shadows, const RenderDataGLES3 *p_render_data) const;
	bool _light_programs_ready(const GeometryInstanceGLES3 *inst, const GLES3::SceneShaderData *p_shader, int p_variant_offset, int32_t p_light_passes, const RenderDataGLES3 *p_render_data, bool p_opaque, BasePassShadows &r_plan) const;
	int32_t _get_light_pass_count(const GeometryInstanceGLES3 *inst, const GLES3::SceneShaderData *p_shader, int p_variant_offset, const RenderDataGLES3 *p_render_data, bool p_opaque, BasePassShadows &r_plan) const;
	bool _can_draw_both_passes(const GeometryInstanceSurface *p_surf, const GLES3::SceneShaderData *p_shader, int p_variant_offset, const RenderDataGLES3 *p_render_data) const;

	template <PassMode p_pass_mode>
	_FORCE_INLINE_ void _render_list_template(RenderListParameters *p_params, const RenderDataGLES3 *p_render_data, uint32_t p_from_element, uint32_t p_to_element, bool p_alpha_pass = false);

	/* Runs of identical surfaces */
	// Consecutive render list elements that differ only in their transforms are drawn as one instanced draw,
	// their transforms fed to the shader's instancing variant through the instance attributes of MultiMesh.
	struct DrawRun {
		uint32_t first = 0; // First element of the run in the render list.
		uint32_t count = 0;
		uint32_t transform_offset = 0; // Of its first transform in draw_run_transforms, in floats.
	};
	static constexpr uint32_t DRAW_RUN_MIN_ELEMENTS = 2;
	static constexpr uint32_t DRAW_RUN_TRANSFORM_FLOATS = 12; // Three rows of the 3x4 transform, as MultiMesh stores it.

	LocalVector<DrawRun> draw_runs;
	// Set when draw_runs already holds the runs of the list about to be drawn, for _build_draw_runs() to use once.
	bool draw_runs_found = false;
	// Per element being drawn, with variants chosen per view: whether it has a neighbour it could merge with. Such an element takes the instanced
	// program even when it is drawn alone, so that a light moving onto part of a run needs no other program.
	LocalVector<bool> draw_run_candidates;
	LocalVector<float> draw_run_transforms;
	GLuint draw_run_buffer = 0;

	// The depth pre-pass in its own order: a run or a single surface per unit.
	struct DepthOrderUnit {
		uint32_t key = 0;
		uint32_t first = 0;
		uint32_t count = 1;
		int32_t run = -1;
	};
	LocalVector<DepthOrderUnit> depth_order;
	LocalVector<DrawRun> depth_runs;
	LocalVector<GeometryInstanceSurface *> depth_elements;
	static uint32_t _get_program_key(const GeometryInstanceGLES3 *p_instance);
	void _order_near_to_far(RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element);
	_FORCE_INLINE_ const GLES3::SceneShaderData *_get_depth_shader(const GeometryInstanceSurface *p_surf, const GLES3::SceneShaderData *p_shader) const;

	template <PassMode p_pass_mode>
	_FORCE_INLINE_ void _get_surface_pass_data(const GeometryInstanceSurface *p_surf, GLES3::SceneShaderData *&r_shader, GLES3::SceneMaterialData *&r_material_data, void *&r_mesh_surface) const;
	template <PassMode p_pass_mode>
	bool _can_start_draw_run(const GeometryInstanceSurface *p_surf, const RenderDataGLES3 *p_render_data) const;
	template <PassMode p_pass_mode>
	bool _is_same_draw_run(const GeometryInstanceSurface *p_first, const GeometryInstanceSurface *p_next) const;
	template <PassMode p_pass_mode>
	void _find_draw_runs(GeometryInstanceSurface *const *p_elements, const RenderDataGLES3 *p_render_data, uint32_t p_from_element, uint32_t p_to_element);
	template <PassMode p_pass_mode>
	void _build_draw_runs(const RenderListParameters *p_params, const RenderDataGLES3 *p_render_data, uint32_t p_from_element, uint32_t p_to_element);

	_FORCE_INLINE_ uint32_t _indices_to_primitives(RSE::PrimitiveType p_primitive, uint32_t p_indices) const;

protected:
	double time;
	double time_step = 0;

	GLES3::DepthOfField *depth_of_field = nullptr; // Made on first use.
	GLES3::AutoExposure *auto_exposure = nullptr; // Made on first use.
	void _render_auto_exposure(const RenderDataGLES3 *p_render_data, GLuint p_color);
	void _render_dof(const RenderDataGLES3 *p_render_data, GLuint p_color, GLuint p_depth, uint32_t p_view);
	GLES3::CameraFinish *camera_finish = nullptr; // CameraAttributes NR/sharpening, Camera3D monitoring overlays.
	GLES3::LightShafts *light_shafts = nullptr; // Environment.light_shafts_*; created on first use.
	GLES3::SSAO *ssao = nullptr; // Environment.ssao_*; created on first use.

	// Environment.volumetric_fog_* and FogVolume nodes (GLES3::VolumetricFog); the effect is created on first use.
	GLES3::VolumetricFog *volumetric_fog = nullptr;
	int volumetric_fog_size = 64;
	int volumetric_fog_depth = 64;
	bool volumetric_fog_filter = true;

	struct FogVolumeInstance {
		RID volume;
		Transform3D transform;
		bool active = false;
	};
	mutable RID_Owner<FogVolumeInstance> fog_volume_instance_owner;
	struct {
		RID shader;
		RID material;
	} fog_volume_defaults;

	LocalVector<GLES3::VolumetricFog::Light> fog_omni_lights;
	LocalVector<GLES3::VolumetricFog::Light> fog_spot_lights;
	LocalVector<GLES3::VolumetricFog::AreaLight> fog_area_lights;
	LocalVector<GLES3::VolumetricFog::ShadowedLight> fog_shadowed_lights;
	LocalVector<GLES3::VolumetricFog::Volume> fog_volumes;

	bool _has_volumetric_fog(const RenderDataGLES3 *p_render_data) const;
	void _update_volumetric_fog(const RenderDataGLES3 *p_render_data, const PagedArray<RID> &p_fog_volumes);

	bool screen_space_roughness_limiter = false;
	float screen_space_roughness_limiter_amount = 0.25;
	float screen_space_roughness_limiter_limit = 0.18;

	void _render_buffers_debug_draw(Ref<RenderSceneBuffersGLES3> p_render_buffers, RID p_shadow_atlas, GLuint p_fbo);

	/* Camera Attributes */

	struct CameraAttributes {
		float exposure_multiplier = 1.0;
		float exposure_normalization = 1.0;
	};

	bool use_physical_light_units = false;
	mutable RID_Owner<CameraAttributes, true> camera_attributes_owner;

	/* Environment */

	RSE::EnvironmentSSAOQuality ssao_quality = RSE::ENV_SSAO_QUALITY_MEDIUM;
	bool ssao_half_size = true;
	float ssao_adaptive_target = 0.5;
	int ssao_blur_passes = 2;
	float ssao_fadeout_from = 50.0;
	float ssao_fadeout_to = 300.0;

	bool glow_bicubic_upscale = false;

	bool lightmap_bicubic_upscale = false;

	/* Sky */

	struct SkyGlobals {
		float fog_aerial_perspective = 0.0;
		Color fog_light_color;
		float fog_sun_scatter = 0.0;
		bool fog_enabled = false;
		float fog_density = 0.0;
		float z_far = 0.0;
		uint32_t directional_light_count = 0;

		DirectionalLightData *directional_lights = nullptr;
		DirectionalLightData *last_frame_directional_lights = nullptr;
		uint32_t last_frame_directional_light_count = 0;
		GLuint directional_light_buffer = 0;

		RID shader_default_version;
		RID default_material;
		RID default_shader;
		RID fog_material;
		RID fog_shader;
		GLuint screen_triangle = 0;
		GLuint screen_triangle_array = 0;
		uint32_t max_directional_lights = 4;
	} sky_globals;

	static int _sky_get_mipmap_count(int p_radiance_size) {
		return Image::get_image_required_mipmaps(p_radiance_size, p_radiance_size, Image::FORMAT_RGBA8) - 1;
	}

	struct Sky {
		// Radiance Cubemap
		GLuint radiance = 0;
		GLuint radiance_framebuffer = 0;
		// The unfiltered sky, the radiance filter's source. Only kept while there is filtering left to do, or the sky
		// keeps changing.
		GLuint raw_radiance = 0;
		uint64_t bake_frame = 0; // The frame the faces were last drawn in.
		bool changing = false; // They were drawn in the frames before that one too.
		uint64_t step_frame = 0; // The frame of the last bake or filtered level.
		// The directional lights it was last baked for.
		DirectionalLightData lights[4] = {};
		uint32_t light_count = 0;
		// The spherical harmonics of raw_radiance's ambient light (CubemapFilter::project_irradiance()).
		GLuint irradiance_sh_buffer = 0;
		// The half [0] and quarter [1] resolution passes of the radiance cubemap. Made when the shader asks for them.
		GLuint pass_radiance[2] = {};

		RID material;
		GLuint uniform_buffer;

		int radiance_size = 256;
		int mipmap_count = 1;

		RSE::SkyMode mode = RSE::SKY_MODE_AUTOMATIC;
		RSE::SkyMode internal_mode = RSE::SKY_MODE_INCREMENTAL; // When using SKY_MODE_AUTOMATIC, this is the mode used internally.

		//ReflectionData reflection;
		bool reflection_dirty = false;
		bool dirty = false;
		int processing_layer = 0;
		Sky *dirty_list = nullptr;
		float baked_exposure = 1.0;

		//State to track when radiance cubemap needs updating
		GLES3::SkyMaterialData *prev_material = nullptr;
		Vector3 prev_position = Vector3(0.0, 0.0, 0.0);
		float prev_time = 0.0f;
		float prev_fog_aerial_perspective = 0.0;
		Color prev_fog_light_color;
		float prev_fog_sun_scatter = 0.0;
		bool prev_fog_enabled = false;
		float prev_fog_density = 0.0;
		float prev_fog_sky_affect = 0.0;
		float prev_fog_light_energy = 0.0;
	};

	Sky *dirty_sky_list = nullptr;
	mutable RID_Owner<Sky, true> sky_owner;

	GLES3::SkyMaterialData *_get_sky_material_data(RID p_env);
	GLES3::SkyMaterialData *_get_flat_color_sky_material_data(RID p_env);
	void _setup_sky(const RenderDataGLES3 *p_render_data, const PagedArray<RID> &p_lights, const Projection &p_projection, const Transform3D &p_transform, const Size2i p_screen_size);
	void _invalidate_sky(Sky *p_sky);
	void _update_dirty_skys();
	static bool _sky_lights_differ(const DirectionalLightData *p_a, uint32_t p_a_count, const DirectionalLightData *p_b, uint32_t p_b_count);
	float _get_ibl_exposure_normalization(RID p_env, float p_exposure) const;
	// p_baked_exposure is the part of p_sky_energy_multiplier that IBL_exposure_normalization takes out again: the
	// background intensity times the camera exposure.
	void _update_sky_radiance(RID p_env, const Projection &p_projection, const Transform3D &p_transform, float p_sky_energy_multiplier, float p_baked_exposure);
	Color _get_plain_background_color(RID p_env, const Color &p_color, float p_bg_energy_multiplier, float p_exposure, bool p_fog) const;
	// `p_pass_spec` draws the half or quarter resolution pass instead of the sky itself. False if nothing was drawn.
	bool _draw_sky(RID p_env, const Projection &p_projection, const Transform3D &p_transform, float p_sky_energy_multiplier, float p_luminance_multiplier, bool p_use_multiview, bool p_flip_y, bool p_apply_color_adjustments_in_post, bool p_output_linear, bool p_linear_scene, const Ref<RenderSceneBuffersGLES3> &p_render_buffers, uint64_t p_pass_spec = 0, bool p_hold = false);
	// The half and quarter resolution passes the sky shader asks for, into the render buffers. False if a shader is still
	// compiling: the sky then waits for it.
	bool _draw_sky_passes(RID p_env, const Projection &p_projection, const Transform3D &p_transform, float p_sky_energy_multiplier, const Ref<RenderSceneBuffersGLES3> &p_render_buffers, bool p_flip_y);
	// What HALF_RES_COLOR and QUARTER_RES_COLOR read in a pass. `p_passes` holds the textures of the passes it may read,
	// 0 for one that has none.
	void _bind_sky_pass_textures(const GLES3::SkyShaderData *p_shader_data, const GLuint *p_passes, GLenum p_target, GLES3::DefaultGLTexture p_default);
	void _free_sky_data(Sky *p_sky);

	// Needed for a single argument calls (material and uv2).
	PagedArrayPool<RenderGeometryInstance *> cull_argument_pool;
	PagedArray<RenderGeometryInstance *> cull_argument;

public:
	static RasterizerSceneGLES3 *get_singleton() { return singleton; }

	// No depth test, culling or blending: for filtering a radiance map outside a sky or scene pass.
	void reset_gl_state_for_cubemap_filter() {
		scene_state.reset_gl_state();
		scene_state.set_gl_cull_mode(RSE::CULL_MODE_DISABLED);
		scene_state.enable_gl_blend(false);
	}

	RasterizerCanvasGLES3 *canvas = nullptr;

	RenderGeometryInstance *geometry_instance_create(RID p_base) override;
	void geometry_instance_free(RenderGeometryInstance *p_geometry_instance) override;

	uint32_t geometry_instance_get_pair_mask() override;

	/* PIPELINES */

	virtual void mesh_generate_pipelines(RID p_mesh, bool p_background_compilation) override {}
	virtual uint32_t get_pipeline_compilations(RSE::PipelineSource p_source) override {
		// The canvas renderer answers for canvas programs.
		return p_source == RSE::PIPELINE_SOURCE_CANVAS ? 0 : ShaderGLES3::compilations[p_source];
	}

	/* SDFGI UPDATE */

	void sdfgi_update(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_environment, const Vector3 &p_world_position) override {}
	int sdfgi_get_pending_region_count(const Ref<RenderSceneBuffers> &p_render_buffers) const override {
		return 0;
	}
	AABB sdfgi_get_pending_region_bounds(const Ref<RenderSceneBuffers> &p_render_buffers, int p_region) const override {
		return AABB();
	}
	uint32_t sdfgi_get_pending_region_cascade(const Ref<RenderSceneBuffers> &p_render_buffers, int p_region) const override {
		return 0;
	}

	/* SKY API */

	RID sky_allocate() override;
	void sky_initialize(RID p_rid) override;
	void sky_set_radiance_size(RID p_sky, int p_radiance_size) override;
	void sky_set_mode(RID p_sky, RSE::SkyMode p_mode) override;
	void sky_set_material(RID p_sky, RID p_material) override;
	Ref<Image> sky_bake_panorama(RID p_sky, float p_energy, bool p_bake_irradiance, const Size2i &p_size) override;
	float sky_get_baked_exposure(RID p_sky) const;

	/* ENVIRONMENT API */

	void environment_glow_set_use_bicubic_upscale(bool p_enable) override;

	void environment_set_ssr_half_size(bool p_half_size) override;
	void environment_set_ssr_roughness_quality(RSE::EnvironmentSSRRoughnessQuality p_quality) override;

	void environment_set_ssao_quality(RSE::EnvironmentSSAOQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override;

	void environment_set_ssil_quality(RSE::EnvironmentSSILQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override;

	void environment_set_sdfgi_ray_count(RSE::EnvironmentSDFGIRayCount p_ray_count) override;
	void environment_set_sdfgi_frames_to_converge(RSE::EnvironmentSDFGIFramesToConverge p_frames) override;
	void environment_set_sdfgi_frames_to_update_light(RSE::EnvironmentSDFGIFramesToUpdateLight p_update) override;

	void environment_set_volumetric_fog_volume_size(int p_size, int p_depth) override;
	void environment_set_volumetric_fog_filter_active(bool p_enable) override;

	Ref<Image> environment_bake_panorama(RID p_env, bool p_bake_irradiance, const Size2i &p_size) override;

	_FORCE_INLINE_ bool is_using_physical_light_units() {
		return use_physical_light_units;
	}

	void positional_soft_shadow_filter_set_quality(RSE::ShadowQuality p_quality) override;
	void directional_soft_shadow_filter_set_quality(RSE::ShadowQuality p_quality) override;

	RID fog_volume_instance_create(RID p_fog_volume) override;
	void fog_volume_instance_set_transform(RID p_fog_volume_instance, const Transform3D &p_transform) override;
	void fog_volume_instance_set_active(RID p_fog_volume_instance, bool p_active) override;
	RID fog_volume_instance_get_volume(RID p_fog_volume_instance) const override;
	Vector3 fog_volume_instance_get_position(RID p_fog_volume_instance) const override;

	RID voxel_gi_instance_create(RID p_voxel_gi) override;
	void voxel_gi_instance_set_transform_to_data(RID p_probe, const Transform3D &p_xform) override;
	bool voxel_gi_needs_update(RID p_probe) const override;
	void voxel_gi_update(RID p_probe, bool p_update_light_instances, const Vector<RID> &p_light_instances, const PagedArray<RenderGeometryInstance *> &p_dynamic_objects) override;

	void voxel_gi_set_quality(RSE::VoxelGIQuality) override;

	real_t shadow_split_reuse_margin(RID p_light_instance = RID(), int p_split = 0) const override;

private:
	uint64_t shadow_change_count = 0;
	bool _shadow_casters_signature(const PagedArray<RenderGeometryInstance *> &p_instances, uint64_t &r_signature) const;

public:
	void render_scene(const Ref<RenderSceneBuffers> &p_render_buffers, const CameraData *p_camera_data, const CameraData *p_prev_camera_data, const PagedArray<RenderGeometryInstance *> &p_instances, const PagedArray<RID> &p_lights, const PagedArray<RID> &p_reflection_probes, const PagedArray<RID> &p_voxel_gi_instances, const PagedArray<RID> &p_decals, const PagedArray<RID> &p_lightmaps, const PagedArray<RID> &p_fog_volumes, RID p_environment, RID p_camera_attributes, RID p_compositor, RID p_shadow_atlas, RID p_occluder_debug_tex, RID p_reflection_atlas, RID p_reflection_probe, int p_reflection_probe_pass, float p_screen_mesh_lod_threshold, const RenderShadowData *p_render_shadows, int p_render_shadow_count, const RenderSDFGIData *p_render_sdfgi_regions, int p_render_sdfgi_region_count, float p_window_output_max_value, const RenderSDFGIUpdateData *p_sdfgi_update_data = nullptr, RenderingServerTypes::RenderInfo *r_render_info = nullptr) override;
	void render_material(const Transform3D &p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region) override;
	void render_particle_collider_heightfield(RID p_collider, const Transform3D &p_transform, const PagedArray<RenderGeometryInstance *> &p_instances) override;

	void set_scene_pass(uint64_t p_pass) override {
		scene_pass = p_pass;
	}

	_FORCE_INLINE_ uint64_t get_scene_pass() {
		return scene_pass;
	}

	void set_time(double p_time, double p_step) override;
	void set_debug_draw_mode(RSE::ViewportDebugDraw p_debug_draw) override;
	_FORCE_INLINE_ RSE::ViewportDebugDraw get_debug_draw_mode() const {
		return debug_draw;
	}

	Ref<RenderSceneBuffers> render_buffers_create() override;
	void gi_set_use_half_resolution(bool p_enable) override;

	void screen_space_roughness_limiter_set_active(bool p_enable, float p_amount, float p_curve) override;
	bool screen_space_roughness_limiter_is_active() const override;

	virtual void camera_monitoring_free(RID p_camera) override;
	virtual void camera_monitoring_clean_texture_free(RID p_camera) override;

	void sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality p_quality) override;
	void sub_surface_scattering_set_scale(float p_scale, float p_depth_scale) override;

	TypedArray<Image> bake_render_uv2(RID p_base, const TypedArray<RID> &p_material_overrides, const Size2i &p_image_size) override;
	virtual PackedByteArray bake_render_area_light_atlas(const TypedArray<RID> &p_area_light_textures, const TypedArray<Rect2> &p_area_light_atlas_texture_rects, const Size2i &p_size, int p_mipmaps) override { return PackedByteArray(); }
	void _render_uv2(const PagedArray<RenderGeometryInstance *> &p_instances, GLuint p_framebuffer, const Rect2i &p_region);

	bool free(RID p_rid) override;
	void update() override;
	void sdfgi_set_debug_probe_select(const Vector3 &p_position, const Vector3 &p_dir) override;

	void decals_set_filter(RSE::DecalFilter p_filter) override;
	void light_projectors_set_filter(RSE::LightProjectorFilter p_filter) override;
	virtual void lightmaps_set_bicubic_filter(bool p_enable) override;
	virtual void material_set_use_debanding(bool p_enable) override;

	RasterizerSceneGLES3();
	~RasterizerSceneGLES3();
};

#endif // GLES3_ENABLED
