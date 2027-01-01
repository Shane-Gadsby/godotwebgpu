/**************************************************************************/
/*  test_html_ui_text_rebreak.h                                           */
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

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/layout/text_stats.h"
#include "modules/html_ui/tests/test_html_ui_line_share.h"

namespace Memory {
uint64_t get_thread_alloc_calls();
} // namespace Memory

// Task 707 (TXT-7 and TXT-16 of item 30 of the first-principles review): a width change breaks again only the paragraphs whose lines it
// changes, and the paragraphs it does break again do not make their scratch containers anew. Each case counts the work
// (layout/text_stats.h, the allocator's count for the thread) on a page of text and asserts the count that follows; the count before
// the change is in the message of the case (see the pending note).

namespace TestHtmlUITextRebreak {

using namespace HtmlUI;
using TestHtmlUIIncremental::IncPage;

// A text-heavy page: one-line rows with an inline box in them, one-line labels aligned to the centre and to the end, right-to-left labels
// and paragraphs that wrap over several lines and have links and bold words in them.
static String text_page(int p_rows, int p_paragraphs) {
	String h;
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div class='r'><span class='n'>Item %d</span> <b>bold %d</b> and the label of row %d</div>", i, i, i);
	}
	for (int i = 0; i < 10; i++) {
		h += vformat("<div class='r c'>Centred label %d</div><div class='r e'>Label %d at the end</div><div class='r' dir='rtl'>Label %d right to left</div>", i, i, i);
	}
	for (int i = 0; i < p_paragraphs; i++) {
		h += vformat("<p>Paragraph %d has words that wrap over several lines, a <a href='#'>link in the middle of it</a>, <b>some bold words</b> and then enough more text to need a few lines at any width the page is given, %s.</p>", i, TestHtmlUILineShare::words("lorem ipsum", 6).strip_edges());
	}
	return h;
}

static const char *TEXT_CSS = "body{margin:0;font:14px sans-serif}.r{margin:2px 8px}.c{text-align:center}.e{text-align:right}p{margin:6px 8px}.n{font-weight:bold}a{color:#06c}";

struct RebreakRun {
	int64_t broken = 0;
	int64_t kept = 0;
	int64_t builds = 0;
	int64_t allocs = 0;
	double usec = 0.0;
	int steps = 0;
};

// The viewport 800 px wide goes down 3 px at a time: nothing moves a break of the one-line rows, and the paragraphs wrap at other places now and then.
static RebreakRun run_widths(IncPage &p_page, int p_steps, int p_from = 800, int p_by = 3, bool p_check = false) {
	RebreakRun run;
	for (int i = 1; i <= p_steps; i++) {
		p_page.viewport = Vector2(p_from - i * p_by, 600);
		const TextWorkStats start = text_work();
		const uint64_t a0 = Memory::get_thread_alloc_calls();
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		p_page.update();
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		run.allocs += Memory::get_thread_alloc_calls() - a0;
		run.usec += double(t1 - t0);
		run.broken += text_work().paragraphs_broken - start.paragraphs_broken;
		run.kept += text_work().paragraphs_kept - start.paragraphs_kept;
		run.builds += text_work().ifc_builds - start.ifc_builds;
		run.steps++;
		if (p_check) {
			const String d = TestHtmlUILineShare::against_scratch(p_page);
			CHECK_MESSAGE(d.is_empty(), vformat("at width %d: %s", p_from - i * p_by, d));
		}
	}
	return run;
}

// Every kind of block the lines of a paragraph can be kept for, and the ones they cannot: each is laid out at several widths and must be what a
// layout from scratch makes.
static String varied_page() {
	String h;
	h += "<div class='r'>A label with <span style='padding:0 4px;background:#eee'>a padded span</span> and <b>bold</b> text</div>";
	h += "<div class='r c'>Centred <i>label</i> with a span</div><div class='r e'>At the end <b>of</b> the line</div>";
	h += "<div class='r' style='text-indent:20px'>Indented text of one line</div>";
	h += "<div class='r' style='text-indent:5%'>Indented by a percentage of the width</div>";
	h += "<div class='r'>Line one<br>line two<br>and line three</div>";
	h += "<div class='r' style='text-align:justify'>One justified line only</div>";
	h += "<div class='r' style='text-align:justify'>" + TestHtmlUILineShare::words("justified", 24) + "</div>";
	h += "<div class='r' style='padding:3px 5px;border:1px solid #888'>A label in a padded and bordered block</div>";
	h += "<div class='r' style='white-space:pre'>pre text\nwith two lines</div>";
	h += "<div class='r'>A <span style='position:relative;left:3px'>relative span</span> in a label</div>";
	h += "<div class='r'>An <span style='display:inline-block;width:20px;height:10px;background:#ccc'></span> inline block</div>";
	h += "<div class='r' dir='rtl'>Right to left label</div>";
	h += "<div class='r' style='letter-spacing:1px'>Spaced letters label</div>";
	h += "<div class='r' style='text-overflow:ellipsis;overflow:hidden;white-space:nowrap'>A long label that is cut by an ellipsis when the page gets narrow enough for it</div>";
	h += "<div class='r' style='text-wrap:balance'>" + TestHtmlUILineShare::words("balanced", 14) + "</div>";
	h += "<div class='r' style='text-align:center'>" + TestHtmlUILineShare::words("centred", 14) + "</div>";
	h += "<div class='r'><span style='float:left;width:30px;height:20px;background:#ccc'></span>Text beside a float in the paragraph</div>";
	h += "<p>A paragraph that wraps over a few lines with a <a href='#'>link in it</a> and <b>bold words</b> to give the lines places to break, and then some more words.</p>";
	h += "<div class='r' id='counter'>Score 000</div>";
	return h;
}

static void set_counter(IncPage &p_page, const String &p_text) {
	p_page.dom.set_text(p_page.dom.get(p_page.id("counter")).first_child, p_text);
}

static const int WIDTHS[] = { 797, 794, 760, 700, 600, 420, 330, 250, 330, 420, 600, 800, 640, 641, 642, 643 };

TEST_CASE("[HtmlUI][TextWork][Rebreak] paragraphs kept at another width are what a layout from scratch makes") {
	paragraph_cache_clear();
	IncPage page(varied_page(), TEXT_CSS);
	CHECK(TestHtmlUILineShare::against_scratch(page).is_empty());
	int64_t kept = 0;
	for (const int w : WIDTHS) {
		page.viewport = Vector2(w, 600);
		const TextWorkStats start = text_work();
		page.update();
		kept += text_work().paragraphs_kept - start.paragraphs_kept;
		const String d = TestHtmlUILineShare::against_scratch(page);
		CHECK_MESSAGE(d.is_empty(), vformat("at width %d: %s", w, d));
	}
	MESSAGE("TXT-7: ", kept, " paragraphs kept over ", (int)(sizeof(WIDTHS) / sizeof(WIDTHS[0])), " width changes of a page of 20 blocks");
	CHECK_MESSAGE(kept > 40, "paragraphs kept: ", kept);
}

// What changed in a paragraph is not kept: an edit, a style, a counter that is patched in place and then goes back to the text it had.
TEST_CASE("[HtmlUI][TextWork][Rebreak] a paragraph that changed is laid out, not kept, when the width changes after it") {
	paragraph_cache_clear();
	IncPage page(varied_page(), TEXT_CSS);
	page.viewport = Vector2(790, 600);
	page.update();
	CHECK(TestHtmlUILineShare::against_scratch(page).is_empty());
	// A counter patched in place, then back to the text the note was made for.
	set_counter(page, "Score 111");
	page.update();
	CHECK(TestHtmlUILineShare::against_scratch(page).is_empty());
	set_counter(page, "Score 000");
	page.update();
	page.viewport = Vector2(780, 600);
	page.update();
	String d = TestHtmlUILineShare::against_scratch(page);
	CHECK_MESSAGE(d.is_empty(), d);
	// A style that moves the text, then a width.
	page.dom.set_attribute(page.id("counter"), "style", "font-size:30px");
	page.update();
	page.viewport = Vector2(770, 600);
	page.update();
	d = TestHtmlUILineShare::against_scratch(page);
	CHECK_MESSAGE(d.is_empty(), d);
	// Text that no longer fits at the narrower width, and then fits again.
	set_counter(page, "Score " + TestHtmlUILineShare::words("longer", 40));
	page.update();
	for (const int w : { 700, 500, 300, 500, 700, 780 }) {
		page.viewport = Vector2(w, 600);
		page.update();
		d = TestHtmlUILineShare::against_scratch(page);
		CHECK_MESSAGE(d.is_empty(), vformat("at width %d: %s", w, d));
	}
}

// Before tasks 707 (TXT-7, TXT-16): 150 one-line labels and 30 wrapped paragraphs, 20 width changes of 3 px: 180 paragraphs broken and laid out
// again at every change (3,600), 13,736 allocations a change. With the lines kept but each paragraph's arrays made anew (the second row of the
// message, paragraph_keep_enabled off): 6,720 allocations a change.
TEST_CASE("[HtmlUI][TextWork][Rebreak] a width change breaks again only the paragraphs whose lines it changes") {
	paragraph_cache_clear();
	IncPage page(text_page(120, 30), TEXT_CSS);
	run_widths(page, 2); // (warm: the lines a narrower page cuts are cut once)
	const RebreakRun run = run_widths(page, 20);
	MESSAGE("TXT-7: 150 one-line labels and 30 wrapped paragraphs, 20 width changes: ", run.broken, " paragraphs broken (", double(run.broken) / run.steps, " a change), ", run.kept, " kept, ",
			run.builds, " built, ", run.allocs, " allocations (", double(run.allocs) / run.steps, " a change), ", run.usec / run.steps, " us a change");
	CHECK_MESSAGE(run.kept >= 20 * 150, "paragraphs kept: ", run.kept); // every label of one line, at every change
	CHECK_MESSAGE(run.broken <= 20 * 30, "paragraphs broken again: ", run.broken); // at the most the wrapped paragraphs
	CHECK_MESSAGE(run.allocs < 20 * 4500, "allocations: ", run.allocs);
	const RebreakRun checked = run_widths(page, 6, 740, 7, true);
	CHECK(checked.steps == 6);

	// The same changes with every paragraph laid out in full: the page is the same one, and it makes the paragraphs again.
	paragraph_cache_clear();
	IncPage full(text_page(120, 30), TEXT_CSS);
	full.tree.paragraph_keep_enabled = false;
	run_widths(full, 2);
	const RebreakRun whole = run_widths(full, 20);
	MESSAGE("TXT-16: the same, every paragraph laid out in full: ", whole.broken, " broken, ", whole.kept, " kept, ", whole.allocs, " allocations (", double(whole.allocs) / whole.steps, " a change)");
	CHECK(whole.kept == 0);
	CHECK(whole.broken >= 20 * 180);
	CHECK_MESSAGE(whole.allocs < 20 * 8000, "allocations with every paragraph laid out in full: ", whole.allocs); // 13,736 a change before the arrays were kept
#ifdef DEBUG_ENABLED // (a release build does not count allocations)
	CHECK(run.allocs < whole.allocs);
#endif // DEBUG_ENABLED
	const String d = TestHtmlUILineShare::against_scratch(full);
	CHECK_MESSAGE(d.is_empty(), d);
}

// TXT-20 items 2 and 5. Before: every run added to a shaped paragraph made its language tag and its features again (one for each of the 61 runs
// below), and every run looked for its font among the ones kept.
TEST_CASE("[HtmlUI][TextWork][Rebreak] the runs of a paragraph make their language and features once for each style, and keep each font once") {
	paragraph_cache_clear();
	String body = "<p>";
	for (int i = 0; i < 30; i++) {
		body += vformat("<b>bold %d</b> <i>italic %d</i> ", i, i);
	}
	body += "plain</p>";
	const TextWorkStats start = text_work();
	IncPage page(body, "p{width:300px;font-feature-settings:'smcp'}b{font-weight:700}i{font-style:italic;letter-spacing:1px}");
	const int64_t made = text_work().run_styles_made - start.run_styles_made;
	MESSAGE("TXT-20: a paragraph of 61 runs in three styles: ", made, " language and feature sets made, ", (int)page.tree.fonts_in_use.size(), " fonts kept");
	CHECK_MESSAGE(made >= 1, "sets made: ", made);
	CHECK_MESSAGE(made <= 9, "sets made: ", made); // a paragraph shaped once (the page is laid out in two or three builds)
	CHECK(page.tree.fonts_in_use.size() >= 1);
	CHECK(page.tree.fonts_in_use.size() == page.tree.fonts_in_use_ids.size());
	const String d = TestHtmlUILineShare::against_scratch(page);
	CHECK_MESSAGE(d.is_empty(), d);
}

} // namespace TestHtmlUITextRebreak
