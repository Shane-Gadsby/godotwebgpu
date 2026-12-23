/**************************************************************************/
/*  test_html_ui_transform3d.h                                            */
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

#include "modules/html_ui/layout/transform_context.h"
#include "modules/html_ui/paint/projection_layer.h"
#include "modules/html_ui/style/transform_matrix.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// 3D transforms (CSS Transforms 2): parsing and computed values of the 3D functions and of translate, rotate, scale, perspective,
// perspective-origin, transform-style and backface-visibility; the matrices; interpolation; the flattening rules; hit testing
// through a rotation and a perspective; and the layers they put in the display list. How they look is the pixel harness's job
// (tests/pixel/fixtures/t3d_*), against Chrome.

namespace TestHtmlUITransform3D {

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

static String id_at(HtmlView *p_view, const Vector2 &p_point) {
	Ref<HtmlElement> e = p_view->get_element_at(p_point);
	return e.is_valid() ? e->get_id() : String();
}

static int count_projected(const DisplayList &p_list) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += (op.type == PAINT_PUSH_LAYER && op.x().viewport_index >= 0 && p_list.viewports[op.x().viewport_index].projected) ? 1 : 0;
	}
	return n;
}

static bool near_vec(const Vector2 &a, const Vector2 &b, float e = 0.01f) {
	return a.distance_to(b) < e;
}

TEST_CASE("[HtmlUI][Transform3D] the 3D functions parse and compute to a matrix") {
	CHECK(value_of("transform", "rotateX(90deg)") == "matrix3d(1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1)");
	CHECK(value_of("transform", "rotateY(90deg)") == "matrix3d(0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1)");
	CHECK(value_of("transform", "rotateZ(90deg)") == "matrix(0, 1, -1, 0, 0, 0)");
	CHECK(value_of("transform", "rotate3d(0, 0, 1, 90deg)") == "matrix(0, 1, -1, 0, 0, 0)");
	CHECK(value_of("transform", "rotate3d(1, 0, 0, 90deg)") == value_of("transform", "rotateX(90deg)"));
	CHECK(value_of("transform", "rotate3d(0, 2, 0, 0.25turn)") == value_of("transform", "rotateY(90deg)"));
	CHECK(value_of("transform", "translateZ(10px)") == "matrix3d(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 10, 1)");
	CHECK(value_of("transform", "translate3d(1px, 2px, 3px)") == "matrix3d(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 2, 3, 1)");
	CHECK(value_of("transform", "scaleZ(3)") == "matrix3d(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 3, 0, 0, 0, 0, 1)");
	CHECK(value_of("transform", "scale3d(2, 3, 4)") == "matrix3d(2, 0, 0, 0, 0, 3, 0, 0, 0, 0, 4, 0, 0, 0, 0, 1)");
	CHECK(value_of("transform", "perspective(100px)") == "matrix3d(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, -0.01, 0, 0, 0, 1)");
	CHECK(value_of("transform", "perspective(none)") == "matrix(1, 0, 0, 1, 0, 0)");
	CHECK(value_of("transform", "matrix3d(1,0,0,0, 0,1,0,0, 0,0,1,0, 5,6,7,1)") == "matrix3d(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 6, 7, 1)");
	// A matrix3d that is flat is written as matrix().
	CHECK(value_of("transform", "matrix3d(1,0,0,0, 0,1,0,0, 0,0,1,0, 5,6,0,1)") == "matrix(1, 0, 0, 1, 5, 6)");
	// A list multiplies left to right.
	CHECK(value_of("transform", "translateX(10px) rotateY(90deg)") == "matrix3d(0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 10, 0, 0, 1)");
	// Percentages stay in the function until the box is known.
	CHECK(value_of("transform", "translate3d(50%, 0, 10px)") == "translate3d(50%, 0px, 10px)");
	// What is not valid.
	CHECK(value_of("transform", "rotate3d(1, 0, 0)") == "<invalid>");
	CHECK(value_of("transform", "rotateX(1)") == "<invalid>");
	CHECK(value_of("transform", "translateZ(50%)") == "<invalid>");
	CHECK(value_of("transform", "translate3d(1px, 2px, 3%)") == "<invalid>");
	CHECK(value_of("transform", "matrix3d(1,2,3)") == "<invalid>");
	CHECK(value_of("transform", "perspective(-5px)") == "<invalid>");
	CHECK(value_of("transform", "scale3d(1, 2)") == "<invalid>");
}

TEST_CASE("[HtmlUI][Transform3D] the individual properties, perspective and the keywords") {
	CHECK(value_of("translate", "none") == "none");
	CHECK(value_of("translate", "10px") == "10px");
	CHECK(value_of("translate", "10px 20px") == "10px 20px");
	CHECK(value_of("translate", "10px 20px 30px") == "10px 20px 30px");
	CHECK(value_of("translate", "50% 10%") == "50% 10%");
	CHECK(value_of("translate", "10px 20px 30%") == "<invalid>");
	CHECK(value_of("rotate", "none") == "none");
	CHECK(value_of("rotate", "45deg") == "45deg");
	CHECK(value_of("rotate", "z 45deg") == "45deg");
	CHECK(value_of("rotate", "x 45deg") == "x 45deg");
	CHECK(value_of("rotate", "45deg y") == "y 45deg");
	CHECK(value_of("rotate", "1 1 0 45deg") == "1 1 0 45deg");
	CHECK(value_of("rotate", "0.25turn") == "90deg");
	CHECK(value_of("rotate", "x") == "<invalid>");
	CHECK(value_of("rotate", "1 1 45deg") == "<invalid>");
	CHECK(value_of("scale", "none") == "none");
	CHECK(value_of("scale", "2") == "2");
	CHECK(value_of("scale", "2 3") == "2 3");
	CHECK(value_of("scale", "2 3 4") == "2 3 4");
	CHECK(value_of("scale", "50%") == "0.5");
	CHECK(value_of("scale", "1 2 3 4") == "<invalid>");
	CHECK(value_of("perspective", "none") == "none");
	CHECK(value_of("perspective", "800px") == "800px");
	CHECK(value_of("perspective", "0") == "1px");
	CHECK(value_of("perspective", "-5px") == "<invalid>");
	CHECK(value_of("perspective-origin", "25% 75%") == "25% 75%");
	CHECK(value_of("perspective-origin", "left top") == "0px 0px");
	CHECK(value_of("transform-style", "preserve-3d") == "preserve-3d");
	CHECK(value_of("transform-style", "flat") == "flat");
	CHECK(value_of("transform-style", "preserve") == "<invalid>");
	CHECK(value_of("backface-visibility", "hidden") == "hidden");
	CHECK(value_of("backface-visibility", "visible") == "visible");
	CHECK(value_of("-webkit-perspective", "300px") == "300px");
	CHECK(value_of("-webkit-transform-style", "preserve-3d") == "preserve-3d");
	CHECK(value_of("-webkit-backface-visibility", "hidden") == "hidden");
	CHECK(value_of("transform-origin", "10px 20px 30px") == "10px 20px 30px");
	CHECK(value_of("transform-origin", "10px 20px") == "10px 20px");
}

TEST_CASE("[HtmlUI][Transform3D] the matrix: individual properties first, in order, then transform, around the origin") {
	ComputedStyle s;
	s.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("transform-origin", "0 0", s);
	TestHtmlUIStyle::apply_one("translate", "10px 0", s);
	TestHtmlUIStyle::apply_one("rotate", "90deg", s);
	TestHtmlUIStyle::apply_one("scale", "2", s);
	TestHtmlUIStyle::apply_one("transform", "translate(5px, 0)", s);
	const Matrix4 m = css_element_matrix(s, Rect2(0, 0, 100, 100));
	// (0,0): transform moves it to (5,0), scale to (10,0), rotate (90deg: x to y) to (0,10), translate to (10,10).
	Vector2 out;
	REQUIRE(m.project_plane_point(Vector2(0, 0), out));
	CHECK(near_vec(out, Vector2(10, 10)));

	// transform-origin is where it turns about, and the box position is part of it.
	ComputedStyle r;
	r.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("transform", "rotateY(180deg)", r);
	const Matrix4 flip = css_element_matrix(r, Rect2(100, 50, 200, 100)); // origin: the centre, (200, 100)
	REQUIRE(flip.project_plane_point(Vector2(100, 50), out));
	CHECK(near_vec(out, Vector2(300, 50))); // the left edge went to the right
	CHECK(transform_plane_is_backface(flip));

	// A perspective on the parent: a plane moved towards the viewer grows about the perspective origin.
	ComputedStyle parent;
	parent.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("perspective", "500px", parent);
	ComputedStyle child;
	child.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("transform", "translateZ(100px)", child);
	const Matrix4 p = css_perspective_matrix(parent, Rect2(0, 0, 400, 300)) * css_element_matrix(child, Rect2(0, 0, 400, 300));
	REQUIRE(p.project_plane_point(Vector2(0, 0), out));
	// 500 / (500 - 100) = 1.25 about (200, 150)
	CHECK(near_vec(out, Vector2(200 - 200 * 1.25f, 150 - 150 * 1.25f)));
	Vector2 back;
	REQUIRE(p.unproject_to_plane(out, back));
	CHECK(near_vec(back, Vector2(0, 0), 0.05f));
	// Past the viewer there is no picture.
	ComputedStyle behind;
	behind.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("transform", "translateZ(600px)", behind);
	const Matrix4 pb = css_perspective_matrix(parent, Rect2(0, 0, 400, 300)) * css_element_matrix(behind, Rect2(0, 0, 400, 300));
	CHECK_FALSE(pb.project_plane_point(Vector2(10, 10), out));
}

TEST_CASE("[HtmlUI][Transform3D] backface and edge on") {
	ComputedStyle s;
	s.font_size = 16.0f;
	const Rect2 box(0, 0, 100, 100);
	CHECK_FALSE(transform_plane_is_backface(css_element_matrix(s, box)));
	TestHtmlUIStyle::apply_one("transform", "rotateY(89deg)", s);
	CHECK_FALSE(transform_plane_is_backface(css_element_matrix(s, box)));
	TestHtmlUIStyle::apply_one("transform", "rotateY(91deg)", s);
	CHECK(transform_plane_is_backface(css_element_matrix(s, box)));
	TestHtmlUIStyle::apply_one("transform", "rotateY(300deg)", s);
	CHECK_FALSE(transform_plane_is_backface(css_element_matrix(s, box)));
	TestHtmlUIStyle::apply_one("transform", "rotateX(180deg)", s);
	CHECK(transform_plane_is_backface(css_element_matrix(s, box)));
	// A mirror is a back face as well (Chrome hides scaleX(-1) with backface-visibility: hidden).
	TestHtmlUIStyle::apply_one("transform", "scaleX(-1)", s);
	CHECK(transform_plane_is_backface(css_element_matrix(s, box)));
	// Seen edge on there is nothing to unproject.
	TestHtmlUIStyle::apply_one("transform", "rotateY(90deg)", s);
	Vector2 out;
	CHECK_FALSE(css_element_matrix(s, box).unproject_to_plane(Vector2(50, 50), out));
	const ProjectedQuad edge = html_ui_project_quad(css_element_matrix(s, box), box);
	CHECK_FALSE(edge.visible);
}

TEST_CASE("[HtmlUI][Transform3D] the projected quad maps corners, clips behind the viewer and grows by a pixel") {
	ComputedStyle parent;
	parent.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("perspective", "400px", parent);
	ComputedStyle child;
	child.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("transform", "rotateY(45deg)", child);
	const Rect2 box(0, 0, 200, 100);
	const Matrix4 m = css_perspective_matrix(parent, Rect2(0, 0, 200, 100)) * css_element_matrix(child, box);
	const ProjectedQuad q = html_ui_project_quad(m, box);
	REQUIRE(q.visible);
	CHECK(q.points.size() == 4);
	// The edge turning away is the shorter: the left side (x = 0) is nearer at rotateY(45) (positive angles bring the right away).
	Vector2 left_top, right_top;
	REQUIRE(m.project_plane_point(Vector2(0, 0), left_top));
	REQUIRE(m.project_plane_point(Vector2(200, 0), right_top));
	// The polygon is a pixel bigger than the exact corners all round.
	Rect2 bounds(q.points[0], Vector2());
	for (const Vector2 &v : q.points) {
		bounds.expand_to(v);
	}
	CHECK(bounds.position.x < MIN(left_top.x, right_top.x) - 0.5f);
	CHECK(bounds.position.x + bounds.size.x > MAX(left_top.x, right_top.x) + 0.5f);

	// A plane half behind the viewer is cut at the viewer's plane: the polygon has more corners and stays finite.
	ComputedStyle near_style;
	near_style.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("transform", "translateZ(380px) rotateY(80deg)", near_style);
	const Matrix4 n = css_perspective_matrix(parent, Rect2(0, 0, 200, 100)) * css_element_matrix(near_style, box);
	const ProjectedQuad nq = html_ui_project_quad(n, box);
	if (nq.visible) {
		for (const Vector2 &v : nq.points) {
			CHECK(Math::abs(v.x) < 1e6f);
			CHECK(Math::abs(v.y) < 1e6f);
		}
	}
	// A plane wholly behind it has no quad.
	ComputedStyle gone;
	gone.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("transform", "translateZ(500px)", gone);
	CHECK_FALSE(html_ui_project_quad(css_perspective_matrix(parent, Rect2(0, 0, 200, 100)) * css_element_matrix(gone, box), box).visible);
}

TEST_CASE("[HtmlUI][Transform3D] decomposed matrices interpolate and come back") {
	const Vector<TransformFunction> a = [] {
		ComputedStyle s;
		s.font_size = 16.0f;
		TestHtmlUIStyle::apply_one("transform", "translate3d(10px, 20px, 30px) rotate3d(1, 2, 3, 40deg) scale3d(1.5, 2, 0.5)", s);
		return s.transform;
	}();
	const Matrix4 m = css_transform_list_matrix(a, Vector2());
	Matrix4 same;
	REQUIRE(css_interpolate_matrices(m, m, 0.37, same));
	for (int i = 0; i < 16; i++) {
		CHECK(same.m[i] == doctest::Approx(m.m[i]).epsilon(1e-6).scale(1.0));
	}
	// Halfway between two rotations about different axes is the rotation halfway along the shortest arc.
	Matrix4 ra = Matrix4::rotation(1, 0, 0, 90);
	Matrix4 rb = Matrix4::rotation(0, 1, 0, 90);
	Matrix4 mid;
	REQUIRE(css_interpolate_matrices(ra, rb, 0.5, mid));
	double axis[3], deg;
	const double ax[3] = { 1, 0, 0 }, ay[3] = { 0, 1, 0 };
	css_slerp_rotation(ax, 90, ay, 90, 0.5, axis, deg);
	CHECK(deg == doctest::Approx(70.5288).epsilon(1e-4));
	const Matrix4 expect = Matrix4::rotation(axis[0], axis[1], axis[2], deg);
	for (int i = 0; i < 16; i++) {
		CHECK(mid.m[i] == doctest::Approx(expect.m[i]).epsilon(1e-6).scale(1.0));
	}
	// A matrix that does not decompose (all zero) does not blend.
	Matrix4 zero;
	for (int i = 0; i < 16; i++) {
		zero.m[i] = 0;
	}
	Matrix4 out;
	CHECK_FALSE(css_interpolate_matrices(zero, ra, 0.5, out));
}

TEST_CASE("[HtmlUI][Transform3D] transform lists, the individual properties and perspective animate") {
	// Matching functions blend one by one: rotateY 0 to 180 is 90 halfway (not the matrix between them).
	TestHtmlUIStyle::Page p("<div id=a></div>", "#a { transform: rotateY(0deg); transition: transform 1s linear } #a.on { transform: rotateY(180deg) }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.set_attr("a", "class", "on");
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK(p.computed("a", "transform") == value_of("transform", "rotateY(90deg)"));
	// none is the neutral list, and a shorter list is padded with the neutral value of the longer one's functions.
	TestHtmlUIStyle::Page q("<div id=a></div>", "#a { transition: transform 1s linear } #a.on { transform: translateZ(100px) rotateX(60deg) }");
	q.engine.animate(q.dom, q.result, 0.0);
	q.set_attr("a", "class", "on");
	q.engine.animate(q.dom, q.result, 0.5);
	CHECK(q.computed("a", "transform") == value_of("transform", "translateZ(50px) rotateX(30deg)"));
	// Lists that cannot be paired blend as matrices: translation and scale linearly, rotation by quaternion.
	TestHtmlUIStyle::Page r("<div id=a></div>", "#a { transform: translateX(100px); transition: transform 1s linear } #a.on { transform: rotateY(90deg) }");
	r.engine.animate(r.dom, r.result, 0.0);
	r.set_attr("a", "class", "on");
	r.engine.animate(r.dom, r.result, 0.5);
	CHECK(r.computed("a", "transform") == value_of("transform", "translateX(50px) rotateY(45deg)"));
	// Rotation about different axes goes by quaternion, the same axis (or none) by angle.
	TestHtmlUIStyle::Page s("<div id=a></div>", "#a { rotate: x 90deg; transition: rotate 1s linear } #a.on { rotate: y 90deg }");
	s.engine.animate(s.dom, s.result, 0.0);
	s.set_attr("a", "class", "on");
	s.engine.animate(s.dom, s.result, 0.5);
	{
		const Vector<String> parts = s.computed("a", "rotate").split(" ");
		REQUIRE(parts.size() == 4);
		CHECK(parts[0].to_float() == doctest::Approx(0.707107f).epsilon(1e-3));
		CHECK(parts[1].to_float() == doctest::Approx(0.707107f).epsilon(1e-3));
		CHECK(parts[2].to_float() == doctest::Approx(0.0f).epsilon(1e-3));
		CHECK(parts[3].to_float() == doctest::Approx(70.5288f).epsilon(1e-3));
	}
	TestHtmlUIStyle::Page t("<div id=a></div>", "#a { rotate: 0deg; transition: rotate 1s linear } #a.on { rotate: y 720deg }");
	t.engine.animate(t.dom, t.result, 0.0);
	t.set_attr("a", "class", "on");
	t.engine.animate(t.dom, t.result, 0.25);
	CHECK(t.computed("a", "rotate") == "y 180deg"); // the full turns are kept: no shortest way round
	// translate and scale blend component by component, none being 0 and 1.
	TestHtmlUIStyle::Page u("<div id=a></div>", "#a { transition: translate 1s linear, scale 1s linear } #a.on { translate: 100px 40px 20px; scale: 3 1 5 }");
	u.engine.animate(u.dom, u.result, 0.0);
	u.set_attr("a", "class", "on");
	u.engine.animate(u.dom, u.result, 0.5);
	CHECK(u.computed("a", "translate") == "50px 20px 10px");
	CHECK(u.computed("a", "scale") == "2 1 3");
	// perspective blends as a length, and none flips.
	TestHtmlUIStyle::Page v("<div id=a></div>", "#a { perspective: 100px; transition: perspective 1s linear } #a.on { perspective: 300px }");
	v.engine.animate(v.dom, v.result, 0.0);
	v.set_attr("a", "class", "on");
	v.engine.animate(v.dom, v.result, 0.5);
	CHECK(v.computed("a", "perspective") == "200px");
	// perspective() inside a transform mixes the reciprocals.
	TestHtmlUIStyle::Page w("<div id=a></div>", "#a { transform: perspective(100px); transition: transform 1s linear } #a.on { transform: perspective(300px) }");
	w.engine.animate(w.dom, w.result, 0.0);
	w.set_attr("a", "class", "on");
	w.engine.animate(w.dom, w.result, 0.5);
	CHECK(w.computed("a", "transform") == value_of("transform", "perspective(150px)"));
	// Keyframes do the same.
	TestHtmlUIStyle::Page x("<div id=a></div>", "@keyframes spin { from { transform: rotateY(0deg) } to { transform: rotateY(360deg) } } #a { animation: spin 2s linear infinite }");
	x.engine.animate(x.dom, x.result, 0.0);
	x.engine.animate(x.dom, x.result, 0.5);
	CHECK(x.computed("a", "transform") == value_of("transform", "rotateY(90deg)"));
}

TEST_CASE("[HtmlUI][Transform3D] the used value of preserve-3d is flat where the element has to be one picture") {
	ComputedStyle s;
	s.font_size = 16.0f;
	TestHtmlUIStyle::apply_one("transform-style", "preserve-3d", s);
	CHECK(s.used_preserve_3d());
	const char *flatteners[][2] = {
		{ "opacity", "0.5" },
		{ "overflow-x", "hidden" },
		{ "overflow-y", "auto" },
		{ "overflow-x", "scroll" },
		{ "filter", "blur(1px)" },
		{ "backdrop-filter", "blur(1px)" },
		{ "mix-blend-mode", "multiply" },
		{ "isolation", "isolate" },
	};
	for (const auto &f : flatteners) {
		ComputedStyle t = s;
		TestHtmlUIStyle::apply_one(f[0], f[1], t);
		CHECK_MESSAGE(!t.used_preserve_3d(), f[0]);
	}
	ComputedStyle clip = s;
	TestHtmlUIStyle::apply_one("overflow-x", "clip", clip);
	TestHtmlUIStyle::apply_one("overflow-y", "clip", clip);
	CHECK(clip.used_preserve_3d()); // overflow: clip does not flatten
	// preserve-3d, perspective and every transform property make a containing block, and so does not backface-visibility.
	ComputedStyle none, preserve, persp, trans, rot, scl, tr3, back;
	for (ComputedStyle *c : { &none, &preserve, &persp, &trans, &rot, &scl, &tr3, &back }) {
		c->font_size = 16.0f;
	}
	TestHtmlUIStyle::apply_one("transform-style", "preserve-3d", preserve);
	TestHtmlUIStyle::apply_one("perspective", "500px", persp);
	TestHtmlUIStyle::apply_one("translate", "0 0", trans);
	TestHtmlUIStyle::apply_one("rotate", "0deg", rot);
	TestHtmlUIStyle::apply_one("scale", "1", scl);
	TestHtmlUIStyle::apply_one("transform", "translateZ(0)", tr3);
	TestHtmlUIStyle::apply_one("backface-visibility", "hidden", back);
	CHECK_FALSE(none.makes_containing_block());
	for (const ComputedStyle *c : { &preserve, &persp, &trans, &rot, &scl, &tr3 }) {
		CHECK(c->makes_containing_block());
		CHECK((css_diff_styles(none, *c) & STYLE_DIFF_LAYOUT) != 0);
	}
	CHECK_FALSE(back.makes_containing_block());
	// A change from one value to another moves only the picture.
	ComputedStyle persp2 = persp;
	TestHtmlUIStyle::apply_one("perspective", "900px", persp2);
	CHECK(css_diff_styles(persp, persp2) == (STYLE_DIFF_PAINT | STYLE_DIFF_MOVED));
}

TEST_CASE("[HtmlUI][Transform3D] a plain 2D page makes no projected layer, and a 3D transform makes one") {
	HtmlView *flat = make_view("<div id=a style='margin:20px;width:100px;height:60px;background:#c33;transform:rotate(10deg) translate(5px, 5px) scale(1.1)'></div>");
	CHECK(count_projected(flat->get_display_list()) == 0);
	CHECK(flat->get_display_list().viewports.is_empty());
	CHECK(((Array)flat->get_paint_stats()["viewports"]).is_empty());
	memdelete(flat);
	// A perspective on the parent leaves a plane that is not moved off it where it is: no extra layer.
	HtmlView *persp = make_view("<div style='perspective:500px'><div id=a style='margin:20px;width:100px;height:60px;background:#c33;transform:rotate(10deg)'></div></div>");
	CHECK(count_projected(persp->get_display_list()) == 0);
	memdelete(persp);
	HtmlView *tilted = make_view("<div style='perspective:500px'><div id=a style='margin:20px;width:100px;height:60px;background:#c33;transform:rotateY(40deg)'>text</div></div>");
	REQUIRE(count_projected(tilted->get_display_list()) == 1);
	const ViewportSpec &spec = tilted->get_display_list().viewports[0];
	CHECK(spec.projected);
	CHECK(spec.rect.encloses(Rect2(20, 20, 100, 60)));
	// The painter gave it a viewport of its own; a page without 3D has none.
	CHECK(((Array)tilted->get_paint_stats()["viewports"]).size() == 1);
	memdelete(tilted);
	// What a child of a projected plane covers after its own transform is in the plane's picture.
	HtmlView *wide = make_view("<div style='perspective:500px'><div id=a style='margin:20px;width:100px;height:60px;background:#c33;transform:rotateY(40deg)'><div style='width:20px;height:20px;background:#fff;transform:translateX(150px)'></div></div></div>");
	REQUIRE(count_projected(wide->get_display_list()) == 1);
	CHECK(wide->get_display_list().viewports[0].rect.encloses(Rect2(20 + 150, 20, 20, 20)));
	memdelete(wide);
	// translateZ alone without perspective changes nothing on the screen: no layer.
	HtmlView *deep = make_view("<div id=a style='margin:20px;width:100px;height:60px;background:#c33;transform:translateZ(50px)'></div>");
	CHECK(count_projected(deep->get_display_list()) == 0);
	memdelete(deep);
	// A turned-away back face with backface-visibility: hidden is not painted at all, and without it is drawn (a half turn is a plain
	// mirror, which stays a 2D layer; 150 degrees is a projected one).
	HtmlView *hidden = make_view("<div style='perspective:500px'><div id=a style='margin:20px;width:100px;height:60px;background:#c33;backface-visibility:hidden;transform:rotateY(180deg)'></div></div>");
	CHECK(count_projected(hidden->get_display_list()) == 0);
	for (const PaintOp &op : hidden->get_display_list().ops) {
		const bool drawn_face = op.type == PAINT_BOX && op.shape.rect.size.x == 100.0f;
		CHECK_FALSE(drawn_face);
	}
	memdelete(hidden);
	HtmlView *shown = make_view("<div style='perspective:500px'><div id=a style='margin:20px;width:100px;height:60px;background:#c33;transform:rotateY(150deg)'></div></div>");
	CHECK(count_projected(shown->get_display_list()) == 1);
	memdelete(shown);
}

TEST_CASE("[HtmlUI][Transform3D] a preserve-3d card has a plane for each face, and a plane with nothing to draw costs no layer") {
	const String card = "<div id=card style='position:relative;width:100px;height:100px;transform-style:preserve-3d;transform:rotateY(%s)'>"
						"<div id=front style='position:absolute;inset:0;background:#c33;backface-visibility:hidden'></div>"
						"<div id=back style='position:absolute;inset:0;background:#33c;backface-visibility:hidden;transform:rotateY(180deg)'></div></div>";
	// Not turned: both faces are flat planes (the back one is turned away), so one plain layer's worth and no projected layer.
	HtmlView *a = make_view("<div style='perspective:600px;margin:20px'>" + vformat(card, "0deg") + "</div>");
	CHECK(count_projected(a->get_display_list()) == 0);
	CHECK(id_at(a, Vector2(50, 50)) == "front");
	memdelete(a);
	// Turned 30 degrees: the front is a projected layer; the back is turned away and not drawn; the card itself has nothing of its own.
	HtmlView *b = make_view("<div style='perspective:600px;margin:20px'>" + vformat(card, "30deg") + "</div>");
	CHECK(count_projected(b->get_display_list()) == 1);
	memdelete(b);
	// Turned 150 degrees: the other face.
	HtmlView *c = make_view("<div style='perspective:600px;margin:20px'>" + vformat(card, "150deg") + "</div>");
	CHECK(count_projected(c->get_display_list()) == 1);
	memdelete(c);
	// Without preserve-3d the card is flat: its two faces are one picture, painted in tree order, the front on top of the back.
	HtmlView *d = make_view("<div style='perspective:600px;margin:20px'><div id=card style='position:relative;width:100px;height:100px;transform:rotateY(30deg)'>"
							"<div id=front style='position:absolute;inset:0;background:#c33'></div></div></div>");
	CHECK(count_projected(d->get_display_list()) == 1);
	memdelete(d);
}

TEST_CASE("[HtmlUI][Transform3D] hit testing goes through the inverse projection") {
	// rotateY(60deg) about the centre of a 200x100 box at (100, 50): without perspective it is 100 wide, from x = 150 to 250.
	HtmlView *view = make_view("<div id=wrap style='position:absolute;left:0;top:0;width:400px;height:300px'><div id=a style='position:absolute;left:100px;top:50px;width:200px;height:100px;background:#c33;transform:rotateY(60deg)'></div></div>");
	CHECK(id_at(view, Vector2(200, 100)) == "a");
	CHECK(id_at(view, Vector2(160, 60)) == "a");
	CHECK(id_at(view, Vector2(240, 140)) == "a");
	CHECK(id_at(view, Vector2(120, 100)) == "wrap"); // the box's own left part is no longer there
	CHECK(id_at(view, Vector2(280, 100)) == "wrap");
	memdelete(view);

	// A 2D rotation counts too: the corner of the unrotated box is outside the rotated one.
	HtmlView *rot = make_view("<div id=wrap style='position:absolute;left:0;top:0;width:400px;height:300px'><div id=a style='position:absolute;left:100px;top:100px;width:100px;height:100px;transform:rotate(45deg)'></div></div>");
	CHECK(id_at(rot, Vector2(150, 150)) == "a");
	CHECK(id_at(rot, Vector2(105, 105)) == "wrap");
	CHECK(id_at(rot, Vector2(150, 85)) == "a"); // the rotated corner sticks out above the box
	memdelete(rot);

	// With a perspective the near side is bigger: a point left of the unprojected box is on the box when it is brought forward.
	HtmlView *persp = make_view("<div id=wrap style='perspective:400px;position:absolute;left:0;top:0;width:400px;height:300px'><div id=a style='position:absolute;left:150px;top:100px;width:100px;height:100px;transform:translateZ(100px)'></div></div>");
	// 400 / (400 - 100) = 1.333 about (200, 150): the box spans 150..250 -> 133..267 horizontally.
	CHECK(id_at(persp, Vector2(140, 150)) == "a");
	CHECK(id_at(persp, Vector2(127, 150)) == "wrap");
	memdelete(persp);

	// backface-visibility: hidden: the turned-away plane takes no pointer.
	HtmlView *back = make_view("<div id=wrap style='perspective:400px;position:absolute;left:0;top:0;width:400px;height:300px'><div id=a style='position:absolute;left:100px;top:100px;width:200px;height:100px;backface-visibility:hidden;transform:rotateY(180deg)'></div>"
							   "<div id=b style='position:absolute;left:100px;top:100px;width:200px;height:100px;transform:rotateY(180deg)'></div></div>");
	CHECK(id_at(back, Vector2(200, 150)) == "b");
	memdelete(back);
}

TEST_CASE("[HtmlUI][Transform3D] planes of a 3D rendering context are hit nearest first") {
	const String scene = "<div id=ctx style='perspective:800px;position:absolute;left:0;top:0;width:400px;height:300px;transform-style:preserve-3d'>"
						 "<div id=far style='position:absolute;left:50px;top:50px;width:200px;height:200px;transform:translateZ(%dpx)'></div>"
						 "<div id=near style='position:absolute;left:100px;top:100px;width:200px;height:200px;transform:translateZ(%dpx)'></div></div>";
	// The tree order says near is on top; so does the depth.
	HtmlView *a = make_view(vformat(scene, -100, 100));
	CHECK(id_at(a, Vector2(180, 180)) == "near");
	memdelete(a);
	// Swap their depths and the first of them is nearer in spite of the tree order.
	HtmlView *b = make_view(vformat(scene, 100, -100));
	CHECK(id_at(b, Vector2(200, 200)) == "far");
	memdelete(b);
}

} // namespace TestHtmlUITransform3D
