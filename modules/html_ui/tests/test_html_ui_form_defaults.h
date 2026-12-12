/**************************************************************************/
/*  test_html_ui_form_defaults.h                                          */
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

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_view.h"

// The default look of the form controls (task 248): what the UA sheet and the layout give a control nobody styled, in Chrome 159's numbers.
// The pixels are tests/pixel (form_*), the boxes tests/parity (form_default_*); these are the rules behind them.

namespace TestHtmlUIFormDefaults {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 400));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][FormDefaults] a plain control has the native look: a 1px edge over a transparent 2px border") {
	HtmlView *view = make_view("<input id='t'><button id='b'>Go</button><input id='c' type='checkbox'><select id='s'><option>One</option></select><textarea id='a'></textarea>");
	for (const char *id : { "t", "b", "c", "s", "a" }) {
		Ref<HtmlElement> e = view->get_element_by_id(id);
		CHECK_MESSAGE(e->get_computed_style("-godot-edge-color") != "rgba(0, 0, 0, 0)", id);
	}
	Ref<HtmlElement> t = view->get_element_by_id("t");
	CHECK(t->get_computed_style("-godot-edge-color") == "rgb(118, 118, 118)");
	CHECK(t->get_computed_style("border-top-width") == "2px"); // Chrome's: the theme paints a 1px edge in its place
	CHECK(t->get_computed_style("border-top-style") == "inset");
	CHECK(t->get_computed_style("border-top-color") == "rgba(0, 0, 0, 0)");
	CHECK(t->get_computed_style("appearance") == "auto");
	CHECK(view->get_element_by_id("b")->get_computed_style("border-top-left-radius") == "3px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormDefaults] an author border or background takes the native look from a text field or a button, not from a checkbox") {
	HtmlView *view = make_view(
			"<style>.bare { appearance: none }</style>"
			"<input id='bg' style='background: red'><input id='bd' style='border: 1px solid red'><input id='sh' style='box-shadow: 0 0 3px blue'><input id='pad' style='padding: 8px'>"
			"<button id='br' style='border-radius: 8px'></button><button id='bs' style='box-shadow: 0 0 3px blue'></button>"
			"<input id='cb' type='checkbox' style='background: red; border: 3px solid blue'><input id='none' class='bare'>"
			"<progress id='pr' style='background: red'></progress>");
	const char *CLEAR = "rgba(0, 0, 0, 0)";
	CHECK(view->get_element_by_id("bg")->get_computed_style("-godot-edge-color") == CLEAR);
	CHECK(view->get_element_by_id("bd")->get_computed_style("-godot-edge-color") == CLEAR);
	CHECK(view->get_element_by_id("sh")->get_computed_style("-godot-edge-color") == CLEAR);
	CHECK(view->get_element_by_id("pad")->get_computed_style("-godot-edge-color") != CLEAR); // padding is not a reason
	CHECK(view->get_element_by_id("br")->get_computed_style("-godot-edge-color") == CLEAR); // a button gives up on a radius
	CHECK(view->get_element_by_id("bs")->get_computed_style("-godot-edge-color") != CLEAR); // but not on a shadow
	CHECK(view->get_element_by_id("cb")->get_computed_style("-godot-edge-color") != CLEAR); // a checkbox keeps its theme: only appearance: none ends it
	CHECK(view->get_element_by_id("cb")->get_computed_style("background-color") == "rgb(255, 255, 255)"); // and ignores the author's background
	CHECK(view->get_element_by_id("none")->get_computed_style("-godot-edge-color") == CLEAR);
	// The styled control keeps what Chrome's own sheet gives it.
	CHECK(view->get_element_by_id("bg")->get_computed_style("border-top-style") == "inset");
	CHECK(view->get_element_by_id("br")->get_computed_style("border-top-style") == "outset");
	CHECK(view->get_element_by_id("bg")->get_computed_style("appearance") == "auto"); // reads back as auto
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormDefaults] color-scheme: the system colours, light-dark() and the controls follow it") {
	HtmlView *view = make_view(
			"<div id='l'><input id='li'></div><div id='d' style='color-scheme: dark'><input id='di'><span id='f' style='background: Field'></span><span id='lt' style='background: light-dark(red, blue)'></span>"
			"<div style='color-scheme: light'><span id='back' style='background: Field'></span></div></div>");
	CHECK(view->get_element_by_id("l")->get_computed_style("color-scheme") == "normal");
	CHECK(view->get_element_by_id("d")->get_computed_style("color-scheme") == "dark");
	CHECK(view->get_element_by_id("f")->get_computed_style("background-color") == "rgb(59, 59, 59)");
	CHECK(view->get_element_by_id("lt")->get_computed_style("background-color") == "rgb(0, 0, 255)");
	CHECK(view->get_element_by_id("back")->get_computed_style("background-color") == "rgb(255, 255, 255)");
	CHECK(view->get_element_by_id("li")->get_computed_style("background-color") == "rgb(255, 255, 255)");
	CHECK(view->get_element_by_id("di")->get_computed_style("background-color") == "rgb(59, 59, 59)");
	CHECK(view->get_element_by_id("li")->get_computed_style("-godot-edge-color") == "rgb(118, 118, 118)");
	CHECK(view->get_element_by_id("di")->get_computed_style("-godot-edge-color") == "rgb(133, 133, 133)");
	memdelete(view);
	// On the root, the text turns white, as the initial `color` (CanvasText) does; `light dark` follows the user's preference.
	HtmlView *root = make_view("<html style='color-scheme: dark'><body><p id='p'>x</p></body></html>");
	CHECK(root->get_element_by_id("p")->get_computed_style("color") == "rgb(255, 255, 255)");
	memdelete(root);
	HtmlView *both = make_view("<html style='color-scheme: light dark'><body><span id='s' style='background: Canvas'></span></body></html>");
	CHECK(both->get_element_by_id("s")->get_computed_style("color-scheme") == "light dark");
	memdelete(both);
}

TEST_CASE("[HtmlUI][FormDefaults] round() in calc contexts") {
	HtmlView *view = make_view("<div id='a' style='width: round(up, 10.2px, 1px)'></div><div id='b' style='width: round(7.6px, 5px)'></div><div id='c' style='width: round(down, 19px, 5px)'></div><div id='d' style='width: round(to-zero, -7.5px, 2px)'></div><div id='e' style='width: round(1px, 0px)'></div>");
	CHECK(view->get_element_by_id("a")->get_computed_style("width") == "11px");
	CHECK(view->get_element_by_id("b")->get_computed_style("width") == "10px"); // 7.6 is nearer 10 than 5
	CHECK(view->get_element_by_id("c")->get_computed_style("width") == "15px");
	CHECK(view->get_element_by_id("e")->get_computed_style("width") != "0px"); // a zero step is invalid
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormDefaults] a list box starts with nothing selected, a drop-down with its first option; an empty one still has its rows") {
	HtmlView *view = make_view("<style>select{margin:0}</style><select id='dd'><option value='a'>A</option><option value='b'>B</option></select><select id='lb' size='3'><option value='a'>A</option></select><select id='m' multiple><option value='a'>A</option></select><select id='e' size='4'></select>");
	CHECK(view->get_element_by_id("dd")->get_value() == "a");
	CHECK(view->get_element_by_id("lb")->get_value() == "");
	CHECK(view->get_element_by_id("m")->get_value() == "");
	view->update_now();
	// 13.3333px: a row is 16 px of option and the pixel under it, and the box has its 2 px of border.
	CHECK(view->get_element_by_id("e")->get_bounding_rect().size.y == doctest::Approx(4 * 17.0f + 2.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormDefaults] button inputs: value=\"\" is an empty label, an image button is its alt text and a 16px icon") {
	HtmlView *view = make_view("<input id='s' type='submit'><input id='e' type='submit' value=''><input id='i' type='image' alt='Img'><input id='n' type='image'><input id='w' type='image' alt='x' width='50' height='30'>");
	const float with_label = view->get_element_by_id("s")->get_bounding_rect().size.x;
	const float without = view->get_element_by_id("e")->get_bounding_rect().size.x;
	CHECK(without == 16.0f); // border 4 and padding 12
	CHECK(with_label > without + 20.0f);
	const Rect2 img = view->get_element_by_id("i")->get_bounding_rect();
	CHECK(img.size.y == 16.0f);
	CHECK(img.size.x > 16.0f + 15.0f);
	CHECK(view->get_element_by_id("n")->get_bounding_rect().size.x > img.size.x); // "Submit" is the alt text that is not there
	CHECK(view->get_element_by_id("w")->get_bounding_rect().size == Size2(50, 30));
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormDefaults] a text field is as wide as Blink makes it: size characters of the font's average width, plus its widest glyph box") {
	// The embedded default font has OS/2 and head tables the width is read from; whatever its numbers, the width grows with `size` by one
	// average character per step and a field of size 1 is the widest glyph box alone.
	HtmlView *view = make_view("<style>input{display:block;margin:0;border:0;padding:0}</style><input id='a' size='1'><input id='b' size='2'><input id='c' size='20'><input id='d' size='21'>");
	const float a = view->get_element_by_id("a")->get_bounding_rect().size.x;
	const float b = view->get_element_by_id("b")->get_bounding_rect().size.x;
	const float c = view->get_element_by_id("c")->get_bounding_rect().size.x;
	const float d = view->get_element_by_id("d")->get_bounding_rect().size.x;
	CHECK(a > 0.0f);
	CHECK(b > a);
	CHECK(d - c == doctest::Approx(b - a).epsilon(0.1));
	CHECK(c > b);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FormDefaults] every focus ring of a themed control sits inside it, a checkbox's outside, and select takes the ring on any focus") {
	HtmlView *view = make_view("<input id='t'><input id='c' type='checkbox'><select id='s'><option>One</option></select><button id='b'>Go</button><div id='d' tabindex='0'>x</div>");
	view->get_element_by_id("t")->focus();
	view->update_now();
	CHECK(view->get_element_by_id("t")->matches(":focus-visible"));
	CHECK(view->get_element_by_id("t")->get_computed_style("outline-offset") == "-2px");
	view->get_element_by_id("s")->focus();
	CHECK(view->get_element_by_id("s")->matches(":focus-visible"));
	view->get_element_by_id("b")->focus();
	CHECK_FALSE(view->get_element_by_id("b")->matches(":focus-visible")); // a script focusing a button draws no ring until a key was used
	view->get_element_by_id("c")->focus();
	view->navigate_tab(false);
	view->navigate_tab(true);
	CHECK(view->get_element_by_id("c")->matches(":focus-visible"));
	CHECK(view->get_element_by_id("c")->get_computed_style("outline-offset") == "1px");
	CHECK(view->get_element_by_id("c")->get_computed_style("outline-width") == "2px");
	memdelete(view);
}

} // namespace TestHtmlUIFormDefaults
