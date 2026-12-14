/**************************************************************************/
/*  test_html_ui_leftovers309.h                                           */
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

// The leftovers of the form controls work (board task 309): the label of a switch, the customizable select's default look, rules for its
// picker, and :not() and :is() after a vendor part.

namespace TestHtmlUILeftovers309 {

using namespace HtmlUI;
using namespace TestHtmlUIFormParts;

static const char *FONT_STYLE = "@font-face{font-family:Parity;src:url(res://modules/html_ui/tests/pixel/fonts/Inter_Regular.woff2)}html{font-family:Parity}input,button,select{font-family:Parity}";

static float label_offset(HtmlView *p_view, const char *p_row, const char *p_label) {
	return rect_of(p_view, el(p_view, p_label)->get_node()).position.y - rect_of(p_view, el(p_view, p_row)->get_node()).position.y;
}

TEST_CASE("[HtmlUI][Leftovers309][Switch] the label of a switch sits where the label of a checkbox does, at every font size (Chrome draws a checkbox for it: the rows below are Chrome's)") {
	// Chrome 159 (parity fixture form_check_label_rows): the label's top is 6, 3, 0 and 0 px below the top of its row at 10, 13.33, 16 and 20px.
	const float sizes[] = { 10, 13.3333f, 16, 20 };
	const float chrome[] = { 6, 3, 0, 0 };
	for (int i = 0; i < 4; i++) {
		const String f = rtos(sizes[i]);
		HtmlView *view = make_view(String("<style>") + FONT_STYLE + "body{margin:0}.r{margin:0 0 6px 0;font-size:" + f + "px}</style>"
																														 "<div class='r' id='r1'><label><input id='c' type='checkbox'><span id='t1'>Label</span></label></div>"
																														 "<div class='r' id='r2'><label><input id='w' type='checkbox' switch><span id='t2'>Label</span></label></div>",
				Size2(800, 300));
		CHECK(label_offset(view, "r1", "t1") == doctest::Approx(chrome[i]));
		CHECK(label_offset(view, "r2", "t2") == doctest::Approx(chrome[i]));
		CHECK(rect_of(view, el(view, "r2")->get_node()).size.y == doctest::Approx(rect_of(view, el(view, "r1")->get_node()).size.y));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Leftovers309][Switch] a switch sits on the baseline like a checkbox; the margin above it makes up 16px only when it is smaller") {
	HtmlView *view = make_view(String("<style>") + FONT_STYLE + "body{margin:0}</style><input id='a' type='checkbox' switch><input id='b' type='checkbox' switch style='font-size:10px'><input id='c' type='checkbox' switch style='font-size:20px'>", Size2(800, 300));
	CHECK(el(view, "a")->get_computed_style("margin-top").to_float() == doctest::Approx(0.0f).epsilon(0.001).scale(1.0)); // 16px high: 16px above the baseline already
	CHECK(el(view, "b")->get_computed_style("margin-top").to_float() == doctest::Approx(4.0f)); // 12px high
	CHECK(el(view, "c")->get_computed_style("margin-top").to_float() == doctest::Approx(0.0f).epsilon(0.001).scale(1.0)); // 24px high: taller than 16px
	CHECK(el(view, "a")->get_computed_style("margin-bottom") == "3px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers309][Select] the customizable select's default look is Chrome 159's: the colour of its text is its edge, no fill, 0.5em corners; the picker is plain Canvas") {
	// The numbers are Chrome's computed values for the same page (look/select_base_default.html, 15px text).
	HtmlView *view = make_view(String("<style>") + FONT_STYLE + "select,::picker(select){appearance:base-select}select{font-size:15px;position:absolute;left:20px;top:20px}#d{color-scheme:dark;color:#e8e8e8;background:#1f2430;position:absolute;left:300px;top:0;width:200px;height:100px}#d select{left:20px}</style>"
																"<select id='s'><option id='a'>Apple</option><option id='b' selected>Banana</option><option id='c'>Cherry</option></select><div id='d'><select id='e'><option id='o'>One</option></select></div>",
			Size2(800, 300));
	Ref<HtmlElement> s = el(view, "s");
	CHECK(s->get_computed_style("border-top-width") == "1px");
	CHECK(s->get_computed_style("border-top-left-radius") == "7.5px");
	CHECK(s->get_computed_style("background-color") == "rgba(0, 0, 0, 0)");
	CHECK(s->get_computed_style("border-top-color") == "rgb(0, 0, 0)");
	CHECK(s->get_computed_style("padding-top") == "3.75px");
	CHECK(s->get_computed_style("padding-left") == "7.5px");
	CHECK(s->get_computed_style("gap") == "7.5px");
	CHECK(el(view, "e")->get_computed_style("color") == "rgb(232, 232, 232)"); // inherited, as in Chrome
	CHECK(el(view, "e")->get_computed_style("border-top-color") == "rgb(232, 232, 232)");
	const NodeId picker = part_of(view, "s", "picker");
	const ComputedStyle *ps = style_of(view, picker);
	CHECK(ps->background_color == Color(1, 1, 1, 1));
	CHECK(ps->color == Color(0, 0, 0, 1));
	CHECK(ps->box_shadow.is_empty());
	CHECK(ps->border_radius[0].horizontal.px == 0.0f);
	const ComputedStyle *dps = style_of(view, part_of(view, "e", "picker"));
	CHECK(dps->background_color == Color(18.0f / 255.0f, 18.0f / 255.0f, 18.0f / 255.0f, 1));
	CHECK(dps->color == Color(1, 1, 1, 1));
	// Options: 0 0.5em of padding, 24px at least, no corners.
	CHECK(el(view, "b")->get_computed_style("padding-left") == "7.5px"); // the chosen option has the mark in the room
	CHECK(el(view, "a")->get_computed_style("padding-left") == "28px"); // the others keep it empty, 7.5 + 13 + 7.5, so the labels line up (Chrome)
	CHECK(el(view, "a")->get_computed_style("padding-top") == "0px");
	CHECK(el(view, "a")->get_computed_style("min-height") == "24px");
	CHECK(el(view, "a")->get_computed_style("border-top-left-radius") == "0px");
	CHECK(el(view, "o")->get_computed_style("color") == "rgb(255, 255, 255)"); // the picker's CanvasText, not the select's
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers309][Select] the pointer washes 10% of the text colour into a customizable select and into the option under it; a disabled select is half of it") {
	HtmlView *view = make_view("<style>body{margin:0}select,::picker(select){appearance:base-select}select{position:absolute;left:10px;top:10px;font:15px sans-serif}#z{top:100px}</style>"
							   "<select id='s'><option id='a'>Apple</option><option id='b'>Banana</option></select><select id='z' disabled><option>Zed</option></select>",
			Size2(400, 300));
	const NodeId s = el(view, "s")->get_node();
	CHECK(style_of(view, s)->background_color.a == 0.0f);
	view->gui_input(mouse_motion(rect_of(view, s).get_center()));
	view->update_now();
	CHECK(style_of(view, s)->background_color.a == doctest::Approx(0.1f).epsilon(0.02));
	CHECK(style_of(view, s)->background_color.r < 0.05f);
	click_at(view, rect_of(view, s).get_center());
	view->update_now();
	const NodeId b = el(view, "b")->get_node();
	view->gui_input(mouse_motion(rect_of(view, b).get_center()));
	view->update_now();
	CHECK(style_of(view, b)->background_color.a == doctest::Approx(0.1f).epsilon(0.02));
	CHECK(style_of(view, el(view, "a")->get_node())->background_color.a == 0.0f);
	// The pointer is over an option, which is a child of the select: the select itself shows no wash then (Chrome's picker is not under it).
	CHECK(style_of(view, s)->background_color.a == 0.0f);
	CHECK(style_of(view, el(view, "z")->get_node())->color.a == doctest::Approx(0.5f).epsilon(0.02));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers309][Select] the ring of an option in a customizable select is the keyboard's: a click that opens the picker or the pointer moving over options gives none") {
	HtmlView *view = make_view("<style>body{margin:0}select,::picker(select){appearance:base-select}select{position:absolute;left:10px;top:10px}</style><select id='s'><option id='a'>Apple</option><option id='b' selected>Banana</option><option id='c'>Cherry</option></select>", Size2(400, 300));
	click_at(view, rect_of(view, el(view, "s")->get_node()).get_center());
	view->update_now();
	CHECK(el(view, "b")->matches(":focus"));
	CHECK_FALSE(el(view, "b")->matches(":focus-visible"));
	view->gui_input(mouse_motion(rect_of(view, el(view, "c")->get_node()).get_center()));
	view->update_now();
	CHECK(el(view, "c")->matches(":focus"));
	CHECK_FALSE(el(view, "c")->matches(":focus-visible"));
	CHECK(style_of(view, el(view, "c")->get_node())->background_color.a == doctest::Approx(0.1f).epsilon(0.02)); // the wash is what shows where the pointer is
	press(view, Key::UP);
	CHECK(el(view, "b")->matches(":focus-visible"));
	CHECK_FALSE(el(view, "c")->matches(":focus"));
	// The select itself shows no ring while its picker is open.
	CHECK(el(view, "s")->get_computed_style("outline-color") == "rgba(0, 0, 0, 0)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers309][Select] a classic select's open list still highlights the chosen option and the one under the pointer") {
	HtmlView *view = make_view("<style>body{margin:0}select{position:absolute;left:10px;top:10px}</style><select id='s'><option id='a'>Apple</option><option id='b' selected>Banana</option><option id='c'>Cherry</option></select>", Size2(400, 300));
	click_at(view, rect_of(view, el(view, "s")->get_node()).get_center());
	view->update_now();
	CHECK(el(view, "b")->matches(":focus-visible")); // the highlight of a native list is this state
	view->gui_input(mouse_motion(rect_of(view, el(view, "c")->get_node()).get_center()));
	view->update_now();
	CHECK(el(view, "c")->matches(":focus-visible"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers309][Picker] a rule for the picker's own state restyles the options, which inherit from it; the picker is :popover-open, not :open (Chrome 159)") {
	const char *sheet = "<style>body{margin:0}select,::picker(select){appearance:base-select}select{position:absolute;left:10px;top:10px}select::picker(select){color:rgb(255,0,0)}%s</style><select id='s'><option id='o'>One</option></select>";
	struct Case {
		const char *rule;
		const char *closed;
		const char *open;
	};
	const Case cases[] = {
		{ "select::picker(select):popover-open{color:rgb(0,0,255)}", "rgb(255, 0, 0)", "rgb(0, 0, 255)" },
		{ "::picker(select):popover-open{color:rgb(0,0,255)}", "rgb(255, 0, 0)", "rgb(0, 0, 255)" },
		{ "select::picker(select):not(:popover-open){color:rgb(0,128,0)}", "rgb(0, 128, 0)", "rgb(255, 0, 0)" },
		{ "select::picker(select):open{color:rgb(0,0,255)}", "rgb(255, 0, 0)", "rgb(255, 0, 0)" }, // :open is the select's: no match
		{ "select:open::picker(select){color:rgb(0,0,255)}", "rgb(255, 0, 0)", "rgb(0, 0, 255)" },
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(vformat(sheet, c.rule), Size2(400, 300));
		CHECK_MESSAGE(el(view, "o")->get_computed_style("color") == c.closed, c.rule);
		click_at(view, Vector2(30, 20));
		view->update_now();
		REQUIRE(el(view, "s")->matches(":open"));
		CHECK_MESSAGE(el(view, "o")->get_computed_style("color") == c.open, c.rule);
		click_at(view, Vector2(300, 250));
		view->update_now();
		CHECK_MESSAGE(el(view, "o")->get_computed_style("color") == c.closed, c.rule);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Leftovers309][Selectors] :not() and :is() after a ::-webkit-* pseudo-element test the part itself (user-action states, and attributes the engine gives a part)") {
	struct Case {
		const char *rule;
		float rest;
		float over;
	};
	// The slider thumb is 16px wide; each rule makes it 33px.
	const Case cases[] = {
		{ "input::-webkit-slider-thumb:hover", 16, 33 },
		{ "input::-webkit-slider-thumb:not(:hover)", 33, 16 },
		{ "input::-webkit-slider-thumb:is(:hover)", 16, 33 },
		{ "input::-webkit-slider-thumb:where(:hover)", 16, 33 },
		{ "input::-webkit-slider-thumb:not(:is(:hover))", 33, 16 },
		{ "input::-webkit-slider-thumb:not(:hover):not(:active)", 33, 16 },
		{ "input::-webkit-slider-thumb:not([foo])", 16, 16 }, // Chrome drops a rule with anything but user action states after a ::-webkit-* part (task 355)
		{ "input::-webkit-slider-thumb:is([foo])", 16, 16 },
		{ "input:not(:hover)::-webkit-slider-thumb", 33, 16 }, // the host's own state, as before
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(String("<style>body{margin:0}input{margin:0;position:absolute;left:10px;top:10px}") + c.rule + "{width:33px}</style><input id='r' type='range'>");
		NodeId thumb = part_of(view, "r", "slider-thumb");
		CHECK_MESSAGE(style_of(view, thumb)->width.px == c.rest, c.rule);
		view->gui_input(mouse_motion(rect_of(view, thumb).get_center()));
		view->update_now();
		CHECK_MESSAGE(style_of(view, part_of(view, "r", "slider-thumb"))->width.px == c.over, c.rule);
		view->gui_input(mouse_motion(Vector2(300, 250)));
		view->update_now();
		CHECK_MESSAGE(style_of(view, part_of(view, "r", "slider-thumb"))->width.px == c.rest, c.rule);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Leftovers309][Selectors] an attribute after a part reads the attributes the engine puts on it") {
	// The search field's cancel button carries data-godot-filled while the field has text (the UA sheet's own rule on it).
	HtmlView *view = make_view("<style>input{position:absolute;left:10px;top:10px}input::-webkit-search-cancel-button{width:21px}input::-webkit-search-cancel-button[data-godot-filled]{width:25px}</style><input id='e' type='search'><input id='f' type='search' value='x' style='top:50px'>", Size2(400, 300));
	CHECK(style_of(view, part_of(view, "e", "search-cancel-button"))->width.px == 21.0f);
	CHECK(style_of(view, part_of(view, "f", "search-cancel-button"))->width.px == 25.0f);
	memdelete(view);
}

} // namespace TestHtmlUILeftovers309
