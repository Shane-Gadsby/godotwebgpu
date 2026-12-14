/**************************************************************************/
/*  test_html_ui_dir.h                                                    */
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

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The `dir` attribute maps to `direction` as the HTML Rendering section's `[dir]:dir(ltr)` / `[dir]:dir(rtl)` rules do,
// including `dir=auto` (the first strong character of the text), and `:dir()` follows the same resolution.

namespace TestHtmlUIDir {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String direction_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_computed_style("direction");
}

TEST_CASE("[HtmlUI][Dir] the dir attribute sets direction, inherits, and an author rule beats it") {
	HtmlView *view = make_view(
			"<div id='plain'></div>"
			"<div id='r' dir='rtl'><p id='rk'>kid</p><p id='rl' dir='ltr'><span id='rls'>x</span></p><p id='bad' dir='sideways'>y</p></div>"
			"<div id='caps' dir='RTL'></div>"
			"<div id='author' dir='rtl' style='direction:ltr'></div>");
	CHECK(direction_of(view, "plain") == "ltr");
	CHECK(direction_of(view, "r") == "rtl");
	CHECK(direction_of(view, "rk") == "rtl");
	CHECK(direction_of(view, "rl") == "ltr");
	CHECK(direction_of(view, "rls") == "ltr");
	CHECK(direction_of(view, "bad") == "rtl"); // an invalid value is no value: it inherits
	CHECK(direction_of(view, "caps") == "rtl"); // enumerated attribute values are ASCII case-insensitive
	CHECK(direction_of(view, "author") == "ltr");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Dir] dir=auto takes the first strong character of the element's text") {
	// U+05E9 U+05DC U+05D5 U+05DD (Hebrew), U+0627 (Arabic alef).
	HtmlView *view = make_view(
			String("<div id='he' dir='auto'>") + String::utf8("שלום") + "</div>" + "<div id='en' dir='auto'>hello</div>" + "<div id='num' dir='auto'>12 <b>" + String::utf8("ا") + "</b></div>" // neutral digits skipped, then an Arabic letter in a child
			+ "<div id='none' dir='auto'>123 !</div>" + "<div id='skip' dir='auto'><span dir='ltr'>" + String::utf8("ש") + "</span>abc</div>" // text under a dir child is not read
			+ "<div id='nested' dir='rtl'><div id='inner' dir='auto'>abc</div></div>" + "<div id='outerauto' dir='auto'><i id='cur'>x</i>" + String::utf8("ש") + "</div>" + "<bdi id='bdi'>" + String::utf8("של") + "</bdi>");
	CHECK(direction_of(view, "he") == "rtl");
	CHECK(direction_of(view, "en") == "ltr");
	CHECK(direction_of(view, "num") == "rtl");
	CHECK(direction_of(view, "none") == "ltr");
	CHECK(direction_of(view, "skip") == "ltr");
	CHECK(direction_of(view, "inner") == "ltr");
	CHECK(direction_of(view, "outerauto") == "ltr");
	CHECK(direction_of(view, "cur") == "ltr");
	CHECK(direction_of(view, "bdi") == "rtl"); // <bdi> is dir=auto unless it says otherwise
	memdelete(view);
}

TEST_CASE("[HtmlUI][Dir] :dir() follows the same resolution, and a change of the attribute or the text restyles") {
	HtmlView *view = make_view(
			"<style>p:dir(rtl) { color: rgb(1, 2, 3) } p:dir(ltr) { color: rgb(4, 5, 6) }</style>"
			"<div id='a' dir='auto'><p id='p1'>abc</p></div><div id='b' dir='rtl'><p id='p2'>abc</p></div><p id='p3'>abc</p>");
	CHECK(view->get_element_by_id("p1")->get_computed_style("color") == "rgb(4, 5, 6)");
	CHECK(view->get_element_by_id("p2")->get_computed_style("color") == "rgb(1, 2, 3)");
	CHECK(view->get_element_by_id("p3")->get_computed_style("color") == "rgb(4, 5, 6)");
	view->get_element_by_id("b")->set_attribute("dir", "ltr");
	CHECK(direction_of(view, "b") == "ltr");
	CHECK(view->get_element_by_id("p2")->get_computed_style("color") == "rgb(4, 5, 6)");
	view->get_element_by_id("a")->set_text_content(String::utf8("של"));
	CHECK(direction_of(view, "a") == "rtl");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Dir] dir=rtl lays out as direction: rtl does") {
	HtmlView *view = make_view(
			"<style>body{margin:0} .w{width:300px} .k{width:100px;height:10px}</style>"
			"<div class='w' dir='rtl'><div class='k' id='a'></div></div>"
			"<div class='w' style='direction:rtl'><div class='k' id='b'></div></div>");
	const LayoutTree &t = view->get_layout_tree();
	const Rect2 a = t.boxes[t.node_to_box[view->get_element_by_id("a")->get_node()]].border_rect;
	const Rect2 b = t.boxes[t.node_to_box[view->get_element_by_id("b")->get_node()]].border_rect;
	CHECK(a.position.x == doctest::Approx(200.0f));
	CHECK(b.position.x == doctest::Approx(200.0f));
	memdelete(view);
}

} // namespace TestHtmlUIDir
