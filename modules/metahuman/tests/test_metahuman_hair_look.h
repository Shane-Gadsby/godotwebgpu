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

} // namespace TestMetaHumanHairLook

#endif // TOOLS_ENABLED
