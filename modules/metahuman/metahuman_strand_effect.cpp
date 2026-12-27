/**************************************************************************/
/*  metahuman_strand_effect.cpp                                           */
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

#include "metahuman_strand_effect.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "servers/rendering/rendering_server.h"

#ifdef RD_ENABLED
#include "shaders/metahuman_strand_raster.glsl.gen.h"
#include "shaders/metahuman_strand_resolve.glsl.gen.h"
#include "shaders/metahuman_strand_solid.glsl.gen.h"

#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_device.h"

namespace {

constexpr int SLICES = 4;
constexpr uint32_t MAX_SEGMENT_IDS = 1 << 24;
constexpr int RASTER_ROW_GROUPS = 1024;
// Depth behind a pixel's nearest hair where the first three slices end, meters.
const float SLICE_ENDS[3] = { 0.002f, 0.008f, 0.025f };
// Coverage of a pixel below which a segment's step draws nothing.
constexpr float MINIMUM_COVERAGE = 0.0005f;

enum RasterMode {
	RASTER_FRONT,
	RASTER_NEAR,
	RASTER_FAR,
	RASTER_MODE_MAX,
};

// The layouts of shaders/metahuman_strand_inc.glsl and the two shaders.
struct GPUInstance {
	float clip_from_object[16];
	float world_from_object[16];
	float motion_from_object[16]; // Clip without the jitter, this frame and last.
	float previous_motion_from_object[16];
	uint32_t ids[4];
	float shape[4];
	float atlas_offset[4];
	float atlas_scale[4];
	float grid_origin[4];
	float grid_extent[4];
	float head_center[4];
	float root_color[4];
	float tip_color[4];
	float variation_a[4];
	float variation_b[4];
	float hair_color[4];
	float white_color[4];
};
static_assert(sizeof(GPUInstance) == 464);

struct GPULight {
	float position_inv_range[4];
	float direction_type[4];
	float color_decay[4];
	float spot[4];
};

struct RasterPush {
	uint32_t instance;
	uint32_t count;
	uint32_t row;
	float pixels_per_meter;
	int32_t size[2];
	float depth_ab[2];
	float slices[4];
};

struct SolidPush {
	uint32_t pixels;
	uint32_t row;
	uint32_t pad[2];
};

struct ResolvePush {
	float world_from_clip[16];
	float camera_position[4];
	float ambient[4];
	int32_t size[2];
	uint32_t instance_count;
	uint32_t light_count;
	float depth_ab[2];
};

void _store(const Projection &p_projection, float *r_out) {
	for (int i = 0; i < 4; i++) {
		for (int j = 0; j < 4; j++) {
			r_out[i * 4 + j] = p_projection.columns[i][j];
		}
	}
}

void _store4(float *r_out, float p_x, float p_y, float p_z, float p_w) {
	r_out[0] = p_x;
	r_out[1] = p_y;
	r_out[2] = p_z;
	r_out[3] = p_w;
}

void _store_color(float *r_out, const Color &p_srgb, float p_w = 0.0f) {
	const Color linear = p_srgb.srgb_to_linear();
	_store4(r_out, linear.r, linear.g, linear.b, p_w);
}

} // namespace

// Everything on the RenderingDevice; made, used and freed on the render thread.
struct MetaHumanStrandGPU {
	MetahumanStrandRasterShaderRD raster_shader;
	MetahumanStrandResolveShaderRD resolve_shader;
	RID raster_version;
	RID resolve_version;
	RID raster_shaders[RASTER_MODE_MAX];
	RID raster_pipelines[RASTER_MODE_MAX];
	RID resolve_shader_rid;
	RID resolve_pipeline;
	MetahumanStrandSolidShaderRD solid_shader;
	RID solid_version;
	RID solid_shader_rid;
	RID solid_pipeline;
	RID nearest_sampler;
	RID linear_sampler;

	// The grooms in use, one after another in the point and attribute buffers and the density atlas.
	struct Groom {
		Ref<MetaHumanStrandData> data;
		int point_count = 0;
		uint32_t first_point = 0;
		Vector3 atlas_offset;
		Vector3 atlas_scale; // Atlas uvw per object unit.
		Vector3 grid_origin;
		Vector3 grid_extent;
	};
	LocalVector<Groom> grooms;
	RID points;
	RID attributes;
	RID density_atlas;

	RID instances;
	RID lights;
	Size2i screen_size;
	RID front;
	RID layers;
	RID solid; // A bit a pixel: the near slices hide what is behind.
	RID color; // What the renderer composites (RendererRD::StrandHairSource::Output).
	RID surface;

	MetaHumanStrandGPU() {
		RenderingDevice *rd = RD::get_singleton();
		Vector<String> raster_modes;
		raster_modes.push_back("\n#define MODE_FRONT\n");
		raster_modes.push_back("\n#define MODE_NEAR\n");
		raster_modes.push_back("\n#define MODE_FAR\n");
		raster_shader.initialize(raster_modes);
		raster_version = raster_shader.version_create();
		for (int i = 0; i < RASTER_MODE_MAX; i++) {
			raster_shaders[i] = raster_shader.version_get_shader(raster_version, i);
			if (raster_shaders[i].is_valid()) {
				raster_pipelines[i] = rd->compute_pipeline_create(raster_shaders[i]);
			}
		}
		Vector<String> resolve_modes;
		resolve_modes.push_back("");
		resolve_shader.initialize(resolve_modes);
		resolve_version = resolve_shader.version_create();
		resolve_shader_rid = resolve_shader.version_get_shader(resolve_version, 0);
		if (resolve_shader_rid.is_valid()) {
			resolve_pipeline = rd->compute_pipeline_create(resolve_shader_rid);
		}
		Vector<String> solid_modes;
		solid_modes.push_back("");
		solid_shader.initialize(solid_modes);
		solid_version = solid_shader.version_create();
		solid_shader_rid = solid_shader.version_get_shader(solid_version, 0);
		if (solid_shader_rid.is_valid()) {
			solid_pipeline = rd->compute_pipeline_create(solid_shader_rid);
		}
		RD::SamplerState state;
		nearest_sampler = rd->sampler_create(state);
		state.mag_filter = RD::SAMPLER_FILTER_LINEAR;
		state.min_filter = RD::SAMPLER_FILTER_LINEAR;
		state.repeat_u = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
		state.repeat_v = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
		state.repeat_w = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
		linear_sampler = rd->sampler_create(state);
		instances = rd->storage_buffer_create(sizeof(GPUInstance) * MetaHumanStrandEffect::MAX_INSTANCES);
		lights = rd->storage_buffer_create(sizeof(GPULight) * (MetaHumanStrandEffect::MAX_DIRECTIONAL_LIGHTS + MetaHumanStrandEffect::MAX_LOCAL_LIGHTS));
	}

	bool is_valid() const {
		return raster_pipelines[RASTER_FRONT].is_valid() && raster_pipelines[RASTER_NEAR].is_valid() && raster_pipelines[RASTER_FAR].is_valid() && solid_pipeline.is_valid() && resolve_pipeline.is_valid();
	}

	void _free(RID &r_rid) {
		if (r_rid.is_valid()) {
			RD::get_singleton()->free_rid(r_rid);
			r_rid = RID();
		}
	}

	~MetaHumanStrandGPU() {
		_free(points);
		_free(attributes);
		_free(density_atlas);
		_free(instances);
		_free(lights);
		_free(front);
		_free(layers);
		_free(solid);
		_free(color);
		_free(surface);
		_free(nearest_sampler);
		_free(linear_sampler);
		// The pipelines go with their shaders.
		raster_shader.version_free(raster_version);
		resolve_shader.version_free(resolve_version);
		solid_shader.version_free(solid_version);
	}

	const Groom *find(const Ref<MetaHumanStrandData> &p_data) const {
		for (const Groom &groom : grooms) {
			if (groom.data == p_data) {
				return &groom;
			}
		}
		return nullptr;
	}

	// Rebuilds the groom buffers when a groom that is not in them appears, or one has changed.
	void upload(const LocalVector<MetaHumanStrandEffect::Instance> &p_instances) {
		bool missing = false;
		for (const MetaHumanStrandEffect::Instance &instance : p_instances) {
			const Groom *groom = find(instance.data);
			missing = missing || groom == nullptr || groom->point_count != instance.data->get_point_count();
		}
		if (!missing) {
			return;
		}
		LocalVector<Ref<MetaHumanStrandData>> wanted;
		for (const MetaHumanStrandEffect::Instance &instance : p_instances) {
			if (!wanted.has(instance.data)) {
				wanted.push_back(instance.data);
			}
		}
		grooms.clear();
		PackedByteArray all_points;
		PackedByteArray all_attributes;
		Vector3i atlas(1, 1, 0);
		for (const Ref<MetaHumanStrandData> &data : wanted) {
			Groom groom;
			groom.data = data;
			groom.point_count = data->get_point_count();
			groom.first_point = all_attributes.size() / 4;
			all_points.append_array(data->get_points().to_byte_array());
			all_attributes.append_array(data->get_attributes().to_byte_array());
			const Ref<MetaHumanHairDensity> density = data->get_density();
			if (density.is_valid() && density->is_valid()) {
				const Vector3i size = density->get_size();
				atlas.x = MAX(atlas.x, size.x);
				atlas.y = MAX(atlas.y, size.y);
				groom.atlas_offset.z = atlas.z;
				groom.atlas_scale = Vector3(size) / density->get_extent();
				groom.grid_origin = density->get_origin();
				groom.grid_extent = density->get_extent();
				atlas.z += size.z + 1;
			}
			grooms.push_back(groom);
		}
		atlas.z = MAX(atlas.z, 2);
		atlas.x = MAX(atlas.x, 2);
		atlas.y = MAX(atlas.y, 2);

		PackedByteArray voxels;
		voxels.resize_initialized(int64_t(atlas.x) * atlas.y * atlas.z * 2);
		for (Groom &groom : grooms) {
			const Ref<MetaHumanHairDensity> density = groom.data->get_density();
			if (density.is_valid() && density->is_valid()) {
				const Vector3i size = density->get_size();
				const PackedByteArray data = density->get_data();
				const int z0 = int(groom.atlas_offset.z);
				for (int z = 0; z < size.z; z++) {
					for (int y = 0; y < size.y; y++) {
						memcpy(voxels.ptrw() + ((size_t(z0 + z) * atlas.y + y) * atlas.x) * 2, data.ptr() + (size_t(z) * size.y + y) * size.x * 2, size.x * 2);
					}
				}
			}
			groom.atlas_offset /= Vector3(atlas);
			groom.atlas_scale /= Vector3(atlas);
		}

		RenderingDevice *rd = RD::get_singleton();
		_free(points);
		_free(attributes);
		_free(density_atlas);
		points = rd->storage_buffer_create(all_points.size(), all_points);
		attributes = rd->storage_buffer_create(all_attributes.size(), all_attributes);
		RD::TextureFormat format;
		format.texture_type = RD::TEXTURE_TYPE_3D;
		format.format = RD::DATA_FORMAT_R16_SFLOAT;
		format.width = atlas.x;
		format.height = atlas.y;
		format.depth = atlas.z;
		format.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_UPDATE_BIT;
		density_atlas = rd->texture_create(format, RD::TextureView(), Vector<Vector<uint8_t>>({ voxels }));
	}

	void resize_screen(const Size2i &p_size) {
		if (p_size == screen_size) {
			return;
		}
		_free(front);
		_free(layers);
		_free(solid);
		_free(color);
		_free(surface);
		screen_size = p_size;
		RD::TextureFormat format;
		format.width = p_size.x;
		format.height = p_size.y;
		format.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		format.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		color = RD::get_singleton()->texture_create(format, RD::TextureView());
		format.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
		surface = RD::get_singleton()->texture_create(format, RD::TextureView());
		front = RD::get_singleton()->storage_buffer_create(p_size.x * p_size.y * 4);
		layers = RD::get_singleton()->storage_buffer_create(p_size.x * p_size.y * 4 * SLICES * 2);
		solid = RD::get_singleton()->storage_buffer_create((p_size.x * p_size.y + 31) / 32 * 4);
	}
};

namespace {

void _free_gpu(uint64_t p_gpu) {
	memdelete(reinterpret_cast<MetaHumanStrandGPU *>(p_gpu));
}

} // namespace
#endif // RD_ENABLED

float MetaHumanStrandEffect::decimation_share(float p_pixel_size, float p_full_detail_pixel_size, float p_minimum) {
	return CLAMP(p_full_detail_pixel_size / MAX(p_pixel_size, 1e-9f), p_minimum, 1.0f);
}

void MetaHumanStrandEffect::set_frame(const Frame &p_frame) {
	MutexLock lock(mutex);
	frame = p_frame;
}

Dictionary MetaHumanStrandEffect::get_statistics() {
	MutexLock lock(mutex);
	return statistics.duplicate();
}

#ifdef RD_ENABLED
bool MetaHumanStrandEffect::draw(const RendererRD::StrandHairSource::Input &p_input, RendererRD::StrandHairSource::Output &r_output) {
	RenderingDevice *rd = RD::get_singleton();
	const Size2i size = p_input.size;
	if (size.x <= 0 || size.y <= 0) {
		return false;
	}
	Frame current;
	{
		MutexLock lock(mutex);
		current = frame;
	}
	Projection projection = p_input.projection;
	// Perspective only.
	if (projection.columns[2][3] == 0.0) {
		return false;
	}
	if (projection.columns[1][1] < 0.0) {
		// The renderer's projection is flipped for Vulkan; the shaders take Y up.
		Projection flip;
		flip.columns[1][1] = -1.0;
		projection = flip * projection;
	}
	const Transform3D camera = p_input.camera;
	const Projection clip_from_world = projection * Projection(camera.affine_inverse());
	const float pixels_per_meter = projection.columns[1][1] * 0.5f * size.y;

	// Heads on screen, nearest first.
	struct Visible {
		uint32_t index;
		float distance;
		float radius;
		bool operator<(const Visible &p_other) const { return distance < p_other.distance; }
	};
	LocalVector<Visible> visible;
	const float side = MAX(projection.columns[0][0], projection.columns[1][1]);
	for (uint32_t i = 0; i < current.instances.size(); i++) {
		const Instance &instance = current.instances[i];
		if (instance.data.is_null() || !instance.data->is_valid()) {
			continue;
		}
		const AABB aabb = instance.data->get_aabb();
		const Vector3 center = instance.transform.xform(aabb.get_center());
		const float radius = aabb.size.length() * 0.5f * instance.transform.basis.get_scale().abs()[instance.transform.basis.get_scale().abs().max_axis_index()];
		const Vector4 clip = clip_from_world.xform(Vector4(center.x, center.y, center.z, 1.0));
		const float margin = radius * side;
		if (clip.w < -radius || Math::abs(clip.x) > clip.w + margin || Math::abs(clip.y) > clip.w + margin) {
			continue;
		}
		visible.push_back({ i, float(center.distance_to(camera.origin)), radius });
	}
	visible.sort();
	if (visible.size() > MAX_INSTANCES) {
		visible.resize(MAX_INSTANCES);
	}
	if (visible.is_empty()) {
		MutexLock lock(mutex);
		statistics.clear();
		return false;
	}

	if (!gpu) {
		gpu = memnew(MetaHumanStrandGPU);
	}
	if (!gpu->is_valid()) {
		return false;
	}
	LocalVector<Instance> drawn_instances;
	for (const Visible &v : visible) {
		drawn_instances.push_back(current.instances[v.index]);
	}
	gpu->upload(drawn_instances);
	gpu->resize_screen(size);

	LocalVector<GPUInstance> instances;
	LocalVector<uint32_t> counts;
	uint32_t next_id = 0;
	uint64_t segments = 0;
	for (uint32_t i = 0; i < visible.size(); i++) {
		const Instance &instance = drawn_instances[i];
		const Ref<MetaHumanStrandData> &data = instance.data;
		const MetaHumanStrandGPU::Groom *groom = gpu->find(data);
		ERR_FAIL_NULL_V(groom, false);
		const float pixel = MAX(visible[i].distance - visible[i].radius, 0.05f) / pixels_per_meter;
		float share = 1.0f;
		const int count = data->get_point_count_for_share(decimation_share(pixel, decimation_pixel_size, decimation_minimum), &share);
		if (next_id + uint32_t(count) > MAX_SEGMENT_IDS) {
			break; // The farthest heads go without.
		}
		GPUInstance out = {};
		_store(clip_from_world * Projection(instance.transform), out.clip_from_object);
		_store(Projection(instance.transform), out.world_from_object);
		_store(p_input.view_projection_unjittered * Projection(instance.transform), out.motion_from_object);
		_store(p_input.previous_view_projection_unjittered * Projection(instance.previous_transform), out.previous_motion_from_object);
		out.ids[0] = groom->first_point;
		out.ids[1] = next_id;
		out.ids[2] = count;
		out.ids[3] = groom->point_count;
		_store4(out.shape, data->get_width_scale() / share, 1.0f / Math::sqrt(share), data->get_root_scale(), data->get_tip_scale());
		_store4(out.atlas_offset, groom->atlas_offset.x, groom->atlas_offset.y, groom->atlas_offset.z, data->get_root_darkening());
		_store4(out.atlas_scale, groom->atlas_scale.x, groom->atlas_scale.y, groom->atlas_scale.z, data->get_scatter());
		_store4(out.grid_origin, groom->grid_origin.x, groom->grid_origin.y, groom->grid_origin.z, data->get_roughness());
		_store4(out.grid_extent, groom->grid_extent.x, groom->grid_extent.y, groom->grid_extent.z, data->get_specular());
		const Vector3 center = data->get_aabb().get_center();
		_store4(out.head_center, center.x, center.y, center.z, data->get_white_amount());
		_store_color(out.root_color, data->get_root_color());
		_store_color(out.tip_color, data->get_tip_color());
		_store_color(out.variation_a, data->get_variation_a());
		_store_color(out.variation_b, data->get_variation_b());
		_store_color(out.hair_color, data->get_hair_color());
		_store_color(out.white_color, data->get_white_color());
		instances.push_back(out);
		counts.push_back(count);
		next_id += count;
		segments += count - int64_t(share * data->get_strand_count());
	}
	if (instances.is_empty()) {
		return false;
	}
	rd->buffer_update(gpu->instances, 0, instances.size() * sizeof(GPUInstance), instances.ptr());

	LocalVector<GPULight> lights;
	for (const Light &light : current.lights) {
		if (lights.size() >= MAX_DIRECTIONAL_LIGHTS + MAX_LOCAL_LIGHTS) {
			break;
		}
		GPULight out = {};
		_store4(out.position_inv_range, light.position.x, light.position.y, light.position.z, 1.0f / MAX(light.range, 0.001f));
		_store4(out.direction_type, light.direction.x, light.direction.y, light.direction.z, light.type);
		_store4(out.color_decay, light.color.r, light.color.g, light.color.b, light.decay);
		_store4(out.spot, Math::cos(Math::deg_to_rad(light.spot_angle)), 1.0f / MAX(light.spot_attenuation, 0.001f), 0.0f, 0.0f);
		lights.push_back(out);
	}
	if (!lights.is_empty()) {
		rd->buffer_update(gpu->lights, 0, lights.size() * sizeof(GPULight), lights.ptr());
	}

	rd->buffer_clear(gpu->front, 0, size.x * size.y * 4);
	rd->buffer_clear(gpu->layers, 0, size.x * size.y * 4 * SLICES * 2);

	const RID depth = p_input.depth;

	LocalVector<RD::Uniform> raster_uniforms;
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, gpu->points));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, gpu->attributes));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, gpu->instances));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, gpu->front));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, gpu->layers));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 5, Vector<RID>({ gpu->nearest_sampler, depth })));

	RasterPush push = {};
	push.row = RASTER_ROW_GROUPS * 64;
	push.pixels_per_meter = pixels_per_meter;
	push.size[0] = size.x;
	push.size[1] = size.y;
	// Scene depth d is -P22 + P32 / w.
	push.depth_ab[0] = projection.columns[2][2];
	push.depth_ab[1] = projection.columns[3][2];
	push.slices[0] = SLICE_ENDS[0];
	push.slices[1] = SLICE_ENDS[1];
	push.slices[2] = SLICE_ENDS[2];
	push.slices[3] = MINIMUM_COVERAGE;

	static const char *mode_names[RASTER_MODE_MAX] = { "MetaHuman strands: front", "MetaHuman strands: near", "MetaHuman strands: far" };
	for (int mode = 0; mode < RASTER_MODE_MAX; mode++) {
		rd->capture_timestamp(mode_names[mode]);
		if (mode == RASTER_FAR) {
			// Every word is written, so nothing to clear.
			const LocalVector<RD::Uniform> solid_uniforms = { RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, gpu->layers), RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, gpu->solid) };
			const SolidPush solid_push = { uint32_t(size.x * size.y), RASTER_ROW_GROUPS * 64, {} };
			const uint32_t groups = Math::division_round_up(Math::division_round_up(solid_push.pixels, 32u), 64u);
			const RD::ComputeListID solid_list = rd->compute_list_begin();
			rd->compute_list_bind_compute_pipeline(solid_list, gpu->solid_pipeline);
			rd->compute_list_bind_uniform_set(solid_list, UniformSetCacheRD::get_singleton()->get_cache_vec(gpu->solid_shader_rid, 0, solid_uniforms), 0);
			rd->compute_list_set_push_constant(solid_list, &solid_push, sizeof(SolidPush));
			rd->compute_list_dispatch(solid_list, MIN(groups, uint32_t(RASTER_ROW_GROUPS)), Math::division_round_up(groups, uint32_t(RASTER_ROW_GROUPS)), 1);
			rd->compute_list_end();
		}
		LocalVector<RD::Uniform> uniforms;
		for (const RD::Uniform &uniform : raster_uniforms) {
			uniforms.push_back(uniform);
		}
		if (mode == RASTER_FAR) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 6, gpu->solid));
		}
		const RD::ComputeListID list = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(list, gpu->raster_pipelines[mode]);
		rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(gpu->raster_shaders[mode], 0, uniforms), 0);
		for (uint32_t i = 0; i < instances.size(); i++) {
			push.instance = i;
			// The far slices' run draws half the strands (see COVERAGE_WEIGHT in the shader).
			// Fewer strands for the front depth and, fewer still, for the far slices: a prefix of the points is
			// spread over the head, and the far run weighs its strands up.
			push.count = mode == RASTER_NEAR ? counts[i] : Math::division_round_up(counts[i], mode == RASTER_FRONT ? 2u : 4u);
			const uint32_t groups = Math::division_round_up(push.count, 64u);
			rd->compute_list_set_push_constant(list, &push, sizeof(RasterPush));
			rd->compute_list_dispatch(list, MIN(groups, uint32_t(RASTER_ROW_GROUPS)), Math::division_round_up(groups, uint32_t(RASTER_ROW_GROUPS)), 1);
		}
		rd->compute_list_end();
	}

	ResolvePush resolve = {};
	_store(clip_from_world.inverse(), resolve.world_from_clip);
	_store4(resolve.camera_position, camera.origin.x, camera.origin.y, camera.origin.z, 1.0f);
	_store4(resolve.ambient, current.ambient.r, current.ambient.g, current.ambient.b, 1.0f);
	resolve.size[0] = size.x;
	resolve.size[1] = size.y;
	resolve.instance_count = instances.size();
	resolve.light_count = lights.size();
	resolve.depth_ab[0] = push.depth_ab[0];
	resolve.depth_ab[1] = push.depth_ab[1];

	LocalVector<RD::Uniform> resolve_uniforms;
	for (int i = 0; i < 5; i++) {
		resolve_uniforms.push_back(raster_uniforms[i]);
	}
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, gpu->lights));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 6, gpu->color));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 7, Vector<RID>({ gpu->linear_sampler, gpu->density_atlas })));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 8, gpu->surface));

	rd->capture_timestamp("MetaHuman strands: resolve");
	const RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, gpu->resolve_pipeline);
	rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(gpu->resolve_shader_rid, 0, resolve_uniforms), 0);
	rd->compute_list_set_push_constant(list, &resolve, sizeof(ResolvePush));
	rd->compute_list_dispatch_threads(list, size.x, size.y, 1);
	rd->compute_list_end();
	rd->capture_timestamp("MetaHuman strands: end");

	r_output.color = gpu->color;
	r_output.surface = gpu->surface;

	MutexLock lock(mutex);
	statistics["instances"] = instances.size();
	statistics["segments"] = segments;
	statistics["lights"] = lights.size();
	return true;
}

namespace {

// The renderer's view of the effects: which one draws each render target.
class StrandSource : public RendererRD::StrandHairSource {
	Mutex mutex;
	HashMap<RID, Ref<MetaHumanStrandEffect>> effects;

	Ref<MetaHumanStrandEffect> _find(RID p_render_target) {
		MutexLock lock(mutex);
		const Ref<MetaHumanStrandEffect> *effect = effects.getptr(p_render_target);
		return effect ? *effect : Ref<MetaHumanStrandEffect>();
	}

public:
	void attach(RID p_render_target, const Ref<MetaHumanStrandEffect> &p_effect) {
		MutexLock lock(mutex);
		if (p_effect.is_valid()) {
			effects[p_render_target] = p_effect;
		} else {
			effects.erase(p_render_target);
		}
	}

	virtual bool has_hair(RID p_render_target) override { return _find(p_render_target).is_valid(); }

	virtual bool draw(const Input &p_input, Output &r_output) override {
		const Ref<MetaHumanStrandEffect> effect = _find(p_input.render_target);
		return effect.is_valid() && effect->draw(p_input, r_output);
	}

	~StrandSource() {
		if (get_singleton() == this) {
			set_singleton(nullptr);
		}
	}
};

} // namespace
#endif // RD_ENABLED

void MetaHumanStrandEffect::attach(RID p_render_target, const Ref<MetaHumanStrandEffect> &p_effect) {
#ifdef RD_ENABLED
	static StrandSource source;
	source.attach(p_render_target, p_effect);
	if (p_effect.is_valid()) {
		RendererRD::StrandHairSource::set_singleton(&source);
	}
#endif
}

void MetaHumanStrandEffect::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_decimation_pixel_size", "size"), &MetaHumanStrandEffect::set_decimation_pixel_size);
	ClassDB::bind_method(D_METHOD("get_decimation_pixel_size"), &MetaHumanStrandEffect::get_decimation_pixel_size);
	ClassDB::bind_method(D_METHOD("set_decimation_minimum", "share"), &MetaHumanStrandEffect::set_decimation_minimum);
	ClassDB::bind_method(D_METHOD("get_decimation_minimum"), &MetaHumanStrandEffect::get_decimation_minimum);
	ClassDB::bind_method(D_METHOD("get_statistics"), &MetaHumanStrandEffect::get_statistics);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "decimation_pixel_size", PROPERTY_HINT_RANGE, "0.0001,0.01,0.0001,suffix:m"), "set_decimation_pixel_size", "get_decimation_pixel_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "decimation_minimum", PROPERTY_HINT_RANGE, "0.01,1,0.01"), "set_decimation_minimum", "get_decimation_minimum");
}

MetaHumanStrandEffect::MetaHumanStrandEffect() {
}

MetaHumanStrandEffect::~MetaHumanStrandEffect() {
#ifdef RD_ENABLED
	if (gpu) {
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp_static(&_free_gpu).bind(uint64_t(reinterpret_cast<uintptr_t>(gpu))));
	}
#endif
}
