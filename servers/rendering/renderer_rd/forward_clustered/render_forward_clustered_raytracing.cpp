/**************************************************************************/
/*  render_forward_clustered_raytracing.cpp                               */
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

// Hardware ray tracing in the Forward+ renderer (native Vulkan, ray queries): the glue between the scene cull, the
// acceleration structures (RaytracingScene), the ray traced passes (RaytracingEffects) and the raster passes they replace.
// The shaders live in shaders/effects/rt_*.glsl.

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "servers/rendering/pipeline_compile_log.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_viewport.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace RendererSceneRenderImplementation;

bool RenderForwardClustered::raytracing_is_supported() const {
	return RendererRD::RaytracingScene::is_device_supported();
}

bool RenderForwardClustered::raytracing_wants_scene(RID p_viewport) {
	rt.pending = false;
	if (!raytracing_is_supported()) {
		return false;
	}
	for (int i = 0; i < RSE::VIEWPORT_RAYTRACING_FEATURE_MAX; i++) {
		if (RSG::viewport->viewport_get_raytracing_quality(p_viewport, RSE::ViewportRaytracingFeature(i)) != RSE::VIEWPORT_RAYTRACING_QUALITY_OFF) {
			return true;
		}
	}
	return false;
}

void RenderForwardClustered::raytracing_set_scene(RID p_scenario, RID p_viewport, const RaytracingInstance *p_instances, uint32_t p_count) {
	rt.pending = true;
	rt.pending_scenario = p_scenario;
	rt.pending_viewport = p_viewport;
	rt.pending_instances.resize(p_count);
	if (p_count > 0) {
		memcpy(rt.pending_instances.ptr(), p_instances, sizeof(RaytracingInstance) * p_count);
	}
}

// What the alpha test of a surface needs from its material: the albedo texture, the alpha scissor threshold, the UV
// transform and the albedo colour's alpha. Read from the parameters StandardMaterial3D (BaseMaterial3D) sets; a custom
// shader is understood when it names its albedo texture like one (texture_albedo, or anything with "albedo" in it, or
// its one texture with the source colour hint). False when the material cannot be understood.
// How many surfaces the last scene gathers left out and why, for GODOT_RT_DEBUG.
static uint32_t rt_skipped_masked = 0;
static uint32_t rt_skipped_translucent = 0;
static uint32_t rt_skipped_alpha_failed = 0;

// A material parameter as the material sets it, or the shader's default when the material leaves it unset.
static Variant _raytracing_material_param(const SceneShaderForwardClustered::ShaderData *p_shader, RID p_material, const StringName &p_name) {
	const Variant value = RendererRD::MaterialStorage::get_singleton()->material_get_param(p_material, p_name);
	if (value.get_type() != Variant::NIL) {
		return value;
	}
	const ShaderLanguage::ShaderNode::Uniform *uniform = p_shader->uniforms.getptr(p_name);
	if (uniform == nullptr || uniform->default_value.is_empty()) {
		return Variant();
	}
	return ShaderLanguage::constant_value_to_variant(uniform->default_value, uniform->type, uniform->array_size, uniform->hint);
}

// A custom shader that cuts its holes in code (discard, procedural or noise masks) cannot be followed by a ray query. It
// may declare `uniform sampler2D rt_alpha_mask;` (coverage in alpha, in the mesh's first UV) and optionally
// `uniform float rt_alpha_threshold;` and `uniform vec4 rt_alpha_uv_transform;` (mask UV = UV * xy + zw; give the mask
// repeat_disable to clamp it to the edge), keep its discard for raster, and the ray traced scene tests that mask instead. One whose holes cannot
// be put in a UV mask (3D noise) may declare `uniform bool rt_treat_as_opaque = true;` to be traced as solid.
static bool _raytracing_shader_has_alpha_mask(const SceneShaderForwardClustered::ShaderData *p_shader) {
	for (int i = 0; i < p_shader->texture_uniforms.size(); i++) {
		const ShaderCompiler::GeneratedCode::Texture &texture = p_shader->texture_uniforms[i];
		if (texture.array_size == 0 && texture.type == ShaderLanguage::TYPE_SAMPLER2D && String(texture.name) == "rt_alpha_mask") {
			return true;
		}
	}
	return false;
}

static bool _raytracing_alpha_material(const SceneShaderForwardClustered::ShaderData *p_shader, const SceneShaderForwardClustered::MaterialData *p_material, RendererRD::RaytracingAlpha::Request &r_request) {
	if (p_material == nullptr) {
		return false;
	}
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	const RID material = p_material->get_material_rid();
	const Vector<RID> &textures = p_material->get_texture_cache();

	// The index of the albedo texture among the material's textures, counted as the material storage fills them.
	int albedo_index = -1;
	int mask_index = -1;
	bool mask_clamp = false;
	int source_color_index = -1;
	int source_color_count = 0;
	int index = 0;
	for (int i = 0; i < p_shader->texture_uniforms.size(); i++) {
		const ShaderCompiler::GeneratedCode::Texture &texture = p_shader->texture_uniforms[i];
		if (texture.hint == ShaderLanguage::ShaderNode::Uniform::HINT_SCREEN_TEXTURE || texture.hint == ShaderLanguage::ShaderNode::Uniform::HINT_NORMAL_ROUGHNESS_TEXTURE || texture.hint == ShaderLanguage::ShaderNode::Uniform::HINT_DEPTH_TEXTURE) {
			continue;
		}
		const String name = String(texture.name).to_lower();
		if (texture.array_size == 0 && texture.type == ShaderLanguage::TYPE_SAMPLER2D) {
			if (String(texture.name) == "rt_alpha_mask") {
				mask_index = index;
				mask_clamp = texture.repeat == ShaderLanguage::REPEAT_DISABLE;
			}
			if (name == "texture_albedo" || (albedo_index < 0 && name.contains("albedo"))) {
				albedo_index = index;
			}
			if (texture.hint == ShaderLanguage::ShaderNode::Uniform::HINT_SOURCE_COLOR) {
				source_color_index = index;
				source_color_count++;
			}
		}
		index += texture.array_size > 0 ? texture.array_size : 1;
	}
	if (albedo_index < 0 && source_color_count == 1) {
		albedo_index = source_color_index;
	}
	if (mask_index >= 0) {
		// An explicit mask wins over the albedo texture, with its own threshold and no albedo colour alpha.
		if (mask_index >= textures.size()) {
			return false;
		}
		r_request.albedo_texture = textures[mask_index];
		const Variant mask_threshold = _raytracing_material_param(p_shader, material, "rt_alpha_threshold");
		r_request.threshold = (mask_threshold.get_type() == Variant::FLOAT || mask_threshold.get_type() == Variant::INT) ? float(mask_threshold) : 0.5f;
		r_request.albedo_alpha = 1.0f;
		r_request.uv_clamp = mask_clamp;
		const Variant uv_transform = _raytracing_material_param(p_shader, material, "rt_alpha_uv_transform");
		if (uv_transform.get_type() == Variant::VECTOR4) {
			r_request.uv_material = uv_transform;
		} else if (uv_transform.get_type() == Variant::PLANE) {
			const Plane plane = uv_transform;
			r_request.uv_material = Vector4(plane.normal.x, plane.normal.y, plane.normal.z, plane.d);
		}
		return true;
	}
	if (albedo_index < 0 || albedo_index >= textures.size()) {
		// A shader whose alpha does not come from an albedo texture is left out: the alpha test could not follow it.
		return false;
	}
	r_request.albedo_texture = textures[albedo_index];

	const Variant threshold = material_storage->material_get_param(material, "alpha_scissor_threshold");
	r_request.threshold = threshold.get_type() == Variant::FLOAT ? float(threshold) : 0.5f;
	const Variant albedo = material_storage->material_get_param(material, "albedo");
	r_request.albedo_alpha = albedo.get_type() == Variant::COLOR ? Color(albedo).a : 1.0f;
	const Variant uv_scale = material_storage->material_get_param(material, "uv1_scale");
	const Variant uv_offset = material_storage->material_get_param(material, "uv1_offset");
	if (uv_scale.get_type() == Variant::VECTOR3) {
		const Vector3 v = uv_scale;
		r_request.uv_material.x = v.x;
		r_request.uv_material.y = v.y;
	}
	if (uv_offset.get_type() == Variant::VECTOR3) {
		const Vector3 v = uv_offset;
		r_request.uv_material.z = v.x;
		r_request.uv_material.w = v.y;
	}
	return true;
}

void RenderForwardClustered::_raytracing_collect_surfaces(const RaytracingInstance &p_instance, LocalVector<RendererRD::RaytracingScene::Surface> &r_surfaces) {
	GeometryInstanceForwardClustered *geometry_instance = static_cast<GeometryInstanceForwardClustered *>(p_instance.geometry_instance);
	if (geometry_instance == nullptr || geometry_instance->data == nullptr || geometry_instance->data->base.is_null()) {
		return;
	}
	const bool is_multimesh = geometry_instance->data->base_type == RSE::INSTANCE_MULTIMESH;
	if (geometry_instance->data->base_type != RSE::INSTANCE_MESH && !is_multimesh) {
		return;
	}

	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();

	// A multimesh keeps its transforms in a GPU buffer; the scene turns them into instances there (see RaytracingScene).
	RendererRD::MeshStorage::MultiMeshRaytracingInfo multimesh_info;
	Vector3 multimesh_center;
	RID mesh = geometry_instance->data->base;
	if (is_multimesh) {
		mesh = mesh_storage->multimesh_get_mesh(geometry_instance->data->base);
		if (mesh.is_null() || !mesh_storage->multimesh_get_raytracing_info(geometry_instance->data->base, multimesh_info)) {
			return;
		}
		multimesh_center = geometry_instance->transform.xform(mesh_storage->multimesh_get_aabb(geometry_instance->data->base).get_center());
	} else if (geometry_instance->mesh_instance.is_null() && geometry_instance->data->skeleton.is_valid()) {
		// Skinned and blend shaped meshes deform on the GPU into a per-instance buffer, which is what their structure is built
		// from (see below). One whose instance does not exist yet has nothing to build from.
		return;
	}

	uint64_t seen_surfaces = 0;
	for (GeometryInstanceSurfaceDataCache *sd = geometry_instance->surface_caches; sd != nullptr; sd = sd->next) {
		const uint32_t surface_index = sd->surface_index;
		if (surface_index < 64) {
			// A material overlay adds a second cache for the same surface.
			if (seen_surfaces & (uint64_t(1) << surface_index)) {
				continue;
			}
			seen_surfaces |= uint64_t(1) << surface_index;
		}

		const SceneShaderForwardClustered::ShaderData *shader = sd->shader;
		if (shader == nullptr || sd->surface == nullptr || sd->primitive != RSE::PRIMITIVE_TRIANGLES) {
			continue;
		}

		// Translucent surfaces neither occlude nor reflect as solids and stay out of the scene. An alpha tested one (alpha
		// scissor or hash, ALPHA_SCISSOR_THRESHOLD or ALPHA_HASH_SCALE) goes in with an alpha test of its albedo texture, which
		// the shadow and ambient occlusion passes run; any other way of cutting holes (discard, depth prepass alpha) stays out.
		bool masked = shader->uses_alpha_clip || shader->uses_discard || shader->uses_depth_prepass_alpha || shader->uses_alpha_antialiasing;
		const bool code_cut = shader->uses_discard || shader->uses_depth_prepass_alpha;
		bool treat_as_opaque = false;
		if (code_cut && !shader->uses_alpha_clip && shader->uniforms.has("rt_treat_as_opaque") && sd->material != nullptr) {
			treat_as_opaque = bool(_raytracing_material_param(shader, sd->material->get_material_rid(), "rt_treat_as_opaque"));
		}
		const bool alpha_tested = !treat_as_opaque && (shader->uses_alpha_clip || (code_cut && _raytracing_shader_has_alpha_mask(shader)));
		masked = masked && !treat_as_opaque;
		// A shader that writes ALPHA next to an alpha scissor threshold is cut, not blended.
		const bool translucent = shader->uses_blend_alpha || (shader->uses_alpha && !alpha_tested) || shader->uses_screen_texture || shader->uses_depth_texture || shader->uses_normal_texture;
		rt_skipped_masked += (masked && !alpha_tested) ? 1 : 0;
		rt_skipped_translucent += translucent ? 1 : 0;
		if ((masked && !alpha_tested) || translucent || shader->uses_point_size || shader->wireframe || shader->uses_particle_trails) {
			continue;
		}

		if (mesh_storage->mesh_surface_get_format(sd->surface) & RSE::ARRAY_FLAG_USE_2D_VERTICES) {
			continue;
		}

		RendererRD::RaytracingScene::Surface surface;
		surface.vertex_buffer = mesh_storage->mesh_surface_get_vertex_buffer_rd_rid(mesh, surface_index);
		surface.index_buffer = mesh_storage->mesh_surface_get_index_buffer_rd_rid(mesh, surface_index);
		surface.vertex_count = mesh_storage->mesh_surface_get_vertex_count(sd->surface);
		surface.version = mesh_storage->mesh_surface_get_geometry_version(sd->surface);
		surface.index_count = surface.index_buffer.is_valid() ? mesh_storage->mesh_surface_get_vertices_drawn_count(sd->surface) : 0;
		if (surface.vertex_buffer.is_null() || surface.vertex_count == 0) {
			continue;
		}
		surface.transform = geometry_instance->transform;
		if (is_multimesh) {
			surface.multimesh_buffer = multimesh_info.buffer;
			surface.multimesh_count = multimesh_info.instance_count;
			surface.multimesh_stride = multimesh_info.stride;
			surface.multimesh_first = multimesh_info.first;
			surface.multimesh_center = multimesh_center;
		}
		surface.compressed = (mesh_storage->mesh_surface_get_format(sd->surface) & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) != 0;
		if (!is_multimesh && geometry_instance->mesh_instance.is_valid()) {
			// Deformed on the GPU into float3 positions in this instance's own buffer, rebuilt whenever it is deformed again.
			RID stable_buffer;
			uint64_t deformed_version = 0;
			RID deformed = mesh_storage->mesh_instance_surface_get_deformed_buffer(geometry_instance->mesh_instance, surface_index, stable_buffer, deformed_version);
			if (deformed.is_valid()) {
				surface.vertex_buffer = deformed;
				surface.key = int64_t(stable_buffer.get_id());
				surface.version = deformed_version;
				surface.compressed = false;
			}
		}
		surface.aabb = mesh_storage->mesh_surface_get_aabb(sd->surface);

		if (masked) {
			// Debugging aid, like GODOT_RT_SKIP=multimesh: GODOT_RT_SKIP=alpha leaves alpha tested surfaces out.
			static const bool skip_alpha = OS::get_singleton()->get_environment("GODOT_RT_SKIP").split(",").has("alpha");
			if (skip_alpha) {
				continue;
			}
			RendererRD::RaytracingAlpha::Request request;
			uint32_t stride = 0;
			uint32_t uv_offset = 0;
			bool uv_compressed = false;
			if (!mesh_storage->mesh_surface_get_uv_layout(sd->surface, stride, uv_offset, uv_compressed) || !_raytracing_alpha_material(shader, sd->material, request)) {
				rt_skipped_alpha_failed++;
				continue;
			}
			request.vertex_buffer = mesh_storage->mesh_surface_get_vertex_buffer_rd_rid(mesh, surface_index);
			request.version = surface.version;
			request.index_buffer = surface.index_buffer;
			request.index_count = surface.index_count;
			request.indices_16 = surface.vertex_count <= 65536;
			request.attribute_buffer = mesh_storage->mesh_surface_get_attribute_buffer_rd_rid(mesh, surface_index);
			request.attribute_buffer_size = mesh_storage->mesh_surface_get_attribute_buffer_size(sd->surface);
			request.attribute_stride = stride;
			request.uv_offset = uv_offset;
			request.uv_compressed = uv_compressed;
			request.uv_decode = mesh_storage->mesh_surface_get_uv_scale(sd->surface);
			surface.alpha_entry = rt.scene->get_alpha()->get_entry(request);
			if (surface.alpha_entry == RendererRD::RaytracingAlpha::NO_ENTRY) {
				continue;
			}
		}

		const bool casts_shadows = p_instance.casts_shadows && shader->casts_shadows();
		uint8_t mask = 0;
		if (!p_instance.shadows_only) {
			mask |= masked ? RendererRD::RaytracingScene::MASK_ALPHA : RendererRD::RaytracingScene::MASK_GEOMETRY;
		}
		if (casts_shadows) {
			mask |= RendererRD::RaytracingScene::fold_layer_mask(geometry_instance->layer_mask);
		}
		if (mask == 0) {
			continue;
		}
		surface.mask = mask;

		r_surfaces.push_back(surface);
	}
}

void RenderForwardClustered::_raytracing_ensure_created() {
	if (rt.scene == nullptr) {
		PipelineCompileLog::Scope log_scope("rt_scene_and_effects");
		rt.scene = memnew(RendererRD::RaytracingScene);
		rt.effects = memnew(RendererRD::RaytracingEffects);
	}
}

void RenderForwardClustered::_raytracing_begin(RenderDataRD *p_render_data, bool p_is_reflection_probe) {
	rt.active = false;
	rt.tlas = RID();
	if (!rt.pending) {
		return;
	}
	rt.pending = false;

	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (p_is_reflection_probe || rb.is_null() || !rb->has_custom_data(RB_SCOPE_FORWARD_CLUSTERED)) {
		return;
	}
	if (rb->get_view_count() > 1) {
		WARN_PRINT_ONCE("Ray tracing is not available with multiview rendering (XR).");
		return;
	}

	_raytracing_ensure_created();

	for (int i = 0; i < RSE::VIEWPORT_RAYTRACING_FEATURE_MAX; i++) {
		rt.quality[i] = RSG::viewport->viewport_get_raytracing_quality(rt.pending_viewport, RSE::ViewportRaytracingFeature(i));
	}

	// The surface caches are what says which shader, so which meshes are solid, and they are rebuilt lazily.
	_update_dirty_geometry_instances();

	rt.surfaces.clear();
	for (const RaytracingInstance &instance : rt.pending_instances) {
		_raytracing_collect_surfaces(instance, rt.surfaces);
	}

	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();
	// What MultiMesh instances may cost: the highest quality any feature asks for sets the budget.
	RSE::ViewportRaytracingQuality highest_quality = RSE::VIEWPORT_RAYTRACING_QUALITY_OFF;
	for (int i = 0; i < RSE::VIEWPORT_RAYTRACING_FEATURE_MAX; i++) {
		highest_quality = MAX(highest_quality, rt.quality[i]);
	}
	RendererRD::RaytracingScene::MultiMeshLimits multimesh_limits;
	switch (highest_quality) {
		case RSE::VIEWPORT_RAYTRACING_QUALITY_LOW: {
			multimesh_limits.max_instances = 32768;
			multimesh_limits.max_distance = 120.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_MEDIUM: {
			multimesh_limits.max_instances = 98304;
			multimesh_limits.max_distance = 250.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_HIGH: {
			multimesh_limits.max_instances = 262144;
			multimesh_limits.max_distance = 500.0;
		} break;
		default: {
			multimesh_limits.max_instances = 524288;
			multimesh_limits.max_distance = 1000.0;
		} break;
	}
	multimesh_limits.camera_position = p_render_data->scene_data->cam_transform.origin;
	rt.tlas = rt.scene->update(rt.pending_scenario, rt.surfaces, frame, multimesh_limits);
	if (OS::get_singleton()->get_environment("GODOT_RT_DEBUG") == "1" && frame % 120 == 0) {
		uint64_t tris = 0;
		uint32_t biggest = 0;
		uint32_t alpha_surfaces = 0;
		uint32_t multimesh_surfaces = 0;
		for (const RendererRD::RaytracingScene::Surface &surf : rt.surfaces) {
			const uint32_t t = (surf.index_count ? surf.index_count : surf.vertex_count) / 3;
			tris += t;
			biggest = MAX(biggest, t);
			alpha_surfaces += surf.alpha_entry != RendererRD::RaytracingAlpha::NO_ENTRY ? 1 : 0;
			multimesh_surfaces += surf.multimesh_buffer.is_valid() ? 1 : 0;
		}
		{
			RD *rd = RD::get_singleton();
			const uint32_t count = rd->get_captured_timestamps_count();
			uint64_t previous = 0;
			for (uint32_t i = 0; i < count; i++) {
				const uint64_t t = rd->get_captured_timestamp_gpu_time(i);
				print_line(vformat("RT TS %7.3f  +%6.3f  %s", double(t) / 1e6, double(t - previous) / 1e6, rd->get_captured_timestamp_name(i)));
				previous = t;
			}
		}
		print_line(vformat("RT surfaces: %d alpha tested, %d multimesh surfaces; left out (summed since the last line): %d masked other than alpha scissor or hash, %d translucent, %d alpha tested without a usable albedo texture", (int)alpha_surfaces, (int)multimesh_surfaces, (int)rt_skipped_masked, (int)rt_skipped_translucent, (int)rt_skipped_alpha_failed));
		rt_skipped_masked = rt_skipped_translucent = rt_skipped_alpha_failed = 0;
		print_line(vformat("RT triangles: %d total over instances, biggest surface %d", (int64_t)tris, (int)biggest));
		print_line(vformat("RT scene: %d cull instances, %d surfaces, tlas %s, blas %d, multimesh instances %d (%d multimeshes over budget)", (int)rt.pending_instances.size(), (int)rt.surfaces.size(), rt.tlas.is_valid() ? "ok" : "none", (int)rt.scene->get_blas_count(), (int)rt.scene->get_multimesh_instance_count(), (int)rt.scene->get_multimesh_skipped_count()));
	}
	if (rt.tlas.is_null()) {
		return;
	}

	RendererRD::RaytracingEffects::FrameParams params;
	params.tlas = rt.tlas;
	params.alpha = rt.scene->get_alpha();
	params.projection = p_render_data->scene_data->view_projection[0];
	params.prev_projection = p_render_data->scene_data->prev_view_projection[0];
	params.jitter = p_render_data->scene_data->taa_jitter;
	params.prev_jitter = p_render_data->scene_data->prev_taa_jitter;
	params.camera_transform = p_render_data->scene_data->cam_transform;
	params.prev_camera_transform = p_render_data->scene_data->prev_cam_transform;
	params.size = rb->get_internal_size();
	params.frame = uint32_t(frame);
	rt.effects->begin_frame(params);

	rt.active = true;
}

static void _shadow_quality_settings(RSE::ViewportRaytracingQuality p_quality, bool p_soft, uint32_t &r_samples, RendererRD::RaytracingEffects::DenoiseSettings &r_denoise) {
	r_samples = 1;
	r_denoise = RendererRD::RaytracingEffects::DenoiseSettings();
	r_denoise.signal_sigma = 0.12;
	switch (p_quality) {
		case RSE::VIEWPORT_RAYTRACING_QUALITY_LOW: {
			r_denoise.atrous_iterations = 2;
			r_denoise.max_history = 16.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_MEDIUM: {
			r_denoise.atrous_iterations = 3;
			r_denoise.max_history = 24.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_HIGH: {
			r_samples = 2;
			r_denoise.atrous_iterations = 3;
			r_denoise.max_history = 32.0;
		} break;
		default: {
			r_samples = 4;
			r_denoise.atrous_iterations = 4;
			r_denoise.max_history = 48.0;
		} break;
	}
	if (!p_soft) {
		r_samples = 1;
	}
}

struct PositionalCandidateSort {
	template <typename T>
	_FORCE_INLINE_ bool operator()(const T &p_a, const T &p_b) const {
		return p_a.score > p_b.score;
	}
};

// The pixels a sphere can touch, as a rectangle; the whole screen when the camera is inside it or it reaches behind the camera.
Rect2i RenderForwardClustered::_raytracing_light_screen_rect(RenderDataRD *p_render_data, const Vector3 &p_position, float p_radius) {
	const Size2i size = p_render_data->render_buffers->get_internal_size();
	const Rect2i full(Vector2i(), size);

	const Transform3D inverse_camera = p_render_data->scene_data->cam_transform.affine_inverse();
	const Vector3 view_position = inverse_camera.xform(p_position);
	if (view_position.length() <= p_radius * 1.05f || view_position.z + p_radius >= -p_render_data->scene_data->cam_projection.get_z_near()) {
		return full;
	}

	Projection correction;
	correction.set_depth_correction(true);
	const Projection projection = correction * p_render_data->scene_data->view_projection[0];

	Vector2 lo(1e9f, 1e9f);
	Vector2 hi(-1e9f, -1e9f);
	for (int i = 0; i < 8; i++) {
		const Vector3 corner = view_position + Vector3((i & 1) ? p_radius : -p_radius, (i & 2) ? p_radius : -p_radius, (i & 4) ? p_radius : -p_radius);
		const Vector4 clip = projection.xform(Vector4(corner.x, corner.y, corner.z, 1.0f));
		if (clip.w <= 0.0001f) {
			return full;
		}
		const Vector2 ndc(clip.x / clip.w, clip.y / clip.w);
		lo = lo.min(ndc);
		hi = hi.max(ndc);
	}

	const Vector2 pixel_lo = (lo * 0.5f + Vector2(0.5f, 0.5f)) * Vector2(size);
	const Vector2 pixel_hi = (hi * 0.5f + Vector2(0.5f, 0.5f)) * Vector2(size);
	Rect2i rect(Vector2i(Math::floor(pixel_lo.x) - 2, Math::floor(pixel_lo.y) - 2), Vector2i(Math::ceil(pixel_hi.x - pixel_lo.x) + 5, Math::ceil(pixel_hi.y - pixel_lo.y) + 5));
	return rect.intersection(full);
}

void RenderForwardClustered::_raytracing_process_shadows(RenderDataRD *p_render_data, const LocalVector<int> &p_directional_shadows) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	Ref<RenderBufferDataForwardClustered> rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	ERR_FAIL_COND(rb_data.is_null() || !rb_data->has_normal_roughness());
	ERR_FAIL_NULL(ss_effects);

	RENDER_TIMESTAMP("Ray Traced Shadows");
	RD::get_singleton()->draw_command_begin_label("Ray Traced Shadows");

	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	const RSE::ViewportRaytracingQuality quality = rt.quality[RSE::VIEWPORT_RAYTRACING_SHADOWS];

	// The texture array the scene shader reads contact shadows from is the destination: a ray traced light fills its layer.
	// Omni and spot lights that get a ray traced shadow, nearest and brightest first; the rest keep their shadow maps.
	struct PositionalCandidate {
		RID light_instance;
		RID base;
		float score = 0.0;
	};
	LocalVector<PositionalCandidate> candidates;
	{
		const uint32_t max_positional = quality == RSE::VIEWPORT_RAYTRACING_QUALITY_LOW ? 2 : (quality == RSE::VIEWPORT_RAYTRACING_QUALITY_MEDIUM ? 4 : (quality == RSE::VIEWPORT_RAYTRACING_QUALITY_HIGH ? 8 : 16));
		const Vector3 camera_position = p_render_data->scene_data->cam_transform.origin;
		for (uint32_t i = 0; i < p_render_data->lights->size(); i++) {
			RID light_instance = (*p_render_data->lights)[i];
			RID base = light_storage->light_instance_get_base_light(light_instance);
			const RSE::LightType type = light_storage->light_get_type(base);
			if ((type != RSE::LIGHT_OMNI && type != RSE::LIGHT_SPOT) || !light_storage->light_has_shadow(base)) {
				continue;
			}
			const Vector3 position = light_storage->light_instance_get_base_transform(light_instance).origin;
			const float range = light_storage->light_get_param(base, RSE::LIGHT_PARAM_RANGE);
			const float distance_squared = position.distance_squared_to(camera_position);
			PositionalCandidate candidate;
			candidate.light_instance = light_instance;
			candidate.base = base;
			candidate.score = light_storage->light_get_param(base, RSE::LIGHT_PARAM_ENERGY) * range * range / (distance_squared + 1.0f);
			candidates.push_back(candidate);
		}
		candidates.sort_custom<PositionalCandidateSort>();
		if (candidates.size() > max_positional) {
			candidates.resize(max_positional);
		}
	}

	const uint32_t directional_count = p_directional_shadows.size();
	const uint32_t layer_count = directional_count + candidates.size();

	HashMap<RID, uint32_t> positional_layers;
	for (uint32_t i = 0; i < candidates.size(); i++) {
		positional_layers[candidates[i].light_instance] = directional_count + i;
	}
	light_storage->set_raytraced_positional_shadow_layers(positional_layers);

	ss_effects->sscs_allocate_buffers(rb, rb_data->ss_effects_data.sscs, layer_count);
	rt.effects->allocate_denoiser_buffers(rb, RendererRD::RaytracingEffects::context_shadows(), layer_count);

	RID depth = rb->get_depth_texture(0);
	RID normal_roughness = rb_data->get_normal_roughness(0);
	const uint32_t view_count = rb->get_view_count();

	for (uint32_t i = 0; i < p_directional_shadows.size(); i++) {
		RID light_instance = p_render_data->render_shadows[p_directional_shadows[i]].light;
		RID base = light_storage->light_instance_get_base_light(light_instance);

		const Transform3D light_transform = light_storage->light_instance_get_base_transform(light_instance);

		RendererRD::RaytracingEffects::ShadowLight light;
		light.directional = true;
		light.vector = light_transform.basis.xform(Vector3(0, 0, 1)).normalized();
		const float angle = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SIZE);
		light.size = angle > 0.0f ? Math::tan(Math::deg_to_rad(MIN(angle, 45.0f))) : 0.0f;
		light.max_distance = 20000.0f;
		light.cull_mask = RendererRD::RaytracingScene::fold_layer_mask(light_storage->light_get_shadow_caster_mask(base)) & RendererRD::RaytracingScene::MASK_LAYER_BITS;

		RendererRD::RaytracingEffects::DenoiseSettings denoise_settings;
		_shadow_quality_settings(quality, light.size > 0.0f, light.samples, denoise_settings);

		rt.effects->trace_shadow(rb, depth, normal_roughness, light, i);

		RID target = rb->get_texture_slice(RB_SCOPE_SSCS, RB_SSCS, i * view_count, 0);
		if (rt.ray_reconstruction) {
			rt.effects->passthrough(rb, RendererRD::RaytracingEffects::context_shadows(), i, depth, normal_roughness, target, true);
		} else {
			rt.effects->denoise(rb, RendererRD::RaytracingEffects::context_shadows(), i, depth, normal_roughness, denoise_settings, target, true);
		}
	}

	for (uint32_t i = 0; i < candidates.size(); i++) {
		const PositionalCandidate &candidate = candidates[i];
		const uint32_t layer = directional_count + i;

		const Vector3 position = light_storage->light_instance_get_base_transform(candidate.light_instance).origin;
		const float range = light_storage->light_get_param(candidate.base, RSE::LIGHT_PARAM_RANGE);

		RendererRD::RaytracingEffects::ShadowLight light;
		light.directional = false;
		light.vector = position;
		light.size = light_storage->light_get_param(candidate.base, RSE::LIGHT_PARAM_SIZE);
		light.max_distance = range;
		light.cull_mask = RendererRD::RaytracingScene::fold_layer_mask(light_storage->light_get_shadow_caster_mask(candidate.base)) & RendererRD::RaytracingScene::MASK_LAYER_BITS;
		light.rect = _raytracing_light_screen_rect(p_render_data, position, range);

		RendererRD::RaytracingEffects::DenoiseSettings denoise_settings;
		_shadow_quality_settings(quality, light.size > 0.0f, light.samples, denoise_settings);

		RID target = rb->get_texture_slice(RB_SCOPE_SSCS, RB_SSCS, layer * view_count, 0);
		// Outside the rectangle nothing is shadowed.
		RD::get_singleton()->texture_clear(target, Color(1, 1, 1, 1), 0, 1, 0, 1);

		if (light.rect.size.x <= 0 || light.rect.size.y <= 0) {
			continue;
		}

		rt.effects->trace_shadow(rb, depth, normal_roughness, light, layer);
		if (rt.ray_reconstruction) {
			rt.effects->passthrough(rb, RendererRD::RaytracingEffects::context_shadows(), layer, depth, normal_roughness, target, true, light.rect);
		} else {
			rt.effects->denoise(rb, RendererRD::RaytracingEffects::context_shadows(), layer, depth, normal_roughness, denoise_settings, target, true, light.rect);
		}
	}

	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardClustered::_raytracing_process_ao(RenderDataRD *p_render_data, RID p_normal_roughness) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	ERR_FAIL_NULL(ss_effects);

	RENDER_TIMESTAMP("Ray Traced Ambient Occlusion");
	RD::get_singleton()->draw_command_begin_label("Ray Traced Ambient Occlusion");

	const RSE::ViewportRaytracingQuality quality = rt.quality[RSE::VIEWPORT_RAYTRACING_AMBIENT_OCCLUSION];

	RendererRD::RaytracingEffects::AOSettings settings;
	settings.radius = environment_get_ssao_radius(p_render_data->environment);
	settings.intensity = environment_get_ssao_intensity(p_render_data->environment);
	settings.power = environment_get_ssao_power(p_render_data->environment);
	settings.fade_from = GLOBAL_GET("rendering/environment/ssao/fadeout_from");
	settings.fade_to = GLOBAL_GET("rendering/environment/ssao/fadeout_to");
	RendererRD::RaytracingEffects::DenoiseSettings denoise_settings;
	switch (quality) {
		case RSE::VIEWPORT_RAYTRACING_QUALITY_LOW: {
			settings.samples = 1;
			settings.interleave = 4;
			denoise_settings.atrous_iterations = 2;
			denoise_settings.max_history = 16.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_MEDIUM: {
			settings.samples = 1;
			settings.interleave = 2;
			denoise_settings.atrous_iterations = 3;
			denoise_settings.max_history = 24.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_HIGH: {
			settings.samples = 2;
			denoise_settings.atrous_iterations = 3;
			denoise_settings.max_history = 32.0;
		} break;
		default: {
			settings.samples = 8;
			denoise_settings.atrous_iterations = 4;
			denoise_settings.max_history = 48.0;
		} break;
	}
	denoise_settings.signal_sigma = 0.1;

	// The texture the scene shader reads ambient occlusion from, as the screen space passes create it.
	if (!rb->has_texture(RB_SCOPE_SSAO, RB_FINAL)) {
		rb->create_texture(RB_SCOPE_SSAO, RB_FINAL, RD::DATA_FORMAT_R8_UNORM, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT, RD::TEXTURE_SAMPLES_1);
	}
	rt.effects->allocate_denoiser_buffers(rb, RendererRD::RaytracingEffects::context_ao(), 1);
	if (rt.ray_reconstruction || !rt.effects->has_history(rb, RendererRD::RaytracingEffects::context_ao())) {
		// Ray Reconstruction wants independent samples in every pixel of every frame, not a history to fill in the rest.
		settings.interleave = 1;
	}
	denoise_settings.interleave = settings.interleave;

	RID depth = rb->get_depth_texture(0);
	rt.effects->trace_ao(rb, depth, p_normal_roughness, settings);
	if (rt.ray_reconstruction) {
		rt.effects->passthrough(rb, RendererRD::RaytracingEffects::context_ao(), 0, depth, p_normal_roughness, rb->get_texture_slice(RB_SCOPE_SSAO, RB_FINAL, 0, 0), true);
	} else {
		rt.effects->denoise(rb, RendererRD::RaytracingEffects::context_ao(), 0, depth, p_normal_roughness, denoise_settings, rb->get_texture_slice(RB_SCOPE_SSAO, RB_FINAL, 0, 0), true);
	}

	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardClustered::_raytracing_process_reflections(RenderDataRD *p_render_data, RID p_normal_roughness) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;

	RENDER_TIMESTAMP("Ray Traced Reflections");
	RD::get_singleton()->draw_command_begin_label("Ray Traced Reflections");

	const RSE::ViewportRaytracingQuality quality = rt.quality[RSE::VIEWPORT_RAYTRACING_REFLECTIONS];

	RendererRD::RaytracingEffects::ReflectionSettings settings;
	RendererRD::RaytracingEffects::DenoiseSettings denoise_settings;
	switch (quality) {
		case RSE::VIEWPORT_RAYTRACING_QUALITY_LOW: {
			settings.samples = 1;
			settings.interleave = 2;
			denoise_settings.atrous_iterations = 2;
			denoise_settings.max_history = 8.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_MEDIUM: {
			settings.samples = 1;
			denoise_settings.atrous_iterations = 3;
			denoise_settings.max_history = 12.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_HIGH: {
			settings.samples = 2;
			denoise_settings.atrous_iterations = 3;
			denoise_settings.max_history = 16.0;
		} break;
		default: {
			settings.samples = 4;
			denoise_settings.atrous_iterations = 4;
			denoise_settings.max_history = 24.0;
		} break;
	}
	settings.closest_hit = quality >= RSE::VIEWPORT_RAYTRACING_QUALITY_HIGH;
	// A mirror must stay sharp: the filter only works where the history is short, and the signal term keeps edges.
	denoise_settings.signal_sigma = 0.25;
	denoise_settings.normal_power = 64.0;
	denoise_settings.young_history = 2.0;
	denoise_settings.firefly = 2.0;

	rt.effects->allocate_denoiser_buffers(rb, RendererRD::RaytracingEffects::context_reflections(), 1, RD::DATA_FORMAT_R16G16B16A16_SFLOAT);
	if (rt.ray_reconstruction || !rt.effects->has_history(rb, RendererRD::RaytracingEffects::context_reflections())) {
		settings.interleave = 1;
	}
	denoise_settings.interleave = settings.interleave;

	RID last_frame;
	if (rb->has_texture(RB_SCOPE_SSLF, RB_LAST_FRAME)) {
		last_frame = rb->get_texture(RB_SCOPE_SSLF, RB_LAST_FRAME);
	}

	if (rt.ray_reconstruction) {
		// Ray Reconstruction follows a reflection from how far its ray went.
		Ref<RenderBufferDataForwardClustered> rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
		if (rb_data.is_valid() && rb->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_RR_HIT_DISTANCE)) {
			settings.hit_distance_output = rb_data->get_rr_hit_distance(0);
		}
	}

	RID depth = rb->get_depth_texture(0);
	rt.effects->trace_reflections(rb, depth, p_normal_roughness, last_frame, settings);
	const RID final_texture = RendererRD::RaytracingEffects::get_final_texture(rb, RendererRD::RaytracingEffects::context_reflections());
	rt.effects->denoise(rb, RendererRD::RaytracingEffects::context_reflections(), 0, depth, p_normal_roughness, denoise_settings, final_texture, false);
	if (rt.ray_reconstruction) {
		// Ray Reconstruction wants a noisy estimate of one radiance, and a rough surface's reflection is not that: where a ray
		// finds a surface the pixel holds that surface's colour, and where it finds none it holds the probe's smooth lobe, so
		// the pixels alternate between two sources instead of scattering around one value. The network over-weights the
		// outliers: the road under the racing game's craft came out up to a quarter darker for seconds, and a scratch
		// scene's rough floor brighter, more the rougher the surface (TASKS.md trap 2.70-o). So the reflections go through
		// our denoiser first (above), and the noisy signal is mixed back in only near a mirror, whose rays all agree and
		// which the network keeps sharper than the filter does.
		rt.effects->mix_noisy_by_roughness(rb, RendererRD::RaytracingEffects::context_reflections(), 0, depth, p_normal_roughness, final_texture, 0.05f, 0.2f, denoise_settings.firefly);
	}

	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardClustered::_raytracing_process_gi(RenderDataRD *p_render_data, RID p_normal_roughness) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;

	RENDER_TIMESTAMP("Ray Traced Global Illumination");
	RD::get_singleton()->draw_command_begin_label("Ray Traced Global Illumination");

	const RSE::ViewportRaytracingQuality quality = rt.quality[RSE::VIEWPORT_RAYTRACING_GLOBAL_ILLUMINATION];

	RendererRD::RaytracingEffects::GISettings settings;
	settings.intensity = environment_get_ssil_intensity(p_render_data->environment);
	settings.max_distance = CLAMP(environment_get_ssil_radius(p_render_data->environment) * 4.0f, 2.0f, 100.0f);
	RendererRD::RaytracingEffects::DenoiseSettings denoise_settings;
	switch (quality) {
		case RSE::VIEWPORT_RAYTRACING_QUALITY_LOW: {
			settings.samples = 1;
			settings.interleave = 4;
			denoise_settings.atrous_iterations = 3;
			denoise_settings.max_history = 16.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_MEDIUM: {
			settings.samples = 1;
			settings.interleave = 2;
			denoise_settings.atrous_iterations = 3;
			denoise_settings.max_history = 24.0;
		} break;
		case RSE::VIEWPORT_RAYTRACING_QUALITY_HIGH: {
			settings.samples = 4;
			denoise_settings.atrous_iterations = 4;
			denoise_settings.max_history = 32.0;
		} break;
		default: {
			settings.samples = 8;
			denoise_settings.atrous_iterations = 4;
			denoise_settings.max_history = 48.0;
		} break;
	}
	settings.closest_hit = quality >= RSE::VIEWPORT_RAYTRACING_QUALITY_HIGH;
	denoise_settings.signal_sigma = 0.5;
	denoise_settings.normal_power = 16.0;
	denoise_settings.firefly = 2.0;

	rt.effects->allocate_denoiser_buffers(rb, RendererRD::RaytracingEffects::context_gi(), 1, RD::DATA_FORMAT_R16G16B16A16_SFLOAT);
	if (rt.ray_reconstruction || !rt.effects->has_history(rb, RendererRD::RaytracingEffects::context_gi())) {
		settings.interleave = 1;
	}
	denoise_settings.interleave = settings.interleave;

	RID last_frame;
	if (rb->has_texture(RB_SCOPE_SSLF, RB_LAST_FRAME)) {
		last_frame = rb->get_texture(RB_SCOPE_SSLF, RB_LAST_FRAME);
	}

	RID depth = rb->get_depth_texture(0);
	rt.effects->trace_gi(rb, depth, p_normal_roughness, last_frame, settings);
	if (rt.ray_reconstruction) {
		rt.effects->passthrough(rb, RendererRD::RaytracingEffects::context_gi(), 0, depth, p_normal_roughness, RendererRD::RaytracingEffects::get_final_texture(rb, RendererRD::RaytracingEffects::context_gi()), false, Rect2i(), denoise_settings.firefly);
	} else {
		rt.effects->denoise(rb, RendererRD::RaytracingEffects::context_gi(), 0, depth, p_normal_roughness, denoise_settings, RendererRD::RaytracingEffects::get_final_texture(rb, RendererRD::RaytracingEffects::context_gi()), false);
	}

	RD::get_singleton()->draw_command_end_label();
}
