/**************************************************************************/
/*  mesh_storage.h                                                        */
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

#include "core/os/mutex.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid_owner.h"
#include "core/templates/safe_refcount.h"
#include "core/templates/self_list.h"
#include "servers/rendering/renderer_compositor.h"
#include "servers/rendering/renderer_rd/shaders/skeleton.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/skeleton_normals.glsl.gen.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/storage/mesh_storage.h"
#include "servers/rendering/storage/utilities.h"

namespace VirtualGeometry {
struct PageFile;
} // namespace VirtualGeometry

namespace RendererRD {

class MeshStorage : public RendererMeshStorage {
public:
	enum DefaultRDBuffer {
		DEFAULT_RD_BUFFER_VERTEX,
		DEFAULT_RD_BUFFER_NORMAL,
		DEFAULT_RD_BUFFER_TANGENT,
		DEFAULT_RD_BUFFER_COLOR,
		DEFAULT_RD_BUFFER_TEX_UV,
		DEFAULT_RD_BUFFER_TEX_UV2,
		DEFAULT_RD_BUFFER_CUSTOM0,
		DEFAULT_RD_BUFFER_CUSTOM1,
		DEFAULT_RD_BUFFER_CUSTOM2,
		DEFAULT_RD_BUFFER_CUSTOM3,
		DEFAULT_RD_BUFFER_BONES,
		DEFAULT_RD_BUFFER_WEIGHTS,
		DEFAULT_RD_BUFFER_MAX,
	};

	enum IndirectMultiMesh : uint32_t {
		INDIRECT_MULTIMESH_COMMAND_STRIDE = 5
	};

private:
	static MeshStorage *singleton;

	RID default_rd_storage_buffer;

	/* Mesh */

	RID mesh_default_rd_buffers[DEFAULT_RD_BUFFER_MAX];

	struct MeshInstance;

	struct Mesh {
		struct Surface {
			RSE::PrimitiveType primitive = RSE::PRIMITIVE_POINTS;
			uint64_t format = 0;

			uint32_t vertex_count = 0;
			RID vertex_buffer;
			uint32_t vertex_buffer_size = 0;

			RID attribute_buffer;
			uint32_t attribute_buffer_size = 0;

			RID skin_buffer;
			uint32_t skin_buffer_size = 0;

			// A different pipeline needs to be allocated
			// depending on the inputs available in the
			// material.
			// There are never that many geometry/material
			// combinations, so a simple array is the most
			// cache-efficient structure.

			struct Version {
				uint64_t input_mask = 0;
				uint32_t current_buffer = 0;
				uint32_t previous_buffer = 0;
				bool input_motion_vectors = false;
				bool point_size_emulated = false;
				RD::VertexFormatID vertex_format = 0;
				RID vertex_array;
			};

			SpinLock version_lock; //needed to access versions
			Version *versions = nullptr; //allocated on demand
			uint32_t version_count = 0;

			RID index_buffer;
			uint32_t index_buffer_size = 0;
			RID index_array;
			uint32_t index_count = 0;

			struct LOD {
				float edge_length = 0.0;
				uint32_t index_count = 0;
				RID index_buffer;
				uint32_t index_buffer_size = 0;
				RID index_array;
			};

			LOD *lods = nullptr;
			uint32_t lod_count = 0;

			AABB aabb;

			// Counts changes to the vertex buffer made in place (surface_update_vertex_region), for the ray tracing scene.
			uint64_t geometry_version = 0;

			Vector<AABB> bone_aabbs;

			// Transform used in runtime bone AABBs compute.
			// As bone AABBs are saved in Mesh space, but bones animation is in Skeleton space.
			Transform3D mesh_to_skeleton_xform;

			Vector4 uv_scale;

			RID blend_shape_buffer;
			uint32_t blend_shape_buffer_size = 0;

			RID material;

			uint32_t render_index = 0;
			uint64_t render_pass = 0;

			uint32_t multimesh_render_index = 0;
			uint64_t multimesh_render_pass = 0;

			uint32_t particles_render_index = 0;
			uint64_t particles_render_pass = 0;

			RID uniform_set;

			// ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS: each vertex's rest normal and surrounding triangles
			// (see SkinnedNormals), and the second skinning pass's uniform set for them.
			RID normals_buffer;
			RID normals_uniform_set;
			bool normals_packed_neighbors = false;

			// Virtualized geometry: the serialized cluster DAG, and the renderer's GPU copy of it (made on first use,
			// owned by RendererRD::VirtualGeometry, freed with the surface).
			Vector<uint8_t> virtual_geometry;
			void *virtual_geometry_gpu = nullptr;
			// When the data names a page file that matches the surface (see VirtualGeometry::PageFile), the pages are read from
			// it and `virtual_geometry` is kept without its payload; a deferred surface then keeps none of its arrays either,
			// and reads them from the file when its buffers are made or the surface is read back.
			VirtualGeometry::PageFile *virtual_geometry_page_file = nullptr;

			// When virtual geometry streams the vertices of a surface, the surface's own vertex and index buffers are
			// made only when something draws or reads it the ordinary way (a viewport with virtual geometry off, a
			// transparent pass, a bake): until then video memory holds only the pages the cull uses, which copy their
			// vertices out of the data kept here. Null for every other surface.
			struct Deferred {
				Vector<uint8_t> vertex_data;
				Vector<uint8_t> attribute_data;
				Vector<uint8_t> index_data; // Empty while index_in_blob.
				Vector<Vector<uint8_t>> lod_index_data;
				// The index data is not kept: the leaf clusters of the surface's virtual geometry data (which stays in memory
				// whole) hold every triangle, and the buffers' indices are made from them when something needs them.
				bool index_in_blob = false;
				SafeFlag buffers_made;
			};
			Deferred *deferred = nullptr;

			// Web: what a surface built from arrays at run time was made from, until the second frame after (shared
			// with the caller, not copied). mesh_get_surface() answers from it, where a read back would be empty.
			RenderingServerTypes::SurfaceData *kept_arrays = nullptr;
			uint64_t kept_frame = 0;
		};

		uint32_t blend_shape_count = 0;
		RSE::BlendShapeMode blend_shape_mode = RSE::BLEND_SHAPE_MODE_NORMALIZED;

		Surface **surfaces = nullptr;
		uint32_t surface_count = 0;

		bool has_bone_weights = false;

		AABB aabb;
		AABB custom_aabb;
		uint64_t skeleton_aabb_version = 0;
		RID skeleton_aabb_rid;

		Vector<RID> material_cache;

		List<MeshInstance *> instances;

		RID shadow_mesh;
		HashSet<Mesh *> shadow_owners;

		String path;

		Dependency dependency;
	};

	mutable RID_Owner<Mesh, true> mesh_owner;

	/* Mesh Instance API */

	struct MeshInstance {
		Mesh *mesh = nullptr;
		RID skeleton;
		struct Surface {
			RID vertex_buffer[2];
			RID uniform_set[2];
			RID normals_uniform_set[2]; // Only with Mesh::Surface::normals_buffer.
			uint32_t current_buffer = 0;
			uint32_t previous_buffer = 0;
			uint64_t last_change = 0;

			Mesh::Surface::Version *versions = nullptr; //allocated on demand
			uint32_t version_count = 0;
		};
		LocalVector<Surface> surfaces;
		LocalVector<float> blend_weights;

		RID blend_weights_buffer;
		List<MeshInstance *>::Element *I = nullptr; //used to erase itself
		uint64_t skeleton_version = 0;
		bool dirty = false;
		bool weights_dirty = false;
		SelfList<MeshInstance> weight_update_list;
		SelfList<MeshInstance> array_update_list;
		Transform2D canvas_item_transform_2d;
		MeshInstance() :
				weight_update_list(this), array_update_list(this) {}
	};

	RD::VertexFormatID _mesh_surface_generate_vertex_format(uint64_t p_surface_format, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated, uint32_t &r_position_stride);
	void _mesh_surface_generate_version_for_input_mask(Mesh::Surface::Version &v, Mesh::Surface *s, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, MeshInstance::Surface *mis = nullptr, uint32_t p_current_buffer = 0, uint32_t p_previous_buffer = 0);
	RID _mesh_vertex_array_create(uint64_t p_format, RID p_vertex_buffer, RID p_vertex_buffer_previous, RID p_attribute_buffer, RID p_skin_buffer, uint32_t p_vertex_count, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated, RD::VertexFormatID &r_vertex_format);

	// Deferred surfaces (see Mesh::Surface::Deferred).
	Mutex deferred_mutex;
	bool _mesh_surface_can_defer(const RenderingServerTypes::SurfaceData &p_surface, const Vector<uint8_t> &p_virtual_geometry, bool p_use_as_storage) const;
	void _mesh_surface_make_buffers(Mesh::Surface *s);
	void _mesh_surface_update_deferred(Mesh::Surface *s, Vector<uint8_t> Mesh::Surface::Deferred::*p_data, int p_offset, const Vector<uint8_t> &p_update);
	// Page files (see Mesh::Surface::virtual_geometry_page_file).
	VirtualGeometry::PageFile *_virtual_geometry_open_page_file(const RenderingServerTypes::SurfaceData &p_surface, const Vector<uint8_t> &p_virtual_geometry) const;
	VirtualGeometry::PageFile *_virtual_geometry_open_external(const RenderingServerTypes::SurfaceData &p_surface) const;
	bool _virtual_geometry_materialise(RenderingServerTypes::SurfaceData &r_surface) const; // A surface saved without its arrays gets them back from its file.
	Vector<uint8_t> _mesh_surface_index_data(const Mesh::Surface &s) const; // The index data the surface's deferred buffers are made from.
	void _mesh_surface_keep_index_data(Mesh::Surface *s); // The index data of a surface that does not keep it, made and kept.
	Vector<uint8_t> _virtual_geometry_whole(const Mesh::Surface &s) const; // The data with its payload, as it is saved.
	static bool _virtual_geometry_pad_vertex_data(uint64_t p_format);
	void _virtual_geometry_detach_page_file(Mesh::Surface *s); // Back to the data and arrays in memory.
	_FORCE_INLINE_ void _mesh_surface_ensure_buffers(Mesh::Surface *s) const {
		if (unlikely(s->deferred != nullptr && !s->deferred->buffers_made.is_set())) {
			const_cast<MeshStorage *>(this)->_mesh_surface_make_buffers(s);
		}
	}
	void _mesh_surface_clear(Mesh *p_mesh, int p_surface);
	void _mesh_surface_drop_kept_arrays(Mesh::Surface *s) const;
	LocalVector<RID> kept_meshes; // Meshes with a surface that has kept_arrays.
	uint64_t kept_arrays_frame = 0;

	void _mesh_instance_clear(MeshInstance *mi);
	void _mesh_instance_add_surface(MeshInstance *mi, Mesh *mesh, uint32_t p_surface);
	void _mesh_instance_add_surface_buffer(MeshInstance *mi, Mesh *mesh, MeshInstance::Surface *s, uint32_t p_surface, uint32_t p_buffer_index);
	void _mesh_instance_remove_surface(MeshInstance *mi, int p_surface);

	mutable RID_Owner<MeshInstance> mesh_instance_owner;

	SelfList<MeshInstance>::List dirty_mesh_instance_weights;
	SelfList<MeshInstance>::List dirty_mesh_instance_arrays;

	/* MultiMesh */

	struct MultiMesh {
		RID mesh;
		int instances = 0;
		RSE::MultimeshTransformFormat xform_format = RSE::MULTIMESH_TRANSFORM_3D;
		bool uses_colors = false;
		bool uses_custom_data = false;
		int visible_instances = -1;
		AABB aabb;
		AABB custom_aabb;
		bool aabb_dirty = false;
		bool buffer_set = false;
		bool indirect = false;
		bool motion_vectors_enabled = false;
		uint32_t motion_vectors_current_offset = 0;
		uint32_t motion_vectors_previous_offset = 0;
		uint64_t motion_vectors_last_change = -1;
		uint32_t stride_cache = 0;
		uint32_t color_offset_cache = 0;
		uint32_t custom_data_offset_cache = 0;

		Vector<float> data_cache; //used if individual setting is used
		// Drivers with asynchronous readback (the web): the last multimesh_set_buffer() data, kept (copy on write) so
		// that making the cache local does not have to read the buffer back, which returns nothing yet (TASKS §2.55).
		Vector<float> set_buffer_copy;
		bool *data_cache_dirty_regions = nullptr;
		uint32_t data_cache_dirty_region_count = 0;
		bool *previous_data_cache_dirty_regions = nullptr;
		uint32_t previous_data_cache_dirty_region_count = 0;

		RID buffer; //storage buffer
		RID uniform_set_3d;
		RID uniform_set_2d;
		RID command_buffer; //used if indirect setting is used

		bool dirty = false;
		MultiMesh *dirty_list = nullptr;

		RendererMeshStorage::MultiMeshInterpolator interpolator;

		Dependency dependency;
	};

	mutable RID_Owner<MultiMesh, true> multimesh_owner;

	MultiMesh *multimesh_dirty_list = nullptr;

	_FORCE_INLINE_ void _multimesh_make_local(MultiMesh *multimesh) const;
	_FORCE_INLINE_ void _multimesh_enable_motion_vectors(MultiMesh *multimesh);
	_FORCE_INLINE_ void _multimesh_update_motion_vectors_data_cache(MultiMesh *multimesh);
	_FORCE_INLINE_ bool _multimesh_uses_motion_vectors(MultiMesh *multimesh);
	_FORCE_INLINE_ void _multimesh_mark_dirty(MultiMesh *multimesh, int p_index, bool p_aabb);
	_FORCE_INLINE_ void _multimesh_mark_all_dirty(MultiMesh *multimesh, bool p_data, bool p_aabb);
	_FORCE_INLINE_ void _multimesh_re_create_aabb(MultiMesh *multimesh, const float *p_data, int p_instances);
	_FORCE_INLINE_ void _multimesh_create_indirect_command_buffer(MultiMesh *multimesh);

	/* Skeleton */

	struct SkeletonShader {
		struct PushConstant {
			uint32_t has_normal;
			uint32_t has_tangent;
			uint32_t has_skeleton;
			uint32_t has_blend_shape;

			uint32_t vertex_count;
			uint32_t vertex_stride;
			uint32_t skin_stride;
			uint32_t skin_weight_offset;

			uint32_t blend_shape_count;
			uint32_t normalized_blend_shapes;
			uint32_t normal_tangent_stride;
			uint32_t bone_offset; // vec4 offset into atlas buffer (replaces pad1)
			float skeleton_transform_x[2];
			float skeleton_transform_y[2];

			float skeleton_transform_offset[2];
			float inverse_transform_x[2];

			float inverse_transform_y[2];
			float inverse_transform_offset[2];
		};

		enum {
			UNIFORM_SET_INSTANCE = 0,
			UNIFORM_SET_SURFACE = 1,
			UNIFORM_SET_SKELETON = 2,
		};
		enum {
			SHADER_MODE_2D,
			SHADER_MODE_3D,
			SHADER_MODE_MAX
		};

		SkeletonShaderRD shader;
		RID version;
		RID version_shader[SHADER_MODE_MAX];
		RID pipeline[SHADER_MODE_MAX];

		RID default_skeleton_uniform_set;
	} skeleton_shader;

	// The second skinning pass, for surfaces with ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS. Made on first use.
	struct SkeletonNormalsShader {
		struct PushConstant {
			uint32_t vertex_count;
			uint32_t skin_stride;
			uint32_t skin_weight_offset;
			uint32_t bone_offset;

			uint32_t normal_tangent_stride;
			uint32_t has_tangent;
			uint32_t has_skeleton;
			uint32_t packed_neighbors;
		};

		SkeletonNormalsShaderRD shader;
		RID version;
		RID version_shader;
		RID pipeline;
	} skeleton_normals_shader;

	void _skinned_normals_surface_setup(Mesh::Surface *s, const RenderingServerTypes::SurfaceData &p_surface);

	struct Skeleton {
		bool use_2d = false;
		int size = 0;
		LocalVector<float> data;
		RID buffer; // Per-skeleton buffer (used when atlas is disabled)

		bool dirty = false;
		Skeleton *dirty_list = nullptr;
		Transform2D base_transform_2d;

		RID uniform_set_3d;
		RID uniform_set_mi;

		uint32_t atlas_offset = 0; // Offset in vec4s into the atlas buffer
		uint32_t atlas_alloc_size = 0; // Allocated size in floats in the atlas

		uint64_t version = 1;

		Dependency dependency;
	};

	mutable RID_Owner<Skeleton, true> skeleton_owner;

	_FORCE_INLINE_ void _skeleton_make_dirty(Skeleton *skeleton);

	Skeleton *skeleton_dirty_list = nullptr;

	// Skeleton atlas: single GPU buffer holding all bone data (WebGPU optimization)
	bool use_skeleton_atlas = false;
	RID skeleton_atlas_buffer;
	RID skeleton_atlas_uniform_set; // For compute skinning shader.
	mutable RID skeleton_atlas_uniform_set_3d; // For scene draw shader (lazily created).
	LocalVector<float> skeleton_atlas_data; // CPU mirror
	uint32_t skeleton_atlas_used = 0; // Floats used (bump high-water mark)
	uint32_t skeleton_atlas_capacity = 0; // Floats allocated

	// Reclaim path for the bump allocator above: freed/resized skeleton slots
	// go on this free list instead of being lost, so long-running dynamic
	// scenes that create/destroy skeletons don't grow the atlas without bound.
	struct AtlasFreeBlock {
		uint32_t offset = 0; // In floats.
		uint32_t size = 0; // In floats.
	};
	LocalVector<AtlasFreeBlock> skeleton_atlas_free_list; // Sorted and coalesced by offset.
	uint32_t skeleton_atlas_free_floats = 0; // Sum of skeleton_atlas_free_list sizes.

	struct _SkeletonAtlasOffsetLess {
		_FORCE_INLINE_ bool operator()(const Skeleton *p_a, const Skeleton *p_b) const {
			return p_a->atlas_offset < p_b->atlas_offset;
		}
	};

	uint32_t _skeleton_atlas_alloc(uint32_t p_floats_needed);
	void _skeleton_atlas_free(uint32_t p_offset, uint32_t p_size);
	void _skeleton_atlas_defragment();
	void _skeleton_atlas_ensure_capacity(uint32_t p_floats_needed);
	void _skeleton_atlas_rebuild_uniform_set();

	enum AttributeLocation {
		ATTRIBUTE_LOCATION_PREV_VERTEX = 12,
		ATTRIBUTE_LOCATION_PREV_NORMAL = 13,
		ATTRIBUTE_LOCATION_PREV_TANGENT = 14
	};

public:
	static MeshStorage *get_singleton();

	MeshStorage();
	virtual ~MeshStorage();

	bool free(RID p_rid);

	RID get_default_rd_storage_buffer() const { return default_rd_storage_buffer; }

	/* MESH API */

	bool owns_mesh(RID p_rid) { return mesh_owner.owns(p_rid); }

	virtual RID mesh_allocate() override;
	virtual void mesh_initialize(RID p_mesh) override;
	virtual void mesh_free(RID p_rid) override;

	virtual void mesh_set_blend_shape_count(RID p_mesh, int p_blend_shape_count) override;

	/// Return stride
	virtual void mesh_add_surface(RID p_mesh, const RenderingServerTypes::SurfaceData &p_surface) override;

	virtual int mesh_get_blend_shape_count(RID p_mesh) const override;

	virtual void mesh_set_blend_shape_mode(RID p_mesh, RSE::BlendShapeMode p_mode) override;
	virtual RSE::BlendShapeMode mesh_get_blend_shape_mode(RID p_mesh) const override;

	virtual void mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	static Vector<uint8_t> _virtual_geometry_current(const Vector<uint8_t> &p_data);
	virtual void mesh_surface_set_virtual_geometry(RID p_mesh, int p_surface, const Vector<uint8_t> &p_data) override;
	virtual Vector<uint8_t> mesh_surface_get_virtual_geometry(RID p_mesh, int p_surface) const override;
	virtual bool mesh_surface_has_virtual_geometry(RID p_mesh, int p_surface) const override;
	virtual bool is_virtual_geometry_supported() const override;
	virtual bool virtual_geometry_uses_page_files() const override;
	virtual void virtual_geometry_set_streaming_budget(double p_megabytes) override;
	virtual double virtual_geometry_get_streaming_budget() const override;
	virtual void virtual_geometry_set_streaming_upload_rate(double p_megabytes_per_frame) override;
	virtual double virtual_geometry_get_streaming_upload_rate() const override;
	virtual Dictionary virtual_geometry_get_streaming_info() const override;
	virtual bool is_gpu_driven_supported() const override;
	virtual void mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_surface_update_skin_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_surface_update_index_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;

	virtual void mesh_surface_set_material(RID p_mesh, int p_surface, RID p_material) override;
	virtual RID mesh_surface_get_material(RID p_mesh, int p_surface) const override;

	virtual RenderingServerTypes::SurfaceData mesh_get_surface(RID p_mesh, int p_surface) const override;

	virtual RID mesh_surface_get_vertex_buffer_rd_rid(RID p_mesh, int p_surface) const override;
	virtual RID mesh_surface_get_attribute_buffer_rd_rid(RID p_mesh, int p_surface) const override;
	virtual RID mesh_surface_get_skin_buffer_rd_rid(RID p_mesh, int p_surface) const override;
	virtual RID mesh_surface_get_index_buffer_rd_rid(RID p_mesh, int p_surface) const override;

	virtual int mesh_get_surface_count(RID p_mesh) const override;

	virtual void mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) override;
	virtual AABB mesh_get_custom_aabb(RID p_mesh) const override;

	virtual AABB mesh_get_aabb(RID p_mesh, RID p_skeleton = RID()) override;
	virtual void mesh_set_shadow_mesh(RID p_mesh, RID p_shadow_mesh) override;

	virtual void mesh_set_path(RID p_mesh, const String &p_path) override;
	virtual String mesh_get_path(RID p_mesh) const override;

	virtual void mesh_clear(RID p_mesh) override;
	virtual void mesh_surface_remove(RID p_mesh, int p_surface) override;

	virtual void mesh_debug_usage(List<RenderingServerTypes::MeshInfo> *r_info) override;

	virtual bool mesh_needs_instance(RID p_mesh, bool p_has_skeleton) override;

	_FORCE_INLINE_ const RID *mesh_get_surface_count_and_materials(RID p_mesh, uint32_t &r_surface_count) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		ERR_FAIL_NULL_V(mesh, nullptr);
		r_surface_count = mesh->surface_count;
		if (r_surface_count == 0) {
			return nullptr;
		}
		if (mesh->material_cache.is_empty()) {
			mesh->material_cache.resize(mesh->surface_count);
			for (uint32_t i = 0; i < r_surface_count; i++) {
				mesh->material_cache.write[i] = mesh->surfaces[i]->material;
			}
		}

		return mesh->material_cache.ptr();
	}

	_FORCE_INLINE_ void *mesh_get_surface(RID p_mesh, uint32_t p_surface_index) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		ERR_FAIL_NULL_V(mesh, nullptr);
		ERR_FAIL_UNSIGNED_INDEX_V(p_surface_index, mesh->surface_count, nullptr);

		return mesh->surfaces[p_surface_index];
	}

	_FORCE_INLINE_ RID mesh_get_shadow_mesh(RID p_mesh) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		ERR_FAIL_NULL_V(mesh, RID());

		return mesh->shadow_mesh;
	}

	_FORCE_INLINE_ RSE::PrimitiveType mesh_surface_get_primitive(void *p_surface) {
		Mesh::Surface *surface = reinterpret_cast<Mesh::Surface *>(p_surface);
		return surface->primitive;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_vertex_count(void *p_surface) {
		Mesh::Surface *surface = reinterpret_cast<Mesh::Surface *>(p_surface);
		return surface->vertex_count;
	}

	_FORCE_INLINE_ bool mesh_surface_has_lod(void *p_surface) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->lod_count > 0;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_vertices_drawn_count(void *p_surface) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->index_count ? s->index_count : s->vertex_count;
	}

	// The indices a draw of this surface at this mesh LOD uses (0 for a surface drawn without an index buffer).
	_FORCE_INLINE_ uint32_t mesh_surface_get_index_count_at_lod(void *p_surface, uint32_t p_lod) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		const bool deferred = s->deferred != nullptr; // Its index arrays are made when first asked for.
		if (p_lod == 0) {
			return (deferred || s->index_array.is_valid()) ? s->index_count : 0;
		}
		return (p_lod - 1 < s->lod_count && (deferred || s->lods[p_lod - 1].index_array.is_valid())) ? s->lods[p_lod - 1].index_count : 0;
	}

	_FORCE_INLINE_ AABB mesh_surface_get_aabb(void *p_surface) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->aabb;
	}

	_FORCE_INLINE_ uint64_t mesh_surface_get_geometry_version(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->geometry_version;
	}

	// The buffer a mesh instance (skinned or blend shaped) deforms one surface's vertices into, with a number that changes
	// each time it is deformed, for the ray tracing scene. A null RID means the surface is drawn from the mesh's own buffer.
	_FORCE_INLINE_ RID mesh_instance_surface_get_deformed_buffer(RID p_mesh_instance, uint32_t p_surface, RID &r_stable_buffer, uint64_t &r_version) const {
		MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
		if (mi == nullptr || p_surface >= mi->surfaces.size()) {
			return RID();
		}
		const MeshInstance::Surface &mis = mi->surfaces[p_surface];
		if (mis.last_change == 0 || mis.vertex_buffer[mis.current_buffer].is_null() || mis.vertex_buffer[0].is_null()) {
			return RID();
		}
		r_stable_buffer = mis.vertex_buffer[0];
		r_version = mis.last_change;
		return mis.vertex_buffer[mis.current_buffer];
	}

	_FORCE_INLINE_ uint64_t mesh_surface_get_format(void *p_surface) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->format;
	}

	_FORCE_INLINE_ bool mesh_surface_has_virtual_geometry(void *p_surface) const {
		return !reinterpret_cast<Mesh::Surface *>(p_surface)->virtual_geometry.is_empty();
	}

	_FORCE_INLINE_ const Vector<uint8_t> &mesh_surface_get_virtual_geometry_data(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->virtual_geometry;
	}

	// Whether virtual geometry may stream this surface's vertices: its vertex data, kept in system memory, for copying the
	// vertices of each page into the vertex pool. False when the surface has its own vertex buffers only, or when its pages
	// (and their vertices) are read from a page file.
	_FORCE_INLINE_ bool mesh_surface_get_virtual_geometry_vertex_source(void *p_surface, const uint8_t *&r_vertex_data, const uint8_t *&r_attribute_data) const {
		const Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		if (s->deferred == nullptr || s->virtual_geometry_page_file != nullptr) {
			return false;
		}
		r_vertex_data = s->deferred->vertex_data.ptr();
		r_attribute_data = s->deferred->attribute_data.ptr();
		return true;
	}

	// The page file a surface's pages are read from, or null when they are in memory. When the surface streams its vertices
	// (mesh_surface_streams_virtual_geometry_vertices()), the file's records carry them too.
	_FORCE_INLINE_ const VirtualGeometry::PageFile *mesh_surface_get_virtual_geometry_page_file(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->virtual_geometry_page_file;
	}

	// Whether virtual geometry streams the surface's vertices (it made no buffers of its own for it when it was added).
	_FORCE_INLINE_ bool mesh_surface_streams_virtual_geometry_vertices(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->deferred != nullptr;
	}

	// Whether the surface's own vertex and index buffers exist (false while virtual geometry streams its vertices and
	// nothing has drawn it the ordinary way).
	_FORCE_INLINE_ bool mesh_surface_has_buffers(void *p_surface) const {
		const Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->deferred == nullptr || s->deferred->buffers_made.is_set();
	}

	// A vertex array over buffers laid out as a surface of this format with p_vertex_count vertices is (positions, then
	// normals and tangents, in the vertex buffer; the rest interleaved in the attribute buffer): virtual geometry's vertex
	// pool.
	RID mesh_format_vertex_array_create(uint64_t p_format, RID p_vertex_buffer, RID p_attribute_buffer, uint32_t p_vertex_count, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, RD::VertexFormatID &r_vertex_format) {
		return _mesh_vertex_array_create(p_format, p_vertex_buffer, RID(), p_attribute_buffer, RID(), p_vertex_count, p_input_mask, false, p_input_motion_vectors, p_point_size_emulated, r_vertex_format);
	}

	// The renderer's GPU copy of a surface's virtual geometry, owned by the surface (see VirtualGeometryRD).
	_FORCE_INLINE_ void *&mesh_surface_get_virtual_geometry_gpu(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->virtual_geometry_gpu;
	}

	_FORCE_INLINE_ RSE::PrimitiveType mesh_surface_get_primitive_type(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->primitive;
	}

	_FORCE_INLINE_ Vector4 mesh_surface_get_uv_scale(void *p_surface) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		return s->uv_scale;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_attribute_buffer_size(void *p_surface) const {
		return reinterpret_cast<Mesh::Surface *>(p_surface)->attribute_buffer_size;
	}

	// Where a surface keeps its first UV set (ARRAY_TEX_UV), for the ray traced scene's alpha test: its attribute buffer's
	// record size and the UV's offset in a record, both in bytes, and whether the UV is two unorm16 values (to be decoded with
	// uv_scale) or two floats. False when the surface has no UV.
	_FORCE_INLINE_ bool mesh_surface_get_uv_layout(void *p_surface, uint32_t &r_stride, uint32_t &r_uv_offset, bool &r_compressed) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		if (!(s->format & RSE::ARRAY_FORMAT_TEX_UV)) {
			return false;
		}
		const bool compressed = s->format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
		const uint32_t uv_size = compressed ? sizeof(uint16_t) * 2 : sizeof(float) * 2;
		uint32_t stride = 0;
		r_uv_offset = 0;
		if (s->format & RSE::ARRAY_FORMAT_COLOR) {
			stride += sizeof(uint32_t);
			r_uv_offset = sizeof(uint32_t);
		}
		stride += uv_size;
		if (s->format & RSE::ARRAY_FORMAT_TEX_UV2) {
			stride += uv_size;
		}
		for (int i = 0; i < RSE::ARRAY_CUSTOM_COUNT; i++) {
			if (s->format & (RSE::ARRAY_FORMAT_CUSTOM0 << i)) {
				const uint32_t fmt_shift[RSE::ARRAY_CUSTOM_COUNT] = { RSE::ARRAY_FORMAT_CUSTOM0_SHIFT, RSE::ARRAY_FORMAT_CUSTOM1_SHIFT, RSE::ARRAY_FORMAT_CUSTOM2_SHIFT, RSE::ARRAY_FORMAT_CUSTOM3_SHIFT };
				const uint32_t fmtsize[RSE::ARRAY_CUSTOM_MAX] = { 4, 4, 4, 8, 4, 8, 12, 16 };
				stride += fmtsize[(s->format >> fmt_shift[i]) & RSE::ARRAY_FORMAT_CUSTOM_MASK];
			}
		}
		r_stride = stride;
		r_compressed = compressed;
		return true;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_lod(void *p_surface, float p_model_scale, float p_distance_threshold, float p_mesh_lod_threshold, uint32_t &r_index_count) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);

		int32_t current_lod = -1;
		r_index_count = s->index_count;
		for (uint32_t i = 0; i < s->lod_count; i++) {
			float screen_size = s->lods[i].edge_length * p_model_scale / p_distance_threshold;
			if (screen_size > p_mesh_lod_threshold) {
				break;
			}
			current_lod = i;
		}
		if (current_lod == -1) {
			return 0;
		} else {
			r_index_count = s->lods[current_lod].index_count;
			return current_lod + 1;
		}
	}

	_FORCE_INLINE_ RID mesh_surface_get_index_array(void *p_surface, uint32_t p_lod) const {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		_mesh_surface_ensure_buffers(s);

		if (p_lod == 0) {
			return s->index_array;
		} else {
			return s->lods[p_lod - 1].index_array;
		}
	}

	_FORCE_INLINE_ void mesh_surface_get_vertex_arrays_and_format(void *p_surface, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, RID &r_vertex_array_rd, RD::VertexFormatID &r_vertex_format) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		_mesh_surface_ensure_buffers(s);

		s->version_lock.lock();

		//there will never be more than, at much, 3 or 4 versions, so iterating is the fastest way

		for (uint32_t i = 0; i < s->version_count; i++) {
			if (s->versions[i].input_mask != p_input_mask || s->versions[i].input_motion_vectors != p_input_motion_vectors || s->versions[i].point_size_emulated != p_point_size_emulated) {
				// Find the version that matches the inputs required.
				continue;
			}

			//we have this version, hooray
			r_vertex_format = s->versions[i].vertex_format;
			r_vertex_array_rd = s->versions[i].vertex_array;
			s->version_lock.unlock();
			return;
		}

		uint32_t version = s->version_count;
		s->version_count++;
		s->versions = (Mesh::Surface::Version *)memrealloc(s->versions, sizeof(Mesh::Surface::Version) * s->version_count);

		_mesh_surface_generate_version_for_input_mask(s->versions[version], s, p_input_mask, p_input_motion_vectors, p_point_size_emulated);

		r_vertex_format = s->versions[version].vertex_format;
		r_vertex_array_rd = s->versions[version].vertex_array;

		s->version_lock.unlock();
	}

	_FORCE_INLINE_ void mesh_instance_surface_get_vertex_arrays_and_format(RID p_mesh_instance, uint64_t p_surface_index, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, RID &r_vertex_array_rd, RD::VertexFormatID &r_vertex_format) {
		MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
		ERR_FAIL_NULL(mi);
		Mesh *mesh = mi->mesh;
		ERR_FAIL_UNSIGNED_INDEX(p_surface_index, mesh->surface_count);

		MeshInstance::Surface *mis = &mi->surfaces[p_surface_index];
		Mesh::Surface *s = mesh->surfaces[p_surface_index];
		uint32_t current_buffer = mis->current_buffer;

		// Using the previous buffer is only allowed if the surface was updated this frame and motion vectors are required.
		uint32_t previous_buffer = p_input_motion_vectors && (RSG::rasterizer->get_frame_number() == mis->last_change) ? mis->previous_buffer : current_buffer;

		s->version_lock.lock();

		//there will never be more than, at much, 3 or 4 versions, so iterating is the fastest way

		for (uint32_t i = 0; i < mis->version_count; i++) {
			if (mis->versions[i].input_mask != p_input_mask || mis->versions[i].input_motion_vectors != p_input_motion_vectors) {
				// Find the version that matches the inputs required.
				continue;
			}

			if (mis->versions[i].current_buffer != current_buffer || mis->versions[i].previous_buffer != previous_buffer) {
				// Find the version that corresponds to the correct buffers that should be used.
				continue;
			}

			//we have this version, hooray
			r_vertex_format = mis->versions[i].vertex_format;
			r_vertex_array_rd = mis->versions[i].vertex_array;
			s->version_lock.unlock();
			return;
		}

		uint32_t version = mis->version_count;
		mis->version_count++;
		mis->versions = (Mesh::Surface::Version *)memrealloc(mis->versions, sizeof(Mesh::Surface::Version) * mis->version_count);

		_mesh_surface_generate_version_for_input_mask(mis->versions[version], s, p_input_mask, p_input_motion_vectors, p_point_size_emulated, mis, current_buffer, previous_buffer);

		r_vertex_format = mis->versions[version].vertex_format;
		r_vertex_array_rd = mis->versions[version].vertex_array;

		s->version_lock.unlock();
	}

	_FORCE_INLINE_ RID mesh_get_default_rd_buffer(DefaultRDBuffer p_buffer) {
		ERR_FAIL_INDEX_V(p_buffer, DEFAULT_RD_BUFFER_MAX, RID());
		return mesh_default_rd_buffers[p_buffer];
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_render_pass_index(RID p_mesh, uint32_t p_surface_index, uint64_t p_render_pass, uint32_t *r_index) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		Mesh::Surface *s = mesh->surfaces[p_surface_index];

		if (s->render_pass != p_render_pass) {
			(*r_index)++;
			s->render_pass = p_render_pass;
			s->render_index = *r_index;
		}

		return s->render_index;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_multimesh_render_pass_index(RID p_mesh, uint32_t p_surface_index, uint64_t p_render_pass, uint32_t *r_index) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		Mesh::Surface *s = mesh->surfaces[p_surface_index];

		if (s->multimesh_render_pass != p_render_pass) {
			(*r_index)++;
			s->multimesh_render_pass = p_render_pass;
			s->multimesh_render_index = *r_index;
		}

		return s->multimesh_render_index;
	}

	_FORCE_INLINE_ uint32_t mesh_surface_get_particles_render_pass_index(RID p_mesh, uint32_t p_surface_index, uint64_t p_render_pass, uint32_t *r_index) {
		Mesh *mesh = mesh_owner.get_or_null(p_mesh);
		Mesh::Surface *s = mesh->surfaces[p_surface_index];

		if (s->particles_render_pass != p_render_pass) {
			(*r_index)++;
			s->particles_render_pass = p_render_pass;
			s->particles_render_index = *r_index;
		}

		return s->particles_render_index;
	}

	_FORCE_INLINE_ RD::VertexFormatID mesh_surface_get_vertex_format(void *p_surface, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated) {
		Mesh::Surface *s = reinterpret_cast<Mesh::Surface *>(p_surface);
		uint32_t position_stride = 0;
		return _mesh_surface_generate_vertex_format(s->format, p_input_mask, p_instanced_surface, p_input_motion_vectors, p_point_size_emulated, position_stride);
	}

	Dependency *mesh_get_dependency(RID p_mesh) const;

	/* MESH INSTANCE API */

	bool owns_mesh_instance(RID p_rid) const { return mesh_instance_owner.owns(p_rid); }

	virtual RID mesh_instance_create(RID p_base) override;
	virtual void mesh_instance_free(RID p_rid) override;
	virtual void mesh_instance_set_skeleton(RID p_mesh_instance, RID p_skeleton) override;
	virtual void mesh_instance_set_blend_shape_weight(RID p_mesh_instance, int p_shape, float p_weight) override;
	virtual void mesh_instance_check_for_update(RID p_mesh_instance) override;
	virtual void mesh_instance_set_canvas_item_transform(RID p_mesh_instance, const Transform2D &p_transform) override;
	virtual void update_mesh_instances() override;

	// Once a frame: lets go of the arrays kept for surfaces built two frames ago.
	void release_kept_mesh_arrays();

	/* MULTIMESH API */

	bool owns_multimesh(RID p_rid) { return multimesh_owner.owns(p_rid); }

	virtual RID _multimesh_allocate() override;
	virtual void _multimesh_initialize(RID p_multimesh) override;
	virtual void _multimesh_free(RID p_rid) override;

	virtual void _multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors = false, bool p_use_custom_data = false, bool p_use_indirect = false) override;
	virtual int _multimesh_get_instance_count(RID p_multimesh) const override;

	virtual void _multimesh_set_mesh(RID p_multimesh, RID p_mesh) override;
	virtual void _multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) override;
	virtual void _multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform) override;
	virtual void _multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) override;
	virtual void _multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color) override;

	virtual RID _multimesh_get_mesh(RID p_multimesh) const override;

	virtual Transform3D _multimesh_instance_get_transform(RID p_multimesh, int p_index) const override;
	virtual Transform2D _multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const override;
	virtual Color _multimesh_instance_get_color(RID p_multimesh, int p_index) const override;
	virtual Color _multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const override;

	virtual void _multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) override;
	virtual RID _multimesh_get_command_buffer_rd_rid(RID p_multimesh) const override;
	virtual RID _multimesh_get_buffer_rd_rid(RID p_multimesh) const override;
	virtual Vector<float> _multimesh_get_buffer(RID p_multimesh) const override;

	virtual void _multimesh_set_visible_instances(RID p_multimesh, int p_visible) override;
	virtual int _multimesh_get_visible_instances(RID p_multimesh) const override;

	virtual void _multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) override;
	virtual AABB _multimesh_get_custom_aabb(RID p_multimesh) const override;

	virtual AABB _multimesh_get_aabb(RID p_multimesh) override;

	virtual MultiMeshInterpolator *_multimesh_get_interpolator(RID p_multimesh) const override;

	void _update_dirty_multimeshes();
	void _multimesh_get_motion_vectors_offsets(RID p_multimesh, uint32_t &r_current_offset, uint32_t &r_prev_offset);
	// Floats per instance in the MultiMesh's buffer.
	uint32_t _multimesh_get_stride(RID p_multimesh) const;
	bool _multimesh_uses_motion_vectors_offsets(RID p_multimesh);
	bool _multimesh_uses_motion_vectors(RID p_multimesh);

	_FORCE_INLINE_ bool multimesh_uses_indirect(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, false);
		return multimesh->indirect;
	}

	_FORCE_INLINE_ RSE::MultimeshTransformFormat multimesh_get_transform_format(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, RSE::MULTIMESH_TRANSFORM_3D);
		return multimesh->xform_format;
	}

	_FORCE_INLINE_ bool multimesh_uses_colors(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, false);
		return multimesh->uses_colors;
	}

	_FORCE_INLINE_ bool multimesh_uses_custom_data(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, false);
		return multimesh->uses_custom_data;
	}

	_FORCE_INLINE_ uint32_t multimesh_get_instances_to_draw(RID p_multimesh) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		ERR_FAIL_NULL_V(multimesh, 0);
		if (multimesh->visible_instances >= 0) {
			return multimesh->visible_instances;
		}
		return multimesh->instances;
	}

	// What a ray traced scene needs to turn a 3D multimesh's instances into acceleration structure instances on the GPU:
	// its buffer, how many instances draw, and where the first one starts, both in vec4s (a transform is three of them).
	// False for a 2D multimesh and one with no buffer yet.
	struct MultiMeshRaytracingInfo {
		RID buffer;
		uint32_t instance_count = 0;
		uint32_t stride = 0;
		uint32_t first = 0;
	};
	_FORCE_INLINE_ bool multimesh_get_raytracing_info(RID p_multimesh, MultiMeshRaytracingInfo &r_info) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		if (multimesh == nullptr || multimesh->buffer.is_null() || multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_3D || multimesh->instances <= 0) {
			return false;
		}
		r_info.buffer = multimesh->buffer;
		r_info.instance_count = multimesh->visible_instances >= 0 ? MIN(multimesh->visible_instances, multimesh->instances) : multimesh->instances;
		r_info.stride = multimesh->stride_cache / 4;
		r_info.first = multimesh->motion_vectors_current_offset * r_info.stride;
		return r_info.instance_count > 0;
	}

	_FORCE_INLINE_ RID multimesh_get_3d_uniform_set(RID p_multimesh, RID p_shader, uint32_t p_set) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		if (multimesh == nullptr) {
			return RID();
		}
		if (!multimesh->uniform_set_3d.is_valid()) {
			if (!multimesh->buffer.is_valid()) {
				return RID();
			}
			Vector<RD::Uniform> uniforms;
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = 0;
			u.append_id(multimesh->buffer);
			uniforms.push_back(u);
			multimesh->uniform_set_3d = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
		}

		return multimesh->uniform_set_3d;
	}

	_FORCE_INLINE_ RID multimesh_get_2d_uniform_set(RID p_multimesh, RID p_shader, uint32_t p_set) const {
		MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
		if (multimesh == nullptr) {
			return RID();
		}
		if (!multimesh->uniform_set_2d.is_valid()) {
			if (!multimesh->buffer.is_valid()) {
				return RID();
			}
			Vector<RD::Uniform> uniforms;
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = 0;
			u.append_id(multimesh->buffer);
			uniforms.push_back(u);
			multimesh->uniform_set_2d = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
		}

		return multimesh->uniform_set_2d;
	}

	Dependency *multimesh_get_dependency(RID p_multimesh) const;

	/* SKELETON API */

	bool owns_skeleton(RID p_rid) const { return skeleton_owner.owns(p_rid); }

	virtual RID skeleton_allocate() override;
	virtual void skeleton_initialize(RID p_skeleton) override;
	virtual void skeleton_free(RID p_rid) override;

	virtual void skeleton_allocate_data(RID p_skeleton, int p_bones, bool p_2d_skeleton = false) override;
	virtual void skeleton_set_base_transform_2d(RID p_skeleton, const Transform2D &p_base_transform) override;
	virtual int skeleton_get_bone_count(RID p_skeleton) const override;
	virtual void skeleton_bone_set_transform(RID p_skeleton, int p_bone, const Transform3D &p_transform) override;
	virtual void skeleton_bone_set_transforms(RID p_skeleton, const Vector<float> &p_transforms) override;
	virtual Transform3D skeleton_bone_get_transform(RID p_skeleton, int p_bone) const override;
	virtual void skeleton_bone_set_transform_2d(RID p_skeleton, int p_bone, const Transform2D &p_transform) override;
	virtual Transform2D skeleton_bone_get_transform_2d(RID p_skeleton, int p_bone) const override;

	virtual void skeleton_update_dependency(RID p_skeleton, DependencyTracker *p_instance) override;

	void _update_dirty_skeletons();

	_FORCE_INLINE_ bool skeleton_is_valid(RID p_skeleton) {
		return skeleton_owner.get_or_null(p_skeleton) != nullptr;
	}

	_FORCE_INLINE_ RID skeleton_get_3d_uniform_set(RID p_skeleton, RID p_shader, uint32_t p_set) const {
		Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);
		ERR_FAIL_NULL_V(skeleton, RID());
		if (skeleton->size == 0) {
			return RID();
		}
		if (skeleton->use_2d) {
			return RID();
		}
		if (use_skeleton_atlas) {
			// Atlas mode: all bone data lives in the shared atlas buffer.
			if (!skeleton_atlas_uniform_set_3d.is_valid() && skeleton_atlas_buffer.is_valid()) {
				Vector<RD::Uniform> uniforms;
				RD::Uniform u;
				u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				u.binding = 0;
				u.append_id(skeleton_atlas_buffer);
				uniforms.push_back(u);
				skeleton_atlas_uniform_set_3d = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
			}
			return skeleton_atlas_uniform_set_3d;
		}
		if (!skeleton->uniform_set_3d.is_valid()) {
			Vector<RD::Uniform> uniforms;
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = 0;
			u.append_id(skeleton->buffer);
			uniforms.push_back(u);
			skeleton->uniform_set_3d = RD::get_singleton()->uniform_set_create(uniforms, p_shader, p_set);
		}

		return skeleton->uniform_set_3d;
	}
};

} // namespace RendererRD
