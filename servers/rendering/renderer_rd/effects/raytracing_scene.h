/**************************************************************************/
/*  raytracing_scene.h                                                    */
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

#pragma once

#include "core/math/aabb.h"
#include "core/math/transform_3d.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "servers/rendering/rendering_device.h"

namespace RendererRD {

// The scene's acceleration structures for hardware ray tracing (Vulkan ray queries): one bottom level structure per
// mesh surface, one top level structure per scenario, rebuilt from the instances the scene cull hands over each frame.
//
// Mesh buffers are not created with the acceleration structure build input usage (it would cost every project that
// never traces a ray), so a surface's positions and indices are copied once, on the GPU, into buffers that have it. The
// copy is what makes ray tracing a pure run time switch.
class RaytracingScene {
public:
	// One traceable mesh surface of one instance.
	struct Surface {
		RID vertex_buffer; // The mesh surface's vertex buffer: tightly packed float3 positions come first.
		// What the structure is cached under (0: the vertex buffer's own id) and a number that changes whenever the positions
		// do; a surface whose number moved is copied and built again. Deformed meshes (skinned, blend shaped) draw from a
		// per instance buffer, so they take their instance's.
		int64_t key = 0;
		uint64_t version = 0;
		RID index_buffer;
		uint32_t vertex_count = 0;
		uint32_t index_count = 0;
		Transform3D transform;
		// The 8-bit RT instance mask. See the MASK_* constants.
		uint8_t mask = 0;
		// Meshes imported with compressed attributes keep positions as four 16 bit unsigned normalised values inside the
		// surface's AABB (RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES): the structure is built from those as they are and the
		// instance transform carries the AABB's scale and offset.
		bool compressed = false;
		AABB aabb;
	};

	// Instance mask bits. Shadow rays carry a mask built from the light's shadow caster mask (bits 0 to 6, the 20 render
	// layers folded onto 7 bits) and never set MASK_GEOMETRY, so they only hit what casts shadows for them; every other ray
	// uses MASK_GEOMETRY alone, which only opaque, visible surfaces have.
	enum : uint8_t {
		MASK_LAYER_BITS = 0x7F,
		MASK_GEOMETRY = 0x80,
	};
	static uint8_t fold_layer_mask(uint32_t p_layer_mask);

private:
	struct SurfaceBLAS {
		RID vertex_copy;
		RID index_copy;
		RID blas;
		uint32_t vertex_count = 0;
		uint32_t index_count = 0;
		bool compressed = false;
		uint64_t version = 0;
		RID source_index_buffer;
		uint64_t last_used_frame = 0;
	};

	struct ScenarioTLAS {
		RID tlas;
		uint32_t capacity = 0;
		uint32_t instance_count = 0;
		uint64_t built_frame = UINT64_MAX;
		uint64_t last_used_frame = 0;
	};

	static RaytracingScene *singleton;

	HashMap<int64_t, SurfaceBLAS> blas_cache;
	HashMap<RID, ScenarioTLAS> scenarios;
	LocalVector<RD::AccelerationStructureInstance> instance_scratch;
	uint64_t frame = 0;
	uint64_t last_gc_frame = 0;

	// Statistics of the last update(), for the debug overlay and the frame cost notes.
	uint32_t stat_surface_count = 0;
	uint32_t stat_blas_built = 0;

	const SurfaceBLAS *_get_blas(const Surface &p_surface);
	void _free_blas(SurfaceBLAS &p_blas);
	void _collect_garbage();

public:
	static RaytracingScene *get_singleton() { return singleton; }
	// True when the device has acceleration structures and ray queries.
	static bool is_device_supported();

	// Builds (or, when already built this frame, reuses) the top level structure of p_scenario from p_surfaces and
	// returns it. An invalid RID when there is nothing to trace or building failed.
	RID update(RID p_scenario, const LocalVector<Surface> &p_surfaces, uint64_t p_frame);
	RID get_tlas(RID p_scenario) const;
	uint32_t get_surface_count() const { return stat_surface_count; }
	uint32_t get_blas_count() const { return blas_cache.size(); }

	RaytracingScene();
	~RaytracingScene();
};

} // namespace RendererRD
