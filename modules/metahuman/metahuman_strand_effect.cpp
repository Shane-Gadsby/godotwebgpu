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
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "servers/rendering/rendering_server.h"

// Outside RD_ENABLED: pixel_scale() is in builds without a RenderingDevice (the WebGL 2 template) too.
static constexpr int SLICES = 4;

#ifdef RD_ENABLED
#include "shaders/metahuman_strand_raster.glsl.gen.h"
#include "shaders/metahuman_strand_resolve.glsl.gen.h"
#include "shaders/metahuman_strand_shadow.glsl.gen.h"
#include "shaders/metahuman_strand_solid.glsl.gen.h"
#include "shaders/metahuman_strand_upsample.glsl.gen.h"

#include "servers/rendering/renderer_rd/effects/strand_hair.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_device.h"

namespace {

// The largest storage buffer binding every WebGPU device has.
constexpr uint64_t WEB_MAX_BUFFER_BYTES = 128 * 1024 * 1024;
constexpr uint32_t MAX_SEGMENT_IDS = 1 << 24;
// The most rows, and columns, a texture has on every device (WebGPU's limit).
constexpr int GUIDE_TEXTURE_SIZE = 8192;
constexpr int RASTER_ROW_GROUPS = 1024;
// Depth behind a pixel's nearest hair where the first three slices end, meters.
const float SLICE_ENDS[3] = { 0.002f, 0.008f, 0.025f };
// Coverage of a pixel below which a segment's step draws nothing.
constexpr float MINIMUM_COVERAGE = 0.0005f;
// The share of the scalp's strands the low tier draws of those the others would at its resolution, each drawn as
// much wider. Face hair keeps them all: it is small, and brows and lashes break up without.
constexpr float LOW_STRAND_SHARE = 0.2f;

enum RasterMode {
	RASTER_FRONT,
	RASTER_NEAR,
	RASTER_FAR,
	RASTER_MODE_MAX,
};

// The layouts of shaders/metahuman_strand_inc.glsl and the two shaders.
struct GPUInstance {
	float clip_from_object[16];
	float view_from_object[16];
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
	uint32_t guides[4]; // Guide texture row now and before, points a guide, offset of the guide words.
	uint32_t store[4]; // Where the attribute words start in the geometry buffer, in uvec4s; the fade, as float bits.
};
static_assert(sizeof(GPUInstance) == 496);
// The instances are a uniform buffer, at most 64 KiB on the web.
static_assert(sizeof(GPUInstance) * MetaHumanStrandEffect::MAX_INSTANCES <= 65536);

struct RasterPush {
	uint32_t instance;
	uint32_t count;
	uint32_t row;
	float pixels_per_meter;
	int32_t size[2];
	float depth_ab[2];
	float slices[4];
	uint32_t pixel_scale;
	uint32_t low; // The low tier: one run, see the shader.
	float nearest_depth; // Of the instance, meters: what the low tier orders its segments from.
	float depth_range;
};

struct UpsamplePush {
	int32_t size[2];
	int32_t hair_size[2];
	uint32_t scale;
	uint32_t pad[3];
};

struct ShadowPush {
	float clip_from_world[16];
	uint32_t instance;
	uint32_t count;
	uint32_t row;
	float texels_per_meter;
	int32_t size[2];
	uint32_t pad[2];
};
static_assert(sizeof(ShadowPush) == 96);

struct SolidPush {
	uint32_t pixels;
	uint32_t row;
	uint32_t pad[2];
};

// The resolve shader's uniform buffer.
struct ResolveFrame {
	float view_from_clip[16];
	float world_from_view[16];
	float ambient[4];
	int32_t size[2];
	uint32_t instance_count;
	uint32_t directional_light_count;
	float depth_ab[2];
	uint32_t cluster_shift;
	uint32_t cluster_width;
	uint32_t cluster_type_size;
	uint32_t max_cluster_element_count_div_32;
	float inv_z_far;
	uint32_t flags;
	float fog_color_density[4];
	float fog_height[4];
	float fog_shape[4];
	float sky_from_view[16];
	float sky[4];
	float probes[4];
};
static_assert(sizeof(ResolveFrame) == 336);

// The resolve shader's variants: what the frame has besides the environment and the point lights.
enum ResolveMode {
	RESOLVE_AREA_LIGHTS = 1,
	RESOLVE_PROBES = 2,
	RESOLVE_MODE_MAX = 4,
};

constexpr uint32_t FLAG_FOG = 1;
constexpr uint32_t FLAG_DEPTH_FOG = 2;
constexpr uint32_t FLAG_VOLUMETRIC_FOG = 4;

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

// The pass's shaders, one version each. The running pass compiles them; the export's shader bake only needs
// the versions to exist (MetaHumanStrandEffect::set_shaders_for_bake()).
struct MetaHumanStrandShaders {
	MetahumanStrandRasterShaderRD raster_shader;
	MetahumanStrandResolveShaderRD resolve_shader;
	MetahumanStrandSolidShaderRD solid_shader;
	RID raster_version;
	RID resolve_version;
	RID solid_version;
	MetahumanStrandUpsampleShaderRD upsample_shader;
	RID upsample_version;
	MetahumanStrandShadowShaderRD shadow_shader;
	RID shadow_version;

	MetaHumanStrandShaders() {
		Vector<String> raster_modes;
		raster_modes.push_back("\n#define MODE_FRONT\n");
		raster_modes.push_back("\n#define MODE_NEAR\n");
		raster_modes.push_back("\n#define MODE_FAR\n");
		raster_shader.initialize(raster_modes);
		raster_version = raster_shader.version_create();
		Vector<String> resolve_modes;
		resolve_modes.push_back("");
		resolve_modes.push_back("\n#define MODE_AREA_LIGHTS\n");
		resolve_modes.push_back("\n#define MODE_PROBES\n");
		resolve_modes.push_back("\n#define MODE_AREA_LIGHTS\n#define MODE_PROBES\n");
		resolve_shader.initialize(resolve_modes);
		resolve_version = resolve_shader.version_create();
		Vector<String> solid_modes;
		solid_modes.push_back("");
		solid_shader.initialize(solid_modes);
		solid_version = solid_shader.version_create();
		upsample_shader.initialize(solid_modes);
		upsample_version = upsample_shader.version_create();
		shadow_shader.initialize(solid_modes);
		shadow_version = shadow_shader.version_create();
	}

	~MetaHumanStrandShaders() {
		raster_shader.version_free(raster_version);
		resolve_shader.version_free(resolve_version);
		solid_shader.version_free(solid_version);
		upsample_shader.version_free(upsample_version);
		shadow_shader.version_free(shadow_version);
	}
};

namespace {

void _free_rid(RID &r_rid) {
	if (r_rid.is_valid()) {
		RD::get_singleton()->free_rid(r_rid);
		r_rid = RID();
	}
}

} // namespace

// What every viewport draws from: the shaders, pipelines, samplers and the grooms' buffers. Made, used and freed
// on the render thread.
struct MetaHumanStrandShared {
	MetaHumanStrandShaders shaders;
	RID raster_shaders[RASTER_MODE_MAX];
	RID raster_pipelines[RASTER_MODE_MAX];
	// Compiled when a frame first needs them.
	RID resolve_shaders[RESOLVE_MODE_MAX];
	RID resolve_pipelines[RESOLVE_MODE_MAX];
	RID solid_shader_rid;
	RID solid_pipeline;
	RID upsample_shader_rid;
	RID upsample_pipeline;
	// Compiled when a light first needs it.
	RID shadow_shader_rid;
	RID shadow_pipeline;
	RID nearest_sampler;
	RID linear_sampler;
	RID mipmap_sampler; // For the area light and reflection atlases.

	// The grooms on the card. Each has its points at first_point of the geometry buffer's points, attribute words
	// and guide words, and its own layers of the density atlas.
	struct Groom {
		Ref<MetaHumanStrandData> data;
		uint64_t revision = 0;
		int point_count = 0;
		uint32_t first_point = 0;
		Vector3 atlas_offset;
		Vector3 atlas_scale; // Atlas uvw per object unit.
		Vector3 grid_origin;
		Vector3 grid_extent;
	};
	LocalVector<Groom> grooms;
	MetaHumanStrandRanges ranges; // Of the geometry buffer, in points.
	// See metahuman_strand_inc.glsl: a point each for ranges' capacity, then their attribute words, then their
	// guide words. So the capacity is where the attribute words start and how far the guide words are after them.
	RID geometry;
	RID density_atlas;

	MetaHumanStrandShared() {
		RenderingDevice *rd = RD::get_singleton();
		for (int i = 0; i < RASTER_MODE_MAX; i++) {
			raster_shaders[i] = shaders.raster_shader.version_get_shader(shaders.raster_version, i);
			if (raster_shaders[i].is_valid()) {
				raster_pipelines[i] = rd->compute_pipeline_create(raster_shaders[i]);
			}
		}
		solid_shader_rid = shaders.solid_shader.version_get_shader(shaders.solid_version, 0);
		if (solid_shader_rid.is_valid()) {
			solid_pipeline = rd->compute_pipeline_create(solid_shader_rid);
		}
		upsample_shader_rid = shaders.upsample_shader.version_get_shader(shaders.upsample_version, 0);
		if (upsample_shader_rid.is_valid()) {
			upsample_pipeline = rd->compute_pipeline_create(upsample_shader_rid);
		}
		RD::SamplerState state;
		nearest_sampler = rd->sampler_create(state);
		state.mag_filter = RD::SAMPLER_FILTER_LINEAR;
		state.min_filter = RD::SAMPLER_FILTER_LINEAR;
		state.repeat_u = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
		state.repeat_v = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
		state.repeat_w = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
		linear_sampler = rd->sampler_create(state);
		state.mip_filter = RD::SAMPLER_FILTER_LINEAR;
		mipmap_sampler = rd->sampler_create(state);
	}

	RID resolve_pipeline(int p_mode) {
		if (resolve_shaders[p_mode].is_null()) {
			resolve_shaders[p_mode] = shaders.resolve_shader.version_get_shader(shaders.resolve_version, p_mode);
			if (resolve_shaders[p_mode].is_valid()) {
				resolve_pipelines[p_mode] = RD::get_singleton()->compute_pipeline_create(resolve_shaders[p_mode]);
			}
		}
		return resolve_pipelines[p_mode];
	}

	bool is_valid() const {
		return raster_pipelines[RASTER_FRONT].is_valid() && raster_pipelines[RASTER_NEAR].is_valid() && raster_pipelines[RASTER_FAR].is_valid() && solid_pipeline.is_valid() && upsample_pipeline.is_valid();
	}

	~MetaHumanStrandShared() {
		_free_rid(geometry);
		_free_rid(density_atlas);
		_free_rid(nearest_sampler);
		_free_rid(linear_sampler);
		_free_rid(mipmap_sampler);
		// The pipelines go with their shaders, which `shaders` frees.
	}

	const Groom *find(const Ref<MetaHumanStrandData> &p_data) const {
		for (const Groom &groom : grooms) {
			if (groom.data == p_data) {
				return &groom;
			}
		}
		return nullptr;
	}

	// Room for p_count more points. The grooms already there are copied across on the card.
	void _grow(uint32_t p_count) {
		RenderingDevice *rd = RD::get_singleton();
		const uint32_t old_capacity = ranges.get_capacity();
		const uint64_t needed = uint64_t(old_capacity) - ranges.get_free_at_end() + p_count;
		// A quarter spare, so that the next groom need not move these; on the web not past what a binding holds.
		uint64_t capacity = needed + needed / 4;
		if (OS::get_singleton()->has_feature("web")) {
			capacity = MAX(needed, MIN(capacity, WEB_MAX_BUFFER_BYTES / 24));
		}
		capacity = (capacity + 3) & ~uint64_t(3);
		const RID grown = rd->storage_buffer_create(uint32_t(capacity * 24));
		if (geometry.is_valid()) {
			rd->buffer_copy(geometry, grown, 0, 0, old_capacity * 16);
			rd->buffer_copy(geometry, grown, old_capacity * 16, capacity * 16, old_capacity * 4);
			rd->buffer_copy(geometry, grown, old_capacity * 20, capacity * 20, old_capacity * 4);
			rd->free_rid(geometry);
		}
		geometry = grown;
		ranges.grow(capacity);
	}

	// Writes the grooms of p_instances that are not on the card yet, and drops those nothing else holds any
	// more. A groom stays while its resource is loaded, so that another copy of a character costs nothing.
	void upload(const LocalVector<MetaHumanStrandEffect::Instance> &p_instances) {
		bool changed = false;
		for (uint32_t i = 0; i < grooms.size();) {
			const Groom &groom = grooms[i];
			if (groom.data->get_reference_count() == 1 || groom.revision != groom.data->get_revision()) {
				ranges.release(groom.first_point, groom.point_count);
				grooms.remove_at(i);
				changed = true;
			} else {
				i++;
			}
		}
		LocalVector<Ref<MetaHumanStrandData>> wanted;
		for (const MetaHumanStrandEffect::Instance &instance : p_instances) {
			if (instance.data.is_valid() && instance.data->is_valid() && find(instance.data) == nullptr && !wanted.has(instance.data)) {
				wanted.push_back(instance.data);
			}
		}
		for (const Ref<MetaHumanStrandData> &data : wanted) {
			Groom groom;
			groom.data = data;
			groom.revision = data->get_revision();
			groom.point_count = data->get_point_count();
			groom.first_point = ranges.allocate(groom.point_count);
			if (groom.first_point == UINT32_MAX) {
				// Once for all of them that are still to come.
				uint32_t rest = 0;
				for (uint32_t i = wanted.find(data); i < wanted.size(); i++) {
					rest += wanted[i]->get_point_count();
				}
				_grow(rest);
				groom.first_point = ranges.allocate(groom.point_count);
				ERR_FAIL_COND(groom.first_point == UINT32_MAX);
			}
			RenderingDevice *rd = RD::get_singleton();
			const uint32_t capacity = ranges.get_capacity();
			const PackedFloat32Array points = data->get_points();
			const PackedInt32Array attributes = data->get_attributes();
			const PackedInt32Array guides = data->get_guide_words();
			rd->buffer_update(geometry, groom.first_point * 16, groom.point_count * 16, points.ptr());
			rd->buffer_update(geometry, capacity * 16 + groom.first_point * 4, groom.point_count * 4, attributes.ptr());
			rd->buffer_update(geometry, capacity * 20 + groom.first_point * 4, groom.point_count * 4, guides.ptr());
			grooms.push_back(groom);
			changed = true;
		}
		if (!changed) {
			return;
		}
		if (grooms.is_empty()) {
			_free_rid(geometry);
			_free_rid(density_atlas);
			ranges.clear();
			return;
		}
		_build_density_atlas();
	}

	// One texture of all the grooms' density grids, a layer apart: it is small beside the points (a byte or two
	// a point), so it is made again when the grooms change.
	void _build_density_atlas() {
		Vector3i atlas(1, 1, 0);
		for (Groom &groom : grooms) {
			const Ref<MetaHumanHairDensity> density = groom.data->get_density();
			groom.atlas_offset = Vector3();
			groom.atlas_scale = Vector3();
			groom.grid_origin = Vector3();
			groom.grid_extent = Vector3();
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

		_free_rid(density_atlas);
		RD::TextureFormat format;
		format.texture_type = RD::TEXTURE_TYPE_3D;
		format.format = RD::DATA_FORMAT_R16_SFLOAT;
		format.width = atlas.x;
		format.height = atlas.y;
		format.depth = atlas.z;
		format.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_UPDATE_BIT;
		density_atlas = RD::get_singleton()->texture_create(format, RD::TextureView(), Vector<Vector<uint8_t>>({ voxels }));
	}
};

// One viewport's buffers and textures; made, used and freed on the render thread.
struct MetaHumanStrandGPU {
	MetaHumanStrandShared &shared;
	// The cascades have their own instances, as they hold every head, on screen or not.
	RID shadow_instances;
	RID shadow_depths;
	uint32_t shadow_depth_texels = 0;
	// The hair brought to the screen's size, when it is drawn smaller.
	Size2i upsample_size;
	RID upsampled_color;
	RID upsampled_surface;

	RID instances;
	RID frame; // ResolveFrame.
	// A view of the roughest level of the sky's radiance, and what it is a view of.
	RID sky_source;
	RID sky_view;
	// Every head's guides, made once a frame for the cascades and the view; where each instance's rows are, and
	// the frame's number they are of.
	RID guide_texture;
	Size2i guide_size;
	LocalVector<Vector3i> guide_rows;
	uint64_t guide_serial = 0;
	PackedByteArray guide_texels; // Kept, so that it is not made and cleared again every frame.
	Size2i screen_size;
	RID front;
	RID layers;
	RID solid; // A bit a pixel: the near slices hide what is behind.
	RID color; // What the renderer composites (RendererRD::StrandHairSource::Output).
	RID surface;

	explicit MetaHumanStrandGPU(MetaHumanStrandShared &p_shared) :
			shared(p_shared) {
		RenderingDevice *rd = RD::get_singleton();
		instances = rd->uniform_buffer_create(sizeof(GPUInstance) * MetaHumanStrandEffect::MAX_INSTANCES);
		frame = rd->uniform_buffer_create(sizeof(ResolveFrame));
	}

	void _free(RID &r_rid) {
		_free_rid(r_rid);
	}

	~MetaHumanStrandGPU() {
		_free(instances);
		_free(frame);
		_free(guide_texture);
		_free(front);
		_free(layers);
		_free(solid);
		_free(color);
		_free(surface);
		_free(upsampled_color);
		_free(upsampled_surface);
		_free(shadow_instances);
		_free(shadow_depths);
	}

	// The radiance level used for ambient light as a plain 2D texture, whichever way the sky holds its
	// roughness. RenderingDevice frees the view with its texture.
	RID sky_texture(const RendererRD::StrandHairSource::Input &p_input) {
		RenderingDevice *rd = RD::get_singleton();
		if (p_input.sky_radiance.is_null()) {
			return RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		}
		if (sky_source != p_input.sky_radiance || !rd->texture_is_valid(sky_view)) {
			if (rd->texture_is_valid(sky_view)) {
				rd->free_rid(sky_view);
			}
			sky_source = p_input.sky_radiance;
			const uint32_t layer = p_input.sky_radiance_array ? p_input.sky_radiance_roughest : 0;
			const uint32_t mipmap = p_input.sky_radiance_array ? 0 : p_input.sky_radiance_roughest;
			sky_view = rd->texture_create_shared_from_slice(RD::TextureView(), p_input.sky_radiance, layer, mipmap, 1, RD::TEXTURE_SLICE_2D);
		}
		return sky_view;
	}

	// The frame's instances' guide offsets in guide_texture, this frame's rows and then last frame's, and where
	// each instance's are in guide_rows. Rows are padded to 256 bytes, as WebGPU copies want them. Once a frame:
	// the shadow cascades and the view read the same.
	void upload_guides(const MetaHumanStrandEffect::Frame &p_frame) {
		if (guide_serial == p_frame.serial && guide_texture.is_valid()) {
			return;
		}
		guide_serial = p_frame.serial;
		const LocalVector<MetaHumanStrandEffect::Instance> &p_instances = p_frame.instances;
		LocalVector<Vector3i> &r_rows = guide_rows;
		RID &r_texture = guide_texture;
		Size2i &r_size = guide_size;
		// As wide as the simulated grooms' longest guide, in steps of 32. Skinned grooms fill whatever that is
		// with four texels a cluster, so they add no padding to the rest: the texture is sent every frame.
		int width = 32;
		for (const MetaHumanStrandEffect::Instance &instance : p_instances) {
			if (instance.guide_points > 1) {
				width = MAX(width, (instance.guide_points + 31) / 32 * 32);
			}
		}
		int rows = 0;
		r_rows.clear();
		for (const MetaHumanStrandEffect::Instance &instance : p_instances) {
			const int per_guide = instance.guide_points;
			const MetaHumanStrandShared::Groom *groom = shared.find(instance.data);
			const bool bound = groom && instance.data->get_guide_bindings().size() == instance.data->get_strand_count() && instance.previous_guide_offsets.size() == instance.guide_offsets.size();
			// One point a guide: a skinned groom, four vectors a cluster.
			const bool skinned = per_guide == 1 && instance.data->is_skinned() && instance.guide_offsets.size() == instance.data->get_skin_cluster_count() * 4;
			int count = 0;
			if (bound && skinned) {
				count = Math::division_round_up(instance.data->get_skin_cluster_count(), width / 4);
			} else if (bound && per_guide > 1) {
				count = instance.guide_offsets.size() / per_guide;
			}
			r_rows.push_back(Vector3i(rows, rows + count, count > 0 ? per_guide : 0));
			rows += count * 2;
		}
		// Many heads hold more rows than a texture may have (GUIDE_TEXTURE_SIZE, WebGPU's limit): the rows
		// past that go into further blocks of columns (guide_texel() in metahuman_strand_inc.glsl). Grooms
		// past what even that holds are left unmoved.
		const int max_rows = GUIDE_TEXTURE_SIZE * (GUIDE_TEXTURE_SIZE / width);
		for (Vector3i &row : r_rows) {
			if (row.y + (row.y - row.x) > max_rows) {
				row.z = 0;
			}
		}
		rows = CLAMP(rows, 1, max_rows);
		const int blocks = Math::division_round_up(rows, GUIDE_TEXTURE_SIZE);
		const Size2i size(width * blocks, MIN(rows, GUIDE_TEXTURE_SIZE));
		// Texels no row covers are never read, so what an earlier frame left in them does not matter.
		PackedByteArray &texels = guide_texels;
		if (texels.size() != int64_t(size.x) * size.y * 8) {
			texels.clear();
			texels.resize_initialized(int64_t(size.x) * size.y * 8);
		}
		uint16_t *write = reinterpret_cast<uint16_t *>(texels.ptrw());
		for (uint32_t n = 0; n < p_instances.size(); n++) {
			const MetaHumanStrandEffect::Instance &instance = p_instances[n];
			const int per_guide = r_rows[n].z;
			if (per_guide == 0) {
				continue;
			}
			for (int past = 0; past < 2; past++) {
				const PackedVector3Array &offsets = past == 0 ? instance.guide_offsets : instance.previous_guide_offsets;
				const int first_row = past == 0 ? r_rows[n].x : r_rows[n].y;
				const int a_row = per_guide == 1 ? width : per_guide;
				// A row's texels lie together, so where they are is found once a row.
				const Vector3 *from = offsets.ptr();
				const int total = offsets.size() / per_guide * per_guide;
				for (int i = 0; i < total; i += a_row) {
					const int row = first_row + i / a_row;
					uint16_t *texel = write + (size_t(row % GUIDE_TEXTURE_SIZE) * size.x + (row / GUIDE_TEXTURE_SIZE) * width) * 4;
					const int end = MIN(i + a_row, total);
					for (int j = i; j < end; j++, texel += 4) {
						texel[0] = Math::make_half_float(from[j].x);
						texel[1] = Math::make_half_float(from[j].y);
						texel[2] = Math::make_half_float(from[j].z);
						// A skinned cluster's root, x, y and z in the alphas of its three columns.
						if (per_guide == 1 && j % 4 != 0) {
							texel[3] = Math::make_half_float(instance.data->get_skin_root(j / 4)[j % 4 - 1]);
						}
					}
				}
			}
		}
		RenderingDevice *rd = RD::get_singleton();
		if (r_texture.is_null() || r_size != size) {
			_free(r_texture);
			RD::TextureFormat format;
			format.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
			format.width = size.x;
			format.height = size.y;
			format.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_UPDATE_BIT;
			r_texture = rd->texture_create(format, RD::TextureView(), Vector<Vector<uint8_t>>({ texels }));
			r_size = size;
		} else {
			rd->texture_update(r_texture, 0, texels);
		}
		// The shaders find the blocks by their width.
		for (Vector3i &row : r_rows) {
			if (row.z > 0) {
				row.z |= width << 16;
			}
		}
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

	void resize_upsampled(const Size2i &p_size) {
		if (p_size == upsample_size) {
			return;
		}
		_free(upsampled_color);
		_free(upsampled_surface);
		upsample_size = p_size;
		if (p_size == Size2i()) {
			return;
		}
		RD::TextureFormat format;
		format.width = p_size.x;
		format.height = p_size.y;
		format.usage_bits = RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		format.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		upsampled_color = RD::get_singleton()->texture_create(format, RD::TextureView());
		format.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
		upsampled_surface = RD::get_singleton()->texture_create(format, RD::TextureView());
	}
};

namespace {

void _free_gpu(uint64_t p_gpu) {
	memdelete(reinterpret_cast<MetaHumanStrandGPU *>(p_gpu));
}

void _free_shared(uint64_t p_shared) {
	memdelete(reinterpret_cast<MetaHumanStrandShared *>(p_shared));
}

} // namespace

MetaHumanStrandShared &MetaHumanStrandCache::get_shared() {
	if (!shared) {
		shared = memnew(MetaHumanStrandShared);
	}
	return *shared;
}
#endif // RD_ENABLED

float MetaHumanStrandEffect::decimation_share(float p_pixel_size, float p_full_detail_pixel_size, float p_minimum) {
	return CLAMP(p_full_detail_pixel_size / MAX(p_pixel_size, 1e-9f), p_minimum, 1.0f);
}

int MetaHumanStrandEffect::pixel_scale(const Size2i &p_size, int p_quality, uint64_t p_max_buffer_bytes) {
	int scale = p_quality == QUALITY_LOW ? 3 : (p_quality == QUALITY_REDUCED ? 2 : 1);
	while (p_max_buffer_bytes > 0 && scale < 8) {
		const Size2i size = hair_size(p_size, scale);
		if (uint64_t(size.x) * size.y * SLICES * 2 * 4 <= p_max_buffer_bytes) {
			break;
		}
		scale++;
	}
	return scale;
}

void MetaHumanStrandEffect::set_frame(const Frame &p_frame) {
	MutexLock lock(mutex);
	const uint64_t serial = frame.serial + 1;
	frame = p_frame;
	frame.serial = serial;
	if (frame.instances.is_empty()) {
		statistics.clear();
	}
}

bool MetaHumanStrandEffect::has_instances() {
	MutexLock lock(mutex);
	return !frame.instances.is_empty();
}

Dictionary MetaHumanStrandEffect::get_statistics() {
	MutexLock lock(mutex);
	return statistics.duplicate();
}

#ifdef RD_ENABLED
RID MetaHumanStrandEffect::draw_shadow(const Projection &p_clip_from_world, const Size2i &p_size) {
	RenderingDevice *rd = RD::get_singleton();
	Frame current;
	{
		MutexLock lock(mutex);
		current = frame;
	}
	const Projection &clip = p_clip_from_world;
	if (p_size.x <= 0 || p_size.y <= 0 || Math::abs(clip.columns[2][3]) > 1e-6) {
		return RID(); // Orthogonal only.
	}
	// Texels to a meter across the cascade.
	const float texels_per_meter = 0.5f * p_size.x * Vector3(clip.columns[0][0], clip.columns[1][0], clip.columns[2][0]).length();
	LocalVector<uint32_t> casters; // Indices into the frame's instances.
	for (uint32_t n = 0; n < current.instances.size(); n++) {
		const Instance &instance = current.instances[n];
		if (!instance.casts_shadow || instance.data.is_null() || !instance.data->is_valid()) {
			continue;
		}
		const AABB aabb = instance.data->get_aabb();
		const Vector3 center = instance.transform.xform(aabb.get_center());
		const Vector3 scale = instance.transform.basis.get_scale().abs();
		const float radius = 0.5f * aabb.size.length() * scale[scale.max_axis_index()];
		const Vector4 at = clip.xform(Vector4(center.x, center.y, center.z, 1.0));
		const float margin_x = 2.0f * radius * texels_per_meter / p_size.x;
		const float margin_y = 2.0f * radius * texels_per_meter / p_size.y;
		// Off the cascade, or a head of under four texels, whose shadow no filter would show.
		if (Math::abs(at.x) > 1.0f + margin_x || Math::abs(at.y) > 1.0f + margin_y || radius * texels_per_meter < 2.0f) {
			continue;
		}
		casters.push_back(n);
		if (casters.size() == MAX_INSTANCES) {
			break;
		}
	}
	if (casters.is_empty()) {
		return RID();
	}
	if (!gpu) {
		MetaHumanStrandShared &shared = cache->get_shared();
		gpu = memnew(MetaHumanStrandGPU(shared));
	}
	MetaHumanStrandShared &shared = gpu->shared;
	if (!shared.is_valid()) {
		return RID();
	}
	if (shared.shadow_shader_rid.is_null()) {
		shared.shadow_shader_rid = shared.shaders.shadow_shader.version_get_shader(shared.shaders.shadow_version, 0);
		ERR_FAIL_COND_V(shared.shadow_shader_rid.is_null(), RID());
		shared.shadow_pipeline = rd->compute_pipeline_create(shared.shadow_shader_rid);
	}
	if (gpu->shadow_instances.is_null()) {
		gpu->shadow_instances = rd->uniform_buffer_create(sizeof(GPUInstance) * MAX_INSTANCES);
	}
	shared.upload(current.instances);
	gpu->upload_guides(current);
	const uint32_t texels = uint32_t(p_size.x) * p_size.y;
	if (texels > gpu->shadow_depth_texels) {
		gpu->_free(gpu->shadow_depths);
		gpu->shadow_depths = rd->storage_buffer_create(texels * 4);
		gpu->shadow_depth_texels = texels;
	}

	LocalVector<GPUInstance> instances;
	LocalVector<uint32_t> counts;
	uint32_t next_id = 0;
	for (uint32_t i = 0; i < casters.size(); i++) {
		const Instance &instance = current.instances[casters[i]];
		const Vector3i &rows = gpu->guide_rows[casters[i]];
		const Ref<MetaHumanStrandData> &data = instance.data;
		const MetaHumanStrandShared::Groom *groom = shared.find(data);
		ERR_FAIL_NULL_V(groom, RID());
		float share = 1.0f;
		const int count = data->get_point_count_for_share(decimation_share(1.0f / texels_per_meter, decimation_pixel_size, decimation_minimum), &share);
		GPUInstance out = {};
		_store(Projection(instance.transform), out.view_from_object);
		out.ids[0] = groom->first_point;
		out.ids[1] = next_id;
		out.ids[2] = count;
		out.ids[3] = groom->point_count;
		// Fading hair casts a thinner shadow.
		_store4(out.shape, data->get_width_scale() * instance.fade / share, 1.0f, data->get_root_scale(), data->get_tip_scale());
		out.guides[0] = rows.x;
		out.guides[1] = rows.y;
		out.guides[2] = rows.z;
		out.guides[3] = shared.ranges.get_capacity();
		out.store[0] = shared.ranges.get_capacity();
		instances.push_back(out);
		counts.push_back(count);
		next_id += count;
	}
	rd->buffer_update(gpu->shadow_instances, 0, instances.size() * sizeof(GPUInstance), instances.ptr());
	rd->buffer_clear(gpu->shadow_depths, 0, texels * 4);

	const LocalVector<RD::Uniform> uniforms = {
		RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, shared.geometry),
		RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 2, gpu->shadow_instances),
		RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, gpu->shadow_depths),
		RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 7, Vector<RID>({ shared.nearest_sampler, gpu->guide_texture })),
	};
	ShadowPush push = {};
	_store(clip, push.clip_from_world);
	push.row = RASTER_ROW_GROUPS * 64;
	push.texels_per_meter = texels_per_meter;
	push.size[0] = p_size.x;
	push.size[1] = p_size.y;
	rd->capture_timestamp("MetaHuman strands: shadow");
	const RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, shared.shadow_pipeline);
	rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(shared.shadow_shader_rid, 0, uniforms), 0);
	for (uint32_t i = 0; i < instances.size(); i++) {
		push.instance = i;
		push.count = counts[i];
		const uint32_t groups = Math::division_round_up(push.count, 64u);
		rd->compute_list_set_push_constant(list, &push, sizeof(ShadowPush));
		rd->compute_list_dispatch(list, MIN(groups, uint32_t(RASTER_ROW_GROUPS)), Math::division_round_up(groups, uint32_t(RASTER_ROW_GROUPS)), 1);
	}
	rd->compute_list_end();
	return gpu->shadow_depths;
}

bool MetaHumanStrandEffect::draw(const RendererRD::StrandHairSource::Input &p_input, RendererRD::StrandHairSource::Output &r_output) {
	RenderingDevice *rd = RD::get_singleton();
	const Size2i screen = p_input.size;
	if (screen.x <= 0 || screen.y <= 0) {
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
	const bool reduced = current.quality == QUALITY_REDUCED;
	const bool low = current.quality == QUALITY_LOW;
	const int scale = pixel_scale(screen, current.quality, OS::get_singleton()->has_feature("web") ? WEB_MAX_BUFFER_BYTES : 0);
	// Everything below up to the upsample is drawn at this size.
	const Size2i size = hair_size(screen, scale);
	// Hair pixels: the decimation and the widths see them, so a half resolution tier draws half the strands at
	// the distance where full detail starts to thin.
	const float pixels_per_meter = projection.columns[1][1] * 0.5f * screen.y / scale;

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
		MetaHumanStrandShared &shared = cache->get_shared();
		gpu = memnew(MetaHumanStrandGPU(shared));
	}
	MetaHumanStrandShared &shared = gpu->shared;
	if (!shared.is_valid()) {
		return false;
	}
	// Every head's, on screen or not: they are all there before the first turns into view.
	shared.upload(current.instances);
	LocalVector<Instance> drawn_instances;
	for (const Visible &v : visible) {
		drawn_instances.push_back(current.instances[v.index]);
	}
	gpu->resize_screen(size);

	gpu->upload_guides(current);

	LocalVector<GPUInstance> instances;
	LocalVector<uint32_t> counts;
	uint32_t next_id = 0;
	uint64_t segments = 0;
	for (uint32_t i = 0; i < visible.size(); i++) {
		const Instance &instance = drawn_instances[i];
		const Vector3i &rows = gpu->guide_rows[visible[i].index];
		const Ref<MetaHumanStrandData> &data = instance.data;
		const MetaHumanStrandShared::Groom *groom = shared.find(data);
		ERR_FAIL_NULL_V(groom, false);
		const float pixel = MAX(visible[i].distance - visible[i].radius, 0.05f) / pixels_per_meter;
		float share = 1.0f;
		const int count = data->get_point_count_for_share(decimation_share(pixel, decimation_pixel_size, decimation_minimum) * (low && !instance.face_hair ? LOW_STRAND_SHARE : 1.0f), &share);
		if (next_id + uint32_t(count) > MAX_SEGMENT_IDS) {
			break; // The farthest heads go without.
		}
		GPUInstance out = {};
		_store(clip_from_world * Projection(instance.transform), out.clip_from_object);
		_store(Projection(camera.affine_inverse() * instance.transform), out.view_from_object);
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
		const Vector3 center = data->get_head_center() == Vector3() ? data->get_aabb().get_center() : data->get_head_center();
		_store4(out.head_center, center.x, center.y, center.z, data->get_white_amount());
		_store_color(out.root_color, data->get_root_color());
		_store_color(out.tip_color, data->get_tip_color());
		_store_color(out.variation_a, data->get_variation_a());
		_store_color(out.variation_b, data->get_variation_b());
		_store_color(out.hair_color, data->get_hair_color());
		_store_color(out.white_color, data->get_white_color());
		out.guides[0] = rows.x;
		out.guides[1] = rows.y;
		out.guides[2] = rows.z;
		out.guides[3] = shared.ranges.get_capacity();
		out.store[0] = shared.ranges.get_capacity();
		memcpy(&out.store[1], &instance.fade, sizeof(float));
		out.store[2] = instance.face_hair ? 1 : 0;
		instances.push_back(out);
		counts.push_back(count);
		next_id += count;
		segments += count - int64_t(share * data->get_strand_count());
	}
	if (instances.is_empty()) {
		return false;
	}
	rd->buffer_update(gpu->instances, 0, instances.size() * sizeof(GPUInstance), instances.ptr());

	rd->buffer_clear(gpu->front, 0, size.x * size.y * 4);
	rd->buffer_clear(gpu->layers, 0, size.x * size.y * 4 * SLICES * 2);

	const RID depth = p_input.depth;

	LocalVector<RD::Uniform> raster_uniforms;
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, shared.geometry));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 2, gpu->instances));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, gpu->front));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, gpu->layers));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 5, Vector<RID>({ shared.nearest_sampler, depth })));
	raster_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 7, Vector<RID>({ shared.nearest_sampler, gpu->guide_texture })));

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
	push.pixel_scale = scale;
	push.low = low;
	if (reduced) {
		// Two slices: a front one, and everything behind it in the second.
		push.slices[0] = SLICE_ENDS[2] * 0.4f;
		push.slices[1] = 1000.0f;
		push.slices[2] = 1000.0f;
	} else if (low) {
		push.slices[0] = 1000.0f;
		push.slices[1] = 1000.0f;
		push.slices[2] = 1000.0f;
	}

	static const char *mode_names[RASTER_MODE_MAX] = { "MetaHuman strands: front", "MetaHuman strands: near", "MetaHuman strands: far" };
	// The low tier has the near run alone, the reduced one does without the far run.
	const int first_mode = low ? int(RASTER_NEAR) : int(RASTER_FRONT);
	const int end_mode = low || reduced ? int(RASTER_FAR) : int(RASTER_MODE_MAX);
	for (int mode = first_mode; mode < end_mode; mode++) {
		rd->capture_timestamp(mode_names[mode]);
		if (mode == RASTER_FAR) {
			// Every word is written, so nothing to clear.
			const LocalVector<RD::Uniform> solid_uniforms = { RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, gpu->layers), RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, gpu->solid) };
			const SolidPush solid_push = { uint32_t(size.x * size.y), RASTER_ROW_GROUPS * 64, {} };
			const uint32_t groups = Math::division_round_up(Math::division_round_up(solid_push.pixels, 32u), 64u);
			const RD::ComputeListID solid_list = rd->compute_list_begin();
			rd->compute_list_bind_compute_pipeline(solid_list, shared.solid_pipeline);
			rd->compute_list_bind_uniform_set(solid_list, UniformSetCacheRD::get_singleton()->get_cache_vec(shared.solid_shader_rid, 0, solid_uniforms), 0);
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
		rd->compute_list_bind_compute_pipeline(list, shared.raster_pipelines[mode]);
		rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(shared.raster_shaders[mode], 0, uniforms), 0);
		for (uint32_t i = 0; i < instances.size(); i++) {
			push.instance = i;
			push.nearest_depth = visible[i].distance - visible[i].radius;
			push.depth_range = 2.0f * visible[i].radius;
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

	ResolveFrame resolve = {};
	// The renderer's projection is Y down; the shaders take Y up.
	_store(projection.inverse(), resolve.view_from_clip);
	_store(Projection(camera), resolve.world_from_view);
	_store4(resolve.ambient, p_input.ambient_color.r, p_input.ambient_color.g, p_input.ambient_color.b, p_input.sky_radiance.is_valid() ? p_input.ambient_sky_mix : 0.0f);
	_store(Projection(Transform3D(p_input.sky_from_view)), resolve.sky_from_view);
	_store4(resolve.sky, p_input.ambient_sky_energy, p_input.sky_radiance_border, float(screen.x) / scale, float(screen.y) / scale);
	resolve.size[0] = size.x;
	resolve.size[1] = size.y;
	resolve.instance_count = instances.size();
	resolve.directional_light_count = p_input.directional_light_count;
	resolve.depth_ab[0] = push.depth_ab[0];
	resolve.depth_ab[1] = push.depth_ab[1];
	resolve.cluster_shift = Math::get_shift_from_power_of_2(p_input.cluster_size);
	// The clusters are the screen's.
	resolve.cluster_width = Math::division_round_up(uint32_t(screen.x), p_input.cluster_size);
	resolve.max_cluster_element_count_div_32 = p_input.cluster_max_elements / 32;
	resolve.cluster_type_size = resolve.cluster_width * Math::division_round_up(uint32_t(screen.y), p_input.cluster_size) * (p_input.cluster_max_elements / 32 + 32);
	resolve.inv_z_far = 1.0f / p_input.z_far;
	_store4(resolve.probes, p_input.reflection_atlas_border.x, p_input.reflection_atlas_border.y, p_input.reflection_max_lod, float(scale));
	resolve.flags = (p_input.fog_enabled ? FLAG_FOG : 0) | (p_input.depth_fog ? FLAG_DEPTH_FOG : 0) | (p_input.volumetric_fog.is_valid() ? FLAG_VOLUMETRIC_FOG : 0);
	_store4(resolve.fog_color_density, p_input.fog_color.r, p_input.fog_color.g, p_input.fog_color.b, p_input.fog_density);
	_store4(resolve.fog_height, p_input.fog_height, p_input.fog_height_density, p_input.fog_depth_begin, p_input.fog_depth_end);
	_store4(resolve.fog_shape, p_input.fog_depth_curve, p_input.fog_sun_scatter, p_input.volumetric_fog_inv_length, p_input.volumetric_fog_detail_spread);
	rd->buffer_update(gpu->frame, 0, sizeof(ResolveFrame), &resolve);

	// Without shadow maps no light has a shadow opacity, so these are never read.
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
	const RID no_depth = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH);
	const RID shadow_atlas = p_input.shadow_atlas_depth.is_valid() ? p_input.shadow_atlas_depth : no_depth;
	const RID directional_shadow = p_input.directional_shadow_depth.is_valid() ? p_input.directional_shadow_depth : no_depth;
	const RID volumetric_fog = p_input.volumetric_fog.is_valid() ? p_input.volumetric_fog : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);

	LocalVector<RD::Uniform> resolve_uniforms;
	for (int i = 0; i < 4; i++) {
		resolve_uniforms.push_back(raster_uniforms[i]);
	}
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 5, p_input.omni_lights));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 6, p_input.spot_lights));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 7, p_input.cluster_buffer));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 8, p_input.directional_lights));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 9, gpu->frame));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 10, gpu->color));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 12, Vector<RID>({ shared.linear_sampler, shared.density_atlas })));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 13, shadow_atlas));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 14, directional_shadow));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER, 15, shared.nearest_sampler));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 16, Vector<RID>({ shared.linear_sampler, volumetric_fog })));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 17, Vector<RID>({ shared.nearest_sampler, gpu->guide_texture })));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 18, Vector<RID>({ shared.linear_sampler, gpu->sky_texture(p_input) })));
	resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 11, gpu->surface));

	const int resolve_mode = (p_input.area_light_count > 0 ? int(RESOLVE_AREA_LIGHTS) : 0) | (p_input.reflection_probe_count > 0 && p_input.reflection_atlas.is_valid() ? int(RESOLVE_PROBES) : 0);
	const RID resolve_pipeline = shared.resolve_pipeline(resolve_mode);
	if (resolve_pipeline.is_null()) {
		return false;
	}
	if (resolve_mode & RESOLVE_AREA_LIGHTS) {
		resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 19, p_input.area_lights));
		resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 20, p_input.area_light_atlas));
		resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER, 21, shared.mipmap_sampler));
	}
	if (resolve_mode & RESOLVE_PROBES) {
		resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 22, p_input.reflections));
		resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 23, p_input.reflection_atlas));
		resolve_uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_SAMPLER, 24, shared.mipmap_sampler));
	}

	rd->capture_timestamp("MetaHuman strands: resolve");
	const RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, resolve_pipeline);
	rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(shared.resolve_shaders[resolve_mode], 0, resolve_uniforms), 0);
	rd->compute_list_dispatch_threads(list, size.x, size.y, 1);
	rd->compute_list_end();

	r_output.color = gpu->color;
	r_output.surface = gpu->surface;
	gpu->resize_upsampled(scale > 1 ? screen : Size2i());
	if (scale > 1) {
		rd->capture_timestamp("MetaHuman strands: upsample");
		const LocalVector<RD::Uniform> upsample_uniforms = {
			RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ shared.nearest_sampler, gpu->color })),
			RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ shared.nearest_sampler, gpu->surface })),
			RD::Uniform(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ shared.nearest_sampler, depth })),
			RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 3, gpu->upsampled_color),
			RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 4, gpu->upsampled_surface),
		};
		const UpsamplePush upsample_push = { { screen.x, screen.y }, { size.x, size.y }, uint32_t(scale), {} };
		const RD::ComputeListID upsample_list = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(upsample_list, shared.upsample_pipeline);
		rd->compute_list_bind_uniform_set(upsample_list, UniformSetCacheRD::get_singleton()->get_cache_vec(shared.upsample_shader_rid, 0, upsample_uniforms), 0);
		rd->compute_list_set_push_constant(upsample_list, &upsample_push, sizeof(UpsamplePush));
		rd->compute_list_dispatch_threads(upsample_list, screen.x, screen.y, 1);
		rd->compute_list_end();
		r_output.color = gpu->upsampled_color;
		r_output.surface = gpu->upsampled_surface;
	}
	rd->capture_timestamp("MetaHuman strands: end");

	MutexLock lock(mutex);
	statistics["instances"] = instances.size();
	statistics["pixel_scale"] = scale;
	statistics["slices"] = reduced ? 2 : 4;
	statistics["segments"] = segments;
	statistics["directional_lights"] = p_input.directional_light_count;
	statistics["area_lights"] = p_input.area_light_count;
	statistics["reflection_probes"] = resolve_mode & RESOLVE_PROBES ? p_input.reflection_probe_count : 0;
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

	virtual bool has_hair(RID p_render_target) override {
		const Ref<MetaHumanStrandEffect> effect = _find(p_render_target);
		return effect.is_valid() && effect->has_instances();
	}

	virtual bool draw(const Input &p_input, Output &r_output) override {
		const Ref<MetaHumanStrandEffect> effect = _find(p_input.render_target);
		return effect.is_valid() && effect->draw(p_input, r_output);
	}

	virtual RID draw_shadow(RID p_render_target, const Projection &p_clip_from_world, const Size2i &p_size) override {
		const Ref<MetaHumanStrandEffect> effect = _find(p_render_target);
		return effect.is_valid() ? effect->draw_shadow(p_clip_from_world, p_size) : RID();
	}

	~StrandSource() {
		if (get_singleton() == this) {
			set_singleton(nullptr);
		}
	}
};

} // namespace
#endif // RD_ENABLED

#ifdef TOOLS_ENABLED
void MetaHumanStrandEffect::set_shaders_for_bake(bool p_create) {
#ifdef RD_ENABLED
	// The pass's own shaders, and the one that lays its result over the frame: nothing else creates them in an
	// editor.
	static MetaHumanStrandShaders *shaders = nullptr;
	static RendererRD::StrandHairComposite *composite = nullptr;
	if (p_create) {
		if (!shaders) {
			shaders = memnew(MetaHumanStrandShaders);
			composite = memnew(RendererRD::StrandHairComposite);
		}
	} else if (shaders) {
		memdelete(shaders);
		memdelete(composite);
		shaders = nullptr;
		composite = nullptr;
	}
#endif
}
#endif // TOOLS_ENABLED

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

MetaHumanStrandEffect::MetaHumanStrandEffect(const Ref<MetaHumanStrandCache> &p_cache) :
		cache(p_cache) {
	if (cache.is_null()) {
		cache.instantiate();
	}
}

MetaHumanStrandEffect::MetaHumanStrandEffect() :
		MetaHumanStrandEffect(Ref<MetaHumanStrandCache>()) {
}

MetaHumanStrandEffect::~MetaHumanStrandEffect() {
#ifdef RD_ENABLED
	// Before the cache it draws from, which this effect's own reference keeps until after this body.
	if (gpu) {
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp_static(&_free_gpu).bind(uint64_t(reinterpret_cast<uintptr_t>(gpu))));
	}
#endif
}

MetaHumanStrandCache::~MetaHumanStrandCache() {
#ifdef RD_ENABLED
	if (shared) {
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp_static(&_free_shared).bind(uint64_t(reinterpret_cast<uintptr_t>(shared))));
	}
#endif
}
