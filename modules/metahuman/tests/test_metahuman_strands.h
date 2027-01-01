/**************************************************************************/
/*  test_metahuman_strands.h                                              */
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

#include "../metahuman_strand_data.h"
#include "../metahuman_strand_effect.h"
#include "../metahuman_strand_hair.h"

#ifdef TOOLS_ENABLED
#include "../editor/metahuman_groom.h"
#endif

#include "core/math/triangle_mesh.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

namespace TestMetaHumanStrands {

constexpr float WIDTH = 0.0001f;
constexpr float SPACING = 0.001f;
constexpr int ACROSS = 20;

// A block of parallel strands along Z, ACROSS by ACROSS of them, SPACING apart, 6 cm long.
inline void make_block(PackedFloat32Array &r_points, PackedInt32Array &r_attributes) {
	for (int y = 0; y < ACROSS; y++) {
		for (int x = 0; x < ACROSS; x++) {
			for (int i = 0; i < 2; i++) {
				r_points.push_back((x + 0.5f) * SPACING);
				r_points.push_back((y + 0.5f) * SPACING);
				r_points.push_back(i * 0.06f);
				r_points.push_back(WIDTH);
				r_attributes.push_back(int32_t(MetaHumanStrandData::pack_attribute(i, 0.5f, i == 1)));
			}
		}
	}
}

#ifdef TOOLS_ENABLED
TEST_CASE("[MetaHuman] A groom asset's Hair Width widens the groom to it, keeping the taper") {
	MetaHumanGroom groom;
	groom.widths.push_back(0.00002f);
	groom.widths.push_back(0.00006f);
	groom.widths.push_back(0.0f);
	groom.widen_to(0.0001f);
	CHECK(groom.widths[1] == doctest::Approx(0.0001f));
	CHECK(groom.widths[0] == doctest::Approx(0.0001f / 3.0f));
	CHECK(groom.widths[2] == 0.0f);
	// Narrower than the file, or none in the manifest: the file's widths stand.
	groom.widen_to(0.00007f);
	groom.widen_to(0.0f);
	CHECK(groom.widths[1] == doctest::Approx(0.0001f));
}
#endif // TOOLS_ENABLED

TEST_CASE("[MetaHuman] The density grid counts the hairs a ray crosses, and the head is solid") {
	PackedFloat32Array points;
	PackedInt32Array attributes;
	make_block(points, attributes);
	const Ref<MetaHumanHairDensity> density = MetaHumanHairDensity::build(points, attributes, Ref<TriangleMesh>(), 1.0f, 0.002f);
	REQUIRE(density.is_valid());
	REQUIRE(density->is_valid());

	// ACROSS strands of WIDTH every SPACING: a ray through the block along X crosses ACROSS * WIDTH / SPACING.
	float hairs = 0.0f;
	const float step = 0.00025f;
	for (float x = -0.01f; x < 0.03f; x += step) {
		hairs += density->sample(Vector3(x, 0.01f, 0.03f)) * step;
	}
	CHECK(hairs == doctest::Approx(ACROSS * WIDTH / SPACING).epsilon(0.1));
	CHECK(density->sample(Vector3(1.0f, 0.01f, 0.03f)) == 0.0f);

	// A head (in millimetres, as the importer's) filling the middle of the block.
	Vector<Vector3> faces;
	const Vector3 low(2.0f, 2.0f, 10.0f);
	const Vector3 high(18.0f, 18.0f, 50.0f);
	const int quads[6][4] = { { 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 5, 7, 3 } };
	for (const int *quad : quads) {
		for (const int corner : { 0, 1, 2, 0, 2, 3 }) {
			const int k = quad[corner];
			faces.push_back(Vector3((k & 1) ? high.x : low.x, (k & 2) ? high.y : low.y, (k & 4) ? high.z : low.z));
		}
	}
	Ref<TriangleMesh> head;
	head.instantiate();
	head->create(faces);
	const Ref<MetaHumanHairDensity> with_head = MetaHumanHairDensity::build(points, attributes, head, 1000.0f, 0.002f);
	CHECK(with_head->sample(Vector3(0.01f, 0.01f, 0.03f)) == doctest::Approx(MetaHumanHairDensity::HEAD_DENSITY).epsilon(0.01));
	// Outside the head the hair is as it was.
	CHECK(with_head->sample(Vector3(0.001f, 0.001f, 0.055f)) == doctest::Approx(density->sample(Vector3(0.001f, 0.001f, 0.055f))));
}

TEST_CASE("[MetaHuman] A strand keeps only the points its shape needs") {
	// A straight centimetre in 1 mm steps, then a quarter turn of radius 5 mm.
	LocalVector<Vector3> curve;
	for (int i = 0; i <= 10; i++) {
		curve.push_back(Vector3(i * 0.001f, 0, 0));
	}
	for (int i = 1; i <= 20; i++) {
		const float angle = i * (Math::PI / 40.0f);
		curve.push_back(Vector3(0.01f + 0.005f * Math::sin(angle), 0.005f * (1.0f - Math::cos(angle)), 0));
	}
	LocalVector<int> kept;
	MetaHumanStrandData::reduce_strand(curve.ptr(), curve.size(), 0.00025f, 0.02f, kept);
	REQUIRE(kept.size() >= 3);
	CHECK(kept[0] == 0);
	CHECK(kept[kept.size() - 1] == int(curve.size()) - 1);
	CHECK(kept.size() < 10);
	// Every dropped point is within the tolerance of the segment that replaced it.
	float worst = 0.0f;
	for (uint32_t k = 0; k + 1 < kept.size(); k++) {
		const Vector3 a = curve[kept[k]];
		const Vector3 chord = curve[kept[k + 1]] - a;
		for (int i = kept[k] + 1; i < kept[k + 1]; i++) {
			const float t = CLAMP((curve[i] - a).dot(chord) / chord.length_squared(), 0.0f, 1.0f);
			worst = MAX(worst, float((curve[i] - a - chord * t).length()));
		}
	}
	CHECK(worst <= 0.00025f);
	// A long straight strand is still cut to the longest segment allowed.
	const Vector3 straight[5] = { Vector3(0, 0, 0), Vector3(0.015f, 0, 0), Vector3(0.03f, 0, 0), Vector3(0.045f, 0, 0), Vector3(0.06f, 0, 0) };
	MetaHumanStrandData::reduce_strand(straight, 5, 0.00025f, 0.02f, kept);
	CHECK(kept.size() == 5);
}

TEST_CASE("[MetaHuman] Decimation draws a prefix of the strands, spread over the head") {
	// Roots on a line, so that "spread" can be judged by position.
	LocalVector<Vector3> roots;
	for (int i = 0; i < 6400; i++) {
		roots.push_back(Vector3(i * 0.00001f, 0, 0));
	}
	LocalVector<uint32_t> order;
	MetaHumanStrandData::sort_strands(roots, order);
	REQUIRE(order.size() == roots.size());
	// The first eighth of the order covers the whole line, about evenly in each half of it.
	int low_half = 0;
	for (int i = 0; i < 800; i++) {
		low_half += order[i] < 3200 ? 1 : 0;
	}
	CHECK(low_half > 320);
	CHECK(low_half < 480);

	PackedFloat32Array points;
	PackedInt32Array attributes;
	make_block(points, attributes);
	Ref<MetaHumanStrandData> data;
	data.instantiate();
	data->set_points(points);
	data->set_attributes(attributes);
	CHECK(data->get_strand_count() == ACROSS * ACROSS);
	float share = 0.0f;
	CHECK(data->get_point_count_for_share(1.0f, &share) == data->get_point_count());
	CHECK(share == 1.0f);
	// Whole random classes of 1/64: a quarter is 100 strands of 400, two points each.
	CHECK(data->get_point_count_for_share(0.25f, &share) == 200);
	CHECK(share == doctest::Approx(0.25f));

	// Full detail up to 0.6 mm a pixel, then in proportion, never under the minimum.
	CHECK(MetaHumanStrandEffect::decimation_share(0.0003f, 0.0006f, 0.04f) == 1.0f);
	CHECK(MetaHumanStrandEffect::decimation_share(0.0024f, 0.0006f, 0.04f) == doctest::Approx(0.25f));
	CHECK(MetaHumanStrandEffect::decimation_share(1.0f, 0.0006f, 0.04f) == doctest::Approx(0.04f));
}

TEST_CASE("[MetaHuman] The hair's resolution by tier and by the largest buffer") {
	const Size2i hd(1920, 1080);
	const Size2i uhd(3840, 2160);
	const uint64_t web = 128 * 1024 * 1024;
	CHECK(MetaHumanStrandEffect::pixel_scale(hd, MetaHumanStrandEffect::QUALITY_FULL, 0) == 1);
	CHECK(MetaHumanStrandEffect::pixel_scale(uhd, MetaHumanStrandEffect::QUALITY_FULL, 0) == 1);
	CHECK(MetaHumanStrandEffect::pixel_scale(hd, MetaHumanStrandEffect::QUALITY_REDUCED, 0) == 2);
	CHECK(MetaHumanStrandEffect::pixel_scale(hd, MetaHumanStrandEffect::QUALITY_LOW, 0) == 3);
	// 32 bytes a pixel: 66 MB at 1080p, 118 MB at 1440p, 265 MB at 4K.
	CHECK(MetaHumanStrandEffect::pixel_scale(hd, MetaHumanStrandEffect::QUALITY_FULL, web) == 1);
	CHECK(MetaHumanStrandEffect::pixel_scale(Size2i(2560, 1440), MetaHumanStrandEffect::QUALITY_FULL, web) == 1);
	CHECK(MetaHumanStrandEffect::pixel_scale(uhd, MetaHumanStrandEffect::QUALITY_FULL, web) == 2);
	CHECK(MetaHumanStrandEffect::pixel_scale(Size2i(7680, 4320), MetaHumanStrandEffect::QUALITY_REDUCED, web) == 3);
	CHECK(MetaHumanStrandEffect::hair_size(Size2i(1921, 1080), 2) == Size2i(961, 540));
}

TEST_CASE("[MetaHuman] A strand's guide word") {
	// Two guides of 12 bits and the first one's share of 8, as metahuman_strand_inc.glsl unpacks it.
	const uint32_t word = MetaHumanStrandData::pack_guides(3, 4000, 0.2f);
	CHECK((word & 0xfffu) == 3u);
	CHECK(((word >> 12u) & 0xfffu) == 4000u);
	CHECK((word >> 24u) == 51u);
	CHECK(MetaHumanStrandData::pack_guides(-1, 5000, 2.0f) == ((0xfffu << 12u) | (255u << 24u)));
}

TEST_CASE("[MetaHuman] Guide words and strand ends are made as the points arrive") {
	PackedFloat32Array points;
	PackedInt32Array attributes;
	make_block(points, attributes);
	Ref<MetaHumanStrandData> data;
	data.instantiate();
	data->set_points(points);
	const uint64_t before = data->get_revision();
	data->set_attributes(attributes);
	CHECK(data->get_revision() > before);
	// Without guides the words are zeros, one a point: what the card is given.
	CHECK(data->get_guide_words().size() == data->get_point_count());
	CHECK(data->get_guide_words()[2] == 0);
	PackedInt32Array bindings;
	for (int i = 0; i < ACROSS * ACROSS; i++) {
		bindings.push_back(i + 7);
	}
	data->set_guide_bindings(bindings);
	const PackedInt32Array words = data->get_guide_words();
	REQUIRE(words.size() == ACROSS * ACROSS * 2);
	// Both points of the second strand, and the last point of the last.
	CHECK(words[2] == 8);
	CHECK(words[3] == 8);
	CHECK(words[words.size() - 1] == ACROSS * ACROSS + 6);
}

TEST_CASE("[MetaHuman] The geometry buffer's room is reused") {
	MetaHumanStrandRanges ranges;
	CHECK(ranges.allocate(1) == UINT32_MAX);
	ranges.grow(100);
	CHECK(ranges.allocate(40) == 0);
	CHECK(ranges.allocate(30) == 40);
	CHECK(ranges.allocate(30) == 70);
	CHECK(ranges.allocate(1) == UINT32_MAX);
	// Two neighbours freed, in either order, are one run.
	ranges.release(70, 30);
	ranges.release(40, 30);
	CHECK(ranges.get_free_at_end() == 60);
	CHECK(ranges.allocate(60) == 40);
	ranges.release(0, 40);
	CHECK(ranges.get_free_at_end() == 0);
	// Growing lengthens the free run at the end.
	ranges.release(40, 60);
	ranges.grow(120);
	CHECK(ranges.get_free_at_end() == 120);
	CHECK(ranges.allocate(120) == 0);
}

TEST_CASE("[MetaHuman] A skinned cluster's offsets move a point as linear blend skinning does") {
	Ref<MetaHumanStrandData> data;
	data.instantiate();
	// One cluster: a quarter on bone 1, three quarters on bone 3.
	data->set_skin_bones({ 1, 3, 0, 0 });
	data->set_skin_weights({ 0.25f, 0.75f, 0.0f, 0.0f });
	data->set_skin_roots({ Vector3(0.031f, 1.6123f, 0.0917f) });
	CHECK(data->is_skinned());

	LocalVector<Transform3D> bones;
	bones.resize(4);
	bones[1] = Transform3D(Basis(Vector3(1, 0, 0), 0.3f), Vector3(0.001f, -0.4f, 0.5f));
	bones[3] = Transform3D(Basis(Vector3(0, 1, 0), -0.2f), Vector3(0.3f, 0.002f, 0.01f));
	const PackedVector3Array offsets = data->get_skin_offsets(bones);
	REQUIRE(offsets.size() == 4);

	// As metahuman_strand_inc.glsl applies them.
	const Vector3 root = data->get_skin_root(0);
	const Vector3 point(0.036f, 1.615f, 0.1f);
	const Vector3 d = point - root;
	const Vector3 moved = point + offsets[0] + offsets[1] * d.x + offsets[2] * d.y + offsets[3] * d.z;
	const Vector3 expected = bones[1].xform(point) * 0.25f + bones[3].xform(point) * 0.75f;
	CHECK(moved.distance_to(expected) < 1e-5f);
	// The stored vectors stay small where the point moves little, so half floats hold them.
	bones[1] = Transform3D();
	bones[3] = Transform3D();
	for (const Vector3 &v : data->get_skin_offsets(bones)) {
		CHECK(v.length() < 1e-6f);
	}
}

TEST_CASE("[SceneTree][MetaHuman] A face groom's strands end where its ribbons do") {
	MetaHumanStrandHair *hair = memnew(MetaHumanStrandHair);
	CHECK(hair->get_range_coverage(100.0f) == 1.0f);
	hair->set_visible_distance(5.0f);
	CHECK(hair->get_range_coverage(4.9f) == 1.0f);
	CHECK(hair->get_range_coverage(5.1f) == 0.0f);
	hair->set_visible_distance(0.75f);
	hair->set_visible_margin(0.15f);
	CHECK(hair->get_range_coverage(0.55f) == 1.0f);
	CHECK(hair->get_range_coverage(0.75f) == doctest::Approx(0.5f));
	CHECK(hair->get_range_coverage(0.95f) == 0.0f);
	memdelete(hair);
}

TEST_CASE("[SceneTree][MetaHuman] The strand pass stands the ribbons down and puts them back") {
	Node3D *character = memnew(Node3D);
	MeshInstance3D *strands = memnew(MeshInstance3D);
	strands->set_name("strands");
	strands->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	MeshInstance3D *shell = memnew(MeshInstance3D);
	shell->set_name("shell");
	character->add_child(strands);
	character->add_child(shell);
	MetaHumanStrandHair *hair = memnew(MetaHumanStrandHair);
	TypedArray<NodePath> meshes;
	meshes.push_back(NodePath("../strands"));
	meshes.push_back(NodePath("../shell"));
	hair->set_fallback_meshes(meshes);
	character->add_child(hair);
	SceneTree::get_singleton()->get_root()->add_child(character);

	// The tests' renderer cannot run the pass, so entering the tree leaves the ribbons alone.
	CHECK_FALSE(hair->is_strand_pass_active());
	CHECK(strands->is_visible());

	hair->set_strand_pass_active(true);
	CHECK_FALSE(strands->is_visible());
	CHECK(shell->is_visible());
	CHECK(shell->get_cast_shadows_setting() == GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
	hair->set_strand_pass_active(false);
	CHECK(strands->is_visible());
	CHECK(shell->get_cast_shadows_setting() == GeometryInstance3D::SHADOW_CASTING_SETTING_ON);

	// Leaving the tree while active restores them too.
	hair->set_strand_pass_active(true);
	character->remove_child(hair);
	CHECK(strands->is_visible());
	CHECK(shell->get_cast_shadows_setting() == GeometryInstance3D::SHADOW_CASTING_SETTING_ON);

	memdelete(hair);
	memdelete(character);
}

TEST_CASE("[SceneTree][MetaHuman] The strand pass switches with the head's size on screen") {
	Node3D *character = memnew(Node3D);
	MeshInstance3D *ribbons = memnew(MeshInstance3D);
	ribbons->set_name("ribbons");
	character->add_child(ribbons);
	MetaHumanStrandHair *hair = memnew(MetaHumanStrandHair);
	TypedArray<NodePath> meshes;
	meshes.push_back(NodePath("../ribbons"));
	hair->set_fallback_meshes(meshes);
	character->add_child(hair);
	SceneTree::get_singleton()->get_root()->add_child(character);

	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant mode_before = settings->get_setting("rendering/hair/strand_switch");
	const Variant size_before = settings->get_setting("rendering/hair/strand_switch_screen_size");
	settings->set_setting("rendering/hair/strand_switch_screen_size", 0.1);
	const float near_share = 0.5f;
	const float far_share = 0.01f;
	// Long enough for any fade to end.
	const float long_time = 10.0f;

	// Never (0), ribbons when far (1), strands when far (2): strands near, then far.
	const bool expected[3][2] = { { true, true }, { true, false }, { false, true } };
	for (int mode = 0; mode < 3; mode++) {
		settings->set_setting("rendering/hair/strand_switch", mode);
		for (int side = 0; side < 2; side++) {
			hair->set_strand_pass_active(false);
			hair->update_switch(side ? far_share : near_share, 0.0f);
			CHECK_MESSAGE(hair->is_strand_pass_active() == expected[mode][side], "Mode ", mode, ", side ", side, ", at once.");
			CHECK(ribbons->is_visible() == true);
			CHECK((ribbons->get_cast_shadows_setting() == GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY) == expected[mode][side]);
		}
	}

	// Either side of the limit, within the band, the choice stays as it was.
	settings->set_setting("rendering/hair/strand_switch", 1);
	hair->set_strand_pass_active(false);
	hair->update_switch(0.2f, 0.0f);
	for (int i = 0; i < 20; i++) {
		hair->update_switch(i % 2 ? 0.095f : 0.105f, long_time);
		CHECK(hair->is_strand_pass_active());
	}
	hair->update_switch(0.08f, long_time);
	CHECK_FALSE(hair->is_strand_pass_active());
	for (int i = 0; i < 20; i++) {
		hair->update_switch(i % 2 ? 0.095f : 0.105f, long_time);
		CHECK_FALSE(hair->is_strand_pass_active());
	}
	hair->update_switch(0.12f, long_time);
	CHECK(hair->is_strand_pass_active());

	// The change takes its time: the ribbons come in under strands still solid, then the strands go.
	hair->update_switch(far_share, 0.1f);
	CHECK(hair->get_strand_coverage() == doctest::Approx(1.0f));
	CHECK(hair->get_strand_fade() == doctest::Approx(0.8f));
	CHECK(ribbons->get_cast_shadows_setting() == GeometryInstance3D::SHADOW_CASTING_SETTING_ON);
	hair->update_switch(far_share, 0.3f);
	CHECK(hair->get_strand_coverage() == doctest::Approx(0.4f));
	CHECK(hair->is_strand_pass_active());
	hair->update_switch(far_share, 0.3f);
	CHECK_FALSE(hair->is_strand_pass_active());

	settings->set_setting("rendering/hair/strand_switch", mode_before);
	settings->set_setting("rendering/hair/strand_switch_screen_size", size_before);
	memdelete(character);
}

} // namespace TestMetaHumanStrands
