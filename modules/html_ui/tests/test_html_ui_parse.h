/**************************************************************************/
/*  test_html_ui_parse.h                                                  */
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

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/dom/html_parser.h"

// The parse package: Dom, the HTML parser (lexbor), the CSS tokenizer and parser, selectors.

namespace TestHtmlUIParse {

using namespace HtmlUI;

// ---- Helpers ----

static String sub(const String &p_source, const SourceSpan &p_span) {
	if (!p_span.is_valid()) {
		return "<invalid>";
	}
	return p_source.substr(p_span.begin, p_span.end - p_span.begin);
}

static void parse_doc(Dom &r_dom, const String &p_source, Vector<String> *r_errors = nullptr) {
	CHECK(html_parse_document(p_source, r_dom, r_errors) == OK);
}

static NodeId find_tag(const Dom &p_dom, const char *p_tag, int p_nth = 0) {
	int seen = 0;
	for (NodeId n = 0; n != INVALID_NODE; n = p_dom.next_in_tree_order(n, 0)) {
		if (p_dom.get(n).type == NODE_ELEMENT && p_dom.get(n).tag == p_tag) {
			if (seen++ == p_nth) {
				return n;
			}
		}
	}
	return INVALID_NODE;
}

static NodeId find_text(const Dom &p_dom, const String &p_text) {
	for (NodeId n = 0; n != INVALID_NODE; n = p_dom.next_in_tree_order(n, 0)) {
		if (p_dom.get(n).type == NODE_TEXT && p_dom.get(n).text == p_text) {
			return n;
		}
	}
	return INVALID_NODE;
}

static const Attribute *find_attribute(const Dom &p_dom, NodeId p_node, const char *p_name) {
	for (const Attribute &a : p_dom.get(p_node).attributes) {
		if (a.name == p_name) {
			return &a;
		}
	}
	return nullptr;
}

static SourceSpan attribute_span(const Dom &p_dom, NodeId p_node, const char *p_name) {
	for (uint32_t i = 0; i < p_dom.get(p_node).attributes.size(); i++) {
		if (p_dom.get(p_node).attributes[i].name == p_name) {
			return p_dom.get_attribute_span(p_node, i);
		}
	}
	return SourceSpan();
}

static SourceSpan attribute_value_span(const Dom &p_dom, NodeId p_node, const char *p_name) {
	for (uint32_t i = 0; i < p_dom.get(p_node).attributes.size(); i++) {
		if (p_dom.get(p_node).attributes[i].name == p_name) {
			return p_dom.get_attribute_value_span(p_node, i);
		}
	}
	return SourceSpan();
}

static String body_html(const String &p_source) {
	Dom dom;
	parse_doc(dom, p_source);
	return dom.serialize_children(dom.get_body());
}

static String number_string(double p_value) {
	return p_value == (double)(int64_t)p_value ? itos((int64_t)p_value) : rtos(p_value);
}

static String token_summary(const String &p_css) {
	CssTokenList tokens;
	css_tokenize(p_css, tokens);
	String out;
	for (const CssToken &t : tokens) {
		switch (t.type) {
			case CSS_TOKEN_IDENT:
				out += "ident(" + t.value + ") ";
				break;
			case CSS_TOKEN_FUNCTION:
				out += "func(" + t.value + ") ";
				break;
			case CSS_TOKEN_AT_KEYWORD:
				out += "at(" + t.value + ") ";
				break;
			case CSS_TOKEN_HASH:
				out += String(t.hash_is_id ? "id(" : "hash(") + t.value + ") ";
				break;
			case CSS_TOKEN_STRING:
				out += "str(" + t.value + ") ";
				break;
			case CSS_TOKEN_BAD_STRING:
				out += "badstr ";
				break;
			case CSS_TOKEN_URL:
				out += "url(" + t.value + ") ";
				break;
			case CSS_TOKEN_BAD_URL:
				out += "badurl ";
				break;
			case CSS_TOKEN_DELIM:
				out += "delim(" + t.value + ") ";
				break;
			case CSS_TOKEN_NUMBER:
				out += String(t.number_is_integer ? "int(" : "num(") + number_string(t.number) + ") ";
				break;
			case CSS_TOKEN_PERCENTAGE:
				out += "pct(" + number_string(t.number) + ") ";
				break;
			case CSS_TOKEN_DIMENSION:
				out += "dim(" + number_string(t.number) + "," + t.value + ") ";
				break;
			case CSS_TOKEN_WHITESPACE:
				out += "ws ";
				break;
			case CSS_TOKEN_CDO:
				out += "cdo ";
				break;
			case CSS_TOKEN_CDC:
				out += "cdc ";
				break;
			case CSS_TOKEN_COLON:
				out += ": ";
				break;
			case CSS_TOKEN_SEMICOLON:
				out += "; ";
				break;
			case CSS_TOKEN_COMMA:
				out += ", ";
				break;
			case CSS_TOKEN_OPEN_SQUARE:
				out += "[ ";
				break;
			case CSS_TOKEN_CLOSE_SQUARE:
				out += "] ";
				break;
			case CSS_TOKEN_OPEN_PAREN:
				out += "( ";
				break;
			case CSS_TOKEN_CLOSE_PAREN:
				out += ") ";
				break;
			case CSS_TOKEN_OPEN_CURLY:
				out += "{ ";
				break;
			case CSS_TOKEN_CLOSE_CURLY:
				out += "} ";
				break;
			case CSS_TOKEN_EOF:
				out += "eof";
				break;
		}
	}
	return out;
}

// Text contents of every element the selector matches, in tree order, comma separated.
static String query(const Dom &p_dom, const String &p_selector, NodeId p_scope = INVALID_NODE) {
	SelectorList list;
	if (!css_parse_selector_list(p_selector, list)) {
		return "<invalid>";
	}
	String out;
	for (NodeId n = 0; n != INVALID_NODE; n = p_dom.next_in_tree_order(n, 0)) {
		if (p_dom.get(n).type == NODE_ELEMENT && css_selector_list_matches(list, p_dom, n, p_scope)) {
			if (!out.is_empty()) {
				out += ",";
			}
			out += p_dom.get_text_content(n);
		}
	}
	return out;
}

static uint32_t specificity_of(const String &p_selector) {
	SelectorList list;
	if (!css_parse_selector_list(p_selector, list) || list.selectors.size() != 1) {
		return UINT32_MAX;
	}
	return list.selectors[0].specificity;
}

static constexpr uint32_t spec(uint32_t a, uint32_t b, uint32_t c) {
	return (a << 20) | (b << 10) | c;
}

// ---- Dom ----

TEST_CASE("[HtmlUI][Parse] Dom: building and mutating a tree") {
	Dom dom;
	CHECK(dom.is_alive(0));
	CHECK(dom.get(0).type == NODE_DOCUMENT);

	const NodeId html = dom.create_element("HTML");
	CHECK(dom.get(html).tag == "html"); // createElement lower-cases.
	const NodeId body = dom.create_element("body");
	const NodeId a = dom.create_element("div");
	const NodeId b = dom.create_element("p");
	const NodeId c = dom.create_text("tail");
	dom.append_child(0, html);
	dom.append_child(html, body);
	dom.append_child(body, a);
	dom.append_child(body, c);
	dom.insert_before(body, b, c);

	CHECK(dom.get_document_element() == html);
	CHECK(dom.get_body() == body);
	CHECK(dom.get_head() == INVALID_NODE);
	CHECK(dom.get(body).first_child == a);
	CHECK(dom.get(a).next_sibling == b);
	CHECK(dom.get(b).next_sibling == c);
	CHECK(dom.get(c).prev_sibling == b);
	CHECK(dom.get(body).last_child == c);
	CHECK(dom.get(b).parent == body);

	// Moving a node: append of an attached node detaches it first.
	dom.append_child(body, a);
	CHECK(dom.get(body).first_child == b);
	CHECK(dom.get(body).last_child == a);
	CHECK(dom.get(a).prev_sibling == c);

	// insert_before(x, x) keeps x where it is.
	dom.insert_before(body, c, c);
	CHECK(dom.get(b).next_sibling == c);
	CHECK(dom.get(c).next_sibling == a);

	// Tree order.
	String order;
	for (NodeId n = html; n != INVALID_NODE; n = dom.next_in_tree_order(n, html)) {
		order += dom.get(n).type == NODE_TEXT ? dom.get(n).text : String(dom.get(n).tag);
		order += " ";
	}
	CHECK(order == "html body p tail div ");
	CHECK(dom.next_skipping_children(body, html) == INVALID_NODE);
	CHECK(dom.next_skipping_children(b, body) == c);
	CHECK(dom.is_inclusive_ancestor(html, a));
	CHECK(dom.is_inclusive_ancestor(a, a));
	CHECK_FALSE(dom.is_inclusive_ancestor(a, html));

	// Detaching keeps the subtree alive.
	dom.remove_child(b);
	CHECK(dom.get(b).parent == INVALID_NODE);
	CHECK(dom.is_alive(b));
	CHECK(dom.get(body).first_child == c);
}

TEST_CASE("[HtmlUI][Parse] Dom: cycles and invalid inserts are refused") {
	Dom dom;
	const NodeId outer = dom.create_element("div");
	const NodeId inner = dom.create_element("span");
	const NodeId text = dom.create_text("x");
	dom.append_child(0, outer);
	dom.append_child(outer, inner);
	dom.append_child(outer, text);

	ERR_PRINT_OFF;
	dom.append_child(inner, outer); // Would create a cycle.
	dom.append_child(outer, outer);
	dom.append_child(text, inner); // Text takes no children.
	dom.append_child(outer, 0); // The document is not a child.
	ERR_PRINT_ON;
	CHECK(dom.get(outer).parent == 0);
	CHECK(dom.get(inner).first_child == INVALID_NODE);
	CHECK(dom.get(text).first_child == INVALID_NODE);
}

TEST_CASE("[HtmlUI][Parse] Dom: destroy_subtree, generations and slot reuse") {
	Dom dom;
	const NodeId parent = dom.create_element("div");
	const NodeId child = dom.create_element("span");
	const NodeId grandchild = dom.create_text("t");
	dom.append_child(0, parent);
	dom.append_child(parent, child);
	dom.append_child(child, grandchild);
	const uint32_t child_generation = dom.get(child).generation;

	dom.destroy_subtree(child);
	CHECK(dom.get(parent).first_child == INVALID_NODE);
	CHECK_FALSE(dom.is_alive(child));
	CHECK_FALSE(dom.is_alive(grandchild));
	CHECK_FALSE(dom.is_alive(child, child_generation));

	// A new node takes a freed slot, with a different generation, so the old handle stays dead.
	const NodeId fresh = dom.create_element("b");
	CHECK((fresh == child || fresh == grandchild));
	CHECK_FALSE(dom.is_alive(child, child_generation));
	CHECK(dom.is_alive(fresh));
	CHECK(dom.get(fresh).first_child == INVALID_NODE);
	CHECK(dom.get(fresh).parent == INVALID_NODE);

	ERR_PRINT_OFF;
	dom.destroy_subtree(0); // The document cannot go.
	ERR_PRINT_ON;
	CHECK(dom.is_alive(0));

	// clear() kills every handle taken before it.
	const uint32_t parent_generation = dom.get(parent).generation;
	dom.clear();
	CHECK_FALSE(dom.is_alive(parent, parent_generation));
	CHECK(dom.is_alive(0));
	CHECK(dom.get(0).first_child == INVALID_NODE);
	const NodeId again = dom.create_element("div");
	CHECK_FALSE(dom.is_alive(again, parent_generation));
}

TEST_CASE("[HtmlUI][Parse] Dom: attributes keep the id and class caches") {
	Dom dom;
	const NodeId div = dom.create_element("div");
	dom.append_child(0, div);

	dom.set_attribute(div, "id", "main");
	dom.set_attribute(div, "CLASS", "  a  b\tc\n");
	CHECK(dom.get(div).id == "main");
	CHECK(dom.get(div).classes.size() == 3);
	CHECK(dom.has_class(div, "b"));
	CHECK_FALSE(dom.has_class(div, "d"));
	CHECK(dom.get_element_by_id("main") == div);
	CHECK(*dom.get_attribute(div, "Class") == "  a  b\tc\n"); // Names are case-insensitive.
	CHECK(dom.get_attribute(div, "title") == nullptr);

	dom.set_attribute(div, "class", "z");
	CHECK(dom.get(div).classes.size() == 1);
	CHECK(dom.has_class(div, "z"));
	CHECK_FALSE(dom.has_class(div, "a"));

	dom.set_attribute(div, "id", "other");
	CHECK(dom.get_element_by_id("main") == INVALID_NODE);
	CHECK(dom.get_element_by_id("other") == div);

	dom.remove_attribute(div, "id");
	CHECK(dom.get(div).id.is_empty());
	CHECK(dom.get_element_by_id("other") == INVALID_NODE);
	CHECK(dom.has_attribute(div, "class"));
	dom.remove_attribute(div, "class");
	CHECK(dom.get(div).classes.is_empty());
	CHECK(dom.get(div).attributes.is_empty());

	// Only attached elements are found by id, and the first in tree order wins.
	const NodeId first = dom.create_element("p");
	const NodeId second = dom.create_element("p");
	dom.set_attribute(first, "id", "dup");
	dom.set_attribute(second, "id", "dup");
	dom.append_child(0, second);
	CHECK(dom.get_element_by_id("dup") == second);
	dom.insert_before(0, first, second);
	CHECK(dom.get_element_by_id("dup") == first);
	dom.remove_child(first);
	CHECK(dom.get_element_by_id("dup") == second);
}

TEST_CASE("[HtmlUI][Parse] Dom: text content") {
	Dom dom;
	const NodeId div = dom.create_element("div");
	dom.append_child(0, div);
	const NodeId b = dom.create_element("b");
	dom.append_child(div, dom.create_text("one "));
	dom.append_child(div, b);
	dom.append_child(b, dom.create_text("two"));
	dom.append_child(div, dom.create_comment("hidden"));
	dom.append_child(div, dom.create_text(" three"));
	CHECK(dom.get_text_content(div) == "one two three");

	dom.set_text_content(div, "replaced");
	CHECK(dom.get_text_content(div) == "replaced");
	CHECK(dom.get(div).first_child == dom.get(div).last_child);
	CHECK_FALSE(dom.is_alive(b));

	dom.set_text_content(div, "");
	CHECK(dom.get(div).first_child == INVALID_NODE);

	const NodeId comment = dom.create_comment("c");
	CHECK(dom.get_text_content(comment) == "c");
	dom.set_text(comment, "d");
	CHECK(dom.get(comment).text == "d");
}

TEST_CASE("[HtmlUI][Parse] Dom: the dirty list holds every node with a dirty bit, once, and only what changed") {
	Dom dom;
	const NodeId html = dom.create_element("html");
	const NodeId body = dom.create_element("body");
	dom.append_child(0, html);
	dom.append_child(html, body);
	NodeId kids[40] = {};
	for (int i = 0; i < 40; i++) {
		kids[i] = dom.create_element("div");
		dom.append_child(body, kids[i]);
	}
	auto clean = [&]() {
		for (uint32_t i = 0; i < dom.size(); i++) {
			dom.get_mut(i).dirty = 0;
		}
		dom.compact_dirty_nodes();
	};
	auto check = [&](const char *p_what) {
		CHECK_MESSAGE(dom.dirty_list_complete(), p_what);
		const LocalVector<NodeId> &list = dom.get_dirty_nodes();
		HashSet<NodeId> seen;
		for (const NodeId id : list) {
			CHECK_MESSAGE(!seen.has(id), p_what, ": a node is listed twice");
			seen.insert(id);
		}
	};
	check("a new tree");
	clean();
	CHECK(dom.get_dirty_nodes().is_empty());

	// One change lists the node and its ancestors, not the page.
	dom.set_attribute(kids[7], "class", "x");
	check("a class");
	CHECK(dom.get_dirty_nodes().size() == 4); // the div, body, html and the document
	CHECK(dom.get_dirty_nodes().size() < dom.size() / 4);
	clean();
	dom.set_state(kids[3], STATE_HOVER, true);
	check("a state");
	CHECK(dom.get_dirty_nodes().size() <= 4);
	clean();

	// The stages that mark nodes on their own, and the ones that clear them.
	dom.add_dirty_bits(kids[9], DIRTY_SUBTREE_STYLE);
	check("add_dirty_bits");
	CHECK(dom.get(kids[9]).dirty == DIRTY_SUBTREE_STYLE);
	dom.get_mut(kids[9]).dirty = 0; // a stage clears its bits and leaves the node listed
	check("a cleared node stays listed");
	dom.add_dirty_bits(kids[9], DIRTY_PAINT);
	check("a cleared node marked again");
	CHECK(dom.get_dirty_nodes().size() == 1);
	dom.compact_dirty_nodes();
	CHECK(dom.get_dirty_nodes().size() == 1); // still dirty
	clean();
	CHECK(dom.get_dirty_nodes().is_empty());

	// Tree changes, a slot given back and taken again while the old entry is still listed.
	const NodeId extra = dom.create_element("span");
	dom.append_child(kids[1], extra);
	check("insert");
	dom.remove_child(extra);
	check("remove");
	dom.destroy_subtree(extra);
	check("destroy");
	const NodeId reused = dom.create_element("em"); // takes the freed slot
	CHECK(reused == extra);
	dom.append_child(kids[2], reused);
	check("a freed slot used again");
	dom.compact_dirty_nodes();
	check("compacted");
	dom.mark_all_dirty(DIRTY_PAINT);
	check("mark_all_dirty");
	CHECK(dom.get_dirty_nodes().size() >= 40);
	clean();
	dom.clear();
	check("a cleared document");
	CHECK(dom.get_dirty_nodes().size() == 1); // the document node
}

TEST_CASE("[HtmlUI][Parse] Dom: mutation marks dirty bits and bumps the version") {
	Dom dom;
	const NodeId html = dom.create_element("html");
	const NodeId body = dom.create_element("body");
	const NodeId div = dom.create_element("div");
	dom.append_child(0, html);
	dom.append_child(html, body);
	dom.append_child(body, div);

	// A consumer cleans everything.
	for (uint32_t i = 0; i < dom.size(); i++) {
		dom.get_mut(i).dirty = 0;
	}
	uint64_t version = dom.get_version();

	dom.set_attribute(div, "class", "x");
	CHECK(dom.get_version() > version);
	CHECK((dom.get(div).dirty & DIRTY_STYLE));
	// A class only changes selector matches: the style engine marks layout and paint dirty if a computed value changed.
	CHECK_FALSE((dom.get(div).dirty & DIRTY_LAYOUT));
	CHECK((dom.get(body).dirty & DIRTY_CHILD_STYLE));
	CHECK((dom.get(html).dirty & DIRTY_CHILD_STYLE));
	CHECK_FALSE((dom.get(html).dirty & DIRTY_LAYOUT));
	CHECK_FALSE((dom.get(body).dirty & DIRTY_STYLE));
	CHECK(dom.get_style_invalidations().size() == 1);

	// An attribute the box can read (an <img>'s width, a cell's colspan) marks layout dirty itself.
	dom.set_attribute(div, "colspan", "2");
	CHECK((dom.get(div).dirty & DIRTY_LAYOUT));
	CHECK((dom.get(div).dirty & DIRTY_LAYOUT_SELF));
	CHECK((dom.get(html).dirty & DIRTY_LAYOUT));
	CHECK_FALSE((dom.get(html).dirty & DIRTY_LAYOUT_SELF));

	for (uint32_t i = 0; i < dom.size(); i++) {
		dom.get_mut(i).dirty = 0;
	}
	version = dom.get_version();
	dom.set_attribute(div, "class", "x"); // No change, no work.
	CHECK(dom.get_version() == version);
	CHECK(dom.get(div).dirty == 0);

	dom.set_state(div, STATE_HOVER, true);
	CHECK((dom.get(div).dirty & DIRTY_STYLE));
	CHECK((dom.get(div).state & STATE_HOVER));
	for (uint32_t i = 0; i < dom.size(); i++) {
		dom.get_mut(i).dirty = 0;
	}
	dom.set_state(div, STATE_HOVER, true);
	CHECK(dom.get(div).dirty == 0);
	dom.set_state(div, STATE_HOVER, false);
	CHECK((dom.get(div).dirty & DIRTY_STYLE));

	for (uint32_t i = 0; i < dom.size(); i++) {
		dom.get_mut(i).dirty = 0;
	}
	const NodeId added = dom.create_element("span");
	dom.get_mut(added).dirty = 0;
	dom.append_child(body, added);
	CHECK((dom.get(added).dirty & DIRTY_STYLE));
	CHECK((dom.get(div).dirty & DIRTY_STYLE)); // :last-child changed.
	CHECK((dom.get(body).dirty & DIRTY_LAYOUT));

	dom.mark_all_dirty(DIRTY_PAINT);
	CHECK((dom.get(0).dirty & DIRTY_PAINT));
	CHECK((dom.get(added).dirty & DIRTY_PAINT));
	CHECK(dom.get(0).dirty_paint_self);
	CHECK(dom.get(added).dirty_paint_self);

	// dirty_paint_self marks only the node itself, not its ancestors (task 397).
	for (uint32_t i = 0; i < dom.size(); i++) {
		dom.get_mut(i).dirty = 0;
		dom.get_mut(i).dirty_paint_self = false;
	}
	dom.compact_dirty_nodes();
	dom.mark_dirty(div, DIRTY_PAINT);
	CHECK((dom.get(div).dirty & DIRTY_PAINT));
	CHECK(dom.get(div).dirty_paint_self);
	CHECK((dom.get(body).dirty & DIRTY_PAINT));
	CHECK_FALSE(dom.get(body).dirty_paint_self);
	CHECK((dom.get(html).dirty & DIRTY_PAINT));
	CHECK_FALSE(dom.get(html).dirty_paint_self);
	CHECK_FALSE(dom.get(0).dirty_paint_self);
	dom.get_mut(div).dirty &= ~DIRTY_PAINT;
	dom.compact_dirty_nodes();
	CHECK_FALSE(dom.get(div).dirty_paint_self);
}

// ---- Serialisation ----

TEST_CASE("[HtmlUI][Parse] Serialisation: escaping, void and raw text elements") {
	Dom dom;
	const NodeId div = dom.create_element("div");
	dom.append_child(0, div);
	dom.set_attribute(div, "title", String(U"a\"b&c<d>e f"));
	dom.append_child(div, dom.create_text(String(U"1 < 2 & 3 > 2   \"q\"")));
	const NodeId br = dom.create_element("br");
	dom.append_child(div, br);
	dom.append_child(br, dom.create_text("ignored")); // A void element has no content.
	const NodeId img = dom.create_element("img");
	dom.set_attribute(img, "src", "a.png");
	dom.append_child(div, img);
	dom.append_child(div, dom.create_comment(" note "));
	const NodeId empty = dom.create_element("span");
	dom.append_child(div, empty);

	CHECK(dom.serialize(div) == "<div title=\"a&quot;b&amp;c&lt;d&gt;e&nbsp;f\">1 &lt; 2 &amp; 3 &gt; 2 &nbsp; \"q\"<br><img src=\"a.png\"><!-- note --><span></span></div>");
	CHECK(dom.serialize_children(div) == "1 &lt; 2 &amp; 3 &gt; 2 &nbsp; \"q\"<br><img src=\"a.png\"><!-- note --><span></span>");
	CHECK(dom.serialize(br) == "<br>");

	const NodeId script = dom.create_element("script");
	dom.append_child(div, script);
	dom.append_child(script, dom.create_text("if (a < b && c) {}"));
	CHECK(dom.serialize(script) == "<script>if (a < b && c) {}</script>");
	const NodeId style = dom.create_element("style");
	dom.append_child(div, style);
	dom.append_child(style, dom.create_text("a > b {}"));
	CHECK(dom.serialize(style) == "<style>a > b {}</style>");
	const NodeId text = dom.create_text("a<b");
	CHECK(dom.serialize(text) == "a&lt;b");

	// All the void elements of the standard.
	const char *void_tags[] = { "area", "base", "basefont", "bgsound", "br", "col", "embed", "frame", "hr", "img", "input", "keygen", "link", "meta", "param", "source", "track", "wbr" };
	for (const char *tag : void_tags) {
		const NodeId v = dom.create_element(tag);
		CHECK(dom.serialize(v) == String("<") + tag + ">");
	}
	CHECK(dom.serialize(dom.create_element("textarea")) == "<textarea></textarea>");
}

TEST_CASE("[HtmlUI][Parse] Serialisation: documents, deep trees and round trips") {
	Dom dom;
	parse_doc(dom, "<!DOCTYPE html><title>T</title><p class=a>Hi <b>there</b></p><!-- c -->");
	CHECK(dom.serialize(0) == "<html><head><title>T</title></head><body><p class=\"a\">Hi <b>there</b></p><!-- c --></body></html>");
	CHECK(dom.serialize(dom.get_document_element()) == dom.serialize(0));

	// Parse what was serialised: stable.
	Dom again;
	parse_doc(again, dom.serialize(0));
	CHECK(again.serialize(0) == dom.serialize(0));

	// A nest much deeper than the native stack would take recursively.
	Dom deep;
	NodeId parent = 0;
	for (int i = 0; i < 8000; i++) {
		const NodeId e = deep.create_element("div");
		deep.append_child(parent, e);
		parent = e;
	}
	const String s = deep.serialize(0);
	CHECK(s.length() == 8000 * String("<div></div>").length());
}

// ---- HTML parsing ----

TEST_CASE("[HtmlUI][Parse] HTML: implied html, head and body") {
	Dom dom;
	parse_doc(dom, "hello");
	CHECK(dom.serialize(0) == "<html><head></head><body>hello</body></html>");
	CHECK(dom.get_head() != INVALID_NODE);
	CHECK(dom.get_body() != INVALID_NODE);
	CHECK(dom.get(dom.get_document_element()).tag == "html");

	parse_doc(dom, "<title>x</title><p>y");
	CHECK(dom.serialize(0) == "<html><head><title>x</title></head><body><p>y</p></body></html>");

	parse_doc(dom, "");
	CHECK(dom.serialize(0) == "<html><head></head><body></body></html>");

	// Re-parsing into the same Dom replaces everything.
	parse_doc(dom, "<div>a</div>");
	CHECK(dom.serialize(dom.get_body()) == "<body><div>a</div></body>");
}

TEST_CASE("[HtmlUI][Parse] HTML: tree construction matches the standard") {
	// Paragraphs close each other.
	CHECK(body_html("<p>a<p>b") == "<p>a</p><p>b</p>");
	// The adoption agency for misnested formatting.
	CHECK(body_html("<p>1<b>2<i>3</b>4</i>5</p>") == "<p>1<b>2<i>3</i></b><i>4</i>5</p>");
	// Foster parenting: text in a table lands before it; rows get a tbody.
	CHECK(body_html("<table>foo<tr><td>x</td></tr></table>") == "foo<table><tbody><tr><td>x</td></tr></tbody></table>");
	// List items and definition lists close implicitly.
	CHECK(body_html("<ul><li>a<li>b</ul>") == "<ul><li>a</li><li>b</li></ul>");
	CHECK(body_html("<dl><dt>a<dd>b<dt>c</dl>") == "<dl><dt>a</dt><dd>b</dd><dt>c</dt></dl>");
	// An end tag with no start tag is ignored; </p> makes an empty paragraph.
	CHECK(body_html("a</span>b") == "ab");
	CHECK(body_html("a</p>b") == "a<p></p>b");
	// Raw text elements keep their content.
	CHECK(body_html("x<script>if (a<b) {}</script><style>a>b{}</style>") == "x<script>if (a<b) {}</script><style>a>b{}</style>");
	// Character references in text and attributes.
	CHECK(body_html("<p title=\"a&amp;b&quot;\">x&lt;y&nbsp;&#65;&copy;</p>") == String("<p title=\"a&amp;b&quot;\">x&lt;y&nbsp;A") + String(U"©") + "</p>");
	// Void elements and self-closing syntax on non-void ones.
	CHECK(body_html("<br/><img src=a><div/>x") == "<br><img src=\"a\"><div>x</div>");
	// Nested forms are not allowed to nest.
	CHECK(body_html("<form><form></form>") == "<form></form>");
	// Select, options.
	CHECK(body_html("<select><option>a<option>b</select>") == "<select><option>a</option><option>b</option></select>");
}

TEST_CASE("[HtmlUI][Parse] HTML: custom elements, colon attributes, godot-slot and name case") {
	Dom dom;
	parse_doc(dom, "<Inventory-Slot ITEM=1 on:click='_pick' data-Foo=x><godot-slot name=\"icon\"></godot-slot></Inventory-Slot><my-el/>");
	const NodeId slot = find_tag(dom, "inventory-slot");
	REQUIRE(slot != INVALID_NODE);
	CHECK(dom.get(slot).attributes.size() == 3);
	CHECK(dom.has_attribute(slot, "item"));
	CHECK(*dom.get_attribute(slot, "on:click") == "_pick");
	CHECK(dom.has_attribute(slot, "data-foo"));
	CHECK(dom.get(slot).attributes[1].name == "on:click");
	const NodeId godot_slot = find_tag(dom, "godot-slot");
	REQUIRE(godot_slot != INVALID_NODE);
	CHECK(dom.get(godot_slot).parent == slot);
	CHECK(*dom.get_attribute(godot_slot, "name") == "icon");
	// Unknown elements nest like any other: a self-closing custom element is an open one.
	CHECK(find_tag(dom, "my-el") != INVALID_NODE);

	// Duplicate attributes: the first wins.
	parse_doc(dom, "<div a=1 a=2 B=3 b=4>");
	const NodeId div = find_tag(dom, "div");
	CHECK(dom.get(div).attributes.size() == 2);
	CHECK(*dom.get_attribute(div, "a") == "1");
	CHECK(*dom.get_attribute(div, "b") == "3");

	// id and class caches are filled by the parser.
	parse_doc(dom, "<p id=x class='a  b c'>");
	const NodeId p = find_tag(dom, "p");
	CHECK(dom.get(p).id == "x");
	CHECK(dom.get(p).classes.size() == 3);
	CHECK(dom.get_element_by_id("x") == p);
}

TEST_CASE("[HtmlUI][Parse] HTML: template contents become children") {
	Dom dom;
	parse_doc(dom, "<template id=t><p>x</p><b>y</b></template><div></div>");
	const NodeId t = find_tag(dom, "template");
	REQUIRE(t != INVALID_NODE);
	CHECK(dom.serialize_children(t) == "<p>x</p><b>y</b>");
}

TEST_CASE("[HtmlUI][Parse] HTML: parse errors are reported with line and column") {
	Dom dom;
	Vector<String> errors;
	parse_doc(dom, "<p>ok</p>\n<p a=1 a=2>x &bogus;", &errors);
	CHECK(errors.size() > 0);
	bool found_line_two = false;
	for (const String &e : errors) {
		CHECK(e.split(":").size() >= 3);
		if (e.begins_with("2:")) {
			found_line_two = true;
		}
	}
	CHECK(found_line_two);
	parse_doc(dom, "<!DOCTYPE html><html><head><title>t</title></head><body><p>fine</p></body></html>", &errors);
	CHECK(errors.is_empty());
}

// ---- Source spans ----

TEST_CASE("[HtmlUI][Parse] Spans: elements, start tags and attributes") {
	const String src = "<div id=\"a\" class='b c' hidden data-x=y>Hello &amp; <b>bold</b><br>tail</div><!-- c -->";
	Dom dom;
	parse_doc(dom, src);

	const NodeId div = find_tag(dom, "div");
	CHECK(sub(src, dom.get_span(div)) == "<div id=\"a\" class='b c' hidden data-x=y>Hello &amp; <b>bold</b><br>tail</div>");
	CHECK(sub(src, dom.get_start_tag_span(div)) == "<div id=\"a\" class='b c' hidden data-x=y>");

	const Attribute *id = find_attribute(dom, div, "id");
	REQUIRE(id);
	CHECK(sub(src, attribute_span(dom, div, "id")) == "id=\"a\"");
	CHECK(sub(src, attribute_value_span(dom, div, "id")) == "a");
	const Attribute *cls = find_attribute(dom, div, "class");
	REQUIRE(cls);
	CHECK(sub(src, attribute_span(dom, div, "class")) == "class='b c'");
	CHECK(sub(src, attribute_value_span(dom, div, "class")) == "b c");
	const Attribute *hidden = find_attribute(dom, div, "hidden");
	REQUIRE(hidden);
	CHECK(sub(src, attribute_span(dom, div, "hidden")) == "hidden");
	CHECK_FALSE(attribute_value_span(dom, div, "hidden").is_valid());
	const Attribute *data = find_attribute(dom, div, "data-x");
	REQUIRE(data);
	CHECK(sub(src, attribute_span(dom, div, "data-x")) == "data-x=y");
	CHECK(sub(src, attribute_value_span(dom, div, "data-x")) == "y");

	CHECK(sub(src, dom.get_span(find_tag(dom, "b"))) == "<b>bold</b>");
	CHECK(sub(src, dom.get_start_tag_span(find_tag(dom, "b"))) == "<b>");
	CHECK(sub(src, dom.get_span(find_tag(dom, "br"))) == "<br>");
	CHECK(sub(src, dom.get_span(find_text(dom, "Hello & "))) == "Hello &amp; ");
	CHECK(sub(src, dom.get_span(find_text(dom, "bold"))) == "bold");
	CHECK(sub(src, dom.get_span(find_text(dom, "tail"))) == "tail");

	NodeId comment = INVALID_NODE;
	for (NodeId n = 0; n != INVALID_NODE; n = dom.next_in_tree_order(n, 0)) {
		if (dom.get(n).type == NODE_COMMENT) {
			comment = n;
		}
	}
	REQUIRE(comment != INVALID_NODE);
	CHECK(dom.get(comment).text == " c ");
	CHECK(sub(src, dom.get_span(comment)) == "<!-- c -->");
}

TEST_CASE("[HtmlUI][Parse] Spans: implied elements have none, implied ends reach the last content") {
	const String src = "<!DOCTYPE html><title>T</title><p>one<p class=x>two</body></html>";
	Dom dom;
	parse_doc(dom, src);

	CHECK_FALSE(dom.get_span(dom.get_head()).is_valid()); // Implied.
	CHECK_FALSE(dom.get_start_tag_span(dom.get_head()).is_valid());
	CHECK(sub(src, dom.get_span(find_tag(dom, "title"))) == "<title>T</title>");
	CHECK(sub(src, dom.get_span(find_tag(dom, "p", 0))) == "<p>one");
	CHECK(sub(src, dom.get_span(find_tag(dom, "p", 1))) == "<p class=x>two");
	CHECK(sub(src, dom.get_start_tag_span(find_tag(dom, "p", 1))) == "<p class=x>");
	CHECK(sub(src, dom.get_span(find_text(dom, "two"))) == "two");

	// An explicit body and html cover their end tags, even though those pop nothing.
	const String src2 = "<html><body><p>x</p></body></html>";
	parse_doc(dom, src2);
	CHECK(sub(src2, dom.get_span(dom.get_body())) == "<body><p>x</p></body>");
	CHECK(sub(src2, dom.get_span(dom.get_document_element())) == src2);

	// Elements the parser made out of thin air (tbody) have no span; their content does.
	const String src3 = "<table><tr><td>x</td></tr></table>";
	parse_doc(dom, src3);
	CHECK_FALSE(dom.get_span(find_tag(dom, "tbody")).is_valid());
	CHECK(sub(src3, dom.get_span(find_tag(dom, "table"))) == src3);
	CHECK(sub(src3, dom.get_span(find_tag(dom, "tr"))) == "<tr><td>x</td></tr>");
}

TEST_CASE("[HtmlUI][Parse] Spans: count code points, not bytes") {
	const String src = String::utf8("<p>\xC3\xA9\xE6\x97\xA5\xE6\x9C\xAC</p><i title=\"\xF0\x9F\x98\x80\">\xF0\x9F\x98\x80x</i><b>y</b>");
	Dom dom;
	parse_doc(dom, src);
	CHECK(sub(src, dom.get_span(find_tag(dom, "p"))) == String::utf8("<p>\xC3\xA9\xE6\x97\xA5\xE6\x9C\xAC</p>"));
	CHECK(sub(src, dom.get_span(find_tag(dom, "b"))) == "<b>y</b>");
	const NodeId i = find_tag(dom, "i");
	CHECK(sub(src, dom.get_start_tag_span(i)) == String::utf8("<i title=\"\xF0\x9F\x98\x80\">"));
	const Attribute *title = find_attribute(dom, i, "title");
	REQUIRE(title);
	CHECK(sub(src, attribute_value_span(dom, i, "title")) == String::utf8("\xF0\x9F\x98\x80"));
	CHECK(sub(src, dom.get_span(find_text(dom, String::utf8("\xF0\x9F\x98\x80x")))) == String::utf8("\xF0\x9F\x98\x80x"));
}

TEST_CASE("[HtmlUI][Parse] Spans: tag scanning copes with awkward attributes") {
	const String src = "<a title=\"x > y\" data-q='1\">2' href=/p/q?r=1 onclick = \"f()\"  >link</a><input value=\"\" disabled/>";
	Dom dom;
	parse_doc(dom, src);
	const NodeId a = find_tag(dom, "a");
	CHECK(sub(src, dom.get_start_tag_span(a)) == "<a title=\"x > y\" data-q='1\">2' href=/p/q?r=1 onclick = \"f()\"  >");
	CHECK(sub(src, dom.get_span(a)) == "<a title=\"x > y\" data-q='1\">2' href=/p/q?r=1 onclick = \"f()\"  >link</a>");
	CHECK(sub(src, attribute_value_span(dom, a, "title")) == "x > y");
	CHECK(sub(src, attribute_value_span(dom, a, "data-q")) == "1\">2");
	CHECK(sub(src, attribute_span(dom, a, "href")) == "href=/p/q?r=1");

	const NodeId input = find_tag(dom, "input");
	CHECK(sub(src, dom.get_span(input)) == "<input value=\"\" disabled/>");
	const Attribute *value = find_attribute(dom, input, "value");
	REQUIRE(value);
	CHECK(attribute_span(dom, input, "value").is_valid());
	CHECK(sub(src, attribute_span(dom, input, "value")) == "value=\"\"");
	CHECK(sub(src, attribute_value_span(dom, input, "value")) == "");
}

TEST_CASE("[HtmlUI][Parse] Fragments: inner_html parsing in a context") {
	Dom dom;
	parse_doc(dom, "<ul id=l><li>old</li></ul><table id=t></table><select id=s></select>");
	const NodeId ul = find_tag(dom, "ul");

	const String src = "<li class=a>one</li><li>two <b>x</b></li>tail";
	Vector<NodeId> nodes;
	CHECK(html_parse_fragment(src, dom, ul, nodes) == OK);
	REQUIRE(nodes.size() == 3);
	for (NodeId n : nodes) {
		CHECK(dom.get(n).parent == INVALID_NODE);
	}
	CHECK(dom.serialize(nodes[0]) == "<li class=\"a\">one</li>");
	CHECK(dom.serialize(nodes[1]) == "<li>two <b>x</b></li>");
	CHECK(dom.get(nodes[2]).type == NODE_TEXT);
	CHECK(sub(src, dom.get_span(nodes[0])) == "<li class=a>one</li>");
	CHECK(sub(src, dom.get_span(nodes[1])) == "<li>two <b>x</b></li>");
	CHECK(sub(src, dom.get_span(nodes[2])) == "tail");
	CHECK(sub(src, attribute_value_span(dom, nodes[0], "class")) == "a");

	// The context element decides the rules: rows in a table get a tbody, options stay options.
	nodes.clear();
	CHECK(html_parse_fragment("<tr><td>x</td></tr>", dom, find_tag(dom, "table"), nodes) == OK);
	REQUIRE(nodes.size() == 1);
	CHECK(dom.serialize(nodes[0]) == "<tbody><tr><td>x</td></tr></tbody>");
	nodes.clear();
	CHECK(html_parse_fragment("<option>a<option>b", dom, find_tag(dom, "select"), nodes) == OK);
	REQUIRE(nodes.size() == 2);
	CHECK(dom.serialize(nodes[1]) == "<option>b</option>");
	// A custom element context parses like a div, a <td> is dropped there.
	const NodeId custom = dom.create_element("x-card");
	nodes.clear();
	CHECK(html_parse_fragment("<p>a<p>b", dom, custom, nodes) == OK);
	CHECK(nodes.size() == 2);
	// Text only, and nothing at all.
	nodes.clear();
	CHECK(html_parse_fragment("just text", dom, ul, nodes) == OK);
	REQUIRE(nodes.size() == 1);
	CHECK(dom.get(nodes[0]).text == "just text");
	nodes.clear();
	CHECK(html_parse_fragment("", dom, ul, nodes) == OK);
	CHECK(nodes.is_empty());

	// The existing tree is untouched.
	CHECK(dom.serialize(ul) == "<ul id=\"l\"><li>old</li></ul>");
}

// ---- CSS tokenizer ----

TEST_CASE("[HtmlUI][Parse] CSS tokenizer: tokens") {
	CHECK(token_summary("foo") == "ident(foo) eof");
	CHECK(token_summary("a-b_c --x -a") == "ident(a-b_c) ws ident(--x) ws ident(-a) eof");
	CHECK(token_summary("foo( url(ab) url( \"x\" ) url('y')") == "func(foo) ws url(ab) ws func(url) ws str(x) ws ) ws func(url) str(y) ) eof");
	CHECK(token_summary("@media #id #1a #-b") == "at(media) ws id(id) ws hash(1a) ws id(-b) eof");
	CHECK(token_summary("# . @ + - < !") == "delim(#) ws delim(.) ws delim(@) ws delim(+) ws delim(-) ws delim(<) ws delim(!) eof");
	CHECK(token_summary(": ; , [ ] ( ) { }") == ": ws ; ws , ws [ ws ] ws ( ws ) ws { ws } eof");
	CHECK(token_summary("<!-- -->") == "cdo ws cdc eof");
	// Escapes.
	const String replacement = String::utf8("\xEF\xBF\xBD");
	CHECK(token_summary("\\31 23 a\\:b \\0041 B \\110000") == "ident(123) ws ident(a:b) ws ident(AB) ws ident(" + replacement + ") eof");
	CHECK(token_summary("\\") == "ident(" + replacement + ") eof"); // A backslash at the end is a valid escape for U+FFFD.
	CHECK(token_summary("a\\\nb") == "ident(a) delim(\\) ws ident(b) eof");
}

TEST_CASE("[HtmlUI][Parse] CSS tokenizer: numbers") {
	CHECK(token_summary("1 +1 -1 1.5 .5 -.5 +.5e1 1e3 1E-2 1e+2") == "int(1) ws int(1) ws int(-1) ws num(1.5) ws num(0.5) ws num(-0.5) ws num(5) ws num(1000) ws num(0.01) ws num(100) eof");
	// e is only an exponent with digits after it.
	CHECK(token_summary("1e 2em 3e3x") == "dim(1,e) ws dim(2,em) ws dim(3000,x) eof");
	CHECK(token_summary("10px 5PX 50% 1.5E2% 2n+1") == "dim(10,px) ws dim(5,px) ws pct(50) ws pct(150) ws dim(2,n) int(1) eof");
	CHECK(token_summary("1.") == "int(1) delim(.) eof");
	CHECK(token_summary("-5-3") == "int(-5) int(-3) eof");

	CssTokenList tokens;
	css_tokenize("+5", tokens);
	CHECK(tokens[0].value == "+5"); // The written form is kept (An+B needs the sign).
	CHECK(tokens[0].number_is_integer);
}

TEST_CASE("[HtmlUI][Parse] CSS tokenizer: strings, urls and comments") {
	CHECK(token_summary("\"a'b\" 'c\"d' \"e\\\"f\" \"g\\\nh\" \"\\41 i\"") == "str(a'b) ws str(c\"d) ws str(e\"f) ws str(gh) ws str(Ai) eof");
	CHECK(token_summary("\"bad\nnext") == "badstr ws ident(next) eof");
	CHECK(token_summary("\"unterminated") == "str(unterminated) eof");
	CHECK(token_summary("url(a.png) url( b.png ) url(c\\29 .png)") == "url(a.png) ws url(b.png) ws url(c).png) eof");
	CHECK(token_summary("url(a b) url(a\"b) url(a(b) after") == "badurl ws badurl ws badurl ws ident(after) eof");
	CHECK(token_summary("a/* x */b/**/c/* open") == "ident(a) ident(b) ident(c) eof");
	CHECK(token_summary("/* a */ x") == "ws ident(x) eof");

	// Spans cover the written text, comments and all.
	CssTokenList tokens;
	const String src = "a /* c */ #b 12px";
	css_tokenize(src, tokens);
	REQUIRE(tokens.size() == 7);
	CHECK(sub(src, tokens[0].span) == "a");
	CHECK(sub(src, tokens[1].span) == " ");
	CHECK(sub(src, tokens[2].span) == " ");
	CHECK(sub(src, tokens[3].span) == "#b");
	CHECK(sub(src, tokens[5].span) == "12px");
	CHECK(tokens[6].type == CSS_TOKEN_EOF);
}

// ---- CSS stylesheets ----

TEST_CASE("[HtmlUI][Parse] CSS: rules, declarations and exact spans") {
	const String src = "a, b > c { color: red; margin: 0 !important }\n/* gap */\n.x{y:z}";
	CssStyleSheetData sheet;
	css_parse_stylesheet(src, sheet);
	CHECK(sheet.errors.is_empty());
	REQUIRE(sheet.top_level.size() == 2);

	const CssRule &r = sheet.rules[sheet.top_level[0]];
	CHECK(r.type == CSS_RULE_STYLE);
	CHECK(r.selectors.selectors.size() == 2);
	CHECK(sub(src, r.span) == "a, b > c { color: red; margin: 0 !important }");
	CHECK(sub(src, r.prelude_span) == "a, b > c");
	CHECK(sub(src, r.block_span) == "{ color: red; margin: 0 !important }");
	REQUIRE(r.declarations.size() == 2);
	CHECK(r.declarations[0].name == "color");
	CHECK(sub(src, r.declarations[0].span) == "color: red;");
	CHECK(sub(src, r.declarations[0].value_span) == "red");
	CHECK_FALSE(r.declarations[0].important);
	CHECK(r.declarations[0].value.size() == 1);
	CHECK(r.declarations[0].value[0].type == CSS_TOKEN_IDENT);
	CHECK(r.declarations[1].name == "margin");
	CHECK(r.declarations[1].important);
	CHECK(sub(src, r.declarations[1].span) == "margin: 0 !important");
	CHECK(sub(src, r.declarations[1].value_span) == "0");
	CHECK(r.declarations[1].value.size() == 1);

	const CssRule &r2 = sheet.rules[sheet.top_level[1]];
	CHECK(sub(src, r2.span) == ".x{y:z}");
	CHECK(sub(src, r2.block_span) == "{y:z}");
	CHECK(sub(src, r2.declarations[0].span) == "y:z");
}

TEST_CASE("[HtmlUI][Parse] CSS: declarations, values and error recovery") {
	const String src = "a { COLOR : Red ; --My-Var: { a: b } 1px; width:calc(1px + (2px*3)); background: url(a;b.png); bad; ; margin: ; -x-y: 1 ! important;\n  foo 1 }";
	CssStyleSheetData sheet;
	css_parse_stylesheet(src, sheet);
	REQUIRE(sheet.top_level.size() == 1);
	const CssRule &r = sheet.rules[sheet.top_level[0]];
	REQUIRE(r.declarations.size() == 5);
	CHECK(r.declarations[0].name == "color"); // Property names fold case.
	CHECK(sub(src, r.declarations[0].value_span) == "Red");
	CHECK(r.declarations[1].name == "--My-Var"); // Custom properties do not.
	CHECK(sub(src, r.declarations[1].value_span) == "{ a: b } 1px");
	CHECK(r.declarations[2].name == "width");
	CHECK(sub(src, r.declarations[2].value_span) == "calc(1px + (2px*3))");
	CHECK(r.declarations[3].name == "background");
	CHECK(r.declarations[3].value.size() == 1);
	CHECK(r.declarations[3].value[0].type == CSS_TOKEN_URL);
	CHECK(r.declarations[4].name == "-x-y");
	CHECK(r.declarations[4].important); // "! important" with whitespace is still important.
	CHECK(sub(src, r.declarations[4].value_span) == "1");
	// bad, "margin: ;" and "foo 1" were dropped, each with an error.
	CHECK(sheet.errors.size() == 3);
	CHECK(sheet.errors[0].begins_with("1:"));
	CHECK(sheet.errors[2].begins_with("2:"));

	// A custom property may be empty.
	CssStyleSheetData sheet2;
	css_parse_stylesheet("a { --x:; --y: ; }", sheet2);
	CHECK(sheet2.rules[sheet2.top_level[0]].declarations.size() == 2);
	CHECK(sheet2.rules[sheet2.top_level[0]].declarations[0].value.is_empty());
}

TEST_CASE("[HtmlUI][Parse] CSS: errors say where") {
	CssStyleSheetData sheet;
	css_parse_stylesheet("a { color: red }\n\nb {\n  top: 1px;\n  bogus\n}\n\n!!! { x: y }\nc { d: e", sheet);
	REQUIRE(sheet.errors.size() >= 3);
	CHECK(sheet.errors[0].begins_with("5:3: ")); // `bogus`
	bool selector_error = false, unclosed = false;
	for (const String &e : sheet.errors) {
		if (e.begins_with("8:1: ")) {
			selector_error = true;
		}
		if (e.begins_with("9:") && e.contains("}")) {
			unclosed = true;
		}
	}
	CHECK(selector_error);
	CHECK(unclosed);
	// The rules around the broken one survive, including the one cut short by the end of input.
	CHECK(sheet.top_level.size() == 3);
	CHECK(sheet.rules[sheet.top_level[2]].declarations.size() == 1);

	// An invalid selector drops the whole rule, and a rule with an error elsewhere is kept.
	CssStyleSheetData sheet2;
	css_parse_stylesheet("a, :bogus { x: y } b { x: y }", sheet2);
	REQUIRE(sheet2.top_level.size() == 1);
	CHECK(sheet2.rules[sheet2.top_level[0]].selectors.selectors.size() == 1);
}

TEST_CASE("[HtmlUI][Parse] CSS: conditional group rules") {
	const String src = "@media (min-width: 600px) and (orientation: landscape) { a { x: y } @media print { b { x: y } } }\n"
					   "@supports (display: grid) { c { x: y } }\n"
					   "@container sidebar (min-width: 400px) { d { x: y } }\n"
					   "@container (min-width: 400px) { e { x: y } }\n"
					   "@container not (width > 1px) { f { x: y } }\n";
	CssStyleSheetData sheet;
	css_parse_stylesheet(src, sheet);
	CHECK(sheet.errors.is_empty());
	REQUIRE(sheet.top_level.size() == 5);

	const CssRule &media = sheet.rules[sheet.top_level[0]];
	CHECK(media.type == CSS_RULE_MEDIA);
	CHECK(media.at().at_name == "media");
	CHECK(sub(src, media.prelude_span) == "(min-width: 600px) and (orientation: landscape)");
	CHECK(media.at().prelude.size() > 5);
	REQUIRE(media.at().child_rules.size() == 2);
	CHECK(sheet.rules[media.at().child_rules[0]].type == CSS_RULE_STYLE);
	CHECK(sub(src, sheet.rules[media.at().child_rules[0]].span) == "a { x: y }");
	const CssRule &inner = sheet.rules[media.at().child_rules[1]];
	CHECK(inner.type == CSS_RULE_MEDIA);
	CHECK(sheet.rules[inner.at().child_rules[0]].selectors.selectors.size() == 1);
	CHECK(sub(src, media.block_span).begins_with("{ a { x: y }"));
	CHECK(sub(src, media.span).ends_with("} }"));

	CHECK(sheet.rules[sheet.top_level[1]].type == CSS_RULE_SUPPORTS);
	CHECK(sheet.rules[sheet.top_level[1]].at().child_rules.size() == 1);
	CHECK(sheet.rules[sheet.top_level[2]].type == CSS_RULE_CONTAINER);
	CHECK(sheet.rules[sheet.top_level[2]].at().name == "sidebar");
	CHECK(sheet.rules[sheet.top_level[3]].at().name == "");
	CHECK(sheet.rules[sheet.top_level[4]].at().name == ""); // "not" is a keyword, not a name.
	CHECK(sheet.rules[sheet.top_level[4]].at().child_rules.size() == 1);
}

TEST_CASE("[HtmlUI][Parse] CSS: keyframes, font-face, import, property and unknown at-rules") {
	// @import must come before every other rule (as in Chrome), so the imports lead.
	const String src = "@import url(\"a.css\") screen;\n"
					   "@import 'b.css';\n"
					   "@import url(c.css);\n"
					   "@keyframes spin { from { transform: rotate(0) } 50%, 75% { opacity: .5 } to { transform: rotate(360deg) } bad { x: y } }\n"
					   "@font-face { font-family: Foo; src: url(foo.woff2) format(\"woff2\") }\n"
					   "@property --angle { syntax: '<angle>'; inherits: false; initial-value: 0deg }\n"
					   "@charset \"utf-8\";\n"
					   "@foo bar { baz { qux } }\n"
					   "@layer base { a { x: y } }\n"
					   "a { x: y }";
	CssStyleSheetData sheet;
	css_parse_stylesheet(src, sheet);
	REQUIRE(sheet.top_level.size() == 10);

	const CssRule &kf = sheet.rules[sheet.top_level[3]];
	CHECK(kf.type == CSS_RULE_KEYFRAMES);
	CHECK(kf.at().name == "spin");
	REQUIRE(kf.at().keyframes.size() == 3); // `bad` is not a keyframe selector.
	CHECK(kf.at().keyframes[0].offsets.size() == 1);
	CHECK(kf.at().keyframes[0].offsets[0] == 0.0f);
	CHECK(kf.at().keyframes[1].offsets.size() == 2);
	CHECK(kf.at().keyframes[1].offsets[0] == doctest::Approx(0.5f));
	CHECK(kf.at().keyframes[1].offsets[1] == doctest::Approx(0.75f));
	CHECK(kf.at().keyframes[2].offsets[0] == 1.0f);
	CHECK(kf.at().keyframes[1].declarations[0].name == "opacity");
	CHECK(sub(src, kf.at().keyframes[1].span) == "50%, 75% { opacity: .5 }");
	CHECK(sheet.errors.size() == 1);

	const CssRule &ff = sheet.rules[sheet.top_level[4]];
	CHECK(ff.type == CSS_RULE_FONT_FACE);
	CHECK(ff.declarations.size() == 2);
	CHECK(ff.declarations[0].name == "font-family");

	CHECK(sheet.rules[sheet.top_level[0]].type == CSS_RULE_IMPORT);
	CHECK(sheet.rules[sheet.top_level[0]].at().name == "a.css");
	CHECK(sub(src, sheet.rules[sheet.top_level[0]].span) == "@import url(\"a.css\") screen;");
	CHECK(sub(src, sheet.rules[sheet.top_level[0]].prelude_span) == "url(\"a.css\") screen");
	CHECK(sheet.rules[sheet.top_level[1]].at().name == "b.css");
	CHECK(sheet.rules[sheet.top_level[2]].at().name == "c.css");

	const CssRule &prop = sheet.rules[sheet.top_level[5]];
	CHECK(prop.type == CSS_RULE_PROPERTY);
	CHECK(prop.at().name == "--angle");
	CHECK(prop.declarations.size() == 3);
	CHECK(prop.declarations[1].name == "inherits");

	CHECK(sheet.rules[sheet.top_level[6]].type == CSS_RULE_UNKNOWN_AT);
	CHECK(sheet.rules[sheet.top_level[6]].at().at_name == "charset");
	CHECK(sub(src, sheet.rules[sheet.top_level[6]].span) == "@charset \"utf-8\";");
	CHECK(sheet.rules[sheet.top_level[7]].type == CSS_RULE_UNKNOWN_AT);
	CHECK(sheet.rules[sheet.top_level[7]].at().at_name == "foo");
	CHECK(sub(src, sheet.rules[sheet.top_level[7]].span) == "@foo bar { baz { qux } }");
	CHECK(sheet.rules[sheet.top_level[8]].type == CSS_RULE_LAYER);
	CHECK(sheet.rules[sheet.top_level[8]].at().child_rules.size() == 1);
	CHECK(sheet.rules[sheet.top_level[9]].type == CSS_RULE_STYLE);
}

TEST_CASE("[HtmlUI][Parse] CSS: nesting") {
	const String src = ".card { color: red; .title { x: 1 } &:hover { x: 2 } > p { x: 3 } & + & { x: 4 } @media (min-width: 1px) { color: blue; .deep { x: 5 } } border: 0 }";
	CssStyleSheetData sheet;
	css_parse_stylesheet(src, sheet);
	CHECK(sheet.errors.is_empty());
	REQUIRE(sheet.top_level.size() == 1);
	const CssRule &card = sheet.rules[sheet.top_level[0]];
	CHECK(card.declarations.size() == 2); // color and border.
	REQUIRE(card.nested_rules.size() == 5);

	CHECK(sub(src, sheet.rules[card.nested_rules[0]].span) == ".title { x: 1 }");
	CHECK(sub(src, sheet.rules[card.nested_rules[1]].span) == "&:hover { x: 2 }");
	CHECK(sub(src, sheet.rules[card.nested_rules[2]].span) == "> p { x: 3 }");
	const CssRule &media = sheet.rules[card.nested_rules[4]];
	CHECK(media.type == CSS_RULE_MEDIA);
	REQUIRE(media.at().child_rules.size() == 1);
	const CssRule &media_body = sheet.rules[media.at().child_rules[0]];
	CHECK(media_body.type == CSS_RULE_STYLE);
	CHECK(media_body.declarations.size() == 1);
	CHECK(media_body.declarations[0].name == "color");
	CHECK(media_body.nested_rules.size() == 1);

	// The nested selectors are resolved against the parent.
	Dom dom;
	parse_doc(dom, "<div class=card><span class=title>t</span><p>p</p><div class=card>c</div></div><span class=title>outside</span><p>q</p>");
	const NodeId title = find_tag(dom, "span", 0);
	const NodeId outside = find_tag(dom, "span", 1);
	const NodeId inner_p = find_tag(dom, "p", 0);
	const NodeId outer_p = find_tag(dom, "p", 1);
	const NodeId card_el = find_tag(dom, "div", 0);
	const NodeId card_inner = find_tag(dom, "div", 1);
	CHECK(css_selector_list_matches(sheet.rules[card.nested_rules[0]].selectors, dom, title));
	CHECK_FALSE(css_selector_list_matches(sheet.rules[card.nested_rules[0]].selectors, dom, outside));
	CHECK(css_selector_list_matches(sheet.rules[card.nested_rules[2]].selectors, dom, inner_p));
	CHECK_FALSE(css_selector_list_matches(sheet.rules[card.nested_rules[2]].selectors, dom, outer_p));
	dom.set_state(card_el, STATE_HOVER, true);
	CHECK(css_selector_list_matches(sheet.rules[card.nested_rules[1]].selectors, dom, card_el));
	CHECK_FALSE(css_selector_list_matches(sheet.rules[card.nested_rules[1]].selectors, dom, card_inner));
	CHECK(css_selector_list_matches(sheet.rules[card.nested_rules[3]].selectors, dom, card_inner) == false); // `& + &` needs a .card before it.
	// Specificity: `.title` under `.card` is .card .title.
	CHECK(sheet.rules[card.nested_rules[0]].selectors.selectors[0].specificity == spec(0, 2, 0));
	CHECK(sheet.rules[card.nested_rules[1]].selectors.selectors[0].specificity == spec(0, 2, 0));
	CHECK(sheet.rules[media_body.nested_rules[0]].selectors.selectors[0].specificity == spec(0, 2, 0));

	// Nesting under a list takes the most specific of it, and `&` outside any rule is :scope.
	CssStyleSheetData lists;
	css_parse_stylesheet("a, #b { .c { x: y } }", lists);
	REQUIRE(lists.top_level.size() == 1);
	const CssRule &list_rule = lists.rules[lists.top_level[0]];
	REQUIRE(list_rule.nested_rules.size() == 1);
	CHECK(lists.rules[list_rule.nested_rules[0]].selectors.selectors[0].specificity == spec(1, 1, 0));
	SelectorList scope;
	CHECK(css_parse_selector_list("& > p", scope));
	CHECK(scope.selectors[0].specificity == spec(0, 1, 1));
}

TEST_CASE("[HtmlUI][Parse] CSS: style attribute declaration lists") {
	Vector<CssDeclaration> decls;
	const String src = "color: red; Width : 10px !important;; bogus; height:5px";
	css_parse_declaration_list(src, decls);
	REQUIRE(decls.size() == 3);
	CHECK(decls[0].name == "color");
	CHECK(decls[1].name == "width");
	CHECK(decls[1].important);
	CHECK(decls[2].name == "height");
	CHECK(sub(src, decls[2].value_span) == "5px");
	CHECK(sub(src, decls[0].span) == "color: red;");
	css_parse_declaration_list("", decls);
	CHECK(decls.is_empty());
}

// ---- Selectors ----

TEST_CASE("[HtmlUI][Parse] Selectors: specificity table") {
	CHECK(specificity_of("*") == spec(0, 0, 0));
	CHECK(specificity_of("li") == spec(0, 0, 1));
	CHECK(specificity_of("ul li") == spec(0, 0, 2));
	CHECK(specificity_of("ul ol+li") == spec(0, 0, 3));
	CHECK(specificity_of("h1 + *[rel=up]") == spec(0, 1, 1));
	CHECK(specificity_of("ul ol li.red") == spec(0, 1, 3));
	CHECK(specificity_of("li.red.level") == spec(0, 2, 1));
	CHECK(specificity_of("#x34y") == spec(1, 0, 0));
	CHECK(specificity_of("#s12:not(p)") == spec(1, 0, 1));
	CHECK(specificity_of(":not(#a, .b)") == spec(1, 0, 0));
	CHECK(specificity_of(":is(#a, .b, p)") == spec(1, 0, 0));
	CHECK(specificity_of(":is(.b, p)") == spec(0, 1, 0));
	CHECK(specificity_of(":where(#a, .b)") == spec(0, 0, 0));
	CHECK(specificity_of("a:where(#a)") == spec(0, 0, 1));
	CHECK(specificity_of(":is()") == spec(0, 0, 0));
	CHECK(specificity_of(":nth-child(2n+1)") == spec(0, 1, 0));
	CHECK(specificity_of(":nth-child(2 of .a, #b)") == spec(1, 1, 0));
	CHECK(specificity_of(":nth-of-type(2)") == spec(0, 1, 0));
	CHECK(specificity_of("a::before") == spec(0, 0, 2));
	CHECK(specificity_of("a:before") == spec(0, 0, 2));
	CHECK(specificity_of(":hover") == spec(0, 1, 0));
	CHECK(specificity_of("a:hover:focus") == spec(0, 2, 1));
	CHECK(specificity_of("[x]") == spec(0, 1, 0));
	CHECK(specificity_of("div:first-child") == spec(0, 1, 1));
	CHECK(specificity_of(":root") == spec(0, 1, 0));
	CHECK(specificity_of("#a #b .c .d e f") == spec(2, 2, 2));
	CHECK(specificity_of("div:not(:is(.a, #b) > p)") == spec(1, 0, 2));

	// Each component saturates at 1023.
	String many;
	for (int i = 0; i < 1100; i++) {
		many += ".c";
	}
	CHECK(specificity_of(many) == spec(0, 1023, 0));
}

TEST_CASE("[HtmlUI][Parse] Selectors: parsing and rejecting") {
	SelectorList list;
	CHECK(css_parse_selector_list("a, b > c ~ d + e f", list));
	REQUIRE(list.selectors.size() == 2);
	const Selector &s = list.selectors[1];
	REQUIRE(s.compounds.size() == 5);
	CHECK(s.compounds[0].combinator == COMBINATOR_NONE);
	CHECK(s.compounds[1].combinator == COMBINATOR_CHILD);
	CHECK(s.compounds[2].combinator == COMBINATOR_SUBSEQUENT_SIBLING);
	CHECK(s.compounds[3].combinator == COMBINATOR_NEXT_SIBLING);
	CHECK(s.compounds[4].combinator == COMBINATOR_DESCENDANT);
	CHECK(css_parse_selector_list("A>B", list));
	CHECK(list.selectors[0].compounds[0].simple[0].name == "a"); // Type selectors fold case.
	CHECK(css_parse_selector_list(".Foo#Bar", list));
	CHECK(list.selectors[0].compounds[0].simple[0].name == "Foo"); // Classes and ids do not.
	CHECK(css_parse_selector_list("a::before", list));
	CHECK(list.selectors[0].pseudo_element == PSEUDO_ELEMENT_BEFORE);
	CHECK(css_parse_selector_list("p::placeholder, p::selection, li::marker, p:after", list));
	CHECK(list.selectors[2].pseudo_element == PSEUDO_ELEMENT_MARKER);
	CHECK(list.selectors[3].pseudo_element == PSEUDO_ELEMENT_AFTER);
	CHECK(css_parse_selector_list("  a  ,  b  ", list));
	CHECK(list.selectors.size() == 2);
	CHECK(css_parse_selector_list(".a\\:b", list));
	CHECK(list.selectors[0].compounds[0].simple[0].name == "a:b");
	CHECK(css_parse_selector_list(":-godot-gamepad", list));
	CHECK(list.selectors[0].compounds[0].simple[0].pseudo == PSEUDO_GAMEPAD);
	CHECK(css_parse_selector_list("a[href='x' i], a[b=c s], [d~=e], [d|=e], [d^=e], [d$=e], [d*=e], [ f ]", list));
	CHECK(list.selectors[0].compounds[0].simple[1].case_insensitive);
	CHECK(list.selectors[0].compounds[0].simple[1].attr_op == ATTR_EQUALS);
	CHECK(list.selectors[3].compounds[0].simple[0].attr_op == ATTR_DASH_MATCH);
	CHECK(list.selectors[7].compounds[0].simple[0].attr_op == ATTR_EXISTS);

	const char *invalid[] = { "", ",", "a,", ",a", "a >", "> a", "a > > b", ".", "#", "#1", "a b,,c", "[", "[a", "[a=]", "[a=b c]", "[a!=b]", "[a=b j]", ":", "::", ":bogus", "::bogus", "a:", "a::before::after:", ":not()", ":not(a,)", ":nth-child()", ":nth-child(x)", ":nth-child(2n 1)", ":nth-child(2n+)", ":nth-child(n+ 1 2)", ":nth-of-type(1 of a)", ":lang()", ":dir(up)", "a b > ", "a~", "@a", "a|b", "*|*", ":is(a", "a)" };
	for (const char *text : invalid) {
		CHECK_MESSAGE(!css_parse_selector_list(String(text), list), text);
	}
	// :is() and :where() skip what they cannot parse; :not() does not.
	CHECK(css_parse_selector_list(":is(a, :bogus, b)", list));
	CHECK(list.selectors[0].compounds[0].simple[0].argument()->selectors.size() == 2);
	CHECK(css_parse_selector_list(":where(:bogus)", list));
	CHECK_FALSE(css_parse_selector_list(":not(a, :bogus)", list));
}

TEST_CASE("[HtmlUI][Parse] Selectors: An+B micro syntax") {
	struct Case {
		const char *selector;
		int a, b;
	};
	const Case cases[] = {
		{ ":nth-child(odd)", 2, 1 },
		{ ":nth-child(EVEN)", 2, 0 },
		{ ":nth-child(5)", 0, 5 },
		{ ":nth-child(-5)", 0, -5 },
		{ ":nth-child(+5)", 0, 5 },
		{ ":nth-child(n)", 1, 0 },
		{ ":nth-child(-n)", -1, 0 },
		{ ":nth-child(+n)", 1, 0 },
		{ ":nth-child(2n)", 2, 0 },
		{ ":nth-child(2n+1)", 2, 1 },
		{ ":nth-child(2n + 1)", 2, 1 },
		{ ":nth-child(2n - 1)", 2, -1 },
		{ ":nth-child(2n-1)", 2, -1 },
		{ ":nth-child(2n -1)", 2, -1 },
		{ ":nth-child(-n+3)", -1, 3 },
		{ ":nth-child(-n + 3)", -1, 3 },
		{ ":nth-child(n- 2)", 1, -2 },
		{ ":nth-child(-n-2)", -1, -2 },
		{ ":nth-child(+3n + 4)", 3, 4 },
		{ ":nth-child(-2n-1)", -2, -1 },
		{ ":nth-last-child( 3n+2 )", 3, 2 },
		{ ":nth-of-type(n+2)", 1, 2 },
		{ ":nth-last-of-type(2n)", 2, 0 },
	};
	for (const Case &c : cases) {
		SelectorList list;
		const bool ok = css_parse_selector_list(c.selector, list);
		CHECK_MESSAGE(ok, c.selector);
		if (ok) {
			const SimpleSelector s = list.selectors[0].compounds[0].simple[0];
			CHECK_MESSAGE(s.nth_a() == c.a, c.selector);
			CHECK_MESSAGE(s.nth_b() == c.b, c.selector);
		}
	}
}

static const char *LIST_HTML = "<ul id=list class='menu big'><li class=a>1</li><li class='b c'>2</li><li>3</li><li class=a data-x=hello-world>4</li><li>5</li></ul>";

TEST_CASE("[HtmlUI][Parse] Selectors: matching simple selectors and attribute operators") {
	Dom dom;
	parse_doc(dom, LIST_HTML);
	CHECK(query(dom, "li") == "1,2,3,4,5");
	CHECK(query(dom, "ul > li.a") == "1,4");
	CHECK(query(dom, "#list") == "12345");
	CHECK(query(dom, ".menu.big") == "12345");
	CHECK(query(dom, ".menu.small") == "");
	CHECK(query(dom, "li.b.c") == "2");
	CHECK(query(dom, "*") != "");
	CHECK(query(dom, "li, ul") == "12345,1,2,3,4,5");
	CHECK(query(dom, "LI.a") == "1,4");

	CHECK(query(dom, "[data-x]") == "4");
	CHECK(query(dom, "[data-x=hello-world]") == "4");
	CHECK(query(dom, "[data-x='hello-world']") == "4");
	CHECK(query(dom, "[data-x=hello]") == "");
	CHECK(query(dom, "[DATA-X=hello-world]") == "4"); // Names are case-insensitive.
	CHECK(query(dom, "[data-x=HELLO-WORLD]") == "");
	CHECK(query(dom, "[data-x=HELLO-WORLD i]") == "4");
	CHECK(query(dom, "[data-x=HELLO-WORLD s]") == "");
	CHECK(query(dom, "[data-x|=hello]") == "4");
	CHECK(query(dom, "[data-x|=hell]") == "");
	CHECK(query(dom, "[data-x^=hell]") == "4");
	CHECK(query(dom, "[data-x$=world]") == "4");
	CHECK(query(dom, "[data-x*=o-w]") == "4");
	CHECK(query(dom, "[data-x^='']") == ""); // Empty operand never matches.
	CHECK(query(dom, "[data-x$='']") == "");
	CHECK(query(dom, "[data-x*='']") == "");
	CHECK(query(dom, "[class~=b]") == "2");
	CHECK(query(dom, "[class~=c]") == "2");
	CHECK(query(dom, "[class~='b c']") == "");
	CHECK(query(dom, "[class~='']") == "");
	CHECK(query(dom, "[class~=bc]") == "");
	CHECK(query(dom, "li[class=a]") == "1,4");
	CHECK(query(dom, "[class='b c']") == "2");
}

TEST_CASE("[HtmlUI][Parse] Selectors: combinators") {
	Dom dom;
	parse_doc(dom, "<div id=r><p>1</p><div><p>2</p><span>3</span><p>4</p></div><p>5</p></div><p>6</p>");
	CHECK(query(dom, "div p") == "1,2,4,5");
	CHECK(query(dom, "div > p") == "1,2,4,5");
	CHECK(query(dom, "#r > p") == "1,5");
	CHECK(query(dom, "#r p") == "1,2,4,5");
	CHECK(query(dom, "body > p") == "6");
	CHECK(query(dom, "p + span") == "3");
	CHECK(query(dom, "span + p") == "4");
	CHECK(query(dom, "p + p") == "");
	CHECK(query(dom, "p ~ p") == "4,5");
	CHECK(query(dom, "p ~ span") == "3");
	CHECK(query(dom, "span ~ p") == "4");
	CHECK(query(dom, "#r div > p:first-child") == "2");
	CHECK(query(dom, "html > body > div#r") == "1234"
											   "5");
	CHECK(query(dom, "div div p") == "2,4");
	CHECK(query(dom, "div > div > p, span") == "2,3,4");
	// Backtracking: the nearest ancestor that matches may not be the one that lets the rest match.
	CHECK(query(dom, "#r > div p") == "2,4");
	CHECK(query(dom, "div#r div span") == "3");
	CHECK(query(dom, "div + p") == "5,6"); // The inner div precedes the last <p> of #r, and #r precedes the last <p>.
}

TEST_CASE("[HtmlUI][Parse] Selectors: structural pseudo-classes and :nth-child formulas") {
	Dom dom;
	parse_doc(dom, LIST_HTML);
	CHECK(query(dom, "li:first-child") == "1");
	CHECK(query(dom, "li:last-child") == "5");
	CHECK(query(dom, "li:only-child") == "");
	CHECK(query(dom, "li:nth-child(odd)") == "1,3,5");
	CHECK(query(dom, "li:nth-child(even)") == "2,4");
	CHECK(query(dom, "li:nth-child(3)") == "3");
	CHECK(query(dom, "li:nth-child(3n+1)") == "1,4");
	CHECK(query(dom, "li:nth-child(-n+3)") == "1,2,3");
	CHECK(query(dom, "li:nth-child(2n-1)") == "1,3,5");
	CHECK(query(dom, "li:nth-child(n+2)") == "2,3,4,5");
	CHECK(query(dom, "li:nth-child(n)") == "1,2,3,4,5");
	CHECK(query(dom, "li:nth-child(0n+2)") == "2");
	CHECK(query(dom, "li:nth-child(0)") == "");
	CHECK(query(dom, "li:nth-child(-2n+5)") == "1,3,5");
	CHECK(query(dom, "li:nth-last-child(2)") == "4");
	CHECK(query(dom, "li:nth-last-child(odd)") == "1,3,5");
	CHECK(query(dom, "li:nth-last-child(-n+2)") == "4,5");
	CHECK(query(dom, "li:nth-child(2 of .a)") == "4");
	CHECK(query(dom, "li:nth-child(1 of .a)") == "1");
	CHECK(query(dom, "li:nth-child(odd of :not(.a))") == "2,5");
	CHECK(query(dom, "li:nth-last-child(1 of .a)") == "4");
	CHECK(query(dom, "li:nth-child(1 of .nothing)") == "");

	Dom mixed;
	parse_doc(mixed, "<div><p>1</p><span>x</span><p>2</p><em>y</em><p>3</p></div>");
	CHECK(query(mixed, "p:nth-of-type(2)") == "2");
	CHECK(query(mixed, "p:nth-last-of-type(1)") == "3");
	CHECK(query(mixed, "p:first-of-type") == "1");
	CHECK(query(mixed, "p:last-of-type") == "3");
	CHECK(query(mixed, "span:only-of-type") == "x");
	CHECK(query(mixed, "p:only-of-type") == "");
	CHECK(query(mixed, "div > :nth-child(2n)") == "x,y");
	CHECK(query(mixed, "div > :nth-of-type(odd)") == "1,x,y,3");
	CHECK(query(mixed, "p:nth-child(2)") == "");
	CHECK(query(mixed, "div :first-child") == "1");
	CHECK(query(mixed, ":root") == "1x2y3");
	CHECK(query(mixed, "html:first-child") == "1x2y3");

	// Text and comments between elements do not count.
	Dom text;
	parse_doc(text, "<div>a<p>1</p> b <!-- c --><p>2</p>d</div>");
	CHECK(query(text, "p:nth-child(2)") == "2");
	CHECK(query(text, "p:last-child") == "2");
}

TEST_CASE("[HtmlUI][Parse] Selectors: :not, :is, :where and :empty") {
	Dom dom;
	parse_doc(dom, LIST_HTML);
	CHECK(query(dom, "li:not(.a)") == "2,3,5");
	CHECK(query(dom, "li:not(.a, .b)") == "3,5");
	CHECK(query(dom, "li:not(.a):not(.b)") == "3,5");
	CHECK(query(dom, "li:not(:first-child, :last-child)") == "2,3,4");
	CHECK(query(dom, "li:not(ul li)") == "");
	CHECK(query(dom, "li:is(.a, .b)") == "1,2,4");
	CHECK(query(dom, ":is(ul, ol) > li:is(:first-child, :last-child)") == "1,5");
	CHECK(query(dom, "li:where(.a, .c)") == "1,2,4");
	CHECK(query(dom, ":is(ul li, p)") == "1,2,3,4,5");
	CHECK(query(dom, "li:is()") == "");
	CHECK(query(dom, "li:not(.a):is(:nth-child(odd))") == "3,5");
	CHECK(query(dom, "ul:is(#list, #nope) > li:where(:not(.a))") == "2,3,5");

	Dom empty;
	parse_doc(empty, "<p></p><p> </p><p><!-- c --></p><p><b></b></p><p>x</p>");
	int empty_count = 0;
	SelectorList list;
	css_parse_selector_list("p:empty", list);
	for (NodeId n = 0; n != INVALID_NODE; n = empty.next_in_tree_order(n, 0)) {
		if (empty.get(n).type == NODE_ELEMENT && css_selector_list_matches(list, empty, n)) {
			empty_count++;
		}
	}
	CHECK(empty_count == 2); // `<p></p>` and the one holding only a comment; whitespace is not empty.
}

TEST_CASE("[HtmlUI][Parse] Selectors: state, form, language and scope pseudo-classes") {
	Dom dom;
	parse_doc(dom, "<!DOCTYPE html><div lang='en-GB' dir=rtl><input id=i disabled><input id=j><button id=b>x</button><a href=# id=l>link</a><a id=n>no</a><p lang=fr id=f>y</p><textarea placeholder=hint id=t></textarea><input placeholder=h value=v id=u><input placeholder=h id=w></div>");
	const NodeId input_i = dom.get_element_by_id("i");
	const NodeId input_j = dom.get_element_by_id("j");
	const NodeId button = dom.get_element_by_id("b");

	auto ids = [&](const String &p_selector) {
		SelectorList list;
		REQUIRE(css_parse_selector_list(p_selector, list));
		String out;
		for (NodeId n = 0; n != INVALID_NODE; n = dom.next_in_tree_order(n, 0)) {
			if (dom.get(n).type == NODE_ELEMENT && !dom.get(n).id.is_empty() && css_selector_list_matches(list, dom, n)) {
				out += String(dom.get(n).id);
			}
		}
		return out;
	};
	CHECK(ids(":disabled") == "i");
	CHECK(ids("input:enabled") == "juw");
	CHECK(ids("button:enabled") == "b");
	CHECK(ids(":link") == "l");
	CHECK(ids(":any-link") == "l");
	CHECK(ids(":visited") == "");
	CHECK(ids("p:lang(fr)") == "f");
	CHECK(ids("p:lang(en)") == "");
	CHECK(ids("#i:lang(en)") == "i");
	CHECK(ids("#i:lang(en-gb)") == "i");
	CHECK(ids("#i:lang(fr, en)") == "i");
	CHECK(ids("#i:lang(e)") == "");
	CHECK(ids("#i:dir(rtl)") == "i");
	CHECK(ids("#i:dir(ltr)") == "");
	CHECK(ids(":placeholder-shown") == "tw");

	CHECK(ids(":hover") == "");
	dom.set_state(input_j, STATE_HOVER, true);
	CHECK(ids(":hover") == "j");
	CHECK(ids("input:hover:not(:disabled)") == "j");
	dom.set_state(input_j, STATE_HOVER, false);
	CHECK(ids(":hover") == "");
	dom.set_state(button, STATE_FOCUS | STATE_FOCUS_VISIBLE | STATE_ACTIVE, true);
	CHECK(ids(":focus") == "b");
	CHECK(ids(":focus-visible") == "b");
	CHECK(ids(":active") == "b");
	CHECK(ids(":focus-within") == "");
	dom.set_state(input_i, STATE_FOCUS_WITHIN | STATE_CHECKED | STATE_TARGET | STATE_GAMEPAD, true);
	CHECK(ids(":focus-within") == "i");
	CHECK(ids(":checked") == "i");
	CHECK(ids(":target") == "i");
	CHECK(ids(":-godot-gamepad") == "i");
	dom.set_state(input_i, STATE_CHECKED, false);
	CHECK(ids(":checked") == "");

	// :scope is the element a query starts from; without one it is the root.
	SelectorList scope_list;
	REQUIRE(css_parse_selector_list(":scope > input", scope_list));
	const NodeId root_div = find_tag(dom, "div");
	CHECK(css_selector_list_matches(scope_list, dom, input_i, root_div));
	CHECK_FALSE(css_selector_list_matches(scope_list, dom, input_i));
	CHECK_FALSE(css_selector_list_matches(scope_list, dom, input_i, button));
	SelectorList root_list;
	REQUIRE(css_parse_selector_list(":scope", root_list));
	CHECK(css_selector_list_matches(root_list, dom, dom.get_document_element()));
	CHECK_FALSE(css_selector_list_matches(root_list, dom, root_div));
	CHECK(css_selector_list_matches(root_list, dom, root_div, root_div));
}

// (Task 693: Selector::ancestor_hashes was written at parse and read by nothing; the style engine makes its own hashes. What the case
// covered of the parse, the compounds and combinators it made, stays.)
TEST_CASE("[HtmlUI][Parse] Selectors: a chain of compounds keeps its combinators") {
	SelectorList list;
	REQUIRE(css_parse_selector_list("#a .b > c d, e + f g, h", list));
	REQUIRE(list.selectors.size() == 3);
	const Selector &first = list.selectors[0];
	REQUIRE(first.compounds.size() == 4);
	CHECK(first.compounds[0].combinator == COMBINATOR_NONE);
	CHECK(first.compounds[1].combinator == COMBINATOR_DESCENDANT);
	CHECK(first.compounds[2].combinator == COMBINATOR_CHILD);
	CHECK(first.compounds[3].combinator == COMBINATOR_DESCENDANT);
	CHECK(first.compounds[0].simple[0].type == SEL_ID);
	CHECK(first.compounds[0].simple[0].name == StringName("a"));
	CHECK(first.compounds[3].simple[0].type == SEL_TYPE);
	const Selector &second = list.selectors[1];
	REQUIRE(second.compounds.size() == 3);
	CHECK(second.compounds[1].combinator == COMBINATOR_NEXT_SIBLING);
	CHECK(second.compounds[2].combinator == COMBINATOR_DESCENDANT);
	CHECK(list.selectors[2].compounds.size() == 1);
}

// Task 787: the table of one-character delimiter Strings was made with String::chr(0), which prints "Unexpected NUL character" once, on the
// first page in the process with a delimiter (a class selector's dot). The table is a function-local static, so the test builds one
// of its own with an error handler on.
struct DelimiterErrorCount {
	int errors = 0;
	PrintHandlerList handler;
	DelimiterErrorCount() {
		handler.printfunc = _handle;
		handler.userdata = this;
		add_print_handler(&handler);
	}
	~DelimiterErrorCount() { remove_print_handler(&handler); }
	// String::print_unicode_error() goes through print_error(), a print handler with p_error set, not an error handler.
	static void _handle(void *p_self, const String &p_string, bool p_error, bool p_rich) {
		if (p_error) {
			((DelimiterErrorCount *)p_self)->errors++;
		}
	}
};

TEST_CASE("[HtmlUI][Parse] CSS: building the delimiter strings prints no error") {
	String chars[128];
	DelimiterErrorCount count;
	css_build_delimiter_strings(chars);
	CHECK_EQ(count.errors, 0);
	CHECK_EQ(chars[0], String::chr(0xFFFD));
	CHECK_EQ(chars[int('.')], String("."));
	CHECK_EQ(chars[127], String::chr(127));
}

TEST_CASE("[HtmlUI][Parse] CSS: a class selector tokenises with no error message") {
	DelimiterErrorCount count;
	CssTokenList tokens;
	css_tokenize(".abcdefg{color:red}", tokens);
	CHECK_EQ(count.errors, 0);
}

} // namespace TestHtmlUIParse
