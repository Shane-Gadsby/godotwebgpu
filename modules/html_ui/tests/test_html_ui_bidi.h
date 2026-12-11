/**************************************************************************/
/*  html_binding.h                                                        */
/*  test_html_ui_bidi.h                                                    */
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

#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// unicode-bidi (normal, embed, isolate, bidi-override, isolate-override, plaintext), the isolation of a nested dir or <bdi> in
// one paragraph, and the logical properties that resolve against direction.

namespace TestHtmlUIBidi {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String style_of(HtmlView *p_view, const String &p_id, const String &p_prop) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_computed_style(p_prop);
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_bounding_rect();
}

// Hebrew letters for the tests: U+05D0.. as an escape-free String.
static String hebrew(int p_count) {
	String s;
	for (int i = 0; i < p_count; i++) {
		s += String::chr(0x5D0 + i);
	}
	return s;
}

TEST_CASE("[HtmlUI][Bidi] unicode-bidi: the property, and the user agent's isolation of dir, bdi and bdo") {
	HtmlView *view = make_view(
			"<p id='p'>x <span id='plain'>a</span><span id='dir' dir='rtl'>a</span><span id='auto' dir='auto'>a</span><bdi id='bdi'>a</bdi><bdo id='bdo' dir='rtl'>a</bdo>"
			"<span id='set' style='unicode-bidi:embed'>a</span><span id='bad' style='unicode-bidi:sideways'>a</span></p>");
	CHECK(style_of(view, "p", "unicode-bidi") == "normal");
	CHECK(style_of(view, "plain", "unicode-bidi") == "normal");
	CHECK(style_of(view, "dir", "unicode-bidi") == "isolate");
	CHECK(style_of(view, "auto", "unicode-bidi") == "isolate");
	CHECK(style_of(view, "bdi", "unicode-bidi") == "isolate");
	CHECK(style_of(view, "bdo", "unicode-bidi") == "isolate-override");
	CHECK(style_of(view, "set", "unicode-bidi") == "embed");
	CHECK(style_of(view, "bad", "unicode-bidi") == "normal");
	for (const char *v : { "normal", "embed", "isolate", "bidi-override", "isolate-override", "plaintext" }) {
		view->get_element_by_id("plain")->set_attribute("style", String("unicode-bidi:") + v);
		view->update_now();
		CHECK(style_of(view, "plain", "unicode-bidi") == String(v));
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Bidi] a nested dir isolates its text from the paragraph, unicode-bidi: normal does not") {
	// "1" follows right-to-left text. Isolated, it is a number of the left-to-right paragraph and stays to the right of the
	// Hebrew; in the same embedding level (normal), it is part of the right-to-left run and goes to its left.
	const String he = hebrew(3);
	HtmlView *view = make_view(
			"<style>p{width:400px;margin:0;font-family:sans-serif}</style>"
			"<p><span id='r1' dir='rtl'>" +
			he + "</span><span id='n1'>1</span></p>"
				 "<p><span id='r2' dir='rtl' style='unicode-bidi:normal'>" +
			he + "</span><span id='n2'>1</span></p>"
				 "<p><bdi id='r3'>" +
			he + "</bdi><span id='n3'>1</span></p>");
	CHECK(rect_of(view, "n1").position.x >= rect_of(view, "r1").get_end().x - 0.5);
	CHECK(rect_of(view, "n2").position.x < rect_of(view, "r2").position.x + 0.5);
	CHECK(rect_of(view, "n3").position.x >= rect_of(view, "r3").get_end().x - 0.5);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Bidi] nested dir and bdi in a right-to-left paragraph keep their own order") {
	const String he = hebrew(3);
	HtmlView *view = make_view(
			"<style>p{width:400px;margin:0}</style>"
			"<p dir='rtl'>" +
			he + " <span id='a' dir='ltr'>abc def</span> <span id='b'>" + he + "</span></p>"
																			   "<p dir='rtl'>" +
			he + " <bdi id='c'>abc def</bdi> <span id='d'>" + he + "</span></p>");
	// Logical order is Hebrew, a, Hebrew: right to left across the line.
	CHECK(rect_of(view, "a").position.x > rect_of(view, "b").get_end().x - 0.5);
	CHECK(rect_of(view, "a").get_end().x < 400.0f);
	CHECK(rect_of(view, "c").position.x > rect_of(view, "d").get_end().x - 0.5);
	// The words of the left-to-right span read left to right: one fragment, glyphs in logical order.
	const LayoutTree &t = view->get_layout_tree();
	const NodeId text = view->get_dom().get(view->get_element_by_id("a")->get_node()).first_child;
	const Box &box = t.boxes[t.node_to_box[text]];
	REQUIRE(box.text_fragments.size() == 1);
	const Glyph *g = TS->shaped_text_get_glyphs(box.text_fragments[0].shaped);
	CHECK(g[0].start < g[1].start);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Bidi] bidi-override reverses the order of the letters, embed does not") {
	HtmlView *view = make_view(
			"<style>span{direction:rtl}</style><p>"
			"<span id='o' style='unicode-bidi:bidi-override'>abc def</span> <span id='e' style='unicode-bidi:embed'>abc def</span> "
			"<span id='i' style='unicode-bidi:isolate-override'>abc def</span></p>");
	const LayoutTree &t = view->get_layout_tree();
	auto reversed = [&](const String &p_id) {
		const NodeId text = view->get_dom().get(view->get_element_by_id(p_id)->get_node()).first_child;
		const Box &box = t.boxes[t.node_to_box[text]];
		REQUIRE(box.text_fragments.size() >= 1);
		const Glyph *g = TS->shaped_text_get_glyphs(box.text_fragments[0].shaped);
		const int n = TS->shaped_text_get_glyph_count(box.text_fragments[0].shaped);
		REQUIRE(n > 2);
		return g[0].start > g[n - 1].start;
	};
	// Latin letters in a right-to-left embedding keep their own direction; an override gives every letter the direction of the box.
	CHECK(reversed("o"));
	CHECK_FALSE(reversed("e"));
	CHECK(reversed("i"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Bidi] unicode-bidi: plaintext takes the paragraph's direction from its text") {
	const String he = hebrew(3);
	HtmlView *view = make_view(
			"<style>body{margin:0}p{width:400px;margin:0;font-family:sans-serif}</style>"
			"<p id='a' style='unicode-bidi:plaintext'><span id='as'>" +
			he + " abc</span></p>"
				 "<p id='b' style='unicode-bidi:plaintext'><span id='bs'>abc " +
			he + "</span></p>"
				 "<p id='c'><span id='cs'>" +
			he + " abc</span></p>");
	CHECK(rect_of(view, "as").get_end().x > 399.0f); // first strong character is Hebrew: start is the right edge
	CHECK(rect_of(view, "bs").position.x < 1.0f);
	CHECK(rect_of(view, "cs").position.x < 1.0f); // without it the paragraph follows `direction`
	memdelete(view);
}

TEST_CASE("[HtmlUI][Bidi] an inline box's padding follows its content: left padding stays on the left") {
	const String he = hebrew(3);
	HtmlView *view = make_view(
			"<style>body{margin:0}p{width:400px;margin:0}span{padding:0 10px 0 2px}</style>"
			"<p><span id='s' dir='rtl'>" +
			he + "</span></p>");
	const Rect2 r = rect_of(view, "s");
	CHECK(r.position.x == doctest::Approx(0.0f).epsilon(0.5));
	const NodeId text = view->get_dom().get(view->get_element_by_id("s")->get_node()).first_child;
	const LayoutTree &t = view->get_layout_tree();
	const Box &box = t.boxes[t.node_to_box[text]];
	REQUIRE(box.text_fragments.size() == 1);
	// Content starts after the physical left padding, ends before the right.
	CHECK(box.text_fragments[0].rect.position.x == doctest::Approx(2.0f).epsilon(0.5));
	CHECK(r.get_end().x == doctest::Approx(box.text_fragments[0].rect.get_end().x + 10.0f).epsilon(0.5));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Logical] inline-start and inline-end properties resolve against the element's direction") {
	HtmlView *view = make_view(
			"<style>.k{margin-inline-start:11px;margin-inline-end:3px;padding-inline:5px 7px;border-inline-start:2px solid;border-start-end-radius:9px}</style>"
			"<div id='l'><div class='k' id='lk'></div></div><div id='r' dir='rtl'><div class='k' id='rk'></div></div>"
			"<div id='own' class='k' style='direction:rtl'></div>");
	CHECK(style_of(view, "lk", "margin-left") == "11px");
	CHECK(style_of(view, "lk", "margin-right") == "3px");
	CHECK(style_of(view, "rk", "margin-left") == "3px");
	CHECK(style_of(view, "rk", "margin-right") == "11px");
	CHECK(style_of(view, "lk", "padding-left") == "5px");
	CHECK(style_of(view, "rk", "padding-right") == "5px");
	CHECK(style_of(view, "rk", "padding-left") == "7px");
	CHECK(style_of(view, "lk", "border-left-width") == "2px");
	CHECK(style_of(view, "rk", "border-right-width") == "2px");
	CHECK(style_of(view, "rk", "border-left-width") == "0px");
	CHECK(style_of(view, "lk", "border-top-right-radius") == "9px");
	CHECK(style_of(view, "rk", "border-top-left-radius") == "9px");
	CHECK(style_of(view, "own", "margin-right") == "11px"); // the element's own direction, declared in the same rule set
	// The logical name reads as the side it is on.
	CHECK(style_of(view, "rk", "margin-inline-start") == "11px");
	CHECK(style_of(view, "lk", "margin-inline-end") == "3px");
	// A change of direction (an attribute on an ancestor) moves them.
	view->get_element_by_id("l")->set_attribute("dir", "rtl");
	view->update_now();
	CHECK(style_of(view, "lk", "margin-right") == "11px");
	CHECK(style_of(view, "lk", "margin-left") == "3px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Logical] a logical and a physical declaration for one side: the later in the cascade wins") {
	HtmlView *view = make_view(
			"<style>#a{margin-left:5px;margin-inline-start:25px} #b{margin-inline-start:25px;margin-left:5px}"
			"#c{margin-inline-start:25px} #c{margin-left:5px !important}"
			"#d{margin-inline:4px;margin-left:9px}</style>"
			"<div dir='rtl'><div id='a'></div><div id='b'></div><div id='c'></div><div id='d'></div></div>"
			"<div><div id='e' style='margin-inline-start:25px;margin-left:5px'></div><div id='f' style='margin-left:5px;margin-inline-start:25px'></div></div>");
	CHECK(style_of(view, "a", "margin-left") == "5px"); // rtl: inline-start is the right side, the left is its own
	CHECK(style_of(view, "a", "margin-right") == "25px");
	CHECK(style_of(view, "b", "margin-right") == "25px");
	CHECK(style_of(view, "b", "margin-left") == "5px");
	CHECK(style_of(view, "c", "margin-left") == "5px");
	CHECK(style_of(view, "c", "margin-right") == "25px");
	CHECK(style_of(view, "d", "margin-left") == "9px");
	CHECK(style_of(view, "d", "margin-right") == "4px");
	CHECK(style_of(view, "e", "margin-left") == "5px"); // ltr: both name the left; the later declaration wins
	CHECK(style_of(view, "f", "margin-left") == "25px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Logical] float and clear: inline-start, text-align: match-parent") {
	HtmlView *view = make_view(
			"<div id='l'><div id='a' style='float:inline-start'></div><div id='b' style='float:inline-end'></div></div>"
			"<div id='r' dir='rtl' style='text-align:end'><div id='c' style='float:inline-start'></div><div id='d' style='float:inline-end;clear:inline-start'></div>"
			"<p id='e' style='text-align:match-parent'>x</p><p id='f' style='text-align:start'>x</p></div>");
	CHECK(style_of(view, "a", "float") == "left");
	CHECK(style_of(view, "b", "float") == "right");
	CHECK(style_of(view, "c", "float") == "right");
	CHECK(style_of(view, "d", "float") == "left");
	CHECK(style_of(view, "d", "clear") == "right");
	CHECK(style_of(view, "e", "text-align") == "left"); // the parent's end, in its rtl, is the left
	CHECK(style_of(view, "f", "text-align") == "start");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Logical] logical properties lay out as the physical ones do, in both directions") {
	HtmlView *view = make_view(
			"<style>body{margin:0}.w{width:300px;height:60px;position:relative}.k{width:50px;height:10px}</style>"
			"<div class='w' id='l'><div class='k' id='lk' style='margin-inline-start:20px'></div></div>"
			"<div class='w' id='r' dir='rtl'><div class='k' id='rk' style='margin-inline-start:20px'></div></div>"
			"<div class='w' id='p' dir='rtl'><div class='k' id='pk' style='position:absolute;inset-inline-start:7px;top:0'></div></div>"
			"<div class='w' id='f' dir='rtl'><div class='k' id='fk' style='float:inline-start'></div></div>");
	CHECK(rect_of(view, "lk").position.x == doctest::Approx(20.0f));
	CHECK(rect_of(view, "rk").get_end().x == doctest::Approx(280.0f));
	CHECK(rect_of(view, "pk").get_end().x == doctest::Approx(293.0f));
	CHECK(rect_of(view, "fk").get_end().x == doctest::Approx(300.0f));
	memdelete(view);
}

} // namespace TestHtmlUIBidi
