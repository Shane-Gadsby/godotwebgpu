/**************************************************************************/
/*  raytracing_alpha.cpp                                                  */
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

#include "raytracing_alpha.h"

#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

using namespace RendererRD;

static constexpr uint32_t ALPHA_POOL_INITIAL_BYTES = 4 * 1024 * 1024;

RaytracingAlpha::RaytracingAlpha() {
	RD *rd = RD::get_singleton();
	MaterialStorage *material_storage = MaterialStorage::get_singleton();

	// A group with the ray query bake requirement, so the WebGPU shader baker never compiles it.
	Vector<ShaderRD::VariantDefine> modes;
	modes.push_back(ShaderRD::VariantDefine(0, "\n", false));
	mask_shader.initialize(modes);
	mask_shader.set_group_bake_requirements(0, ShaderRD::GROUP_BAKE_REQUIRES_RAY_QUERY);
	mask_shader.enable_group(0);
	mask_shader_version = mask_shader.version_create();
	mask_pipeline = rd->compute_pipeline_create(mask_shader.version_get_shader(mask_shader_version, 0));

	table_buffer = rd->storage_buffer_create(MAX_ENTRIES * sizeof(GPUEntry));
	pool_capacity = ALPHA_POOL_INITIAL_BYTES;
	pool_buffer = rd->storage_buffer_create(pool_capacity);

	RD::TextureFormat format;
	format.format = RD::DATA_FORMAT_R8_UNORM;
	format.width = MASK_SIZE;
	format.height = MASK_SIZE;
	format.array_layers = MASK_LAYERS;
	format.texture_type = RD::TEXTURE_TYPE_2D_ARRAY;
	format.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
	masks = rd->texture_create(format, RD::TextureView());
	rd->texture_clear(masks, Color(1, 1, 1, 1), 0, 1, 0, MASK_LAYERS);

	mask_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED);
	source_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED);
}

RaytracingAlpha::~RaytracingAlpha() {
	RD *rd = RD::get_singleton();
	if (table_buffer.is_valid()) {
		rd->free_rid(table_buffer);
	}
	if (pool_buffer.is_valid()) {
		rd->free_rid(pool_buffer);
	}
	if (masks.is_valid()) {
		rd->free_rid(masks);
	}
	mask_shader.version_free(mask_shader_version);
}

// The mask layer holding p_texture's alpha, made on first use. 0 (all white) for no texture; MASK_LAYERS when there is no room.
uint32_t RaytracingAlpha::_mask_layer(RID p_texture) {
	if (p_texture.is_null()) {
		return 0;
	}
	HashMap<RID, uint32_t>::Iterator existing = mask_layers.find(p_texture);
	if (existing) {
		return existing->value;
	}
	if (mask_layer_count >= MASK_LAYERS) {
		return MASK_LAYERS;
	}

	RD *rd = RD::get_singleton();
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL_V(uniform_set_cache, MASK_LAYERS);

	const RD::TextureFormat source_format = rd->texture_get_format(p_texture);
	if (source_format.texture_type != RD::TEXTURE_TYPE_2D || source_format.width == 0 || source_format.height == 0) {
		mask_layers[p_texture] = MASK_LAYERS;
		return MASK_LAYERS;
	}

	const uint32_t layer = mask_layer_count++;
	mask_layers[p_texture] = layer;

	struct Push {
		uint32_t layer;
		uint32_t size;
		float lod;
		float pad;
	} push = {};
	push.layer = layer;
	push.size = MASK_SIZE;
	const float ratio = float(MAX(source_format.width, source_format.height)) / float(MASK_SIZE);
	push.lod = CLAMP(Math::log2(MAX(ratio, 1.0f)), 0.0f, float(MAX(source_format.mipmaps, 1u) - 1));

	RID shader = mask_shader.version_get_shader(mask_shader_version, 0);
	RD::Uniform u_source(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ source_sampler, p_texture }));
	RD::Uniform u_masks(RD::UNIFORM_TYPE_IMAGE, 1, masks);

	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, mask_pipeline);
	rd->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_source, u_masks), 0);
	rd->compute_list_set_push_constant(compute_list, &push, sizeof(push));
	rd->compute_list_dispatch(compute_list, MASK_SIZE / 8, MASK_SIZE / 8, 1);
	rd->compute_list_end();
	return layer;
}

bool RaytracingAlpha::_pool_allocate(uint32_t p_bytes, uint32_t &r_offset) {
	RD *rd = RD::get_singleton();
	const uint32_t bytes = STEPIFY(p_bytes, 16u);
	if (pool_used + bytes > pool_capacity) {
		uint32_t new_capacity = pool_capacity;
		while (pool_used + bytes > new_capacity) {
			new_capacity *= 2;
			if (new_capacity > 512u * 1024u * 1024u) {
				return false;
			}
		}
		RID new_pool = rd->storage_buffer_create(new_capacity);
		ERR_FAIL_COND_V(new_pool.is_null(), false);
		rd->buffer_copy(pool_buffer, new_pool, 0, 0, pool_used);
		rd->free_rid(pool_buffer);
		pool_buffer = new_pool;
		pool_capacity = new_capacity;
	}
	r_offset = pool_used;
	pool_used += bytes;
	return true;
}

uint32_t RaytracingAlpha::get_entry(const Request &p_request) {
	// Two 32 bit hashes of everything that makes the entry what it is, so a changed surface or material gets a new one.
	uint32_t h1 = hash_murmur3_one_64(p_request.vertex_buffer.get_id());
	h1 = hash_murmur3_one_64(p_request.version, h1);
	h1 = hash_murmur3_one_64(p_request.albedo_texture.get_id(), h1);
	h1 = hash_murmur3_one_float(p_request.threshold, h1);
	uint32_t h2 = hash_murmur3_one_float(p_request.albedo_alpha, 0x9e3779b9u);
	h2 = hash_murmur3_one_float(p_request.uv_material.x, h2);
	h2 = hash_murmur3_one_float(p_request.uv_material.y, h2);
	h2 = hash_murmur3_one_float(p_request.uv_material.z, h2);
	h2 = hash_murmur3_one_float(p_request.uv_material.w, h2);
	h2 = hash_murmur3_one_32(p_request.uv_clamp ? 1u : 0u, h2);
	h2 = hash_murmur3_one_64(p_request.vertex_buffer.get_id(), h2);
	const uint64_t key = (uint64_t(hash_fmix32(h1)) << 32) | hash_fmix32(h2);

	HashMap<uint64_t, uint32_t>::Iterator existing = entries.find(key);
	if (existing) {
		return existing->value;
	}
	if (entry_count >= MAX_ENTRIES || p_request.attribute_buffer.is_null() || p_request.attribute_stride == 0 || (p_request.attribute_stride & 3) != 0 || (p_request.uv_offset & 3) != 0) {
		entries[key] = NO_ENTRY;
		return NO_ENTRY;
	}

	RD *rd = RD::get_singleton();

	const uint32_t layer = _mask_layer(p_request.albedo_texture);
	if (layer >= MASK_LAYERS) {
		entries[key] = NO_ENTRY;
		return NO_ENTRY;
	}

	const bool indexed = p_request.index_buffer.is_valid() && p_request.index_count > 0;
	const uint32_t index_bytes = indexed ? p_request.index_count * (p_request.indices_16 ? 2 : 4) : 0;

	uint32_t index_offset = 0;
	uint32_t attribute_offset = 0;
	if ((indexed && !_pool_allocate(index_bytes, index_offset)) || !_pool_allocate(p_request.attribute_buffer_size, attribute_offset)) {
		entries[key] = NO_ENTRY;
		return NO_ENTRY;
	}
	if (indexed) {
		rd->buffer_copy(p_request.index_buffer, pool_buffer, 0, index_offset, index_bytes);
	}
	rd->buffer_copy(p_request.attribute_buffer, pool_buffer, 0, attribute_offset, p_request.attribute_buffer_size);

	GPUEntry entry = {};
	entry.index_offset = index_offset / 4;
	entry.index_flags = (indexed ? 1u : 0u) | (p_request.indices_16 ? 2u : 0u);
	entry.attribute_offset = attribute_offset / 4;
	entry.attribute_stride = p_request.attribute_stride / 4;
	entry.uv_offset = p_request.uv_offset / 4;
	entry.uv_flags = (p_request.uv_compressed ? 1u : 0u) | (p_request.uv_clamp ? 2u : 0u);
	entry.layer = layer;
	entry.threshold = p_request.threshold;
	entry.uv_decode[0] = p_request.uv_decode.x;
	entry.uv_decode[1] = p_request.uv_decode.y;
	entry.uv_decode[2] = p_request.uv_decode.z;
	entry.uv_decode[3] = p_request.uv_decode.w;
	entry.uv_material[0] = p_request.uv_material.x;
	entry.uv_material[1] = p_request.uv_material.y;
	entry.uv_material[2] = p_request.uv_material.z;
	entry.uv_material[3] = p_request.uv_material.w;
	entry.albedo_alpha = p_request.albedo_alpha;

	const uint32_t index = entry_count++;
	rd->buffer_update(table_buffer, index * sizeof(GPUEntry), sizeof(GPUEntry), &entry);
	entries[key] = index;
	return index;
}

RID RaytracingAlpha::get_uniform_set(RID p_shader, uint32_t p_set) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL_V(uniform_set_cache, RID());
	RD::Uniform u_table(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, table_buffer);
	RD::Uniform u_pool(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, pool_buffer);
	RD::Uniform u_masks(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ mask_sampler, masks }));
	return uniform_set_cache->get_cache(p_shader, p_set, u_table, u_pool, u_masks);
}
