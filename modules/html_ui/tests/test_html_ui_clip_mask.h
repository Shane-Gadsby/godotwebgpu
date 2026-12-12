/**************************************************************************/
/*  test_html_ui_clip_mask.h                                              */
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

#include "modules/html_ui/paint/clip_geometry.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// clip-path, mask-*, -webkit-text-stroke, paint-order and -webkit-box-reflect (CSS Masking 1 and the WebKit extensions): parsing and
// computed values, interpolation, the geometry a shape resolves to, hit testing, and the layers they put in the display list. How they
// look is the pixel harness's job (tests/pixel/fixtures/clip_*, mask_*, text_stroke, box_reflect), against Chrome.

namespace TestHtmlUIClipMask {

using namespace HtmlUI;
using TestHtmlUIStyle::value_of;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

// The element with this id under the point (INVALID when the point hits nothing of it).
static String id_at(HtmlView *p_view, const Vector2 &p_point) {
	const LayoutTree &t = p_view->get_layout_tree();
	BoxId b = t.hit_test(p_point);
	while (b != INVALID_BOX && t.boxes[b].node == INVALID_NODE) {
		b = t.boxes[b].parent;
	}
	return b == INVALID_BOX ? String() : String(p_view->get_dom().get(t.boxes[b].node).id);
}

static int count_ops(const DisplayList &p_list, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Clip] clip-path parses the basic shapes and geometry boxes") {
	CHECK(value_of("clip-path", "none") == "none");
	CHECK(value_of("clip-path", "inset(10px)") == "inset(10px)");
	CHECK(value_of("clip-path", "inset(10px 20px)") == "inset(10px 20px)");
	CHECK(value_of("clip-path", "inset(1px 2px 3px 4px)") == "inset(1px 2px 3px 4px)");
	CHECK(value_of("clip-path", "inset(5% round 10px)") == "inset(5% round 10px)");
	CHECK(value_of("clip-path", "inset(0 round 4px 8px / 2px 6px)") == "inset(0px round 4px 8px / 2px 6px)");
	CHECK(value_of("clip-path", "circle(40%)") == "circle(40% at 50% 50%)");
	CHECK(value_of("clip-path", "circle()") == "circle(closest-side at 50% 50%)");
	CHECK(value_of("clip-path", "circle(farthest-side at left top)") == "circle(farthest-side at 0px 0px)");
	CHECK(value_of("clip-path", "circle(10px at 20px 30%)") == "circle(10px at 20px 30%)");
	CHECK(value_of("clip-path", "ellipse(30px 40px)") == "ellipse(30px 40px at 50% 50%)");
	CHECK(value_of("clip-path", "ellipse(closest-side 20% at 10% 90%)") == "ellipse(closest-side 20% at 10% 90%)");
	CHECK(value_of("clip-path", "polygon(0 0, 100% 0, 50% 100%)") == "polygon(0px 0px, 100% 0px, 50% 100%)");
	CHECK(value_of("clip-path", "polygon(evenodd, 0 0, 10px 0, 0 10px)") == "polygon(evenodd, 0px 0px, 10px 0px, 0px 10px)");
	CHECK(value_of("clip-path", "polygon(nonzero, 0 0, 10px 0, 0 10px)") == "polygon(0px 0px, 10px 0px, 0px 10px)");
	CHECK(value_of("clip-path", "path('M0 0 L10 10 Z')") == "path(\"M0 0 L10 10 Z\")");
	CHECK(value_of("clip-path", "path(evenodd, 'M0 0 L10 10 Z')") == "path(evenodd, \"M0 0 L10 10 Z\")");
	CHECK(value_of("clip-path", "padding-box") == "padding-box");
	CHECK(value_of("clip-path", "fill-box") == "content-box");
	CHECK(value_of("clip-path", "stroke-box") == "border-box");
	CHECK(value_of("clip-path", "view-box") == "border-box");
	CHECK(value_of("clip-path", "circle(50%) content-box") == "circle(50% at 50% 50%) content-box");
	CHECK(value_of("clip-path", "margin-box inset(1px)") == "inset(1px) margin-box");
	CHECK(value_of("-webkit-clip-path", "circle(5px)") == "circle(5px at 50% 50%)");
	// rect() and xywh() are insets from the edges.
	CHECK(value_of("clip-path", "rect(10px 80px 60px 20px)") == "inset(10px calc(100% - 80px) calc(100% - 60px) 20px)");
	CHECK(value_of("clip-path", "xywh(10px 20px 50px 40px round 5px)") == "inset(20px calc(100% - 60px) calc(100% - 60px) 10px round 5px)");
}

TEST_CASE("[HtmlUI][Clip] clip-path rejects what is not a clip") {
	CHECK(value_of("clip-path", "inset()") == "<invalid>");
	CHECK(value_of("clip-path", "inset(1px 2px 3px 4px 5px)") == "<invalid>");
	CHECK(value_of("clip-path", "circle(-5px)") == "<invalid>");
	CHECK(value_of("clip-path", "ellipse(10px)") == "<invalid>");
	CHECK(value_of("clip-path", "polygon()") == "<invalid>");
	CHECK(value_of("clip-path", "polygon(0 0, 1px)") == "<invalid>");
	CHECK(value_of("clip-path", "path()") == "<invalid>");
	CHECK(value_of("clip-path", "star(5)") == "<invalid>");
	CHECK(value_of("clip-path", "border-box padding-box") == "<invalid>");
	CHECK(value_of("clip-path", "inset(1px) inset(2px)") == "<invalid>");
	CHECK(value_of("clip-path", "none inset(1px)") == "<invalid>");
}

TEST_CASE("[HtmlUI][Clip] clip-path shapes interpolate and others flip halfway") {
	TestHtmlUIStyle::Page p("<div id=a></div>", "#a { clip-path: inset(0 100% 0 0); transition: clip-path 1s linear } #a.on { clip-path: inset(0 0 0 0) }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.set_attr("a", "class", "on");
	CHECK(p.engine.has_active_animations());
	p.engine.animate(p.dom, p.result, 0.25);
	CHECK(p.computed("a", "clip-path") == "inset(0px 75% 0px 0px)");
	p.engine.animate(p.dom, p.result, 2.0);
	CHECK(p.computed("a", "clip-path") == "inset(0px)");

	TestHtmlUIStyle::Page c("<div id=a></div>", "#a { clip-path: circle(0px at 50% 50%); transition: clip-path 1s linear } #a.on { clip-path: circle(100px at 0% 100%) }");
	c.engine.animate(c.dom, c.result, 0.0);
	c.set_attr("a", "class", "on");
	c.engine.animate(c.dom, c.result, 0.5);
	CHECK(c.computed("a", "clip-path") == "circle(50px at 25% 75%)");

	TestHtmlUIStyle::Page g("<div id=a></div>", "#a { clip-path: polygon(0 0, 10px 0, 0 10px); transition: clip-path 1s linear } #a.on { clip-path: polygon(0 0, 30px 0, 0 50px) }");
	g.engine.animate(g.dom, g.result, 0.0);
	g.set_attr("a", "class", "on");
	g.engine.animate(g.dom, g.result, 0.5);
	CHECK(g.computed("a", "clip-path") == "polygon(0px 0px, 20px 0px, 0px 30px)");

	// A circle and an inset cannot blend, nor can a shape and none: the value flips at 50%.
	TestHtmlUIStyle::Page f("<div id=a></div>", "#a { clip-path: circle(10px); transition: clip-path 1s linear } #a.on { clip-path: inset(3px) }");
	f.engine.animate(f.dom, f.result, 0.0);
	f.set_attr("a", "class", "on");
	f.engine.animate(f.dom, f.result, 0.25);
	CHECK(f.computed("a", "clip-path") == "circle(10px at 50% 50%)");
	f.engine.animate(f.dom, f.result, 0.75);
	CHECK(f.computed("a", "clip-path") == "inset(3px)");

	// A CSS animation (a reveal) drives it as well.
	TestHtmlUIStyle::Page k("<div id=a></div>", "@keyframes reveal { from { clip-path: inset(0 100% 0 0) } to { clip-path: inset(0) } } #a { animation: reveal 2s linear }");
	k.engine.animate(k.dom, k.result, 0.0);
	k.engine.animate(k.dom, k.result, 1.0);
	CHECK(k.computed("a", "clip-path") == "inset(0px 50% 0px 0px)");
}

TEST_CASE("[HtmlUI][Clip] clip-path resolves against the geometry box") {
	HtmlView *view = make_view("<div id=a style='margin:10px;width:100px;height:60px;padding:10px;border:5px solid red;border-radius:20px;clip-path:inset(10px 20px 5px 8px round 6px)'></div>"
							   "<div id=b style='margin:10px;width:100px;height:60px;clip-path:circle(farthest-side at 25% 50%)'></div>"
							   "<div id=c style='margin:10px;width:100px;height:60px;padding:10px;border:5px solid red;clip-path:padding-box'></div>"
							   "<div id=d style='margin:10px;width:100px;height:60px;padding:10px;border:5px solid red;clip-path:inset(0) content-box'></div>");
	const LayoutTree &t = view->get_layout_tree();
	auto box_of = [&](const char *p_id) {
		return t.node_to_box.get(view->get_dom().get_element_by_id(StringName(p_id)));
	};
	ResolvedClip rc;
	// a: the border box is 10,10 130x90 (content 100x60, padding 10, border 5).
	const BoxId a = box_of("a");
	REQUIRE(html_ui_resolve_clip_path(t.boxes[a], *t.boxes[a].style, rc));
	CHECK(rc.kind == ResolvedClip::ROUNDED);
	CHECK(rc.shape.rect == Rect2(10 + 8, 10 + 10, 130 - 8 - 20, 90 - 10 - 5));
	CHECK(rc.shape.radii[0] == Vector2(6, 6));
	// b: farthest-side from 25% across: the right side, 75% of 100px wide.
	const BoxId b = box_of("b");
	REQUIRE(html_ui_resolve_clip_path(t.boxes[b], *t.boxes[b].style, rc));
	const Rect2 br = t.boxes[b].border_rect;
	CHECK(rc.shape.rect.size == Vector2(150, 150));
	CHECK(rc.shape.rect.position + rc.shape.rect.size * 0.5 == br.position + Vector2(br.size.x * 0.25f, br.size.y * 0.5f));
	CHECK(rc.shape.radii[2] == Vector2(75, 75));
	// c and d: the padding box and the content box.
	const BoxId c = box_of("c");
	REQUIRE(html_ui_resolve_clip_path(t.boxes[c], *t.boxes[c].style, rc));
	CHECK(rc.shape.rect == t.boxes[c].padding_rect());
	const BoxId d = box_of("d");
	REQUIRE(html_ui_resolve_clip_path(t.boxes[d], *t.boxes[d].style, rc));
	CHECK(rc.shape.rect == t.boxes[d].content_rect());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Clip] path() flattens SVG path data") {
	LocalVector<Vector2> pts;
	// A square, closed by Z, and the same written with relative and H/V commands.
	CHECK(html_ui_flatten_svg_path("M0 0 L10 0 L10 10 L0 10 Z", Vector2(5, 5), pts));
	REQUIRE(pts.size() == 6); // five vertices (the last repeats the first) and the break
	CHECK(pts[0] == Vector2(5, 5));
	CHECK(pts[2] == Vector2(15, 15));
	CHECK(pts[4] == Vector2(5, 5));
	CHECK(pts[5].x >= ResolvedClip::BREAK);
	CHECK(html_ui_flatten_svg_path("m0 0 h10 v10 h-10 z", Vector2(), pts));
	CHECK(pts.size() == 6);
	// A circle from two arcs, a cubic and a quadratic curve end where they say.
	CHECK(html_ui_flatten_svg_path("M0 50 A50 50 0 1 1 100 50 A50 50 0 1 1 0 50 Z", Vector2(), pts));
	float lo = 1e9f, hi = -1e9f;
	for (const Vector2 &p : pts) {
		if (p.x < ResolvedClip::BREAK) {
			lo = MIN(lo, p.y);
			hi = MAX(hi, p.y);
		}
	}
	CHECK(lo == doctest::Approx(0.0f).epsilon(0.02));
	CHECK(hi == doctest::Approx(100.0f).epsilon(0.02));
	CHECK(html_ui_flatten_svg_path("M0 0 C10 0 20 10 20 20 S40 30 40 40 Q50 50 60 40 T80 40", Vector2(), pts));
	CHECK(pts[pts.size() - 3].x == doctest::Approx(80.0f)); // the open subpath is closed back to its start after the last vertex
	// Data that does not parse clips nothing (the shape is dropped, not half drawn).
	CHECK_FALSE(html_ui_flatten_svg_path("L10 10", Vector2(), pts));
	CHECK_FALSE(html_ui_flatten_svg_path("M0 0 L10", Vector2(), pts));
	CHECK_FALSE(html_ui_flatten_svg_path("M0 0 X10 10", Vector2(), pts));
}

TEST_CASE("[HtmlUI][Clip] pointer events outside the clip-path shape miss") {
	HtmlView *view = make_view("<div id=back style='position:absolute;left:0;top:0;width:400px;height:300px'></div>"
							   "<div id=circle style='position:absolute;left:20px;top:20px;width:100px;height:100px;clip-path:circle(50%)'></div>"
							   "<div id=tri style='position:absolute;left:150px;top:20px;width:100px;height:100px;clip-path:polygon(50% 0, 100% 100%, 0 100%)'></div>"
							   "<div id=hole style='position:absolute;left:280px;top:20px;width:100px;height:100px;clip-path:polygon(evenodd, 0 0,100% 0,100% 100%,0 100%,0 0,25% 25%,75% 25%,75% 75%,25% 75%,25% 25%)'></div>"
							   "<div id=rounded style='position:absolute;left:20px;top:150px;width:100px;height:100px;clip-path:inset(0 round 40px)'><div id=kid style='position:absolute;left:0;top:0;width:100px;height:100px'></div></div>"
							   "<div id=path style='position:absolute;left:150px;top:150px;width:100px;height:100px;clip-path:path(\"M10 10 H90 V50 H10 Z\")'></div>"
							   "<div id=inner style='position:absolute;left:280px;top:150px;width:100px;height:100px;clip-path:inset(30px) padding-box'></div>");
	// circle: the centre is in, the corner of the box is out and falls through to the box behind.
	CHECK(id_at(view, Vector2(70, 70)) == "circle");
	CHECK(id_at(view, Vector2(22, 22)) == "back");
	CHECK(id_at(view, Vector2(118, 118)) == "back");
	// triangle.
	CHECK(id_at(view, Vector2(200, 100)) == "tri");
	CHECK(id_at(view, Vector2(155, 30)) == "back");
	CHECK(id_at(view, Vector2(245, 30)) == "back");
	CHECK(id_at(view, Vector2(160, 115)) == "tri");
	// even-odd frame: the ring is in, the middle is a hole.
	CHECK(id_at(view, Vector2(285, 70)) == "hole");
	CHECK(id_at(view, Vector2(330, 70)) == "back");
	// a child of a clipped element is clipped with it (the corner of a rounded inset).
	CHECK(id_at(view, Vector2(70, 200)) == "kid");
	CHECK(id_at(view, Vector2(22, 152)) == "back");
	// path().
	CHECK(id_at(view, Vector2(200, 180)) == "path");
	CHECK(id_at(view, Vector2(200, 230)) == "back");
	// inset() leaves a ring of the box outside.
	CHECK(id_at(view, Vector2(330, 200)) == "inner");
	CHECK(id_at(view, Vector2(285, 155)) == "back");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Clip] a clip-path is a stacking context and puts a clip in the display list") {
	HtmlView *view = make_view("<div id=a style='position:relative;width:100px;height:100px;background:red;clip-path:inset(10px)'></div>"
							   "<div id=b style='width:100px;height:100px;background:red;clip-path:circle(40px)'></div>"
							   "<div id=c style='width:100px;height:100px;background:red;clip-path:polygon(0 0,100% 0,0 100%)'></div>"
							   "<div id=d style='width:100px;height:100px;background:red;clip-path:none'></div>");
	const DisplayList &list = view->get_display_list();
	// a: a plain rectangle (a scissor), b: rounded, c: a polygon; d adds nothing.
	CHECK(count_ops(list, PAINT_PUSH_CLIP) == 3);
	CHECK(count_ops(list, PAINT_POP_CLIP) == 3);
	CHECK(list.polygons.size() == 1);
	int rounded = 0, plain = 0, polygon = 0;
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_PUSH_CLIP) {
			if (op.polygon_index >= 0) {
				polygon++;
			} else if (op.shape.is_rounded()) {
				rounded++;
			} else {
				plain++;
			}
		}
	}
	CHECK(rounded == 1);
	CHECK(plain == 1);
	CHECK(polygon == 1);
	CHECK(list.polygons[0].points.size() == 5); // three vertices, the first again, the break
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

} // namespace TestHtmlUIClipMask
