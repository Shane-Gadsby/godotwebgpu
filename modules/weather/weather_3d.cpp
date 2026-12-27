/**************************************************************************/
/*  weather_3d.cpp                                                        */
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

#ifndef _3D_DISABLED // the weather is a 3D node and follows the 3D camera: a build without 3D has none

#include "weather_3d.h"

#include "weather_exclusion_3d.h"
#include "weather_shaders.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/multimesh.h"
#include "scene/resources/shader.h"
#include "scene/resources/texture.h"
#include "servers/rendering/rendering_server.h"

// Drops per cubic metre of the rain volume, at an intensity of 1, for each quality.
static const float RAIN_DROPS_PER_CUBIC_METRE[3] = { 0.25f, 0.6f, 1.2f };
static const int RAIN_MAX_DROPS = 250000;
static const int RAIN_MIN_DROPS = 1000;

bool Weather3D::globals_registered = false;

// ---------------------------------------------------------------------------------------------------------------------
// State.

Weather3D::State Weather3D::_state_from_preset(const Ref<WeatherPreset> &p_preset) {
	State s;
	if (p_preset.is_valid()) {
		s.rain_intensity = p_preset->get_rain_intensity();
		s.wetness = p_preset->get_wetness();
		s.puddles = p_preset->get_puddles();
		s.wind = p_preset->get_wind();
		s.lens_drops = p_preset->get_lens_drops();
		s.rain_brightness = p_preset->get_rain_brightness();
	}
	return s;
}

Weather3D::State Weather3D::_blend(const State &p_a, const State &p_b, float p_t) {
	State s;
	s.rain_intensity = Math::lerp(p_a.rain_intensity, p_b.rain_intensity, p_t);
	s.wetness = Math::lerp(p_a.wetness, p_b.wetness, p_t);
	s.puddles = Math::lerp(p_a.puddles, p_b.puddles, p_t);
	s.wind = p_a.wind.lerp(p_b.wind, p_t);
	s.lens_drops = Math::lerp(p_a.lens_drops, p_b.lens_drops, p_t);
	s.rain_brightness = Math::lerp(p_a.rain_brightness, p_b.rain_brightness, p_t);
	return s;
}

static float _slew(float p_value, float p_target, float p_up_per_second, float p_down_per_second, float p_delta) {
	if (p_target > p_value) {
		return MIN(p_value + p_up_per_second * p_delta, p_target);
	}
	return MAX(p_value - p_down_per_second * p_delta, p_target);
}

void Weather3D::_apply_state_immediately() {
	State target = _state_from_preset(preset);
	current = target;
	transitioning = false;
	to_preset.unref();
	transition_time = 0.0f;
}

void Weather3D::set_preset(const Ref<WeatherPreset> &p_preset) {
	preset = p_preset;
	_apply_state_immediately();
}

Ref<WeatherPreset> Weather3D::get_preset() const {
	return preset;
}

void Weather3D::transition_to(const Ref<WeatherPreset> &p_preset, float p_duration) {
	ERR_FAIL_COND(p_preset.is_null());
	if (p_duration <= 0.0f || !is_inside_tree()) {
		set_preset(p_preset);
		return;
	}
	// A transition begun in the middle of another one starts from where that one has got to.
	State start;
	if (transitioning) {
		float t = CLAMP(transition_time / transition_duration, 0.0f, 1.0f);
		t = t * t * (3.0f - 2.0f * t);
		start = _blend(from_state, _state_from_preset(to_preset), t);
	} else {
		start = _state_from_preset(preset);
	}
	from_state = start;
	to_preset = p_preset;
	transition_duration = p_duration;
	transition_time = 0.0f;
	transitioning = true;
}

bool Weather3D::is_transitioning() const {
	return transitioning;
}

float Weather3D::get_transition_progress() const {
	if (!transitioning) {
		return 1.0f;
	}
	return CLAMP(transition_time / transition_duration, 0.0f, 1.0f);
}

void Weather3D::set_surface_state(float p_wetness, float p_puddles) {
	current.wetness = CLAMP(p_wetness, 0.0f, 1.0f);
	current.puddles = CLAMP(p_puddles, 0.0f, 1.0f);
}

float Weather3D::get_rain_intensity() const {
	return current.rain_intensity;
}

float Weather3D::get_wetness() const {
	return current.wetness;
}

float Weather3D::get_puddles() const {
	return current.puddles;
}

Vector3 Weather3D::get_wind() const {
	return current.wind;
}

float Weather3D::get_lens_drops() const {
	return current.lens_drops;
}

int Weather3D::get_rain_drop_count() const {
	return rain_drop_count;
}

bool Weather3D::is_surface_wetness_supported() const {
	return RS::get_singleton() != nullptr && RS::get_singleton()->is_weather_supported();
}

// ---------------------------------------------------------------------------------------------------------------------
// Children.

int Weather3D::_compute_drop_count() const {
	const float volume = MAX(rain_volume_size.x * rain_volume_size.y * rain_volume_size.z, 1.0f);
	return CLAMP(int(volume * RAIN_DROPS_PER_CUBIC_METRE[rain_quality]), RAIN_MIN_DROPS, RAIN_MAX_DROPS);
}

void Weather3D::_rebuild_rain() {
	if (rain_instance == nullptr) {
		return;
	}
	rain_drop_count = _compute_drop_count();

	// One streak: a quad that is one unit long and two across; the vertex shader places and shapes it, so the geometry is
	// the same for every drop and only the instance id says which one it is.
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	Vector<Vector3> vertices = { Vector3(-1, 0, 0), Vector3(1, 0, 0), Vector3(-1, 1, 0), Vector3(1, 1, 0) };
	Vector<Vector3> normals = { Vector3(0, 0, 1), Vector3(0, 0, 1), Vector3(0, 0, 1), Vector3(0, 0, 1) };
	Vector<Vector2> uvs = { Vector2(0, 0), Vector2(1, 0), Vector2(0, 1), Vector2(1, 1) };
	Vector<int32_t> indices = { 0, 1, 2, 2, 1, 3 };
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	// Where a drop is drawn depends on the camera, not on this node, so no box around the node can say whether to cull it.
	const AABB everywhere(Vector3(-1.0e6f, -1.0e6f, -1.0e6f), Vector3(2.0e6f, 2.0e6f, 2.0e6f));
	mesh->set_custom_aabb(everywhere);

	rain_multimesh.instantiate();
	rain_multimesh->set_transform_format(MultiMesh::TRANSFORM_3D);
	rain_multimesh->set_mesh(mesh);
	rain_multimesh->set_instance_count(rain_drop_count);
	rain_multimesh->set_custom_aabb(everywhere);
	rain_instance->set_multimesh(rain_multimesh);
}

void Weather3D::_ensure_children() {
	if (rain_instance == nullptr) {
		rain_shader.instantiate();
		rain_shader->set_code(weather_get_rain_shader_code());
		rain_material.instantiate();
		rain_material->set_shader(rain_shader);

		rain_instance = memnew(MultiMeshInstance3D);
		rain_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		rain_instance->set_gi_mode(GeometryInstance3D::GI_MODE_DISABLED);
		rain_instance->set_material_override(rain_material);
		rain_instance->set_visible(false);
		add_child(rain_instance, false, INTERNAL_MODE_FRONT);
		_rebuild_rain();
	}
	if (lens_instance == nullptr) {
		lens_shader.instantiate();
		lens_shader->set_code(weather_get_lens_shader_code());
		lens_material.instantiate();
		lens_material->set_shader(lens_shader);
		lens_material->set_render_priority(Material::RENDER_PRIORITY_MAX);

		Ref<QuadMesh> quad;
		quad.instantiate();
		quad->set_size(Vector2(2.0f, 2.0f));
		lens_instance = memnew(MeshInstance3D);
		lens_instance->set_mesh(quad);
		lens_instance->set_material_override(lens_material);
		lens_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		lens_instance->set_gi_mode(GeometryInstance3D::GI_MODE_DISABLED);
		lens_instance->set_custom_aabb(AABB(Vector3(-1.0e6f, -1.0e6f, -1.0e6f), Vector3(2.0e6f, 2.0e6f, 2.0e6f)));
		lens_instance->set_visible(false);
		add_child(lens_instance, false, INTERNAL_MODE_FRONT);
	}
}

Camera3D *Weather3D::_get_camera() const {
	if (!camera_path.is_empty()) {
		return Object::cast_to<Camera3D>(get_node_or_null(camera_path));
	}
	Viewport *vp = get_viewport();
	return vp != nullptr ? vp->get_camera_3d() : nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Per frame.

void Weather3D::_update_camera(double p_delta) {
	Camera3D *camera = _get_camera();
	if (camera == nullptr || p_delta <= 0.0) {
		have_last_camera = false;
		camera_velocity = Vector3();
		return;
	}
	const Vector3 position = camera->get_global_position();
	if (have_last_camera) {
		Vector3 v = (position - last_camera_position) / float(p_delta);
		// A teleport (a respawn, a new section) is not a speed: keep the last velocity for a frame.
		if (v.length() < 1500.0f) {
			camera_velocity = v;
		}
	}
	last_camera_position = position;
	have_last_camera = true;
	camera_speed_smooth = Math::lerp(camera_speed_smooth, (float)camera_velocity.length(), 1.0f - Math::exp(-float(p_delta) * 4.0f));
}

void Weather3D::_collect_exclusions() {
	exclusion_transforms.clear();
	exclusion_fades.clear();
	camera_excluded = false;

	Camera3D *camera = _get_camera();
	const Vector3 eye = camera != nullptr ? camera->get_global_position() : Vector3();
	const Ref<World3D> world = get_world_3d();

	struct Candidate {
		float distance = 0.0f;
		WeatherExclusion3D *volume = nullptr;
		bool operator<(const Candidate &p_other) const { return distance < p_other.distance; }
	};
	LocalVector<Candidate> candidates;
	for (WeatherExclusion3D *volume : WeatherExclusion3D::get_instances()) {
		if (volume->get_world_3d() != world) {
			continue;
		}
		const Transform3D t = volume->get_volume_transform();
		// Roughly the distance to the box: to its centre, less the half diagonal.
		const float radius = (t.basis.get_column(0) + t.basis.get_column(1) + t.basis.get_column(2)).length();
		candidates.push_back({ float(t.origin.distance_to(eye)) - radius, volume });
		camera_excluded = camera_excluded || (camera != nullptr && volume->has_point(eye));
	}
	if (candidates.size() > uint32_t(WeatherExclusion3D::MAX_VOLUMES)) {
		candidates.sort();
		candidates.resize(WeatherExclusion3D::MAX_VOLUMES);
	}
	for (const Candidate &c : candidates) {
		exclusion_transforms.push_back(c.volume->get_volume_transform());
		exclusion_fades.push_back(c.volume->get_edge_fade());
	}
}

void Weather3D::_update_rain() {
	if (rain_instance == nullptr) {
		return;
	}
	const bool show = weather_enabled && rain_enabled && current.rain_intensity > 0.002f;
	rain_instance->set_visible(show);
	if (!show) {
		return;
	}
	const Vector3 fall(current.wind.x, current.wind.y - rain_fall_speed, current.wind.z);
	Ref<ShaderMaterial> m = rain_material;
	m->set_shader_parameter("box_size", rain_volume_size);
	m->set_shader_parameter("fall_velocity", fall);
	m->set_shader_parameter("camera_velocity", camera_velocity);
	m->set_shader_parameter("density", current.rain_intensity);
	m->set_shader_parameter("shutter", rain_shutter);
	m->set_shader_parameter("streak_max", rain_max_streak);
	m->set_shader_parameter("drop_width", rain_drop_width);
	m->set_shader_parameter("rain_color", Vector3(rain_color.r, rain_color.g, rain_color.b));
	m->set_shader_parameter("opacity", rain_opacity * current.rain_brightness);

	PackedVector4Array boxes;
	boxes.resize_initialized(WeatherExclusion3D::MAX_VOLUMES * 4);
	Vector4 *w = boxes.ptrw();
	for (uint32_t i = 0; i < exclusion_transforms.size(); i++) {
		const Transform3D &t = exclusion_transforms[i];
		Vector3 half_size;
		for (int axis = 0; axis < 3; axis++) {
			const Vector3 column = t.basis.get_column(axis);
			const Vector3 n = column.normalized();
			half_size[axis] = column.length();
			w[i * 4 + axis] = Vector4(n.x, n.y, n.z, -n.dot(t.origin));
		}
		w[i * 4 + 3] = Vector4(half_size.x, half_size.y, half_size.z, 0.0f);
	}
	m->set_shader_parameter("exclusion_boxes", boxes);
	m->set_shader_parameter("exclusion_count", int(exclusion_transforms.size()));
}

void Weather3D::_update_lens(double p_delta) {
	if (lens_instance == nullptr) {
		return;
	}
	const bool show = weather_enabled && lens_drops_enabled && current.lens_drops > 0.002f;
	lens_instance->set_visible(show);
	if (!show) {
		return;
	}
	// Speed turns the way the water runs from straight down towards the flow direction and draws the drops out.
	const float speed01 = CLAMP(camera_speed_smooth / 80.0f, 0.0f, 1.0f);
	Vector2 flow = Vector2(0.0f, 1.0f).lerp(lens_flow_direction.normalized(), speed01);
	if (flow.length_squared() < 0.0001f) {
		flow = Vector2(0.0f, 1.0f);
	}
	Ref<ShaderMaterial> m = lens_material;
	m->set_shader_parameter("amount", current.lens_drops);
	m->set_shader_parameter("slide_dir", flow.normalized());
	m->set_shader_parameter("stretch", speed01);
	m->set_shader_parameter("drop_scale", lens_drop_scale);
}

void Weather3D::_publish_surface() {
	RenderingServer *rs = RS::get_singleton();
	if (rs == nullptr) {
		return;
	}
	const bool on = weather_enabled && surface_wetness_enabled;
	rs->weather_set_enabled(on);
	if (!on) {
		return;
	}
	rs->weather_set_quality(RSE::WeatherQuality(CLAMP(surface_quality, 0, 2)));
	rs->weather_set_parameter(RSE::WEATHER_PARAM_WETNESS, current.wetness);
	rs->weather_set_parameter(RSE::WEATHER_PARAM_PUDDLES, current.puddles);
	rs->weather_set_parameter(RSE::WEATHER_PARAM_RAIN, current.rain_intensity);
	rs->weather_set_parameter(RSE::WEATHER_PARAM_DARKENING, wetness_darkening);
	rs->weather_set_parameter(RSE::WEATHER_PARAM_PUDDLE_SIZE, puddle_size);
	rs->weather_set_dry_layers(dry_layers);
	TypedArray<Transform3D> volumes;
	PackedFloat32Array fades;
	for (uint32_t i = 0; i < exclusion_transforms.size(); i++) {
		volumes.push_back(exclusion_transforms[i]);
		fades.push_back(exclusion_fades[i]);
	}
	rs->weather_set_dry_volumes(volumes, fades);
	rs->weather_set_puddle_mask(puddle_mask.is_valid() ? puddle_mask->get_rid() : RID(), puddle_mask_rect);
}

void Weather3D::_publish_globals() {
	RenderingServer *rs = RS::get_singleton();
	if (rs == nullptr || !globals_registered) {
		return;
	}
	rs->global_shader_parameter_set("weather_wind", current.wind);
	rs->global_shader_parameter_set("weather_rain", current.rain_intensity);
	rs->global_shader_parameter_set("weather_wetness", current.wetness);
}

void Weather3D::_update(double p_delta) {
	const float delta = float(p_delta);
	if (transitioning) {
		transition_time += delta;
		if (transition_time >= transition_duration) {
			preset = to_preset;
			to_preset.unref();
			transitioning = false;
			emit_signal(SNAME("transition_finished"));
		}
	}

	State target;
	if (transitioning) {
		float t = CLAMP(transition_time / transition_duration, 0.0f, 1.0f);
		t = t * t * (3.0f - 2.0f * t);
		target = _blend(from_state, _state_from_preset(to_preset), t);
	} else {
		target = _state_from_preset(preset);
	}

	current.rain_intensity = target.rain_intensity;
	current.wind = target.wind;
	current.rain_brightness = target.rain_brightness;
	// The ground wets as fast as the rain says and dries slowly, and puddles fill more slowly than the ground wets.
	const float wet_up = 1.0f / MAX(wetting_time, 0.01f);
	const float wet_down = 1.0f / MAX(drying_time, 0.01f);
	current.wetness = _slew(current.wetness, target.wetness, wet_up, wet_down, delta);
	current.puddles = _slew(current.puddles, target.puddles, wet_up / 1.5f, wet_down * 1.25f, delta);
	_collect_exclusions();
	// No drops land on a lens that is indoors: they dry off as they do when the rain stops.
	const float lens_target = camera_excluded ? 0.0f : target.lens_drops;
	current.lens_drops = _slew(current.lens_drops, lens_target, 0.25f, 1.0f / MAX(lens_drying_time, 0.01f), delta);

	_update_camera(p_delta);
	_update_rain();
	_update_lens(p_delta);
	_publish_surface();
	_publish_globals();
}

void Weather3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (Engine::get_singleton()->is_editor_hint()) {
				return;
			}
			_ensure_children();
			_apply_state_immediately();
			set_process_internal(true);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (Engine::get_singleton()->is_editor_hint()) {
				return;
			}
			_update(get_process_delta_time());
		} break;
		case NOTIFICATION_EXIT_TREE: {
			RenderingServer *rs = RS::get_singleton();
			if (rs != nullptr && !Engine::get_singleton()->is_editor_hint()) {
				// The scene leaves, and so does the weather it had put on the surfaces.
				rs->weather_set_enabled(false);
				rs->weather_set_dry_volumes(TypedArray<Transform3D>(), PackedFloat32Array());
				if (globals_registered) {
					rs->global_shader_parameter_set("weather_rain", 0.0f);
					rs->global_shader_parameter_set("weather_wetness", 0.0f);
					rs->global_shader_parameter_set("weather_wind", Vector3());
				}
			}
		} break;
		default:
			break;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Properties.

void Weather3D::set_weather_enabled(bool p_enabled) {
	weather_enabled = p_enabled;
}

bool Weather3D::is_weather_enabled() const {
	return weather_enabled;
}

void Weather3D::set_camera_path(const NodePath &p_path) {
	camera_path = p_path;
	have_last_camera = false;
}

NodePath Weather3D::get_camera_path() const {
	return camera_path;
}

void Weather3D::set_rain_enabled(bool p_enabled) {
	rain_enabled = p_enabled;
}

bool Weather3D::is_rain_enabled() const {
	return rain_enabled;
}

void Weather3D::set_rain_quality(RainQuality p_quality) {
	ERR_FAIL_INDEX(p_quality, 3);
	if (rain_quality == p_quality) {
		return;
	}
	rain_quality = p_quality;
	_rebuild_rain();
}

Weather3D::RainQuality Weather3D::get_rain_quality() const {
	return rain_quality;
}

void Weather3D::set_rain_volume_size(const Vector3 &p_size) {
	rain_volume_size = p_size.max(Vector3(2.0f, 2.0f, 2.0f));
	_rebuild_rain();
}

Vector3 Weather3D::get_rain_volume_size() const {
	return rain_volume_size;
}

void Weather3D::set_rain_fall_speed(float p_speed) {
	rain_fall_speed = MAX(p_speed, 0.1f);
}

float Weather3D::get_rain_fall_speed() const {
	return rain_fall_speed;
}

void Weather3D::set_rain_drop_width(float p_width) {
	rain_drop_width = MAX(p_width, 0.0005f);
}

float Weather3D::get_rain_drop_width() const {
	return rain_drop_width;
}

void Weather3D::set_rain_color(const Color &p_color) {
	rain_color = p_color;
}

Color Weather3D::get_rain_color() const {
	return rain_color;
}

void Weather3D::set_rain_opacity(float p_opacity) {
	rain_opacity = MAX(p_opacity, 0.0f);
}

float Weather3D::get_rain_opacity() const {
	return rain_opacity;
}

void Weather3D::set_rain_shutter(float p_shutter) {
	rain_shutter = MAX(p_shutter, 0.0f);
}

float Weather3D::get_rain_shutter() const {
	return rain_shutter;
}

void Weather3D::set_rain_max_streak(float p_length) {
	rain_max_streak = MAX(p_length, 0.1f);
}

float Weather3D::get_rain_max_streak() const {
	return rain_max_streak;
}

void Weather3D::set_surface_wetness_enabled(bool p_enabled) {
	surface_wetness_enabled = p_enabled;
}

bool Weather3D::is_surface_wetness_enabled() const {
	return surface_wetness_enabled;
}

void Weather3D::set_surface_quality(int p_quality) {
	surface_quality = CLAMP(p_quality, 0, 2);
}

int Weather3D::get_surface_quality() const {
	return surface_quality;
}

void Weather3D::set_wetting_time(float p_seconds) {
	wetting_time = MAX(p_seconds, 0.01f);
}

float Weather3D::get_wetting_time() const {
	return wetting_time;
}

void Weather3D::set_drying_time(float p_seconds) {
	drying_time = MAX(p_seconds, 0.01f);
}

float Weather3D::get_drying_time() const {
	return drying_time;
}

void Weather3D::set_wetness_darkening(float p_amount) {
	wetness_darkening = CLAMP(p_amount, 0.0f, 2.0f);
}

float Weather3D::get_wetness_darkening() const {
	return wetness_darkening;
}

void Weather3D::set_puddle_size(float p_size) {
	puddle_size = MAX(p_size, 0.1f);
}

float Weather3D::get_puddle_size() const {
	return puddle_size;
}

void Weather3D::set_puddle_mask(const Ref<Texture2D> &p_texture) {
	puddle_mask = p_texture;
}

Ref<Texture2D> Weather3D::get_puddle_mask() const {
	return puddle_mask;
}

void Weather3D::set_puddle_mask_rect(const Rect2 &p_rect) {
	puddle_mask_rect = p_rect;
}

Rect2 Weather3D::get_puddle_mask_rect() const {
	return puddle_mask_rect;
}

void Weather3D::set_dry_layers(uint32_t p_layers) {
	dry_layers = p_layers;
}

uint32_t Weather3D::get_dry_layers() const {
	return dry_layers;
}

void Weather3D::set_lens_drops_enabled(bool p_enabled) {
	lens_drops_enabled = p_enabled;
}

bool Weather3D::is_lens_drops_enabled() const {
	return lens_drops_enabled;
}

void Weather3D::set_lens_drop_scale(float p_scale) {
	lens_drop_scale = CLAMP(p_scale, 0.2f, 5.0f);
}

float Weather3D::get_lens_drop_scale() const {
	return lens_drop_scale;
}

void Weather3D::set_lens_flow_direction(const Vector2 &p_direction) {
	lens_flow_direction = p_direction;
}

Vector2 Weather3D::get_lens_flow_direction() const {
	return lens_flow_direction;
}

void Weather3D::set_lens_drying_time(float p_seconds) {
	lens_drying_time = MAX(p_seconds, 0.01f);
}

float Weather3D::get_lens_drying_time() const {
	return lens_drying_time;
}

void Weather3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_weather_enabled", "enabled"), &Weather3D::set_weather_enabled);
	ClassDB::bind_method(D_METHOD("is_weather_enabled"), &Weather3D::is_weather_enabled);
	ClassDB::bind_method(D_METHOD("set_preset", "preset"), &Weather3D::set_preset);
	ClassDB::bind_method(D_METHOD("get_preset"), &Weather3D::get_preset);
	ClassDB::bind_method(D_METHOD("set_camera_path", "path"), &Weather3D::set_camera_path);
	ClassDB::bind_method(D_METHOD("get_camera_path"), &Weather3D::get_camera_path);

	ClassDB::bind_method(D_METHOD("set_rain_enabled", "enabled"), &Weather3D::set_rain_enabled);
	ClassDB::bind_method(D_METHOD("is_rain_enabled"), &Weather3D::is_rain_enabled);
	ClassDB::bind_method(D_METHOD("set_rain_quality", "quality"), &Weather3D::set_rain_quality);
	ClassDB::bind_method(D_METHOD("get_rain_quality"), &Weather3D::get_rain_quality);
	ClassDB::bind_method(D_METHOD("set_rain_volume_size", "size"), &Weather3D::set_rain_volume_size);
	ClassDB::bind_method(D_METHOD("get_rain_volume_size"), &Weather3D::get_rain_volume_size);
	ClassDB::bind_method(D_METHOD("set_rain_fall_speed", "speed"), &Weather3D::set_rain_fall_speed);
	ClassDB::bind_method(D_METHOD("get_rain_fall_speed"), &Weather3D::get_rain_fall_speed);
	ClassDB::bind_method(D_METHOD("set_rain_drop_width", "width"), &Weather3D::set_rain_drop_width);
	ClassDB::bind_method(D_METHOD("get_rain_drop_width"), &Weather3D::get_rain_drop_width);
	ClassDB::bind_method(D_METHOD("set_rain_color", "color"), &Weather3D::set_rain_color);
	ClassDB::bind_method(D_METHOD("get_rain_color"), &Weather3D::get_rain_color);
	ClassDB::bind_method(D_METHOD("set_rain_opacity", "opacity"), &Weather3D::set_rain_opacity);
	ClassDB::bind_method(D_METHOD("get_rain_opacity"), &Weather3D::get_rain_opacity);
	ClassDB::bind_method(D_METHOD("set_rain_shutter", "shutter"), &Weather3D::set_rain_shutter);
	ClassDB::bind_method(D_METHOD("get_rain_shutter"), &Weather3D::get_rain_shutter);
	ClassDB::bind_method(D_METHOD("set_rain_max_streak", "length"), &Weather3D::set_rain_max_streak);
	ClassDB::bind_method(D_METHOD("get_rain_max_streak"), &Weather3D::get_rain_max_streak);

	ClassDB::bind_method(D_METHOD("set_surface_wetness_enabled", "enabled"), &Weather3D::set_surface_wetness_enabled);
	ClassDB::bind_method(D_METHOD("is_surface_wetness_enabled"), &Weather3D::is_surface_wetness_enabled);
	ClassDB::bind_method(D_METHOD("set_surface_quality", "quality"), &Weather3D::set_surface_quality);
	ClassDB::bind_method(D_METHOD("get_surface_quality"), &Weather3D::get_surface_quality);
	ClassDB::bind_method(D_METHOD("set_wetting_time", "seconds"), &Weather3D::set_wetting_time);
	ClassDB::bind_method(D_METHOD("get_wetting_time"), &Weather3D::get_wetting_time);
	ClassDB::bind_method(D_METHOD("set_drying_time", "seconds"), &Weather3D::set_drying_time);
	ClassDB::bind_method(D_METHOD("get_drying_time"), &Weather3D::get_drying_time);
	ClassDB::bind_method(D_METHOD("set_wetness_darkening", "amount"), &Weather3D::set_wetness_darkening);
	ClassDB::bind_method(D_METHOD("get_wetness_darkening"), &Weather3D::get_wetness_darkening);
	ClassDB::bind_method(D_METHOD("set_puddle_size", "size"), &Weather3D::set_puddle_size);
	ClassDB::bind_method(D_METHOD("get_puddle_size"), &Weather3D::get_puddle_size);
	ClassDB::bind_method(D_METHOD("set_puddle_mask", "texture"), &Weather3D::set_puddle_mask);
	ClassDB::bind_method(D_METHOD("get_puddle_mask"), &Weather3D::get_puddle_mask);
	ClassDB::bind_method(D_METHOD("set_puddle_mask_rect", "rect"), &Weather3D::set_puddle_mask_rect);
	ClassDB::bind_method(D_METHOD("get_puddle_mask_rect"), &Weather3D::get_puddle_mask_rect);
	ClassDB::bind_method(D_METHOD("set_dry_layers", "layers"), &Weather3D::set_dry_layers);
	ClassDB::bind_method(D_METHOD("get_dry_layers"), &Weather3D::get_dry_layers);

	ClassDB::bind_method(D_METHOD("set_lens_drops_enabled", "enabled"), &Weather3D::set_lens_drops_enabled);
	ClassDB::bind_method(D_METHOD("is_lens_drops_enabled"), &Weather3D::is_lens_drops_enabled);
	ClassDB::bind_method(D_METHOD("set_lens_drop_scale", "scale"), &Weather3D::set_lens_drop_scale);
	ClassDB::bind_method(D_METHOD("get_lens_drop_scale"), &Weather3D::get_lens_drop_scale);
	ClassDB::bind_method(D_METHOD("set_lens_flow_direction", "direction"), &Weather3D::set_lens_flow_direction);
	ClassDB::bind_method(D_METHOD("get_lens_flow_direction"), &Weather3D::get_lens_flow_direction);
	ClassDB::bind_method(D_METHOD("set_lens_drying_time", "seconds"), &Weather3D::set_lens_drying_time);
	ClassDB::bind_method(D_METHOD("get_lens_drying_time"), &Weather3D::get_lens_drying_time);

	ClassDB::bind_method(D_METHOD("transition_to", "preset", "duration"), &Weather3D::transition_to);
	ClassDB::bind_method(D_METHOD("is_transitioning"), &Weather3D::is_transitioning);
	ClassDB::bind_method(D_METHOD("get_transition_progress"), &Weather3D::get_transition_progress);
	ClassDB::bind_method(D_METHOD("set_surface_state", "wetness", "puddles"), &Weather3D::set_surface_state);

	ClassDB::bind_method(D_METHOD("get_rain_intensity"), &Weather3D::get_rain_intensity);
	ClassDB::bind_method(D_METHOD("get_wetness"), &Weather3D::get_wetness);
	ClassDB::bind_method(D_METHOD("get_puddles"), &Weather3D::get_puddles);
	ClassDB::bind_method(D_METHOD("get_wind"), &Weather3D::get_wind);
	ClassDB::bind_method(D_METHOD("get_lens_drops"), &Weather3D::get_lens_drops);
	ClassDB::bind_method(D_METHOD("get_rain_drop_count"), &Weather3D::get_rain_drop_count);
	ClassDB::bind_method(D_METHOD("is_surface_wetness_supported"), &Weather3D::is_surface_wetness_supported);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "weather_enabled"), "set_weather_enabled", "is_weather_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "preset", PROPERTY_HINT_RESOURCE_TYPE, "WeatherPreset"), "set_preset", "get_preset");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "camera", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Camera3D"), "set_camera_path", "get_camera_path");

	ADD_GROUP("Rain", "rain_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "rain_enabled"), "set_rain_enabled", "is_rain_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "rain_quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), "set_rain_quality", "get_rain_quality");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "rain_volume_size", PROPERTY_HINT_NONE, "suffix:m"), "set_rain_volume_size", "get_rain_volume_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rain_fall_speed", PROPERTY_HINT_RANGE, "0.1,40,0.1,or_greater,suffix:m/s"), "set_rain_fall_speed", "get_rain_fall_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rain_drop_width", PROPERTY_HINT_RANGE, "0.0005,0.1,0.0005,suffix:m"), "set_rain_drop_width", "get_rain_drop_width");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "rain_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_rain_color", "get_rain_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rain_opacity", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater"), "set_rain_opacity", "get_rain_opacity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rain_shutter", PROPERTY_HINT_RANGE, "0,0.1,0.0005,suffix:s"), "set_rain_shutter", "get_rain_shutter");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rain_max_streak", PROPERTY_HINT_RANGE, "0.1,40,0.1,or_greater,suffix:m"), "set_rain_max_streak", "get_rain_max_streak");

	ADD_GROUP("Surfaces", "surface_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "surface_wetness_enabled"), "set_surface_wetness_enabled", "is_surface_wetness_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "surface_quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), "set_surface_quality", "get_surface_quality");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wetting_time", PROPERTY_HINT_RANGE, "0.01,3600,0.01,or_greater,suffix:s"), "set_wetting_time", "get_wetting_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "drying_time", PROPERTY_HINT_RANGE, "0.01,3600,0.01,or_greater,suffix:s"), "set_drying_time", "get_drying_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wetness_darkening", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_wetness_darkening", "get_wetness_darkening");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "puddle_size", PROPERTY_HINT_RANGE, "0.1,50,0.1,or_greater,suffix:m"), "set_puddle_size", "get_puddle_size");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "puddle_mask", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_puddle_mask", "get_puddle_mask");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "puddle_mask_rect", PROPERTY_HINT_NONE, "suffix:m"), "set_puddle_mask_rect", "get_puddle_mask_rect");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "dry_layers", PROPERTY_HINT_LAYERS_3D_RENDER), "set_dry_layers", "get_dry_layers");

	ADD_GROUP("Lens", "lens_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "lens_drops_enabled"), "set_lens_drops_enabled", "is_lens_drops_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lens_drop_scale", PROPERTY_HINT_RANGE, "0.2,5,0.01"), "set_lens_drop_scale", "get_lens_drop_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "lens_flow_direction"), "set_lens_flow_direction", "get_lens_flow_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lens_drying_time", PROPERTY_HINT_RANGE, "0.01,600,0.01,or_greater,suffix:s"), "set_lens_drying_time", "get_lens_drying_time");

	ADD_SIGNAL(MethodInfo("transition_finished"));

	BIND_ENUM_CONSTANT(RAIN_QUALITY_LOW);
	BIND_ENUM_CONSTANT(RAIN_QUALITY_MEDIUM);
	BIND_ENUM_CONSTANT(RAIN_QUALITY_HIGH);
}

Weather3D::Weather3D() {
}

Weather3D::~Weather3D() {
}

#endif // _3D_DISABLED
