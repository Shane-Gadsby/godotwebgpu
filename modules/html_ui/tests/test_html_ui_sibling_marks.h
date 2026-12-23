/**************************************************************************/
/*  test_html_ui_sibling_marks.h                                          */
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

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_invalidation_sets.h"

// Task 680: a node that comes or goes restyles only the siblings a selector can see it from, and a page built in one frame is not restyled
// whole because its new nodes logged their attributes. Counts of elements restyled (StyleEngine::get_restyled_element_count()) and of log
// entries; every incremental result is also held against a restyle from scratch.

namespace TestHtmlUISiblingMarks {

using namespace HtmlUI;
using TestHtmlUIInvalidationSets::FuzzRig;

static String rows_html(int p_rows) {
	String h = "<ul id='u'>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<li id='r%d' class='%s'><b>x</b></li>", i, i % 7 == 0 ? "hot" : "row");
	}
	return h + "</ul>";
}

static NodeId new_row(Dom &p_dom, const String &p_id) {
	const NodeId li = p_dom.create_element("li");
	p_dom.set_attribute(li, "id", p_id);
	p_dom.set_attribute(li, "class", "row");
	const NodeId b = p_dom.create_element("b");
	p_dom.append_child(li, b);
	return li;
}

// The elements an edit of a list restyles, on a rig that was styled before it; the same edit on a second page restyled from scratch must
// leave the same styles.
template <typename F>
static uint64_t list_edit(const String &p_css, int p_rows, F p_edit, const String &p_what) {
	const String html = rows_html(p_rows);
	FuzzRig inc(html, p_css, true, true);
	FuzzRig full(html, p_css, true, false);
	inc.update(true);
	full.update(true);
	const uint64_t before = inc.engine.get_restyled_element_count();
	p_edit(inc.dom);
	p_edit(full.dom);
	inc.update();
	full.update(true);
	const uint64_t restyled = inc.engine.get_restyled_element_count() - before;
	const String diff = TestHtmlUIInvalidationSets::compare_fuzz_rigs(inc, full);
	CHECK_MESSAGE(diff.is_empty(), p_what, ": ", diff);
	print_line(vformat("sibling marks: %s: %d restyled", p_what, (int)restyled));
	return restyled;
}

static void remove_first(Dom &p_dom) {
	p_dom.destroy_subtree(p_dom.get_element_by_id("r0"));
}

static void insert_first(Dom &p_dom) {
	const NodeId u = p_dom.get_element_by_id("u");
	p_dom.insert_before(u, new_row(p_dom, "new"), p_dom.get_element_by_id("r0"));
}

static void remove_middle(Dom &p_dom) {
	p_dom.destroy_subtree(p_dom.get_element_by_id("r8"));
}

static void insert_middle(Dom &p_dom) {
	const NodeId u = p_dom.get_element_by_id("u");
	p_dom.insert_before(u, new_row(p_dom, "new"), p_dom.get_element_by_id("r10"));
}

TEST_CASE("[HtmlUI][SiblingMarks] a row put in or taken out of a list no rule reads the position of restyles none of the others") {
	const String css = "li.hot { color: #123456; } li { height: 18px; } li b { width: 3px; }";
	CHECK_MESSAGE(list_edit(css, 500, remove_first, "front remove, no positional rule") <= 2, "front remove");
	CHECK_MESSAGE(list_edit(css, 500, insert_first, "front insert, no positional rule") <= 4, "front insert");
	CHECK_MESSAGE(list_edit(css, 500, remove_middle, "middle remove, no positional rule") <= 2, "middle remove");
	CHECK_MESSAGE(list_edit(css, 500, insert_middle, "middle insert, no positional rule") <= 4, "middle insert");
	// A rule about another kind of element does not count either (the built-in sheet has details > summary:first-of-type).
	CHECK_MESSAGE(list_edit("p:nth-child(odd) { color: #123456; } li { height: 18px; }", 500, remove_first, "positional rule on <p> only") <= 2, "p only");
}

TEST_CASE("[HtmlUI][SiblingMarks] a positional rule restyles the rows it can see the change from, and no more") {
	// Counting from the start: every row after the one that went.
	CHECK_MESSAGE(list_edit("li:nth-child(odd) { color: #123456; }", 500, remove_first, "nth-child(odd), front remove") >= 499, "nth-child");
	CHECK_MESSAGE(list_edit("li:nth-child(odd) { color: #123456; }", 500, remove_middle, "nth-child(odd), middle remove") >= 400, "nth-child middle");
	CHECK_MESSAGE(list_edit("li:first-of-type { color: #123456; }", 500, remove_first, "first-of-type, front remove") >= 1, "first-of-type");
	CHECK_MESSAGE(list_edit(".hot ~ li { color: #123456; }", 500, remove_first, "~ after the first hot row, front remove") >= 1, "~");
	// The neighbour only.
	CHECK_MESSAGE(list_edit("li:first-child { color: #123456; } li:first-child b { width: 5px; }", 500, remove_first, "first-child, front remove") <= 4, "first-child remove");
	CHECK_MESSAGE(list_edit("li:first-child { color: #123456; }", 500, insert_first, "first-child, front insert") <= 5, "first-child insert");
	CHECK_MESSAGE(list_edit("li:last-child { color: #123456; }", 500, remove_middle, "last-child, middle remove") <= 2, "last-child middle");
	CHECK_MESSAGE(list_edit("li:last-child { color: #123456; }", 500, insert_middle, "last-child, middle insert") <= 4, "last-child middle insert");
	CHECK_MESSAGE(list_edit(".hot + li { color: #123456; }", 500, remove_middle, "+, middle remove") <= 2, "+ remove");
	CHECK_MESSAGE(list_edit(".hot + li { color: #123456; } .row + .row + .row { width: 4px; }", 500, insert_middle, "+ chain, middle insert") >= 3, "+ chain");
	CHECK_MESSAGE(list_edit("li:only-child { color: #123456; }", 500, remove_middle, "only-child, middle remove") <= 2, "only-child");
	// Counting from the end: the engine looks at every row.
	list_edit("li:nth-last-child(2) { color: #123456; }", 500, remove_first, "nth-last-child(2), front remove");
	list_edit("li:last-of-type { color: #123456; }", 500, insert_middle, "last-of-type, middle insert");
	// Inside :not(), :is() and :has(), and with no key to say which rows.
	list_edit(":not(:first-child) { color: #123456; }", 500, remove_first, "unkeyed :not(:first-child)");
	list_edit("li:is(:nth-child(3), .hot) { color: #123456; }", 500, remove_first, "li:is(:nth-child(3), .hot)");
	list_edit("ul:has(> li:first-child.hot) { color: #123456; }", 500, remove_first, "ul:has(> li:first-child.hot)");
	list_edit(".hot:has(+ .row) { color: #123456; }", 500, remove_middle, ".hot:has(+ .row)");
	list_edit("li:nth-child(2 of .hot) { color: #123456; }", 500, remove_first, "nth-child(2 of .hot)");
}

TEST_CASE("[HtmlUI][SiblingMarks] a parent that gains its first child or loses its last is restyled for :empty, and no other parent is") {
	const String html = "<div id='a'></div><div id='b'><i id='bi'></i></div><section id='s'></section><p id='c'>x</p>";
	const String css = "div:empty { width: 5px; } #s:empty { height: 7px; } section { margin-left: 1px; }";
	FuzzRig inc(html, css, true, true);
	FuzzRig full(html, css, true, false);
	inc.update(true);
	full.update(true);
	for (FuzzRig *rig : { &inc, &full }) {
		rig->dom.append_child(rig->dom.get_element_by_id("a"), rig->dom.create_element("b"));
		rig->dom.destroy_subtree(rig->dom.get_element_by_id("bi"));
		rig->dom.append_child(rig->dom.get_element_by_id("s"), rig->dom.create_element("b"));
	}
	inc.update();
	full.update(true);
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(inc, full).is_empty());
	CHECK(inc.engine.get_computed_value_text(inc.dom, inc.result, inc.dom.get_element_by_id("a"), StringName("width")) != "5px");
	CHECK(inc.engine.get_computed_value_text(inc.dom, inc.result, inc.dom.get_element_by_id("b"), StringName("width")) == "5px");
	CHECK(inc.engine.get_computed_value_text(inc.dom, inc.result, inc.dom.get_element_by_id("s"), StringName("height")) != "7px");
}

TEST_CASE("[HtmlUI][SiblingMarks] a node built in one frame logs nothing until it is in the page, and a long list does not restyle the page") {
	Dom dom;
	html_parse_document("<html><body><ul id='u'></ul></body></html>", dom);
	dom.clear_style_invalidations();
	const NodeId li = dom.create_element("li");
	dom.set_attribute(li, "class", "row");
	dom.set_attribute(li, "id", "x");
	dom.set_attribute(li, "data-a", "1");
	const NodeId b = dom.create_element("b");
	dom.set_attribute(b, "class", "c d");
	dom.append_child(li, b);
	CHECK_MESSAGE(dom.get_style_invalidations().size() == 0, "log entries for a row that is not in the page: ", (int)dom.get_style_invalidations().size());

	String html = "<div>";
	for (int i = 0; i < 2000; i++) {
		html += vformat("<p id='p%d' class='q'></p>", i);
	}
	html += "</div><ul id='u'></ul>";
	const String css = "li.row { color: #123456; } .q { height: 3px; }";
	FuzzRig inc(html, css, true, true);
	FuzzRig full(html, css, true, false);
	inc.update(true);
	full.update(true);
	const uint64_t before = inc.engine.get_restyled_element_count();
	for (FuzzRig *rig : { &inc, &full }) {
		const NodeId u = rig->dom.get_element_by_id("u");
		for (int i = 0; i < 200; i++) {
			const NodeId row = rig->dom.create_element("li");
			rig->dom.set_attribute(row, "class", "row");
			rig->dom.set_attribute(row, "id", vformat("w%d", i));
			for (int k = 0; k < 3; k++) {
				const NodeId c = rig->dom.create_element("span");
				rig->dom.set_attribute(c, "class", "cell");
				rig->dom.set_attribute(c, "data-k", "1");
				rig->dom.append_child(row, c);
			}
			rig->dom.append_child(u, row);
		}
	}
	inc.update();
	full.update(true);
	const uint64_t restyled = inc.engine.get_restyled_element_count() - before;
	print_line(vformat("sibling marks: %d elements restyled for 200 new rows of 4 elements on a page of 2,000", (int)restyled));
	CHECK_MESSAGE(restyled < 1200, "elements restyled for 200 new rows of 4 elements on a page of 2,000: ", (int)restyled);
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(inc, full).is_empty());
	CHECK(inc.engine.get_restyled_element_count() > before);
}

} // namespace TestHtmlUISiblingMarks
