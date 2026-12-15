/**************************************************************************/
/*  test_terrain.h                                                        */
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

#include "../heightmap_terrain_3d.h"
#include "../terrain_layer.h"

#include "scene/3d/physics/static_body_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"

namespace TestTerrain {

static Ref<ImageTexture> _make_heightmap(int p_w, int p_h, float p_slope_x, float p_slope_z) {
	Vector<uint8_t> bytes;
	bytes.resize(p_w * p_h * sizeof(float));
	float *f = reinterpret_cast<float *>(bytes.ptrw());
	for (int y = 0; y < p_h; y++) {
		for (int x = 0; x < p_w; x++) {
			f[y * p_w + x] = x * p_slope_x + y * p_slope_z;
		}
	}
	return ImageTexture::create_from_image(Image::create_from_data(p_w, p_h, false, Image::FORMAT_RF, bytes));
}

TEST_CASE("[SceneTree][HeightmapTerrain3D] Height and normal queries follow the heightmap") {
	HeightmapTerrain3D *terrain = memnew(HeightmapTerrain3D);
	terrain->set_collision_enabled(false);
	terrain->set_texel_size(2.0);
	terrain->set_height_scale(1.0);
	terrain->set_heightmap(_make_heightmap(17, 9, 0.5f, 0.25f));
	SceneTree::get_singleton()->get_root()->add_child(terrain);

	// 17x9 texels at 2 m: 32 m by 16 m, centred on the node.
	CHECK(terrain->get_terrain_size().is_equal_approx(Vector2(32, 16)));
	// The corner texel (0, 0) sits at (-16, -8) and holds 0; texel (16, 8) holds 16 * 0.5 + 8 * 0.25 = 10.
	CHECK(terrain->get_height_at(Vector3(-16, 0, -8)) == doctest::Approx(0.0));
	CHECK(terrain->get_height_at(Vector3(16, 0, 8)) == doctest::Approx(10.0));
	// A plane is reproduced between texels: texel (8.65, 2.95) holds 8.65 * 0.5 + 2.95 * 0.25.
	CHECK(terrain->get_height_at(Vector3(1.3, 0, -2.1)) == doctest::Approx(5.0625).epsilon(0.001));
	CHECK(terrain->get_height_range().is_equal_approx(Vector2(0, 10)));

	const Vector3 n = terrain->get_normal_at(Vector3(0, 0, 0));
	const Vector3 expected = Vector3(-0.25, 1.0, -0.125).normalized();
	CHECK(n.distance_to(expected) < 0.02);

	CHECK(terrain->is_position_inside(Vector3(0, 0, 0)));
	CHECK_FALSE(terrain->is_position_inside(Vector3(40, 0, 0)));
	// Outside the map the height holds the edge value.
	CHECK(terrain->get_height_at(Vector3(100, 0, 8)) == doctest::Approx(10.0));

	// The node's position moves the terrain.
	terrain->set_position(Vector3(10, 100, 0));
	CHECK(terrain->get_height_at(Vector3(26, 0, 8)) == doctest::Approx(110.0));

	memdelete(terrain);
}

TEST_CASE("[SceneTree][HeightmapTerrain3D] Layer rules weigh height and slope") {
	Ref<TerrainLayer> layer;
	layer.instantiate();
	CHECK(layer->evaluate_rule(10.0, 10.0, 0.5) == doctest::Approx(0.0)); // Rules are off by default.
	layer->set_rule_enabled(true);
	layer->set_min_height(0.0);
	layer->set_max_height(100.0);
	layer->set_height_falloff(10.0);
	layer->set_min_slope(0.0);
	layer->set_max_slope(30.0);
	layer->set_slope_falloff(5.0);
	layer->set_rule_noise(0.0);
	CHECK(layer->evaluate_rule(50.0, 10.0, 0.5) == doctest::Approx(1.0));
	CHECK(layer->evaluate_rule(150.0, 10.0, 0.5) == doctest::Approx(0.0));
	CHECK(layer->evaluate_rule(50.0, 60.0, 0.5) == doctest::Approx(0.0));
	const float edge = layer->evaluate_rule(105.0, 10.0, 0.5);
	CHECK(edge > 0.0f);
	CHECK(edge < 1.0f);
}

TEST_CASE("[SceneTree][HeightmapTerrain3D] Collision follows the heightmap") {
	HeightmapTerrain3D *terrain = memnew(HeightmapTerrain3D);
	terrain->set_texel_size(4.0);
	terrain->set_height_scale(1.0);
	terrain->set_heightmap(_make_heightmap(33, 33, 1.0f, 0.0f));
	terrain->set_collision_downsample(2);
	SceneTree::get_singleton()->get_root()->add_child(terrain);
	// Collision is built in the first update.
	terrain->notification(Node::NOTIFICATION_INTERNAL_PROCESS);
	StaticBody3D *body = terrain->get_collision_body();
	REQUIRE(body != nullptr);
	CHECK(body->get_collision_layer() == 1);
	memdelete(terrain);
}

// The clipmap's rings must tile: every ring plus the footprint of the finer ring inside it covers the ring's outer square
// exactly once, wherever the camera is. A gap is a crack, an overlap is a double-drawn strip.
static void _check_tiling(int p_block, int p_levels, const Vector2 &p_cam) {
	LocalVector<HeightmapTerrain3D::LayoutPiece> layout;
	HeightmapTerrain3D::compute_layout(p_block, p_levels, p_cam, layout);
	const int m = p_block;
	for (int level = 1; level < p_levels; level++) {
		const float cell = float(1 << level);
		const float fine_cell = cell * 0.5f;
		// The ring's outer square, in cells of this level around the corner of the finest ring piece.
		Vector2 outer_lo(1e30f, 1e30f);
		Vector2 outer_hi(-1e30f, -1e30f);
		LocalVector<HeightmapTerrain3D::LayoutPiece> mine;
		LocalVector<HeightmapTerrain3D::LayoutPiece> finer;
		for (const HeightmapTerrain3D::LayoutPiece &p : layout) {
			if (p.level == level) {
				mine.push_back(p);
				outer_lo = outer_lo.min(p.origin);
				outer_hi = outer_hi.max(p.origin + Vector2(p.w, p.h) * cell);
			} else if (p.level == level - 1) {
				finer.push_back(p);
			}
		}
		CHECK(outer_hi.x - outer_lo.x == doctest::Approx(4.0f * m * cell));
		CHECK(outer_hi.y - outer_lo.y == doctest::Approx(4.0f * m * cell));
		const int side = 4 * m;
		Vector<int> count;
		count.resize(side * side);
		count.fill(0);
		for (const HeightmapTerrain3D::LayoutPiece &p : mine) {
			const Vector2 rel = (p.origin - outer_lo) / cell;
			// Pieces start on this level's lattice.
			CHECK(Math::is_equal_approx(rel.x, Math::round(rel.x)));
			CHECK(Math::is_equal_approx(rel.y, Math::round(rel.y)));
			for (int z = 0; z < p.h; z++) {
				for (int x = 0; x < p.w; x++) {
					const int cx = int(Math::round(rel.x)) + x;
					const int cz = int(Math::round(rel.y)) + z;
					REQUIRE(cx >= 0);
					REQUIRE(cx < side);
					REQUIRE(cz >= 0);
					REQUIRE(cz < side);
					count.write[cz * side + cx]++;
				}
			}
		}
		// The finer ring's square is the hole.
		Vector2 hole_lo(1e30f, 1e30f);
		Vector2 hole_hi(-1e30f, -1e30f);
		for (const HeightmapTerrain3D::LayoutPiece &p : finer) {
			hole_lo = hole_lo.min(p.origin);
			hole_hi = hole_hi.max(p.origin + Vector2(p.w, p.h) * fine_cell);
		}
		CHECK(hole_hi.x - hole_lo.x == doctest::Approx(2.0f * m * cell));
		const Vector2 hole_rel = (hole_lo - outer_lo) / cell;
		const int hx = int(Math::round(hole_rel.x));
		const int hz = int(Math::round(hole_rel.y));
		CHECK(Math::is_equal_approx(hole_rel.x, real_t(hx)));
		CHECK(Math::is_equal_approx(hole_rel.y, real_t(hz)));
		int gaps = 0;
		int overlaps = 0;
		for (int z = 0; z < side; z++) {
			for (int x = 0; x < side; x++) {
				const bool in_hole = x >= hx && x < hx + 2 * m && z >= hz && z < hz + 2 * m;
				const int c = count[z * side + x];
				if (in_hole) {
					overlaps += c != 0 ? 1 : 0;
				} else {
					gaps += c == 0 ? 1 : 0;
					overlaps += c > 1 ? 1 : 0;
				}
			}
		}
		CHECK_MESSAGE(gaps == 0, "gaps at level ", level, " camera ", p_cam);
		CHECK_MESSAGE(overlaps == 0, "overlaps at level ", level, " camera ", p_cam);
	}
}

// The shader is text inside the C++ source: a C++-only edit to it (an MSVC sweep once gave its arrays "= {}") compiles and passes every
// other test while the terrain draws nothing. Each layer count changes the text, so check the plain one and one with layers.
TEST_CASE("[HeightmapTerrain3D] The shader compiles") {
	for (int layer_count = 0; layer_count <= 2; layer_count += 2) {
		HeightmapTerrain3D *terrain = memnew(HeightmapTerrain3D);
		TypedArray<TerrainLayer> layers;
		for (int i = 0; i < layer_count; i++) {
			Ref<TerrainLayer> layer;
			layer.instantiate();
			layers.push_back(layer);
		}
		terrain->set_layers(layers);
		const String code = terrain->get_shader_code();
		CHECK(code.contains("shader_type spatial;"));
		ErrorDetector errors;
		Ref<Shader> shader; // a Shader resource, as the terrain's material uses: it runs the preprocessor the text's #defines need
		shader.instantiate();
		shader->set_code(code);
		shader->get_rid(); // made on the first ask
		CHECK_MESSAGE(!errors.has_error, vformat("The terrain shader with %d layers does not compile.", layer_count));
		memdelete(terrain);
	}
}

TEST_CASE("[HeightmapTerrain3D] The clipmap rings tile without gaps or overlaps") {
	const int blocks[2] = { 4, 8 };
	const Vector2 cameras[] = {
		Vector2(0, 0), Vector2(0.4f, 0.4f), Vector2(1.01f, 0.2f), Vector2(1.99f, 3.01f), Vector2(13.7f, 29.3f),
		Vector2(1000.5f, 2047.9f), Vector2(-77.7f, 513.2f), Vector2(4095.99f, 4095.01f), Vector2(3.0f, 3.0f), Vector2(7.5f, 15.5f)
	};
	for (const int block : blocks) {
		for (const Vector2 &cam : cameras) {
			_check_tiling(block, 6, cam);
		}
	}
}

} // namespace TestTerrain
