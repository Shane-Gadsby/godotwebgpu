/**************************************************************************/
/*  water_surface_3d.h                                                    */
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

#include "core/os/mutex.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/texture_rd.h"

#include "modules/water/ocean_spectrum.h"

class OceanGPU;
class RenderData;

// The ocean of one node, created and used on the render thread. The node only reads the flags.
class WaterGPUHandle : public RefCounted {
	GDCLASS(WaterGPUHandle, RefCounted);

public:
	OceanGPU *ocean = nullptr;
	SafeFlag ready;
	SafeFlag failed;

	// The shore capture, read by the compositor callback of the capture viewport (render thread). The node sets it
	// before it asks for a capture.
	struct ShoreCapture {
		bool active = false;
		float origin_x = 0.0f;
		float origin_z = 0.0f;
		float texel = 1.0f;
		float camera_y = 0.0f;
		float near_d = 0.1f;
		float far_d = 400.0f;
	};
	ShoreCapture capture;
	SafeNumeric<uint32_t> captures_done;

	// The ground map read back to the CPU after each capture (RGBA32F bytes), so the height queries can follow the waves of
	// the shore. Written on the render thread, taken by the node.
	Mutex ground_mutex;
	PackedByteArray ground_bytes;
	Vector2 ground_origin;
	float ground_texel = 1.0f;
	int ground_size = 0;
	SafeNumeric<uint32_t> ground_ready;
	Vector2 pending_origin;
	float pending_texel = 1.0f;
	void shore_ground_data(const PackedByteArray &p_data);

	void shore_render_callback(int p_effect_callback_type, const RenderData *p_render_data);
};

// A sea: an FFT ocean on native Vulkan Forward+ (cascaded displacement, normals and foam from compute shaders, depth
// colour, refraction, screen space reflections), a flat shaded plane elsewhere, and a CPU height query that matches the
// waves on screen whichever of the two is drawn. See webgpu_notes/TASKS.md section 2.79.
class WaterSurface3D : public Node3D {
	GDCLASS(WaterSurface3D, Node3D);

public:
	enum SeaState {
		SEA_STATE_CALM,
		SEA_STATE_CHOPPY,
		SEA_STATE_STORM,
		SEA_STATE_CUSTOM,
	};

private:
	// Waves.
	SeaState sea_state = SEA_STATE_CHOPPY;
	float wind_speed = 10.0f;
	float wind_direction = 0.0f; // Degrees.
	float fetch = 100.0f; // Kilometers.
	float swell = 0.3f;
	float swell_direction = 40.0f; // Degrees.
	float wave_height = 1.0f;
	float choppiness = 1.0f;
	float tile_size = 400.0f;
	int random_seed = 0;
	float time_scale = 1.0f;

	// Look.
	Color shallow_color = Color(0.10, 0.50, 0.52);
	Color deep_color = Color(0.01, 0.10, 0.20);
	Vector3 absorption = Vector3(0.30, 0.055, 0.035);
	float scatter_rate = 0.12f;
	float ambient_glow = 0.12f;
	bool receive_fog = true;
	Color foam_color = Color(0.92, 0.96, 1.0);
	float foam_amount = 1.0f;
	float foam_persistence = 1.5f;
	float shore_foam = 1.0f;
	float shore_foam_distance = 0.9f;
	float refraction_strength = 0.05f;
	float normal_strength = 1.0f;
	float reflection_strength = 1.0f;
	float slope_filtering = 1.0f;
	float glitter_strength = 0.6f;
	float crest_scattering = 1.0f;
	Color crest_color = Color(0.10, 0.62, 0.45);
	float caustics = 1.0f;

	// Shore.
	float shore_waves = 1.0f;
	float shore_wave_height = 1.0f;
	float shore_wave_period = 7.0f;
	float shore_extent = 1024.0f;
	uint32_t shore_capture_mask = 0xFFFFF;
	float swash_dry_rate = 0.004f;
	bool shore_publish = true;
	NodePath sun_path;
	ObjectID sun_light;
	float view_distance = 12000.0f;

	// Under the surface: fog and absorption on everything the camera sees through water, and caustics on what lies below.
	bool underwater_effect = true;
	float underwater_visibility = 1.0f;
	float caustics_strength = 0.8f;
	float caustics_scale = 0.4f;
	float caustics_speed = 1.0f;
	Vector3 caustics_light_direction = Vector3(0.35f, -1.0f, 0.25f);

	// State.
	OceanSpectrum spectrum;
	bool spectrum_dirty = true;
	bool params_dirty = true;
	double wave_time = 0.0;
	bool spectrum_ready = false;
	int sun_search_countdown = 0;
	Vector3 sun_dir_sent;
	float sun_visible_sent = -1.0f;
	bool spectrum_upload = false; // The GPU has not seen the latest spectrum yet.
	Vector4 wave_slope_xx, wave_slope_zz, wave_slope_xz; // Per cascade, from the spectrum.
	float wave_height_rms = 1.0f;

	MeshInstance3D *mesh_instance = nullptr;
	Ref<ShaderMaterial> material;
	Ref<ShaderMaterial> fallback_material;
	Ref<Texture2DArrayRD> displacement_texture;
	Ref<Texture2DArrayRD> normal_texture;
	Ref<Texture2DRD> shore_ground_texture;
	Ref<Texture2DRD> shore_wave_texture;
	Ref<Texture2DRD> shore_swash_texture;

	// The shore capture: a top down orthographic render of the scene's opaque geometry, made rarely, whose depth the
	// OceanGPU turns into a ground map.
	bool shore_active = false;
	RID shore_viewport;
	RID shore_camera;
	RID shore_effect;
	RID shore_compositor;
	int shore_size = 0;
	Vector2 shore_center;
	Vector2 shore_origin_applied;
	bool shore_have_center = false;
	bool shore_capture_dirty = true;
	double shore_last_capture = -100.0;
	uint32_t shore_captures_seen = 0;
	bool shore_globals_added = false;
	LocalVector<float> shore_ground_cpu; // The ground's height per texel, -1e4 where there is none.
	int shore_ground_size = 0;
	Vector2 shore_ground_origin;
	float shore_ground_texel = 1.0f;
	uint32_t shore_ground_seen = 0;
	float _shore_ground_at(int p_x, int p_y) const;
	float _shore_wave_at_texel(int p_x, int p_y) const;
	float _apply_shore_height(const Vector2 &p_xz, float p_sea_height) const;

	// The underwater pass: a screen filling quad drawn after the surface, twice (a multiply pass for the absorption and
	// the caustics, an add pass for the light the water scatters), only while the camera is at or under the surface.
	MeshInstance3D *underwater_quad = nullptr;
	Ref<ShaderMaterial> underwater_material;
	Ref<ShaderMaterial> underwater_add_material;
	bool camera_underwater = false;
	float camera_depth = 0.0f;

	Ref<WaterGPUHandle> gpu;
	int gpu_quality = -1;
	Ref<ArrayMesh> ocean_mesh;
	bool showing_fallback = true;

	struct QualityLevel {
		int resolution;
		int cascades;
		int grid_cells;
		float spacing;
		int ssr_steps;
		int shore_size; // Texels of the shore window a side, 0 for none.
	};
	static QualityLevel _get_quality_level(int p_quality);

	static Ref<Shader> surface_shader;
	static Ref<Shader> fallback_shader;
	static Ref<Shader> surface_shader_no_fog;
	static Ref<Shader> underwater_shader;
	static Ref<Shader> underwater_add_shader;
	static HashMap<uint64_t, Ref<ArrayMesh>> mesh_cache;
	static Ref<ArrayMesh> _build_mesh(const QualityLevel &p_level, float p_view_distance);

	void _update_state(float p_delta);
	void _update_sun();
	void _start_shore();
	void _stop_shore();
	void _update_shore(float p_delta, double p_wrapped_time);
	void _publish_shore_globals();
	DirectionalLight3D *_find_sun(Node *p_node, int p_depth) const;
	void _start_gpu(int p_quality);
	void _stop_gpu(bool p_update_visuals = true);
	void _apply_spectrum();
	void _update_material_params();
	void _update_transform();
	void _show_fallback(bool p_fallback);
	void _update_underwater();
	void _update_underwater_params();
	void _set_custom();
	OceanSettings _make_settings(int p_resolution, int p_cascades) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_sea_state(SeaState p_state);
	SeaState get_sea_state() const;
	void set_wind_speed(float p_speed);
	float get_wind_speed() const;
	void set_wind_direction(float p_degrees);
	float get_wind_direction() const;
	void set_fetch(float p_km);
	float get_fetch() const;
	void set_swell(float p_swell);
	float get_swell() const;
	void set_swell_direction(float p_degrees);
	float get_swell_direction() const;
	void set_wave_height(float p_scale);
	float get_wave_height() const;
	void set_choppiness(float p_choppiness);
	float get_choppiness() const;
	void set_tile_size(float p_meters);
	float get_tile_size() const;
	void set_random_seed(int p_seed);
	int get_random_seed() const;
	void set_time_scale(float p_scale);
	float get_time_scale() const;

	void set_shallow_color(const Color &p_color);
	Color get_shallow_color() const;
	void set_deep_color(const Color &p_color);
	Color get_deep_color() const;
	void set_absorption(const Vector3 &p_absorption);
	Vector3 get_absorption() const;
	void set_scatter_rate(float p_rate);
	float get_scatter_rate() const;
	void set_ambient_glow(float p_glow);
	float get_ambient_glow() const;
	void set_receive_fog(bool p_enabled);
	bool get_receive_fog() const;
	void set_foam_color(const Color &p_color);
	Color get_foam_color() const;
	void set_foam_amount(float p_amount);
	float get_foam_amount() const;
	void set_foam_persistence(float p_seconds);
	float get_foam_persistence() const;
	void set_shore_foam(float p_amount);
	float get_shore_foam() const;
	void set_shore_foam_distance(float p_meters);
	float get_shore_foam_distance() const;
	void set_refraction_strength(float p_strength);
	float get_refraction_strength() const;
	void set_normal_strength(float p_strength);
	float get_normal_strength() const;
	void set_reflection_strength(float p_strength);
	float get_reflection_strength() const;
	void set_shore_waves(float p_amount);
	float get_shore_waves() const;
	void set_shore_wave_height(float p_meters);
	float get_shore_wave_height() const;
	void set_shore_wave_period(float p_seconds);
	float get_shore_wave_period() const;
	void set_shore_extent(float p_meters);
	float get_shore_extent() const;
	void set_shore_capture_mask(uint32_t p_mask);
	uint32_t get_shore_capture_mask() const;
	void set_swash_dry_rate(float p_rate);
	float get_swash_dry_rate() const;
	void set_shore_publish(bool p_enabled);
	bool get_shore_publish() const;
	void request_shore_capture();
	Ref<Texture2DRD> get_shore_ground_texture() const;
	Ref<Texture2DRD> get_shore_wave_texture() const;
	Ref<Texture2DRD> get_shore_swash_texture() const;
	void set_caustics(float p_amount);
	float get_caustics() const;
	void set_sun_path(const NodePath &p_path);
	NodePath get_sun_path() const;
	void set_glitter_strength(float p_amount);
	float get_glitter_strength() const;
	void set_slope_filtering(float p_amount);
	float get_slope_filtering() const;
	void set_crest_scattering(float p_amount);
	float get_crest_scattering() const;
	void set_crest_color(const Color &p_color);
	Color get_crest_color() const;
	void set_view_distance(float p_meters);
	float get_view_distance() const;

	void set_underwater_effect(bool p_enabled);
	bool get_underwater_effect() const;
	void set_underwater_visibility(float p_scale);
	float get_underwater_visibility() const;
	void set_caustics_strength(float p_strength);
	float get_caustics_strength() const;
	void set_caustics_scale(float p_scale);
	float get_caustics_scale() const;
	void set_caustics_speed(float p_speed);
	float get_caustics_speed() const;
	void set_caustics_light_direction(const Vector3 &p_direction);
	Vector3 get_caustics_light_direction() const;

	void set_wave_time(double p_seconds);
	double get_wave_time() const;

	// Queries: evaluated on the CPU from the waves' strongest modes, so they never wait for the GPU.
	float get_height_at(const Vector3 &p_world_position);
	Vector3 get_normal_at(const Vector3 &p_world_position);
	Vector3 get_surface_position_at(const Vector3 &p_world_position);
	PackedFloat32Array get_heights_at(const PackedVector3Array &p_world_positions);
	bool is_underwater(const Vector3 &p_world_position);
	float get_water_level() const;
	bool is_simulation_active() const;
	Ref<Texture2DArrayRD> get_displacement_texture() const;
	Ref<Texture2DArrayRD> get_normal_texture() const;
	float get_query_accuracy();
	Vector3 get_slope_variance();
	static bool is_underwater_effect_supported();
	bool is_underwater_effect_active() const;
	bool is_camera_underwater() const;
	float get_camera_depth() const;

	static void cleanup_statics();

	WaterSurface3D();
	~WaterSurface3D();
};

VARIANT_ENUM_CAST(WaterSurface3D::SeaState);
