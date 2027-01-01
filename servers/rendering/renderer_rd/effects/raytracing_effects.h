/**************************************************************************/
/*  raytracing_effects.h                                                  */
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

#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/templates/hash_map.h"
#include "servers/rendering/renderer_rd/effects/raytracing_alpha.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_ao.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_denoise.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_gi.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_guides.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_reflections.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_shadows.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_world_cache_update.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_buffer_custom_data_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/rendering_server_enums.h"

namespace RendererRD {

// The world space radiance cache's buffers (shaders/effects/rt_world_cache_inc.glsl), one for each viewport that renders
// with rendering/raytracing/world_radiance_cache. They are kept through a reconfigure: the cells are in world space.
class RaytracingWorldCache : public RenderBufferCustomDataRD {
	GDCLASS(RaytracingWorldCache, RenderBufferCustomDataRD);

public:
	static constexpr uint32_t CELLS = 1 << 19; // 64 bytes each: 32 MiB. A power of two: the shader masks with it.
	static constexpr uint32_t UPDATES = 32768; // Cells an update works out, about: with more asked for, each takes a turn.
	static constexpr uint32_t LIST = 1 << 17; // Cells a frame's list holds.
	static constexpr uint32_t CELL_SIZE = 64;
	static constexpr uint32_t HEADER_SIZE = 16; // The dispatch's three group counts and the list's length.

	RID cells;
	RID list; // What the trace passes ask for.
	RID work; // The list being updated.
	RID results; // The update's results, before they go into the cells.
	RID args; // The update's indirect dispatch.
	uint32_t light_hash = 0;
	uint32_t fast_frames = 0; // Frames left of short averages, after the lighting changed.

	bool allocate();
	virtual void configure(RenderSceneBuffersRD *p_render_buffers) override {}
	virtual void free_data() override;
	virtual void free_data_for_reconfigure() override {}
	~RaytracingWorldCache() { free_data(); }
};

// Ray traced passes on top of the scene's acceleration structures (RaytracingScene): the compute shaders that trace, and
// the denoiser they share. Only ever created on a device with ray queries.
//
// Every feature writes into a texture the raster path already reads (the contact shadow array for shadows, the SSAO
// texture for ambient occlusion, the SSR and SSIL textures for reflections and global illumination), so the scene
// shaders need no new bindings and switching a feature off falls straight back to the raster effect.
//
// Hand-off for an external denoiser (a learned one such as DLSS Ray Reconstruction): each feature's context keeps its
// noisy signal in RB_RT_NOISY (rgb signal, a feature specific extra such as hit distance), next to the guide buffers the
// renderer already has: depth (Forward+'s depth texture), normal and roughness (RB_SCOPE_SSR/RB_NORMAL_ROUGHNESS or the
// forward clustered normal roughness buffer) and motion vectors.
class RaytracingEffects {
public:
	// Per-feature contexts in the render buffers.
	static const StringName &context_shadows();
	static const StringName &context_ao();
	static const StringName &context_reflections();
	static const StringName &context_gi();

	struct FrameParams {
		RID tlas;
		RaytracingAlpha *alpha = nullptr; // What every pass alpha tests with.
		bool visible_alpha = false; // A surface reflection and GI rays can hit (MASK_ALPHA) has an alpha test.
		Projection projection; // The view's projection, as the renderer gives it.
		Projection prev_projection;
		// TAA/DLSS/FSR 2 jitter, in the units Projection::add_jitter_offset() takes. view_projection carries none: the
		// renderer adds it only when it writes the scene UBO, so the depth buffer the effects read is jittered and
		// positions rebuilt without it are up to half a pixel off (enough on a grazing floor to start rays inside it).
		Vector2 jitter;
		Vector2 prev_jitter;
		Transform3D camera_transform;
		Transform3D prev_camera_transform;
		Size2i size;
		uint32_t frame = 0;
	};

	struct DenoiseSettings {
		float max_history = 32.0;
		float depth_tolerance = 0.05;
		bool clamp_history = true;
		int atrous_iterations = 3; // 0 turns the spatial filter off.
		uint32_t interleave = 1; // What the trace pass used; the same value for both.
		float depth_sigma = 0.02;
		float normal_power = 32.0;
		float signal_sigma = 0.0;
		float young_history = 4.0;
		float firefly = 0.0; // Colour signals: how many times brighter than its brightest neighbour a sample may be (0: no limit).
		// The spatial filter at half size: down after the temporal pass, the a trous iterations there (one fewer, each
		// covering what the next one up did), and back up guided by depth and normals. About a third of the filter's cost, for
		// signals smooth enough not to show it (global illumination, ambient occlusion). Only for a full size target.
		enum HalfResFilter {
			HALF_RES_OFF,
			HALF_RES_BILATERAL,
			HALF_RES_NEAREST, // Upsampled from the texel each pixel falls in, blind to edges: only the tests' control.
		};
		HalfResFilter half_res_filter = HALF_RES_OFF;
		// The upsample also weighs each half size texel by how close its signal is to the pixel's own accumulated one (0:
		// off), so detail within one surface, which depth and normals cannot see (a contact shadow), keeps its edge.
		float upsample_signal_sigma = 0.0;
		// Ambient occlusion: the signal is the visibility the rays found, and the Environment's curve turns it into the
		// texture's value in the last pass, on the accumulated and filtered visibility, so every quality converges to the
		// same picture (rt_ao_curve() in rt_denoise.glsl). Relative to the Environment's defaults (power 1.5, intensity 2);
		// a power of 0 writes the signal as it is (shadows).
		float ao_power = 0.0;
		float ao_intensity = 1.0;
		// Reflections: pixels this rough or rougher have no ray traced signal (ReflectionSettings::roughness_cutoff), so
		// the full size spatial filter passes them through instead of filtering zeros. Above 1: off.
		float skip_rough_above = 2.0;
	};

	// How reflection and global illumination rays shade a surface the last frame's picture does not show (rt_hit_inc.glsl).
	struct HitShading {
		static constexpr uint32_t MAX_LIGHTS = 4;
		bool enabled = false;
		RID table; // RaytracingScene::get_hit_table().
		RID textures; // RaytracingScene::get_texture_averages().
		RID sky; // The sky's radiance octahedral map; invalid without a sky.
		bool sky_array = false; // The radiance map is a 2D array (rendering/reflections/sky_reflections/texture_array).
		Color ambient; // Linear, times its energy, as the scene shader's ambient light before the sky.
		float sky_mix = 0.0; // How much the sky's radiance replaces it (0: no sky).
		float sky_energy = 1.0; // The background energy multiplier.
		float ibl_exposure = 1.0;
		float sky_border = 0.0;
		float sky_max_lod = 0.0;
		Basis sky_inverse_orientation;
		float emission_scale = 1.0;
		struct Light {
			Vector3 direction; // Towards the light, world space.
			Color color; // Linear, times its energy as the scene shader gets it.
			uint32_t shadow_mask = 0; // Folded caster layers; 0 for a light without shadows.
			float specular = 0.5; // How much highlight it gives, as the scene shader gets it.
		};
		Light lights[MAX_LIGHTS];
		uint32_t light_count = 0;
		// Omni and spot lights (RTHitPositional): a few per frame, nearest and brightest first.
		static constexpr uint32_t MAX_POSITIONAL = 8;
		struct Positional {
			Vector3 position;
			float inv_range = 1.0;
			Color color; // Linear, times its energy as the scene shader gets it.
			float attenuation = 1.0; // The attenuation (decay) exponent.
			Vector3 spot_direction; // The way a spot light shines.
			float spot_cos_angle = -2.0; // -2: an omni light.
			float spot_exponent = 1.0; // 1 / spot_attenuation.
			uint32_t shadow_mask = 0; // Folded caster layers; 0 for a light without shadows.
			float specular = 1.0; // How much highlight it gives, as the scene shader gets it.
		};
		Positional positional[MAX_POSITIONAL];
		uint32_t positional_count = 0;
		// Which shadow rays a hit casts (RT_HIT_SHADOWS_* in rt_hit_inc.glsl): by the pass's quality.
		enum : uint32_t {
			SHADOWS_DIRECTIONAL = 1,
			SHADOWS_POSITIONAL = 2,
			SHADOWS_SHARED = 4, // The directional lights' rays once per pixel, not once per hit.
		};
		uint32_t shadows = SHADOWS_DIRECTIONAL;
		// The lights' GGX highlights and the environment's reflection on the hit (from the material's roughness, metallic
		// and specular), and the albedo texture at the hit's UV instead of its average (RaytracingScene::set_hit_detail()).
		bool specular = true;
		bool detail = false;
		RID detail_texture; // RaytracingScene::get_texture_detail(); invalid until a texture needed it.
		RID detail_sampler;
		// The environment's reflection, as the scene shader's indirect specular light: none, the sky's radiance map (sky,
		// above) or a colour (linear, times the background energy).
		enum Reflection : uint32_t {
			REFLECTION_NONE,
			REFLECTION_SKY,
			REFLECTION_COLOR,
		};
		Reflection reflection = REFLECTION_NONE;
		Color reflection_color;
		// The world space radiance cache off screen hits are lit from; null without it.
		RaytracingWorldCache *cache = nullptr;
		bool cache_sharp = false; // Each hit still works out its own lights (reflections).
		bool cache_debug = false; // The GI pass shows the cache at the surfaces the camera sees.
	};

	struct ShadowLight {
		bool directional = true;
		Vector3 vector; // Directional: the direction towards the light in world space. Positional: its position.
		float size = 0.0; // Directional: tangent of the half angle. Positional: radius of the light's disk.
		float max_distance = 1000.0; // Directional: ray length. Positional: the light's range.
		uint32_t cull_mask = 0xFF;
		uint32_t samples = 1;
		Rect2i rect; // Positional: the pixels the light can reach; empty for the whole screen.
	};

private:
	enum ShadowMode {
		SHADOW_MODE_DIRECTIONAL,
		SHADOW_MODE_POSITIONAL,
		SHADOW_MODE_MAX,
	};

	enum DenoiseMode {
		DENOISE_MODE_TEMPORAL,
		DENOISE_MODE_ATROUS,
		DENOISE_MODE_ATROUS_R8,
		DENOISE_MODE_COPY,
		DENOISE_MODE_COPY_R8,
		DENOISE_MODE_MIX_RAW,
		DENOISE_MODE_DOWNSAMPLE,
		DENOISE_MODE_UPSAMPLE,
		DENOISE_MODE_UPSAMPLE_R8,
		DENOISE_MODE_MAX,
	};

	struct SceneDataUBO {
		float projection[16];
		float inv_projection[16];
		float view_to_world[16];
		float world_to_view[16];
		float prev_world_to_clip[16];
		float prev_world_to_view[16];
		float camera_world[4];
		float prev_camera_world[4];
		float size[4];
	};

	struct ShadowPushConstant {
		float light[4];
		float bias;
		float normal_bias;
		float max_distance;
		uint32_t cull_mask;
		uint32_t samples;
		uint32_t frame;
		int32_t rect_offset[2];
	};

	struct AOPushConstant {
		float radius;
		float bias;
		float fade_mul;
		float fade_add;
		uint32_t samples;
		uint32_t frame;
		uint32_t interleave;
		uint32_t pad;
	};

	struct ReflectionPushConstant {
		float max_distance;
		float bias;
		float roughness_cutoff;
		float depth_tolerance;
		uint32_t samples;
		uint32_t frame;
		uint32_t last_frame_valid;
		uint32_t interleave;
		uint32_t closest_hit;
		uint32_t alpha_test;
		uint32_t pad[2];
	};

	struct HitLightingUBO {
		float ambient_color[4];
		float sky[4];
		float sky_rotation[12];
		float misc[4];
		float reflection[4];
		uint32_t counts[4];
		uint32_t cache[4];
		float lights[HitShading::MAX_LIGHTS][8];
		float positional[HitShading::MAX_POSITIONAL][16];
	};

	struct WorldCachePushConstant {
		float max_distance;
		float bias;
		uint32_t rays;
		uint32_t max_count;
		uint32_t alpha_test;
		uint32_t apply;
		uint32_t pad[2];
	};

	struct GIPushConstant {
		float max_distance;
		float bias;
		float intensity;
		float depth_tolerance;
		uint32_t samples;
		uint32_t frame;
		uint32_t last_frame_valid;
		uint32_t interleave;
		uint32_t closest_hit;
		uint32_t alpha_test;
		uint32_t environment_rays;
		uint32_t pad;
	};

	struct TemporalPushConstant {
		float max_history;
		float depth_tolerance;
		uint32_t history_valid;
		uint32_t clamp_history;
		int32_t rect_offset[2];
		uint32_t interleave;
		float firefly;
	};

	struct AtrousPushConstant {
		int32_t step_size;
		float depth_sigma;
		float normal_power;
		float signal_sigma;
		float young_history;
		int32_t guide_scale; // 2: the signal is at half size (DenoiseSettings::half_res_filter).
		int32_t rect_offset[2];
		float ao_power; // DenoiseSettings::ao_power and ao_intensity, for the last pass into an R8 target.
		float ao_intensity;
		float skip_rough_above; // DenoiseSettings::skip_rough_above.
		float pad;
	};

	struct ResamplePushConstant {
		float depth_sigma;
		float normal_power;
		uint32_t nearest;
		float signal_sigma;
		float ao_power; // The R8 upsample: DenoiseSettings::ao_power and ao_intensity.
		float ao_intensity;
	};

	RtShadowsShaderRD shadows_shader;
	RID shadows_shader_version;
	RID shadows_pipelines[SHADOW_MODE_MAX];

	RtAoShaderRD ao_shader;
	RID ao_shader_version;
	RID ao_pipeline;

	RtGiShaderRD gi_shader;
	RID gi_shader_version;
	RID gi_pipelines[2]; // By whether the radiance map is an array.

	RtWorldCacheUpdateShaderRD world_cache_shader;
	RID world_cache_shader_version;
	RID world_cache_pipelines[2]; // By whether the radiance map is an array.
	// Bound in the cache's place where there is none: the shader's set has to be complete.
	RID no_cache_cells;
	RID no_cache_list;

	RtReflectionsShaderRD reflections_shader;
	RID reflections_shader_version;
	// By (write hit distance) + 2 * (radiance map is an array).
	RID reflections_pipelines[4];

	struct CopyPushConstant {
		int32_t rect_offset[2];
		float firefly;
		float rough_low; // Only DENOISE_MODE_MIX_RAW reads these two.
		float rough_high;
		float ao_power; // DENOISE_MODE_COPY_R8: passthrough()'s p_ao_power and p_ao_intensity.
		float ao_intensity;
		float pad;
	};

	RtGuidesShaderRD guides_shader;
	RID guides_shader_version;
	RID guides_pipeline;

	RtDenoiseShaderRD denoise_shader;
	RID denoise_shader_version;
	RID denoise_pipelines[DENOISE_MODE_MAX];
	// denoise()'s spatial filter at half size (DenoiseSettings::half_res_filter), after its temporal pass.
	void _denoise_half_res(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer, const RD::Uniform &p_u_scene, const RD::Uniform &p_u_depth, const RD::Uniform &p_u_normal, RID p_temporal, RID p_temporal_depth, RID p_spare_depth, const DenoiseSettings &p_settings, RID p_target, bool p_target_is_r8);

	RID scene_ubo;
	RID hit_lighting_ubo;
	HitShading hit_shading;
	RID nearest_sampler;
	FrameParams frame_params;

	// The frame a feature's history was last written in, by render buffers and context, to tell stale history from fresh.
	HashMap<uint64_t, uint32_t> history_frames;

	void _write_scene_ubo(const FrameParams &p_params);
	RID _scene_set(RID p_shader, Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth, RID p_normal_roughness);
	RID _hit_set(RID p_shader);

public:
	RaytracingEffects();
	~RaytracingEffects();

	// Resources of the denoiser for one feature: a noisy signal texture, two accumulation textures with the depth they are
	// valid at, and two scratch textures for the spatial filter, each with p_layers layers.
	// p_final_format, when given, also creates the texture the scene shader reads the feature's result from (get_final_texture()).
	void allocate_denoiser_buffers(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layers, RD::DataFormat p_final_format = RD::DATA_FORMAT_MAX);
	static bool has_final_texture(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context);
	static RID get_final_texture(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context);
	bool has_denoiser_buffers(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context) const;
	RID get_noisy_texture(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer);

	void begin_frame(const FrameParams &p_params);
	// What the reflection and global illumination passes after it shade off screen hits with.
	void set_hit_shading(const HitShading &p_hit_shading);

	// Whether the denoiser has a usable history for this context and layer from the previous frame. Tracing is only
	// interleaved when it does: the first frames trace every pixel.
	bool has_history(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer = 0) const;

	// Traces shadow rays for one light into the noisy texture's p_layer of the shadows context.
	void trace_shadow(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth, RID p_normal_roughness, const ShadowLight &p_light, uint32_t p_layer);

	struct AOSettings {
		float radius = 1.0; // Metres; the Environment's SSAO radius.
		float intensity = 2.0; // The Environment's SSAO intensity.
		float power = 1.5; // The Environment's SSAO power.
		float fade_from = 50.0; // Metres: the ambient occlusion fades out between these distances.
		float fade_to = 300.0;
		uint32_t samples = 1;
		uint32_t interleave = 1; // Trace every pixel every frame (1), every other frame (2) or every fourth (4).
	};

	// Traces ambient occlusion rays into the noisy texture of the ambient occlusion context.
	void trace_ao(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth, RID p_normal_roughness, const AOSettings &p_settings);

	struct ReflectionSettings {
		float max_distance = 300.0; // Metres a reflected ray looks for a surface.
		float roughness_cutoff = 0.7;
		uint32_t samples = 1;
		uint32_t interleave = 1;
		bool closest_hit = false; // Find the nearest surface along a ray, not just any: several times the cost.
		RID hit_distance_output; // Optional R16F image: the distance each ray hit at, 65504 for a miss (for DLSS Ray Reconstruction).
	};

	// Traces reflection rays into the noisy texture of the reflections context. p_last_frame is the previous frame's
	// colour (invalid when there is none yet): what the rays see is read from it.
	void trace_reflections(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth, RID p_normal_roughness, RID p_last_frame, const ReflectionSettings &p_settings);

	struct GISettings {
		float max_distance = 20.0; // Metres a bounce ray looks for a surface.
		float intensity = 1.0; // The Environment's SSIL intensity.
		uint32_t samples = 1;
		uint32_t interleave = 1;
		bool closest_hit = false;
		// Off screen hits of a pixel that get a ray for the environment's light, at most (rt_gi.glsl); 0: every one of them.
		uint32_t environment_rays = 0;
	};

	static constexpr uint32_t TRACE_INTERLEAVE_COMPACT = 0x100; // RT_INTERLEAVE_COMPACT in rt_common_inc.glsl.
	// The threads a trace pass with this interleave dispatches over a p_size render: only the pixels it traces (see
	// RT_INTERLEAVE_COMPACT in rt_common_inc.glsl).
	static Size2i trace_dispatch_size(const Size2i &p_size, uint32_t p_interleave);
	// The interleave value a trace pass's push constant takes: p_interleave with the compact flag, unless
	// GODOT_RT_SKIP=compact asks for the full dispatch (a debugging aid, read every frame; the same pixels either way).
	static uint32_t trace_interleave(uint32_t p_interleave);

	// Updates the cells the trace passes (and the last update's rays) asked for: after those passes, with set_hit_shading()
	// naming the cache. p_max_distance: how far the cells' rays look for a surface; p_max_count: updates a cell's average
	// runs over.
	void update_world_cache(float p_max_distance, uint32_t p_max_count);

	// Traces diffuse bounce rays into the noisy texture of the global illumination context.
	void trace_gi(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth, RID p_normal_roughness, RID p_last_frame, const GISettings &p_settings);

	// Hand-off to an external denoiser (DLSS Ray Reconstruction): copies the noisy texture of p_layer into p_target as it is,
	// where denoise() would have filtered it, so the scene is lit with the raw signal. The tracing must not be interleaved.
	void passthrough(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer, RID p_depth, RID p_normal_roughness, RID p_target, bool p_target_is_r8, const Rect2i &p_rect = Rect2i(), float p_firefly = 0.0, float p_ao_power = 0.0, float p_ao_intensity = 1.0);
	// Blends the noisy signal back into a target the denoiser already wrote, by roughness: the noisy one below p_rough_low, the
	// denoised one from p_rough_high up. For Ray Reconstruction (see the reflections' notes in TASKS.md 2.70).
	void mix_noisy_by_roughness(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer, RID p_depth, RID p_normal_roughness, RID p_target, float p_rough_low, float p_rough_high, float p_firefly);

	// Writes the normal and roughness guide an external denoiser reads into p_output (RGBA16F at the render size): world
	// space normals in xyz, linear roughness in w, 0 on sky. Needs begin_frame() for the camera.
	void build_normal_roughness_guide(RID p_depth, RID p_normal_roughness, RID p_output);

	// Accumulates the noisy texture of p_layer over time and filters it spatially into p_target (a 2D image: R8 when
	// p_target_is_r8, RGBA16F otherwise).
	void denoise(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer, RID p_depth, RID p_normal_roughness, const DenoiseSettings &p_settings, RID p_target, bool p_target_is_r8, const Rect2i &p_rect = Rect2i());
};

} // namespace RendererRD
