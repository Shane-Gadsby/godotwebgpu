/**************************************************************************/
/*  test_html_ui_text_patch.h                                             */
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

#include "modules/html_ui/tests/test_html_ui_flow.h"
#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"

// FlowCtx::patch_text(): a text whose line measures the same with its new text (a score, a timer) has its glyphs swapped in the line and
// no box is rebuilt. Every edit here is compared with a layout from scratch, box for box and glyph for glyph.

namespace TestHtmlUITextPatch {

using namespace HtmlUI;
using TestHtmlUIIncremental::IncPage;

// The glyphs of every text fragment, in the order of the tree.
static String glyphs_of(const LayoutTree &p_tree) {
	Ref<TextServer> ts = TextServerManager::get_singleton()->get_primary_interface();
	String out;
	LocalVector<BoxId> stack;
	stack.push_back(0);
	while (!stack.is_empty()) {
		const Box &bx = p_tree.boxes[stack[stack.size() - 1]];
		stack.resize(stack.size() - 1);
		for (const TextFragment &f : bx.text_fragments) {
			out += vformat("[%d-%d %s ", f.text_start, f.text_end, f.rect);
			const Glyph *gl = ts->shaped_text_get_glyphs(f.shaped);
			const int count = ts->shaped_text_get_glyph_count(f.shaped);
			for (int i = 0; i < count; i++) {
				if (!(gl[i].flags & TextServer::GRAPHEME_IS_VIRTUAL)) {
					out += vformat("%d@%.3f ", gl[i].index, gl[i].advance);
				}
			}
			out += "]";
		}
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = p_tree.boxes[c].next_sibling) {
			stack.push_back(c);
		}
	}
	return out;
}

static String edit(IncPage &p_page, const String &p_text) {
	const NodeId text = p_page.dom.get(p_page.id("t")).first_child;
	p_page.dom.set_text(text, p_text);
	p_page.update();
	const String d = p_page.diff_from_scratch();
	if (!d.is_empty()) {
		return d;
	}
	LayoutTree fresh;
	LayoutEngine engine;
	engine.layout(p_page.dom, p_page.result, p_page.viewport, fresh);
	const String a = glyphs_of(p_page.tree), b = glyphs_of(fresh);
	return a == b ? String() : "glyphs:\n  live  " + a + "\n  fresh " + b;
}

TEST_CASE("[HtmlUI][TextPatch] a text as wide as the old one is swapped in its line, and the page is the one laid out whole") {
	const char *bodies[] = {
		"<div id='t'>HP 100</div><p>after</p>",
		"<div class='fit'><span class='pad' id='t'>HP 100</span></div>",
		"<div style='text-align:right'><b><i id='t'>HP 100</i></b></div>",
		"<div style='text-align:center;width:90px' id='t'>HP 100</div>",
		"<div class='flex'><div class='item'>a</div><div class='item' id='t'>HP 100</div><div class='grow'>b</div></div>",
		"<div class='flex' id='t'>HP 100</div>",
		"<div class='grid'><div>a</div><div id='t'>HP 100</div><div>b</div><div>c</div></div>",
		"<div class='rel card'><div class='abs' id='t'>HP 100</div></div>",
		"<div class='nowrap sc' style='width:30px' id='t'>HP 100</div>",
		"<table><tr><td id='t'>HP 100</td><td>x</td></tr></table>",
		"<ul><li id='t'>HP 100</li><li>b</li></ul>",
		"<div style='letter-spacing:3px' id='t'>HP 100</div>",
		"<div style='text-transform:uppercase' id='t'>HP 100</div>",
		"<div style='text-align:justify;text-align-last:justify;width:200px' id='t'>HP 100</div>",
		"<div style='text-indent:20px' id='t'>HP 100</div>",
	};
	for (const char *body : bodies) {
		IncPage page(body, "");
		const uint32_t before = page.tree.text_patches;
		for (const char *text : { "HP 010", "HP 001", "PH 100", "HP 100" }) {
			const String d = edit(page, text);
			CHECK_MESSAGE(d.is_empty(), String(body), " -> ", text, "\n", d);
		}
		if (!String(body).contains("justify")) {
			CHECK_MESSAGE(page.tree.text_patches - before >= 3, String(body), ": ", page.tree.text_patches - before);
		}
	}
}

TEST_CASE("[HtmlUI][TextPatch] any text after any other is the page laid out whole") {
	const char *bodies[] = {
		"<div id='t'>HP 100</div><p>after</p>",
		"<div style='width:60px' id='t'>HP 100</div><p>after</p>",
		"<div class='fit'><span class='pad' id='t'>HP 100</span></div>",
		"<div class='mc' id='t'>HP 100</div>",
		"<div class='flex'><div class='item' id='t'>HP 100</div><div class='grow'>b</div></div>",
		"<div class='grid'><div>a</div><div id='t'>HP 100</div><div>b</div></div>",
		"<div style='white-space:pre' id='t'>HP 100</div>",
		"<div style='white-space:pre-wrap;width:60px' id='t'>HP 100</div>",
		"<div>one <span id='t'>HP 100</span> two</div>",
		"<div style='overflow:hidden;text-overflow:ellipsis;white-space:nowrap;width:40px' id='t'>HP 100</div>",
		"<div dir='rtl' id='t'>HP 100</div>",
		"<p><img class='fl'><span id='t'>HP 100</span></p>",
		"<div style='columns:2'><div id='t'>HP 100</div><p>b</p></div>",
		"<ruby id='r'><span id='t'>HP 100</span><rt>note</rt></ruby>",
		"<div style='overflow-wrap:anywhere;width:20px' id='t'>HP 100</div>",
		"<div style='writing-mode:vertical-rl' id='t'>HP 100</div>",
	};
	// (the digits of the test font differ in width: the permutations are what can be swapped in place)
	const char *texts[] = { "HP 010", "HP 001", "PH 100", "0 1000", "1000 0", "01 000", "HP 250", "HP100 ", " HP 100", "1000 0", "0 1000", "1", "", "10 10 10 10 10 10", "HP\n250", "HP  250", u8"HP­100", u8"אב 100", "HP-100", "HP 250", "WWWWWW", "llllll", u8"漢字 10", "HP\t100", "000000", "999999" };
	RandomPCG rng(203);
	uint32_t patches = 0;
	for (const char *body : bodies) {
		IncPage page(body, "#t::first-letter { } ");
		if (page.dom.get(page.id("t")).first_child == INVALID_NODE) {
			continue;
		}
		int wrong = 0;
		for (int k = 0; k < 60 && !wrong; k++) {
			const char *text = texts[rng.rand() % std::size(texts)];
			const String d = edit(page, String::utf8(text));
			wrong += d.is_empty() ? 0 : 1;
			CHECK_MESSAGE(d.is_empty(), String(body), " step ", k, " -> '", String::utf8(text), "'\n", d);
		}
		patches += page.tree.text_patches;
	}
	CHECK(patches > 20); // (the point of the run: some of these are swapped in place)
}

TEST_CASE("[HtmlUI][TextPatch] a line that is its whole paragraph shares the paragraph, and gives it back") {
	paragraph_cache_clear();
	const ParagraphCacheStats before = paragraph_cache_stats();
	{
		IncPage page("<div id='t'>HP 100</div><div>HP 100</div>", "");
		for (int i = 0; i < 20; i++) {
			CHECK(edit(page, vformat("HP %03d", i * 7)).is_empty());
		}
	}
	CHECK(paragraph_cache_stats().held == before.held);
}

// Everything a glyph says, flags and all.
static String shaped_dump(TextServer *p_ts, const RID &p_shaped) {
	String out = vformat("%s w %.4f a %.4f d %.4f | ", p_ts->shaped_text_get_size(p_shaped), p_ts->shaped_text_get_width(p_shaped), p_ts->shaped_text_get_ascent(p_shaped), p_ts->shaped_text_get_descent(p_shaped));
	const Glyph *gl = p_ts->shaped_text_get_glyphs(p_shaped);
	for (int i = 0; i < p_ts->shaped_text_get_glyph_count(p_shaped); i++) {
		out += vformat("%d-%d x%d r%d f%x %.4f,%.4f +%.4f font %d@%d glyph %d; ", gl[i].start, gl[i].end, gl[i].count, gl[i].repeat, gl[i].flags, gl[i].x_off, gl[i].y_off, gl[i].advance, (int64_t)gl[i].font_rid.get_id(), gl[i].font_size, gl[i].index);
	}
	return out;
}

static String random_digits(const String &p_text, RandomPCG &p_rng) {
	String out = p_text;
	for (int i = 0; i < out.length(); i++) {
		if (is_digit(out[i]) && p_rng.rand() % 3) {
			out[i] = '0' + p_rng.rand() % 10;
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][TextPatch] a shaped text copied with other digits is the one shaping gives, or there is no copy") {
	Ref<TextServer> ts = TextServerManager::get_singleton()->get_primary_interface();
	struct Case {
		const char *font;
		int copies; // 1: digits must be copied, 0: they must not be (the font swaps them by context, or they differ in width), -1: they may be
	};
	const Case fonts[] = { { "OpenSans_SemiBold.woff2", 1 }, { "Vazirmatn_Regular.woff2", 1 }, { "NotoSansDevanagari_Regular.woff2", 1 }, { "/usr/share/fonts/truetype/croscore/Arimo-Regular.ttf", 1 }, { "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 0 }, { "Inter_Regular.woff2", 0 }, { "JetBrainsMono_Regular.woff2", 0 }, { "NotoSansTamilUI_Regular.woff2", -1 } };
	const char *pieces[] = { "0", "1", "7", "42", "000", "SCORE ", "AV", "T", "fi", " ", " / ", ":", ".", ",", "%", "-", "ms", "x", u8"é", u8"سلام", u8"क्ष", u8"漢", "\t", u8"½" };
	if (!ts->has_feature(TextServer::FEATURE_SHAPING)) {
		return;
	}
	RandomPCG rng(2031);
	for (const Case &c : fonts) {
		const bool system = c.font[0] == '/'; // (what a page without a font of its own is drawn with, where it is installed; it kerns 11)
		if (system && !FileAccess::exists(c.font)) {
			continue;
		}
		Ref<FontFile> font;
		font.instantiate();
		REQUIRE(font->load_dynamic_font(system ? String(c.font) : String("thirdparty/fonts/") + c.font) == OK);
		int copies = 0, wrong = 0;
		for (int k = 0; k < 400 && wrong < 3; k++) {
			String text = "0";
			for (uint32_t n = rng.rand() % 8; n > 0; n--) {
				text += String::utf8(pieces[rng.rand() % std::size(pieces)]);
			}
			const String other = random_digits(text, rng);
			Dictionary features;
			if (k % 2) {
				features["precise_advances"] = 1;
			}
			if (k % 5 == 0) {
				features["kern"] = 0;
			}
			if (k % 7 == 0) {
				features["tnum"] = 1;
			}
			const int size = 9 + rng.rand() % 36;
			const TextServer::Direction direction = k % 11 == 0 ? TextServer::DIRECTION_RTL : TextServer::DIRECTION_LTR;
			const RID from = ts->create_shaped_text(direction);
			const RID fresh = ts->create_shaped_text(direction);
			ts->shaped_text_add_string(from, text, font->get_rids(), size, features, "en");
			ts->shaped_text_add_string(fresh, other, font->get_rids(), size, features, "en");
			CHECK(!ts->shaped_text_duplicate_with_digits(from, other).is_valid()); // (not shaped yet)
			ts->shaped_text_shape(from);
			if (k % 3 == 0) {
				ts->shaped_text_update_breaks(from);
			}
			RID copy = ts->shaped_text_duplicate_with_digits(from, other);
			if (copy.is_valid()) {
				copies += text == other ? 0 : 1; // (the same text again is a copy in any font)
				const RID again = ts->shaped_text_duplicate_with_digits(copy, text); // a copy of a copy, back to the first text
				CHECK(again.is_valid());
				CHECK(shaped_dump(ts.ptr(), again) == shaped_dump(ts.ptr(), from));
				ts->free_rid(again);
				ts->shaped_text_shape(fresh);
				if (k % 3 == 0) {
					ts->shaped_text_update_breaks(fresh);
				}
				const String a = shaped_dump(ts.ptr(), copy), b = shaped_dump(ts.ptr(), fresh);
				wrong += a == b ? 0 : 1;
				CHECK_MESSAGE(a == b, c.font, " '", text, "' -> '", other, "'\n  copy  ", a, "\n  fresh ", b);
				ts->shaped_text_update_breaks(copy);
				ts->shaped_text_update_breaks(fresh);
				CHECK(shaped_dump(ts.ptr(), copy) == shaped_dump(ts.ptr(), fresh));
				const int at = rng.rand() % other.length();
				const RID part = ts->shaped_text_substr(copy, at, other.length() - at), fresh_part = ts->shaped_text_substr(fresh, at, other.length() - at);
				CHECK(shaped_dump(ts.ptr(), part) == shaped_dump(ts.ptr(), fresh_part));
				ts->free_rid(part);
				ts->free_rid(fresh_part);
				ts->free_rid(copy);
			}
			ts->free_rid(from);
			ts->free_rid(fresh);
		}
		if (c.copies < 0) {
			continue;
		}
		if (c.copies) {
			CHECK_MESSAGE(copies > 100, c.font, ": ", copies);
		} else {
			CHECK_MESSAGE(copies == 0, c.font, ": ", copies);
		}
	}
	// Anything but digits is another text.
	Ref<FontFile> font;
	font.instantiate();
	REQUIRE(font->load_dynamic_font("thirdparty/fonts/OpenSans_SemiBold.woff2") == OK);
	const RID from = ts->create_shaped_text();
	ts->shaped_text_add_string(from, "HP 100", font->get_rids(), 16);
	ts->shaped_text_shape(from);
	for (const char *text : { "HP 1000", "HP 10", "MP 100", "HP 1O0", "" }) {
		CHECK(!ts->shaped_text_duplicate_with_digits(from, text).is_valid());
	}
	ts->free_rid(from);
}

// The page laid out again with the paragraph cache off: every paragraph shaped from scratch, with no copy of another's glyphs (task 789).
static String against_unshared(IncPage &p_page) {
	paragraph_cache_set_enabled(false);
	LayoutTree fresh;
	LayoutEngine engine;
	engine.layout(p_page.dom, p_page.result, p_page.viewport, fresh);
	paragraph_cache_set_enabled(true);
	fresh.boxes[0].scroll_offset = p_page.doc_scroll;
	engine.apply_sticky_offsets(p_page.dom, p_page.result, fresh);
	String d = TestHtmlUIPerf::compare_trees(p_page.tree, fresh);
	if (d.is_empty()) {
		d = IncPage::more_differences(p_page.tree, fresh);
	}
	if (d.is_empty()) {
		const String a = glyphs_of(p_page.tree), b = glyphs_of(fresh);
		d = a == b ? String() : "glyphs:\n  live  " + a + "\n  fresh " + b;
	}
	fresh.clear();
	return d;
}

TEST_CASE("[HtmlUI][TextPatch][Twin] a text new only in its digits, shown by the glyphs of another, is the text shaped from scratch (glyphs, advances, lines)") {
	struct Face {
		const char *file; // under thirdparty/fonts, or a system path
		int twins; // 1: texts must be shown by another's glyphs, 0: they must not (the digits differ in width, or the font changes them by context), -1: may be
	};
	const Face faces[] = { { "OpenSans_SemiBold.woff2", 1 }, { "Inter_Regular.woff2", 0 }, { "JetBrainsMono_Regular.woff2", -1 }, { "Vazirmatn_Regular.woff2", -1 }, { "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 0 }, { "/usr/share/fonts/truetype/croscore/Arimo-Regular.ttf", 1 } };
	struct Body {
		const char *html; // %s: the text (what the rows below change in its digits)
		const char *text;
	};
	const Body bodies[] = {
		{ "<div id='t'>%s</div><p>after</p>", "HP 100 / 250, 1,000.5 left" },
		{ "<div id='t' style='width:90px'>%s</div><p>after</p>", "Score 1000 of 2500 left, 10:45 to go, 3.14 and 2.71" },
		{ "<div id='t' style='width:140px'>%s</div>", "A1 V2 T7 fi3 W4.5 AV11 To22 x2 y3 f1 1f 7.0" },
		{ "<div id='t' dir='rtl' style='width:120px'>%s</div>", u8"سلام 123 مرحبا 45 و 6789" },
		{ "<div id='t' dir='rtl'>%s</div>", u8"שלום 12 עולם 345" },
		{ "<div style='width:150px'>one <b><span id='t'>%s</span></b> two three four</div>", "HP 100, 250 and 31" },
		{ "<div id='t' style='width:100px;text-align:center;letter-spacing:1px'>%s</div>", "Level 12-34 clear 5/6" },
	};
	RandomPCG rng(789);
	for (const Face &face : faces) {
		const bool system = face.file[0] == '/';
		if (system && !FileAccess::exists(face.file)) {
			continue;
		}
		Ref<Font> font;
		if (system) {
			Ref<FontFile> f;
			f.instantiate();
			REQUIRE(f->load_dynamic_font(face.file) == OK);
			font = f;
		} else {
			font = TestHtmlUIFlow::Doc::load_font(face.file);
		}
		int64_t twins = 0;
		for (const Body &body : bodies) {
			paragraph_cache_clear();
			const String base = String::utf8(body.text);
			IncPage page(vformat(String(body.html), base), "body, body * { font-family: TwinFace; font-size: 17px }");
			FontResolver::register_font_face("TwinFace", 400, FONT_STYLE_NORMAL, font);
			page.tree.clear();
			page.update(true);
			const int64_t start = paragraph_cache_stats().digit_copies;
			int wrong = 0;
			for (int k = 0; k < 14 && wrong < 2; k++) {
				const String text = random_digits(base, rng);
				const NodeId node = page.dom.get(page.id("t")).first_child;
				page.dom.set_text(node, text);
				page.update();
				const String d = against_unshared(page);
				wrong += d.is_empty() ? 0 : 1;
				CHECK_MESSAGE(d.is_empty(), String(face.file), " '", base, "' -> '", text, "'\n", d);
			}
			twins += paragraph_cache_stats().digit_copies - start;
		}
		if (face.twins == 1) {
			CHECK_MESSAGE(twins >= 10, String(face.file), ": texts shown by other glyphs: ", twins);
		} else if (face.twins == 0) {
			CHECK_MESSAGE(twins == 0, String(face.file), ": texts shown by other glyphs: ", twins);
		}
		FontResolver::clear_font_faces();
	}
}

TEST_CASE("[HtmlUI][TextPatch] a counter in a font whose digits are alike is not shaped again") {
	const char *bodies[] = {
		"<div id='t'>HP 100</div><p>after</p>",
		"<div style='text-align:right'><b><i id='t'>HP 100</i></b></div>",
		"<div class='flex'><div class='item'>a</div><div class='item' id='t'>HP 100</div><div class='grow'>b</div></div>",
		"<div style='letter-spacing:3px' id='t'>HP 100</div>",
		"<div style='text-transform:uppercase' id='t'>HP 100</div>",
		"<div style='white-space:pre' id='t'>HP 100</div>",
		"<div dir='rtl' id='t'>HP 100</div>",
		"<div>one <span id='t'>HP 100</span> two</div>",
		"<div style='width:30px' id='t'>HP 100</div>",
	};
	paragraph_cache_clear();
	const int32_t held = paragraph_cache_stats().held;
	for (const char *body : bodies) {
		IncPage page(body, "body, body * { font-family: PatchOpen; }");
		FontResolver::register_font_face("PatchOpen", 400, FONT_STYLE_NORMAL, TestHtmlUIFlow::Doc::load_font("OpenSans_SemiBold.woff2"));
		page.tree.clear();
		page.update(true);
		const int64_t before = paragraph_cache_stats().digit_copies + paragraph_cache_stats().digits_in_place;
		for (const char *text : { "HP 101", "HP 256", "HP 999", "HP 25", "HP 250", "MP 250", "MP 037", "MP  12", "MP 120", "MP 121", "MP  122", "MP \n 203", " MP 204", "MP 205 ", "MP 206", "MP 11", "MP 12" }) {
			const String d = edit(page, text);
			CHECK_MESSAGE(d.is_empty(), String(body), " -> ", text, "\n", d);
		}
		if (body == bodies[0]) {
			const int64_t copies = paragraph_cache_stats().digit_copies + paragraph_cache_stats().digits_in_place - before; // (the first change makes a copy, the rest write into it)
			CHECK_MESSAGE(copies >= 5, copies);
		}
	}
	CHECK(paragraph_cache_stats().held == held);
}

} // namespace TestHtmlUITextPatch
