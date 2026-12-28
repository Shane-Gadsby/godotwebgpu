/**************************************************************************/
/*  mesh_storage.cpp                                                      */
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

#include "mesh_storage.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/gpu_driven/gpu_driven_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/skinned_normals.h"
#include "servers/rendering/renderer_rd/virtual_geometry/virtual_geometry_rd.h"
#include "servers/rendering/renderer_viewport.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/virtual_geometry_data.h"

using namespace RendererRD;

MeshStorage *MeshStorage::singleton = nullptr;

MeshStorage *MeshStorage::get_singleton() {
	return singleton;
}

MeshStorage::MeshStorage() {
	singleton = this;

	default_rd_storage_buffer = RD::get_singleton()->storage_buffer_create(sizeof(uint32_t) * 4);

	//default rd buffers
	{
		Vector<uint8_t> buffer;
		{
			buffer.resize(sizeof(float) * 3);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_VERTEX] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //normal
			buffer.resize(sizeof(float) * 3);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 1.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_NORMAL] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //tangent
			buffer.resize(sizeof(float) * 4);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 1.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
				fptr[3] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_TANGENT] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //color
			buffer.resize(sizeof(float) * 4);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 1.0;
				fptr[1] = 1.0;
				fptr[2] = 1.0;
				fptr[3] = 1.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_COLOR] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //tex uv 1
			buffer.resize(sizeof(float) * 2);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_TEX_UV] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}
		{ //tex uv 2
			buffer.resize(sizeof(float) * 2);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_TEX_UV2] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		for (int i = 0; i < RSE::ARRAY_CUSTOM_COUNT; i++) {
			buffer.resize(sizeof(float) * 4);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
				fptr[3] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_CUSTOM0 + i] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //bones
			buffer.resize(sizeof(uint32_t) * 4);
			{
				uint8_t *w = buffer.ptrw();
				uint32_t *fptr = reinterpret_cast<uint32_t *>(w);
				fptr[0] = 0;
				fptr[1] = 0;
				fptr[2] = 0;
				fptr[3] = 0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_BONES] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}

		{ //weights
			buffer.resize(sizeof(float) * 4);
			{
				uint8_t *w = buffer.ptrw();
				float *fptr = reinterpret_cast<float *>(w);
				fptr[0] = 0.0;
				fptr[1] = 0.0;
				fptr[2] = 0.0;
				fptr[3] = 0.0;
			}
			mesh_default_rd_buffers[DEFAULT_RD_BUFFER_WEIGHTS] = RD::get_singleton()->vertex_buffer_create(buffer.size(), buffer);
		}
	}

	{
		Vector<String> skeleton_modes;
		skeleton_modes.push_back("\n#define MODE_2D\n");
		skeleton_modes.push_back("");

		skeleton_shader.shader.initialize(skeleton_modes);
		skeleton_shader.version = skeleton_shader.shader.version_create();
		for (int i = 0; i < SkeletonShader::SHADER_MODE_MAX; i++) {
			skeleton_shader.version_shader[i] = skeleton_shader.shader.version_get_shader(skeleton_shader.version, i);
			skeleton_shader.pipeline[i] = RD::get_singleton()->compute_pipeline_create(skeleton_shader.version_shader[i]);
		}

		{
			Vector<RD::Uniform> uniforms;
			{
				RD::Uniform u;
				u.binding = 0;
				u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				u.append_id(default_rd_storage_buffer);
				uniforms.push_back(u);
			}
			skeleton_shader.default_skeleton_uniform_set = RD::get_singleton()->uniform_set_create(uniforms, skeleton_shader.version_shader[0], SkeletonShader::UNIFORM_SET_SKELETON);
		}
	}

	// Enable skeleton atlas on drivers that benefit from batched uploads (WebGPU).
	use_skeleton_atlas = RD::get_singleton()->supports_buffer_direct_write();
}

MeshStorage::~MeshStorage() {
	//def buffers
	for (int i = 0; i < DEFAULT_RD_BUFFER_MAX; i++) {
		RD::get_singleton()->free_rid(mesh_default_rd_buffers[i]);
	}

	skeleton_shader.shader.version_free(skeleton_shader.version);
	if (skeleton_normals_shader.version.is_valid()) {
		skeleton_normals_shader.shader.version_free(skeleton_normals_shader.version);
	}

	if (skeleton_atlas_buffer.is_valid()) {
		RD::get_singleton()->free_rid(skeleton_atlas_buffer);
	}

	RD::get_singleton()->free_rid(default_rd_storage_buffer);

	singleton = nullptr;
}

void MeshStorage::_skeleton_atlas_ensure_capacity(uint32_t p_floats_needed) {
	if (p_floats_needed <= skeleton_atlas_capacity) {
		return;
	}
	// Grow to next power of two, minimum 64KB worth of floats.
	uint32_t new_capacity = MAX(skeleton_atlas_capacity * 2, (uint32_t)(64 * 1024 / sizeof(float)));
	while (new_capacity < p_floats_needed) {
		new_capacity *= 2;
	}

	if (skeleton_atlas_buffer.is_valid()) {
		RD::get_singleton()->free_rid(skeleton_atlas_buffer);
	}
	skeleton_atlas_buffer = RD::get_singleton()->storage_buffer_create(new_capacity * sizeof(float));
	skeleton_atlas_capacity = new_capacity;
	skeleton_atlas_data.resize(new_capacity);
	skeleton_atlas_uniform_set = RID(); // Invalidate.
	skeleton_atlas_uniform_set_3d = RID(); // Invalidate draw-time set too.
	_skeleton_atlas_rebuild_uniform_set(); // Rebuild immediately so it's always available.

	// The old GPU buffer's contents are gone. Re-upload everything already
	// resident in the CPU mirror so live skeletons that aren't dirty this
	// frame don't silently read back zeros on the freshly created buffer.
	if (skeleton_atlas_used > 0) {
		RD::get_singleton()->buffer_update_direct(skeleton_atlas_buffer, 0, skeleton_atlas_used * sizeof(float), skeleton_atlas_data.ptr());
	}
}

void MeshStorage::_skeleton_atlas_rebuild_uniform_set() {
	if (skeleton_atlas_uniform_set.is_valid()) {
		return; // Still valid.
	}
	if (!skeleton_atlas_buffer.is_valid()) {
		return;
	}
	Vector<RD::Uniform> uniforms;
	{
		RD::Uniform u;
		u.binding = 0;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(skeleton_atlas_buffer);
		uniforms.push_back(u);
	}
	skeleton_atlas_uniform_set = RD::get_singleton()->uniform_set_create(uniforms, skeleton_shader.version_shader[0], SkeletonShader::UNIFORM_SET_SKELETON);
}

uint32_t MeshStorage::_skeleton_atlas_alloc(uint32_t p_floats_needed) {
	// First-fit: reuse a reclaimed slot if one is large enough.
	for (uint32_t i = 0; i < skeleton_atlas_free_list.size(); i++) {
		if (skeleton_atlas_free_list[i].size >= p_floats_needed) {
			uint32_t offset = skeleton_atlas_free_list[i].offset;
			skeleton_atlas_free_floats -= p_floats_needed;
			if (skeleton_atlas_free_list[i].size == p_floats_needed) {
				skeleton_atlas_free_list.remove_at(i);
			} else {
				skeleton_atlas_free_list[i].offset += p_floats_needed;
				skeleton_atlas_free_list[i].size -= p_floats_needed;
			}
			return offset;
		}
	}

	// No free block large enough: bump-allocate from the end.
	uint32_t offset = skeleton_atlas_used;
	skeleton_atlas_used += p_floats_needed;
	_skeleton_atlas_ensure_capacity(skeleton_atlas_used);
	return offset;
}

void MeshStorage::_skeleton_atlas_free(uint32_t p_offset, uint32_t p_size) {
	if (p_size == 0) {
		return;
	}

	if (p_offset + p_size == skeleton_atlas_used) {
		// Freeing the tail: shrink the high-water mark directly instead of
		// growing the free list, cascading into any free block that ends up
		// at the new tail.
		skeleton_atlas_used = p_offset;
		while (!skeleton_atlas_free_list.is_empty()) {
			uint32_t last = skeleton_atlas_free_list.size() - 1;
			if (skeleton_atlas_free_list[last].offset + skeleton_atlas_free_list[last].size != skeleton_atlas_used) {
				break;
			}
			skeleton_atlas_used = skeleton_atlas_free_list[last].offset;
			skeleton_atlas_free_floats -= skeleton_atlas_free_list[last].size;
			skeleton_atlas_free_list.remove_at(last);
		}
	} else {
		uint32_t insert_at = 0;
		while (insert_at < skeleton_atlas_free_list.size() && skeleton_atlas_free_list[insert_at].offset < p_offset) {
			insert_at++;
		}

		AtlasFreeBlock block;
		block.offset = p_offset;
		block.size = p_size;
		skeleton_atlas_free_list.insert(insert_at, block);
		skeleton_atlas_free_floats += p_size;

		// Coalesce with the next block, then the previous one.
		if (insert_at + 1 < skeleton_atlas_free_list.size() &&
				skeleton_atlas_free_list[insert_at].offset + skeleton_atlas_free_list[insert_at].size == skeleton_atlas_free_list[insert_at + 1].offset) {
			skeleton_atlas_free_list[insert_at].size += skeleton_atlas_free_list[insert_at + 1].size;
			skeleton_atlas_free_list.remove_at(insert_at + 1);
		}
		if (insert_at > 0 &&
				skeleton_atlas_free_list[insert_at - 1].offset + skeleton_atlas_free_list[insert_at - 1].size == skeleton_atlas_free_list[insert_at].offset) {
			skeleton_atlas_free_list[insert_at - 1].size += skeleton_atlas_free_list[insert_at].size;
			skeleton_atlas_free_list.remove_at(insert_at);
		}
	}

	// Once fragmentation grows past ~25% of the live region (and is large
	// enough to matter), compact so future allocations can reuse the space
	// contiguously instead of endlessly bumping the high-water mark.
	const uint32_t defrag_floor = 64 * 1024 / sizeof(float);
	if (skeleton_atlas_free_floats >= defrag_floor && (uint64_t)skeleton_atlas_free_floats * 4 >= skeleton_atlas_used) {
		_skeleton_atlas_defragment();
	}
}

void MeshStorage::_skeleton_atlas_defragment() {
	if (skeleton_atlas_free_list.is_empty()) {
		return;
	}

	LocalVector<RID> owned = skeleton_owner.get_owned_list();
	LocalVector<Skeleton *> live;
	live.reserve(owned.size());
	for (const RID &rid : owned) {
		Skeleton *sk = skeleton_owner.get_or_null(rid);
		if (sk && sk->atlas_alloc_size > 0) {
			live.push_back(sk);
		}
	}
	live.sort_custom<MeshStorage::_SkeletonAtlasOffsetLess>();

	uint32_t write_offset = 0; // In floats.
	for (Skeleton *sk : live) {
		uint32_t old_offset = sk->atlas_offset * 4;
		if (old_offset != write_offset) {
			memmove(skeleton_atlas_data.ptr() + write_offset, skeleton_atlas_data.ptr() + old_offset, sk->atlas_alloc_size * sizeof(float));
			sk->atlas_offset = write_offset / 4;
		}
		write_offset += sk->atlas_alloc_size;
	}

	skeleton_atlas_used = write_offset;
	skeleton_atlas_free_list.clear();
	skeleton_atlas_free_floats = 0;

	if (skeleton_atlas_used > 0 && skeleton_atlas_buffer.is_valid()) {
		RD::get_singleton()->buffer_update_direct(skeleton_atlas_buffer, 0, skeleton_atlas_used * sizeof(float), skeleton_atlas_data.ptr());
	}
}

bool MeshStorage::free(RID p_rid) {
	if (owns_mesh(p_rid)) {
		mesh_free(p_rid);
		return true;
	} else if (owns_mesh_instance(p_rid)) {
		mesh_instance_free(p_rid);
		return true;
	} else if (owns_multimesh(p_rid)) {
		multimesh_free(p_rid);
		return true;
	} else if (owns_skeleton(p_rid)) {
		skeleton_free(p_rid);
		return true;
	}

	return false;
}

/* MESH API */

RID MeshStorage::mesh_allocate() {
	return mesh_owner.allocate_rid();
}

void MeshStorage::mesh_initialize(RID p_rid) {
	mesh_owner.initialize_rid(p_rid, Mesh());
}

void MeshStorage::mesh_free(RID p_rid) {
	mesh_clear(p_rid);
	mesh_set_shadow_mesh(p_rid, RID());
	Mesh *mesh = mesh_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(mesh);

	mesh->dependency.deleted_notify(p_rid);
	if (mesh->instances.size()) {
		ERR_PRINT("deleting mesh with active instances");
	}
	if (mesh->shadow_owners.size()) {
		for (Mesh *E : mesh->shadow_owners) {
			Mesh *shadow_owner = E;
			shadow_owner->shadow_mesh = RID();
			shadow_owner->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
		}
	}
	mesh_owner.free(p_rid);
}

void MeshStorage::mesh_set_blend_shape_count(RID p_mesh, int p_blend_shape_count) {
	ERR_FAIL_COND(p_blend_shape_count < 0);

	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	ERR_FAIL_COND(mesh->surface_count > 0); //surfaces already exist

	mesh->blend_shape_count = p_blend_shape_count;
}

/// Returns stride
void MeshStorage::mesh_add_surface(RID p_mesh, const RenderingServerTypes::SurfaceData &p_surface) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	ERR_FAIL_COND(mesh->surface_count == RSE::MAX_MESH_SURFACES);

	// A surface saved without its arrays (its data names the page file they are in, and holds no payload).
	const bool external = VirtualGeometry::is_external(p_surface.virtual_geometry);

#ifdef DEBUG_ENABLED
	//do a validation, to catch errors first
	if (!external) {
		uint32_t stride = 0;
		uint32_t attrib_stride = 0;
		uint32_t skin_stride = 0;

		for (int i = 0; i < RSE::ARRAY_WEIGHTS; i++) {
			if ((p_surface.format & (1ULL << i))) {
				switch (i) {
					case RSE::ARRAY_VERTEX: {
						if ((p_surface.format & RSE::ARRAY_FLAG_USE_2D_VERTICES) || (p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) {
							stride += sizeof(float) * 2;
						} else {
							stride += sizeof(float) * 3;
						}

					} break;
					case RSE::ARRAY_NORMAL: {
						stride += sizeof(uint16_t) * 2;

					} break;
					case RSE::ARRAY_TANGENT: {
						if (!(p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) {
							stride += sizeof(uint16_t) * 2;
						}
					} break;
					case RSE::ARRAY_COLOR: {
						attrib_stride += sizeof(uint32_t);
					} break;
					case RSE::ARRAY_TEX_UV: {
						if (p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
							attrib_stride += sizeof(uint16_t) * 2;
						} else {
							attrib_stride += sizeof(float) * 2;
						}

					} break;
					case RSE::ARRAY_TEX_UV2: {
						if (p_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
							attrib_stride += sizeof(uint16_t) * 2;
						} else {
							attrib_stride += sizeof(float) * 2;
						}

					} break;
					case RSE::ARRAY_CUSTOM0:
					case RSE::ARRAY_CUSTOM1:
					case RSE::ARRAY_CUSTOM2:
					case RSE::ARRAY_CUSTOM3: {
						int idx = i - RSE::ARRAY_CUSTOM0;
						const uint32_t fmt_shift[RSE::ARRAY_CUSTOM_COUNT] = { RSE::ARRAY_FORMAT_CUSTOM0_SHIFT, RSE::ARRAY_FORMAT_CUSTOM1_SHIFT, RSE::ARRAY_FORMAT_CUSTOM2_SHIFT, RSE::ARRAY_FORMAT_CUSTOM3_SHIFT };
						uint32_t fmt = (p_surface.format >> fmt_shift[idx]) & RSE::ARRAY_FORMAT_CUSTOM_MASK;
						const uint32_t fmtsize[RSE::ARRAY_CUSTOM_MAX] = { 4, 4, 4, 8, 4, 8, 12, 16 };
						attrib_stride += fmtsize[fmt];

					} break;
					case RSE::ARRAY_WEIGHTS:
					case RSE::ARRAY_BONES: {
						//uses a separate array
						bool use_8 = p_surface.format & RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS;
						skin_stride += sizeof(int16_t) * (use_8 ? 16 : 8);
					} break;
				}
			}
		}

		int expected_size = stride * p_surface.vertex_count;
		ERR_FAIL_COND_MSG(expected_size != p_surface.vertex_data.size(), "Size of vertex data provided (" + itos(p_surface.vertex_data.size()) + ") does not match expected (" + itos(expected_size) + ")");

		int bs_expected_size = expected_size * mesh->blend_shape_count;

		ERR_FAIL_COND_MSG(bs_expected_size != p_surface.blend_shape_data.size(), "Size of blend shape data provided (" + itos(p_surface.blend_shape_data.size()) + ") does not match expected (" + itos(bs_expected_size) + ")");

		int expected_attrib_size = attrib_stride * p_surface.vertex_count;
		ERR_FAIL_COND_MSG(expected_attrib_size != p_surface.attribute_data.size(), "Size of attribute data provided (" + itos(p_surface.attribute_data.size()) + ") does not match expected (" + itos(expected_attrib_size) + ")");

		if ((p_surface.format & RSE::ARRAY_FORMAT_WEIGHTS) && (p_surface.format & RSE::ARRAY_FORMAT_BONES)) {
			expected_size = skin_stride * p_surface.vertex_count;
			ERR_FAIL_COND_MSG(expected_size != p_surface.skin_data.size(), "Size of skin data provided (" + itos(p_surface.skin_data.size()) + ") does not match expected (" + itos(expected_size) + ")");
		}
	}

#endif

	uint64_t surface_version = p_surface.format & (uint64_t(RSE::ARRAY_FLAG_FORMAT_VERSION_MASK) << RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT);
	RenderingServerTypes::SurfaceData new_surface = p_surface;
#ifdef DISABLE_DEPRECATED

	ERR_FAIL_COND_MSG(surface_version != RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION, "Surface version provided (" + itos(int(surface_version >> RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT)) + ") does not match current version (" + itos(RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION >> RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT) + ")");

#else

	if (surface_version != uint64_t(RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION)) {
		RS::get_singleton()->fix_surface_compatibility(new_surface);
		surface_version = new_surface.format & (RSE::ARRAY_FLAG_FORMAT_VERSION_MASK << RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT);
		ERR_FAIL_COND_MSG(surface_version != RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION,
				vformat("Surface version provided (%d) does not match current version (%d).",
						(surface_version >> RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT) & RSE::ARRAY_FLAG_FORMAT_VERSION_MASK,
						(RSE::ARRAY_FLAG_FORMAT_CURRENT_VERSION >> RSE::ARRAY_FLAG_FORMAT_VERSION_SHIFT) & RSE::ARRAY_FLAG_FORMAT_VERSION_MASK));
	}
#endif

	Mesh::Surface *s = memnew(Mesh::Surface);

	s->format = new_surface.format;
	s->primitive = new_surface.primitive;

	const bool use_as_storage = (new_surface.skin_data.size() || mesh->blend_shape_count > 0);
	const bool requested_storage_buffer = (new_surface.format & RSE::ARRAY_FLAG_USE_STORAGE_BUFFER);
	const BitField<RD::BufferCreationBits> as_storage_flag = (use_as_storage || requested_storage_buffer) ? RD::BUFFER_CREATION_AS_STORAGE_BIT : 0;
	const BitField<RD::BufferCreationBits> requested_storage_flag = requested_storage_buffer ? RD::BUFFER_CREATION_AS_STORAGE_BIT : 0;

	VirtualGeometry::PageFile *external_file = nullptr;
	if (external) {
		// Its arrays are in the file. When the pages stream from it they stay there; when they do not (the renderer does not
		// stream, the surface is deformed, the file is unusable), the arrays are read in and the surface is an ordinary one.
		external_file = _virtual_geometry_open_external(new_surface);
		if (external_file && !_mesh_surface_can_defer(new_surface, new_surface.virtual_geometry, use_as_storage || requested_storage_buffer)) {
			memdelete(external_file);
			external_file = nullptr;
		}
		if (external_file == nullptr) {
			if (!_virtual_geometry_materialise(new_surface)) {
				memdelete(s);
				ERR_FAIL_MSG("Virtual geometry: the mesh was saved without its arrays and its page file is missing or changed. Reimport the scene.");
			}
		}
	}

	s->virtual_geometry = _virtual_geometry_current(new_surface.virtual_geometry);
	if (external_file) {
		s->virtual_geometry_page_file = external_file;
	} else {
		s->virtual_geometry_page_file = _virtual_geometry_open_page_file(new_surface, s->virtual_geometry);
		if (s->virtual_geometry_page_file) {
			// The pages are read from the file: the payload need not stay in memory.
			s->virtual_geometry = VirtualGeometry::without_payload(s->virtual_geometry);
		}
	}
	if (_mesh_surface_can_defer(new_surface, s->virtual_geometry, use_as_storage || requested_storage_buffer)) {
		// Virtual geometry streams this surface's vertices: keep the data and make the buffers when something needs them.
		// With a page file the arrays are in the file as well, and only their sizes are kept.
		const bool in_file = s->virtual_geometry_page_file != nullptr;
		Mesh::Surface::Deferred *d = memnew(Mesh::Surface::Deferred);
		s->deferred = d;
		const bool padded = _virtual_geometry_pad_vertex_data(new_surface.format);
		// The arrays' sizes: from the surface, or from the file's table when the surface came without them.
		const uint64_t vertex_bytes = external_file ? external_file->vertex_bytes : new_surface.vertex_data.size();
		const uint64_t attribute_bytes = external_file ? external_file->attribute_bytes : new_surface.attribute_data.size();
		const uint64_t index_bytes = external_file ? external_file->index_bytes : new_surface.index_data.size();
		const uint32_t lod_count = external_file ? external_file->lod_sizes.size() : new_surface.lods.size();
		if (!in_file) {
			d->vertex_data = new_surface.vertex_data;
			if (padded) {
				d->vertex_data.resize_initialized(new_surface.vertex_data.size() + sizeof(uint16_t) * 2); // The padding, as below.
			}
			d->attribute_data = new_surface.attribute_data;
			// The leaf clusters of the data held here have every triangle: the index data is made from them when the
			// surface needs buffers of its own, and not kept (the LODs, which no cluster has, are).
			VirtualGeometry::View view;
			if (!OS::get_singleton()->has_environment("GODOT_VG_KEEP_INDEX") && VirtualGeometry::parse(s->virtual_geometry, view) && VirtualGeometry::can_rebuild_index_data(view, new_surface.index_count, new_surface.vertex_count)) {
				d->index_in_blob = true;
			} else {
				d->index_data = new_surface.index_data;
			}
		}
		s->vertex_buffer_size = vertex_bytes + (padded ? sizeof(uint16_t) * 2 : 0);
		s->attribute_buffer_size = attribute_bytes;
		s->vertex_count = new_surface.vertex_count;
		s->index_buffer_size = index_bytes;
		s->index_count = new_surface.index_count;
		const bool is_index_16 = new_surface.vertex_count <= 65536 && new_surface.vertex_count > 0;
		if (lod_count) {
			s->lods = memnew_arr(Mesh::Surface::LOD, lod_count);
			s->lod_count = lod_count;
			for (uint32_t i = 0; i < lod_count; i++) {
				const uint64_t lod_bytes = external_file ? external_file->lod_sizes[i].bytes : new_surface.lods[i].index_data.size();
				if (!in_file) {
					d->lod_index_data.push_back(new_surface.lods[i].index_data);
				}
				s->lods[i].index_buffer_size = lod_bytes;
				s->lods[i].edge_length = external_file ? external_file->lod_sizes[i].edge_length : new_surface.lods[i].edge_length;
				s->lods[i].index_count = lod_bytes / (is_index_16 ? 2 : 4);
			}
		}
	}

	if (s->deferred) {
		// Made in _mesh_surface_make_buffers().
	} else if (new_surface.vertex_data.size()) {
		// If we have an uncompressed surface that contains normals, but not tangents, we need to differentiate the array
		// from a compressed array in the shader. To do so, we allow the normal to read 4 components out of the buffer
		// But only give it 2 components per normal. So essentially, each vertex reads the next normal in normal.zw.
		// This allows us to avoid adding a shader permutation, and avoid passing dummy tangents. Since the stride is kept small
		// this should still be a net win for bandwidth.
		// If we do this, then the last normal will read past the end of the array. So we need to pad the array with dummy data.
		if (!(new_surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) && (new_surface.format & RSE::ARRAY_FORMAT_NORMAL) && !(new_surface.format & RSE::ARRAY_FORMAT_TANGENT)) {
			// Unfortunately, we need to copy the buffer, which is fine as doing a resize triggers a CoW anyway.
			Vector<uint8_t> new_vertex_data;
			new_vertex_data.resize_initialized(new_surface.vertex_data.size() + sizeof(uint16_t) * 2);
			memcpy(new_vertex_data.ptrw(), new_surface.vertex_data.ptr(), new_surface.vertex_data.size());
			s->vertex_buffer = RD::get_singleton()->vertex_buffer_create(new_vertex_data.size(), new_vertex_data, as_storage_flag);
			s->vertex_buffer_size = new_vertex_data.size();
		} else {
			s->vertex_buffer = RD::get_singleton()->vertex_buffer_create(new_surface.vertex_data.size(), new_surface.vertex_data, as_storage_flag);
			s->vertex_buffer_size = new_surface.vertex_data.size();
		}
	}

	if (new_surface.attribute_data.size() && !s->deferred) {
		s->attribute_buffer = RD::get_singleton()->vertex_buffer_create(new_surface.attribute_data.size(), new_surface.attribute_data, requested_storage_flag);
		s->attribute_buffer_size = new_surface.attribute_data.size();
	}
	if (new_surface.skin_data.size()) {
		s->skin_buffer = RD::get_singleton()->vertex_buffer_create(new_surface.skin_data.size(), new_surface.skin_data, as_storage_flag);
		s->skin_buffer_size = new_surface.skin_data.size();
	}

	s->vertex_count = new_surface.vertex_count;

	if (new_surface.format & RSE::ARRAY_FORMAT_BONES) {
		mesh->has_bone_weights = true;
	}

	if (new_surface.index_count && !s->deferred) {
		bool is_index_16 = new_surface.vertex_count <= 65536 && new_surface.vertex_count > 0;

		s->index_buffer = RD::get_singleton()->index_buffer_create(new_surface.index_count, is_index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, new_surface.index_data, false, requested_storage_flag);
		s->index_buffer_size = new_surface.index_data.size();
		s->index_count = new_surface.index_count;
		s->index_array = RD::get_singleton()->index_array_create(s->index_buffer, 0, s->index_count);
		if (new_surface.lods.size()) {
			s->lods = memnew_arr(Mesh::Surface::LOD, new_surface.lods.size());
			s->lod_count = new_surface.lods.size();

			for (int i = 0; i < new_surface.lods.size(); i++) {
				uint32_t indices = new_surface.lods[i].index_data.size() / (is_index_16 ? 2 : 4);
				s->lods[i].index_buffer = RD::get_singleton()->index_buffer_create(indices, is_index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, new_surface.lods[i].index_data);
				s->lods[i].index_buffer_size = new_surface.lods[i].index_data.size();
				s->lods[i].index_array = RD::get_singleton()->index_array_create(s->lods[i].index_buffer, 0, indices);
				s->lods[i].edge_length = new_surface.lods[i].edge_length;
				s->lods[i].index_count = indices;
			}
		}
	}

	ERR_FAIL_COND_MSG(!new_surface.index_count && !new_surface.vertex_count, "Meshes must contain a vertex array, an index array, or both");

	s->aabb = new_surface.aabb;
	s->bone_aabbs = new_surface.bone_aabbs; //only really useful for returning them.
	s->mesh_to_skeleton_xform = p_surface.mesh_to_skeleton_xform;

	s->uv_scale = new_surface.uv_scale;

	if (mesh->blend_shape_count > 0) {
		s->blend_shape_buffer = RD::get_singleton()->storage_buffer_create(new_surface.blend_shape_data.size(), new_surface.blend_shape_data);
		s->blend_shape_buffer_size = new_surface.blend_shape_data.size();
	}

	if (use_as_storage) {
		Vector<RD::Uniform> uniforms;
		{
			RD::Uniform u;
			u.binding = 0;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			if (s->vertex_buffer.is_valid()) {
				u.append_id(s->vertex_buffer);
			} else {
				u.append_id(default_rd_storage_buffer);
			}
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 1;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			if (s->skin_buffer.is_valid()) {
				u.append_id(s->skin_buffer);
			} else {
				u.append_id(default_rd_storage_buffer);
			}
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 2;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			if (s->blend_shape_buffer.is_valid()) {
				u.append_id(s->blend_shape_buffer);
			} else {
				u.append_id(default_rd_storage_buffer);
			}
			uniforms.push_back(u);
		}

		s->uniform_set = RD::get_singleton()->uniform_set_create(uniforms, skeleton_shader.version_shader[0], SkeletonShader::UNIFORM_SET_SURFACE);
	}

	if (use_as_storage && (s->format & RSE::ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS)) {
		_skinned_normals_surface_setup(s, new_surface);
	}

	if (mesh->surface_count == 0) {
		mesh->aabb = new_surface.aabb;
	} else {
		mesh->aabb.merge_with(new_surface.aabb);
	}
	mesh->skeleton_aabb_version = 0;

	s->material = new_surface.material;

	mesh->surfaces = (Mesh::Surface **)memrealloc(mesh->surfaces, sizeof(Mesh::Surface *) * (mesh->surface_count + 1));
	mesh->surfaces[mesh->surface_count] = s;
	mesh->surface_count++;
#ifdef WEB_ENABLED
	if (p_surface.built_from_arrays) {
		s->kept_arrays = memnew(RenderingServerTypes::SurfaceData(p_surface));
		s->kept_frame = kept_arrays_frame;
		if (kept_meshes.is_empty() || kept_meshes[kept_meshes.size() - 1] != p_mesh) {
			kept_meshes.push_back(p_mesh);
		}
	}
#endif

	for (MeshInstance *mi : mesh->instances) {
		_mesh_instance_add_surface(mi, mesh, mesh->surface_count - 1);
	}

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);

	for (Mesh *E : mesh->shadow_owners) {
		Mesh *shadow_owner = E;
		shadow_owner->shadow_mesh = RID();
		shadow_owner->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	}

	mesh->material_cache.clear();
}

// A surface defers its buffers when virtual geometry will stream its vertices: it has valid virtual geometry data for its
// vertex count, is made of triangles and is not deformed (skinned or blend shaped meshes deform their vertex buffer).
bool MeshStorage::_mesh_surface_can_defer(const RenderingServerTypes::SurfaceData &p_surface, const Vector<uint8_t> &p_virtual_geometry, bool p_use_as_storage) const {
	if (p_virtual_geometry.is_empty() || p_use_as_storage || p_surface.primitive != RSE::PRIMITIVE_TRIANGLES || p_surface.vertex_count == 0 || p_surface.index_count == 0) {
		return false;
	}
	if (p_surface.format & (RSE::ARRAY_FORMAT_BONES | RSE::ARRAY_FORMAT_WEIGHTS | RSE::ARRAY_FLAG_USE_2D_VERTICES)) {
		return false;
	}
	const VirtualGeometryRD *vg = VirtualGeometryRD::get_singleton();
	if (vg == nullptr || !vg->is_streaming_vertices()) {
		return false;
	}
	VirtualGeometry::View view;
	if (!VirtualGeometry::parse(p_virtual_geometry, view) || !view.is_valid() || view.header.page_count == 0 || view.header.source_vertex_count != (uint32_t)p_surface.vertex_count) {
		return false;
	}
	for (uint32_t i = 0; i < view.header.page_count; i++) {
		if (view.pages[i].vertex_count > VirtualGeometry::PAGE_VERTICES) {
			return false;
		}
	}
	return true;
}

void MeshStorage::_mesh_surface_make_buffers(Mesh::Surface *s) {
	MutexLock lock(deferred_mutex);
	Mesh::Surface::Deferred *d = s->deferred;
	if (d == nullptr || d->buffers_made.is_set()) {
		return;
	}
	RD *rd = RD::get_singleton();
	const bool requested_storage_buffer = (s->format & RSE::ARRAY_FLAG_USE_STORAGE_BUFFER);
	const BitField<RD::BufferCreationBits> requested_storage_flag = requested_storage_buffer ? RD::BUFFER_CREATION_AS_STORAGE_BIT : 0;
	// A surface whose pages are in a page file keeps none of its arrays: they are read from the file now, and not kept.
	VirtualGeometry::PageFileArrays file_arrays;
	if (s->virtual_geometry_page_file) {
		if (!s->virtual_geometry_page_file->read_arrays(file_arrays)) {
			ERR_PRINT("Virtual geometry: the mesh's arrays could not be read from its page file '" + s->virtual_geometry_page_file->path + "' (it changed since the scene was imported). Reimport the scene.");
		}
		if (_virtual_geometry_pad_vertex_data(s->format)) {
			file_arrays.vertex_data.resize_initialized(file_arrays.vertex_data.size() + sizeof(uint16_t) * 2); // The padding, as in mesh_add_surface().
		}
	}
	const bool in_file = s->virtual_geometry_page_file != nullptr;
	const Vector<uint8_t> &vertex_data = in_file ? file_arrays.vertex_data : d->vertex_data;
	const Vector<uint8_t> &attribute_data = in_file ? file_arrays.attribute_data : d->attribute_data;
	if (vertex_data.size()) {
		s->vertex_buffer = rd->vertex_buffer_create(vertex_data.size(), vertex_data, requested_storage_flag);
	}
	if (attribute_data.size()) {
		s->attribute_buffer = rd->vertex_buffer_create(attribute_data.size(), attribute_data, requested_storage_flag);
	}
	const bool is_index_16 = s->vertex_count <= 65536 && s->vertex_count > 0;
	if (s->index_count) {
		const Vector<uint8_t> index_data = in_file ? file_arrays.index_data : _mesh_surface_index_data(*s);
		s->index_buffer = rd->index_buffer_create(s->index_count, is_index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, index_data, false, requested_storage_flag);
		s->index_array = rd->index_array_create(s->index_buffer, 0, s->index_count);
		for (uint32_t i = 0; i < s->lod_count; i++) {
			const Vector<uint8_t> lod_data = in_file ? (i < (uint32_t)file_arrays.lods.size() ? file_arrays.lods[i].index_data : Vector<uint8_t>()) : d->lod_index_data[i];
			s->lods[i].index_buffer = rd->index_buffer_create(s->lods[i].index_count, is_index_16 ? RD::INDEX_BUFFER_FORMAT_UINT16 : RD::INDEX_BUFFER_FORMAT_UINT32, lod_data);
			s->lods[i].index_array = rd->index_array_create(s->lods[i].index_buffer, 0, s->lods[i].index_count);
		}
	}
	// The index data has no other use; the vertex data stays for the pages virtual geometry still loads (unless they are in a file).
	d->index_data.clear();
	d->index_in_blob = false;
	d->lod_index_data.clear();
	d->buffers_made.set();
}

void MeshStorage::_skinned_normals_surface_setup(Mesh::Surface *s, const RenderingServerTypes::SurfaceData &p_surface) {
	const uint64_t unsupported = RSE::ARRAY_FLAG_USE_2D_VERTICES | RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
	if (s->primitive != RSE::PRIMITIVE_TRIANGLES || !(s->format & RSE::ARRAY_FORMAT_NORMAL) || (s->format & unsupported) || s->vertex_count == 0 || s->vertex_buffer.is_null()) {
		return;
	}

	const SkinnedNormals::Data data = SkinnedNormals::build(p_surface.vertex_data, p_surface.index_data, s->vertex_count);
	if (data.words.is_empty()) {
		return;
	}

	if (skeleton_normals_shader.version.is_null()) {
		Vector<String> modes;
		modes.push_back("");
		skeleton_normals_shader.shader.initialize(modes);
		skeleton_normals_shader.version = skeleton_normals_shader.shader.version_create();
		skeleton_normals_shader.version_shader = skeleton_normals_shader.shader.version_get_shader(skeleton_normals_shader.version, 0);
		skeleton_normals_shader.pipeline = RD::get_singleton()->compute_pipeline_create(skeleton_normals_shader.version_shader);
	}

	s->normals_buffer = RD::get_singleton()->storage_buffer_create(data.words.size() * sizeof(uint32_t), data.words.span().reinterpret<uint8_t>());
	s->normals_packed_neighbors = data.packed_neighbors;

	const RID buffers[3] = { s->vertex_buffer, s->skin_buffer.is_valid() ? s->skin_buffer : default_rd_storage_buffer, s->normals_buffer };
	Vector<RD::Uniform> uniforms;
	for (int i = 0; i < 3; i++) {
		RD::Uniform u;
		u.binding = i;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(buffers[i]);
		uniforms.push_back(u);
	}
	s->normals_uniform_set = RD::get_singleton()->uniform_set_create(uniforms, skeleton_normals_shader.version_shader, SkeletonShader::UNIFORM_SET_SURFACE);
}

void MeshStorage::_mesh_surface_drop_kept_arrays(Mesh::Surface *s) const {
	if (s->kept_arrays) {
		memdelete(s->kept_arrays);
		s->kept_arrays = nullptr;
	}
}

void MeshStorage::release_kept_mesh_arrays() {
	kept_arrays_frame++;
	for (int64_t i = (int64_t)kept_meshes.size() - 1; i >= 0; i--) {
		Mesh *mesh = mesh_owner.get_or_null(kept_meshes[i]);
		bool left = false;
		for (uint32_t j = 0; mesh && j < mesh->surface_count; j++) {
			Mesh::Surface *s = mesh->surfaces[j];
			if (s->kept_arrays && kept_arrays_frame - s->kept_frame >= 2) {
				_mesh_surface_drop_kept_arrays(s);
			}
			left = left || s->kept_arrays;
		}
		if (!left) {
			kept_meshes.remove_at_unordered(i);
		}
	}
}

void MeshStorage::_mesh_surface_clear(Mesh *p_mesh, int p_surface) {
	Mesh::Surface &s = *p_mesh->surfaces[p_surface];
	_mesh_surface_drop_kept_arrays(&s);

	if (s.vertex_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.vertex_buffer); // Clears arrays as dependency automatically, including all versions.
	}
	if (s.attribute_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.attribute_buffer);
	}
	if (s.skin_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.skin_buffer);
	}
	if (s.versions) {
		memfree(s.versions); // reallocs, so free with memfree.
	}

	if (s.index_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.index_buffer);
	}

	if (s.lod_count) {
		for (uint32_t j = 0; j < s.lod_count; j++) {
			if (s.lods[j].index_buffer.is_valid()) {
				RD::get_singleton()->free_rid(s.lods[j].index_buffer);
			}
		}
		memdelete_arr(s.lods);
	}

	if (s.blend_shape_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.blend_shape_buffer);
	}
	if (s.normals_buffer.is_valid()) {
		RD::get_singleton()->free_rid(s.normals_buffer); // Frees the uniform sets that use it.
	}

	VirtualGeometryRD::free_surface_data(s.virtual_geometry_gpu); // Waits for its reads of the page file.
	if (s.virtual_geometry_page_file) {
		memdelete(s.virtual_geometry_page_file);
	}
	if (s.deferred) {
		memdelete(s.deferred);
	}

	memdelete(p_mesh->surfaces[p_surface]);
}

int MeshStorage::mesh_get_blend_shape_count(RID p_mesh) const {
	const Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, -1);
	return mesh->blend_shape_count;
}

void MeshStorage::mesh_set_blend_shape_mode(RID p_mesh, RSE::BlendShapeMode p_mode) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_INDEX((int)p_mode, 2);

	mesh->blend_shape_mode = p_mode;
}

RSE::BlendShapeMode MeshStorage::mesh_get_blend_shape_mode(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RSE::BLEND_SHAPE_MODE_NORMALIZED);
	return mesh->blend_shape_mode;
}

// Whether the vertex buffer of a format gets two dummy normals after it (see mesh_add_surface()).
bool MeshStorage::_virtual_geometry_pad_vertex_data(uint64_t p_format) {
	return !(p_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) && (p_format & RSE::ARRAY_FORMAT_NORMAL) && !(p_format & RSE::ARRAY_FORMAT_TANGENT);
}

// A surface's virtual geometry data names a page file (see VirtualGeometry::PageFile) when the mesh was imported or saved with
// one. Pages are read from it, instead of kept in memory, when it is there, was written for this very data and these very
// vertices, and the renderer streams pages at all. Otherwise (a missing file, a mesh edited since, a project that turned the
// setting off) the data is still whole in the resource and the surface keeps it, as ever.
VirtualGeometry::PageFile *MeshStorage::_virtual_geometry_open_page_file(const RenderingServerTypes::SurfaceData &p_surface, const Vector<uint8_t> &p_virtual_geometry) const {
	VirtualGeometry::View view;
	if (p_virtual_geometry.is_empty() || !VirtualGeometry::parse(p_virtual_geometry, view) || !view.source || !view.has_payload()) {
		return nullptr;
	}
	if (!virtual_geometry_uses_page_files()) {
		return nullptr;
	}
	if (p_surface.primitive != RSE::PRIMITIVE_TRIANGLES || p_surface.vertex_count == 0 || view.header.source_vertex_count != (uint32_t)p_surface.vertex_count) {
		return nullptr;
	}
	VirtualGeometry::PageFile *file = memnew(VirtualGeometry::PageFile);
	if (!file->open(view, p_surface.format, VirtualGeometry::vertex_data_hash(p_surface.vertex_data.ptr(), p_surface.vertex_data.size(), p_surface.attribute_data.ptr(), p_surface.attribute_data.size()))) {
		WARN_PRINT_ONCE("Virtual geometry: the page file '" + view.get_source_path() + "' is missing or was written for other data (reimport the scene); the mesh keeps its pages in memory.");
		memdelete(file);
		return nullptr;
	}
	return file;
}

bool MeshStorage::virtual_geometry_uses_page_files() const {
	const VirtualGeometryRD *vg = VirtualGeometryRD::get_singleton();
	if (vg == nullptr || !vg->is_streaming() || !GLOBAL_GET("rendering/virtual_geometry/page_files")) {
		return false;
	}
	return !(OS::get_singleton()->has_environment("GODOT_VG_PAGE_FILES") && OS::get_singleton()->get_environment("GODOT_VG_PAGE_FILES") == "0");
}

// The section of a surface that was saved without its arrays (nothing of them is in p_surface), open and checked against the
// surface's counts; null when the pages do not stream from files here or the file does not match.
VirtualGeometry::PageFile *MeshStorage::_virtual_geometry_open_external(const RenderingServerTypes::SurfaceData &p_surface) const {
	VirtualGeometry::View view;
	if (!virtual_geometry_uses_page_files() || !VirtualGeometry::parse(p_surface.virtual_geometry, view) || !view.source || view.has_payload()) {
		return nullptr;
	}
	if (p_surface.primitive != RSE::PRIMITIVE_TRIANGLES || p_surface.vertex_count == 0 || view.header.source_vertex_count != (uint32_t)p_surface.vertex_count) {
		return nullptr;
	}
	VirtualGeometry::PageFile *file = memnew(VirtualGeometry::PageFile);
	if (!file->open(view, p_surface.format, 0, false) || !file->arrays_match(p_surface.vertex_count, p_surface.index_count)) {
		WARN_PRINT_ONCE("Virtual geometry: the page file '" + view.get_source_path() + "' is missing or was written for other data (reimport the scene).");
		memdelete(file);
		return nullptr;
	}
	return file;
}

// Gives a surface that was saved without its arrays (see ArrayMesh.save_virtual_geometry_pages()) them again, and its data its
// payload, out of its page file: it is then the ordinary surface it would have been. False when the file cannot do that.
bool MeshStorage::_virtual_geometry_materialise(RenderingServerTypes::SurfaceData &r_surface) const {
	VirtualGeometry::PageFileArrays arrays;
	Vector<uint8_t> whole;
	if (!VirtualGeometry::read_external(r_surface.virtual_geometry, r_surface.format, r_surface.vertex_count, r_surface.index_count, whole, arrays)) {
		return false;
	}
	r_surface.virtual_geometry = whole;
	r_surface.vertex_data = arrays.vertex_data;
	r_surface.attribute_data = arrays.attribute_data;
	r_surface.index_data = arrays.index_data;
	r_surface.lods.clear();
	for (int i = 0; i < arrays.lods.size(); i++) {
		RenderingServerTypes::SurfaceData::LOD lod;
		lod.edge_length = arrays.lods[i].edge_length;
		lod.index_data = arrays.lods[i].index_data;
		r_surface.lods.push_back(lod);
	}
	return !r_surface.virtual_geometry.is_empty();
}

// The index data of a deferred surface that is not in a file and does not keep its own: made again from the data's leaf clusters.
Vector<uint8_t> MeshStorage::_mesh_surface_index_data(const Mesh::Surface &s) const {
	if (s.deferred == nullptr || !s.deferred->index_in_blob) {
		return s.deferred ? s.deferred->index_data : Vector<uint8_t>();
	}
	VirtualGeometry::View view;
	Vector<uint8_t> index_data;
	if (!VirtualGeometry::parse(s.virtual_geometry, view) || !VirtualGeometry::rebuild_index_data(view, s.index_count, s.vertex_count, index_data)) {
		ERR_PRINT("Virtual geometry: the mesh's indices could not be made from its data.");
	}
	return index_data;
}

void MeshStorage::_mesh_surface_keep_index_data(Mesh::Surface *s) {
	MutexLock lock(deferred_mutex);
	if (s->deferred && s->deferred->index_in_blob) {
		if (!s->deferred->buffers_made.is_set()) {
			s->deferred->index_data = _mesh_surface_index_data(*s);
		}
		s->deferred->index_in_blob = false;
	}
}

// The data as it is saved: with its payload, which is read out of the page file when the surface does not keep it.
Vector<uint8_t> MeshStorage::_virtual_geometry_whole(const Mesh::Surface &s) const {
	if (s.virtual_geometry_page_file == nullptr) {
		return s.virtual_geometry;
	}
	VirtualGeometry::View view;
	LocalVector<uint32_t> payload;
	if (!VirtualGeometry::parse(s.virtual_geometry, view) || !s.virtual_geometry_page_file->read_payload(view, payload)) {
		ERR_PRINT("Virtual geometry: the pages could not be read from the page file '" + s.virtual_geometry_page_file->path + "' (it changed since the scene was imported). Reimport the scene.");
		return Vector<uint8_t>();
	}
	return VirtualGeometry::with_payload(s.virtual_geometry, payload.ptr());
}

// Brings a surface back to keeping its data and arrays in memory (it is about to change, or to be replaced).
void MeshStorage::_virtual_geometry_detach_page_file(Mesh::Surface *s) {
	if (s->virtual_geometry_page_file == nullptr) {
		return;
	}
	const Vector<uint8_t> whole = _virtual_geometry_whole(*s);
	VirtualGeometry::PageFileArrays arrays;
	const bool have_arrays = s->deferred != nullptr && s->virtual_geometry_page_file->read_arrays(arrays);
	ERR_FAIL_COND_MSG(whole.is_empty() || (s->deferred != nullptr && !have_arrays), "Virtual geometry: the surface's page file could not be read.");
	// The renderer's copy reads the file on its worker threads: it lets go first.
	VirtualGeometryRD::free_surface_data(s->virtual_geometry_gpu);
	s->virtual_geometry_gpu = nullptr;
	if (s->deferred) {
		MutexLock lock(deferred_mutex);
		s->deferred->vertex_data = arrays.vertex_data;
		if (_virtual_geometry_pad_vertex_data(s->format)) {
			s->deferred->vertex_data.resize_initialized(arrays.vertex_data.size() + sizeof(uint16_t) * 2);
		}
		s->deferred->attribute_data = arrays.attribute_data;
		if (!s->deferred->buffers_made.is_set()) {
			s->deferred->index_data = arrays.index_data;
			s->deferred->lod_index_data.clear();
			for (int i = 0; i < arrays.lods.size(); i++) {
				s->deferred->lod_index_data.push_back(arrays.lods[i].index_data);
			}
		}
	}
	memdelete(s->virtual_geometry_page_file);
	s->virtual_geometry_page_file = nullptr;
	s->virtual_geometry = whole;
}

// Data saved in an earlier format is rewritten in the current one as it arrives (the hierarchy and whatever else the
// newer format adds are built here, from the clusters), so the rest of the renderer only ever sees one format. Saving the
// mesh again stores the new one.
Vector<uint8_t> MeshStorage::_virtual_geometry_current(const Vector<uint8_t> &p_data) {
	if (!VirtualGeometry::is_upgradable(p_data)) {
		return p_data;
	}
	Vector<uint8_t> upgraded = VirtualGeometry::upgrade(p_data);
	if (upgraded.is_empty()) {
		WARN_PRINT_ONCE("Virtual geometry data in an older format could not be converted; the mesh draws normally. Reimport it, or call ArrayMesh.generate_virtual_geometry() again.");
		return Vector<uint8_t>();
	}
	WARN_PRINT_ONCE("Virtual geometry data in an older format was converted when the mesh loaded (a one-off cost at every load). Reimport the scene, or call ArrayMesh.generate_virtual_geometry() and save the mesh, to store the new format.");
	return upgraded;
}

void MeshStorage::mesh_surface_set_virtual_geometry(RID p_mesh, int p_surface, const Vector<uint8_t> &p_data) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);

	Mesh::Surface &s = *mesh->surfaces[p_surface];
	_virtual_geometry_detach_page_file(&s); // The new data replaces what the file's pages belonged to.
	_mesh_surface_keep_index_data(&s); // And the old data's leaf clusters are what the indices come from.
	VirtualGeometryRD::free_surface_data(s.virtual_geometry_gpu);
	s.virtual_geometry_gpu = nullptr;
	s.virtual_geometry = _virtual_geometry_current(p_data);

	// Instances cache what they draw per surface; this makes them look again.
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
}

Vector<uint8_t> MeshStorage::mesh_surface_get_virtual_geometry(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, Vector<uint8_t>());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, Vector<uint8_t>());
	return _virtual_geometry_whole(*mesh->surfaces[p_surface]);
}

bool MeshStorage::mesh_surface_has_virtual_geometry(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, false);
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, false);
	// The blob a file-backed surface keeps names its file and is not empty; only reading its payload out is costly.
	return !mesh->surfaces[p_surface]->virtual_geometry.is_empty();
}

bool MeshStorage::is_virtual_geometry_supported() const {
	return VirtualGeometryRD::is_supported();
}

void MeshStorage::virtual_geometry_set_streaming_budget(double p_megabytes) {
	VirtualGeometryRD *vg = VirtualGeometryRD::get_singleton();
	if (vg) {
		vg->set_streaming_budget((uint64_t)(MAX(p_megabytes, 0.0) * 1024.0 * 1024.0));
	}
}

double MeshStorage::virtual_geometry_get_streaming_budget() const {
	const VirtualGeometryRD *vg = VirtualGeometryRD::get_singleton();
	return vg ? (double)vg->get_streaming_budget() / (1024.0 * 1024.0) : 0.0;
}

void MeshStorage::virtual_geometry_set_streaming_upload_rate(double p_megabytes_per_frame) {
	VirtualGeometryRD *vg = VirtualGeometryRD::get_singleton();
	if (vg) {
		vg->set_streaming_upload_rate((uint64_t)(MAX(p_megabytes_per_frame, 0.0) * 1024.0 * 1024.0));
	}
}

double MeshStorage::virtual_geometry_get_streaming_upload_rate() const {
	const VirtualGeometryRD *vg = VirtualGeometryRD::get_singleton();
	return vg ? (double)vg->get_streaming_upload_rate() / (1024.0 * 1024.0) : 0.0;
}

Dictionary MeshStorage::virtual_geometry_get_streaming_info() const {
	Dictionary info;
	const VirtualGeometryRD *vg = VirtualGeometryRD::get_singleton();
	if (vg == nullptr) {
		return info;
	}
	const VirtualGeometryRD::StreamingStats st = vg->get_streaming_stats();
	info["enabled"] = vg->is_streaming();
	info["vertices"] = vg->is_streaming_vertices();
	info["resident_pages"] = (int64_t)st.resident_pages;
	info["total_pages"] = (int64_t)st.total_pages;
	info["pool_slots"] = (int64_t)st.pool_slots;
	info["pool_slots_used"] = (int64_t)st.pool_slots_used;
	info["pool_bytes"] = (int64_t)st.pool_bytes;
	info["pool_bytes_used"] = (int64_t)st.pool_bytes_used;
	info["vertex_pool_bytes"] = (int64_t)st.vertex_pool_bytes;
	info["pools"] = (int64_t)st.pools;
	info["budget_bytes"] = (int64_t)st.budget_bytes;
	info["upload_bytes_per_frame"] = (int64_t)st.upload_bytes_per_frame;
	info["loads"] = (int64_t)st.loads;
	info["evictions"] = (int64_t)st.evictions;
	info["disk_reads"] = (int64_t)st.disk_reads;
	info["disk_bytes"] = (int64_t)st.disk_bytes;
	info["disk_failures"] = (int64_t)st.disk_failures;
	info["cache_bytes"] = (int64_t)st.cache_bytes;
	info["vertex_capacity"] = (int64_t)st.vertex_capacity;
	info["vertices_used"] = (int64_t)st.vertices_used;
	info["word_capacity"] = (int64_t)st.word_capacity;
	info["words_used"] = (int64_t)st.words_used;
	info["vertex_largest_free"] = (int64_t)st.vertex_largest_free;
	info["vertex_free_runs"] = (int64_t)st.vertex_free_runs;
	info["compactions"] = (int64_t)st.compactions;
	// The meshes whose vertices stream and whose own buffers do not exist (none have been made for an ordinary draw).
	int64_t deferred = 0;
	int64_t deferred_bytes = 0;
	{
		LocalVector<RID> meshes = mesh_owner.get_owned_list();
		for (const RID &rid : meshes) {
			const Mesh *mesh = mesh_owner.get_or_null(rid);
			for (uint32_t i = 0; mesh && i < mesh->surface_count; i++) {
				const Mesh::Surface *s = mesh->surfaces[i];
				if (s->deferred && !s->deferred->buffers_made.is_set()) {
					deferred++;
					deferred_bytes += s->vertex_buffer_size + s->attribute_buffer_size + s->index_buffer_size;
				}
			}
		}
	}
	info["surfaces_without_buffers"] = deferred;
	info["surface_buffer_bytes_saved"] = deferred_bytes;
	return info;
}

bool MeshStorage::is_gpu_driven_supported() const {
	return GpuDrivenRD::is_supported();
}

// A region update of a deferred surface: its buffers are made (whatever changes it is drawn from them at least once more
// in all likelihood), the kept copy follows, and virtual geometry gathers its pages from the new data.
void MeshStorage::_mesh_surface_update_deferred(Mesh::Surface *s, Vector<uint8_t> Mesh::Surface::Deferred::*p_data, int p_offset, const Vector<uint8_t> &p_update) {
	if (s->deferred == nullptr) {
		return;
	}
	_mesh_surface_ensure_buffers(s);
	_virtual_geometry_detach_page_file(s); // The kept copy is what changes: it comes out of the file first.
	Vector<uint8_t> &kept = s->deferred->*p_data;
	ERR_FAIL_COND(p_offset < 0 || (int64_t)p_offset + p_update.size() > kept.size());
	// Virtual geometry lets go first: its vertex copies, which may be running on the worker threads, read the kept data.
	VirtualGeometryRD::free_surface_data(s->virtual_geometry_gpu);
	s->virtual_geometry_gpu = nullptr;
	memcpy(kept.ptrw() + p_offset, p_update.ptr(), p_update.size());
}

void MeshStorage::mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_data.is_empty());
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	_mesh_surface_update_deferred(mesh->surfaces[p_surface], &Mesh::Surface::Deferred::vertex_data, p_offset, p_data);
	ERR_FAIL_COND(mesh->surfaces[p_surface]->vertex_buffer.is_null());

	uint64_t data_size = p_data.size();
	const uint8_t *r = p_data.ptr();

	_mesh_surface_drop_kept_arrays(mesh->surfaces[p_surface]);
	RD::get_singleton()->buffer_update(mesh->surfaces[p_surface]->vertex_buffer, p_offset, data_size, r);
	mesh->surfaces[p_surface]->geometry_version++;
}

void MeshStorage::mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_data.is_empty());
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	_mesh_surface_update_deferred(mesh->surfaces[p_surface], &Mesh::Surface::Deferred::attribute_data, p_offset, p_data);
	ERR_FAIL_COND(mesh->surfaces[p_surface]->attribute_buffer.is_null());

	uint64_t data_size = p_data.size();
	const uint8_t *r = p_data.ptr();

	_mesh_surface_drop_kept_arrays(mesh->surfaces[p_surface]);
	RD::get_singleton()->buffer_update(mesh->surfaces[p_surface]->attribute_buffer, p_offset, data_size, r);
}

void MeshStorage::mesh_surface_update_skin_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_data.is_empty());
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	ERR_FAIL_COND(mesh->surfaces[p_surface]->skin_buffer.is_null());

	uint64_t data_size = p_data.size();
	const uint8_t *r = p_data.ptr();

	_mesh_surface_drop_kept_arrays(mesh->surfaces[p_surface]);
	RD::get_singleton()->buffer_update(mesh->surfaces[p_surface]->skin_buffer, p_offset, data_size, r);
}

void RendererRD::MeshStorage::mesh_surface_update_index_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_data.is_empty());
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	_mesh_surface_ensure_buffers(mesh->surfaces[p_surface]);
	ERR_FAIL_COND(mesh->surfaces[p_surface]->index_buffer.is_null());

	uint64_t data_size = p_data.size();
	const uint8_t *r = p_data.ptr();

	_mesh_surface_drop_kept_arrays(mesh->surfaces[p_surface]);
	RD::get_singleton()->buffer_update(mesh->surfaces[p_surface]->index_buffer, p_offset, data_size, r);
}

RID MeshStorage::mesh_surface_get_vertex_buffer_rd_rid(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());
	_mesh_surface_ensure_buffers(mesh->surfaces[p_surface]);
	_mesh_surface_drop_kept_arrays(mesh->surfaces[p_surface]); // Who holds the buffer may write it.
	return mesh->surfaces[p_surface]->vertex_buffer;
}

RID MeshStorage::mesh_surface_get_attribute_buffer_rd_rid(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());
	_mesh_surface_ensure_buffers(mesh->surfaces[p_surface]);
	_mesh_surface_drop_kept_arrays(mesh->surfaces[p_surface]); // Who holds the buffer may write it.
	return mesh->surfaces[p_surface]->attribute_buffer;
}

RID MeshStorage::mesh_surface_get_skin_buffer_rd_rid(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());
	_mesh_surface_drop_kept_arrays(mesh->surfaces[p_surface]); // Who holds the buffer may write it.
	return mesh->surfaces[p_surface]->skin_buffer;
}

RID MeshStorage::mesh_surface_get_index_buffer_rd_rid(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());
	_mesh_surface_ensure_buffers(mesh->surfaces[p_surface]);
	_mesh_surface_drop_kept_arrays(mesh->surfaces[p_surface]); // Who holds the buffer may write it.
	return mesh->surfaces[p_surface]->index_buffer;
}

void MeshStorage::mesh_surface_set_material(RID p_mesh, int p_surface, RID p_material) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);
	mesh->surfaces[p_surface]->material = p_material;

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MATERIAL);
	mesh->material_cache.clear();
}

RID MeshStorage::mesh_surface_get_material(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RID());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RID());

	return mesh->surfaces[p_surface]->material;
}

RenderingServerTypes::SurfaceData MeshStorage::mesh_get_surface(RID p_mesh, int p_surface) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, RenderingServerTypes::SurfaceData());
	ERR_FAIL_UNSIGNED_INDEX_V((uint32_t)p_surface, mesh->surface_count, RenderingServerTypes::SurfaceData());

	Mesh::Surface &s = *mesh->surfaces[p_surface];

	// On the web, a first synchronous read of a GPU buffer returns an empty array until its asynchronous readback has
	// arrived (work task 81). Each buffer is read back on its own, so the arrays below could come back partly filled;
	// callers index them by vertex and index count, so the surface is returned with every array empty unless all of
	// them arrived. Natively not_ready stays false.
	bool not_ready = false;

	RenderingServerTypes::SurfaceData sd;
	sd.format = s.format;
	if (s.deferred && !s.deferred->buffers_made.is_set()) {
		VirtualGeometry::PageFileArrays file_arrays;
		if (s.virtual_geometry_page_file) {
			if (!s.virtual_geometry_page_file->read_arrays(file_arrays)) {
				ERR_PRINT("Virtual geometry: the mesh's arrays could not be read from its page file '" + s.virtual_geometry_page_file->path + "' (it changed since the scene was imported). Reimport the scene.");
			}
			sd.vertex_data = file_arrays.vertex_data; // Saved without the padding.
			sd.attribute_data = file_arrays.attribute_data;
			sd.index_data = file_arrays.index_data;
		} else {
			sd.vertex_data = s.deferred->vertex_data;
			if (_virtual_geometry_pad_vertex_data(s.format)) {
				sd.vertex_data.resize(sd.vertex_data.size() - sizeof(uint16_t) * 2);
			}
			sd.attribute_data = s.deferred->attribute_data;
			sd.index_data = _mesh_surface_index_data(s);
		}
		sd.vertex_count = s.vertex_count;
		sd.index_count = s.index_count;
		sd.primitive = s.primitive;
		sd.aabb = s.aabb;
		sd.uv_scale = s.uv_scale;
		sd.virtual_geometry = _virtual_geometry_whole(s);
		for (uint32_t i = 0; i < s.lod_count; i++) {
			RenderingServerTypes::SurfaceData::LOD lod;
			lod.edge_length = s.lods[i].edge_length;
			if (s.virtual_geometry_page_file) {
				if (i < (uint32_t)file_arrays.lods.size()) {
					lod.index_data = file_arrays.lods[i].index_data;
				}
			} else {
				lod.index_data = s.deferred->lod_index_data[i];
			}
			sd.lods.push_back(lod);
		}
		sd.bone_aabbs = s.bone_aabbs;
		sd.mesh_to_skeleton_xform = s.mesh_to_skeleton_xform;
		return sd;
	}
	if (s.kept_arrays) {
		// Built from arrays a frame or two ago: what it was made from, at once.
		sd = *s.kept_arrays;
		sd.format = s.format;
		sd.aabb = s.aabb;
		sd.material = RID();
		sd.bone_aabbs = s.bone_aabbs;
		sd.mesh_to_skeleton_xform = s.mesh_to_skeleton_xform;
		return sd;
	}
	if (s.vertex_buffer.is_valid()) {
		sd.vertex_data = RD::get_singleton()->buffer_get_data(s.vertex_buffer, 0, 0, &not_ready);
		// When using an uncompressed buffer with normals, but without tangents, we have to trim the padding.
		if (!sd.vertex_data.is_empty() && !(s.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) && (s.format & RSE::ARRAY_FORMAT_NORMAL) && !(s.format & RSE::ARRAY_FORMAT_TANGENT)) {
			sd.vertex_data.resize(sd.vertex_data.size() - sizeof(uint16_t) * 2);
		}
	}
	if (s.attribute_buffer.is_valid()) {
		sd.attribute_data = RD::get_singleton()->buffer_get_data(s.attribute_buffer, 0, 0, &not_ready);
	}
	if (s.skin_buffer.is_valid()) {
		sd.skin_data = RD::get_singleton()->buffer_get_data(s.skin_buffer, 0, 0, &not_ready);
	}
	sd.vertex_count = s.vertex_count;
	sd.index_count = s.index_count;
	sd.primitive = s.primitive;

	if (sd.index_count) {
		sd.index_data = RD::get_singleton()->buffer_get_data(s.index_buffer, 0, 0, &not_ready);
	}
	sd.aabb = s.aabb;
	sd.uv_scale = s.uv_scale;
	sd.virtual_geometry = _virtual_geometry_whole(s);
	for (uint32_t i = 0; i < s.lod_count; i++) {
		RenderingServerTypes::SurfaceData::LOD lod;
		lod.edge_length = s.lods[i].edge_length;
		lod.index_data = RD::get_singleton()->buffer_get_data(s.lods[i].index_buffer, 0, 0, &not_ready);
		sd.lods.push_back(lod);
	}

	sd.bone_aabbs = s.bone_aabbs;
	sd.mesh_to_skeleton_xform = s.mesh_to_skeleton_xform;

	if (s.blend_shape_buffer.is_valid()) {
		sd.blend_shape_data = RD::get_singleton()->buffer_get_data(s.blend_shape_buffer, 0, 0, &not_ready);
	}

	if (not_ready) {
		sd.vertex_data.clear();
		sd.attribute_data.clear();
		sd.skin_data.clear();
		sd.index_data.clear();
		for (RenderingServerTypes::SurfaceData::LOD &lod : sd.lods) {
			lod.index_data.clear();
		}
		sd.blend_shape_data.clear();
	}

	return sd;
}

int MeshStorage::mesh_get_surface_count(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, 0);
	return mesh->surface_count;
}

void MeshStorage::mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	mesh->custom_aabb = p_aabb;

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

AABB MeshStorage::mesh_get_custom_aabb(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, AABB());
	return mesh->custom_aabb;
}

AABB MeshStorage::mesh_get_aabb(RID p_mesh, RID p_skeleton) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, AABB());

	if (mesh->custom_aabb != AABB()) {
		return mesh->custom_aabb;
	}

	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	// A mesh can be shared by multiple skeletons and we need to avoid using the AABB from a different skeleton.
	if (!skeleton || skeleton->size == 0 || (mesh->skeleton_aabb_version == skeleton->version && mesh->skeleton_aabb_rid == p_skeleton)) {
		return mesh->aabb;
	}

	AABB aabb;

	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		AABB laabb;
		const Mesh::Surface &surface = *mesh->surfaces[i];
		if ((surface.format & RSE::ARRAY_FORMAT_BONES) && surface.bone_aabbs.size()) {
			int bs = surface.bone_aabbs.size();
			const AABB *skbones = surface.bone_aabbs.ptr();

			int sbs = skeleton->size;
			ERR_CONTINUE(bs > sbs);
			const float *baseptr = skeleton->data.ptr();

			bool found_bone_aabb = false;

			if (skeleton->use_2d) {
				for (int j = 0; j < bs; j++) {
					if (skbones[j].size == Vector3(-1, -1, -1)) {
						continue; //bone is unused
					}

					const float *dataptr = baseptr + j * 8;

					Transform3D mtx;

					mtx.basis.rows[0][0] = dataptr[0];
					mtx.basis.rows[0][1] = dataptr[1];
					mtx.origin.x = dataptr[3];

					mtx.basis.rows[1][0] = dataptr[4];
					mtx.basis.rows[1][1] = dataptr[5];
					mtx.origin.y = dataptr[7];

					// Transform bounds to skeleton's space before applying animation data.
					AABB baabb = surface.mesh_to_skeleton_xform.xform(skbones[j]);
					baabb = mtx.xform(baabb);

					if (!found_bone_aabb) {
						laabb = baabb;
						found_bone_aabb = true;
					} else {
						laabb.merge_with(baabb);
					}
				}
			} else {
				for (int j = 0; j < bs; j++) {
					if (skbones[j].size == Vector3(-1, -1, -1)) {
						continue; //bone is unused
					}

					const float *dataptr = baseptr + j * 12;

					Transform3D mtx;

					mtx.basis.rows[0][0] = dataptr[0];
					mtx.basis.rows[0][1] = dataptr[1];
					mtx.basis.rows[0][2] = dataptr[2];
					mtx.origin.x = dataptr[3];
					mtx.basis.rows[1][0] = dataptr[4];
					mtx.basis.rows[1][1] = dataptr[5];
					mtx.basis.rows[1][2] = dataptr[6];
					mtx.origin.y = dataptr[7];
					mtx.basis.rows[2][0] = dataptr[8];
					mtx.basis.rows[2][1] = dataptr[9];
					mtx.basis.rows[2][2] = dataptr[10];
					mtx.origin.z = dataptr[11];

					// Transform bounds to skeleton's space before applying animation data.
					AABB baabb = surface.mesh_to_skeleton_xform.xform(skbones[j]);
					baabb = mtx.xform(baabb);

					if (!found_bone_aabb) {
						laabb = baabb;
						found_bone_aabb = true;
					} else {
						laabb.merge_with(baabb);
					}
				}
			}

			if (found_bone_aabb) {
				// Transform skeleton bounds back to mesh's space if any animated AABB applied.
				laabb = surface.mesh_to_skeleton_xform.affine_inverse().xform(laabb);
			}

			if (laabb.size == Vector3()) {
				laabb = surface.aabb;
			}
		} else {
			laabb = surface.aabb;
		}

		if (i == 0) {
			aabb = laabb;
		} else {
			aabb.merge_with(laabb);
		}
	}

	mesh->aabb = aabb;

	mesh->skeleton_aabb_version = skeleton->version;
	mesh->skeleton_aabb_rid = p_skeleton;
	return aabb;
}

void MeshStorage::mesh_set_path(RID p_mesh, const String &p_path) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	mesh->path = p_path;
}

String MeshStorage::mesh_get_path(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, String());

	return mesh->path;
}

void MeshStorage::mesh_set_shadow_mesh(RID p_mesh, RID p_shadow_mesh) {
	ERR_FAIL_COND_MSG(p_mesh == p_shadow_mesh, "Cannot set a mesh as its own shadow mesh.");
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	Mesh *shadow_mesh = mesh_owner.get_or_null(mesh->shadow_mesh);
	if (shadow_mesh) {
		shadow_mesh->shadow_owners.erase(mesh);
	}
	mesh->shadow_mesh = p_shadow_mesh;

	shadow_mesh = mesh_owner.get_or_null(mesh->shadow_mesh);

	if (shadow_mesh) {
		shadow_mesh->shadow_owners.insert(mesh);
	}

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
}

void MeshStorage::mesh_clear(RID p_mesh) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);

	// Clear instance data before mesh data.
	for (MeshInstance *mi : mesh->instances) {
		_mesh_instance_clear(mi);
	}

	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		_mesh_surface_clear(mesh, i);
	}
	if (mesh->surfaces) {
		memfree(mesh->surfaces);
	}

	mesh->surfaces = nullptr;
	mesh->surface_count = 0;
	mesh->material_cache.clear();
	mesh->has_bone_weights = false;
	mesh->aabb = AABB();
	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);

	for (Mesh *E : mesh->shadow_owners) {
		Mesh *shadow_owner = E;
		shadow_owner->shadow_mesh = RID();
		shadow_owner->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	}
}

void MeshStorage::mesh_surface_remove(RID p_mesh, int p_surface) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_UNSIGNED_INDEX((uint32_t)p_surface, mesh->surface_count);

	// Clear instance data before mesh data.
	for (MeshInstance *mi : mesh->instances) {
		_mesh_instance_remove_surface(mi, p_surface);
	}

	_mesh_surface_clear(mesh, p_surface);

	if ((uint32_t)p_surface < mesh->surface_count - 1) {
		memmove(mesh->surfaces + p_surface, mesh->surfaces + p_surface + 1, sizeof(Mesh::Surface *) * (mesh->surface_count - (p_surface + 1)));
	}
	mesh->surfaces = (Mesh::Surface **)memrealloc(mesh->surfaces, sizeof(Mesh::Surface *) * (mesh->surface_count - 1));
	--mesh->surface_count;

	mesh->material_cache.clear();

	mesh->skeleton_aabb_version = 0;

	if (mesh->has_bone_weights) {
		mesh->has_bone_weights = false;
		for (uint32_t i = 0; i < mesh->surface_count; i++) {
			if (mesh->surfaces[i]->format & RSE::ARRAY_FORMAT_BONES) {
				mesh->has_bone_weights = true;
				break;
			}
		}
	}

	if (mesh->surface_count == 0) {
		mesh->aabb = AABB();
	} else {
		mesh->aabb = mesh->surfaces[0]->aabb;
		for (uint32_t i = 1; i < mesh->surface_count; i++) {
			mesh->aabb.merge_with(mesh->surfaces[i]->aabb);
		}
	}

	mesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);

	for (Mesh *E : mesh->shadow_owners) {
		Mesh *shadow_owner = E;
		shadow_owner->shadow_mesh = RID();
		shadow_owner->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
	}
}

void MeshStorage::mesh_debug_usage(List<RenderingServerTypes::MeshInfo> *r_info) {
	for (const RID &mesh_rid : mesh_owner.get_owned_list()) {
		Mesh *mesh = mesh_owner.get_or_null(mesh_rid);
		if (!mesh) {
			continue;
		}
		RenderingServerTypes::MeshInfo mesh_info;
		mesh_info.mesh = mesh_rid;
		mesh_info.path = mesh->path;

		for (uint32_t surface_index = 0; surface_index < mesh->surface_count; surface_index++) {
			MeshStorage::Mesh::Surface *surface = mesh->surfaces[surface_index];

			mesh_info.vertex_buffer_size += surface->vertex_buffer_size;
			mesh_info.attribute_buffer_size += surface->attribute_buffer_size;
			mesh_info.skin_buffer_size += surface->skin_buffer_size;
			mesh_info.index_buffer_size += surface->index_buffer_size;
			mesh_info.blend_shape_buffer_size += surface->blend_shape_buffer_size;
			mesh_info.vertex_count += surface->vertex_count;

			for (uint32_t lod_index = 0; lod_index < surface->lod_count; lod_index++) {
				mesh_info.lod_index_buffers_size += surface->lods[lod_index].index_buffer_size;
			}
		}

		r_info->push_back(mesh_info);
	}
}

bool MeshStorage::mesh_needs_instance(RID p_mesh, bool p_has_skeleton) {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, false);

	return mesh->blend_shape_count > 0 || (mesh->has_bone_weights && p_has_skeleton);
}

Dependency *MeshStorage::mesh_get_dependency(RID p_mesh) const {
	Mesh *mesh = mesh_owner.get_or_null(p_mesh);
	ERR_FAIL_NULL_V(mesh, nullptr);

	return &mesh->dependency;
}

/* MESH INSTANCE */

RID MeshStorage::mesh_instance_create(RID p_base) {
	Mesh *mesh = mesh_owner.get_or_null(p_base);
	ERR_FAIL_NULL_V(mesh, RID());

	RID rid = mesh_instance_owner.make_rid();
	MeshInstance *mi = mesh_instance_owner.get_or_null(rid);

	mi->mesh = mesh;

	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		_mesh_instance_add_surface(mi, mesh, i);
	}

	mi->I = mesh->instances.push_back(mi);

	mi->dirty = true;

	return rid;
}

void MeshStorage::mesh_instance_free(RID p_rid) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_rid);
	_mesh_instance_clear(mi);
	mi->mesh->instances.erase(mi->I);
	mi->I = nullptr;

	mesh_instance_owner.free(p_rid);
}

void MeshStorage::mesh_instance_set_skeleton(RID p_mesh_instance, RID p_skeleton) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
	if (mi->skeleton == p_skeleton) {
		return;
	}
	mi->skeleton = p_skeleton;
	mi->skeleton_version = 0;
	mi->dirty = true;
}

void MeshStorage::mesh_instance_set_blend_shape_weight(RID p_mesh_instance, int p_shape, float p_weight) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
	ERR_FAIL_NULL(mi);
	ERR_FAIL_INDEX(p_shape, (int)mi->blend_weights.size());
	mi->blend_weights[p_shape] = p_weight;
	mi->weights_dirty = true;
	//will be eventually updated
}

void MeshStorage::_mesh_instance_clear(MeshInstance *mi) {
	while (mi->surfaces.size()) {
		_mesh_instance_remove_surface(mi, mi->surfaces.size() - 1);
	}
	mi->dirty = false;
}

void MeshStorage::_mesh_instance_add_surface(MeshInstance *mi, Mesh *mesh, uint32_t p_surface) {
	if (mesh->blend_shape_count > 0 && mi->blend_weights_buffer.is_null()) {
		mi->blend_weights.resize(mesh->blend_shape_count);
		for (float &weight : mi->blend_weights) {
			weight = 0;
		}
		mi->blend_weights_buffer = RD::get_singleton()->storage_buffer_create(sizeof(float) * mi->blend_weights.size(), mi->blend_weights.span().reinterpret<uint8_t>());
		mi->weights_dirty = true;
	}

	MeshInstance::Surface s;
	if ((mesh->blend_shape_count > 0 || (mesh->surfaces[p_surface]->format & RSE::ARRAY_FORMAT_BONES)) && mesh->surfaces[p_surface]->vertex_buffer_size > 0) {
		_mesh_instance_add_surface_buffer(mi, mesh, &s, p_surface, 0);
	}

	mi->surfaces.push_back(s);
	mi->dirty = true;
}

void MeshStorage::_mesh_instance_add_surface_buffer(MeshInstance *mi, Mesh *mesh, MeshInstance::Surface *s, uint32_t p_surface, uint32_t p_buffer_index) {
	s->vertex_buffer[p_buffer_index] = RD::get_singleton()->vertex_buffer_create(mesh->surfaces[p_surface]->vertex_buffer_size, Vector<uint8_t>(), RD::BUFFER_CREATION_AS_STORAGE_BIT);

	Vector<RD::Uniform> uniforms;
	{
		RD::Uniform u;
		u.binding = 1;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(s->vertex_buffer[p_buffer_index]);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 2;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		if (mi->blend_weights_buffer.is_valid()) {
			u.append_id(mi->blend_weights_buffer);
		} else {
			u.append_id(default_rd_storage_buffer);
		}
		uniforms.push_back(u);
	}
	s->uniform_set[p_buffer_index] = RD::get_singleton()->uniform_set_create(uniforms, skeleton_shader.version_shader[0], SkeletonShader::UNIFORM_SET_INSTANCE);

	if (mesh->surfaces[p_surface]->normals_buffer.is_valid()) {
		RD::Uniform u;
		u.binding = 0;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(s->vertex_buffer[p_buffer_index]);
		s->normals_uniform_set[p_buffer_index] = RD::get_singleton()->uniform_set_create({ u }, skeleton_normals_shader.version_shader, SkeletonShader::UNIFORM_SET_INSTANCE);
	}
}

void MeshStorage::_mesh_instance_remove_surface(MeshInstance *mi, int p_surface) {
	MeshInstance::Surface &surface = mi->surfaces[p_surface];

	if (surface.versions) {
		for (uint32_t j = 0; j < surface.version_count; j++) {
			RD::get_singleton()->free_rid(surface.versions[j].vertex_array);
		}
		memfree(surface.versions);
	}
	for (uint32_t i = 0; i < 2; i++) {
		if (surface.vertex_buffer[i].is_valid()) {
			RD::get_singleton()->free_rid(surface.vertex_buffer[i]);
		}
	}

	mi->surfaces.remove_at(p_surface);

	if (mi->surfaces.is_empty()) {
		if (mi->blend_weights_buffer.is_valid()) {
			RD::get_singleton()->free_rid(mi->blend_weights_buffer);
			mi->blend_weights_buffer = RID();
		}

		mi->blend_weights.clear();
		mi->weights_dirty = false;
		mi->skeleton_version = 0;
	}
	mi->dirty = true;
}

void MeshStorage::mesh_instance_check_for_update(RID p_mesh_instance) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);

	bool needs_update = mi->dirty;

	if (mi->weights_dirty && !mi->weight_update_list.in_list()) {
		dirty_mesh_instance_weights.add(&mi->weight_update_list);
		needs_update = true;
	}

	if (mi->array_update_list.in_list()) {
		return;
	}

	if (!needs_update && mi->skeleton.is_valid()) {
		Skeleton *sk = skeleton_owner.get_or_null(mi->skeleton);
		if (sk && sk->version != mi->skeleton_version) {
			needs_update = true;
		}
	}

	if (needs_update) {
		dirty_mesh_instance_arrays.add(&mi->array_update_list);
	}
}

void MeshStorage::mesh_instance_set_canvas_item_transform(RID p_mesh_instance, const Transform2D &p_transform) {
	MeshInstance *mi = mesh_instance_owner.get_or_null(p_mesh_instance);
	mi->canvas_item_transform_2d = p_transform;
}

void MeshStorage::update_mesh_instances() {
	while (dirty_mesh_instance_weights.first()) {
		MeshInstance *mi = dirty_mesh_instance_weights.first()->self();

		if (mi->blend_weights_buffer.is_valid()) {
			RD::get_singleton()->buffer_update(mi->blend_weights_buffer, 0, mi->blend_weights.size() * sizeof(float), mi->blend_weights.ptr());
		}
		dirty_mesh_instance_weights.remove(&mi->weight_update_list);
		mi->weights_dirty = false;
	}
	if (dirty_mesh_instance_arrays.first() == nullptr) {
		return; //nothing to do
	}

	//process skeletons and blend shapes
	uint64_t frame = RSG::rasterizer->get_frame_number();
	bool uses_motion_vectors = (RSG::viewport->get_num_viewports_with_motion_vectors() > 0) || (RendererCompositorStorage::get_singleton()->get_num_compositor_effects_with_motion_vectors() > 0);
	RENDER_TIMESTAMP("Skin Mesh Instances");
	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();

	// The surfaces that also need their normals turned, once every position is written.
	struct NormalsDispatch {
		RID instance_set;
		RID surface_set;
		RID skeleton_set;
		SkeletonNormalsShader::PushConstant push_constant;
	};
	LocalVector<NormalsDispatch> normals_dispatches;

	while (dirty_mesh_instance_arrays.first()) {
		MeshInstance *mi = dirty_mesh_instance_arrays.first()->self();

		Skeleton *sk = skeleton_owner.get_or_null(mi->skeleton);

		for (uint32_t i = 0; i < mi->surfaces.size(); i++) {
			if (mi->surfaces[i].uniform_set[0].is_null() || mi->mesh->surfaces[i]->uniform_set.is_null()) {
				// Skip over mesh instances that don't require their own uniform buffers.
				continue;
			}

			mi->surfaces[i].previous_buffer = mi->surfaces[i].current_buffer;

			if (uses_motion_vectors && mi->surfaces[i].last_change && (frame - mi->surfaces[i].last_change) <= 2) {
				// Use a 2-frame tolerance so that stepped skeletal animations have correct motion vectors
				// (stepped animation is common for distant NPCs).
				uint32_t new_buffer_index = mi->surfaces[i].current_buffer ^ 1;

				if (mi->surfaces[i].uniform_set[new_buffer_index].is_null()) {
					// Create the new vertex buffer on demand where the result for the current frame will be stored.
					_mesh_instance_add_surface_buffer(mi, mi->mesh, &mi->surfaces[i], i, new_buffer_index);
				}

				mi->surfaces[i].current_buffer = new_buffer_index;
			}

			mi->surfaces[i].last_change = frame;

			RID mi_surface_uniform_set = mi->surfaces[i].uniform_set[mi->surfaces[i].current_buffer];
			if (mi_surface_uniform_set.is_null()) {
				continue;
			}

			bool array_is_2d = mi->mesh->surfaces[i]->format & RSE::ARRAY_FLAG_USE_2D_VERTICES;

			RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, skeleton_shader.pipeline[array_is_2d ? SkeletonShader::SHADER_MODE_2D : SkeletonShader::SHADER_MODE_3D]);

			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, mi_surface_uniform_set, SkeletonShader::UNIFORM_SET_INSTANCE);
			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, mi->mesh->surfaces[i]->uniform_set, SkeletonShader::UNIFORM_SET_SURFACE);
			RID skeleton_set = skeleton_shader.default_skeleton_uniform_set;
			if (use_skeleton_atlas && skeleton_atlas_uniform_set.is_valid()) {
				skeleton_set = skeleton_atlas_uniform_set;
			} else if (sk && sk->uniform_set_mi.is_valid()) {
				skeleton_set = sk->uniform_set_mi;
			}
			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, skeleton_set, SkeletonShader::UNIFORM_SET_SKELETON);

			SkeletonShader::PushConstant push_constant;

			push_constant.has_normal = mi->mesh->surfaces[i]->format & RSE::ARRAY_FORMAT_NORMAL;
			push_constant.has_tangent = mi->mesh->surfaces[i]->format & RSE::ARRAY_FORMAT_TANGENT;
			push_constant.has_skeleton = sk != nullptr && sk->use_2d == array_is_2d && (mi->mesh->surfaces[i]->format & RSE::ARRAY_FORMAT_BONES);
			push_constant.has_blend_shape = mi->mesh->blend_shape_count > 0;

			push_constant.normal_tangent_stride = (push_constant.has_normal ? 1 : 0) + (push_constant.has_tangent ? 1 : 0);

			push_constant.vertex_count = mi->mesh->surfaces[i]->vertex_count;
			push_constant.vertex_stride = ((mi->mesh->surfaces[i]->vertex_buffer_size / mi->mesh->surfaces[i]->vertex_count) / 4) - push_constant.normal_tangent_stride;
			push_constant.skin_stride = (mi->mesh->surfaces[i]->skin_buffer_size / mi->mesh->surfaces[i]->vertex_count) / 4;
			push_constant.skin_weight_offset = (mi->mesh->surfaces[i]->format & RSE::ARRAY_FLAG_USE_8_BONE_WEIGHTS) ? 4 : 2;

			Transform2D transform = Transform2D();
			if (sk && sk->use_2d) {
				transform = mi->canvas_item_transform_2d.affine_inverse() * sk->base_transform_2d;
			}
			push_constant.skeleton_transform_x[0] = transform.columns[0][0];
			push_constant.skeleton_transform_x[1] = transform.columns[0][1];
			push_constant.skeleton_transform_y[0] = transform.columns[1][0];
			push_constant.skeleton_transform_y[1] = transform.columns[1][1];
			push_constant.skeleton_transform_offset[0] = transform.columns[2][0];
			push_constant.skeleton_transform_offset[1] = transform.columns[2][1];

			Transform2D inverse_transform = transform.affine_inverse();
			push_constant.inverse_transform_x[0] = inverse_transform.columns[0][0];
			push_constant.inverse_transform_x[1] = inverse_transform.columns[0][1];
			push_constant.inverse_transform_y[0] = inverse_transform.columns[1][0];
			push_constant.inverse_transform_y[1] = inverse_transform.columns[1][1];
			push_constant.inverse_transform_offset[0] = inverse_transform.columns[2][0];
			push_constant.inverse_transform_offset[1] = inverse_transform.columns[2][1];

			push_constant.blend_shape_count = mi->mesh->blend_shape_count;
			push_constant.normalized_blend_shapes = mi->mesh->blend_shape_mode == RSE::BLEND_SHAPE_MODE_NORMALIZED;
			push_constant.bone_offset = (use_skeleton_atlas && sk) ? sk->atlas_offset : 0;

			RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(SkeletonShader::PushConstant));

			//dispatch without barrier, so all is done at the same time
			RD::get_singleton()->compute_list_dispatch_threads(compute_list, push_constant.vertex_count, 1, 1);

			if (mi->surfaces[i].normals_uniform_set[mi->surfaces[i].current_buffer].is_valid()) {
				NormalsDispatch dispatch;
				dispatch.instance_set = mi->surfaces[i].normals_uniform_set[mi->surfaces[i].current_buffer];
				dispatch.surface_set = mi->mesh->surfaces[i]->normals_uniform_set;
				dispatch.skeleton_set = skeleton_set;
				dispatch.push_constant.vertex_count = push_constant.vertex_count;
				dispatch.push_constant.skin_stride = push_constant.skin_stride;
				dispatch.push_constant.skin_weight_offset = push_constant.skin_weight_offset;
				dispatch.push_constant.bone_offset = push_constant.bone_offset;
				dispatch.push_constant.normal_tangent_stride = push_constant.normal_tangent_stride;
				dispatch.push_constant.has_tangent = push_constant.has_tangent != 0;
				dispatch.push_constant.has_skeleton = push_constant.has_skeleton;
				dispatch.push_constant.packed_neighbors = mi->mesh->surfaces[i]->normals_packed_neighbors;
				normals_dispatches.push_back(dispatch);
			}
		}

		mi->dirty = false;
		if (sk) {
			mi->skeleton_version = sk->version;
		}
		dirty_mesh_instance_arrays.remove(&mi->array_update_list);
	}

	if (!normals_dispatches.is_empty()) {
		RD::get_singleton()->compute_list_add_barrier(compute_list);
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, skeleton_normals_shader.pipeline);
		for (const NormalsDispatch &dispatch : normals_dispatches) {
			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, dispatch.instance_set, SkeletonShader::UNIFORM_SET_INSTANCE);
			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, dispatch.surface_set, SkeletonShader::UNIFORM_SET_SURFACE);
			RD::get_singleton()->compute_list_bind_uniform_set(compute_list, dispatch.skeleton_set, SkeletonShader::UNIFORM_SET_SKELETON);
			RD::get_singleton()->compute_list_set_push_constant(compute_list, &dispatch.push_constant, sizeof(SkeletonNormalsShader::PushConstant));
			RD::get_singleton()->compute_list_dispatch_threads(compute_list, dispatch.push_constant.vertex_count, 1, 1);
		}
	}

	RD::get_singleton()->compute_list_end();
	RENDER_TIMESTAMP("Skin Mesh Instances Done");
}

RD::VertexFormatID MeshStorage::_mesh_surface_generate_vertex_format(uint64_t p_surface_format, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated, uint32_t &r_position_stride) {
	Vector<RD::VertexAttribute> attributes;
	uint32_t normal_tangent_stride = 0;
	uint32_t attribute_stride = 0;
	uint32_t skin_stride = 0;

	r_position_stride = 0;

	for (int i = 0; i < RSE::ARRAY_INDEX; i++) {
		RD::VertexAttribute vd;
		vd.location = i;

		if (!(p_surface_format & (1ULL << i))) {
			vd.stride = 0;
			switch (i) {
				case RSE::ARRAY_VERTEX:
				case RSE::ARRAY_NORMAL:
					vd.format = RD::DATA_FORMAT_R32G32B32_SFLOAT;
					break;
				case RSE::ARRAY_TEX_UV:
				case RSE::ARRAY_TEX_UV2:
					vd.format = RD::DATA_FORMAT_R32G32_SFLOAT;
					break;
				case RSE::ARRAY_BONES:
					vd.format = RD::DATA_FORMAT_R32G32B32A32_UINT;
					break;
				case RSE::ARRAY_TANGENT:
				case RSE::ARRAY_COLOR:
				case RSE::ARRAY_CUSTOM0:
				case RSE::ARRAY_CUSTOM1:
				case RSE::ARRAY_CUSTOM2:
				case RSE::ARRAY_CUSTOM3:
				case RSE::ARRAY_WEIGHTS:
					vd.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
					break;
				default:
					DEV_ASSERT(false && "Unknown vertex format element.");
					break;
			}
		} else {
			// Mark that it needs a stride set (default uses 0).
			vd.stride = 1;

			switch (i) {
				case RSE::ARRAY_VERTEX: {
					vd.offset = r_position_stride;

					if (p_surface_format & RSE::ARRAY_FLAG_USE_2D_VERTICES) {
						vd.format = RD::DATA_FORMAT_R32G32_SFLOAT;
						r_position_stride = sizeof(float) * 2;
					} else {
						if (!p_instanced_surface && (p_surface_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) {
							vd.format = RD::DATA_FORMAT_R16G16B16A16_UNORM;
							r_position_stride = sizeof(uint16_t) * 4;
						} else {
							vd.format = RD::DATA_FORMAT_R32G32B32_SFLOAT;
							r_position_stride = sizeof(float) * 3;
						}
					}

				} break;
				case RSE::ARRAY_NORMAL: {
					vd.offset = 0;

					if (!p_instanced_surface && (p_surface_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES)) {
						vd.format = RD::DATA_FORMAT_R16G16_UNORM;
						normal_tangent_stride += sizeof(uint16_t) * 2;
					} else {
						vd.format = RD::DATA_FORMAT_R16G16B16A16_UNORM;
						// A small trick here: if we are uncompressed and we have normals, but no tangents. We need
						// the shader to think there are 4 components to "axis_tangent_attrib". So we give a size of 4,
						// but a stride based on only having 2 elements.
						if (!(p_surface_format & RSE::ARRAY_FORMAT_TANGENT)) {
							normal_tangent_stride += sizeof(uint16_t) * 2;
						} else {
							normal_tangent_stride += sizeof(uint16_t) * 4;
						}
					}
				} break;
				case RSE::ARRAY_TANGENT: {
					vd.stride = 0;
					vd.format = RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
				} break;
				case RSE::ARRAY_COLOR: {
					vd.offset = attribute_stride;

					vd.format = RD::DATA_FORMAT_R8G8B8A8_UNORM;
					attribute_stride += sizeof(int8_t) * 4;
				} break;
				case RSE::ARRAY_TEX_UV: {
					vd.offset = attribute_stride;
					if (p_surface_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
						vd.format = RD::DATA_FORMAT_R16G16_UNORM;
						attribute_stride += sizeof(uint16_t) * 2;
					} else {
						vd.format = RD::DATA_FORMAT_R32G32_SFLOAT;
						attribute_stride += sizeof(float) * 2;
					}

				} break;
				case RSE::ARRAY_TEX_UV2: {
					vd.offset = attribute_stride;
					if (p_surface_format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
						vd.format = RD::DATA_FORMAT_R16G16_UNORM;
						attribute_stride += sizeof(uint16_t) * 2;
					} else {
						vd.format = RD::DATA_FORMAT_R32G32_SFLOAT;
						attribute_stride += sizeof(float) * 2;
					}
				} break;
				case RSE::ARRAY_CUSTOM0:
				case RSE::ARRAY_CUSTOM1:
				case RSE::ARRAY_CUSTOM2:
				case RSE::ARRAY_CUSTOM3: {
					vd.offset = attribute_stride;

					int idx = i - RSE::ARRAY_CUSTOM0;
					const uint32_t fmt_shift[RSE::ARRAY_CUSTOM_COUNT] = { RSE::ARRAY_FORMAT_CUSTOM0_SHIFT, RSE::ARRAY_FORMAT_CUSTOM1_SHIFT, RSE::ARRAY_FORMAT_CUSTOM2_SHIFT, RSE::ARRAY_FORMAT_CUSTOM3_SHIFT };
					uint32_t fmt = (p_surface_format >> fmt_shift[idx]) & RSE::ARRAY_FORMAT_CUSTOM_MASK;
					const uint32_t fmtsize[RSE::ARRAY_CUSTOM_MAX] = { 4, 4, 4, 8, 4, 8, 12, 16 };
					const RD::DataFormat fmtrd[RSE::ARRAY_CUSTOM_MAX] = { RD::DATA_FORMAT_R8G8B8A8_UNORM, RD::DATA_FORMAT_R8G8B8A8_SNORM, RD::DATA_FORMAT_R16G16_SFLOAT, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, RD::DATA_FORMAT_R32_SFLOAT, RD::DATA_FORMAT_R32G32_SFLOAT, RD::DATA_FORMAT_R32G32B32_SFLOAT, RD::DATA_FORMAT_R32G32B32A32_SFLOAT };
					vd.format = fmtrd[fmt];
					attribute_stride += fmtsize[fmt];
				} break;
				case RSE::ARRAY_BONES: {
					vd.offset = skin_stride;

					vd.format = RD::DATA_FORMAT_R16G16B16A16_UINT;
					skin_stride += sizeof(int16_t) * 4;
				} break;
				case RSE::ARRAY_WEIGHTS: {
					vd.offset = skin_stride;

					vd.format = RD::DATA_FORMAT_R16G16B16A16_UNORM;
					skin_stride += sizeof(int16_t) * 4;
				} break;
			}

			if (p_point_size_emulated) {
				vd.frequency = RD::VERTEX_FREQUENCY_INSTANCE;
			}
		}

		if (!(p_input_mask & (1ULL << i))) {
			continue; // Shader does not need this, skip it (but computing stride was important anyway)
		}

		attributes.push_back(vd);

		if (p_input_motion_vectors) {
			// Since the previous vertex, normal and tangent can't be part of the vertex format but they are required when
			// motion vectors are enabled, we opt to push a copy of the vertex attribute with a different location.
			switch (i) {
				case RSE::ARRAY_VERTEX: {
					vd.location = ATTRIBUTE_LOCATION_PREV_VERTEX;
				} break;
				case RSE::ARRAY_NORMAL: {
					vd.location = ATTRIBUTE_LOCATION_PREV_NORMAL;
				} break;
				case RSE::ARRAY_TANGENT: {
					vd.location = ATTRIBUTE_LOCATION_PREV_TANGENT;
				} break;
			}

			if (int(vd.location) != i) {
				attributes.push_back(vd);
			}
		}
	}

	// Update final stride.
	for (int i = 0; i < attributes.size(); i++) {
		if (attributes[i].stride == 0) {
			// Default location.
			continue;
		}

		int loc = attributes[i].location;
		if (loc == RSE::ARRAY_VERTEX || loc == ATTRIBUTE_LOCATION_PREV_VERTEX) {
			attributes.write[i].stride = r_position_stride;
		} else if ((loc < RSE::ARRAY_COLOR) || ((loc >= ATTRIBUTE_LOCATION_PREV_NORMAL) && (loc <= ATTRIBUTE_LOCATION_PREV_TANGENT))) {
			attributes.write[i].stride = normal_tangent_stride;
		} else if (loc < RSE::ARRAY_BONES) {
			attributes.write[i].stride = attribute_stride;
		} else {
			attributes.write[i].stride = skin_stride;
		}
	}

	return RD::get_singleton()->vertex_format_create(attributes);
}

void MeshStorage::_mesh_surface_generate_version_for_input_mask(Mesh::Surface::Version &v, Mesh::Surface *s, uint64_t p_input_mask, bool p_input_motion_vectors, bool p_point_size_emulated, MeshInstance::Surface *mis, uint32_t p_current_buffer, uint32_t p_previous_buffer) {
	_mesh_surface_ensure_buffers(s);
	const RID vertex_buffer = mis != nullptr ? mis->vertex_buffer[p_current_buffer] : s->vertex_buffer;
	const RID vertex_buffer_previous = mis != nullptr ? mis->vertex_buffer[p_previous_buffer] : RID();
	v.vertex_array = _mesh_vertex_array_create(s->format, vertex_buffer, vertex_buffer_previous, s->attribute_buffer, s->skin_buffer, s->vertex_count, p_input_mask, mis != nullptr, p_input_motion_vectors, p_point_size_emulated, v.vertex_format);
	v.input_mask = p_input_mask;
	v.current_buffer = p_current_buffer;
	v.previous_buffer = p_previous_buffer;
	v.input_motion_vectors = p_input_motion_vectors;
	v.point_size_emulated = p_point_size_emulated;
}

// A null p_vertex_buffer_previous means the motion vector inputs read the current vertices.
RID MeshStorage::_mesh_vertex_array_create(uint64_t p_format, RID p_vertex_buffer, RID p_vertex_buffer_previous, RID p_attribute_buffer, RID p_skin_buffer, uint32_t p_vertex_count, uint64_t p_input_mask, bool p_instanced_surface, bool p_input_motion_vectors, bool p_point_size_emulated, RD::VertexFormatID &r_vertex_format) {
	uint32_t position_stride = 0;
	r_vertex_format = _mesh_surface_generate_vertex_format(p_format, p_input_mask, p_instanced_surface, p_input_motion_vectors, p_point_size_emulated, position_stride);

	Vector<RID> buffers;
	Vector<uint64_t> offsets;
	RID buffer;
	uint64_t offset = 0;
	for (int i = 0; i < RSE::ARRAY_INDEX; i++) {
		offset = 0;

		if (!(p_format & (1ULL << i))) {
			// Not supplied by surface, use default buffers.
			buffer = mesh_default_rd_buffers[i];
		} else {
			// Supplied by surface, use buffer.
			switch (i) {
				case RSE::ARRAY_VERTEX:
				case RSE::ARRAY_NORMAL:
					offset = i == RSE::ARRAY_NORMAL ? (uint64_t)position_stride * p_vertex_count : 0;
					buffer = p_vertex_buffer;
					break;
				case RSE::ARRAY_TANGENT:
					buffer = mesh_default_rd_buffers[i];
					break;
				case RSE::ARRAY_COLOR:
				case RSE::ARRAY_TEX_UV:
				case RSE::ARRAY_TEX_UV2:
				case RSE::ARRAY_CUSTOM0:
				case RSE::ARRAY_CUSTOM1:
				case RSE::ARRAY_CUSTOM2:
				case RSE::ARRAY_CUSTOM3:
					buffer = p_attribute_buffer;
					break;
				case RSE::ARRAY_BONES:
				case RSE::ARRAY_WEIGHTS:
					buffer = p_skin_buffer;
					break;
			}
		}

		if (!(p_input_mask & (1ULL << i))) {
			continue; // Shader does not need this, skip it (but computing stride was important anyway)
		}

		buffers.push_back(buffer);
		offsets.push_back(offset);

		if (p_input_motion_vectors) {
			// Push the buffer for motion vector inputs.
			if (i == RSE::ARRAY_VERTEX || i == RSE::ARRAY_NORMAL || i == RSE::ARRAY_TANGENT) {
				if (p_vertex_buffer_previous.is_valid() && buffer != mesh_default_rd_buffers[i]) {
					buffers.push_back(p_vertex_buffer_previous);
				} else {
					buffers.push_back(buffer);
				}

				offsets.push_back(offset);
			}
		}
	}

	return RD::get_singleton()->vertex_array_create(p_point_size_emulated ? 0 : p_vertex_count, r_vertex_format, buffers, offsets);
}

////////////////// MULTIMESH

RID MeshStorage::_multimesh_allocate() {
	return multimesh_owner.allocate_rid();
}
void MeshStorage::_multimesh_initialize(RID p_rid) {
	multimesh_owner.initialize_rid(p_rid, MultiMesh());
}

void MeshStorage::_multimesh_free(RID p_rid) {
	// Remove from interpolator.
	_interpolation_data.notify_free_multimesh(p_rid);
	_update_dirty_multimeshes();
	multimesh_allocate_data(p_rid, 0, RSE::MULTIMESH_TRANSFORM_2D);
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_rid);
	multimesh->dependency.deleted_notify(p_rid);
	multimesh_owner.free(p_rid);
}

void MeshStorage::_multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors, bool p_use_custom_data, bool p_use_indirect) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);

	if (multimesh->instances == p_instances && multimesh->xform_format == p_transform_format && multimesh->uses_colors == p_use_colors && multimesh->uses_custom_data == p_use_custom_data && multimesh->indirect == p_use_indirect) {
		return;
	}

	if (multimesh->buffer.is_valid()) {
		RD::get_singleton()->free_rid(multimesh->buffer);
		multimesh->buffer = RID();
		multimesh->uniform_set_2d = RID(); //cleared by dependency
		multimesh->uniform_set_3d = RID(); //cleared by dependency
	}

	if (multimesh->command_buffer.is_valid()) {
		RD::get_singleton()->free_rid(multimesh->command_buffer);
		multimesh->command_buffer = RID();
	}

	if (multimesh->data_cache_dirty_regions) {
		memdelete_arr(multimesh->data_cache_dirty_regions);
		multimesh->data_cache_dirty_regions = nullptr;
		multimesh->data_cache_dirty_region_count = 0;
	}

	if (multimesh->previous_data_cache_dirty_regions) {
		memdelete_arr(multimesh->previous_data_cache_dirty_regions);
		multimesh->previous_data_cache_dirty_regions = nullptr;
		multimesh->previous_data_cache_dirty_region_count = 0;
	}

	multimesh->instances = p_instances;
	multimesh->xform_format = p_transform_format;
	multimesh->uses_colors = p_use_colors;
	multimesh->color_offset_cache = p_transform_format == RSE::MULTIMESH_TRANSFORM_2D ? 8 : 12;
	multimesh->uses_custom_data = p_use_custom_data;
	multimesh->custom_data_offset_cache = multimesh->color_offset_cache + (p_use_colors ? 4 : 0);
	multimesh->stride_cache = multimesh->custom_data_offset_cache + (p_use_custom_data ? 4 : 0);
	multimesh->buffer_set = false;

	multimesh->indirect = p_use_indirect;

	if (p_use_indirect && multimesh->mesh.is_valid()) {
		_multimesh_create_indirect_command_buffer(multimesh);
	}

	//print_line("allocate, elements: " + itos(p_instances) + " 2D: " + itos(p_transform_format == RSE::MULTIMESH_TRANSFORM_2D) + " colors " + itos(multimesh->uses_colors) + " data " + itos(multimesh->uses_custom_data) + " stride " + itos(multimesh->stride_cache) + " total size " + itos(multimesh->stride_cache * multimesh->instances));
	multimesh->data_cache = Vector<float>();
	multimesh->set_buffer_copy = Vector<float>();
	multimesh->aabb = AABB();
	multimesh->aabb_dirty = false;
	multimesh->visible_instances = MIN(multimesh->visible_instances, multimesh->instances);
	multimesh->motion_vectors_current_offset = 0;
	multimesh->motion_vectors_previous_offset = 0;
	multimesh->motion_vectors_last_change = -1;
	multimesh->motion_vectors_enabled = false;

	if (multimesh->instances) {
		uint32_t buffer_size = multimesh->instances * multimesh->stride_cache * sizeof(float);
		LocalVector<uint8_t> zeros;
		zeros.resize_initialized(buffer_size);
		multimesh->buffer = RD::get_singleton()->storage_buffer_create(buffer_size, zeros.span());
	}

	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

void MeshStorage::_multimesh_enable_motion_vectors(MultiMesh *multimesh) {
	if (multimesh->motion_vectors_enabled) {
		return;
	}

	multimesh->motion_vectors_enabled = true;

	multimesh->motion_vectors_current_offset = 0;
	multimesh->motion_vectors_previous_offset = 0;
	multimesh->motion_vectors_last_change = -1;

	if (!multimesh->data_cache.is_empty()) {
		multimesh->data_cache.append_array(multimesh->data_cache);
	}

	uint32_t buffer_size = multimesh->instances * multimesh->stride_cache * sizeof(float);
	uint32_t new_buffer_size = buffer_size * 2;
	RID new_buffer = RD::get_singleton()->storage_buffer_create(new_buffer_size);

	if (multimesh->buffer_set && multimesh->data_cache.is_empty()) {
		// If the buffer was set but there's no data cached in the CPU, we copy the buffer directly on the GPU.
		RD::get_singleton()->buffer_copy(multimesh->buffer, new_buffer, 0, 0, buffer_size);
		RD::get_singleton()->buffer_copy(multimesh->buffer, new_buffer, 0, buffer_size, buffer_size);
	} else if (!multimesh->data_cache.is_empty()) {
		// Simply upload the data cached in the CPU, which should already be doubled in size.
		ERR_FAIL_COND(multimesh->data_cache.size() * sizeof(float) != size_t(new_buffer_size));
		RD::get_singleton()->buffer_update(new_buffer, 0, new_buffer_size, multimesh->data_cache.ptr());
	}

	if (multimesh->buffer.is_valid()) {
		RD::get_singleton()->free_rid(multimesh->buffer);
	}

	multimesh->buffer = new_buffer;
	multimesh->uniform_set_3d = RID(); // Cleared by dependency.

	// Invalidate any references to the buffer that was released and the uniform set that was pointing to it.
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH);
}

void MeshStorage::_multimesh_get_motion_vectors_offsets(RID p_multimesh, uint32_t &r_current_offset, uint32_t &r_prev_offset) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	r_current_offset = multimesh->motion_vectors_current_offset;
	if (!_multimesh_uses_motion_vectors(multimesh)) {
		multimesh->motion_vectors_previous_offset = multimesh->motion_vectors_current_offset;
	}
	r_prev_offset = multimesh->motion_vectors_previous_offset;
}

uint32_t MeshStorage::_multimesh_get_stride(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0);
	return multimesh->stride_cache;
}

bool MeshStorage::_multimesh_uses_motion_vectors_offsets(RID p_multimesh) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, false);
	return _multimesh_uses_motion_vectors(multimesh);
}

int MeshStorage::_multimesh_get_instance_count(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0);
	return multimesh->instances;
}

void MeshStorage::_multimesh_set_mesh(RID p_multimesh, RID p_mesh) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	if (multimesh->mesh == p_mesh) {
		return;
	}
	multimesh->mesh = p_mesh;

	if (multimesh->indirect) {
		ERR_FAIL_COND(p_mesh.is_null());
		if (multimesh->command_buffer.is_valid()) {
			RD::get_singleton()->free_rid(multimesh->command_buffer);
			multimesh->command_buffer = RID();
		}
		_multimesh_create_indirect_command_buffer(multimesh);
	}

	if (multimesh->instances == 0) {
		return;
	}

	if (multimesh->data_cache.size()) {
		//we have a data cache, just mark it dirt
		_multimesh_mark_all_dirty(multimesh, false, true);
	} else if (multimesh->instances) {
		//need to re-create AABB unfortunately, calling this has a penalty
		if (multimesh->buffer_set && !multimesh->set_buffer_copy.is_empty()) {
			_multimesh_re_create_aabb(multimesh, multimesh->set_buffer_copy.ptr(), multimesh->instances);
		} else if (multimesh->buffer_set) {
			Vector<uint8_t> buffer = RD::get_singleton()->buffer_get_data(multimesh->buffer);
			// Empty on the web until the asynchronous readback has arrived (work task 81): keep the current AABB then.
			if ((uint64_t)buffer.size() >= (uint64_t)(multimesh->motion_vectors_current_offset + multimesh->instances) * multimesh->stride_cache * sizeof(float)) {
				const uint8_t *r = buffer.ptr() + multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float);
				const float *data = reinterpret_cast<const float *>(r);
				_multimesh_re_create_aabb(multimesh, data, multimesh->instances);
			}
		}
	}

	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MESH);
}

#define MULTIMESH_DIRTY_REGION_SIZE 512

void MeshStorage::_multimesh_make_local(MultiMesh *multimesh) const {
	if (multimesh->data_cache.size() > 0) {
		return; //already local
	}

	// this means that the user wants to load/save individual elements,
	// for this, the data must reside on CPU, so just copy it there.
	uint32_t buffer_size = multimesh->instances * multimesh->stride_cache;
	if (multimesh->motion_vectors_enabled) {
		buffer_size *= 2;
	}
	multimesh->data_cache.resize(buffer_size);
	{
		float *w = multimesh->data_cache.ptrw();

		if (multimesh->buffer_set && !multimesh->set_buffer_copy.is_empty()) {
			// The data multimesh_set_buffer() uploaded, for both halves when motion vectors are on (as if nothing moved).
			const size_t size = multimesh->set_buffer_copy.size() * sizeof(float);
			memset(w, 0, buffer_size * sizeof(float));
			memcpy(w + multimesh->motion_vectors_current_offset * multimesh->stride_cache, multimesh->set_buffer_copy.ptr(), size);
			if (multimesh->motion_vectors_enabled) {
				memcpy(w + multimesh->motion_vectors_previous_offset * multimesh->stride_cache, multimesh->set_buffer_copy.ptr(), size);
			}
			multimesh->set_buffer_copy = Vector<float>(); // The cache holds it from now on.
		} else if (multimesh->buffer_set) {
			Vector<uint8_t> buffer = RD::get_singleton()->buffer_get_data(multimesh->buffer);
			{
				const uint8_t *r = buffer.ptr();
				// Empty on the web until the asynchronous readback has arrived (work task 81). The cache then starts as
				// zeros, as it did when that read returned zeros, instead of uninitialized memory.
				const uint64_t copy_size = MIN((uint64_t)buffer.size(), (uint64_t)buffer_size * sizeof(float));
				memcpy(w, r, copy_size);
				if (copy_size < (uint64_t)buffer_size * sizeof(float)) {
					memset((uint8_t *)w + copy_size, 0, buffer_size * sizeof(float) - copy_size);
				}
			}
		} else {
			memset(w, 0, buffer_size * sizeof(float));
		}
	}
	uint32_t data_cache_dirty_region_count = Math::division_round_up(multimesh->instances, MULTIMESH_DIRTY_REGION_SIZE);
	multimesh->data_cache_dirty_regions = memnew_arr(bool, data_cache_dirty_region_count);
	memset(multimesh->data_cache_dirty_regions, 0, data_cache_dirty_region_count * sizeof(bool));
	multimesh->data_cache_dirty_region_count = 0;

	multimesh->previous_data_cache_dirty_regions = memnew_arr(bool, data_cache_dirty_region_count);
	memset(multimesh->previous_data_cache_dirty_regions, 0, data_cache_dirty_region_count * sizeof(bool));
	multimesh->previous_data_cache_dirty_region_count = 0;
}

void MeshStorage::_multimesh_update_motion_vectors_data_cache(MultiMesh *multimesh) {
	ERR_FAIL_COND(multimesh->data_cache.is_empty());

	if (!multimesh->motion_vectors_enabled) {
		return;
	}

	uint32_t frame = RSG::rasterizer->get_frame_number();
	if (multimesh->motion_vectors_last_change != frame) {
		multimesh->motion_vectors_previous_offset = multimesh->motion_vectors_current_offset;
		multimesh->motion_vectors_current_offset = multimesh->instances - multimesh->motion_vectors_current_offset;
		multimesh->motion_vectors_last_change = frame;

		if (multimesh->previous_data_cache_dirty_region_count > 0) {
			uint8_t *data = (uint8_t *)multimesh->data_cache.ptrw();
			uint32_t current_ofs = multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float);
			uint32_t previous_ofs = multimesh->motion_vectors_previous_offset * multimesh->stride_cache * sizeof(float);
			uint32_t visible_instances = multimesh->visible_instances >= 0 ? multimesh->visible_instances : multimesh->instances;
			uint32_t visible_region_count = visible_instances == 0 ? 0 : Math::division_round_up(visible_instances, (uint32_t)MULTIMESH_DIRTY_REGION_SIZE);
			uint32_t region_size = multimesh->stride_cache * MULTIMESH_DIRTY_REGION_SIZE * sizeof(float);
			uint32_t size = multimesh->stride_cache * (uint32_t)multimesh->instances * (uint32_t)sizeof(float);
			for (uint32_t i = 0; i < visible_region_count; i++) {
				if (multimesh->previous_data_cache_dirty_regions[i]) {
					uint32_t offset = i * region_size;
					memcpy(data + current_ofs + offset, data + previous_ofs + offset, MIN(region_size, size - offset));
				}
			}
		}
	}
}

bool MeshStorage::_multimesh_uses_motion_vectors(MultiMesh *multimesh) {
	return (RSG::rasterizer->get_frame_number() - multimesh->motion_vectors_last_change) < 2;
}

void MeshStorage::_multimesh_mark_dirty(MultiMesh *multimesh, int p_index, bool p_aabb) {
	uint32_t region_index = p_index / MULTIMESH_DIRTY_REGION_SIZE;
#ifdef DEBUG_ENABLED
	uint32_t data_cache_dirty_region_count = Math::division_round_up(multimesh->instances, MULTIMESH_DIRTY_REGION_SIZE);
	ERR_FAIL_UNSIGNED_INDEX(region_index, data_cache_dirty_region_count); //bug
#endif
	if (!multimesh->data_cache_dirty_regions[region_index]) {
		multimesh->data_cache_dirty_regions[region_index] = true;
		multimesh->data_cache_dirty_region_count++;
	}

	if (p_aabb) {
		multimesh->aabb_dirty = true;
	}

	if (!multimesh->dirty) {
		multimesh->dirty_list = multimesh_dirty_list;
		multimesh_dirty_list = multimesh;
		multimesh->dirty = true;
	}
}

void MeshStorage::_multimesh_mark_all_dirty(MultiMesh *multimesh, bool p_data, bool p_aabb) {
	if (p_data) {
		uint32_t data_cache_dirty_region_count = Math::division_round_up(multimesh->instances, MULTIMESH_DIRTY_REGION_SIZE);

		for (uint32_t i = 0; i < data_cache_dirty_region_count; i++) {
			if (!multimesh->data_cache_dirty_regions[i]) {
				multimesh->data_cache_dirty_regions[i] = true;
				multimesh->data_cache_dirty_region_count++;
			}
		}
	}

	if (p_aabb) {
		multimesh->aabb_dirty = true;
	}

	if (!multimesh->dirty) {
		multimesh->dirty_list = multimesh_dirty_list;
		multimesh_dirty_list = multimesh;
		multimesh->dirty = true;
	}
}

void MeshStorage::_multimesh_re_create_aabb(MultiMesh *multimesh, const float *p_data, int p_instances) {
	ERR_FAIL_COND(multimesh->mesh.is_null());
	if (multimesh->custom_aabb != AABB()) {
		return;
	}
	AABB aabb;
	AABB mesh_aabb = mesh_get_aabb(multimesh->mesh);
	for (int i = 0; i < p_instances; i++) {
		const float *data = p_data + multimesh->stride_cache * i;
		Transform3D t;

		if (multimesh->xform_format == RSE::MULTIMESH_TRANSFORM_3D) {
			t.basis.rows[0][0] = data[0];
			t.basis.rows[0][1] = data[1];
			t.basis.rows[0][2] = data[2];
			t.origin.x = data[3];
			t.basis.rows[1][0] = data[4];
			t.basis.rows[1][1] = data[5];
			t.basis.rows[1][2] = data[6];
			t.origin.y = data[7];
			t.basis.rows[2][0] = data[8];
			t.basis.rows[2][1] = data[9];
			t.basis.rows[2][2] = data[10];
			t.origin.z = data[11];

		} else {
			t.basis.rows[0][0] = data[0];
			t.basis.rows[0][1] = data[1];
			t.origin.x = data[3];

			t.basis.rows[1][0] = data[4];
			t.basis.rows[1][1] = data[5];
			t.origin.y = data[7];
		}

		if (i == 0) {
			aabb = t.xform(mesh_aabb);
		} else {
			aabb.merge_with(t.xform(mesh_aabb));
		}
	}

	multimesh->aabb = aabb;
}

void MeshStorage::_multimesh_create_indirect_command_buffer(MultiMesh *multimesh) {
	ERR_FAIL_COND(!multimesh->indirect);
	ERR_FAIL_COND(multimesh->command_buffer.is_valid());
	Mesh *mesh = mesh_owner.get_or_null(multimesh->mesh);
	ERR_FAIL_NULL(mesh);
	if (mesh->surface_count == 0) {
		return;
	}
	Vector<uint8_t> new_vector;
	new_vector.resize_initialized(sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE * mesh->surface_count);

	for (uint32_t i = 0; i < mesh->surface_count; i++) {
		uint32_t count = mesh_surface_get_vertices_drawn_count(mesh->surfaces[i]);
		new_vector.set(i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE, static_cast<uint8_t>(count));
		new_vector.set(i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE + 1, static_cast<uint8_t>(count >> 8));
		new_vector.set(i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE + 2, static_cast<uint8_t>(count >> 16));
		new_vector.set(i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE + 3, static_cast<uint8_t>(count >> 24));
	}

	RID new_buffer = RD::get_singleton()->storage_buffer_create(sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE * mesh->surface_count, new_vector, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
	multimesh->command_buffer = new_buffer;
}

void MeshStorage::_multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_INDEX(p_index, multimesh->instances);
	ERR_FAIL_COND(multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_3D);

	_multimesh_make_local(multimesh);

	bool uses_motion_vectors = (RSG::viewport->get_num_viewports_with_motion_vectors() > 0) || (RendererCompositorStorage::get_singleton()->get_num_compositor_effects_with_motion_vectors() > 0);
	if (uses_motion_vectors) {
		_multimesh_enable_motion_vectors(multimesh);
	}

	_multimesh_update_motion_vectors_data_cache(multimesh);

	{
		float *w = multimesh->data_cache.ptrw();

		float *dataptr = w + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache;

		dataptr[0] = p_transform.basis.rows[0][0];
		dataptr[1] = p_transform.basis.rows[0][1];
		dataptr[2] = p_transform.basis.rows[0][2];
		dataptr[3] = p_transform.origin.x;
		dataptr[4] = p_transform.basis.rows[1][0];
		dataptr[5] = p_transform.basis.rows[1][1];
		dataptr[6] = p_transform.basis.rows[1][2];
		dataptr[7] = p_transform.origin.y;
		dataptr[8] = p_transform.basis.rows[2][0];
		dataptr[9] = p_transform.basis.rows[2][1];
		dataptr[10] = p_transform.basis.rows[2][2];
		dataptr[11] = p_transform.origin.z;
	}

	_multimesh_mark_dirty(multimesh, p_index, true);
}

void MeshStorage::_multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_INDEX(p_index, multimesh->instances);
	ERR_FAIL_COND(multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_2D);

	_multimesh_make_local(multimesh);
	_multimesh_update_motion_vectors_data_cache(multimesh);

	{
		float *w = multimesh->data_cache.ptrw();

		float *dataptr = w + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache;

		dataptr[0] = p_transform.columns[0][0];
		dataptr[1] = p_transform.columns[1][0];
		dataptr[2] = 0;
		dataptr[3] = p_transform.columns[2][0];
		dataptr[4] = p_transform.columns[0][1];
		dataptr[5] = p_transform.columns[1][1];
		dataptr[6] = 0;
		dataptr[7] = p_transform.columns[2][1];
	}

	_multimesh_mark_dirty(multimesh, p_index, true);
}

void MeshStorage::_multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_INDEX(p_index, multimesh->instances);
	ERR_FAIL_COND(!multimesh->uses_colors);

	_multimesh_make_local(multimesh);
	_multimesh_update_motion_vectors_data_cache(multimesh);

	{
		float *w = multimesh->data_cache.ptrw();

		float *dataptr = w + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache + multimesh->color_offset_cache;

		dataptr[0] = p_color.r;
		dataptr[1] = p_color.g;
		dataptr[2] = p_color.b;
		dataptr[3] = p_color.a;
	}

	_multimesh_mark_dirty(multimesh, p_index, false);
}

void MeshStorage::_multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_INDEX(p_index, multimesh->instances);
	ERR_FAIL_COND(!multimesh->uses_custom_data);

	_multimesh_make_local(multimesh);
	_multimesh_update_motion_vectors_data_cache(multimesh);

	{
		float *w = multimesh->data_cache.ptrw();

		float *dataptr = w + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache + multimesh->custom_data_offset_cache;

		dataptr[0] = p_color.r;
		dataptr[1] = p_color.g;
		dataptr[2] = p_color.b;
		dataptr[3] = p_color.a;
	}

	_multimesh_mark_dirty(multimesh, p_index, false);
}

RID MeshStorage::_multimesh_get_mesh(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, RID());

	return multimesh->mesh;
}

Dependency *MeshStorage::multimesh_get_dependency(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, nullptr);

	return &multimesh->dependency;
}

Transform3D MeshStorage::_multimesh_instance_get_transform(RID p_multimesh, int p_index) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Transform3D());
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, Transform3D());
	ERR_FAIL_COND_V(multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_3D, Transform3D());

	_multimesh_make_local(multimesh);

	Transform3D t;
	{
		const float *r = multimesh->data_cache.ptr();

		const float *dataptr = r + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache;

		t.basis.rows[0][0] = dataptr[0];
		t.basis.rows[0][1] = dataptr[1];
		t.basis.rows[0][2] = dataptr[2];
		t.origin.x = dataptr[3];
		t.basis.rows[1][0] = dataptr[4];
		t.basis.rows[1][1] = dataptr[5];
		t.basis.rows[1][2] = dataptr[6];
		t.origin.y = dataptr[7];
		t.basis.rows[2][0] = dataptr[8];
		t.basis.rows[2][1] = dataptr[9];
		t.basis.rows[2][2] = dataptr[10];
		t.origin.z = dataptr[11];
	}

	return t;
}

Transform2D MeshStorage::_multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Transform2D());
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, Transform2D());
	ERR_FAIL_COND_V(multimesh->xform_format != RSE::MULTIMESH_TRANSFORM_2D, Transform2D());

	_multimesh_make_local(multimesh);

	Transform2D t;
	{
		const float *r = multimesh->data_cache.ptr();

		const float *dataptr = r + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache;

		t.columns[0][0] = dataptr[0];
		t.columns[1][0] = dataptr[1];
		t.columns[2][0] = dataptr[3];
		t.columns[0][1] = dataptr[4];
		t.columns[1][1] = dataptr[5];
		t.columns[2][1] = dataptr[7];
	}

	return t;
}

Color MeshStorage::_multimesh_instance_get_color(RID p_multimesh, int p_index) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Color());
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, Color());
	ERR_FAIL_COND_V(!multimesh->uses_colors, Color());

	_multimesh_make_local(multimesh);

	Color c;
	{
		const float *r = multimesh->data_cache.ptr();

		const float *dataptr = r + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache + multimesh->color_offset_cache;

		c.r = dataptr[0];
		c.g = dataptr[1];
		c.b = dataptr[2];
		c.a = dataptr[3];
	}

	return c;
}

Color MeshStorage::_multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Color());
	ERR_FAIL_INDEX_V(p_index, multimesh->instances, Color());
	ERR_FAIL_COND_V(!multimesh->uses_custom_data, Color());

	_multimesh_make_local(multimesh);

	Color c;
	{
		const float *r = multimesh->data_cache.ptr();

		const float *dataptr = r + (multimesh->motion_vectors_current_offset + p_index) * multimesh->stride_cache + multimesh->custom_data_offset_cache;

		c.r = dataptr[0];
		c.g = dataptr[1];
		c.b = dataptr[2];
		c.a = dataptr[3];
	}

	return c;
}

void MeshStorage::_multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_COND(p_buffer.size() != (multimesh->instances * (int)multimesh->stride_cache));

	bool used_motion_vectors = multimesh->motion_vectors_enabled;
	bool uses_motion_vectors = (RSG::viewport->get_num_viewports_with_motion_vectors() > 0) || (RendererCompositorStorage::get_singleton()->get_num_compositor_effects_with_motion_vectors() > 0);
	if (uses_motion_vectors) {
		_multimesh_enable_motion_vectors(multimesh);
	}

	if (multimesh->motion_vectors_enabled) {
		uint32_t frame = RSG::rasterizer->get_frame_number();

		if (multimesh->motion_vectors_last_change != frame) {
			multimesh->motion_vectors_previous_offset = multimesh->motion_vectors_current_offset;
			multimesh->motion_vectors_current_offset = multimesh->instances - multimesh->motion_vectors_current_offset;
			multimesh->motion_vectors_last_change = frame;
		}
	}

	{
		const float *r = p_buffer.ptr();
		RD::get_singleton()->buffer_update(multimesh->buffer, multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float), p_buffer.size() * sizeof(float), r);
		if (multimesh->motion_vectors_enabled && !used_motion_vectors) {
			// Motion vectors were just enabled, and the other half of the buffer will be empty.
			// Need to ensure that both halves are filled for correct operation.
			RD::get_singleton()->buffer_update(multimesh->buffer, multimesh->motion_vectors_previous_offset * multimesh->stride_cache * sizeof(float), p_buffer.size() * sizeof(float), r);
		}
		multimesh->buffer_set = true;
	}

	if (multimesh->data_cache.size()) {
		float *cache_data = multimesh->data_cache.ptrw();
		memcpy(cache_data + (multimesh->motion_vectors_current_offset * multimesh->stride_cache), p_buffer.ptr(), p_buffer.size() * sizeof(float));
		_multimesh_mark_all_dirty(multimesh, true, true); //update AABB
		return;
	}
	if (RD::get_singleton()->get_device_driver()->api_trait_get(RDD::API_TRAIT_BUFFER_READBACK_ASYNC)) {
		multimesh->set_buffer_copy = p_buffer; // Copy on write: no copy unless the caller changes its array.
	}
	if (multimesh->mesh.is_valid()) {
		//if we have a mesh set, we need to re-generate the AABB from the new data
		const float *data = p_buffer.ptr();

		if (multimesh->custom_aabb == AABB()) {
			_multimesh_re_create_aabb(multimesh, data, multimesh->instances);
			multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
		}
	}
}

RID MeshStorage::_multimesh_get_command_buffer_rd_rid(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, RID());
	return multimesh->command_buffer;
}

RID MeshStorage::_multimesh_get_buffer_rd_rid(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, RID());
	return multimesh->buffer;
}

Vector<float> MeshStorage::_multimesh_get_buffer(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, Vector<float>());
	if (multimesh->buffer.is_null()) {
		return Vector<float>();
	} else {
		Vector<float> ret;
		ret.resize(multimesh->instances * multimesh->stride_cache);
		float *w = ret.ptrw();

		if (multimesh->data_cache.size()) {
			const uint8_t *r = (uint8_t *)multimesh->data_cache.ptr() + multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float);
			memcpy(w, r, ret.size() * sizeof(float));
		} else {
			Vector<uint8_t> buffer = RD::get_singleton()->buffer_get_data(multimesh->buffer);
			// Empty on the web until the asynchronous readback has arrived (work task 81): return an empty array too.
			if ((uint64_t)buffer.size() < (uint64_t)(multimesh->motion_vectors_current_offset * multimesh->stride_cache + ret.size()) * sizeof(float)) {
				return Vector<float>();
			}
			const uint8_t *r = buffer.ptr() + multimesh->motion_vectors_current_offset * multimesh->stride_cache * sizeof(float);
			memcpy(w, r, ret.size() * sizeof(float));
		}
		return ret;
	}
}

void MeshStorage::_multimesh_set_visible_instances(RID p_multimesh, int p_visible) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	ERR_FAIL_COND(p_visible < -1 || p_visible > multimesh->instances);
	if (multimesh->visible_instances == p_visible) {
		return;
	}

	if (multimesh->data_cache.size()) {
		// There is a data cache, but we may need to update some sections.
		_multimesh_mark_all_dirty(multimesh, false, true);
		int start = multimesh->visible_instances >= 0 ? multimesh->visible_instances : multimesh->instances;
		for (int i = start; i < p_visible; i++) {
			_multimesh_mark_dirty(multimesh, i, true);
		}
	}

	multimesh->visible_instances = p_visible;

	if (multimesh->indirect) { //we have to update the command buffer for the instance counts, in each stride this will be the second integer.
		Mesh *mesh = mesh_owner.get_or_null(multimesh->mesh);
		if (mesh != nullptr) {
			for (uint32_t i = 0; i < mesh->surface_count; i++) {
				RD::get_singleton()->buffer_update(multimesh->command_buffer, (i * sizeof(uint32_t) * INDIRECT_MULTIMESH_COMMAND_STRIDE) + sizeof(uint32_t), sizeof(uint32_t), &p_visible);
			}
		}
	}

	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_MULTIMESH_VISIBLE_INSTANCES);
}

int MeshStorage::_multimesh_get_visible_instances(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, 0);
	return multimesh->visible_instances;
}

void MeshStorage::_multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL(multimesh);
	multimesh->custom_aabb = p_aabb;
	multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
}

AABB MeshStorage::_multimesh_get_custom_aabb(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, AABB());
	return multimesh->custom_aabb;
}

AABB MeshStorage::_multimesh_get_aabb(RID p_multimesh) {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(multimesh, AABB());
	if (multimesh->custom_aabb != AABB()) {
		return multimesh->custom_aabb;
	}

	if (multimesh->aabb_dirty) {
		_update_dirty_multimeshes();
	}
	return multimesh->aabb;
}

MeshStorage::MultiMeshInterpolator *MeshStorage::_multimesh_get_interpolator(RID p_multimesh) const {
	MultiMesh *multimesh = multimesh_owner.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V_MSG(multimesh, nullptr, "Multimesh not found: " + itos(p_multimesh.get_id()));

	return &multimesh->interpolator;
}

void MeshStorage::_update_dirty_multimeshes() {
	while (multimesh_dirty_list) {
		MultiMesh *multimesh = multimesh_dirty_list;

		if (multimesh->data_cache.size()) { //may have been cleared, so only process if it exists

			uint32_t visible_instances = multimesh->visible_instances >= 0 ? multimesh->visible_instances : multimesh->instances;
			uint32_t buffer_offset = multimesh->motion_vectors_current_offset * multimesh->stride_cache;
			const float *data = multimesh->data_cache.ptr() + buffer_offset;

			uint32_t total_dirty_regions = multimesh->data_cache_dirty_region_count + multimesh->previous_data_cache_dirty_region_count;
			if (total_dirty_regions != 0) {
				uint32_t data_cache_dirty_region_count = Math::division_round_up(multimesh->instances, (int)MULTIMESH_DIRTY_REGION_SIZE);
				uint32_t visible_region_count = visible_instances == 0 ? 0 : Math::division_round_up(visible_instances, (uint32_t)MULTIMESH_DIRTY_REGION_SIZE);

				uint32_t region_size = multimesh->stride_cache * MULTIMESH_DIRTY_REGION_SIZE * sizeof(float);
				if (total_dirty_regions > 32 || total_dirty_regions > visible_region_count / 2) {
					//if there too many dirty regions, or represent the majority of regions, just copy all, else transfer cost piles up too much
					RD::get_singleton()->buffer_update(multimesh->buffer, buffer_offset * sizeof(float), MIN(visible_region_count * region_size, multimesh->instances * (uint32_t)multimesh->stride_cache * (uint32_t)sizeof(float)), data);
				} else {
					//not that many regions? update them all
					for (uint32_t i = 0; i < visible_region_count; i++) {
						if (multimesh->data_cache_dirty_regions[i] || multimesh->previous_data_cache_dirty_regions[i]) {
							uint32_t offset = i * region_size;
							uint32_t size = multimesh->stride_cache * (uint32_t)multimesh->instances * (uint32_t)sizeof(float);
							uint32_t region_start_index = multimesh->stride_cache * MULTIMESH_DIRTY_REGION_SIZE * i;
							RD::get_singleton()->buffer_update(multimesh->buffer, buffer_offset * sizeof(float) + offset, MIN(region_size, size - offset), &data[region_start_index]);
						}
					}
				}

				memcpy(multimesh->previous_data_cache_dirty_regions, multimesh->data_cache_dirty_regions, data_cache_dirty_region_count * sizeof(bool));
				memset(multimesh->data_cache_dirty_regions, 0, data_cache_dirty_region_count * sizeof(bool));

				multimesh->previous_data_cache_dirty_region_count = multimesh->data_cache_dirty_region_count;
				multimesh->data_cache_dirty_region_count = 0;
			}

			if (multimesh->aabb_dirty) {
				//aabb is dirty..
				multimesh->aabb_dirty = false;
				if (multimesh->custom_aabb == AABB()) {
					_multimesh_re_create_aabb(multimesh, data, visible_instances);
					multimesh->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_AABB);
				}
			}
		}

		multimesh_dirty_list = multimesh->dirty_list;

		multimesh->dirty_list = nullptr;
		multimesh->dirty = false;
	}

	multimesh_dirty_list = nullptr;
}

/* SKELETON API */

RID MeshStorage::skeleton_allocate() {
	return skeleton_owner.allocate_rid();
}
void MeshStorage::skeleton_initialize(RID p_rid) {
	skeleton_owner.initialize_rid(p_rid, Skeleton());
}

void MeshStorage::skeleton_free(RID p_rid) {
	_update_dirty_skeletons();
	skeleton_allocate_data(p_rid, 0);
	Skeleton *skeleton = skeleton_owner.get_or_null(p_rid);
	skeleton->dependency.deleted_notify(p_rid);
	skeleton_owner.free(p_rid);
}

void MeshStorage::_skeleton_make_dirty(Skeleton *skeleton) {
	if (!skeleton->dirty) {
		skeleton->dirty = true;
		skeleton->dirty_list = skeleton_dirty_list;
		skeleton_dirty_list = skeleton;
	}
}

void MeshStorage::skeleton_allocate_data(RID p_skeleton, int p_bones, bool p_2d_skeleton) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_COND(p_bones < 0);

	if (skeleton->size == p_bones && skeleton->use_2d == p_2d_skeleton) {
		return;
	}

	skeleton->size = p_bones;
	skeleton->use_2d = p_2d_skeleton;
	skeleton->uniform_set_3d = RID();

	if (skeleton->buffer.is_valid()) {
		RD::get_singleton()->free_rid(skeleton->buffer);
		skeleton->buffer = RID();
		skeleton->data.clear();
		skeleton->uniform_set_mi = RID();
	}

	if (use_skeleton_atlas && skeleton->atlas_alloc_size > 0) {
		// Reclaim the old slot before allocating a new one — covers both
		// freeing (p_bones == 0) and resizing to a different bone count.
		uint32_t old_offset = skeleton->atlas_offset * 4;
		uint32_t old_size = skeleton->atlas_alloc_size;
		skeleton->atlas_offset = 0;
		skeleton->atlas_alloc_size = 0;
		_skeleton_atlas_free(old_offset, old_size);
	}

	if (skeleton->size) {
		uint32_t float_count = skeleton->size * (skeleton->use_2d ? 8 : 12);
		skeleton->data.resize(float_count);
		memset(skeleton->data.ptr(), 0, float_count * sizeof(float));

		if (use_skeleton_atlas) {
			// Atlas offset is in vec4 units (4 floats per vec4).
			uint32_t float_offset = _skeleton_atlas_alloc(float_count);
			skeleton->atlas_offset = float_offset / 4;
			skeleton->atlas_alloc_size = float_count;
		} else {
			skeleton->buffer = RD::get_singleton()->storage_buffer_create(float_count * sizeof(float));
			{
				Vector<RD::Uniform> uniforms;
				{
					RD::Uniform u;
					u.binding = 0;
					u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
					u.append_id(skeleton->buffer);
					uniforms.push_back(u);
				}
				skeleton->uniform_set_mi = RD::get_singleton()->uniform_set_create(uniforms, skeleton_shader.version_shader[0], SkeletonShader::UNIFORM_SET_SKELETON);
			}
		}

		_skeleton_make_dirty(skeleton);
	}

	skeleton->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_SKELETON_DATA);
}

int MeshStorage::skeleton_get_bone_count(RID p_skeleton) const {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL_V(skeleton, 0);

	return skeleton->size;
}

void MeshStorage::skeleton_bone_set_transform(RID p_skeleton, int p_bone, const Transform3D &p_transform) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_INDEX(p_bone, skeleton->size);
	ERR_FAIL_COND(skeleton->use_2d);

	float *dataptr = skeleton->data.ptr() + p_bone * 12;

	dataptr[0] = p_transform.basis.rows[0][0];
	dataptr[1] = p_transform.basis.rows[0][1];
	dataptr[2] = p_transform.basis.rows[0][2];
	dataptr[3] = p_transform.origin.x;
	dataptr[4] = p_transform.basis.rows[1][0];
	dataptr[5] = p_transform.basis.rows[1][1];
	dataptr[6] = p_transform.basis.rows[1][2];
	dataptr[7] = p_transform.origin.y;
	dataptr[8] = p_transform.basis.rows[2][0];
	dataptr[9] = p_transform.basis.rows[2][1];
	dataptr[10] = p_transform.basis.rows[2][2];
	dataptr[11] = p_transform.origin.z;

	_skeleton_make_dirty(skeleton);
}

void MeshStorage::skeleton_bone_set_transforms(RID p_skeleton, const Vector<float> &p_transforms) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_COND(skeleton->use_2d);
	ERR_FAIL_COND(p_transforms.size() % 12 != 0);
	ERR_FAIL_COND(p_transforms.size() > (int)skeleton->data.size());

	memcpy(skeleton->data.ptr(), p_transforms.ptr(), p_transforms.size() * sizeof(float));

	_skeleton_make_dirty(skeleton);
}

Transform3D MeshStorage::skeleton_bone_get_transform(RID p_skeleton, int p_bone) const {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL_V(skeleton, Transform3D());
	ERR_FAIL_INDEX_V(p_bone, skeleton->size, Transform3D());
	ERR_FAIL_COND_V(skeleton->use_2d, Transform3D());

	const float *dataptr = skeleton->data.ptr() + p_bone * 12;

	Transform3D t;

	t.basis.rows[0][0] = dataptr[0];
	t.basis.rows[0][1] = dataptr[1];
	t.basis.rows[0][2] = dataptr[2];
	t.origin.x = dataptr[3];
	t.basis.rows[1][0] = dataptr[4];
	t.basis.rows[1][1] = dataptr[5];
	t.basis.rows[1][2] = dataptr[6];
	t.origin.y = dataptr[7];
	t.basis.rows[2][0] = dataptr[8];
	t.basis.rows[2][1] = dataptr[9];
	t.basis.rows[2][2] = dataptr[10];
	t.origin.z = dataptr[11];

	return t;
}

void MeshStorage::skeleton_bone_set_transform_2d(RID p_skeleton, int p_bone, const Transform2D &p_transform) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_INDEX(p_bone, skeleton->size);
	ERR_FAIL_COND(!skeleton->use_2d);
	float *dataptr = skeleton->data.ptr() + p_bone * 8;

	dataptr[0] = p_transform.columns[0][0];
	dataptr[1] = p_transform.columns[1][0];
	dataptr[2] = 0;
	dataptr[3] = p_transform.columns[2][0];
	dataptr[4] = p_transform.columns[0][1];
	dataptr[5] = p_transform.columns[1][1];
	dataptr[6] = 0;
	dataptr[7] = p_transform.columns[2][1];

	_skeleton_make_dirty(skeleton);
}

Transform2D MeshStorage::skeleton_bone_get_transform_2d(RID p_skeleton, int p_bone) const {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL_V(skeleton, Transform2D());
	ERR_FAIL_INDEX_V(p_bone, skeleton->size, Transform2D());
	ERR_FAIL_COND_V(!skeleton->use_2d, Transform2D());

	const float *dataptr = skeleton->data.ptr() + p_bone * 8;

	Transform2D t;
	t.columns[0][0] = dataptr[0];
	t.columns[1][0] = dataptr[1];
	t.columns[2][0] = dataptr[3];
	t.columns[0][1] = dataptr[4];
	t.columns[1][1] = dataptr[5];
	t.columns[2][1] = dataptr[7];

	return t;
}

void MeshStorage::skeleton_set_base_transform_2d(RID p_skeleton, const Transform2D &p_base_transform) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);

	ERR_FAIL_NULL(skeleton);
	ERR_FAIL_COND(!skeleton->use_2d);

	skeleton->base_transform_2d = p_base_transform;
}

void MeshStorage::_update_dirty_skeletons() {
	if (!skeleton_dirty_list) {
		return;
	}

	if (use_skeleton_atlas) {
		// Atlas path: copy all dirty skeleton data into the atlas CPU mirror,
		// then upload the entire atlas in ONE buffer_update_direct call.
		// This reduces WASM→GPU bridge crossings from N (one per skeleton) to 1.

		uint32_t atlas_dirty_min = UINT32_MAX;
		uint32_t atlas_dirty_max = 0;

		Skeleton *sk = skeleton_dirty_list;
		while (sk) {
			if (sk->size) {
				uint32_t float_offset = sk->atlas_offset * 4; // atlas_offset is in vec4 units
				uint32_t float_count = sk->data.size();
				memcpy(skeleton_atlas_data.ptr() + float_offset, sk->data.ptr(), float_count * sizeof(float));

				atlas_dirty_min = MIN(atlas_dirty_min, float_offset);
				atlas_dirty_max = MAX(atlas_dirty_max, float_offset + float_count);
			}

			sk->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_SKELETON_BONES);
			sk->version++;
			sk->dirty = false;

			Skeleton *next = sk->dirty_list;
			sk->dirty_list = nullptr;
			sk = next;
		}

		skeleton_dirty_list = nullptr;

		// Single GPU upload covering the dirty range.
		if (atlas_dirty_min < atlas_dirty_max) {
			uint32_t byte_offset = atlas_dirty_min * sizeof(float);
			uint32_t byte_size = (atlas_dirty_max - atlas_dirty_min) * sizeof(float);
			RD::get_singleton()->buffer_update_direct(skeleton_atlas_buffer, byte_offset, byte_size, skeleton_atlas_data.ptr() + atlas_dirty_min);
			_skeleton_atlas_rebuild_uniform_set();
		}
	} else {
		// Legacy per-skeleton path.
		while (skeleton_dirty_list) {
			Skeleton *skeleton = skeleton_dirty_list;

			if (skeleton->size) {
				RD::get_singleton()->buffer_update(skeleton->buffer, 0, skeleton->data.size() * sizeof(float), skeleton->data.ptr());
			}

			skeleton_dirty_list = skeleton->dirty_list;

			skeleton->dependency.changed_notify(Dependency::DEPENDENCY_CHANGED_SKELETON_BONES);
			skeleton->version++;
			skeleton->dirty = false;
			skeleton->dirty_list = nullptr;
		}

		skeleton_dirty_list = nullptr;
	}
}

void MeshStorage::skeleton_update_dependency(RID p_skeleton, DependencyTracker *p_instance) {
	Skeleton *skeleton = skeleton_owner.get_or_null(p_skeleton);
	ERR_FAIL_NULL(skeleton);

	p_instance->update_dependency(&skeleton->dependency);
}
