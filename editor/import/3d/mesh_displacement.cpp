/**************************************************************************/
/*  mesh_displacement.cpp                                                 */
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

#include "mesh_displacement.h"

#include "core/math/math_funcs.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/material.h"

// The tessellation is the usual one of hardware tessellators (a factor per edge, a uniform grid inside and a strip that
// stitches the two, as the Direct3D 11 and OpenGL 4 tessellation stages describe it), done on the CPU: a factor depends
// only on the two ends of the edge, so both triangles that share an edge split it the same way. The normal of a triangle
// is the cross product of its edges, and summing those unnormalized weights a vertex normal by area.

namespace {

constexpr int CUSTOM_CHANNELS = 4; // ARRAY_CUSTOM0 to ARRAY_CUSTOM3.
constexpr int64_t MAX_SEGMENTS = 16384; // Per edge. Keeps the triangle count of one triangle well inside 64 bits.

struct Surface {
	Mesh::PrimitiveType primitive = Mesh::PRIMITIVE_TRIANGLES;
	Ref<Material> material;
	String name;
	uint64_t flags = 0;
	Array arrays;

	Vector<Vector3> positions;
	Vector<Vector3> normals;
	Vector<float> tangents;
	Vector<Vector2> uv;
	Vector<Vector2> uv2;
	Vector<Color> colors;
	Vector<float> custom[CUSTOM_CHANNELS];
	int custom_size[CUSTOM_CHANNELS] = {};
	Vector<uint8_t> custom_bytes[CUSTOM_CHANNELS];
	LocalVector<int32_t> indices;
	LocalVector<uint32_t> weld; // Source vertex to position.
	Vector2 uv_scale = Vector2(1, 1);
	Vector2 uv_offset;
};

struct Output {
	LocalVector<Vector3> positions; // Before displacement.
	LocalVector<Vector3> normals;
	LocalVector<float> tangents;
	LocalVector<Vector2> uv;
	LocalVector<Vector2> uv2;
	LocalVector<Color> colors;
	LocalVector<float> custom[CUSTOM_CHANNELS];
	LocalVector<uint8_t> custom_bytes[CUSTOM_CHANNELS];
	LocalVector<uint32_t> points;
	LocalVector<uint32_t> smoothing;
	LocalVector<int32_t> indices;
};

// One per position of the displaced surface, whatever number of vertices (of whatever surfaces) sit on it.
struct Point {
	Vector3 direction;
	Vector3 first_normal;
	double height = 0.0;
	uint32_t samples = 0;
	int32_t first_smoothing = -1;
};

// Vertices of one point that shared a normal (a UV seam) get one new normal, those of a hard edge keep theirs apart.
struct SmoothingGroup {
	Vector3 normal_before;
	Vector3 normal;
	int32_t next = -1;
};

int64_t edge_segments(const Vector3 &p_a, const Vector3 &p_b, double p_edge_length) {
	// The margin keeps an edge that is a whole number of targets long from gaining a segment to rounding.
	return CLAMP((int64_t)Math::ceil((double)p_a.distance_to(p_b) / p_edge_length - 1e-4), 1, MAX_SEGMENTS);
}

int64_t triangle_count(int64_t p_n0, int64_t p_n1, int64_t p_n2) {
	const int64_t m = MAX(p_n0, MAX(p_n1, p_n2));
	if (m == 1) {
		return 1;
	}
	if (m == 2) {
		return 1 + (p_n0 == 2) + (p_n1 == 2) + (p_n2 == 2);
	}
	return (m - 3) * (m - 3) + p_n0 + p_n1 + p_n2 + 3 * (m - 3);
}

int64_t count_triangles(const LocalVector<Surface> &p_surfaces, double p_edge_length) {
	int64_t total = 0;
	for (const Surface &s : p_surfaces) {
		for (uint32_t t = 0; t < s.indices.size(); t += 3) {
			const Vector3 &a = s.positions[s.indices[t]];
			const Vector3 &b = s.positions[s.indices[t + 1]];
			const Vector3 &c = s.positions[s.indices[t + 2]];
			total += triangle_count(edge_segments(a, b, p_edge_length), edge_segments(b, c, p_edge_length), edge_segments(c, a, p_edge_length));
		}
	}
	return total;
}

class Tessellator {
	const MeshDisplacement::Settings &settings;
	double edge_length = 0.0;

	const Surface *src = nullptr;
	Output *out = nullptr;
	LocalVector<int32_t> corner_vertices; // Source vertex to output vertex.
	HashMap<uint64_t, uint32_t> edge_vertices; // Two source vertices to the first of the vertices between them.
	HashMap<uint64_t, uint32_t> edge_points; // Two positions to the first of the points between them.

	static uint64_t _key(uint32_t p_a, uint32_t p_b) {
		return ((uint64_t)p_a << 32) | p_b;
	}

	// A vertex inside the source triangle (or edge) p_v, at the weights p_w.
	uint32_t _add_vertex(const int32_t *p_v, const float *p_w, int p_count, uint32_t p_point) {
		const uint32_t index = out->positions.size();

		Vector3 position;
		Vector3 normal;
		Vector2 uv;
		for (int k = 0; k < p_count; k++) {
			position += src->positions[p_v[k]] * p_w[k];
			normal += src->normals[p_v[k]] * p_w[k];
			uv += src->uv[p_v[k]] * p_w[k];
		}
		normal = normal.length_squared() > 1e-12f ? normal.normalized() : src->normals[p_v[0]];
		out->positions.push_back(position);
		out->normals.push_back(normal);
		out->uv.push_back(uv);
		out->points.push_back(p_point);

		if (!src->tangents.is_empty()) {
			Vector3 tangent;
			for (int k = 0; k < p_count; k++) {
				const float *t = &src->tangents[p_v[k] * 4];
				tangent += Vector3(t[0], t[1], t[2]) * p_w[k];
			}
			for (int k = 0; k < 3; k++) {
				out->tangents.push_back(tangent[k]);
			}
			out->tangents.push_back(src->tangents[p_v[0] * 4 + 3]);
		}
		if (!src->uv2.is_empty()) {
			Vector2 uv2;
			for (int k = 0; k < p_count; k++) {
				uv2 += src->uv2[p_v[k]] * p_w[k];
			}
			out->uv2.push_back(uv2);
		}
		if (!src->colors.is_empty()) {
			Color color(0, 0, 0, 0);
			for (int k = 0; k < p_count; k++) {
				color += src->colors[p_v[k]] * p_w[k];
			}
			out->colors.push_back(color);
		}
		for (int c = 0; c < CUSTOM_CHANNELS; c++) {
			for (int e = 0; e < src->custom_size[c]; e++) {
				float value = 0.0f;
				for (int k = 0; k < p_count; k++) {
					const int at = p_v[k] * src->custom_size[c] + e;
					value += (src->custom[c].is_empty() ? (float)src->custom_bytes[c][at] : src->custom[c][at]) * p_w[k];
				}
				if (src->custom[c].is_empty()) {
					out->custom_bytes[c].push_back((uint8_t)CLAMP(Math::fast_ftoi(value), 0, 255));
				} else {
					out->custom[c].push_back(value);
				}
			}
		}
		return index;
	}

	// The vertices of the edge from p_a to p_b, ends included.
	void _edge(int32_t p_a, int32_t p_b, LocalVector<uint32_t> &r_vertices) {
		const uint32_t wa = src->weld[p_a];
		const uint32_t wb = src->weld[p_b];
		const int64_t n = edge_segments(src->positions[p_a], src->positions[p_b], edge_length);

		// Always built from the lower position to the higher, so both sides get the same floats and there is no crack.
		const bool flip = wa > wb;
		const int32_t lo = flip ? p_b : p_a;
		const int32_t hi = flip ? p_a : p_b;

		r_vertices.resize(n + 1);
		r_vertices[0] = corner_vertices[p_a];
		r_vertices[n] = corner_vertices[p_b];
		if (n == 1) {
			return;
		}

		const uint64_t point_key = _key(MIN(wa, wb), MAX(wa, wb));
		const uint32_t *first_point = edge_points.getptr(point_key);
		uint32_t point = 0;
		if (first_point) {
			point = *first_point;
		} else {
			point = points.size();
			points.resize(point + n - 1);
			edge_points.insert(point_key, point);
		}

		const uint64_t vertex_key = _key(lo, hi);
		const uint32_t *first_vertex = edge_vertices.getptr(vertex_key);
		uint32_t vertex = 0;
		if (first_vertex) {
			vertex = *first_vertex;
		} else {
			vertex = out->positions.size();
			const int32_t v[2] = { lo, hi };
			for (int64_t i = 1; i < n; i++) {
				const float t = (float)i / n;
				const float w[2] = { 1.0f - t, t };
				_add_vertex(v, w, 2, point + i - 1);
			}
			edge_vertices.insert(vertex_key, vertex);
		}
		for (int64_t i = 1; i < n; i++) {
			r_vertices[flip ? n - i : i] = vertex + i - 1;
		}
	}

	void _triangle(uint32_t p_a, uint32_t p_b, uint32_t p_c) {
		out->indices.push_back(p_a);
		out->indices.push_back(p_b);
		out->indices.push_back(p_c);
	}

	// Joins an edge of the triangle to the row of inner vertices next to it, taking whichever comes first along the edge.
	void _stitch(const LocalVector<uint32_t> &p_outer, const LocalVector<uint32_t> &p_inner) {
		const int64_t n = p_outer.size() - 1;
		const int64_t inner_last = p_inner.size() - 1;
		int64_t i = 0;
		int64_t j = 0;
		while (i < n || j < inner_last) {
			// The shorter of the two edges that could come next.
			if (j == inner_last || (i < n && out->positions[p_outer[i + 1]].distance_squared_to(out->positions[p_inner[j]]) <= out->positions[p_outer[i]].distance_squared_to(out->positions[p_inner[j + 1]]))) {
				_triangle(p_outer[i], p_outer[i + 1], p_inner[j]);
				i++;
			} else {
				_triangle(p_outer[i], p_inner[j + 1], p_inner[j]);
				j++;
			}
		}
	}

	void _tessellate(const int32_t *p_v) {
		LocalVector<uint32_t> e[3];
		for (int k = 0; k < 3; k++) {
			_edge(p_v[k], p_v[(k + 1) % 3], e[k]);
		}
		const int64_t n0 = e[0].size() - 1;
		const int64_t n1 = e[1].size() - 1;
		const int64_t n2 = e[2].size() - 1;
		const int64_t m = MAX(n0, MAX(n1, n2));

		if (m == 1) {
			_triangle(e[0][0], e[1][0], e[2][0]);
			return;
		}
		if (m == 2) {
			const int split = (n0 == 2) + (n1 == 2) + (n2 == 2);
			if (split == 3) {
				_triangle(e[0][0], e[0][1], e[2][1]);
				_triangle(e[0][1], e[1][0], e[1][1]);
				_triangle(e[2][1], e[1][1], e[2][0]);
				_triangle(e[0][1], e[1][1], e[2][1]);
				return;
			}
			// Turn the triangle so that edge ab is split, and bc too when two edges are.
			int r = 0;
			while (!(e[r].size() == 3 && (split == 1 || e[(r + 1) % 3].size() == 3))) {
				r++;
			}
			const uint32_t a = e[r][0];
			const uint32_t b = e[(r + 1) % 3][0];
			const uint32_t c = e[(r + 2) % 3][0];
			const uint32_t ab = e[r][1];
			if (split == 1) {
				_triangle(a, ab, c);
				_triangle(ab, b, c);
				return;
			}
			const uint32_t bc = e[(r + 1) % 3][1];
			_triangle(ab, b, bc);
			if (out->positions[a].distance_squared_to(out->positions[bc]) < out->positions[ab].distance_squared_to(out->positions[c])) {
				_triangle(a, ab, bc);
				_triangle(a, bc, c);
			} else {
				_triangle(a, ab, c);
				_triangle(ab, bc, c);
			}
			return;
		}

		// Inner vertices: barycentric (m - b - c, b, c) / m with b, c >= 1 and b + c <= m - 1, row by row of c.
		const uint32_t first = out->positions.size();
		for (int64_t c = 1; c <= m - 2; c++) {
			for (int64_t b = 1; b <= m - 1 - c; b++) {
				const float w[3] = { (float)(m - b - c) / m, (float)b / m, (float)c / m };
				const uint32_t point = points.size();
				points.resize(point + 1);
				_add_vertex(p_v, w, 3, point);
			}
		}
		const auto inner = [first, m](int64_t p_b, int64_t p_c) -> uint32_t {
			// Rows 1 to c - 1 hold m - 2, m - 3, ... vertices.
			return first + (p_c - 1) * (m - 1) - (p_c - 1) * p_c / 2 + p_b - 1;
		};
		for (int64_t c = 1; c <= m - 2; c++) {
			for (int64_t b = 1; b + c + 1 <= m - 1; b++) {
				_triangle(inner(b, c), inner(b + 1, c), inner(b, c + 1));
				if (b + c + 2 <= m - 1) {
					_triangle(inner(b + 1, c), inner(b + 1, c + 1), inner(b, c + 1));
				}
			}
		}
		// Cut the corners off as a uniform grid does, so no edge reaches from a corner to the inner grid (unless an edge
		// next to one has no vertex to cut at).
		const bool cut = n0 > 1 && n1 > 1 && n2 > 1;
		LocalVector<uint32_t> row;
		row.resize(m - 2);
		for (int k = 0; k < 3; k++) {
			for (int64_t i = 0; i < m - 2; i++) {
				row[i] = k == 0 ? inner(i + 1, 1) : (k == 1 ? inner(m - 2 - i, i + 1) : inner(1, m - 2 - i));
			}
			if (cut) {
				const LocalVector<uint32_t> &before = e[(k + 2) % 3];
				const uint32_t last = before[before.size() - 2];
				const uint32_t corner = e[k][0];
				const uint32_t next = e[k][1];
				// The corner's quad, split by its shorter diagonal.
				if (out->positions[last].distance_squared_to(out->positions[next]) <= out->positions[corner].distance_squared_to(out->positions[row[0]])) {
					_triangle(last, corner, next);
					_triangle(last, next, row[0]);
				} else {
					_triangle(last, corner, row[0]);
					_triangle(corner, next, row[0]);
				}
			}
		}
		for (int k = 0; k < 3; k++) {
			for (int64_t i = 0; i < m - 2; i++) {
				row[i] = k == 0 ? inner(i + 1, 1) : (k == 1 ? inner(m - 2 - i, i + 1) : inner(1, m - 2 - i));
			}
			if (cut) {
				LocalVector<uint32_t> middle;
				for (uint32_t i = 1; i + 1 < e[k].size(); i++) {
					middle.push_back(e[k][i]);
				}
				_stitch(middle, row);
			} else {
				_stitch(e[k], row);
			}
		}
	}

public:
	LocalVector<Point> points;

	Tessellator(const MeshDisplacement::Settings &p_settings, double p_edge_length, uint32_t p_position_count) :
			settings(p_settings), edge_length(p_edge_length) {
		points.resize(p_position_count);
	}

	void add_surface(const Surface &p_surface, Output &r_output) {
		src = &p_surface;
		out = &r_output;
		edge_vertices.clear();
		corner_vertices.resize(p_surface.positions.size());
		for (uint32_t i = 0; i < corner_vertices.size(); i++) {
			corner_vertices[i] = -1;
		}
		for (uint32_t t = 0; t < p_surface.indices.size(); t += 3) {
			const int32_t *v = &p_surface.indices[t];
			for (int k = 0; k < 3; k++) {
				if (corner_vertices[v[k]] < 0) {
					const float one = 1.0f;
					corner_vertices[v[k]] = _add_vertex(&v[k], &one, 1, p_surface.weld[v[k]]);
				}
			}
			_tessellate(v);
		}
		for (uint32_t i = 0; i < out->positions.size(); i++) {
			Point &p = points[out->points[i]];
			const Vector3 &normal = out->normals[i];
			if (p.samples == 0) {
				p.first_normal = normal;
			}
			p.direction += normal;
			p.height += MeshDisplacement::sample_height(settings.height_map, out->uv[i] * p_surface.uv_scale + p_surface.uv_offset);
			p.samples++;
		}
	}
};

template <typename T>
Vector<T> to_vector(const LocalVector<T> &p_from) {
	Vector<T> to;
	to.resize(p_from.size());
	if (p_from.size()) {
		memcpy(to.ptrw(), p_from.ptr(), p_from.size() * sizeof(T));
	}
	return to;
}

} // namespace

float MeshDisplacement::sample_height(const Ref<Image> &p_height_map, const Vector2 &p_uv) {
	const int width = p_height_map->get_width();
	const int height = p_height_map->get_height();
	const double x = (double)p_uv.x * width - 0.5;
	const double y = (double)p_uv.y * height - 0.5;
	const int64_t x0 = (int64_t)Math::floor(x);
	const int64_t y0 = (int64_t)Math::floor(y);
	const float fx = x - x0;
	const float fy = y - y0;
	const int left = Math::posmod(x0, (int64_t)width);
	const int top = Math::posmod(y0, (int64_t)height);
	const int right = (left + 1) % width;
	const int bottom = (top + 1) % height;
	const float upper = Math::lerp(p_height_map->get_pixel(left, top).r, p_height_map->get_pixel(right, top).r, fx);
	const float lower = Math::lerp(p_height_map->get_pixel(left, bottom).r, p_height_map->get_pixel(right, bottom).r, fx);
	return Math::lerp(upper, lower, fy);
}

Error MeshDisplacement::displace(const Ref<ImporterMesh> &p_mesh, const Settings &p_settings, Result &r_result, String &r_error) {
	r_result = Result();
	ERR_FAIL_COND_V(p_mesh.is_null(), ERR_INVALID_PARAMETER);
	if (p_settings.height_map.is_null() || p_settings.height_map->is_empty() || p_settings.height_map->is_compressed()) {
		r_error = "the height map has no readable pixels";
		return ERR_INVALID_PARAMETER;
	}
	if (!(p_settings.edge_length > 0.0f) || p_settings.max_triangles <= 0) {
		r_error = "the edge length and the triangle limit must be above zero";
		return ERR_INVALID_PARAMETER;
	}
	if (p_mesh->get_blend_shape_count() > 0) {
		r_error = "meshes with blend shapes are not supported";
		return ERR_UNAVAILABLE;
	}

	LocalVector<Surface> surfaces;
	HashMap<Vector3, uint32_t> welded;
	bool any = false;
	for (int i = 0; i < p_mesh->get_surface_count(); i++) {
		Surface s;
		s.primitive = p_mesh->get_surface_primitive_type(i);
		s.material = p_mesh->get_surface_material(i);
		s.name = p_mesh->get_surface_name(i);
		s.flags = p_mesh->get_surface_format(i);
		s.arrays = p_mesh->get_surface_arrays(i);
		if (s.arrays[Mesh::ARRAY_BONES].get_type() != Variant::NIL || s.arrays[Mesh::ARRAY_WEIGHTS].get_type() != Variant::NIL) {
			r_error = "skinned meshes are not supported";
			return ERR_UNAVAILABLE;
		}
		if (s.primitive != Mesh::PRIMITIVE_TRIANGLES) {
			surfaces.push_back(s);
			continue;
		}
		s.positions = s.arrays[Mesh::ARRAY_VERTEX];
		s.normals = s.arrays[Mesh::ARRAY_NORMAL];
		s.tangents = s.arrays[Mesh::ARRAY_TANGENT];
		s.uv = s.arrays[Mesh::ARRAY_TEX_UV];
		s.uv2 = s.arrays[Mesh::ARRAY_TEX_UV2];
		s.colors = s.arrays[Mesh::ARRAY_COLOR];
		const int count = s.positions.size();
		if (s.uv.size() != count) {
			r_error = vformat("surface %d has no UVs, which the height map is read with", i);
			return ERR_INVALID_DATA;
		}
		for (int c = 0; c < CUSTOM_CHANNELS; c++) {
			const Variant &custom = s.arrays[Mesh::ARRAY_CUSTOM0 + c];
			if (custom.get_type() == Variant::NIL) {
				continue;
			}
			const int format = (s.flags >> (Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT + c * Mesh::ARRAY_FORMAT_CUSTOM_BITS)) & Mesh::ARRAY_FORMAT_CUSTOM_MASK;
			if (custom.get_type() == Variant::PACKED_FLOAT32_ARRAY) {
				s.custom[c] = custom;
				s.custom_size[c] = s.custom[c].size() / count;
			} else if (format == Mesh::ARRAY_CUSTOM_RGBA8_UNORM) {
				s.custom_bytes[c] = custom;
				s.custom_size[c] = 4;
			} else {
				r_error = vformat("surface %d has a custom channel in a format that cannot be interpolated", i);
				return ERR_UNAVAILABLE;
			}
		}

		const Vector<int> indices = s.arrays[Mesh::ARRAY_INDEX];
		const int index_count = indices.is_empty() ? count : indices.size();
		s.indices.resize(index_count - index_count % 3);
		for (uint32_t k = 0; k < s.indices.size(); k++) {
			s.indices[k] = indices.is_empty() ? k : indices[k];
			ERR_FAIL_INDEX_V(s.indices[k], count, ERR_INVALID_DATA);
		}

		s.weld.resize(count);
		for (int v = 0; v < count; v++) {
			const uint32_t *found = welded.getptr(s.positions[v]);
			if (found) {
				s.weld[v] = *found;
			} else {
				s.weld[v] = welded.size();
				welded.insert(s.positions[v], s.weld[v]);
			}
		}

		if (s.normals.size() != count) {
			// Summed by position, so a mesh without normals is displaced as a smooth one.
			LocalVector<Vector3> sums;
			sums.resize_initialized(welded.size());
			for (uint32_t t = 0; t < s.indices.size(); t += 3) {
				const Vector3 &a = s.positions[s.indices[t]];
				const Vector3 face = (a - s.positions[s.indices[t + 2]]).cross(a - s.positions[s.indices[t + 1]]);
				for (int k = 0; k < 3; k++) {
					sums[s.weld[s.indices[t + k]]] += face;
				}
			}
			s.normals.resize(count);
			for (int v = 0; v < count; v++) {
				s.normals.write[v] = sums[s.weld[v]].normalized();
			}
		}
		if (s.tangents.size() != count * 4) {
			s.tangents.clear();
		}

		// The height map lines up with the other maps of the material, tiled and offset as they are.
		const BaseMaterial3D *base = Object::cast_to<BaseMaterial3D>(s.material.ptr());
		if (base) {
			const Vector3 scale = base->get_uv1_scale();
			const Vector3 offset = base->get_uv1_offset();
			s.uv_scale = Vector2(scale.x, scale.y);
			s.uv_offset = Vector2(offset.x, offset.y);
		}
		any = any || !s.indices.is_empty();
		surfaces.push_back(s);
	}
	if (!any) {
		r_error = "it has no triangles";
		return ERR_INVALID_DATA;
	}

	double edge_length = p_settings.edge_length;
	int64_t triangles = count_triangles(surfaces, edge_length);
	r_result.wanted_triangles = triangles;
	while (triangles > p_settings.max_triangles) {
		const double longer = edge_length * MAX(1.02, Math::sqrt((double)triangles / p_settings.max_triangles));
		const int64_t fewer = count_triangles(surfaces, longer);
		r_result.capped = true;
		edge_length = longer;
		if (fewer == triangles && longer > 1e6) {
			break; // The mesh as it is already has more triangles than the limit.
		}
		triangles = fewer;
	}
	r_result.edge_length = edge_length;

	Tessellator tessellator(p_settings, edge_length, welded.size());
	LocalVector<Output> outputs;
	outputs.resize(surfaces.size());
	for (uint32_t i = 0; i < surfaces.size(); i++) {
		if (surfaces[i].primitive == Mesh::PRIMITIVE_TRIANGLES) {
			tessellator.add_surface(surfaces[i], outputs[i]);
		}
	}

	// Move the vertices. Everything at one point moves by the same amount in the same direction: watertight.
	LocalVector<Point> &points = tessellator.points;
	for (Point &p : points) {
		if (p.samples == 0) {
			continue;
		}
		p.direction = p.direction.length_squared() > 1e-8f ? p.direction.normalized() : p.first_normal;
		p.direction *= (float)(p.height / p.samples - p_settings.mid_level) * p_settings.scale;
	}
	for (Output &o : outputs) {
		for (uint32_t v = 0; v < o.positions.size(); v++) {
			o.positions[v] += points[o.points[v]].direction;
		}
	}

	// New normals from the displaced triangles, shared across UV seams and across surfaces.
	LocalVector<SmoothingGroup> groups;
	for (Output &o : outputs) {
		o.smoothing.resize(o.positions.size());
		for (uint32_t v = 0; v < o.positions.size(); v++) {
			Point &p = points[o.points[v]];
			int32_t g = p.first_smoothing;
			while (g >= 0 && groups[g].normal_before.dot(o.normals[v]) < 0.95f) {
				g = groups[g].next;
			}
			if (g < 0) {
				SmoothingGroup group;
				group.normal_before = o.normals[v];
				group.next = p.first_smoothing;
				g = groups.size();
				groups.push_back(group);
				p.first_smoothing = g;
			}
			o.smoothing[v] = g;
		}
		for (uint32_t t = 0; t < o.indices.size(); t += 3) {
			const Vector3 &a = o.positions[o.indices[t]];
			const Vector3 face = (a - o.positions[o.indices[t + 2]]).cross(a - o.positions[o.indices[t + 1]]);
			for (int k = 0; k < 3; k++) {
				groups[o.smoothing[o.indices[t + k]]].normal += face;
			}
		}
	}
	for (Output &o : outputs) {
		for (uint32_t v = 0; v < o.positions.size(); v++) {
			const Vector3 &sum = groups[o.smoothing[v]].normal;
			if (sum.length_squared() > 1e-20f) {
				o.normals[v] = sum.normalized();
			}
			if (!o.tangents.is_empty()) {
				float *t = &o.tangents[v * 4];
				Vector3 tangent(t[0], t[1], t[2]);
				tangent -= o.normals[v] * o.normals[v].dot(tangent);
				tangent = tangent.length_squared() > 1e-12f ? tangent.normalized() : o.normals[v].get_any_perpendicular();
				for (int k = 0; k < 3; k++) {
					t[k] = tangent[k];
				}
			}
		}
	}

	const bool several = surfaces.size() > 1;
	p_mesh->clear();
	for (uint32_t i = 0; i < surfaces.size(); i++) {
		Surface &s = surfaces[i];
		Output &o = outputs[i];
		Array arrays = s.arrays;
		uint64_t flags = s.flags;
		if (s.primitive == Mesh::PRIMITIVE_TRIANGLES) {
			arrays = Array();
			arrays.resize(Mesh::ARRAY_MAX);
			arrays[Mesh::ARRAY_VERTEX] = to_vector(o.positions);
			arrays[Mesh::ARRAY_NORMAL] = to_vector(o.normals);
			arrays[Mesh::ARRAY_TEX_UV] = to_vector(o.uv);
			if (!o.tangents.is_empty()) {
				arrays[Mesh::ARRAY_TANGENT] = to_vector(o.tangents);
			}
			if (!o.uv2.is_empty()) {
				arrays[Mesh::ARRAY_TEX_UV2] = to_vector(o.uv2);
			}
			if (!o.colors.is_empty()) {
				arrays[Mesh::ARRAY_COLOR] = to_vector(o.colors);
			}
			for (int c = 0; c < CUSTOM_CHANNELS; c++) {
				if (!o.custom[c].is_empty()) {
					arrays[Mesh::ARRAY_CUSTOM0 + c] = to_vector(o.custom[c]);
				} else if (!o.custom_bytes[c].is_empty()) {
					arrays[Mesh::ARRAY_CUSTOM0 + c] = to_vector(o.custom_bytes[c]);
				}
			}
			arrays[Mesh::ARRAY_INDEX] = to_vector(o.indices);
			r_result.triangles += o.indices.size() / 3;
			r_result.vertices += o.positions.size();
			// Compression quantizes positions inside each surface's own box, which would open hairline cracks between them.
			if (several) {
				flags &= ~(uint64_t)Mesh::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
			}
		}
		p_mesh->add_surface(s.primitive, arrays, TypedArray<Array>(), Dictionary(), s.material, s.name, flags);
	}
	return OK;
}
