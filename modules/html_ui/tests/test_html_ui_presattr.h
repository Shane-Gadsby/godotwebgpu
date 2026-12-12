/**************************************************************************/
/*  test_html_ui_presattr.h                                               */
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

// Presentational attributes (style/presentational_hints.cpp): bgcolor, align, width, border and the rest become
// author-level-zero style, as in the HTML Rendering section and Chrome. The expected values are what Chrome's
// getComputedStyle gives for the same markup (Chrome 159); the geometry is held to Chrome by the presattr_* parity fixtures.

namespace TestHtmlUIPresAttr {

using namespace HtmlUI;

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
	// The computed value: what the attribute declared. getComputedStyle() gives the used value of a width, a margin or an offset
	// once the element has a box (tests/test_html_ui_legacy.h).
	p_view->update_now();
	return p_view->get_style_engine().get_computed_value_text(p_view->get_dom(), p_view->get_style_result(), e->get_node(), StringName(p_prop));
}

static Rect2 border_rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return p_view->get_layout_tree().boxes[p_view->get_layout_tree().node_to_box[e->get_node()]].border_rect;
}

// One attribute, what it computes to, and an author rule that has to win over it.
struct Case {
	const char *markup; // The element under test has id "x".
	const char *property;
	const char *with_attribute;
	const char *author_css;
	const char *with_author_rule;
};

static const Case cases[] = {
	// Colours (legacy colour parsing: names, #rgb, bare hex, the odd ones).
	{ "<body id='x' bgcolor='#123456'>", "background-color", "rgb(18, 52, 86)", "#x{background-color:red}", "rgb(255, 0, 0)" },
	{ "<table id='x' bgcolor='red'><tr><td>a", "background-color", "rgb(255, 0, 0)", "table{background-color:blue}", "rgb(0, 0, 255)" },
	{ "<table><tr id='x' bgcolor='ff0000'><td>a", "background-color", "rgb(255, 0, 0)", "tr{background-color:blue}", "rgb(0, 0, 255)" },
	{ "<table><tr><td id='x' bgcolor='#f00'>a", "background-color", "rgb(255, 0, 0)", "td{background-color:blue}", "rgb(0, 0, 255)" },
	{ "<table><tr><th id='x' bgcolor='lime'>a", "background-color", "rgb(0, 255, 0)", "th{background-color:blue}", "rgb(0, 0, 255)" },
	{ "<table><tbody id='x' bgcolor='chucknorris'><tr><td>a", "background-color", "rgb(192, 0, 0)", "tbody{background-color:blue}", "rgb(0, 0, 255)" },
	{ "<table><tr><td id='x' bgcolor='#12345'>a", "background-color", "rgb(18, 52, 80)", "td{background-color:blue}", "rgb(0, 0, 255)" },
	{ "<table><tr><td id='x' bgcolor='transparent'>a", "background-color", "rgba(0, 0, 0, 0)", "td{background-color:blue}", "rgb(0, 0, 255)" },
	{ "<table><tr><td id='x' bgcolor='  Blue '>a", "background-color", "rgb(0, 0, 255)", "td{background-color:red}", "rgb(255, 0, 0)" },
	{ "<body id='x' text='#00ff00'>", "color", "rgb(0, 255, 0)", "body{color:red}", "rgb(255, 0, 0)" },
	{ "<font id='x' color='red'>a", "color", "rgb(255, 0, 0)", "font{color:blue}", "rgb(0, 0, 255)" },
	// Alignment.
	{ "<div id='x' align='center'>a", "text-align", "-webkit-center", "div{text-align:right}", "right" },
	{ "<div id='x' align='Left'>a", "text-align", "-webkit-left", "div{text-align:right}", "right" },
	{ "<p id='x' align='middle'>a", "text-align", "-webkit-center", "p{text-align:right}", "right" },
	{ "<div id='x' align='justify'>a", "text-align", "justify", "div{text-align:right}", "right" },
	{ "<h1 id='x' align='right'>a", "text-align", "right", "h1{text-align:center}", "center" },
	{ "<table><tr><td id='x' align='right'>a", "text-align", "-webkit-right", "td{text-align:left}", "left" },
	{ "<table><tr id='x' align='center'><td>a", "text-align", "-webkit-center", "tr{text-align:left}", "left" },
	{ "<table><tbody id='x' align='right'><tr><td>a", "text-align", "-webkit-right", "tbody{text-align:left}", "left" },
	{ "<table><tr><td id='x' valign='middle'>a", "vertical-align", "middle", "td{vertical-align:bottom}", "bottom" },
	{ "<table><tr id='x' valign='top'><td>a", "vertical-align", "top", "tr{vertical-align:bottom}", "bottom" },
	{ "<table><tbody id='x' valign='bottom'><tr><td>a", "vertical-align", "bottom", "tbody{vertical-align:top}", "top" },
	{ "<table id='x' align='left'><tr><td>a", "float", "left", "table{float:right}", "right" },
	{ "<table id='x' align='right'><tr><td>a", "float", "right", "table{float:none}", "none" },
	{ "<table id='x' align='center' width='100'><tr><td>a", "margin-left", "auto", "table{margin-left:0}", "0px" },
	{ "<table><caption id='x' align='bottom'>a</caption><tr><td>a", "caption-side", "bottom", "caption{caption-side:top}", "top" },
	{ "<img id='x' align='left'>", "float", "left", "img{float:none}", "none" },
	{ "<img id='x' align='right'>", "float", "right", "img{float:none}", "none" },
	{ "<img id='x' align='top'>", "vertical-align", "top", "img{vertical-align:bottom}", "bottom" },
	{ "<img id='x' align='absmiddle'>", "vertical-align", "middle", "img{vertical-align:bottom}", "bottom" },
	{ "<img id='x' align='absbottom'>", "vertical-align", "bottom", "img{vertical-align:top}", "top" },
	{ "<img id='x' align='texttop'>", "vertical-align", "text-top", "img{vertical-align:top}", "top" },
	{ "<hr id='x' align='left' width='100'>", "margin-right", "auto", "hr{margin-right:0}", "0px" },
	{ "<hr id='x' align='right' width='100'>", "margin-left", "auto", "hr{margin-left:0}", "0px" },
	// Tables.
	{ "<table id='x' border='3'><tr><td>a", "border-top-width", "3px", "table{border-width:1px}", "1px" },
	{ "<table id='x' border='3'><tr><td>a", "border-top-style", "outset", "table{border-style:solid}", "solid" },
	{ "<table id='x' border><tr><td>a", "border-top-width", "1px", "table{border-width:0}", "0px" },
	{ "<table id='x' border='2x'><tr><td>a", "border-top-width", "2px", "table{border-width:0}", "0px" },
	{ "<table id='x' border='-1'><tr><td>a", "border-top-width", "1px", "table{border-width:0}", "0px" },
	{ "<table id='x' border='0'><tr><td>a", "border-top-style", "none", "table{border-style:solid}", "solid" },
	{ "<table border='1'><tr><td id='x'>a", "border-top-width", "1px", "td{border-width:3px}", "3px" },
	{ "<table border='1'><tr><td id='x'>a", "border-top-style", "inset", "td{border-style:solid}", "solid" },
	{ "<table border='0'><tr><td id='x'>a", "border-top-style", "none", "td{border-style:solid}", "solid" },
	{ "<table id='x' cellspacing='5'><tr><td>a", "border-spacing", "5px 5px", "table{border-spacing:1px}", "1px 1px" },
	{ "<table id='x' cellspacing='5.5'><tr><td>a", "border-spacing", "5.5px 5.5px", "table{border-spacing:1px}", "1px 1px" },
	{ "<table id='x' cellspacing='-1'><tr><td>a", "border-spacing", "2px 2px", "table{border-spacing:1px}", "1px 1px" },
	{ "<table cellpadding='5'><tr><td id='x'>a", "padding-top", "5px", "td{padding:0}", "0px" },
	{ "<table cellpadding='3.9'><tr><th id='x'>a", "padding-left", "3px", "th{padding:0}", "0px" },
	{ "<table cellpadding='-1'><tr><td id='x'>a", "padding-top", "0px", "td{padding:7px}", "7px" },
	{ "<table cellpadding='0'><tr><td id='x'>a", "padding-top", "0px", "td{padding:7px}", "7px" },
	{ "<table id='x' width='300' height='80'><tr><td>a", "width", "300px", "table{width:200px}", "200px" },
	{ "<table id='x' width='300' height='80'><tr><td>a", "height", "80px", "table{height:50px}", "50px" },
	{ "<table id='x' width='50%'><tr><td>a", "width", "50%", "table{width:10px}", "10px" },
	{ "<table id='x' width='  30px '><tr><td>a", "width", "30px", "table{width:10px}", "10px" },
	{ "<table id='x' width='abc'><tr><td>a", "width", "auto", "table{width:10px}", "10px" },
	{ "<table id='x' width='-5'><tr><td>a", "width", "auto", "table{width:10px}", "10px" },
	{ "<table><tr><td id='x' width='60' height='40'>a", "width", "60px", "td{width:10px}", "10px" },
	{ "<table><tr><td id='x' width='60' height='40'>a", "height", "40px", "td{height:10px}", "10px" },
	{ "<table><tr><th id='x' width='25%'>a", "width", "25%", "th{width:10px}", "10px" },
	{ "<table><tr><td id='x' width='0'>a", "width", "auto", "td{width:10px}", "10px" },
	{ "<table><tr><td id='x' width='80.5abc'>a", "width", "80.5px", "td{width:10px}", "10px" },
	{ "<table><tr><td id='x' nowrap>a", "white-space", "nowrap", "td{white-space:normal}", "normal" },
	{ "<table><col id='x' width='70'><tr><td>a", "width", "70px", "col{width:10px}", "10px" },
	{ "<table><colgroup id='x' width='20%'><col></colgroup><tr><td>a", "width", "20%", "colgroup{width:10px}", "10px" },
	{ "<table id='x' border='1' rules='none'><tr><td>a", "border-top-style", "outset", "table{border-style:none}", "none" },
	{ "<table border='1' rules='none'><tr><td id='x'>a", "border-top-style", "none", "td{border-style:solid}", "solid" },
	{ "<table rules='all'><tr><td id='x'>a", "border-left-style", "solid", "td{border-style:dotted}", "dotted" },
	{ "<table rules='cols'><tr><td id='x'>a", "border-top-style", "none", "td{border-style:dotted}", "dotted" },
	{ "<table rules='cols'><tr><td id='x'>a", "border-left-style", "solid", "td{border-style:dotted}", "dotted" },
	{ "<table rules='rows'><tr><td id='x'>a", "border-bottom-style", "solid", "td{border-style:dotted}", "dotted" },
	// Images.
	{ "<img id='x' width='40' height='30'>", "width", "40px", "img{width:10px}", "10px" },
	{ "<img id='x' width='40' height='30'>", "height", "30px", "img{height:10px}", "10px" },
	{ "<img id='x' width='40' height='30'>", "aspect-ratio", "auto 1.33333", "img{aspect-ratio:2}", "2" },
	{ "<img id='x' width='50%'>", "width", "50%", "img{width:10px}", "10px" },
	{ "<img id='x' width='1 2' height='3e1'>", "height", "3px", "img{height:10px}", "10px" },
	{ "<img id='x' hspace='7'>", "margin-left", "7px", "img{margin:0}", "0px" },
	{ "<img id='x' hspace='7'>", "margin-right", "7px", "img{margin:0}", "0px" },
	{ "<img id='x' vspace='4'>", "margin-top", "4px", "img{margin:0}", "0px" },
	{ "<img id='x' border='2'>", "border-top-width", "2px", "img{border-width:0}", "0px" },
	{ "<img id='x' border='2'>", "border-top-style", "solid", "img{border-style:none}", "none" },
	// hr.
	{ "<hr id='x' width='200'>", "width", "200px", "hr{width:50px}", "50px" },
	{ "<hr id='x' width='50%'>", "width", "50%", "hr{width:50px}", "50px" },
	{ "<hr id='x' size='10'>", "height", "8px", "hr{height:3px}", "3px" },
	{ "<hr id='x' size='1'>", "border-bottom-width", "0px", "hr{border-bottom-width:4px}", "4px" },
	{ "<hr id='x' noshade>", "border-top-style", "solid", "hr{border-style:dashed}", "dashed" },
	{ "<hr id='x' noshade>", "background-color", "rgb(128, 128, 128)", "hr{background-color:red}", "rgb(255, 0, 0)" },
	{ "<hr id='x' color='red'>", "border-top-color", "rgb(255, 0, 0)", "hr{border-color:blue}", "rgb(0, 0, 255)" },
	{ "<hr id='x' color='red'>", "background-color", "rgb(255, 0, 0)", "hr{background-color:blue}", "rgb(0, 0, 255)" },
	{ "<hr id='x' color='red' noshade>", "background-color", "rgb(255, 0, 0)", "hr{background-color:blue}", "rgb(0, 0, 255)" },
	// font.
	{ "<font id='x' size='5'>a", "font-size", "24px", "font{font-size:10px}", "10px" },
	{ "<font id='x' size='1'>a", "font-size", "10px", "font{font-size:20px}", "20px" },
	{ "<font id='x' size='7'>a", "font-size", "48px", "font{font-size:20px}", "20px" },
	{ "<font id='x' size='+1'>a", "font-size", "18px", "font{font-size:20px}", "20px" },
	{ "<font id='x' size='-1'>a", "font-size", "13px", "font{font-size:20px}", "20px" },
	{ "<font id='x' size='+9'>a", "font-size", "48px", "font{font-size:20px}", "20px" },
	{ "<font id='x' size='-9'>a", "font-size", "10px", "font{font-size:20px}", "20px" },
	{ "<font id='x' size='0'>a", "font-size", "10px", "font{font-size:20px}", "20px" },
	{ "<font id='x' size='abc'>a", "font-size", "16px", "font{font-size:20px}", "20px" },
	{ "<font id='x' face='Arial, Helvetica'>a", "font-family", "Arial, Helvetica", "font{font-family:monospace}", "monospace" },
	// Lists.
	{ "<ol id='x' type='a'><li>a", "list-style-type", "lower-alpha", "ol{list-style-type:none}", "none" },
	{ "<ol id='x' type='A'><li>a", "list-style-type", "upper-alpha", "ol{list-style-type:none}", "none" },
	{ "<ol id='x' type='i'><li>a", "list-style-type", "lower-roman", "ol{list-style-type:none}", "none" },
	{ "<ol id='x' type='I'><li>a", "list-style-type", "upper-roman", "ol{list-style-type:none}", "none" },
	{ "<ol id='x' type='1'><li>a", "list-style-type", "decimal", "ol{list-style-type:none}", "none" },
	{ "<ol id='x' type='disc'><li>a", "list-style-type", "decimal", "ol{list-style-type:none}", "none" },
	{ "<ol id='x' type='B'><li>a", "list-style-type", "decimal", "ol{list-style-type:none}", "none" },
	{ "<ul id='x' type='SQUARE'><li>a", "list-style-type", "square", "ul{list-style-type:none}", "none" },
	{ "<ul id='x' type='Circle'><li>a", "list-style-type", "circle", "ul{list-style-type:none}", "none" },
	{ "<ul id='x' type='a'><li>a", "list-style-type", "disc", "ul{list-style-type:none}", "none" },
	{ "<ul><li id='x' type='square'>a", "list-style-type", "square", "li{list-style-type:none}", "none" },
	{ "<ul><li id='x' type='A'>a", "list-style-type", "upper-alpha", "li{list-style-type:none}", "none" },
	{ "<ul><li id='x' type='DISC'>a", "list-style-type", "disc", "li{list-style-type:none}", "none" },
	{ "<ul><li id='x' type='1'>a", "list-style-type", "decimal", "li{list-style-type:none}", "none" },
	// Links.
	{ "<body link='#0000ff'><a id='x' href='y'>a", "color", "rgb(0, 0, 255)", "a{color:red}", "rgb(255, 0, 0)" },
};

TEST_CASE("[HtmlUI][PresAttr] every attribute computes as Chrome does, and an author rule beats it") {
	for (const Case &c : cases) {
		const String markup = String::utf8(c.markup);
		const String page = markup.begins_with("<body") ? markup : "<body>" + markup;
		HtmlView *view = make_view(page);
		CHECK_MESSAGE(computed(view, "x", c.property) == String(c.with_attribute), vformat("%s { %s } with the attribute: got %s", c.markup, c.property, computed(view, "x", c.property)));
		memdelete(view);

		HtmlView *over = make_view(String("<style>") + c.author_css + "</style>" + page);
		CHECK_MESSAGE(computed(over, "x", c.property) == String(c.with_author_rule), vformat("%s { %s } with the rule %s: got %s", c.markup, c.property, c.author_css, computed(over, "x", c.property)));
		memdelete(over);
	}
}

TEST_CASE("[HtmlUI][PresAttr] changing an attribute from script restyles the element, and a table's reaches its cells") {
	HtmlView *view = make_view("<body><table id='t'><tr id='r'><td id='c'>a</td></tr></table><a id='l' href='x'>y</a>");
	Ref<HtmlElement> t = view->get_element_by_id("t");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	CHECK(computed(view, "c", "padding-top") == "1px");
	CHECK(computed(view, "c", "border-top-style") == "none");
	t->set_attribute("cellpadding", "9");
	t->set_attribute("border", "2");
	view->update_now();
	CHECK(computed(view, "c", "padding-top") == "9px");
	CHECK(computed(view, "c", "border-top-style") == "inset");
	CHECK(computed(view, "t", "border-top-width") == "2px");
	CHECK(border_rect_of(view, "c").size.x > 18.0f);
	t->set_attribute("border", "0");
	view->update_now();
	CHECK(computed(view, "c", "border-top-style") == "none");
	t->remove_attribute("cellpadding");
	view->update_now();
	CHECK(computed(view, "c", "padding-top") == "1px");
	// A bgcolor change repaints with the new colour, and an inline style still wins.
	c->set_attribute("bgcolor", "red");
	view->update_now();
	CHECK(computed(view, "c", "background-color") == "rgb(255, 0, 0)");
	c->set_style("background-color", "blue");
	CHECK(computed(view, "c", "background-color") == "rgb(0, 0, 255)");
	// The body's link colour reaches the anchors below it.
	CHECK(computed(view, "l", "color") == "rgb(0, 0, 238)");
	view->get_body()->set_attribute("link", "#00ff00");
	view->update_now();
	CHECK(computed(view, "l", "color") == "rgb(0, 255, 0)");
	view->get_body()->remove_attribute("link");
	view->update_now();
	CHECK(computed(view, "l", "color") == "rgb(0, 0, 238)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][PresAttr] a hint loses to every author rule, even one of specificity zero, and beats the user agent") {
	HtmlView *view = make_view("<style>:where(td){background-color:blue} #b{background-color:green !important}</style>"
							   "<body><table><tr><td id='a' bgcolor='red'>a</td><td id='b' bgcolor='red'>b</td></tr></table><center id='c'>x</center>");
	CHECK(computed(view, "a", "background-color") == "rgb(0, 0, 255)");
	CHECK(computed(view, "b", "background-color") == "rgb(0, 128, 0)");
	HtmlView *plain = make_view("<body><table><tr><th id='a' align='left'>a</th></tr></table>");
	CHECK(computed(plain, "a", "text-align") == "-webkit-left"); // the user agent's th { text-align: center } is below it
	memdelete(plain);
	memdelete(view);
}

TEST_CASE("[HtmlUI][PresAttr] align=center centres a table and a fixed width block, as -webkit-center does") {
	HtmlView *view = make_view("<style>body{margin:0}table{border-spacing:0}td{padding:0}</style>"
							   "<body><div id='d' align='center' style='width:400px'><table id='t'><tr><td style='width:100px;height:10px'></td></tr></table>"
							   "<div id='b' style='width:50px;height:10px'></div></div>"
							   "<center id='c' style='width:400px'><table id='t2'><tr><td style='width:100px;height:10px'></td></tr></table></center>"
							   "<div id='r' align='right' style='width:400px'><table id='t3'><tr><td style='width:100px;height:10px'></td></tr></table></div>"
							   "<div id='l' align='left' style='width:400px'><table id='t4'><tr><td style='width:100px;height:10px'></td></tr></table></div>");
	CHECK(border_rect_of(view, "t").position.x == 150.0f);
	CHECK(border_rect_of(view, "b").position.x == 175.0f);
	CHECK(border_rect_of(view, "t2").position.x == 150.0f);
	CHECK(border_rect_of(view, "t3").position.x == 300.0f);
	CHECK(border_rect_of(view, "t4").position.x == 0.0f);
	memdelete(view);
}

} // namespace TestHtmlUIPresAttr
