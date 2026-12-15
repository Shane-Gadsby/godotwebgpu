/**************************************************************************/
/*  test_html_ui_legacy.h                                                 */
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

// Legacy HTML: the table frame, rules and bordercolor attributes, the body's link colours and margin attributes, the image
// align values, the used values getComputedStyle reports, and quirks mode (the document mode from the doctype, the cell
// height, the line height, the table font and the body that fills the viewport). Every expected value is what Chrome 159
// reports for the same markup; the geometry is also held to Chrome by the presattr_* and quirks_* parity fixtures.

namespace TestHtmlUILegacy {

using namespace HtmlUI;

static const char *STANDARDS = "<!DOCTYPE html>";

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String computed(HtmlView *p_view, const String &p_id, const String &p_prop) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_computed_style(p_prop);
}

static Rect2 border_rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return p_view->get_layout_tree().boxes[p_view->get_layout_tree().node_to_box[e->get_node()]].border_rect;
}

// "top right bottom left" of a border as width and style, with the colour where it is not the default black.
static String border_sides(HtmlView *p_view, const String &p_id, bool p_color = false) {
	static const char *sides[4] = { "top", "right", "bottom", "left" };
	String out;
	for (int i = 0; i < 4; i++) {
		const String side = sides[i];
		out += String(i ? " " : "") + computed(p_view, p_id, "border-" + side + "-width") + " " + computed(p_view, p_id, "border-" + side + "-style");
		if (p_color) {
			out += " " + computed(p_view, p_id, "border-" + side + "-color");
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][Legacy] table frame names the sides that keep the border") {
	struct Case {
		const char *attrs;
		const char *table;
		const char *cell;
	};
	const Case cases[] = {
		{ "frame='void' border='1'", "0px hidden 0px hidden 0px hidden 0px hidden", "1px inset 1px inset 1px inset 1px inset" },
		{ "frame='above'", "1px solid 0px hidden 0px hidden 0px hidden", "0px none 0px none 0px none 0px none" },
		{ "frame='below'", "0px hidden 0px hidden 1px solid 0px hidden", "0px none 0px none 0px none 0px none" },
		{ "frame='hsides'", "1px solid 0px hidden 1px solid 0px hidden", "0px none 0px none 0px none 0px none" },
		{ "frame='lhs'", "0px hidden 0px hidden 0px hidden 1px solid", "0px none 0px none 0px none 0px none" },
		{ "frame='rhs'", "0px hidden 1px solid 0px hidden 0px hidden", "0px none 0px none 0px none 0px none" },
		{ "frame='vsides'", "0px hidden 1px solid 0px hidden 1px solid", "0px none 0px none 0px none 0px none" },
		{ "frame='box'", "1px solid 1px solid 1px solid 1px solid", "0px none 0px none 0px none 0px none" },
		{ "frame='border'", "1px solid 1px solid 1px solid 1px solid", "0px none 0px none 0px none 0px none" },
		{ "frame='BOX'", "1px solid 1px solid 1px solid 1px solid", "0px none 0px none 0px none 0px none" },
		// The width is the border attribute's, which sets the cells' inset border too.
		{ "frame='above' border='3'", "3px solid 0px hidden 0px hidden 0px hidden", "1px inset 1px inset 1px inset 1px inset" },
		{ "frame='box' border='0'", "0px solid 0px solid 0px solid 0px solid", "0px none 0px none 0px none 0px none" },
		// An unknown frame, an empty one and one with a space in it are as if absent.
		{ "frame='bogus' border='2'", "2px outset 2px outset 2px outset 2px outset", "1px inset 1px inset 1px inset 1px inset" },
		{ "frame='' border='2'", "2px outset 2px outset 2px outset 2px outset", "1px inset 1px inset 1px inset 1px inset" },
		{ "frame=' above' border='2'", "2px outset 2px outset 2px outset 2px outset", "1px inset 1px inset 1px inset 1px inset" },
		// rules gives the collapsing model and a hidden border, which a frame still replaces.
		{ "frame='box' rules='none'", "1px solid 1px solid 1px solid 1px solid", "0px none 0px none 0px none 0px none" },
		{ "frame='box' rules='groups'", "1px solid 1px solid 1px solid 1px solid", "0px none 0px none 0px none 0px none" },
		{ "frame='hsides' rules='rows' border='1'", "1px solid 0px hidden 1px solid 0px hidden", "1px solid 0px none 1px solid 0px none" },
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(String(STANDARDS) + "<table id='t' " + c.attrs + "><tr><td id='c'>a</td></tr></table>");
		INFO(c.attrs);
		CHECK(border_sides(view, "t") == c.table);
		CHECK(border_sides(view, "c") == c.cell);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Legacy] table bordercolor colours the border and makes the cells' borders solid") {
	HtmlView *view = make_view(String(STANDARDS) + "<table id='t' bordercolor='red' border='2'><tr><td id='c'>a</td></tr></table>"
												   "<table id='t2' bordercolor='red'><tr><td id='c2'>a</td></tr></table>"
												   "<table id='t3' bordercolor='bogus' border='2'><tr><td id='c3'>a</td></tr></table>"
												   "<table id='t4' bordercolor='' border='2'><tr><td id='c4'>a</td></tr></table>"
												   "<table id='t5' frame='above' bordercolor='red'><tr><td id='c5'>a</td></tr></table>"
												   "<table id='t6' frame='void' bordercolor='red' border='2'><tr><td id='c6'>a</td></tr></table>"
												   "<table id='t7' bordercolor='red' rules='cols' cellspacing='0'><tr><td id='c7'>a</td></tr></table>"
												   "<table id='t8' bordercolor='red' border='2' style='border-color:blue'><tr><td id='c8'>a</td></tr></table>");
	CHECK(border_sides(view, "t", true) == "2px solid rgb(255, 0, 0) 2px solid rgb(255, 0, 0) 2px solid rgb(255, 0, 0) 2px solid rgb(255, 0, 0)");
	CHECK(border_sides(view, "c", true) == "1px solid rgb(255, 0, 0) 1px solid rgb(255, 0, 0) 1px solid rgb(255, 0, 0) 1px solid rgb(255, 0, 0)");
	// A bordercolor alone draws no border (there is no border width), and does not give the cells one.
	CHECK(border_sides(view, "t2") == "0px none 0px none 0px none 0px none");
	CHECK(border_sides(view, "c2") == "0px none 0px none 0px none 0px none");
	CHECK(computed(view, "t2", "border-top-color") == "rgb(255, 0, 0)");
	// The legacy colour parser turns anything into a colour; an empty value is no bordercolor at all.
	CHECK(computed(view, "t3", "border-top-color") == "rgb(176, 0, 0)");
	CHECK(border_sides(view, "t4") == "2px outset 2px outset 2px outset 2px outset");
	CHECK(computed(view, "t4", "border-top-color") == "rgb(0, 0, 0)");
	// With a frame the colour is on every side, hidden ones included.
	CHECK(border_sides(view, "t5", true) == "1px solid rgb(255, 0, 0) 0px hidden rgb(255, 0, 0) 0px hidden rgb(255, 0, 0) 0px hidden rgb(255, 0, 0)");
	CHECK(border_sides(view, "c6") == "1px solid 1px solid 1px solid 1px solid");
	CHECK(border_sides(view, "c7", true) == "0px none rgb(255, 0, 0) 1px solid rgb(255, 0, 0) 0px none rgb(255, 0, 0) 1px solid rgb(255, 0, 0)");
	// An author colour wins on the table, and the cells inherit the one the table has.
	CHECK(computed(view, "t8", "border-top-color") == "rgb(0, 0, 255)");
	CHECK(computed(view, "c8", "border-top-color") == "rgb(0, 0, 255)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Legacy] the body's link and alink colours, and :active against them") {
	HtmlView *view = make_view(String(STANDARDS) + "<body id='b' link='#00ff00' vlink='blue' alink='#ff00ff' text='#333333'>"
												   "<a id='a1' href='#'>x</a><a id='a2'>no href</a><div id='d' style='color:-webkit-link'>d</div>"
												   "<div id='d2' style='color:-webkit-activelink'>d</div><a id='a3' href='#' style='color:red'>i</a>"
												   "<a id='a4' href='#'><span id='sp'>in</span></a>");
	CHECK(computed(view, "a1", "color") == "rgb(0, 255, 0)");
	CHECK(computed(view, "a2", "color") == "rgb(51, 51, 51)");
	CHECK(computed(view, "d", "color") == "rgb(0, 255, 0)");
	CHECK(computed(view, "d2", "color") == "rgb(255, 0, 255)");
	CHECK(computed(view, "a3", "color") == "rgb(255, 0, 0)");
	CHECK(computed(view, "sp", "color") == "rgb(0, 255, 0)");
	// :active takes the alink colour, not the link one (a presentational hint would have outranked the user agent's rule).
	Ref<HtmlElement> a1 = view->get_element_by_id("a1");
	view->get_dom().set_state(a1->get_node(), STATE_ACTIVE, true);
	view->update_now();
	CHECK(computed(view, "a1", "color") == "rgb(255, 0, 255)");
	CHECK(computed(view, "a4", "color") == "rgb(0, 255, 0)");
	view->get_dom().set_state(a1->get_node(), STATE_ACTIVE, false);
	view->update_now();
	CHECK(computed(view, "a1", "color") == "rgb(0, 255, 0)");
	// Changing the attributes restyles every link; an empty or transparent value is the default colour again.
	view->get_body()->set_attribute("link", "transparent");
	view->get_body()->set_attribute("alink", "");
	view->update_now();
	CHECK(computed(view, "a1", "color") == "rgb(0, 0, 238)");
	CHECK(computed(view, "d2", "color") == "rgb(255, 0, 0)");
	view->get_body()->set_attribute("link", "bogus");
	view->update_now();
	CHECK(computed(view, "a4", "color") == "rgb(176, 0, 0)");
	view->get_body()->set_attribute("alink", "red");
	view->update_now();
	CHECK(computed(view, "d2", "color") == "rgb(255, 0, 0)");
	view->get_body()->set_attribute("alink", "#123456");
	view->update_now();
	CHECK(computed(view, "d2", "color") == "rgb(18, 52, 86)");
	memdelete(view);
	// Without the attributes: Chrome's defaults, and :active is red.
	HtmlView *plain = make_view(String(STANDARDS) + "<a id='a' href='#'>x</a>");
	CHECK(computed(plain, "a", "color") == "rgb(0, 0, 238)");
	plain->get_dom().set_state(plain->get_element_by_id("a")->get_node(), STATE_ACTIVE, true);
	plain->update_now();
	CHECK(computed(plain, "a", "color") == "rgb(255, 0, 0)");
	memdelete(plain);
}

TEST_CASE("[HtmlUI][Legacy] body margin attributes: the last valid one of each axis wins") {
	struct Case {
		const char *attrs;
		const char *margins; // top right bottom left
	};
	const Case cases[] = {
		{ "marginwidth='30' marginheight='20'", "20px 30px 20px 30px" },
		{ "leftmargin='5' topmargin='7' rightmargin='9' bottommargin='11'", "7px 5px 7px 5px" },
		{ "marginwidth='0' leftmargin='5'", "8px 5px 8px 5px" },
		{ "leftmargin='5' marginwidth='0'", "8px 0px 8px 0px" },
		{ "marginwidth='30' leftmargin='5'", "8px 5px 8px 5px" },
		{ "leftmargin='5' marginwidth='30'", "8px 30px 8px 30px" },
		{ "marginheight='30' topmargin='5'", "5px 8px 5px 8px" },
		{ "topmargin='5' marginheight='30'", "30px 8px 30px 8px" },
		{ "marginwidth='-5' leftmargin='10px' topmargin='3' marginheight='0'", "0px 10px 0px 10px" },
		{ "marginwidth='abc' leftmargin='5'", "8px 5px 8px 5px" },
		{ "marginwidth='10%'", "8px 10px 8px 10px" },
		{ "marginwidth='12.7'", "8px 12px 8px 12px" },
		{ "marginwidth='1e1'", "8px 1px 8px 1px" },
		{ "leftmargin='+5'", "8px 5px 8px 5px" },
		{ "marginwidth=' 12 '", "8px 12px 8px 12px" },
		{ "marginwidth='-5'", "8px 8px 8px 8px" },
		{ "marginwidth=''", "8px 8px 8px 8px" },
		{ "marginwidth='99999999999'", "8px 8px 8px 8px" },
		{ "rightmargin='9' bottommargin='11'", "8px 8px 8px 8px" },
		{ "marginwidth='5' style='margin:1px'", "1px 1px 1px 1px" },
	};
	for (const char *doctype : { "<!DOCTYPE html>", "" }) {
		for (const Case &c : cases) {
			HtmlView *view = make_view(String(doctype) + "<body id='b' " + c.attrs + "><p id='p' style='margin:0'>x</p>");
			INFO((String(doctype) + " " + c.attrs));
			CHECK((computed(view, "b", "margin-top") + " " + computed(view, "b", "margin-right") + " " + computed(view, "b", "margin-bottom") + " " + computed(view, "b", "margin-left")) == c.margins);
			memdelete(view);
		}
	}
}

TEST_CASE("[HtmlUI][Legacy] img align values") {
	HtmlView *view = make_view(String(STANDARDS) + "<img id='i1' align='middle' width='10' height='10'><img id='i2' align='center' width='10' height='10'>"
												   "<img id='i3' align='MIDDLE' width='10' height='10'><img id='i4' align='bottom' width='10' height='10'>"
												   "<img id='i5' align='baseline' width='10' height='10'><img id='i6' align='absmiddle' width='10' height='10'>"
												   "<img id='i7' align='absbottom' width='10' height='10'><img id='i8' align='texttop' width='10' height='10'>"
												   "<img id='i9' align='top' width='10' height='10'><img id='i10' align='left' width='10' height='10'>"
												   "<img id='i11' align='right' width='10' height='10'><img id='i12' align='bogus' width='10' height='10'>");
	const char *expected[] = { "-webkit-baseline-middle", "-webkit-baseline-middle", "-webkit-baseline-middle", "baseline", "baseline", "middle", "bottom", "text-top", "top", "top", "top", "baseline" };
	for (int i = 0; i < 12; i++) {
		INFO((int)(i + 1));
		CHECK(computed(view, "i" + itos(i + 1), "vertical-align") == expected[i]);
	}
	CHECK(computed(view, "i10", "float") == "left");
	CHECK(computed(view, "i11", "float") == "right");
	CHECK(computed(view, "i1", "float") == "none");
	memdelete(view);
	// In quirks mode an image floated by align keeps 3px from the text, which hspace replaces.
	HtmlView *quirks = make_view("<img id='a' align='left' width='10' height='10'><img id='b' align='right' width='10' height='10'>"
								 "<img id='c' align='right' hspace='5' width='10' height='10'><img id='d' align='top' width='10' height='10'>");
	CHECK(computed(quirks, "a", "margin") == "0px 3px 0px 0px");
	CHECK(computed(quirks, "b", "margin") == "0px 0px 0px 3px");
	CHECK(computed(quirks, "c", "margin") == "0px 5px");
	CHECK(computed(quirks, "d", "margin") == "0px");
	memdelete(quirks);
}

TEST_CASE("[HtmlUI][Legacy] -webkit-baseline-middle puts the middle of the box on the parent's baseline") {
	HtmlView *view = make_view(String(STANDARDS) + "<style>body{margin:0;font:16px/20px sans-serif} img{display:inline-block;width:10px;height:20px}</style>"
												   "<div id='d'>x<img id='a' style='vertical-align:-webkit-baseline-middle'><img id='b' style='vertical-align:baseline'></div>");
	// b sits on the baseline; a's middle is on it, so a is 10px lower.
	CHECK(border_rect_of(view, "a").position.y - border_rect_of(view, "b").position.y == 10.0f);
	CHECK(computed(view, "a", "vertical-align") == "-webkit-baseline-middle");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Legacy] getComputedStyle gives used values for sizes, margins, paddings and offsets") {
	HtmlView *view = make_view(String(STANDARDS) + "<style>body{margin:0;font:16px/20px sans-serif} #c{width:600px;height:300px;position:relative;margin-left:50px}</style>"
												   "<div id='c'>"
												   "<div id='d1' style='width:300px;height:10px;margin:0 auto'></div>"
												   "<div id='d2' style='width:50%;height:25%;padding:5%;margin-left:10%;margin-right:auto;border:2px solid'></div>"
												   "<div id='d3' style='box-sizing:border-box;width:200px;height:50px;padding:10px;border:3px solid'></div>"
												   "<div id='d4' style='height:20px'></div><div id='d5'></div>"
												   "<span id='s1' style='margin:3px 7px;padding:2px 4px;width:100px;height:100px'></span>"
												   "<div id='d6' style='display:none;width:50%;margin:10px'></div>"
												   "<div id='d7' style='position:relative;left:auto;top:5px;right:10%;bottom:auto;height:10px'></div>"
												   "<div id='d8' style='position:absolute;left:auto;top:auto;right:auto;bottom:auto;width:50px;height:20px'></div>"
												   "<div id='d9' style='position:absolute;left:10px;right:20px;top:5%;bottom:auto;margin:auto;width:100px;height:20px'></div>"
												   "<div id='d10' style='position:absolute;right:10px;bottom:10px;width:30px;height:30px'></div>"
												   "<div id='d11' style='position:sticky;top:7px;left:auto;height:10px'></div>"
												   "<div id='d12' style='left:10px;top:auto;width:20px;height:10px'></div>"
												   "<div id='d13' style='display:flex;width:400px;height:60px'><div id='f1' style='margin:auto;width:50px;height:10px'></div><div id='f2' style='flex:1;margin-left:auto'></div></div>"
												   "<table id='t1' style='margin:0 auto;border-spacing:3px'><tr><td id='td1' style='width:50px;height:30px;padding:2px'></td></tr></table>"
												   "<div id='d14' style='width:calc(100% - 100px);min-width:10px;max-width:50%;height:calc(10px + 5px)'></div>"
												   "<div id='d15' style='margin-top:-5px;margin-bottom:1em;height:20px'></div>"
												   "</div>");
	CHECK(computed(view, "d1", "width") == "300px");
	CHECK(computed(view, "d1", "margin-left") == "150px");
	CHECK(computed(view, "d1", "margin-right") == "150px");
	CHECK(computed(view, "d1", "margin") == "0px 150px");
	CHECK(computed(view, "d2", "width") == "300px");
	CHECK(computed(view, "d2", "height") == "75px");
	CHECK(computed(view, "d2", "margin-left") == "60px");
	CHECK(computed(view, "d2", "margin-right") == "176px");
	CHECK(computed(view, "d2", "padding-top") == "30px");
	CHECK(computed(view, "d2", "padding") == "30px");
	CHECK(computed(view, "d2", "min-width") == "0px");
	CHECK(computed(view, "d2", "max-width") == "none");
	// box-sizing: border-box answers with the border box.
	CHECK(computed(view, "d3", "width") == "200px");
	CHECK(computed(view, "d3", "height") == "50px");
	CHECK(computed(view, "d4", "width") == "600px");
	CHECK(computed(view, "d5", "width") == "600px");
	CHECK(computed(view, "d5", "height") == "0px");
	// A non-replaced inline has no width or height, and keeps its computed margins.
	CHECK(computed(view, "s1", "width") == "100px");
	CHECK(computed(view, "s1", "margin-left") == "7px");
	// No box, no used value.
	CHECK(computed(view, "d6", "width") == "50%");
	CHECK(computed(view, "d6", "height") == "auto");
	CHECK(computed(view, "d6", "margin-left") == "10px");
	// Offsets: a relative box has the negative of the opposite side for an auto one; an absolute one the distance to its containing block.
	CHECK(computed(view, "d7", "left") == "-60px");
	CHECK(computed(view, "d7", "right") == "60px");
	CHECK(computed(view, "d7", "top") == "5px");
	CHECK(computed(view, "d7", "bottom") == "-5px");
	CHECK(computed(view, "d8", "left") == "0px");
	CHECK(computed(view, "d8", "right") == "550px");
	CHECK(computed(view, "d9", "left") == "10px");
	CHECK(computed(view, "d9", "right") == "20px");
	CHECK(computed(view, "d9", "top") == "15px");
	CHECK(computed(view, "d9", "bottom") == "265px");
	CHECK(computed(view, "d9", "margin-left") == "235px");
	CHECK(computed(view, "d9", "margin-right") == "235px");
	CHECK(computed(view, "d9", "margin-top") == "0px");
	CHECK(computed(view, "d9", "inset") == "15px 20px 265px 10px");
	CHECK(computed(view, "d10", "left") == "560px");
	CHECK(computed(view, "d10", "top") == "260px");
	// Static and sticky boxes keep what the style says.
	CHECK(computed(view, "d11", "top") == "7px");
	CHECK(computed(view, "d11", "left") == "auto");
	CHECK(computed(view, "d12", "left") == "10px");
	CHECK(computed(view, "d12", "top") == "auto");
	// Auto margins of flex items are what the flex layout made of them.
	CHECK(computed(view, "f1", "margin-top") == "25px");
	CHECK(computed(view, "f1", "margin-bottom") == "25px");
	CHECK(computed(view, "f1", "margin-left") == "0px");
	CHECK(computed(view, "f2", "width") == "350px");
	CHECK(computed(view, "f1", "min-width") == "auto");
	CHECK(computed(view, "t1", "margin-left") == "270px");
	CHECK(computed(view, "td1", "width") == "50px");
	CHECK(computed(view, "td1", "height") == "30px");
	CHECK(computed(view, "d14", "width") == "300px");
	CHECK(computed(view, "d14", "height") == "15px");
	CHECK(computed(view, "d14", "min-width") == "10px");
	CHECK(computed(view, "d14", "max-width") == "50%");
	CHECK(computed(view, "d15", "margin-top") == "-5px");
	CHECK(computed(view, "d15", "margin-bottom") == "16px");
	// The used value follows a change of the layout.
	view->get_element_by_id("d1")->set_style("width", "100px");
	CHECK(computed(view, "d1", "margin-left") == "250px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Legacy][Quirks] the document mode comes from the doctype") {
	struct Case {
		const char *html;
		Dom::CompatMode mode;
	};
	const Case cases[] = {
		{ "<p>no doctype", Dom::COMPAT_QUIRKS },
		{ "<!DOCTYPE html><p>", Dom::COMPAT_NO_QUIRKS },
		{ "<!doctype HTML><p>", Dom::COMPAT_NO_QUIRKS },
		{ "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\"><p>", Dom::COMPAT_QUIRKS },
		{ "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\" \"http://www.w3.org/TR/html4/loose.dtd\"><p>", Dom::COMPAT_LIMITED_QUIRKS },
		{ "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01//EN\" \"http://www.w3.org/TR/html4/strict.dtd\"><p>", Dom::COMPAT_NO_QUIRKS },
		{ "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\" \"http://www.w3.org/TR/xhtml1/DTD/xhtml1-transitional.dtd\"><p>", Dom::COMPAT_LIMITED_QUIRKS },
		{ "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Strict//EN\" \"http://www.w3.org/TR/xhtml1/DTD/xhtml1-strict.dtd\"><p>", Dom::COMPAT_NO_QUIRKS },
		{ "<!DOCTYPE html PUBLIC \"-//W3C//DTD HTML 3.2 Final//EN\"><p>", Dom::COMPAT_QUIRKS },
		{ "<!-- a comment first --><!DOCTYPE html><p>", Dom::COMPAT_NO_QUIRKS },
		{ "x<!DOCTYPE html><p>", Dom::COMPAT_QUIRKS },
	};
	for (const Case &c : cases) {
		HtmlView *view = make_view(c.html);
		INFO(c.html);
		CHECK(view->get_dom().get_compat_mode() == c.mode);
		memdelete(view);
	}
	// Loading another document replaces the mode.
	HtmlView *view = make_view("<p>a");
	CHECK(view->get_dom().is_quirks_mode());
	view->load_html_string("<!DOCTYPE html><p>b");
	view->update_now();
	CHECK_FALSE(view->get_dom().is_quirks_mode());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Legacy][Quirks] the height of a table cell is its border box's, and its content is centred in it") {
	const String body = "<style>body{margin:0;font:10px/10px sans-serif} table{border-spacing:0} td{padding:10px;border:3px solid;vertical-align:middle}</style>"
						"<table><tr><td id='c' style='height:60px'><div id='x' style='height:10px'></div></td>"
						"<td id='c2' style='height:60px;box-sizing:content-box'></td></tr></table>";
	HtmlView *quirks = make_view(body);
	CHECK(border_rect_of(quirks, "c").size.y == 60.0f);
	CHECK(border_rect_of(quirks, "c2").size.y == 60.0f);
	// 60 - 26 of padding and border leaves 34 for a 10px box: it sits 12px down, in the middle.
	CHECK(border_rect_of(quirks, "x").position.y == 13.0f + 12.0f);
	memdelete(quirks);
	HtmlView *standards = make_view(String(STANDARDS) + body);
	CHECK(border_rect_of(standards, "c").size.y == 86.0f); // 60 + 26
	CHECK(border_rect_of(standards, "x").position.y == 13.0f + 25.0f); // the content, centred in the 86px row
	memdelete(standards);
	// Text and other content stay centred whatever height was asked for, also with a `height` attribute and vertical-align: bottom.
	HtmlView *attr = make_view(String(STANDARDS) + "<style>body{margin:0} table{border-spacing:0} td{padding:0}</style><table><tr><td id='c' height='60' valign='bottom'><div id='x' style='height:10px'></div></td></tr></table>");
	CHECK(border_rect_of(attr, "x").position.y == 50.0f);
	memdelete(attr);
}

TEST_CASE("[HtmlUI][Legacy][Quirks] rows share a table's height as Chrome shares it") {
	// A table with height 200 and these rows: percentage rows first, then rows without a fixed height in proportion to their
	// height, then fixed ones.
	const String css = "<style>body{margin:0;font:10px/10px sans-serif} table{border-spacing:0;height:200px} td{padding:0}</style>";
	HtmlView *view = make_view(String(STANDARDS) + css +
			"<table><tr id='a1'><td>a</td></tr><tr id='b1'><td>b</td></tr><tr id='c1' style='height:40px'><td>c</td></tr></table>"
			"<table><tr id='a2'><td style='height:50px'>a</td></tr><tr id='b2'><td>b</td></tr></table>"
			"<table><tr id='a3' style='height:20%'><td>a</td></tr><tr id='b3'><td>b</td></tr><tr id='c3'><td>c</td></tr></table>"
			"<table><tr id='a4' style='height:20%'><td>a</td></tr><tr id='b4' style='height:30%'><td>b</td></tr></table>"
			"<table><tr id='a5' style='height:30px'><td>a</td></tr><tr id='b5' style='height:50px'><td>b</td></tr></table>"
			"<table><tr id='a6'><td>a<br>a<br>a</td></tr><tr id='b6'><td>b</td></tr></table>");
	CHECK(border_rect_of(view, "a1").size.y == 80.0f);
	CHECK(border_rect_of(view, "b1").size.y == 80.0f);
	CHECK(border_rect_of(view, "c1").size.y == 40.0f);
	CHECK(border_rect_of(view, "a2").size.y == 50.0f);
	CHECK(border_rect_of(view, "b2").size.y == 150.0f);
	CHECK(border_rect_of(view, "a3").size.y == 40.0f);
	CHECK(border_rect_of(view, "b3").size.y == 80.0f);
	CHECK(border_rect_of(view, "a4").size.y == 80.0f);
	CHECK(border_rect_of(view, "b4").size.y == 120.0f);
	CHECK(border_rect_of(view, "a5").size.y == 75.0f);
	CHECK(border_rect_of(view, "b5").size.y == 125.0f);
	CHECK(border_rect_of(view, "a6").size.y == 150.0f);
	CHECK(border_rect_of(view, "b6").size.y == 50.0f);
	memdelete(view);
}

// The expected sizes are those of the Linux test fonts (Noto CJK and the other Noto faces CI installs, as
// Chrome's Linux layout tests use); other systems fall back to faces with other metrics.
#ifdef LINUXBSD_ENABLED
TEST_CASE("[HtmlUI][Legacy][Quirks] a line holding only images is as tall as they are") {
	const String content = "<style>body{margin:0;font:16px/20px sans-serif} img{width:15px;height:15px}</style>"
						   "<div id='a'><img></div><div id='b'><span><img></span></div><div id='c'><span style='font-size:40px;line-height:50px'></span><img></div>"
						   "<div id='d'><span style='padding-left:5px'></span><img></div><div id='e'><span style='padding-top:2px;margin:0 4px'></span><img></div>"
						   "<div id='f'>x<img></div><div id='g'><img> <img></div><div id='h'><br></div><div id='i'><img><br></div>"
						   "<div id='j' style='line-height:50px'><img></div><div id='k'><img style='margin-top:3px'></div>"
						   "<div id='l'><span style='display:inline-block;width:10px;height:10px'></span></div>"
						   "<div id='m'><img><span style='font-size:30px'>y</span></div>";
	const char *quirks_h[] = { "a", "15", "b", "15", "c", "15", "d", "20", "e", "15", "f", "20", "g", "20", "h", "20", "i", "15", "j", "15", "k", "18", "l", "10", "m", "20" };
	const char *standards_h[] = { "a", "20", "b", "20", "c", "50", "d", "20", "e", "20", "f", "20", "g", "20", "h", "20", "i", "20", "j", "50", "k", "23", "l", "20", "m", "25" };
	for (int mode = 0; mode < 3; mode++) {
		// No doctype and limited quirks both have the line height quirk; the standards mode has not.
		const String doctype = mode == 0 ? String() : (mode == 1 ? String("<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\" \"http://www.w3.org/TR/xhtml1/DTD/xhtml1-transitional.dtd\">") : String(STANDARDS));
		HtmlView *view = make_view(doctype + content);
		const char **expected = mode == 2 ? standards_h : quirks_h;
		for (int i = 0; i < 26; i += 2) {
			INFO((String(doctype) + " " + expected[i]));
			CHECK(String::num(border_rect_of(view, expected[i]).size.y, 0) == expected[i + 1]);
		}
		memdelete(view);
	}
}
#endif // LINUXBSD_ENABLED

TEST_CASE("[HtmlUI][Legacy][Quirks] a table does not inherit the font, and a form keeps its bottom margin") {
	const String content = "<style>body{margin:0}</style><div id='o' style='font:italic bold 20px/30px sans-serif;text-align:center;white-space:nowrap;text-indent:6px;color:#333;letter-spacing:1px'>"
						   "<table id='t'><tr><td id='c'>x</td></tr></table><form id='f'>a</form></div>";
	HtmlView *quirks = make_view(content);
	CHECK(computed(quirks, "t", "font-size") == "16px");
	CHECK(computed(quirks, "c", "font-weight") == "400");
	CHECK(computed(quirks, "c", "font-style") == "normal");
	CHECK(computed(quirks, "c", "line-height") == "normal");
	CHECK(computed(quirks, "c", "white-space") == "normal");
	CHECK(computed(quirks, "c", "text-align") == "start");
	CHECK(computed(quirks, "c", "text-indent") == "0px");
	// The rest is inherited as ever.
	CHECK(computed(quirks, "c", "color") == "rgb(51, 51, 51)");
	CHECK(computed(quirks, "c", "letter-spacing") == "1px");
	CHECK(computed(quirks, "c", "font-family") == computed(quirks, "o", "font-family"));
	CHECK(computed(quirks, "f", "margin-bottom") == "20px");
	memdelete(quirks);
	HtmlView *standards = make_view(String(STANDARDS) + content);
	CHECK(computed(standards, "t", "font-size") == "20px");
	CHECK(computed(standards, "c", "font-weight") == "700");
	CHECK(computed(standards, "c", "line-height") == "30px");
	CHECK(computed(standards, "c", "text-align") == "center");
	CHECK(computed(standards, "f", "margin-bottom") == "0px");
	memdelete(standards);
}

TEST_CASE("[HtmlUI][Legacy][Quirks] the root and the body fill the viewport") {
	HtmlView *view = make_view("<body style='margin:8px'><p id='p' style='margin:0;height:20px'>short</p>");
	CHECK(border_rect_of(view, "p").size.y == 20.0f);
	Rect2 html = view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[view->get_dom().get_document_element()]].border_rect;
	CHECK(html.size.y == 600.0f);
	CHECK(view->get_body()->get_bounding_rect().size.y == 584.0f);
	// A body with a height of its own keeps it, the root still fills the viewport; content taller than the viewport grows both.
	view->get_body()->set_style("height", "100px");
	view->update_now();
	CHECK(view->get_body()->get_bounding_rect().size.y == 100.0f);
	view->get_body()->set_style("height", "");
	view->get_element_by_id("p")->set_style("height", "900px");
	view->update_now();
	CHECK(view->get_body()->get_bounding_rect().size.y == 900.0f);
	memdelete(view);
	HtmlView *standards = make_view(String(STANDARDS) + "<body style='margin:8px'><p id='p' style='margin:0;height:20px'>short</p>");
	CHECK(standards->get_body()->get_bounding_rect().size.y == 20.0f);
	memdelete(standards);
}

} // namespace TestHtmlUILegacy
