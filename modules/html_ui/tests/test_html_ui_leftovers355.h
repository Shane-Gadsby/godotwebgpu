/**************************************************************************/
/*  test_html_ui_leftovers355.h                                           */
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

#include "modules/html_ui/tests/test_html_ui_formparts.h"

// The leftovers of the select and form controls work (board task 355): the width of a text field and the line height at fractional
// sizes, a customizable select that wraps its label, a flex container that scrolls keeping its baseline, and the rules Chrome drops after
// a ::-webkit-* part.

namespace TestHtmlUILeftovers355 {

using namespace HtmlUI;
using namespace TestHtmlUIFormParts;

static const char *FONT_STYLE = "@font-face{font-family:Parity;src:url(res://modules/html_ui/tests/pixel/fonts/Inter_Regular.woff2)}html{font-family:Parity;line-height:normal}input,button,select{font-family:Parity}";

TEST_CASE("[HtmlUI][Leftovers355][Form] a text field is as wide as Chrome 159 makes it at fractional sizes (the average character width is not quantised)") {
	// Chrome 159, Inter, padding 0 2px, border 1px: parity fixture form_input_width_sweep.
	const struct {
		float size;
		float width;
	} cases[] = { { 12.5f, 201 }, { 13, 208 }, { 19, 301 }, { 19.5f, 309 }, { 16, 254 } };
	for (const auto &c : cases) {
		HtmlView *view = make_view(String("<style>") + FONT_STYLE + "body{margin:0}input{margin:0;border:1px solid #000;padding:0 2px;font-size:" + rtos(c.size) + "px}</style><input id='i' type='text'>", Size2(800, 300));
		CHECK_MESSAGE(rect_of(view, el(view, "i")->get_node()).size.x == c.width, rtos(c.size));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Leftovers355][Text] line-height: normal reads the font's own ascent and descent, not the text server's whole units at 1000 px") {
	// Inter at 14.5px: ascent 14.05 and descent 3.4976 round to 14 and 3, a line of 17px (the text server's descent of 242 units gives 3.509, 4).
	HtmlView *view = make_view(String("<style>") + FONT_STYLE + "body{margin:0}div{font-size:14.5px}</style><div id='d'>Hx</div>", Size2(800, 300));
	CHECK(rect_of(view, el(view, "d")->get_node()).size.y == 17.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers355][Select] a customizable select wraps its label in a narrow box and a taller one keeps the text at the top") {
	HtmlView *view = make_view(String("<style>") + FONT_STYLE + "body{margin:0}select{font:inherit;appearance:base-select;width:100px;line-height:20px;font-size:16px}select::picker(select){appearance:base-select}"
																"div{height:140px}</style>"
																"<div><select id='a'><option>A long label that needs several lines</option></select></div>"
																"<div id='d2' style='height:auto'><span id='x'>x</span><select id='b' style='height:40px'><option>A long label that needs several lines</option></select></div>",
			Size2(800, 400));
	CHECK(rect_of(view, el(view, "a")->get_node()).size.y == 130.0f); // six lines of 20px, the padding and the border
	// The first baseline of the select is its first line's, so a select with overflowing text sits at the top of its line (centred text put the
	// select 40px down, and the line 40px taller).
	CHECK(rect_of(view, el(view, "b")->get_node()).position.y == rect_of(view, el(view, "d2")->get_node()).position.y);
	CHECK(rect_of(view, el(view, "d2")->get_node()).size.y == 40.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers355][Selectors] Chrome drops a rule with anything but a user action state after a ::-webkit-* part") {
	struct Case {
		const char *rule;
		float rest;
		float over;
	};
	// The slider thumb is 16px wide; each rule makes it 33px. Chrome 159 keeps the first group and drops the second (CSSOM insertRule).
	const Case cases[] = {
		{ "input::-webkit-slider-thumb:hover", 16, 33 },
		{ "input::-webkit-slider-thumb:is(:hover, :active)", 16, 33 },
		{ "input::-webkit-slider-thumb:not(:hover)", 33, 16 },
		{ "input::-webkit-slider-thumb:disabled", 16, 16 },
		{ "input::-webkit-slider-thumb:enabled", 16, 16 },
		{ "input::-webkit-slider-thumb:not([foo])", 16, 16 },
		{ "input::-webkit-slider-thumb:not(:disabled)", 16, 16 },
		{ "input::-webkit-slider-thumb:hover:disabled", 16, 16 },
		{ "input::-webkit-slider-thumb:first-child", 16, 16 },
		{ "input::-webkit-slider-thumb:nth-child(1)", 16, 16 },
		{ "input::-webkit-slider-thumb:has(:hover)", 16, 16 },
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(String("<style>body{margin:0}input{margin:0;position:absolute;left:10px;top:10px}") + c.rule + "{width:33px}</style><input id='r' type='range'>");
		NodeId thumb = part_of(view, "r", "slider-thumb");
		CHECK_MESSAGE(style_of(view, thumb)->width.px == c.rest, c.rule);
		view->gui_input(mouse_motion(rect_of(view, thumb).get_center()));
		view->update_now();
		CHECK_MESSAGE(style_of(view, part_of(view, "r", "slider-thumb"))->width.px == c.over, c.rule);
		memdelete(view);
	}
}

} // namespace TestHtmlUILeftovers355
