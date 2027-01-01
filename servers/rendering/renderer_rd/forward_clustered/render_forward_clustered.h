/**************************************************************************/
/*  render_forward_clustered.h                                            */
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

#include "core/templates/paged_allocator.h"
#include "servers/rendering/multi_uma_buffer.h"
#include "servers/rendering/renderer_rd/cluster_builder_rd.h"
#include "servers/rendering/renderer_rd/effects/fsr2.h"
#include "servers/rendering/renderer_rd/effects/fsr3/fsr3.h"
#include "servers/rendering/renderer_rd/effects/history_resolve.h"
#ifdef DLSS_ENABLED
#include "drivers/vulkan/dlss_vulkan.h"
#endif
#include "servers/rendering/renderer_rd/effects/motion_vectors_store.h"
#include "servers/rendering/renderer_rd/effects/raytracing_effects.h"
#include "servers/rendering/renderer_rd/effects/raytracing_scene.h"
#include "servers/rendering/renderer_rd/effects/shadow_clipmap_rd.h"
#include "servers/rendering/renderer_rd/effects/ss_effects.h"
#include "servers/rendering/renderer_rd/effects/strand_hair.h"
#include "servers/rendering/renderer_rd/effects/taa.h"
#include "servers/rendering/renderer_rd/environment/atmosphere.h"
#include "servers/rendering/renderer_rd/environment/clouds.h"
#include "servers/rendering/renderer_rd/forward_clustered/scene_shader_forward_clustered.h"
#include "servers/rendering/renderer_rd/gpu_driven/gpu_driven_rd.h"
#include "servers/rendering/renderer_rd/particle_lights_rd.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/best_fit_normal.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/integrate_dfg.glsl.gen.h"
#include "servers/rendering/renderer_rd/virtual_geometry/virtual_geometry_rd.h"

#ifdef METAL_ENABLED
#include "servers/rendering/renderer_rd/effects/metal_fx.h"
#endif

#define RB_SCOPE_FORWARD_CLUSTERED SNAME("forward_clustered")

#define RB_TEX_SPECULAR SNAME("specular")
#define RB_TEX_SPECULAR_MSAA SNAME("specular_msaa")
#define RB_TEX_SSS_ALBEDO SNAME("sss_albedo")
#define RB_TEX_SSS_ALBEDO_MSAA SNAME("sss_albedo_msaa")
#define RB_TEX_NORMAL_ROUGHNESS SNAME("normal_roughness")
#define RB_TEX_NORMAL_ROUGHNESS_MSAA SNAME("normal_roughness_msaa")
#define RB_TEX_VOXEL_GI SNAME("voxel_gi")
#define RB_TEX_VOXEL_GI_MSAA SNAME("voxel_gi_msaa")
// DLSS Ray Reconstruction's guide buffers (only exist while it is on).
#define RB_TEX_RR_DIFFUSE_ALBEDO SNAME("rr_diffuse_albedo")
#define RB_TEX_RR_SPECULAR_ALBEDO SNAME("rr_specular_albedo")
#define RB_TEX_RR_NORMALS_ROUGHNESS SNAME("rr_normals_roughness")
#define RB_TEX_RR_HIT_DISTANCE SNAME("rr_hit_distance")

namespace RendererSceneRenderImplementation {

class RenderForwardClustered : public RendererSceneRenderRD {
	friend SceneShaderForwardClustered;

	enum {
		SCENE_UNIFORM_SET = 0,
		RENDER_PASS_UNIFORM_SET = 1,
		TRANSFORMS_UNIFORM_SET = 2,
		MATERIAL_UNIFORM_SET = 3,
	};

	enum {
		SDFGI_MAX_CASCADES = 8,
		MAX_VOXEL_GI_INSTANCESS = 8,
		MAX_LIGHTMAPS = 8,
		MAX_VOXEL_GI_INSTANCESS_PER_INSTANCE = 2,
		INSTANCE_DATA_BUFFER_MIN_SIZE = 4096
	};

	enum RenderListType {
		RENDER_LIST_OPAQUE, //used for opaque objects
		RENDER_LIST_MOTION, //used for opaque objects with motion
		RENDER_LIST_ALPHA, //used for transparent objects
		RENDER_LIST_SECONDARY, //used for shadows and other objects
		RENDER_LIST_MAX
	};

	/* Scene Shader */

	SceneShaderForwardClustered scene_shader;

public:
	/* Framebuffer */

	class RenderBufferDataForwardClustered : public RenderBufferCustomDataRD {
		GDCLASS(RenderBufferDataForwardClustered, RenderBufferCustomDataRD)

	private:
		RenderSceneBuffersRD *render_buffers = nullptr;
		RendererRD::FSR2Context *fsr2_context = nullptr;
		RendererRD::FSR3Context *fsr3_context = nullptr;
		bool fsr3_failed = false; // The upscaler could not be set up: the viewport renders with FSR 2 from the next frame.
#ifdef DLSS_ENABLED
		DLSSVulkan::Context *dlss_context = nullptr;
#endif
#ifdef METAL_MFXTEMPORAL_ENABLED
		RendererRD::MFXTemporalContext *mfx_temporal_context = nullptr;
#endif

	public:
		ClusterBuilderRD *cluster_builder = nullptr;

		// See _wait_for_first_draw_pipelines(). Kept when the buffers are configured again.
		bool first_draw_done = false;
		uint64_t first_draw_wait_start = 0;

		// The last frame the cluster held one of each element, 0 for never. See _cluster_has_element().
		uint64_t cluster_element_frame[ClusterBuilderRD::ELEMENT_TYPE_MAX] = {};

		struct SSEffectsData {
			Projection ssil_last_frame_projections[RendererSceneRender::MAX_RENDER_VIEWS];
			Transform3D ssil_last_frame_transform;

			Projection ssr_last_frame_projections[RendererSceneRender::MAX_RENDER_VIEWS];
			Transform3D ssr_last_frame_transform;

			RendererRD::SSEffects::SSILRenderBuffers ssil;
			RendererRD::SSEffects::SSAORenderBuffers ssao;
			RendererRD::SSEffects::SSRRenderBuffers ssr;
			RendererRD::SSEffects::SSCSRenderBuffers sscs;
			RendererRD::SSEffects::GTAORenderBuffers gtao; // GTAO
		} ss_effects_data;

		enum DepthFrameBufferType {
			DEPTH_FB,
			DEPTH_FB_ROUGHNESS,
			DEPTH_FB_ROUGHNESS_VOXELGI,
			DEPTH_FB_ROUGHNESS_RR_GUIDE
		};

		RID render_sdfgi_uniform_set;

		void ensure_specular();
		bool has_specular() const { return render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR); }
		RID get_specular() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR); }
		RID get_specular(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR, p_layer, 0); }
		RID get_specular_msaa(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR_MSAA, p_layer, 0); }

		void ensure_sss_albedo();
		bool has_sss_albedo() const { return render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SSS_ALBEDO); }
		RID get_sss_albedo(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SSS_ALBEDO, p_layer, 0); }
		RID get_sss_albedo_msaa(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SSS_ALBEDO_MSAA, p_layer, 0); }

		void ensure_normal_roughness_texture();
		bool has_normal_roughness() const { return render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS); }
		RID get_normal_roughness() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS); }
		RID get_normal_roughness(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS, p_layer, 0); }
		RID get_normal_roughness_msaa() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS_MSAA); }
		RID get_normal_roughness_msaa(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS_MSAA, p_layer, 0); }

		void ensure_voxelgi();
		bool has_voxelgi() const { return render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI); }
		RID get_voxelgi() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI); }
		RID get_voxelgi(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI, p_layer, 0); }
		RID get_voxelgi_msaa(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI_MSAA, p_layer, 0); }

		// DLSS Ray Reconstruction's guides: the albedos are written by the depth pass next to the normal and roughness, the
		// packed normals (world space, roughness in alpha) by a compute pass after it.
		void ensure_rr_guides();
		RID get_rr_diffuse_albedo(uint32_t p_layer = 0) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RR_DIFFUSE_ALBEDO, p_layer, 0); }
		RID get_rr_specular_albedo(uint32_t p_layer = 0) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RR_SPECULAR_ALBEDO, p_layer, 0); }
		RID get_rr_hit_distance(uint32_t p_layer = 0) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RR_HIT_DISTANCE, p_layer, 0); }
		RID get_rr_normals_roughness(uint32_t p_layer = 0) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RR_NORMALS_ROUGHNESS, p_layer, 0); }

		void ensure_fsr2(RendererRD::FSR2Effect *p_effect);
		RendererRD::FSR2Context *get_fsr2_context() const { return fsr2_context; }

		// Makes (or keeps) the FSR 3 context for the buffers' sizes. True when it is new: its first frame resets the history.
		bool ensure_fsr3(RendererRD::FSR3Effect *p_effect);
		RendererRD::FSR3Context *get_fsr3_context() const { return fsr3_context; }
		bool has_fsr3_failed() const { return fsr3_failed; }
		void set_fsr3_failed() { fsr3_failed = true; }

#ifdef DLSS_ENABLED
		// Makes (or keeps) the DLSS context for the buffers' sizes and quality. True when it is new: its first frame resets the history.
		bool ensure_dlss(bool p_auto_exposure, bool p_ray_reconstruction);
		DLSSVulkan::Context *get_dlss_context() const { return dlss_context; }
#endif

#ifdef METAL_MFXTEMPORAL_ENABLED
		bool ensure_mfx_temporal(RendererRD::MFXTemporalEffect *p_effect);
		RendererRD::MFXTemporalContext *get_mfx_temporal_context() const { return mfx_temporal_context; }
#endif

		RID get_color_only_fb();
		RID get_color_pass_fb(uint32_t p_color_pass_flags, bool p_sss_albedo = false);
		RID get_depth_fb(DepthFrameBufferType p_type = DEPTH_FB);
		RID get_specular_only_fb();
		RID get_velocity_only_fb();

		virtual void configure(RenderSceneBuffersRD *p_render_buffers) override;
		virtual void free_data() override;
		// Keeps FSR 2's context, and with it its history: see configure() and ensure_fsr2().
		virtual void free_data_for_reconfigure() override;

		static RD::DataFormat get_specular_format();
		static uint32_t get_specular_usage_bits(bool p_resolve, bool p_msaa, bool p_storage);
		static RD::DataFormat get_sss_albedo_format();
		static uint32_t get_sss_albedo_usage_bits(bool p_resolve, bool p_msaa);
		static RD::DataFormat get_normal_roughness_format();
		static uint32_t get_normal_roughness_usage_bits(bool p_resolve, bool p_msaa, bool p_storage);
		static RD::DataFormat get_rr_guide_format();
		static RD::DataFormat get_rr_normals_format();
		static RD::DataFormat get_voxelgi_format();
		static uint32_t get_voxelgi_usage_bits(bool p_resolve, bool p_msaa, bool p_storage);
	};

private:
	virtual void setup_render_buffer_data(Ref<RenderSceneBuffersRD> p_render_buffers) override;

	RID render_base_uniform_set;

	uint64_t lightmap_texture_array_version = 0xFFFFFFFF;

	void _update_render_base_uniform_set();
	RID _setup_sdfgi_render_pass_uniform_set(RID p_albedo_texture, RID p_emission_texture, RID p_emission_aniso_texture, RID p_geom_facing_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index);
	RID _setup_render_pass_uniform_set(RenderListType p_render_list, const RenderDataRD *p_render_data, bool p_is_multiview, RID p_radiance_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index, bool p_use_directional_shadow_atlas = false);

	struct BestFitNormal {
		BestFitNormalShaderRD shader;
		RID shader_version;
		RID pipeline;
		RID texture;
	} best_fit_normal;

	struct IntegrateDFG {
		IntegrateDfgShaderRD shader;
		RID shader_version;
		RID pipeline;
		RID texture;
	} dfg_lut;

	struct LTC {
		RID lut1_texture;
		RID lut2_texture;
	} ltc;

	enum PassMode {
		PASS_MODE_COLOR,
		PASS_MODE_SHADOW,
		PASS_MODE_SHADOW_DP,
		PASS_MODE_DEPTH,
		PASS_MODE_DEPTH_NORMAL_ROUGHNESS,
		PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI,
		PASS_MODE_DEPTH_NORMAL_ROUGHNESS_RR_GUIDE,
		PASS_MODE_DEPTH_MATERIAL,
		PASS_MODE_SDF,
		PASS_MODE_MAX
	};

	enum ColorPassFlags {
		COLOR_PASS_FLAG_TRANSPARENT = 1 << 0,
		COLOR_PASS_FLAG_SEPARATE_SPECULAR = 1 << 1,
		COLOR_PASS_FLAG_MULTIVIEW = 1 << 2,
		COLOR_PASS_FLAG_MOTION_VECTORS = 1 << 3,
	};

	struct GeometryInstanceSurfaceDataCache;
	struct RenderElementInfo;

	struct RenderListParameters {
		GeometryInstanceSurfaceDataCache **elements = nullptr;
		RenderElementInfo *element_info = nullptr;
		int element_count = 0;
		bool reverse_cull = false;
		PassMode pass_mode = PASS_MODE_COLOR;
		uint32_t color_pass_flags = 0;
		bool no_gi = false;
		uint32_t view_count = 1;
		RID render_pass_uniform_set;
		bool force_wireframe = false;
		Vector2 uv_offset;
		float lod_distance_multiplier = 0.0;
		float screen_mesh_lod_threshold = 0.0;
		RD::FramebufferFormatID framebuffer_format = 0;
		uint32_t element_offset = 0;
		bool use_directional_soft_shadow = false;
		SceneShaderForwardClustered::ShaderSpecialization base_specialization = {};
		bool use_material_feedback = false;
		// Set on the opaque list's passes and on the shadow passes: what virtualized geometry decided to draw for its
		// elements.
		const RendererRD::VirtualGeometryRD::Result *virtual_geometry = nullptr;
		// Set on the same passes: which instances of its draws the GPU-driven cull chose (TASKS.md 2.76).
		const RendererRD::GpuDrivenRD::Result *gpu_driven = nullptr;
		// Which of a two-phase cull's draws this pass draws: 1 the instances drawn before the depth pre-pass, 2 those that
		// turned up after it, 3 both. With gpu_driven_only the pass draws nothing else (the second depth pre-pass).
		uint32_t gpu_driven_phases = 1;
		bool gpu_driven_only = false;

		RenderListParameters(GeometryInstanceSurfaceDataCache **p_elements, RenderElementInfo *p_element_info, int p_element_count, bool p_reverse_cull, PassMode p_pass_mode, uint32_t p_color_pass_flags, bool p_no_gi, bool p_use_directional_soft_shadows, RID p_render_pass_uniform_set, bool p_force_wireframe = false, const Vector2 &p_uv_offset = Vector2(), float p_lod_distance_multiplier = 0.0, float p_screen_mesh_lod_threshold = 0.0, uint32_t p_view_count = 1, uint32_t p_element_offset = 0, SceneShaderForwardClustered::ShaderSpecialization p_base_specialization = {}, bool p_use_material_feedback = false) {
			elements = p_elements;
			element_info = p_element_info;
			element_count = p_element_count;
			reverse_cull = p_reverse_cull;
			pass_mode = p_pass_mode;
			color_pass_flags = p_color_pass_flags;
			no_gi = p_no_gi;
			view_count = p_view_count;
			render_pass_uniform_set = p_render_pass_uniform_set;
			force_wireframe = p_force_wireframe;
			uv_offset = p_uv_offset;
			lod_distance_multiplier = p_lod_distance_multiplier;
			screen_mesh_lod_threshold = p_screen_mesh_lod_threshold;
			element_offset = p_element_offset;
			use_directional_soft_shadow = p_use_directional_soft_shadows;
			base_specialization = p_base_specialization;
			use_material_feedback = p_use_material_feedback;
		}
	};

	struct LightmapData {
		float normal_xform_and_specular_intensity[12];
		float texture_size[2];
		float exposure_normalization;
		uint32_t flags;
	};

	struct LightmapCaptureData {
		float sh[9 * 4];
	};

	// When changing any of these enums, remember to change the corresponding enums in the shader files as well.
	enum {
		INSTANCE_DATA_FLAG_DITHER_INVERT = 1 << 0, // A dithered fade that keeps the pixels a fading-out one drops.
		INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT = 1 << 2,
		INSTANCE_DATA_FLAGS_DYNAMIC = 1 << 3,
		INSTANCE_DATA_FLAGS_NON_UNIFORM_SCALE = 1 << 4,
		INSTANCE_DATA_FLAG_USE_GI_BUFFERS = 1 << 5,
		INSTANCE_DATA_FLAG_USE_SDFGI = 1 << 6,
		INSTANCE_DATA_FLAG_USE_LIGHTMAP_CAPTURE = 1 << 7,
		INSTANCE_DATA_FLAG_USE_LIGHTMAP = 1 << 8,
		INSTANCE_DATA_FLAG_USE_SH_LIGHTMAP = 1 << 9,
		INSTANCE_DATA_FLAG_USE_VOXEL_GI = 1 << 10,
		INSTANCE_DATA_FLAG_PARTICLES = 1 << 11,
		INSTANCE_DATA_FLAG_MULTIMESH = 1 << 12,
		INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D = 1 << 13,
		INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR = 1 << 14,
		INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA = 1 << 15,
		INSTANCE_DATA_FLAGS_PARTICLE_TRAIL_SHIFT = 16,
		INSTANCE_DATA_FLAGS_PARTICLE_TRAIL_MASK = 0xFF,
		INSTANCE_DATA_FLAGS_FADE_SHIFT = 24,
		INSTANCE_DATA_FLAGS_FADE_MASK = 0xFFUL << INSTANCE_DATA_FLAGS_FADE_SHIFT
	};

	// When changing any of these enums, remember to change the corresponding enums in the shader files as well.
	enum {
		SCREEN_SPACE_EFFECTS_FLAGS_USE_SSAO = (1 << 0),
		SCREEN_SPACE_EFFECTS_FLAGS_USE_SSIL = (1 << 1),
		SCREEN_SPACE_EFFECTS_FLAGS_USE_SSR = (1 << 2),
		SCREEN_SPACE_EFFECTS_FLAGS_RESOLVE_SSR = (1 << 3),
		SCREEN_SPACE_EFFECTS_FLAGS_USE_SSCS = (1 << 4),
		SCREEN_SPACE_EFFECTS_FLAGS_USE_SSS = (1 << 5),
		SCREEN_SPACE_EFFECTS_FLAGS_USE_BENT_NORMALS = (1 << 6),
		SCREEN_SPACE_EFFECTS_FLAGS_CUTOUTS_ONLY = (1 << 7),
	};

	void _setup_weather_ubo();

	struct SceneState {
		// This struct is loaded into Set 1 - Binding 1, populated at start of rendering a frame, must match with shader code
		struct UBO {
			uint32_t cluster_shift;
			uint32_t cluster_width;
			uint32_t cluster_type_size;
			uint32_t max_cluster_element_count_div_32;

			uint32_t ss_effects_flags;
			float ssao_light_affect;
			float ssao_ao_affect;
			uint32_t pad1;

			float sdf_to_bounds[16];

			int32_t sdf_offset[3];
			uint32_t sdf_stable_voxels;

			int32_t sdf_size[3];
			uint32_t gi_upscale_for_msaa;

			uint32_t volumetric_fog_enabled;
			float volumetric_fog_inv_length;
			float volumetric_fog_detail_spread;
			uint32_t volumetric_fog_pad;

			uint32_t atmosphere_enabled;
			float atmosphere_inv_length;
			float atmosphere_depth_exponent;
			float atmosphere_strength;

			float atmosphere_illumination[3];
			float atmosphere_pad;

			float atmosphere_aerial_color[4];

			// The clouds' shadow map (environment/clouds.cpp).
			uint32_t cloud_shadow_enabled;
			float cloud_shadow_strength;
			float cloud_shadow_inv_extent;
			float cloud_shadow_base_y;

			float cloud_shadow_right[3];
			float cloud_shadow_offset_a;

			float cloud_shadow_up[3];
			float cloud_shadow_offset_b;

			float cloud_shadow_sun[3];
			float cloud_shadow_top_y;

			// The weather's wet surfaces (RenderingServer::weather_*).
			uint32_t weather_enabled;
			float weather_wetness;
			float weather_puddles;
			float weather_rain;

			float weather_darkening;
			float weather_puddle_size;
			float weather_time;
			uint32_t weather_quality;

			uint32_t weather_dry_layers;
			uint32_t weather_mask_enabled;
			uint32_t weather_debug;
			uint32_t weather_volume_count;

			float weather_mask_rect[4];

			float weather_volumes[RSE::WEATHER_DRY_VOLUME_MAX * 16];

			// After everything a web build's shader reads: only the native atmosphere's shaders declare it.
			float atmosphere_moon_illumination[4];
			float atmosphere_overcast[4];
		};

		struct PushConstantUbershader {
			SceneShaderForwardClustered::ShaderSpecialization specialization;
			SceneShaderForwardClustered::UbershaderConstants constants;
		};

		struct PushConstant {
			uint32_t base_index; //
			uint32_t uv_offset; //packed
			uint32_t multimesh_motion_vectors_current_offset;
			uint32_t multimesh_motion_vectors_previous_offset;
			PushConstantUbershader ubershader;
		};

		struct InstanceData {
			float transform[12];
			float compressed_aabb_position[4];
			float compressed_aabb_size[3];
			uint32_t material_feedback_index;
			float uv_scale[4];
			uint32_t flags;
			uint32_t instance_uniforms_ofs; //base offset in global buffer for instance variables
			uint32_t gi_offset; //GI information when using lightmapping (VCT or lightmap index)
			uint32_t layer_mask;
			float prev_transform[12];
			float lightmap_uv_scale[4];
#ifdef REAL_T_IS_DOUBLE
			float model_precision[4];
			float prev_model_precision[4];
#endif

			// These setters allow us to copy the data over with operation when using floats.
			inline void set_lightmap_uv_scale(const Rect2 &p_rect) {
#ifdef REAL_T_IS_DOUBLE
				lightmap_uv_scale[0] = p_rect.position.x;
				lightmap_uv_scale[1] = p_rect.position.y;
				lightmap_uv_scale[2] = p_rect.size.x;
				lightmap_uv_scale[3] = p_rect.size.y;
#else
				Rect2 *rect = reinterpret_cast<Rect2 *>(lightmap_uv_scale);
				*rect = p_rect;
#endif
			}

			inline void set_compressed_aabb(const AABB &p_aabb) {
#ifdef REAL_T_IS_DOUBLE
				compressed_aabb_position[0] = p_aabb.position.x;
				compressed_aabb_position[1] = p_aabb.position.y;
				compressed_aabb_position[2] = p_aabb.position.z;

				compressed_aabb_size[0] = p_aabb.size.x;
				compressed_aabb_size[1] = p_aabb.size.y;
				compressed_aabb_size[2] = p_aabb.size.z;
#else
				Vector3 *compressed_aabb_position_vec3 = reinterpret_cast<Vector3 *>(compressed_aabb_position);
				Vector3 *compressed_aabb_size_vec3 = reinterpret_cast<Vector3 *>(compressed_aabb_size);
				*compressed_aabb_position_vec3 = p_aabb.position;
				*compressed_aabb_size_vec3 = p_aabb.size;
#endif
			}

			inline void set_uv_scale(const Vector4 &p_uv_scale) {
#ifdef REAL_T_IS_DOUBLE
				uv_scale[0] = p_uv_scale.x;
				uv_scale[1] = p_uv_scale.y;
				uv_scale[2] = p_uv_scale.z;
				uv_scale[3] = p_uv_scale.w;
#else
				Vector4 *uv_scale_vec4 = reinterpret_cast<Vector4 *>(uv_scale);
				*uv_scale_vec4 = p_uv_scale;
#endif
			}
		};

		static_assert(std::is_trivially_destructible_v<InstanceData>);
		static_assert(std::is_trivially_constructible_v<InstanceData>);

		UBO ubo;
		RID weather_mask_rd; // The authored puddle mask of this frame, or none.

		LocalVector<RID> uniform_buffers;
		LocalVector<RID> implementation_uniform_buffers;
		uint32_t used_uniform_buffer_count = 0;

		LightmapData lightmaps[MAX_LIGHTMAPS];
		RID lightmap_ids[MAX_LIGHTMAPS];
		bool lightmap_has_sh[MAX_LIGHTMAPS];
		bool lightmap_has_specular[MAX_LIGHTMAPS];
		uint32_t lightmaps_used = 0;
		uint32_t max_lightmaps;
		RID lightmap_buffer;

		MultiUmaBuffer<1u> instance_buffer[RENDER_LIST_MAX] = { MultiUmaBuffer<1u>("RENDER_LIST_OPAQUE"), MultiUmaBuffer<1u>("RENDER_LIST_MOTION"), MultiUmaBuffer<1u>("RENDER_LIST_ALPHA"), MultiUmaBuffer<1u>("RENDER_LIST_SECONDARY") };
		InstanceData *curr_gpu_ptr[RENDER_LIST_MAX] = {};
		// Bytes of instance_buffer[list] filled this frame, so the flush can upload just that much.
		uint64_t curr_gpu_used_bytes[RENDER_LIST_MAX] = {};

		LightmapCaptureData *lightmap_captures = nullptr;
		uint32_t max_lightmap_captures;
		RID lightmap_capture_buffer;

		RID voxelgi_ids[MAX_VOXEL_GI_INSTANCESS];
		uint32_t voxelgis_used = 0;

		bool used_screen_texture = false;
		bool used_normal_texture = false;
		// The contact shadow setting is on and some light will draw them (_contact_shadows_wanted(), _select_positional_contact_shadows()).
		bool contact_shadows_used = false;
		bool used_depth_texture = false;
		bool used_sss = false;
		bool sss_pass_runs = false; // The opaque pass' output goes through sub surface scattering.
		bool used_lightmap = false;
		bool used_opaque_stencil = false;

		struct ShadowPass {
			uint32_t element_from;
			uint32_t element_count;
			PassMode pass_mode;

			RID rp_uniform_set;
			float lod_distance_multiplier;
			float screen_mesh_lod_threshold;

			RID framebuffer;
			Rect2i rect;
			bool clear_depth;
			bool flip_cull;

			uint32_t uniform_buffer_index;
		};

		LocalVector<ShadowPass> shadow_passes;

		void grow_instance_buffer(RenderListType p_render_list, uint32_t p_req_element_count, bool p_append);
	} scene_state;

	static RenderForwardClustered *singleton;

	uint32_t _setup_environment(const RenderDataRD *p_render_data, bool p_no_fog, const Size2i &p_screen_size, const Size2 &p_viewport_size, const Color &p_default_bg_color, bool p_opaque_render_buffers = false, bool p_apply_alpha_multiplier = false, bool p_pancake_shadows = false, bool p_cutout_screen_effects = false);
	void _setup_voxelgis(const PagedArray<RID> &p_voxelgis);
	void _setup_lightmaps(const RenderDataRD *p_render_data, const PagedArray<RID> &p_lightmaps, const Transform3D &p_cam_transform);

	struct RenderElementInfo {
		enum { MAX_REPEATS = (1 << 20) - 1 };
		union {
			struct {
				uint32_t lod_index : 8;
				uint32_t uses_softshadow : 1;
				uint32_t uses_projector : 1;
				uint32_t uses_forward_gi : 1;
				uint32_t uses_lightmap : 1;

				// This value is not part of the sort key as there are no more available bits.
				uint32_t uses_lightmap_specular : 1;
				uint32_t uses_dithered_fade : 1; // Not in the sort key either.
			};
			uint32_t value;
		};
		uint32_t repeat;
	};

	static_assert(std::is_trivially_destructible_v<RenderElementInfo>);
	static_assert(std::is_trivially_constructible_v<RenderElementInfo>);

	template <PassMode p_pass_mode, uint32_t p_color_pass_flags = 0>
	_FORCE_INLINE_ void _render_list_template(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element);
	void _render_list(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element);
	void _render_list_with_draw_list(RenderListParameters *p_params, RID p_framebuffer, BitField<RD::DrawFlags> p_draw_flags = RD::DRAW_DEFAULT_ALL, const Vector<Color> &p_clear_color_values = Vector<Color>(), float p_clear_depth_value = 0.0, uint32_t p_clear_stencil_value = 0, const Rect2 &p_region = Rect2());

	void _fill_instance_data(RenderListType p_render_list, int *p_render_info = nullptr, uint32_t p_offset = 0, int32_t p_max_elements = -1, bool p_update_buffer = true, bool p_shadow = false);
	void _fill_render_list(RenderListType p_render_list, const RenderDataRD *p_render_data, PassMode p_pass_mode, bool p_using_sdfgi = false, bool p_using_opaque_gi = false, bool p_using_motion_pass = false, bool p_append = false);

	HashMap<Size2i, RID> sdfgi_framebuffer_size_cache;
	// Only populated when RD::SUPPORTS_FRAGMENT_SHADER_WITH_ONLY_SIDE_EFFECTS
	// is unavailable -- see _render_sdfgi()'s framebuffer-creation branch.
	// Owns the color texture backing sdfgi_framebuffer_size_cache's real
	// (non-empty) framebuffers, freed alongside them below.
	HashMap<Size2i, RID> sdfgi_framebuffer_color_cache;

	struct GeometryInstanceData;
	class GeometryInstanceForwardClustered;

	struct GeometryInstanceLightmapSH {
		Color sh[9];
	};

	// Cached data for drawing surfaces
	struct GeometryInstanceSurfaceDataCache {
		enum {
			FLAG_PASS_DEPTH = 1,
			FLAG_PASS_OPAQUE = 2,
			FLAG_PASS_ALPHA = 4,
			FLAG_PASS_SHADOW = 8,
			FLAG_USES_SHARED_SHADOW_MATERIAL = 128,
			FLAG_USES_SUBSURFACE_SCATTERING = 2048,
			FLAG_USES_SCREEN_TEXTURE = 4096,
			FLAG_USES_DEPTH_TEXTURE = 8192,
			FLAG_USES_NORMAL_TEXTURE = 16384,
			FLAG_USES_DOUBLE_SIDED_SHADOWS = 32768,
			FLAG_USES_PARTICLE_TRAILS = 65536,
			FLAG_USES_MOTION_VECTOR = 131072,
			FLAG_USES_STENCIL = 262144,
			FLAG_TEMPORAL_CUTOUT = 524288, // Drawn with the opaque surfaces while FSR 2 or FSR 3 upscales.
		};

		union SortKey {
			struct {
				uint64_t sort_key1;
				uint64_t sort_key2;
			};
			struct {
				uint64_t depth_layer : 4;

				// Needs to be grouped together to be used in RenderElementInfo, as the value is masked directly.
				uint64_t lod_index : 8;
				uint64_t uses_softshadow : 1;
				uint64_t uses_projector : 1;
				uint64_t uses_forward_gi : 1;
				uint64_t uses_lightmap : 1;
				// "uses_lightmap_specular" is excluded as there are no more available bits.

				// Sorted based on optimal order for respecting priority and reducing the amount of rebinding of shaders, materials,
				// and geometry. This current order was found to be the most optimal in large projects. If you wish to measure
				// differences, refer to RenderingDeviceGraph and the methods available to print statistics for draw lists.
				uint64_t surface_index : 8;
				uint64_t geometry_id : 32;
				uint64_t material_id_hi : 8;

				uint64_t material_id_lo : 24;
				uint64_t shader_id : 32;
				uint64_t priority : 8;
			};
		} sort;

		RSE::PrimitiveType primitive = RSE::PRIMITIVE_MAX;
		uint32_t flags = 0;
		uint32_t surface_index = 0;
		bool uses_lightmap_specular = false;
		bool uses_dithered_fade = false; // Set while the render list is filled.
		uint32_t color_pass_inclusion_mask = 0;

		void *surface = nullptr;
		RID material_uniform_set;
		SceneShaderForwardClustered::ShaderData *shader = nullptr;
		SceneShaderForwardClustered::MaterialData *material = nullptr;

		void *surface_shadow = nullptr;
		RID material_uniform_set_shadow;
		SceneShaderForwardClustered::ShaderData *shader_shadow = nullptr;

		GeometryInstanceSurfaceDataCache *next = nullptr;
		GeometryInstanceForwardClustered *owner = nullptr;
		SelfList<GeometryInstanceSurfaceDataCache> compilation_dirty_element;
		SelfList<GeometryInstanceSurfaceDataCache> compilation_all_element;

		// Stable id of a mesh instance's surface, for the GPU-driven two-phase cull's record of what was visible.
		uint32_t gpu_driven_id = UINT32_MAX;

		GeometryInstanceSurfaceDataCache() :
				compilation_dirty_element(this), compilation_all_element(this) {}
		~GeometryInstanceSurfaceDataCache();
	};

	class GeometryInstanceForwardClustered : public RenderGeometryInstanceBase {
	public:
		// lightmap
		RID lightmap_instance;
		Rect2 lightmap_uv_scale;
		uint32_t lightmap_slice_index;
		GeometryInstanceLightmapSH *lightmap_sh = nullptr;

		//used during rendering

		uint32_t gi_offset_cache = 0;
		bool store_transform_cache = true;
		RID transforms_uniform_set;
		uint32_t instance_count = 0;
		uint32_t trail_steps = 1;
		bool can_sdfgi = false;
		bool using_projectors = false;
		bool using_softshadows = false;

		//used during setup
		uint64_t prev_transform_change_frame = 0xFFFFFFFF;
		enum TransformStatus {
			NONE,
			MOVED,
			TELEPORTED,
		} transform_status = TransformStatus::MOVED;
		Transform3D prev_transform;
		RID voxel_gi_instances[MAX_VOXEL_GI_INSTANCESS_PER_INSTANCE];
		GeometryInstanceSurfaceDataCache *surface_caches = nullptr;
		SelfList<GeometryInstanceForwardClustered> dirty_list_element;

		GeometryInstanceForwardClustered() :
				dirty_list_element(this) {}

		virtual void _mark_dirty() override;

		virtual void set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) override;
		virtual void reset_motion_vectors() override;
		virtual void set_use_lightmap(RID p_lightmap_instance, const Rect2 &p_lightmap_uv_scale, int p_lightmap_slice_index) override;
		virtual void set_lightmap_capture(const Color *p_sh9) override;

		virtual void clear_light_instances() override {}
		virtual void pair_light_instance(const RID p_light_instance, RSE::LightType light_type, uint32_t placement_idx) override {}
		virtual void pair_reflection_probe_instances(const RID *p_reflection_probe_instances, uint32_t p_reflection_probe_instance_count) override {}
		virtual void pair_decal_instances(const RID *p_decal_instances, uint32_t p_decal_instance_count) override {}
		virtual void pair_voxel_gi_instances(const RID *p_voxel_gi_instances, uint32_t p_voxel_gi_instance_count) override;

		virtual void set_softshadow_projector_pairing(bool p_softshadow, bool p_projector) override;
	};

	// These are not used in the Forward+ path, it has different light clustering tech.
	virtual uint32_t get_max_lights_total() override { return 0; }
	virtual uint32_t get_max_lights_per_mesh() override { return 0; }

	static void _geometry_instance_dependency_changed(Dependency::DependencyChangedNotification p_notification, DependencyTracker *p_tracker);
	static void _geometry_instance_dependency_deleted(const RID &p_dependency, DependencyTracker *p_tracker);

	SelfList<GeometryInstanceForwardClustered>::List geometry_instance_dirty_list;
	SelfList<GeometryInstanceSurfaceDataCache>::List geometry_surface_compilation_dirty_list;
	SelfList<GeometryInstanceSurfaceDataCache>::List geometry_surface_compilation_all_list;

	PagedAllocator<GeometryInstanceForwardClustered> geometry_instance_alloc;
	PagedAllocator<GeometryInstanceSurfaceDataCache> geometry_instance_surface_alloc;
	PagedAllocator<GeometryInstanceLightmapSH> geometry_instance_lightmap_sh;

	struct SurfacePipelineData {
		void *mesh_surface = nullptr;
		void *mesh_surface_shadow = nullptr;
		SceneShaderForwardClustered::ShaderData *shader = nullptr;
		SceneShaderForwardClustered::ShaderData *shader_shadow = nullptr;
		bool instanced = false;
		bool uses_opaque = false;
		bool uses_transparent = false;
		bool uses_temporal_cutout = false; // Also needs the opaque pipelines while a motion pass is in use.
		bool uses_depth = false;
		bool can_use_lightmap = false;
	};

	struct GlobalPipelineData {
		union {
			uint32_t key;

			struct {
				uint32_t texture_samples : 3;
				uint32_t use_reflection_probes : 1;
				uint32_t use_separate_specular : 1;
				uint32_t use_motion_vectors : 1;
				uint32_t use_normal_and_roughness : 1;
				uint32_t use_lightmaps : 1;
				uint32_t use_voxelgi : 1;
				uint32_t use_sdfgi : 1;
				uint32_t use_multiview : 1;
				uint32_t use_16_bit_shadows : 1;
				uint32_t use_32_bit_shadows : 1;
				uint32_t use_shadow_cubemaps : 1;
				uint32_t use_shadow_dual_paraboloid : 1;
				uint32_t use_rr_guide : 1;
				uint32_t use_sss_albedo : 1;
				uint32_t use_combined_specular : 1; // A view draws opaque surfaces without separate specular while others need it.
			};
		};
	};

	GlobalPipelineData global_pipeline_data_compiled = {};
	GlobalPipelineData global_pipeline_data_required = {};

	void _update_global_pipeline_data_requirements_from_project();
	void _update_global_pipeline_data_requirements_from_light_storage();
	void _guess_global_pipeline_data_requirements_from_shaders();
	void _geometry_instance_add_surface_with_material(GeometryInstanceForwardClustered *ginstance, uint32_t p_surface, SceneShaderForwardClustered::MaterialData *p_material, uint32_t p_material_id, uint32_t p_shader_id, RID p_mesh);
	void _geometry_instance_add_surface_with_material_chain(GeometryInstanceForwardClustered *ginstance, uint32_t p_surface, SceneShaderForwardClustered::MaterialData *p_material, RID p_mat_src, RID p_mesh);
	void _geometry_instance_add_surface(GeometryInstanceForwardClustered *ginstance, uint32_t p_surface, RID p_material, RID p_mesh);
	void _geometry_instance_update(RenderGeometryInstance *p_geometry_instance);
	void _mesh_compile_pipeline_for_surface(SceneShaderForwardClustered::ShaderData *p_shader, void *p_mesh_surface, bool p_ubershader, bool p_instanced_surface, RSE::PipelineSource p_source, SceneShaderForwardClustered::ShaderData::PipelineKey &r_pipeline_key, LocalVector<Ref<PipelineCompilation>> *r_compilations = nullptr);
	void _mesh_compile_pipelines_for_surface(const SurfacePipelineData &p_surface, const GlobalPipelineData &p_global, RSE::PipelineSource p_source, LocalVector<Ref<PipelineCompilation>> *r_compilations = nullptr);
	void _mesh_generate_all_pipelines_for_surface_cache(GeometryInstanceSurfaceDataCache *p_surface_cache, const GlobalPipelineData &p_global);
	void _update_dirty_geometry_instances();
	void _update_dirty_geometry_pipelines();
	bool _wait_for_first_draw_pipelines(RenderBufferDataForwardClustered *p_rb_data);
	bool _cluster_has_element(const Ref<RenderBufferDataForwardClustered> &p_rb_data, ClusterBuilderRD::ElementType p_type) const;

	// Global data about the scene that can be used to pre-allocate resources without relying on culling.
	struct GlobalSurfaceData {
		bool screen_texture_used = false;
		bool normal_texture_used = false;
		bool depth_texture_used = false;
		bool sss_used = false;
		bool sss_world_radius_used = false;
	} global_surface_data;

	/* Render List */

	struct RenderList {
		LocalVector<GeometryInstanceSurfaceDataCache *> elements;
		LocalVector<RenderElementInfo> element_info;

		void clear() {
			elements.clear();
			element_info.clear();
		}

		//should eventually be replaced by radix

		struct SortByKey {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				return (A->sort.sort_key2 == B->sort.sort_key2) ? (A->sort.sort_key1 < B->sort.sort_key1) : (A->sort.sort_key2 < B->sort.sort_key2);
			}
		};

		void sort_by_key() {
			SortArray<GeometryInstanceSurfaceDataCache *, SortByKey> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		// Same fields as SortByKey, but a mesh change is ordered before a material change: priority, shader, geometry,
		// surface, material, then the remaining low bits. Where a geometry change costs more API calls than a material
		// change (WebGPU: two vertex buffers + an index buffer vs one bind group), this binds each mesh once per shader.
		struct SortByKeyGeometryFirst {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				if (A->sort.priority != B->sort.priority) {
					return A->sort.priority < B->sort.priority;
				}
				if (A->sort.shader_id != B->sort.shader_id) {
					return A->sort.shader_id < B->sort.shader_id;
				}
				if (A->sort.geometry_id != B->sort.geometry_id) {
					return A->sort.geometry_id < B->sort.geometry_id;
				}
				if (A->sort.surface_index != B->sort.surface_index) {
					return A->sort.surface_index < B->sort.surface_index;
				}
				if (A->sort.material_id_hi != B->sort.material_id_hi) {
					return A->sort.material_id_hi < B->sort.material_id_hi;
				}
				if (A->sort.material_id_lo != B->sort.material_id_lo) {
					return A->sort.material_id_lo < B->sort.material_id_lo;
				}
				return (A->sort.sort_key1 & 0xFFFF) < (B->sort.sort_key1 & 0xFFFF);
			}
		};

		void sort_by_key_geometry_first() {
			SortArray<GeometryInstanceSurfaceDataCache *, SortByKeyGeometryFirst> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		void sort_by_key_range(uint32_t p_from, uint32_t p_size) {
			SortArray<GeometryInstanceSurfaceDataCache *, SortByKey> sorter;
			sorter.sort(elements.ptr() + p_from, p_size);
		}

		// Shadow passes draw the *shadow* variant of each surface, which is shared by every material that does not
		// change the shadow shader, so group by that variant (and the mesh surface/LOD) instead of by the full material
		// key; consecutive same-variant elements then become one instanced draw (see _fill_instance_data's p_shadow).
		_FORCE_INLINE_ static bool shadow_variant_equal(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) {
			return A->shader_shadow == B->shader_shadow && A->material_uniform_set_shadow == B->material_uniform_set_shadow &&
					A->surface_shadow == B->surface_shadow && A->sort.lod_index == B->sort.lod_index &&
					(A->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS) == (B->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS);
		}

		struct SortByShadowVariant {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				if (A->shader_shadow != B->shader_shadow) {
					return A->shader_shadow < B->shader_shadow;
				}
				if (A->material_uniform_set_shadow != B->material_uniform_set_shadow) {
					return A->material_uniform_set_shadow < B->material_uniform_set_shadow;
				}
				if (A->surface_shadow != B->surface_shadow) {
					return A->surface_shadow < B->surface_shadow;
				}
				const uint64_t la = A->sort.lod_index, lb = B->sort.lod_index;
				if (la != lb) {
					return la < lb;
				}
				return (A->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS) < (B->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS);
			}
		};

		void sort_by_shadow_variant_range(uint32_t p_from, uint32_t p_size) {
			SortArray<GeometryInstanceSurfaceDataCache *, SortByShadowVariant> sorter;
			sorter.sort(elements.ptr() + p_from, p_size);
		}

		struct SortByDepth {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				return (A->owner->depth < B->owner->depth);
			}
		};

		void sort_by_depth() { //used for shadows

			SortArray<GeometryInstanceSurfaceDataCache *, SortByDepth> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		struct SortByReverseDepthAndPriority {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				return (A->sort.priority == B->sort.priority) ? (A->owner->depth > B->owner->depth) : (A->sort.priority < B->sort.priority);
			}
		};

		void sort_by_reverse_depth_and_priority() { //used for alpha

			SortArray<GeometryInstanceSurfaceDataCache *, SortByReverseDepthAndPriority> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		_FORCE_INLINE_ void add_element(GeometryInstanceSurfaceDataCache *p_element) {
			elements.push_back(p_element);
		}
	};

	RenderList render_list[RENDER_LIST_MAX];

	virtual void _update_shader_quality_settings() override;

	/* Effects */

	RendererRD::TAA *taa = nullptr;
	RendererRD::FSR2Effect *fsr2_effect = nullptr;
	// Made the first time a viewport asks for FSR 3, so its shaders compile only for a game that uses it.
	RendererRD::FSR3Effect *fsr3_effect = nullptr;
	RendererRD::HistoryResolve *history_resolve = nullptr;
	RendererRD::SSEffects *ss_effects = nullptr;

#ifdef METAL_MFXTEMPORAL_ENABLED
	RendererRD::MFXTemporalEffect *mfx_temporal_effect = nullptr;
#endif
	RendererRD::MotionVectorsStore *motion_vectors_store = nullptr;
	// Made the first time a frame has strand hair.
	RendererRD::StrandHairComposite *strand_hair_composite = nullptr;

	/* Cluster builder */

	ClusterBuilderSharedDataRD cluster_builder_shared;
	ClusterBuilderRD *current_cluster_builder = nullptr;

	/* SDFGI */
	void _update_sdfgi(RenderDataRD *p_render_data);

	/* Volumetric fog */
	RID shadow_sampler;

	void _update_volumetric_fog(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const Projection &p_cam_projection, const Transform3D &p_cam_transform, const Transform3D &p_prev_cam_inv_transform, RID p_shadow_atlas, int p_directional_light_count, bool p_use_directional_shadows, int p_positional_light_count, int p_voxel_gi_count, const PagedArray<RID> &p_fog_volumes);

	/* Render shadows */

	void _render_shadow_pass(RID p_light, RID p_shadow_atlas, int p_pass, const PagedArray<RenderGeometryInstance *> &p_instances, float p_lod_distance_multiplier = 0, float p_screen_mesh_lod_threshold = 0.0, bool p_open_pass = true, bool p_close_pass = true, bool p_clear_region = true, RenderingServerTypes::RenderInfo *p_render_info = nullptr, const Size2i &p_viewport_size = Size2i(1, 1), const Transform3D &p_main_cam_transform = Transform3D());
	void _render_shadow_clipmap_pass(const RenderDataRD *p_render_data, const RenderShadowData &p_pass, float p_lod_distance_multiplier, const Size2i &p_viewport_size);
	void _render_shadow_begin();
	void _render_shadow_append(RID p_framebuffer, const PagedArray<RenderGeometryInstance *> &p_instances, const Projection &p_projection, const Transform3D &p_transform, float p_zfar, float p_bias, float p_normal_bias, bool p_reverse_cull_face, bool p_use_dp, bool p_use_dp_flip, bool p_use_pancake, float p_lod_distance_multiplier = 0.0, float p_screen_mesh_lod_threshold = 0.0, const Rect2i &p_rect = Rect2i(), bool p_flip_y = false, bool p_clear_region = true, bool p_begin = true, bool p_end = true, RenderingServerTypes::RenderInfo *p_render_info = nullptr, const Size2i &p_viewport_size = Size2i(1, 1), const Transform3D &p_main_cam_transform = Transform3D());
	void _render_shadow_process();
	void _render_shadow_end();

	/* Render Scene */
	void _process_ssao(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_buffers, const Projection *p_projections);
	bool _gtao_bent_normals_active(RID p_environment);
	void _process_gtao(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_buffers, const Projection *p_projections, float p_taa_frame_count); // GTAO
	void _process_ssil(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_buffers, const Projection *p_projections, const Transform3D &p_transform);
	void _process_ssr(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_slices, const Projection *p_projections, const Vector3 *p_eye_offsets, const Transform3D &p_transform);
	void _process_sscs(Ref<RenderSceneBuffersRD> p_render_buffers, const Projection *p_projections, const Transform3D &p_transform, const LocalVector<int> &p_contact_shadows, const LocalVector<RID> &p_positional_contact_shadows, const RenderShadowData *p_render_shadows, float p_taa_frame_count);
	void _copy_framebuffer_to_ss_effects(Ref<RenderSceneBuffersRD> p_render_buffers, bool p_use_ssil, bool p_use_ssr);
	void _pre_opaque_render(RenderDataRD *p_render_data, bool p_use_ssao, bool p_use_ssil, bool p_use_ssr, bool p_use_sscs, bool p_use_gi, const RID *p_normal_roughness_slices, const RID *p_voxel_gi_buffer_slices);
	// The lights, shadow maps and fog the strand hair is shaded with.
	// Where a directional shadow's cascade goes in the atlas.
	Rect2i _directional_shadow_rect(RID p_light_instance, RID p_light, int p_pass) const;
	void _render_strand_hair_shadows(const RenderDataRD *p_render_data);
	void _setup_strand_hair_input(const RenderDataRD *p_render_data, RendererRD::StrandHairSource::Input &r_input);
	void _resolve_depth(Ref<RenderSceneBuffersRD> p_render_buffers, uint32_t p_view, int p_samples);
	void _process_sss(Ref<RenderSceneBuffersRD> p_render_buffers, const Projection &p_camera, bool p_sss_albedo);

	/* Hardware ray tracing (native Vulkan ray queries), all in render_forward_clustered_raytracing.cpp. */
	struct RaytracingState {
		RendererRD::RaytracingScene *scene = nullptr; // Created on first use.
		RendererRD::RaytracingEffects *effects = nullptr;

		// What the scene cull handed over for the next render, see raytracing_set_scene().
		bool pending = false;
		RID pending_scenario;
		RID pending_viewport;
		LocalVector<RaytracingInstance> pending_instances;
		LocalVector<RID> pending_lights; // The scenario's omni and spot light instances, on screen or not.
		bool visible_alpha = false; // This frame's surfaces include one with MASK_ALPHA.
		LocalVector<RendererRD::RaytracingScene::Surface> surfaces;

		// The render in progress.
		bool active = false;
		// DLSS Ray Reconstruction denoises this frame: the passes below hand it their noisy signals instead of filtering them.
		bool ray_reconstruction = false;
		RID tlas;
		RSE::ViewportRaytracingQuality quality[RSE::VIEWPORT_RAYTRACING_FEATURE_MAX] = {};
		// The render's world space radiance cache, where the setting asks for one; null otherwise.
		Ref<RendererRD::RaytracingWorldCache> world_cache;
		uint32_t hit_light_hash = 0; // Of the lights the last _raytracing_hit_shading() handed over.
	} rt;

	void _raytracing_begin(RenderDataRD *p_render_data, bool p_is_reflection_probe);
	// Makes the scene and the passes (every compute pipeline of them) if they do not exist yet.
	void _raytracing_ensure_created();
	void _raytracing_collect_surfaces(const RaytracingInstance &p_instance, LocalVector<RendererRD::RaytracingScene::Surface> &r_surfaces);
	bool _contact_shadows_wanted(const RenderDataRD *p_render_data) const;
	void _select_positional_contact_shadows(RenderDataRD *p_render_data) const;
	bool _raytracing_shadows_active() const { return rt.active && rt.quality[RSE::VIEWPORT_RAYTRACING_SHADOWS] != RSE::VIEWPORT_RAYTRACING_QUALITY_OFF; }
	void _raytracing_process_shadows(RenderDataRD *p_render_data, const LocalVector<int> &p_directional_shadows);
	void _raytracing_process_ao(RenderDataRD *p_render_data, RID p_normal_roughness);
	bool _raytracing_ao_active() const { return rt.active && rt.quality[RSE::VIEWPORT_RAYTRACING_AMBIENT_OCCLUSION] != RSE::VIEWPORT_RAYTRACING_QUALITY_OFF; }
	void _raytracing_process_reflections(RenderDataRD *p_render_data, RID p_normal_roughness);
	bool _raytracing_reflections_active() const { return rt.active && rt.quality[RSE::VIEWPORT_RAYTRACING_REFLECTIONS] != RSE::VIEWPORT_RAYTRACING_QUALITY_OFF; }
	void _raytracing_process_gi(RenderDataRD *p_render_data, RID p_normal_roughness);
	void _raytracing_hit_shading(RenderDataRD *p_render_data, uint32_t p_shadows, bool p_detail, bool p_cache_sharp = false);
	void _raytracing_update_world_cache(RenderDataRD *p_render_data);
	bool _raytracing_gi_active() const { return rt.active && rt.quality[RSE::VIEWPORT_RAYTRACING_GLOBAL_ILLUMINATION] != RSE::VIEWPORT_RAYTRACING_QUALITY_OFF; }
	Rect2i _raytracing_light_screen_rect(RenderDataRD *p_render_data, const Vector3 &p_position, float p_radius);

	/* Debug */
	void _debug_draw_cluster(Ref<RenderSceneBuffersRD> p_render_buffers);

protected:
	/* setup */

	virtual RID _render_buffers_get_normal_texture(Ref<RenderSceneBuffersRD> p_render_buffers) override;
	virtual RID _render_buffers_get_velocity_texture(Ref<RenderSceneBuffersRD> p_render_buffers) override;

	virtual void environment_set_ssao_quality(RSE::EnvironmentSSAOQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override;
	virtual void environment_set_ssao_method(RSE::EnvironmentSSAOMethod p_method) override; // GTAO
	virtual void environment_set_ssil_quality(RSE::EnvironmentSSILQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override;
	virtual void environment_set_ssr_half_size(bool p_half_size) override;
	virtual void environment_set_ssr_roughness_quality(RSE::EnvironmentSSRRoughnessQuality p_quality) override;

	virtual void sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality p_quality) override;
	virtual void sub_surface_scattering_set_scale(float p_scale, float p_depth_scale) override;

	/* Rendering */

	virtual void _render_scene(RenderDataRD *p_render_data, const Color &p_default_bg_color) override;
	virtual void _render_buffers_debug_draw(const RenderDataRD *p_render_data) override;

	virtual void _render_material(const Transform3D &p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region, float p_exposure_normalization) override;
	virtual void _render_uv2(const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region) override;
	virtual void _render_sdfgi(Ref<RenderSceneBuffersRD> p_render_buffers, const Vector3i &p_from, const Vector3i &p_size, const AABB &p_bounds, const PagedArray<RenderGeometryInstance *> &p_instances, const RID &p_albedo_texture, const RID &p_emission_texture, const RID &p_emission_aniso_texture, const RID &p_geom_facing_texture, float p_exposure_normalization) override;
	virtual void _render_particle_collider_heightfield(RID p_fb, const Transform3D &p_cam_transform, const Projection &p_cam_projection, const PagedArray<RenderGeometryInstance *> &p_instances) override;

public:
	static RenderForwardClustered *get_singleton() { return singleton; }

	ClusterBuilderSharedDataRD *get_cluster_builder_shared() { return &cluster_builder_shared; }
	RendererRD::SSEffects *get_ss_effects() { return ss_effects; }

	/* callback from updating our lighting UBOs, used to populate cluster builder */
	virtual void setup_added_reflection_probe(const Transform3D &p_transform, const Vector3 &p_half_size) override;
	virtual void setup_added_light(const RSE::LightType p_type, const Transform3D &p_transform, float p_radius, float p_spot_aperture, const Vector2 &p_area_size) override;
	virtual void setup_added_decal(const Transform3D &p_transform, const Vector3 &p_half_size) override;

	virtual void base_uniforms_changed() override;

	/* HARDWARE RAY TRACING */

	virtual bool raytracing_is_supported() const override;

	// Cached directional shadow clipmaps (webgpu_notes/TASKS.md 2.89).
	RID shadow_clipmap_dummy_ubo; // What the scene shader's clipmap binding reads while there is no clipmap.
	RendererRD::ShadowClipmapRD *shadow_clipmap_effect = nullptr;
	RID shadow_clipmap_dummy_depth; // The depth array the same binding holds then, on a device that types bindings by texture (WebGPU).
	virtual bool shadow_clipmap_is_supported() const override;
	virtual uint64_t shadow_clipmap_prepare(const Ref<RenderSceneBuffers> &p_render_buffers, uint32_t p_resolution, uint32_t p_levels) override;
	virtual uint32_t shadow_clipmap_get_near_wanted(const Ref<RenderSceneBuffers> &p_render_buffers) override;
	virtual void shadow_clipmap_set_frame(const Ref<RenderSceneBuffers> &p_render_buffers, const void *p_gpu_data, RID p_light, float p_max_distance) override;
	virtual bool atmosphere_is_supported() const override { return atmosphere != nullptr; }
	virtual bool volumetric_clouds_is_supported() const override { return clouds != nullptr && atmosphere != nullptr; }
	virtual bool particle_lights_is_supported() const override { return particle_lights != nullptr; }
	virtual bool raytracing_wants_scene(RID p_viewport) override;
	virtual void raytracing_set_scene(RID p_scenario, RID p_viewport, const RaytracingInstance *p_instances, uint32_t p_count, const RID *p_lights, uint32_t p_light_count) override;

	/* SDFGI UPDATE */

	virtual void sdfgi_update(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_environment, const Vector3 &p_world_position) override;
	virtual int sdfgi_get_pending_region_count(const Ref<RenderSceneBuffers> &p_render_buffers) const override;
	virtual AABB sdfgi_get_pending_region_bounds(const Ref<RenderSceneBuffers> &p_render_buffers, int p_region) const override;
	virtual uint32_t sdfgi_get_pending_region_cascade(const Ref<RenderSceneBuffers> &p_render_buffers, int p_region) const override;
	RID sdfgi_get_ubo() const { return gi.sdfgi_ubo; }

	/* GEOMETRY INSTANCE */

	virtual RenderGeometryInstance *geometry_instance_create(RID p_base) override;
	virtual void geometry_instance_free(RenderGeometryInstance *p_geometry_instance) override;

	virtual uint32_t geometry_instance_get_pair_mask() override;

	/* PIPELINES */

	virtual void mesh_generate_pipelines(RID p_mesh, bool p_background_compilation) override;
	virtual uint32_t get_pipeline_compilations(RSE::PipelineSource p_source) override;
	virtual bool is_pipeline_precompile_supported() const override;
	virtual void precompile_pipelines(BitField<RSE::PipelineFeature> p_features) override;
	virtual uint32_t get_pipeline_compilations_pending() const override;

	/* SHADER LIBRARY */

	virtual void enable_features(BitField<FeatureBits> p_feature_bits) override;
	virtual String get_name() const override;

	virtual bool free(RID p_rid) override;

	virtual void update() override;

	// Cached API_TRAIT_FIRST_INSTANCE_INDEX (see _render_list_template).
	bool use_first_instance = false;

	// Virtualized geometry (TASKS.md 2.72): null unless this device can run it.
	RendererRD::VirtualGeometryRD *virtual_geometry = nullptr;
	RendererRD::Atmosphere *atmosphere = nullptr; // Native devices only.
	RendererRD::Clouds *clouds = nullptr; // Native devices only, with the atmosphere.
	RendererRD::ParticleLightsRD *particle_lights = nullptr; // Native devices only (TASKS.md 2.78).
	RendererRD::VirtualGeometryRD::Result virtual_geometry_result;
	RendererRD::VirtualGeometryRD::Result virtual_geometry_motion_result; // The motion list's.
	int virtual_geometry_debug_mode = -1; // -1: off; else 0 clusters, 1 levels.
	// Culls the virtualized geometry elements of one render list. Occlusion needs the viewport's own depth from last frame.
	void _virtual_geometry_cull(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_render_buffers, RenderListType p_list, RendererRD::VirtualGeometryRD::Context p_context, RendererRD::VirtualGeometryRD::Result &r_result, bool p_use_occlusion);
	bool _virtual_geometry_candidate(const GeometryInstanceSurfaceDataCache *p_surface) const;
	// What the normal path would have counted as primitives for this element, for the rendering info.
	uint32_t _virtual_geometry_cpu_primitives(const GeometryInstanceSurfaceDataCache *p_surface) const;
	// The shadow maps of one batch (_render_shadow_begin() to _render_shadow_end()): each pass adds its view and its
	// virtualized geometry casters, one cull in _render_shadow_process() serves them all.
	RendererRD::VirtualGeometryRD::Result virtual_geometry_shadow_result;
	LocalVector<RendererRD::VirtualGeometryRD::View> virtual_geometry_shadow_views;
	LocalVector<RendererRD::VirtualGeometryRD::CullInstance> virtual_geometry_shadow_instances;
	uint64_t virtual_geometry_shadow_key = 0;
	// Across the frame's batches: what the normal path counted for the casters virtual geometry drew instead.
	int64_t virtual_geometry_shadow_cpu_primitives = 0;
	bool virtual_geometry_shadow_active = false;
	void _virtual_geometry_add_shadow_view(const Projection &p_projection, const Transform3D &p_transform, const Size2i &p_pixels, uint32_t p_from, uint32_t p_count, RenderingServerTypes::RenderInfo *p_render_info);
	void _virtual_geometry_shadow_cull();
	void _virtual_geometry_shadow_info(RenderingServerTypes::RenderInfo *p_render_info);
	// GPU-driven culling (TASKS.md 2.76; render_forward_clustered_gpu_driven.cpp): null unless this device can run it.
	RendererRD::GpuDrivenRD *gpu_driven = nullptr;
	RendererRD::GpuDrivenRD::Result gpu_driven_result; // The opaque list's.
	RendererRD::GpuDrivenRD::Result gpu_driven_motion_result; // The motion list's.
	// The shadow maps of one batch: each pass adds its view, its MultiMesh casters and (with the two-phase cull) its runs of
	// mesh instance casters; one cull serves them all. The runs' bounds and ids are by index in the shadow render list.
	RendererRD::GpuDrivenRD::Result gpu_driven_shadow_result;
	LocalVector<RendererRD::GpuDrivenRD::View> gpu_driven_shadow_views;
	LocalVector<RendererRD::GpuDrivenRD::MultiMeshDraw> gpu_driven_shadow_multimeshes;
	LocalVector<RendererRD::GpuDrivenRD::Run> gpu_driven_shadow_runs;
	LocalVector<RendererRD::GpuDrivenRD::ShadowPass> gpu_driven_shadow_passes;
	LocalVector<int32_t> gpu_driven_shadow_pass_for; // By index in scene_state.shadow_passes: the entry of gpu_driven_shadow_passes, or -1.
	LocalVector<AABB> gpu_driven_shadow_bounds;
	LocalVector<uint32_t> gpu_driven_shadow_ids;
	RID gpu_driven_shadow_atlas; // The shadow atlas of the pass being set up (the positional lights' maps are in it).
	bool _gpu_driven_active(bool p_is_reflection_probe, bool p_is_multiview) const;
	// _fill_instance_data() keeps the world bounds of the camera's lists' elements while this is on (it has the
	// instance in hand already), by list index.
	bool gpu_driven_collect_bounds = false;
	LocalVector<AABB> gpu_driven_bounds[RENDER_LIST_MAX];
	LocalVector<uint32_t> gpu_driven_ids; // By list index, for the opaque list.
	// Whether the opaque list's cull is in two phases this frame (it is begun before the depth pre-pass, finished after it).
	bool gpu_driven_two_phase = false;
	bool _gpu_driven_candidate(const GeometryInstanceSurfaceDataCache *p_surface) const;
	bool _gpu_driven_multimesh_candidate(const GeometryInstanceSurfaceDataCache *p_surface) const;
	void _gpu_driven_fill_multimesh(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod, uint32_t p_list_index, uint32_t p_view_index, RendererRD::GpuDrivenRD::MultiMeshDraw &r_draw) const;
	// Culls the instances of one render list's draws: runs of mesh instances and MultiMeshes.
	// p_two_phase begins the two-phase cull, if this view can (see GpuDrivenRD::cull_begin()); returns whether it did.
	// p_this_frame_depth culls against the pyramid the second phase of the camera's cull built.
	bool _gpu_driven_cull(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_render_buffers, RenderListType p_list, RendererRD::GpuDrivenRD::Context p_context, RendererRD::GpuDrivenRD::Result &r_result, bool p_use_occlusion, bool p_two_phase = false, bool p_this_frame_depth = false);
	void _gpu_driven_cull_finish(const Ref<RenderSceneBuffersRD> &p_render_buffers);
	// The stable id of a mesh instance surface (its cache keeps it until the cache goes).
	uint32_t _gpu_driven_id(GeometryInstanceSurfaceDataCache *p_surface);
	bool _gpu_driven_shadow_candidate(const GeometryInstanceSurfaceDataCache *p_surface) const;
	void _gpu_driven_add_shadow_view(RID p_framebuffer, const Rect2i &p_rect, bool p_flip_y, const Projection &p_projection, const Transform3D &p_transform, uint32_t p_from, uint32_t p_count);
	void _gpu_driven_shadow_cull();
	// After every shadow pass drew its first phase: the second phase of the maps that have one, drawn on top of the first.
	void _gpu_driven_shadow_finish();
	void _gpu_driven_clear_shadow();
	// Order the opaque list by mesh before material (see RenderList::SortByKeyGeometryFirst); tied to API_TRAIT_BATCH_INSTANCE_DRAWS for now.
	bool geometry_first_sort = false;

	RenderForwardClustered();
	~RenderForwardClustered();
};
} // namespace RendererSceneRenderImplementation
