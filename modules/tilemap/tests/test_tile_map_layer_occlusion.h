/**************************************************************************/
/*  test_tile_map_layer_occlusion.h                                       */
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

#include "../tile_map_layer.h"

#include "core/math/geometry_2d.h"
#include "core/math/random_pcg.h"
#include "scene/2d/light_occluder_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

namespace TestTileMapLayerOcclusion {

// Area of a polygon, always positive.
static real_t polygon_area(const Vector<Vector2> &p_polygon) {
	real_t sum = 0;
	for (int i = 0; i < p_polygon.size(); i++) {
		const Vector2 &a = p_polygon[i];
		const Vector2 &b = p_polygon[(i + 1) % p_polygon.size()];
		sum += a.x * b.y - b.x * a.y;
	}
	return Math::abs(sum) / 2;
}

// A square of p_size starting at p_origin, wound clockwise (on screen) unless p_reverse.
static Vector<Vector2> square(const Vector2 &p_origin, real_t p_size, bool p_reverse = false) {
	Vector<Vector2> points;
	points.push_back(p_origin);
	points.push_back(p_origin + Vector2(p_size, 0));
	points.push_back(p_origin + Vector2(p_size, p_size));
	points.push_back(p_origin + Vector2(0, p_size));
	if (p_reverse) {
		points.reverse();
	}
	return points;
}

// Net area of a merge result: outer outlines count, holes (wound the other way) are taken off.
static real_t merged_area(const Vector<Vector<Vector2>> &p_merged, bool p_outer_clockwise) {
	real_t area = 0;
	for (const Vector<Vector2> &polygon : p_merged) {
		const bool outer = Geometry2D::is_polygon_clockwise(polygon) == p_outer_clockwise;
		area += outer ? polygon_area(polygon) : -polygon_area(polygon);
	}
	return area;
}

// The merged outline of a set of occupied unit cells (scaled by p_cell) must run exactly along the boundary of the set:
// no edge inside it, none missing. Checks every edge's midpoint has one occupied and one empty side, and that the edge
// lengths add up to the perimeter of the set counted from the cells.
static void check_outline_matches_cells(const Vector<Vector<Vector2>> &p_merged, const HashSet<Vector2i> &p_cells, real_t p_cell) {
	auto occupied = [&](const Vector2 &p_point) {
		return p_cells.has(Vector2i(Math::floor(p_point.x / p_cell), Math::floor(p_point.y / p_cell)));
	};

	real_t outline_length = 0;
	for (const Vector<Vector2> &polygon : p_merged) {
		for (int i = 0; i < polygon.size(); i++) {
			const Vector2 &a = polygon[i];
			const Vector2 &b = polygon[(i + 1) % polygon.size()];
			const Vector2 mid = (a + b) / 2;
			const Vector2 normal = (b - a).normalized().orthogonal();
			CHECK_MESSAGE(Math::is_zero_approx(Math::abs(normal.x) * Math::abs(normal.y)), "Edges stay axis aligned.");
			const bool side_a = occupied(mid + normal * (p_cell * 0.25));
			const bool side_b = occupied(mid - normal * (p_cell * 0.25));
			CHECK_MESSAGE(side_a != side_b, "Every edge of the merged outline is on the boundary of the set, none inside it.");
			outline_length += (b - a).length();
		}
	}

	real_t expected_length = 0;
	for (const Vector2i &cell : p_cells) {
		for (const Vector2i &n : { Vector2i(1, 0), Vector2i(-1, 0), Vector2i(0, 1), Vector2i(0, -1) }) {
			if (!p_cells.has(cell + n)) {
				expected_length += p_cell;
			}
		}
	}
	CHECK(outline_length == doctest::Approx(expected_length));
}

TEST_CASE("[TileMapLayer][Occlusion] merge_occluder_polygons") {
	const real_t s = 16;

	SUBCASE("Nothing in, nothing out") {
		CHECK(TileMapLayer::merge_occluder_polygons(Vector<Vector<Vector2>>(), true).is_empty());
		Vector<Vector<Vector2>> degenerate;
		degenerate.push_back(Vector<Vector2>());
		CHECK(TileMapLayer::merge_occluder_polygons(degenerate, true).is_empty());
	}

	SUBCASE("A row of tiles becomes one rectangle of four points") {
		Vector<Vector<Vector2>> squares;
		for (int x = 0; x < 6; x++) {
			squares.push_back(square(Vector2(x * s, 0), s));
		}
		Vector<Vector<Vector2>> merged = TileMapLayer::merge_occluder_polygons(squares, true);
		REQUIRE(merged.size() == 1);
		CHECK(merged[0].size() == 4);
		CHECK(polygon_area(merged[0]) == doctest::Approx(6 * s * s));
		CHECK(Geometry2D::is_polygon_clockwise(merged[0]));
	}

	SUBCASE("A solid block becomes one rectangle") {
		Vector<Vector<Vector2>> squares;
		for (int y = 0; y < 16; y++) {
			for (int x = 0; x < 16; x++) {
				squares.push_back(square(Vector2(x * s, y * s), s));
			}
		}
		Vector<Vector<Vector2>> merged = TileMapLayer::merge_occluder_polygons(squares, false);
		REQUIRE(merged.size() == 1);
		CHECK(merged[0].size() == 4);
		CHECK(polygon_area(merged[0]) == doctest::Approx(256 * s * s));
		CHECK_FALSE(Geometry2D::is_polygon_clockwise(merged[0]));
	}

	SUBCASE("A ring keeps its hole, wound the other way") {
		Vector<Vector<Vector2>> squares;
		HashSet<Vector2i> cells;
		for (int y = 0; y < 3; y++) {
			for (int x = 0; x < 3; x++) {
				if (x == 1 && y == 1) {
					continue;
				}
				squares.push_back(square(Vector2(x * s, y * s), s));
				cells.insert(Vector2i(x, y));
			}
		}
		Vector<Vector<Vector2>> merged = TileMapLayer::merge_occluder_polygons(squares, true);
		REQUIRE(merged.size() == 2);
		CHECK(merged[0].size() == 4);
		CHECK(merged[1].size() == 4);
		CHECK(Geometry2D::is_polygon_clockwise(merged[0]) != Geometry2D::is_polygon_clockwise(merged[1]));
		CHECK(merged_area(merged, true) == doctest::Approx(8 * s * s));
		check_outline_matches_cells(merged, cells, s);
	}

	SUBCASE("Tiles that only touch at a corner stay two shapes, edge neighbors join") {
		Vector<Vector<Vector2>> squares;
		squares.push_back(square(Vector2(0, 0), s));
		squares.push_back(square(Vector2(s, s), s));
		CHECK(TileMapLayer::merge_occluder_polygons(squares, true).size() == 2);
		squares.push_back(square(Vector2(s, 0), s));
		Vector<Vector<Vector2>> merged = TileMapLayer::merge_occluder_polygons(squares, true);
		REQUIRE(merged.size() == 1);
		CHECK(merged[0].size() == 6); // An L: the shared edges are gone and so are the collinear points.
		CHECK(polygon_area(merged[0]) == doctest::Approx(3 * s * s));
	}

	SUBCASE("Overlapping polygons of any winding are unioned") {
		Vector<Vector<Vector2>> squares;
		squares.push_back(square(Vector2(0, 0), s));
		squares.push_back(square(Vector2(s / 2, 0), s, true));
		Vector<Vector<Vector2>> merged = TileMapLayer::merge_occluder_polygons(squares, true);
		REQUIRE(merged.size() == 1);
		CHECK(polygon_area(merged[0]) == doctest::Approx(1.5 * s * s));
	}

	SUBCASE("Random occupancy: the outline is exactly the boundary of the cells, whichever way it winds") {
		RandomPCG rng(1234);
		for (int round = 0; round < 40; round++) {
			HashSet<Vector2i> cells;
			Vector<Vector<Vector2>> squares;
			for (int y = 0; y < 10; y++) {
				for (int x = 0; x < 10; x++) {
					if (rng.randf() < 0.6) {
						cells.insert(Vector2i(x, y));
						squares.push_back(square(Vector2(x * s, y * s), s, rng.randf() < 0.5));
					}
				}
			}
			const bool clockwise = round % 2 == 0;
			Vector<Vector<Vector2>> merged = TileMapLayer::merge_occluder_polygons(squares, clockwise);
			CHECK(merged_area(merged, clockwise) == doctest::Approx(cells.size() * s * s));
			check_outline_matches_cells(merged, cells, s);
		}
	}
}

// A tile set with one 16 x 16 tile (a square occluder filling it) and one occlusion layer.
static Ref<TileSet> make_tile_set(OccluderPolygon2D::CullMode p_cull_mode = OccluderPolygon2D::CULL_DISABLED, bool p_closed = true) {
	Ref<Image> image = Image::create_empty(32, 16, false, Image::FORMAT_RGBA8);
	image->fill(Color(1, 1, 1));
	Ref<TileSetAtlasSource> source;
	source.instantiate();
	source->set_texture(ImageTexture::create_from_image(image));
	source->set_texture_region_size(Vector2i(16, 16));
	source->create_tile(Vector2i(0, 0));
	source->create_tile(Vector2i(1, 0));

	Ref<TileSet> tile_set;
	tile_set.instantiate();
	tile_set->set_tile_size(Vector2i(16, 16));
	tile_set->add_occlusion_layer();
	tile_set->add_source(source);

	for (int i = 0; i < 2; i++) {
		TileData *tile_data = source->get_tile_data(Vector2i(i, 0), 0);
		tile_data->add_occluder_polygon(0);
		Ref<OccluderPolygon2D> polygon;
		polygon.instantiate();
		PackedVector2Array points;
		points.push_back(Vector2(-8, -8));
		points.push_back(Vector2(8, -8));
		points.push_back(Vector2(8, 8));
		points.push_back(Vector2(-8, 8));
		polygon->set_polygon(points);
		polygon->set_cull_mode(p_cull_mode);
		// The second tile is an open polyline: nothing to merge.
		polygon->set_closed(i == 0 ? p_closed : false);
		tile_data->set_occluder_polygon(0, 0, polygon);
	}
	return tile_set;
}

TEST_CASE("[SceneTree][TileMapLayer][Occlusion] occlusion_merge") {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_tile_set(make_tile_set());
	layer->set_physics_quadrant_size(4);
	SceneTree::get_singleton()->get_root()->add_child(layer);

	auto fill = [&](int p_x0, int p_y0, int p_w, int p_h, int p_tile = 0) {
		for (int y = p_y0; y < p_y0 + p_h; y++) {
			for (int x = p_x0; x < p_x0 + p_w; x++) {
				layer->set_cell(Vector2i(x, y), 0, Vector2i(p_tile, 0));
			}
		}
	};

	SUBCASE("Off by default, one occluder per tile") {
		CHECK_FALSE(layer->is_occlusion_merge());
		fill(0, 0, 4, 4);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 16);
	}

	SUBCASE("A quadrant of solid tiles is one occluder") {
		layer->set_occlusion_merge(true);
		fill(0, 0, 4, 4);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 1);
	}

	SUBCASE("Quadrants are merged on their own") {
		layer->set_occlusion_merge(true);
		fill(0, 0, 8, 1);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 2);
		// A larger quadrant merges across.
		layer->set_physics_quadrant_size(16);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 1);
	}

	SUBCASE("Edits rebuild only what changed and keep the result right") {
		layer->set_occlusion_merge(true);
		fill(0, 0, 4, 4);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 1);

		layer->erase_cell(Vector2i(1, 1)); // A hole.
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 2);

		layer->set_cell(Vector2i(1, 1), 0, Vector2i(0, 0));
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 1);

		fill(4, 0, 1, 1); // A tile in the next quadrant.
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 2);

		layer->clear();
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 0);
	}

	SUBCASE("Switching the property back and forth") {
		fill(0, 0, 4, 4);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 16);
		layer->set_occlusion_merge(true);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 1);
		layer->set_occlusion_merge(false);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 16);
		layer->set_occlusion_merge(true);
		layer->set_occlusion_enabled(false);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 0);
		layer->set_occlusion_enabled(true);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 1);
	}

	SUBCASE("Open polylines are not merged") {
		layer->set_occlusion_merge(true);
		fill(0, 0, 2, 1, 1);
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 2);
	}

	SUBCASE("Flipped tiles merge as well") {
		layer->set_occlusion_merge(true);
		for (int x = 0; x < 4; x++) {
			layer->set_cell(Vector2i(x, 0), 0, Vector2i(0, 0), x % 2 ? TileSetAtlasSource::TRANSFORM_FLIP_H : 0);
		}
		layer->update_internals();
		CHECK(layer->get_occluder_count() == 1);
	}

	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][Occlusion] occlusion_merge keeps cull modes apart") {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_tile_set(make_tile_set(OccluderPolygon2D::CULL_CLOCKWISE));
	layer->set_occlusion_merge(true);
	SceneTree::get_singleton()->get_root()->add_child(layer);
	for (int x = 0; x < 4; x++) {
		layer->set_cell(Vector2i(x, 0), 0, Vector2i(0, 0));
	}
	layer->update_internals();
	CHECK(layer->get_occluder_count() == 1);
	memdelete(layer);
}

} // namespace TestTileMapLayerOcclusion
