/**************************************************************************/
/*  renderer_viewport.h                                                   */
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

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid_owner.h"
#include "servers/display/display_server_enums.h"
#include "servers/rendering/canvas_lighting_environment_2d.h"
#include "servers/rendering/renderer_scene_render.h"
#include "servers/rendering/rendering_server_enums.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/storage/render_scene_buffers.h"

#include <atomic>

class RendererViewport {
public:
	struct CanvasBase {
	};

	struct Viewport {
		RID self;
		RID parent;

		// use xr interface to override camera positioning and projection matrices and control output
		bool use_xr = false;

		Size2i internal_size;
		Size2i size;
		uint32_t view_count;
		RID camera;
		RID scenario;

		RSE::ViewportScaling3DMode scaling_3d_mode = RSE::VIEWPORT_SCALING_3D_MODE_BILINEAR;
		float scaling_3d_scale = 1.0;
		float scaling_3d_history_scale = 1.0; // FSR 2 and FSR 3 only: the upscaler's output over the window size.
		float fsr_sharpness = 0.2f;
		RSE::ViewportDLSSQuality dlss_quality = RSE::VIEWPORT_DLSS_QUALITY_QUALITY;
		RSE::ViewportFSR3Quality fsr3_quality = RSE::VIEWPORT_FSR3_QUALITY_QUALITY;
		bool dlss_ray_reconstruction = false;
		RSE::ViewportDLSSFrameGeneration dlss_frame_generation = RSE::VIEWPORT_DLSS_FRAME_GENERATION_DISABLED;
		RID dlss_frame_generation_ui_target; // The 2D alone, as premultiplied colour and opacity (DLSS Frame Generation).
		RSE::ViewportFSR3FrameGeneration fsr3_frame_generation = RSE::VIEWPORT_FSR3_FRAME_GENERATION_DISABLED;
		float texture_mipmap_bias = 0.0f;
		RSE::ViewportAnisotropicFiltering anisotropic_filtering_level = RSE::VIEWPORT_ANISOTROPY_4X;
		bool fsr_enabled = false;
		uint32_t jitter_phase_count = 0;
		RSE::ViewportUpdateMode update_mode = RSE::VIEWPORT_UPDATE_WHEN_VISIBLE;
		RID render_target;
		RID render_target_texture;
		Ref<RenderSceneBuffers> render_buffers;

		RSE::ViewportMSAA msaa_2d = RSE::VIEWPORT_MSAA_DISABLED;
		RSE::ViewportMSAA msaa_3d = RSE::VIEWPORT_MSAA_DISABLED;
		RSE::ViewportScreenSpaceAA screen_space_aa = RSE::VIEWPORT_SCREEN_SPACE_AA_DISABLED;
		bool use_taa = false;
		RSE::ViewportRaytracingQuality raytracing_quality[RSE::VIEWPORT_RAYTRACING_FEATURE_MAX] = {};
		RSE::ViewportShadowClipmapQuality shadow_clipmap_quality = RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_OFF;
		bool use_debanding = false;
		bool force_motion_vectors = false;

		RendererSceneRender::CameraData prev_camera_data;
		uint64_t prev_camera_data_frame = 0;
		// CameraAttributes.frame_rate_hold: time since the last camera frame, and whether one has been drawn.
		double held_frame_time = 0.0;
		bool held_frame_drawn = false;

		bool use_occlusion_culling = false;
		bool occlusion_buffer_dirty = false;

		DisplayServerEnums::WindowID viewport_to_screen = DisplayServerEnums::INVALID_WINDOW_ID;
		Rect2 viewport_to_screen_rect;
		bool viewport_render_direct_to_screen = false;

		bool disable_2d = false;
		RSE::ViewportEnvironmentMode disable_environment = RSE::VIEWPORT_ENVIRONMENT_INHERIT;
		bool disable_3d = false;
		bool measure_render_time = false;

		bool snap_2d_transforms_to_pixel = false;
		bool snap_2d_vertices_to_pixel = false;

		uint64_t time_cpu_begin;
		uint64_t time_cpu_end;

		uint64_t time_gpu_begin;
		uint64_t time_gpu_end;

		RID shadow_atlas;
		int shadow_atlas_size = 2048;
		bool shadow_atlas_16_bits = true;

		bool sdf_active = false;
		CanvasLightingEnvironment2D canvas_lighting; // The LightingEnvironment2D node's settings (board task 543).

		float mesh_lod_threshold = 1.0;
		bool gpu_driven_enabled = false;
		RSE::ViewportGPUDrivenQuality gpu_driven_quality = RSE::VIEWPORT_GPU_DRIVEN_QUALITY_OCCLUSION;
		bool virtual_geometry_enabled = true;
		float virtual_geometry_error_threshold = 1.0;
		float virtual_geometry_shadow_error_threshold = 2.0;

		uint64_t last_pass = 0;

		RSE::ViewportDebugDraw debug_draw = RSE::VIEWPORT_DEBUG_DRAW_DISABLED;

		RSE::ViewportClearMode clear_mode = RSE::VIEWPORT_CLEAR_ALWAYS;

		RSE::CanvasItemTextureFilter texture_filter = RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR;
		RSE::CanvasItemTextureRepeat texture_repeat = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED;

		bool transparent_bg = false;
		bool use_hdr_2d = false;
		float window_output_max_value = 1.0;

		uint32_t canvas_cull_mask = 0xffffffff;

		struct CanvasKey {
			int64_t stacking;
			RID canvas;
			bool operator<(const CanvasKey &p_canvas) const {
				if (stacking == p_canvas.stacking) {
					return canvas < p_canvas.canvas;
				}
				return stacking < p_canvas.stacking;
			}
			CanvasKey() {
				stacking = 0;
			}
			CanvasKey(const RID &p_canvas, int p_layer, int p_sublayer) {
				canvas = p_canvas;
				int64_t sign = p_layer < 0 ? -1 : 1;
				stacking = sign * (((int64_t)Math::abs(p_layer)) << 32) + p_sublayer;
			}
			int get_layer() const { return stacking >> 32; }
		};

		struct CanvasData {
			CanvasBase *canvas = nullptr;
			Transform2D transform;
			int layer;
			int sublayer;
		};

		Transform2D global_transform;

		HashMap<RID, CanvasData> canvas_map;

		RenderingServerTypes::RenderInfo render_info;

		// Dynamic 3D resolution (viewport_set_scaling_3d_dynamic()): a controller that picks the 3D scale each frame
		// to hold target_fps. While enabled, `scale` replaces scaling_3d_scale in _configure_3d_render_buffers();
		// scaling_3d_scale stays the user's value and is the starting scale. Disabled, none of this runs.
		struct DynamicScale {
			bool enabled = false;
			float target_fps = 60.0;
			float min_scale = 0.5;
			float max_scale = 1.0;
			float step = 0.05; // Every change is a multiple of it, on a grid of it.
			float scale = 1.0; // The scale in use.

			RSE::ViewportScaling3DDynamicState state = RSE::VIEWPORT_SCALING_3D_DYNAMIC_STATE_OFF;
			RSE::ViewportScaling3DDynamicSource source = RSE::VIEWPORT_SCALING_3D_DYNAMIC_SOURCE_NONE;

			// What the getters return, read from other threads without a sync (rendering_server_default.h).
			std::atomic<float> published_scale = 1.0;
			std::atomic<int> published_state = RSE::VIEWPORT_SCALING_3D_DYNAMIC_STATE_OFF;
			std::atomic<int> published_source = RSE::VIEWPORT_SCALING_3D_DYNAMIC_SOURCE_NONE;

			uint64_t start_usec = 0; // Start (or scene change): the next STARTUP_USEC are ignored.
			uint64_t settle_until_usec = 0; // After a change: samples before this describe the old scale.
			uint32_t settle_frames = 0; // Frames left to skip after a change.
			LocalVector<float> frame_window; // Frame times (ms) since the last decision.
			LocalVector<float> gpu_window; // This viewport's GPU times (ms) since the last decision.
			uint64_t last_gpu_begin = 0; // To tell a fresh GPU result from a repeated one (the web hands out the newest).
			uint64_t last_gpu_sample_usec = 0;
			float gpu_average_ms = 0.0; // Running average, for telling a hitch from sustained load.
			uint32_t gpu_samples_at_start = 0;
			uint32_t frames_at_start = 0;

			// GPU (or frame) time = a + b * scale^2: `a` is the part resolution does not touch (shadows, sky, 2D, the
			// upscale). Fitted from two settled measurements at scales at least 0.1 apart; < 0 until then.
			float model_a = -1.0;
			float point_scale = -1.0; // The last settled measurement, for the next fit.
			float point_ms = 0.0;
			uint64_t point_usec = 0;

			// Frame-time path: the change being verified, CPU-bound backoff, and up-steps that failed (camera-sim's
			// memory), keyed by scale / STEP.
			int probe_dir = 0; // -1: a step down that must show its gain; +1: a step up that must not miss.
			float probe_from = 0.0;
			float probe_before_ms = 0.0;
			float probe_predicted_gain = 0.0;
			uint64_t cpu_retry_usec = 0;
			float cpu_backoff_s = 5.0;
			struct FailedScale {
				uint64_t until_usec = 0;
				float backoff_s = 10.0;
				float frame_ms = 0.0; // The frame time it failed from: a much lighter load makes the failure moot.
			};
			HashMap<int, FailedScale> failed_up;

			// For the verbose log.
			uint32_t changes = 0;
			float last_frame_ms = 0.0; // Medians of the last decision's window.
			float last_measured_ms = 0.0;
		} dynamic;

		Viewport() {
			view_count = 1;
			update_mode = RSE::VIEWPORT_UPDATE_WHEN_VISIBLE;
			clear_mode = RSE::VIEWPORT_CLEAR_ALWAYS;
			transparent_bg = false;
			use_hdr_2d = false;
			window_output_max_value = 1.0;

			viewport_to_screen = DisplayServerEnums::INVALID_WINDOW_ID;
			shadow_atlas_size = 0;
			measure_render_time = false;

			debug_draw = RSE::VIEWPORT_DEBUG_DRAW_DISABLED;
			screen_space_aa = RSE::VIEWPORT_SCREEN_SPACE_AA_DISABLED;
			use_debanding = false;
			use_occlusion_culling = false;
			occlusion_buffer_dirty = true;

			snap_2d_transforms_to_pixel = false;
			snap_2d_vertices_to_pixel = false;

			use_xr = false;
			sdf_active = false;

			time_cpu_begin = 0;
			time_cpu_end = 0;

			time_gpu_begin = 0;
			time_gpu_end = 0;
		}
	};

	HashMap<String, RID> timestamp_vp_map;

	// Compatibility only: OpenGL counts a window's rows from the bottom, a screen rectangle counts them from the top.
	HashMap<DisplayServerEnums::WindowID, int> window_heights;

	uint64_t draw_viewports_pass = 0;

	mutable RID_Owner<Viewport, true> viewport_owner;

	Vector<Viewport *> active_viewports;
	Vector<Viewport *> sorted_active_viewports;
	bool sorted_active_viewports_dirty = false;
	bool accumulating_viewports = false;

	int total_objects_drawn = 0;
	int total_vertices_drawn = 0;
	int total_draw_calls_used = 0;
	int total_canvas_lights_dropped = 0;

	int num_viewports_with_motion_vectors = 0;

	// Dynamic 3D resolution: frame interval measured between draw_viewports() calls, and the settle that a frame-time
	// change imposes on every frame-time controller (they all read the same frame time, user answer Q5).
	int dynamic_viewport_count = 0; // Viewports with dynamic scaling enabled: none, and nothing of it runs.
	uint64_t dynamic_last_frame_usec = 0;
	float dynamic_frame_ms = 0.0;
	float dynamic_frame_average_ms = 0.0; // Running average, for telling a hitch from sustained load.
	float dynamic_refresh_ms = 0.0;
	uint64_t dynamic_frame_time_settle_until_usec = 0;

private:
	Vector<Viewport *> _sort_active_viewports();
	void _viewport_set_size(Viewport *p_viewport, int p_width, int p_height, uint32_t p_view_count);
	bool _viewport_requires_motion_vectors(Viewport *p_viewport);
	void _viewport_set_force_motion_vectors(Viewport *p_viewport, bool p_force_motion_vectors);
	void _configure_3d_render_buffers(Viewport *p_viewport);
	bool _dynamic_scale_active(const Viewport *p_viewport) const;
	float _dynamic_scale_max(const Viewport *p_viewport) const;
	void _dynamic_scale_restart(Viewport *p_viewport, bool p_startup);
	void _dynamic_scale_publish(Viewport *p_viewport);
	void _dynamic_scale_set(Viewport *p_viewport, float p_scale, const String &p_reason);
	float _dynamic_scale_update(Viewport *p_viewport, uint64_t p_now, float p_latency_ms);
	void _dynamic_scale_update_all();
	void _draw_3d(Viewport *p_viewport);
	void _draw_viewport(Viewport *p_viewport);
	bool _viewport_can_draw_to_screen(Viewport *p_viewport, bool p_swap_buffers) const;
	DisplayServerEnums::WindowID _get_containing_window(Viewport *p_viewport);

	// The canvases of the viewport being drawn, in layer order. A member, so that a frame reuses its memory.
	struct CanvasDraw {
		Viewport::CanvasKey key;
		Viewport::CanvasData *value = nullptr;
		bool operator<(const CanvasDraw &p_other) const { return key < p_other.key; }
	};
	LocalVector<CanvasDraw> canvas_draw_list;

	int occlusion_rays_per_thread = 512;

	void _resize_occlusion_culling_buffer(const Size2i &p_size);

public:
	RID viewport_allocate();
	void viewport_initialize(RID p_rid);

#ifndef XR_DISABLED
	void viewport_set_use_xr(RID p_viewport, bool p_use_xr);
#endif // XR_DISABLED

	void viewport_set_size(RID p_viewport, int p_width, int p_height, int p_view_count = 1);

	void viewport_attach_to_screen(RID p_viewport, const Rect2 &p_rect = Rect2(), DisplayServerEnums::WindowID p_screen = DisplayServerEnums::MAIN_WINDOW_ID);
	void viewport_set_render_direct_to_screen(RID p_viewport, bool p_enable);
	void set_window_height(DisplayServerEnums::WindowID p_window, int p_height);

	void viewport_set_active(RID p_viewport, bool p_active);
	void viewport_set_parent_viewport(RID p_viewport, RID p_parent_viewport);

	void viewport_set_scaling_3d_mode(RID p_viewport, RSE::ViewportScaling3DMode p_mode);
	void viewport_set_scaling_3d_scale(RID p_viewport, float p_scaling_3d_scale);
	void viewport_set_scaling_3d_history_scale(RID p_viewport, float p_history_scale);
	void viewport_set_scaling_3d_dynamic(RID p_viewport, bool p_enabled);
	void viewport_set_scaling_3d_dynamic_target_fps(RID p_viewport, float p_fps);
	void viewport_set_scaling_3d_dynamic_min_scale(RID p_viewport, float p_scale);
	void viewport_set_scaling_3d_dynamic_max_scale(RID p_viewport, float p_scale);
	void viewport_set_scaling_3d_dynamic_step(RID p_viewport, float p_step);
	float viewport_get_scaling_3d_effective_scale(RID p_viewport) const;
	RSE::ViewportScaling3DDynamicState viewport_get_scaling_3d_dynamic_state(RID p_viewport) const;
	RSE::ViewportScaling3DDynamicSource viewport_get_scaling_3d_dynamic_source(RID p_viewport) const;
	void viewport_set_fsr_sharpness(RID p_viewport, float p_sharpness);
	void viewport_set_dlss_quality(RID p_viewport, RSE::ViewportDLSSQuality p_quality);
	void viewport_set_fsr3_quality(RID p_viewport, RSE::ViewportFSR3Quality p_quality);
	void viewport_set_dlss_ray_reconstruction(RID p_viewport, bool p_enabled);
	void viewport_set_dlss_frame_generation(RID p_viewport, RSE::ViewportDLSSFrameGeneration p_mode);
	bool _dlss_frame_generation_wanted(const Viewport *p_viewport) const;
	void viewport_set_fsr3_frame_generation(RID p_viewport, RSE::ViewportFSR3FrameGeneration p_mode);
	bool _fsr3_frame_generation_wanted(const Viewport *p_viewport) const;
	void viewport_reset_temporal_history(RID p_viewport);
	void viewport_set_texture_mipmap_bias(RID p_viewport, float p_mipmap_bias);
	void viewport_set_anisotropic_filtering_level(RID p_viewport, RSE::ViewportAnisotropicFiltering p_anisotropic_filtering_level);

	void viewport_set_update_mode(RID p_viewport, RSE::ViewportUpdateMode p_mode);
	RSE::ViewportUpdateMode viewport_get_update_mode(RID p_viewport) const;
	void viewport_set_vflip(RID p_viewport, bool p_enable);

	void viewport_set_clear_mode(RID p_viewport, RSE::ViewportClearMode p_clear_mode);

	RID viewport_get_render_target(RID p_viewport) const;
	RID viewport_get_texture(RID p_viewport) const;
	RID viewport_get_occluder_debug_texture(RID p_viewport) const;

	void viewport_set_prev_camera_data(RID p_viewport, const RendererSceneRender::CameraData *p_camera_data);
	const RendererSceneRender::CameraData *viewport_get_prev_camera_data(RID p_viewport);

	void viewport_set_disable_2d(RID p_viewport, bool p_disable);
	void viewport_set_environment_mode(RID p_viewport, RSE::ViewportEnvironmentMode p_mode);
	void viewport_set_disable_3d(RID p_viewport, bool p_disable);

	bool viewport_is_environment_disabled(Viewport *viewport);

	void viewport_attach_camera(RID p_viewport, RID p_camera);
	void viewport_set_scenario(RID p_viewport, RID p_scenario);
	void viewport_attach_canvas(RID p_viewport, RID p_canvas);
	void viewport_remove_canvas(RID p_viewport, RID p_canvas);
	void viewport_set_canvas_transform(RID p_viewport, RID p_canvas, const Transform2D &p_offset);
	void viewport_set_transparent_background(RID p_viewport, bool p_enabled);
	void viewport_set_keep_back_buffer_alpha(RID p_viewport, bool p_enabled);
	void viewport_set_use_hdr_2d(RID p_viewport, bool p_use_hdr_2d);

	bool viewport_is_using_hdr_2d(RID p_viewport) const;

	void viewport_set_global_canvas_transform(RID p_viewport, const Transform2D &p_transform);
	void viewport_set_canvas_stacking(RID p_viewport, RID p_canvas, int p_layer, int p_sublayer);

	void viewport_set_canvas_cull_mask(RID p_viewport, uint32_t p_canvas_cull_mask);

	void viewport_set_positional_shadow_atlas_size(RID p_viewport, int p_size, bool p_16_bits = true);
	void viewport_set_positional_shadow_atlas_quadrant_subdivision(RID p_viewport, int p_quadrant, int p_subdiv);

	void viewport_set_msaa_2d(RID p_viewport, RSE::ViewportMSAA p_msaa);
	void viewport_set_msaa_3d(RID p_viewport, RSE::ViewportMSAA p_msaa);
	void viewport_set_screen_space_aa(RID p_viewport, RSE::ViewportScreenSpaceAA p_mode);
	void viewport_set_use_taa(RID p_viewport, bool p_use_taa);
	void viewport_set_raytracing_quality(RID p_viewport, RSE::ViewportRaytracingFeature p_feature, RSE::ViewportRaytracingQuality p_quality);
	RSE::ViewportRaytracingQuality viewport_get_raytracing_quality(RID p_viewport, RSE::ViewportRaytracingFeature p_feature) const;
	void viewport_set_shadow_clipmap_quality(RID p_viewport, RSE::ViewportShadowClipmapQuality p_quality);
	RSE::ViewportShadowClipmapQuality viewport_get_shadow_clipmap_quality(RID p_viewport) const;
	Dictionary viewport_get_shadow_clipmap_info(RID p_viewport);
	void viewport_set_use_debanding(RID p_viewport, bool p_use_debanding);
	void viewport_set_force_motion_vectors(RID p_viewport, bool p_force_motion_vectors);
	void viewport_set_use_occlusion_culling(RID p_viewport, bool p_use_occlusion_culling);
	void viewport_set_occlusion_rays_per_thread(int p_rays_per_thread);
	void viewport_set_occlusion_culling_build_quality(RSE::ViewportOcclusionCullingBuildQuality p_quality);
	void viewport_set_mesh_lod_threshold(RID p_viewport, float p_pixels);
	void viewport_set_virtual_geometry(RID p_viewport, bool p_enabled, float p_error_threshold, float p_shadow_error_threshold);
	void viewport_set_gpu_driven(RID p_viewport, bool p_enabled, RSE::ViewportGPUDrivenQuality p_quality);

	virtual int viewport_get_render_info(RID p_viewport, RSE::ViewportRenderInfoType p_type, RSE::ViewportRenderInfo p_info);
	virtual void viewport_set_debug_draw(RID p_viewport, RSE::ViewportDebugDraw p_draw);

	void viewport_set_measure_render_time(RID p_viewport, bool p_enable);
	float viewport_get_measured_render_time_cpu(RID p_viewport) const;
	float viewport_get_measured_render_time_gpu(RID p_viewport) const;

	void viewport_set_snap_2d_transforms_to_pixel(RID p_viewport, bool p_enabled);
	void viewport_set_snap_2d_vertices_to_pixel(RID p_viewport, bool p_enabled);

	void viewport_set_default_canvas_item_texture_filter(RID p_viewport, RSE::CanvasItemTextureFilter p_filter);
	void viewport_set_default_canvas_item_texture_repeat(RID p_viewport, RSE::CanvasItemTextureRepeat p_repeat);

	void viewport_set_sdf_oversize_and_scale(RID p_viewport, RSE::ViewportSDFOversize p_over_size, RSE::ViewportSDFScale p_scale);
	void viewport_set_canvas_lighting(RID p_viewport, const Dictionary &p_settings);
	Dictionary viewport_get_canvas_gi_info(RID p_viewport);

	virtual RID viewport_find_from_screen_attachment(DisplayServerEnums::WindowID p_id = DisplayServerEnums::MAIN_WINDOW_ID) const;

	void viewport_set_vrs_mode(RID p_viewport, RSE::ViewportVRSMode p_mode);
	void viewport_set_vrs_update_mode(RID p_viewport, RSE::ViewportVRSUpdateMode p_mode);
	void viewport_set_vrs_texture(RID p_viewport, RID p_texture);

	void handle_timestamp(String p_timestamp, uint64_t p_cpu_time, uint64_t p_gpu_time);

	void draw_viewports(bool p_swap_buffers);
	// Whether the last draw had a viewport which draws over its previous picture, so drawing it again changes it.
	bool has_accumulating_viewports() const { return accumulating_viewports; }

	bool free(RID p_rid);

	int get_total_objects_drawn() const;
	int get_total_primitives_drawn() const;
	int get_total_draw_calls_used() const;
	int get_total_canvas_lights_dropped() const;
	int get_num_viewports_with_motion_vectors() const;

	// Workaround for setting this on thread.
	void call_set_vsync_mode(DisplayServerEnums::VSyncMode p_mode, DisplayServerEnums::WindowID p_window);

	RendererViewport();
	virtual ~RendererViewport() {}
};
