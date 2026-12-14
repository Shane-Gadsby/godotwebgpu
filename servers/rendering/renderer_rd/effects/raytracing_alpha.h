/**************************************************************************/
/*  raytracing_alpha.h                                                    */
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

#include "core/math/vector4.h"
#include "core/templates/hash_map.h"
#include "core/templates/rid.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_alpha_mask.glsl.gen.h"
#include "servers/rendering/rendering_device.h"

namespace RendererRD {

// What the ray traced scene needs to alpha test a surface whose material cuts holes in it (leaves, fences, hair cards):
// ray queries stop at the triangles of such an instance as candidates and rt_alpha_inc.glsl decides whether the ray hits.
//
// - A table with one entry per (mesh surface, material): where the surface's indices and UVs are, the material's UV
//   transform, alpha scissor threshold and which mask layer to read.
// - A pool buffer the entries point into: each surface's index buffer and attribute buffer, copied as they are, once.
// - A mask texture array: the alpha channel of each distinct albedo texture, resampled to a fixed size, one layer each.
//
// All of it is bound as set 1 of the passes that trace shadow and ambient occlusion rays. Reflections and global
// illumination only trace opaque surfaces: an alpha tested one is invisible to them.
class RaytracingAlpha {
public:
	static constexpr uint32_t MASK_SIZE = 512;
	static constexpr uint32_t MASK_LAYERS = 64;
	static constexpr uint32_t MAX_ENTRIES = 8192;
	static constexpr uint32_t NO_ENTRY = UINT32_MAX;

	// Everything the scene gathers about one alpha tested surface.
	struct Request {
		RID vertex_buffer; // Identifies the surface.
		uint64_t version = 0; // Changes with the surface's geometry.
		RID index_buffer;
		uint32_t index_count = 0;
		bool indices_16 = true;
		RID attribute_buffer;
		uint32_t attribute_buffer_size = 0;
		uint32_t attribute_stride = 0; // Bytes.
		uint32_t uv_offset = 0; // Bytes.
		bool uv_compressed = false;
		bool uv_clamp = false; // Clamp the mask UV to the texture instead of repeating it (an rt_alpha_mask).
		Vector4 uv_decode;
		RID albedo_texture; // Invalid: the material has none, only its colour's alpha counts.
		float threshold = 0.5;
		Vector4 uv_material = Vector4(1, 1, 0, 0); // The material's UV scale (xy) and offset (zw).
		float albedo_alpha = 1.0;
	};

private:
	struct GPUEntry {
		uint32_t index_offset;
		uint32_t index_flags;
		uint32_t attribute_offset;
		uint32_t attribute_stride;
		uint32_t uv_offset;
		uint32_t uv_flags;
		uint32_t layer;
		float threshold;
		float uv_decode[4];
		float uv_material[4];
		float albedo_alpha;
		float pad[3];
	};
	static_assert(sizeof(GPUEntry) == 80, "RTAlphaEntry in rt_alpha_inc.glsl is 80 bytes.");

	RtAlphaMaskShaderRD mask_shader;
	RID mask_shader_version;
	RID mask_pipeline;

	RID table_buffer;
	RID pool_buffer;
	uint32_t pool_capacity = 0; // Bytes.
	uint32_t pool_used = 0; // Bytes.
	RID masks;
	RID mask_sampler;
	RID source_sampler;

	HashMap<uint64_t, uint32_t> entries;
	uint32_t entry_count = 0;
	HashMap<RID, uint32_t> mask_layers;
	uint32_t mask_layer_count = 1; // Layer 0 is all white, for a material with no texture.

	uint32_t _mask_layer(RID p_texture);
	bool _pool_allocate(uint32_t p_bytes, uint32_t &r_offset);

public:
	// The entry of a surface for the table, made on first use. NO_ENTRY when it cannot be had (table or pool full, no more
	// mask layers, an unusable texture): the surface then stays out of the scene.
	uint32_t get_entry(const Request &p_request);

	// The uniform set the passes that test alpha bind (set 1, or set 2 in the reflection and global illumination passes),
	// made for p_shader.
	RID get_uniform_set(RID p_shader, uint32_t p_set = 1);

	RaytracingAlpha();
	~RaytracingAlpha();
};

} // namespace RendererRD
