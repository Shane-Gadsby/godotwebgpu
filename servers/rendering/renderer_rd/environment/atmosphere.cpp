/**************************************************************************/
/*  atmosphere.cpp                                                        */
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

#include "atmosphere.h"

#include "core/os/os.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/scene_feature_textures.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/storage/camera_attributes_storage.h"
#include "servers/rendering/storage/utilities.h"

using namespace RendererRD;

// Hillaire's Earth: coefficients per kilometer, scale heights in kilometers.
static const float RAYLEIGH_SCATTERING_SCALE = 0.0331f; // The blue channel; the color property is relative to it.
static const float MIE_SCATTERING = 0.003996f;
static const float MIE_EXTINCTION = 0.00444f;
static const float OZONE_EXTINCTION_SCALE = 0.001881f; // The green channel; Environment's ozone_absorption is relative to it.

// How far the aerial perspective volume reaches, in kilometers of atmosphere along a view ray. Environment's
// aerial_distance_scale stretches the world into that.
static const float AERIAL_LENGTH_KM = 32.0f;
static const float AERIAL_DEPTH_EXPONENT = 0.5f;

Atmosphere *Atmosphere::singleton = nullptr;

bool Atmosphere::sky_supported() {
	// What the sky half needs: compute passes writing rgba16f storage textures that the sky shader then samples. Every
	// RenderingDevice has them (WebGPU's core storage formats include rgba16float, in 2D and 3D), so a web build runs it.
	// No capability override is needed for a web target either: the baker's answer is the editor's own device's, true.
	return RD::get_singleton() != nullptr && RD::get_singleton()->texture_is_format_supported_for_usage(RD::DATA_FORMAT_R16G16B16A16_SFLOAT, BitField<RD::TextureUsageBits>(RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT));
}

bool Atmosphere::device_supported() {
	// The scene half: the aerial perspective volume and the scene shader's bindings 39 and 45. Forward+'s scene fragment
	// stage on WebGPU has little room for them (webgpu_notes/TASKS.md 4.122), so a web build compiles them in only for a
	// project that uses the atmosphere: SceneFeatureTextures answers yes on every native driver and, on the web, from
	// the project (and from the baker's mask for a web target). Every user of the aerial volume asks this one question.
	return sky_supported() && SceneFeatureTextures::allows(SceneFeatureTextures::AERIAL_PERSPECTIVE);
}

String Atmosphere::sky_shader_define() {
	return sky_supported() ? "\n#define ATMOSPHERE_ENABLED\n" : "";
}

String Atmosphere::shader_define() {
	return device_supported() ? "\n#define ATMOSPHERE_ENABLED\n" : "";
}

Atmosphere::QualityLevel Atmosphere::get_quality_level(uint32_t p_quality) {
	switch (p_quality) {
		case RSE::ENV_ATMOSPHERE_QUALITY_LOW:
			return { Size2i(128, 72), 12, Vector3i(32, 32, 16), 1 };
		case RSE::ENV_ATMOSPHERE_QUALITY_HIGH:
			return { Size2i(256, 144), 32, Vector3i(64, 64, 48), 2 };
		case RSE::ENV_ATMOSPHERE_QUALITY_ULTRA:
			return { Size2i(384, 216), 48, Vector3i(96, 96, 64), 3 };
		default:
			return { Size2i(192, 108), 20, Vector3i(48, 48, 32), 2 };
	}
}

/* The camera's view of the sun, on the CPU */

Vector3 AtmosphereSunAttenuation::transmittance(const Vector3 &p_direction_to_light, float p_angular_radius) const {
	const float r = camera_radius;
	const float mu = CLAMP(p_direction_to_light.y, -1.0f, 1.0f);

	float radius = p_angular_radius;
	if (sun_radius > 0.0f && p_direction_to_light.dot(sun_direction) > 0.99999f) {
		radius = sun_radius;
	}
	if (radius <= 0.0f) {
		radius = DEFAULT_SUN_ANGULAR_RADIUS;
	}

	// The planet's shadow: how much of the disc is above the true horizon. The horizon is an angle below the camera's
	// horizontal, and the disc is cut by a straight line there, so this is the area of a circular segment.
	const float horizon_mu = -Math::sqrt(MAX(0.0f, 1.0f - (bottom_radius * bottom_radius) / (r * r)));
	const float distance = Math::asin(mu) - Math::asin(horizon_mu); // The centre's angle above the horizon, radians.
	float lit = 0.0f;
	if (distance >= radius) {
		lit = 1.0f;
	} else if (distance <= -radius) {
		lit = 0.0f;
	} else {
		const float x = distance / radius;
		lit = 0.5f + (x * Math::sqrt(MAX(0.0f, 1.0f - x * x)) + Math::asin(x)) / Math::PI;
	}
	if (lit <= 0.0f) {
		return Vector3();
	}

	const float disc = r * r * (mu * mu - 1.0f) + top_radius * top_radius;
	const float t_top = -r * mu + Math::sqrt(MAX(0.0f, disc));
	const int steps = 64;
	const float dt = MAX(t_top, 0.0f) / float(steps);
	const float sin_theta = Math::sqrt(MAX(0.0f, 1.0f - mu * mu));

	Vector3 optical_depth;
	for (int i = 0; i < steps; i++) {
		const float t = (float(i) + 0.5f) * dt;
		// Position along the ray in the plane of the planet's center, the camera and the light.
		const float px = sin_theta * t;
		const float py = r + mu * t;
		const float height = MAX(Math::sqrt(px * px + py * py) - bottom_radius, 0.0f);

		const float density_rayleigh = Math::exp(rayleigh_exp_scale * height);
		const float density_mie = Math::exp(mie_exp_scale * height);
		const float density_ozone = CLAMP(height < 25.0f ? height / 15.0f - 2.0f / 3.0f : -height / 15.0f + 8.0f / 3.0f, 0.0f, 1.0f);
		for (int c = 0; c < 3; c++) {
			optical_depth[c] += (rayleigh_scattering[c] * density_rayleigh + mie_extinction[c] * density_mie + ozone_extinction[c] * density_ozone) * dt;
		}
	}
	return Vector3(Math::exp(-optical_depth.x), Math::exp(-optical_depth.y), Math::exp(-optical_depth.z)) * lit;
}

/* Render buffers */

void Atmosphere::RenderBuffersAtmosphere::free_textures() {
	RD *rd = RD::get_singleton();
	if (rd == nullptr) {
		return;
	}
	RID *rids[] = { &transmittance, &multiscatter, &sky_view, &aerial, &ubo, &sky_view_moon, &aerial_moon, &ubo_moon, &aerial_segment_scattering, &aerial_segment_transmittance };
	for (RID *rid : rids) {
		if (rid->is_valid()) {
			rd->free_rid(*rid);
			*rid = RID();
		}
	}
	luts_valid = false;
	sky_view_valid = false;
	aerial_valid = false;
	moon_valid = false;
	aerial_moon_valid = false;
	quality = UINT32_MAX;
}

void Atmosphere::RenderBuffersAtmosphere::free_data() {
	free_textures();
}

Atmosphere::RenderBuffersAtmosphere::~RenderBuffersAtmosphere() {
	free_textures();
}

void Atmosphere::RenderBuffersAtmosphere::ensure(uint32_t p_quality) {
	if (quality == p_quality && transmittance.is_valid()) {
		return;
	}
	free_textures();
	quality = p_quality;
	RD *rd = RD::get_singleton();
	const QualityLevel level = get_quality_level(p_quality);
	sky_view_size = level.sky_view_size;
	aerial_size = level.aerial_size;

	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
	tf.texture_type = RD::TEXTURE_TYPE_2D;

	tf.width = 256;
	tf.height = 64;
	transmittance = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(transmittance, "Atmosphere transmittance LUT");

	tf.width = 32;
	tf.height = 32;
	multiscatter = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(multiscatter, "Atmosphere multiple scattering LUT");

	tf.width = sky_view_size.x;
	tf.height = sky_view_size.y;
	sky_view = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(sky_view, "Atmosphere sky-view LUT");

	if (device_supported()) {
		tf.texture_type = RD::TEXTURE_TYPE_3D;
		tf.width = aerial_size.x;
		tf.height = aerial_size.y;
		tf.depth = aerial_size.z;
		aerial = rd->texture_create(tf, RD::TextureView());
		rd->set_resource_name(aerial, "Atmosphere aerial perspective volume");
	}

	ubo = rd->uniform_buffer_create(sizeof(UBO));
	rd->set_resource_name(ubo, "Atmosphere parameters");

	// Everything stale: a fresh quality starts from nothing.
	last_ubo = {};
	luts_valid = false;
	sky_view_valid = false;
	sky_revision++;
}

void Atmosphere::RenderBuffersAtmosphere::ensure_segments() {
	if (aerial_segment_scattering.is_valid()) {
		return;
	}
	RD *rd = RD::get_singleton();
	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
	tf.texture_type = RD::TEXTURE_TYPE_3D;
	tf.width = aerial_size.x;
	tf.height = aerial_size.y;
	tf.depth = aerial_size.z;
	aerial_segment_scattering = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(aerial_segment_scattering, "Atmosphere shafts: scattering of each slice");
	aerial_segment_transmittance = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(aerial_segment_transmittance, "Atmosphere shafts: transmittance of each slice");
}

void Atmosphere::RenderBuffersAtmosphere::ensure_moon() {
	if (sky_view_moon.is_valid()) {
		return;
	}
	RD *rd = RD::get_singleton();
	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
	tf.texture_type = RD::TEXTURE_TYPE_2D;
	tf.width = sky_view_size.x;
	tf.height = sky_view_size.y;
	sky_view_moon = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(sky_view_moon, "Atmosphere moon sky-view LUT");

	if (device_supported()) {
		tf.texture_type = RD::TEXTURE_TYPE_3D;
		tf.width = aerial_size.x;
		tf.height = aerial_size.y;
		tf.depth = aerial_size.z;
		aerial_moon = rd->texture_create(tf, RD::TextureView());
		rd->set_resource_name(aerial_moon, "Atmosphere moon aerial perspective volume");
	}

	ubo_moon = rd->uniform_buffer_create(sizeof(UBO));
	rd->set_resource_name(ubo_moon, "Atmosphere moon parameters");
	last_ubo_moon = {};
	moon_valid = false;
	aerial_moon_valid = false;
}

/* The pass */

Atmosphere::Atmosphere() {
	singleton = this;

	// Two groups: the sky's passes (every device that can run the atmosphere) and the aerial perspective's, which only
	// a device with a free scene texture slot ever creates. The second is off by default, so a web build neither
	// compiles nor bakes it: the baker marks its requirement unmet for that target. Both groups stay off until an
	// Environment uses the atmosphere (_ensure_passes()), so a game that never does holds none of these shader modules.
	Vector<ShaderRD::VariantDefine> modes;
	modes.push_back(ShaderRD::VariantDefine(GROUP_SKY, "\n#define MODE_TRANSMITTANCE\n", false));
	modes.push_back(ShaderRD::VariantDefine(GROUP_SKY, "\n#define MODE_MULTISCATTER\n", false));
	modes.push_back(ShaderRD::VariantDefine(GROUP_SKY, "\n#define MODE_SKYVIEW\n", false));
	modes.push_back(ShaderRD::VariantDefine(GROUP_AERIAL, "\n#define MODE_AERIAL\n", false));
	modes.push_back(ShaderRD::VariantDefine(GROUP_AERIAL, "\n#define MODE_AERIAL\n#define SHAFTS\n#define SEGMENTS\n", false));
	modes.push_back(ShaderRD::VariantDefine(GROUP_AERIAL, "\n#define MODE_AERIAL\n#define COMBINE\n", false));
	shader.initialize(modes, "\n#define MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS " + itos(RendererSceneRender::MAX_DIRECTIONAL_LIGHTS) + "\n");
	shader.set_group_bake_requirements(GROUP_AERIAL, ShaderRD::GROUP_BAKE_REQUIRES_ATMOSPHERE_AERIAL);
	aerial_supported = device_supported();
	shader_version = shader.version_create();
	// Sets the version up with its groups off, which enable_group() needs to find it in.
	shader.version_get_shader(shader_version, MODE_TRANSMITTANCE);

	linear_sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	point_sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
}

void Atmosphere::_ensure_passes() {
	if (passes_ready) {
		return;
	}
	passes_ready = true;
	shader.enable_group(GROUP_SKY);
	if (aerial_supported) {
		shader.enable_group(GROUP_AERIAL);
	}
	for (int i = 0; i < MODE_MAX; i++) {
		if (i >= MODE_AERIAL && !aerial_supported) {
			break;
		}
		pipelines[i] = RD::get_singleton()->compute_pipeline_create(shader.version_get_shader(shader_version, i));
	}
}

void Atmosphere::enable_on_demand_shaders() {
	_ensure_passes();
}

Atmosphere::~Atmosphere() {
	shader.version_free(shader_version);
	if (singleton == this) {
		singleton = nullptr;
	}
}

void Atmosphere::_fill_model(const RendererEnvironmentStorage::Atmosphere &p_settings, UBO &r_ubo, AtmosphereSunAttenuation &r_attenuation) const {
	const float bottom = p_settings.planet_radius * 0.001f;
	const float top = bottom + p_settings.atmosphere_height * 0.001f;

	const Color rayleigh = p_settings.rayleigh_scattering;
	const float rayleigh_density = p_settings.rayleigh_density * RAYLEIGH_SCATTERING_SCALE;
	const float rayleigh_rgb[3] = { rayleigh.r * rayleigh_density, rayleigh.g * rayleigh_density, rayleigh.b * rayleigh_density };
	const float mie_density = p_settings.mie_density;
	const float mie_rgb[3] = { p_settings.mie_color.r, p_settings.mie_color.g, p_settings.mie_color.b };
	const float ozone_rgb[3] = { p_settings.ozone_absorption.r, p_settings.ozone_absorption.g, p_settings.ozone_absorption.b };
	const float rayleigh_scale_height = p_settings.rayleigh_scale_height * 0.001f;
	const float mie_scale_height = p_settings.mie_scale_height * 0.001f;
	const Color ground = p_settings.ground_albedo.srgb_to_linear();

	for (int c = 0; c < 3; c++) {
		r_ubo.rayleigh_scattering[c] = rayleigh_rgb[c];
		r_ubo.mie_scattering[c] = MIE_SCATTERING * mie_density * mie_rgb[c];
		r_ubo.mie_extinction[c] = MIE_EXTINCTION * mie_density * mie_rgb[c];
		r_ubo.ozone_extinction[c] = OZONE_EXTINCTION_SCALE * ozone_rgb[c] * p_settings.ozone_density;
	}
	r_ubo.rayleigh_scattering[3] = -1.0f / rayleigh_scale_height;
	r_ubo.mie_scattering[3] = -1.0f / mie_scale_height;
	r_ubo.mie_extinction[3] = p_settings.mie_anisotropy;
	r_ubo.ozone_extinction[3] = bottom;
	r_ubo.ground_albedo[0] = ground.r;
	r_ubo.ground_albedo[1] = ground.g;
	r_ubo.ground_albedo[2] = ground.b;
	r_ubo.ground_albedo[3] = top;

	for (int c = 0; c < 3; c++) {
		r_attenuation.rayleigh_scattering[c] = rayleigh_rgb[c];
		r_attenuation.mie_extinction[c] = MIE_EXTINCTION * mie_density * mie_rgb[c];
		r_attenuation.ozone_extinction[c] = OZONE_EXTINCTION_SCALE * ozone_rgb[c] * p_settings.ozone_density;
	}
	r_attenuation.rayleigh_exp_scale = -1.0f / rayleigh_scale_height;
	r_attenuation.mie_exp_scale = -1.0f / mie_scale_height;
	r_attenuation.bottom_radius = bottom;
	r_attenuation.top_radius = top;
}

void Atmosphere::prepare(RenderDataRD *p_render_data) {
	p_render_data->atmosphere_sun = AtmosphereSunAttenuation();

	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_null()) {
		return;
	}

	RendererSceneRenderRD *scene = RendererSceneRenderRD::get_singleton();
	RendererEnvironmentStorage::Atmosphere settings;
	bool wanted = false;
	// Not for a stereo view or an orthogonal camera: the LUTs assume one perspective view. A reflection probe draws the
	// sky (so it does not see black space) but gets no aerial perspective.
	const bool is_probe = p_render_data->reflection_probe.is_valid();
	if (scene->is_environment(p_render_data->environment) && p_render_data->scene_data->view_count == 1 && !p_render_data->scene_data->cam_orthogonal) {
		settings = scene->environment_get_atmosphere(p_render_data->environment);
		wanted = settings.enabled;
	}

	Ref<RenderBuffersAtmosphere> data;
	if (rb->has_custom_data(RB_SCOPE_ATMOSPHERE)) {
		data = rb->get_custom_data(RB_SCOPE_ATMOSPHERE);
	}
	if (!wanted) {
		if (data.is_valid()) {
			rb->set_custom_data(RB_SCOPE_ATMOSPHERE, Ref<RenderBufferCustomDataRD>());
		}
		return;
	}
	_ensure_passes();
	if (data.is_null()) {
		data.instantiate();
		rb->set_custom_data(RB_SCOPE_ATMOSPHERE, data);
	}
	data->ensure(settings.quality);

	// The sun: the brightest directional light that shows in the sky. With the moon on, the second brightest is the moon.
	LightStorage *light_storage = LightStorage::get_singleton();
	struct SkyLight {
		Vector3 direction = Vector3(0, 1, 0);
		Color color = Color(0, 0, 0);
		float energy = 0.0f;
		float size = 0.0f; // Radians across.
		float score = 0.0f;
		uint32_t buffer_index = 0;
		bool shadow = false;
	};
	SkyLight sun_light;
	SkyLight moon_light;
	// The overcast's time of day when no light has any energy: the first one that shows in the sky (45 degrees up with none).
	Vector3 day_direction = Vector3(0, 0.7071, 0.7071);
	bool day_direction_found = false;
	const float exposure = p_render_data->camera_attributes.is_valid() ? RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes) : 1.0f;
	if (p_render_data->lights) {
		const PagedArray<RID> &lights = *p_render_data->lights;
		uint32_t directional_index = 0; // The light's slot in the directional light buffer, which skips the sky only lights.
		for (int i = 0; i < (int)lights.size(); i++) {
			if (!light_storage->owns_light_instance(lights[i])) {
				continue;
			}
			RID base = light_storage->light_instance_get_base_light(lights[i]);
			ERR_CONTINUE(base.is_null());
			if (light_storage->light_get_type(base) != RSE::LIGHT_DIRECTIONAL) {
				continue;
			}
			const RSE::LightDirectionalSkyMode sky_mode = light_storage->light_directional_get_sky_mode(base);
			const uint32_t buffer_index = directional_index;
			if (sky_mode != RSE::LIGHT_DIRECTIONAL_SKY_MODE_SKY_ONLY) {
				directional_index++;
			}
			if (sky_mode == RSE::LIGHT_DIRECTIONAL_SKY_MODE_LIGHT_ONLY || light_storage->light_is_negative(base)) {
				continue;
			}
			if (!day_direction_found) {
				day_direction = light_storage->light_instance_get_base_transform(lights[i]).basis.xform(Vector3(0, 0, 1)).normalized();
				day_direction_found = true;
			}
			float energy = light_storage->light_get_param(base, RSE::LIGHT_PARAM_ENERGY);
			// Energies as the light buffers upload them: pi unless the project uses physical light units.
			energy *= scene->is_using_physical_light_units() ? light_storage->light_get_param(base, RSE::LIGHT_PARAM_INTENSITY) : Math::PI;
			Color color = light_storage->light_get_color(base).srgb_to_linear();
			const float score = energy * MAX(color.r, MAX(color.g, color.b));
			if (score <= 0.0f) {
				continue;
			}
			SkyLight candidate;
			candidate.score = score;
			candidate.energy = energy * exposure;
			candidate.color = color;
			candidate.size = Math::deg_to_rad(light_storage->light_get_param(base, RSE::LIGHT_PARAM_SIZE));
			candidate.direction = light_storage->light_instance_get_base_transform(lights[i]).basis.xform(Vector3(0, 0, 1)).normalized();
			candidate.buffer_index = buffer_index;
			candidate.shadow = light_storage->light_has_shadow(base) && sky_mode != RSE::LIGHT_DIRECTIONAL_SKY_MODE_SKY_ONLY;
			if (score > sun_light.score) {
				moon_light = sun_light;
				sun_light = candidate;
			} else if (score > moon_light.score) {
				moon_light = candidate;
			}
		}
	}
	const Vector3 sun_direction = sun_light.direction;
	const Color sun_color = sun_light.color;
	const float sun_energy = sun_light.energy;
	const float sun_size = sun_light.size;

	// The camera: a flat patch of the world above a round planet, whose up is +Y.
	const Transform3D &cam = p_render_data->scene_data->cam_transform;
	const float bottom = settings.planet_radius * 0.001f;
	const float top = bottom + settings.atmosphere_height * 0.001f;
	const float altitude = MAX((cam.origin.y + settings.ground_altitude) * 0.001f, 0.0002f);
	const float camera_radius = MIN(bottom + altitude, top - 0.001f);

	UBO &ubo = data->frame_ubo;
	memset(&ubo, 0, sizeof(UBO));
	AtmosphereSunAttenuation attenuation;
	_fill_model(settings, ubo, attenuation);
	attenuation.camera_radius = camera_radius;
	attenuation.active = true;

	// The light's angular size, the Environment's if it sets one, or the real sun's (0.53 degrees across) when neither does.
	const float sun_radius = settings.sun_angular_size > 0.0f ? Math::deg_to_rad(settings.sun_angular_size) * 0.5f : (sun_size > 0.0f ? sun_size * 0.5f : DEFAULT_SUN_ANGULAR_RADIUS);
	attenuation.sun_direction = sun_direction;
	attenuation.sun_radius = settings.sun_angular_size > 0.0f ? sun_radius : 0.0f;

	ubo.sun[0] = sun_direction.x;
	ubo.sun[1] = sun_direction.y;
	ubo.sun[2] = sun_direction.z;
	ubo.sun[3] = camera_radius;

	const Basis &basis = cam.basis;
	const Vector3 right = basis.get_column(0);
	const Vector3 up = basis.get_column(1);
	const Vector3 back = basis.get_column(2);
	// Where the scene shaders cannot read the volume (a web build), there is none to make: the sky still draws.
	const bool aerial = aerial_supported && !is_probe && settings.aerial_perspective > 0.0f && settings.aerial_distance_scale > 0.0f;
	const float aerial_length = AERIAL_LENGTH_KM * 1000.0f / MAX(settings.aerial_distance_scale, 0.001f);
	for (int c = 0; c < 3; c++) {
		ubo.cam_right[c] = right[c];
		ubo.cam_up[c] = up[c];
		ubo.cam_back[c] = back[c];
	}
	ubo.cam_right[3] = 0.001f * settings.aerial_distance_scale;
	ubo.cam_up[3] = aerial_length;
	ubo.cam_back[3] = AERIAL_DEPTH_EXPONENT;

	const QualityLevel level = get_quality_level(settings.quality);
	ubo.steps[0] = level.sky_view_steps;
	ubo.steps[1] = level.aerial_steps_per_slice;
	ubo.steps[2] = sun_radius;
	// Shadowed light shafts need a sun that casts shadows and a volume to put them in.
	const bool shafts = aerial && settings.shafts > 0.0f && sun_light.shadow;
	ubo.steps[3] = shafts ? settings.shafts : 0.0f;
	ubo.extra[0] = float(sun_light.buffer_index);

	Projection correction;
	correction.set_depth_correction(p_render_data->scene_data->flip_y, true);
	const Projection view_inv_projection = (correction * p_render_data->scene_data->view_projection[0]).inverse();
	MaterialStorage::store_camera(view_inv_projection, ubo.view_inv_projection);

	data->active = true;
	data->aerial_active = aerial;
	data->shafts_active = shafts;
	data->shafts_light_index = sun_light.buffer_index;
	data->bottom_radius = bottom;
	data->camera_radius = camera_radius;
	data->intensity = settings.intensity;
	data->sun_direction[0] = sun_direction.x;
	data->sun_direction[1] = sun_direction.y;
	data->sun_direction[2] = sun_direction.z;
	data->sun_angular_radius = sun_radius;
	data->sun_limb_darkening = settings.sun_limb_darkening;
	data->sun_corona = settings.sun_corona;
	data->sun_corona_size = settings.sun_corona_size;
	data->top_radius = top;
	data->sun_illumination[0] = sun_color.r * sun_energy;
	data->sun_illumination[1] = sun_color.g * sun_energy;
	data->sun_illumination[2] = sun_color.b * sun_energy;
	for (int c = 0; c < 3; c++) {
		data->sun_disc_radiance[c] = data->sun_illumination[c] * settings.sun_disc_intensity;
	}
	data->aerial_inv_length = 1.0f / aerial_length;
	data->aerial_depth_exponent = AERIAL_DEPTH_EXPONENT;
	data->aerial_strength = aerial ? settings.aerial_perspective : 0.0f;
	data->aerial_color[0] = settings.aerial_color.r;
	data->aerial_color[1] = settings.aerial_color.g;
	data->aerial_color[2] = settings.aerial_color.b;
	data->aerial_color[3] = settings.aerial_color_mix;
	data->affects_sky = settings.affects_sky;

	// The overcast: a CIE overcast sky lit by the day, whatever the sun's energy. Its brightness is set against a sun of
	// energy 1 (100,000 lux with physical light units).
	{
		const float height = sun_light.score > 0.0f ? sun_direction.y : day_direction.y;
		const float day = float(Math::smoothstep(-0.12, 0.1, double(height))) * (0.3f + 0.7f * Math::sqrt(MAX(height, 0.0f)));
		const float reference = (scene->is_using_physical_light_units() ? 100000.0f : float(Math::PI)) * exposure;
		const float zenith = 0.125f * reference * day * settings.overcast_brightness * settings.intensity;
		const float tint[3] = { 0.95f, 0.99f, 1.07f };
		const Color albedo = settings.ground_albedo.srgb_to_linear();
		for (int c = 0; c < 3; c++) {
			data->overcast[c] = zenith * tint[c];
			// The dome's light on flat ground (7 / 9 of a uniform one's), reflected.
			data->overcast_ground[c] = data->overcast[c] * albedo[c] * (7.0f / 9.0f);
		}
		data->overcast[3] = settings.overcast;
	}

	// The moon: the second brightest light, with its own look-up textures, shown as a disc whose phase follows the sun.
	data->moon_active = settings.moon_enabled && moon_light.score > 0.0f;
	data->moon_disc_intensity = settings.moon_disc_intensity;
	data->stars_intensity = settings.stars_intensity;
	data->milky_way_intensity = settings.milky_way_intensity;
	for (int row = 0; row < 3; row++) {
		for (int col = 0; col < 3; col++) {
			data->stars_basis[row][col] = settings.stars_rotation.rows[row][col];
		}
	}
	if (data->moon_active) {
		data->ensure_moon();
		UBO &moon_ubo = data->frame_ubo_moon;
		moon_ubo = ubo;
		moon_ubo.sun[0] = moon_light.direction.x;
		moon_ubo.sun[1] = moon_light.direction.y;
		moon_ubo.sun[2] = moon_light.direction.z;
		data->moon_angular_radius = moon_light.size > 0.0f ? moon_light.size * 0.5f : DEFAULT_SUN_ANGULAR_RADIUS;
		moon_ubo.steps[2] = data->moon_angular_radius;
		moon_ubo.steps[3] = 0.0f;
		for (int c = 0; c < 3; c++) {
			data->moon_direction[c] = moon_light.direction[c];
		}
		data->moon_illumination[0] = moon_light.color.r * moon_light.energy;
		data->moon_illumination[1] = moon_light.color.g * moon_light.energy;
		data->moon_illumination[2] = moon_light.color.b * moon_light.energy;
	}

	p_render_data->atmosphere_sun = attenuation;
}

void Atmosphere::_dispatch_pass(Mode p_mode, RID p_ubo, RID p_dest, const Vector3i &p_size, RID p_transmittance, RID p_multiscatter, RID p_light_buffer, RID p_shadow_atlas, RID p_extra_a, RID p_extra_b) {
	RD *rd = RD::get_singleton();
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	RID shader_rid = shader.version_get_shader(shader_version, p_mode);

	RD::Uniform u_ubo(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, p_ubo);
	RD::Uniform u_dest(RD::UNIFORM_TYPE_IMAGE, 0, p_dest);

	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, pipelines[p_mode]);
	rd->compute_list_bind_uniform_set(compute_list, cache->get_cache(shader_rid, 0, u_ubo), 0);
	if (p_mode == MODE_AERIAL_SEGMENTS) {
		RD::Uniform u_transmittance_out(RD::UNIFORM_TYPE_IMAGE, 1, p_extra_a);
		rd->compute_list_bind_uniform_set(compute_list, cache->get_cache(shader_rid, 1, u_dest, u_transmittance_out), 1);
	} else if (p_mode == MODE_AERIAL_COMBINE) {
		RD::Uniform u_scattering_in(RD::UNIFORM_TYPE_IMAGE, 1, p_extra_a);
		RD::Uniform u_transmittance_in(RD::UNIFORM_TYPE_IMAGE, 2, p_extra_b);
		rd->compute_list_bind_uniform_set(compute_list, cache->get_cache(shader_rid, 1, u_dest, u_scattering_in, u_transmittance_in), 1);
	} else {
		rd->compute_list_bind_uniform_set(compute_list, cache->get_cache(shader_rid, 1, u_dest), 1);
	}
	if (p_transmittance.is_valid()) {
		RD::Uniform u_transmittance(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, { linear_sampler, p_transmittance });
		if (p_multiscatter.is_valid()) {
			RD::Uniform u_multiscatter(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, { linear_sampler, p_multiscatter });
			rd->compute_list_bind_uniform_set(compute_list, cache->get_cache(shader_rid, 2, u_transmittance, u_multiscatter), 2);
		} else {
			rd->compute_list_bind_uniform_set(compute_list, cache->get_cache(shader_rid, 2, u_transmittance), 2);
		}
	}
	if (p_mode == MODE_AERIAL_SEGMENTS) {
		RD::Uniform u_lights(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, p_light_buffer);
		RD::Uniform u_atlas(RD::UNIFORM_TYPE_TEXTURE, 1, p_shadow_atlas);
		RD::Uniform u_sampler(RD::UNIFORM_TYPE_SAMPLER, 2, point_sampler);
		rd->compute_list_bind_uniform_set(compute_list, cache->get_cache(shader_rid, 3, u_lights, u_atlas, u_sampler), 3);
	}
	rd->compute_list_dispatch(compute_list, (p_size.x + 7) / 8, (p_size.y + 7) / 8, p_mode == MODE_AERIAL_SEGMENTS ? p_size.z : 1);
	rd->compute_list_end();
}

void Atmosphere::dispatch(RenderDataRD *p_render_data) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_null() || !rb->has_custom_data(RB_SCOPE_ATMOSPHERE)) {
		return;
	}
	Ref<RenderBuffersAtmosphere> data = rb->get_custom_data(RB_SCOPE_ATMOSPHERE);
	if (data.is_null() || !data->active) {
		return;
	}
	RD *rd = RD::get_singleton();
	RENDER_TIMESTAMP("Atmosphere");
	RD::get_singleton()->draw_command_begin_label("Atmosphere");

	const UBO &frame = data->frame_ubo;
	UBO &last = data->last_ubo;

	// The LUTs that do not depend on the sun: the medium and the planet.
	const size_t model_size = sizeof(float) * 4 * 5;
	const bool model_changed = !data->luts_valid || memcmp(&frame, &last, model_size) != 0;
	const bool sun_changed = memcmp(frame.sun, last.sun, sizeof(float) * 4) != 0 || frame.steps[0] != last.steps[0] || frame.steps[2] != last.steps[2];
	const bool view_changed = memcmp(&frame, &last, sizeof(UBO)) != 0;

	if (view_changed) {
		rd->buffer_update(data->ubo, 0, sizeof(UBO), &frame);
	}

	// A measuring aid: GODOT_ATMOSPHERE_BENCH_REPEAT=N runs the sky-view and aerial perspective passes N times a frame,
	// so their GPU cost is (frame time with N - frame time with 1) / (N - 1) however small the scene is.
	static const int bench_repeat = OS::get_singleton()->get_environment("GODOT_ATMOSPHERE_BENCH_REPEAT").to_int();
	for (int repeat = 1; repeat < bench_repeat; repeat++) {
		_dispatch_pass(MODE_SKY_VIEW, data->ubo, data->sky_view, Vector3i(data->sky_view_size.x, data->sky_view_size.y, 1), data->transmittance, data->multiscatter);
		if (data->aerial_active) {
			_dispatch_pass(MODE_AERIAL, data->ubo, data->aerial, data->aerial_size, data->transmittance, data->multiscatter);
		}
	}

	if (model_changed) {
		_dispatch_pass(MODE_TRANSMITTANCE, data->ubo, data->transmittance, Vector3i(256, 64, 1), RID(), RID());
		_dispatch_pass(MODE_MULTISCATTER, data->ubo, data->multiscatter, Vector3i(32, 32, 1), data->transmittance, RID());
		data->luts_valid = true;
	}

	if (model_changed || sun_changed || !data->sky_view_valid) {
		_dispatch_pass(MODE_SKY_VIEW, data->ubo, data->sky_view, Vector3i(data->sky_view_size.x, data->sky_view_size.y, 1), data->transmittance, data->multiscatter);
		data->sky_view_valid = true;

		// The radiance map is drawn from the sky-view LUT, which is costly: ask for a redraw only for a move the eye can see.
		const Vector3 sun(frame.sun[0], frame.sun[1], frame.sun[2]);
		if (model_changed || data->radiance_sun_direction.dot(sun) < 0.99995f || Math::abs(data->radiance_camera_radius - frame.sun[3]) > 0.05f) {
			data->radiance_sun_direction = sun;
			data->radiance_camera_radius = frame.sun[3];
			data->sky_revision++;
		}
	}

	// The overcast is drawn straight into the sky shader, so the radiance map wants a redraw when it changes.
	{
		bool changed = Math::abs(data->overcast[3] - data->radiance_overcast[3]) > 0.002f;
		if (data->overcast[3] > 0.0f) {
			for (int c = 0; c < 3; c++) {
				changed = changed || Math::abs(data->overcast[c] - data->radiance_overcast[c]) > 0.01f * MAX(data->radiance_overcast[c], 1e-6f);
			}
		}
		if (changed) {
			memcpy(data->radiance_overcast, data->overcast, sizeof(data->overcast));
			data->sky_revision++;
		}
	}

	// With shafts the volume is drawn by dispatch_shafts(), once the sun's shadows exist.
	if (data->aerial_active && !data->shafts_active && (view_changed || !data->aerial_valid)) {
		_dispatch_pass(MODE_AERIAL, data->ubo, data->aerial, data->aerial_size, data->transmittance, data->multiscatter);
		data->aerial_valid = true;
	}

	if (data->moon_active) {
		// The moon's own sky-view and aerial perspective textures: the same passes with the moon where the sun was.
		const UBO &moon_frame = data->frame_ubo_moon;
		const bool moon_changed = !data->moon_valid || model_changed || (data->aerial_active && !data->aerial_moon_valid) || memcmp(&moon_frame, &data->last_ubo_moon, sizeof(UBO)) != 0;
		if (moon_changed) {
			rd->buffer_update(data->ubo_moon, 0, sizeof(UBO), &moon_frame);
			_dispatch_pass(MODE_SKY_VIEW, data->ubo_moon, data->sky_view_moon, Vector3i(data->sky_view_size.x, data->sky_view_size.y, 1), data->transmittance, data->multiscatter);
			if (data->aerial_active) {
				_dispatch_pass(MODE_AERIAL, data->ubo_moon, data->aerial_moon, data->aerial_size, data->transmittance, data->multiscatter);
				data->aerial_moon_valid = true;
			}
			data->last_ubo_moon = moon_frame;
			data->moon_valid = true;
		}
	}

	last = frame;
	rd->draw_command_end_label();
	RENDER_TIMESTAMP("Atmosphere done");
}

void Atmosphere::dispatch_shafts(RenderDataRD *p_render_data, uint32_t p_directional_light_count) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_null() || !rb->has_custom_data(RB_SCOPE_ATMOSPHERE)) {
		return;
	}
	Ref<RenderBuffersAtmosphere> data = rb->get_custom_data(RB_SCOPE_ATMOSPHERE);
	if (data.is_null() || !data->active || !data->aerial_active || !data->shafts_active) {
		return;
	}
	LightStorage *light_storage = LightStorage::get_singleton();
	RD *rd = RD::get_singleton();
	RENDER_TIMESTAMP("Atmosphere shafts");
	rd->draw_command_begin_label("Atmosphere shafts");

	const RID atlas = light_storage->directional_shadow_get_texture();
	const bool have_shadows = atlas.is_valid() && data->shafts_light_index < p_directional_light_count && light_storage->has_directional_shadows(p_directional_light_count);
	// The uniform buffer was updated by dispatch(); the shadows move with the camera and the casters, so this runs every frame.
	if (have_shadows) {
		// Two passes: every slice of every column marched on its own thread, then laid end to end. One thread marching a
		// whole column was a chain of 6 x 32 dependent shadow map reads on 2,304 threads, and the pass cost a millisecond.
		data->ensure_segments();
		_dispatch_pass(MODE_AERIAL_SEGMENTS, data->ubo, data->aerial_segment_scattering, data->aerial_size, data->transmittance, data->multiscatter, light_storage->get_directional_light_buffer(), atlas, data->aerial_segment_transmittance);
		_dispatch_pass(MODE_AERIAL_COMBINE, data->ubo, data->aerial, data->aerial_size, data->transmittance, data->multiscatter, RID(), RID(), data->aerial_segment_scattering, data->aerial_segment_transmittance);
	} else {
		_dispatch_pass(MODE_AERIAL, data->ubo, data->aerial, data->aerial_size, data->transmittance, data->multiscatter);
	}
	data->aerial_valid = true;
	rd->draw_command_end_label();
}
