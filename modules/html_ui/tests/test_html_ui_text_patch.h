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

} // namespace TestHtmlUITextPatch
