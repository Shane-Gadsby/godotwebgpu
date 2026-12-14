/**************************************************************************/
/*  test_html_ui_offset_path.h                                            */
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

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/view/html_animation.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Motion along a path: offset-path, offset-distance, offset-rotate, offset-anchor, offset-position and the offset shorthand. Every
// scenario of tests/web_animations/offset_path.json was played in Chrome 159 (chrome_reference.mjs writes
// offset_path_references.json): where the element's box ends up, and what each property computes to.

namespace TestHtmlUIOffsetPath {

using namespace HtmlUI;

static String reference_dir() {
	const String env = OS::get_singleton()->get_environment("HTML_UI_ANIMATION_DIR");
	return env.is_empty() ? String(__FILE__).get_base_dir().path_join("web_animations") : env;
}

static Dictionary load_json(const String &p_path) {
	REQUIRE_MESSAGE(FileAccess::exists(p_path), p_path);
	const Variant v = JSON::parse_string(FileAccess::get_file_as_string(p_path));
	REQUIRE(v.get_type() == Variant::DICTIONARY);
	return v;
}

// The same text, numbers within a tolerance.
static bool same_value(const String &p_got, const String &p_want, double p_tolerance) {
	if (p_got == p_want) {
		return true;
	}
	const String g = p_got.replace(",", " ").replace("(", " ").replace(")", " ").replace("\"", " ");
	const String w = p_want.replace(",", " ").replace("(", " ").replace(")", " ").replace("\"", " ");
	const Vector<String> a = g.split(" ", false), b = w.split(" ", false);
	if (a.size() != b.size()) {
		return false;
	}
	for (int i = 0; i < a.size(); i++) {
		if (a[i] == b[i]) {
			continue;
		}
		const String na = a[i].trim_suffix("px").trim_suffix("deg").trim_suffix("%"), nb = b[i].trim_suffix("px").trim_suffix("deg").trim_suffix("%");
		if (!na.is_valid_float() || !nb.is_valid_float() || Math::abs(na.to_float() - nb.to_float()) > p_tolerance) {
			return false;
		}
	}
	return true;
}

static void run_scenario(const Dictionary &p_spec, const Dictionary &p_sc, const Dictionary &p_ref) {
	const String name = p_sc["name"];
	INFO("scenario ", name);
	REQUIRE_MESSAGE(!p_ref.has("error"), name, ": ", String(p_ref.get("error", "")));
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->load_html_string(String(p_spec["page"]) + "<style>" + String(p_sc["css"]) + "</style>" + String(p_sc.get("html", "")));
	view->update_now();
	Ref<HtmlElement> el = view->get_element_by_id(p_sc.get("target", "a"));
	REQUIRE(el.is_valid());
	const Array anims = p_sc["animations"];
	for (int i = 0; i < anims.size(); i++) {
		const Dictionary a = anims[i];
		REQUIRE_MESSAGE(el->animate(a["keyframes"], a["options"]).is_valid(), name);
	}
	const TypedArray<HtmlAnimation> all = el->get_animations();
	for (int i = 0; i < all.size(); i++) {
		Ref<HtmlAnimation> a = all[i];
		a->pause();
	}
	// Curves are measured by sampling them: Skia and this differ by a fraction of a pixel along a long one.
	// A circle, a rounded corner or a curve is measured by sampling it; Skia measures conics a little long, so a distance that goes round
	// more than once lands up to half a pixel apart.
	const double tolerance = (name.contains("curve") || name.contains("relative") || name.contains("wrap") || name.contains("round")) ? 0.7 : 0.06;
	const Array samples = p_ref["samples"];
	const Array props = p_sc["props"];
	for (int i = 0; i < samples.size(); i++) {
		const Dictionary s = samples[i];
		for (int k = 0; k < all.size(); k++) {
			Ref<HtmlAnimation> a = all[k];
			a->set_current_time(s["t"]);
		}
		for (int k = 0; k < props.size(); k++) {
			const String prop = props[k];
			const String got = el->get_computed_style(prop);
			CHECK_MESSAGE(same_value(got, s[prop], 0.01), name, " t=", (double)s["t"], " ", prop, ": got ", got, ", Chrome ", String(s[prop]));
		}
		if (p_sc.get("rect", false)) {
			const Array want = s["rect"];
			const Rect2 got = el->get_transformed_bounding_rect();
			const bool ok = Math::abs(got.position.x - (double)want[0]) <= tolerance && Math::abs(got.position.y - (double)want[1]) <= tolerance && Math::abs(got.size.x - (double)want[2]) <= tolerance && Math::abs(got.size.y - (double)want[3]) <= tolerance;
			CHECK_MESSAGE(ok, name, " t=", (double)s["t"], " box: got ", String(Variant(got)), ", Chrome ", String(Variant(want)));
		}
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][OffsetPath] positions, rotations, serialisations and animations match Chrome 159 (offset_path.json)") {
	const Dictionary spec = load_json(reference_dir().path_join("offset_path.json"));
	const Dictionary refs = load_json(reference_dir().path_join("offset_path_references.json"));
	const Dictionary by_name = refs["scenarios"];
	const Array list = spec["scenarios"];
	const String only = OS::get_singleton()->get_environment("HTML_UI_OFFSET_ONLY");
	for (int i = 0; i < list.size(); i++) {
		const Dictionary sc = list[i];
		if (!only.is_empty() && !String(sc["name"]).contains(only)) {
			continue;
		}
		REQUIRE(by_name.has(sc["name"]));
		run_scenario(spec, sc, by_name[sc["name"]]);
	}
}

// The five offset-* longhands live in a MotionStyle (about 650 bytes) that a ComputedStyle holds by reference, so the elements that
// have none of them set (nearly all) carry no copy of it.
TEST_CASE("[HtmlUI][OffsetPath] a style keeps no MotionStyle until an offset property is set, and copies share it until one writes") {
	MESSAGE("sizeof(ComputedStyle) = ", (int)sizeof(ComputedStyle), ", sizeof(MotionStyle) = ", (int)sizeof(MotionStyle));
	ComputedStyle plain;
	CHECK(plain.motion_box.is_null());
	CHECK_FALSE(plain.has_motion_path());
	CHECK(plain.motion().is_default());
	CHECK(css_serialize_motion_property(CSS_PROP_OFFSET, plain) == "none 0px auto 0deg");
	// Not even copying the initial values to it (what `offset-path: initial` and an animation to the initial style do) boxes it.
	ComputedStyle other;
	CHECK(css_copy_motion_property(CSS_PROP_OFFSET_DISTANCE, other, plain));
	CHECK(plain.motion_box.is_null());
	ComputedStyle moving;
	moving.motion_mut().path = MotionStyle::PATH_RAY;
	moving.motion_mut().ray_angle = 90.0f;
	CHECK(moving.has_motion_path());
	CHECK(moving.has_transform());
	ComputedStyle copy = moving;
	CHECK(copy.motion_box == moving.motion_box); // shared
	copy.motion_mut().ray_angle = 180.0f;
	CHECK(copy.motion_box != moving.motion_box); // copy on write
	CHECK(moving.motion().ray_angle == 90.0f);
	CHECK(copy.motion().ray_angle == 180.0f);
	// A style whose offset properties go back to their initial values lets the box go.
	copy.motion_mut().path = MotionStyle::PATH_NONE;
	CHECK(css_copy_motion_property(CSS_PROP_OFFSET_PATH, other, copy));
	CHECK(copy.motion_box.is_null());
	CHECK_FALSE(copy.has_transform());
}

// What a url(#id) follows is the live document: the box moves when the path's data changes, when the target stops being rendered
// (display: none, or removed) and when it comes back.
// css_motion_styles_differ() compares the values (it used to serialise the five longhands of both styles to Strings, which was 10% of
// the transitions frame): it must answer what comparing the serialisations answers, for every kind of change.
static bool motion_differs_by_text(const ComputedStyle &p_a, const ComputedStyle &p_b) {
	for (int i = CSS_PROP_OFFSET_PATH; i <= CSS_PROP_OFFSET_POSITION; i++) {
		if (css_serialize_motion_property((CssProp)i, p_a) != css_serialize_motion_property((CssProp)i, p_b)) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[HtmlUI][OffsetPath] a motion change is detected by value, and nothing else is") {
	ComputedStyle plain, other_plain;
	CHECK_FALSE(css_motion_styles_differ(plain, other_plain)); // both initial: no box on either
	ComputedStyle base;
	base.motion_mut().path = MotionStyle::PATH_RAY;
	base.motion_mut().ray_angle = 90.0f;
	base.motion_mut().distance = Length::make_px(10.0f);
	ComputedStyle same = base;
	CHECK_FALSE(css_motion_styles_differ(base, same)); // the same box
	same.motion_mut().ray_contain = false; // copy on write: another box holding the same values
	CHECK(same.motion_box != base.motion_box);
	CHECK_FALSE(css_motion_styles_differ(base, same));
	CHECK(css_motion_styles_differ(base, plain)); // a path against none
	CHECK(css_motion_styles_differ(plain, base));

	struct Change {
		const char *name;
		void (*apply)(MotionStyle &);
	};
	const Change changes[] = {
		{ "path kind", [](MotionStyle &m) { m.path = MotionStyle::PATH_NONE; } },
		{ "ray angle", [](MotionStyle &m) { m.ray_angle = 91.0f; } },
		{ "ray size", [](MotionStyle &m) { m.ray_size = 2; } },
		{ "ray contain", [](MotionStyle &m) { m.ray_contain = true; } },
		{ "ray at", [](MotionStyle &m) { m.ray_has_at = true; m.ray_at[0] = Length::make_px(5.0f); } },
		{ "box", [](MotionStyle &m) { m.box = 1; m.box_written = true; } },
		{ "distance", [](MotionStyle &m) { m.distance = Length::make_px(11.0f); } },
		{ "distance to 0", [](MotionStyle &m) { m.distance = Length::make_px(0.0f); } },
		{ "rotate auto", [](MotionStyle &m) { m.rotate_auto = false; } },
		{ "rotate angle", [](MotionStyle &m) { m.rotate_angle = 30.0f; } },
		{ "anchor", [](MotionStyle &m) { m.anchor_auto = false; m.anchor[0] = Length::make_px(3.0f); } },
		{ "position kind", [](MotionStyle &m) { m.position_kind = MotionStyle::POSITION_AUTO; } },
		{ "position", [](MotionStyle &m) { m.position_kind = MotionStyle::POSITION_VALUE; m.position[1] = Length::make_px(7.0f); } },
		{ "shape", [](MotionStyle &m) { m.path = MotionStyle::PATH_SHAPE; m.shape.kind = BasicShape::CIRCLE; m.shape.radius[0] = Length::make_px(20.0f); m.shape.radius_keyword[0] = BasicShape::RADIUS_LENGTH; } },
		{ "url", [](MotionStyle &m) { m.path = MotionStyle::PATH_URL; m.url = "#p"; } },
	};
	for (const Change &c : changes) {
		ComputedStyle moved = base;
		c.apply(moved.motion_mut());
		INFO(c.name);
		CHECK(css_motion_styles_differ(base, moved));
		CHECK(css_motion_styles_differ(moved, base));
		CHECK(css_motion_styles_differ(base, moved) == motion_differs_by_text(base, moved));
	}
	// A value the serialisations do not show is not a difference: the fields of a path other than the one set, a ray's `at` that is off.
	ComputedStyle hidden = base;
	hidden.motion_mut().url = "#unused";
	hidden.motion_mut().ray_at[0] = Length::make_px(99.0f);
	hidden.motion_mut().anchor[1] = Length::make_px(99.0f); // anchor is auto
	CHECK_FALSE(css_motion_styles_differ(base, hidden));
	CHECK_FALSE(motion_differs_by_text(base, hidden));
	// 0% and 0px are different values (Chrome keeps them apart in motion path values).
	ComputedStyle percent = base, px = base;
	percent.motion_mut().distance = Length::make_percent(0.0f);
	px.motion_mut().distance = Length::make_px(0.0f);
	CHECK(css_motion_styles_differ(percent, px));
	CHECK(motion_differs_by_text(percent, px));
}

TEST_CASE("[HtmlUI][OffsetPath] a url(#id) path follows its target's d, display and removal") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0}#a{position:absolute;left:0;top:0;width:40px;height:20px;offset-path:url(#p);offset-distance:50px;offset-rotate:0deg;offset-anchor:left top}</style>"
						   "<div id=a></div><svg width=300 height=100><defs><path id=p d='M 10 20 L 210 20'/></defs></svg>");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(a->get_transformed_bounding_rect().position.is_equal_approx(Vector2(60, 20)));
	// The data changes: the element moves without anything else being touched.
	view->get_element_by_id("p")->set_attribute("d", "M 10 100 L 210 100");
	view->update_now();
	CHECK(a->get_transformed_bounding_rect().position.is_equal_approx(Vector2(60, 100)));
	// Not rendered: as a missing target, the element sits with its anchor on the origin of an empty path (its own position).
	view->get_element_by_id("p")->set_style("display", "none");
	view->update_now();
	CHECK(a->get_transformed_bounding_rect().position.is_equal_approx(Vector2(0, 0)));
	view->get_element_by_id("p")->set_style("display", "");
	view->update_now();
	CHECK(a->get_transformed_bounding_rect().position.is_equal_approx(Vector2(60, 100)));
	// An ancestor that is not rendered counts the same, and display: contents (no box of its own) too.
	view->get_element_by_id("p")->set_style("display", "contents");
	view->update_now();
	CHECK(a->get_transformed_bounding_rect().position.is_equal_approx(Vector2(0, 0)));
	view->get_element_by_id("p")->set_style("display", "");
	view->get_element_by_id("p")->get_parent()->set_style("display", "none");
	view->update_now();
	CHECK(a->get_transformed_bounding_rect().position.is_equal_approx(Vector2(0, 0)));
	view->get_element_by_id("p")->get_parent()->set_style("display", "");
	view->update_now();
	CHECK(a->get_transformed_bounding_rect().position.is_equal_approx(Vector2(60, 100)));
	// Hidden and transparent are still rendered.
	view->get_element_by_id("p")->set_style("visibility", "hidden");
	view->get_element_by_id("p")->set_style("opacity", "0");
	view->update_now();
	CHECK(a->get_transformed_bounding_rect().position.is_equal_approx(Vector2(60, 100)));
	view->get_element_by_id("p")->remove();
	view->update_now();
	CHECK(a->get_transformed_bounding_rect().position.is_equal_approx(Vector2(0, 0)));
	memdelete(view);
}

// Where the element is drawn, read from the display list the painter was given (not from the geometry queries, which work the matrix
// out again): the origin of the transform of its layer, or the origin when the element has none.
static bool painted_origin(HtmlView *p_view, const Ref<HtmlElement> &p_element, Vector2 &r_origin) {
	const LayoutTree &tree = p_view->get_layout_tree();
	HashMap<NodeId, BoxId>::ConstIterator it = tree.node_to_box.find(p_element->get_node());
	if (!it) {
		return false;
	}
	r_origin = Vector2(); // no layer: nothing moves it
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if (op.type == PAINT_PUSH_LAYER && op.box == it->value) {
			r_origin = op.transform.get_origin();
			break;
		}
	}
	return true;
}

// The element is repainted where the path now is, not only when its own style or layout changed.
TEST_CASE("[HtmlUI][OffsetPath] a url(#id) element is repainted when its path's data, display or presence changes") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0}#a{position:absolute;left:0;top:0;width:40px;height:20px;background:red;offset-path:url(#p);offset-distance:50px;offset-rotate:0deg;offset-anchor:left top}</style>"
						   "<div id=a></div><svg width=300 height=100><defs><path id=p d='M 10 20 L 210 20'/></defs></svg>");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> p = view->get_element_by_id("p");
	Vector2 origin;
	REQUIRE(painted_origin(view, a, origin));
	CHECK(origin.is_equal_approx(Vector2(60, 20)));
	p->set_attribute("d", "M 10 100 L 210 100");
	view->update_now();
	REQUIRE(painted_origin(view, a, origin));
	CHECK_MESSAGE(origin.is_equal_approx(Vector2(60, 100)), "after d changed: ", String(Variant(origin)));
	p->set_style("display", "none");
	view->update_now();
	REQUIRE(painted_origin(view, a, origin));
	CHECK_MESSAGE(origin.is_equal_approx(Vector2(0, 0)), "after display: none: ", String(Variant(origin)));
	p->set_style("display", "");
	view->update_now();
	REQUIRE(painted_origin(view, a, origin));
	CHECK_MESSAGE(origin.is_equal_approx(Vector2(60, 100)), "after display came back: ", String(Variant(origin)));
	// A target that appears later (the element named a path that did not exist yet).
	a->set_style("offset-path", "url(#later)");
	view->update_now();
	REQUIRE(painted_origin(view, a, origin));
	CHECK(origin.is_equal_approx(Vector2(0, 0)));
	Ref<HtmlElement> svg = view->query_selector("svg");
	svg->set_inner_html("<path id='later' d='M 0 150 L 200 150'/>");
	view->update_now();
	REQUIRE(painted_origin(view, a, origin));
	CHECK_MESSAGE(origin.is_equal_approx(Vector2(50, 150)), "after the target was added: ", String(Variant(origin)));
	memdelete(view);
}

// The same inside layers the painter keeps (an opacity group, a scroller), with the path in another part of the page.
TEST_CASE("[HtmlUI][OffsetPath] a url(#id) element in a kept layer is repainted when its path's data changes") {
	const char *wrappers[] = { "opacity:0.5", "overflow:auto;height:150px", "will-change:transform", "position:relative;z-index:2" };
	for (const char *w : wrappers) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 300));
		view->load_html_string(String("<style>body{margin:0}#a{position:relative;width:40px;height:20px;background:red;offset-path:url(#p);offset-distance:50px;offset-rotate:0deg;offset-anchor:left top}</style>") +
				"<div id=w style='" + w + "'><div id=a></div></div><div id=other>text</div><svg width=300 height=100><defs><path id=p d='M 10 20 L 210 20'/></defs></svg>");
		view->update_now();
		Ref<HtmlElement> a = view->get_element_by_id("a");
		Vector2 before;
		REQUIRE(painted_origin(view, a, before));
		view->get_element_by_id("p")->set_attribute("d", "M 10 90 L 210 90");
		view->update_now();
		Vector2 after;
		REQUIRE(painted_origin(view, a, after));
		CHECK_MESSAGE(Math::is_equal_approx(after.y - before.y, (real_t)70.0), w, ": the element moved from ", String(Variant(before)), " to ", String(Variant(after)), ", the path moved 70 px");
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][OffsetPath] a percentage that is written or mixed in stays one at zero, as in Chrome") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 200));
	view->load_html_string("<style>#a{offset-path:path('M 0 0 L 100 0');offset-distance:0%}#b{offset-path:path('M 0 0 L 100 0');offset-distance:0px}#c{offset-path:path('M 0 0 L 100 0');offset-anchor:left top}</style><div id=a></div><div id=b></div><div id=c></div>");
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_computed_style("offset-distance") == "0%");
	CHECK(view->get_element_by_id("b")->get_computed_style("offset-distance") == "0px");
	CHECK(view->get_element_by_id("c")->get_computed_style("offset-anchor") == "0% 0%");
	CHECK(view->get_element_by_id("c")->get_computed_style("offset-distance") == "0px");
	memdelete(view);
}

} // namespace TestHtmlUIOffsetPath
