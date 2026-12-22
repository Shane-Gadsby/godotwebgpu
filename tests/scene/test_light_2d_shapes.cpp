/**************************************************************************/
/*  test_light_2d_shapes.cpp                                              */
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

TEST_FORCE_LINK(test_light_2d_shapes)

#include "core/os/os.h"
#include "scene/2d/light_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/curve.h"

namespace TestLight2DShapes {

using Params = Light2DShapeTexture::Params;
using Layout = Light2DShapeTexture::Layout;

// The brightness at texel (x, y) of an image made by generate_image(): the alpha channel, as 0..1.
static real_t texel(const Ref<Image> &p_image, int p_x, int p_y) {
	return p_image->get_pixel(p_x, p_y).a;
}

static Ref<Curve> make_curve(const Vector<Vector2> &p_points) {
	Ref<Curve> curve;
	curve.instantiate();
	for (const Vector2 &p : p_points) {
		curve->add_point(p, 0, 0, Curve::TANGENT_LINEAR, Curve::TANGENT_LINEAR);
	}
	return curve;
}

static real_t smoothstep(real_t p_x) {
	p_x = CLAMP(p_x, (real_t)0, (real_t)1);
	return p_x * p_x * (3 - 2 * p_x);
}

TEST_CASE("[Light2D] A radial light follows the built in quadratic falloff") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_RADIAL;
	params.radius = 100;
	const Layout layout = Light2DShapeTexture::compute_layout(params);
	const Ref<Image> image = Light2DShapeTexture::generate_image(layout.spec);
	const int n = layout.spec.width;
	CHECK(image->get_format() == Image::FORMAT_LA8);
	CHECK(n == 208); // 200 pixels, in steps of 16.
	CHECK(layout.scale == doctest::Approx(200.0 / 208));
	CHECK(layout.shift == Vector2());

	real_t worst = 0;
	for (int y = 0; y < n; y++) {
		for (int x = 0; x < n; x++) {
			// What a texel should hold, from the formula and the pixel distance alone.
			const Vector2 p = (Vector2(x + 0.5, y + 0.5) - Vector2(n / 2.0, n / 2.0)) * layout.scale;
			const real_t t = p.length() / 100.0;
			const real_t expected = t >= 1 ? 0 : (1 - t) * (1 - t);
			worst = MAX(worst, Math::abs(texel(image, x, y) - expected));
			CHECK(image->get_pixel(x, y).r == 1.0); // The colour is white, the shape is the alpha.
		}
	}
	// 8 bit rounding is half a step, and 0.7 * 1/255 covers the distance between the texel's centre and the formula.
	CHECK(worst <= 1.0 / 255.0);
	MESSAGE("radial 100 px: largest difference to the formula ", worst * 255, " steps of 255");
}

TEST_CASE("[Light2D] The inner radius is full brightness and a curve shapes the falloff") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_RADIAL;
	params.radius = 64;
	params.inner_radius = 16;
	params.falloff = make_curve({ Vector2(0, 1), Vector2(0.5, 0.25), Vector2(1, 0) });
	const Layout layout = Light2DShapeTexture::compute_layout(params);
	const Ref<Image> image = Light2DShapeTexture::generate_image(layout.spec);
	const int n = layout.spec.width;
	real_t worst = 0;
	for (int y = 0; y < n; y++) {
		for (int x = 0; x < n; x++) {
			const real_t d = ((Vector2(x + 0.5, y + 0.5) - Vector2(n / 2.0, n / 2.0)) * layout.scale).length();
			const real_t t = CLAMP((d - 16) / (64 - 16), (real_t)0, (real_t)1);
			real_t expected = 0;
			if (d < 64) {
				// The curve is piecewise linear through (0, 1), (0.5, 0.25), (1, 0).
				expected = t <= 0.5 ? 1 - 1.5 * t : 0.25 - 0.5 * (t - 0.5);
			}
			worst = MAX(worst, Math::abs(texel(image, x, y) - expected));
		}
	}
	CHECK(worst <= 1.5 / 255.0);
	CHECK(texel(image, n / 2, n / 2) == 1.0);
}

TEST_CASE("[Light2D] A spot's angle, edge softness and axis") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_SPOT;
	params.radius = 100;
	params.cone_angle = 80; // Half angle 40 degrees.
	params.cone_inner_angle = 40; // Half 20: the edge is soft from 20 to 40.
	params.falloff = make_curve({ Vector2(0, 1), Vector2(1, 1) }); // Flat, so only the cone is left.
	const Layout layout = Light2DShapeTexture::compute_layout(params);
	const Light2DShapeTexture::Spec &spec = layout.spec;
	const Ref<Image> image = Light2DShapeTexture::generate_image(spec);
	// The box holds the cone and no more: from the apex to the radius, and sin(40) * 2 across.
	CHECK(spec.width == 104); // 100 pixels, 104 texels.
	CHECK(spec.height == 134); // 2 * sin(40) * 104.
	CHECK(layout.shift.x == doctest::Approx((spec.width / 2.0 - spec.origin.x) * layout.scale));
	CHECK(layout.shift.y == doctest::Approx(0));

	real_t worst = 0;
	int lit = 0;
	for (int y = 0; y < spec.height; y++) {
		for (int x = 0; x < spec.width; x++) {
			const Vector2 p = (Vector2(x + 0.5, y + 0.5) - spec.origin) * layout.scale;
			if (p.length() >= 99 || p.length() < 3) { // Away from the rim and the apex.
				continue;
			}
			const real_t angle = Math::abs(Math::atan2(p.y, p.x));
			const real_t expected = smoothstep((Math::deg_to_rad((real_t)40) - angle) / Math::deg_to_rad((real_t)20));
			worst = MAX(worst, Math::abs(texel(image, x, y) - expected));
			if (texel(image, x, y) > 0) {
				lit++;
			}
		}
	}
	CHECK(worst <= 2.0 / 255.0);
	CHECK(lit > 3000);
	// Nothing behind the apex, full on the axis, half way down the edge.
	CHECK(texel(image, 10, spec.height / 2) == 1.0);
	CHECK(texel(image, 0, 0) == 0);
	CHECK(texel(image, 0, spec.height - 1) == 0);
}

TEST_CASE("[Light2D] A spot wider than a half circle reaches behind its apex") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_SPOT;
	params.radius = 64;
	params.cone_angle = 270;
	params.cone_inner_angle = 270;
	const Layout layout = Light2DShapeTexture::compute_layout(params);
	// Half angle 135 degrees: the box reaches back to cos(135) * radius.
	CHECK(layout.spec.origin.x == doctest::Approx(0.7071 * 64 / layout.scale).epsilon(0.02));
	CHECK(layout.spec.width == doctest::Approx((1 + 0.7071) * 64 / layout.scale).epsilon(0.02));
}

TEST_CASE("[Light2D] A rect light's extents") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_RECT;
	params.size = Size2(120, 60);
	params.falloff_distance = 0;
	Layout layout = Light2DShapeTexture::compute_layout(params);
	Ref<Image> image = Light2DShapeTexture::generate_image(layout.spec);
	// A hard rectangle is the texture: every texel along the middle row and column is lit, the corners too.
	const int w = layout.spec.width;
	const int h = layout.spec.height;
	CHECK(w * layout.scale == doctest::Approx(120).epsilon(0.02));
	CHECK(h * layout.scale == doctest::Approx(60).epsilon(0.03));
	CHECK(texel(image, 0, 0) == 1.0);
	CHECK(texel(image, w - 1, h - 1) == 1.0);

	SUBCASE("falloff outside the core") {
		params.falloff_distance = 20;
		params.falloff = make_curve({ Vector2(0, 1), Vector2(1, 0) });
		layout = Light2DShapeTexture::compute_layout(params);
		image = Light2DShapeTexture::generate_image(layout.spec);
		CHECK(layout.spec.width * layout.scale == doctest::Approx(160).epsilon(0.02));
		CHECK(layout.spec.height * layout.scale == doctest::Approx(100).epsilon(0.02));
		real_t worst = 0;
		int bright = 0;
		for (int y = 0; y < layout.spec.height; y++) {
			for (int x = 0; x < layout.spec.width; x++) {
				const Vector2 q = ((Vector2(x + 0.5, y + 0.5) - layout.spec.origin) * layout.scale).abs() - Vector2(60, 30);
				const real_t dist = q.max(Vector2()).length() + MIN(MAX(q.x, q.y), (real_t)0);
				const real_t expected = dist <= 0 ? 1 : MAX(0, 1 - dist / 20);
				worst = MAX(worst, Math::abs(texel(image, x, y) - expected));
				bright += texel(image, x, y) == 1.0;
			}
		}
		CHECK(worst <= 1.5 / 255.0);
		// The bright core is 120 x 60 pixels.
		CHECK(bright * layout.scale * layout.scale == doctest::Approx(120 * 60).epsilon(0.04));
	}

	SUBCASE("a corner radius takes the corners off") {
		params.corner_radius = 20;
		layout = Light2DShapeTexture::compute_layout(params);
		image = Light2DShapeTexture::generate_image(layout.spec);
		CHECK(texel(image, 0, 0) == 0);
		CHECK(texel(image, layout.spec.width / 2, 0) == 1.0);
		// A circle of radius 20 cut from each corner: 400 * (4 - pi) of the 7200 pixels.
		real_t area = 0;
		for (int y = 0; y < layout.spec.height; y++) {
			for (int x = 0; x < layout.spec.width; x++) {
				area += texel(image, x, y);
			}
		}
		CHECK(area * layout.scale * layout.scale == doctest::Approx(120 * 60 - 400 * (4 - Math::PI)).epsilon(0.01));
	}
}

TEST_CASE("[Light2D] A line light's length and width") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_LINE;
	params.length = 200;
	params.width = 40;
	params.falloff = make_curve({ Vector2(0, 1), Vector2(1, 0) });
	const Layout layout = Light2DShapeTexture::compute_layout(params);
	const Ref<Image> image = Light2DShapeTexture::generate_image(layout.spec);
	CHECK(layout.spec.width * layout.scale == doctest::Approx(200).epsilon(0.02));
	CHECK(layout.spec.height * layout.scale == doctest::Approx(40).epsilon(0.03));
	real_t worst = 0;
	for (int y = 0; y < layout.spec.height; y++) {
		for (int x = 0; x < layout.spec.width; x++) {
			const Vector2 p = (Vector2(x + 0.5, y + 0.5) - layout.spec.origin) * layout.scale;
			// A capsule: the segment is 160 long (tip to tip 200 less the 20 pixel caps), the light reaches 20 from it.
			const real_t dist = (p - Vector2(CLAMP(p.x, (real_t)-80, (real_t)80), 0)).length();
			const real_t expected = dist >= 20 ? 0 : 1 - dist / 20;
			worst = MAX(worst, Math::abs(texel(image, x, y) - expected));
		}
	}
	CHECK(worst <= 1.5 / 255.0);
}

// Distance from p to the axis aligned rectangle [min, max]: zero inside it.
static real_t rect_distance(const Vector2 &p_point, const Vector2 &p_min, const Vector2 &p_max) {
	const Vector2 d = (p_min - p_point).max(p_point - p_max).max(Vector2());
	return d.length();
}

TEST_CASE("[Light2D] A polygon light is bright inside, fades by the falloff distance outside, and may be concave") {
	// An L: the union of two rectangles, so the formula below does not use the outline at all. The distance to a union is the
	// least of the distances to its parts (zero inside either).
	Params params;
	params.kind = Light2DShapeTexture::KIND_POLYGON;
	params.polygon = { Vector2(-80, -60), Vector2(0, -60), Vector2(0, 0), Vector2(80, 0), Vector2(80, 60), Vector2(-80, 60) };
	params.falloff_distance = 20;
	const Layout layout = Light2DShapeTexture::compute_layout(params);
	const Light2DShapeTexture::Spec &spec = layout.spec;
	const Ref<Image> image = Light2DShapeTexture::generate_image(spec);
	// The texture covers the outline and the fade: 160 + 40 by 120 + 40 pixels, centred on the box, not on the light.
	CHECK(spec.width * layout.scale >= 200);
	CHECK(spec.width * layout.scale < 216);
	CHECK(layout.shift.length() < 2 * layout.scale); // The texture starts at the outline's box less the fade, so its centre is about the box's.

	real_t worst = 0;
	int bright = 0, fading = 0, dark = 0;
	for (int y = 0; y < spec.height; y++) {
		for (int x = 0; x < spec.width; x++) {
			const Vector2 p = layout.shift + (Vector2(x + 0.5, y + 0.5) - Vector2(spec.width, spec.height) / 2) * layout.scale;
			const real_t dist = MIN(rect_distance(p, Vector2(-80, -60), Vector2(0, 0)), rect_distance(p, Vector2(-80, 0), Vector2(80, 60)));
			if (dist > 0 && dist < 1.5) { // The antialiased edge.
				continue;
			}
			const real_t expected = dist <= 0 ? 1 : (dist >= 20 ? 0 : (1 - dist / 20) * (1 - dist / 20));
			worst = MAX(worst, Math::abs(texel(image, x, y) - expected));
			bright += expected == 1;
			fading += expected > 0 && expected < 1;
			dark += expected == 0;
		}
	}
	CHECK(worst <= 2.0 / 255.0);
	CHECK(bright > 1000);
	CHECK(fading > 1000);
	CHECK(dark > 100); // The notch of the L, past the fade.
	MESSAGE("polygon L: largest difference to the formula ", worst * 255, " steps of 255");
}

TEST_CASE("[Light2D] A polygon light's edge is one texel wide with no fade, and a crossing outline has holes") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_POLYGON;
	params.falloff_distance = 0;
	// A pentagram drawn in one stroke: the middle pentagon is covered twice, so the even-odd rule leaves it unlit.
	for (int i = 0; i < 5; i++) {
		const real_t angle = -Math::PI / 2 + i * 4 * Math::PI / 5;
		params.polygon.push_back(Vector2(Math::cos(angle), Math::sin(angle)) * 100);
	}
	const Layout layout = Light2DShapeTexture::compute_layout(params);
	const Light2DShapeTexture::Spec &spec = layout.spec;
	const Ref<Image> image = Light2DShapeTexture::generate_image(spec);
	const auto at = [&](const Vector2 &p_pixel) {
		const Vector2 t = Vector2(spec.width, spec.height) / 2 + (p_pixel - layout.shift) / layout.scale;
		if (t.x < 0 || t.y < 0 || t.x >= spec.width || t.y >= spec.height) {
			return (real_t)0; // Past the texture is dark.
		}
		return texel(image, (int)t.x, (int)t.y);
	};
	CHECK(at(Vector2(0, 0)) == 0.0); // The hole.
	CHECK(at(Vector2(0, -80)) == 1.0); // The top point.
	CHECK(at(Vector2(0, 78)) == 0.0); // Outside, between the two lower points.
	CHECK(at(Vector2(-100, 0)) == 0.0); // Outside, below the left arm's tip.
	int partial = 0;
	for (int y = 0; y < spec.height; y++) {
		for (int x = 0; x < spec.width; x++) {
			const real_t v = texel(image, x, y);
			partial += v > 0.02 && v < 0.98;
		}
	}
	CHECK(partial > 0); // Antialiased.
	CHECK(partial < 8 * spec.width); // Only along the outline, a texel or two wide.
}

TEST_CASE("[Light2D] A polygon light with fewer than three points lights nothing, and a moved copy shares its texture") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_POLYGON;
	params.polygon = { Vector2(10, 10), Vector2(50, 40) };
	Layout layout = Light2DShapeTexture::compute_layout(params);
	CHECK(layout.spec.width == 1);
	CHECK(layout.spec.height == 1);
	CHECK(texel(Light2DShapeTexture::generate_image(layout.spec), 0, 0) == 0.0);
	params.polygon.clear();
	CHECK(Light2DShapeTexture::compute_layout(params).spec == layout.spec);

	params.polygon = { Vector2(0, 0), Vector2(90, 10), Vector2(40, 70) };
	const Layout first = Light2DShapeTexture::compute_layout(params);
	for (Vector2 &p : params.polygon) {
		p += Vector2(333.3, -1234.7);
	}
	const Layout moved = Light2DShapeTexture::compute_layout(params);
	CHECK(first.spec == moved.spec); // The outline is stored from the texture's corner, so a moved polygon is the same texture.
	CHECK(moved.shift.is_equal_approx(first.shift + Vector2(333.3, -1234.7)));
	CHECK(first.scale == moved.scale);
	params.polygon.write[1].x += 1;
	CHECK(!(Light2DShapeTexture::compute_layout(params).spec == moved.spec));
	params.polygon.write[1].x -= 1;
	params.falloff_distance += 4;
	CHECK(!(Light2DShapeTexture::compute_layout(params).spec == moved.spec));
}

TEST_CASE("[SceneTree][Light2D] A polygon light shares textures, follows its points and warns with too few") {
	const int cached_before = Light2DShapeTexture::get_cached_texture_count();
	PointLight2D *a = memnew(PointLight2D);
	PointLight2D *b = memnew(PointLight2D);
	for (PointLight2D *light : { a, b }) {
		light->set_shape(PointLight2D::SHAPE_POLYGON);
		SceneTree::get_singleton()->get_root()->add_child(light);
	}
	b->set_position(Vector2(500, 500));
	CHECK(a->get_polygon().size() == 6); // The default is a hexagon.
	CHECK(a->get_shape_texture().is_valid());
	CHECK(a->get_shape_texture() == b->get_shape_texture());
	CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before + 1);
	CHECK(a->get_configuration_warnings().is_empty());
	// 128 across, 112 high, and the default fade of 32 on every side.
	CHECK(a->get_light_rect().size.x == doctest::Approx(128 + 64).epsilon(0.05));
	CHECK(a->get_light_rect().get_center().is_equal_approx(Vector2()));

	a->set_polygon({ Vector2(0, 0), Vector2(100, 0), Vector2(0, 100) });
	CHECK(a->get_shape_texture() != b->get_shape_texture());
	CHECK(a->get_light_rect().get_center().x == doctest::Approx(50).epsilon(0.05));
	a->set_texture_offset(Vector2(10, 0));
	CHECK(a->get_light_rect().get_center().x == doctest::Approx(60).epsilon(0.05));
	a->set_polygon({ Vector2(0, 0), Vector2(100, 0) });
	CHECK(a->get_configuration_warnings().size() == 1);
	CHECK(a->get_shape_texture().is_valid()); // One clear texel.
	memdelete(a);
	memdelete(b);
	CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before);
}

TEST_CASE("[Light2D] A thin line still has texels across it") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_LINE;
	params.length = 800;
	params.width = 4;
	const Layout layout = Light2DShapeTexture::compute_layout(params);
	CHECK(layout.spec.height >= Light2DShapeTexture::MIN_CROSS_TEXELS);
	CHECK(layout.spec.width <= 2048);
	CHECK(layout.spec.width * layout.scale == doctest::Approx(800).epsilon(0.01));
	CHECK(layout.spec.height * layout.scale == doctest::Approx(4).epsilon(0.15));
}

TEST_CASE("[Light2D] Textures are sized to the light, up to the cap") {
	Params params;
	params.kind = Light2DShapeTexture::KIND_RADIAL;
	params.radius = 10;
	CHECK(Light2DShapeTexture::compute_layout(params).spec.width == 32);
	params.radius = 5000;
	params.max_texels = 128;
	CHECK(Light2DShapeTexture::compute_layout(params).spec.width == 128);
	params.max_texels = 512;
	CHECK(Light2DShapeTexture::compute_layout(params).spec.width == 512);
	// Radial and spot specs do not hold the radius: any radius with the same softness shares a texture.
	params.max_texels = 256;
	params.radius = 300;
	const Layout a = Light2DShapeTexture::compute_layout(params);
	params.radius = 900;
	const Layout b = Light2DShapeTexture::compute_layout(params);
	CHECK(a.spec == b.spec);
	CHECK(a.scale != b.scale);
}

TEST_CASE("[SceneTree][Light2D] Lights with equal parameters share one texture, made once") {
	const int cached_before = Light2DShapeTexture::get_cached_texture_count();
	const uint64_t bytes_before = Light2DShapeTexture::get_cached_byte_size();
	const uint64_t made_before = Light2DShapeTexture::get_generation_count();

	PointLight2D *a = memnew(PointLight2D);
	PointLight2D *b = memnew(PointLight2D);
	PointLight2D *c = memnew(PointLight2D);
	// The inner radius is the same part of the radius in all three, and both radii are past the cap: one texture, scaled.
	const real_t radii[3] = { 256, 256, 512 };
	PointLight2D *lights[3] = { a, b, c };
	for (int i = 0; i < 3; i++) {
		lights[i]->set_shape(PointLight2D::SHAPE_RADIAL);
		lights[i]->set_radius(radii[i]);
		lights[i]->set_inner_radius(radii[i] / 4);
		SceneTree::get_singleton()->get_root()->add_child(lights[i]);
	}

	Ref<Texture2D> ta = a->get_shape_texture();
	Ref<Texture2D> tb = b->get_shape_texture();
	CHECK(ta.is_valid());
	CHECK(ta == tb);
	CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before + 1);
	CHECK(Light2DShapeTexture::get_generation_count() - made_before == 1);
	CHECK(Light2DShapeTexture::get_cached_byte_size() - bytes_before == uint64_t(224) * 224 * 2); // At the cap.

	SUBCASE("a change makes a new texture and lets the old one go") {
		a->set_cone_angle(90); // Not used by a radial light, but the texture is only as old as what it holds.
		a->get_shape_texture();
		CHECK(Light2DShapeTexture::get_generation_count() - made_before == 1);
		a->set_inner_radius(30);
		Ref<Texture2D> changed = a->get_shape_texture();
		CHECK(changed != tb);
		CHECK(Light2DShapeTexture::get_generation_count() - made_before == 2);
		CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before + 2);
		b->set_inner_radius(30);
		CHECK(b->get_shape_texture() == changed); // Now equal to a's, so shared again.
		CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before + 2); // c still holds the first.
	}

	SUBCASE("freeing the lights frees the texture") {
		memdelete(a);
		CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before + 1);
		memdelete(b);
		CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before + 1); // c still uses it.
		memdelete(c);
		CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before);
		CHECK(Light2DShapeTexture::get_cached_byte_size() == bytes_before);
		return;
	}

	memdelete(a);
	memdelete(b);
	memdelete(c);
	CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before);
	CHECK(Light2DShapeTexture::get_cached_byte_size() == bytes_before);
}

TEST_CASE("[SceneTree][Light2D] Setting properties in a row makes one texture") {
	const uint64_t made_before = Light2DShapeTexture::get_generation_count();
	PointLight2D *light = memnew(PointLight2D);
	light->set_shape(PointLight2D::SHAPE_SPOT);
	light->set_radius(77);
	light->set_inner_radius(5);
	light->set_cone_angle(33);
	light->set_cone_inner_angle(11);
	light->set_texture_size(PointLight2D::TEXTURE_SIZE_HIGH);
	CHECK(Light2DShapeTexture::get_generation_count() == made_before);
	SceneTree::get_singleton()->get_root()->add_child(light);
	CHECK(Light2DShapeTexture::get_generation_count() - made_before == 1);
	memdelete(light);
}

TEST_CASE("[SceneTree][Light2D] The default shape is the texture and leaves existing lights alone") {
	const int cached_before = Light2DShapeTexture::get_cached_texture_count();
	PointLight2D *light = memnew(PointLight2D);
	CHECK(light->get_shape() == PointLight2D::SHAPE_TEXTURE);
	Ref<Image> image = Image::create_empty(8, 8, false, Image::FORMAT_RGBA8);
	Ref<ImageTexture> texture = ImageTexture::create_from_image(image);
	light->set_texture(texture);
	light->set_texture_scale(3);
	light->set_texture_offset(Vector2(4, 5));
	SceneTree::get_singleton()->get_root()->add_child(light);
	CHECK(light->get_texture() == texture);
	CHECK(light->get_shape_texture().is_null());
	CHECK(light->get_light_rect() == Rect2(Vector2(4, 5) - Vector2(12, 12), Vector2(24, 24)));
	CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before);

	SUBCASE("shape and back keeps the texture property") {
		light->set_shape(PointLight2D::SHAPE_LINE);
		CHECK(light->get_texture() == texture);
		CHECK(light->get_shape_texture().is_valid());
		light->set_shape(PointLight2D::SHAPE_TEXTURE);
		CHECK(light->get_shape_texture().is_null());
		CHECK(light->get_light_rect() == Rect2(Vector2(4, 5) - Vector2(12, 12), Vector2(24, 24)));
		CHECK(Light2DShapeTexture::get_cached_texture_count() == cached_before);
	}
	memdelete(light);
}

TEST_CASE("[SceneTree][Light2D] A shaped light reports the rectangle it covers") {
	PointLight2D *light = memnew(PointLight2D);
	SceneTree::get_singleton()->get_root()->add_child(light);
	light->set_shape(PointLight2D::SHAPE_RADIAL);
	light->set_radius(50);
	CHECK(light->get_light_rect().position.x == doctest::Approx(-50).epsilon(0.01));
	CHECK(light->get_light_rect().size.x == doctest::Approx(100).epsilon(0.01));
	light->set_texture_offset(Vector2(10, 20));
	CHECK(light->get_light_rect().get_center().is_equal_approx(Vector2(10, 20)));
	light->set_shape(PointLight2D::SHAPE_SPOT);
	light->set_cone_angle(60);
	light->set_radius(100);
	// A narrow cone covers the box around it, not the circle: the centre is half way to the rim.
	CHECK(light->get_light_rect().get_center().x == doctest::Approx(10 + 50).epsilon(0.05));
	CHECK(light->get_light_rect().size.x == doctest::Approx(100).epsilon(0.05));
	memdelete(light);
}

TEST_CASE("[Light2D][Benchmark] Generation time and memory per shape and size") {
	struct Row {
		const char *name;
		Light2DShapeTexture::Kind kind;
	};
	const Row rows[] = {
		{ "radial", Light2DShapeTexture::KIND_RADIAL },
		{ "spot", Light2DShapeTexture::KIND_SPOT },
		{ "rect", Light2DShapeTexture::KIND_RECT },
		{ "line", Light2DShapeTexture::KIND_LINE },
		{ "polygon (12 points)", Light2DShapeTexture::KIND_POLYGON },
	};
	for (const Row &row : rows) {
		for (int cap : { 128, 256, 512 }) {
			Params params;
			params.kind = row.kind;
			params.radius = 1000;
			params.size = Size2(1000, 600);
			params.length = 1000;
			params.width = 200;
			for (int i = 0; i < 12; i++) {
				params.polygon.push_back(Vector2(Math::cos(i * Math::TAU / 12), Math::sin(i * Math::TAU / 12)) * (i % 2 ? 300 : 500));
			}
			params.falloff = make_curve({ Vector2(0, 1), Vector2(1, 0) });
			params.max_texels = cap;
			const Layout layout = Light2DShapeTexture::compute_layout(params);
			const uint64_t start = OS::get_singleton()->get_ticks_usec();
			Ref<Image> image = Light2DShapeTexture::generate_image(layout.spec);
			const uint64_t usec = OS::get_singleton()->get_ticks_usec() - start;
			MESSAGE(String(row.name), " cap ", cap, ": ", layout.spec.width, " x ", layout.spec.height, " texels, ", layout.spec.get_byte_size() / 1024.0, " KiB, ", usec / 1000.0, " ms");
		}
	}
}

} // namespace TestLight2DShapes
