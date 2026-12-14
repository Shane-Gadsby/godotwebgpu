/**************************************************************************/
/*  test_shadow_clipmap.cpp                                               */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_shadow_clipmap)

#include "servers/rendering/shadow_clipmap.h"

namespace TestShadowClipmap {

static ShadowClipmap::FrameParams make_params(const Vector3 &p_camera, double p_max_distance = 600.0) {
	ShadowClipmap::FrameParams params;
	params.camera_position = p_camera;
	params.camera_basis = Basis();
	// A light from the side, 35 degrees above the horizon.
	params.light_basis = Basis(Vector3(0, 1, 0), Math::deg_to_rad(90.0)) * Basis(Vector3(1, 0, 0), Math::deg_to_rad(-35.0));
	params.max_distance = p_max_distance;
	return params;
}

struct Fixture {
	ShadowClipmap map;
	LocalVector<AABB> none;
	LocalVector<ShadowClipmap::Pass> passes;
	ShadowClipmap::FrameParams params = make_params(Vector3(100, 5, -300));
	RSE::ViewportShadowClipmapQuality quality = RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_MEDIUM;

	void update(const LocalVector<AABB> &p_changed, const LocalVector<AABB> &p_dynamic) {
		map.update(params, quality, 1, p_changed, p_dynamic, none, passes);
	}
	// Frames until nothing is left to draw: the cold start.
	void fill() {
		for (int i = 0; i < 40; i++) {
			update(none, none);
		}
	}
	int pages(bool p_dynamic) const {
		const int page = map.get_settings().resolution / ShadowClipmap::PAGES;
		int count = 0;
		for (const ShadowClipmap::Pass &pass : passes) {
			if (pass.dynamic == p_dynamic) {
				count += (pass.texels.size.x / page) * (pass.texels.size.y / page);
			}
		}
		return count;
	}
};

TEST_CASE("[ShadowClipmap] Levels cover the distance, each twice the one before") {
	const ShadowClipmap::Settings medium = ShadowClipmap::get_settings(RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_MEDIUM);
	CHECK(ShadowClipmap::get_level_count_for(medium, 10.0) == 1);
	CHECK(ShadowClipmap::get_level_count_for(medium, 32.0) == 1);
	CHECK(ShadowClipmap::get_level_count_for(medium, 33.0) == 2);
	CHECK(ShadowClipmap::get_level_count_for(medium, 4000.0) == 8);
	CHECK(ShadowClipmap::get_level_count_for(medium, 1e9) == ShadowClipmap::MAX_LEVELS);

	Fixture f;
	f.update(f.none, f.none);
	const Dictionary info = f.map.get_info();
	const Array radii = info["radii"];
	const Array texels = info["texel_sizes"];
	REQUIRE(radii.size() == 6); // 600 m: 32, 64, 128, 256 and 512 do not reach it, 1024 does.
	for (int i = 1; i < radii.size(); i++) {
		CHECK(double(radii[i]) == doctest::Approx(double(radii[i - 1]) * 2.0));
		CHECK(double(texels[i]) == doctest::Approx(double(texels[i - 1]) * 2.0));
	}
}

TEST_CASE("[ShadowClipmap] A cold start draws every page once and then nothing") {
	Fixture f;
	f.fill();
	CHECK(int(f.map.get_info()["pages_invalid"]) == 0);
	f.update(f.none, f.none);
	CHECK(f.passes.size() == 0);
	CHECK(int(f.map.get_info()["pages_rendered"]) == 0);
}

TEST_CASE("[ShadowClipmap] A pass lands where the torus says it does") {
	// A texel's address is its light space position over the texel size, modulo the resolution: that is what lets the
	// camera move without the map moving.
	Fixture f;
	f.update(f.none, f.none);
	LocalVector<ShadowClipmap::Pass> all;
	for (int i = 0; i < 40; i++) {
		f.update(f.none, f.none);
		for (const ShadowClipmap::Pass &pass : f.passes) {
			all.push_back(pass);
		}
		f.params.camera_position += Vector3(1.7, 0, -0.9); // Keeps scrolling the nearest levels too.
	}
	REQUIRE(all.size() > 0);
	const int resolution = int(f.map.get_settings().resolution);
	const int page = resolution / int(ShadowClipmap::PAGES);
	for (const ShadowClipmap::Pass &pass : all) {
		const double texel = f.map.get_texel_size(pass.level);
		CHECK(pass.texels.size.x % page == 0);
		CHECK(pass.texels.size.y % page == 0);
		CHECK(pass.texels.position.x >= 0);
		CHECK(pass.texels.position.x + pass.texels.size.x <= resolution);
		CHECK(pass.texels.position.y + pass.texels.size.y <= resolution);
		CHECK((pass.x_max - pass.x_min) == doctest::Approx(double(pass.texels.size.x) * texel));
		CHECK((pass.y_max - pass.y_min) == doctest::Approx(double(pass.texels.size.y) * texel));
		// x_min / texel is a whole texel, and modulo the resolution it is where the rectangle starts.
		const double x_texels = pass.x_min / texel;
		CHECK(x_texels == doctest::Approx(Math::round(x_texels)).epsilon(1e-9));
		const int64_t x_mod = ((int64_t(Math::round(x_texels)) % resolution) + resolution) % resolution;
		CHECK(x_mod == pass.texels.position.x);
		const double y_texels = pass.y_min / texel;
		const int64_t y_mod = ((int64_t(Math::round(y_texels)) % resolution) + resolution) % resolution;
		CHECK(y_mod == pass.texels.position.y);
		CHECK(pass.layer == (pass.dynamic ? f.map.get_level_count() + pass.level : pass.level));
	}
}

TEST_CASE("[ShadowClipmap] Moving the camera draws only the strip that scrolled in") {
	Fixture f;
	f.fill();
	// One page of level 0 is 64 texels of 3.4 cm; a metre is about half a page.
	f.params.camera_position += Vector3(0, 0, 5.0);
	f.update(f.none, f.none);
	const Dictionary info = f.map.get_info();
	CHECK(int(info["pages_strip"]) > 0);
	// The nearest level scrolls one or two columns (or rows) of pages; the pages drawn are far fewer than the level.
	CHECK(f.pages(false) < int(ShadowClipmap::PAGES * ShadowClipmap::PAGES));
	CHECK(f.pages(false) <= int(ShadowClipmap::PAGES) * 4 * int(f.map.get_level_count()));
	// Nothing is invalid afterwards: the strip was drawn the frame it was needed.
	CHECK(int(info["pages_invalid"]) == 0);
	// And a camera that stays does not draw anything.
	f.update(f.none, f.none);
	CHECK(f.passes.size() == 0);
}

TEST_CASE("[ShadowClipmap] A changed caster dirties the static pages it covers, in every level") {
	Fixture f;
	f.fill();
	LocalVector<AABB> changed;
	changed.push_back(AABB(Vector3(98, 0, -302), Vector3(4, 6, 4)));
	f.update(changed, f.none);
	CHECK(f.pages(false) >= int(f.map.get_level_count())); // At least a page in each level.
	CHECK(f.pages(true) == 0);
	// Every pass is around the caster: its light space bounds hold the caster's centre.
	const Vector3 axis_x = f.map.get_basis().get_column(0);
	const Vector3 axis_y = f.map.get_basis().get_column(1);
	const Vector3 center = Vector3(100, 3, -300);
	for (const ShadowClipmap::Pass &pass : f.passes) {
		CHECK(double(axis_x.dot(center)) >= pass.x_min);
		CHECK(double(axis_x.dot(center)) <= pass.x_max);
		CHECK(double(axis_y.dot(center)) >= pass.y_min);
		CHECK(double(axis_y.dot(center)) <= pass.y_max);
	}
	f.update(f.none, f.none);
	CHECK(f.passes.size() == 0);
}

TEST_CASE("[ShadowClipmap] Moving casters dirty the dynamic layers of the near levels only") {
	Fixture f;
	f.fill();
	const uint32_t dynamic_levels = ShadowClipmap::get_dynamic_levels(f.map.get_settings());
	CHECK(dynamic_levels == 5); // 32, 64, 128, 256 and 512 metres.
	LocalVector<AABB> moving;
	moving.push_back(AABB(Vector3(98, 0, -302), Vector3(4, 6, 4)));
	f.update(f.none, moving);
	CHECK(f.pages(false) == 0);
	CHECK(f.pages(true) >= int(dynamic_levels));
	for (const ShadowClipmap::Pass &pass : f.passes) {
		CHECK(pass.dynamic);
		CHECK(pass.level < dynamic_levels);
		CHECK(pass.layer == f.map.get_level_count() + pass.level);
	}
	// The same caster next frame: the pages it left are cleared (it is in `moving` again, so they are drawn again).
	f.update(f.none, moving);
	CHECK(f.pages(true) >= int(dynamic_levels));
	f.update(f.none, f.none);
	CHECK(f.passes.size() == 0);
}

TEST_CASE("[ShadowClipmap] A light that turns a little keeps the cache, one that turns more draws it again") {
	Fixture f;
	f.fill();
	f.params.light_basis = f.params.light_basis * Basis(Vector3(0, 1, 0), Math::deg_to_rad(0.05));
	f.update(f.none, f.none);
	CHECK(f.passes.size() == 0);
	CHECK(int(f.map.get_info()["light_resets"]) == 0);
	f.params.light_basis = f.params.light_basis * Basis(Vector3(0, 1, 0), Math::deg_to_rad(2.0));
	f.update(f.none, f.none);
	CHECK(f.passes.size() > 0);
	// A mostly empty level is drawn whole, two a frame, so it is back after a few frames.
	f.fill();
	CHECK(int(f.map.get_info()["pages_invalid"]) == 0);
}

TEST_CASE("[ShadowClipmap] The data for the shader says where the camera is and which pages are drawn") {
	Fixture f;
	f.fill();
	ShadowClipmap::GPUData data;
	f.map.fill_gpu_data(data);
	CHECK(int(data.header[0]) == int(f.map.get_level_count()));
	CHECK(int(data.header[3]) == 5);
	// view_to_light is a rotation: its rows are unit vectors at right angles.
	for (int i = 0; i < 3; i++) {
		const Vector3 a(data.view_to_light[i][0], data.view_to_light[i][1], data.view_to_light[i][2]);
		CHECK(a.length() == doctest::Approx(1.0));
		for (int j = i + 1; j < 3; j++) {
			const Vector3 b(data.view_to_light[j][0], data.view_to_light[j][1], data.view_to_light[j][2]);
			CHECK(Math::abs(a.dot(b)) < 1e-5);
		}
	}
	for (uint32_t l = 0; l < f.map.get_level_count(); l++) {
		// The camera is inside every level's window, and not nearer its edge than the margin.
		const float half_valid = data.levels[l].window[3];
		CHECK(Math::abs(data.levels[l].window[0]) < half_valid);
		CHECK(Math::abs(data.levels[l].window[1]) < half_valid);
		CHECK(data.levels[l].window[2] == doctest::Approx(1.0 / (f.map.get_texel_size(l) * f.map.get_settings().resolution)).epsilon(1e-5));
		// A cold start leaves every page drawn.
		for (uint32_t w = 0; w < ShadowClipmap::VALID_WORDS; w++) {
			CHECK(data.valid[l * ShadowClipmap::VALID_WORDS + w] == 0xFFFFFFFFu);
		}
	}
}

} // namespace TestShadowClipmap
