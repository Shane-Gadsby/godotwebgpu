/**************************************************************************/
/*  test_metahuman_hair_look.h                                            */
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

#include "tests/test_macros.h"

#ifdef TOOLS_ENABLED

#include "modules/metahuman/editor/metahuman_hair.h"

namespace TestMetaHumanHairLook {

// Adds a curve of p_points points from p_at(0) to p_at(1).
template <typename F>
void add_curve(MetaHumanGroom &r_groom, int p_points, F p_at) {
	if (r_groom.curve_offsets.is_empty()) {
		r_groom.curve_offsets.push_back(0);
	}
	for (int i = 0; i < p_points; i++) {
		r_groom.points.push_back(p_at(float(i) / (p_points - 1)));
		r_groom.widths.push_back(0.0001);
	}
	r_groom.curve_offsets.push_back(r_groom.points.size());
	r_groom.is_guide.push_back(0);
}

TEST_CASE("[MetaHuman] Beards and moustaches are not taken for scalp hair or dropped") {
	using namespace MetaHumanHair;
	CHECK(groom_kind("hair", "hair") == GROOM_SCALP);
	CHECK(groom_kind("Eyebrows", "") == GROOM_EYEBROWS);
	CHECK(groom_kind("beard", "beard") == GROOM_BEARD);
	CHECK(groom_kind("Mustache", "") == GROOM_MUSTACHE);
	CHECK(groom_kind("facial_hair", "moustache") == GROOM_MUSTACHE);
	CHECK(groom_kind("facial_hair", "") == GROOM_BEARD);
	CHECK(groom_kind("sideburns", "") == GROOM_UNKNOWN);
}

TEST_CASE("[MetaHuman] The groom's mask channels are not painted as hair colour") {
	MetaHumanGroom groom;
	CHECK_FALSE(MetaHumanHair::groom_color_is_color(groom));
	// MetaHuman's scalp groom: red and green from 0 to 1, no blue.
	groom.colors.push_back(Color(0, 0, 0));
	groom.colors.push_back(Color(1, 0.97, 0));
	CHECK_FALSE(MetaHumanHair::groom_color_is_color(groom));
	// Its brows and lashes: plain white.
	groom.colors[0] = Color(1, 1, 1);
	groom.colors[1] = Color(1, 1, 1);
	CHECK_FALSE(MetaHumanHair::groom_color_is_color(groom));
	groom.colors[0] = Color(0.2, 0.1, 0.05);
	groom.colors[1] = Color(0.3, 0.15, 0.07);
	CHECK(MetaHumanHair::groom_color_is_color(groom));
}

TEST_CASE("[MetaHuman] A curly strand gets more points than a straight one") {
	MetaHumanGroom groom;
	add_curve(groom, 64, [](float t) { return Vector3(0, -0.2 * t, 0); });
	add_curve(groom, 64, [](float t) { return Vector3(0.01 * Math::sin(t * 25.0f), -0.2 * t, 0.01 * Math::cos(t * 25.0f)); });
	LocalVector<Vector3> straight, curl;
	LocalVector<float> widths;
	LocalVector<Color> colors;
	MetaHumanHair::resample_strand(groom, 0, 10, straight, widths, colors);
	MetaHumanHair::resample_strand(groom, 1, 10, curl, widths, colors);
	CHECK(straight.size() == 4);
	CHECK(curl.size() > 16);
	CHECK(curl.size() <= 20);
	CHECK(curl[0].is_equal_approx(groom.points[64]));
	CHECK(curl[curl.size() - 1].is_equal_approx(groom.points[127]));
}

TEST_CASE("[MetaHuman] Fuzz is built through three of each curve's points, its ends among them") {
	MetaHumanGroom groom;
	// Six points, as the fuzz groom has.
	add_curve(groom, 6, [](float t) { return Vector3(0, -0.002 * t, 0.0002 * t * t); });
	Array skin;
	skin.resize(Mesh::ARRAY_MAX);
	skin[Mesh::ARRAY_VERTEX] = PackedVector3Array({ Vector3(0, 0, 0), Vector3(0.2, 0, 0), Vector3(0, 0, 0.1) });
	skin[Mesh::ARRAY_NORMAL] = PackedVector3Array({ Vector3(0, 1, 0), Vector3(0, 1, 0), Vector3(0, 1, 0) });
	PackedInt32Array skin_bones;
	PackedFloat32Array skin_weights;
	for (int i = 0; i < 24; i++) {
		skin_bones.push_back(0);
		skin_weights.push_back(i % 8 == 0 ? 1.0f : 0.0f);
	}
	skin[Mesh::ARRAY_BONES] = skin_bones;
	skin[Mesh::ARRAY_WEIGHTS] = skin_weights;
	MetaHumanSkinSurface surface;
	surface.set_from_arrays(skin);
	REQUIRE_FALSE(surface.is_empty());

	MetaHumanHair::StrandSettings settings;
	Array all;
	Array three;
	float max_width = 0.0f;
	REQUIRE(MetaHumanHair::build_strands(groom, surface, settings, all, max_width));
	settings.kept_points = 3;
	REQUIRE(MetaHumanHair::build_strands(groom, surface, settings, three, max_width));
	const PackedVector3Array full = all[Mesh::ARRAY_VERTEX];
	const PackedVector3Array kept = three[Mesh::ARRAY_VERTEX];
	REQUIRE(full.size() == 12);
	REQUIRE(kept.size() == 6);
	CHECK(PackedInt32Array(three[Mesh::ARRAY_INDEX]).size() == 12);
	CHECK(kept[0] == full[0]);
	CHECK(kept[2] == full[4]);
	CHECK(kept[4] == full[10]);
}

TEST_CASE("[MetaHuman] Strands carry the way out of the hair and the light that reaches them") {
	// A block of strands running down, 5 cm deep in Z.
	MetaHumanGroom groom;
	for (int x = 0; x <= 40; x++) {
		for (int z = 0; z <= 25; z++) {
			add_curve(groom, 8, [x, z](float t) { return Vector3(x * 0.002, -0.08 * t, z * 0.002); });
		}
	}
	MetaHumanHair::HairVolume volume;
	volume.build(groom);
	REQUIRE_FALSE(volume.is_empty());
	const Vector3 front(0.04, -0.04, 0.05);
	const Vector3 middle(0.04, -0.04, 0.025);
	CHECK(volume.outward(front).z > 0.8);
	const float front_light = volume.light_at(front, volume.outward(front));
	const float middle_light = volume.light_at(middle, Vector3(0, 0, 1));
	CHECK(front_light > 0.6);
	CHECK(middle_light < front_light * 0.6f);
}

TEST_CASE("[MetaHuman] The strand sets are nested in the order the strands are thinned in") {
	MetaHumanGroom groom;
	for (int i = 0; i < 2000; i++) {
		add_curve(groom, 4, [i](float t) { return Vector3(i * 0.0001, -0.05 * t, 0); });
	}
	Array skin;
	skin.resize(Mesh::ARRAY_MAX);
	skin[Mesh::ARRAY_VERTEX] = PackedVector3Array({ Vector3(0, 0, 0), Vector3(0.2, 0, 0), Vector3(0, 0, 0.1) });
	skin[Mesh::ARRAY_NORMAL] = PackedVector3Array({ Vector3(0, 1, 0), Vector3(0, 1, 0), Vector3(0, 1, 0) });
	// Eight influences a vertex, as the DNA meshes come.
	PackedInt32Array skin_bones;
	PackedFloat32Array skin_weights;
	for (int i = 0; i < 24; i++) {
		skin_bones.push_back(0);
		skin_weights.push_back(i % 8 == 0 ? 1.0f : 0.0f);
	}
	skin[Mesh::ARRAY_BONES] = skin_bones;
	skin[Mesh::ARRAY_WEIGHTS] = skin_weights;
	MetaHumanSkinSurface surface;
	surface.set_from_arrays(skin);
	REQUIRE_FALSE(surface.is_empty());

	// The roots' X of a set's strands, and each strand's rank.
	const auto build = [&](float p_fraction, LocalVector<float> &r_roots, LocalVector<float> &r_ranks) {
		MetaHumanHair::StrandSettings settings;
		settings.strand_fraction = p_fraction;
		settings.with_rank = true;
		Array arrays;
		float max_width = 0.0f;
		REQUIRE(MetaHumanHair::build_strands(groom, surface, settings, arrays, max_width));
		const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		const PackedVector2Array uvs = arrays[Mesh::ARRAY_TEX_UV];
		const PackedFloat32Array ranks = arrays[Mesh::ARRAY_CUSTOM1];
		REQUIRE(ranks.size() == vertices.size());
		for (int i = 0; i < vertices.size(); i++) {
			if (uvs[i] == Vector2(0, 0)) {
				r_roots.push_back(vertices[i].x);
				r_ranks.push_back(ranks[i]);
			}
		}
	};
	LocalVector<float> full_roots, full_ranks, half_roots, half_ranks;
	build(0.4f, full_roots, full_ranks);
	build(0.2f, half_roots, half_ranks);
	// The strands of rank under one half, in order, are exactly the half set: what thinning to 0.5 leaves.
	uint32_t next = 0;
	for (uint32_t i = 0; i < full_roots.size(); i++) {
		CHECK(full_ranks[i] >= 0.0f);
		CHECK(full_ranks[i] < 1.0f);
		if (full_ranks[i] < 0.5f) {
			REQUIRE(next < half_roots.size());
			CHECK(full_roots[i] == half_roots[next]);
			next++;
		}
	}
	CHECK(next == half_roots.size());
	// And about half of them, spread over the order.
	CHECK(half_roots.size() > full_roots.size() * 0.45);
	CHECK(half_roots.size() < full_roots.size() * 0.55);
}

} // namespace TestMetaHumanHairLook

#endif // TOOLS_ENABLED
