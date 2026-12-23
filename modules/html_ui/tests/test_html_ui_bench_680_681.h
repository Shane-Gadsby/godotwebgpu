/**************************************************************************/
/*  test_html_ui_bench_680_681.h                                          */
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

#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_invalidation_sets.h"

// Tasks 680 and 681: the time of the edits and the restyles they are about, for the build queue's bench (a doctest case that does nothing
// unless HTML_UI_BENCH_680_681 is set). It prints one line, BENCH_RESULT {...}, microseconds a repetition, the median of several.

namespace TestHtmlUIBench680681 {

using namespace HtmlUI;
using TestHtmlUIInvalidationSets::FuzzRig;

static double median(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

static String list_page(int p_rows, int p_filler) {
	String h = "<ul id='u'>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<li id='r%d' class='%s'><b>%d</b><i>x</i></li>", i, i % 7 == 0 ? "hot" : "row", i);
	}
	h += "</ul><div id='filler'>";
	for (int i = 0; i < p_filler; i++) {
		h += vformat("<p id='p%d' class='q'><span>x</span></p>", i);
	}
	return h + "</div>";
}

static String card_page(int p_count) {
	String h = "<div id='root'>";
	for (int i = 0; i < p_count / 2; i++) {
		h += vformat("<div id='d%d' class='card%s'><span id='s%d' class='title'>x</span></div>", i, i % 9 == 0 ? " pe" : "", i);
	}
	return h + "</div>";
}

TEST_CASE("[HtmlUI][Bench680681] the edits and restyles of tasks 680 and 681") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_680_681").is_empty()) {
		return;
	}
	double front_edit = 0.0, build_rows = 0.0, cascade_plain = 0.0, cascade_nested = 0.0, cascade_pseudo = 0.0;
	{
		// A row put in front of a list of 2,000 and one taken from the end, in a page of 6,000 elements: the style update that follows.
		FuzzRig r(list_page(2000, 1000), "li.hot { color: #123456; } li { height: 18px; } li b { width: 3px; } .q { margin-left: 2px; }", true, true);
		r.update(true);
		const NodeId u = r.dom.get_element_by_id("u");
		Vector<double> times;
		for (int rep = 0; rep < 41; rep++) {
			const NodeId li = r.dom.create_element("li");
			r.dom.set_attribute(li, "class", "row");
			r.dom.append_child(li, r.dom.create_element("b"));
			const NodeId last = r.dom.get(u).last_child;
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			r.dom.insert_before(u, li, r.dom.get(u).first_child);
			r.dom.remove_child(last);
			r.update();
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0));
			}
			r.dom.destroy_subtree(last);
		}
		front_edit = median(times);
	}
	{
		// 100 rows of 4 elements built in one frame into a page of 3,000 elements.
		FuzzRig r(list_page(0, 1500), "li.row { color: #123456; } .q { margin-left: 2px; } li span { width: 4px; }", true, true);
		r.update(true);
		const NodeId u = r.dom.get_element_by_id("u");
		Vector<double> times;
		for (int rep = 0; rep < 12; rep++) {
			Vector<NodeId> made;
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			for (int i = 0; i < 100; i++) {
				const NodeId row = r.dom.create_element("li");
				r.dom.set_attribute(row, "class", "row");
				r.dom.set_attribute(row, "id", vformat("w%d", i));
				for (int k = 0; k < 3; k++) {
					const NodeId c = r.dom.create_element("span");
					r.dom.set_attribute(c, "class", "cell");
					r.dom.set_attribute(c, "data-k", "1");
					r.dom.append_child(row, c);
				}
				r.dom.append_child(u, row);
				made.push_back(row);
			}
			r.update();
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0));
			}
			for (const NodeId row : made) {
				r.dom.destroy_subtree(row);
			}
			r.update();
		}
		build_rows = median(times);
	}
	const char *sheets[3] = {
		"",
		".card { color: #111111; &:hover { color: #ff0000; } & .title { margin-left: 1px; } &.on { width: 3px; } @media (min-width: 1px) { &:focus { height: 2px; } } .title:hover & { top: 1px; } }",
		".pe::before { content: 'x'; color: #123456; } .pe::after { content: 'y'; } .card::first-line { color: #654321; } .title::before { content: ''; }",
	};
	double *results[3] = { &cascade_plain, &cascade_nested, &cascade_pseudo };
	for (int k = 0; k < 3; k++) {
		// A full cascade of 4,000 elements, every one of them matched and none shared.
		FuzzRig r(card_page(4000), sheets[k], true, false);
		r.update(true);
		Vector<double> times;
		for (int rep = 0; rep < 9; rep++) {
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			r.update(true);
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			if (rep > 0) {
				times.push_back(double(t1 - t0));
			}
		}
		*results[k] = median(times);
	}
	print_line(vformat("BENCH_RESULT {\"b680\":{\"front_edit_us\":%.1f,\"build_rows_us\":%.1f},\"b681\":{\"cascade_plain_us\":%.1f,\"cascade_nested_us\":%.1f,\"cascade_pseudo_us\":%.1f}}", front_edit, build_rows, cascade_plain, cascade_nested, cascade_pseudo));
}

} // namespace TestHtmlUIBench680681
