/**************************************************************************/
/*  test_html_ui_filter.h                                                 */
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

#include "modules/html_ui/paint/filter_effects.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// filter, backdrop-filter, mix-blend-mode and isolation (Filter Effects 1, Compositing 1): parsing and computed values,
// interpolation, what makes a containing block, and the layers they put in the display list and the painter. How they look
// is the pixel harness's job (tests/pixel/fixtures/filter_*, backdrop_blur, blend_*), against Chrome.

namespace TestHtmlUIFilter {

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

static int count_ops(const DisplayList &p_list, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

static int count_layers(const DisplayList &p_list, bool p_filter, bool p_viewport) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += (op.type == PAINT_PUSH_LAYER && ((p_filter && op.x().filter_index >= 0) || (p_viewport && op.x().viewport_index >= 0))) ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Filter] filter parses the functions and computes percentages to numbers") {
	CHECK(value_of("filter", "none") == "none");
	CHECK(value_of("filter", "blur(5px)") == "blur(5px)");
	CHECK(value_of("filter", "blur()") == "blur(0px)");
	CHECK(value_of("filter", "blur(0)") == "blur(0px)");
	CHECK(value_of("filter", "brightness(150%)") == "brightness(1.5)");
	CHECK(value_of("filter", "brightness()") == "brightness(1)");
	CHECK(value_of("filter", "contrast(0.5)") == "contrast(0.5)");
	CHECK(value_of("filter", "grayscale(100%)") == "grayscale(1)");
	CHECK(value_of("filter", "hue-rotate(90deg)") == "hue-rotate(90deg)");
	CHECK(value_of("filter", "hue-rotate(0.25turn)") == "hue-rotate(90deg)");
	CHECK(value_of("filter", "hue-rotate(0)") == "hue-rotate(0deg)");
	CHECK(value_of("filter", "invert(1) opacity(50%) saturate(2) sepia(.3)") == "invert(1) opacity(0.5) saturate(2) sepia(0.3)");
	CHECK(value_of("filter", "drop-shadow(2px 4px 6px red)") == "drop-shadow(rgb(255, 0, 0) 2px 4px 6px)");
	CHECK(value_of("filter", "drop-shadow(red 2px 4px)") == "drop-shadow(rgb(255, 0, 0) 2px 4px 0px)");
	CHECK(value_of("filter", "blur(2px) brightness(1.2) drop-shadow(0 0 4px #00f)") == "blur(2px) brightness(1.2) drop-shadow(rgb(0, 0, 255) 0px 0px 4px)");
	CHECK(value_of("filter", "url(res://shaders/glow.tres)") == "url(\"res://shaders/glow.tres\")");
	CHECK(value_of("-webkit-filter", "blur(1px)") == "blur(1px)");
}

TEST_CASE("[HtmlUI][Filter] filter rejects what is not a filter list") {
	CHECK(value_of("filter", "blur(-1px)") == "<invalid>");
	CHECK(value_of("filter", "blur(5)") == "<invalid>");
	CHECK(value_of("filter", "blur(5%)") == "<invalid>");
	CHECK(value_of("filter", "brightness(-1)") == "<invalid>");
	CHECK(value_of("filter", "drop-shadow(1px)") == "<invalid>");
	CHECK(value_of("filter", "drop-shadow(1px 2px -3px)") == "<invalid>");
	CHECK(value_of("filter", "drop-shadow(1px 2px 3px 4px)") == "<invalid>");
	CHECK(value_of("filter", "drop-shadow(red blue 1px 2px)") == "<invalid>");
	CHECK(value_of("filter", "wobble(3)") == "<invalid>");
	CHECK(value_of("filter", "blur(2px), brightness(1)") == "<invalid>");
	CHECK(value_of("filter", "none blur(2px)") == "<invalid>");
}

TEST_CASE("[HtmlUI][Filter] backdrop-filter, mix-blend-mode and isolation parse") {
	CHECK(value_of("backdrop-filter", "blur(12px) saturate(180%)") == "blur(12px) saturate(1.8)");
	CHECK(value_of("backdrop-filter", "none") == "none");
	CHECK(value_of("-webkit-backdrop-filter", "blur(3px)") == "blur(3px)");
	for (const char *mode : { "normal", "multiply", "screen", "overlay", "darken", "lighten", "color-dodge", "color-burn", "hard-light", "soft-light", "difference", "exclusion", "hue", "saturation", "color", "luminosity", "plus-lighter" }) {
		CHECK(value_of("mix-blend-mode", mode) == mode);
	}
	CHECK(value_of("mix-blend-mode", "dodge") == "<invalid>");
	CHECK(value_of("mix-blend-mode", "multiply screen") == "<invalid>");
	CHECK(value_of("isolation", "isolate") == "isolate");
	CHECK(value_of("isolation", "auto") == "auto");
	CHECK(value_of("isolation", "yes") == "<invalid>");
	// Not inherited, and the initial values are the neutral ones.
	TestHtmlUIStyle::Page p("<div id=a><div id=b></div></div>", "#a { filter: blur(2px); backdrop-filter: blur(2px); mix-blend-mode: multiply; isolation: isolate }");
	CHECK(p.computed("b", "filter") == "none");
	CHECK(p.computed("b", "backdrop-filter") == "none");
	CHECK(p.computed("b", "mix-blend-mode") == "normal");
	CHECK(p.computed("b", "isolation") == "auto");
	CHECK(p.computed("a", "mix-blend-mode") == "multiply");
}

TEST_CASE("[HtmlUI][Filter] filter lists interpolate function by function") {
	// Matching lists blend numerically, in the unit they were written in.
	TestHtmlUIStyle::Page p("<div id=a></div>", "#a { filter: blur(0px) brightness(1); transition: filter 1s linear } #a.on { filter: blur(10px) brightness(2) }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.set_attr("a", "class", "on");
	CHECK(p.engine.has_active_animations());
	p.engine.animate(p.dom, p.result, 0.25);
	CHECK(p.computed("a", "filter") == "blur(2.5px) brightness(1.25)");
	p.engine.animate(p.dom, p.result, 1.5);
	CHECK(p.computed("a", "filter") == "blur(10px) brightness(2)");
	CHECK_FALSE(p.engine.has_active_animations());

	// none and a list: the missing functions are the neutral ones.
	TestHtmlUIStyle::Page q("<div id=a></div>", "#a { transition: filter 1s linear } #a.on { filter: blur(8px) saturate(3) }");
	q.engine.animate(q.dom, q.result, 0.0);
	q.set_attr("a", "class", "on");
	q.engine.animate(q.dom, q.result, 0.5);
	CHECK(q.computed("a", "filter") == "blur(4px) saturate(2)");

	// A shorter list is padded with the neutral value of the longer one's functions.
	TestHtmlUIStyle::Page r("<div id=a></div>", "#a { filter: blur(4px); transition: filter 1s linear } #a.on { filter: blur(8px) saturate(3) }");
	r.engine.animate(r.dom, r.result, 0.0);
	r.set_attr("a", "class", "on");
	r.engine.animate(r.dom, r.result, 0.5);
	CHECK(r.computed("a", "filter") == "blur(6px) saturate(2)");

	// drop-shadow blends offset, blur and colour.
	TestHtmlUIStyle::Page s("<div id=a></div>", "#a { filter: drop-shadow(#000 0px 0px 0px); transition: filter 1s linear } #a.on { filter: drop-shadow(#000 10px 20px 8px) }");
	s.engine.animate(s.dom, s.result, 0.0);
	s.set_attr("a", "class", "on");
	s.engine.animate(s.dom, s.result, 0.5);
	CHECK(s.computed("a", "filter") == "drop-shadow(rgb(0, 0, 0) 5px 10px 4px)");

	// Different functions at one position cannot blend: the value flips halfway.
	TestHtmlUIStyle::Page t("<div id=a></div>", "#a { filter: blur(4px); transition: filter 1s linear } #a.on { filter: brightness(2) }");
	t.engine.animate(t.dom, t.result, 0.0);
	t.set_attr("a", "class", "on");
	t.engine.animate(t.dom, t.result, 0.25);
	CHECK(t.computed("a", "filter") == "blur(4px)");
	t.engine.animate(t.dom, t.result, 0.75);
	CHECK(t.computed("a", "filter") == "brightness(2)");

	// backdrop-filter does the same, and CSS animations too.
	TestHtmlUIStyle::Page u("<div id=a></div>", "#a { backdrop-filter: blur(0px); transition: backdrop-filter 1s linear } #a.on { backdrop-filter: blur(20px) }");
	u.engine.animate(u.dom, u.result, 0.0);
	u.set_attr("a", "class", "on");
	u.engine.animate(u.dom, u.result, 0.5);
	CHECK(u.computed("a", "backdrop-filter") == "blur(10px)");
	TestHtmlUIStyle::Page v("<div id=a></div>", "@keyframes pulse { from { filter: brightness(1) } to { filter: brightness(3) } } #a { animation: pulse 2s linear infinite }");
	v.engine.animate(v.dom, v.result, 0.0);
	v.engine.animate(v.dom, v.result, 1.0);
	CHECK(v.computed("a", "filter") == "brightness(2)");
}

TEST_CASE("[HtmlUI][Filter] a filter or backdrop-filter makes a containing block, and turning one on says so") {
	ComputedStyle none, filter, backdrop, transform;
	none.font_size = 20.0f; // apply_one() sets this on the styles it fills; the others must agree or the font size is the layout change
	TestHtmlUIStyle::apply_one("filter", "blur(2px)", filter);
	TestHtmlUIStyle::apply_one("backdrop-filter", "blur(2px)", backdrop);
	TestHtmlUIStyle::apply_one("transform", "rotate(3deg)", transform);
	CHECK_FALSE(none.makes_containing_block());
	CHECK(filter.makes_containing_block());
	CHECK(backdrop.makes_containing_block());
	CHECK(transform.makes_containing_block());
	CHECK((css_diff_styles(none, filter) & (STYLE_DIFF_CONTAINING | STYLE_DIFF_LAYOUT)) == STYLE_DIFF_CONTAINING);
	CHECK((css_diff_styles(filter, none) & (STYLE_DIFF_CONTAINING | STYLE_DIFF_LAYOUT)) == STYLE_DIFF_CONTAINING);
	CHECK((css_diff_styles(none, backdrop) & (STYLE_DIFF_CONTAINING | STYLE_DIFF_LAYOUT)) == STYLE_DIFF_CONTAINING);
	// A value to another value moves nothing; and neither does a blend mode.
	ComputedStyle filter2;
	TestHtmlUIStyle::apply_one("filter", "blur(9px) sepia(1)", filter2);
	CHECK(css_diff_styles(filter, filter2) == STYLE_DIFF_PAINT);
	ComputedStyle blend;
	TestHtmlUIStyle::apply_one("mix-blend-mode", "multiply", blend);
	CHECK(css_diff_styles(none, blend) == STYLE_DIFF_PAINT);
	ComputedStyle isolate;
	TestHtmlUIStyle::apply_one("isolation", "isolate", isolate);
	CHECK(css_diff_styles(none, isolate) == STYLE_DIFF_PAINT);
	// A filter with a transform already: adding the filter changes nothing about the containing block.
	ComputedStyle both;
	both.transform = transform.transform;
	ComputedStyle both_filter = both;
	both_filter.set_rare(&effects_record::filter, filter.effects().filter);
	CHECK((css_diff_styles(both, both_filter) & STYLE_DIFF_LAYOUT) == 0);
}

static Rect2 layout_rect(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const LayoutTree &t = p_view->get_layout_tree();
	return t.boxes[t.node_to_box[e->get_node()]].border_rect;
}

TEST_CASE("[HtmlUI][Filter] fixed and absolute descendants are placed against the element with a filter") {
	static const char *PAGE = "<div id=host style='margin:50px 0 0 40px;width:200px;height:100px;%s'><div id=fx style='position:fixed;left:10px;top:10px;width:20px;height:20px'></div><div id=ab style='position:absolute;right:5px;bottom:5px;width:10px;height:10px'></div></div>";
	HtmlView *view = make_view(vformat(String(PAGE), ""));
	// No containing block on the host: the fixed one sits in the viewport, the absolute one in the initial containing block.
	CHECK(layout_rect(view, "fx").position == Point2(10, 10));
	CHECK(layout_rect(view, "ab").position == Point2(400 - 5 - 10, 300 - 5 - 10));
	for (const char *style : { "filter:blur(2px)", "backdrop-filter:blur(2px)", "filter:brightness(1.1)" }) {
		HtmlView *fresh = make_view(vformat(String(PAGE), style));
		CHECK_MESSAGE(layout_rect(fresh, "fx").position == Point2(50, 60), style, " fixed: ", layout_rect(fresh, "fx"));
		CHECK_MESSAGE(layout_rect(fresh, "ab").position == Point2(40 + 200 - 5 - 10, 50 + 100 - 5 - 10), style, " absolute: ", layout_rect(fresh, "ab"));
		memdelete(fresh);
	}
	// Turning it on moves them; turning it off puts them back.
	Ref<HtmlElement> host = view->get_element_by_id("host");
	host->set_style("filter", "blur(2px)");
	view->update_now();
	CHECK(layout_rect(view, "fx").position == Point2(50, 60));
	CHECK(layout_rect(view, "ab").position == Point2(225, 135));
	host->set_style("filter", "none");
	view->update_now();
	CHECK(layout_rect(view, "fx").position == Point2(10, 10));
	CHECK(layout_rect(view, "ab").position == Point2(385, 285));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] the filters compile into colour stages, one blur and up to four shadows, in order") {
	TestHtmlUIStyle::Page p("<div id=a></div>", "#a { filter: brightness(1.5) blur(2px) blur(2px) saturate(2) drop-shadow(#000 3px 4px 2px) }");
	FilterSpec spec;
	float margin[4] = {};
	REQUIRE(html_ui_compile_filters(p.style("a").effects().filter, spec, margin));
	CHECK(spec.pre_count == 1); // brightness runs on every sample, saturate on the result
	CHECK(spec.post_count == 1);
	CHECK(spec.sigma == doctest::Approx(Math::sqrt(8.0f))); // blurs add in quadrature
	REQUIRE(spec.shadow_count == 1);
	CHECK(spec.shadow_params[0][0] == 3.0f);
	CHECK(spec.shadow_params[0][1] == 4.0f);
	CHECK(spec.shadow_params[0][2] == doctest::Approx(2.0f)); // its own blur: the shader adds the element's (and the other shadows') to it
	// After the picture: the saturate, then the shadow (list order).
	REQUIRE(spec.op_count == 2);
	CHECK(spec.ops[0] == FilterSpec::OP_STAGE + 1);
	CHECK(spec.ops[1] == 0);
	CHECK(spec.stages[0] == doctest::Approx(1.5f)); // brightness: the red row of the matrix
	// The result reaches past the picture by the blurs together (a shadow of a blurred picture is as blurred as both), and a
	// shadow's offset moves it further out on its side.
	const float reach = Math::ceil(3.0f * Math::sqrt(8.0f + 4.0f));
	CHECK(margin[0] == doctest::Approx(reach));
	CHECK(margin[2] == doctest::Approx(reach + 3.0f));
	CHECK(margin[3] == doctest::Approx(reach + 4.0f));

	// What changes nothing compiles to nothing.
	TestHtmlUIStyle::Page q("<div id=a></div>", "#a { filter: blur(0px) brightness(1) contrast(1) grayscale(0) hue-rotate(360deg) invert(0) opacity(1) saturate(1) sepia(0) }");
	CHECK_FALSE(html_ui_compile_filters(q.style("a").effects().filter, spec, margin));

	// Four shadows, with a colour function between two of them keeping its place in the list.
	TestHtmlUIStyle::Page r("<div id=a></div>", "#a { filter: drop-shadow(#000 1px 1px 0) drop-shadow(#000 2px 2px 0) grayscale(1) drop-shadow(#000 3px 3px 0) drop-shadow(#000 4px 4px 0) }");
	REQUIRE(html_ui_compile_filters(r.style("a").effects().filter, spec, margin));
	CHECK(spec.shadow_count == 4);
	REQUIRE(spec.op_count == 5);
	CHECK(spec.ops[0] == 0);
	CHECK(spec.ops[1] == 1);
	CHECK(spec.ops[2] == FilterSpec::OP_STAGE);
	CHECK(spec.ops[3] == 2);
	CHECK(spec.ops[4] == 3);

	// More than four: the rest are left out, not a crash.
	TestHtmlUIStyle::Page t("<div id=a></div>", "#a { filter: drop-shadow(#000 1px 1px 1px) drop-shadow(#000 2px 2px 1px) drop-shadow(#000 3px 3px 1px) drop-shadow(#000 4px 4px 1px) drop-shadow(#000 5px 5px 1px) }");
	REQUIRE(html_ui_compile_filters(t.style("a").effects().filter, spec, margin));
	CHECK(spec.shadow_count == 4);
}

TEST_CASE("[HtmlUI][Filter] the colour functions are the matrices of Filter Effects 1") {
	auto stage = [](const char *p_value, float *r_m) {
		ComputedStyle s;
		TestHtmlUIStyle::apply_one("filter", p_value, s);
		REQUIRE(s.effects().filter.size() == 1);
		return html_ui_filter_color_matrix(s.effects().filter[0], r_m);
	};
	float m[20] = {};
	REQUIRE(stage("grayscale(1)", m));
	CHECK(m[0] == doctest::Approx(0.2126f));
	CHECK(m[1] == doctest::Approx(0.7152f));
	CHECK(m[5] == doctest::Approx(0.7152f));
	REQUIRE(stage("sepia(1)", m));
	CHECK(m[0] == doctest::Approx(0.393f));
	CHECK(m[4] == doctest::Approx(0.349f));
	REQUIRE(stage("invert(1)", m));
	CHECK(m[0] == doctest::Approx(-1.0f));
	CHECK(m[16] == doctest::Approx(1.0f)); // the offset
	REQUIRE(stage("contrast(2)", m));
	CHECK(m[0] == doctest::Approx(2.0f));
	CHECK(m[16] == doctest::Approx(-0.5f));
	REQUIRE(stage("opacity(0.25)", m));
	CHECK(m[15] == doctest::Approx(0.25f)); // the alpha row
	REQUIRE(stage("hue-rotate(120deg)", m));
	CHECK(m[0] == doctest::Approx(0.213f + Math::cos(Math::deg_to_rad(120.0f)) * 0.787f - Math::sin(Math::deg_to_rad(120.0f)) * 0.213f));
	CHECK_FALSE(stage("saturate(1)", m)); // neutral
	// Amounts of grayscale, sepia, invert and opacity stop at 1.
	REQUIRE(stage("grayscale(3)", m));
	CHECK(m[0] == doctest::Approx(0.2126f));
}

TEST_CASE("[HtmlUI][Filter] a filter is a layer around the element and what is inside it") {
	HtmlView *view = make_view("<div id=a style='margin:30px;width:100px;height:40px;background:#c33;filter:blur(4px)'><span>inside</span></div><div id=plain>plain</div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.filters.size() == 1);
	CHECK(count_layers(list, true, false) == 1);
	const FilterSpec &spec = list.filters[0];
	CHECK_FALSE(spec.backdrop);
	CHECK(spec.sigma == doctest::Approx(4.0f));
	CHECK(spec.mipmaps); // a blur of this size reads the mip levels
	// The layer covers the border box and the 3 sigma the blur reaches, on whole pixels, and a pixel to spare.
	CHECK(spec.rect.encloses(Rect2(30 - 12, 30 - 12, 100 + 24, 40 + 24)));
	CHECK(spec.rect.size.x < 100 + 24 + 8);
	int push = -1, pop = -1, depth = 0;
	for (int i = 0; i < list.ops.size(); i++) {
		if (list.ops[i].type == PAINT_PUSH_LAYER && list.ops[i].x().filter_index >= 0) {
			push = i;
		}
	}
	REQUIRE(push >= 0);
	for (int i = push; i < list.ops.size(); i++) {
		depth += (list.ops[i].type == PAINT_PUSH_LAYER || list.ops[i].type == PAINT_PUSH_CLIP) ? 1 : 0;
		depth -= (list.ops[i].type == PAINT_POP_LAYER || list.ops[i].type == PAINT_POP_CLIP) ? 1 : 0;
		if (depth == 0) {
			pop = i;
			break;
		}
	}
	REQUIRE(pop > push);
	bool text_inside = false, box_inside = false;
	for (int i = push; i < pop; i++) {
		text_inside = text_inside || list.ops[i].type == PAINT_TEXT;
		box_inside = box_inside || (list.ops[i].type == PAINT_BOX && list.ops[i].color.r > 0.7f);
	}
	CHECK(text_inside);
	CHECK(box_inside);
	CHECK(view->get_painter().get_item_count() > 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] layers cost nothing on a page that uses none") {
	HtmlView *view = make_view("<div style='margin:10px;width:100px;height:40px;background:#c33;filter:blur(0px) brightness(1)'>x</div><div style='opacity:.5;transform:rotate(2deg)'>y</div>");
	const DisplayList &list = view->get_display_list();
	CHECK(list.filters.is_empty()); // a filter that changes nothing is no layer
	CHECK(list.viewports.is_empty());
	CHECK(count_ops(list, PAINT_BACKDROP_FILTER) == 0);
	CHECK(count_layers(list, true, true) == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] a drop-shadow reaches past the box by its offset and blur") {
	HtmlView *view = make_view("<div style='margin:50px;width:60px;height:30px;background:#36c;filter:drop-shadow(10px 20px 4px #000)'></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.filters.size() == 1);
	const FilterSpec &spec = list.filters[0];
	CHECK(spec.shadow_count == 1);
	CHECK(spec.rect.encloses(Rect2(50, 50, 60 + 10 + 12, 30 + 20 + 12)));
	CHECK(spec.rect.position.x <= 50 - 12 + 10 + 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] the area of a filter layer includes what overflows the element") {
	HtmlView *view = make_view("<div id=a style='margin:50px;width:60px;height:30px;filter:blur(1px)'><div style='position:absolute;left:100px;top:0;width:30px;height:30px;background:#000;box-shadow:0 0 10px #000'></div></div>");
	const FilterSpec &spec = view->get_display_list().filters[0];
	CHECK(spec.rect.position.x + spec.rect.size.x >= 50 + 100 + 30 + 10); // the abspos child and its shadow
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] the painter updates a filter's parameters without recording the layer again") {
	HtmlView *view = make_view("<div id=a style='margin:20px;width:100px;height:40px;background:#c33;filter:blur(4px)'>x</div><p>other content</p>", true);
	CHECK(view->get_painter().get_stats().created > 0);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->set_style("filter", "blur(7px) brightness(1.3)");
	view->update_now();
	const CanvasPainter::Stats &stats = view->get_painter().get_stats();
	CHECK_MESSAGE(stats.created == 0, "a layer whose filter changed is not recorded again, got ", stats.created);
	CHECK(view->get_display_list().filters[0].sigma == doctest::Approx(7.0f));
	String error;
	CHECK(view->get_painter().check_integrity(error));
	// And a page that never had a filter paints the same as one that had it removed.
	a->set_style("filter", "none");
	view->update_now();
	CHECK(view->get_display_list().filters.is_empty());
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] backdrop-filter is a pass before the element, in its own transform, in the picture it is in") {
	HtmlView *view = make_view("<div id=a style='margin:20px;width:120px;height:60px;border-radius:12px;background:rgba(255,255,255,.2);backdrop-filter:blur(8px) saturate(1.5)'></div>"
							   "<div style='opacity:.5'><div id=b style='margin:20px;width:120px;height:60px;backdrop-filter:blur(8px)'></div></div>"
							   "<div style='transform:rotate(5deg);transform-origin:0 0'><div id=c style='margin:20px;width:120px;height:60px;backdrop-filter:blur(8px)'></div></div>");
	const DisplayList &list = view->get_display_list();
	// All three have a pass. b is inside an opacity layer, which (as in Chrome) is a backdrop root: it filters what is in that group
	// only, so the group is a picture of its own (a viewport layer) for the pass to read.
	CHECK(count_ops(list, PAINT_BACKDROP_FILTER) == 3);
	CHECK(list.viewports.size() == 1);
	int first = -1;
	for (int i = 0; i < list.ops.size(); i++) {
		if (list.ops[i].type == PAINT_BACKDROP_FILTER) {
			first = i;
			break;
		}
	}
	REQUIRE(first >= 0);
	const PaintOp &op = list.ops[first];
	CHECK(op.shape.rect == Rect2(20, 20, 120, 60));
	CHECK(op.shape.is_rounded());
	REQUIRE(op.x().filter_index >= 0);
	const FilterSpec &spec = list.filters[op.x().filter_index];
	CHECK(spec.backdrop);
	CHECK(spec.sigma == doctest::Approx(8.0f));
	CHECK(spec.post_count == 1);
	CHECK(spec.radii[0] == doctest::Approx(12.0f));
	// The element's own background is painted after the pass, so the pass sees what is behind it.
	bool bg_after = false;
	for (int i = first + 1; i < list.ops.size(); i++) {
		bg_after = bg_after || (list.ops[i].type == PAINT_BOX && list.ops[i].shape.rect == Rect2(20, 20, 120, 60));
	}
	CHECK(bg_after);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] a backdrop-filter with an opacity of its own takes it as its strength, outside the fade") {
	HtmlView *view = make_view("<div id=a style='margin:20px;width:120px;height:60px;opacity:.4;backdrop-filter:blur(8px)'></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(count_ops(list, PAINT_BACKDROP_FILTER) == 1);
	for (const PaintOp &op : list.ops) {
		if (op.type == PAINT_BACKDROP_FILTER) {
			CHECK(list.filters[op.x().filter_index].strength == doctest::Approx(0.4f));
		}
	}
	// The pass comes before the element's opacity layer opens.
	int pass = -1, layer = -1;
	for (int i = 0; i < list.ops.size(); i++) {
		if (list.ops[i].type == PAINT_BACKDROP_FILTER && pass < 0) {
			pass = i;
		}
		if (list.ops[i].type == PAINT_PUSH_LAYER && list.ops[i].x().opacity < 1.0f && layer < 0) {
			layer = i;
		}
	}
	CHECK(pass >= 0);
	CHECK(layer > pass);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] mix-blend-mode puts the element in a viewport layer with its opacity and transform") {
	HtmlView *view = make_view("<div style='position:relative;width:300px;height:200px'><div id=a style='position:absolute;left:30px;top:20px;width:100px;height:50px;background:#f80;mix-blend-mode:multiply;opacity:.5;transform:rotate(10deg)'></div></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.viewports.size() == 1);
	const ViewportSpec &vs = list.viewports[0];
	CHECK(vs.blend == BLEND_MULTIPLY);
	CHECK(vs.opacity == doctest::Approx(0.5f));
	CHECK_FALSE(vs.transform == Transform2D()); // applied where the picture is drawn, not to its content
	CHECK(vs.rect.encloses(Rect2(30, 20, 100, 50)));
	// The content inside is the element as it is: no second layer for the opacity or the transform.
	int layers = 0;
	for (const PaintOp &op : list.ops) {
		layers += op.type == PAINT_PUSH_LAYER ? 1 : 0;
	}
	CHECK(layers == 1);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] isolation and a blending child isolate the stacking context, and the root blends with nothing") {
	// isolation: isolate is a layer by itself.
	HtmlView *a = make_view("<div style='isolation:isolate;width:100px;height:50px;background:#333'></div>");
	CHECK(a->get_display_list().viewports.size() == 1);
	CHECK(a->get_display_list().viewports[0].blend == BLEND_NORMAL);
	memdelete(a);
	// A blending child isolates the nearest stacking context above it (a z-index context here), not the ones above that.
	HtmlView *b = make_view("<div style='position:relative;z-index:1'><div style='position:relative;z-index:2;width:100px;height:50px;background:#333'><div style='width:20px;height:20px;background:#f00;mix-blend-mode:screen'></div></div></div>");
	CHECK(b->get_display_list().viewports.size() == 2); // the inner context, and the blending child
	memdelete(b);
	// Nothing blends, nothing is isolated: a z-index context is no layer.
	HtmlView *c = make_view("<div style='position:relative;z-index:1;width:100px;height:50px;background:#333'></div>");
	CHECK(c->get_display_list().viewports.is_empty());
	memdelete(c);
	// The root element's blend mode has nothing behind it.
	HtmlView *d = make_view("<style>html{mix-blend-mode:multiply}</style><div style='width:100px;height:50px;background:#333'></div>");
	CHECK(d->get_display_list().viewports.is_empty());
	memdelete(d);
}

TEST_CASE("[HtmlUI][Filter] a rounded clip inside a filter layer takes the element into a viewport, where the clips are rounded") {
	// A canvas group cannot hold another, so a filter around a rounded clip draws the element into a viewport and filters its picture.
	HtmlView *view = make_view("<div id=a style='margin:20px;width:100px;height:60px;border-radius:20px;overflow:hidden;background:#c33;filter:drop-shadow(2px 2px 2px #000)'><div style='width:100px;height:20px;border-radius:10px;overflow:hidden;background:#36c'></div></div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.filters.size() == 1);
	REQUIRE(list.viewports.size() == 1);
	CHECK(list.viewports[0].filter == 0);
	CHECK(list.filters[0].clip_rect[2] == 0.0f); // the shader has no clip to round: the real one is in the picture
	int rounded = 0;
	for (const PaintOp &op : list.ops) {
		rounded += (op.type == PAINT_PUSH_CLIP && op.shape.is_rounded()) ? 1 : 0;
	}
	CHECK(rounded == 1); // the element's own: a clip inside another clip's group is a rectangle
	memdelete(view);
	// With nothing inside that needs a group of its own, the filter layer is a group of the page and its shader rounds the element's clip.
	HtmlView *plain = make_view("<div id=a style='margin:20px;width:100px;height:60px;border-radius:20px;overflow:hidden;background:#c33;filter:drop-shadow(2px 2px 2px #000)'><div style='width:100px;height:20px;background:#36c'></div></div>");
	const DisplayList &plain_list = plain->get_display_list();
	REQUIRE(plain_list.filters.size() == 1);
	CHECK(plain_list.viewports.is_empty());
	CHECK(plain_list.filters[0].clip_rect[2] == doctest::Approx(100.0f));
	CHECK(plain_list.filters[0].clip_radii[0] == doctest::Approx(20.0f));
	for (const PaintOp &op : plain_list.ops) {
		if (op.type == PAINT_PUSH_CLIP) {
			CHECK_FALSE(op.shape.is_rounded());
		}
	}
	memdelete(plain);
}

TEST_CASE("[HtmlUI][Filter] layers with the same filter and size share one material, so the engine draws their groups in one batch (task 523)") {
	// A row of icons with one outline: every layer's own draw was a batch of its own because each had a material of its own.
	String icons;
	for (int i = 0; i < 8; i++) {
		icons += vformat("<img id=i%d class=icon style='position:absolute;left:%dpx;top:10px;width:30px;height:30px'>", i, 10 + i * 40);
	}
	HtmlView *view = make_view("<style>.icon{filter:drop-shadow(2px 0 #000) drop-shadow(-2px 0 #000)}</style>" + icons);
	REQUIRE(view->get_display_list().filters.size() >= 1);
	CHECK(view->get_painter().count_filter_materials() == 1);
	// One icon changes its filter: it takes a material of its own and the others keep theirs.
	Ref<HtmlElement> odd = view->get_element_by_id("i3");
	odd->set_style("filter", "drop-shadow(0 2px #f00)");
	view->update_now();
	CHECK(view->get_painter().count_filter_materials() == 2);
	// A size of its own is a uniform of its own too (rect_size).
	Ref<HtmlElement> big = view->get_element_by_id("i5");
	big->set_style("width", "34px");
	view->update_now();
	CHECK(view->get_painter().count_filter_materials() == 3);
	// Back to the common one: the material nothing holds any more is freed.
	odd->set_style("filter", "drop-shadow(2px 0 #000) drop-shadow(-2px 0 #000)");
	big->set_style("width", "30px");
	view->update_now();
	CHECK(view->get_painter().count_filter_materials() == 1);
	view->load_html_string("<body></body>");
	view->update_now();
	CHECK(view->get_painter().count_filter_materials() == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Filter] a lone url() filter is a material layer (fork extension)") {
	HtmlView *view = make_view("<div id=a style='margin:20px;width:100px;height:60px;filter:url(res://does_not_exist.tres)'></div>");
	// The resource does not load, so there is no layer, and the element still paints.
	CHECK(view->get_display_list().filters.is_empty());
	CHECK(view->get_display_list().materials.is_empty());
	CHECK(view->get_painter().get_item_count() >= 1);
	memdelete(view);
}

} // namespace TestHtmlUIFilter
