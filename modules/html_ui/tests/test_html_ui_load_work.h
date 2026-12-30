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
		out += vformat("R%d %d..%d %d..%d %d..%d sel%d n=%s at=%s", (int)r.type, r.span.begin, r.span.end, r.prelude_span.begin, r.prelude_span.end, r.block_span.begin, r.block_span.end, r.selectors.selectors.size(), r.at().name, String(r.at().at_name));
		out += " children=" + ints(r.at().child_rules) + " nested=" + ints(r.nested_rules);
		out += " prelude=" + token_dump(r.at().prelude) + "\n";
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
		out += vformat("N%d t%d %s p%d f%d l%d s%d id=%s %d..%d %d..%d text=%s |", (int)i, (int)n.type, String(n.tag), (int)n.parent, (int)n.first_child, (int)n.last_child, (int)n.next_sibling, String(n.id), p_dom.get_span(i).begin, p_dom.get_span(i).end, p_dom.get_start_tag_span(i).begin, p_dom.get_start_tag_span(i).end, n.text);
		for (const StringName &c : n.classes) {
			out += " ." + String(c);
		}
		for (uint32_t k = 0; k < n.attributes.size(); k++) {
			const Attribute &a = n.attributes[k];
			const SourceSpan span = p_dom.get_attribute_span(i, k);
			const SourceSpan value_span = p_dom.get_attribute_value_span(i, k);
			out += vformat(" [%s=%s %d..%d %d..%d]", String(a.name), a.value, span.begin, span.end, value_span.begin, value_span.end);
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

TEST_CASE("[HtmlUI][LoadWork] no room is kept for boxes that display: none does not make") {
	// A tooltip in every cell, all hidden: most of the page's nodes have no box (task 817).
	TestHtmlUIFlow::Doc d;
	for (int i = 0; i < 200; i++) {
		const NodeId cell = d.div(d.body, 100, 10);
		ComputedStyle hidden = TestHtmlUIFlow::Doc::block();
		hidden.display = DISPLAY_NONE;
		const NodeId tip = d.add(cell, "div", hidden);
		for (int k = 0; k < 6; k++) {
			d.add(tip, "div", TestHtmlUIFlow::Doc::block());
		}
	}
	d.layout();
	print_line(vformat("LOADWORK hidden boxes: %d boxes, room for %d, %d nodes", (int64_t)d.tree.boxes.size(), (int64_t)d.tree.boxes.get_capacity(), (int64_t)d.dom.get_live_node_count()));
	CHECK(d.tree.boxes.size() > 200);
	CHECK(d.dom.get_live_node_count() > 1600);
	// Before: room for every node, 1,800 boxes of about 700 bytes for the 203 made.
	CHECK_MESSAGE(d.tree.boxes.get_capacity() <= d.tree.boxes.size() * 3 / 2, "room was kept for hidden boxes");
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
	// A double precision build (precision=double) holds 64-bit reals in styles, boxes and ops, so it has its own bounds: each is its measured
	// figure (14,336; 19,858; 151,706) with the headroom the float bound has over its figure (13,392; 18,858; 146,596).
#ifdef REAL_T_IS_DOUBLE
	const size_t view_bound = 14450;
	const int64_t empty_bound = 20000;
	const int64_t hud_bound = 181000;
#else
	const size_t view_bound = 13500;
	const int64_t empty_bound = 19000;
	const int64_t hud_bound = 175000;
#endif
	CHECK_MESSAGE(sizeof(HtmlView) <= view_bound, "the view carries sub-systems it does not use");
	if (h0 != 0) {
		CHECK_MESSAGE(per_empty <= empty_bound, "an empty view carries too much");
		CHECK_MESSAGE(per_hud <= hud_bound, "a simple view carries too much");
	}
}

// Task 742: what few views use is in a record made on first use. A page that only shows, hovers, clicks, types and scrolls never makes it; the
// first use of a feature that needs state does.
TEST_CASE("[HtmlUI][LoadWork] a plain view never makes the record of rarely used state") {
	Ref<HtmlUITester> t = HtmlUITester::from_html("<style>body{margin:0}#hud{height:80px;overflow:auto}p{margin:0;height:30px}</style><div id=hud><p>HP 100</p><p>MP 20</p><p>XP 5</p><button id=ok>OK</button><input id=name value=x></div>", Vector2(300, 200));
	HtmlView *v = t->get_view();
	REQUIRE(v != nullptr);
	CHECK_FALSE(v->has_rare_state());
	t->hover("#ok");
	t->click("#ok");
	t->focus("#ok");
	t->press_key(Key::ENTER); // ui_accept on a focused element that cannot be dragged
	t->type_text("abc", "#name");
	t->scroll("#hud", Vector2(0, 30));
	t->hover("#hud");
	t->advance(0.5);
	v->set_env_variable("none", ""); // clearing what was never set
	CHECK(v->get_env_variable("none").is_empty());
	CHECK(v->get_selected_text().is_empty());
	CHECK_FALSE(v->has_rare_state());
}

TEST_CASE("[HtmlUI][LoadWork] the record of rarely used state is made by the features that need it") {
	// Each of these makes it, and the feature works through it.
	SUBCASE("a typewriter") {
		Ref<HtmlUITester> t = HtmlUITester::from_html("<style>#a{-godot-typewriter: 40ms}</style><p id=a>Hello there</p>", Vector2(300, 200));
		t->advance(0.1);
		CHECK(t->get_view()->has_rare_state());
		CHECK(t->get_view()->get_element_by_id("a")->get_typewriter_count() > 0);
	}
	SUBCASE("a draggable element pressed") {
		Ref<HtmlUITester> t = HtmlUITester::from_html("<div id=a draggable=true style='height:50px'>A</div><div id=b style='height:50px'>B</div>", Vector2(300, 200));
		t->hover("#b");
		t->click("#b");
		CHECK_FALSE(t->get_view()->has_rare_state());
		t->click("#a");
		CHECK(t->get_view()->has_rare_state());
	}
	SUBCASE("a setting that is kept") {
		Ref<HtmlUITester> t = HtmlUITester::from_html("<p>x</p>", Vector2(300, 200));
		t->get_view()->set_env_variable("Scene", " menu ");
		CHECK(t->get_view()->has_rare_state());
		CHECK(t->get_view()->get_env_variable("scene") == "menu");
	}
	SUBCASE("a selected text") {
		Ref<HtmlUITester> t = HtmlUITester::from_html("<p>some words</p>", Vector2(300, 200));
		t->get_view()->select_all_text();
		CHECK(t->get_view()->has_rare_state());
		CHECK(t->get_view()->get_selected_text().contains("some words"));
	}
}

// Tasks 714 and 738. A display item is one PaintOp; a chunk is a DisplayChunk with its ops and its items. What a list of 2,000 items holds, in bytes
// and heap blocks, is counted by building one from a laid out page, and the first update of a one element view by what it allocates and keeps.
struct ListCost {
	uint64_t bytes = 0;
	uint64_t blocks = 0;
	uint32_t ops = 0;
	uint32_t chunks = 0;
};

static String rows_page(int p_rows) {
	String rows = "<style>body{margin:0} .r{height:6px;background:#8ab;border:1px solid #345}</style>";
	for (int i = 0; i < p_rows; i++) {
		rows += "<div class=r>x</div>";
	}
	return rows;
}

static String chunks_page(int p_count) {
	String chunks = "<style>body{margin:0} .c{display:inline-block;width:20px;height:6px;background:#8ab}</style>";
	for (int i = 0; i < p_count; i++) {
		chunks += "<span class=c>x</span>";
	}
	return chunks;
}

static ListCost build_list_cost(HtmlView *p_view) {
	ListCost c;
	DisplayList list;
	DisplayListContext ctx;
	ctx.retain_chunks = true; // as a view keeps its list
	const uint64_t m0 = Memory::get_mem_usage();
	const uint64_t a0 = Memory::get_thread_alloc_calls();
	build_display_list(p_view->get_layout_tree(), ctx, list);
	c.bytes = Memory::get_mem_usage() - m0;
	c.blocks = Memory::get_thread_alloc_calls() - a0;
	c.ops = list.get_op_count();
	c.chunks = list.chunks_total;
	return c;
}

static HtmlView *page_view(const String &p_html) {
	HtmlView *v = new_view();
	v->set_size(Size2(600, 400));
	v->load_html_string(p_html);
	v->update_now();
	return v;
}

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

TEST_CASE("[HtmlUI][LoadWork][Footprint] a display item is slim and a display list is small") {
	HtmlView *list_view = page_view(rows_page(1000));
	const ListCost list = build_list_cost(list_view);
	memdelete(list_view);
	HtmlView *many_view = page_view(chunks_page(200));
	const ListCost many = build_list_cost(many_view);
	memdelete(many_view);
	const double per_chunk = many.chunks > 1 ? (double)many.blocks / (double)(many.chunks - 1) : 0.0;
	print_line(vformat("FOOTPRINT sizeof(PaintOp) %d sizeof(DisplayChunk) %d sizeof(ChunkItem) %d", (int64_t)sizeof(PaintOp), (int64_t)sizeof(DisplayChunk), (int64_t)sizeof(ChunkItem)));
	print_line(vformat("FOOTPRINT list of %d ops: %d bytes, %d blocks, %d chunks; %d chunks: %d bytes, %d blocks (%.2f blocks a chunk)", (int64_t)list.ops, (int64_t)list.bytes, (int64_t)list.blocks, (int64_t)list.chunks, (int64_t)many.chunks, (int64_t)many.bytes, (int64_t)many.blocks, per_chunk));
	// Before the change: sizeof(PaintOp) 360, a list of 2,001 ops 952,264 bytes, 5.19 heap blocks a chunk.
	// Double precision: sizeof(PaintOp) 296 and 399 bytes an op (float: 232 and 322), with the float bounds' headroom.
#ifdef REAL_T_IS_DOUBLE
	const size_t op_bound = 306;
	const uint64_t list_bytes_per_op = 421;
#else
	const size_t op_bound = 240;
	const uint64_t list_bytes_per_op = 340;
#endif
	CHECK_MESSAGE(sizeof(PaintOp) <= op_bound, "a display item carries what only some kinds use");
	if (Memory::get_mem_usage() != 0) {
		CHECK_MESSAGE(list.ops >= 2000, "the page makes at least 2,000 items");
		CHECK_MESSAGE(list.bytes <= (uint64_t)list.ops * list_bytes_per_op, "a display list is too large");
		CHECK_MESSAGE(per_chunk <= 2.5, "a chunk takes too many heap blocks");
	}
}

TEST_CASE("[HtmlUI][LoadWork][Footprint] the first update of a one element view allocates little") {
	int64_t kept = 0;
	uint64_t blocks = 0;
	first_update_cost(kept, blocks);
	print_line(vformat("FOOTPRINT first update of a one element view: %d bytes kept, %d heap blocks; sizeof(ComputedStyle) %d", kept, (int64_t)blocks, (int64_t)sizeof(ComputedStyle)));
	// Before the change: 100,397 bytes kept (seven ComputedStyles of 6,160 bytes: the body's donor and the two initial containing blocks were three of them).
	// Task 923: 40,563, from about 66,000 (a cascade of 18 KB kept for @starting-style rules, 8 KB more of ops texture).
	if (Memory::get_mem_usage() != 0) {
		CHECK_MESSAGE(kept <= 52000, "the first update of a one element view keeps too much");
	}
}

// Task 682: what a computed style costs. A page of 400 elements whose styles all differ (a margin of its own each) keeps one style apiece, and a
// page of 400 elements with one class keeps one in all. The heap a view keeps for the first page, divided by its elements, is the cost of a style
// and what hangs from it.
static int64_t kept_by_page(const String &p_html, int &r_elements, StyleEngine::StyleCounts &r_counts) {
	HtmlView *first = new_view();
	first->load_html_string("<style>p{margin:0}</style><p>one</p>");
	first->update_now();
	HtmlView *v = new_view();
	v->set_size(Size2(600, 400));
	const uint64_t m0 = Memory::get_mem_usage();
	v->load_html_string(p_html);
	v->update_now();
	const int64_t bytes = (int64_t)(Memory::get_mem_usage() - m0);
	r_counts = v->get_style_engine().count_styles(v->get_dom(), v->get_style_result());
	r_elements = (int)r_counts.styled_nodes;
	memdelete(v);
	memdelete(first);
	return bytes;
}

TEST_CASE("[HtmlUI][LoadWork][StyleSize] a computed style is half of what it was and an element keeps little of it") {
	String distinct = "<body>";
	String same = "<style>.c{margin:3px;padding:2px;color:#123456}</style><body>";
	for (int i = 0; i < 400; i++) {
		distinct += vformat("<div style=\"margin:%dpx\">x</div>", i + 1);
		same += "<div class=c>x</div>";
	}
	int distinct_elements = 0;
	int same_elements = 0;
	StyleEngine::StyleCounts distinct_counts;
	StyleEngine::StyleCounts same_counts;
	const int64_t distinct_bytes = kept_by_page(distinct, distinct_elements, distinct_counts);
	const int64_t same_bytes = kept_by_page(same, same_elements, same_counts);
	print_line(vformat("STYLESIZE sizeof(ComputedStyle) %d", (int64_t)sizeof(ComputedStyle)));
	print_line(vformat("STYLESIZE 400 distinct styles: %d bytes kept for %d elements (%d a element), %d unique styles of %d instances", distinct_bytes, (int64_t)distinct_elements, distinct_bytes / MAX(distinct_elements, 1), distinct_counts.unique_styles, distinct_counts.total()));
	print_line(vformat("STYLESIZE 400 alike: %d bytes kept for %d elements (%d a element), %d unique styles of %d instances", same_bytes, (int64_t)same_elements, same_bytes / MAX(same_elements, 1), same_counts.unique_styles, same_counts.total()));
	// Before the change: sizeof(ComputedStyle) 6,168 (14,333 bytes an element of the page of distinct styles).
	// Task 683 moved the members few elements set into records of the ones set together (3,080 bytes before).
	CHECK_MESSAGE(sizeof(ComputedStyle) <= 1696, "the computed style carries members that almost no element sets");
}

// Task 682: the anonymous boxes made one after another under a parent share one style (they were a heap style each).
TEST_CASE("[HtmlUI][LoadWork][StyleSize] the anonymous boxes of one parent share a style") {
	HtmlView *v = page_view("<div id=d>one<p>a</p>two<p>b</p>three<p>c</p>four</div>");
	const LayoutTree &tree = v->get_layout_tree();
	const NodeId div = v->get_element_by_id("d")->get_node();
	HashSet<const ComputedStyle *> styles;
	int anonymous = 0;
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		const Box &b = tree.boxes[i];
		if (b.anonymous && b.type == BOX_BLOCK_CONTAINER && b.style && b.parent != INVALID_BOX && tree.boxes[b.parent].node == div) {
			anonymous++;
			styles.insert(b.style);
		}
	}
	print_line(vformat("STYLESIZE %d anonymous block boxes of %d styles", anonymous, (int64_t)styles.size()));
	CHECK(anonymous >= 4);
	CHECK(styles.size() == 1);
	memdelete(v);
}

static double median_of(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

// Timing for tasks 714 and 738 (HTMLUI_BENCH=1 prints `BENCH {...}`): building a list of 2,000 items from a laid out page, a frame of a busy page, creating
// 100 one element views; and the byte and block counts above.
TEST_CASE("[HtmlUI][LoadWork][Footprint][FootprintBench] benchmark: a display list, a busy frame and new views (tasks 714 and 738)") {
	const bool real = OS::get_singleton()->has_environment("HTMLUI_BENCH");
	const int rounds = real ? 21 : 2;
	const auto now_us = []() { return (double)OS::get_singleton()->get_ticks_usec(); };

	HtmlView *list_view = page_view(rows_page(1000));
	HtmlView *many_view = page_view(chunks_page(200));
	String busy = "<style>body{margin:0;font:14px sans-serif} .row{height:22px;display:flex;gap:4px;background:#223} .row b{width:60px;color:#fc0} .row.hot{background:#845;border:1px solid #fff;box-shadow:0 0 4px #000} .row i{opacity:.8}</style><div id='l'>";
	for (int i = 0; i < 300; i++) {
		busy += vformat("<div class='row' id='r%d'><b>%d</b><i>item %d</i><span style='-webkit-text-stroke:1px #000'>score</span></div>", i, i, i);
	}
	busy += "</div>";
	HtmlView *busy_view = page_view(busy);

	Vector<double> build_us, many_us, frame_us, views_us;
	for (int round = 0; round < rounds + 1; round++) {
		double t = now_us();
		{
			DisplayList list;
			DisplayListContext ctx;
			ctx.retain_chunks = true;
			build_display_list(list_view->get_layout_tree(), ctx, list);
		}
		const double t_build = now_us() - t;
		t = now_us();
		{
			DisplayList list;
			DisplayListContext ctx;
			ctx.retain_chunks = true;
			build_display_list(many_view->get_layout_tree(), ctx, list);
		}
		const double t_many = now_us() - t;
		t = now_us();
		for (int i = 0; i < 20; i++) {
			Ref<HtmlElement> row = busy_view->get_element_by_id(vformat("r%d", (round * 20 + i) % 300));
			row->toggle_class("hot");
			busy_view->process_frame_for_test(0.016);
		}
		const double t_frame = (now_us() - t) / 20.0;
		t = now_us();
		LocalVector<HtmlView *> views;
		for (int i = 0; i < 100; i++) {
			HtmlView *v = new_view();
			v->load_html_string("<div>x</div>");
			v->update_now();
			views.push_back(v);
		}
		const double t_views = now_us() - t;
		for (HtmlView *v : views) {
			memdelete(v);
		}
		if (round > 0) {
			build_us.push_back(t_build);
			many_us.push_back(t_many);
			frame_us.push_back(t_frame);
			views_us.push_back(t_views);
		}
	}
	const ListCost list = build_list_cost(list_view);
	const ListCost many = build_list_cost(many_view);
	int64_t kept = 0;
	uint64_t blocks = 0;
	first_update_cost(kept, blocks);
	if (real) {
		print_line(vformat("BENCH {\"build_us\":%d,\"chunks_us\":%d,\"frame_us\":%d,\"views_us\":%d,\"list_bytes\":%d,\"list_blocks\":%d,\"chunk_blocks_x100\":%d,\"first_update_bytes\":%d,\"first_update_blocks\":%d,\"op_bytes\":%d}",
				(int64_t)median_of(build_us), (int64_t)median_of(many_us), (int64_t)median_of(frame_us), (int64_t)median_of(views_us), (int64_t)list.bytes, (int64_t)list.blocks,
				(int64_t)(many.chunks > 1 ? 100.0 * (double)many.blocks / (double)(many.chunks - 1) : 0.0), kept, (int64_t)blocks, (int64_t)sizeof(PaintOp)));
	}
	memdelete(list_view);
	memdelete(many_view);
	memdelete(busy_view);
}

// Task 699: a layout box is small, and what few boxes use is in side records. The bytes a page's boxes take: the array of boxes, plus the side
// records the boxes made, counted per box, for a page of plain blocks, a busy flex page and a page that uses a little of everything.
static String mixed_page() {
	String page = "<style>body{margin:0;font:14px sans-serif} .g{display:grid;grid-template-columns:repeat(4,60px);gap:2px} table{border-collapse:collapse} td{border:1px solid #000;padding:2px} .s{position:sticky;top:0} .a{position:absolute;left:3px;top:4px} .m{column-count:2;width:300px} .sc{height:40px;overflow:auto}</style>";
	for (int i = 0; i < 20; i++) {
		page += vformat("<ul><li>one %d</li><li>two <b>bold</b> <i>italic</i></li></ul>", i);
		page += "<div class=g><div>a</div><div>b</div><div>c</div><div>d</div><div>e</div><div>f</div></div>";
		page += "<table><tr><td>1</td><td>2</td><td>3</td></tr><tr><td>4</td><td>5</td><td>6</td></tr></table>";
		page += "<div class=m><p>Some words that wrap over the two columns of this block, again and again.</p></div>";
		page += "<div class=sc><p>scrolled</p><p>text</p><p>more</p></div><div class=s>sticky</div><div style='position:relative;left:2px'>rel<span class=a>abs</span></div>";
		page += "<ruby>base<rt>ann</rt></ruby> <input value=x> <button>b</button>";
	}
	return page;
}

static String busy_rows_page() {
	String busy = "<style>body{margin:0;font:14px sans-serif} .row{height:22px;display:flex;gap:4px;background:#223} .row b{width:60px;color:#fc0} .row i{opacity:.8}</style><div id='l'>";
	for (int i = 0; i < 300; i++) {
		busy += vformat("<div class='row' id='r%d'><b>%d</b><i>item %d</i><span>score</span></div>", i, i, i);
	}
	return busy + "</div>";
}

static void box_memory(const char *p_name, const String &p_html, int64_t &r_boxes, int64_t &r_bytes_per_box) {
	HtmlView *v = page_view(p_html);
	const LayoutTree &tree = v->get_layout_tree();
	uint64_t bytes = (uint64_t)tree.boxes.get_capacity() * sizeof(Box);
	for (const Box &b : tree.boxes) {
		bytes += b.side_bytes();
	}
	r_boxes = (int64_t)tree.boxes.size();
	r_bytes_per_box = r_boxes > 0 ? (int64_t)(bytes / (uint64_t)r_boxes) : 0;
	print_line(vformat("LOADWORK box memory %s: %d boxes, %d bytes per box (the array of boxes and the side records)", p_name, r_boxes, r_bytes_per_box));
	memdelete(v);
}

TEST_CASE("[HtmlUI][LoadWork][BoxSize] a layout box is small") {
	print_line(vformat("LOADWORK sizeof(Box) %d", (int64_t)sizeof(Box)));
	int64_t boxes = 0, plain = 0, busy = 0, mixed = 0;
	box_memory("plain blocks", rows_page(1000), boxes, plain);
	box_memory("busy flex rows", busy_rows_page(), boxes, busy);
	box_memory("a little of everything", mixed_page(), boxes, mixed);
	CHECK(boxes > 500);
	// Before the change: sizeof(Box) 1144 and about that many bytes per box (the array doubles, so a little more).
#ifdef REAL_T_IS_DOUBLE
	const size_t box_limit = 800; // (its rectangles and vectors are twice the size)
#else
	const size_t box_limit = 700;
#endif // REAL_T_IS_DOUBLE
	CHECK_MESSAGE(sizeof(Box) <= box_limit, "a layout box carries what few boxes use");
	CHECK_MESSAGE(plain <= 900, "plain blocks take too much");
	CHECK_MESSAGE(busy <= 1000, "flex rows take too much");
	CHECK_MESSAGE(mixed <= 1000, "a page of everything takes too much");
}

} // namespace TestHtmlUILoadWork
