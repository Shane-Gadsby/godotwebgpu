/**************************************************************************/
/*  test_html_ui_bench_771.h                                              */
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
#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 771: what a changed custom property costs a page, with the chained maps and the skipped subtrees (HTML_UI_BENCH_771=new) and with
// neither (=old: every map a flat copy, every element below the change visited). A doctest case that does nothing unless the variable is set,
// so one binary gives both variants (the build queue sets it from BQ_VARIANT). Medians of update_now() in microseconds, printed as BENCH_RESULT.

namespace TestHtmlUIBench771 {

using namespace HtmlUI;

static double median(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

// A HUD: a root with p_theme variables, p_cards panels of three elements each (p_declare: each declares a custom property of its own, as a hover
// or state tint does) and five labels that read --hp.
static String page(int p_theme, int p_cards, bool p_declare) {
	String vars;
	for (int i = 0; i < p_theme; i++) {
		vars += vformat("--t%d:%d;", i, i);
	}
	String html = "<style>body{margin:0} :root{--hp:100;" + vars + "} .card{height:6px;padding:1px;background:#246} .card span{color:var(--t1)} .label{width:calc(var(--hp) * 1px)} .card b{color:#eee}</style><div id='root'>";
	for (int i = 0; i < p_cards; i++) {
		html += vformat("<div class='card' %s><span>item %d</span><b>b</b></div>", p_declare ? vformat("style='--own:%d'", i % 7) : String(), i);
	}
	for (int i = 0; i < 5; i++) {
		html += "<p class='label'>label</p>";
	}
	return html + "</div>";
}

static HtmlView *make(const String &p_html, bool p_new) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(800, 600));
	view->get_style_engine().set_chained_custom_maps_for_test(p_new);
	view->get_style_engine().set_skip_custom_subtrees_for_test(p_new);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

// The median time of an update that follows a write of p_count custom properties on the root.
static double write_time(HtmlView *p_view, int p_writes, int p_count) {
	Vector<double> times;
	Ref<HtmlElement> root = p_view->get_element_by_id("root");
	for (int i = 0; i < p_writes; i++) {
		for (int k = 0; k < p_count; k++) {
			root->set_style(k == 0 ? String("--hp") : vformat("--t%d", k + 1), itos(i % 100 + k + 1));
		}
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		p_view->update_now();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		if (i >= 5) {
			times.push_back(double(t1 - t0));
		}
	}
	return median(times);
}

TEST_CASE("[HtmlUI][Bench771] what a changed custom property costs a page (task 771)") {
	const String mode = OS::get_singleton()->get_environment("HTML_UI_BENCH_771");
	if (mode.is_empty()) {
		return;
	}
	const bool is_new = mode == "new";
	// A value written every frame, on a page of 2,400 elements that declare nothing.
	HtmlView *plain = make(page(10, 800, false), is_new);
	const double hp = write_time(plain, 45, 1);
	memdelete(plain);
	// A theme switch (three variables) on a page of 2,400 elements whose panels each declare a variable, over a hundred theme variables.
	HtmlView *themed = make(page(100, 800, true), is_new);
	const double theme = write_time(themed, 45, 3);
	const StyleEngine::CustomMapStats stats = themed->get_style_engine().get_custom_map_stats(themed->get_dom(), themed->get_style_result());
	memdelete(themed);
	// The first update of that page: the maps its elements build.
	Vector<double> loads;
	for (int i = 0; i < 9; i++) {
		HtmlView *view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(800, 600));
		view->get_style_engine().set_chained_custom_maps_for_test(is_new);
		view->get_style_engine().set_skip_custom_subtrees_for_test(is_new);
		view->load_html_string(page(100, 800, true));
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		if (i > 0) {
			loads.push_back(double(t1 - t0));
		}
		memdelete(view);
	}
	const double load = median(loads);
	print_line(vformat("BENCH_RESULT {\"b771\":{\"hp_us\":%.1f,\"theme_us\":%.1f,\"load_us\":%.1f,\"map_entries\":%d,\"maps\":%d}}", hp, theme, load, (int64_t)stats.entries, (int64_t)stats.maps));
}

} // namespace TestHtmlUIBench771
