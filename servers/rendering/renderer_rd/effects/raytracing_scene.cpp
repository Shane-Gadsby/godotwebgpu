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

using namespace RendererRD;

RaytracingScene *RaytracingScene::singleton = nullptr;

// How many frames a surface's structure or a scenario's top level structure may go unused before it is freed.
static constexpr uint64_t RT_SCENE_IDLE_FRAMES = 300;
static constexpr uint64_t RT_SCENE_GC_INTERVAL = 60;

uint8_t RaytracingScene::fold_layer_mask(uint32_t p_layer_mask) {
	uint8_t folded = 0;
	for (uint32_t b = 0; b < 32; b++) {
		if (p_layer_mask & (1u << b)) {
			folded |= uint8_t(1u << (b % 7));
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
			if (existing->version != p_surface.version) {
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
		if (scenarios[scenario].tlas.is_valid()) {
			RD::get_singleton()->free_rid(scenarios[scenario].tlas);
		}
		scenarios.erase(scenario);
	}
}

RID RaytracingScene::get_tlas(RID p_scenario) const {
	const ScenarioTLAS *entry = scenarios.getptr(p_scenario);
	return entry ? entry->tlas : RID();
}

RID RaytracingScene::update(RID p_scenario, const LocalVector<Surface> &p_surfaces, uint64_t p_frame) {
	RD *rd = RD::get_singleton();
	frame = p_frame;

	ScenarioTLAS &scenario = scenarios[p_scenario];
	scenario.last_used_frame = frame;

	if (scenario.built_frame == frame) {
		// Another viewport already built this scenario's structure this frame; the scene it holds is the same.
		return scenario.tlas;
	}

	stat_blas_built = 0;
	instance_scratch.clear();

	for (const Surface &surface : p_surfaces) {
		const SurfaceBLAS *blas = _get_blas(surface);
		if (blas == nullptr) {
			continue;
		}
		RD::AccelerationStructureInstance instance;
		instance.transform = surface.transform;
		if (surface.compressed) {
			instance.transform = surface.transform * Transform3D(Basis::from_scale(surface.aabb.size), surface.aabb.position);
		}
		instance.id = uint32_t(instance_scratch.size()) & 0xFFFFFF;
		instance.mask = surface.mask;
		instance.flags = RD::ACCELERATION_STRUCTURE_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT | RD::ACCELERATION_STRUCTURE_INSTANCE_FORCE_OPAQUE_BIT;
		instance.blas = blas->blas;
		instance_scratch.push_back(instance);
	}

	stat_surface_count = instance_scratch.size();

	if (instance_scratch.is_empty()) {
		return RID();
	}

	if (scenario.tlas.is_null() || scenario.capacity < instance_scratch.size()) {
		if (scenario.tlas.is_valid()) {
			rd->free_rid(scenario.tlas);
		}
		scenario.capacity = MAX(1024u, uint32_t(instance_scratch.size()) + uint32_t(instance_scratch.size()) / 2);
		scenario.tlas = rd->tlas_create(scenario.capacity, RD::ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT);
		ERR_FAIL_COND_V_MSG(scenario.tlas.is_null(), RID(), "Ray tracing: could not create the scene's top level acceleration structure.");
	}

	if (rd->tlas_build(scenario.tlas, Span<RD::AccelerationStructureInstance>(instance_scratch.ptr(), instance_scratch.size())) != OK) {
		return RID();
	}

	scenario.instance_count = instance_scratch.size();
	scenario.built_frame = frame;

	if (frame - last_gc_frame >= RT_SCENE_GC_INTERVAL) {
		last_gc_frame = frame;
		_collect_garbage();
	}

	return scenario.tlas;
}

RaytracingScene::RaytracingScene() {
	singleton = this;
}

RaytracingScene::~RaytracingScene() {
	RD *rd = RD::get_singleton();
	if (rd) {
		for (KeyValue<int64_t, SurfaceBLAS> &E : blas_cache) {
			_free_blas(E.value);
		}
		for (KeyValue<RID, ScenarioTLAS> &E : scenarios) {
			if (E.value.tlas.is_valid()) {
				rd->free_rid(E.value.tlas);
			}
		}
	}
	singleton = nullptr;
}
