/**************************************************************************/
/*  raytracing_effects.cpp                                                */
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

#include "raytracing_effects.h"

#include "core/os/os.h"
#include "servers/rendering/pipeline_compile_log.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

using namespace RendererRD;

#define RB_RT_NOISY SNAME("rt_noisy")
#define RB_RT_FINAL SNAME("rt_final")
#define RB_RT_HISTORY_0 SNAME("rt_history_0")
#define RB_RT_HISTORY_1 SNAME("rt_history_1")
#define RB_RT_HISTORY_DEPTH_0 SNAME("rt_history_depth_0")
#define RB_RT_HISTORY_DEPTH_1 SNAME("rt_history_depth_1")
#define RB_RT_SCRATCH_0 SNAME("rt_scratch_0")
#define RB_RT_SCRATCH_1 SNAME("rt_scratch_1")

const StringName &RaytracingEffects::context_shadows() {
	static const StringName name = "rb_rt_shadows";
	return name;
}

const StringName &RaytracingEffects::context_ao() {
	static const StringName name = "rb_rt_ao";
	return name;
}

const StringName &RaytracingEffects::context_reflections() {
	static const StringName name = "rb_rt_reflections";
	return name;
}

const StringName &RaytracingEffects::context_gi() {
	static const StringName name = "rb_rt_gi";
	return name;
}

// Debugging aid for frame cost work: GODOT_RT_SKIP=trace or denoise leaves that stage out (a comma separated list works).
static bool _skip_stage(const char *p_stage) {
	static String skip = OS::get_singleton()->get_environment("GODOT_RT_SKIP");
	return skip.split(",").has(String(p_stage));
}

static void _store_matrix(const Projection &p_mtx, float *p_array) {
	for (int i = 0; i < 4; i++) {
		for (int j = 0; j < 4; j++) {
			p_array[i * 4 + j] = p_mtx.columns[i][j];
		}
	}
}

RaytracingEffects::RaytracingEffects() {
	RD *rd = RD::get_singleton();
	MaterialStorage *material_storage = MaterialStorage::get_singleton();

	// Every variant sits in one group that carries the ray query bake requirement, so the WebGPU shader baker (and any
	// device without ray queries) never compiles them.
	{
		Vector<ShaderRD::VariantDefine> modes;
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_DIRECTIONAL\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_POSITIONAL\n", false));
		PipelineCompileLog::Scope log_scope("rt_shadows_shader");
		shadows_shader.initialize(modes);
		shadows_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
		shadows_shader.enable_group(0);
		shadows_shader_version = shadows_shader.version_create();
		for (int i = 0; i < SHADOW_MODE_MAX; i++) {
			shadows_pipelines[i] = rd->compute_pipeline_create(shadows_shader.version_get_shader(shadows_shader_version, i));
		}
	}

	{
		Vector<ShaderRD::VariantDefine> modes;
		modes.push_back(ShaderRD::VariantDefine(0, "\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define USE_RADIANCE_OCTMAP_ARRAY\n", false));
		PipelineCompileLog::Scope log_scope("rt_gi_shader");
		gi_shader.initialize(modes);
		gi_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
		gi_shader.enable_group(0);
		gi_shader_version = gi_shader.version_create();
		for (int i = 0; i < 2; i++) {
			gi_pipelines[i] = rd->compute_pipeline_create(gi_shader.version_get_shader(gi_shader_version, i));
		}
	}

	{
		Vector<ShaderRD::VariantDefine> modes;
		modes.push_back(ShaderRD::VariantDefine(0, "\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define WRITE_HIT_DISTANCE\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define USE_RADIANCE_OCTMAP_ARRAY\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define WRITE_HIT_DISTANCE\n#define USE_RADIANCE_OCTMAP_ARRAY\n", false));
		PipelineCompileLog::Scope log_scope("rt_reflections_shader");
		reflections_shader.initialize(modes);
		reflections_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
		reflections_shader.enable_group(0);
		reflections_shader_version = reflections_shader.version_create();
		for (int i = 0; i < 4; i++) {
			reflections_pipelines[i] = rd->compute_pipeline_create(reflections_shader.version_get_shader(reflections_shader_version, i));
		}
	}

	{
		Vector<ShaderRD::VariantDefine> modes;
		modes.push_back(ShaderRD::VariantDefine(0, "\n", false));
		PipelineCompileLog::Scope log_scope("rt_ao_shader");
		ao_shader.initialize(modes);
		ao_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
		ao_shader.enable_group(0);
		ao_shader_version = ao_shader.version_create();
		ao_pipeline = rd->compute_pipeline_create(ao_shader.version_get_shader(ao_shader_version, 0));
	}

	{
		Vector<ShaderRD::VariantDefine> modes;
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_TEMPORAL\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_ATROUS\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_ATROUS_R8\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_COPY\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_COPY_R8\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_MIX_RAW\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_DOWNSAMPLE\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_UPSAMPLE\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_UPSAMPLE_R8\n", false));
		PipelineCompileLog::Scope log_scope("rt_denoise_shader");
		denoise_shader.initialize(modes);
		denoise_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
		denoise_shader.enable_group(0);
		denoise_shader_version = denoise_shader.version_create();
		for (int i = 0; i < DENOISE_MODE_MAX; i++) {
			denoise_pipelines[i] = rd->compute_pipeline_create(denoise_shader.version_get_shader(denoise_shader_version, i));
		}
	}

	{
		Vector<ShaderRD::VariantDefine> modes;
		modes.push_back(ShaderRD::VariantDefine(0, "\n", false));
		PipelineCompileLog::Scope log_scope("rt_guides_shader");
		guides_shader.initialize(modes);
		guides_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
		guides_shader.enable_group(0);
		guides_shader_version = guides_shader.version_create();
		guides_pipeline = rd->compute_pipeline_create(guides_shader.version_get_shader(guides_shader_version, 0));
	}

	{
		Vector<ShaderRD::VariantDefine> modes;
		modes.push_back(ShaderRD::VariantDefine(0, "\n", false));
		modes.push_back(ShaderRD::VariantDefine(0, "\n#define USE_RADIANCE_OCTMAP_ARRAY\n", false));
		PipelineCompileLog::Scope log_scope("rt_world_cache_shader");
		world_cache_shader.initialize(modes);
		world_cache_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
		world_cache_shader.enable_group(0);
		world_cache_shader_version = world_cache_shader.version_create();
		for (int i = 0; i < 2; i++) {
			world_cache_pipelines[i] = rd->compute_pipeline_create(world_cache_shader.version_get_shader(world_cache_shader_version, i));
		}
	}
	no_cache_cells = rd->storage_buffer_create(RaytracingWorldCache::CELL_SIZE);
	no_cache_list = rd->storage_buffer_create(RaytracingWorldCache::HEADER_SIZE + 16);

	scene_ubo = rd->uniform_buffer_create(sizeof(SceneDataUBO));
	hit_lighting_ubo = rd->uniform_buffer_create(sizeof(HitLightingUBO));
	nearest_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
}

RaytracingEffects::~RaytracingEffects() {
	RD *rd = RD::get_singleton();
	shadows_shader.version_free(shadows_shader_version);
	denoise_shader.version_free(denoise_shader_version);
	guides_shader.version_free(guides_shader_version);
	ao_shader.version_free(ao_shader_version);
	reflections_shader.version_free(reflections_shader_version);
	gi_shader.version_free(gi_shader_version);
	world_cache_shader.version_free(world_cache_shader_version);
	rd->free_rid(no_cache_cells);
	rd->free_rid(no_cache_list);
	if (scene_ubo.is_valid()) {
		rd->free_rid(scene_ubo);
	}
	if (hit_lighting_ubo.is_valid()) {
		rd->free_rid(hit_lighting_ubo);
	}
}

void RaytracingEffects::_write_scene_ubo(const FrameParams &p_params) {
	SceneDataUBO ubo = {};

	Projection correction;
	correction.set_depth_correction(true);
	correction.add_jitter_offset(p_params.jitter);
	Projection prev_correction;
	prev_correction.set_depth_correction(true);
	prev_correction.add_jitter_offset(p_params.prev_jitter);
	Projection projection = correction * p_params.projection;
	Projection prev_projection = prev_correction * p_params.prev_projection;

	Projection view_to_world = Projection(p_params.camera_transform);
	Projection world_to_view = Projection(p_params.camera_transform.affine_inverse());
	Projection prev_world_to_view = Projection(p_params.prev_camera_transform.affine_inverse());

	_store_matrix(projection, ubo.projection);
	_store_matrix(projection.inverse(), ubo.inv_projection);
	_store_matrix(view_to_world, ubo.view_to_world);
	_store_matrix(world_to_view, ubo.world_to_view);
	_store_matrix(prev_projection * prev_world_to_view, ubo.prev_world_to_clip);
	_store_matrix(prev_world_to_view, ubo.prev_world_to_view);

	ubo.camera_world[0] = p_params.camera_transform.origin.x;
	ubo.camera_world[1] = p_params.camera_transform.origin.y;
	ubo.camera_world[2] = p_params.camera_transform.origin.z;
	ubo.camera_world[3] = float(p_params.frame);
	ubo.prev_camera_world[0] = p_params.prev_camera_transform.origin.x;
	ubo.prev_camera_world[1] = p_params.prev_camera_transform.origin.y;
	ubo.prev_camera_world[2] = p_params.prev_camera_transform.origin.z;
	ubo.size[0] = float(p_params.size.x);
	ubo.size[1] = float(p_params.size.y);
	ubo.size[2] = 1.0f / float(MAX(p_params.size.x, 1));
	ubo.size[3] = 1.0f / float(MAX(p_params.size.y, 1));

	RD::get_singleton()->buffer_update(scene_ubo, 0, sizeof(SceneDataUBO), &ubo);
}

bool RaytracingEffects::has_history(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer) const {
	const uint64_t history_key = uint64_t(p_render_buffers->get_instance_id()) ^ (uint64_t(p_context.hash()) << 1) ^ (uint64_t(p_layer) << 40);
	const uint32_t *last_frame = history_frames.getptr(history_key);
	return last_frame != nullptr && frame_params.frame - *last_frame == 1;
}

void RaytracingEffects::begin_frame(const FrameParams &p_params) {
	frame_params = p_params;
	_write_scene_ubo(p_params);
}

void RaytracingEffects::set_hit_shading(const HitShading &p_hit_shading) {
	hit_shading = p_hit_shading;
	// GODOT_RT_SKIP=offscreen leaves off screen hits to the probe or ambient light, as before: the control for the tests, read
	// every frame so a test can switch it from one frame to the next (OS.set_environment()) and interleave the two.
	const bool skip = OS::get_singleton()->get_environment("GODOT_RT_SKIP").split(",").has("offscreen");
	if (skip || hit_shading.table.is_null() || hit_shading.textures.is_null()) {
		hit_shading.enabled = false;
	}

	HitLightingUBO ubo = {};
	ubo.ambient_color[0] = hit_shading.ambient.r;
	ubo.ambient_color[1] = hit_shading.ambient.g;
	ubo.ambient_color[2] = hit_shading.ambient.b;
	ubo.ambient_color[3] = hit_shading.sky.is_valid() ? hit_shading.sky_mix : 0.0f;
	ubo.sky[0] = hit_shading.sky_energy;
	ubo.sky[1] = hit_shading.ibl_exposure;
	ubo.sky[2] = hit_shading.sky_border;
	ubo.sky[3] = hit_shading.sky_max_lod;
	for (int i = 0; i < 3; i++) {
		ubo.sky_rotation[i * 4 + 0] = hit_shading.sky_inverse_orientation.rows[i].x;
		ubo.sky_rotation[i * 4 + 1] = hit_shading.sky_inverse_orientation.rows[i].y;
		ubo.sky_rotation[i * 4 + 2] = hit_shading.sky_inverse_orientation.rows[i].z;
	}
	ubo.misc[0] = hit_shading.emission_scale;
	// GODOT_RT_SKIP=specular and hitdetail leave off screen hits without highlights and reflections, or with their
	// textures' average colour, skyocclusion with the environment's light as if nothing stood over them, and secondhit
	// without the light bounced onto them by what does, as before: the controls for the tests, read every frame like
	// offscreen.
	const Vector<String> skips = OS::get_singleton()->get_environment("GODOT_RT_SKIP").split(",");
	if (skips.has("specular")) {
		hit_shading.specular = false;
	}
	if (skips.has("hitdetail") || hit_shading.detail_texture.is_null()) {
		hit_shading.detail = false;
	}
	ubo.reflection[0] = hit_shading.reflection_color.r;
	ubo.reflection[1] = hit_shading.reflection_color.g;
	ubo.reflection[2] = hit_shading.reflection_color.b;
	ubo.reflection[3] = float(hit_shading.reflection == HitShading::REFLECTION_SKY && hit_shading.sky.is_null() ? HitShading::REFLECTION_NONE : hit_shading.reflection);
	ubo.counts[0] = MIN(hit_shading.light_count, HitShading::MAX_LIGHTS);
	// RT_HIT_ENABLED, RT_HIT_SPECULAR, RT_HIT_DETAIL, RT_HIT_SKY_OCCLUSION and RT_HIT_SECOND in rt_hit_inc.glsl.
	ubo.counts[1] = hit_shading.enabled ? (1u | (hit_shading.specular ? 2u : 0u) | (hit_shading.detail ? 4u : 0u) | (skips.has("skyocclusion") ? 0u : 8u) | (skips.has("secondhit") ? 0u : 16u)) : 0u;
	ubo.counts[2] = MIN(hit_shading.positional_count, HitShading::MAX_POSITIONAL);
	ubo.counts[3] = hit_shading.shadows;
	// RT_HIT_CACHE, RT_HIT_CACHE_SHARP and RT_HIT_CACHE_DEBUG. GODOT_RT_SKIP=worldcache reads nothing from the cache, as
	// without the setting: the control for the tests.
	if (hit_shading.enabled && hit_shading.cache != nullptr && !skips.has("worldcache")) {
		ubo.counts[1] |= 32u | (hit_shading.cache_sharp ? 64u : 0u) | (hit_shading.cache_debug ? 128u : 0u);
	}
	ubo.cache[0] = frame_params.frame;
	ubo.cache[1] = hit_shading.cache != nullptr ? RaytracingWorldCache::CELLS - 1 : 0;
	ubo.cache[2] = hit_shading.cache != nullptr ? RaytracingWorldCache::LIST : 0;
	ubo.cache[3] = hit_shading.cache != nullptr ? RaytracingWorldCache::UPDATES : 0;
	for (uint32_t i = 0; i < ubo.counts[0]; i++) {
		const HitShading::Light &light = hit_shading.lights[i];
		ubo.lights[i][0] = light.direction.x;
		ubo.lights[i][1] = light.direction.y;
		ubo.lights[i][2] = light.direction.z;
		ubo.lights[i][3] = float(light.shadow_mask);
		ubo.lights[i][4] = light.color.r;
		ubo.lights[i][5] = light.color.g;
		ubo.lights[i][6] = light.color.b;
		ubo.lights[i][7] = light.specular;
	}
	for (uint32_t i = 0; i < ubo.counts[2]; i++) {
		const HitShading::Positional &light = hit_shading.positional[i];
		float *out = ubo.positional[i];
		out[0] = light.position.x;
		out[1] = light.position.y;
		out[2] = light.position.z;
		out[3] = light.inv_range;
		out[4] = light.color.r;
		out[5] = light.color.g;
		out[6] = light.color.b;
		out[7] = light.attenuation;
		out[8] = light.spot_direction.x;
		out[9] = light.spot_direction.y;
		out[10] = light.spot_direction.z;
		out[11] = light.spot_cos_angle;
		out[12] = light.spot_exponent;
		out[13] = float(light.shadow_mask);
		out[14] = light.specular;
	}
	RD::get_singleton()->buffer_update(hit_lighting_ubo, 0, sizeof(HitLightingUBO), &ubo);
}

// Set 1 of the reflection and global illumination passes: the hit table, the albedo textures' averages, the lighting and the
// sky (rt_hit_inc.glsl). With off screen shading off the shader reads none of it, but the set must still be complete.
RID RaytracingEffects::_hit_set(RID p_shader) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	RID table = hit_shading.table.is_valid() ? hit_shading.table : hit_shading.textures;
	RID textures = hit_shading.textures.is_valid() ? hit_shading.textures : hit_shading.table;
	ERR_FAIL_COND_V_MSG(table.is_null(), RID(), "set_hit_shading() must give the hit table's buffers before tracing.");
	RID sky = hit_shading.sky;
	if (sky.is_null()) {
		sky = texture_storage->texture_rd_get_default(hit_shading.sky_array ? TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
	}
	RID sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_table(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, table);
	RD::Uniform u_textures(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, textures);
	RD::Uniform u_lighting(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 2, hit_lighting_ubo);
	RD::Uniform u_sky(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ sampler, sky }));
	RID detail = hit_shading.detail_texture;
	RID detail_sampler = hit_shading.detail_sampler;
	if (detail.is_null() || detail_sampler.is_null()) {
		detail = texture_storage->texture_rd_get_default(TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_WHITE);
		detail_sampler = sampler;
	}
	RD::Uniform u_detail(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 4, Vector<RID>({ detail_sampler, detail }));
	const RaytracingWorldCache *cache = hit_shading.cache;
	RD::Uniform u_cells(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, cache != nullptr ? cache->cells : no_cache_cells);
	RD::Uniform u_list(RD::UNIFORM_TYPE_STORAGE_BUFFER, 6, cache != nullptr ? cache->list : no_cache_list);
	return uniform_set_cache->get_cache(p_shader, 1, u_table, u_textures, u_lighting, u_sky, u_detail, u_cells, u_list);
}

bool RaytracingEffects::has_denoiser_buffers(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context) const {
	return p_render_buffers->has_texture(p_context, RB_RT_NOISY);
}

void RaytracingEffects::allocate_denoiser_buffers(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layers, RD::DataFormat p_final_format) {
	p_layers = MAX(p_layers, 1u);

	if (p_render_buffers->has_texture(p_context, RB_RT_NOISY)) {
		RD::TextureFormat format = RD::get_singleton()->texture_get_format(p_render_buffers->get_texture(p_context, RB_RT_NOISY));
		if (format.array_layers == p_layers && Size2i(format.width, format.height) == p_render_buffers->get_internal_size()) {
			return;
		}
		p_render_buffers->clear_context(p_context);
	}

	const Size2i size = p_render_buffers->get_internal_size();
	const uint32_t usage = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;

	for (const StringName &name : { RB_RT_NOISY, RB_RT_HISTORY_0, RB_RT_HISTORY_1, RB_RT_SCRATCH_0, RB_RT_SCRATCH_1 }) {
		p_render_buffers->create_texture(p_context, name, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage, RD::TEXTURE_SAMPLES_1, size, p_layers);
	}
	if (p_final_format != RD::DATA_FORMAT_MAX) {
		RID final = p_render_buffers->create_texture(p_context, RB_RT_FINAL, p_final_format, usage, RD::TEXTURE_SAMPLES_1, size, 0);
		RD::get_singleton()->texture_clear(final, Color(0, 0, 0, 0), 0, 1, 0, 1);
	}
	for (const StringName &name : { RB_RT_HISTORY_DEPTH_0, RB_RT_HISTORY_DEPTH_1 }) {
		p_render_buffers->create_texture(p_context, name, RD::DATA_FORMAT_R32G32_SFLOAT, usage, RD::TEXTURE_SAMPLES_1, size, p_layers);
	}

	for (const StringName &name : { RB_RT_NOISY, RB_RT_HISTORY_0, RB_RT_HISTORY_1, RB_RT_SCRATCH_0, RB_RT_SCRATCH_1, RB_RT_HISTORY_DEPTH_0, RB_RT_HISTORY_DEPTH_1 }) {
		RD::get_singleton()->texture_clear(p_render_buffers->get_texture(p_context, name), Color(0, 0, 0, 0), 0, 1, 0, p_layers);
	}
}

bool RaytracingEffects::has_final_texture(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context) {
	return p_render_buffers->has_texture(p_context, RB_RT_FINAL);
}

RID RaytracingEffects::get_final_texture(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context) {
	return p_render_buffers->get_texture(p_context, RB_RT_FINAL);
}

RID RaytracingEffects::get_noisy_texture(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer) {
	return p_render_buffers->get_texture_slice(p_context, RB_RT_NOISY, p_layer, 0);
}

void RaytracingEffects::trace_shadow(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth, RID p_normal_roughness, const ShadowLight &p_light, uint32_t p_layer) {
	if (_skip_stage("trace")) {
		return;
	}
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	ERR_FAIL_COND(frame_params.tlas.is_null());

	const ShadowMode mode = p_light.directional ? SHADOW_MODE_DIRECTIONAL : SHADOW_MODE_POSITIONAL;
	RID shader = shadows_shader.version_get_shader(shadows_shader_version, mode);
	RID noisy = p_render_buffers->get_texture_slice(context_shadows(), RB_RT_NOISY, p_layer, 0);

	ShadowPushConstant push_constant = {};
	push_constant.light[0] = p_light.vector.x;
	push_constant.light[1] = p_light.vector.y;
	push_constant.light[2] = p_light.vector.z;
	push_constant.light[3] = p_light.size;
	push_constant.bias = 0.02f;
	push_constant.normal_bias = 0.02f;
	push_constant.max_distance = p_light.max_distance;
	push_constant.cull_mask = p_light.cull_mask;
	push_constant.samples = MAX(p_light.samples, 1u);
	push_constant.frame = frame_params.frame;

	Rect2i rect = p_light.rect;
	if (rect.size.x <= 0 || rect.size.y <= 0) {
		rect = Rect2i(Vector2i(), frame_params.size);
	}
	push_constant.rect_offset[0] = rect.position.x;
	push_constant.rect_offset[1] = rect.position.y;

	RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, scene_ubo);
	RD::Uniform u_tlas(RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE, 1, frame_params.tlas);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_depth }));
	RD::Uniform u_normal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ nearest_sampler, p_normal_roughness }));
	RD::Uniform u_noisy(RD::UNIFORM_TYPE_IMAGE, 4, noisy);

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, shadows_pipelines[mode]);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_tlas, u_depth, u_normal, u_noisy), 0);
	if (frame_params.alpha != nullptr) {
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, frame_params.alpha->get_uniform_set(shader), 1);
	}
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, rect.size.x, rect.size.y, 1);
	RD::get_singleton()->compute_list_end();
}

Size2i RaytracingEffects::trace_dispatch_size(const Size2i &p_size, uint32_t p_interleave) {
	if (p_interleave < 2 || (trace_interleave(p_interleave) & TRACE_INTERLEAVE_COMPACT) == 0) {
		return p_size;
	}
	// Half the columns at an interleave of 2 (one pixel of each pair, alternating by row), half of both at 4 (one of each 2x2).
	return Size2i((p_size.x + 1) / 2, p_interleave >= 4 ? (p_size.y + 1) / 2 : p_size.y);
}

uint32_t RaytracingEffects::trace_interleave(uint32_t p_interleave) {
	if (p_interleave < 2 || OS::get_singleton()->get_environment("GODOT_RT_SKIP").split(",").has("compact")) {
		return p_interleave;
	}
	return p_interleave | TRACE_INTERLEAVE_COMPACT;
}

void RaytracingEffects::trace_ao(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth, RID p_normal_roughness, const AOSettings &p_settings) {
	if (_skip_stage("trace")) {
		return;
	}
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	ERR_FAIL_COND(frame_params.tlas.is_null());

	RID shader = ao_shader.version_get_shader(ao_shader_version, 0);
	RID noisy = p_render_buffers->get_texture_slice(context_ao(), RB_RT_NOISY, 0, 0);

	AOPushConstant push_constant = {};
	push_constant.radius = MAX(p_settings.radius, 0.01f);
	push_constant.bias = 0.02f;
	const float fade_range = MAX(p_settings.fade_to - p_settings.fade_from, 0.001f);
	push_constant.fade_mul = -1.0f / fade_range;
	push_constant.fade_add = p_settings.fade_from / fade_range + 1.0f;
	push_constant.samples = MAX(p_settings.samples, 1u);
	push_constant.frame = frame_params.frame;
	push_constant.interleave = trace_interleave(p_settings.interleave);

	RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, scene_ubo);
	RD::Uniform u_tlas(RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE, 1, frame_params.tlas);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_depth }));
	RD::Uniform u_normal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ nearest_sampler, p_normal_roughness }));
	RD::Uniform u_noisy(RD::UNIFORM_TYPE_IMAGE, 4, noisy);

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, ao_pipeline);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_tlas, u_depth, u_normal, u_noisy), 0);
	if (frame_params.alpha != nullptr) {
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, frame_params.alpha->get_uniform_set(shader), 1);
	}
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
	const Size2i dispatch = trace_dispatch_size(frame_params.size, p_settings.interleave);
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, dispatch.x, dispatch.y, 1);
	RD::get_singleton()->compute_list_end();
}

// GODOT_RT_SKIP=alpharays leaves alpha tested surfaces out of reflection and global illumination rays, as before they were
// tested there: the control for the tests, read every frame like offscreen.
static bool _alpha_rays_skipped() {
	return OS::get_singleton()->get_environment("GODOT_RT_SKIP").split(",").has("alpharays");
}

void RaytracingEffects::trace_reflections(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth, RID p_normal_roughness, RID p_last_frame, const ReflectionSettings &p_settings) {
	if (_skip_stage("trace")) {
		return;
	}
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	ERR_FAIL_COND(frame_params.tlas.is_null());

	const bool write_hit_distance = p_settings.hit_distance_output.is_valid();
	const int variant = (write_hit_distance ? 1 : 0) + (hit_shading.sky_array ? 2 : 0);
	RID shader = reflections_shader.version_get_shader(reflections_shader_version, variant);
	RID noisy = p_render_buffers->get_texture_slice(context_reflections(), RB_RT_NOISY, 0, 0);

	ReflectionPushConstant push_constant = {};
	push_constant.max_distance = p_settings.max_distance;
	push_constant.bias = 0.02f;
	push_constant.roughness_cutoff = p_settings.roughness_cutoff;
	push_constant.depth_tolerance = 0.02f;
	push_constant.samples = MAX(p_settings.samples, 1u);
	push_constant.frame = frame_params.frame;
	push_constant.last_frame_valid = p_last_frame.is_valid() ? 1 : 0;
	push_constant.interleave = trace_interleave(p_settings.interleave);
	push_constant.closest_hit = p_settings.closest_hit ? 1 : 0;
	push_constant.alpha_test = (frame_params.alpha != nullptr && frame_params.visible_alpha && !_alpha_rays_skipped()) ? 1 : 0;

	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	RID linear_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RID last_frame = p_last_frame.is_valid() ? p_last_frame : p_depth; // Any texture of the right kind; unused without a last frame.

	RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, scene_ubo);
	RD::Uniform u_tlas(RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE, 1, frame_params.tlas);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_depth }));
	RD::Uniform u_normal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ nearest_sampler, p_normal_roughness }));
	RD::Uniform u_noisy(RD::UNIFORM_TYPE_IMAGE, 4, noisy);
	RD::Uniform u_last(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 5, Vector<RID>({ linear_sampler, last_frame }));

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, reflections_pipelines[variant]);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, _hit_set(shader), 1);
	if (frame_params.alpha != nullptr) {
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, frame_params.alpha->get_uniform_set(shader, 2), 2);
	}
	if (write_hit_distance) {
		RD::Uniform u_hit_distance(RD::UNIFORM_TYPE_IMAGE, 6, p_settings.hit_distance_output);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_tlas, u_depth, u_normal, u_noisy, u_last, u_hit_distance), 0);
	} else {
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_tlas, u_depth, u_normal, u_noisy, u_last), 0);
	}
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
	const Size2i dispatch = trace_dispatch_size(frame_params.size, p_settings.interleave);
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, dispatch.x, dispatch.y, 1);
	RD::get_singleton()->compute_list_end();
}

bool RaytracingWorldCache::allocate() {
	if (cells.is_valid()) {
		return true;
	}
	RD *rd = RD::get_singleton();
	const uint32_t list_size = HEADER_SIZE + LIST * sizeof(uint32_t);
	cells = rd->storage_buffer_create(CELLS * CELL_SIZE);
	list = rd->storage_buffer_create(list_size);
	work = rd->storage_buffer_create(list_size);
	args = rd->storage_buffer_create(HEADER_SIZE, Vector<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
	// 32 bytes a listed cell.
	results = rd->storage_buffer_create(LIST * 32);
	if (cells.is_null() || list.is_null() || work.is_null() || args.is_null() || results.is_null()) {
		free_data();
		return false;
	}
	rd->set_resource_name(cells, "RT world radiance cache");
	rd->buffer_clear(cells, 0, CELLS * CELL_SIZE);
	const uint32_t header[4] = { 0, 1, 1, 0 };
	rd->buffer_update(list, 0, sizeof(header), header);
	return true;
}

void RaytracingWorldCache::free_data() {
	for (RID *buffer : { &cells, &list, &work, &args, &results }) {
		if (buffer->is_valid()) {
			RD::get_singleton()->free_rid(*buffer);
			*buffer = RID();
		}
	}
}

void RaytracingEffects::update_world_cache(float p_max_distance, uint32_t p_max_count) {
	if (_skip_stage("trace") || hit_shading.cache == nullptr || !hit_shading.enabled) {
		return;
	}
	ERR_FAIL_COND(frame_params.tlas.is_null());
	RD *rd = RD::get_singleton();
	const RaytracingWorldCache &cache = *hit_shading.cache;

	// The list is taken aside and started again, since this update's own rays ask for cells too.
	rd->buffer_copy(cache.list, cache.work, 0, 0, RaytracingWorldCache::HEADER_SIZE + RaytracingWorldCache::LIST * sizeof(uint32_t));
	rd->buffer_copy(cache.list, cache.args, 0, 0, RaytracingWorldCache::HEADER_SIZE);
	const uint32_t header[4] = { 0, 1, 1, 0 };
	rd->buffer_update(cache.list, 0, sizeof(header), header);

	const int variant = hit_shading.sky_array ? 1 : 0;
	RID shader = world_cache_shader.version_get_shader(world_cache_shader_version, variant);

	WorldCachePushConstant push_constant = {};
	push_constant.max_distance = p_max_distance;
	push_constant.bias = 0.02f;
	push_constant.rays = 4;
	push_constant.max_count = MAX(p_max_count, 1u);
	push_constant.alpha_test = (frame_params.alpha != nullptr && frame_params.visible_alpha && !_alpha_rays_skipped()) ? 1 : 0;

	RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, scene_ubo);
	RD::Uniform u_tlas(RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE, 1, frame_params.tlas);
	RD::Uniform u_work(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, cache.work);
	RD::Uniform u_results(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, cache.results);

	// The list binds the acceleration structure, so the frame graph puts its barriers around tracing work round it.
	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, world_cache_pipelines[variant]);
	rd->compute_list_bind_uniform_set(compute_list, _hit_set(shader), 1);
	if (frame_params.alpha != nullptr) {
		rd->compute_list_bind_uniform_set(compute_list, frame_params.alpha->get_uniform_set(shader, 2), 2);
	}
	rd->compute_list_bind_uniform_set(compute_list, UniformSetCacheRD::get_singleton()->get_cache(shader, 0, u_scene, u_tlas, u_work, u_results), 0);
	rd->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
	rd->compute_list_dispatch_indirect(compute_list, cache.args, 0);
	// Every cell is worked out from what the last update left, then the results go in (rt_world_cache_update.glsl).
	rd->compute_list_add_barrier(compute_list);
	push_constant.apply = 1;
	rd->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
	rd->compute_list_dispatch_indirect(compute_list, cache.args, 0);
	rd->compute_list_end();
}

void RaytracingEffects::trace_gi(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth, RID p_normal_roughness, RID p_last_frame, const GISettings &p_settings) {
	if (_skip_stage("trace")) {
		return;
	}
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	ERR_FAIL_COND(frame_params.tlas.is_null());

	const int variant = hit_shading.sky_array ? 1 : 0;
	RID shader = gi_shader.version_get_shader(gi_shader_version, variant);
	RID noisy = p_render_buffers->get_texture_slice(context_gi(), RB_RT_NOISY, 0, 0);

	GIPushConstant push_constant = {};
	push_constant.max_distance = p_settings.max_distance;
	push_constant.bias = 0.02f;
	push_constant.intensity = p_settings.intensity;
	push_constant.depth_tolerance = 0.02f;
	push_constant.samples = MAX(p_settings.samples, 1u);
	push_constant.frame = frame_params.frame;
	push_constant.last_frame_valid = p_last_frame.is_valid() ? 1 : 0;
	push_constant.interleave = trace_interleave(p_settings.interleave);
	push_constant.closest_hit = p_settings.closest_hit ? 1 : 0;
	push_constant.alpha_test = (frame_params.alpha != nullptr && frame_params.visible_alpha && !_alpha_rays_skipped()) ? 1 : 0;
	push_constant.environment_rays = p_settings.environment_rays == 0 ? push_constant.samples : p_settings.environment_rays;

	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	RID linear_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RID last_frame = p_last_frame.is_valid() ? p_last_frame : p_depth;

	RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, scene_ubo);
	RD::Uniform u_tlas(RD::UNIFORM_TYPE_ACCELERATION_STRUCTURE, 1, frame_params.tlas);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_depth }));
	RD::Uniform u_normal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ nearest_sampler, p_normal_roughness }));
	RD::Uniform u_noisy(RD::UNIFORM_TYPE_IMAGE, 4, noisy);
	RD::Uniform u_last(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 5, Vector<RID>({ linear_sampler, last_frame }));

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, gi_pipelines[variant]);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, _hit_set(shader), 1);
	if (frame_params.alpha != nullptr) {
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, frame_params.alpha->get_uniform_set(shader, 2), 2);
	}
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_tlas, u_depth, u_normal, u_noisy, u_last), 0);
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
	const Size2i dispatch = trace_dispatch_size(frame_params.size, p_settings.interleave);
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, dispatch.x, dispatch.y, 1);
	RD::get_singleton()->compute_list_end();
}

void RaytracingEffects::passthrough(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer, RID p_depth, RID p_normal_roughness, RID p_target, bool p_target_is_r8, const Rect2i &p_rect, float p_firefly, float p_ao_power, float p_ao_intensity) {
	if (_skip_stage("denoise")) {
		return;
	}
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);

	// A denoiser that comes after has its own history: ours must not be taken for a valid one if the filter is switched back on.
	history_frames.erase(uint64_t(p_render_buffers->get_instance_id()) ^ (uint64_t(p_context.hash()) << 1) ^ (uint64_t(p_layer) << 40));

	Rect2i rect = p_rect;
	if (rect.size.x <= 0 || rect.size.y <= 0) {
		rect = Rect2i(Vector2i(), frame_params.size);
	}

	const DenoiseMode mode = p_target_is_r8 ? DENOISE_MODE_COPY_R8 : DENOISE_MODE_COPY;
	RID shader = denoise_shader.version_get_shader(denoise_shader_version, mode);

	CopyPushConstant push_constant = {};
	push_constant.rect_offset[0] = rect.position.x;
	push_constant.rect_offset[1] = rect.position.y;
	push_constant.firefly = p_firefly;
	push_constant.ao_power = p_ao_power;
	push_constant.ao_intensity = p_ao_intensity;

	RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, scene_ubo);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_depth }));
	RD::Uniform u_normal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_normal_roughness }));
	RD::Uniform u_input(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest_sampler, p_render_buffers->get_texture_slice(p_context, RB_RT_NOISY, p_layer, 0) }));
	RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 1, p_target);

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, denoise_pipelines[mode]);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_depth, u_normal), 0);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_input, u_out), 1);
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, rect.size.x, rect.size.y, 1);
	RD::get_singleton()->compute_list_end();
}

void RaytracingEffects::mix_noisy_by_roughness(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer, RID p_depth, RID p_normal_roughness, RID p_target, float p_rough_low, float p_rough_high, float p_firefly) {
	if (_skip_stage("denoise")) {
		return;
	}
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);

	RID shader = denoise_shader.version_get_shader(denoise_shader_version, DENOISE_MODE_MIX_RAW);

	CopyPushConstant push_constant = {};
	push_constant.firefly = p_firefly;
	push_constant.rough_low = p_rough_low;
	push_constant.rough_high = p_rough_high;

	RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, scene_ubo);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_depth }));
	RD::Uniform u_normal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_normal_roughness }));
	RD::Uniform u_input(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest_sampler, p_render_buffers->get_texture_slice(p_context, RB_RT_NOISY, p_layer, 0) }));
	RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 1, p_target);

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, denoise_pipelines[DENOISE_MODE_MIX_RAW]);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_depth, u_normal), 0);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_input, u_out), 1);
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, frame_params.size.x, frame_params.size.y, 1);
	RD::get_singleton()->compute_list_end();
}

void RaytracingEffects::build_normal_roughness_guide(RID p_depth, RID p_normal_roughness, RID p_output) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);

	RID shader = guides_shader.version_get_shader(guides_shader_version, 0);

	RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, scene_ubo);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_depth }));
	RD::Uniform u_normal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_normal_roughness }));
	RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 0, p_output);

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, guides_pipeline);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_depth, u_normal), 0);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_out), 1);
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, frame_params.size.x, frame_params.size.y, 1);
	RD::get_singleton()->compute_list_end();
}

void RaytracingEffects::denoise(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer, RID p_depth, RID p_normal_roughness, const DenoiseSettings &p_settings, RID p_target, bool p_target_is_r8, const Rect2i &p_rect) {
	if (_skip_stage("denoise")) {
		return;
	}
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);

	const uint64_t history_key = uint64_t(p_render_buffers->get_instance_id()) ^ (uint64_t(p_context.hash()) << 1) ^ (uint64_t(p_layer) << 40);
	uint32_t *last_frame = history_frames.getptr(history_key);
	const bool history_valid = last_frame != nullptr && frame_params.frame - *last_frame == 1;
	history_frames[history_key] = frame_params.frame;

	const bool parity = (frame_params.frame & 1) != 0;
	const StringName &history_in_name = parity ? RB_RT_HISTORY_1 : RB_RT_HISTORY_0;
	const StringName &history_out_name = parity ? RB_RT_HISTORY_0 : RB_RT_HISTORY_1;
	const StringName &depth_in_name = parity ? RB_RT_HISTORY_DEPTH_1 : RB_RT_HISTORY_DEPTH_0;
	const StringName &depth_out_name = parity ? RB_RT_HISTORY_DEPTH_0 : RB_RT_HISTORY_DEPTH_1;

	RID noisy = p_render_buffers->get_texture_slice(p_context, RB_RT_NOISY, p_layer, 0);
	RID history_in = p_render_buffers->get_texture_slice(p_context, history_in_name, p_layer, 0);
	RID history_out = p_render_buffers->get_texture_slice(p_context, history_out_name, p_layer, 0);
	RID depth_in = p_render_buffers->get_texture_slice(p_context, depth_in_name, p_layer, 0);
	RID depth_out = p_render_buffers->get_texture_slice(p_context, depth_out_name, p_layer, 0);

	RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, scene_ubo);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_depth }));
	RD::Uniform u_normal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, p_normal_roughness }));

	Rect2i rect = p_rect;
	if (rect.size.x <= 0 || rect.size.y <= 0) {
		rect = Rect2i(Vector2i(), frame_params.size);
	}
	const Size2i size = rect.size;

	// Temporal accumulation.
	{
		RID shader = denoise_shader.version_get_shader(denoise_shader_version, DENOISE_MODE_TEMPORAL);

		TemporalPushConstant push_constant = {};
		push_constant.max_history = p_settings.max_history;
		push_constant.depth_tolerance = p_settings.depth_tolerance;
		push_constant.history_valid = history_valid ? 1 : 0;
		push_constant.clamp_history = p_settings.clamp_history ? 1 : 0;
		push_constant.rect_offset[0] = rect.position.x;
		push_constant.rect_offset[1] = rect.position.y;
		push_constant.interleave = history_valid ? p_settings.interleave : 1;
		push_constant.firefly = p_settings.firefly;

		RD::Uniform u_noisy(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest_sampler, noisy }));
		RD::Uniform u_history(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, history_in }));
		RD::Uniform u_history_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ nearest_sampler, depth_in }));
		RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 3, history_out);
		RD::Uniform u_out_depth(RD::UNIFORM_TYPE_IMAGE, 4, depth_out);

		RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, denoise_pipelines[DENOISE_MODE_TEMPORAL]);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_depth, u_normal), 0);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_noisy, u_history, u_history_depth, u_out, u_out_depth), 1);
		RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
		RD::get_singleton()->compute_list_dispatch_threads(compute_list, size.x, size.y, 1);
		RD::get_singleton()->compute_list_end();
	}

	const bool half_res = p_settings.half_res_filter != DenoiseSettings::HALF_RES_OFF && rect == Rect2i(Vector2i(), frame_params.size) && p_settings.atrous_iterations > 0;
	if (half_res) {
		_denoise_half_res(p_render_buffers, p_context, p_layer, u_scene, u_depth, u_normal, history_out, depth_out, depth_in, p_settings, p_target, p_target_is_r8);
		return;
	}

	// Spatial filter: the last iteration writes the target.
	const int iterations = MAX(p_settings.atrous_iterations, 1);
	RID source = history_out;
	for (int i = 0; i < iterations; i++) {
		const bool last = i == iterations - 1;
		const DenoiseMode mode = last && p_target_is_r8 ? DENOISE_MODE_ATROUS_R8 : DENOISE_MODE_ATROUS;
		RID shader = denoise_shader.version_get_shader(denoise_shader_version, mode);

		RID destination = p_target;
		if (!last) {
			destination = p_render_buffers->get_texture_slice(p_context, (i & 1) ? RB_RT_SCRATCH_1 : RB_RT_SCRATCH_0, p_layer, 0);
		}

		AtrousPushConstant push_constant = {};
		push_constant.step_size = 1 << i;
		push_constant.depth_sigma = p_settings.depth_sigma;
		push_constant.normal_power = p_settings.normal_power;
		push_constant.signal_sigma = p_settings.signal_sigma;
		push_constant.young_history = p_settings.young_history;
		push_constant.guide_scale = 1;
		push_constant.rect_offset[0] = rect.position.x;
		push_constant.rect_offset[1] = rect.position.y;
		push_constant.ao_power = p_settings.ao_power;
		push_constant.ao_intensity = p_settings.ao_intensity;
		push_constant.skip_rough_above = p_target_is_r8 ? 2.0f : p_settings.skip_rough_above;

		RD::Uniform u_input(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest_sampler, source }));
		RD::Uniform u_input_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, depth_out }));
		RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 2, destination);

		RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, denoise_pipelines[mode]);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_scene, u_depth, u_normal), 0);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_input, u_input_depth, u_out), 1);
		RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
		RD::get_singleton()->compute_list_dispatch_threads(compute_list, size.x, size.y, 1);
		RD::get_singleton()->compute_list_end();

		source = destination;
	}
}

void RaytracingEffects::_denoise_half_res(Ref<RenderSceneBuffersRD> p_render_buffers, const StringName &p_context, uint32_t p_layer, const RD::Uniform &p_u_scene, const RD::Uniform &p_u_depth, const RD::Uniform &p_u_normal, RID p_temporal, RID p_temporal_depth, RID p_spare_depth, const DenoiseSettings &p_settings, RID p_target, bool p_target_is_r8) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	const Size2i half_size((frame_params.size.x + 1) / 2, (frame_params.size.y + 1) / 2);
	// The half size images live in the top left of the full size scratch textures, and the half size depth in this frame's
	// spare history depth (the one the temporal pass read: the next frame's temporal pass writes it before reading it).
	RID scratch[2] = {
		p_render_buffers->get_texture_slice(p_context, RB_RT_SCRATCH_0, p_layer, 0),
		p_render_buffers->get_texture_slice(p_context, RB_RT_SCRATCH_1, p_layer, 0),
	};

	ResamplePushConstant resample = {};
	resample.depth_sigma = p_settings.depth_sigma;
	resample.normal_power = p_settings.normal_power;
	resample.nearest = p_settings.half_res_filter == DenoiseSettings::HALF_RES_NEAREST ? 1 : 0;
	resample.signal_sigma = p_settings.upsample_signal_sigma;
	resample.ao_power = p_settings.ao_power;
	resample.ao_intensity = p_settings.ao_intensity;

	{
		RID shader = denoise_shader.version_get_shader(denoise_shader_version, DENOISE_MODE_DOWNSAMPLE);
		RD::Uniform u_input(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest_sampler, p_temporal }));
		RD::Uniform u_input_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_temporal_depth }));
		RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 2, scratch[0]);
		RD::Uniform u_out_depth(RD::UNIFORM_TYPE_IMAGE, 3, p_spare_depth);

		RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, denoise_pipelines[DENOISE_MODE_DOWNSAMPLE]);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, p_u_scene, p_u_depth, p_u_normal), 0);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_input, u_input_depth, u_out, u_out_depth), 1);
		RD::get_singleton()->compute_list_set_push_constant(compute_list, &resample, sizeof(resample));
		RD::get_singleton()->compute_list_dispatch_threads(compute_list, half_size.x, half_size.y, 1);
		RD::get_singleton()->compute_list_end();
	}

	// One iteration fewer than at full size: the 2x2 average stands in for the first, and each one here covers what the
	// next one up did there.
	const int iterations = MAX(p_settings.atrous_iterations - 1, 1);
	int source = 0;
	for (int i = 0; i < iterations; i++) {
		RID shader = denoise_shader.version_get_shader(denoise_shader_version, DENOISE_MODE_ATROUS);

		AtrousPushConstant push_constant = {};
		push_constant.step_size = 1 << i;
		push_constant.depth_sigma = p_settings.depth_sigma;
		push_constant.normal_power = p_settings.normal_power;
		push_constant.signal_sigma = p_settings.signal_sigma;
		push_constant.young_history = p_settings.young_history;
		push_constant.guide_scale = 2;
		push_constant.skip_rough_above = 2.0;

		RD::Uniform u_input(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest_sampler, scratch[source] }));
		RD::Uniform u_input_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_spare_depth }));
		RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 2, scratch[source ^ 1]);

		RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, denoise_pipelines[DENOISE_MODE_ATROUS]);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, p_u_scene, p_u_depth, p_u_normal), 0);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_input, u_input_depth, u_out), 1);
		RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(push_constant));
		RD::get_singleton()->compute_list_dispatch_threads(compute_list, half_size.x, half_size.y, 1);
		RD::get_singleton()->compute_list_end();
		source ^= 1;
	}

	{
		const DenoiseMode mode = p_target_is_r8 ? DENOISE_MODE_UPSAMPLE_R8 : DENOISE_MODE_UPSAMPLE;
		RID shader = denoise_shader.version_get_shader(denoise_shader_version, mode);
		RD::Uniform u_half(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest_sampler, scratch[source] }));
		RD::Uniform u_half_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest_sampler, p_spare_depth }));
		RD::Uniform u_out(RD::UNIFORM_TYPE_IMAGE, 2, p_target);
		RD::Uniform u_full(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 3, Vector<RID>({ nearest_sampler, p_temporal }));
		RD::Uniform u_full_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 4, Vector<RID>({ nearest_sampler, p_temporal_depth }));

		RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, denoise_pipelines[mode]);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, p_u_scene, p_u_depth, p_u_normal), 0);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_half, u_half_depth, u_out, u_full, u_full_depth), 1);
		RD::get_singleton()->compute_list_set_push_constant(compute_list, &resample, sizeof(resample));
		RD::get_singleton()->compute_list_dispatch_threads(compute_list, frame_params.size.x, frame_params.size.y, 1);
		RD::get_singleton()->compute_list_end();
	}
}
