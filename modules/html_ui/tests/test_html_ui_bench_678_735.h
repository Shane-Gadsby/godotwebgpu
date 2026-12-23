/**************************************************************************/
/*  test_html_ui_bench_678_735.h                                          */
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

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_invalidation_sets.h"

// Tasks 678 and 735: the time of the restyles they are about, for the build queue's bench (a doctest case that does nothing unless
// HTML_UI_BENCH_678_735 is set to `before` or `after`). It prints one line, BENCH_RESULT {...}, microseconds a repetition, the median of several.
// `before` is this binary with the old ways switched on (every declaration parsed for every element, every longhand looked at, the selector
// pass off, the colour names found by a scan): the same code, so nothing but the change is compared.

namespace TestHtmlUIBench678735 {

using namespace HtmlUI;
using TestHtmlUIInvalidationSets::FuzzRig;

static double median(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

static const char *PAGE_CSS =
		".row { display: flex; width: 120px; padding-left: 3px; margin-top: 2%; color: #345678; background-color: rgba(10, 20, 30, 0.5); "
		"box-shadow: 0 0 2px red, inset 0 0 1px #000; font-family: Arial, sans-serif; transition: opacity 1s ease, color 2s linear; "
		"border-top-width: 2px; border-top-style: solid; border-top-color: #123456; opacity: 0.8; grid-template-columns: repeat(2, 1fr); "
		"transform: translate(5px, 6px) rotate(3deg); filter: blur(1px); }\n"
		".row.on { background-color: #abcdef; border-top-color: #fedcba; width: 90px; }\n"
		".row .t { margin-left: 1em; padding-top: var(--p, 4px); border-bottom-color: currentcolor; width: calc(50% - 2em); height: 11px; text-align: center; }\n";

static String page(int p_rows) {
	String h = "<div id='root'>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div id='r%d' class='row k%d'><span class='t'>x</span><b>y</b></div>", i, i % 7);
	}
	return h + "</div>";
}

static String nest(int p_depth) {
	String h;
	for (int i = 0; i < p_depth; i++) {
		h += vformat("<div id='d%d' class='n'><p>t</p><i>u</i>", i);
	}
	for (int i = 0; i < p_depth; i++) {
		h += "</div>";
	}
	return h;
}

static String list(int p_count) {
	String h = "<ul id='u'>";
	for (int i = 0; i < p_count; i++) {
		h += vformat("<li id='l%d' class='%s'>x</li>", i, i % 3 == 0 ? "hot" : "cold");
	}
	return h + "</ul>";
}

static void configure(FuzzRig &p_rig, bool p_after) {
	p_rig.engine.set_prepared_values_for_test(p_after);
	p_rig.engine.set_visit_every_longhand_for_test(!p_after);
}

TEST_CASE("[HtmlUI][Bench678735] the restyles of tasks 678 and 735") {
	const String mode = OS::get_singleton()->get_environment("HTML_UI_BENCH_678_735");
	if (mode.is_empty()) {
		return;
	}
	const bool after = mode == "after";
	css_selector_pass_set_enabled(after);
	const int repetitions = 7;
	Vector<double> first, toggle, has, nth, names;
	for (int rep = 0; rep < repetitions; rep++) {
		{
			// A page of 3,000 elements whose rows share a rule's declarations: a full restyle, with no style sharing.
			FuzzRig r(page(1000), PAGE_CSS, true, false);
			configure(r, after);
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			r.update(true); // the index is made and every element computed
			first.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
			// A class on 300 rows that gives them other values for the same properties, then taken off again.
			const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
			for (int i = 0; i < 300; i++) {
				r.dom.set_attribute(r.dom.get_element_by_id(StringName(vformat("r%d", i))), "class", vformat("row on k%d", i % 7));
			}
			r.update();
			for (int i = 0; i < 300; i++) {
				r.dom.set_attribute(r.dom.get_element_by_id(StringName(vformat("r%d", i))), "class", vformat("row k%d", i % 7));
			}
			r.update();
			toggle.push_back(double(OS::get_singleton()->get_ticks_usec() - t2));
		}
		{
			// 150 nested anchors with nothing to find, as a tree of folders or menus is.
			FuzzRig r(nest(150), ".n:has(.hot) { color: #ff0000; } .n:has(> p + .n .cold) { width: 5px; }", true, false);
			configure(r, after);
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			r.update(true);
			has.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
		}
		{
			// 2,000 items and rules that count the items of one kind.
			FuzzRig r(list(2000), "li:nth-child(2n of .hot) { color: #ff0000; } li:nth-last-child(3 of .hot) { width: 7px; } li:nth-child(odd of .cold) { height: 3px; }", true, false);
			configure(r, after);
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			r.update(true);
			nth.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
		}
		{
			// 30,000 colour names, as a sheet and its restyles ask them.
			const Vector<String> all = css_get_named_color_names();
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			int found = 0;
			Color c;
			for (int i = 0; i < 30000; i++) {
				const String &n = all[i % all.size()];
				found += after ? css_named_color(n, c) : css_named_color_by_scan(n, c);
			}
			names.push_back(double(OS::get_singleton()->get_ticks_usec() - t0) + (found < 0 ? 1.0 : 0.0));
		}
	}
	print_line(vformat("BENCH_RESULT {\"b678\":{\"first_update_us\":%f,\"class_toggle_us\":%f,\"names_us\":%f},\"b735\":{\"nested_has_us\":%f,\"nth_of_us\":%f}}",
			median(first), median(toggle), median(names), median(has), median(nth)));
}

} // namespace TestHtmlUIBench678735
