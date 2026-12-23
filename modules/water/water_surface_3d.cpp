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

#ifndef _3D_DISABLED // the water surface is a 3D node and follows the 3D camera: a build without 3D has none

#include "water_surface_3d.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "scene/3d/camera_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/storage/render_data.h"
#include "servers/rendering/storage/render_scene_data.h"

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

static void _water_rt_create_shore(Ref<WaterGPUHandle> p_handle, int p_size, Ref<Texture2DRD> p_ground, Ref<Texture2DRD> p_wave, Ref<Texture2DRD> p_swash) {
	if (p_handle->ocean == nullptr || !p_handle->ocean->create_shore(p_size)) {
		return;
	}
	p_ground->set_texture_rd_rid(p_handle->ocean->get_shore_ground_texture());
	p_wave->set_texture_rd_rid(p_handle->ocean->get_shore_wave_texture());
	p_swash->set_texture_rd_rid(p_handle->ocean->get_shore_swash_texture());
}

static void _water_rt_set_capture(Ref<WaterGPUHandle> p_handle, Vector2 p_origin, float p_texel, float p_camera_y, float p_near, float p_far) {
	p_handle->capture.active = true;
	p_handle->capture.origin_x = p_origin.x;
	p_handle->capture.origin_z = p_origin.y;
	p_handle->capture.texel = p_texel;
	p_handle->capture.camera_y = p_camera_y;
	p_handle->capture.near_d = p_near;
	p_handle->capture.far_d = p_far;
}

static void _water_rt_shore_update(Ref<WaterGPUHandle> p_handle, PackedFloat32Array p_params) {
	if (p_handle->ocean == nullptr || !p_handle->ocean->has_shore() || p_params.size() < 16) {
		return;
	}
	OceanGPU::ShoreParams params;
	for (int c = 0; c < OceanSpectrum::MAX_CASCADES; c++) {
		params.tile_length[c] = p_params[c];
	}
	params.time = p_params[4];
	params.dt = p_params[5];
	params.level = p_params[6];
	params.wave_height = p_params[7];
	params.period = p_params[8];
	params.breaker_index = p_params[9];
	params.dry_rate = p_params[10];
	params.foam_decay = p_params[11];
	params.shore_amount = p_params[12];
	params.fft_floor = p_params[13];
	p_handle->ocean->shore_update(params);
}

void WaterGPUHandle::shore_render_callback(int p_effect_callback_type, const RenderData *p_render_data) {
	if (ocean == nullptr || !capture.active || p_render_data == nullptr) {
		return;
	}
	Ref<RenderSceneBuffersRD> rb = p_render_data->get_render_scene_buffers();
	if (rb.is_null()) {
		return;
	}
	RenderSceneData *scene_data = p_render_data->get_render_scene_data();
	if (scene_data == nullptr) {
		return;
	}
	capture.active = false;
	ocean->shore_gather(rb->get_depth_texture(), scene_data->get_cam_projection(), capture.camera_y, capture.near_d, capture.far_d, capture.texel, Vector2(capture.origin_x, capture.origin_z));
	captures_done.increment();
	// The CPU wants the ground too (the height queries follow the shore waves): ask for it back.
	pending_origin = Vector2(capture.origin_x, capture.origin_z);
	pending_texel = capture.texel;
	RD::get_singleton()->texture_get_data_async(ocean->get_shore_ground_texture(), 0, callable_mp(this, &WaterGPUHandle::shore_ground_data));
}

void WaterGPUHandle::shore_ground_data(const PackedByteArray &p_data) {
	MutexLock lock(ground_mutex);
	ground_bytes = p_data;
	ground_origin = pending_origin;
	ground_texel = pending_texel;
	ground_size = (int)Math::sqrt((double)p_data.size() / 16.0);
	ground_ready.increment();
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
		{ 128, 2, 64, 1.0f, 8, 0 },
		{ 256, 3, 96, 0.75f, 16, 512 },
		{ 256, 4, 128, 0.5f, 24, 1024 },
		{ 512, 4, 192, 0.35f, 32, 1024 },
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
	wave_slope_xx = wave_slope_zz = wave_slope_xz = Vector4();
	float height_variance = 0.0f;
	for (int c = 0; c < level.cascades; c++) {
		const Vector4 stats = spectrum.get_wave_statistics(c);
		wave_slope_xx[c] = stats.x;
		wave_slope_zz[c] = stats.y;
		wave_slope_xz[c] = stats.z;
		height_variance += stats.w;
	}
	wave_height_rms = Math::sqrt(height_variance);
	spectrum_dirty = false;
	spectrum_ready = true;
	spectrum_upload = true;
	params_dirty = true;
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
	spectrum_upload = false;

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
	if (shore_active) {
		_stop_shore();
	}
	shore_ground_size = 0;
	shore_ground_cpu.clear();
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
	// What each cascade's waves add to the roughness of a pixel that cannot resolve them.
	m->set_shader_parameter("slope_xx", wave_slope_xx);
	m->set_shader_parameter("slope_zz", wave_slope_zz);
	m->set_shader_parameter("slope_xz", wave_slope_xz);
	m->set_shader_parameter("height_rms", wave_height_rms);
	m->set_shader_parameter("slope_filtering", slope_filtering);
	m->set_shader_parameter("glitter", glitter_strength);
	m->set_shader_parameter("crest_scatter", crest_scattering);
	m->set_shader_parameter("crest_color", crest_color);
	m->set_shader_parameter("caustics", gpu_quality >= 1 ? caustics : 0.0f); // Low does without.
	m->set_shader_parameter("shore_ground", shore_ground_texture);
	m->set_shader_parameter("shore_wave", shore_wave_texture);
	const float shore_on = (shore_active && shore_have_center) ? 1.0f : 0.0f;
	m->set_shader_parameter("shore_rect", Vector4(shore_origin_applied.x, shore_origin_applied.y, shore_size > 0 ? 1.0f / shore_extent : 0.0f, shore_on));
	m->set_shader_parameter("shore_texel", shore_size > 0 ? shore_extent / (float)shore_size : 1.0f);
	m->set_shader_parameter("shore_foam_gain", shore_waves);
}

void WaterSurface3D::_update_transform() {
	if (!is_inside_tree()) {
		return;
	}
	mesh_instance->set_transform(Transform3D(Basis(), Vector3(0.0f, get_global_position().y, 0.0f)));
}

// ---------------------------------------------------------------------------------------------------------------------
// The shore: a capture of the ground, and the waves and swash that run on it.

void WaterSurface3D::_start_shore() {
	RS *rs = RS::get_singleton();
	const QualityLevel level = _get_quality_level(gpu_quality);
	if (gpu.is_null() || level.shore_size <= 0 || !is_inside_tree()) {
		return;
	}
	shore_size = level.shore_size;
	rs->call_on_render_thread(callable_mp_static(&_water_rt_create_shore).bind(gpu, shore_size, shore_ground_texture, shore_wave_texture, shore_swash_texture));

	shore_viewport = rs->viewport_create();
	rs->viewport_set_size(shore_viewport, shore_size, shore_size);
	rs->viewport_set_update_mode(shore_viewport, RSE::VIEWPORT_UPDATE_DISABLED);
	rs->viewport_set_clear_mode(shore_viewport, RSE::VIEWPORT_CLEAR_ALWAYS);
	rs->viewport_set_scenario(shore_viewport, get_world_3d()->get_scenario());
	rs->viewport_set_msaa_3d(shore_viewport, RSE::VIEWPORT_MSAA_DISABLED);
	rs->viewport_set_screen_space_aa(shore_viewport, RSE::VIEWPORT_SCREEN_SPACE_AA_DISABLED);
	rs->viewport_set_use_taa(shore_viewport, false);
	rs->viewport_set_use_occlusion_culling(shore_viewport, false);
	rs->viewport_set_positional_shadow_atlas_size(shore_viewport, 0);
	rs->viewport_set_debug_draw(shore_viewport, RSE::VIEWPORT_DEBUG_DRAW_UNSHADED);
	rs->viewport_set_active(shore_viewport, true);

	shore_camera = rs->camera_create();
	rs->camera_set_environment(shore_camera, RID());
	// Bit 30 tells the water's own shader to draw nothing into this capture (CAMERA_VISIBLE_LAYERS).
	rs->camera_set_cull_mask(shore_camera, (shore_capture_mask & 0xFFFFF) | (1u << 30));
	rs->viewport_attach_camera(shore_viewport, shore_camera);

	shore_effect = rs->compositor_effect_create();
	rs->compositor_effect_set_callback(shore_effect, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_OPAQUE, callable_mp(gpu.ptr(), &WaterGPUHandle::shore_render_callback));
	rs->compositor_effect_set_enabled(shore_effect, true);
	shore_compositor = rs->compositor_create();
	TypedArray<RID> effects;
	effects.push_back(shore_effect);
	rs->compositor_set_compositor_effects(shore_compositor, effects);
	rs->camera_set_compositor(shore_camera, shore_compositor);

	shore_active = true;
	shore_capture_dirty = true;
	shore_have_center = false;
	shore_captures_seen = 0;
	params_dirty = true;
}

void WaterSurface3D::_stop_shore() {
	RS *rs = RS::get_singleton();
	if (rs != nullptr) {
		RID rids[] = { shore_viewport, shore_camera, shore_compositor, shore_effect };
		for (RID rid : rids) {
			if (rid.is_valid()) {
				rs->free_rid(rid);
			}
		}
		shore_ground_texture->set_texture_rd_rid(RID());
		shore_wave_texture->set_texture_rd_rid(RID());
		shore_swash_texture->set_texture_rd_rid(RID());
		if (shore_globals_added && shore_publish) {
			rs->global_shader_parameter_set("water_shore_rect", Vector4(0, 0, 0, 0));
		}
	}
	shore_viewport = RID();
	shore_camera = RID();
	shore_effect = RID();
	shore_compositor = RID();
	shore_active = false;
	shore_size = 0;
	shore_have_center = false;
	params_dirty = true;
}

void WaterSurface3D::request_shore_capture() {
	shore_capture_dirty = true;
}

// Publishes the swash map as global shader parameters, so a material that is not the water (a beach) can read how far
// the sea reaches. water_shore_rect holds the window's corner (xz), 1 / its extent and 1 where the map is live;
// water_shore_swash is the map (R highest recent water above the sea level, G the water now, B where it has just left),
// water_sea_level the rest height of the sea.
void WaterSurface3D::_publish_shore_globals() {
	RS *rs = RS::get_singleton();
	if (!shore_publish) {
		return;
	}
	shore_globals_added = true;
	const float extent = (float)shore_size * (shore_extent / (float)shore_size);
	rs->global_shader_parameter_set("water_shore_rect", Vector4(shore_origin_applied.x, shore_origin_applied.y, 1.0f / MAX(extent, 1.0f), shore_have_center ? 1.0f : 0.0f));
	rs->global_shader_parameter_set("water_sea_level", get_water_level());
	if (shore_swash_texture->get_rid().is_valid()) {
		rs->global_shader_parameter_set("water_shore_swash", shore_swash_texture->get_rid());
	}
}

void WaterSurface3D::_update_shore(float p_delta, double p_wrapped_time) {
	RS *rs = RS::get_singleton();
	const double now = Time::get_singleton()->get_ticks_msec() / 1000.0;
	const float texel = shore_extent / (float)shore_size;

	// A capture that finished: the window is the new one from now on.
	const uint32_t done = gpu->captures_done.get();
	if (done != shore_captures_seen) {
		shore_captures_seen = done;
		shore_origin_applied = shore_center - Vector2(shore_extent, shore_extent) * 0.5f;
		shore_have_center = true;
		params_dirty = true;
	}

	// The ground the CPU follows: the latest capture's, once it has been read back.
	if (gpu->ground_ready.get() != shore_ground_seen) {
		MutexLock lock(gpu->ground_mutex);
		shore_ground_seen = gpu->ground_ready.get();
		const int n = gpu->ground_size;
		if (n > 0 && gpu->ground_bytes.size() >= n * n * 16) {
			shore_ground_cpu.resize((uint32_t)n * n);
			const float *src = (const float *)gpu->ground_bytes.ptr();
			for (int i = 0; i < n * n; i++) {
				shore_ground_cpu[i] = src[i * 4];
			}
			shore_ground_size = n;
			shore_ground_origin = gpu->ground_origin;
			shore_ground_texel = gpu->ground_texel;
		}
	}

	// Where the camera is: the window follows it, in whole texels, once it has strayed a quarter of the window.
	Vector3 focus = get_global_position();
	if (Viewport *vp = get_viewport()) {
		if (Camera3D *cam = vp->get_camera_3d()) {
			focus = cam->get_global_position();
		}
	}
	const Vector2 want = Vector2(Math::round(focus.x / texel) * texel, Math::round(focus.z / texel) * texel);
	const bool strayed = !shore_have_center || (want - shore_center).length() > shore_extent * 0.25f;
	if ((shore_capture_dirty || strayed) && now - shore_last_capture > 0.4) {
		shore_last_capture = now;
		shore_capture_dirty = false;
		shore_center = want;
		const float level_y = get_water_level();
		const float camera_y = level_y + 150.0f;
		const float near_d = 0.5f;
		const float far_d = 330.0f;
		const Vector2 origin = want - Vector2(shore_extent, shore_extent) * 0.5f;
		rs->call_on_render_thread(callable_mp_static(&_water_rt_set_capture).bind(gpu, origin, texel, camera_y, near_d, far_d));
		rs->camera_set_orthogonal(shore_camera, shore_extent, near_d, far_d);
		rs->camera_set_transform(shore_camera, Transform3D(Basis::looking_at(Vector3(0, -1, 0), Vector3(0, 0, -1)), Vector3(want.x, camera_y, want.y)));
		rs->camera_set_cull_mask(shore_camera, (shore_capture_mask & 0xFFFFF) | (1u << 30));
		rs->viewport_set_update_mode(shore_viewport, RSE::VIEWPORT_UPDATE_ONCE);
	}

	PackedFloat32Array params;
	params.resize(16);
	float *w = params.ptrw();
	for (int c = 0; c < OceanSpectrum::MAX_CASCADES; c++) {
		w[c] = spectrum.get_tile_length(c);
	}
	// The waves' phase has to be continuous: wrap the clock at a whole number of periods.
	const double wrap = (double)shore_wave_period * Math::round(600.0 / (double)shore_wave_period);
	w[4] = (float)Math::fmod(wave_time, wrap);
	w[5] = p_delta * time_scale;
	w[6] = get_water_level();
	w[7] = shore_wave_height * wave_height;
	w[8] = shore_wave_period;
	w[9] = 0.78f;
	w[10] = swash_dry_rate;
	w[11] = 0.6f;
	w[12] = shore_waves;
	w[13] = 0.15f;
	rs->call_on_render_thread(callable_mp_static(&_water_rt_shore_update).bind(gpu, params));
	(void)p_wrapped_time;
	_publish_shore_globals();
}

// ---------------------------------------------------------------------------------------------------------------------
// The shore on the CPU. The height queries have to agree with the surface that is drawn, so they apply the same two
// things the surface shader does with the ground map: the sea's own waves shrink in the shallows (sea_weight), and the
// shore wave is added. The shore wave is evaluated at the four texels round the point and interpolated, as the GPU's
// map is. Everything here mirrors water_shore.glsl and the vertex shader; change them together.

static float _shore_hash(float p_x, float p_y) {
	float p3x = Math::fract(p_x * 0.1031f);
	float p3y = Math::fract(p_y * 0.1031f);
	float p3z = Math::fract(p_x * 0.1031f);
	const float d = p3x * (p3y + 33.33f) + p3y * (p3z + 33.33f) + p3z * (p3x + 33.33f);
	p3x += d;
	p3y += d;
	p3z += d;
	return Math::fract((p3x + p3y) * p3z);
}

static float _shore_vnoise(float p_x, float p_y) {
	const float ix = Math::floor(p_x);
	const float iy = Math::floor(p_y);
	float fx = p_x - ix;
	float fy = p_y - iy;
	fx = fx * fx * (3.0f - 2.0f * fx);
	fy = fy * fy * (3.0f - 2.0f * fy);
	const float a = Math::lerp(_shore_hash(ix, iy), _shore_hash(ix + 1.0f, iy), fx);
	const float b = Math::lerp(_shore_hash(ix, iy + 1.0f), _shore_hash(ix + 1.0f, iy + 1.0f), fx);
	return Math::lerp(a, b, fy);
}

static float _shore_sea_weight(float p_depth) {
	return Math::lerp(0.15f, 1.0f, Math::smoothstep(0.2f, 2.5f, p_depth));
}

float WaterSurface3D::_shore_ground_at(int p_x, int p_y) const {
	p_x = CLAMP(p_x, 0, shore_ground_size - 1);
	p_y = CLAMP(p_y, 0, shore_ground_size - 1);
	return shore_ground_cpu[(uint32_t)p_y * shore_ground_size + p_x];
}

// The shore wave's height at the centre of one texel of the window, as MODE_SIM computes it.
float WaterSurface3D::_shore_wave_at_texel(int p_x, int p_y) const {
	const float ground = _shore_ground_at(p_x, p_y);
	if (ground < -9000.0f) {
		return 0.0f;
	}
	const float texel = shore_ground_texel;
	// The slope over three texel scales, as MODE_GATHER does.
	float sx = 0.0f;
	float sz = 0.0f;
	float wsum = 0.0f;
	for (int k = 1; k <= 3; k++) {
		const float xa = _shore_ground_at(p_x + k, p_y);
		const float xb = _shore_ground_at(p_x - k, p_y);
		const float za = _shore_ground_at(p_x, p_y + k);
		const float zb = _shore_ground_at(p_x, p_y - k);
		if (xa > -9000.0f && xb > -9000.0f && za > -9000.0f && zb > -9000.0f) {
			sx += (xa - xb) / (2.0f * k * texel);
			sz += (za - zb) / (2.0f * k * texel);
			wsum += 1.0f;
		}
	}
	if (wsum > 0.0f) {
		sx /= wsum;
		sz /= wsum;
	}
	const float level = get_water_level();
	const float depth = level - ground;
	const float grad_len = Math::sqrt(sx * sx + sz * sz);
	const float slope = CLAMP(grad_len, 0.02f, 0.35f);
	const Vector2 shoreward = grad_len > 1.0e-4f ? Vector2(sx, sz) / grad_len : Vector2(1.0f, 0.0f);
	const Vector2 xz = shore_ground_origin + Vector2(p_x + 0.5f, p_y + 0.5f) * texel;

	const double wrap = (double)shore_wave_period * Math::round(600.0 / (double)shore_wave_period);
	const float time = (float)Math::fmod(wave_time, wrap);
	const float g = 9.81f;
	const float omega = Math::TAU / shore_wave_period;
	const float k0 = omega * omega / g;
	const float d_eff = MAX(depth, 0.03f);
	const float h0 = shore_wave_height * wave_height;
	const float d_deep = Math::PI / k0;
	const float shoal = d_eff < d_deep ? Math::pow(d_deep / d_eff, 0.25f) : 1.0f;
	const float h_free = MIN(h0 * shoal, 1.8f * h0);
	const float h_break = 0.78f * d_eff;
	const float h_swash = 0.7f * h0 * (1.0f - Math::smoothstep(0.0f, 1.0f, depth));
	const float h = MAX(MIN(h_free, h_break), h_swash);
	const float breaking = Math::smoothstep(0.55f, 1.0f, h_free / MAX(h_break, 1.0e-3f));

	const float u = k0 * d_eff;
	float theta = -Math::sqrt(u * u + 4.0f * u) / slope - omega * time;
	const float along_x = -shoreward.y;
	const float along_z = shoreward.x;
	const float a = xz.x * along_x + xz.y * along_z;
	theta += 2.4f * (_shore_vnoise(a * 0.045f, time * 0.05f) - 0.5f) + 1.2f * (_shore_vnoise(a * 0.13f + 7.0f, time * 0.11f) - 0.5f);
	const float amp_var = 0.75f + 0.5f * _shore_vnoise(a * 0.03f + 3.0f, time * 0.04f);
	const float up = MAX(-depth, 0.0f);
	theta += (up / slope) * (Math::TAU / 6.0f);
	const float beach_fade = Math::exp(-up / MAX(0.75f * h, 0.05f));
	const float steep = CLAMP(breaking * 0.9f + 0.1f * (shoal - 1.0f), 0.0f, 1.0f);
	const float warp = theta + steep * 0.9f * Math::sin(theta);
	const float crest = 0.5f + 0.5f * Math::cos(warp);
	const float prof = 2.0f * Math::pow(crest, 1.0f + 2.5f * steep) - 1.0f;
	const float amp = 0.5f * h * amp_var * beach_fade;
	float eta = amp * prof * shore_waves;
	eta *= 1.0f - Math::smoothstep(MAX(2.0f * h0, 3.0f), MAX(4.0f * h0, 7.0f), depth);
	return eta;
}

// The height of the surface above p_xz (without the node's own height) when the shore is running: the sea's own height
// p_sea_height scaled by how deep the water is, plus the shore wave.
float WaterSurface3D::_apply_shore_height(const Vector2 &p_xz, float p_sea_height) const {
	if (!shore_active || shore_ground_size <= 0 || shore_ground_cpu.size() == 0) {
		return p_sea_height;
	}
	const float inv_extent = 1.0f / (shore_ground_texel * shore_ground_size);
	const Vector2 uv = (p_xz - shore_ground_origin) * inv_extent;
	if (uv.x <= 0.0f || uv.y <= 0.0f || uv.x >= 1.0f || uv.y >= 1.0f) {
		return p_sea_height;
	}
	const float edge = Math::smoothstep(0.0f, 0.06f, (float)MIN(MIN(uv.x, uv.y), MIN(1.0f - uv.x, 1.0f - uv.y)));
	// Bilinear taps at texel centres, as the GPU's sampler does.
	const float fx = uv.x * shore_ground_size - 0.5f;
	const float fy = uv.y * shore_ground_size - 0.5f;
	const int x0 = (int)Math::floor(fx);
	const int y0 = (int)Math::floor(fy);
	const float tx = fx - x0;
	const float ty = fy - y0;
	float ground = 0.0f;
	float valid = 0.0f;
	float eta = 0.0f;
	for (int j = 0; j < 2; j++) {
		for (int i = 0; i < 2; i++) {
			const float wgt = (i ? tx : 1.0f - tx) * (j ? ty : 1.0f - ty);
			const float gh = _shore_ground_at(x0 + i, y0 + j);
			const bool ok = gh > -9000.0f;
			ground += (ok ? gh : 0.0f) * wgt;
			valid += (ok ? 1.0f : 0.0f) * wgt;
			eta += _shore_wave_at_texel(x0 + i, y0 + j) * wgt;
		}
	}
	float weight = 1.0f;
	if (valid > 0.99f) {
		weight = Math::lerp(1.0f, _shore_sea_weight(get_water_level() - ground), edge);
	}
	return p_sea_height * weight + eta * edge;
}

// The first visible directional light below p_node, found by walking the tree (the sun, when nobody named one).
DirectionalLight3D *WaterSurface3D::_find_sun(Node *p_node, int p_depth) const {
	if (DirectionalLight3D *light = Object::cast_to<DirectionalLight3D>(p_node)) {
		if (light->is_visible_in_tree()) {
			return light;
		}
	}
	if (p_depth > 6) {
		return nullptr;
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		if (DirectionalLight3D *found = _find_sun(p_node->get_child(i), p_depth + 1)) {
			return found;
		}
	}
	return nullptr;
}

// Tells the surface shader where the sun is (caustics need it; the lighting itself comes from the engine).
void WaterSurface3D::_update_sun() {
	DirectionalLight3D *sun = Object::cast_to<DirectionalLight3D>(ObjectDB::get_instance(sun_light));
	if (sun == nullptr || !sun->is_visible_in_tree()) {
		sun = nullptr;
		if (!sun_path.is_empty()) {
			sun = Object::cast_to<DirectionalLight3D>(get_node_or_null(sun_path));
		} else if (--sun_search_countdown <= 0 && is_inside_tree()) {
			sun_search_countdown = 120;
			sun = _find_sun(get_tree()->get_root(), 0);
		}
		sun_light = sun ? sun->get_instance_id() : ObjectID();
	}
	Vector3 dir = Vector3(0, 1, 0);
	float visible = 0.0f;
	if (sun != nullptr) {
		dir = sun->get_global_transform().basis.get_column(2).normalized();
		visible = CLAMP((dir.y - 0.05f) / 0.15f, 0.0f, 1.0f);
	}
	if (!dir.is_equal_approx(sun_dir_sent) || visible != sun_visible_sent) {
		sun_dir_sent = dir;
		sun_visible_sent = visible;
		material->set_shader_parameter("sun_dir", dir);
		material->set_shader_parameter("sun_visible", visible);
	}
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
	}
	if (spectrum_upload && gpu.is_valid() && gpu->ready.is_set()) {
		const QualityLevel level = _get_quality_level(gpu_quality);
		Array h0;
		for (int c = 0; c < level.cascades; c++) {
			h0.push_back(spectrum.get_h0_bytes(c));
		}
		RS::get_singleton()->call_on_render_thread(callable_mp_static(&_water_rt_set_spectrum).bind(gpu, h0));
		spectrum_upload = false;
	}

	const bool gpu_ok = gpu.is_valid() && gpu->ready.is_set();
	if (gpu_ok == showing_fallback) {
		_show_fallback(!gpu_ok);
	}
	if (params_dirty) {
		_update_material_params();
		sun_dir_sent = Vector3(0, 0, 0);
	}
	_update_underwater();
	if (gpu_ok) {
		_update_sun();
		const bool want_shore = shore_waves > 0.0f && _get_quality_level(gpu_quality).shore_size > 0 && is_inside_tree();
		if (want_shore && !shore_active) {
			_start_shore();
		} else if (!want_shore && shore_active) {
			_stop_shore();
		}
		if (shore_active) {
			_update_shore(p_delta, 0.0);
		}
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
	const bool active = cam && underwater_effect && is_visible_in_tree() && is_underwater_effect_supported() && rs->water_is_enabled() && _underwater_setting_enabled() && depth > -0.5f;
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
WATER_LOOK_PROPERTY(set_caustics, get_caustics, float, caustics)
WATER_LOOK_PROPERTY(set_glitter_strength, get_glitter_strength, float, glitter_strength)
WATER_LOOK_PROPERTY(set_slope_filtering, get_slope_filtering, float, slope_filtering)
WATER_LOOK_PROPERTY(set_crest_scattering, get_crest_scattering, float, crest_scattering)

WATER_LOOK_PROPERTY(set_shore_wave_height, get_shore_wave_height, float, shore_wave_height)
WATER_LOOK_PROPERTY(set_shore_wave_period, get_shore_wave_period, float, shore_wave_period)
WATER_LOOK_PROPERTY(set_swash_dry_rate, get_swash_dry_rate, float, swash_dry_rate)
WATER_LOOK_PROPERTY(set_shore_waves, get_shore_waves, float, shore_waves)
WATER_LOOK_PROPERTY(set_shore_publish, get_shore_publish, bool, shore_publish)

void WaterSurface3D::set_shore_extent(float p_meters) {
	shore_extent = CLAMP(p_meters, 128.0f, 8192.0f);
	shore_capture_dirty = true;
	params_dirty = true;
}

float WaterSurface3D::get_shore_extent() const {
	return shore_extent;
}

void WaterSurface3D::set_shore_capture_mask(uint32_t p_mask) {
	shore_capture_mask = p_mask;
	shore_capture_dirty = true;
}

uint32_t WaterSurface3D::get_shore_capture_mask() const {
	return shore_capture_mask;
}

Ref<Texture2DRD> WaterSurface3D::get_shore_ground_texture() const {
	return shore_ground_texture;
}

Ref<Texture2DRD> WaterSurface3D::get_shore_wave_texture() const {
	return shore_wave_texture;
}

Ref<Texture2DRD> WaterSurface3D::get_shore_swash_texture() const {
	return shore_swash_texture;
}

void WaterSurface3D::set_sun_path(const NodePath &p_path) {
	sun_path = p_path;
	sun_light = ObjectID();
	sun_search_countdown = 0;
	sun_dir_sent = Vector3(0, 0, 0);
}

NodePath WaterSurface3D::get_sun_path() const {
	return sun_path;
}

void WaterSurface3D::set_crest_color(const Color &p_value) {
	crest_color = p_value;
	params_dirty = true;
}

Color WaterSurface3D::get_crest_color() const {
	return crest_color;
}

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
	const Vector2 xz(p_world_position.x, p_world_position.z);
	return get_water_level() + _apply_shore_height(xz, spectrum.get_height(xz));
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
	p.y = _apply_shore_height(Vector2(p_world_position.x, p_world_position.z), p.y) + get_water_level();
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
		w[i] = level + _apply_shore_height(Vector2(p.x, p.z), spectrum.get_height(Vector2(p.x, p.z)));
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

Vector3 WaterSurface3D::get_slope_variance() {
	if (spectrum_dirty || !spectrum_ready) {
		_apply_spectrum();
	}
	return Vector3(wave_slope_xx.x + wave_slope_xx.y + wave_slope_xx.z + wave_slope_xx.w, wave_slope_zz.x + wave_slope_zz.y + wave_slope_zz.z + wave_slope_zz.w, wave_slope_xz.x + wave_slope_xz.y + wave_slope_xz.z + wave_slope_xz.w);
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
		// A developer aid: GODOT_WATER_SHADER names a file that replaces the surface shader, so a look can be tuned
		// without relinking the editor.
		String surface_code = water_get_surface_shader_code();
		const String override_path = OS::get_singleton()->get_environment("GODOT_WATER_SHADER");
		if (!override_path.is_empty()) {
			surface_code = FileAccess::get_file_as_string(override_path);
		}
		surface_shader.instantiate();
		surface_shader->set_code(surface_code);
		surface_shader_no_fog.instantiate();
		surface_shader_no_fog->set_code(surface_code.replace("cull_disabled;", "cull_disabled, fog_disabled;"));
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
	shore_ground_texture.instantiate();
	shore_wave_texture.instantiate();
	shore_swash_texture.instantiate();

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
	ClassDB::bind_method(D_METHOD("set_shore_waves", "amount"), &WaterSurface3D::set_shore_waves);
	ClassDB::bind_method(D_METHOD("get_shore_waves"), &WaterSurface3D::get_shore_waves);
	ClassDB::bind_method(D_METHOD("set_shore_wave_height", "meters"), &WaterSurface3D::set_shore_wave_height);
	ClassDB::bind_method(D_METHOD("get_shore_wave_height"), &WaterSurface3D::get_shore_wave_height);
	ClassDB::bind_method(D_METHOD("set_shore_wave_period", "seconds"), &WaterSurface3D::set_shore_wave_period);
	ClassDB::bind_method(D_METHOD("get_shore_wave_period"), &WaterSurface3D::get_shore_wave_period);
	ClassDB::bind_method(D_METHOD("set_shore_extent", "meters"), &WaterSurface3D::set_shore_extent);
	ClassDB::bind_method(D_METHOD("get_shore_extent"), &WaterSurface3D::get_shore_extent);
	ClassDB::bind_method(D_METHOD("set_shore_capture_mask", "mask"), &WaterSurface3D::set_shore_capture_mask);
	ClassDB::bind_method(D_METHOD("get_shore_capture_mask"), &WaterSurface3D::get_shore_capture_mask);
	ClassDB::bind_method(D_METHOD("set_swash_dry_rate", "rate"), &WaterSurface3D::set_swash_dry_rate);
	ClassDB::bind_method(D_METHOD("get_swash_dry_rate"), &WaterSurface3D::get_swash_dry_rate);
	ClassDB::bind_method(D_METHOD("set_shore_publish", "enabled"), &WaterSurface3D::set_shore_publish);
	ClassDB::bind_method(D_METHOD("get_shore_publish"), &WaterSurface3D::get_shore_publish);
	ClassDB::bind_method(D_METHOD("request_shore_capture"), &WaterSurface3D::request_shore_capture);
	ClassDB::bind_method(D_METHOD("get_shore_ground_texture"), &WaterSurface3D::get_shore_ground_texture);
	ClassDB::bind_method(D_METHOD("get_shore_wave_texture"), &WaterSurface3D::get_shore_wave_texture);
	ClassDB::bind_method(D_METHOD("get_shore_swash_texture"), &WaterSurface3D::get_shore_swash_texture);
	ClassDB::bind_method(D_METHOD("set_caustics", "amount"), &WaterSurface3D::set_caustics);
	ClassDB::bind_method(D_METHOD("get_caustics"), &WaterSurface3D::get_caustics);
	ClassDB::bind_method(D_METHOD("set_sun_path", "path"), &WaterSurface3D::set_sun_path);
	ClassDB::bind_method(D_METHOD("get_sun_path"), &WaterSurface3D::get_sun_path);
	ClassDB::bind_method(D_METHOD("set_glitter_strength", "amount"), &WaterSurface3D::set_glitter_strength);
	ClassDB::bind_method(D_METHOD("get_glitter_strength"), &WaterSurface3D::get_glitter_strength);
	ClassDB::bind_method(D_METHOD("set_slope_filtering", "amount"), &WaterSurface3D::set_slope_filtering);
	ClassDB::bind_method(D_METHOD("get_slope_filtering"), &WaterSurface3D::get_slope_filtering);
	ClassDB::bind_method(D_METHOD("set_crest_scattering", "amount"), &WaterSurface3D::set_crest_scattering);
	ClassDB::bind_method(D_METHOD("get_crest_scattering"), &WaterSurface3D::get_crest_scattering);
	ClassDB::bind_method(D_METHOD("set_crest_color", "color"), &WaterSurface3D::set_crest_color);
	ClassDB::bind_method(D_METHOD("get_crest_color"), &WaterSurface3D::get_crest_color);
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
	ClassDB::bind_method(D_METHOD("get_slope_variance"), &WaterSurface3D::get_slope_variance);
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

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "caustics", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_caustics", "get_caustics");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "sun_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DirectionalLight3D"), "set_sun_path", "get_sun_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glitter_strength", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_glitter_strength", "get_glitter_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "slope_filtering", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_slope_filtering", "get_slope_filtering");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "crest_scattering", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_crest_scattering", "get_crest_scattering");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "crest_color"), "set_crest_color", "get_crest_color");

	ADD_GROUP("Foam", "foam_");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "foam_color"), "set_foam_color", "get_foam_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "foam_amount", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater"), "set_foam_amount", "get_foam_amount");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "foam_persistence", PROPERTY_HINT_RANGE, "0.05,10,0.05,or_greater,suffix:s"), "set_foam_persistence", "get_foam_persistence");
	ADD_GROUP("Shore", "shore_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_waves", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater"), "set_shore_waves", "get_shore_waves");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_wave_height", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater,suffix:m"), "set_shore_wave_height", "get_shore_wave_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_wave_period", PROPERTY_HINT_RANGE, "2,20,0.1,suffix:s"), "set_shore_wave_period", "get_shore_wave_period");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_extent", PROPERTY_HINT_RANGE, "128,8192,1,or_greater,suffix:m"), "set_shore_extent", "get_shore_extent");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shore_capture_mask", PROPERTY_HINT_LAYERS_3D_RENDER), "set_shore_capture_mask", "get_shore_capture_mask");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swash_dry_rate", PROPERTY_HINT_RANGE, "0,0.1,0.0005,suffix:m/s"), "set_swash_dry_rate", "get_swash_dry_rate");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shore_publish"), "set_shore_publish", "get_shore_publish");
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

#endif // _3D_DISABLED
