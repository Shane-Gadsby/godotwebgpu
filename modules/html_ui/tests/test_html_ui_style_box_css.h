/**************************************************************************/
/*  test_html_ui_style_box_css.h                                          */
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

#include "scene/resources/image_texture.h"
#include "scene/resources/style_box_flat.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/theme/style_box_css.h"
#include "modules/html_ui/view/css_style_sheet.h"

// The StyleBox a Theme sheet makes for what a StyleBoxFlat cannot show (task 353): an inset shadow, several shadows, a gradient on a
// shaped box. The geometry is checked as areas and extents, not as pictures: the meshes are what draw() hands the canvas item.

namespace TestHtmlUIStyleBoxCss {

static Ref<Theme> make_theme(const String &p_css) {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source(p_css);
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_stylesheet(sheet);
	return theme;
}

static Ref<StyleBoxCss> css_box(const Ref<Theme> &p_theme, const String &p_type, const String &p_name = "normal") {
	Ref<StyleBoxCss> box = p_theme->get_stylebox(p_name, p_type);
	REQUIRE(box.is_valid());
	return box;
}

static bool has_warning(const Ref<Theme> &p_theme, const String &p_part) {
	for (const String &w : p_theme->get_stylesheet_warnings()) {
		if (w.contains(p_part)) {
			return true;
		}
	}
	return false;
}

static double area(const StyleBoxCss::Triangles &p_mesh) {
	double sum = 0.0;
	for (int i = 0; i + 2 < p_mesh.indices.size(); i += 3) {
		const Vector2 a = p_mesh.points[p_mesh.indices[i]];
		const Vector2 b = p_mesh.points[p_mesh.indices[i + 1]];
		const Vector2 c = p_mesh.points[p_mesh.indices[i + 2]];
		sum += Math::abs((double)(b - a).cross(c - a)) * 0.5;
	}
	return sum;
}

static double total_area(const Vector<StyleBoxCss::Triangles> &p_meshes) {
	double sum = 0.0;
	for (const StyleBoxCss::Triangles &m : p_meshes) {
		sum += area(m);
	}
	return sum;
}

static Rect2 extent(const Vector<StyleBoxCss::Triangles> &p_meshes) {
	bool first = true;
	Rect2 r;
	for (const StyleBoxCss::Triangles &m : p_meshes) {
		for (const Vector2 &p : m.points) {
			if (first) {
				r = Rect2(p, Vector2());
				first = false;
			} else {
				r.expand_to(p);
			}
		}
	}
	return r;
}

static float max_alpha(const Vector<StyleBoxCss::Triangles> &p_meshes) {
	float a = 0.0f;
	for (const StyleBoxCss::Triangles &m : p_meshes) {
		for (const Color &c : m.colors) {
			a = MAX(a, c.a);
		}
	}
	return a;
}

TEST_CASE("[HtmlUI][StyleBoxCss][SceneTree] a sheet makes a StyleBoxCss for an inner shadow, several shadows and a gradient on a shaped box") {
	Ref<Theme> theme = make_theme(
			"Button { background: #202020; border: 1px solid #666666; border-radius: 6px; padding: 4px;"
			"  box-shadow: 0 2px 6px #000000, inset 0 1px 0 #ffffff40; }\n"
			"PanelContainer { background: linear-gradient(#ff0000, #0000ff); border-radius: 8px; }\n"
			"Panel { background: #303030; box-shadow: 1px 2px 4px #000000; border-radius: 3px; }\n"
			"Label { background: linear-gradient(#ff0000, #0000ff); }\n");
	Ref<StyleBoxCss> button = css_box(theme, "Button");
	CHECK(button->get_shadow_count() == 2);
	CHECK_FALSE(button->is_shadow_inset(0));
	CHECK(button->is_shadow_inset(1));
	CHECK(button->get_shadow_color(1).is_equal_approx(Color::html("#ffffff40")));
	REQUIRE(button->get_base().is_valid());
	CHECK(button->get_base()->get_bg_color().is_equal_approx(Color::html("#202020")));
	CHECK(button->get_base()->get_corner_radius(CORNER_TOP_LEFT) == 6);
	CHECK(button->get_base()->get_border_width(SIDE_LEFT) == 1);
	CHECK(button->get_content_margin(SIDE_LEFT) == 5.0f);
	CHECK(button->get_minimum_size() == Size2(10, 10));
	CHECK_FALSE(has_warning(theme, "inset box-shadow"));
	CHECK_FALSE(has_warning(theme, "more than one box-shadow"));

	// A gradient on a rounded box is a layer now, not the colour halfway.
	Ref<StyleBoxCss> gradient = css_box(theme, "PanelContainer", "panel");
	CHECK(gradient->get_layer_count() == 1);
	CHECK(gradient->get_shadow_count() == 0);
	CHECK_FALSE(has_warning(theme, "a gradient on a box with a border"));

	// One outer shadow and nothing else stays the engine's own StyleBoxFlat.
	CHECK(Object::cast_to<StyleBoxFlat>(theme->get_stylebox("panel", "Panel").ptr()));
	// A plain gradient is still a StyleBoxTexture.
	CHECK_FALSE(Object::cast_to<StyleBoxCss>(theme->get_stylebox("normal", "Label").ptr()));
}

TEST_CASE("[HtmlUI][StyleBoxCss][SceneTree] a hard inner shadow covers exactly its strip of the padding box") {
	Ref<Theme> theme = make_theme("Button { background: #202020; box-shadow: inset 0 2px 0 #ff0000; }\n");
	Ref<StyleBoxCss> box = css_box(theme, "Button");
	const Rect2 rect(10, 20, 100, 40);
	Vector<StyleBoxCss::Triangles> meshes;
	box->build_meshes(rect, 2, meshes);
	REQUIRE(meshes.size() == 1);
	// The hole is the box moved down 2px, so the shadow is the top 2px of it: 100 x 2.
	CHECK(Math::abs(total_area(meshes) - 200.0) < 0.5);
	const Rect2 seen = extent(meshes);
	CHECK(seen.position.is_equal_approx(rect.position));
	CHECK(seen.size.is_equal_approx(Size2(100, 2)));
	CHECK(Math::is_equal_approx(max_alpha(meshes), 1.0f));
	// Nothing is drawn below, over or between the layers.
	Vector<StyleBoxCss::Triangles> others;
	box->build_meshes(rect, 0, others);
	box->build_meshes(rect, 1, others);
	CHECK(others.is_empty());
}

TEST_CASE("[HtmlUI][StyleBoxCss][SceneTree] an inner shadow follows the border and the rounded corners, and a blur fades it") {
	Ref<Theme> theme = make_theme(
			"Button { background: #202020; border: 3px solid #666666; border-radius: 10px;"
			"  box-shadow: inset 0 0 8px 2px #00ff00; }\n");
	Ref<StyleBoxCss> box = css_box(theme, "Button");
	const Rect2 rect(0, 0, 80, 50);
	Vector<StyleBoxCss::Triangles> meshes;
	box->build_meshes(rect, 2, meshes);
	REQUIRE(meshes.size() == 1);
	// Everything is inside the padding box (the border box less the 3px border).
	const Rect2 padding(3, 3, 74, 44);
	const Rect2 seen = extent(meshes);
	CHECK(seen.position.x >= padding.position.x - 0.01f);
	CHECK(seen.position.y >= padding.position.y - 0.01f);
	CHECK(seen.get_end().x <= padding.get_end().x + 0.01f);
	CHECK(seen.get_end().y <= padding.get_end().y + 0.01f);
	// It fades inwards: the box's edge is 2px (the spread) outside the hole's, where a blur of sigma 4px has come to about 0.7, and it is
	// clear a blur (8px) plus the spread in from it.
	CHECK(max_alpha(meshes) > 0.6f);
	CHECK(max_alpha(meshes) < 0.8f);
	float inner_alpha = 1.0f;
	for (const Color &c : meshes[0].colors) {
		inner_alpha = MIN(inner_alpha, c.a);
	}
	CHECK(inner_alpha < 0.001f);
	// The corners are rounded: the area is less than a square cornered ring of the same width would be.
	CHECK(total_area(meshes) < 74.0 * 44.0);
	CHECK(total_area(meshes) > 0.0);
}

TEST_CASE("[HtmlUI][StyleBoxCss][SceneTree] outer shadows are cut out of a box that is not opaque") {
	Ref<Theme> theme = make_theme(
			"Button { background: #20202080; box-shadow: 0 0 0 4px #ff0000, 0 0 0 8px #0000ff; }\n"
			"PanelContainer { background: #202020; box-shadow: 0 0 0 4px #ff0000, 0 0 0 8px #0000ff; }\n");
	const Rect2 rect(20, 20, 100, 40);
	Vector<StyleBoxCss::Triangles> glass;
	css_box(theme, "Button")->build_meshes(rect, 0, glass);
	REQUIRE(glass.size() == 2);
	// Two rings: 4px around the box, and 8px around it (the outer one drawn first, whole).
	const double ring_4 = 108.0 * 48.0 - 100.0 * 40.0;
	const double ring_8 = 116.0 * 56.0 - 100.0 * 40.0;
	CHECK(Math::abs(area(glass[0]) - ring_8) < 1.0); // the last shadow is drawn first
	CHECK(Math::abs(area(glass[1]) - ring_4) < 1.0);
	// An opaque box hides what is under it: the shadows are whole.
	Vector<StyleBoxCss::Triangles> solid;
	css_box(theme, "PanelContainer", "panel")->build_meshes(rect, 0, solid);
	REQUIRE(solid.size() == 2);
	CHECK(Math::abs(area(solid[1]) - 108.0 * 48.0) < 1.0);
	CHECK(Math::abs(area(solid[0]) - 116.0 * 56.0) < 1.0);
}

TEST_CASE("[HtmlUI][StyleBoxCss][SceneTree] a blurred outer shadow reaches a blur beyond its shape and fades to nothing") {
	Ref<Theme> theme = make_theme("Button { background: #202020; border-radius: 6px; box-shadow: 4px 6px 10px #000000, 0 0 3px #ff0000; }\n");
	Ref<StyleBoxCss> box = css_box(theme, "Button");
	const Rect2 rect(0, 0, 100, 40);
	Vector<StyleBoxCss::Triangles> meshes;
	box->build_meshes(rect, 0, meshes);
	REQUIRE(meshes.size() == 2);
	// The first shadow of the rule is drawn last: it is 4,6 off, 10px of blur.
	const Rect2 seen = extent(Vector<StyleBoxCss::Triangles>({ meshes[1] }));
	CHECK(seen.position.is_equal_approx(Vector2(4 - 10, 6 - 10)));
	CHECK(seen.get_end().is_equal_approx(Vector2(104 + 10, 46 + 10)));
	CHECK(Math::is_equal_approx(max_alpha(Vector<StyleBoxCss::Triangles>({ meshes[1] })), 1.0f));
	float lowest = 1.0f;
	for (const Color &c : meshes[1].colors) {
		lowest = MIN(lowest, c.a);
	}
	CHECK(lowest < 0.001f);
	// The draw rect holds the shadow, so a Control repaints it.
	const Rect2 drawn = box->get_draw_rect(rect);
	CHECK(drawn.encloses(Rect2(Vector2(-6, -4), Vector2(120, 60))));
}

TEST_CASE("[HtmlUI][StyleBoxCss][SceneTree] a gradient layer covers the padding box, with texture coordinates from 0 to 1") {
	Ref<Theme> theme = make_theme("PanelContainer { background: linear-gradient(#ff0000, #0000ff), linear-gradient(#00ff00, #ffff00); border: 4px solid #ffffff; border-radius: 12px; }\n");
	Ref<StyleBoxCss> box = css_box(theme, "PanelContainer", "panel");
	REQUIRE(box->get_layer_count() == 2);
	const Rect2 rect(0, 0, 100, 60);
	Vector<StyleBoxCss::Triangles> meshes;
	box->build_meshes(rect, 1, meshes);
	REQUIRE(meshes.size() == 2);
	CHECK(meshes[0].texture_layer == 1); // the last layer is the bottom one
	CHECK(meshes[1].texture_layer == 0);
	for (const StyleBoxCss::Triangles &m : meshes) {
		REQUIRE(m.uvs.size() == m.points.size());
		Rect2 uv_extent(m.uvs[0], Vector2());
		for (const Vector2 &uv : m.uvs) {
			uv_extent.expand_to(uv);
		}
		// The padding box is the texture; the half pixel rim of anti-aliasing is a hair outside it.
		CHECK(uv_extent.position.x > -0.02f);
		CHECK(uv_extent.position.y > -0.02f);
		CHECK(uv_extent.get_end().x < 1.02f);
		CHECK(uv_extent.get_end().y < 1.02f);
		CHECK(uv_extent.size.x > 0.98f);
		CHECK(uv_extent.size.y > 0.98f);
		// The padding box and its half pixel rim: 93 x 53 with corners of 8.5px (12px less the 4px border, and the rim), each taking
		// r^2 (1 - pi/4) off.
		const double expected = 93.0 * 53.0 - 4.0 * 8.5 * 8.5 * (1.0 - Math::PI / 4.0);
		CHECK(Math::abs(area(m) - expected) < 6.0);
		float rim = 1.0f;
		for (const Color &c : m.colors) {
			rim = MIN(rim, c.a);
		}
		CHECK(rim < 0.01f);
	}
}

TEST_CASE("[HtmlUI][StyleBoxCss][SceneTree] draw() adds the meshes and the box's own parts to a canvas item") {
	Ref<Theme> theme = make_theme(
			"Button { background: linear-gradient(#ff0000, #0000ff); border: 2px solid #ffffff; border-radius: 6px;"
			"  box-shadow: 0 3px 8px #000000, inset 0 1px 2px #ffffff80; }\n");
	Ref<StyleBoxCss> box = css_box(theme, "Button");
	RenderingServer *rs = RenderingServer::get_singleton();
	RID item = rs->canvas_item_create();
	box->draw(item, Rect2(0, 0, 120, 40));
	box->draw(item, Rect2(0, 0, 10, 4)); // smaller than its own border and blur: nothing may go wrong
	box->draw(item, Rect2(0, 0, 0, 0));
	rs->free_rid(item);
	CHECK(box->get_draw_rect(Rect2(0, 0, 120, 40)).size.x >= 120.0f);
}

} // namespace TestHtmlUIStyleBoxCss
