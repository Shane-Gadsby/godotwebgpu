/**************************************************************************/
/*  virtual_geometry_data.h                                               */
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

#include "core/io/file_access.h"
#include "core/math/aabb.h"
#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"
#include "core/typedefs.h"

#include <string.h>

// Virtualized geometry: the cluster DAG of one mesh surface.
//
// The surface's triangles are cut into clusters of at most CLUSTER_MAX_TRIANGLES. Clusters are grouped, merged,
// simplified and cut again, level by level, until one is left. Every cluster index refers to the surface's own
// vertex buffer (simplification only ever keeps existing vertices), so the data here is only clusters and their
// triangles.
//
// A cluster is drawn when its own error, projected to pixels, is within the threshold and its parent's is not. All
// clusters of a group share the same parent (and the same self) bounds and error, so they decide the same way and the
// drawn set is always a consistent cut of the DAG.
//
// The clusters of each level are also gathered into "tasks" of at most TASK_MAX_CLUSTERS neighbouring clusters each
// (split along the longest axis at the median, so a task is spatially tight; the clusters are stored in task order). A
// task carries a bounding sphere and the smallest self error and the largest parent error of its clusters. The GPU
// cull first tests each task of each instance as a whole and only then the clusters of the tasks that pass, so its cost
// follows the tasks (a 64th of the clusters) plus what is in view, not every cluster of every instance.
//
// A cluster's triangles are stored compactly, in the "payload", which is cut into pages of at most PAGE_WORDS words so it
// can be streamed. A page starts with its vertex list (the global indices of the vertices its clusters use, at most
// PAGE_VERTICES, 32 bits each); each of its clusters then has a table of its own vertices as 16-bit positions in that list
// (padded to a whole word) and its triangles as three 8-bit positions in the table each (padded to a whole word). Because a
// page names its vertices, their data can be copied out of the surface into a run of a vertex pool beside the page, so
// the GPU holds only the vertices of the pages that are resident: the cull then writes `the run's start + position` as the
// index (a page takes the vertices it lists and no more). Without the vertex pool the cull reads the global index from the page's list instead and the draw uses the
// surface's own vertex buffer. Either way the cull writes the 32-bit indices of the clusters it draws into a transient
// index buffer each frame.
//
// A page holds whole "sibling sets", the clusters one group consumed (the ones that share a parent sphere and error),
// because the group's decision to refine needs all its children or none. A cluster says which page its payload is in and
// where in the page, and which page holds the children of the group that made it (so a cut can use the coarser cluster
// while that page is missing). Pages are ordered coarsest first, and a page lists the pages it depends on, those that hold
// the clusters its sets' groups made (always earlier in the order): a page may be resident only when everything it
// depends on is, so a missing page always has a resident stand-in. The coarsest pages are marked pinned.
//
// Serialized as one byte array: Header, then `cluster_count` Clusters, `task_count` Tasks, `page_count` PageInfos,
// `dep_count` uint32 page indices and `payload_words` uint32 words of payload (the pages one after the other), then, when
// `source_size` is not 0, a SourceRef naming the page file the pages can also be read from (see PageFileHeader). With
// HEADER_FLAG_PAYLOAD_EXTERNAL the payload is left out (the renderer's copy of a surface whose pages come from its page file).
//
// Versions: 1 had 32-bit indices for every cluster and no tasks, 2 added the tasks, 3 the compact payload, 4 the pages, 5
// a vertex list per page (and 16-bit tables into it), 6 the longer header and the page file reference. Versions 1, 4 and 5
// left the development branch; upgrade() reads them.
namespace VirtualGeometry {

constexpr uint32_t MAGIC = 0x4f454756; // "VGEO"
constexpr uint32_t VERSION = 6;
constexpr uint32_t CLUSTER_MAX_TRIANGLES = 128;
constexpr uint32_t CLUSTER_MAX_VERTICES = 64;
constexpr uint32_t TASK_MAX_CLUSTERS = 64; // The width of a workgroup of the cull.
constexpr uint32_t NO_PAGE = 0xffffffffu;
constexpr uint32_t PAGE_WORDS = 8192; // 32 KB: the most a page takes of the GPU's page pool.
constexpr uint32_t PAGE_VERTICES = 2048; // The most vertices a page uses.
constexpr uint32_t PAGE_FLAG_PINNED = 1;
constexpr uint32_t HEADER_FLAG_PAYLOAD_EXTERNAL = 1; // The payload is not in the blob: its pages are in the page file it names.

// The header of versions 4 and 5 (the first twelve words of today's).
struct HeaderV5 {
	uint32_t magic = MAGIC;
	uint32_t version = 5;
	uint32_t cluster_count = 0;
	uint32_t payload_words = 0;
	uint32_t leaf_cluster_count = 0;
	uint32_t level_count = 0;
	uint32_t source_triangle_count = 0;
	uint32_t source_vertex_count = 0;
	uint32_t task_count = 0;
	uint32_t page_count = 0;
	uint32_t dep_count = 0;
	uint32_t page_vertex_count = 0;
};
static_assert(sizeof(HeaderV5) == 48, "Version 5 header layout.");

struct Header {
	uint32_t magic = MAGIC;
	uint32_t version = VERSION;
	uint32_t cluster_count = 0;
	uint32_t payload_words = 0;
	uint32_t leaf_cluster_count = 0; // Clusters at level 0: an upper bound on how many a cut can hold.
	uint32_t level_count = 0;
	uint32_t source_triangle_count = 0;
	uint32_t source_vertex_count = 0; // The vertex count the indices were built for; a mismatch means the surface changed.
	uint32_t task_count = 0;
	uint32_t page_count = 0;
	uint32_t dep_count = 0;
	uint32_t page_vertex_count = 0; // The vertex lists of every page together (a vertex two pages use counts twice).
	uint32_t flags = 0; // HEADER_FLAG_*.
	uint32_t source_size = 0; // The bytes of the SourceRef and its path at the end; 0 when the blob names no page file.
	uint32_t reserved[2] = {};
};
static_assert(sizeof(Header) == 64, "Header layout.");

// 80 bytes, std430-compatible (five vec4 worth: three spheres, then eight 4-byte values).
struct Cluster {
	float bounds_center[3];
	float bounds_radius;
	float lod_center[3]; // The group that made this cluster.
	float lod_radius;
	float parent_center[3]; // The group that consumes it.
	float parent_radius;
	float self_error; // Object space distance; 0 at level 0.
	float parent_error; // FLT_MAX for a cluster nothing replaces.
	uint32_t data_offset; // Where its vertex table (16-bit positions in the page's vertex list) starts, in words from the start of its page.
	uint32_t info; // Triangle count in the low 8 bits, vertex count in the next 8, level in the high 16.
	uint32_t page; // The page its payload is in.
	uint32_t child_page; // The page of the clusters the group that made this one consumed (NO_PAGE at level 0).
	uint32_t reserved[2];

	_FORCE_INLINE_ uint32_t get_triangle_count() const { return info & 0xff; }
	_FORCE_INLINE_ uint32_t get_vertex_count() const { return (info >> 8) & 0xff; }
	_FORCE_INLINE_ uint32_t get_level() const { return info >> 16; }
	static _FORCE_INLINE_ uint32_t make_info(uint32_t p_triangles, uint32_t p_vertices, uint32_t p_level) { return p_triangles | (p_vertices << 8) | (p_level << 16); }
};
static_assert(sizeof(Cluster) == 80, "Cluster must match the shader's struct.");

// 32 bytes. The clusters of a task are consecutive clusters starting at `first`.
struct Task {
	float center[3]; // A sphere around every sphere (bounds, own and parent LOD) of the clusters in the task.
	float radius;
	float min_self_error; // The least self error of any cluster in it.
	float max_parent_error; // The most parent error of any cluster in it (FLT_MAX when one has no parent).
	uint32_t first;
	uint32_t count;
};
static_assert(sizeof(Task) == 32, "Task must match the shader's struct.");

// 40 bytes. A page is `size_words` words of the payload from `offset_words`; the first `vertex_count` are its vertex list.
struct PageInfo {
	uint32_t offset_words;
	uint32_t size_words;
	uint32_t dep_first; // Its dependencies are deps[dep_first, dep_first + dep_count).
	uint32_t dep_count;
	uint32_t min_level; // The lowest and highest level of the clusters in it.
	uint32_t max_level;
	uint32_t flags;
	uint32_t cluster_count;
	uint32_t vertex_count;
	uint32_t reserved;

	_FORCE_INLINE_ bool is_pinned() const { return flags & PAGE_FLAG_PINNED; }
};
static_assert(sizeof(PageInfo) == 40, "PageInfo layout.");

// 32 bytes, followed by `path_bytes` of UTF-8 path, padded to four bytes: the page file a blob's pages are also in.
struct SourceRef {
	uint64_t hash; // The blob's content hash as the page file's writer saw it (blob_hash()); the file's section repeats it.
	uint64_t section_offset; // Where the surface's section (a PageFileHeader) starts in the file.
	uint64_t section_size;
	uint32_t path_bytes;
	uint32_t reserved;
};
static_assert(sizeof(SourceRef) == 32, "SourceRef layout.");

struct View {
	Header header;
	const Cluster *clusters = nullptr;
	const Task *tasks = nullptr;
	const PageInfo *pages = nullptr;
	const uint32_t *deps = nullptr;
	const uint32_t *payload = nullptr; // Null when the payload is external.
	const SourceRef *source = nullptr; // Null when the blob names no page file.
	const char *source_path = nullptr; // UTF-8, source->path_bytes long (not terminated).

	_FORCE_INLINE_ bool is_valid() const { return clusters != nullptr && header.cluster_count > 0; }
	_FORCE_INLINE_ bool has_payload() const { return payload != nullptr; }
	String get_source_path() const { return source ? String::utf8(source_path, source->path_bytes) : String(); }
};

// Reads a serialized blob without copying. The pointers stay valid as long as the bytes do.
inline bool parse(const Vector<uint8_t> &p_data, View &r_view) {
	r_view = View();
	if ((size_t)p_data.size() < sizeof(Header)) {
		return false;
	}
	const uint8_t *ptr = p_data.ptr();
	memcpy(&r_view.header, ptr, sizeof(Header));
	const Header &h = r_view.header;
	if (h.magic != MAGIC || h.version != VERSION) {
		return false;
	}
	const bool external = h.flags & HEADER_FLAG_PAYLOAD_EXTERNAL;
	if ((external && h.source_size == 0) || (h.source_size != 0 && (h.source_size < sizeof(SourceRef) || (h.source_size & 3)))) {
		return false;
	}
	const uint64_t meta = sizeof(Header) + (uint64_t)h.cluster_count * sizeof(Cluster) + (uint64_t)h.task_count * sizeof(Task) + (uint64_t)h.page_count * sizeof(PageInfo) + (uint64_t)h.dep_count * sizeof(uint32_t);
	const uint64_t payload_bytes = external ? 0 : (uint64_t)h.payload_words * sizeof(uint32_t);
	if (meta + payload_bytes + h.source_size != (uint64_t)p_data.size()) {
		return false;
	}
	if (h.source_size) {
		const SourceRef *source = reinterpret_cast<const SourceRef *>(ptr + meta + payload_bytes);
		if ((uint64_t)sizeof(SourceRef) + source->path_bytes > h.source_size) {
			return false;
		}
		r_view.source = source;
		r_view.source_path = reinterpret_cast<const char *>(source + 1);
	}
	// Every section is a multiple of four bytes, so everything after the header stays 4-byte aligned.
	const uint8_t *at = ptr + sizeof(Header);
	r_view.clusters = reinterpret_cast<const Cluster *>(at);
	at += (size_t)h.cluster_count * sizeof(Cluster);
	r_view.tasks = reinterpret_cast<const Task *>(at);
	at += (size_t)h.task_count * sizeof(Task);
	r_view.pages = reinterpret_cast<const PageInfo *>(at);
	at += (size_t)h.page_count * sizeof(PageInfo);
	r_view.deps = reinterpret_cast<const uint32_t *>(at);
	at += (size_t)h.dep_count * sizeof(uint32_t);
	r_view.payload = external ? nullptr : reinterpret_cast<const uint32_t *>(at);
	// The pages must lie in the payload and hold their vertex lists.
	for (uint32_t i = 0; i < h.page_count; i++) {
		const PageInfo &page = r_view.pages[i];
		if ((uint64_t)page.offset_words + page.size_words > h.payload_words || page.size_words > PAGE_WORDS || page.vertex_count > page.size_words || page.vertex_count > PAGE_VERTICES) {
			return false;
		}
	}
	return true;
}

// A cluster on its way to the blob: its record and its triangles as indices into the surface's vertex buffer.
struct PackCluster {
	Cluster cluster;
	LocalVector<uint32_t> indices;
};

struct PackInfo {
	uint32_t leaf_cluster_count = 0;
	uint32_t level_count = 0;
	uint32_t source_triangle_count = 0;
	uint32_t source_vertex_count = 0;
};

// Orders the clusters by level and, within a level, into tasks, builds the tasks and the payload and writes the blob. The
// clusters must already carry their levels, bounds, LOD spheres and errors.
Vector<uint8_t> pack(LocalVector<PackCluster> &r_clusters, const PackInfo &p_info);

// Reads the triangles of a cluster of a parsed blob back as indices into the surface's vertex buffer.
void unpack_indices(const View &p_view, uint32_t p_cluster, LocalVector<uint32_t> &r_indices);

// The surface's index data made again out of the leaf clusters (level 0), which hold every triangle of the source mesh: the
// same triangles, in the clusters' order, as 16-bit indices when the surface has up to 65536 vertices and 32-bit ones
// otherwise (the buffers' layout). A surface that streams does not need to keep its own copy of them this way. False, and
// nothing written, when the blob's leaf clusters do not add up to p_index_count indices (the blob is not for this mesh).
// Whether rebuild_index_data() would work: the cheap half of it, without making the indices.
bool can_rebuild_index_data(const View &p_view, uint32_t p_index_count, uint32_t p_vertex_count);
bool rebuild_index_data(const View &p_view, uint32_t p_index_count, uint32_t p_vertex_count, Vector<uint8_t> &r_index_data);

// Whether the blob is one of the earlier formats that upgrade() reads.
bool is_upgradable(const Vector<uint8_t> &p_data);

// Rewrites a blob of an earlier format in the current one (rebuilding what the new one adds). Empty on failure.
Vector<uint8_t> upgrade(const Vector<uint8_t> &p_data);

// Page files.
//
// A page file holds, per surface (a "section"), every page of its blob as a record that one read brings in: the page's
// payload words, then the vertices its list names, gathered out of the surface's vertex data in the surface's own layout
// (the position block, then the normal and tangent block, then the attribute block, `vertex_count` vertices each), which is
// what a slot of the GPU's vertex pool holds. After the records come the surface's own arrays (vertex, attribute, index and
// LOD index data), from which the renderer makes the ordinary buffers when something needs them. The blob names the file
// and its section in a SourceRef; the renderer then keeps the blob without its payload and the surface without its arrays,
// and reads pages from the file on worker threads. A resource saves the blob whole (so the mesh works without the file, and
// wherever virtual geometry does not run) or, when saved external (see is_external()), without its payload and without the
// surface's arrays: such a mesh needs its file, and a loader that does not stream reads the arrays out of it.
//
// A section: PageFileHeader, `page_count` PageFileEntries, the records, then the arrays at `arrays_offset`: three uint64
// sizes (vertex, attribute, index data), the three arrays (each padded to four bytes), then per LOD a float edge length, a
// uint32 size and the LOD's index data (padded to four bytes). Offsets are from the start of the section.
constexpr uint32_t PAGE_FILE_MAGIC = 0x46504756; // "VGPF"
constexpr uint32_t PAGE_FILE_VERSION = 1;

struct PageFileHeader {
	uint32_t magic = PAGE_FILE_MAGIC;
	uint32_t version = PAGE_FILE_VERSION;
	uint64_t hash = 0; // blob_hash() of the blob the section was written for.
	uint64_t format = 0; // The surface's vertex format.
	uint64_t vertex_hash = 0; // vertex_data_hash() of the surface's vertex and attribute data.
	uint32_t vertex_count = 0;
	uint32_t page_count = 0;
	uint32_t position_stride = 0; // Bytes per vertex in the position, the normal and tangent, and the attribute block of a record.
	uint32_t normal_stride = 0;
	uint32_t attribute_stride = 0;
	uint32_t index_count = 0;
	uint32_t lod_count = 0;
	uint32_t reserved = 0;
	uint64_t arrays_offset = 0;
};
static_assert(sizeof(PageFileHeader) == 72, "PageFileHeader layout.");

struct PageFileEntry {
	uint64_t offset; // Of the page's record, from the start of the section.
	uint32_t payload_words; // The page's size_words.
	uint32_t vertex_count;
};
static_assert(sizeof(PageFileEntry) == 16, "PageFileEntry layout.");

// What a section is written from: the blob, and the surface's arrays as RenderingServerTypes::SurfaceData holds them.
struct PageFileSurface {
	Vector<uint8_t> blob;
	uint64_t format = 0;
	uint32_t vertex_count = 0;
	uint32_t position_stride = 0;
	uint32_t normal_stride = 0;
	uint32_t attribute_stride = 0;
	Vector<uint8_t> vertex_data;
	Vector<uint8_t> attribute_data;
	Vector<uint8_t> index_data;
	uint32_t index_count = 0;
	struct LOD {
		float edge_length = 0.0f;
		Vector<uint8_t> index_data;
	};
	Vector<LOD> lods;
};

// The arrays of a section, read back.
struct PageFileArrays {
	Vector<uint8_t> vertex_data;
	Vector<uint8_t> attribute_data;
	Vector<uint8_t> index_data;
	Vector<PageFileSurface::LOD> lods;
};

// A content hash of a blob (its SourceRef, and the header's flags and source size, left out, so a blob hashes the same with
// or without a reference), and a cheap one of a surface's vertex data (the sizes, and the first and last 64 KB of each
// array), to notice a page file written for other vertices.
uint64_t blob_hash(const Vector<uint8_t> &p_blob);
uint64_t vertex_data_hash(const uint8_t *p_vertex_data, uint64_t p_vertex_size, const uint8_t *p_attribute_data, uint64_t p_attribute_size);

// The blob without a SourceRef (it must have its payload: empty otherwise).
Vector<uint8_t> without_source(const Vector<uint8_t> &p_blob);
// The blob, whole, naming a page file section.
Vector<uint8_t> with_source(const Vector<uint8_t> &p_blob, const String &p_path, uint64_t p_section_offset, uint64_t p_section_size, uint64_t p_hash);
// The blob with its payload left out; it must name a page file. What the renderer keeps when it reads pages from the file.
Vector<uint8_t> without_payload(const Vector<uint8_t> &p_blob);
// The whole blob again, from one without its payload and the payload (payload_words words).
Vector<uint8_t> with_payload(const Vector<uint8_t> &p_blob, const uint32_t *p_payload);

// A blob saved without its payload and the arrays (a surface that needs its page file, see ArrayMesh.save_virtual_geometry_pages()):
// it names a page file and holds no payload.
bool is_external(const Vector<uint8_t> &p_blob);
// Whether the page file an external blob names is there, was written for it and for a surface of this format, vertex and
// index count: what a loader checks before it takes the surface without its arrays.
bool check_external(const Vector<uint8_t> &p_blob, uint64_t p_format, uint32_t p_vertex_count, uint32_t p_index_count);
// An external surface's data whole again (r_blob with its payload and its SourceRef) and its arrays, read from the file. False
// when it cannot be read.
bool read_external(const Vector<uint8_t> &p_blob, uint64_t p_format, uint32_t p_vertex_count, uint32_t p_index_count, Vector<uint8_t> &r_blob, PageFileArrays &r_arrays);

// Writes a surface's section at the file's current position (which must be a multiple of four) and returns the blob naming
// it (with_source()); empty on failure. p_path is what the blob names (a res:// path, so it is found in an export too).
Vector<uint8_t> write_page_file_section(const Ref<FileAccess> &p_file, const String &p_path, const PageFileSurface &p_surface);

// An open section of a page file, as the renderer uses it: its header and page table, read once. The records and the arrays
// are read on demand, by any thread: each reader opens the file on its own (open_for_read()), which checks the section's hash
// again first, so a file rewritten since (a reimport) fails the read instead of handing out the wrong data.
struct PageFile {
	String path;
	uint64_t section_offset = 0;
	uint64_t section_size = 0;
	PageFileHeader header;
	LocalVector<PageFileEntry> entries;
	// The sizes of the section's arrays, read with the table (open()), so a surface that keeps none of them knows how big
	// its buffers are.
	uint64_t vertex_bytes = 0;
	uint64_t attribute_bytes = 0;
	uint64_t index_bytes = 0;
	struct LODSize {
		float edge_length = 0.0f;
		uint32_t bytes = 0;
	};
	LocalVector<LODSize> lod_sizes;

	uint64_t get_vertex_stride() const { return (uint64_t)header.position_stride + header.normal_stride + header.attribute_stride; }
	uint64_t get_record_size(uint32_t p_page) const { return (uint64_t)entries[p_page].payload_words * 4 + (uint64_t)entries[p_page].vertex_count * get_vertex_stride(); }
	// Reads the section's header and page table and checks them against the blob (which must name this section), the surface's
	// format and its vertex_data_hash(). False when the file is missing or was written for something else. A surface whose
	// arrays are not in memory (saved without them, see ArrayMesh.save_virtual_geometry_pages()) has no vertex data to hash:
	// p_check_vertex_hash false trusts the section's own, which the blob's hash and the section's size and format vouch for.
	bool open(const View &p_view, uint64_t p_format, uint64_t p_vertex_hash, bool p_check_vertex_hash = true);
	// The file, open, its section checked to be the one open() read. Null when it is not (any more).
	Ref<FileAccess> open_for_read() const;
	// Reads the first p_bytes of a page's record (at most get_record_size()) from a file open_for_read() gave.
	bool read_record(const Ref<FileAccess> &p_file, uint32_t p_page, uint64_t p_bytes, uint8_t *r_out) const;
	// Whether the arrays' sizes are those of a surface of p_vertex_count vertices and p_index_count indices (and the LODs the
	// size a LOD can have).
	bool arrays_match(uint32_t p_vertex_count, uint32_t p_index_count) const;
	bool read_arrays(PageFileArrays &r_arrays) const;
	// The blob's payload (payload_words words), read out of the records.
	bool read_payload(const View &p_view, LocalVector<uint32_t> &r_payload) const;
};

} // namespace VirtualGeometry
