/**************************************************************************/
/*  weather_3d.h                                                          */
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

#include "weather_preset.h"

#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"

class MeshInstance3D;
class MultiMesh;
class MultiMeshInstance3D;
class ShaderMaterial;
class Texture2D;
class Shader;

// Weather for a scene: rain that follows the camera, drops on the lens, and the wetness of every surface, all blended
// between WeatherPresets from script. The surface part is the engine's (RenderingServer.weather_*, Forward+ on a native
// Vulkan driver); the rain and the lens work wherever the renderer draws a spatial shader. See
// webgpu_notes/TASKS.md section 2.88.
class Weather3D : public Node3D {
	GDCLASS(Weather3D, Node3D);

public:
	// Set by the module's start-up once the global shader parameters exist (register_types.cpp).
	static bool globals_registered;

	enum RainQuality {
		RAIN_QUALITY_LOW,
		RAIN_QUALITY_MEDIUM,
		RAIN_QUALITY_HIGH,
	};

	// The values a preset describes, as they are right now.
	struct State {
		float rain_intensity = 0.0f;
		float wetness = 0.0f;
		float puddles = 0.0f;
		Vector3 wind;
		float lens_drops = 0.0f;
		float rain_brightness = 1.0f;
	};

private:
	bool weather_enabled = true;
	Ref<WeatherPreset> preset;
	NodePath camera_path;

	// Rain.
	bool rain_enabled = true;
	RainQuality rain_quality = RAIN_QUALITY_MEDIUM;
	Vector3 rain_volume_size = Vector3(48.0f, 30.0f, 48.0f);
	float rain_fall_speed = 9.0f;
	float rain_drop_width = 0.012f;
	Color rain_color = Color(0.75f, 0.82f, 0.9f);
	float rain_opacity = 0.35f;
	float rain_shutter = 1.0f / 60.0f;
	float rain_max_streak = 6.0f;

	// Surfaces.
	bool surface_wetness_enabled = true;
	int surface_quality = 1;
	float wetting_time = 90.0f;
	float drying_time = 600.0f;
	float wetness_darkening = 1.0f;
	float puddle_size = 3.0f;
	Ref<Texture2D> puddle_mask;
	Rect2 puddle_mask_rect = Rect2(-512, -512, 1024, 1024);
	uint32_t dry_layers = 0;

	// The WeatherExclusion3D boxes of this world, nearest the camera first (refreshed every frame).
	LocalVector<Transform3D> exclusion_transforms;
	LocalVector<float> exclusion_fades;
	bool camera_excluded = false;

	// The lens.
	bool lens_drops_enabled = true;
	float lens_drop_scale = 1.0f;
	Vector2 lens_flow_direction = Vector2(0.0f, -1.0f);
	float lens_drying_time = 8.0f;

	// The blend: from is where the current transition began, to is the preset it heads for.
	State current;
	State from_state;
	Ref<WeatherPreset> to_preset;
	float transition_duration = 0.0f;
	float transition_time = 0.0f;
	bool transitioning = false;

	// The camera's motion, for the length of the streaks and the lens.
	Vector3 last_camera_position;
	bool have_last_camera = false;
	Vector3 camera_velocity;
	float camera_speed_smooth = 0.0f;

	MultiMeshInstance3D *rain_instance = nullptr;
	Ref<MultiMesh> rain_multimesh;
	Ref<ShaderMaterial> rain_material;
	Ref<Shader> rain_shader;
	int rain_drop_count = 0;

	MeshInstance3D *lens_instance = nullptr;
	Ref<ShaderMaterial> lens_material;
	Ref<Shader> lens_shader;

	void _ensure_children();
	void _rebuild_rain();
	int _compute_drop_count() const;
	void _update(double p_delta);
	void _update_camera(double p_delta);
	void _collect_exclusions();
	void _update_rain();
	void _update_lens(double p_delta);
	void _publish_surface();
	void _publish_globals();
	static State _state_from_preset(const Ref<WeatherPreset> &p_preset);
	static State _blend(const State &p_a, const State &p_b, float p_t);
	Camera3D *_get_camera() const;
	void _apply_state_immediately();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_weather_enabled(bool p_enabled);
	bool is_weather_enabled() const;
	void set_preset(const Ref<WeatherPreset> &p_preset);
	Ref<WeatherPreset> get_preset() const;
	void set_camera_path(const NodePath &p_path);
	NodePath get_camera_path() const;

	void set_rain_enabled(bool p_enabled);
	bool is_rain_enabled() const;
	void set_rain_quality(RainQuality p_quality);
	RainQuality get_rain_quality() const;
	void set_rain_volume_size(const Vector3 &p_size);
	Vector3 get_rain_volume_size() const;
	void set_rain_fall_speed(float p_speed);
	float get_rain_fall_speed() const;
	void set_rain_drop_width(float p_width);
	float get_rain_drop_width() const;
	void set_rain_color(const Color &p_color);
	Color get_rain_color() const;
	void set_rain_opacity(float p_opacity);
	float get_rain_opacity() const;
	void set_rain_shutter(float p_shutter);
	float get_rain_shutter() const;
	void set_rain_max_streak(float p_length);
	float get_rain_max_streak() const;

	void set_surface_wetness_enabled(bool p_enabled);
	bool is_surface_wetness_enabled() const;
	void set_surface_quality(int p_quality);
	int get_surface_quality() const;
	void set_wetting_time(float p_seconds);
	float get_wetting_time() const;
	void set_drying_time(float p_seconds);
	float get_drying_time() const;
	void set_wetness_darkening(float p_amount);
	float get_wetness_darkening() const;
	void set_puddle_size(float p_size);
	float get_puddle_size() const;
	void set_puddle_mask(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_puddle_mask() const;
	void set_puddle_mask_rect(const Rect2 &p_rect);
	Rect2 get_puddle_mask_rect() const;
	void set_dry_layers(uint32_t p_layers);
	uint32_t get_dry_layers() const;

	void set_lens_drops_enabled(bool p_enabled);
	bool is_lens_drops_enabled() const;
	void set_lens_drop_scale(float p_scale);
	float get_lens_drop_scale() const;
	void set_lens_flow_direction(const Vector2 &p_direction);
	Vector2 get_lens_flow_direction() const;
	void set_lens_drying_time(float p_seconds);
	float get_lens_drying_time() const;

	void transition_to(const Ref<WeatherPreset> &p_preset, float p_duration);
	bool is_transitioning() const;
	float get_transition_progress() const;
	void set_surface_state(float p_wetness, float p_puddles);

	float get_rain_intensity() const;
	float get_wetness() const;
	float get_puddles() const;
	Vector3 get_wind() const;
	float get_lens_drops() const;
	int get_rain_drop_count() const;
	bool is_surface_wetness_supported() const;

	Weather3D();
	~Weather3D();
};

VARIANT_ENUM_CAST(Weather3D::RainQuality);
