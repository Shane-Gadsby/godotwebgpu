/**************************************************************************/
/*  test_html_ui_calc_size.h                                              */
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

#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_ui_tester.h"
#include "modules/html_ui/view/html_view.h"

// interpolate-size and calc-size() (CSS Values 5, sections 10.1 and 10.3; task 639): a size and a size keyword mix when the element allows
// it, and calc-size() works a size out of the size a keyword gives. The numbers are the ones Chrome 159 gives for the same page (the
// parity fixture anim_interpolate_size has the rest).

namespace TestHtmlUICalcSize {

using namespace HtmlUI;

static Ref<HtmlUITester> make(const String &p_html) {
	Ref<HtmlUITester> t = HtmlUITester::from_html(p_html, Vector2(800, 600));
	t->set_print_failures(false);
	return t;
}

static float height_of(const Ref<HtmlUITester> &p_t, const String &p_selector) {
	return p_t->query(p_selector)->get_bounding_rect().size.y;
}

static float width_of(const Ref<HtmlUITester> &p_t, const String &p_selector) {
	return p_t->query(p_selector)->get_bounding_rect().size.x;
}

static const char *PAGE_HEAD = "<style>body{margin:0} .box{overflow:hidden} .inner{height:100px;width:120px}";

TEST_CASE("[HtmlUI][CalcSize] calc-size() parses where a size keyword does, and serialises") {
	using TestHtmlUIStyle::value_of;
	CHECK(value_of("height", "calc-size(auto, size)") == "calc-size(auto, size)");
	CHECK(value_of("height", "calc-size(auto, size + 40px)") == "calc-size(auto, size + 40px)");
	CHECK(value_of("height", "calc-size(auto, size * 2)") == "calc-size(auto, size * 2)");
	CHECK(value_of("height", "calc-size(auto, size / 2 + 5px)") == "calc-size(auto, size * 0.5 + 5px)");
	CHECK(value_of("height", "calc-size(auto, size - 10px)") == "calc-size(auto, size + -10px)");
	CHECK(value_of("width", "calc-size(max-content, size + 20px)") == "calc-size(max-content, size + 20px)");
	CHECK(value_of("min-width", "calc-size(min-content, size)") == "calc-size(min-content, size)");
	CHECK(value_of("flex-basis", "calc-size(auto, size)") == "calc-size(auto, size)");
	// A length or `any` as the basis is a plain length.
	CHECK(value_of("height", "calc-size(30px, size * 2)") == "60px");
	CHECK(value_of("height", "calc-size(any, 33px)") == "33px");
	CHECK(value_of("height", "calc-size(10%, size + 5px)") == "calc(10% + 5px)");
	// A calc-size() as the basis: the sums nest.
	CHECK(value_of("height", "calc-size(calc-size(auto, size * 2), size * 2)") == "calc-size(auto, (size * 2) * 2)");
	// Where it is not allowed, or written wrong.
	CHECK(value_of("height", "calc-size(auto)") == "<invalid>");
	CHECK(value_of("height", "calc-size(auto, 10px, 5px)") == "<invalid>");
	CHECK(value_of("height", "calc-size(10, size)") == "<invalid>");
	CHECK(value_of("height", "calc(size)") == "<invalid>");
	CHECK(value_of("height", "calc(calc-size(auto, size) + 10px)") == "<invalid>");
	CHECK(value_of("height", "calc-size(auto, size * size)") == "<invalid>");
	CHECK(value_of("margin-top", "calc-size(auto, size)") == "<invalid>");
	CHECK(value_of("width", "calc-size(none, size)") == "<invalid>");
	CHECK(value_of("interpolate-size", "allow-keywords") == "allow-keywords");
	CHECK(value_of("interpolate-size", "numeric-only") == "numeric-only");
	CHECK(value_of("interpolate-size", "auto") == "<invalid>");
}

TEST_CASE("[HtmlUI][CalcSize] interpolate-size is inherited and numeric-only at first") {
	Ref<HtmlUITester> t = make("<style>#a{interpolate-size:allow-keywords}</style><div id='a'><p id='b'></p></div><p id='c'></p>");
	CHECK(t->query("#a")->get_computed_style("interpolate-size") == "allow-keywords");
	CHECK(t->query("#b")->get_computed_style("interpolate-size") == "allow-keywords");
	CHECK(t->query("#c")->get_computed_style("interpolate-size") == "numeric-only");
}

TEST_CASE("[HtmlUI][CalcSize] calc-size() on a keyword works the size out of what the keyword gave") {
	Ref<HtmlUITester> t = make(String(PAGE_HEAD) +
			" #h1{height:calc-size(auto, size * 2)} #h2{height:calc-size(30px, size * 2)} #h3{height:calc-size(any, 33px)}"
			" #cb{height:300px;width:200px} #h4{height:calc-size(auto, 50%)} #h5{height:calc-size(calc-size(auto, size * 2), size * 2)}"
			" #h6{height:calc-size(auto, size / 2 + 5px)} #h7{height:calc-size(auto, size + 10px);padding:5px;box-sizing:border-box}"
			" #h8{height:calc-size(auto, size)} #w1{width:calc-size(auto, size / 2)} #w2{width:calc-size(max-content, size + 20px);float:left}"
			" #w3{width:calc-size(min-content, size + 20px);float:left;clear:left} #h9{height:calc-size(auto, size + 10px);padding:5px}</style>"
			"<div id='h1'><div class='inner'></div></div><div id='h2'><div class='inner'></div></div><div id='h3'><div class='inner'></div></div>"
			"<div id='cb'><div id='h4'><div class='inner'></div></div></div><div id='h5'><div class='inner'></div></div>"
			"<div id='h6'><div class='inner'></div></div><div id='h7'><div class='inner'></div></div>"
			"<div id='h8'><div class='inner' style='height:70px'></div></div><div style='width:200px'><div id='w1'><div class='inner' style='width:60px'></div></div></div>"
			"<div id='h9'><div class='inner'></div></div>"
			"<div id='w2'><div class='inner'></div></div><div id='w3'><div class='inner'></div></div>");
	CHECK(height_of(t, "#h1") == doctest::Approx(200));
	CHECK(height_of(t, "#h2") == doctest::Approx(60));
	CHECK(height_of(t, "#h3") == doctest::Approx(33));
	CHECK(height_of(t, "#h4") == doctest::Approx(150)); // a percentage is of the containing block
	CHECK(height_of(t, "#h5") == doctest::Approx(400));
	CHECK(height_of(t, "#h6") == doctest::Approx(55));
	CHECK(height_of(t, "#h7") == doctest::Approx(120)); // `size` is the border box with box-sizing: border-box
	CHECK(height_of(t, "#h8") == doctest::Approx(70));
	CHECK(height_of(t, "#h9") == doctest::Approx(120)); // and the content box without it, so the padding comes on top (100 + 10 + 2 * 5)
	CHECK(width_of(t, "#w1") == doctest::Approx(100)); // half of the stretched width
	CHECK(width_of(t, "#w2") == doctest::Approx(140));
	CHECK(width_of(t, "#w3") == doctest::Approx(140));
}

TEST_CASE("[HtmlUI][CalcSize] a transition to and from auto runs when the element allows keywords, and not when it does not") {
	const String page = String(PAGE_HEAD) + " .t{height:0;transition:height 1s linear} .t.open{height:auto} .k{interpolate-size:allow-keywords}</style>"
											"<div id='a' class='box t k'><div class='inner'></div></div><div id='b' class='box t'><div class='inner'></div></div>";
	Ref<HtmlUITester> t = make(page);
	t->settle();
	t->query("#a")->add_class("open");
	t->query("#b")->add_class("open");
	t->advance(0.25);
	CHECK(height_of(t, "#a") == doctest::Approx(25).epsilon(0.1));
	CHECK(height_of(t, "#b") == doctest::Approx(0)); // numeric-only: auto cannot be mixed, the value stays until 50%
	t->advance(0.25);
	CHECK(height_of(t, "#a") == doctest::Approx(50).epsilon(0.1));
	t->settle();
	CHECK(height_of(t, "#a") == doctest::Approx(100));
	CHECK(height_of(t, "#b") == doctest::Approx(100));
	// And back: from auto to 0.
	t->query("#a")->remove_class("open");
	t->advance(0.5);
	CHECK(height_of(t, "#a") == doctest::Approx(50).epsilon(0.1));
	t->settle();
	CHECK(height_of(t, "#a") == doctest::Approx(0));
}

TEST_CASE("[HtmlUI][CalcSize] keyframes mix auto, min-content, max-content, a length and a calc-size()") {
	const String page = String(PAGE_HEAD) +
			" @keyframes h{from{height:0}to{height:auto}} @keyframes hc{from{height:0}to{height:calc-size(auto, size + 40px)}}"
			" @keyframes w{from{width:0}to{width:max-content}} @keyframes wm{from{width:10px}to{width:min-content}}"
			" .k{interpolate-size:allow-keywords} .box{margin-bottom:4px} .box>.inner{height:100px}"
			" #a{animation:h 1s linear -0.5s paused both} #b{animation:hc 1s linear -0.5s paused both}"
			" #c{animation:w 1s linear -0.5s paused both;height:10px} #d{animation:wm 1s linear -0.5s paused both;height:10px}"
			" #e{animation:h 1s linear -0.3s paused both}</style>"
			"<div id='a' class='box k'><div class='inner'></div></div><div id='b' class='box k'><div class='inner'></div></div>"
			"<div id='c' class='box k'><div class='inner'></div></div><div id='d' class='box k'><div class='inner'></div></div>"
			"<div id='e' class='box'><div class='inner'></div></div><div id='f' class='box k'><div class='inner'></div></div>";
	Ref<HtmlUITester> t = make(page);
	t->step();
	CHECK(height_of(t, "#a") == doctest::Approx(50));
	CHECK(height_of(t, "#b") == doctest::Approx(70));
	CHECK(width_of(t, "#c") == doctest::Approx(60));
	CHECK(width_of(t, "#d") == doctest::Approx(65));
	CHECK(height_of(t, "#e") == doctest::Approx(0)); // numeric-only: the first value until the half
}

TEST_CASE("[HtmlUI][CalcSize] a flex column container grows with an item that animates its height") {
	const String page = String(PAGE_HEAD) +
			" @keyframes h{from{height:0}to{height:auto}} #fl{display:flex;flex-direction:column;width:200px;interpolate-size:allow-keywords}"
			" #fl>.item{overflow:hidden;animation:h 1s linear -0.5s paused both} #i2{animation-delay:-0.25s!important}</style>"
			"<div id='fl'><div class='item' id='i1'><div class='inner'></div></div><div class='item' id='i2'><div class='inner' style='height:40px'></div></div></div>";
	Ref<HtmlUITester> t = make(page);
	t->step();
	CHECK(height_of(t, "#i1") == doctest::Approx(50));
	CHECK(height_of(t, "#i2") == doctest::Approx(10));
	CHECK(height_of(t, "#fl") == doctest::Approx(60));
}

} // namespace TestHtmlUICalcSize
