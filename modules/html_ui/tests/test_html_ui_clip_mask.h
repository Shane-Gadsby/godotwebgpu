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

static HtmlView *make_view(const String &p_html, bool p_digest = false) {
	HtmlView *view = memnew(HtmlView);
	view->get_painter().set_record_digest(p_digest);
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
	CHECK(value_of("clip-path", "circle(40%)") == "circle(40%)");
	CHECK(value_of("clip-path", "circle()") == "circle()");
	CHECK(value_of("clip-path", "circle(farthest-side at left top)") == "circle(farthest-side at 0% 0%)");
	// Chrome 159: closest-side and an unwritten centre are left out, a written centre stays, keywords are percentages, 0 is 0px.
	CHECK(value_of("clip-path", "circle(at left top)") == "circle(at 0% 0%)");
	CHECK(value_of("clip-path", "circle(closest-side at 10px 20px)") == "circle(at 10px 20px)");
	CHECK(value_of("clip-path", "circle(at center)") == "circle(at 50% 50%)");
	CHECK(value_of("clip-path", "circle(at 0 0)") == "circle(at 0px 0px)");
	CHECK(value_of("clip-path", "circle(at right bottom)") == "circle(at 100% 100%)");
	CHECK(value_of("clip-path", "ellipse(at left top)") == "ellipse(at 0% 0%)");
	CHECK(value_of("clip-path", "ellipse(closest-side closest-side)") == "ellipse()");
	CHECK(value_of("clip-path", "ellipse(10px 20px at left top)") == "ellipse(10px 20px at 0% 0%)");
	CHECK(value_of("clip-path", "circle(10px at 20px 30%)") == "circle(10px at 20px 30%)");
	CHECK(value_of("clip-path", "ellipse(30px 40px)") == "ellipse(30px 40px)");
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
	CHECK(value_of("clip-path", "circle(50%) content-box") == "circle(50%) content-box");
	CHECK(value_of("clip-path", "margin-box inset(1px)") == "inset(1px) margin-box");
	CHECK(value_of("-webkit-clip-path", "circle(5px)") == "circle(5px)");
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
	CHECK(f.computed("a", "clip-path") == "circle(10px)");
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
			if (op.x().polygon_index >= 0) {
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

TEST_CASE("[HtmlUI][Mask] mask longhands parse and compute as lists") {
	CHECK(value_of("mask-image", "none") == "none");
	CHECK(value_of("mask-image", "linear-gradient(black, transparent)") == "linear-gradient(rgb(0, 0, 0), rgba(0, 0, 0, 0))");
	CHECK(value_of("mask-image", "url(a.png), none") == "url(\"a.png\"), none");
	CHECK(value_of("-webkit-mask-image", "url(a.png)") == "url(\"a.png\")");
	CHECK(value_of("mask-position", "10px 20%") == "10px 20%");
	CHECK(value_of("mask-position", "center") == "50% 50%");
	CHECK(value_of("mask-position", "right 10px bottom 5px, 0 0") == "calc(100% - 10px) calc(100% - 5px), 0% 0%");
	CHECK(value_of("mask-size", "cover, contain, 50%, 10px 20px, auto 5px") == "cover, contain, 50%, 10px 20px, auto 5px");
	CHECK(value_of("mask-repeat", "repeat-x, space round, no-repeat") == "repeat no-repeat, space round, no-repeat");
	CHECK(value_of("mask-origin", "content-box, fill-box, stroke-box") == "content-box, content-box, border-box");
	CHECK(value_of("mask-clip", "padding-box, no-clip, margin-box") == "padding-box, no-clip, margin-box");
	CHECK(value_of("mask-composite", "add, subtract, intersect, exclude") == "add, subtract, intersect, exclude");
	CHECK(value_of("-webkit-mask-composite", "source-over, source-out, source-in, xor") == "add, subtract, intersect, exclude");
	CHECK(value_of("mask-mode", "alpha, luminance, match-source") == "alpha, luminance, match-source");
	// The initial values.
	CHECK(value_of("mask-position", "0% 0%") == "0% 0%");
	CHECK(value_of("mask-size", "auto") == "auto");
	CHECK(value_of("mask-repeat", "repeat") == "repeat");
}

TEST_CASE("[HtmlUI][Mask] mask longhands reject what they do not take") {
	CHECK(value_of("mask-composite", "overlay") == "<invalid>");
	CHECK(value_of("mask-mode", "blend") == "<invalid>");
	CHECK(value_of("mask-repeat", "repeat repeat repeat") == "<invalid>");
	CHECK(value_of("mask-origin", "no-clip") == "<invalid>");
	CHECK(value_of("mask-size", "-5px") == "<invalid>");
	CHECK(value_of("mask-size", "cover contain") == "<invalid>");
	CHECK(value_of("mask-image", "wobble(1)") == "<invalid>");
	CHECK(value_of("mask-clip", "text") == "<invalid>");
}

TEST_CASE("[HtmlUI][Mask] the mask shorthand expands into its longhands, and resets the rest") {
	TestHtmlUIStyle::Page p("<div id=a></div><div id=b></div>",
			"#a { mask: url(m.png) 10px 20px / 50% 60% no-repeat padding-box content-box subtract luminance }"
			"#b { mask-composite: intersect; mask: linear-gradient(#000, transparent), url(n.png) center / contain space }");
	CHECK(p.computed("a", "mask-image") == "url(\"m.png\")");
	CHECK(p.computed("a", "mask-position") == "10px 20px");
	CHECK(p.computed("a", "mask-size") == "50% 60%");
	CHECK(p.computed("a", "mask-repeat") == "no-repeat");
	CHECK(p.computed("a", "mask-origin") == "padding-box");
	CHECK(p.computed("a", "mask-clip") == "content-box");
	CHECK(p.computed("a", "mask-composite") == "subtract");
	CHECK(p.computed("a", "mask-mode") == "luminance");
	// A single box keyword sets both origin and clip; the shorthand resets what it does not name (the earlier mask-composite).
	CHECK(p.computed("b", "mask-composite") == "add, add");
	CHECK(p.computed("b", "mask-origin") == "border-box, border-box");
	CHECK(p.computed("b", "mask-position") == "0% 0%, 50% 50%");
	CHECK(p.computed("b", "mask-size") == "auto, contain");
	CHECK(p.computed("b", "mask-repeat") == "repeat, space");
	TestHtmlUIStyle::Page q("<div id=a></div>", "#a { -webkit-mask: url(m.png) no-repeat; mask-clip: padding-box }");
	CHECK(q.computed("a", "mask-image") == "url(\"m.png\")");
	CHECK(q.computed("a", "mask-clip") == "padding-box");
	CHECK(value_of("mask", "foo") == "<invalid>");
}

TEST_CASE("[HtmlUI][Mask] mask-position interpolates per layer") {
	TestHtmlUIStyle::Page p("<div id=a></div>", "#a { mask-image: linear-gradient(#000, transparent); transition: mask-position 1s linear } #a.on { mask-position: 100px 50% }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.set_attr("a", "class", "on");
	CHECK(p.engine.has_active_animations());
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK(p.computed("a", "mask-position") == "50px 25%");
	TestHtmlUIStyle::Page k("<div id=a></div>", "@keyframes slide { from { mask-position: 0 0 } to { mask-position: 200px 0 } } #a { animation: slide 2s linear infinite }");
	k.engine.animate(k.dom, k.result, 0.0);
	k.engine.animate(k.dom, k.result, 0.5);
	CHECK(k.computed("a", "mask-position") == "50px 0%");
}

TEST_CASE("[HtmlUI][Mask] -webkit-text-stroke, -webkit-text-fill-color and paint-order") {
	CHECK(value_of("-webkit-text-stroke-width", "2px") == "2px");
	CHECK(value_of("-webkit-text-stroke-width", "thin") == "1px");
	CHECK(value_of("-webkit-text-stroke-width", "medium") == "3px");
	CHECK(value_of("-webkit-text-stroke-width", "thick") == "5px");
	CHECK(value_of("-webkit-text-stroke-width", "-1px") == "<invalid>");
	CHECK(value_of("-webkit-text-stroke-color", "red") == "rgb(255, 0, 0)");
	CHECK(value_of("-webkit-text-fill-color", "transparent") == "rgba(0, 0, 0, 0)");
	CHECK(value_of("paint-order", "normal") == "normal");
	CHECK(value_of("paint-order", "stroke") == "stroke fill markers");
	CHECK(value_of("paint-order", "stroke fill") == "stroke fill markers");
	CHECK(value_of("paint-order", "markers stroke") == "markers stroke fill");
	CHECK(value_of("paint-order", "fill") == "normal");
	CHECK(value_of("paint-order", "fill fill") == "<invalid>");
	CHECK(value_of("paint-order", "stroke bogus") == "<invalid>");
	TestHtmlUIStyle::Page p("<p id=a>x<span id=b>y</span></p>", "#a { color: #00f; -webkit-text-stroke: 3px #f00; paint-order: stroke } #b { color: #0f0 }");
	CHECK(p.computed("a", "-webkit-text-stroke-width") == "3px");
	CHECK(p.computed("a", "-webkit-text-stroke-color") == "rgb(255, 0, 0)");
	CHECK(p.computed("b", "-webkit-text-stroke-width") == "3px"); // inherited
	CHECK(p.computed("b", "paint-order") == "stroke fill markers");
	// currentcolor inherits as the keyword: the fill and an unset stroke colour follow each element's own colour.
	CHECK(p.computed("a", "-webkit-text-fill-color") == "rgb(0, 0, 255)");
	CHECK(p.computed("b", "-webkit-text-fill-color") == "rgb(0, 255, 0)");
	TestHtmlUIStyle::Page q("<p id=a>x<span id=b>y</span></p>", "#a { color: #00f; -webkit-text-stroke: 2px } #b { color: #0f0 }");
	CHECK(q.computed("a", "-webkit-text-stroke-color") == "rgb(0, 0, 255)");
	CHECK(q.computed("b", "-webkit-text-stroke-color") == "rgb(0, 255, 0)");
	// The shorthand takes the width and the colour in either order.
	TestHtmlUIStyle::Page r("<p id=a></p>", "#a { -webkit-text-stroke: #f00 4px }");
	CHECK(r.computed("a", "-webkit-text-stroke-width") == "4px");
	CHECK(r.computed("a", "-webkit-text-stroke-color") == "rgb(255, 0, 0)");
}

TEST_CASE("[HtmlUI][Mask] a mask is a layer with its own rows, and changing only its geometry updates it in place") {
	HtmlView *view = make_view("<div id=a style='margin:20px;width:120px;height:80px;background:red;mask-image:linear-gradient(#000, transparent);mask-size:100% 100%;mask-position:0 0'></div>"
							   "<div id=b style='margin:20px;width:120px;height:80px;background:blue;mask-image:none'></div>",
			true);
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.masks.size() == 1);
	CHECK(count_ops(list, PAINT_PUSH_LAYER) == 1);
	const MaskSpec &mask = list.masks[0];
	REQUIRE(mask.layers.size() == 1);
	CHECK(mask.layers[0].kind == MaskLayerSpec::GRADIENT);
	CHECK(mask.layers[0].tile == Rect2(20, 20, 120, 80));
	CHECK(mask.rect.position.x <= 20.0f);
	CHECK(mask.rect.size.x >= 120.0f);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	const uint64_t before = mask.hash;
	Ref<HtmlElement> a = view->get_element_by_id("a");
	REQUIRE(a.is_valid());
	a->set_style("mask-position", "30px 0");
	view->update_now();
	REQUIRE(view->get_display_list().masks.size() == 1);
	CHECK(view->get_display_list().masks[0].hash != before);
	CHECK(view->get_display_list().masks[0].layers[0].tile == Rect2(50, 20, 120, 80));
	// Only the layer's rows were rewritten: no canvas item was made again, and what is kept is what a fresh view records.
	CHECK_MESSAGE(view->get_painter().get_stats().created == 0, "created ", view->get_painter().get_stats().created);
	CHECK(view->get_painter().check_integrity(error));
	const uint64_t digest = view->get_painter().get_recorded_digest();
	HtmlView *fresh = make_view("<div id=a style='margin:20px;width:120px;height:80px;background:red;mask-image:linear-gradient(#000, transparent);mask-size:100% 100%;mask-position:30px 0'></div>"
								"<div id=b style='margin:20px;width:120px;height:80px;background:blue;mask-image:none'></div>",
			true);
	fresh->get_painter().replay(fresh->get_layout_tree(), fresh->get_display_list(), fresh->get_canvas_item(), true);
	CHECK(fresh->get_painter().get_recorded_digest() == digest);
	memdelete(fresh);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Mask] mask layers: gradient, none, composite, mode, a layer with nothing to show, and the cap") {
	HtmlView *view = make_view("<div id=a style='width:100px;height:100px;mask-image:linear-gradient(#000,transparent),none,linear-gradient(#fff,#000);mask-composite:subtract,add,intersect;mask-mode:alpha,alpha,luminance'></div>"
							   "<div id=b style='width:100px;height:100px;mask-image:linear-gradient(#000,transparent);mask-size:0 0'></div>"
							   "<div id=c style='width:100px;height:100px;mask-image:linear-gradient(#000,#000),linear-gradient(#000,#000),linear-gradient(#000,#000),linear-gradient(#000,#000),linear-gradient(#000,#000),linear-gradient(#000,#000),linear-gradient(#000,#000),linear-gradient(#000,#000),linear-gradient(#000,#000),linear-gradient(#000,#000)'></div>"
							   "<div id=d style='width:100px;height:100px;mask-image:none, none'></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.masks.size() == 3); // d has none throughout: no mask
	const MaskSpec &a = list.masks[0];
	REQUIRE(a.layers.size() == 3);
	CHECK(a.layers[0].kind == MaskLayerSpec::GRADIENT);
	CHECK(a.layers[0].composite == 1);
	CHECK(a.layers[1].kind == MaskLayerSpec::NONE);
	CHECK(a.layers[2].composite == 2);
	CHECK(a.layers[2].luminance);
	CHECK_FALSE(a.layers[0].luminance);
	// A layer that is not `none` but has no size is transparent black, which masks everything out (it is not "no mask").
	CHECK(list.masks[1].layers[0].kind == MaskLayerSpec::NONE);
	// Ten layers: the first eight count.
	CHECK(list.masks[2].layers.size() == (uint32_t)MaskSpec::MAX_LAYERS);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Mask] a mask beside a clip-path folds the clip in") {
	HtmlView *view = make_view("<div id=a style='width:100px;height:100px;clip-path:circle(40px);mask-image:linear-gradient(#000,transparent)'></div>"
							   "<div id=b style='width:100px;height:100px;clip-path:polygon(0 0,100% 0,0 100%);mask-image:linear-gradient(#000,transparent)'></div>");
	const DisplayList &list = view->get_display_list();
	// a and b fold their clip into the mask (no clip op of their own).
	REQUIRE(list.masks.size() == 2);
	CHECK(list.masks[0].layers[0].kind == MaskLayerSpec::ROUNDED);
	CHECK(list.masks[0].layers[0].composite == 2);
	CHECK(list.masks[0].layers.size() == 2);
	CHECK(list.masks[1].layers[0].kind == MaskLayerSpec::POLYGON);
	CHECK(count_ops(list, PAINT_PUSH_CLIP) == 0);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

// The kinds of the layers a display list pushes, in order: M a mask group, V a viewport, F a filter group, S a material group, L another layer, C a clip.
static String layer_trace(const DisplayList &p_list) {
	String out;
	for (const PaintOp &op : p_list.ops) {
		if (op.type == PAINT_PUSH_CLIP) {
			out += op.shape.is_rounded() || op.x().polygon_index >= 0 ? "C" : "";
		} else if (op.type == PAINT_PUSH_LAYER) {
			out += op.x().mask_index >= 0 ? "M" : (op.x().viewport_index >= 0 ? "V" : (op.x().filter_index >= 0 ? "F" : (op.resource_index >= 0 ? "S" : "")));
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][Mask] canvas groups do not nest, so a group inside a group gets a viewport of its own") {
	// A mask beside a filter: the mask group holds a viewport, and the filter group is drawn inside that.
	HtmlView *a = make_view("<div style='width:100px;height:100px;filter:blur(2px);mask-image:linear-gradient(#000,transparent)'></div>");
	CHECK(layer_trace(a->get_display_list()) == "MVF");
	CHECK(a->get_display_list().masks.size() == 1);
	String error;
	CHECK(a->get_painter().check_integrity(error));
	memdelete(a);
	// A mask in a rounded clip: the clip is a group, so the masked element is a viewport whose inside holds the mask group.
	HtmlView *b = make_view("<div style='width:100px;height:100px;overflow:hidden;border-radius:20px'><div style='width:100px;height:100px;mask-image:linear-gradient(#000,transparent)'></div></div>");
	CHECK(layer_trace(b->get_display_list()) == "CVM");
	CHECK(b->get_painter().check_integrity(error));
	memdelete(b);
	// The same for a clip-path that is a group of its own.
	HtmlView *c = make_view("<div style='width:100px;height:100px;overflow:hidden;border-radius:20px'><div style='width:100px;height:100px;clip-path:circle(30px)'></div></div>");
	CHECK(layer_trace(c->get_display_list()) == "CVC");
	CHECK(c->get_painter().check_integrity(error));
	memdelete(c);
	// A mask around content that needs groups itself (a rounded clip, a mask): the mask group holds a viewport.
	HtmlView *d = make_view("<div style='width:100px;height:100px;mask-image:linear-gradient(#000,transparent)'><div style='width:80px;height:80px;overflow:hidden;border-radius:20px'></div></div>");
	CHECK(layer_trace(d->get_display_list()) == "MVC");
	CHECK(d->get_painter().check_integrity(error));
	memdelete(d);
	HtmlView *e = make_view("<div style='width:100px;height:100px;mask-image:linear-gradient(#000,transparent)'><div style='width:80px;height:80px;mask-image:linear-gradient(to right,#000,transparent)'></div></div>");
	CHECK(layer_trace(e->get_display_list()) == "MVM");
	CHECK(e->get_painter().check_integrity(error));
	memdelete(e);
	// A mask on its own over plain content stays one group.
	HtmlView *f = make_view("<div style='width:100px;height:100px;mask-image:linear-gradient(#000,transparent)'><div style='width:80px;height:80px;background:red'></div></div>");
	CHECK(layer_trace(f->get_display_list()) == "M");
	memdelete(f);
}

TEST_CASE("[HtmlUI][Mask] mask-type parses and computes") {
	CHECK(value_of("mask-type", "alpha") == "alpha");
	CHECK(value_of("mask-type", "luminance") == "luminance");
	CHECK(value_of("mask-type", "none") == "<invalid>");
	CHECK(value_of("mask-type", "alpha luminance") == "<invalid>");
	TestHtmlUIStyle::Page p("<div id=a></div>", "");
	CHECK(p.computed("a", "mask-type") == "luminance");
}

TEST_CASE("[HtmlUI][Mask] clip-path and mask-image can name an SVG clipPath or mask of the page") {
	HtmlView *view = make_view("<svg width=0 height=0><defs><clipPath id=c><circle cx=50 cy=50 r=30 /></clipPath>"
							   "<mask id=m><rect width=100 height=100 fill='#fff' /></mask>"
							   "<mask id=am mask-type=alpha><rect width=100 height=100 fill='#000' /></mask></defs></svg>"
							   "<div id=a style='width:100px;height:100px;clip-path:url(#c)'></div>"
							   "<div id=b style='width:100px;height:100px;mask-image:url(#m)'></div>"
							   "<div id=c2 style='width:100px;height:100px;mask:url(#am)'></div>"
							   "<div id=d style='width:100px;height:100px;clip-path:url(#nothing)'></div>"
							   "<div id=e style='width:100px;height:100px;clip-path:url(#m)'></div>"
							   "<div id=f style='width:100px;height:100px;clip-path:url(#c);mask-image:linear-gradient(#000,transparent)'></div>");
	const DisplayList &list = view->get_display_list();
	// a, b, c2 and f have a mask; d names nothing and e names the wrong kind of element, so they are not clipped.
	REQUIRE(list.masks.size() == 4);
	REQUIRE(list.masks[0].layers.size() == 1);
	CHECK(list.masks[0].layers[0].kind == MaskLayerSpec::IMAGE); // a: the clipPath's raster
	CHECK(list.masks[0].layers[0].tile == Rect2(0, 0, 100, 100));
	CHECK(list.masks[1].layers[0].kind == MaskLayerSpec::IMAGE); // b: the mask's raster
	CHECK(list.masks[2].layers[0].kind == MaskLayerSpec::IMAGE);
	REQUIRE(list.masks[3].layers.size() == 2); // f: the gradient and, above it, the clip that intersects it
	CHECK(list.masks[3].layers[0].kind == MaskLayerSpec::IMAGE);
	CHECK(list.masks[3].layers[0].composite == 2);
	CHECK(list.masks[3].layers[1].kind == MaskLayerSpec::GRADIENT);
	CHECK(value_of("clip-path", "url(#c)") == "url(\"#c\")");
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Mask] mask box image longhands and shorthand compute as Chrome's -webkit-mask-box-image does") {
	const String g = "linear-gradient(rgb(255, 0, 0), rgb(0, 0, 255))";
	TestHtmlUIStyle::Page p("<div id=a></div>", "");
	CHECK(p.computed("a", "mask-border-source") == "none");
	CHECK(p.computed("a", "mask-border-slice") == "0 fill");
	CHECK(p.computed("a", "mask-border-width") == "auto");
	CHECK(p.computed("a", "mask-border-outset") == "0");
	CHECK(p.computed("a", "mask-border-repeat") == "stretch");
	CHECK(p.computed("a", "mask-border-mode") == "alpha");
	CHECK(value_of("-webkit-mask-box-image-slice", "10% 20 fill") == "10% 20 fill");
	CHECK(value_of("-webkit-mask-box-image-slice", "fill 4") == "4 fill");
	CHECK(value_of("-webkit-mask-box-image-slice", "30") == "30");
	CHECK(value_of("-webkit-mask-box-image-width", "auto 10px 2 3%") == "auto 10px 2 3%");
	CHECK(value_of("-webkit-mask-box-image-outset", "1 2px") == "1 2px");
	CHECK(value_of("-webkit-mask-box-image-repeat", "round space") == "round space");
	CHECK(value_of("-webkit-mask-box-image-repeat", "round round") == "round");
	CHECK(value_of("mask-border-mode", "luminance") == "luminance");
	CHECK(value_of("-webkit-mask-box-image-slice", "-1") == "<invalid>");
	CHECK(value_of("-webkit-mask-box-image-width", "-1px") == "<invalid>");
	CHECK(value_of("-webkit-mask-box-image-repeat", "stretch stretch stretch") == "<invalid>");
	// The shorthand: the slice that was written has `fill`, every part is in the value.
	auto shorthand = [&](const char *p_prop, const char *p_value) {
		TestHtmlUIStyle::Page q("<div id=a></div>", String("#a { ") + p_prop + ": " + p_value + " }");
		return q.computed("a", p_prop);
	};
	CHECK(shorthand("-webkit-mask-box-image", "linear-gradient(red, blue) 30") == g + " 30 fill / auto / 0 stretch");
	CHECK(shorthand("-webkit-mask-box-image", "linear-gradient(red, blue)") == g + " 0 fill / auto / 0 stretch");
	CHECK(shorthand("-webkit-mask-box-image", "linear-gradient(red, blue) 10 20 / 1 2 3 4 / 5px stretch repeat") == g + " 10 20 fill / 1 2 3 4 / 5px stretch repeat");
	CHECK(shorthand("mask-border", "linear-gradient(red, blue) 30 / 10px round luminance") == g + " 30 fill / 10px / 0 round luminance");
	CHECK(shorthand("-webkit-mask-box-image", "none") == "none 0 fill / auto / 0 stretch");
	TestHtmlUIStyle::Page longhands("<div id=a></div>", "#a { mask-border: linear-gradient(red, blue) 30 / 10px round luminance }");
	CHECK(longhands.computed("a", "mask-border-slice") == "30 fill");
	CHECK(longhands.computed("a", "mask-border-width") == "10px");
	CHECK(longhands.computed("a", "mask-border-repeat") == "round");
	CHECK(longhands.computed("a", "mask-border-mode") == "luminance");
	TestHtmlUIStyle::Page invalid("<div id=a></div>", "#a { mask-border: linear-gradient(red, blue) 1 2 3 4 5 }");
	CHECK(invalid.computed("a", "mask-border-slice") == "0 fill"); // the declaration was dropped
	// The mask of -webkit-box-reflect is the same kind of image.
	CHECK(value_of("-webkit-box-reflect", "below 6px linear-gradient(transparent, white)") == "below 6px linear-gradient(rgba(0, 0, 0, 0), rgb(255, 255, 255)) 0 fill / auto / 0 stretch");
	CHECK(value_of("-webkit-box-reflect", "below 3px linear-gradient(red, blue) 30 30 30 30 fill / 5px / 1px round") == "below 3px " + g + " 30 fill / 5px / 1px round");
	CHECK(value_of("-webkit-box-reflect", "right 0 linear-gradient(red, blue) 4 / 6px space repeat") == "right 0px " + g + " 4 fill / 6px / 0 space repeat");
}

TEST_CASE("[HtmlUI][Mask] a mask border is a mask layer: a stretched gradient directly, an image sliced into a picture") {
	const String png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAwAAAAMCAYAAABWdVznAAAAJklEQVR4nGNkYGD4z0ACYCJFMX00sGARY0Tjo/hxEPqBkWHoxwMAiWwDF2pfmbUAAAAASUVORK5CYII=";
	HtmlView *view = make_view("<div id=a style='width:100px;height:60px;-webkit-mask-box-image:linear-gradient(#000,transparent)'></div>"
							   "<div id=b style='width:100px;height:60px;-webkit-mask-box-image:linear-gradient(#000,transparent) 3'></div>"
							   "<div id=c style='width:100px;height:60px;-webkit-mask-box-image:url(" +
			png + ") 4 / 4px round'></div>"
				  "<div id=d style='width:100px;height:60px;-webkit-mask-box-image:url(" +
			png + ");mask-image:linear-gradient(#000,#000)'></div>"
				  "<div id=e style='width:100px;height:60px;-webkit-mask-box-image:url(nothing-here.png) 4'></div>");
	const DisplayList &list = view->get_display_list();
	// a: a gradient over the whole box; b: a sliced gradient is rasterised over the area and cut like an image; c: a picture of the nine
	// regions; d: the image stretched over the box, with the mask-image layer below it; e: an image that does not load is no mask.
	REQUIRE(list.masks.size() == 4);
	REQUIRE(list.masks[0].layers.size() == 1);
	CHECK(list.masks[0].layers[0].kind == MaskLayerSpec::GRADIENT);
	CHECK(list.masks[0].layers[0].tile == Rect2(0, 0, 100, 60));
	for (int i = 1; i <= 2; i++) {
		REQUIRE(list.masks[i].layers.size() == 1);
		CHECK(list.masks[i].layers[0].kind == MaskLayerSpec::IMAGE);
		CHECK(list.masks[i].layers[0].image_size == Vector2(100, 60)); // the picture is as big as the area (at scale 1)
	}
	REQUIRE(list.masks[3].layers.size() == 2);
	CHECK(list.masks[3].layers[0].kind == MaskLayerSpec::IMAGE);
	CHECK(list.masks[3].layers[0].composite == 0);
	CHECK(list.masks[3].layers[1].kind == MaskLayerSpec::GRADIENT);
	CHECK(list.masks[0].hash != list.masks[1].hash);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Mask] a mask does not change what a pointer hits") {
	HtmlView *view = make_view("<div id=a style='position:absolute;left:0;top:0;width:100px;height:100px;mask-image:linear-gradient(to right,transparent,transparent)'></div>");
	CHECK(id_at(view, Vector2(50, 50)) == "a");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Mask] text stroke and fill colour reach the text ops, paint-order says which is first") {
	HtmlView *view = make_view("<p style='margin:0;font-size:40px;color:#00f;-webkit-text-stroke:3px #f00'>AB</p>"
							   "<p style='margin:0;font-size:40px;color:#00f;-webkit-text-stroke:3px #f00;paint-order:stroke fill;-webkit-text-fill-color:#0f0'>CD</p>"
							   "<p style='margin:0;font-size:40px;color:#00f;-webkit-text-stroke:0 #f00'>EF</p>"
							   "<p style='margin:0;font-size:40px;color:#00f;-webkit-text-stroke:3px transparent'>GH</p>");
	const DisplayList &list = view->get_display_list();
	Vector<PaintOp> text;
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_TEXT) {
			text.push_back(op);
		}
	}
	REQUIRE(text.size() == 4);
	CHECK(text[0].x().stroke_width == doctest::Approx(3.0f));
	CHECK(text[0].x().stroke_color == Color(1, 0, 0));
	CHECK_FALSE(text[0].stroke_first);
	CHECK(text[0].color == Color(0, 0, 1));
	CHECK(text[1].stroke_first);
	CHECK(text[1].color == Color(0, 1, 0)); // -webkit-text-fill-color, not color
	CHECK(text[2].x().stroke_width == 0.0f); // a width of 0: no stroke
	CHECK(text[3].x().stroke_width == 0.0f); // a transparent stroke is none
	// The stroke is part of what a run's key is made of: the same text without it is another run.
	HtmlView *plain = make_view("<p style='margin:0;font-size:40px;color:#00f'>AB</p>");
	CHECK(plain->get_display_list().ops[plain->get_display_list().ops.size() - 1].x().stroke_width == 0.0f);
	memdelete(plain);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Mask] box-reflect paints the element again, mirrored and faded") {
	HtmlView *view = make_view("<div id=a style='margin:10px;width:100px;height:40px;background:red;-webkit-box-reflect:below 6px linear-gradient(transparent, #fff)'></div>"
							   "<div id=b style='margin:10px;width:100px;height:40px;background:blue;-webkit-box-reflect:right 4px'></div>"
							   "<div id=c style='margin:10px;width:100px;height:40px;background:green;-webkit-box-reflect:none'></div>"
							   "<div style='overflow:hidden;border-radius:10px'><div id=d style='margin:10px;width:100px;height:40px;background:red;-webkit-box-reflect:above 0 linear-gradient(#000,transparent)'></div></div>");
	const DisplayList &list = view->get_display_list();
	// a: mirrored about the line 6px below its bottom edge (y 10..50 -> 56..96: y' = 2 * 50 + 6 - y), with a mask; b: mirrored to the right.
	// d is inside a canvas group (a rounded clip), where its faded reflection is drawn into a viewport of its own (and flips about its top edge).
	int flips = 0, masked = 0, viewports = 0, below = 0;
	for (const PaintOp &op : list.ops) {
		if (op.type != PAINT_PUSH_LAYER) {
			continue;
		}
		if (op.x().viewport_index >= 0) {
			viewports++;
		} else if (op.x().mask_index >= 0) {
			masked++;
		} else if (op.x().transform.columns[1] == Vector2(0, -1)) {
			flips++;
			below += op.x().transform.columns[2] == Vector2(0, 106.0f) ? 1 : 0; // a; the other vertical flip is d's, about its top edge
		} else if (op.x().transform.columns[0] == Vector2(-1, 0)) {
			flips++;
			CHECK(op.x().transform.columns[2] == Vector2(2.0f * 110.0f + 4.0f, 0));
		}
	}
	CHECK(flips == 3);
	CHECK(below == 1);
	CHECK(masked == 2);
	CHECK(viewports == 1);
	CHECK(list.masks.size() == 2);
	int boxes_red = 0;
	for (const PaintOp &op : list.ops) {
		boxes_red += (op.type == PAINT_BOX && op.color == Color(1, 0, 0) && op.shape.rect == Rect2(10, 10, 100, 40)) ? 1 : 0;
	}
	CHECK(boxes_red == 2); // the element and its reflection
	String error;
	CHECK(view->get_painter().check_integrity(error));
	// A reflection is not something a pointer can hit.
	CHECK(id_at(view, Vector2(50, 75)) != "a");
	memdelete(view);
}

} // namespace TestHtmlUIClipMask
