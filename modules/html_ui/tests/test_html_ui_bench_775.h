/**************************************************************************/
/*  test_html_ui_bench_775.h                                              */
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

#include "core/os/memory.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/tests/test_html_ui_invalidation_sets.h"

// Task 775: what the selectors of a sheet cost, kept flat. Two cases.
// - `[Bench775][Counters]` always runs and prints the heap a large parsed sheet keeps and the blocks it asks for (read from the allocator on
//   this thread, so it needs no queue), with the sizes of the selector structs.
// - `[Bench775]` times, and does nothing unless HTML_UI_BENCH_775 is set (the build queue sets it): medians in microseconds of the parse of that
//   sheet, and of a full restyle of a page against it, printed as BENCH_RESULT.

namespace Memory {
uint64_t get_thread_alloc_calls();
} // namespace Memory

namespace TestHtmlUIBench775 {

using namespace HtmlUI;
using TestHtmlUIInvalidationSets::FuzzRig;

static double median(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

// A sheet as a game's or a tool's is: p_rules rules, most of them two or three compounds with a class, an attribute or a pseudo-class, some
// lists of three selectors, some with :is() or :not().
static String big_sheet(int p_rules) {
	String css;
	for (int i = 0; i < p_rules; i++) {
		const int k = i % 40;
		switch (i % 8) {
			case 0:
				css += vformat(".c%d .item > a:hover { color: #%06x; }\n", k, 0x102030 + i);
				break;
			case 1:
				css += vformat("ul.l%d li.k%d + li { width: %dpx; }\n", k, i % 7, 10 + i % 90);
				break;
			case 2:
				css += vformat("#r%d .t, .row.k%d span.t, .row.on b { margin-left: %dpx; }\n", i % 500, i % 7, i % 30);
				break;
			case 3:
				css += vformat(".panel[data-k=\"%d\"] .row:not(.on) > .t { height: %dpx; }\n", k, 5 + i % 20);
				break;
			case 4:
				css += vformat(".c%d:is(.a, .b) .row.k%d { padding-top: %dpx; }\n", k, i % 7, i % 12);
				break;
			case 5:
				css += vformat("div.card.k%d > span:first-child { color: #%06x; }\n", i % 7, 0x405060 + i);
				break;
			case 6:
				css += vformat(".row.k%d .t { opacity: 0.%d; }\n", i % 7, 1 + i % 9);
				break;
			default:
				css += vformat("section .c%d { border-top-width: %dpx; }\n", k, 1 + i % 3);
				break;
		}
	}
	return css;
}

struct Counts {
	int selectors = 0;
	int compounds = 0;
	int simples = 0;
};

static void count_list(const SelectorList &p_list, Counts &r_counts) {
	for (const Selector &s : p_list.selectors) {
		r_counts.selectors++;
		for (const CompoundSelector &c : s.compounds) {
			r_counts.compounds++;
			for (const SimpleSelector &ss : c.simple) {
				r_counts.simples++;
				if (ss.argument()) {
					count_list(*ss.argument(), r_counts);
				}
			}
		}
	}
}

static Counts count_sheet(const CssStyleSheetData &p_sheet) {
	Counts counts;
	for (const CssRule &r : p_sheet.rules) {
		count_list(r.selectors, counts);
	}
	return counts;
}

static String page(int p_rows) {
	String h = "<div class='panel c3' data-k='3'><section><div id='root' class='c5'>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div id='r%d' class='row k%d'><span class='t'>x</span><b>y</b></div>", i, i % 7);
	}
	return h + "</div></section></div>";
}

TEST_CASE("[HtmlUI][Bench775][Counters] what the selectors of a large sheet keep") {
	const String css = big_sheet(4000);
	// Parse once first: what a thread keeps for every parse (scratch) is then there before the one that is counted.
	{
		CssStyleSheetData warm;
		css_parse_stylesheet(big_sheet(80), warm);
	}
	CssStyleSheetData *sheet = memnew(CssStyleSheetData);
	const uint64_t m0 = Memory::get_mem_usage();
	const uint64_t a0 = Memory::get_thread_alloc_calls();
	css_parse_stylesheet(css, *sheet);
	const int64_t bytes = (int64_t)(Memory::get_mem_usage() - m0);
	const int64_t blocks = (int64_t)(Memory::get_thread_alloc_calls() - a0);
	const Counts counts = count_sheet(*sheet);
	print_line(vformat("BENCH775 sizeof(Selector) %d, sizeof(SimpleSelector) %d, sizeof(CssRule) %d", (int64_t)sizeof(Selector), (int64_t)sizeof(SimpleSelector), (int64_t)sizeof(CssRule)));
	print_line(vformat("BENCH775 sheet of 4000 rules: %d selectors, %d compounds, %d simple selectors; heap kept %d bytes; blocks asked for in the parse %d", counts.selectors, counts.compounds, counts.simples, bytes, blocks));
	// What the selectors alone keep: the heap before and after they are cleared from every rule.
	const uint64_t m1 = Memory::get_mem_usage();
	for (CssRule &r : sheet->rules) {
		r.selectors.selectors.clear();
	}
	const int64_t selector_bytes = (int64_t)(m1 - Memory::get_mem_usage());
	print_line(vformat("BENCH775 the selectors of those rules hold %d bytes", selector_bytes));
	CHECK(counts.selectors > 4000);
	CHECK(counts.compounds >= counts.selectors);
	memdelete(sheet);
}

TEST_CASE("[HtmlUI][Bench775] the parse of a large sheet and a full restyle against it (task 775)") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_775").is_empty()) {
		return;
	}
	const String css = big_sheet(4000);
	const String small_css = big_sheet(600);
	const String html = page(1200);
	const int repetitions = 15;
	Vector<double> parse, first, again;
	for (int rep = 0; rep < repetitions; rep++) {
		{
			CssStyleSheetData sheet;
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			css_parse_stylesheet(css, sheet);
			parse.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
		}
		{
			FuzzRig r(html, small_css, true, false);
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			r.update(true); // the index is made and every element computed
			first.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			r.update(true); // every element again against the sheet that is there
			again.push_back(double(OS::get_singleton()->get_ticks_usec() - t1));
		}
	}
	print_line(vformat("BENCH_RESULT {\"b775\":{\"parse_us\":%.1f,\"restyle_first_us\":%.1f,\"restyle_again_us\":%.1f}}", median(parse), median(first), median(again)));
}

} // namespace TestHtmlUIBench775
