/**************************************************************************/
/*  test_html_ui_line_share.h                                             */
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

#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/layout/text_stats.h"
#include "modules/html_ui/tests/test_html_ui_flow.h"
#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"
#include "modules/html_ui/tests/test_html_ui_text_patch.h"

// Task 706 (item 29 of the first-principles review, TXT-1 and TXT-9): the lines of a paragraph are cut from it once, and shared by every
// layout and row that cuts the same range, and a counter that changes writes its digits into the object it owns. Each case counts the work
// (layout/text_stats.h) and asserts the count that follows; the count before the change is in the message of the case (see the pending
// note). Layout is compared with a layout from scratch, box for box and glyph for glyph, as the text patch tests do.

namespace TestHtmlUILineShare {

using namespace HtmlUI;
using TestHtmlUIIncremental::IncPage;

// Whether the page laid out in place is the page laid out whole, glyph for glyph.
static String against_scratch(IncPage &p_page) {
	String d = p_page.diff_from_scratch();
	if (!d.is_empty()) {
		return d;
	}
	LayoutTree fresh;
	LayoutEngine engine;
	engine.layout(p_page.dom, p_page.result, p_page.viewport, fresh);
	const String a = TestHtmlUITextPatch::glyphs_of(p_page.tree), b = TestHtmlUITextPatch::glyphs_of(fresh);
	return a == b ? String() : "glyphs:\n  live  " + a + "\n  fresh " + b;
}

static String words(const char *p_word, int p_count) {
	String out;
	for (int i = 0; i < p_count; i++) {
		out += String(p_word) + " ";
	}
	return out;
}

static int fragments_of(const LayoutTree &p_tree) {
	int n = 0;
	for (const Box &bx : p_tree.boxes) {
		n += (int)bx.text_fragments.size();
	}
	return n;
}

// TXT-1. Before: every line was a TextServer object made again by every layout, a scan of all the paragraph's glyphs each.
TEST_CASE("[HtmlUI][TextWork][Lines] a paragraph laid out again with the same lines cuts none of them again") {
	paragraph_cache_clear();
	const TextWorkStats start = text_work();
	IncPage page("<p id='p' style='width:200px'>" + words("abcdefghij", 120) + "</p>", "");
	const int lines = fragments_of(page.tree);
	const int64_t first = text_work().line_substrs - start.line_substrs;
	MESSAGE("TXT-1: a paragraph of ", lines, " lines: ", first, " TextServer objects made for the first layout");
	CHECK(lines >= 40);
	// The first layout again keeps its lines (a text shown once, such as a counter's, does not pay for that); a width the same words fit in
	// after it takes every line as the range it was.
	page.dom.set_attribute(page.id("p"), "style", "width:201px");
	page.update();
	const int64_t before = text_work().line_substrs;
	for (int w = 202; w <= 210; w++) {
		page.dom.set_attribute(page.id("p"), "style", vformat("width:%dpx", w));
		page.update();
		CHECK(fragments_of(page.tree) == lines);
	}
	const int64_t again = text_work().line_substrs - before;
	MESSAGE("TXT-1: nine more layouts at other widths with the same lines: ", again, " TextServer objects made");
	CHECK_MESSAGE(again == 0, "objects made for lines that were cut before: ", again);
	CHECK(against_scratch(page).is_empty());
	// A width that moves the breaks cuts the lines that are new, and the page is the page laid out whole.
	page.dom.set_attribute(page.id("p"), "style", "width:300px");
	page.update();
	CHECK(fragments_of(page.tree) < lines);
	const String d = against_scratch(page);
	CHECK_MESSAGE(d.is_empty(), d);
}

// TXT-1. Before: 100 rows of one label cut it 100 times.
TEST_CASE("[HtmlUI][TextWork][Lines] rows of one text share the lines they cut from it") {
	paragraph_cache_clear();
	String body;
	for (int i = 0; i < 100; i++) {
		body += vformat("<div class='row' style='width:150px'>%s</div>", words("abcdefghij", 5));
	}
	const TextWorkStats start = text_work();
	IncPage page(body, "");
	const int64_t made = text_work().line_substrs - start.line_substrs;
	const int lines = fragments_of(page.tree);
	MESSAGE("TXT-1: 100 rows of one text, ", lines, " lines in all: ", made, " TextServer objects made");
	CHECK(lines >= 200);
	CHECK_MESSAGE(made <= 8, "objects made: ", made);
	const String d = against_scratch(page);
	CHECK_MESSAGE(d.is_empty(), d);
}

// A line that is justified is stretched in its own object, and a line with letter spacing has its spacing set by the painter: neither may
// be one that another row shares.
TEST_CASE("[HtmlUI][TextWork][Lines] justified and spaced lines are never shared with another row") {
	paragraph_cache_clear();
	String body;
	for (int i = 0; i < 6; i++) {
		const char *style = i % 3 == 0 ? "text-align:justify" : (i % 3 == 1 ? "letter-spacing:2px" : "");
		body += vformat("<div class='row' id='r%d' style='width:150px;%s'>%s</div>", i, style, words("abcdefghij", 5));
	}
	IncPage page(body, "");
	HashMap<uint64_t, int> seen; // fragment object -> the row that has it (rows with the same text and style share their lines)
	for (int row = 0; row < 6; row++) {
		const BoxId top = page.tree.node_to_box[page.id(vformat("r%d", row).utf8().get_data())];
		LocalVector<BoxId> stack;
		stack.push_back(top);
		int fragments = 0;
		while (!stack.is_empty()) {
			const BoxId id = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			for (const TextFragment &f : page.tree.boxes[id].text_fragments) {
				fragments++;
				// A spaced line is set the painter's spacing; the first line of a justified row is stretched to the width (its last is not).
				if (row % 3 == 1 || (row % 3 == 0 && fragments == 1)) {
					CHECK_MESSAGE(!paragraph_cache_is_shared(f.shaped), "row ", row, " shares line ", fragments, ", which its style changes");
				}
				if (const int *other = seen.getptr(f.shaped.get_id())) {
					CHECK_MESSAGE(*other != row, "row ", row, " has one object for two of its lines");
				}
				seen[f.shaped.get_id()] = row;
			}
			for (BoxId k = page.tree.boxes[id].first_child; k != INVALID_BOX; k = page.tree.boxes[k].next_sibling) {
				stack.push_back(k);
			}
		}
		CHECK_MESSAGE(fragments >= 3, "row ", row, " has ", fragments, " lines");
	}
	const String d = against_scratch(page);
	CHECK_MESSAGE(d.is_empty(), d);
}

// TXT-9. Before: a copy of the whole shaped text for every number that changed, and the old one freed.
TEST_CASE("[HtmlUI][TextWork][Lines] twenty counters that change every frame make no TextServer object after the first change") {
	paragraph_cache_clear();
	String body;
	for (int i = 0; i < 20; i++) {
		body += vformat("<div id='t%d'>HP %03d</div>", i, i);
	}
	IncPage page(body, "body, body * { font-family: PatchOpen; }");
	FontResolver::register_font_face("PatchOpen", 400, FONT_STYLE_NORMAL, TestHtmlUIFlow::Doc::load_font("OpenSans_SemiBold.woff2"));
	page.tree.clear();
	page.update(true);
	auto frame = [&](int p_frame) {
		for (int i = 0; i < 20; i++) {
			const NodeId text = page.dom.get(page.id(vformat("t%d", i).utf8().get_data())).first_child;
			page.dom.set_text(text, vformat("HP %03d", (p_frame * 37 + i * 11) % 1000));
		}
		page.update();
	};
	frame(1); // the first change of each makes its own copy
	const TextWorkStats start = text_work();
	const uint32_t patches = page.tree.text_patches;
	for (int f = 2; f < 32; f++) {
		frame(f);
	}
	const int64_t made = text_work().digit_objects_made - start.digit_objects_made;
	const int64_t in_place = text_work().digits_in_place - start.digits_in_place;
	MESSAGE("TXT-9: 20 counters for 30 frames: ", made, " TextServer objects made, ", in_place, " changes made in place, ", page.tree.text_patches - patches, " text patches");
	CHECK_MESSAGE(page.tree.text_patches - patches >= 500, "text patches: ", page.tree.text_patches - patches);
	CHECK_MESSAGE(made == 0, "objects made for digits: ", made);
	CHECK(in_place >= 500);
	const String d = against_scratch(page);
	CHECK_MESSAGE(d.is_empty(), d);
}

} // namespace TestHtmlUILineShare
