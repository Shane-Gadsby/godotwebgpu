/**************************************************************************/
/*  test_html_ui_layout_perf.h                                            */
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

#include "modules/html_ui/tests/test_html_ui_perf.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// What the layout prerequisites for the optimisation task (board task 203) cost, measured through HtmlView::update_now(): a viewport
// change, and a child added to or taken from a big owner. Prints the numbers when HTML_UI_PERF=1 (medians, milliseconds, native thread).

namespace TestHtmlUILayoutPerf {

using namespace HtmlUI;
using TestHtmlUIPerf::Sample;

struct Row {
	double total = 0, style = 0, layout = 0, other = 0;
};

static double ms(const Dictionary &p_d, const char *p_key) {
	return double((int64_t)p_d[p_key]) / 1000.0;
}

// Runs p_step before each of p_runs updates and takes the median of each stage.
template <typename F>
static Row measure(HtmlView *p_view, int p_runs, F p_step) {
	LocalVector<double> total, style, layout, other;
	for (int i = 0; i < p_runs + 4; i++) {
		p_step(i);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		p_view->update_now();
		const double t = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
		if (i < 4) {
			continue;
		}
		const Dictionary d = p_view->get_update_timings();
		const double listed = ms(d, "sheets") + ms(d, "style") + ms(d, "layout") + ms(d, "display_list") + ms(d, "paint");
		total.push_back(t);
		style.push_back(ms(d, "style"));
		layout.push_back(ms(d, "layout"));
		other.push_back(t - listed);
	}
	Row r;
	r.total = Sample::median(total);
	r.style = Sample::median(style);
	r.layout = Sample::median(layout);
	r.other = Sample::median(other);
	return r;
}

static void print_row(const String &p_what, const Row &p_r) {
	print_line(vformat("| %-58s | %7.3f | %7.3f | %7.3f | %7.3f |", p_what, p_r.total, p_r.style, p_r.layout, p_r.other));
}

struct PageSpec {
	const char *name;
	String html;
	String css;
};

static HtmlView *load_page(const PageSpec &p_page, bool p_min_size = true) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(1280, 720));
	view->set_content_minimum_size(p_min_size);
	view->add_stylesheet_string(p_page.css);
	view->load_html_string(p_page.html);
	view->update_now();
	if (p_min_size) {
		(void)view->get_combined_minimum_size();
	}
	return view;
}

static Vector<PageSpec> perf_pages() {
	Vector<PageSpec> pages;
	PageSpec game;
	game.name = "game UI";
	game.html = "<html><body>" + TestHtmlUIPerf::build_html() + "</body></html>";
	game.css = TestHtmlUIPerf::build_css().replace("PerfInter", "sans-serif");
	pages.push_back(game);
	PageSpec list;
	list.name = "2,000 row list";
	list.html = "<html><body>" + TestHtmlUIPerf::build_list_html(2000) + "</body></html>";
	list.css = TestHtmlUIPerf::build_list_css().replace("PerfInter", "sans-serif");
	pages.push_back(list);
	return pages;
}

TEST_CASE("[HtmlUI][Perf][LayoutPrereq] a viewport change") {
	const bool print = OS::get_singleton()->get_environment("HTML_UI_PERF") == "1";
	const int RUNS = print ? 30 : 2;
	if (print) {
		print_line("");
		print_line("html_ui perf, viewport change (HtmlView::update_now after set_size), median ms");
		print_line("| page                                                       |   total |   style |  layout |   other |");
	}
	Vector<PageSpec> pages = perf_pages();
	for (const PageSpec &pg : pages) {
		for (int mode = 0; mode < 2; mode++) {
			HtmlView *view = load_page(pg, mode == 0);
			const Row r = measure(view, RUNS, [&](int i) { view->set_size((i & 1) == 0 ? Size2(1281, 720) : Size2(1280, 720)); });
			if (print) {
				print_row(String(pg.name) + (mode == 0 ? ", min size measured" : ", min size off"), r);
			}
			CHECK(r.total > 0.0);
			memdelete(view);
		}
	}
}

TEST_CASE("[HtmlUI][Perf][LayoutPrereq] a child added to and taken from a big owner") {
	const bool print = OS::get_singleton()->get_environment("HTML_UI_PERF") == "1";
	const int RUNS = print ? 30 : 2;
	if (print) {
		print_line("");
		print_line("html_ui perf, owner edits (HtmlView::update_now), median ms");
		print_line("| edit                                                       |   total |   style |  layout |   other |");
	}
	{
		// 100 rows of the game UI: a div appended to the list, then removed again.
		HtmlView *view = load_page(perf_pages()[0]);
		Ref<HtmlElement> list = view->get_element_by_id("list");
		Ref<HtmlElement> added;
		const Row add = measure(view, RUNS, [&](int i) {
			if ((i & 1) == 0) {
				added = view->create_element("div");
				added->set_attribute("class", "row");
				added->set_text_content("a new quest");
				list->append_child(added);
			} else {
				added->remove();
			}
		});
		if (print) {
			print_row("game UI, a row appended to the 100 row list / removed", add);
		}
		CHECK(add.total > 0.0);
		memdelete(view);
	}
	{
		// 2,000 list items: one appended to the <ul> and removed again; one hidden and shown (the control that already rebuilds alone).
		HtmlView *view = load_page(perf_pages()[1]);
		Ref<HtmlElement> list = view->get_element_by_id("board");
		Ref<HtmlElement> added;
		const Row add = measure(view, RUNS, [&](int i) {
			if ((i & 1) == 0) {
				added = view->create_element("li");
				added->set_attribute("class", "entry");
				added->set_text_content("a new entry");
				list->append_child(added);
			} else {
				added->remove();
			}
		});
		Ref<HtmlElement> row = view->get_element_by_id("e1500");
		const Row hide = measure(view, RUNS, [&](int i) { row->set_attribute("class", (i & 1) == 0 ? "entry gone" : "entry"); });
		Ref<HtmlElement> mid = view->get_element_by_id("e1000");
		const Row edit = measure(view, RUNS, [&](int i) { mid->set_attribute("class", (i & 1) == 0 ? "entry tall" : "entry"); });
		if (print) {
			print_row("2,000 row list, an <li> appended to the <ul> / removed", add);
			print_row("2,000 row list, row 1500 hidden / shown (control)", hide);
			print_row("2,000 row list, row 1000 taller / back (control)", edit);
		}
		CHECK(add.total > 0.0);
		memdelete(view);
	}
}

} // namespace TestHtmlUILayoutPerf
