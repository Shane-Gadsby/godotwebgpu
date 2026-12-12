/**************************************************************************/
/*  test_html_ui_used_values.h                                            */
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

// What getComputedStyle answers for a laid out box (used values) and what quirks mode changes in a stylesheet, each expected value
// being what Chrome 159 reports for the same markup: the tracks of a grid container, the logical sizes, margins, paddings and
// insets under vertical writing modes, the unitless lengths and hashless colours quirks mode accepts, ids and classes matched
// without regard to case, and the :hover and :active quirk. Geometry the same quirks decide is held to Chrome by the quirks_*,
// presattr_td_nowrap_* and table_rowspan_* parity fixtures.

namespace TestHtmlUIUsedValues {

using namespace HtmlUI;

static const char *STANDARDS = "<!DOCTYPE html>";

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String computed(HtmlView *p_view, const String &p_id, const String &p_prop) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_computed_style(p_prop);
}

TEST_CASE("[HtmlUI][UsedValues] grid-template-columns and -rows answer the tracks the grid laid out") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<html><head><style>body{margin:0}div{margin:0}</style></head><body>
<div id="g1" style="display:grid;grid-template-columns:[a] 100px [b c] 1fr [d];grid-template-rows:[r1] 50px [r2];width:500px"><div>a</div><div>b</div></div>
<div id="g2" style="display:grid;grid-template-columns:repeat(auto-fill,minmax(100px,1fr));grid-auto-rows:20px;width:450px"><div>a</div><div>b</div><div>c</div><div>d</div><div>e</div></div>
<div id="g3" style="display:grid;grid-template-columns:100px 100px;grid-auto-columns:50px;grid-auto-rows:20px;width:500px"><div style="grid-column:1/5">a</div><div style="grid-row:3">b</div></div>
<div id="g4" style="display:none;grid-template-columns:100px 1fr"></div>
<div id="g5" style="display:grid;grid-template-columns:100px 1fr 2fr;grid-auto-rows:50px;width:500px"><div>a</div><div>b</div><div>c</div><div>d</div></div>
<div id="g6" style="display:grid;grid-template-columns:repeat(auto-fit,100px);grid-auto-rows:20px;width:350px"><div>x</div><div>y</div></div>
<div id="g7" style="display:grid;grid-template-columns:[l1] 100px [l2] 100px [l3] 100px [l4];grid-template-rows:50px 50px;width:300px">
<div id="s1" style="display:grid;grid-template-columns:subgrid [a] [b c];grid-template-rows:subgrid;grid-column:2/4;grid-row:1/3"><span>a</span></div>
<div id="s2" style="display:grid;grid-template-columns:subgrid;grid-column:1/2"><span>a</span></div>
<div id="s3" style="display:grid;grid-template-columns:subgrid [x] [y] [z] [w] [v];grid-column:1/3"><span>a</span></div>
<div id="s4" style="display:grid;grid-template-columns:subgrid repeat(auto-fill,[q]);grid-column:1/4"><span>a</span></div></div>
<div id="g8" style="display:grid;direction:rtl;grid-template-columns:[a] 100px [b] 1fr 3fr;grid-auto-rows:100px;width:500px"><i>x</i></div>
<div id="g9" style="display:grid;writing-mode:vertical-rl;grid-template-columns:50px 1fr;grid-template-rows:[r] 70px 2fr 2fr;width:500px;height:300px"><i>x</i></div>
<div id="g10" style="display:grid;width:100px"></div>
<div id="g11" style="display:grid;grid-template-columns:20px;grid-template-areas:'a b c';grid-auto-rows:10px;width:100px"><i>x</i></div>
<div id="g12" style="display:inline-grid;grid-template-columns:50px 1fr;grid-auto-rows:30px;width:300px"><div>x</div></div>
</body></html>
)HTML");
	struct Row {
		const char *id;
		const char *columns;
		const char *rows;
	};
	static const Row ROWS[] = {
		{ "g1", "[a] 100px [b c] 400px [d]", "[r1] 50px [r2]" },
		{ "g2", "112.5px 112.5px 112.5px 112.5px", "20px 20px" },
		{ "g3", "100px 100px 50px 50px", "20px 20px 20px" },
		{ "g4", "100px 1fr", "none" },
		{ "g5", "100px 133.328px 266.672px", "50px 50px" },
		{ "g6", "100px 100px 0px", "20px" },
		{ "s1", "subgrid [a] [b c] []", "subgrid [] [] []" },
		{ "s2", "subgrid [] []", "50px" },
		{ "s3", "subgrid [x] [y] [z]", "*" },
		{ "s4", "subgrid [q] [q] [q] [q]", "*" },
		{ "g8", "[a] 100px [b] 100px 300px", "100px" },
		{ "g9", "50px 250px", "[r] 70px 215px 215px" },
		{ "g10", "none", "none" },
		{ "g11", "20px 40px 40px", "10px" },
		{ "g12", "50px 250px", "30px" },
	};
	for (const Row &r : ROWS) {
		CHECK_MESSAGE(computed(view, r.id, "grid-template-columns") == r.columns, r.id);
		if (String(r.rows) != "*") { // the rows of s3 and s4 are as tall as a line of text, which the font decides
			CHECK_MESSAGE(computed(view, r.id, "grid-template-rows") == r.rows, r.id);
		}
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][UsedValues] a grid's tracks follow its layout when the page changes") {
	HtmlView *view = make_view(String(STANDARDS) + "<style>body{margin:0}</style><div id='g' style='display:grid;grid-template-columns:1fr 1fr;grid-auto-rows:10px;width:200px'><i>a</i><i>b</i></div>");
	CHECK(computed(view, "g", "grid-template-columns") == "100px 100px");
	view->get_element_by_id("g")->set_style("width", "300px");
	view->update_now();
	CHECK(computed(view, "g", "grid-template-columns") == "150px 150px");
	view->get_element_by_id("g")->set_style("display", "block");
	view->update_now();
	CHECK(computed(view, "g", "grid-template-columns") == "1fr 1fr");
	memdelete(view);
}

TEST_CASE("[HtmlUI][UsedValues] logical sizes, margins, paddings and insets are answered as used values under every writing mode") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<html><body style="margin:0">
<div id=v style="writing-mode:vertical-rl;width:300px;height:200px;margin:1px 2px 3px 4px;padding:5px 6px 7px 8px;border:2px solid;position:relative;top:9px;left:11px"><div id=c style="inline-size:50px;block-size:60px;margin-inline-start:7px;margin-block-end:9px;padding-inline-end:4px;padding-block-start:3px"></div><div id=d style="position:absolute;inset-inline-start:10px;inset-block-end:20px;inline-size:40px;block-size:30px"></div></div>
<div id=v2 style="writing-mode:vertical-lr;direction:rtl;width:300px;height:200px;margin:1px 2px 3px 4px;padding:5px 6px 7px 8px"><div id=c2 style="margin-inline:3px 5px;margin-block:7px 9px;padding-inline:1px 2px;padding-block:4px 6px;width:30px;height:40px;position:relative;inset-inline:10px 20px;inset-block:5px 15px"></div></div>
</body></html>
)HTML");
	static const char *EXPECT[][3] = {
		{ "v", "inline-size", "200px" },
		{ "v", "block-size", "300px" },
		{ "v", "margin-inline-start", "1px" },
		{ "v", "margin-inline-end", "3px" },
		{ "v", "margin-block-start", "2px" },
		{ "v", "margin-block-end", "4px" },
		{ "v", "padding-inline-start", "5px" },
		{ "v", "padding-inline-end", "7px" },
		{ "v", "padding-block-start", "6px" },
		{ "v", "padding-block-end", "8px" },
		{ "v", "inset-inline-start", "9px" },
		{ "v", "inset-inline-end", "-9px" },
		{ "v", "inset-block-start", "-11px" },
		{ "v", "inset-block-end", "11px" },
		{ "v", "margin-inline", "1px 3px" },
		{ "v", "margin-block", "2px 4px" },
		{ "v", "padding-inline", "5px 7px" },
		{ "v", "padding-block", "6px 8px" },
		{ "v", "inset-inline", "9px -9px" },
		{ "v", "inset-block", "-11px 11px" },
		{ "v", "min-inline-size", "0px" },
		{ "v", "min-block-size", "0px" },
		{ "v", "width", "300px" },
		{ "v", "height", "200px" },
		{ "c", "inline-size", "50px" },
		{ "c", "block-size", "60px" },
		{ "c", "margin-inline-start", "7px" },
		{ "c", "margin-inline-end", "0px" },
		{ "c", "margin-block-start", "0px" },
		{ "c", "margin-block-end", "9px" },
		{ "c", "padding-inline-start", "0px" },
		{ "c", "padding-inline-end", "4px" },
		{ "c", "padding-block-start", "3px" },
		{ "c", "padding-block-end", "0px" },
		{ "c", "inset-inline-start", "auto" },
		{ "c", "inset-inline-end", "auto" },
		{ "c", "inset-block-start", "auto" },
		{ "c", "inset-block-end", "auto" },
		{ "c", "margin-inline", "7px 0px" },
		{ "c", "margin-block", "0px 9px" },
		{ "c", "padding-inline", "0px 4px" },
		{ "c", "padding-block", "3px 0px" },
		{ "c", "inset-inline", "auto" },
		{ "c", "inset-block", "auto" },
		{ "c", "min-inline-size", "0px" },
		{ "c", "min-block-size", "0px" },
		{ "c", "width", "60px" },
		{ "c", "height", "50px" },
		{ "d", "inline-size", "40px" },
		{ "d", "block-size", "30px" },
		{ "d", "margin-inline-start", "0px" },
		{ "d", "margin-inline-end", "0px" },
		{ "d", "margin-block-start", "0px" },
		{ "d", "margin-block-end", "0px" },
		{ "d", "padding-inline-start", "0px" },
		{ "d", "padding-inline-end", "0px" },
		{ "d", "padding-block-start", "0px" },
		{ "d", "padding-block-end", "0px" },
		{ "d", "inset-inline-start", "10px" },
		{ "d", "inset-inline-end", "162px" },
		{ "d", "inset-block-start", "264px" },
		{ "d", "inset-block-end", "20px" },
		{ "d", "margin-inline", "0px" },
		{ "d", "margin-block", "0px" },
		{ "d", "padding-inline", "0px" },
		{ "d", "padding-block", "0px" },
		{ "d", "inset-inline", "10px 162px" },
		{ "d", "inset-block", "264px 20px" },
		{ "d", "min-inline-size", "0px" },
		{ "d", "min-block-size", "0px" },
		{ "d", "width", "30px" },
		{ "d", "height", "40px" },
		{ "v2", "inline-size", "200px" },
		{ "v2", "block-size", "300px" },
		{ "v2", "margin-inline-start", "3px" },
		{ "v2", "margin-inline-end", "1px" },
		{ "v2", "margin-block-start", "4px" },
		{ "v2", "margin-block-end", "2px" },
		{ "v2", "padding-inline-start", "7px" },
		{ "v2", "padding-inline-end", "5px" },
		{ "v2", "padding-block-start", "8px" },
		{ "v2", "padding-block-end", "6px" },
		{ "v2", "inset-inline-start", "auto" },
		{ "v2", "inset-inline-end", "auto" },
		{ "v2", "inset-block-start", "auto" },
		{ "v2", "inset-block-end", "auto" },
		{ "v2", "margin-inline", "3px 1px" },
		{ "v2", "margin-block", "4px 2px" },
		{ "v2", "padding-inline", "7px 5px" },
		{ "v2", "padding-block", "8px 6px" },
		{ "v2", "inset-inline", "auto" },
		{ "v2", "inset-block", "auto" },
		{ "v2", "min-inline-size", "0px" },
		{ "v2", "min-block-size", "0px" },
		{ "v2", "width", "300px" },
		{ "v2", "height", "200px" },
		{ "c2", "inline-size", "40px" },
		{ "c2", "block-size", "30px" },
		{ "c2", "margin-inline-start", "3px" },
		{ "c2", "margin-inline-end", "5px" },
		{ "c2", "margin-block-start", "7px" },
		{ "c2", "margin-block-end", "9px" },
		{ "c2", "padding-inline-start", "1px" },
		{ "c2", "padding-inline-end", "2px" },
		{ "c2", "padding-block-start", "4px" },
		{ "c2", "padding-block-end", "6px" },
		{ "c2", "inset-inline-start", "10px" },
		{ "c2", "inset-inline-end", "20px" },
		{ "c2", "inset-block-start", "5px" },
		{ "c2", "inset-block-end", "15px" },
		{ "c2", "margin-inline", "3px 5px" },
		{ "c2", "margin-block", "7px 9px" },
		{ "c2", "padding-inline", "1px 2px" },
		{ "c2", "padding-block", "4px 6px" },
		{ "c2", "inset-inline", "10px 20px" },
		{ "c2", "inset-block", "5px 15px" },
		{ "c2", "min-inline-size", "0px" },
		{ "c2", "min-block-size", "0px" },
		{ "c2", "width", "30px" },
		{ "c2", "height", "40px" },
	};
	for (const char *const *e : EXPECT) {
		CHECK_MESSAGE(computed(view, e[0], e[1]) == e[2], (String(e[0]) + " " + e[1]));
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Quirks] unitless lengths and hashless hex colours are accepted where Chrome accepts them, and only in quirks mode") {
	struct Row {
		const char *style;
		const char *property;
		const char *quirks;
		const char *standards;
	};
	static const Row ROWS[] = {
		{ "position:relative;width:50", "width", "50px", "800px" },
		{ "position:relative;height:50", "height", "50px", "20px" },
		{ "position:relative;min-width:5", "min-width", "5px", "0px" },
		{ "position:relative;max-width:50", "max-width", "50px", "none" },
		{ "position:relative;top:5", "top", "5px", "0px" },
		{ "position:relative;left:5", "left", "5px", "0px" },
		{ "position:relative;margin:5", "margin", "5px", "0px" },
		{ "position:relative;margin:5 6 7 8", "margin", "5px 6px 7px 8px", "0px" },
		{ "position:relative;margin-left:-5", "margin-left", "-5px", "0px" },
		{ "position:relative;padding:5", "padding", "5px", "0px" },
		{ "position:relative;padding-left:5", "padding-left", "5px", "0px" },
		{ "position:relative;padding:-5", "padding", "0px", "0px" },
		{ "position:relative;font-size:20", "font-size", "20px", "16px" },
		{ "position:relative;text-indent:20", "text-indent", "20px", "0px" },
		{ "position:relative;letter-spacing:3", "letter-spacing", "3px", "normal" },
		{ "position:relative;word-spacing:3", "word-spacing", "3px", "0px" },
		{ "position:relative;width:+5", "width", "5px", "800px" },
		{ "position:relative;width:5.5", "width", "5.5px", "800px" },
		{ "position:relative;width:-5", "width", "800px", "800px" },
		{ "position:relative;width:1e1", "width", "10px", "800px" },
		{ "position:relative;width:calc(5)", "width", "800px", "800px" },
		{ "position:relative;inset:5", "inset", "0px", "0px" },
		{ "position:relative;margin-inline:5", "margin-inline", "0px", "0px" },
		{ "position:relative;margin-inline-start:5", "margin-inline-start", "0px", "0px" },
		{ "position:relative;padding-block-start:5", "padding-block-start", "0px", "0px" },
		{ "position:relative;inline-size:5", "inline-size", "800px", "800px" },
		{ "position:relative;min-inline-size:5", "min-inline-size", "0px", "0px" },
		{ "position:relative;gap:5", "gap", "normal", "normal" },
		{ "position:relative;flex-basis:5", "flex-basis", "auto", "auto" },
		{ "border-style:solid;border-width:5", "border-top-width", "5px", "3px" },
		{ "border:3 solid red", "border-top-width", "0px", "0px" },
		{ "border-style:solid;border-width:2 4", "border-right-width", "4px", "3px" },
		{ "border-style:solid;border-top-width:5", "border-top-width", "5px", "3px" },
		{ "font:20 serif", "font-size", "16px", "16px" },
		{ "margin:5 6 7 8 9", "margin-top", "0px", "0px" },
		{ "border-style:solid;border-width:5 5 5 5 5", "border-top-width", "3px", "3px" },
		{ "position:relative;inset:5", "top", "0px", "0px" },
		{ "color:ff0000", "color", "rgb(255, 0, 0)", "rgb(0, 0, 0)" },
		{ "color:f00", "color", "rgb(255, 0, 0)", "rgb(0, 0, 0)" },
		{ "color:123456", "color", "rgb(18, 52, 86)", "rgb(0, 0, 0)" },
		{ "color:123", "color", "rgb(0, 1, 35)", "rgb(0, 0, 0)" },
		{ "color:0000ff", "color", "rgb(0, 0, 255)", "rgb(0, 0, 0)" },
		{ "color:00f", "color", "rgb(0, 0, 15)", "rgb(0, 0, 0)" },
		{ "color:12345", "color", "rgb(1, 35, 69)", "rgb(0, 0, 0)" },
		{ "color:1e3", "color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "color:ff00", "color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "color:ff00ff00", "color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "color:FFAA00", "color", "rgb(255, 170, 0)", "rgb(0, 0, 0)" },
		{ "color:#abc", "color", "rgb(170, 187, 204)", "rgb(170, 187, 204)" },
		{ "color:fffggg", "color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "color:1234567", "color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "color:12px", "color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "color:red", "color", "rgb(255, 0, 0)", "rgb(255, 0, 0)" },
		{ "color:bad", "color", "rgb(187, 170, 221)", "rgb(0, 0, 0)" },
		{ "color:beige", "color", "rgb(245, 245, 220)", "rgb(245, 245, 220)" },
		{ "background-color:ff0000", "background-color", "rgb(255, 0, 0)", "rgba(0, 0, 0, 0)" },
		{ "background-color:f00", "background-color", "rgb(255, 0, 0)", "rgba(0, 0, 0, 0)" },
		{ "background-color:123456", "background-color", "rgb(18, 52, 86)", "rgba(0, 0, 0, 0)" },
		{ "background-color:123", "background-color", "rgb(0, 1, 35)", "rgba(0, 0, 0, 0)" },
		{ "background-color:0000ff", "background-color", "rgb(0, 0, 255)", "rgba(0, 0, 0, 0)" },
		{ "background-color:00f", "background-color", "rgb(0, 0, 15)", "rgba(0, 0, 0, 0)" },
		{ "background-color:12345", "background-color", "rgb(1, 35, 69)", "rgba(0, 0, 0, 0)" },
		{ "background-color:1e3", "background-color", "rgba(0, 0, 0, 0)", "rgba(0, 0, 0, 0)" },
		{ "background-color:ff00", "background-color", "rgba(0, 0, 0, 0)", "rgba(0, 0, 0, 0)" },
		{ "background-color:ff00ff00", "background-color", "rgba(0, 0, 0, 0)", "rgba(0, 0, 0, 0)" },
		{ "background-color:FFAA00", "background-color", "rgb(255, 170, 0)", "rgba(0, 0, 0, 0)" },
		{ "background-color:#abc", "background-color", "rgb(170, 187, 204)", "rgb(170, 187, 204)" },
		{ "background-color:fffggg", "background-color", "rgba(0, 0, 0, 0)", "rgba(0, 0, 0, 0)" },
		{ "background-color:1234567", "background-color", "rgba(0, 0, 0, 0)", "rgba(0, 0, 0, 0)" },
		{ "background-color:12px", "background-color", "rgba(0, 0, 0, 0)", "rgba(0, 0, 0, 0)" },
		{ "background-color:red", "background-color", "rgb(255, 0, 0)", "rgb(255, 0, 0)" },
		{ "background-color:bad", "background-color", "rgb(187, 170, 221)", "rgba(0, 0, 0, 0)" },
		{ "background-color:beige", "background-color", "rgb(245, 245, 220)", "rgb(245, 245, 220)" },
		{ "border-style:solid;border-top-color:ff0000", "border-top-color", "rgb(255, 0, 0)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:f00", "border-top-color", "rgb(255, 0, 0)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:123456", "border-top-color", "rgb(18, 52, 86)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:123", "border-top-color", "rgb(0, 1, 35)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:0000ff", "border-top-color", "rgb(0, 0, 255)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:00f", "border-top-color", "rgb(0, 0, 15)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:12345", "border-top-color", "rgb(1, 35, 69)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:1e3", "border-top-color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:ff00", "border-top-color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:ff00ff00", "border-top-color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:FFAA00", "border-top-color", "rgb(255, 170, 0)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:#abc", "border-top-color", "rgb(170, 187, 204)", "rgb(170, 187, 204)" },
		{ "border-style:solid;border-top-color:fffggg", "border-top-color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:1234567", "border-top-color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:12px", "border-top-color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:red", "border-top-color", "rgb(255, 0, 0)", "rgb(255, 0, 0)" },
		{ "border-style:solid;border-top-color:bad", "border-top-color", "rgb(187, 170, 221)", "rgb(0, 0, 0)" },
		{ "border-style:solid;border-top-color:beige", "border-top-color", "rgb(245, 245, 220)", "rgb(245, 245, 220)" },
		{ "border-style:solid;border-color:ff0000 00ff00", "border-right-color", "rgb(0, 255, 0)", "rgb(0, 0, 0)" },
		{ "background:ff0000", "background-color", "rgba(0, 0, 0, 0)", "rgba(0, 0, 0, 0)" },
		{ "border:1px solid ff0000", "border-top-color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "outline-color:ff0000", "outline-color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
		{ "text-decoration-color:ff0000", "text-decoration-color", "rgb(0, 0, 0)", "rgb(0, 0, 0)" },
	};
	String quirks_page = "<style>body{margin:0;font:16px/20px sans-serif}</style>";
	String standards_page = String(STANDARDS) + quirks_page;
	int index = 0;
	for (const Row &r : ROWS) {
		const String div = vformat("<div id='e%d' style=\"%s\">x</div>", index++, String(r.style));
		quirks_page += div;
		standards_page += div;
	}
	HtmlView *quirks = make_view(quirks_page);
	HtmlView *standards = make_view(standards_page);
	index = 0;
	for (const Row &r : ROWS) {
		const String id = vformat("e%d", index++);
		CHECK_MESSAGE(computed(quirks, id, r.property) == r.quirks, (String("quirks: ") + r.style));
		CHECK_MESSAGE(computed(standards, id, r.property) == r.standards, (String("standards: ") + r.style));
	}
	memdelete(quirks);
	memdelete(standards);
}

TEST_CASE("[HtmlUI][Quirks] a percentage height resolves through auto-height blocks in quirks mode") {
	const String page = "<style>body{margin:0}</style><div style='height:300px;width:200px'><div><div id='c' style='height:50%'></div></div></div>"
						"<div style='height:200px'><div style='position:absolute;width:30px'><div id='a' style='height:40%'>x</div></div></div>";
	HtmlView *quirks = make_view(page);
	CHECK(computed(quirks, "c", "height") == "150px");
	CHECK(computed(quirks, "a", "height") != "80px"); // an out of flow block ends the walk up
	memdelete(quirks);
	HtmlView *standards = make_view(String(STANDARDS) + page);
	CHECK(computed(standards, "c", "height") == "0px");
	memdelete(standards);
}

TEST_CASE("[HtmlUI][Quirks] ids and classes match without regard to case, also when a class changes") {
	const String page = "<style>.Box{background-color:rgb(1,2,3)} #Main{color:rgb(4,5,6)} .one.TWO{margin-left:7px} [class=\"Box\"]{border-left-width:2px;border-left-style:solid} div:not(.NOPE){margin-top:2px}</style>"
						"<div id='a' class='box'>a</div><div id='main'>b</div><div id='c' class='ONE two'>c</div><div id='d' class='other'>d</div><div id='e' class='nope'>e</div>";
	HtmlView *quirks = make_view(page);
	CHECK(computed(quirks, "a", "background-color") == "rgb(1, 2, 3)");
	CHECK(computed(quirks, "main", "color") == "rgb(4, 5, 6)");
	CHECK(computed(quirks, "c", "margin-left") == "7px");
	CHECK(computed(quirks, "a", "border-left-width") == "0px"); // an attribute value is still compared exactly
	CHECK(computed(quirks, "e", "margin-top") == "0px");
	CHECK(computed(quirks, "d", "margin-top") == "2px");
	CHECK(computed(quirks, "d", "background-color") == "rgba(0, 0, 0, 0)");
	quirks->get_element_by_id("d")->set_attribute("class", "BOX");
	quirks->update_now();
	CHECK(computed(quirks, "d", "background-color") == "rgb(1, 2, 3)");
	quirks->get_element_by_id("d")->set_attribute("class", "something");
	quirks->update_now();
	CHECK(computed(quirks, "d", "background-color") == "rgba(0, 0, 0, 0)");
	memdelete(quirks);
	HtmlView *standards = make_view(String(STANDARDS) + page);
	CHECK(computed(standards, "a", "background-color") == "rgba(0, 0, 0, 0)");
	CHECK(computed(standards, "main", "color") != "rgb(4, 5, 6)");
	CHECK(computed(standards, "c", "margin-left") == "0px");
	memdelete(standards);
}

TEST_CASE("[HtmlUI][Quirks] a bare :hover or :active matches links only in quirks mode") {
	struct Row {
		const char *selector;
		bool active; // the state the rule needs on the element
		const char *quirks; // for #d (a div), #l (a link) and #n (an a without href): R when the rule's background shows
		const char *standards;
	};
	static const Row ROWS[] = {
		{ ":hover", false, "-R-", "RRR" },
		{ "*:hover", false, "-R-", "RRR" },
		{ "div:hover", false, "R--", "R--" },
		{ ".c:hover", false, "RRR", "RRR" },
		{ "[id]:hover", false, "RRR", "RRR" },
		{ "a:hover", false, "-RR", "-RR" },
		{ ":hover:not(.zzz)", false, "RRR", "RRR" },
		{ ":is(:hover)", false, "RRR", "RRR" },
		{ ".x :hover", false, "-R-", "RRR" },
		{ ":hover.c", false, "RRR", "RRR" },
		{ ":where(:hover)", false, "RRR", "RRR" },
		{ ":hover:first-child", false, "R--", "R--" },
		{ ":link:hover", false, "-R-", "-R-" },
		{ ":active", true, "-R-", "RRR" },
	};
	for (const char *const doctype : { "", "<!DOCTYPE html>" }) {
		const bool quirks = String(doctype).is_empty();
		for (const Row &r : ROWS) {
			HtmlView *view = make_view(String(doctype) + "<style>body{margin:0} div,a{display:block;height:40px;background:#fff}" + r.selector + "{background:#f00!important}</style>"
																																				 "<div class='x'><div id='d' class='c'></div><a id='l' href='#' class='c'></a><a id='n' class='c'></a></div>");
			const char *ids[3] = { "d", "l", "n" };
			const String expected = quirks ? r.quirks : r.standards;
			for (int i = 0; i < 3; i++) {
				const NodeId node = view->get_element_by_id(ids[i])->get_node();
				view->get_dom().set_state(node, r.active ? STATE_ACTIVE : STATE_HOVER, true);
				view->update_now();
				const bool red = computed(view, ids[i], "background-color") == "rgb(255, 0, 0)";
				CHECK_MESSAGE(red == (expected[i] == 'R'), vformat("%s %s #%s", quirks ? "quirks" : "standards", r.selector, ids[i]));
				view->get_dom().set_state(node, r.active ? STATE_ACTIVE : STATE_HOVER, false);
			}
			memdelete(view);
		}
	}
}

TEST_CASE("[HtmlUI][UsedValues] a fixed margin stays as written when layout moved the difference into it, and a table cell grows to its content") {
	HtmlView *view = make_view(String(STANDARDS) + "<style>body{margin:0;font:16px/20px sans-serif}</style><div style='direction:rtl;width:400px'><div id='a' style='width:100px;margin:0 5px 0 3px'></div></div>"
												   "<div style='writing-mode:vertical-lr;direction:rtl;width:300px;height:200px'><div id='b' style='margin-inline:3px 5px;width:30px;height:40px'></div></div>"
												   "<table style='border-spacing:0'><tr><td id='c' style='padding:0;height:10px'>a<br>b</td></tr></table>");
	CHECK(computed(view, "a", "margin-left") == "3px");
	CHECK(computed(view, "a", "margin-right") == "5px");
	CHECK(computed(view, "b", "margin-inline-end") == "5px");
	CHECK(computed(view, "b", "margin-inline") == "3px 5px");
	CHECK(computed(view, "c", "height") == "40px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][UsedValues] outline-width and column-rule-width keep the written width when the style is none") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<body>
<div id="a" style="outline-style:none;outline-width:5px"></div>
<div id="b" style="outline-width:5px"></div>
<div id="c" style="outline-style:solid;outline-width:thin"></div>
<div id="d" style="outline-style:none;outline-width:2.5px"></div>
<div id="e" style="outline-style:none;outline-width:0.4px"></div>
<div id="f" style="outline-style:none;outline-width:thick"></div>
<div id="g" style="outline:none"></div>
<div id="h" style="outline:5px none red"></div>
<div id="i" style="outline-style:none;outline-width:0px"></div>
<div id="j" style="column-rule-style:none;column-rule-width:5px"></div>
<div id="k" style="column-rule-style:hidden;column-rule-width:5px"></div>
<div id="l" style="border-style:none;border-width:5px;column-rule-style:none;column-rule-width:0.4px"></div>
</body>)HTML");
	struct Row {
		const char *id;
		const char *prop;
		const char *value;
	};
	// Each value is what Chrome 159 answers; a border still computes to 0px when its style is none.
	static const Row ROWS[] = {
		{ "a", "outline-width", "5px" },
		{ "b", "outline-width", "5px" },
		{ "c", "outline-width", "1px" },
		{ "d", "outline-width", "2px" },
		{ "e", "outline-width", "1px" },
		{ "f", "outline-width", "5px" },
		{ "g", "outline-width", "3px" },
		{ "h", "outline-width", "5px" },
		{ "i", "outline-width", "0px" },
		{ "j", "column-rule-width", "5px" },
		{ "k", "column-rule-width", "5px" },
		{ "l", "column-rule-width", "1px" },
		{ "l", "border-top-width", "0px" },
	};
	for (const Row &r : ROWS) {
		CHECK_MESSAGE(computed(view, r.id, r.prop) == r.value, r.id, " ", r.prop);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][UsedValues] an outline or a column rule whose style is none draws and moves nothing") {
	HtmlView *view = make_view(String(STANDARDS) + "<style>body{margin:0}</style><div id='a' style='width:100px;column-count:2;column-gap:10px;outline:5px none red;column-rule:4px none blue'>x y</div>"
												   "<div id='b' style='width:100px'>y</div>");
	// The width the property reports neither paints (no outline op, no rule between the columns) nor changes the layout around it.
	CHECK(computed(view, "a", "outline-width") == "5px");
	CHECK(computed(view, "a", "column-rule-width") == "4px");
	for (const HtmlUI::PaintOp &op : view->get_display_list().ops) {
		CHECK(op.type != HtmlUI::PAINT_OUTLINE);
	}
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x == 100.0);
	CHECK(view->get_element_by_id("b")->get_bounding_rect().position.y == view->get_element_by_id("a")->get_bounding_rect().size.y);
	memdelete(view);
}

TEST_CASE("[HtmlUI][UsedValues] background-position reads as Chrome does with and without an image") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<body>
<div id="a" style="background-color:red"></div>
<div id="b" style="background-image:linear-gradient(red,blue)"></div>
<div id="c" style="background-position:10px 20px"></div>
<div id="d" style="background-image:linear-gradient(red,blue);background-position:10px 20px"></div>
<div id="e" style="background-position:left top"></div>
<div id="f" style="background-position-x:center"></div>
<div id="g" style="background-position:0 0"></div>
<div id="h" style="background-position:0% 0%"></div>
<div id="i" style="background:url(x.png) 0 0 / cover"></div>
<div id="j" style="background-image:linear-gradient(red,blue);background-position:left 5px top"></div>
<div id="k" style="background-position:50% 10px"></div>
<div id="l" style="background-position:center"></div>
<div id="m" style="background-image:none,none"></div>
<div id="n" style="background-size:cover;background-repeat:no-repeat;background-origin:content-box"></div>
<div id="o" style="background-image:linear-gradient(red,blue),none;background-position:0 0, 5px 5px"></div>
<div id="p" style="background-position:right 10px bottom 20px"></div>
</body>)HTML");
	struct Row {
		const char *id;
		const char *position;
	};
	static const Row ROWS[] = {
		{ "a", "0% 0%" },
		{ "b", "0% 0%" },
		{ "c", "10px 20px" },
		{ "d", "10px 20px" },
		{ "e", "0% 0%" },
		{ "f", "50% 0%" },
		{ "g", "0px 0px" },
		{ "h", "0% 0%" },
		{ "i", "0px 0px" },
		{ "j", "5px 0%" },
		{ "k", "50% 10px" },
		{ "l", "50% 50%" },
		{ "m", "0% 0%" },
		{ "n", "0% 0%" },
		{ "o", "0px 0px, 5px 5px" },
		{ "p", "calc(100% - 10px) calc(100% - 20px)" },
	};
	for (const Row &r : ROWS) {
		CHECK_MESSAGE(computed(view, r.id, "background-position") == r.position, r.id);
	}
	CHECK(computed(view, "f", "background-position-x") == "50%");
	CHECK(computed(view, "c", "background-position-y") == "20px");
	CHECK(computed(view, "o", "background-position-x") == "0px, 5px");
	// The other longhands of a box with no image still say what they were set to.
	CHECK(computed(view, "n", "background-size") == "cover");
	CHECK(computed(view, "n", "background-repeat") == "no-repeat");
	CHECK(computed(view, "n", "background-origin") == "content-box");
	memdelete(view);
}

TEST_CASE("[HtmlUI][UsedValues] a grid track list takes no two line-name lists in a row, except in a subgrid") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<body style="margin:0">
<div id="a" style="display:grid;grid-template-columns:[a] [b] 100px"></div>
<div id="b" style="display:grid;grid-template-columns:[a] 100px [b] [c] 100px"></div>
<div id="c" style="display:grid;grid-template-columns:100px [a] [b]"></div>
<div id="d" style="display:grid;grid-template-columns:[a b] 100px [c]"></div>
<div id="e" style="display:grid;grid-template-rows:[a] [b] 100px"></div>
<div id="f" style="display:grid;grid-template-columns:repeat(2,[a] [b] 10px)"></div>
<div id="g" style="display:grid;grid-template-columns:[a] repeat(2,[b] 10px) [c] [d] 5px"></div>
<div id="h" style="display:grid;grid-template-columns:[a][b] 100px"></div>
<div id="i" style="display:grid;grid-template-columns:repeat(2,10px [a]) [b]"></div>
<div id="j" style="display:grid;grid-template-columns:[a] 10px [b] repeat(2,[c] 10px [d])"></div>
<div id="k" style="display:grid;grid-template-columns:100px [a] 1fr [b] [c]"></div>
<div id="l" style="display:grid;grid-template-columns:[a] minmax(10px,1fr) [b] [c]"></div>
<div id="m" style="display:grid;width:300px;grid-template-columns:100px 100px 100px"><div id="s" style="display:grid;grid-template-columns:subgrid [a] [b];grid-column:1/3"><span>x</span></div></div>
</body>)HTML");
	// Chrome rejects the declaration (none), whatever follows; a track between the lists, a repeat() and a subgrid are fine.
	static const char *VALID[] = { "d", "i", "j" };
	static const char *INVALID[] = { "a", "b", "c", "e", "f", "g", "h", "k", "l" };
	for (const char *id : INVALID) {
		const String prop = String(id) == "e" ? "grid-template-rows" : "grid-template-columns";
		CHECK_MESSAGE(computed(view, id, prop) == "none", id);
	}
	for (const char *id : VALID) {
		CHECK_MESSAGE(computed(view, id, "grid-template-columns") != "none", id);
	}
	CHECK(computed(view, "s", "grid-template-columns") == "subgrid [a] [b] []");
	memdelete(view);
}

TEST_CASE("[HtmlUI][UsedValues] fr and percentage tracks are sized in 1/64 px the way Chrome sizes them") {
	// Each list has as many items as tracks. The expected tracks are what Chrome 159 answers for the same markup: percentages floor, and
	// the fr tracks of a set end at cumulative floors of the float32 size of an fr, the last set at the end of the space.
	struct Case {
		const char *width;
		const char *columns;
		const char *gap;
		int count;
		const char *expected;
	};
	static const Case CASES[] = {
		{ "500px", "1fr 1fr 1fr", "0", 3, "166.656px 166.672px 166.672px" },
		{ "100px", "1fr 1fr 1fr", "0", 3, "33.3281px 33.3281px 33.3281px" },
		{ "100.3px", "1fr 1fr 1fr", "0", 3, "33.4219px 33.4375px 33.4375px" },
		{ "333px", "repeat(3,1fr)", "7px", 3, "106.328px 106.328px 106.344px" },
		{ "500px", "33.333% 33.333% 33.333%", "0", 3, "166.656px 166.656px 166.656px" },
		{ "333px", "33.333% 33.333% 33.333%", "7px", 3, "110.984px 110.984px 110.984px" },
		{ "500px", "1fr 2fr", "0", 2, "166.656px 333.344px" },
		{ "100px", "2fr 1fr 3fr", "0", 3, "33.3281px 16.6562px 50.0156px" },
		{ "333px", "30% 1fr 1fr", "7px", 3, "99.8906px 109.547px 109.562px" },
		{ "100.3px", "10px 1fr 1fr", "0", 3, "10px 45.1406px 45.1562px" },
		{ "500px", "1fr 1fr 1fr 1fr 1fr 1fr 1fr", "0", 7, "71.4219px 71.4219px 71.4375px 71.4219px 71.4375px 71.4219px 71.4375px" },
		{ "100px", "1fr 1fr 1fr 1fr 1fr 1fr 1fr", "0", 7, "14.2812px 14.2812px 14.2812px 14.2969px 14.2812px 14.2812px 14.2812px" },
		{ "333.3px", "1fr 1fr 1fr 1fr", "7px", 4, "78.0625px 78.0781px 78.0781px 78.0781px" },
	};
	String html = String(STANDARDS) + "<body style='margin:0'>";
	for (int i = 0; i < (int)(sizeof(CASES) / sizeof(CASES[0])); i++) {
		const Case &c = CASES[i];
		String items;
		for (int k = 0; k < c.count; k++) {
			items += "<i></i>";
		}
		html += vformat("<div id='g%d' style='display:grid;width:%s;grid-template-columns:%s;gap:%s'>%s</div>", i, c.width, c.columns, c.gap, items);
	}
	HtmlView *view = make_view(html);
	for (int i = 0; i < (int)(sizeof(CASES) / sizeof(CASES[0])); i++) {
		CHECK_MESSAGE(computed(view, vformat("g%d", i), "grid-template-columns") == CASES[i].expected, CASES[i].width, " ", CASES[i].columns, " gap ", CASES[i].gap);
	}
	memdelete(view);
}

} // namespace TestHtmlUIUsedValues
