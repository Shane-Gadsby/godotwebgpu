/**************************************************************************/
/*  volumetric_fog.cpp                                                    */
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

#include "volumetric_fog.h"

#ifdef GLES3_ENABLED

#include "drivers/gles3/rasterizer_scene_gles3.h"
#include "drivers/gles3/storage/material_storage.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"

using namespace GLES3;

// Binding points which the scene's and the sky's programs leave alone, so theirs stay bound.
static constexpr GLuint FOG_PARAMS_LOCATION = 19;
static constexpr GLuint FOG_OMNI_LOCATION = 20;
static constexpr GLuint FOG_SPOT_LOCATION = 21;
static constexpr GLuint FOG_DIRECTIONAL_LOCATION = 22;
static constexpr GLuint FOG_AREA_LOCATION = 23; // The last binding WebGL 2 promises.

// As in Forward+: the points of a cell that temporal reprojection visits.
static constexpr int TEMPORAL_FRAMES = 16;
static const float halton_map[TEMPORAL_FRAMES][3] = {
	{ 0.5, 0.33333333, 0.2 },
	{ 0.25, 0.66666667, 0.4 },
	{ 0.75, 0.11111111, 0.6 },
	{ 0.125, 0.44444444, 0.8 },
	{ 0.625, 0.77777778, 0.04 },
	{ 0.375, 0.22222222, 0.24 },
	{ 0.875, 0.55555556, 0.44 },
	{ 0.0625, 0.88888889, 0.64 },
	{ 0.5625, 0.03703704, 0.84 },
	{ 0.3125, 0.37037037, 0.08 },
	{ 0.8125, 0.7037037, 0.28 },
	{ 0.1875, 0.14814815, 0.48 },
	{ 0.6875, 0.48148148, 0.68 },
	{ 0.4375, 0.81481481, 0.88 },
	{ 0.9375, 0.25925926, 0.12 },
	{ 0.03125, 0.59259259, 0.32 },
};

/* BUFFERS */

void VolumetricFogBuffers::configure(const Vector3i &p_grid) {
	if (grid == p_grid) {
		return;
	}
	for (int i = 0; i < TEXTURE_MAX; i++) {
		release(Texture(i));
	}
	grid = p_grid;
	columns = VolumetricFog::get_columns(grid.z);
	atlas_size = Size2i(grid.x * columns, grid.y * Math::division_round_up(grid.z, columns));
	has_history = false;
}

bool VolumetricFogBuffers::ensure(Texture p_texture) {
	if (textures[p_texture] != 0) {
		return true;
	}
	if (p_texture == TEXTURE_VOLUME_SCATTERING && !ensure(TEXTURE_VOLUME_EMISSION)) {
		return false;
	}
	glActiveTexture(GL_TEXTURE0);
	glGenTextures(1, &textures[p_texture]);
	glBindTexture(GL_TEXTURE_2D, textures[p_texture]);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, atlas_size.x, atlas_size.y, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
	Utilities::get_singleton()->texture_allocated_data(textures[p_texture], atlas_size.x * atlas_size.y * 8, "Volumetric fog");

	glGenFramebuffers(1, &framebuffers[p_texture]);
	glBindFramebuffer(GL_FRAMEBUFFER, framebuffers[p_texture]);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[p_texture], 0);
	if (p_texture == TEXTURE_VOLUME_SCATTERING) {
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, textures[TEXTURE_VOLUME_EMISSION], 0);
		const GLenum buffers[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
		glDrawBuffers(2, buffers);
	}
	GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	glBindTexture(GL_TEXTURE_2D, 0);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		WARN_PRINT_ONCE(vformat("Could not create the volumetric fog buffers, status: %s", TextureStorage::get_singleton()->get_framebuffer_error(status)));
		release(p_texture);
		return false;
	}
	return true;
}

void VolumetricFogBuffers::release(Texture p_texture) {
	if (framebuffers[p_texture] != 0) {
		glDeleteFramebuffers(1, &framebuffers[p_texture]);
		framebuffers[p_texture] = 0;
	}
	if (textures[p_texture] != 0) {
		Utilities::get_singleton()->texture_free_data(textures[p_texture]);
		textures[p_texture] = 0;
	}
}

VolumetricFogBuffers::~VolumetricFogBuffers() {
	for (int i = 0; i < TEXTURE_MAX; i++) {
		release(Texture(i));
	}
}

/* EFFECT */

VolumetricFog::VolumetricFog() {
	String defines;
	defines += "#define MAX_LIGHT_DATA_STRUCTS " + itos(Config::get_singleton()->max_renderable_lights) + "\n";
	if (Config::get_singleton()->radiance.encoded) {
		defines += "\n#define RADIANCE_ENCODED\n";
	}
	shader.initialize(defines);
	shader_version = shader.version_create();

	glGenBuffers(1, &screen_triangle);
	glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);
	const float qv[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
	glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6, qv, GL_STATIC_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	glGenVertexArrays(1, &screen_triangle_array);
	glBindVertexArray(screen_triangle_array);
	glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);
	glVertexAttribPointer(RSE::ARRAY_VERTEX, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
	glEnableVertexAttribArray(RSE::ARRAY_VERTEX);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	const struct {
		GLuint *buffer;
		uint32_t size;
	} uniform_buffers[] = {
		{ &params_buffer, sizeof(ParamsUBO) },
		{ &omni_buffer, sizeof(Light) * MAX_LIGHTS },
		{ &spot_buffer, sizeof(Light) * MAX_LIGHTS },
		{ &directional_buffer, sizeof(DirectionalLight) * MAX_DIRECTIONAL_LIGHTS },
		{ &area_buffer, sizeof(AreaLight) * MAX_LIGHTS },
	};
	for (const auto &ub : uniform_buffers) {
		glGenBuffers(1, ub.buffer);
		glBindBuffer(GL_UNIFORM_BUFFER, *ub.buffer);
		Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, *ub.buffer, ub.size, nullptr, GL_DYNAMIC_DRAW, "Volumetric fog UBO");
	}
	glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

VolumetricFog::~VolumetricFog() {
	glDeleteBuffers(1, &screen_triangle);
	glDeleteVertexArrays(1, &screen_triangle_array);
	Utilities::get_singleton()->buffer_free_data(params_buffer);
	Utilities::get_singleton()->buffer_free_data(omni_buffer);
	Utilities::get_singleton()->buffer_free_data(spot_buffer);
	Utilities::get_singleton()->buffer_free_data(directional_buffer);
	Utilities::get_singleton()->buffer_free_data(area_buffer);
	shader.version_free(shader_version);
}

void VolumetricFog::get_frustum(const Projection &p_projection, float p_length, Vector2 &r_near, Vector2 &r_far, Vector2 &r_near_center, Vector2 &r_far_center) {
	const Vector2 near_size = p_projection.get_viewport_half_extents();
	const Vector2 far_size = p_projection.get_far_plane_half_extents();
	const float z_near = p_projection.get_z_near();
	const float z_far = p_projection.get_z_far();
	r_far = near_size.lerp(far_size, (p_length - z_near) / (z_far - z_near));
	r_near = p_projection.is_orthogonal() ? r_far : near_size.maxf(0.001);

	// The view space x and y that the projection puts in the middle of the screen, at a distance ahead.
	auto center = [&p_projection](float p_distance) {
		return Vector2(
				(p_projection.columns[2][0] * p_distance - p_projection.columns[3][0]) / p_projection.columns[0][0],
				(p_projection.columns[2][1] * p_distance - p_projection.columns[3][1]) / p_projection.columns[1][1]);
	};
	r_far_center = center(p_length);
	r_near_center = p_projection.is_orthogonal() ? r_far_center : center(z_near);
}

void VolumetricFog::_draw_screen_triangle() {
	glBindVertexArray(screen_triangle_array);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glBindVertexArray(0);
}

void VolumetricFog::_draw_volumes(const Parameters &p_params, VolumetricFogBuffers &p_buffers, const Vector2 &p_near, const Vector2 &p_far, const Vector2 &p_near_center, const Vector2 &p_far_center) {
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	FogVolumeShaderGLES3 &volume_shader = material_storage->shaders.fog_volume_shader;

	glBindFramebuffer(GL_FRAMEBUFFER, p_buffers.framebuffers[VolumetricFogBuffers::TEXTURE_VOLUME_SCATTERING]);
	const float zero[4] = { 0.0, 0.0, 0.0, 0.0 };
	glClearBufferfv(GL_COLOR, 0, zero);
	glClearBufferfv(GL_COLOR, 1, zero);
	glEnable(GL_BLEND);
	glBlendEquation(GL_FUNC_ADD);
	glBlendFunc(GL_ONE, GL_ONE);

	glActiveTexture(GL_TEXTURE0 + Config::get_singleton()->renderer_texture_unit_end - 1);
	glBindTexture(GL_TEXTURE_2D, material_storage->global_shader_parameters_get_texture());

	const Transform3D view_from_world = p_params.cam_transform.affine_inverse();
	const Vector3 grid = p_params.grid;

	glBindVertexArray(screen_triangle_array);
	for (uint32_t i = 0; i < p_params.volume_count; i++) {
		const Volume &volume = p_params.volumes[i];
		if (!volume.material || !volume.material->shader_data->valid) {
			continue;
		}

		// The cells the volume's bounds can reach.
		Vector3 cell_min;
		Vector3 cell_max = grid;
		if (volume.shape != RSE::FOG_VOLUME_SHAPE_WORLD) {
			const Vector3 extents = volume.size / 2;
			float depth_min = Math::INF;
			float depth_max = -Math::INF;
			Vector2 xy_min(Math::INF, Math::INF);
			Vector2 xy_max(-Math::INF, -Math::INF);
			bool crosses_camera = false;
			for (int j = 0; j < 8; j++) {
				const Vector3 corner(j & 1 ? extents.x : -extents.x, j & 2 ? extents.y : -extents.y, j & 4 ? extents.z : -extents.z);
				const Vector3 view = view_from_world.xform(volume.transform.xform(corner));
				const float z = -view.z / p_params.length;
				depth_min = MIN(depth_min, z);
				depth_max = MAX(depth_max, z);
				if (-view.z <= p_params.cam_projection.get_z_near()) {
					crosses_camera = true;
					continue;
				}
				const Vector2 extent = p_near.lerp(p_far, z);
				const Vector2 uv = (Vector2(view.x, view.y) - p_near_center.lerp(p_far_center, z)) / extent * 0.5 + Vector2(0.5, 0.5);
				xy_min = xy_min.min(uv);
				xy_max = xy_max.max(uv);
			}
			if (depth_max <= 0.0 || depth_min >= 1.0) {
				continue;
			}
			const float spread = 1.0 / p_params.detail_spread;
			cell_min.z = MAX(0.0f, Math::floor(Math::pow(MAX(depth_min, 0.0f), spread) * grid.z) - 1.0f);
			cell_max.z = MIN((float)grid.z, Math::ceil(Math::pow(MIN(depth_max, 1.0f), spread) * grid.z) + 1.0f);
			if (!crosses_camera) {
				cell_min.x = CLAMP(Math::floor(xy_min.x * grid.x) - 1.0f, 0.0f, (float)grid.x);
				cell_min.y = CLAMP(Math::floor(xy_min.y * grid.y) - 1.0f, 0.0f, (float)grid.y);
				cell_max.x = CLAMP(Math::ceil(xy_max.x * grid.x) + 1.0f, 0.0f, (float)grid.x);
				cell_max.y = CLAMP(Math::ceil(xy_max.y * grid.y) + 1.0f, 0.0f, (float)grid.y);
			}
		}
		if (cell_max.x <= cell_min.x || cell_max.y <= cell_min.y || cell_max.z <= cell_min.z) {
			continue;
		}

		const RID version = volume.material->shader_data->version;
		if (!volume_shader.version_bind_shader(version, FogVolumeShaderGLES3::MODE_DEFAULT)) {
			continue;
		}
		volume.material->bind_uniforms();
#define SET_VOLUME_UNIFORM(m_uniform, m_value) volume_shader.version_set_uniform(FogVolumeShaderGLES3::m_uniform, m_value, version, FogVolumeShaderGLES3::MODE_DEFAULT)
		SET_VOLUME_UNIFORM(FROXEL_MIN, cell_min);
		SET_VOLUME_UNIFORM(FROXEL_MAX, cell_max);
		SET_VOLUME_UNIFORM(VOLUME_FROM_WORLD, volume.transform.affine_inverse());
		SET_VOLUME_UNIFORM(VOLUME_POSITION, volume.transform.origin);
		SET_VOLUME_UNIFORM(VOLUME_SIZE, volume.size);
		SET_VOLUME_UNIFORM(VOLUME_SHAPE, int32_t(volume.shape));
		SET_VOLUME_UNIFORM(SCENE_TIME, p_params.time);
		SET_VOLUME_UNIFORM(SOURCE_COLOR_MASK, volume.material->source_color_mask);
#undef SET_VOLUME_UNIFORM
		glDrawArraysInstanced(GL_TRIANGLES, 0, 6, int(cell_max.z - cell_min.z));
	}
	glBindVertexArray(0);
	glDisable(GL_BLEND);
}

GLuint VolumetricFog::process(const Parameters &p_params, Ref<VolumetricFogBuffers> &r_buffers) {
	ERR_FAIL_COND_V(p_params.grid.x <= 0 || p_params.grid.y <= 0 || p_params.grid.z <= 0, 0);

	if (r_buffers.is_null()) {
		r_buffers.instantiate();
	}
	VolumetricFogBuffers &buffers = **r_buffers;
	buffers.configure(p_params.grid);

	const bool temporal = p_params.temporal_reprojection;
	const bool history = temporal && buffers.has_history && p_params.frame - buffers.last_frame <= 1;
	const int current = 1 - buffers.current;
	const int previous = buffers.current;

	for (VolumetricFogBuffers::Texture texture : { VolumetricFogBuffers::TEXTURE_LIT_0, VolumetricFogBuffers::TEXTURE_LIT_1, VolumetricFogBuffers::TEXTURE_RESULT }) {
		if (!buffers.ensure(texture)) {
			return 0;
		}
	}
	if (p_params.filter) {
		if (!buffers.ensure(VolumetricFogBuffers::TEXTURE_FILTER_X) || !buffers.ensure(VolumetricFogBuffers::TEXTURE_FILTER_Y)) {
			return 0;
		}
	} else {
		buffers.release(VolumetricFogBuffers::TEXTURE_FILTER_X);
		buffers.release(VolumetricFogBuffers::TEXTURE_FILTER_Y);
	}
	const bool volumes = p_params.volume_count > 0 && buffers.ensure(VolumetricFogBuffers::TEXTURE_VOLUME_SCATTERING);
	if (p_params.volume_count == 0) {
		buffers.release(VolumetricFogBuffers::TEXTURE_VOLUME_SCATTERING);
		buffers.release(VolumetricFogBuffers::TEXTURE_VOLUME_EMISSION);
	}
	const bool shadowed = p_params.shadowed_count > 0 && buffers.ensure(VolumetricFogBuffers::TEXTURE_SHADOWED_LIGHTS);
	if (p_params.shadowed_count == 0) {
		buffers.release(VolumetricFogBuffers::TEXTURE_SHADOWED_LIGHTS);
	}

	Vector2 near_size;
	Vector2 far_size;
	Vector2 near_center;
	Vector2 far_center;
	get_frustum(p_params.cam_projection, p_params.length, near_size, far_size, near_center, far_center);

	ParamsUBO ubo = {};
	MaterialStorage::store_transform(history ? buffers.last_cam_transform.affine_inverse() * p_params.cam_transform : Transform3D(), ubo.to_prev_view);
	MaterialStorage::store_transform(p_params.cam_transform, ubo.cam_transform);
	MaterialStorage::store_transform(Transform3D(p_params.radiance_basis, Vector3()), ubo.radiance_basis);
	ubo.frustum[0] = near_size.x;
	ubo.frustum[1] = near_size.y;
	ubo.frustum[2] = far_size.x;
	ubo.frustum[3] = far_size.y;
	ubo.frustum_center[0] = near_center.x;
	ubo.frustum_center[1] = near_center.y;
	ubo.frustum_center[2] = far_center.x;
	ubo.frustum_center[3] = far_center.y;
	ubo.grid[0] = p_params.grid.x;
	ubo.grid[1] = p_params.grid.y;
	ubo.grid[2] = p_params.grid.z;
	ubo.grid[3] = buffers.columns;
	ubo.z[0] = p_params.length;
	ubo.z[1] = p_params.detail_spread;
	ubo.z[2] = p_params.temporal_amount;
	ubo.z[3] = p_params.anisotropy;
	for (int i = 0; i < 3; i++) {
		ubo.jitter[i] = halton_map[p_params.frame % TEMPORAL_FRAMES][i];
		ubo.base_emission_density[i] = p_params.emission[i];
		ubo.base_scattering_ambient[i] = p_params.albedo[i];
		ubo.ambient_color_sky[i] = p_params.ambient_color[i];
	}
	ubo.base_emission_density[3] = p_params.density;
	ubo.base_scattering_ambient[3] = p_params.ambient_inject;
	ubo.ambient_color_sky[3] = p_params.sky_contribution;
	ubo.light_counts[0] = p_params.omni_count;
	ubo.light_counts[1] = p_params.spot_count;
	ubo.light_counts[2] = p_params.directional_count;
	ubo.light_counts[3] = history ? 1 : 0;
	ubo.area_light_count[0] = p_params.area_count;

	auto upload = [](GLuint p_buffer, GLuint p_location, const void *p_data, uint32_t p_size) {
		glBindBufferBase(GL_UNIFORM_BUFFER, p_location, p_buffer);
		if (p_size) {
			glBufferSubData(GL_UNIFORM_BUFFER, 0, p_size, p_data);
		}
	};
	upload(params_buffer, FOG_PARAMS_LOCATION, &ubo, sizeof(ParamsUBO));
	upload(omni_buffer, FOG_OMNI_LOCATION, p_params.omni_lights, p_params.omni_total * sizeof(Light));
	upload(spot_buffer, FOG_SPOT_LOCATION, p_params.spot_lights, p_params.spot_total * sizeof(Light));
	upload(directional_buffer, FOG_DIRECTIONAL_LOCATION, p_params.directional_lights, p_params.directional_count * sizeof(DirectionalLight));
	upload(area_buffer, FOG_AREA_LOCATION, p_params.area_lights, p_params.area_count * sizeof(AreaLight));
	glBindBuffer(GL_UNIFORM_BUFFER, 0);

	glDisable(GL_BLEND);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_STENCIL_TEST);
	glDepthMask(GL_FALSE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glViewport(0, 0, buffers.atlas_size.x, buffers.atlas_size.y);

	auto bind = [](int p_unit, GLenum p_target, GLuint p_texture) {
		glActiveTexture(GL_TEXTURE0 + p_unit);
		glBindTexture(p_target, p_texture);
	};

	if (volumes) {
		_draw_volumes(p_params, buffers, near_size, far_size, near_center, far_center);
		bind(0, GL_TEXTURE_2D, buffers.textures[VolumetricFogBuffers::TEXTURE_VOLUME_SCATTERING]);
		bind(1, GL_TEXTURE_2D, buffers.textures[VolumetricFogBuffers::TEXTURE_VOLUME_EMISSION]);
	}
	const uint64_t volume_spec = volumes ? uint64_t(VolumetricFogShaderGLES3::USE_VOLUMES) : 0;

	if (shadowed) {
		glBindFramebuffer(GL_FRAMEBUFFER, buffers.framebuffers[VolumetricFogBuffers::TEXTURE_SHADOWED_LIGHTS]);
		const float zero[4] = { 0.0, 0.0, 0.0, 0.0 };
		glClearBufferfv(GL_COLOR, 0, zero);
		glEnable(GL_BLEND);
		glBlendEquation(GL_FUNC_ADD);
		glBlendFunc(GL_ONE, GL_ONE);
		for (uint32_t i = 0; i < p_params.shadowed_count; i++) {
			const ShadowedLight &light = p_params.shadowed_lights[i];
			const uint64_t spec = volume_spec | (light.omni ? uint64_t(VolumetricFogShaderGLES3::SHADOW_OMNI) : 0);
			if (!shader.version_bind_shader(shader_version, VolumetricFogShaderGLES3::MODE_SHADOWED_LIGHT, spec)) {
				continue;
			}
			shader.version_set_uniform(VolumetricFogShaderGLES3::LIGHT_INDEX, int32_t(light.index), shader_version, VolumetricFogShaderGLES3::MODE_SHADOWED_LIGHT, spec);
			shader.version_set_uniform(VolumetricFogShaderGLES3::SHADOW_INDEX, int32_t(light.shadow_index), shader_version, VolumetricFogShaderGLES3::MODE_SHADOWED_LIGHT, spec);
			bind(6, light.omni ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, light.texture);
			_draw_screen_triangle();
		}
		glDisable(GL_BLEND);
	}

	{
		uint64_t spec = volume_spec;
		spec |= shadowed ? uint64_t(VolumetricFogShaderGLES3::USE_SHADOW_ACCUM) : 0;
		spec |= p_params.directional_shadow != 0 ? uint64_t(VolumetricFogShaderGLES3::USE_DIRECTIONAL_SHADOW) : 0;
		const bool sky_ambient = p_params.ambient_inject > 0.0 && p_params.sky_contribution > 0.0 && p_params.radiance != 0;
		spec |= sky_ambient ? uint64_t(VolumetricFogShaderGLES3::USE_SKY_AMBIENT) : 0;
		spec |= p_params.area_count > 0 ? uint64_t(VolumetricFogShaderGLES3::USE_AREA_LIGHTS) : 0;

		glBindFramebuffer(GL_FRAMEBUFFER, buffers.framebuffers[current]);
		if (!shader.version_bind_shader(shader_version, VolumetricFogShaderGLES3::MODE_LIGHT, spec)) {
			return 0;
		}
		if (sky_ambient) {
			shader.version_set_uniform(VolumetricFogShaderGLES3::RADIANCE_MAX_LOD, p_params.radiance_max_lod, shader_version, VolumetricFogShaderGLES3::MODE_LIGHT, spec);
			bind(5, GL_TEXTURE_CUBE_MAP, p_params.radiance);
		}
		if (shadowed) {
			bind(2, GL_TEXTURE_2D, buffers.textures[VolumetricFogBuffers::TEXTURE_SHADOWED_LIGHTS]);
		}
		bind(3, GL_TEXTURE_2D, buffers.textures[previous]);
		if (p_params.directional_shadow != 0) {
			bind(4, GL_TEXTURE_2D, p_params.directional_shadow);
		}
		_draw_screen_triangle();
	}

	GLuint source = buffers.textures[current];
	if (p_params.filter) {
		if (!shader.version_bind_shader(shader_version, VolumetricFogShaderGLES3::MODE_FILTER)) {
			return 0;
		}
		for (int axis = 0; axis < 2; axis++) {
			const VolumetricFogBuffers::Texture target = axis == 0 ? VolumetricFogBuffers::TEXTURE_FILTER_X : VolumetricFogBuffers::TEXTURE_FILTER_Y;
			glBindFramebuffer(GL_FRAMEBUFFER, buffers.framebuffers[target]);
			shader.version_set_uniform(VolumetricFogShaderGLES3::FILTER_AXIS, int32_t(axis), shader_version, VolumetricFogShaderGLES3::MODE_FILTER);
			bind(7, GL_TEXTURE_2D, source);
			_draw_screen_triangle();
			source = buffers.textures[target];
		}
	}

	glBindFramebuffer(GL_FRAMEBUFFER, buffers.framebuffers[VolumetricFogBuffers::TEXTURE_RESULT]);
	if (!shader.version_bind_shader(shader_version, VolumetricFogShaderGLES3::MODE_INTEGRATE)) {
		return 0;
	}
	bind(7, GL_TEXTURE_2D, source);
	_draw_screen_triangle();

	// Nothing of the grid stays on a unit where a later pass could write it.
	for (int unit : { 0, 1, 2, 3, 7 }) {
		bind(unit, GL_TEXTURE_2D, 0);
	}
	glActiveTexture(GL_TEXTURE0);
	glBindFramebuffer(GL_FRAMEBUFFER, TextureStorage::system_fbo);
	ShaderGLES3::use_program(0);

	buffers.current = current;
	buffers.has_history = temporal;
	buffers.last_frame = p_params.frame;
	buffers.last_cam_transform = p_params.cam_transform;

	return buffers.textures[VolumetricFogBuffers::TEXTURE_RESULT];
}

#endif // GLES3_ENABLED
