/**************************************************************************/
/*  test_html_ui_bench_699.h                                              */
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

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 699: the time to lay a page out again from nothing, as a layout box gets smaller (a doctest case that does nothing unless HTML_UI_BENCH_699 is
// set). Three pages: 1,000 plain blocks, 300 flex rows and a page that uses a little of everything. A view of each is made and laid out, then its
// width is changed back and forth, which lays the whole page out again each time, and the median of those layouts is printed in microseconds
// (BENCH_RESULT), beside the first layout of a new view and one edit of a text.

namespace TestHtmlUIBench699 {

using namespace HtmlUI;

static double median(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

static String plain_page() {
	String page = "<style>body{margin:0} .r{height:6px;background:#8ab;border:1px solid #345}</style>";
	for (int i = 0; i < 1000; i++) {
		page += "<div class=r>x</div>";
	}
	return page;
}

static String rows_page() {
	String page = "<style>body{margin:0;font:14px sans-serif} .row{height:22px;display:flex;gap:4px;background:#223} .row b{width:60px;color:#fc0} .row i{opacity:.8}</style><div id=l>";
	for (int i = 0; i < 300; i++) {
		page += vformat("<div class=row><b>%d</b><i>item %d</i><span>score</span></div>", i, i);
	}
	return page + "</div>";
}

static String everything_page() {
	String page = "<style>body{margin:0;font:14px sans-serif} .g{display:grid;grid-template-columns:repeat(4,60px);gap:2px} table{border-collapse:collapse} td{border:1px solid #000;padding:2px} .s{position:sticky;top:0} .a{position:absolute;left:3px;top:4px} .m{column-count:2;width:300px} .sc{height:40px;overflow:auto}</style>";
	for (int i = 0; i < 40; i++) {
		page += vformat("<ul><li>one %d</li><li>two <b>bold</b> <i>italic</i></li></ul>", i);
		page += "<div class=g><div>a</div><div>b</div><div>c</div><div>d</div><div>e</div><div>f</div></div>";
		page += "<table><tr><td>1</td><td>2</td><td>3</td></tr><tr><td>4</td><td>5</td><td>6</td></tr></table>";
		page += "<div class=m><p>Some words that wrap over the two columns of this block, again and again.</p></div>";
		page += "<div class=sc><p>scrolled</p><p>text</p><p>more</p></div><div class=s>sticky</div><div style='position:relative;left:2px'>rel<span class=a>abs</span></div>";
		page += "<ruby>base<rt>ann</rt></ruby> <input value=x> <button>b</button><p id=t" + itos(i) + ">edit me</p>";
	}
	return page;
}

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(800, 600));
	view->load_html_string(p_html);
	return view;
}

struct Times {
	double first = 0.0;
	double relayout = 0.0;
	double edit = 0.0;
};

static Times measure(const String &p_html, int p_reps) {
	Times out;
	Vector<double> firsts;
	for (int rep = 0; rep < p_reps; rep++) {
		HtmlView *view = make_view(p_html);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		if (rep > 0) {
			firsts.push_back(double(t1 - t0));
		}
		memdelete(view);
	}
	out.first = median(firsts);
	HtmlView *view = make_view(p_html);
	view->update_now();
	Vector<double> relayouts;
	for (int i = 0; i < p_reps * 3; i++) {
		view->set_size(Size2(i % 2 == 0 ? 640 : 800, 600));
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		if (i >= 4) {
			relayouts.push_back(double(t1 - t0));
		}
	}
	out.relayout = median(relayouts);
	Vector<double> edits;
	for (int i = 0; i < p_reps * 3; i++) {
		Ref<HtmlElement> el = view->get_element_by_id("t12");
		if (el.is_null()) {
			el = view->get_element_by_id("l");
		}
		if (el.is_null()) {
			break;
		}
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		el->set_text_content(i % 2 == 0 ? "a longer line of text" : "short");
		view->update_now();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		if (i >= 4) {
			edits.push_back(double(t1 - t0));
		}
	}
	if (!edits.is_empty()) {
		out.edit = median(edits);
	}
	memdelete(view);
	return out;
}

TEST_CASE("[HtmlUI][Bench699] laying a page out with a small box (task 699)") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_699").is_empty()) {
		return;
	}
	const Times plain = measure(plain_page(), 15);
	const Times rows = measure(rows_page(), 15);
	const Times all = measure(everything_page(), 15);
	print_line(vformat("BENCH_RESULT {\"b699\":{\"plain_first_us\":%.1f,\"plain_relayout_us\":%.1f,\"rows_first_us\":%.1f,\"rows_relayout_us\":%.1f,\"all_first_us\":%.1f,\"all_relayout_us\":%.1f,\"all_edit_us\":%.1f}}",
			plain.first, plain.relayout, rows.first, rows.relayout, all.first, all.relayout, all.edit));
}

} // namespace TestHtmlUIBench699
