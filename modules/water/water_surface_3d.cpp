/**************************************************************************/
/*  water_surface_3d.cpp                                                  */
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

#include "water_surface_3d.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/camera_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "servers/rendering/rendering_server.h"

#include "modules/water/ocean_gpu.h"
#include "modules/water/water_shaders.h"

Ref<Shader> WaterSurface3D::surface_shader;
Ref<Shader> WaterSurface3D::fallback_shader;
Ref<Shader> WaterSurface3D::surface_shader_no_fog;
Ref<Shader> WaterSurface3D::underwater_shader;
Ref<Shader> WaterSurface3D::underwater_add_shader;
HashMap<uint64_t, Ref<ArrayMesh>> WaterSurface3D::mesh_cache;

// ---------------------------------------------------------------------------------------------------------------------
// The GPU side, on the render thread.

static void _water_rt_create(Ref<WaterGPUHandle> p_handle, int p_resolution, int p_cascades, Ref<Texture2DArrayRD> p_displacement, Ref<Texture2DArrayRD> p_normal, Array p_h0) {
	OceanGPU *ocean = OceanGPU::create(p_resolution, p_cascades);
	if (ocean == nullptr) {
		p_handle->failed.set();
		return;
	}
	Vector<Vector<uint8_t>> layers;
	for (int i = 0; i < p_h0.size(); i++) {
		layers.push_back(p_h0[i]);
	}
	ocean->set_spectrum(layers);
	p_handle->ocean = ocean;
	p_displacement->set_texture_rd_rid(ocean->get_displacement_texture());
	p_normal->set_texture_rd_rid(ocean->get_normal_texture());
	p_handle->ready.set();
}

static void _water_rt_set_spectrum(Ref<WaterGPUHandle> p_handle, Array p_h0) {
	if (p_handle->ocean == nullptr) {
		return;
	}
	Vector<Vector<uint8_t>> layers;
	for (int i = 0; i < p_h0.size(); i++) {
		layers.push_back(p_h0[i]);
	}
	p_handle->ocean->set_spectrum(layers);
}

static void _water_rt_update(Ref<WaterGPUHandle> p_handle, PackedFloat32Array p_params) {
	if (p_handle->ocean == nullptr || p_params.size() < 9) {
		return;
	}
	OceanGPU::FrameParams params;
	params.time = p_params[0];
	params.choppiness = p_params[1];
	params.foam_bias = p_params[2];
	params.foam_gain = p_params[3];
	params.foam_decay = p_params[4];
	for (int c = 0; c < OceanSpectrum::MAX_CASCADES; c++) {
		params.tile_length[c] = p_params[5 + c];
	}
	p_handle->ocean->update(params);
}

static void _water_rt_destroy(Ref<WaterGPUHandle> p_handle) {
	if (p_handle->ocean != nullptr) {
		OceanGPU::destroy(p_handle->ocean);
		p_handle->ocean = nullptr;
	}
	p_handle->ready.clear();
}

// ---------------------------------------------------------------------------------------------------------------------

WaterSurface3D::QualityLevel WaterSurface3D::_get_quality_level(int p_quality) {
	static const QualityLevel levels[4] = {
		{ 128, 2, 64, 1.0f, 8 },
		{ 256, 3, 96, 0.75f, 16 },
		{ 256, 4, 128, 0.5f, 24 },
		{ 512, 4, 192, 0.35f, 32 },
	};
	return levels[CLAMP(p_quality, 0, 3)];
}

// Nested rings of the same number of cells, each twice as coarse as the one inside it (a geometry clipmap). A ring has a
// hole where the finer one sits. The vertex shader places the rings; the mesh holds grid coordinates only.
Ref<ArrayMesh> WaterSurface3D::_build_mesh(const QualityLevel &p_level, float p_view_distance) {
	const int cells = p_level.grid_cells;
	const int half = cells / 2;
	const int hole = cells / 4;
	int levels = 3;
	while (levels < 24 && half * p_level.spacing * (float)(1 << (levels - 1)) < p_view_distance) {
		levels++;
	}

	Vector<Vector3> vertices;
	Vector<Vector2> uv;
	Vector<Vector2> uv2;
	Vector<int> indices;
	LocalVector<int> index_map;
	index_map.resize((cells + 1) * (cells + 1));
	for (int level = 0; level < levels; level++) {
		const float spacing = p_level.spacing * (float)(1 << level);
		const bool ring = level > 0;
		for (int iz = -half; iz <= half; iz++) {
			for (int ix = -half; ix <= half; ix++) {
				const int slot = (iz + half) * (cells + 1) + (ix + half);
				if (ring && Math::abs(ix) < hole && Math::abs(iz) < hole) {
					index_map[slot] = -1;
					continue;
				}
				index_map[slot] = vertices.size();
				float fx = 0.0f;
				float fz = 0.0f;
				if (ring && Math::abs(iz) <= hole && Math::abs(ix) == hole) {
					fx = ix < 0 ? -1.0f : 1.0f;
				}
				if (ring && Math::abs(ix) <= hole && Math::abs(iz) == hole) {
					fz = iz < 0 ? -1.0f : 1.0f;
				}
				vertices.push_back(Vector3(ix, 0, iz));
				uv.push_back(Vector2(fx, fz));
				uv2.push_back(Vector2(spacing, level));
			}
		}
		for (int iz = -half; iz < half; iz++) {
			for (int ix = -half; ix < half; ix++) {
				if (ring && ix >= -hole && ix < hole && iz >= -hole && iz < hole) {
					continue;
				}
				const int a = index_map[(iz + half) * (cells + 1) + (ix + half)];
				const int b = index_map[(iz + half) * (cells + 1) + (ix + 1 + half)];
				const int c = index_map[(iz + 1 + half) * (cells + 1) + (ix + half)];
				const int d = index_map[(iz + 1 + half) * (cells + 1) + (ix + 1 + half)];
				indices.push_back(a);
				indices.push_back(b);
				indices.push_back(c);
				indices.push_back(b);
				indices.push_back(d);
				indices.push_back(c);
			}
		}
	}

	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_TEX_UV] = uv;
	arrays[Mesh::ARRAY_TEX_UV2] = uv2;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	mesh->set_custom_aabb(AABB(Vector3(-1.0e6f, -100.0f, -1.0e6f), Vector3(2.0e6f, 200.0f, 2.0e6f)));
	return mesh;
}

OceanSettings WaterSurface3D::_make_settings(int p_resolution, int p_cascades) const {
	OceanSettings s;
	s.resolution = p_resolution;
	s.cascade_count = p_cascades;
	s.tile_length = tile_size;
	s.wind_speed = wind_speed;
	s.wind_direction = Math::deg_to_rad(wind_direction);
	s.fetch = fetch * 1000.0f;
	s.swell = swell;
	s.swell_direction = Math::deg_to_rad(swell_direction);
	s.height_scale = wave_height;
	s.choppiness = choppiness;
	s.seed = (uint32_t)random_seed;
	return s;
}

void WaterSurface3D::_apply_spectrum() {
	QualityLevel level = _get_quality_level(0);
	if (gpu.is_valid() && gpu_quality >= 0) {
		level = _get_quality_level(gpu_quality);
	}
	spectrum.set_settings(_make_settings(level.resolution, level.cascades));
	spectrum_dirty = false;
	spectrum_ready = true;
}

void WaterSurface3D::_start_gpu(int p_quality) {
	_stop_gpu();
	gpu.instantiate();
	gpu_quality = p_quality;
	const QualityLevel level = _get_quality_level(p_quality);
	_apply_spectrum();

	Array h0;
	for (int c = 0; c < level.cascades; c++) {
		h0.push_back(spectrum.get_h0_bytes(c));
	}
	RS::get_singleton()->call_on_render_thread(callable_mp_static(&_water_rt_create).bind(gpu, level.resolution, level.cascades, displacement_texture, normal_texture, h0));

	const uint64_t key = ((uint64_t)p_quality << 32) | (uint32_t)(int)view_distance;
	Ref<ArrayMesh> mesh;
	if (mesh_cache.has(key)) {
		mesh = mesh_cache[key];
	} else {
		mesh = _build_mesh(level, view_distance);
		mesh_cache[key] = mesh;
	}
	ocean_mesh = mesh;
	params_dirty = true;
}

void WaterSurface3D::_stop_gpu(bool p_update_visuals) {
	if (gpu.is_null() || RS::get_singleton() == nullptr) {
		return;
	}
	displacement_texture->set_texture_rd_rid(RID());
	normal_texture->set_texture_rd_rid(RID());
	RS::get_singleton()->call_on_render_thread(callable_mp_static(&_water_rt_destroy).bind(gpu));
	gpu.unref();
	gpu_quality = -1;
	spectrum_dirty = true;
	if (p_update_visuals) {
		_show_fallback(true);
	}
}

void WaterSurface3D::_show_fallback(bool p_fallback) {
	if (p_fallback == showing_fallback && mesh_instance->get_mesh().is_valid() && (p_fallback || ocean_mesh == mesh_instance->get_mesh())) {
		return;
	}
	showing_fallback = p_fallback;
	if (p_fallback) {
		Ref<PlaneMesh> plane;
		plane.instantiate();
		plane->set_size(Size2(view_distance * 2.0f, view_distance * 2.0f));
		plane->set_custom_aabb(AABB(Vector3(-1.0e6f, -100.0f, -1.0e6f), Vector3(2.0e6f, 200.0f, 2.0e6f)));
		mesh_instance->set_mesh(plane);
		mesh_instance->set_material_override(fallback_material);
	} else {
		mesh_instance->set_mesh(ocean_mesh);
		mesh_instance->set_material_override(material);
	}
	params_dirty = true;
}

void WaterSurface3D::_update_material_params() {
	params_dirty = false;
	const QualityLevel level = _get_quality_level(gpu_quality >= 0 ? gpu_quality : 0);
	fallback_material->set_shader_parameter("shallow_color", shallow_color);
	fallback_material->set_shader_parameter("deep_color", deep_color);
	Ref<ShaderMaterial> m = material;
	Ref<Shader> wanted = receive_fog ? surface_shader : surface_shader_no_fog;
	if (m->get_shader() != wanted) {
		m->set_shader(wanted);
	}
	m->set_shader_parameter("ocean_disp", displacement_texture);
	m->set_shader_parameter("ocean_norm", normal_texture);
	const OceanSettings &s = spectrum.get_settings();
	m->set_shader_parameter("cascade_len", Vector4(spectrum.get_tile_length(0), spectrum.get_tile_length(1), spectrum.get_tile_length(2), spectrum.get_tile_length(3)));
	m->set_shader_parameter("cascade_count", s.cascade_count);
	m->set_shader_parameter("inv_resolution", 1.0f / (float)s.resolution);
	m->set_shader_parameter("lod_scale", 4.0f / (float)level.grid_cells);
	m->set_shader_parameter("base_spacing", level.spacing);
	m->set_shader_parameter("shallow_color", shallow_color);
	m->set_shader_parameter("deep_color", deep_color);
	m->set_shader_parameter("absorption", absorption);
	m->set_shader_parameter("scatter_rate", scatter_rate);
	m->set_shader_parameter("body_glow", ambient_glow);
	m->set_shader_parameter("foam_color", foam_color);
	m->set_shader_parameter("foam_amount", foam_amount);
	m->set_shader_parameter("shore_foam", shore_foam);
	m->set_shader_parameter("shore_foam_distance", shore_foam_distance);
	m->set_shader_parameter("refraction_strength", refraction_strength);
	m->set_shader_parameter("normal_strength", normal_strength);
	m->set_shader_parameter("ssr_steps", reflection_strength > 0.0f ? level.ssr_steps : 0);
	m->set_shader_parameter("reflection_strength", reflection_strength);
}

void WaterSurface3D::_update_transform() {
	if (!is_inside_tree()) {
		return;
	}
	mesh_instance->set_transform(Transform3D(Basis(), Vector3(0.0f, get_global_position().y, 0.0f)));
}

void WaterSurface3D::_update_state(float p_delta) {
	RS *rs = RS::get_singleton();
	const bool want = is_visible_in_tree() && rs->is_water_supported() && rs->water_is_enabled();
	const int quality = (int)rs->water_get_quality();
	if (!want) {
		if (gpu.is_valid()) {
			_stop_gpu();
		}
	} else if (gpu.is_null() || gpu_quality != quality) {
		_start_gpu(quality);
	}

	wave_time += (double)p_delta * (double)time_scale;

	if (spectrum_dirty || !spectrum_ready) {
		_apply_spectrum();
		if (gpu.is_valid() && gpu->ready.is_set()) {
			const QualityLevel level = _get_quality_level(gpu_quality);
			Array h0;
			for (int c = 0; c < level.cascades; c++) {
				h0.push_back(spectrum.get_h0_bytes(c));
			}
			RS::get_singleton()->call_on_render_thread(callable_mp_static(&_water_rt_set_spectrum).bind(gpu, h0));
		}
		params_dirty = true;
	}

	const bool gpu_ok = gpu.is_valid() && gpu->ready.is_set();
	if (gpu_ok == showing_fallback) {
		_show_fallback(!gpu_ok);
	}
	if (params_dirty) {
		_update_material_params();
	}
	_update_underwater();
	if (gpu_ok) {
		const double wrapped = Math::fmod(wave_time, (double)OceanSpectrum::LOOP_PERIOD);
		PackedFloat32Array params;
		params.resize(9);
		float *w = params.ptrw();
		w[0] = (float)wrapped;
		w[1] = choppiness;
		w[2] = 0.35f + 0.35f * foam_amount;
		w[3] = 3.0f;
		w[4] = Math::exp(-MAX(p_delta, 0.0f) / MAX(foam_persistence, 0.05f));
		for (int c = 0; c < OceanSpectrum::MAX_CASCADES; c++) {
			w[5 + c] = spectrum.get_tile_length(c);
		}
		rs->call_on_render_thread(callable_mp_static(&_water_rt_update).bind(gpu, params));
	}
}

static bool _underwater_setting_enabled() {
	return GLOBAL_GET("rendering/water/underwater_effect");
}

bool WaterSurface3D::is_underwater_effect_supported() {
	RS *rs = RS::get_singleton();
	return rs && rs->is_water_supported();
}

bool WaterSurface3D::is_underwater_effect_active() const {
	return underwater_quad && underwater_quad->is_visible();
}

bool WaterSurface3D::is_camera_underwater() const {
	return camera_underwater;
}

float WaterSurface3D::get_camera_depth() const {
	return camera_depth;
}

void WaterSurface3D::_update_underwater_params() {
	const float wrapped = (float)Math::fmod(wave_time, (double)OceanSpectrum::LOOP_PERIOD);
	Ref<ShaderMaterial> mats[2] = { underwater_material, underwater_add_material };
	for (int i = 0; i < 2; i++) {
		ShaderMaterial *m = mats[i].ptr();
		m->set_shader_parameter("absorption", absorption);
		m->set_shader_parameter("visibility", underwater_visibility);
		m->set_shader_parameter("scatter_rate", scatter_rate);
		m->set_shader_parameter("shallow_color", shallow_color);
		m->set_shader_parameter("deep_color", deep_color);
		m->set_shader_parameter("glow", ambient_glow);
		m->set_shader_parameter("caustic_strength", caustics_strength);
		m->set_shader_parameter("caustic_scale", caustics_scale);
		m->set_shader_parameter("light_dir", caustics_light_direction.normalized());
		m->set_shader_parameter("water_time", wrapped * caustics_speed);
	}
}

void WaterSurface3D::_update_underwater() {
	Viewport *vp = get_viewport();
	Camera3D *cam = vp ? vp->get_camera_3d() : nullptr;
	bool under = false;
	float surface = 0.0f;
	float depth = 0.0f;
	Vector3 cp;
	if (cam && is_visible_in_tree()) {
		cp = cam->get_global_position();
		surface = get_height_at(cp);
		depth = surface - cp.y;
		under = depth > 0.0f;
	}
	if (under != camera_underwater) {
		camera_underwater = under;
		emit_signal(SNAME("camera_submerged_changed"), under);
	}
	camera_depth = MAX(depth, 0.0f);

	RS *rs = RS::get_singleton();
	// Active a little before the camera is under: the near plane reaches into the water first.
	const bool active = cam && underwater_effect && is_visible_in_tree() && rs->is_water_supported() && rs->water_is_enabled() && _underwater_setting_enabled() && depth > -0.5f;
	if (!active) {
		if (underwater_quad->is_visible()) {
			underwater_quad->set_visible(false);
		}
		return;
	}
	if (!underwater_quad->is_visible()) {
		underwater_quad->set_visible(true);
	}
	underwater_quad->set_global_position(cp);
	const Vector3 normal = get_normal_at(cp);
	_update_underwater_params();
	// The CPU waves match the GPU's to a few percent of the wave height; a lens that close to the surface is under the
	// mesh as often as the query says, so the plane is lifted by that much and the waterline favours the water.
	const float plane_y = surface + 0.04f + 0.04f * wave_height;
	underwater_material->set_shader_parameter("surf_y", plane_y);
	underwater_material->set_shader_parameter("surf_n", normal);
	underwater_add_material->set_shader_parameter("surf_y", plane_y);
	underwater_add_material->set_shader_parameter("surf_n", normal);
}

void WaterSurface3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_internal(true);
			set_notify_transform(true);
			_update_transform();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_stop_gpu();
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			_update_transform();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_update_state(get_process_delta_time());
		} break;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Properties.

void WaterSurface3D::_set_custom() {
	sea_state = SEA_STATE_CUSTOM;
	spectrum_dirty = true;
}

void WaterSurface3D::set_sea_state(SeaState p_state) {
	sea_state = p_state;
	spectrum_dirty = true;
	params_dirty = true;
	switch (p_state) {
		case SEA_STATE_CALM:
			wind_speed = 3.5f;
			fetch = 20.0f;
			swell = 0.15f;
			choppiness = 0.6f;
			foam_amount = 0.6f;
			break;
		case SEA_STATE_CHOPPY:
			wind_speed = 10.0f;
			fetch = 100.0f;
			swell = 0.3f;
			choppiness = 1.0f;
			foam_amount = 1.0f;
			break;
		case SEA_STATE_STORM:
			wind_speed = 22.0f;
			fetch = 400.0f;
			swell = 0.6f;
			choppiness = 1.1f;
			foam_amount = 1.2f;
			break;
		case SEA_STATE_CUSTOM:
			break;
	}
	notify_property_list_changed();
}

WaterSurface3D::SeaState WaterSurface3D::get_sea_state() const {
	return sea_state;
}

#define WATER_WAVE_PROPERTY(m_set, m_get, m_type, m_member) \
	void WaterSurface3D::m_set(m_type p_value) { \
		m_member = p_value; \
		_set_custom(); \
	} \
	m_type WaterSurface3D::m_get() const { \
		return m_member; \
	}

#define WATER_LOOK_PROPERTY(m_set, m_get, m_type, m_member) \
	void WaterSurface3D::m_set(m_type p_value) { \
		m_member = p_value; \
		params_dirty = true; \
	} \
	m_type WaterSurface3D::m_get() const { \
		return m_member; \
	}

WATER_WAVE_PROPERTY(set_wind_speed, get_wind_speed, float, wind_speed)
WATER_WAVE_PROPERTY(set_wind_direction, get_wind_direction, float, wind_direction)
WATER_WAVE_PROPERTY(set_fetch, get_fetch, float, fetch)
WATER_WAVE_PROPERTY(set_swell, get_swell, float, swell)
WATER_WAVE_PROPERTY(set_swell_direction, get_swell_direction, float, swell_direction)
WATER_WAVE_PROPERTY(set_wave_height, get_wave_height, float, wave_height)
WATER_WAVE_PROPERTY(set_choppiness, get_choppiness, float, choppiness)
WATER_WAVE_PROPERTY(set_tile_size, get_tile_size, float, tile_size)
WATER_WAVE_PROPERTY(set_random_seed, get_random_seed, int, random_seed)

void WaterSurface3D::set_time_scale(float p_scale) {
	time_scale = p_scale;
}

float WaterSurface3D::get_time_scale() const {
	return time_scale;
}

void WaterSurface3D::set_shallow_color(const Color &p_value) {
	shallow_color = p_value;
	params_dirty = true;
}

Color WaterSurface3D::get_shallow_color() const {
	return shallow_color;
}

void WaterSurface3D::set_deep_color(const Color &p_value) {
	deep_color = p_value;
	params_dirty = true;
}

Color WaterSurface3D::get_deep_color() const {
	return deep_color;
}

void WaterSurface3D::set_absorption(const Vector3 &p_value) {
	absorption = p_value;
	params_dirty = true;
}

Vector3 WaterSurface3D::get_absorption() const {
	return absorption;
}

void WaterSurface3D::set_foam_color(const Color &p_value) {
	foam_color = p_value;
	params_dirty = true;
}

Color WaterSurface3D::get_foam_color() const {
	return foam_color;
}

WATER_LOOK_PROPERTY(set_scatter_rate, get_scatter_rate, float, scatter_rate)
WATER_LOOK_PROPERTY(set_ambient_glow, get_ambient_glow, float, ambient_glow)
WATER_LOOK_PROPERTY(set_receive_fog, get_receive_fog, bool, receive_fog)
WATER_LOOK_PROPERTY(set_foam_amount, get_foam_amount, float, foam_amount)
WATER_LOOK_PROPERTY(set_shore_foam, get_shore_foam, float, shore_foam)
WATER_LOOK_PROPERTY(set_shore_foam_distance, get_shore_foam_distance, float, shore_foam_distance)
WATER_LOOK_PROPERTY(set_refraction_strength, get_refraction_strength, float, refraction_strength)
WATER_LOOK_PROPERTY(set_normal_strength, get_normal_strength, float, normal_strength)
WATER_LOOK_PROPERTY(set_reflection_strength, get_reflection_strength, float, reflection_strength)

void WaterSurface3D::set_foam_persistence(float p_seconds) {
	foam_persistence = p_seconds;
}

float WaterSurface3D::get_foam_persistence() const {
	return foam_persistence;
}

void WaterSurface3D::set_view_distance(float p_meters) {
	view_distance = MAX(p_meters, 500.0f);
	if (gpu.is_valid() && is_inside_tree()) {
		_start_gpu(gpu_quality);
	}
	if (showing_fallback) {
		showing_fallback = false;
		_show_fallback(true);
	}
}

float WaterSurface3D::get_view_distance() const {
	return view_distance;
}

void WaterSurface3D::set_underwater_effect(bool p_enabled) {
	underwater_effect = p_enabled;
}

bool WaterSurface3D::get_underwater_effect() const {
	return underwater_effect;
}

void WaterSurface3D::set_underwater_visibility(float p_scale) {
	underwater_visibility = MAX(p_scale, 0.0f);
}

float WaterSurface3D::get_underwater_visibility() const {
	return underwater_visibility;
}

void WaterSurface3D::set_caustics_strength(float p_strength) {
	caustics_strength = MAX(p_strength, 0.0f);
}

float WaterSurface3D::get_caustics_strength() const {
	return caustics_strength;
}

void WaterSurface3D::set_caustics_scale(float p_scale) {
	caustics_scale = MAX(p_scale, 0.001f);
}

float WaterSurface3D::get_caustics_scale() const {
	return caustics_scale;
}

void WaterSurface3D::set_caustics_speed(float p_speed) {
	caustics_speed = p_speed;
}

float WaterSurface3D::get_caustics_speed() const {
	return caustics_speed;
}

void WaterSurface3D::set_caustics_light_direction(const Vector3 &p_direction) {
	if (p_direction.length_squared() > 1e-6f) {
		caustics_light_direction = p_direction.normalized();
	}
}

Vector3 WaterSurface3D::get_caustics_light_direction() const {
	return caustics_light_direction;
}

void WaterSurface3D::set_wave_time(double p_seconds) {
	wave_time = p_seconds;
}

double WaterSurface3D::get_wave_time() const {
	return wave_time;
}

// ---------------------------------------------------------------------------------------------------------------------
// Queries.

float WaterSurface3D::get_water_level() const {
	return is_inside_tree() ? get_global_position().y : get_position().y;
}

float WaterSurface3D::get_height_at(const Vector3 &p_world_position) {
	if (spectrum_dirty || !spectrum_ready) {
		_apply_spectrum();
	}
	spectrum.update_time(Math::fmod(wave_time, (double)OceanSpectrum::LOOP_PERIOD));
	return get_water_level() + spectrum.get_height(Vector2(p_world_position.x, p_world_position.z));
}

Vector3 WaterSurface3D::get_normal_at(const Vector3 &p_world_position) {
	if (spectrum_dirty || !spectrum_ready) {
		_apply_spectrum();
	}
	spectrum.update_time(Math::fmod(wave_time, (double)OceanSpectrum::LOOP_PERIOD));
	Vector3 normal;
	spectrum.get_height(Vector2(p_world_position.x, p_world_position.z), &normal);
	return normal;
}

Vector3 WaterSurface3D::get_surface_position_at(const Vector3 &p_world_position) {
	if (spectrum_dirty || !spectrum_ready) {
		_apply_spectrum();
	}
	spectrum.update_time(Math::fmod(wave_time, (double)OceanSpectrum::LOOP_PERIOD));
	Vector3 p = spectrum.get_displaced_position(Vector2(p_world_position.x, p_world_position.z));
	p.y += get_water_level();
	return p;
}

PackedFloat32Array WaterSurface3D::get_heights_at(const PackedVector3Array &p_world_positions) {
	PackedFloat32Array heights;
	heights.resize(p_world_positions.size());
	if (spectrum_dirty || !spectrum_ready) {
		_apply_spectrum();
	}
	spectrum.update_time(Math::fmod(wave_time, (double)OceanSpectrum::LOOP_PERIOD));
	const float level = get_water_level();
	float *w = heights.ptrw();
	for (int i = 0; i < p_world_positions.size(); i++) {
		const Vector3 &p = p_world_positions[i];
		w[i] = level + spectrum.get_height(Vector2(p.x, p.z));
	}
	return heights;
}

bool WaterSurface3D::is_underwater(const Vector3 &p_world_position) {
	return p_world_position.y < get_height_at(p_world_position);
}

bool WaterSurface3D::is_simulation_active() const {
	return gpu.is_valid() && gpu->ready.is_set();
}

Ref<Texture2DArrayRD> WaterSurface3D::get_displacement_texture() const {
	return displacement_texture;
}

Ref<Texture2DArrayRD> WaterSurface3D::get_normal_texture() const {
	return normal_texture;
}

float WaterSurface3D::get_query_accuracy() {
	if (spectrum_dirty || !spectrum_ready) {
		_apply_spectrum();
	}
	return spectrum.get_query_energy_fraction();
}

// ---------------------------------------------------------------------------------------------------------------------

void WaterSurface3D::cleanup_statics() {
	surface_shader.unref();
	surface_shader_no_fog.unref();
	fallback_shader.unref();
	underwater_shader.unref();
	underwater_add_shader.unref();
	mesh_cache.clear();
}

WaterSurface3D::WaterSurface3D() {
	if (surface_shader.is_null()) {
		surface_shader.instantiate();
		surface_shader->set_code(water_get_surface_shader_code());
		surface_shader_no_fog.instantiate();
		surface_shader_no_fog->set_code(String(water_get_surface_shader_code()).replace("cull_disabled;", "cull_disabled, fog_disabled;"));
		fallback_shader.instantiate();
		fallback_shader->set_code(water_get_fallback_shader_code());
		underwater_shader.instantiate();
		underwater_shader->set_code(water_get_underwater_shader_code(false));
		underwater_add_shader.instantiate();
		underwater_add_shader->set_code(water_get_underwater_shader_code(true));
	}
	material.instantiate();
	material->set_shader(surface_shader);
	fallback_material.instantiate();
	fallback_material->set_shader(fallback_shader);
	displacement_texture.instantiate();
	normal_texture.instantiate();

	mesh_instance = memnew(MeshInstance3D);
	mesh_instance->set_as_top_level(true);
	mesh_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	mesh_instance->set_ignore_occlusion_culling(true);
	add_child(mesh_instance, false, INTERNAL_MODE_FRONT);
	_show_fallback(true);

	underwater_material.instantiate();
	underwater_material->set_shader(underwater_shader);
	underwater_material->set_render_priority(100);
	underwater_add_material.instantiate();
	underwater_add_material->set_shader(underwater_add_shader);
	underwater_add_material->set_render_priority(101);
	underwater_material->set_next_pass(underwater_add_material);
	Ref<QuadMesh> quad;
	quad.instantiate();
	quad->set_size(Size2(2.0f, 2.0f));
	quad->set_custom_aabb(AABB(Vector3(-1000.0f, -1000.0f, -1000.0f), Vector3(2000.0f, 2000.0f, 2000.0f)));
	underwater_quad = memnew(MeshInstance3D);
	underwater_quad->set_as_top_level(true);
	underwater_quad->set_mesh(quad);
	underwater_quad->set_material_override(underwater_material);
	underwater_quad->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	underwater_quad->set_ignore_occlusion_culling(true);
	underwater_quad->set_visible(false);
	add_child(underwater_quad, false, INTERNAL_MODE_FRONT);
}

WaterSurface3D::~WaterSurface3D() {
	_stop_gpu(false);
}

void WaterSurface3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_sea_state", "state"), &WaterSurface3D::set_sea_state);
	ClassDB::bind_method(D_METHOD("get_sea_state"), &WaterSurface3D::get_sea_state);
	ClassDB::bind_method(D_METHOD("set_wind_speed", "speed"), &WaterSurface3D::set_wind_speed);
	ClassDB::bind_method(D_METHOD("get_wind_speed"), &WaterSurface3D::get_wind_speed);
	ClassDB::bind_method(D_METHOD("set_wind_direction", "degrees"), &WaterSurface3D::set_wind_direction);
	ClassDB::bind_method(D_METHOD("get_wind_direction"), &WaterSurface3D::get_wind_direction);
	ClassDB::bind_method(D_METHOD("set_fetch", "kilometers"), &WaterSurface3D::set_fetch);
	ClassDB::bind_method(D_METHOD("get_fetch"), &WaterSurface3D::get_fetch);
	ClassDB::bind_method(D_METHOD("set_swell", "swell"), &WaterSurface3D::set_swell);
	ClassDB::bind_method(D_METHOD("get_swell"), &WaterSurface3D::get_swell);
	ClassDB::bind_method(D_METHOD("set_swell_direction", "degrees"), &WaterSurface3D::set_swell_direction);
	ClassDB::bind_method(D_METHOD("get_swell_direction"), &WaterSurface3D::get_swell_direction);
	ClassDB::bind_method(D_METHOD("set_wave_height", "scale"), &WaterSurface3D::set_wave_height);
	ClassDB::bind_method(D_METHOD("get_wave_height"), &WaterSurface3D::get_wave_height);
	ClassDB::bind_method(D_METHOD("set_choppiness", "choppiness"), &WaterSurface3D::set_choppiness);
	ClassDB::bind_method(D_METHOD("get_choppiness"), &WaterSurface3D::get_choppiness);
	ClassDB::bind_method(D_METHOD("set_tile_size", "meters"), &WaterSurface3D::set_tile_size);
	ClassDB::bind_method(D_METHOD("get_tile_size"), &WaterSurface3D::get_tile_size);
	ClassDB::bind_method(D_METHOD("set_random_seed", "seed"), &WaterSurface3D::set_random_seed);
	ClassDB::bind_method(D_METHOD("get_random_seed"), &WaterSurface3D::get_random_seed);
	ClassDB::bind_method(D_METHOD("set_time_scale", "scale"), &WaterSurface3D::set_time_scale);
	ClassDB::bind_method(D_METHOD("get_time_scale"), &WaterSurface3D::get_time_scale);

	ClassDB::bind_method(D_METHOD("set_shallow_color", "color"), &WaterSurface3D::set_shallow_color);
	ClassDB::bind_method(D_METHOD("get_shallow_color"), &WaterSurface3D::get_shallow_color);
	ClassDB::bind_method(D_METHOD("set_deep_color", "color"), &WaterSurface3D::set_deep_color);
	ClassDB::bind_method(D_METHOD("get_deep_color"), &WaterSurface3D::get_deep_color);
	ClassDB::bind_method(D_METHOD("set_absorption", "absorption"), &WaterSurface3D::set_absorption);
	ClassDB::bind_method(D_METHOD("get_absorption"), &WaterSurface3D::get_absorption);
	ClassDB::bind_method(D_METHOD("set_scatter_rate", "rate"), &WaterSurface3D::set_scatter_rate);
	ClassDB::bind_method(D_METHOD("get_scatter_rate"), &WaterSurface3D::get_scatter_rate);
	ClassDB::bind_method(D_METHOD("set_ambient_glow", "glow"), &WaterSurface3D::set_ambient_glow);
	ClassDB::bind_method(D_METHOD("get_ambient_glow"), &WaterSurface3D::get_ambient_glow);
	ClassDB::bind_method(D_METHOD("set_receive_fog", "enabled"), &WaterSurface3D::set_receive_fog);
	ClassDB::bind_method(D_METHOD("get_receive_fog"), &WaterSurface3D::get_receive_fog);
	ClassDB::bind_method(D_METHOD("set_foam_color", "color"), &WaterSurface3D::set_foam_color);
	ClassDB::bind_method(D_METHOD("get_foam_color"), &WaterSurface3D::get_foam_color);
	ClassDB::bind_method(D_METHOD("set_foam_amount", "amount"), &WaterSurface3D::set_foam_amount);
	ClassDB::bind_method(D_METHOD("get_foam_amount"), &WaterSurface3D::get_foam_amount);
	ClassDB::bind_method(D_METHOD("set_foam_persistence", "seconds"), &WaterSurface3D::set_foam_persistence);
	ClassDB::bind_method(D_METHOD("get_foam_persistence"), &WaterSurface3D::get_foam_persistence);
	ClassDB::bind_method(D_METHOD("set_shore_foam", "amount"), &WaterSurface3D::set_shore_foam);
	ClassDB::bind_method(D_METHOD("get_shore_foam"), &WaterSurface3D::get_shore_foam);
	ClassDB::bind_method(D_METHOD("set_shore_foam_distance", "meters"), &WaterSurface3D::set_shore_foam_distance);
	ClassDB::bind_method(D_METHOD("get_shore_foam_distance"), &WaterSurface3D::get_shore_foam_distance);
	ClassDB::bind_method(D_METHOD("set_refraction_strength", "strength"), &WaterSurface3D::set_refraction_strength);
	ClassDB::bind_method(D_METHOD("get_refraction_strength"), &WaterSurface3D::get_refraction_strength);
	ClassDB::bind_method(D_METHOD("set_normal_strength", "strength"), &WaterSurface3D::set_normal_strength);
	ClassDB::bind_method(D_METHOD("get_normal_strength"), &WaterSurface3D::get_normal_strength);
	ClassDB::bind_method(D_METHOD("set_reflection_strength", "strength"), &WaterSurface3D::set_reflection_strength);
	ClassDB::bind_method(D_METHOD("get_reflection_strength"), &WaterSurface3D::get_reflection_strength);
	ClassDB::bind_method(D_METHOD("set_view_distance", "meters"), &WaterSurface3D::set_view_distance);
	ClassDB::bind_method(D_METHOD("get_view_distance"), &WaterSurface3D::get_view_distance);

	ClassDB::bind_method(D_METHOD("set_wave_time", "seconds"), &WaterSurface3D::set_wave_time);
	ClassDB::bind_method(D_METHOD("get_wave_time"), &WaterSurface3D::get_wave_time);

	ClassDB::bind_method(D_METHOD("get_height_at", "world_position"), &WaterSurface3D::get_height_at);
	ClassDB::bind_method(D_METHOD("get_normal_at", "world_position"), &WaterSurface3D::get_normal_at);
	ClassDB::bind_method(D_METHOD("get_surface_position_at", "world_position"), &WaterSurface3D::get_surface_position_at);
	ClassDB::bind_method(D_METHOD("get_heights_at", "world_positions"), &WaterSurface3D::get_heights_at);
	ClassDB::bind_method(D_METHOD("is_underwater", "world_position"), &WaterSurface3D::is_underwater);
	ClassDB::bind_method(D_METHOD("get_water_level"), &WaterSurface3D::get_water_level);
	ClassDB::bind_method(D_METHOD("is_simulation_active"), &WaterSurface3D::is_simulation_active);
	ClassDB::bind_method(D_METHOD("get_query_accuracy"), &WaterSurface3D::get_query_accuracy);
	ClassDB::bind_static_method("WaterSurface3D", D_METHOD("is_underwater_effect_supported"), &WaterSurface3D::is_underwater_effect_supported);
	ClassDB::bind_method(D_METHOD("is_underwater_effect_active"), &WaterSurface3D::is_underwater_effect_active);
	ClassDB::bind_method(D_METHOD("is_camera_underwater"), &WaterSurface3D::is_camera_underwater);
	ClassDB::bind_method(D_METHOD("get_camera_depth"), &WaterSurface3D::get_camera_depth);
	ClassDB::bind_method(D_METHOD("set_underwater_effect", "enabled"), &WaterSurface3D::set_underwater_effect);
	ClassDB::bind_method(D_METHOD("get_underwater_effect"), &WaterSurface3D::get_underwater_effect);
	ClassDB::bind_method(D_METHOD("set_underwater_visibility", "scale"), &WaterSurface3D::set_underwater_visibility);
	ClassDB::bind_method(D_METHOD("get_underwater_visibility"), &WaterSurface3D::get_underwater_visibility);
	ClassDB::bind_method(D_METHOD("set_caustics_strength", "strength"), &WaterSurface3D::set_caustics_strength);
	ClassDB::bind_method(D_METHOD("get_caustics_strength"), &WaterSurface3D::get_caustics_strength);
	ClassDB::bind_method(D_METHOD("set_caustics_scale", "scale"), &WaterSurface3D::set_caustics_scale);
	ClassDB::bind_method(D_METHOD("get_caustics_scale"), &WaterSurface3D::get_caustics_scale);
	ClassDB::bind_method(D_METHOD("set_caustics_speed", "speed"), &WaterSurface3D::set_caustics_speed);
	ClassDB::bind_method(D_METHOD("get_caustics_speed"), &WaterSurface3D::get_caustics_speed);
	ClassDB::bind_method(D_METHOD("set_caustics_light_direction", "direction"), &WaterSurface3D::set_caustics_light_direction);
	ClassDB::bind_method(D_METHOD("get_caustics_light_direction"), &WaterSurface3D::get_caustics_light_direction);
	ClassDB::bind_method(D_METHOD("get_displacement_texture"), &WaterSurface3D::get_displacement_texture);
	ClassDB::bind_method(D_METHOD("get_normal_texture"), &WaterSurface3D::get_normal_texture);

	ADD_GROUP("Waves", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sea_state", PROPERTY_HINT_ENUM, "Calm,Choppy,Storm,Custom"), "set_sea_state", "get_sea_state");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wind_speed", PROPERTY_HINT_RANGE, "0,60,0.1,or_greater,suffix:m/s"), "set_wind_speed", "get_wind_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wind_direction", PROPERTY_HINT_RANGE, "-180,180,0.1,degrees"), "set_wind_direction", "get_wind_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fetch", PROPERTY_HINT_RANGE, "1,2000,1,or_greater,suffix:km"), "set_fetch", "get_fetch");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swell", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater"), "set_swell", "get_swell");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swell_direction", PROPERTY_HINT_RANGE, "-180,180,0.1,degrees"), "set_swell_direction", "get_swell_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wave_height", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_wave_height", "get_wave_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "choppiness", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater"), "set_choppiness", "get_choppiness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_size", PROPERTY_HINT_RANGE, "50,2000,1,or_greater,suffix:m"), "set_tile_size", "get_tile_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "random_seed"), "set_random_seed", "get_random_seed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time_scale", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_time_scale", "get_time_scale");

	ADD_GROUP("Color", "");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "shallow_color"), "set_shallow_color", "get_shallow_color");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "deep_color"), "set_deep_color", "get_deep_color");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "absorption"), "set_absorption", "get_absorption");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scatter_rate", PROPERTY_HINT_RANGE, "0,2,0.001,or_greater"), "set_scatter_rate", "get_scatter_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ambient_glow", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater"), "set_ambient_glow", "get_ambient_glow");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "receive_fog"), "set_receive_fog", "get_receive_fog");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "refraction_strength", PROPERTY_HINT_RANGE, "0,0.5,0.001,or_greater"), "set_refraction_strength", "get_refraction_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "reflection_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_reflection_strength", "get_reflection_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "normal_strength", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_normal_strength", "get_normal_strength");

	ADD_GROUP("Foam", "foam_");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "foam_color"), "set_foam_color", "get_foam_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "foam_amount", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater"), "set_foam_amount", "get_foam_amount");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "foam_persistence", PROPERTY_HINT_RANGE, "0.05,10,0.05,or_greater,suffix:s"), "set_foam_persistence", "get_foam_persistence");
	ADD_GROUP("Shore", "shore_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_foam", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater"), "set_shore_foam", "get_shore_foam");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_foam_distance", PROPERTY_HINT_RANGE, "0.1,20,0.1,or_greater,suffix:m"), "set_shore_foam_distance", "get_shore_foam_distance");

	ADD_GROUP("Underwater", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "underwater_effect"), "set_underwater_effect", "get_underwater_effect");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "underwater_visibility", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater"), "set_underwater_visibility", "get_underwater_visibility");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "caustics_strength", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_caustics_strength", "get_caustics_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "caustics_scale", PROPERTY_HINT_RANGE, "0.02,4,0.01,or_greater"), "set_caustics_scale", "get_caustics_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "caustics_speed", PROPERTY_HINT_RANGE, "0,8,0.01,or_greater"), "set_caustics_speed", "get_caustics_speed");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "caustics_light_direction"), "set_caustics_light_direction", "get_caustics_light_direction");

	ADD_GROUP("Mesh", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "view_distance", PROPERTY_HINT_RANGE, "500,100000,1,or_greater,suffix:m"), "set_view_distance", "get_view_distance");

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wave_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_wave_time", "get_wave_time");

	ADD_PROPERTY_DEFAULT("sea_state", SEA_STATE_CHOPPY);

	ADD_SIGNAL(MethodInfo("camera_submerged_changed", PropertyInfo(Variant::BOOL, "submerged")));

	BIND_ENUM_CONSTANT(SEA_STATE_CALM);
	BIND_ENUM_CONSTANT(SEA_STATE_CHOPPY);
	BIND_ENUM_CONSTANT(SEA_STATE_STORM);
	BIND_ENUM_CONSTANT(SEA_STATE_CUSTOM);
}
