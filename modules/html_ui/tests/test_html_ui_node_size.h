/**************************************************************************/
/*  test_html_ui_node_size.h                                              */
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
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_view.h"

// Task 693 (item 16 of the first-principles review): smaller nodes, selectors and style sheets. Each case reads a size or a count off the
// code: sizeof of the structs every page pays for, the heap a built-in sheet keeps, and the blocks a page of indented markup holds.
// Before the change (x86-64, single precision): sizeof(Node) 184, sizeof(Selector) 40, the built-in sheet's text kept as UTF-32 (about 340 KB),
// a block for each white space text node.

namespace Memory {
uint64_t get_thread_alloc_calls();
} // namespace Memory

namespace TestHtmlUINodeSize {

using namespace HtmlUI;

TEST_CASE("[HtmlUI][LoadWork][NodeSize] a node and a selector carry what they use") {
	print_line(vformat("NODESIZE sizeof(Node) %d, sizeof(Attribute) %d, sizeof(Selector) %d, sizeof(CompoundSelector) %d, sizeof(SimpleSelector) %d, sizeof(CssRule) %d",
			(int64_t)sizeof(HtmlUI::Node), (int64_t)sizeof(Attribute), (int64_t)sizeof(Selector), (int64_t)sizeof(CompoundSelector), (int64_t)sizeof(SimpleSelector), (int64_t)sizeof(CssRule)));
	// Before the change: sizeof(Node) 184 (a text node carried the element's fields and an element the text's, the localiser's cache and a field nobody read).
	CHECK_MESSAGE(sizeof(HtmlUI::Node) <= 128, "a node carries what only some kinds use");
	// Before the change: sizeof(Selector) 40 (four hashes of the ancestors that nothing read).
	CHECK_MESSAGE(sizeof(Selector) <= 24, "a selector carries what nothing reads");
	// Before task 769: sizeof(CssRule) 232 (every style rule held the at-rule's name, prelude, child list, layer names, two scope selector lists, import
	// layer and keyframes).
	CHECK_MESSAGE(sizeof(CssRule) <= 104, "a style rule carries what only an at-rule uses");
	// Before task 769: sizeof(Node) 128 and sizeof(Attribute) 32 (the source spans of both, 16 bytes each, were in them).
	CHECK_MESSAGE(sizeof(HtmlUI::Node) <= 112, "a node carries where it was in the text");
	CHECK_MESSAGE(sizeof(Attribute) <= 16, "an attribute carries where it was in the text");
}

// An at-rule keeps its fields in a block the rule owns (task 769): a style rule holds none, and a copy of a sheet (the style engine keeps the
// old parse of an edited one) owns its own.
TEST_CASE("[HtmlUI][LoadWork][NodeSize] an at-rule's fields are the rule's own, and a style rule has none") {
	const String src = "@import url(a.css) layer(lib);\na { color: red }\n@media (min-width: 10px) { b { color: blue } }\n@keyframes spin { from { opacity: 0 } to { opacity: 1 } }\n"
					   "@layer base, theme;\n@scope (.x) to (.y) { c { color: red } }\n";
	CssStyleSheetData sheet;
	css_parse_stylesheet(src, sheet);
	REQUIRE(sheet.top_level.size() == 6);
	const CssRule &style = sheet.rules[sheet.top_level[1]];
	CHECK(style.at().at_name == StringName());
	CHECK(style.at().child_rules.is_empty());
	CHECK(style.at().keyframes.is_empty());
	const CssRule &media = sheet.rules[sheet.top_level[2]];
	CHECK(media.at().at_name == "media");
	CHECK(media.at().child_rules.size() == 1);
	const CssRule &kf = sheet.rules[sheet.top_level[3]];
	CHECK(kf.at().name == "spin");
	CHECK(kf.at().keyframes.size() == 2);
	CHECK(sheet.rules[sheet.top_level[4]].at().layer_names.size() == 2);
	CHECK(sheet.rules[sheet.top_level[0]].at().import_has_layer);
	CHECK(sheet.rules[sheet.top_level[5]].at().has_scope_end);

	// A copy owns its own: changing the copy leaves the first alone, and the other way round.
	CssStyleSheetData copy = sheet;
	copy.rules.write[sheet.top_level[3]].at_mut().name = "other";
	copy.rules.write[sheet.top_level[2]].at_mut().child_rules.clear();
	CHECK(copy.rules[sheet.top_level[3]].at().name == "other");
	CHECK(sheet.rules[sheet.top_level[3]].at().name == "spin");
	CHECK(sheet.rules[sheet.top_level[2]].at().child_rules.size() == 1);
	CHECK(copy.rules[sheet.top_level[3]].at().keyframes.size() == 2);
	// Writing a style rule's at-rule data makes it; reading never did.
	copy.rules.write[sheet.top_level[1]].at_mut().name = "x";
	CHECK(copy.rules[sheet.top_level[1]].at().name == "x");
	CHECK(sheet.rules[sheet.top_level[1]].at().name.is_empty());
}

// The text of a built-in sheet is made when a tool asks, and the sheet keeps none.
TEST_CASE("[HtmlUI][LoadWork][NodeSize] the built-in sheets keep no copy of their text") {
	for (int snapshot = 0; snapshot < 2; snapshot++) {
		StyleEngine::release_shared_sheets();
		StyleEngine::set_user_agent_snapshot_disabled_for_test(snapshot == 1);
		const String text = StyleEngine::get_user_agent_source_for_test(false);
		const uint64_t before = Memory::get_mem_usage();
		const CssStyleSheetData *sheet = StyleEngine::get_user_agent_sheet_for_test(false);
		const int64_t kept = (int64_t)(Memory::get_mem_usage() - before);
		REQUIRE(sheet != nullptr);
		print_line(vformat("NODESIZE the standard built-in sheet (%s) keeps %d bytes; its text is %d characters, %d bytes as UTF-32", snapshot ? "parsed" : "from the snapshot", kept, (int64_t)text.length(), (int64_t)text.length() * 4));
		CHECK_MESSAGE(sheet->source.is_empty(), "the sheet holds its text");
		CHECK(sheet->rules.size() > 100);
		// What a tool reads is the same text it always was.
		CHECK(sheet->get_source() == text);
		const CssRule &rule = sheet->rules[sheet->rules.size() / 2];
		REQUIRE(rule.prelude_span.is_valid());
		CHECK(sheet->get_source().substr(rule.prelude_span.begin, rule.prelude_span.end - rule.prelude_span.begin).strip_edges().length() > 0);
		if (Memory::get_mem_usage() != 0) {
			// Parsed, before the change: 1,431,812 bytes (the text was 348,712 of them, 4 bytes a character, beside the rules, selectors and
			// tokens parsed from it); after: 1,055,264. From the snapshot (which makes the sheet's index with it), after: 1,309,040, and
			// 348,712 more before.
			CHECK_MESSAGE(kept < (snapshot == 1 ? 1200000 : 1450000), "the sheet keeps too much");
		}
		const CssStyleSheetData *quirks = StyleEngine::get_user_agent_sheet_for_test(true);
		CHECK(quirks->source.is_empty());
		CHECK(quirks->get_source() == StyleEngine::get_user_agent_source_for_test(true));
	}
	StyleEngine::release_shared_sheets();
	StyleEngine::set_user_agent_snapshot_disabled_for_test(false);
}

// A tool that asks the page for the rules that matched an element still reads their selectors and values off the text.
TEST_CASE("[HtmlUI][LoadWork][NodeSize] the styles pane reads a built-in rule's selector") {
	StyleEngine::release_shared_sheets();
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->load_html_string("<div id=d><p id=p>x</p></div>");
	view->update_now();
	const Array entries = view->get_matched_declarations(view->get_element_by_id("d"));
	int built_in = 0;
	for (int i = 0; i < entries.size(); i++) {
		const Dictionary e = entries[i];
		if (String(e.get("kind", String())) == "ua") {
			built_in++;
			CHECK_MESSAGE(String(e.get("selector", String())).length() > 0, "the built-in rule of ", String(e.get("property", String())), " names no selector");
			CHECK_MESSAGE(String(e.get("value", String())).length() > 0, "the built-in rule of ", String(e.get("property", String())), " has no value");
		}
	}
	CHECK(built_in > 0);
	memdelete(view);
}

namespace {
// A translation that wraps the text, so the cache is seen to work: `calls` counts the asks.
class Wrapper : public TextLocalizer {
public:
	int calls = 0;
	bool paragraph = false;
	bool localize_text(const Dom &p_dom, NodeId p_text_node, String &r_out, bool &r_paragraph) override {
		calls++;
		r_out = "[" + p_dom.get(p_text_node).text + "]";
		r_paragraph = paragraph;
		return true;
	}
	bool localize_attribute(const Dom &p_dom, NodeId p_element, const StringName &p_name, const String &p_source, String &r_out) override { return false; }
};
} // namespace

// The localiser's cache is in the Dom and not in each node: it still follows the text, the language and the node.
TEST_CASE("[HtmlUI][LoadWork][NodeSize] the localised text of a node is kept beside the document") {
	Dom dom;
	Wrapper wrapper;
	dom.set_localizer(&wrapper);
	const NodeId parent = dom.create_element(StringName("p"));
	dom.append_child(dom.get_document(), parent);
	const NodeId text = dom.create_text("one");
	dom.append_child(parent, text);
	CHECK(dom.get_display_text(text) == "[one]");
	CHECK(dom.get_display_text(text) == "[one]");
	CHECK_MESSAGE(wrapper.calls == 1, "a second read asked the localiser again");
	dom.set_text(text, "two");
	CHECK(dom.get_display_text(text) == "[two]");
	CHECK(wrapper.calls == 2);
	dom.bump_localization();
	CHECK(dom.get_display_text(text) == "[two]");
	CHECK(wrapper.calls == 3);
	CHECK_FALSE(dom.is_display_paragraph(text));
	wrapper.paragraph = true;
	dom.bump_localization();
	CHECK(dom.get_display_text(text) == "[two]");
	CHECK(dom.is_display_paragraph(text));
	// A paragraph's text is asked again when the document changed.
	const int asked = wrapper.calls;
	dom.set_attribute(parent, StringName("title"), "x");
	CHECK(dom.get_display_text(text) == "[two]");
	CHECK(wrapper.calls > asked);
	// A node made in the slot of a freed one starts with nothing cached: it must not show the old text.
	wrapper.paragraph = false;
	dom.destroy_subtree(text);
	const NodeId again = dom.create_text("two");
	CHECK(again == text);
	const int before = wrapper.calls;
	CHECK(dom.get_display_text(again) == "[two]");
	CHECK_MESSAGE(wrapper.calls == before + 1, "the new node reused the old node's cache");
	CHECK_FALSE(dom.is_display_paragraph(again));
	dom.set_localizer(nullptr);
}

// The white space between the tags of an indented page is a few strings, and the nodes of equal white space share one.
TEST_CASE("[HtmlUI][LoadWork][NodeSize] the white space between tags is shared") {
	String page = "<!DOCTYPE html>\n<html>\n<body>\n";
	const int rows = 300;
	for (int i = 0; i < rows; i++) {
		page += vformat("\t<div class=\"row\">\n\t\t<span>%d</span>\n\t\t<b>x</b>\n\t</div>\n", i);
	}
	page += "</body>\n</html>\n";
	Dom warm;
	html_parse_document(page, warm);
	Dom dom;
	const uint64_t calls = Memory::get_thread_alloc_calls();
	html_parse_document(page, dom);
	const int64_t allocations = (int64_t)(Memory::get_thread_alloc_calls() - calls);
	int blank = 0;
	HashSet<const void *> buffers;
	for (NodeId i = 0; i < dom.size(); i++) {
		const HtmlUI::Node &n = dom.get(i);
		if (n.type == NODE_TEXT && n.text.length() > 0 && n.text.strip_edges().is_empty()) {
			blank++;
			buffers.insert(n.text.ptr());
		}
	}
	print_line(vformat("NODESIZE %d white space nodes in %d buffers, %d allocations to parse %d nodes", blank, (int64_t)buffers.size(), allocations, (int64_t)dom.size()));
	CHECK(blank > rows * 3);
	// Before the change: one buffer for each of them.
	CHECK_MESSAGE(buffers.size() <= 8, "the white space nodes do not share their text");
	// The text of the page is what it was.
	String text;
	for (NodeId i = 0; i < dom.size(); i++) {
		if (dom.get(i).type == NODE_TEXT) {
			text += dom.get(i).text;
		}
	}
	String expected;
	for (NodeId i = 0; i < warm.size(); i++) {
		if (warm.get(i).type == NODE_TEXT) {
			expected += warm.get(i).text;
		}
	}
	CHECK(text == expected);
	CHECK(text.contains("\n\t\t"));
	CHECK(text.length() > rows * 10);
}

static NodeId node_size_find(const Dom &p_dom, const char *p_tag) {
	for (NodeId n = 0; n != INVALID_NODE; n = p_dom.next_in_tree_order(n, 0)) {
		if (p_dom.get(n).type == NODE_ELEMENT && p_dom.get(n).tag == p_tag) {
			return n;
		}
	}
	return INVALID_NODE;
}

static String node_size_text(const String &p_source, const SourceSpan &p_span) {
	return p_span.is_valid() ? p_source.substr(p_span.begin, p_span.end - p_span.begin) : String("<none>");
}

// Where a node came from in the parsed text is kept beside the nodes (task 769), and follows what happens to the node and its attributes.
TEST_CASE("[HtmlUI][LoadWork][NodeSize] the spans follow the attributes that are removed, changed and added") {
	const String src = "<div id=\"a\" class=\"b\" title=\"c\">x</div>";
	Dom dom;
	REQUIRE(html_parse_document(src, dom) == OK);
	const NodeId div = node_size_find(dom, "div");
	REQUIRE(div != INVALID_NODE);
	CHECK(node_size_text(src, dom.get_span(div)) == src.substr(0, src.length()));
	CHECK(node_size_text(src, dom.get_start_tag_span(div)) == "<div id=\"a\" class=\"b\" title=\"c\">");
	REQUIRE(dom.get(div).attributes.size() == 3);
	CHECK(node_size_text(src, dom.get_attribute_span(div, 1)) == "class=\"b\"");
	CHECK(node_size_text(src, dom.get_attribute_value_span(div, 2)) == "c");
	CHECK_FALSE(dom.get_attribute_value_span(div, 3).is_valid()); // past the attributes

	// The one in the middle goes: the one after it moves up with its spans.
	dom.remove_attribute(div, "class");
	REQUIRE(dom.get(div).attributes.size() == 2);
	CHECK(node_size_text(src, dom.get_attribute_value_span(div, 0)) == "a");
	CHECK(node_size_text(src, dom.get_attribute_value_span(div, 1)) == "c");
	CHECK(node_size_text(src, dom.get_attribute_span(div, 1)) == "title=\"c\"");
	// A new value is not what the text says: that attribute has no spans, the others keep theirs.
	dom.set_attribute(div, "title", "d");
	CHECK_FALSE(dom.get_attribute_value_span(div, 1).is_valid());
	CHECK_FALSE(dom.get_attribute_span(div, 1).is_valid());
	CHECK(node_size_text(src, dom.get_attribute_value_span(div, 0)) == "a");
	// A new attribute has none either, and the old ones are where they were.
	dom.set_attribute(div, "lang", "en");
	REQUIRE(dom.get(div).attributes.size() == 3);
	CHECK_FALSE(dom.get_attribute_value_span(div, 2).is_valid());
	CHECK(node_size_text(src, dom.get_attribute_value_span(div, 0)) == "a");
	// New text is not what the text says either.
	const NodeId text = dom.get(div).first_child;
	REQUIRE(text != INVALID_NODE);
	CHECK(node_size_text(src, dom.get_span(text)) == "x");
	dom.set_text(text, "y");
	CHECK_FALSE(dom.get_span(text).is_valid());

	// A clone keeps what an error message needs, the line of an attribute's value, and not the whole attribute's.
	LocalVector<NodeId> pairs;
	const NodeId copy = dom.clone_subtree(div, pairs);
	REQUIRE(copy != INVALID_NODE);
	CHECK(node_size_text(src, dom.get_attribute_value_span(copy, 0)) == "a");
	CHECK_FALSE(dom.get_attribute_span(copy, 0).is_valid());
	CHECK_FALSE(dom.get_span(copy).is_valid());

	// A slot given to a new node does not hand it the spans of the node that was in it.
	dom.destroy_subtree(div);
	const NodeId again = dom.create_element("p");
	dom.set_attribute(again, "id", "z");
	CHECK_FALSE(dom.get_span(again).is_valid());
	CHECK_FALSE(dom.get_start_tag_span(again).is_valid());
	CHECK_FALSE(dom.get_attribute_value_span(again, 0).is_valid());
}

// Nodes a script makes have no record, and a page of them costs nothing of this. The records of nodes that are freed are closed up.
TEST_CASE("[HtmlUI][LoadWork][NodeSize] nodes made by script have no spans, and freed ones leave none behind") {
	String page = "<!DOCTYPE html><html><body>";
	const int rows = 300;
	for (int i = 0; i < rows; i++) {
		page += vformat("<div class=\"row\" id=\"r%d\"><span title=\"t\">%d</span><b>x</b></div>", i, i);
	}
	page += "</body></html>";
	Dom dom;
	const uint64_t before = Memory::get_mem_usage();
	REQUIRE(html_parse_document(page, dom) == OK);
	const int64_t parsed = (int64_t)(Memory::get_mem_usage() - before);
	const uint64_t spans = dom.get_source_bytes();
	int64_t attributes = 0;
	for (NodeId i = 0; i < dom.size(); i++) {
		attributes += dom.get(i).attributes.size();
	}
	// What the same spans took in the nodes before: 16 bytes in each node and 16 in each attribute.
	const int64_t inline_before = (int64_t)dom.size() * 16 + attributes * 16;
	print_line(vformat("NODESIZE a parsed page of %d nodes and %d attributes: %d bytes of heap, spans beside the nodes %d bytes (inline before: %d bytes), sizeof(Node) %d, sizeof(Attribute) %d",
			(int64_t)dom.size(), attributes, parsed, (int64_t)spans, inline_before, (int64_t)sizeof(HtmlUI::Node), (int64_t)sizeof(Attribute)));
	CHECK(spans > 0);
	// An element's spans take 4 bytes more than they did in the node (its place in the table), a text node's 4 less.
	CHECK_MESSAGE(spans <= (uint64_t)(inline_before + (int64_t)dom.size() * 4), "the spans take more than they did in the nodes");

	// A thousand nodes made by script, with attributes: the spans take nothing more.
	const NodeId body = dom.get_body();
	for (int i = 0; i < 1000; i++) {
		const NodeId n = dom.create_element("p");
		dom.set_attribute(n, "class", "x");
		dom.append_child(body, n);
	}
	CHECK(dom.get_source_bytes() == spans);

	// Nodes with spans made and freed over and over (a row from a template keeps its text's span): the table does not grow with the turnover.
	const uint64_t start = dom.get_source_bytes();
	uint64_t most = start;
	for (int round = 0; round < 3000; round++) {
		const NodeId row = dom.create_element("div");
		dom.set_attribute(row, "class", "x");
		dom.set_attribute_spans(row, 0, SourceSpan{ 1, 5 }, SourceSpan{ 3, 4 });
		dom.set_start_tag_span(row, SourceSpan{ 1, 9 });
		dom.set_span(row, SourceSpan{ 1, 20 });
		const NodeId text = dom.create_text("t");
		dom.set_span(text, SourceSpan{ 9, 10 });
		dom.append_child(row, text);
		dom.append_child(body, row);
		CHECK(dom.get_attribute_value_span(row, 0).begin == 3);
		dom.destroy_subtree(row);
		most = MAX(most, dom.get_source_bytes());
	}
	print_line(vformat("NODESIZE after 3000 rows made and freed: %d bytes of spans, at most %d, from %d", (int64_t)dom.get_source_bytes(), (int64_t)most, (int64_t)start));
	CHECK_MESSAGE(most < start + 200000, "the spans of freed nodes pile up");
	// The parsed page's own spans are where they were.
	const NodeId first = node_size_find(dom, "span");
	REQUIRE(first != INVALID_NODE);
	CHECK(node_size_text(page, dom.get_attribute_value_span(first, 0)) == "t");
	CHECK(node_size_text(page, dom.get_span(first)).begins_with("<span title"));
}

// What flat selector storage (a selector's simple selectors in one block, DOM-13) would save on the built-in sheet, counted off the sheet: the blocks a
// selector is made of now (its compounds, and the simple selectors of each) and the one block it would be. Not a check of the code, a number for the board.
static void node_size_count_selectors(const SelectorList &p_list, int64_t &r_selectors, int64_t &r_compounds, int64_t &r_simples) {
	for (const Selector &sel : p_list.selectors) {
		r_selectors++;
		r_compounds += sel.compounds.size();
		for (const CompoundSelector &c : sel.compounds) {
			r_simples += c.simple.size();
			for (const SimpleSelector &ss : c.simple) {
				if (ss.argument) {
					node_size_count_selectors(*ss.argument, r_selectors, r_compounds, r_simples);
				}
			}
		}
	}
}

TEST_CASE("[HtmlUI][LoadWork][NodeSize] selector storage of the built-in sheet") {
	StyleEngine::release_shared_sheets();
	const CssStyleSheetData *sheet = StyleEngine::get_user_agent_sheet_for_test(false);
	REQUIRE(sheet != nullptr);
	int64_t selectors = 0, compounds = 0, simples = 0;
	for (const CssRule &r : sheet->rules) {
		node_size_count_selectors(r.selectors, selectors, compounds, simples);
	}
	// Now: the Selector (24) in its list, a block for its compounds (16 + 24 each) and a block for each compound's simple selectors (16 + 48 each).
	// Flat: the Selector (24) and one block (16 + 48 for each simple selector).
	const int64_t now = selectors * 24 + selectors * 16 + compounds * 24 + compounds * 16 + simples * 48;
	const int64_t flat = selectors * 24 + selectors * 16 + simples * 48;
	print_line(vformat("NODESIZE built-in sheet: %d selectors, %d compounds, %d simple selectors: about %d bytes in %d blocks now, %d bytes in %d blocks flat", selectors, compounds, simples, now, selectors + compounds, flat, selectors));
	CHECK(selectors > 100);
	StyleEngine::release_shared_sheets();
}

} // namespace TestHtmlUINodeSize
