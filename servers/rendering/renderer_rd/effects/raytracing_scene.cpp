/**************************************************************************/
/*  raytracing_scene.cpp                                                  */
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

#include "raytracing_scene.h"

#include "core/os/os.h"
#include "servers/rendering/pipeline_compile_log.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

using namespace RendererRD;

RaytracingScene *RaytracingScene::singleton = nullptr;

// Debugging aid: GODOT_RT_SKIP=multimesh leaves MultiMesh instances out of the scene, mmbuild leaves them out of the
// structure only (their instances are still written). rebuild keeps a changed
// (skinned) surface's structure as it first was. A comma separated list works.
static bool _skip_scene_stage(const char *p_stage) {
	static String skip = OS::get_singleton()->get_environment("GODOT_RT_SKIP");
	return skip.split(",").has(String(p_stage));
}

// How many frames a surface's structure or a scenario's top level structure may go unused before it is freed.
static constexpr uint64_t RT_SCENE_IDLE_FRAMES = 300;
static constexpr uint64_t RT_SCENE_GC_INTERVAL = 60;

uint8_t RaytracingScene::fold_layer_mask(uint32_t p_layer_mask) {
	uint8_t folded = 0;
	for (uint32_t b = 0; b < 32; b++) {
		if (p_layer_mask & (1u << b)) {
			folded |= uint8_t(1u << (b % 6));
		}
	}
	return folded;
}

bool RaytracingScene::is_device_supported() {
	RD *rd = RD::get_singleton();
	return rd != nullptr && rd->has_feature(RD::SUPPORTS_RAY_QUERY);
}

const RaytracingScene::SurfaceBLAS *RaytracingScene::_get_blas(const Surface &p_surface) {
	RD *rd = RD::get_singleton();

	const int64_t key = p_surface.key != 0 ? p_surface.key : int64_t(p_surface.vertex_buffer.get_id());
	SurfaceBLAS *existing = blas_cache.getptr(key);
	if (existing) {
		if (existing->vertex_count == p_surface.vertex_count && existing->index_count == p_surface.index_count && existing->compressed == p_surface.compressed && existing->source_index_buffer == p_surface.index_buffer) {
			existing->last_used_frame = frame;
			static const bool skip_rebuild = _skip_scene_stage("rebuild");
			if (existing->version != p_surface.version && !skip_rebuild) {
				// The positions changed in place (an edited mesh, or a skinned one's next pose): copy them again and rebuild.
				const uint32_t stride = p_surface.compressed ? sizeof(uint16_t) * 4 : sizeof(float) * 3;
				if (rd->buffer_copy(p_surface.vertex_buffer, existing->vertex_copy, 0, 0, p_surface.vertex_count * stride) != OK || rd->blas_build(existing->blas) != OK) {
					_free_blas(*existing);
					blas_cache.erase(key);
					ERR_FAIL_V_MSG(nullptr, "Ray tracing: could not rebuild a changed mesh surface's bottom level acceleration structure.");
				}
				existing->version = p_surface.version;
				stat_blas_built++;
			}
			return existing;
		}
		// The surface was replaced under the same buffer.
		_free_blas(*existing);
		blas_cache.erase(key);
	}

	// Plain meshes keep tightly packed float3 positions first in the vertex buffer, compressed ones four unorm16 each.
	const uint32_t position_stride = p_surface.compressed ? sizeof(uint16_t) * 4 : sizeof(float) * 3;
	SurfaceBLAS entry;
	entry.vertex_count = p_surface.vertex_count;
	entry.index_count = p_surface.index_count;
	entry.compressed = p_surface.compressed;
	entry.version = p_surface.version;
	entry.source_index_buffer = p_surface.index_buffer;
	entry.last_used_frame = frame;

	const BitField<RD::BufferCreationBits> creation_bits = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT;

	const uint32_t vertex_bytes = p_surface.vertex_count * position_stride;
	entry.vertex_copy = rd->vertex_buffer_create(vertex_bytes, Span<uint8_t>(), creation_bits);
	ERR_FAIL_COND_V(entry.vertex_copy.is_null(), nullptr);
	// The names are what a device fault report gives a faulting address (VK_EXT_device_fault).
	rd->set_resource_name(entry.vertex_copy, vformat("RT positions (%d vertices)", p_surface.vertex_count));
	if (rd->buffer_copy(p_surface.vertex_buffer, entry.vertex_copy, 0, 0, vertex_bytes) != OK) {
		rd->free_rid(entry.vertex_copy);
		ERR_FAIL_V(nullptr);
	}

	RD::AccelerationStructureGeometry geometry;
	geometry.flags = RD::ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT;
	geometry.vertex_buffer = entry.vertex_copy;
	geometry.vertex_offset = 0;
	geometry.vertex_stride = position_stride;
	geometry.vertex_count = p_surface.vertex_count;
	geometry.vertex_format = p_surface.compressed ? RD::DATA_FORMAT_R16G16B16A16_UNORM : RD::DATA_FORMAT_R32G32B32_SFLOAT;

	if (p_surface.index_buffer.is_valid() && p_surface.index_count > 0) {
		// The mesh storage picks 16 bit indices for up to 65536 vertices.
		const bool is_index_16 = p_surface.vertex_count <= 65536;
		const uint32_t index_bytes = p_surface.index_count * (is_index_16 ? 2 : 4);
		entry.index_copy = rd->index_buffer_create(p_surface.index_count, is_index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, Span<uint8_t>(), false, creation_bits);
		if (entry.index_copy.is_null() || rd->buffer_copy(p_surface.index_buffer, entry.index_copy, 0, 0, index_bytes) != OK) {
			_free_blas(entry);
			ERR_FAIL_V(nullptr);
		}
		rd->set_resource_name(entry.index_copy, vformat("RT indices (%d, %d bit)", p_surface.index_count, is_index_16 ? 16 : 32));
		geometry.index_buffer = entry.index_copy;
		geometry.index_offset = 0;
		geometry.index_count = p_surface.index_count;
	}

	entry.blas = rd->blas_create(Span<RD::AccelerationStructureGeometry>(&geometry, 1), RD::ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT);
	if (entry.blas.is_null() || rd->blas_build(entry.blas) != OK) {
		_free_blas(entry);
		ERR_FAIL_V_MSG(nullptr, "Ray tracing: could not build a mesh surface's bottom level acceleration structure.");
	}

	stat_blas_built++;
	return &blas_cache.insert(key, entry)->value;
}

void RaytracingScene::_free_blas(SurfaceBLAS &p_blas) {
	RD *rd = RD::get_singleton();
	if (p_blas.blas.is_valid()) {
		rd->free_rid(p_blas.blas);
	}
	if (p_blas.vertex_copy.is_valid()) {
		rd->free_rid(p_blas.vertex_copy);
	}
	if (p_blas.index_copy.is_valid()) {
		rd->free_rid(p_blas.index_copy);
	}
	if (p_blas.attribute_copy.is_valid()) {
		rd->free_rid(p_blas.attribute_copy);
	}
	p_blas = SurfaceBLAS();
}

void RaytracingScene::_collect_garbage() {
	LocalVector<int64_t> dead_blas;
	for (KeyValue<int64_t, SurfaceBLAS> &E : blas_cache) {
		if (frame - E.value.last_used_frame > RT_SCENE_IDLE_FRAMES) {
			dead_blas.push_back(E.key);
		}
	}
	for (int64_t key : dead_blas) {
		// A top level structure that still points at it was last built in a frame it was used, so it is idle too.
		_free_blas(blas_cache[key]);
		blas_cache.erase(key);
	}

	LocalVector<RID> dead_scenarios;
	for (KeyValue<RID, ScenarioTLAS> &E : scenarios) {
		if (frame - E.value.last_used_frame > RT_SCENE_IDLE_FRAMES) {
			dead_scenarios.push_back(E.key);
		}
	}
	for (RID scenario : dead_scenarios) {
		_free_scenario(scenarios[scenario]);
		scenarios.erase(scenario);
	}
}

void RaytracingScene::_free_scenario(ScenarioTLAS &p_scenario) {
	RD *rd = RD::get_singleton();
	if (p_scenario.tlas.is_valid()) {
		rd->free_rid(p_scenario.tlas);
	}
	for (RID &buffer : p_scenario.instance_buffers) {
		if (buffer.is_valid()) {
			rd->free_rid(buffer);
		}
		buffer = RID();
	}
	p_scenario.tlas = RID();
	if (p_scenario.hit_table.is_valid()) {
		rd->free_rid(p_scenario.hit_table);
	}
	p_scenario.hit_table = RID();
	p_scenario.hit_table_capacity = 0;
}

RID RaytracingScene::get_tlas(RID p_scenario) const {
	const ScenarioTLAS *entry = scenarios.getptr(p_scenario);
	return entry ? entry->tlas : RID();
}

RID RaytracingScene::get_hit_table(RID p_scenario) const {
	const ScenarioTLAS *entry = scenarios.getptr(p_scenario);
	return entry ? entry->hit_table : RID();
}

// The slot holding p_texture's average colour, computed on the GPU the first time it is asked for. 0 (white) for no texture
// or when the slots ran out.
uint32_t RaytracingScene::_texture_average_slot(RID p_texture) {
	if (p_texture.is_null()) {
		return 0;
	}
	HashMap<RID, uint32_t>::Iterator existing = texture_average_slots.find(p_texture);
	if (existing) {
		return existing->value;
	}
	RD *rd = RD::get_singleton();
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	if (uniform_set_cache == nullptr || texture_average_slot_count >= TEXTURE_AVERAGE_SLOTS || !rd->texture_is_valid(p_texture)) {
		return 0;
	}
	const RD::TextureFormat format = rd->texture_get_format(p_texture);
	if (format.texture_type != RD::TEXTURE_TYPE_2D || format.width == 0 || format.height == 0) {
		texture_average_slots[p_texture] = 0;
		return 0;
	}
	const uint32_t slot = texture_average_slot_count++;
	texture_average_slots[p_texture] = slot;

	struct Push {
		uint32_t slot;
		float lod;
		uint32_t pad[2];
	} push = {};
	push.slot = slot;
	// The shader takes 16 x 16 samples: read the mip where each covers about one texel.
	const float ratio = float(MAX(format.width, format.height)) / 16.0f;
	push.lod = CLAMP(Math::log2(MAX(ratio, 1.0f)), 0.0f, float(MAX(format.mipmaps, 1u) - 1));

	RID shader = texture_average_shader.version_get_shader(texture_average_shader_version, 0);
	RD::Uniform u_source(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ texture_average_sampler, p_texture }));
	RD::Uniform u_averages(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, texture_averages);
	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, texture_average_pipeline);
	rd->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_source, u_averages), 0);
	rd->compute_list_set_push_constant(compute_list, &push, sizeof(push));
	rd->compute_list_dispatch(compute_list, 1, 1, 1);
	rd->compute_list_end();
	return slot;
}

// The layer of the hit detail array holding p_texture's small copy, made on the GPU the first time it is asked for: each mip
// read from the source at the mip that matches it. 0 (none: the average colour stands in) for no texture or when the
// layers ran out.
uint32_t RaytracingScene::_texture_detail_layer(RID p_texture) {
	if (p_texture.is_null()) {
		return 0;
	}
	HashMap<RID, uint32_t>::Iterator existing = texture_detail_layers.find(p_texture);
	if (existing) {
		return existing->value;
	}
	RD *rd = RD::get_singleton();
	if (texture_detail_layer_count >= DETAIL_LAYERS || !rd->texture_is_valid(p_texture)) {
		return 0;
	}
	const RD::TextureFormat source_format = rd->texture_get_format(p_texture);
	if (source_format.texture_type != RD::TEXTURE_TYPE_2D || source_format.width == 0 || source_format.height == 0) {
		texture_detail_layers[p_texture] = 0;
		return 0;
	}
	if (texture_detail.is_null()) {
		RD::TextureFormat format;
		format.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
		format.texture_type = RD::TEXTURE_TYPE_2D_ARRAY;
		format.width = DETAIL_SIZE;
		format.height = DETAIL_SIZE;
		format.array_layers = DETAIL_LAYERS;
		format.mipmaps = DETAIL_MIPS;
		format.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT;
		texture_detail = rd->texture_create(format, RD::TextureView());
		ERR_FAIL_COND_V(texture_detail.is_null(), 0);
		rd->set_resource_name(texture_detail, "RT hit detail");
	}
	const uint32_t layer = texture_detail_layer_count++;
	texture_detail_layers[p_texture] = layer;

	struct Push {
		uint32_t slot;
		float lod;
		uint32_t size;
		uint32_t pad;
	} push = {};
	RID shader = texture_average_shader.version_get_shader(texture_average_shader_version, 1);
	RD::Uniform u_source(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ texture_average_sampler, p_texture }));
	const float source_size = float(MAX(source_format.width, source_format.height));
	const float max_lod = float(MAX(source_format.mipmaps, 1u) - 1);
	RID slices[DETAIL_MIPS];
	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, texture_detail_pipeline);
	for (uint32_t mip = 0; mip < DETAIL_MIPS; mip++) {
		push.size = MAX(DETAIL_SIZE >> mip, 1u);
		// Four samples a texel: the source mip where each covers about one source texel.
		push.lod = CLAMP(Math::log2(MAX(source_size / float(push.size * 2), 1.0f)), 0.0f, max_lod);
		slices[mip] = rd->texture_create_shared_from_slice(RD::TextureView(), texture_detail, layer, mip, 1, RD::TEXTURE_SLICE_2D);
		ERR_CONTINUE(slices[mip].is_null());
		RD::Uniform u_detail(RD::UNIFORM_TYPE_IMAGE, 1, slices[mip]);
		Vector<RD::Uniform> uniforms = { u_source, u_detail };
		RID uniform_set = rd->uniform_set_create(uniforms, shader, 0);
		rd->compute_list_bind_uniform_set(compute_list, uniform_set, 0);
		rd->compute_list_set_push_constant(compute_list, &push, sizeof(push));
		rd->compute_list_dispatch_threads(compute_list, push.size, push.size, 1);
	}
	rd->compute_list_end();
	// Freed once the frame's work is done; each uniform set goes with its slice.
	for (RID &slice : slices) {
		if (slice.is_valid()) {
			rd->free_rid(slice);
		}
	}
	return layer;
}

// The copy of p_surface's attribute buffer the hit detail reads UVs from, made once per surface structure. False when it
// cannot be had.
bool RaytracingScene::_attribute_copy(SurfaceBLAS &p_blas, const Surface &p_surface) {
	if (p_blas.attribute_copy.is_valid() && p_blas.attribute_source == p_surface.hit_attribute_buffer) {
		return true;
	}
	RD *rd = RD::get_singleton();
	if (p_blas.attribute_copy.is_valid()) {
		rd->free_rid(p_blas.attribute_copy);
		p_blas.attribute_copy = RID();
	}
	if (p_surface.hit_attribute_buffer.is_null() || p_surface.hit_attribute_size == 0 || (p_surface.hit_attribute_size & 3u) != 0) {
		return false;
	}
	p_blas.attribute_copy = rd->storage_buffer_create(p_surface.hit_attribute_size, Span<uint8_t>(), 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	ERR_FAIL_COND_V(p_blas.attribute_copy.is_null(), false);
	rd->set_resource_name(p_blas.attribute_copy, vformat("RT attributes (%d bytes)", p_surface.hit_attribute_size));
	if (rd->buffer_copy(p_surface.hit_attribute_buffer, p_blas.attribute_copy, 0, 0, p_surface.hit_attribute_size) != OK) {
		rd->free_rid(p_blas.attribute_copy);
		p_blas.attribute_copy = RID();
		return false;
	}
	p_blas.attribute_source = p_surface.hit_attribute_buffer;
	return true;
}

// The hit table for the scene just gathered: one entry per surface, indexed by the custom index of its instances.
void RaytracingScene::_update_hit_table(ScenarioTLAS &p_scenario, const LocalVector<Surface> &p_surfaces) {
	RD *rd = RD::get_singleton();
	const uint32_t count = MAX(1u, p_surfaces.size());
	if (p_scenario.hit_table.is_null() || p_scenario.hit_table_capacity < count) {
		if (p_scenario.hit_table.is_valid()) {
			rd->free_rid(p_scenario.hit_table);
		}
		p_scenario.hit_table_capacity = MAX(256u, count + count / 2);
		p_scenario.hit_table = rd->storage_buffer_create(p_scenario.hit_table_capacity * sizeof(HitEntry));
		ERR_FAIL_COND(p_scenario.hit_table.is_null());
		rd->set_resource_name(p_scenario.hit_table, "RT hit table");
	}

	hit_scratch.resize(p_surfaces.size());
	for (uint32_t i = 0; i < p_surfaces.size(); i++) {
		const Surface &surface = p_surfaces[i];
		HitEntry &entry = hit_scratch[i];
		entry = HitEntry();
		entry.albedo[0] = surface.hit_albedo.r;
		entry.albedo[1] = surface.hit_albedo.g;
		entry.albedo[2] = surface.hit_albedo.b;
		entry.albedo[3] = surface.hit_roughness;
		entry.emission[0] = surface.hit_emission.r;
		entry.emission[1] = surface.hit_emission.g;
		entry.emission[2] = surface.hit_emission.b;
		entry.emission[3] = surface.hit_metallic;
		entry.specular = surface.hit_specular;
		entry.texture_slot = _texture_average_slot(surface.hit_albedo_texture);

		const int64_t key = surface.key != 0 ? surface.key : int64_t(surface.vertex_buffer.get_id());
		SurfaceBLAS *blas = blas_cache.getptr(key);
		if (blas == nullptr || blas->vertex_copy.is_null()) {
			continue; // Not in the structure: never hit.
		}
		const uint64_t vertex_address = rd->buffer_get_device_address(blas->vertex_copy);
		entry.vertex_address[0] = uint32_t(vertex_address & 0xFFFFFFFFu);
		entry.vertex_address[1] = uint32_t(vertex_address >> 32);
		if (blas->index_copy.is_valid()) {
			const uint64_t index_address = rd->buffer_get_device_address(blas->index_copy);
			entry.index_address[0] = uint32_t(index_address & 0xFFFFFFFFu);
			entry.index_address[1] = uint32_t(index_address >> 32);
			entry.flags |= HIT_FLAG_INDEXED | (blas->vertex_count <= 65536 ? uint32_t(HIT_FLAG_INDEX_16) : 0u);
		}
		entry.flags |= blas->compressed ? uint32_t(HIT_FLAG_COMPRESSED) : 0u;
		entry.flags |= surface.key != 0 ? uint32_t(HIT_FLAG_DEFORMED) : 0u; // Only deformed surfaces name their own structure.

		if (hit_detail && surface.hit_albedo_texture.is_valid() && surface.hit_attribute_buffer.is_valid()) {
			const uint32_t layer = _texture_detail_layer(surface.hit_albedo_texture);
			if (layer != 0 && _attribute_copy(*blas, surface)) {
				const uint64_t attribute_address = rd->buffer_get_device_address(blas->attribute_copy);
				entry.attribute_address[0] = uint32_t(attribute_address & 0xFFFFFFFFu);
				entry.attribute_address[1] = uint32_t(attribute_address >> 32);
				entry.detail_layer = layer;
				entry.uv_stride = surface.hit_uv_stride / 4;
				entry.uv_offset = surface.hit_uv_offset / 4;
				entry.flags |= surface.hit_uv_compressed ? uint32_t(HIT_FLAG_UV_COMPRESSED) : 0u;
				entry.uv_transform[0] = surface.hit_uv_transform.x;
				entry.uv_transform[1] = surface.hit_uv_transform.y;
				entry.uv_transform[2] = surface.hit_uv_transform.z;
				entry.uv_transform[3] = surface.hit_uv_transform.w;
			}
		}
	}
	if (!hit_scratch.is_empty()) {
		rd->buffer_update(p_scenario.hit_table, 0, hit_scratch.size() * sizeof(HitEntry), hit_scratch.ptr());
	}
}

// One instance of the top level structure for a surface of the scene (everything but a MultiMesh's per-instance transforms).
// Its custom index is its surface's entry in the hit table (p_id), or for an alpha tested one its alpha test entry; its shader
// binding table offset is always the hit table entry (ray queries never read it otherwise), which is how a reflection ray
// that hits an alpha tested surface finds that surface's colour.
static RD::AccelerationStructureInstance _make_instance(const RaytracingScene::Surface &p_surface, RID p_blas, uint32_t p_id) {
	RD::AccelerationStructureInstance instance;
	instance.transform = p_surface.transform;
	if (p_surface.compressed) {
		instance.transform = p_surface.transform * Transform3D(Basis::from_scale(p_surface.aabb.size), p_surface.aabb.position);
	}
	const bool alpha_tested = p_surface.alpha_entry != RaytracingAlpha::NO_ENTRY;
	instance.id = (alpha_tested ? p_surface.alpha_entry : p_id) & 0xFFFFFF;
	instance.mask = p_surface.mask;
	instance.hit_sbt_range = RD::HitShaderBindingTableRange(p_id & 0xFFFFFF);
	instance.flags = RD::ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT | (alpha_tested ? RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_NO_OPAQUE_BIT : RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT);
	instance.blas = p_blas;
	return instance;
}

struct NearestFirst {
	_FORCE_INLINE_ bool operator()(const RaytracingScene::MultiMeshCandidate &p_a, const RaytracingScene::MultiMeshCandidate &p_b) const {
		return p_a.distance_squared < p_b.distance_squared;
	}
};

// A scene with MultiMesh surfaces: the plain instances are written from the CPU as before, but into a storage buffer, then
// one compute dispatch per multimesh surface writes an instance for each of its transforms straight from the multimesh's
// buffer, and the structure is built from that buffer. Nothing of a multimesh crosses to the CPU.
RID RaytracingScene::_update_with_multimeshes(ScenarioTLAS &p_scenario, const LocalVector<Surface> &p_surfaces, const MultiMeshLimits &p_limits) {
	RD *rd = RD::get_singleton();
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL_V(uniform_set_cache, RID());

	instance_scratch.clear();
	blas_list_scratch.clear();
	multimesh_order_scratch.clear();
	multimesh_order_scratch.reserve(16);

	// The plain surfaces first, in the order they came.
	for (const Surface &surface : p_surfaces) {
		if (surface.multimesh_buffer.is_valid()) {
			MultiMeshCandidate candidate;
			candidate.distance_squared = surface.multimesh_center.distance_squared_to(p_limits.camera_position);
			candidate.surface = uint32_t(&surface - p_surfaces.ptr());
			multimesh_order_scratch.push_back(candidate);
			continue;
		}
		const SurfaceBLAS *blas = _get_blas(surface);
		if (blas == nullptr) {
			continue;
		}
		instance_scratch.push_back(_make_instance(surface, blas->blas, uint32_t(&surface - p_surfaces.ptr())));
		blas_list_scratch.push_back(blas->blas);
	}
	const uint32_t plain_count = instance_scratch.size();

	// The nearest multimeshes get the instance budget; one that does not fit whole is left out.
	multimesh_order_scratch.sort_custom<NearestFirst>();

	struct Accepted {
		uint32_t surface;
		RID blas;
		uint32_t first_instance;
	};
	LocalVector<Accepted> accepted;
	uint32_t multimesh_total = 0;
	for (const MultiMeshCandidate &candidate : multimesh_order_scratch) {
		const uint32_t index = candidate.surface;
		const Surface &surface = p_surfaces[index];
		if (multimesh_total + surface.multimesh_count > p_limits.max_instances) {
			stat_multimesh_skipped++;
			continue;
		}
		const SurfaceBLAS *blas = _get_blas(surface);
		if (blas == nullptr) {
			continue;
		}
		accepted.push_back({ index, blas->blas, plain_count + multimesh_total });
		blas_list_scratch.push_back(blas->blas);
		multimesh_total += surface.multimesh_count;
	}
	stat_multimesh_instances = multimesh_total;

	const uint32_t total = plain_count + multimesh_total;
	stat_surface_count = total;
	if (total == 0) {
		return RID();
	}

	const uint32_t instance_size = rd->tlas_instance_size();
	if (p_scenario.tlas.is_null() || p_scenario.capacity < total || p_scenario.instance_buffers[0].is_null()) {
		_free_scenario(p_scenario);
		p_scenario.capacity = MAX(1024u, total + total / 2);
		p_scenario.tlas = rd->tlas_create(p_scenario.capacity, RD::ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT);
		ERR_FAIL_COND_V_MSG(p_scenario.tlas.is_null(), RID(), "Ray tracing: could not create the scene's top level acceleration structure.");
		for (RID &buffer : p_scenario.instance_buffers) {
			buffer = rd->storage_buffer_create(p_scenario.capacity * instance_size, Span<uint8_t>(), 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
			ERR_FAIL_COND_V_MSG(buffer.is_null(), RID(), "Ray tracing: could not create the scene's instance buffer.");
			rd->set_resource_name(buffer, "RT instance records");
		}
	}
	const RID instance_buffer = p_scenario.instance_buffers[frame % INSTANCE_BUFFER_COUNT];

	if (plain_count > 0) {
		instance_bytes_scratch.resize(size_t(plain_count) * instance_size);
		rd->tlas_instances_write(Span<RD::AccelerationStructureInstance>(instance_scratch.ptr(), plain_count), instance_bytes_scratch.ptr());
		rd->buffer_update(instance_buffer, 0, instance_bytes_scratch.size(), instance_bytes_scratch.ptr());
	}

	if (!accepted.is_empty()) {
		RID shader = multimesh_shader.version_get_shader(multimesh_shader_version, 0);
		RD::Uniform u_instances(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, instance_buffer);

		RD::ComputeListID compute_list = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(compute_list, multimesh_pipeline);
		for (const Accepted &entry : accepted) {
			const Surface &surface = p_surfaces[entry.surface];
			const uint64_t address = rd->blas_get_device_address(entry.blas);

			struct Push {
				float model[3][4];
				float aabb_position[3];
				float max_distance_squared;
				float aabb_size[4];
				float camera[4];
				uint32_t count;
				uint32_t stride;
				uint32_t first;
				uint32_t out_first;
				uint32_t address_low;
				uint32_t address_high;
				uint32_t custom_mask;
				uint32_t flags;
			} push = {};
			static_assert(sizeof(Push) == 128, "The multimesh instance shader's push constant is 128 bytes.");

			const Transform3D &t = surface.transform;
			for (int row = 0; row < 3; row++) {
				push.model[row][0] = t.basis.rows[row][0];
				push.model[row][1] = t.basis.rows[row][1];
				push.model[row][2] = t.basis.rows[row][2];
			}
			push.model[0][3] = t.origin.x;
			push.model[1][3] = t.origin.y;
			push.model[2][3] = t.origin.z;
			if (surface.compressed) {
				push.aabb_position[0] = surface.aabb.position.x;
				push.aabb_position[1] = surface.aabb.position.y;
				push.aabb_position[2] = surface.aabb.position.z;
				push.aabb_size[0] = surface.aabb.size.x;
				push.aabb_size[1] = surface.aabb.size.y;
				push.aabb_size[2] = surface.aabb.size.z;
			} else {
				push.aabb_size[0] = push.aabb_size[1] = push.aabb_size[2] = 1.0f;
			}
			push.max_distance_squared = p_limits.max_distance > 0.0f ? p_limits.max_distance * p_limits.max_distance : 0.0f;
			push.camera[0] = p_limits.camera_position.x;
			push.camera[1] = p_limits.camera_position.y;
			push.camera[2] = p_limits.camera_position.z;
			push.count = surface.multimesh_count;
			push.stride = surface.multimesh_stride;
			push.first = surface.multimesh_first;
			push.out_first = entry.first_instance;
			push.address_low = uint32_t(address & 0xFFFFFFFFu);
			push.address_high = uint32_t(address >> 32);
			const bool alpha_tested = surface.alpha_entry != RaytracingAlpha::NO_ENTRY;
			push.custom_mask = ((alpha_tested ? surface.alpha_entry : entry.surface) & 0xFFFFFFu) | (uint32_t(surface.mask) << 24);
			push.flags = uint32_t(RD::ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT | (alpha_tested ? RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_NO_OPAQUE_BIT : RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT)) << 24;
			push.flags |= entry.surface & 0xFFFFFFu; // The shader binding table offset: the hit table entry, as in _make_instance().

			RD::Uniform u_multimesh(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, surface.multimesh_buffer);
			rd->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_multimesh, u_instances), 0);
			rd->compute_list_set_push_constant(compute_list, &push, sizeof(push));
			rd->compute_list_dispatch(compute_list, (surface.multimesh_count + 63) / 64, 1, 1);
		}
		rd->compute_list_end();
	}

	static const bool test_skip_build = _skip_scene_stage("mmbuild");
	if (rd->tlas_build_from_buffer(p_scenario.tlas, instance_buffer, test_skip_build ? plain_count : total, Span<RID>(blas_list_scratch.ptr(), blas_list_scratch.size())) != OK) {
		return RID();
	}

	p_scenario.instance_count = total;
	return p_scenario.tlas;
}

RID RaytracingScene::update(RID p_scenario, const LocalVector<Surface> &p_surfaces, uint64_t p_frame, const MultiMeshLimits &p_multimesh_limits) {
	RD *rd = RD::get_singleton();
	frame = p_frame;

	ScenarioTLAS &scenario = scenarios[p_scenario];
	scenario.last_used_frame = frame;

	if (scenario.built_frame == frame) {
		// Another viewport already built this scenario's structure this frame; the scene it holds is the same.
		return scenario.tlas;
	}

	stat_blas_built = 0;
	stat_multimesh_instances = 0;
	stat_multimesh_skipped = 0;

	bool has_multimesh = false;
	if (p_multimesh_limits.max_instances > 0 && !_skip_scene_stage("multimesh")) {
		for (const Surface &surface : p_surfaces) {
			if (surface.multimesh_buffer.is_valid()) {
				has_multimesh = true;
				break;
			}
		}
	}

	if (has_multimesh) {
		if (_update_with_multimeshes(scenario, p_surfaces, p_multimesh_limits).is_null()) {
			return RID();
		}
	} else {
		instance_scratch.clear();

		for (const Surface &surface : p_surfaces) {
			if (surface.multimesh_buffer.is_valid()) {
				continue;
			}
			const SurfaceBLAS *blas = _get_blas(surface);
			if (blas == nullptr) {
				continue;
			}
			instance_scratch.push_back(_make_instance(surface, blas->blas, uint32_t(&surface - p_surfaces.ptr())));
		}

		stat_surface_count = instance_scratch.size();

		if (instance_scratch.is_empty()) {
			return RID();
		}

		if (scenario.tlas.is_null() || scenario.capacity < instance_scratch.size()) {
			_free_scenario(scenario);
			scenario.capacity = MAX(1024u, uint32_t(instance_scratch.size()) + uint32_t(instance_scratch.size()) / 2);
			scenario.tlas = rd->tlas_create(scenario.capacity, RD::ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT);
			ERR_FAIL_COND_V_MSG(scenario.tlas.is_null(), RID(), "Ray tracing: could not create the scene's top level acceleration structure.");
		}

		if (rd->tlas_build(scenario.tlas, Span<RD::AccelerationStructureInstance>(instance_scratch.ptr(), instance_scratch.size())) != OK) {
			return RID();
		}

		scenario.instance_count = instance_scratch.size();
	}

	_update_hit_table(scenario, p_surfaces);
	scenario.built_frame = frame;

	if (frame - last_gc_frame >= RT_SCENE_GC_INTERVAL) {
		last_gc_frame = frame;
		_collect_garbage();
	}

	return scenario.tlas;
}

RaytracingScene::RaytracingScene() {
	singleton = this;

	// Native Vulkan only, like the rest of the ray traced scene: a group with the ray query bake requirement, so the
	// WebGPU shader baker never compiles it.
	Vector<ShaderRD::VariantDefine> modes;
	modes.push_back(ShaderRD::VariantDefine(0, "\n", false));
	Vector<ShaderRD::VariantDefine> texture_modes = modes;
	texture_modes.push_back(ShaderRD::VariantDefine(0, "\n#define MODE_DETAIL\n", false));
	PipelineCompileLog::Scope log_scope("rt_multimesh_shader");
	multimesh_shader.initialize(modes);
	multimesh_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
	multimesh_shader.enable_group(0);
	multimesh_shader_version = multimesh_shader.version_create();
	multimesh_pipeline = RD::get_singleton()->compute_pipeline_create(multimesh_shader.version_get_shader(multimesh_shader_version, 0));

	{
		PipelineCompileLog::Scope texture_log_scope("rt_texture_average_shader");
		texture_average_shader.initialize(texture_modes);
		texture_average_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
		texture_average_shader.enable_group(0);
		texture_average_shader_version = texture_average_shader.version_create();
		texture_average_pipeline = RD::get_singleton()->compute_pipeline_create(texture_average_shader.version_get_shader(texture_average_shader_version, 0));
		texture_detail_pipeline = RD::get_singleton()->compute_pipeline_create(texture_average_shader.version_get_shader(texture_average_shader_version, 1));
	}
	{
		LocalVector<float> white;
		white.resize(TEXTURE_AVERAGE_SLOTS * 4);
		for (float &v : white) {
			v = 1.0f;
		}
		texture_averages = RD::get_singleton()->storage_buffer_create(TEXTURE_AVERAGE_SLOTS * sizeof(float) * 4, Span<uint8_t>((const uint8_t *)white.ptr(), white.size() * sizeof(float)));
	}
	texture_average_sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED);
	texture_detail_sampler = texture_average_sampler;
}

RaytracingScene::~RaytracingScene() {
	RD *rd = RD::get_singleton();
	if (rd) {
		for (KeyValue<int64_t, SurfaceBLAS> &E : blas_cache) {
			_free_blas(E.value);
		}
		for (KeyValue<RID, ScenarioTLAS> &E : scenarios) {
			_free_scenario(E.value);
		}
	}
	multimesh_shader.version_free(multimesh_shader_version);
	texture_average_shader.version_free(texture_average_shader_version);
	if (rd && texture_averages.is_valid()) {
		rd->free_rid(texture_averages);
	}
	if (rd && texture_detail.is_valid()) {
		rd->free_rid(texture_detail);
	}
	singleton = nullptr;
}
