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
#include "core/math/color.h"
#include "core/math/transform_3d.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "servers/rendering/renderer_rd/effects/raytracing_alpha.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_multimesh.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_texture_average.glsl.gen.h"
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
		// The surface's entry in the alpha test table (RaytracingAlpha::get_entry()), or NO_ENTRY for an opaque one. An alpha
		// tested surface's instance is not opaque, so rays stop at its triangles and the shaders test them.
		uint32_t alpha_entry = RaytracingAlpha::NO_ENTRY;

		// A MultiMesh surface: the multimesh's transforms stay in its GPU buffer and a compute pass writes one instance of the
		// top level structure for each of them (transform is then the node's transform, not an instance's). All in vec4s.
		RID multimesh_buffer;
		uint32_t multimesh_count = 0;
		uint32_t multimesh_stride = 0;
		uint32_t multimesh_first = 0;
		Vector3 multimesh_center; // Where the multimesh is in world space, to give the nearest ones the instance budget first.

		// What a reflection or global illumination ray that hits this surface where the last frame did not show it sees
		// (rt_hit_inc.glsl): linear albedo, times the albedo texture when there is one (its average, or with hit detail on
		// the texture itself), linear emission times its energy, and the material's roughness, metallic and specular.
		Color hit_albedo = Color(0.5, 0.5, 0.5);
		Color hit_emission = Color(0, 0, 0, 0);
		RID hit_albedo_texture;
		float hit_roughness = 1.0;
		float hit_metallic = 0.0;
		float hit_specular = 0.5;
		// Where the albedo texture's UV comes from, for hit detail: the surface's attribute buffer (invalid: no UV), its size,
		// the record size and the first UV's offset in a record (bytes), whether the UV is two unorm16 values, and the
		// transform from the stored value to the texture's UV (decoding and the material's UV scale and offset together:
		// UV = raw * xy + zw).
		RID hit_attribute_buffer;
		uint32_t hit_attribute_size = 0;
		uint32_t hit_uv_stride = 0;
		uint32_t hit_uv_offset = 0;
		bool hit_uv_compressed = false;
		Vector4 hit_uv_transform = Vector4(1, 1, 0, 0);
	};

	// A multimesh surface waiting for its share of the instance budget.
	struct MultiMeshCandidate {
		float distance_squared = 0.0;
		uint32_t surface = 0;
	};

	// What a frame may spend on MultiMesh instances.
	struct MultiMeshLimits {
		uint32_t max_instances = 0; // Whole multimeshes are left out, farthest first, once the next one would exceed this.
		float max_distance = 0.0; // Instances farther than this from the camera are left inactive (0: no limit).
		Vector3 camera_position;
	};

	// Instance mask bits. Shadow rays carry a mask built from the light's shadow caster mask (bits 0 to 5, the 20 render
	// layers folded onto 6 bits) and never set MASK_GEOMETRY or MASK_ALPHA, so they only hit what casts shadows for them.
	// Every other ray uses MASK_GEOMETRY, which only opaque, visible surfaces have; the passes that test alpha add
	// MASK_ALPHA, which the visible surfaces with an alpha test have instead.
	enum : uint8_t {
		MASK_LAYER_BITS = 0x3F,
		MASK_ALPHA = 0x40,
		MASK_GEOMETRY = 0x80,
	};
	static uint8_t fold_layer_mask(uint32_t p_layer_mask);

private:
	static constexpr uint32_t INSTANCE_BUFFER_COUNT = 3;
	// Distinct albedo textures whose average colour the hit table can point at; slot 0 is white (no texture).
	static constexpr uint32_t TEXTURE_AVERAGE_SLOTS = 4096;
	// Hit detail: a small copy of each distinct albedo texture, with its mips, one layer of an RGBA8 array each (rgb as the
	// square root of the linear colour); layer 0 is never used, 0 meaning none. 22 MB, made on first use.
	static constexpr uint32_t DETAIL_SIZE = 128;
	static constexpr uint32_t DETAIL_MIPS = 8;
	static constexpr uint32_t DETAIL_LAYERS = 256;

	// One entry of the hit table per surface of the scene, in the order update() got them; an opaque instance's custom index
	// is its surface's entry. RTHitEntry in rt_hit_inc.glsl.
	struct HitEntry {
		float albedo[4]; // a: roughness.
		float emission[4]; // a: metallic.
		uint32_t vertex_address[2]; // The structure's own copy of the positions (float3, or unorm16 x 4 when compressed).
		uint32_t index_address[2]; // Its copy of the indices; 0 for a surface without.
		uint32_t flags; // HIT_FLAG_*.
		uint32_t texture_slot; // The albedo texture's average colour, 0 for none.
		uint32_t detail_layer; // Its layer of the hit detail array, 0 for none.
		float specular;
		uint32_t attribute_address[2]; // A copy of the attribute buffer, for the UVs; 0 for none.
		uint32_t uv_stride; // In uints.
		uint32_t uv_offset; // In uints.
		float uv_transform[4];
	};
	static_assert(sizeof(HitEntry) == 96, "RTHitEntry in rt_hit_inc.glsl is 96 bytes.");
	enum : uint32_t {
		HIT_FLAG_INDEXED = 1,
		HIT_FLAG_INDEX_16 = 2,
		HIT_FLAG_COMPRESSED = 4,
		HIT_FLAG_UV_COMPRESSED = 8,
		HIT_FLAG_DEFORMED = 16, // Skinned or blend shaped: the world space radiance cache leaves it out.
	};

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
		// Hit detail: a copy of the surface's attribute buffer with a device address, for the UVs, made the first time a
		// textured surface needs it.
		RID attribute_copy;
		RID attribute_source;
	};

	struct ScenarioTLAS {
		RID tlas;
		// Instance records written by the GPU, one buffer for each frame in flight, when the scene has MultiMesh surfaces.
		RID instance_buffers[INSTANCE_BUFFER_COUNT];
		uint32_t capacity = 0;
		uint32_t instance_count = 0;
		uint64_t built_frame = UINT64_MAX;
		uint64_t last_used_frame = 0;
		RID hit_table;
		uint32_t hit_table_capacity = 0; // Entries.
	};

	static RaytracingScene *singleton;

	HashMap<int64_t, SurfaceBLAS> blas_cache;
	HashMap<RID, ScenarioTLAS> scenarios;
	LocalVector<RD::AccelerationStructureInstance> instance_scratch;
	LocalVector<uint8_t> instance_bytes_scratch;
	LocalVector<RID> blas_list_scratch;
	LocalVector<MultiMeshCandidate> multimesh_order_scratch;

	RaytracingAlpha alpha;

	RtMultimeshShaderRD multimesh_shader;
	RID multimesh_shader_version;
	RID multimesh_pipeline;

	RtTextureAverageShaderRD texture_average_shader;
	RID texture_average_shader_version;
	RID texture_average_pipeline;
	RID texture_averages;
	RID texture_average_sampler;
	HashMap<RID, uint32_t> texture_average_slots;
	uint32_t texture_average_slot_count = 1;
	RID texture_detail_pipeline;
	RID texture_detail;
	RID texture_detail_sampler;
	HashMap<RID, uint32_t> texture_detail_layers;
	uint32_t texture_detail_layer_count = 1;
	bool hit_detail = false;
	LocalVector<HitEntry> hit_scratch;
	uint64_t frame = 0;
	uint64_t last_gc_frame = 0;

	// Statistics of the last update(), for the debug overlay and the frame cost notes.
	uint32_t stat_surface_count = 0;
	uint32_t stat_blas_built = 0;
	uint32_t stat_multimesh_instances = 0;
	uint32_t stat_multimesh_skipped = 0;

	const SurfaceBLAS *_get_blas(const Surface &p_surface);
	void _free_blas(SurfaceBLAS &p_blas);
	void _free_scenario(ScenarioTLAS &p_scenario);
	RID _update_with_multimeshes(ScenarioTLAS &p_scenario, const LocalVector<Surface> &p_surfaces, const MultiMeshLimits &p_limits);
	void _collect_garbage();
	uint32_t _texture_average_slot(RID p_texture);
	uint32_t _texture_detail_layer(RID p_texture);
	bool _attribute_copy(SurfaceBLAS &p_blas, const Surface &p_surface);
	void _update_hit_table(ScenarioTLAS &p_scenario, const LocalVector<Surface> &p_surfaces);

public:
	static RaytracingScene *get_singleton() { return singleton; }
	RaytracingAlpha *get_alpha() { return &alpha; }
	// True when the device has acceleration structures and ray queries.
	static bool is_device_supported();

	// Builds (or, when already built this frame, reuses) the top level structure of p_scenario from p_surfaces and
	// returns it. An invalid RID when there is nothing to trace or building failed.
	RID update(RID p_scenario, const LocalVector<Surface> &p_surfaces, uint64_t p_frame, const MultiMeshLimits &p_multimesh_limits);
	RID get_tlas(RID p_scenario) const;
	// The hit table of the scenario's last update() (RTHitTable in rt_hit_inc.glsl), and the average colour of every albedo
	// texture it points at (RTHitTextures).
	RID get_hit_table(RID p_scenario) const;
	RID get_texture_averages() const { return texture_averages; }
	// Whether update() gives textured surfaces their texture's detail (copies of the textures and of the attribute buffers):
	// set before update() from the qualities in use. get_texture_detail() is invalid until a texture needed it.
	void set_hit_detail(bool p_enabled) { hit_detail = p_enabled; }
	RID get_texture_detail() const { return texture_detail; }
	RID get_texture_detail_sampler() const { return texture_detail_sampler; }
	uint32_t get_surface_count() const { return stat_surface_count; }
	uint32_t get_blas_count() const { return blas_cache.size(); }
	uint32_t get_multimesh_instance_count() const { return stat_multimesh_instances; }
	uint32_t get_multimesh_skipped_count() const { return stat_multimesh_skipped; }

	RaytracingScene();
	~RaytracingScene();
};

} // namespace RendererRD
