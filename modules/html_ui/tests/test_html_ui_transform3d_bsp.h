/**************************************************************************/
/*  test_html_ui_transform3d_bsp.h                                        */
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
#include "tests/test_macros.h"

#include "modules/html_ui/layout/transform_context.h"
#include "modules/html_ui/paint/projection_layer.h"
#include "modules/html_ui/style/transform_matrix.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_ui_tester.h"
#include "modules/html_ui/view/html_view.h"

// The leftovers of 3D transforms (task 236): planes of a 3D rendering context that cross are cut along the line (BSP) and drawn in the order
// the pieces have; mix-blend-mode on a plane; a static plane's picture is rendered once; getBoundingClientRect() through perspective and
// flattening, against numbers Chrome 159 gave for the same page. How they look is the pixel harness's job (t3d_bsp_*, t3d_blend*, t3d_text*).

namespace TestHtmlUITransform3DBsp {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

static String id_at(HtmlView *p_view, const Vector2 &p_point) {
	Ref<HtmlElement> e = p_view->get_element_at(p_point);
	return e.is_valid() ? e->get_id() : String();
}

static BoxId box_of(HtmlView *p_view, const String &p_id) {
	return *p_view->get_layout_tree().node_to_box.getptr(p_view->get_element_by_id(p_id)->get_node());
}

static int count_projected(const DisplayList &p_list) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += (op.type == PAINT_PUSH_LAYER && op.x().viewport_index >= 0 && p_list.viewports[op.x().viewport_index].projected) ? 1 : 0;
	}
	return n;
}

// Two cards of one context that cross along the vertical line through their common centre: each is in front of the other on one side.
static const char *CROSS = "<div id=ctx style='perspective:700px;position:absolute;left:0;top:0;width:400px;height:300px;transform-style:preserve-3d'>"
						   "<div id=a style='position:absolute;left:100px;top:50px;width:200px;height:150px;background:#c33;transform:rotateY(50deg)'></div>"
						   "<div id=b style='position:absolute;left:100px;top:50px;width:200px;height:150px;background:#33c;transform:rotateY(-50deg)'></div></div>";

TEST_CASE("[HtmlUI][Transform3D][BSP] planes that cross are cut along the line, and the pointer finds the nearer piece") {
	HtmlView *view = make_view(CROSS);
	const LayoutTree &tree = view->get_layout_tree();
	LocalVector<TransformPlane> planes;
	transform_collect_planes(tree, box_of(view, "ctx"), planes, true);
	// One card is the splitter and stays whole; the other is cut along the line it crosses it on, into a piece behind and a piece in front.
	int pieces_a = 0, pieces_b = 0;
	for (const TransformPlane &pl : planes) {
		pieces_a += (pl.box == box_of(view, "a") && pl.is_piece()) ? 1 : 0;
		pieces_b += (pl.box == box_of(view, "b") && pl.is_piece()) ? 1 : 0;
	}
	CHECK(pieces_a + pieces_b == 2);
	CHECK((pieces_a == 2 || pieces_b == 2));
	const BoxId cut = pieces_a == 2 ? box_of(view, "a") : box_of(view, "b");
	int left = -1, right = -1;
	for (uint32_t i = 0; i < planes.size(); i++) {
		if (planes[i].box == cut && planes[i].is_piece()) {
			if (planes[i].contains(Vector2(130, 125))) {
				left = (int)i;
			}
			if (planes[i].contains(Vector2(270, 125))) {
				right = (int)i;
			}
		}
	}
	CHECK(left >= 0);
	CHECK(right >= 0);
	CHECK(left != right);
	// Along a line through the middle of both, what the pointer finds is what is nearer there (the larger z / w of the two planes).
	bool seen_a = false, seen_b = false;
	for (int x : { 150, 170, 190, 210, 230, 250 }) {
		double depth[2] = {};
		const char *ids[2] = { "a", "b" };
		for (int k = 0; k < 2; k++) {
			bool any = false;
			const Matrix4 m = transform_box_matrix(tree, box_of(view, ids[k]), &any);
			Vector2 local, out;
			REQUIRE(m.unproject_to_plane(Vector2(x, 125), local));
			REQUIRE(m.project_plane_point(local, out, &depth[k]));
		}
		const String expected = depth[0] > depth[1] ? "a" : "b";
		CHECK_MESSAGE(id_at(view, Vector2(x, 125)) == expected, vformat("x = %d", x));
		seen_a = seen_a || expected == "a";
		seen_b = seen_b || expected == "b";
	}
	CHECK(seen_a);
	CHECK(seen_b);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Transform3D][BSP] a cut plane is one picture of the whole plane that its pieces share, each cut to its polygon with a hard edge on the cut") {
	HtmlView *view = make_view(CROSS);
	const DisplayList &list = view->get_display_list();
	// The grouping element draws nothing and cuts nothing: two pieces of one card, and the other card whole.
	CHECK(count_projected(list) == 3);
	int pieces = 0, cut_edges = 0;
	for (const ViewportSpec &vs : list.viewports) {
		REQUIRE(vs.projected);
		if (vs.piece.is_empty()) {
			continue;
		}
		pieces++;
		CHECK(vs.rect.size.x == doctest::Approx(200.0f)); // the picture is the whole card's (task 366); the polygon is the piece
		for (int i = 0; i < vs.piece.size(); i++) {
			cut_edges += vs.piece[i].z == 0.0f ? 1 : 0;
		}
	}
	CHECK(pieces == 2);
	CHECK(cut_edges >= 2); // a cut edge to each piece
	memdelete(view);
	// Planes that do not cross are not cut.
	HtmlView *apart = make_view("<div id=ctx style='perspective:700px;position:absolute;left:0;top:0;width:400px;height:300px;transform-style:preserve-3d'>"
								"<div style='position:absolute;left:20px;top:50px;width:100px;height:100px;background:#c33;transform:translateZ(-50px) rotateY(20deg)'></div>"
								"<div style='position:absolute;left:150px;top:50px;width:100px;height:100px;background:#33c;transform:translateZ(50px) rotateY(20deg)'></div></div>");
	CHECK(count_projected(apart->get_display_list()) == 2);
	for (const ViewportSpec &vs : apart->get_display_list().viewports) {
		CHECK(vs.piece.is_empty());
	}
	memdelete(apart);
}

TEST_CASE("[HtmlUI][Transform3D][BSP] a ring of planes that no whole-plane order can draw is cut into one that can") {
	// Three bars, each over the next and under the one before (a cyclic overlap): BSP cuts at least one of them.
	HtmlView *view = make_view("<div style='perspective:800px;position:absolute;left:0;top:0;width:400px;height:300px'><div id=ctx style='position:absolute;left:70px;top:60px;width:200px;height:140px;transform-style:preserve-3d;transform:rotateX(-15deg) rotateY(-25deg)'>"
							   "<div style='position:absolute;width:260px;height:40px;left:-30px;top:0;background:#d33;transform-origin:130px 20px;transform:rotateY(30deg)'></div>"
							   "<div style='position:absolute;width:260px;height:40px;left:-30px;top:0;background:#3a3;transform-origin:130px 20px;transform:rotateZ(60deg) rotateX(30deg)'></div>"
							   "<div style='position:absolute;width:260px;height:40px;left:-30px;top:0;background:#33d;transform-origin:130px 20px;transform:rotateZ(120deg) rotateY(-30deg)'></div></div></div>");
	int pieces = 0;
	for (const ViewportSpec &vs : view->get_display_list().viewports) {
		pieces += vs.piece.is_empty() ? 0 : 1;
	}
	CHECK(pieces >= 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Transform3D][BSP] mix-blend-mode on a plane is the plane's own blend, and only where nothing groups it") {
	HtmlView *view = make_view("<div id=a style='position:absolute;left:20px;top:20px;width:100px;height:80px;background:#c33;transform:perspective(400px) rotateY(40deg);mix-blend-mode:multiply'></div>"
							   "<div id=b style='position:absolute;left:220px;top:20px;width:100px;height:80px;background:#c33;transform:perspective(400px) rotateY(40deg)'></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.viewports.size() == 2);
	CHECK(list.viewports[0].projected);
	CHECK(list.viewports[0].blend == BLEND_MULTIPLY);
	CHECK(list.viewports[1].projected);
	CHECK(list.viewports[1].blend == BLEND_NORMAL);
	// The shader that blends has the blend functions, the plain one none.
	CHECK(html_ui_projection_shader_code(true).contains("screen_texture"));
	CHECK(html_ui_projection_shader_code(true).contains("blend_channel"));
	CHECK(!html_ui_projection_shader_code(false).contains("screen_texture"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Transform3D][BSP] a plane's picture is static unless something in it moves by itself") {
	HtmlView *view = make_view("<div id=a style='position:absolute;left:20px;top:20px;width:100px;height:80px;background:#c33;transform:perspective(400px) rotateY(40deg)'>text</div>"
							   "<div id=b style='position:absolute;left:220px;top:20px;width:100px;height:80px;transform:perspective(400px) rotateY(40deg)'><canvas id=c width=40 height=30></canvas></div>");
	Ref<Image> img = Image::create_empty(8, 8, false, Image::FORMAT_RGBA8);
	img->fill(Color(0, 1, 0, 1));
	view->get_element_by_id("c")->set_canvas_texture(ImageTexture::create_from_image(img));
	view->update_now();
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.viewports.size() == 2);
	CHECK(list.viewports[0].is_static);
	CHECK_FALSE(list.viewports[1].is_static); // a canvas is drawn into without a repaint
	memdelete(view);
}

TEST_CASE("[HtmlUI][Transform3D][BSP] the bounding box of a transformed element is where Chrome puts it") {
	// The numbers are getBoundingClientRect() of the same page in Chrome 159 (x, y, width, height).
	HtmlView *view = make_view(
			"<div style='position:absolute;left:20px;top:20px;width:200px;height:100px;perspective:400px'>"
			"<div id=b style='width:200px;height:100px;transform:rotateY(45deg)'></div></div>"
			"<div style='position:absolute;left:20px;top:150px;width:200px;height:100px;perspective:400px'>"
			"<div id=c style='width:200px;height:100px;transform-style:preserve-3d;transform:rotateY(30deg)'><div id=c1 style='width:100px;height:50px;transform:translateZ(80px) rotateX(20deg)'></div></div></div>"
			"<div style='position:absolute;left:250px;top:20px;width:100px;height:100px;perspective:400px'>"
			"<div id=d style='width:100px;height:100px;transform:rotateY(60deg)'><div id=d1 style='width:50px;height:50px;transform:translateZ(100px)'></div></div></div>"
			"<div style='position:absolute;left:250px;top:150px;width:100px;height:100px;perspective:100px'>"
			"<div id=e style='width:100px;height:100px;transform:translateZ(90px)'></div>"
			"<div id=f style='width:100px;height:100px;transform:translateZ(150px)'></div></div>");
	struct Expect {
		const char *id;
		Rect2 rect;
	};
	const Expect expected[] = {
		{ "b", Rect2(34.105f, 9.263f, 145.983f, 121.474f) },
		{ "c", Rect2(21.026f, 142.857f, 175.954f, 114.286f) },
		{ "c1", Rect2(49.367f, 132.678f, 125.410f, 65.456f) },
		{ "d", Rect2(271.965f, 13.930f, 50.593f, 112.139f) },
		{ "d1", Rect2(271.965f, 13.930f, 28.035f, 56.070f) }, // flattened into d: its translateZ does nothing
		{ "e", Rect2(-200, -300, 1000, 1000) },
		{ "f", Rect2(200, -100, 200, 200) }, // brought past the viewer's eye: mirrored, not dropped
	};
	for (const Expect &e : expected) {
		const Rect2 got = view->get_element_by_id(e.id)->get_transformed_bounding_rect();
		CHECK_MESSAGE(got.position.distance_to(e.rect.position) < 0.2f, vformat("%s position %s, Chrome %s", e.id, String(got.position), String(e.rect.position)));
		CHECK_MESSAGE(got.size.distance_to(e.rect.size) < 0.3f, vformat("%s size %s, Chrome %s", e.id, String(got.size), String(e.rect.size)));
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Transform3D][BSP] the test API aims at where a transformed element is drawn") {
	Ref<HtmlUITester> t = HtmlUITester::from_html("<style>body{margin:0} #a{position:absolute;left:0;top:0;width:100px;height:60px;background:#c33;transform:translate(220px, 100px) rotate(20deg)}"
												  " #p{position:absolute;left:0;top:200px;width:100px;height:60px;perspective:300px;} #q{width:100px;height:60px;background:#33c;transform:translateX(250px) rotateY(30deg)}</style>"
												  "<div id=a></div><div id=p><div id=q></div></div>",
			Vector2(400, 300));
	t->set_print_failures(false);
	const Rect2 r = t->get_rect("#a");
	CHECK(r.position.x > 200.0f); // where it is drawn, not where layout put it
	CHECK(t->click("#a")); // strict hit testing: the centre of the box it is drawn in is on the element
	CHECK(t->click("#q"));
	CHECK(t->get_failure_count() == 0);
}

TEST_CASE("[HtmlUI][Paint] a box is snapped to whole pixels edge by edge, as Blink does") {
	const Rect2 r = snap_box_rect(Rect2(10.4f, 40.6f, 120.5f, 20.0f));
	CHECK(r.position == Vector2(10, 41));
	CHECK(r.size == Vector2(121, 20)); // 130.9 rounds to 131: the size is the difference of the rounded edges
	CHECK(snap_box_rect(Rect2(5.5f, 5.5f, 0.2f, 10.0f)).size.x == 0.0f); // snaps to nothing
	const Rect2 same = snap_box_rect(Rect2(3, 4, 50, 60));
	CHECK(same == Rect2(3, 4, 50, 60));
}

} // namespace TestHtmlUITransform3DBsp
