/**************************************************************************/
/*  test_html_ui_scale_nth.h                                              */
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

#include "core/math/random_pcg.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style_sharing.h"

// Position selectors on long lists (task 624): :nth-of-type(), :nth-last-of-type(), :first-of-type, :last-of-type and :only-of-type take
// the position of an element among the siblings of its type from a cache the Dom keeps for the pass, not from a walk per element, so the
// siblings looked at grow with the list and not with its square. A count of siblings visited (Dom::get_sibling_scan_steps()), never a time.

namespace TestHtmlUIScaleNth {

using namespace HtmlUI;
using TestHtmlUIStyleSharing::Rig;

// n list items, a <b> after every third one: the type position of item k is k + 1 whatever the <b> are.
static String items(int p_count) {
	String h = "<ul id='u'>";
	for (int i = 0; i < p_count; i++) {
		h += vformat("<li id='i%d'>x</li>", i);
		if (i % 3 == 2) {
			h += "<b></b>";
		}
	}
	return h + "</ul>";
}

static const char *NTH_CSS = "li:nth-of-type(3n+1) { width: 11px; } li:nth-last-of-type(4n+2) { height: 12px; } li:first-of-type { color: #010101; } "
							 "li:last-of-type { color: #020202; } li:only-of-type { color: #030303; } li:nth-of-type(odd) { opacity: 0.5; } b:nth-of-type(2n) { width: 7px; }";

static uint64_t scan_steps_for(int p_count, Rig **r_rig = nullptr) {
	Rig *r = memnew(Rig(items(p_count), NTH_CSS, true));
	r->update(true);
	const uint64_t steps = r->dom.get_sibling_scan_steps();
	if (r_rig) {
		*r_rig = r;
	} else {
		memdelete(r);
	}
	return steps;
}

static String prop(Rig &p_rig, const String &p_id, const String &p_property) {
	return p_rig.engine.get_computed_value_text(p_rig.dom, p_rig.result, p_rig.dom.get_element_by_id(StringName(p_id)), StringName(p_property));
}

TEST_CASE("[HtmlUI][Scale][Nth] :nth-of-type and the other position selectors on a long list visit siblings in proportion to the list") {
	const uint64_t small = scan_steps_for(250);
	const uint64_t big = scan_steps_for(4000);
	CHECK_MESSAGE(small > 0, "the page asked for positions");
	// 16 times the items: 16 times the steps when linear (a bit more for the walk of the <b>), 256 times when quadratic.
	CHECK_MESSAGE(big <= small * 24, "siblings visited for 250 items ", (int)small, ", for 4000 ", (int)big);
}

TEST_CASE("[HtmlUI][Scale][Nth] the type position comes out the same: every item, from the start and from the end") {
	const int n = 300;
	Rig *r = nullptr;
	scan_steps_for(n, &r);
	for (int k = 0; k < n; k++) {
		const String id = vformat("i%d", k);
		const int from_start = k + 1;
		const int from_end = n - k;
		CHECK_MESSAGE(prop(*r, id, "width") == (from_start % 3 == 1 ? "11px" : "auto"), id, " width");
		CHECK_MESSAGE(prop(*r, id, "height") == (from_end % 4 == 2 ? "12px" : "auto"), id, " height");
		CHECK_MESSAGE(prop(*r, id, "opacity") == (from_start % 2 == 1 ? "0.5" : "1"), id, " opacity");
		const String color = k == 0 ? "rgb(1, 1, 1)" : (k == n - 1 ? "rgb(2, 2, 2)" : "rgb(0, 0, 0)");
		CHECK_MESSAGE(prop(*r, id, "color") == color, id, " color");
	}
	memdelete(r);
}

// The same questions asked of a document that is edited between them: the positions follow the edit.
TEST_CASE("[HtmlUI][Scale][Nth] the cache follows inserts, removals and a sibling of another type") {
	Rig r("<div id='d'><p id='a'></p><i id='x'></i><p id='b'></p><p id='c'></p></div>", "p:nth-of-type(2) { width: 5px; } p:first-of-type { height: 6px; } p:last-of-type { color: #010203; } p:only-of-type { margin-left: 3px; }", true);
	r.update(true);
	CHECK(prop(r, "b", "width") == "5px");
	CHECK(prop(r, "a", "height") == "6px");
	CHECK(prop(r, "c", "color") == "rgb(1, 2, 3)");
	CHECK(prop(r, "a", "margin-left") == "0px");
	// An <i> between changes nothing for the <p>, a <p> in front shifts them.
	const NodeId front = r.dom.create_element("p");
	r.dom.set_attribute(front, "id", "f");
	r.dom.insert_before(r.dom.get_element_by_id("d"), front, r.dom.get_element_by_id("a"));
	r.update();
	CHECK(prop(r, "a", "width") == "5px");
	CHECK(prop(r, "b", "width") == "auto");
	CHECK(prop(r, "f", "height") == "6px");
	CHECK(prop(r, "a", "height") == "auto");
	r.dom.destroy_subtree(r.dom.get_element_by_id("a"));
	r.dom.destroy_subtree(r.dom.get_element_by_id("b"));
	r.update();
	CHECK(prop(r, "c", "width") == "5px");
	r.dom.destroy_subtree(front);
	r.update();
	CHECK(prop(r, "c", "margin-left") == "3px");
	CHECK(prop(r, "c", "height") == "6px");
	CHECK(prop(r, "c", "width") == "auto");
}

// The cache against a plain count, on random lists of several tags with text between them.
TEST_CASE("[HtmlUI][Scale][Nth] random lists: the position among the siblings of the type is the one counted by hand") {
	RandomPCG rng(624);
	const char *tags[] = { "p", "b", "i" };
	for (int round = 0; round < 12; round++) {
		String html = "<div id='root'>";
		const int count = 1 + rng.rand() % 40;
		Vector<int> kinds;
		for (int i = 0; i < count; i++) {
			const int k = rng.rand() % 3;
			kinds.push_back(k);
			html += vformat("%s<%s id='e%d'></%s>", rng.rand() % 3 == 0 ? "t" : "", tags[k], i, tags[k]);
		}
		html += "</div>";
		const String css = "p:nth-of-type(2n+1) { width: 3px; } p:nth-last-of-type(3) { height: 4px; } b:first-of-type { color: #010101; } b:last-of-type { opacity: 0.25; } i:only-of-type { margin-left: 9px; } i:nth-of-type(-n+2) { margin-top: 2px; }";
		Rig r(html, css, true);
		r.update(true);
		int seen[3] = { 0, 0, 0 };
		int total[3] = { 0, 0, 0 };
		for (int k : kinds) {
			total[k]++;
		}
		for (int i = 0; i < count; i++) {
			const int k = kinds[i];
			const int pos = ++seen[k];
			const int end = total[k] - pos + 1;
			const String id = vformat("e%d", i);
			if (k == 0) {
				CHECK_MESSAGE(prop(r, id, "width") == (pos % 2 == 1 ? "3px" : "auto"), "round ", round, " ", id);
				CHECK_MESSAGE(prop(r, id, "height") == (end == 3 ? "4px" : "auto"), "round ", round, " ", id);
			} else if (k == 1) {
				CHECK_MESSAGE(prop(r, id, "color") == (pos == 1 ? "rgb(1, 1, 1)" : "rgb(0, 0, 0)"), "round ", round, " ", id);
				CHECK_MESSAGE(prop(r, id, "opacity") == (end == 1 ? "0.25" : "1"), "round ", round, " ", id);
			} else {
				CHECK_MESSAGE(prop(r, id, "margin-left") == (total[k] == 1 ? "9px" : "0px"), "round ", round, " ", id);
				CHECK_MESSAGE(prop(r, id, "margin-top") == (pos <= 2 ? "2px" : "0px"), "round ", round, " ", id);
			}
		}
	}
}

} // namespace TestHtmlUIScaleNth
