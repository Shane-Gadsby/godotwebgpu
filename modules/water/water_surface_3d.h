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

#include "core/templates/safe_refcount.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/texture_rd.h"

#include "modules/water/ocean_spectrum.h"

class OceanGPU;

// The ocean of one node, created and used on the render thread. The node only reads the flags.
class WaterGPUHandle : public RefCounted {
	GDCLASS(WaterGPUHandle, RefCounted);

public:
	OceanGPU *ocean = nullptr;
	SafeFlag ready;
	SafeFlag failed;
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
	float shore_foam_distance = 1.5f;
	float refraction_strength = 0.05f;
	float normal_strength = 1.0f;
	float reflection_strength = 1.0f;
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

	MeshInstance3D *mesh_instance = nullptr;
	Ref<ShaderMaterial> material;
	Ref<ShaderMaterial> fallback_material;
	Ref<Texture2DArrayRD> displacement_texture;
	Ref<Texture2DArrayRD> normal_texture;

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
	static bool is_underwater_effect_supported();
	bool is_underwater_effect_active() const;
	bool is_camera_underwater() const;
	float get_camera_depth() const;

	static void cleanup_statics();

	WaterSurface3D();
	~WaterSurface3D();
};

VARIANT_ENUM_CAST(WaterSurface3D::SeaState);
