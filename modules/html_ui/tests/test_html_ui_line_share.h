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

#include "core/os/memory.h"
#include "core/string/print_string.h"
#include "scene/resources/font.h"
#include "servers/text/text_server.h"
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

// TXT-19. Before: 88 bytes a fragment, 24 of them fields that only ruby, vertical text, text-combine-upright, text-overflow and ::first-line set.
TEST_CASE("[HtmlUI][TextWork][Fragment] a text fragment is at most 56 bytes, and its rare fields follow a copy and a move") {
	MESSAGE("TXT-19: sizeof(TextFragment) = ", (int)sizeof(TextFragment), " (88 before)");
	CHECK(sizeof(TextFragment) <= 40 + sizeof(Rect2)); // (56, and 72 with precision=double)
	TextFragment plain;
	CHECK(plain.inset() == 0.0f);
	CHECK(plain.alpha_baseline() == 0.0f);
	CHECK(plain.unclipped_width() == 0.0f);
	CHECK(plain.combine_scale() == 1.0f);
	CHECK(plain.style() == nullptr);
	CHECK(plain.line_min == -1.0f);
	CHECK(!plain.ellipsis);
	// Giving a field its default value allocates nothing.
	const uint64_t before = Memory::get_mem_usage();
	plain.set_inset(0.0f);
	plain.set_alpha_baseline(0.0f);
	plain.set_combine_scale(1.0f);
	plain.set_unclipped_width(0.0f);
	plain.set_style(nullptr);
	plain.shift_alpha_baseline(5.0f); // nothing to move
	CHECK(Memory::get_mem_usage() == before);
	CHECK(plain.alpha_baseline() == 0.0f);

	TextFragment f;
	f.ellipsis = true;
	f.central = true;
	f.flow = 2;
	f.baseline = 7.0f;
	f.set_inset(3.0f);
	f.set_alpha_baseline(11.0f);
	f.set_combine_scale(0.5f);
	f.set_unclipped_width(40.0f);
	f.shift_alpha_baseline(1.0f);
	CHECK(f.alpha_baseline() == 12.0f);
	Vector<TextFragment> list;
	list.push_back(f);
	list.push_back(plain);
	TextFragment copy = list[0];
	CHECK(copy.inset() == 3.0f);
	CHECK(copy.alpha_baseline() == 12.0f);
	CHECK(copy.combine_scale() == 0.5f);
	CHECK(copy.unclipped_width() == 40.0f);
	CHECK(copy.ellipsis);
	CHECK(copy.central);
	CHECK(!copy.combined);
	CHECK(copy.flow == 2);
	copy.set_inset(9.0f); // the copy is its own
	CHECK(f.inset() == 3.0f);
	TextFragment moved = std::move(copy);
	CHECK(moved.inset() == 9.0f);
	// A copy of a fragment with none, over one that has them, has none.
	moved = plain;
	CHECK(moved.inset() == 0.0f);
	CHECK(moved.alpha_baseline() == 0.0f);
	CHECK(!moved.central);
	// Vector growth moves the fragments: the fields must still be there.
	for (int i = 0; i < 100; i++) {
		list.push_back(f);
	}
	CHECK(list[0].unclipped_width() == 40.0f);
	CHECK(list[1].unclipped_width() == 0.0f);
	CHECK(list[100].alpha_baseline() == 12.0f);
}

// A line cut from a paragraph does not shape: it holds no HarfBuzz buffer and no script iterator until something needs them.
TEST_CASE("[HtmlUI][TextWork][Lines] a line cut from a paragraph is small, and can still be trimmed, spaced and cut again") {
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	Ref<FontFile> font;
	font.instantiate();
	REQUIRE(font->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2") == OK);
	String text;
	for (int i = 0; i < 40; i++) {
		text += "The quick brown fox jumps over the lazy dog. ";
	}
	const RID para = ts->create_shaped_text();
	ts->shaped_text_add_string(para, text, font->get_rids(), 16);
	const PackedInt32Array breaks = ts->shaped_text_get_line_breaks(para, 400.0);
	REQUIRE(breaks.size() >= 8);
	const int lines = breaks.size() / 2;
	LocalVector<RID> cut;
	const uint64_t m0 = Memory::get_mem_usage();
	int glyphs = 0;
	for (int i = 0; i < lines; i++) {
		const RID line = ts->shaped_text_substr(para, breaks[i * 2], breaks[i * 2 + 1] - breaks[i * 2]);
		REQUIRE(line.is_valid());
		glyphs += (int)ts->shaped_text_get_glyph_count(line);
		cut.push_back(line);
	}
	const uint64_t held = Memory::get_mem_usage() - m0;
	// What the glyphs themselves take (48 bytes each) is the floor; the rest is what the object and its text copies take.
	const int64_t over = (int64_t)held - (int64_t)glyphs * 48;
	MESSAGE("TXT-1: ", lines, " lines, ", glyphs, " glyphs: ", (int)held, " bytes held, ", (int)(over / lines), " a line over its glyphs");
	// 964 with the script iterator each line used to make (measured with the engine before the change), 892 without it.
	CHECK_MESSAGE(over / lines <= 930, "bytes a line over its glyphs: ", over / lines);
	// Everything the line may be asked.
	const RID line = cut[1];
	const double natural = ts->shaped_text_get_size(line).x;
	ts->shaped_text_set_spacing(line, TextServer::SPACING_GLYPH, 2); // shapes it again from its paragraph
	CHECK(ts->shaped_text_get_size(line).x > natural);
	ts->shaped_text_set_spacing(line, TextServer::SPACING_GLYPH, 0);
	CHECK(ts->shaped_text_get_size(line).x == doctest::Approx(natural));
	const RID again = ts->shaped_text_substr(line, breaks[2], 4); // a line of a line is cut from the paragraph
	CHECK(ts->shaped_text_get_glyph_count(again) == 4);
	const double trimmed = ts->shaped_text_fit_to_width(line, natural * 1.2, TextServer::JUSTIFICATION_WORD_BOUND);
	CHECK(trimmed >= natural);
	ts->shaped_text_overrun_trim_to_width(line, natural * 0.5, TextServer::OVERRUN_TRIM | TextServer::OVERRUN_ADD_ELLIPSIS);
	CHECK(ts->shaped_text_get_size(line).x <= natural * 0.5 + 1.0);
	CHECK(ts->shaped_text_is_ready(line));
	ts->free_rid(again);
	for (const RID &r : cut) {
		ts->free_rid(r);
	}
	ts->free_rid(para);
}

} // namespace TestHtmlUILineShare
