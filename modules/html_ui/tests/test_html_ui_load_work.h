/**************************************************************************/
/*  test_html_ui_load_work.h                                              */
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
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_limits.h"
#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/style/style_engine_impl.h"
#include "modules/html_ui/tests/test_html_ui_flow.h"
#include "modules/html_ui/view/html_view.h"

// Tasks 692 and 694 (items 15 and 17 of the first-principles review): loading a page makes few heap blocks, and a view carries only what
// it uses. Each case counts what the code did, as an allocation count read from the allocator (Memory::get_thread_alloc_calls(), the
// calling thread's number of allocations) or as bytes of heap, and asserts the figure the change reaches. The figures before the change
// are in the pending notes (webgpu_notes/pending/692.md and 694.md).

namespace Memory {
uint64_t get_thread_alloc_calls();
} // namespace Memory

namespace TestHtmlUILoadWork {

using namespace HtmlUI;

// The allocations made while it lives, counted for this thread.
struct AllocCount {
	uint64_t start = Memory::get_thread_alloc_calls();
	uint64_t get() const { return Memory::get_thread_alloc_calls() - start; }
};

static String token_dump(const CssTokenList &p_tokens) {
	String out;
	for (const CssToken &k : p_tokens) {
		out += vformat("%d[%s|%s|%s|%d..%d]", (int)k.type, k.value, rtos(k.number), k.number_is_integer ? "i" : "f", k.span.begin, k.span.end);
	}
	return out;
}

static String ints(const Vector<int> &p_list) {
	String out;
	for (int i : p_list) {
		out += itos(i) + ",";
	}
	return out;
}

// Everything a parsed sheet says apart from its selectors (their number is in): the rules, the spans, every declaration's tokens.
static String sheet_dump(const CssStyleSheetData &p_sheet) {
	String out;
	for (const CssRule &r : p_sheet.rules) {
		out += vformat("R%d %d..%d %d..%d %d..%d sel%d n=%s at=%s", (int)r.type, r.span.begin, r.span.end, r.prelude_span.begin, r.prelude_span.end, r.block_span.begin, r.block_span.end, r.selectors.selectors.size(), r.name, String(r.at_name));
		out += " children=" + ints(r.child_rules) + " nested=" + ints(r.nested_rules);
		out += " prelude=" + token_dump(r.prelude) + "\n";
		for (const CssDeclaration &d : r.declarations) {
			out += vformat("  D %s %s %d..%d %d..%d ", String(d.name), d.important ? "!" : "-", d.span.begin, d.span.end, d.value_span.begin, d.value_span.end) + token_dump(d.value) + "\n";
		}
	}
	out += "top=" + ints(p_sheet.top_level);
	for (const String &e : p_sheet.errors) {
		out += "\nE " + e;
	}
	return out;
}

static String dom_dump(const Dom &p_dom) {
	String out;
	for (NodeId i = 0; i < p_dom.size(); i++) {
		const HtmlUI::Node &n = p_dom.get(i);
		out += vformat("N%d t%d %s p%d f%d l%d s%d id=%s %d..%d %d..%d text=%s |", (int)i, (int)n.type, String(n.tag), (int)n.parent, (int)n.first_child, (int)n.last_child, (int)n.next_sibling, String(n.id), n.span.begin, n.span.end, n.start_tag_span.begin, n.start_tag_span.end, n.text);
		for (const StringName &c : n.classes) {
			out += " ." + String(c);
		}
		for (const Attribute &a : n.attributes) {
			out += vformat(" [%s=%s %d..%d %d..%d]", String(a.name), a.value, a.span.begin, a.span.end, a.value_span.begin, a.value_span.end);
		}
		out += "\n";
	}
	return out;
}

static String sheet_text(int p_rules) {
	String s;
	for (int i = 0; i < p_rules; i++) {
		s += vformat(".card%d > .title:hover{margin:0 12px 3px;color:#123456;width:50%%;padding:4px 8px;transition:opacity .3s ease;background:linear-gradient(90deg,#fff 0%%,rgba(0,0,0,.5) 100%%)}\n", i);
		if (i % 10 == 0) {
			s += vformat("@media (min-width:%dpx){.card%d{font-size:1.5em;line-height:1.25}.card%d p{margin:0}}\n", 100 + i, i, i);
		}
	}
	return s;
}

static String page_text(int p_elements) {
	String s = "<!DOCTYPE html><html><body>";
	for (int i = 0; i < p_elements; i++) {
		s += vformat("<div class=\"card a%d\" id=\"i%d\" data-x=\"1\" style=\"margin:1px\">text %d</div>", i % 7, i, i);
	}
	return s + "</body></html>";
}

TEST_CASE("[HtmlUI][LoadWork] a style sheet is parsed with a few allocations per rule") {
	const String text = sheet_text(300);
	Limits limits;
	CssStyleSheetData warm;
	css_parse_stylesheet(text, warm, &limits);
	CssStyleSheetData sheet;
	AllocCount allocs;
	css_parse_stylesheet(text, sheet, &limits);
	const uint64_t count = allocs.get();
	CssTokenList tokens;
	AllocCount token_allocs;
	css_tokenize(text, tokens);
	const uint64_t token_count = token_allocs.get();
	print_line(vformat("LOADWORK css: %d allocations to parse %d rules (%d characters), %d of them to tokenise %d tokens", (int64_t)count, sheet.rules.size(), text.length(), (int64_t)token_count, tokens.size()));
	CHECK(sheet.rules.size() > 300);
	CHECK(sheet.errors.is_empty());
	// What the parser made of this sheet before the change (a hash of every rule, span and declaration token, and of every token).
	CHECK((int64_t)sheet_dump(sheet).hash64() == INT64_C(8963956622304413325));
	CHECK((int64_t)token_dump(tokens).hash64() == INT64_C(7938691451484412620));
	// Before the change: 23,872 allocations to parse, 11,904 of them to tokenise. The tokeniser makes no String for a delimiter and none for the
	// text of a dimension's number, a declaration's value is one block and a scan for the end of a block makes none.
	CHECK_MESSAGE(token_count <= 9500, "tokenising allocated too much");
	CHECK_MESSAGE(count <= 15500, "parsing allocated too much");
}

TEST_CASE("[HtmlUI][LoadWork] the tokeniser's tokens read as they did") {
	CssTokenList t;
	css_tokenize("a{w:12px 1.50 +5 50% 1e3 -.5em;x:#fff < ! > a|b / ;}", t);
	String out;
	for (const CssToken &k : t) {
		if (k.type == CSS_TOKEN_WHITESPACE) {
			continue;
		}
		out += vformat("%d[%s|%s|%s|%d..%d] ", (int)k.type, k.value, rtos(k.number), k.number_is_integer ? "i" : "f", k.span.begin, k.span.end);
	}
	// The line the tokeniser wrote before the change: type[value|number|integer|span]. A delimiter, a dimension (its unit is the value), a
	// number and a percentage (their text is the value) read as they did.
	CHECK(out == "0[a|0.0|f|0..1] 22[|0.0|f|1..2] 0[w|0.0|f|2..3] 15[|0.0|f|3..4] 11[px|12.0|i|4..8] 9[1.50|1.5|f|9..13] 9[+5|5.0|i|14..16] 10[50|50.0|i|17..20] 9[1e3|1000.0|f|21..24] 11[em|-0.5|f|25..30] 16[|0.0|f|30..31] 0[x|0.0|f|31..32] 15[|0.0|f|32..33] 3[fff|0.0|f|33..37] 8[<|0.0|f|38..39] 8[!|0.0|f|40..41] 8[>|0.0|f|42..43] 0[a|0.0|f|44..45] 8[||0.0|f|45..46] 0[b|0.0|f|46..47] 8[/|0.0|f|48..49] 16[|0.0|f|50..51] 23[|0.0|f|51..52] 24[|0.0|f|52..52] ");
}

static const char *TRICKY_SHEET = "@charset \"utf-8\"; @import url(a.css) layer(x);\n@layer a, b.c; /* c */ .a:not(.b)::before{content:\"\\201C é\";width:calc(1px + 2%) !important;--Foo-Bar: 1 {a} [b];color:RED}\n"
								  "@media (min-width: 10px) and (max-width:2e2px){ @supports (display:grid){ p{margin:+.5e1px -0.5em 1E1px 0} } }\n"
								  "@keyframes K{from{opacity:0}50.5%{opacity:.5}to{opacity:1}} a{ &:hover{color:#abc} b & {top:1px} margin:1px 2px; }\n"
								  "@font-face{font-family:\"F\";src:url(\"x.woff2\") format(\"woff2\"),url( y.ttf );unicode-range:U+0025-00FF, u+4??}\n"
								  "@container card (min-width:400px){ .x{display:grid;grid-template-areas:\"a b\" \"c d\"} } bad{ ; ;color } p{color:;} q{width:1e999px;height:9e-9999px} <!-- --> @unknown foo{bar}\n";

TEST_CASE("[HtmlUI][LoadWork] a tricky style sheet parses as it did") {
	Limits limits;
	CssStyleSheetData sheet;
	css_parse_stylesheet(String::utf8(TRICKY_SHEET), sheet, &limits);
	CssTokenList tokens;
	css_tokenize(String::utf8(TRICKY_SHEET), tokens);
	CHECK(sheet.rules.size() == 18);
	CHECK(tokens.size() == 268);
	CHECK(sheet.errors.size() == 2);
	CHECK((int64_t)sheet_dump(sheet).hash64() == INT64_C(2720993934837914671));
	CHECK((int64_t)token_dump(tokens).hash64() == INT64_C(3429221719022652721));
}

TEST_CASE("[HtmlUI][LoadWork] a tricky page parses as it did") {
	const String page = String::utf8("<!DOCTYPE html><!-- c --><html lang=en><head><title>T &amp; é</title><style>p{color:red}</style></head><body class='B' BIND:CLASS.Foo=\"x\" bind:style.--Bar=\"y\">"
									 "<p>one <b>two <i>three</b> four</i> five<table><tr><td>cell é<td>2</table><select><option>a<option selected>b</select><ul><li>x<li>y</ul>"
									 "<div id=d class=\"a  b\" data-ü=1 data-q='\"' hidden title=>&lt;日本&gt;</div><br></br><template><span>in</span></template><textarea>\n x</textarea></body></html>");
	Dom dom;
	Vector<String> errors;
	html_parse_document(page, dom, &errors);
	CHECK(dom.size() == 44);
	CHECK(errors.size() == 2);
	CHECK((int64_t)dom_dump(dom).hash64() == INT64_C(-2831869924111573451));
}

TEST_CASE("[HtmlUI][LoadWork] a page is parsed with a few allocations per element") {
	const String text = page_text(1000);
	Dom warm;
	html_parse_document(text, warm);
	Dom dom;
	AllocCount allocs;
	html_parse_document(text, dom);
	const uint64_t count = allocs.get();
	print_line(vformat("LOADWORK html: %d allocations to parse 1000 elements with 4 attributes each (%d nodes)", (int64_t)count, (int64_t)dom.size()));
	CHECK(dom.size() > 2000);
	CHECK((int64_t)dom_dump(dom).hash64() == INT64_C(-4117193488757419392)); // the tree as it was before the change: nodes, names, values, spans
	// Before the change: 20,043 (about 20 an element: a String and an intern for the tag, and for each attribute a String, a lower-cased copy and an intern).
	CHECK_MESSAGE(count <= 9800, "parsing allocated too much");
}

TEST_CASE("[HtmlUI][LoadWork] the node to box map makes no block per entry") {
	LayoutTree tree;
	AllocCount allocs;
	for (uint32_t i = 1; i <= 2000; i++) {
		tree.node_to_box[i] = i;
	}
	const uint64_t count = allocs.get();
	print_line(vformat("LOADWORK node_to_box: %d allocations for 2000 entries", (int64_t)count));
	CHECK(tree.node_to_box.getptr(1500) != nullptr);
	// Before the change: 2,016 (a HashMap node an entry).
	CHECK_MESSAGE(count <= 40, "the map allocated per entry");
}

TEST_CASE("[HtmlUI][LoadWork] a box tree of a thousand boxes is built with few allocations") {
	TestHtmlUIFlow::Doc d;
	for (int i = 0; i < 1000; i++) {
		d.div(d.body, 100, 10);
	}
	d.layout();
	// A second layout builds the tree again from nothing (a viewport change), after the first has filled the font and style caches.
	AllocCount allocs;
	d.layout(801, 600);
	const uint64_t count = allocs.get();
	print_line(vformat("LOADWORK boxes: %d allocations to build and lay out %d boxes", (int64_t)count, (int64_t)d.tree.boxes.size()));
	CHECK(d.tree.boxes.size() > 1000);
	// Before the change: 3,143 (about three a box: the map's node, a growth of the array of boxes by half, the lists made for each element).
	CHECK_MESSAGE(count <= 1300, "the box tree allocated too much");
}

static HtmlView *new_view() {
	HtmlView *v = memnew(HtmlView);
	v->set_size(Size2(300, 200));
	return v;
}

TEST_CASE("[HtmlUI][LoadWork] a view carries what it uses") {
	print_line(vformat("LOADWORK sizeof(HtmlView) %d, sizeof(StyleEngine::Impl) %d, sizeof(Box) %d", (int64_t)sizeof(HtmlView), (int64_t)sizeof(StyleEngine::Impl), (int64_t)sizeof(Box)));
	print_line(vformat("LOADWORK sizes: Dom %d StyleResult %d LayoutEngine %d LayoutTree %d DisplayList %d CullCache %d PaintCache %d CanvasPainter %d FormControls %d VideoControls %d ViewComponents %d DragDrop %d Pointers %d ViewTimelines %d ViewScrollbars %d ScrollController %d ViewBindings %d ViewLocalization %d Tooltips %d TouchSelection %d TextFx %d ViewTransitions %d Limits %d ResourceGate %d FindState %d MediaEnvironment %d HtmlConsole %d FontDisplay %d",
			(int64_t)sizeof(Dom), (int64_t)sizeof(StyleResult), (int64_t)sizeof(LayoutEngine), (int64_t)sizeof(LayoutTree), (int64_t)sizeof(DisplayList), (int64_t)sizeof(CullCache), (int64_t)sizeof(PaintCache), (int64_t)sizeof(CanvasPainter), (int64_t)sizeof(FormControls), (int64_t)sizeof(VideoControls), (int64_t)sizeof(ViewComponents), (int64_t)sizeof(DragDrop), (int64_t)sizeof(Pointers), (int64_t)sizeof(ViewTimelines),
			(int64_t)sizeof(ViewScrollbars), (int64_t)sizeof(ScrollController), (int64_t)sizeof(ViewBindings), (int64_t)sizeof(ViewLocalization), (int64_t)sizeof(Tooltips), (int64_t)sizeof(TouchSelection), (int64_t)sizeof(TextFx), (int64_t)sizeof(ViewTransitions), (int64_t)sizeof(Limits), (int64_t)sizeof(ResourceGate), (int64_t)sizeof(FindState), (int64_t)sizeof(MediaEnvironment), (int64_t)sizeof(HtmlConsole), (int64_t)sizeof(FontDisplay)));
	// The first view makes what all views share (the user agent sheet, the per thread scratch); the next ones are measured.
	HtmlView *first = new_view();
	first->load_html_string("<style>p{margin:0;padding:2px 4px}</style><p>one</p>");
	first->update_now();
	const int N = 20;
	LocalVector<HtmlView *> empty;
	const uint64_t h0 = Memory::get_mem_usage();
	for (int i = 0; i < N; i++) {
		empty.push_back(new_view());
	}
	const uint64_t h1 = Memory::get_mem_usage();
	LocalVector<HtmlView *> hud;
	for (int i = 0; i < N; i++) {
		HtmlView *v = new_view();
		v->load_html_string("<style>p{margin:0;padding:2px 4px;color:#fc0}</style><div class=hud><p>HP 100</p></div>");
		v->update_now();
		hud.push_back(v);
	}
	const uint64_t h2 = Memory::get_mem_usage();
	const int64_t per_empty = (int64_t)(h1 - h0) / N;
	const int64_t per_hud = (int64_t)(h2 - h1) / N;
	print_line(vformat("LOADWORK heap: %d bytes per empty view, %d bytes per simple HUD view", per_empty, per_hud));
	for (HtmlView *v : empty) {
		memdelete(v);
	}
	for (HtmlView *v : hud) {
		memdelete(v);
	}
	memdelete(first);
	// Before the change: sizeof(HtmlView) 15,648, sizeof(StyleEngine::Impl) 58,416, 75,106 bytes of heap for an empty view and 217,535 for the HUD.
	CHECK_MESSAGE(sizeof(StyleEngine::Impl) <= 6000, "the style engine carries scratch");
	CHECK_MESSAGE(sizeof(HtmlView) <= 13500, "the view carries sub-systems it does not use");
	if (h0 != 0) {
		CHECK_MESSAGE(per_empty <= 20000, "an empty view carries too much");
		CHECK_MESSAGE(per_hud <= 175000, "a simple view carries too much");
	}
}

// Task 738: the first update of a one element view.
// What the first update of a one element view keeps, in bytes, and the heap blocks it asks for. Three views are made so that what a thread keeps
// for all of its views (its cascade scratch) is there before the one that is counted.
static void first_update_cost(int64_t &r_bytes, uint64_t &r_blocks) {
	HtmlView *first = new_view();
	first->load_html_string("<style>p{margin:0}</style><p>one</p>");
	first->update_now();
	for (int i = 0; i < 3; i++) {
		HtmlView *v = new_view();
		const uint64_t m0 = Memory::get_mem_usage();
		const uint64_t a0 = Memory::get_thread_alloc_calls();
		v->load_html_string("<div>x</div>");
		v->update_now();
		r_bytes = (int64_t)(Memory::get_mem_usage() - m0);
		r_blocks = Memory::get_thread_alloc_calls() - a0;
		memdelete(v);
	}
	memdelete(first);
}

TEST_CASE("[HtmlUI][LoadWork][Footprint] the first update of a one element view allocates little") {
	int64_t kept = 0;
	uint64_t blocks = 0;
	first_update_cost(kept, blocks);
	print_line(vformat("FOOTPRINT first update of a one element view: %d bytes kept, %d heap blocks; sizeof(ComputedStyle) %d", kept, (int64_t)blocks, (int64_t)sizeof(ComputedStyle)));
	// Before the change: 100,397 bytes kept (seven ComputedStyles of 6,160 bytes: the body's donor and the two initial containing blocks were three of them).
	if (Memory::get_mem_usage() != 0) {
		CHECK_MESSAGE(kept <= 90000, "the first update of a one element view keeps too much");
	}
}

} // namespace TestHtmlUILoadWork
