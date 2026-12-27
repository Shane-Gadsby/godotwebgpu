/**************************************************************************/
/*  test_metahuman_hair_shadow.h                                          */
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

#include "../metahuman_hair_shadow.h"

#ifdef TOOLS_ENABLED
#include "../editor/metahuman_hair_shadow_import.h"
#endif

#include "scene/resources/mesh.h"
#include "tests/test_macros.h"

namespace TestMetaHumanHairShadow {

TEST_CASE("[MetaHuman] Hair shadows: a posed point goes back to where it was with the head") {
	const Transform3D rest(Basis(), Vector3(0, 1.5, 0));
	const Transform3D posed(Basis(Vector3(0, 1, 0), 0.7), Vector3(0.1, 1.55, -0.2));
	// A point 10 cm in front of the head at rest, carried along with it.
	const Vector3 at_rest(0, 1.55, 0.1);
	const Vector3 carried = posed.xform(rest.affine_inverse().xform(at_rest));
	CHECK(carried.distance_to(at_rest) > 0.05);
	CHECK(MetaHumanHairShadow::rest_from_posed(posed, rest).xform(carried).is_equal_approx(at_rest));
	CHECK(MetaHumanHairShadow::rest_from_posed(rest, rest).is_equal_approx(Transform3D()));
}

#ifdef TOOLS_ENABLED

TEST_CASE("[MetaHuman] Hair shadows: the scalp mask is 1 where strands grow and 0 elsewhere") {
	// A 10 cm square in the XY plane, its UVs along X and Y, with hair rooted every millimeter on its left half.
	PackedVector3Array vertices = { Vector3(0, 0, 0), Vector3(0.1, 0, 0), Vector3(0.1, 0.1, 0), Vector3(0, 0.1, 0) };
	PackedVector2Array uvs = { Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1) };
	PackedInt32Array indices = { 0, 1, 2, 0, 2, 3 };
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	LocalVector<Vector3> roots;
	for (int y = 0; y < 100; y++) {
		for (int x = 0; x < 50; x++) {
			roots.push_back(Vector3(x, y, 0) * 0.001);
		}
	}
	const Ref<Image> mask = MetaHumanHairShadowImport::bake_root_mask(arrays, roots, LocalVector<Vector3>(), 64);
	REQUIRE(mask.is_valid());
	CHECK(mask->get_format() == Image::FORMAT_RG8);
	CHECK(mask->get_pixel(16, 32).r > 0.95);
	CHECK(mask->get_pixel(48, 32).r < 0.01);
	// No brow roots, so nothing in G.
	CHECK(mask->get_pixel(16, 32).g == 0.0f);
}

TEST_CASE("[MetaHuman] Hair shadows: a groom's strands fill the grid") {
	// A 2 cm square bundle of 0.1 mm strands, 4 cm long along Z, one every millimeter.
	MetaHumanGroom groom;
	groom.curve_offsets.push_back(0);
	for (int y = 0; y < 20; y++) {
		for (int x = 0; x < 20; x++) {
			groom.points.push_back(Vector3(x * 0.001, y * 0.001, 0));
			groom.points.push_back(Vector3(x * 0.001, y * 0.001, 0.04));
			groom.widths.push_back(0.0001);
			groom.widths.push_back(0.0001);
			groom.curve_offsets.push_back(groom.points.size());
			groom.is_guide.push_back(0);
		}
	}
	MetaHumanHairShadowImport::Strands strands;
	strands.append(groom);
	CHECK(strands.roots.size() == 400);
	const Ref<MetaHumanHairDensity> density = MetaHumanHairShadowImport::build_density(strands, Ref<TriangleMesh>(), 1.0f);
	REQUIRE(density.is_valid());
	// One strand of width w every s x s square meters is a density of w / s^2 = 100 per meter.
	CHECK(density->sample(Vector3(0.01, 0.01, 0.02)) == doctest::Approx(100.0).epsilon(0.1));
	CHECK(density->sample(Vector3(0.05, 0.05, 0.02)) == 0.0f);
}

#endif // TOOLS_ENABLED

} // namespace TestMetaHumanHairShadow
