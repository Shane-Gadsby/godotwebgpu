/**************************************************************************/
/*  clouds.cpp                                                            */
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

#include "clouds.h"

#include "core/os/os.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/scene_feature_textures.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/storage/utilities.h"

using namespace RendererRD;

// The three noise textures tile over these many meters (times the Environment's scale).
static const double WEATHER_TILE = 48000.0;
static const double SHAPE_TILE = 12000.0;
static const double DETAIL_TILE = 1200.0;

// The extinction at a density of one, per meter.
static const float EXTINCTION = 0.045f;

// Halton's sequence, for the sub-pixel jitter of a frame's rays.
static float halton(uint32_t p_index, uint32_t p_base) {
	float f = 1.0f;
	float r = 0.0f;
	while (p_index > 0) {
		f /= float(p_base);
		r += f * float(p_index % p_base);
		p_index /= p_base;
	}
	return r;
}

static double fract(double p_x) {
	return p_x - Math::floor(p_x);
}

Clouds *Clouds::singleton = nullptr;

bool Clouds::device_supported() {
	// The passes: compute writing rgba8 (the noise) and rgba16f (the trace, the history and the shadow map) storage
	// textures, all core WebGPU write-only storage formats in 2D and 3D, and reading the atmosphere's LUTs and aerial
	// volume, so they exist wherever the atmosphere's scene half does. The scene half is the shadow map's binding 41:
	// both ride on the one SceneFeatureTextures bit, yes on every native driver and, on the web, only for a project the
	// export found using the clouds (the scan also sets the aerial bit, which the atmosphere's scene half asks for). A web
	// project without clouds creates no Clouds, binds no texture 41 and bakes no cloud pass.
	return Atmosphere::device_supported() && SceneFeatureTextures::allows(SceneFeatureTextures::CLOUD_SHADOW);
}

String Clouds::shader_define() {
	return device_supported() ? "\n#define CLOUD_SHADOW_ENABLED\n" : "";
}

Clouds::QualityLevel Clouds::get_quality_level(uint32_t p_quality) {
	switch (p_quality) {
		case RSE::ENV_VOLUMETRIC_CLOUDS_QUALITY_LOW:
			return { 0.25f, 16, 40, 4, false, 256, 12 };
		case RSE::ENV_VOLUMETRIC_CLOUDS_QUALITY_HIGH:
			return { 0.65f, 30, 84, 5, true, 1024, 28 };
		case RSE::ENV_VOLUMETRIC_CLOUDS_QUALITY_ULTRA:
			// The deepest rays are the cost (an overcast's rolls, TASKS 2.80): fewer steps, a march toward the sun at every third
			// one (the light through a deck changes slowly, and the 8 x 8 group takes the same ones, so a skipped march is
			// skipped by the whole group), and a ray that stops a little sooner.
			return { 1.0f, 36, 92, 6, true, 1536, 32, 3, 0.04f };
		default:
			return { 0.5f, 22, 56, 5, true, 512, 20 };
	}
}

/* Render buffers */

void Clouds::RenderBuffersClouds::free_textures() {
	RD *rd = RD::get_singleton();
	if (rd == nullptr) {
		return;
	}
	RID *rids[] = { &cur_color, &cur_dist, &hist_color[0], &hist_color[1], &hist_dist[0], &hist_dist[1], &shadow, &ubo };
	for (RID *rid : rids) {
		if (rid->is_valid()) {
			rd->free_rid(*rid);
			*rid = RID();
		}
	}
	history_valid = false;
	have_prev = false;
	quality = UINT32_MAX;
}

void Clouds::RenderBuffersClouds::configure(RenderSceneBuffersRD *p_render_buffers) {
	// The frame changed size (or its targets were rebuilt): start again from nothing.
	free_textures();
}

void Clouds::RenderBuffersClouds::free_data() {
	free_textures();
}

Clouds::RenderBuffersClouds::~RenderBuffersClouds() {
	free_textures();
}

void Clouds::RenderBuffersClouds::ensure(uint32_t p_quality, const Size2i &p_trace_size, const Size2i &p_frame_size, int p_shadow_size) {
	if (quality == p_quality && cur_color.is_valid() && trace_size == p_trace_size && frame_size == p_frame_size && shadow_size == p_shadow_size) {
		return;
	}
	free_textures();
	quality = p_quality;
	trace_size = p_trace_size;
	frame_size = p_frame_size;
	shadow_size = p_shadow_size;
	RD *rd = RD::get_singleton();

	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
	tf.texture_type = RD::TEXTURE_TYPE_2D;
	tf.width = trace_size.x;
	tf.height = trace_size.y;

	cur_color = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(cur_color, "Clouds trace");
	cur_dist = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(cur_dist, "Clouds trace distance");
	for (int i = 0; i < 2; i++) {
		hist_color[i] = rd->texture_create(tf, RD::TextureView());
		rd->set_resource_name(hist_color[i], "Clouds resolved");
		hist_dist[i] = rd->texture_create(tf, RD::TextureView());
		rd->set_resource_name(hist_dist[i], "Clouds resolved distance");
	}

	tf.width = shadow_size;
	tf.height = shadow_size;
	shadow = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(shadow, "Clouds shadow map");

	ubo = rd->uniform_buffer_create(sizeof(UBO));
	rd->set_resource_name(ubo, "Clouds parameters");
	hist_index = 0;
}

/* The passes */

Clouds::Clouds() {
	singleton = this;

	// Both shaders stay off until an Environment draws clouds (_ensure_passes()), so a game that never does holds none of their modules.
	Vector<ShaderRD::VariantDefine> modes;
	modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_NOISE_WEATHER\n", false));
	modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_NOISE_SHAPE\n", false));
	modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_NOISE_DETAIL\n", false));
	modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_TRACE\n", false));
	modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_RESOLVE\n", false));
	modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_SHADOW\n", false));
	shader.initialize(modes);
	// Only ever created where device_supported() is true; the baker leaves the groups out for a web target whose project does not use clouds.
	shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_VOLUMETRIC_CLOUDS);
	shader_version = shader.version_create();
	// Sets the versions up with their group off, which enable_group() needs to find them in.
	shader.version_get_shader(shader_version, MODE_NOISE_WEATHER);

	Vector<ShaderRD::VariantDefine> compose_modes;
	compose_modes.push_back(ShaderRD::VariantDefine(0, "", false));
	compose_shader.initialize(compose_modes);
	compose_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_VOLUMETRIC_CLOUDS);
	compose_shader_version = compose_shader.version_create();
	compose_shader.version_get_shader(compose_shader_version, 0);

	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	linear_clamp_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	linear_repeat_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED);
	nearest_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
}

void Clouds::_ensure_passes() {
	if (passes_ready) {
		return;
	}
	passes_ready = true;
	shader.enable_group(0);
	compose_shader.enable_group(0);
	for (int i = 0; i < MODE_MAX; i++) {
		pipelines[i] = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, i));
	}
}

void Clouds::enable_on_demand_shaders() {
	_ensure_passes();
}

Clouds::~Clouds() {
	RD *rd = RD::get_singleton();
	RID *noise[] = { &noise_weather, &noise_shape, &noise_detail };
	for (RID *rid : noise) {
		if (rid->is_valid()) {
			rd->free_rid(*rid);
		}
	}
	shader.version_free(shader_version);
	compose_shader.version_free(compose_shader_version);
	if (singleton == this) {
		singleton = nullptr;
	}
}

void Clouds::_dispatch(Mode p_mode, RID p_ubo, const LocalVector<RD::Uniform> &p_images, const LocalVector<RD::Uniform> &p_textures, const Vector3i &p_groups) {
	RD *rd = RD::get_singleton();
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	RID shader_rid = shader.version_get_shader(shader_version, p_mode);

	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, pipelines[p_mode]);
	if (p_ubo.is_valid()) {
		RD::Uniform u_ubo(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, p_ubo);
		rd->compute_list_bind_uniform_set(compute_list, cache->get_cache(shader_rid, 0, u_ubo), 0);
	}
	rd->compute_list_bind_uniform_set(compute_list, cache->get_cache_vec(shader_rid, 1, p_images), 1);
	if (p_textures.size() > 0) {
		rd->compute_list_bind_uniform_set(compute_list, cache->get_cache_vec(shader_rid, 2, p_textures), 2);
	}
	rd->compute_list_dispatch(compute_list, p_groups.x, p_groups.y, p_groups.z);
	rd->compute_list_end();
}

void Clouds::_generate_noise() {
	RD *rd = RD::get_singleton();

	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;

	tf.texture_type = RD::TEXTURE_TYPE_2D;
	tf.width = 512;
	tf.height = 512;
	noise_weather = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(noise_weather, "Clouds weather map");

	tf.texture_type = RD::TEXTURE_TYPE_3D;
	tf.width = 128;
	tf.height = 128;
	tf.depth = 128;
	noise_shape = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(noise_shape, "Clouds shape noise");

	tf.width = 32;
	tf.height = 32;
	tf.depth = 32;
	noise_detail = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(noise_detail, "Clouds detail noise");

	LocalVector<RD::Uniform> images;
	LocalVector<RD::Uniform> none;
	images.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, noise_weather));
	_dispatch(MODE_NOISE_WEATHER, RID(), images, none, Vector3i(128, 128, 1));
	images[0] = RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, noise_shape);
	_dispatch(MODE_NOISE_SHAPE, RID(), images, none, Vector3i(32, 32, 32));
	images[0] = RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, noise_detail);
	_dispatch(MODE_NOISE_DETAIL, RID(), images, none, Vector3i(8, 8, 8));
	noise_ready = true;
}

void Clouds::prepare(RenderDataRD *p_render_data, float p_time) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_null()) {
		return;
	}
	RendererSceneRenderRD *scene = RendererSceneRenderRD::get_singleton();

	Ref<RenderBuffersClouds> data;
	if (rb->has_custom_data(RB_SCOPE_CLOUDS)) {
		data = rb->get_custom_data(RB_SCOPE_CLOUDS);
	}

	// Not for a stereo view or an orthogonal camera (as the atmosphere), nor for a reflection probe, and not without the
	// atmosphere whose sun, sky and haze the clouds are lit by.
	RendererEnvironmentStorage::VolumetricClouds settings;
	RendererEnvironmentStorage::Atmosphere atmosphere_settings;
	Ref<Atmosphere::RenderBuffersAtmosphere> atmosphere;
	bool wanted = false;
	if (p_render_data->reflection_probe.is_null() && scene->is_environment(p_render_data->environment) && p_render_data->scene_data->view_count == 1 && !p_render_data->scene_data->cam_orthogonal && rb->has_custom_data(RB_SCOPE_ATMOSPHERE)) {
		settings = scene->environment_get_volumetric_clouds(p_render_data->environment);
		atmosphere = rb->get_custom_data(RB_SCOPE_ATMOSPHERE);
		wanted = settings.enabled && settings.quality != RSE::ENV_VOLUMETRIC_CLOUDS_QUALITY_OFF && atmosphere.is_valid() && atmosphere->active;
		if (wanted) {
			atmosphere_settings = scene->environment_get_atmosphere(p_render_data->environment);
		}
	}
	if (!wanted) {
		if (data.is_valid()) {
			rb->set_custom_data(RB_SCOPE_CLOUDS, Ref<RenderBufferCustomDataRD>());
		}
		return;
	}

	QualityLevel level = get_quality_level(settings.quality);
	// A measuring aid: GODOT_CLOUDS_TRACE_SCALE=1 traces every pixel at any quality level, the reference a smaller trace's
	// upsampling is judged against.
	static const float trace_scale_override = OS::get_singleton()->get_environment("GODOT_CLOUDS_TRACE_SCALE").to_float();
	if (trace_scale_override > 0.0f) {
		level.scale = MIN(trace_scale_override, 1.0f);
	}
	const Size2i frame_size = rb->get_internal_size();
	const Size2i trace_size(MAX(16, int(Math::ceil(frame_size.x * level.scale))), MAX(16, int(Math::ceil(frame_size.y * level.scale))));
	_ensure_passes();
	if (data.is_null()) {
		data.instantiate();
		rb->set_custom_data(RB_SCOPE_CLOUDS, data);
	}
	data->ensure(settings.quality, trace_size, frame_size, level.shadow_size);

	const Transform3D &cam = p_render_data->scene_data->cam_transform;
	const Basis basis = cam.basis.orthonormalized();
	const Vector3 right = basis.get_column(0);
	const Vector3 up = basis.get_column(1);
	const Vector3 back = basis.get_column(2);
	const Vector3 sun(atmosphere->sun_direction[0], atmosphere->sun_direction[1], atmosphere->sun_direction[2]);

	UBO &ubo = data->frame_ubo;
	memset(&ubo, 0, sizeof(UBO));

	// The camera and its last frame.
	Projection correction;
	correction.set_depth_correction(p_render_data->scene_data->flip_y, true);
	const Projection view_projection = p_render_data->scene_data->view_projection[0];
	const Projection corrected = correction * view_projection;
	MaterialStorage::store_camera(corrected.inverse(), ubo.view_inv_projection);

	Vector3 delta;
	bool history = data->have_prev && data->history_valid && !p_render_data->scene_data->camera_cut;
	if (history) {
		delta = cam.origin - data->prev_position;
		if (delta.length() > 20000.0f) {
			history = false;
		}
		const Projection prev_corrected = correction * data->prev_projection;
		const Projection reproject = prev_corrected * Projection(Transform3D(data->prev_basis.transposed(), Vector3()));
		MaterialStorage::store_camera(reproject, ubo.reproject);
	}
	for (int c = 0; c < 3; c++) {
		ubo.cam_right[c] = right[c];
		ubo.cam_up[c] = up[c];
		ubo.cam_back[c] = back[c];
		ubo.cam_delta[c] = delta[c];
		ubo.sun[c] = sun[c];
	}
	ubo.cam_delta[3] = history ? 1.0f : 0.0f;
	ubo.cam_right[3] = (halton(data->frame % 16 + 1, 2) - 0.5f);
	ubo.cam_up[3] = (halton(data->frame % 16 + 1, 3) - 0.5f);
	ubo.cam_back[3] = float(data->frame % 1024);
	data->frame++;

	// The layer, as the atmosphere sees the planet: the camera r km from its center, up along +Y. The two radii that differ
	// by a few kilometers from the camera's are subtracted as doubles so the shader can work with the small remainder.
	const double bottom = atmosphere->frame_ubo.ozone_extinction[3];
	const double top = atmosphere->frame_ubo.ground_albedo[3];
	const double ground_km = double(atmosphere_settings.ground_altitude) * 0.001;
	const double camera_altitude_km = MAX((double(cam.origin.y) + double(atmosphere_settings.ground_altitude)) * 0.001, 0.0002);
	const double r = MIN(bottom + camera_altitude_km, top - 0.001);
	const double radius_ground = bottom + ground_km;
	const double radius_inner = radius_ground + double(settings.altitude) * 0.001;
	const double thickness_km = double(settings.thickness) * 0.001;
	const double radius_outer = MIN(radius_inner + thickness_km, top - 0.01);

	ubo.planet[0] = float(r);
	ubo.planet[1] = float(radius_inner);
	ubo.planet[2] = float(radius_outer);
	ubo.planet[3] = float(radius_ground);
	ubo.shell[0] = float((r - radius_inner) * (r + radius_inner));
	ubo.shell[1] = float((r - radius_outer) * (r + radius_outer));
	ubo.shell[2] = float((r - radius_ground) * (r + radius_ground));
	ubo.shell[3] = float(radius_outer - radius_inner);

	ubo.atm[0] = float(bottom);
	ubo.atm[1] = float(top);
	ubo.atm[2] = atmosphere->camera_radius;
	ubo.atm[3] = atmosphere->aerial_active ? atmosphere->aerial_strength * settings.aerial_perspective : 0.0f;
	for (int c = 0; c < 3; c++) {
		ubo.ground[c] = atmosphere->frame_ubo.ground_albedo[c];
		ubo.illum[c] = atmosphere->sun_illumination[c] * atmosphere->intensity;
	}
	ubo.ground[3] = atmosphere->aerial_inv_length;
	ubo.illum[3] = settings.brightness;

	ubo.look0[0] = settings.coverage;
	ubo.look0[1] = EXTINCTION * settings.density;
	ubo.look0[2] = settings.cloud_type;
	ubo.look0[3] = settings.max_distance * 0.001f;
	ubo.look1[0] = atmosphere->aerial_depth_exponent;
	ubo.look1[1] = settings.shadow_distance;
	ubo.look1[2] = float(level.shadow_size);
	ubo.look1[3] = float(level.shadow_steps);

	// The noise, scrolled by the wind and anchored to the world: kept as fractions of each tile, in doubles, so a camera far
	// from the origin samples as cleanly as one at it.
	const double heading = Math::deg_to_rad(double(settings.wind_direction));
	const double wind_x = Math::sin(heading) * double(settings.wind_speed) * double(p_time);
	const double wind_z = -Math::cos(heading) * double(settings.wind_speed) * double(p_time);
	const double cam_x = double(cam.origin.x) - wind_x;
	const double cam_z = double(cam.origin.z) - wind_z;
	const double weather_size = WEATHER_TILE * double(settings.scale);
	const double shape_size = SHAPE_TILE * double(settings.scale);
	const double detail_size = DETAIL_TILE * double(settings.scale);
	ubo.weather[0] = float(fract(cam_x / weather_size));
	ubo.weather[1] = float(fract(cam_z / weather_size));
	ubo.weather[2] = float(1.0 / weather_size);
	ubo.shape[0] = float(fract(cam_x / shape_size));
	ubo.shape[1] = float(fract(double(p_time) * 0.01));
	ubo.shape[2] = float(fract(cam_z / shape_size));
	ubo.shape[3] = float(1.0 / shape_size);
	ubo.detail[0] = float(fract(cam_x / detail_size));
	ubo.detail[1] = float(fract(double(p_time) * 0.05));
	ubo.detail[2] = float(fract(cam_z / detail_size));
	ubo.detail[3] = float(1.0 / detail_size);

	ubo.quality[0] = float(level.vertical_steps);
	ubo.quality[1] = float(level.max_steps);
	ubo.quality[2] = float(level.light_steps);
	ubo.quality[3] = level.detail ? 1.0f : 0.0f;
	ubo.trace2[0] = float(level.light_every);
	ubo.trace2[1] = level.stop_transmittance;
	// The art direction: a tint on the clouds' light, a flat ambient in place of the atmosphere's, the haze's hue.
	ubo.tint[0] = settings.albedo.r;
	ubo.tint[1] = settings.albedo.g;
	ubo.tint[2] = settings.albedo.b;
	ubo.tint[3] = settings.sun_energy;
	const bool flat_ambient = settings.ambient_source == RSE::ENV_VOLUMETRIC_CLOUDS_AMBIENT_COLOR;
	ubo.ambient[0] = settings.ambient_color.r * settings.ambient_energy;
	ubo.ambient[1] = settings.ambient_color.g * settings.ambient_energy;
	ubo.ambient[2] = settings.ambient_color.b * settings.ambient_energy;
	ubo.ambient[3] = flat_ambient ? 1.0f : 0.0f;
	memcpy(ubo.overcast, atmosphere->overcast, sizeof(ubo.overcast));
	for (int c = 0; c < 4; c++) {
		ubo.aerial_hue[c] = atmosphere->aerial_color[c];
	}
	ubo.sizes[0] = float(trace_size.x);
	ubo.sizes[1] = float(trace_size.y);
	ubo.sizes[2] = float(frame_size.x);
	ubo.sizes[3] = float(frame_size.y);

	// The shadow map: a frame perpendicular to the sun, centered on the camera and snapped to its own texel grid.
	const bool shadow = settings.shadow_strength > 0.0f && sun.y > -0.02f;
	data->shadow_active = shadow;
	ubo.sun[3] = shadow ? 1.0f : 0.0f;
	if (shadow) {
		const Vector3 reference = Math::abs(sun.y) > 0.99f ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
		const Vector3 shadow_right = reference.cross(sun).normalized();
		const Vector3 shadow_up = sun.cross(shadow_right).normalized();
		const double texel = 2.0 * double(settings.shadow_distance) / double(level.shadow_size);
		const double a_cam = double(cam.origin.x) * shadow_right.x + double(cam.origin.y) * shadow_right.y + double(cam.origin.z) * shadow_right.z;
		const double b_cam = double(cam.origin.x) * shadow_up.x + double(cam.origin.y) * shadow_up.y + double(cam.origin.z) * shadow_up.z;
		const double offset_a = a_cam - Math::round(a_cam / texel) * texel;
		const double offset_b = b_cam - Math::round(b_cam / texel) * texel;
		for (int c = 0; c < 3; c++) {
			ubo.shadow_right[c] = shadow_right[c];
			ubo.shadow_up[c] = shadow_up[c];
			data->shadow_right[c] = shadow_right[c];
			data->shadow_up[c] = shadow_up[c];
			data->shadow_sun[c] = sun[c];
		}
		ubo.shadow_right[3] = float(offset_a);
		ubo.shadow_up[3] = float(offset_b);
		data->shadow_offset_a = float(offset_a);
		data->shadow_offset_b = float(offset_b);
		data->shadow_inv_extent = 1.0f / settings.shadow_distance;
		data->shadow_strength = settings.shadow_strength;
		data->shadow_base_y = settings.altitude;
		data->shadow_top_y = settings.altitude + settings.thickness;
	}

	data->active = true;
}

void Clouds::dispatch(RenderDataRD *p_render_data) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_null() || !rb->has_custom_data(RB_SCOPE_CLOUDS) || !rb->has_custom_data(RB_SCOPE_ATMOSPHERE)) {
		return;
	}
	Ref<RenderBuffersClouds> data = rb->get_custom_data(RB_SCOPE_CLOUDS);
	Ref<Atmosphere::RenderBuffersAtmosphere> atmosphere = rb->get_custom_data(RB_SCOPE_ATMOSPHERE);
	if (data.is_null() || !data->active || atmosphere.is_null()) {
		return;
	}
	RD *rd = RD::get_singleton();
	RENDER_TIMESTAMP("Volumetric Clouds");
	rd->draw_command_begin_label("Volumetric Clouds");

	if (!noise_ready) {
		_generate_noise();
	}

	rd->buffer_update(data->ubo, 0, sizeof(UBO), &data->frame_ubo);

	// A measuring aid: GODOT_CLOUDS_BENCH_SHADOW_REPEAT=N runs the shadow pass N times a frame (and
	// GODOT_CLOUDS_BENCH_REPEAT=N the trace, in compose()), so their GPU cost is (frame time with N - frame time with 1) / (N - 1)
	// however small the scene is.
	static const int bench_shadow_repeat = OS::get_singleton()->get_environment("GODOT_CLOUDS_BENCH_SHADOW_REPEAT").to_int();

	// The sun's shadow through the layer.
	if (data->shadow_active) {
		LocalVector<RD::Uniform> images;
		images.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, data->shadow));
		LocalVector<RD::Uniform> textures;
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ linear_repeat_sampler, noise_weather })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ linear_repeat_sampler, noise_shape })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ linear_repeat_sampler, noise_detail })));
		// The shader declares the atmosphere's tables too, and the set must cover everything it declares.
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ linear_clamp_sampler, atmosphere->transmittance })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 4, Vector<RID>({ linear_clamp_sampler, atmosphere->sky_view })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 5, Vector<RID>({ linear_clamp_sampler, atmosphere->aerial })));
		const int groups = (data->shadow_size + 7) / 8;
		for (int repeat = 1; repeat < bench_shadow_repeat; repeat++) {
			_dispatch(MODE_SHADOW, data->ubo, images, textures, Vector3i(groups, groups, 1));
		}
		_dispatch(MODE_SHADOW, data->ubo, images, textures, Vector3i(groups, groups, 1));
	}

	rd->draw_command_end_label();
	RENDER_TIMESTAMP("Volumetric Clouds done");
}

void Clouds::compose(RenderDataRD *p_render_data, RID p_color_texture, RD::TextureSamples p_samples, RID p_depth_texture) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_null() || !rb->has_custom_data(RB_SCOPE_CLOUDS)) {
		return;
	}
	Ref<RenderBuffersClouds> data = rb->get_custom_data(RB_SCOPE_CLOUDS);
	Ref<Atmosphere::RenderBuffersAtmosphere> atmosphere;
	if (rb->has_custom_data(RB_SCOPE_ATMOSPHERE)) {
		atmosphere = rb->get_custom_data(RB_SCOPE_ATMOSPHERE);
	}
	if (data.is_null() || !data->active || !noise_ready || atmosphere.is_null() || p_depth_texture.is_null()) {
		return;
	}
	RD *rd = RD::get_singleton();
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();

	// The trace and the resolve run here, not in dispatch(): each ray stops at the nearest surface of its texel, so they need
	// the frame's depth (resolved, when multisampled).
	RENDER_TIMESTAMP("Volumetric Clouds Trace");
	rd->draw_command_begin_label("Volumetric Clouds Trace");
	const Size2i trace_size = data->trace_size;
	const Vector3i trace_groups((trace_size.x + 7) / 8, (trace_size.y + 7) / 8, 1);

	static const int bench_repeat = OS::get_singleton()->get_environment("GODOT_CLOUDS_BENCH_REPEAT").to_int();

	// The trace.
	{
		LocalVector<RD::Uniform> images;
		images.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, data->cur_color));
		images.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, data->cur_dist));
		LocalVector<RD::Uniform> textures;
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ linear_repeat_sampler, noise_weather })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ linear_repeat_sampler, noise_shape })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ linear_repeat_sampler, noise_detail })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ linear_clamp_sampler, atmosphere->transmittance })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 4, Vector<RID>({ linear_clamp_sampler, atmosphere->sky_view })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 5, Vector<RID>({ linear_clamp_sampler, atmosphere->aerial })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 6, Vector<RID>({ nearest_sampler, p_depth_texture })));
		for (int repeat = 1; repeat < bench_repeat; repeat++) {
			_dispatch(MODE_TRACE, data->ubo, images, textures, trace_groups);
		}
		_dispatch(MODE_TRACE, data->ubo, images, textures, trace_groups);
	}

	// The resolve into the history's other half.
	{
		const int from = data->hist_index;
		const int to = 1 - from;
		LocalVector<RD::Uniform> images;
		images.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 0, data->hist_color[to]));
		images.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 1, data->hist_dist[to]));
		LocalVector<RD::Uniform> textures;
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ linear_clamp_sampler, data->cur_color })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ linear_clamp_sampler, data->cur_dist })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ linear_clamp_sampler, data->hist_color[from] })));
		textures.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ linear_clamp_sampler, data->hist_dist[from] })));
		_dispatch(MODE_RESOLVE, data->ubo, images, textures, trace_groups);
		data->hist_index = to;
		data->history_valid = true;
	}

	// This frame is now the one the next reprojects from.
	data->have_prev = true;
	data->prev_position = p_render_data->scene_data->cam_transform.origin;
	data->prev_basis = p_render_data->scene_data->cam_transform.basis.orthonormalized();
	data->prev_projection = p_render_data->scene_data->view_projection[0];
	memcpy(data->view_inv_projection_push, data->frame_ubo.view_inv_projection, sizeof(float) * 16);

	rd->draw_command_end_label();

	RID shader_rid = compose_shader.version_get_shader(compose_shader_version, 0);
	ERR_FAIL_COND(shader_rid.is_null());
	const int samples = int(p_samples);
	ERR_FAIL_INDEX(samples, int(RD::TEXTURE_SAMPLES_MAX));
	if (!compose_pipeline_ready[samples]) {
		// colour * transmittance + light: the light is premultiplied in rgb, the transmittance is the alpha.
		RD::PipelineColorBlendState::Attachment attachment;
		attachment.enable_blend = true;
		attachment.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
		attachment.dst_color_blend_factor = RD::BLEND_FACTOR_SRC_ALPHA;
		attachment.color_blend_op = RD::BLEND_OP_ADD;
		attachment.src_alpha_blend_factor = RD::BLEND_FACTOR_ZERO;
		attachment.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
		attachment.alpha_blend_op = RD::BLEND_OP_ADD;
		RD::PipelineColorBlendState blend;
		blend.attachments.push_back(attachment);
		RD::PipelineMultisampleState multisample;
		multisample.sample_count = p_samples;
		compose_pipelines[samples].setup(shader_rid, RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), multisample, RD::PipelineDepthStencilState(), blend, 0);
		compose_pipeline_ready[samples] = true;
	}

	RENDER_TIMESTAMP("Volumetric Clouds Compose");
	rd->draw_command_begin_label("Volumetric Clouds Compose");

	RD::Uniform u_color(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ linear_clamp_sampler, data->get_result_color() }));
	RD::Uniform u_dist(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ linear_clamp_sampler, data->get_result_dist() }));
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_depth_texture }));

	ComposePushConstant push_constant = {};
	memcpy(push_constant.view_inv_projection, data->view_inv_projection_push, sizeof(float) * 16);

	RID framebuffer = FramebufferCacheRD::get_singleton()->get_cache(p_color_texture);
	RD::DrawListID draw_list = rd->draw_list_begin(framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 1.0f, 0u, p_render_data->render_region);
	rd->draw_list_bind_render_pipeline(draw_list, compose_pipelines[samples].get_render_pipeline(RD::INVALID_ID, rd->framebuffer_get_format(framebuffer)));
	rd->draw_list_bind_uniform_set(draw_list, cache->get_cache(shader_rid, 0, u_color, u_dist, u_depth), 0);
	rd->draw_list_set_push_constant(draw_list, &push_constant, sizeof(ComposePushConstant));
	rd->draw_list_draw(draw_list, false, 1u, 3u);
	rd->draw_list_end();

	rd->draw_command_end_label();
	RENDER_TIMESTAMP("Volumetric Clouds Compose done");
}
