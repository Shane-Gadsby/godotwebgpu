/**************************************************************************/
/*  test_html_ui_scale_has.h                                              */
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
#include "modules/html_ui/tests/test_html_ui_style_sharing.h"

// :has() at scale (task 624): the invalidation looks at a number of anchors in proportion to the siblings and not to their square (a count,
// StyleEngine::get_has_invalidation_steps()), and finds the same anchors.

namespace TestHtmlUIScaleHas {

using namespace HtmlUI;
using TestHtmlUIStyleSharing::Rig;

static String prop(Rig &p_rig, const String &p_id, const String &p_property) {
	return p_rig.engine.get_computed_value_text(p_rig.dom, p_rig.result, p_rig.dom.get_element_by_id(StringName(p_id)), StringName(p_property));
}

// n items in one list; each is given the class `x` (a sibling relation reads it from every item in front), then n more are appended.
static uint64_t invalidation_steps_for(int p_count) {
	String html = "<ul id='u'>";
	for (int i = 0; i < p_count; i++) {
		html += vformat("<li id='i%d' class='a'></li>", i);
	}
	html += "</ul>";
	Rig r(html, "li:has(~ .x) { color: #123456; } li:has(+ .x ~ .y) { width: 3px; } li:has(> .x) { height: 4px; }", true);
	r.update(true);
	const uint64_t before = r.engine.get_has_invalidation_steps();
	for (int i = 0; i < p_count; i++) {
		r.dom.set_attribute(r.dom.get_element_by_id(vformat("i%d", i)), "class", "a x");
	}
	r.update();
	const NodeId list = r.dom.get_element_by_id("u");
	for (int i = 0; i < p_count; i++) {
		r.dom.append_child(list, r.dom.create_element("li"));
	}
	r.update();
	return r.engine.get_has_invalidation_steps() - before;
}

TEST_CASE("[HtmlUI][Scale][Has] a :has() that reads siblings invalidates in proportion to the siblings changed, not to their square") {
	// (The Dom keeps 1,024 changes between two updates, past that the page restyles whole: the edits stay under it.)
	const uint64_t small = invalidation_steps_for(200);
	const uint64_t big = invalidation_steps_for(800);
	CHECK_MESSAGE(small > 0, "the edits reached the :has()");
	// 4 times the items: 4 times the steps when linear, 16 times when quadratic.
	CHECK_MESSAGE(big <= small * 6, "anchors looked at for 400 changes (200 items) ", (int)small, ", for 1600 (800 items) ", (int)big);
}

static const char *HAS_EDIT_HTML = "<ul id='u'><li id='a'></li><li id='b'><i></i></li><li id='c' class='x'></li><li id='d'></li><li id='e'><b class='y'></b></li><li id='f' class='x'></li></ul>";

static void edit_has_page(Dom &d, int p_step) {
	switch (p_step) {
		case 0:
			d.set_attribute(d.get_element_by_id("a"), "class", "x");
			d.set_attribute(d.get_element_by_id("b"), "class", "x");
			break;
		case 1:
			d.set_attribute(d.get_element_by_id("c"), "class", "");
			break;
		case 2: {
			const NodeId n = d.create_element("li");
			d.set_attribute(n, "class", "x");
			d.insert_before(d.get_element_by_id("u"), n, d.get_element_by_id("d"));
			d.append_child(d.get_element_by_id("d"), d.create_element("b"));
		} break;
		case 3:
			d.destroy_subtree(d.get_element_by_id("f"));
			break;
		default:
			d.set_attribute(d.get_element_by_id("e"), "class", "x y");
			break;
	}
}

TEST_CASE("[HtmlUI][Scale][Has] the anchors found by the invalidation are the same: the incremental restyle equals a full one") {
	const String css = "li:has(~ .x) { color: #123456; } li:has(+ .x ~ .y) { width: 3px; } li:has(> .x) { height: 4px; } li:has(~ .x ~ .x) { opacity: 0.5; } li:has(> .y) { margin-left: 7px; }";
	Rig inc(HAS_EDIT_HTML, css, true);
	inc.update(true);
	for (int step = 0; step < 5; step++) {
		edit_has_page(inc.dom, step);
		inc.update();
		Rig full(HAS_EDIT_HTML, css, true);
		for (int s = 0; s <= step; s++) {
			edit_has_page(full.dom, s);
		}
		full.update(true);
		for (const char *id : { "a", "b", "c", "d", "e" }) {
			for (const char *p : { "color", "width", "height", "opacity", "margin-left" }) {
				CHECK_MESSAGE(prop(inc, id, p) == prop(full, id, p), "step ", step, " ", id, " ", p);
			}
		}
	}
}

} // namespace TestHtmlUIScaleHas
