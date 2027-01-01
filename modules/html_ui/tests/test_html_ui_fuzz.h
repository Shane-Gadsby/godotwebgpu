/**************************************************************************/
/*  test_html_ui_fuzz.h                                                   */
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

// The language service is editor code (language/, built only in editor builds).
#ifdef TOOLS_ENABLED

#include "core/core_globals.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/math/random_pcg.h"
#include "core/object/object.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/editor/css_source_patcher.h"
#include "modules/html_ui/editor/html_source_patcher.h"
#include "modules/html_ui/editor/html_source_tree.h"
#include "modules/html_ui/editor/keyframes_source.h"
#include "modules/html_ui/language/lang_completion.h"
#include "modules/html_ui/language/lang_editing.h"
#include "modules/html_ui/language/lang_emmet.h"
#include "modules/html_ui/language/lang_format.h"
#include "modules/html_ui/language/lang_hover.h"
#include "modules/html_ui/language/lang_navigation.h"
#include "modules/html_ui/language/project_index.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Fuzzing the HTML parser, the CSS parser, the cascade and layout (modules/html_ui/tests/fuzz/README.md). Every target is a plain
// function over a byte string, so the same code runs three ways:
//
//   - as part of the test suite, replaying tests/fuzz/corpus/regression (what past runs found) and tests/fuzz/corpus/seed when it
//     exists: no fuzzer needed, any compiler;
//   - under libFuzzer, when the engine is built with html_ui_fuzz=yes (clang, usually with use_asan and use_ubsan too) and the run
//     says which target: HTML_UI_FUZZ=layout HTML_UI_FUZZ_ARGS="-max_total_time=600 corpus_dir" godot --headless --test --test-case="*[Fuzz] run*";
//   - from a unit test that calls the function with one input.
//
// The two structured targets read their input as `html 0x1F css 0x1F ops`: the page, the stylesheet, and a string of bytes that is
// a viewport size and then a list of edits to make to the page after the first layout.

namespace TestHtmlUIFuzz {

using namespace HtmlUI;

enum Target {
	TARGET_HTML,
	TARGET_CSS,
	TARGET_CASCADE,
	TARGET_LAYOUT,
	TARGET_TEXT,
	TARGET_COUNT,
};

static const char *target_names[TARGET_COUNT] = { "html", "css", "cascade", "layout", "text" };

struct Input {
	String html;
	String css;
	Vector<uint8_t> ops;
};

static Input split_input(const uint8_t *p_data, size_t p_size) {
	Input in;
	size_t a = p_size, b = p_size;
	for (size_t i = 0; i < p_size; i++) {
		if (p_data[i] == 0x1F) {
			if (a == p_size) {
				a = i;
			} else {
				b = i;
				break;
			}
		}
	}
	in.html = String::utf8(reinterpret_cast<const char *>(p_data), a);
	if (a < p_size) {
		in.css = String::utf8(reinterpret_cast<const char *>(p_data + a + 1), (b > a ? b - a - 1 : 0));
	}
	if (b + 1 < p_size) {
		in.ops.resize(p_size - b - 1);
		memcpy(in.ops.ptrw(), p_data + b + 1, p_size - b - 1);
	}
	return in;
}

// A reader over the ops bytes that never runs out: past the end it answers 0.
struct Bytes {
	const Vector<uint8_t> &v;
	int pos = 0;
	Bytes(const Vector<uint8_t> &p_v) :
			v(p_v) {}
	bool more() const { return pos < v.size(); }
	int next() { return pos < v.size() ? v[pos++] : 0; }
	int next(int p_mod) { return p_mod > 0 ? next() % p_mod : 0; }
};

static NodeId nth_element(const Dom &p_dom, int p_n) {
	const NodeId root = p_dom.get_document();
	NodeId last = INVALID_NODE;
	int i = 0;
	for (NodeId n = p_dom.next_in_tree_order(root, root); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, root)) {
		if (p_dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		last = n;
		if (i++ == p_n) {
			return n;
		}
	}
	return last; // fewer elements than asked for: the last one
}

static const char *fuzz_tags[] = { "div", "span", "p", "button", "input", "ul", "li", "table", "tr", "td", "img", "a", "select", "textarea", "dialog", "svg", "godot-slot", "template", "details", "b", "i" };
static const char *fuzz_attrs[] = { "class", "id", "style", "hidden", "disabled", "dir", "lang", "type", "value", "href", "src", "width", "height", "colspan", "draggable", "tabindex", "contenteditable", "open", "checked" };
static const char *fuzz_values[] = { "a", "b c", "", "0", "100", "-1", "rtl", "true", "display:none", "width:50%;height:30px", "position:absolute;left:10px;top:5px", "display:flex;gap:4px", "display:grid;grid-template-columns:1fr 2fr", "float:left;width:30px", "overflow:scroll;height:20px", "transform:rotate(30deg)", "transition:all 1s", "animation:x 1s infinite" };
static const char *fuzz_props[] = { "display", "position", "width", "height", "margin", "padding", "float", "overflow", "flex", "grid-template-columns", "transform", "opacity", "font-size", "line-height", "content", "z-index", "color", "background" };
static const char *fuzz_prop_values[] = { "none", "block", "flex", "grid", "inline-block", "table", "absolute", "fixed", "sticky", "50%", "calc(100% - 20px)", "1e9px", "-5px", "auto", "0", "scroll", "rotate(45deg) scale(2)", "red", "var(--x)", "attr(id)", "\"x\"", "10px 20px 30px" };

// ---- The targets ----

static void run_html(const Input &p_in) {
	Dom dom;
	Vector<String> errors;
	html_parse_document(p_in.html, dom, &errors);
	// What the parser built serialises, and the text parses again.
	const String out = dom.serialize_children(dom.get_document());
	Dom again;
	html_parse_document(out, again);
	// A fragment parsed into an element the page already has.
	const NodeId ctx = nth_element(dom, 0);
	if (ctx != INVALID_NODE) {
		Vector<NodeId> made;
		html_parse_fragment(p_in.css.is_empty() ? p_in.html : p_in.css, dom, ctx, made);
		for (const NodeId n : made) {
			dom.append_child(ctx, n);
		}
		(void)dom.serialize(ctx);
	}
	// Text, comments and attributes through the DOM API.
	Bytes ops(p_in.ops);
	while (ops.more()) {
		const NodeId e = nth_element(dom, ops.next());
		if (e == INVALID_NODE) {
			break;
		}
		switch (ops.next(4)) {
			case 0:
				dom.set_attribute(e, StringName(fuzz_attrs[ops.next(19)]), fuzz_values[ops.next(18)]);
				break;
			case 1:
				dom.set_text_content(e, p_in.css);
				break;
			case 2:
				dom.remove_child(e);
				dom.destroy_subtree(e);
				break;
			default:
				(void)dom.get_text_content(e);
				break;
		}
	}
}

static void run_css(const Input &p_in) {
	CssStyleSheetData sheet;
	css_parse_stylesheet(p_in.html, sheet);
	css_parse_stylesheet(p_in.css, sheet);
	Vector<CssDeclaration> decls;
	css_parse_declaration_list(p_in.html, decls);
	SelectorList list;
	css_parse_selector_list(p_in.html, list);
	css_parse_selector_list(p_in.css, list);
	CssTokenList tokens;
	css_tokenize(p_in.css, tokens);
	// A resource: parsing again on every change, as the editor does while someone types.
	Ref<CssStyleSheet> res;
	res.instantiate();
	res->set_source(p_in.html);
	res->get_errors();
	res->set_source(p_in.css);
}

static void run_cascade(const Input &p_in) {
	Dom dom;
	html_parse_document(p_in.html, dom);
	CssStyleSheetData sheet;
	css_parse_stylesheet(p_in.css, sheet);
	StyleEngine engine;
	Vector<StyleSheetEntry> entries;
	StyleSheetEntry e;
	e.sheet = &sheet;
	entries.push_back(e);
	engine.set_sheets(entries);
	Bytes ops(p_in.ops);
	MediaEnvironment env;
	env.viewport_size = Vector2(64 + ops.next() * 4, 64 + ops.next() * 4);
	engine.set_environment(env);
	StyleResult result;
	engine.update(dom, result, true);
	double time = 0.0;
	int budget = 64;
	while (ops.more() && budget-- > 0) {
		const NodeId el = nth_element(dom, ops.next());
		if (el == INVALID_NODE) {
			break;
		}
		switch (ops.next(9)) {
			case 0:
				dom.set_attribute(el, StringName(fuzz_attrs[ops.next(19)]), fuzz_values[ops.next(18)]);
				break;
			case 1:
				dom.remove_attribute(el, StringName(fuzz_attrs[ops.next(19)]));
				break;
			case 2:
				dom.set_state(el, 1u << ops.next(8), ops.next(2) != 0);
				break;
			case 3: {
				const NodeId n = dom.create_element(StringName(fuzz_tags[ops.next(21)]));
				dom.append_child(el, n);
			} break;
			case 4:
				if (dom.get(el).parent != INVALID_NODE && dom.get(el).parent != dom.get_document()) {
					dom.remove_child(el);
					dom.destroy_subtree(el);
				}
				break;
			case 5:
				engine.set_inline_property(dom, el, StringName(fuzz_props[ops.next(18)]), fuzz_prop_values[ops.next(22)]);
				break;
			case 6:
				for (int i = 0; i < 12; i++) {
					(void)engine.get_computed_value_text(dom, result, el, StringName(fuzz_props[ops.next(18)]));
				}
				engine.get_matched_declarations(dom, el);
				break;
			case 7:
				time += 0.05 * (1 + ops.next(20));
				engine.animate(dom, result, time);
				engine.take_events();
				break;
			default:
				env.viewport_size = Vector2(64 + ops.next() * 4, 64 + ops.next() * 4);
				engine.set_environment(env);
				break;
		}
		engine.update(dom, result, false);
	}
	engine.update(dom, result, true);
}

static void run_layout(const Input &p_in) {
	Bytes ops(p_in.ops);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(64 + ops.next() * 4, 64 + ops.next() * 4));
	view->set_content_minimum_size(ops.next(2) != 0);
	view->set_manual_clock(true);
	view->load_html_string(p_in.html);
	if (!p_in.css.is_empty()) {
		view->add_stylesheet_string(p_in.css);
	}
	view->update_now();
	view->process_frame_for_test(0.0);
	Dom &dom = view->get_dom();
	int budget = 48;
	while (ops.more() && budget-- > 0) {
		const NodeId node = nth_element(dom, ops.next());
		Ref<HtmlElement> el = node != INVALID_NODE ? view->get_element_handle(node) : Ref<HtmlElement>();
		switch (ops.next(14)) {
			case 0:
				if (el.is_valid()) {
					el->set_attribute(fuzz_attrs[ops.next(19)], fuzz_values[ops.next(18)]);
				}
				break;
			case 1:
				if (el.is_valid()) {
					el->set_inner_html(p_in.html.substr(ops.next() * 8, 200));
				}
				break;
			case 2:
				if (el.is_valid() && el->get_parent().is_valid() && el->get_parent()->get_tag_name() != "html") {
					el->remove();
				}
				break;
			case 3:
				if (el.is_valid()) {
					Ref<HtmlElement> n = view->create_element(fuzz_tags[ops.next(21)]);
					if (n.is_valid()) {
						el->append_child(n);
					}
				}
				break;
			case 4:
				view->set_size(Size2(64 + ops.next() * 4, 64 + ops.next() * 4));
				break;
			case 5:
				if (el.is_valid()) {
					el->set_style(fuzz_props[ops.next(18)], fuzz_prop_values[ops.next(22)]);
				}
				break;
			case 6:
				if (el.is_valid()) {
					el->toggle_class(ops.next(2) ? "a" : "b");
				}
				break;
			case 7: {
				Ref<InputEventMouseButton> mb;
				mb.instantiate();
				mb->set_position(Vector2(ops.next() * 3, ops.next() * 3));
				mb->set_button_index(MouseButton::LEFT);
				mb->set_pressed(true);
				view->gui_input(mb);
				mb = mb->duplicate();
				mb->set_pressed(false);
				view->gui_input(mb);
			} break;
			case 8:
				view->process_frame_for_test(0.016 * (1 + ops.next(30)));
				break;
			case 9:
				if (el.is_valid()) {
					el->set_text_content(p_in.css.substr(ops.next() * 4, 80));
				}
				break;
			case 10:
				view->add_stylesheet_string(p_in.css.substr(ops.next() * 16, 400));
				break;
			case 11:
				view->set_scroll_offset(Vector2(ops.next() * 8, ops.next() * 8));
				break;
			case 12:
				if (el.is_valid()) {
					el->focus();
				}
				view->navigate_tab(ops.next(2) != 0);
				break;
			default:
				view->dump_layout();
				break;
		}
		view->update_now();
	}
	view->process_frame_for_test(0.5);
	(void)view->get_combined_minimum_size();
	memdelete(view);
}

// Which classes the objects in the ObjectDB belong to, to say what a run left behind.
// ---- The editor's text tools (task 619) ----
//
// The tools of the code editor run on text that is half typed: completion and hover at every caret, Reformat Code, Emmet, typing a
// bracket or a quote, Enter, Comment, rename, and the patchers that edit the files from the panes (CSS declarations, HTML attributes and
// elements, keyframes). One input is `html 0x1F css 0x1F ops`: the page and the style sheet to start from, and bytes that say what to
// type into either of them (a snippet, a character, a deletion, a cut, a copy of a piece) and where the carets and selections are. After every
// edit, every tool runs on the new text. What must hold, whatever the text:
//   - no tool crashes, or leaves an object behind;
//   - ranges a tool returns lie inside the text and run forwards, and edits it returns lie inside the text and do not overlap
//     (SourceText::apply_edits refuses the rest), and carets after an edit lie inside the new text;
//   - Reformat Code changes white space only, and its output formats again to itself;
//   - what an edit makes is text the language service can read again.

static int text_violations = 0;

static void text_violation(const char *p_tool, const String &p_what, const String &p_text) {
	text_violations++;
	fprintf(stderr, "html_ui fuzz (text tools): %s: %s\n  text: %s\n", p_tool, p_what.utf8().get_data(), p_text.left(300).c_escape().utf8().get_data());
}

static bool text_range_ok(const LangRange &p_range, int p_length) {
	return p_range.begin >= 0 && p_range.begin <= p_range.end && p_range.end <= p_length;
}

static bool text_edits_ok(const Vector<SourceEdit> &p_edits, int p_length) {
	struct Order {
		bool operator()(const SourceEdit &p_a, const SourceEdit &p_b) const { return p_a.begin != p_b.begin ? p_a.begin < p_b.begin : p_a.end < p_b.end; }
	};
	Vector<SourceEdit> sorted = p_edits;
	sorted.sort_custom<Order>();
	int floor = 0;
	for (const SourceEdit &e : sorted) {
		if (e.begin < 0 || e.end < e.begin || e.end > p_length || e.begin < floor) {
			return false;
		}
		floor = e.end;
	}
	return true;
}

// The edits of a tool made to its text, once they are checked: the new text, or the old one (and a violation) when they are not.
static String text_apply(const char *p_tool, const String &p_text, const Vector<SourceEdit> &p_edits) {
	if (!text_edits_ok(p_edits, p_text.length())) {
		text_violation(p_tool, "edits outside the text or overlapping", p_text);
		return p_text;
	}
	return SourceText::apply_edits(p_text, p_edits);
}

static String text_without_space(const String &p_text) {
	String out;
	for (int i = 0; i < p_text.length(); i++) {
		if (!SourceText::is_space(p_text[i])) {
			out += p_text[i];
		}
	}
	return out;
}

static const char *text_tokens[] = { "<", ">", "</", "<div class=\"", "<div>", "</div>", "<p id='", "\"", "'", "=", "{", "}", ";", ":", "(", ")", "[", "]", "/*", "*/", "<!--", "-->", "<style>", "</style>", "<script>", "</script>", "<godot-slot name=", "<ul><li>", "\n", "\r\n", "\t", "  ", ".card", "#hero", ".", "#", "--x: 1;", "var(--", "@media (min-width: 600px) {", "@keyframes pulse {", "from {", "50% {", "!important", "display: flex;", "margin: 4px", "color: ", "rgb(", "calc(1px + ", "url(", "&amp;", "&", "é", "😀", "ul>li*3", "m10", "div.a#b[c=d]{e}", "bind:class.on=\"x\"", "on:click=\"go\"", "{{ a.b }}" };

static const char *text_sample_html = "<!doctype html>\n<div id=\"hero\" class=\"btn card\" style=\"margin: 4px; color: red\">\n\t<span class=\"btn\">x</span>\n\t<godot-slot name=\"icon\"></godot-slot>\n</div>\n<label for=\"hero\">Name</label>\n<style>.btn { color: var(--ink); }</style>\n";
static const char *text_sample_css = ":root { --ink: #223344; --gap: 8px; }\n@keyframes pulse { from { opacity: 0 } 50% { opacity: .5 } to { opacity: 1 } }\n.btn { color: var(--ink); margin: 4px; padding: 2px 4px !important; animation: pulse 1s }\n.btn:hover, #hero > .card { color: #FFF; }\n@media (min-width: 600px) { .card { margin: 0 } }\n";

// Two bytes as a number (each read in a statement of its own: the order the operands of an expression are evaluated in is the compiler's).
static int text_next16(Bytes &r_ops) {
	const int low = r_ops.next();
	const int high = r_ops.next();
	return low | (high << 8);
}

// One edit of the bytes to a text: a snippet, a character, a deletion, a cut (the text typed so far and no more), a copy of a piece.
static String text_mutate(const String &p_text, Bytes &r_ops) {
	const int length = p_text.length();
	const int at = length > 0 ? text_next16(r_ops) % (length + 1) : 0;
	switch (r_ops.next(6)) {
		case 0:
			return p_text.insert(at, text_tokens[r_ops.next((int)(sizeof(text_tokens) / sizeof(text_tokens[0])))]);
		case 1:
			return p_text.substr(0, at) + p_text.substr(MIN(length, at + 1 + r_ops.next(8)));
		case 2:
			return p_text.substr(0, at);
		case 3:
			return p_text.insert(at, p_text.substr(at, 1 + r_ops.next(30)));
		case 4:
			return p_text.insert(at, String::chr(32 + r_ops.next(95)));
		default:
			return p_text.insert(at, String::chr(1 + r_ops.next(30)));
	}
}

static const char *text_names[] = { "renamed", "a-b", "1x", "", "--z", "x y", "<", "\"q\"", "section" };

// Every tool of the language service on the text of one file, at the offsets the bytes give.
static void text_tools(const String &p_path, const String &p_text, const Ref<ProjectIndexSnapshot> &p_snapshot, const String &p_html, const String &p_css, Bytes &r_ops) {
	const int length = p_text.length();
	const bool is_css = p_path.ends_with(".css");
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text);
	if (doc.is_null() || doc->get_text() != p_text) {
		text_violation("analyse", "the document is not the text it was made from", p_text);
		return;
	}
	const int caret = length > 0 ? text_next16(r_ops) % (length + 1) : 0;
	const int other = length > 0 ? text_next16(r_ops) % (length + 1) : 0;
	const int sel_begin = MIN(caret, other);
	const int sel_end = MAX(caret, other);

	// Completion: ranges inside the text, and each item (the first few) inserted leaves text that reads again, and completes again.
	LangCompletionEnvironment env;
	env.input_actions = { "ui_accept" };
	env.files = { "res://icons/sword.png" };
	for (int forced = 0; forced < 2; forced++) {
		const LangCompletionResult res = lang_complete(**doc, caret, p_snapshot, env, forced == 1);
		if ((res.replace.is_valid() && !text_range_ok(res.replace, length)) || (res.word.is_valid() && !text_range_ok(res.word, length))) {
			text_violation("completion", "a range outside the text", p_text);
			continue;
		}
		for (int i = 0; i < MIN(3, res.items.size()); i++) {
			const LangCompletionItem &item = res.items[i];
			if (item.is_snippet) {
				for (const LangSnippetField &field : item.snippet.fields) {
					for (const LangRange &range : field.ranges) {
						if (!text_range_ok(range, item.snippet.text.length())) {
							text_violation("completion", "a snippet field outside the snippet", p_text);
						}
					}
				}
			}
			if (!res.replace.is_valid()) {
				continue;
			}
			const String next = p_text.substr(0, res.replace.begin) + item.insert + p_text.substr(res.replace.end);
			const Ref<LangDocument> after = LangDocument::analyse(p_path, next);
			lang_complete(**after, MIN(next.length(), res.replace.begin + item.insert.length()), p_snapshot, env, false);
		}
	}

	// Hover.
	LangHoverContext hover_context;
	hover_context.snapshot = p_snapshot;
	for (int caret_hover = 0; caret_hover < 2; caret_hover++) {
		const LangHoverCard card = caret_hover ? LangHover::at_caret(doc, caret, hover_context) : LangHover::at_character(doc, caret, hover_context);
		if (!card.is_empty()) {
			if (card.range.is_valid() && !text_range_ok(card.range, length)) {
				text_violation("hover", "a range outside the text", p_text);
			}
			(void)card.to_bbcode();
			(void)card.to_plain();
		}
	}

	// Reformat Code: white space only, and the result formats to itself. A whole file, then some lines of it.
	LangFormatOptions options;
	switch (r_ops.next(3)) {
		case 1:
			options.indent = "\t";
			options.max_line_length = 0;
			break;
		case 2:
			options.indent = "  ";
			options.max_line_length = 20 + r_ops.next(40);
			break;
		default:
			break;
	}
	for (int ranged = 0; ranged < 2; ranged++) {
		Vector<Vector2i> lines;
		if (ranged) {
			const int first = 1 + r_ops.next(doc->get_lines().get_line_count());
			lines.push_back(Vector2i(first, first + r_ops.next(6)));
		}
		const LangFormatResult res = lang_format(**doc, options, lines);
		if (res.error != OK) {
			continue;
		}
		if (text_without_space(res.text) != text_without_space(p_text)) {
			text_violation("format", "more than white space changed", p_text);
		}
		if (res.map_offset(caret) < 0 || res.map_offset(caret) > res.text.length()) {
			text_violation("format", "the caret is mapped outside the new text", p_text);
		}
		if (!ranged) {
			const LangFormatResult again = lang_format(**LangDocument::analyse(p_path, res.text), options);
			if (again.error != OK) {
				text_violation("format", "the output cannot be formatted again: " + again.message, res.text);
			} else if (again.text != res.text) {
				text_violation("format", "formatting the output changes it again", res.text);
			}
		}
	}

	// Emmet: the abbreviation at the caret, and a piece of the text as one.
	const LangEmmetMatch match = lang_emmet_find(**doc, caret, p_snapshot);
	if (match.found && !text_range_ok(match.range, length)) {
		text_violation("emmet", "the abbreviation's range is outside the text", p_text);
	}
	LangEmmetOptions emmet_options;
	emmet_options.snapshot = p_snapshot;
	const String piece = p_text.substr(caret, 1 + r_ops.next(24));
	const String wrapped = "a\nb";
	for (int kind = 0; kind < 4; kind++) {
		const String abbreviation = (kind < 2 || !match.found) ? piece : match.abbreviation;
		const LangEmmetResult res = (kind & 1) ? lang_emmet_expand_css(abbreviation, emmet_options, kind == 3 ? &wrapped : nullptr) : lang_emmet_expand_html(abbreviation, emmet_options, kind == 2 ? &wrapped : nullptr);
		if (!res.ok) {
			continue;
		}
		for (const LangSnippetField &field : res.snippet.fields) {
			for (const LangRange &range : field.ranges) {
				if (!text_range_ok(range, res.snippet.text.length())) {
					text_violation("emmet", "a field outside the expansion: " + abbreviation, p_text);
				}
			}
		}
		if (res.snippet.get_exit() < 0 || res.snippet.get_exit() > res.snippet.text.length()) {
			text_violation("emmet", "the exit is outside the expansion: " + abbreviation, p_text);
		}
	}
	(void)lang_template_context_at(**doc, caret);

	// Typing: a character with a caret or a selection, Enter, Comment, the tag name, brackets, folds.
	static const char32_t typed[] = { '(', '[', '{', ')', ']', '}', '"', '\'', '>', '/', '=', '<', ' ', '\n' };
	const char32_t c = typed[r_ops.next((int)(sizeof(typed) / sizeof(typed[0])))];
	// (each byte is read in a statement of its own: the order arguments are evaluated in is the compiler's)
	const bool selects = r_ops.next(2) == 1;
	const bool pairs = r_ops.next(2) == 1;
	const LangTyped typed_result = lang_type_char(**doc, selects ? sel_begin : caret, selects ? sel_end : caret, c, pairs);
	if (typed_result.handled) {
		const String made = text_apply("type", p_text, typed_result.edits);
		if (typed_result.caret > made.length() || (typed_result.selection_begin > made.length())) {
			text_violation("type", "the caret is outside the new text", p_text);
		}
		LangDocument::analyse(p_path, made);
	}
	const String indent_unit = r_ops.next(2) ? "\t" : "  ";
	const LangTyped entered = lang_enter(**doc, caret, indent_unit);
	if (entered.handled) {
		const String made = text_apply("enter", p_text, entered.edits);
		if (entered.caret > made.length()) {
			text_violation("enter", "the caret is outside the new text", p_text);
		}
	}
	const Vector<SourceEdit> comment = lang_toggle_comment(**doc, sel_begin, sel_end);
	LangDocument::analyse(p_path, text_apply("comment", p_text, comment));
	const LangTyped renamed = lang_replace_in_tag_name(**doc, sel_begin, sel_end, text_names[r_ops.next((int)(sizeof(text_names) / sizeof(text_names[0])))]);
	if (renamed.handled) {
		(void)text_apply("tag name", p_text, renamed.edits);
	}
	const LangMatch bracket = lang_find_match(**doc, caret);
	if (bracket.kind != MATCH_NONE && (!text_range_ok(bracket.from, length) || (bracket.to.is_valid() && !text_range_ok(bracket.to, length)))) {
		text_violation("match", "a range outside the text", p_text);
	}
	const int line_count = doc->get_lines().get_line_count();
	for (const LangFoldRange &fold : lang_fold_ranges(**doc)) {
		if (fold.start_line < 0 || fold.end_line < fold.start_line || fold.end_line >= line_count) {
			text_violation("fold", "a range outside the lines", p_text);
		}
	}
	if (!is_css) {
		const LangTagPair pair = lang_find_tag_pair(**doc, caret);
		if (pair.valid) {
			const LangRenamePlan plan = lang_plan_tag_pair_rename(**doc, pair, text_names[r_ops.next((int)(sizeof(text_names) / sizeof(text_names[0])))]);
			if (plan.ok) {
				for (const LangRenameSite &site : plan.sites) {
					if (!text_range_ok(site.edit.range, length)) {
						text_violation("tag pair rename", "a site outside the text", p_text);
					}
				}
				Vector<LangEdit> edits;
				for (const LangRenameSite &site : plan.sites) {
					edits.push_back(site.edit);
				}
				LangDocument::analyse(p_path, lang_apply_edits(p_text, edits));
			}
		}
	}

	// Rename, go to and usages of what is under the caret, in both files.
	const LangTarget target = lang_find_target(**doc, caret);
	if (target.valid) {
		Vector<LangPlace> places = lang_find_declarations(**p_snapshot, target);
		places.append_array(lang_find_usages(**p_snapshot, target.kind, target.name));
		for (const LangPlace &place : places) {
			const int file_length = place.file == "res://fuzz/style.css" ? p_css.length() : p_html.length();
			if ((place.file == "res://fuzz/style.css" || place.file == "res://fuzz/page.html") && !place.whole_file && !text_range_ok(place.range, file_length)) {
				text_violation("usages", "a place outside its file", p_text);
			}
		}
		const LangRenamePlan plan = lang_plan_rename(**p_snapshot, target.kind, target.name, text_names[r_ops.next((int)(sizeof(text_names) / sizeof(text_names[0])))]);
		if (plan.ok) {
			Vector<LangEdit> html_edits;
			Vector<LangEdit> css_edits;
			for (const LangRenameSite &site : plan.sites) {
				const bool in_css = site.edit.file == "res://fuzz/style.css";
				if (!text_range_ok(site.edit.range, in_css ? p_css.length() : p_html.length())) {
					text_violation("rename", "a site outside its file", p_text);
				}
				(in_css ? css_edits : html_edits).push_back(site.edit);
			}
			LangDocument::analyse("res://fuzz/page.html", lang_apply_edits(p_html, html_edits));
			LangDocument::analyse("res://fuzz/style.css", lang_apply_edits(p_css, css_edits));
		}
	}
}

// The patchers of the panes, on the page and the sheet as they are: every edit they return must be inside the text and apart from the others.
static void text_patchers(const String &p_html, const String &p_css, Bytes &r_ops) {
	String error;
	// CSS declarations and rules.
	CssStyleSheetData sheet;
	CssSourceScanner::scan(p_css, sheet);
	if (sheet.rules.size() > 0) {
		const int rule = r_ops.next(sheet.rules.size());
		const int declarations = sheet.rules[rule].declarations.size();
		const int declaration = declarations > 0 ? r_ops.next(declarations) : 0;
		static const char *names[] = { "color", "margin", "--x", "", "a b", "background" };
		static const char *values[] = { "red", "10px 20px", "", "calc(1px + 2px)", "url(a.png)", "red; } .x { color: blue", "\"" };
		const String name = names[r_ops.next(6)];
		const String value = values[r_ops.next(7)];
		const int important = r_ops.next(3) - 1;
		Vector<SourceEdit> edits;
		switch (r_ops.next(10)) {
			case 0:
				edits = CssSourcePatcher::set_declaration(p_css, sheet, rule, name, value, important, &error);
				break;
			case 1:
				edits = CssSourcePatcher::set_declaration_at(p_css, sheet, rule, declaration, value, important, &error);
				break;
			case 2:
				edits = CssSourcePatcher::add_declaration(p_css, sheet, rule, name, value, important == 1, &error);
				break;
			case 3:
				edits = CssSourcePatcher::remove_declaration(p_css, sheet, rule, declaration, &error);
				break;
			case 4:
				edits = CssSourcePatcher::rename_selector(p_css, sheet, rule, value, &error);
				break;
			case 5:
				edits = CssSourcePatcher::rename_declaration(p_css, sheet, rule, declaration, name, &error);
				break;
			case 6:
				edits = CssSourcePatcher::disable_declaration(p_css, sheet, rule, declaration, &error);
				break;
			case 7:
				edits = CssSourcePatcher::remove_rule(p_css, sheet, rule, &error);
				break;
			case 8: {
				Vector<DisabledDeclaration> disabled;
				CssSourcePatcher::find_disabled_declarations(p_css, sheet, rule, disabled);
				if (!disabled.is_empty()) {
					edits = CssSourcePatcher::enable_declaration(p_css, disabled[r_ops.next(disabled.size())]);
				}
			} break;
			default:
				edits = CssSourcePatcher::add_rule(p_css, name, { name }, { value });
				break;
		}
		const String made = text_apply("css patcher", p_css, edits);
		CssStyleSheetData again;
		CssSourceScanner::scan(made, again);
	}
	// A style="" list.
	const String list = p_css.substr(0, 80);
	Vector<CssDeclaration> list_declarations;
	CssSourceScanner::scan_declaration_list(list, list_declarations);
	const int in_list = list_declarations.size() > 0 ? r_ops.next(list_declarations.size()) : 0;
	if (list_declarations.size() > 0) {
		Vector<SourceEdit> edits;
		switch (r_ops.next(4)) {
			case 0:
				edits = CssSourcePatcher::rename_declaration_in_list(list, in_list, "margin", &error);
				break;
			case 1:
				edits = CssSourcePatcher::remove_declaration_at_in_list(list, in_list, &error);
				break;
			case 2:
				edits = CssSourcePatcher::set_declaration_at_in_list(list, in_list, "1px", -1, &error);
				break;
			default:
				edits = CssSourcePatcher::disable_declaration_in_list(list, in_list, &error);
				break;
		}
		(void)text_apply("css list patcher", list, edits);
	}
	(void)CssSourcePatcher::set_declaration_in_list(list, "color", "blue");
	(void)CssSourcePatcher::remove_declaration_from_list(list, "color");
	// Keyframes.
	Vector<KeyframesRule> rules;
	KeyframesSource::scan(p_css, rules);
	if (!rules.is_empty()) {
		const KeyframesRule &rule = rules[r_ops.next(rules.size())];
		if (!rule.blocks.is_empty()) {
			const int block = r_ops.next(rule.blocks.size());
			Vector<SourceEdit> edits;
			switch (r_ops.next(3)) {
				case 0:
					edits = KeyframesSource::set_offset(p_css, rule, block, 0, r_ops.next(101) / 100.0f, &error);
					break;
				case 1:
					edits = KeyframesSource::set_declaration(p_css, rule, block, "opacity", "0.5", &error);
					break;
				default:
					edits = KeyframesSource::remove_block(p_css, rule, block, &error);
					break;
			}
			(void)text_apply("keyframes", p_css, edits);
		}
	}
	// HTML attributes and elements.
	const HtmlSourceTree tree = HtmlSourceTree::scan(p_html);
	Vector<int> elements;
	tree.get_elements(elements);
	if (!elements.is_empty()) {
		const int node = elements[r_ops.next(elements.size())];
		const int other = elements[r_ops.next(elements.size())];
		Vector<SourceEdit> edits;
		switch (r_ops.next(7)) {
			case 0:
				edits = HtmlSourcePatcher::set_attribute(p_html, tree, node, "class", "a \"b\" 'c' <d>", &error);
				break;
			case 1:
				edits = HtmlSourcePatcher::set_attribute(p_html, tree, node, "data-x", "", &error);
				break;
			case 2:
				edits = HtmlSourcePatcher::remove_attribute(p_html, tree, node, "class", &error);
				break;
			case 3:
				edits = HtmlSourcePatcher::set_element_text(p_html, tree, node, "a < b & \"c\" </script>", &error);
				break;
			case 4:
				edits = HtmlSourcePatcher::insert_element(p_html, tree, node, r_ops.next(2) ? -1 : other, "<li class=\"a\"></li>", &error);
				break;
			case 5:
				edits = HtmlSourcePatcher::remove_element(p_html, tree, node, &error);
				break;
			default:
				edits = HtmlSourcePatcher::move_element(p_html, tree, node, other, -1, &error);
				break;
		}
		const String made = text_apply("html patcher", p_html, edits);
		(void)HtmlSourceTree::scan(made);
	}
}

static void run_text(const Input &p_in) {
	String html = p_in.html.is_empty() ? String(text_sample_html) : p_in.html.left(6000);
	String css = p_in.css.is_empty() ? String(text_sample_css) : p_in.css.left(6000);
	Bytes ops(p_in.ops);
	text_violations = 0;
	// The page and the sheet as given, then after each edit made to one of them.
	for (int step = 0; step < 16; step++) {
		Ref<ProjectIndex> index;
		index.instantiate();
		index->update_file("res://fuzz/page.html", html);
		index->update_file("res://fuzz/style.css", css);
		const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
		text_tools("res://fuzz/page.html", html, snapshot, html, css, ops);
		text_tools("res://fuzz/style.css", css, snapshot, html, css, ops);
		text_patchers(html, css, ops);
		if (!ops.more()) {
			break;
		}
		if (ops.next(2) == 0) {
			html = text_mutate(html, ops).left(6000);
		} else {
			css = text_mutate(css, ops).left(6000);
		}
	}
}

static void count_classes(Object *p_object, void *p_user) {
	(*static_cast<HashMap<StringName, int> *>(p_user))[p_object->get_class_name()]++;
}

static HashMap<StringName, int> class_census() {
	HashMap<StringName, int> census;
	ObjectDB::debug_objects(count_classes, &census);
	return census;
}

// Process-wide caches the engine fills on first use and replaces later (fonts and their glyph atlases, images, shared shaders):
// objects of these classes come and go between runs without a leak behind it.
static bool is_cache_class(const StringName &p_class) {
	static const char *names[] = { "FontFile", "FontVariation", "SystemFont", "Image", "ImageTexture", "AtlasTexture", "CanvasTexture", "TextLine", "TextParagraph", "ShaderMaterial", "Shader", "ViewportTexture" };
	for (const char *n : names) {
		if (p_class == StringName(n)) {
			return true;
		}
	}
	return false;
}

// The built-in sheets (standard and quirks), their indexes and the indexes' typed values are shared by every view and engine, built on
// first use (the values by the first page of 256 elements or more) and kept until StyleEngine::release_shared_sheets() (the module's
// teardown, and a test of the snapshot). They hold objects of their own (style records, and the tooltip's
// clamp(..., anchor(...), calc(...)), which is three CalcNodes), so the first run to build them would count them as
// left behind, and whether it did depended on which test had run before it: a replay run alone failed, a full run passed. Build
// them before the census, so a run is judged by what it leaves and not by when it happened to start.
static void build_shared_sheets() {
	for (int quirks = 0; quirks < 2; quirks++) {
		(void)StyleEngine::get_user_agent_sheet_for_test(quirks != 0);
		StyleEngine::prepare_shared_user_agent_values_for_test(quirks != 0);
	}
}

// The style engine's scratch styles keep the last value written to each, a style record among them, until the next one replaces it:
// the first run to write a record would be counted as leaving it behind. They are freed before each census. A record that anything
// else still holds stays alive and is counted.
static HashMap<StringName, int> census_without_scratch() {
	StyleEngine::release_thread_scratch_for_test();
	return class_census();
}

// Runs one input through one target. Returns how many objects of the module's own kinds (and any other not in a cache) the run
// left behind, and for the text tools how many results were wrong: 0 when it cleaned up after itself and all was right.
static int64_t run_target(Target p_target, const uint8_t *p_data, size_t p_size) {
	const bool verbose = !OS::get_singleton()->get_environment("HTML_UI_FUZZ_VERBOSE").is_empty();
	if (p_target == TARGET_TEXT) {
		// The text tools keep what they made of a text (parsed documents, tables) until the next one replaces it, which the census would count
		// as objects left behind by the first run: run the input once before counting, and count the run that follows it. A leak made by every
		// run is still counted.
		run_text(split_input(p_data, p_size));
		text_violations = 0;
	}
	build_shared_sheets();
	const HashMap<StringName, int> census_before = census_without_scratch();
	const Input in = split_input(p_data, p_size);
	switch (p_target) {
		case TARGET_HTML:
			run_html(in);
			break;
		case TARGET_CSS:
			run_css(in);
			break;
		case TARGET_CASCADE:
			run_cascade(in);
			break;
		case TARGET_LAYOUT:
			run_layout(in);
			break;
		case TARGET_TEXT:
			run_text(in);
			break;
		default:
			break;
	}
	const HashMap<StringName, int> after = census_without_scratch();
	// The text tools count what they got wrong (a range outside the text, edits that overlap) like an object left behind.
	int64_t left = p_target == TARGET_TEXT ? text_violations : 0;
	text_violations = 0;
	for (const KeyValue<StringName, int> &kv : after) {
		const int *b = census_before.getptr(kv.key);
		const int d = kv.value - (b ? *b : 0);
		// Fewer is not left behind: a cache let go of what an earlier test had put in it (seen with the CI runner's fonts).
		if (d > 0 && !is_cache_class(kv.key)) {
			left += d;
			if (verbose) {
				fprintf(stderr, "  %s: %+d\n", String(kv.key).utf8().get_data(), d);
			}
		}
	}
	return left;
}

#ifdef HTML_UI_FUZZ
extern "C" int LLVMFuzzerRunDriver(int *argc, char ***argv, int (*UserCb)(const uint8_t *Data, size_t Size));
static Target fuzz_target = TARGET_HTML;
static int fuzz_callback(const uint8_t *p_data, size_t p_size) {
	const int64_t left = run_target(fuzz_target, p_data, p_size);
	if (left != 0) {
		fprintf(stderr, "html_ui fuzz: the run left %d objects behind\n", (int)left);
		abort(); // a leak is a finding like any other
	}
	return 0;
}
#endif

struct Quiet {
	bool errors = CoreGlobals::print_error_enabled;
	bool lines = CoreGlobals::print_line_enabled;
	Quiet() {
		CoreGlobals::print_error_enabled = false;
		CoreGlobals::print_line_enabled = false;
	}
	~Quiet() {
		CoreGlobals::print_error_enabled = errors;
		CoreGlobals::print_line_enabled = lines;
	}
};

// Every file under p_dir (one level of folders), through every target. Returns how many inputs ran.
static int replay_corpus(const String &p_dir, int64_t &r_leaked) {
	int ran = 0;
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return 0;
	}
	Vector<String> files;
	dir->list_dir_begin();
	for (String f = dir->get_next(); !f.is_empty(); f = dir->get_next()) {
		if (dir->current_is_dir()) {
			if (f != "." && f != "..") {
				ran += replay_corpus(p_dir.path_join(f), r_leaked);
			}
		} else {
			files.push_back(p_dir.path_join(f));
		}
	}
	dir->list_dir_end();
	files.sort();
	for (const String &f : files) {
		const Vector<uint8_t> data = FileAccess::get_file_as_bytes(f);
		for (int t = 0; t < TARGET_COUNT; t++) {
			const int64_t left = run_target((Target)t, data.ptr(), data.size());
			if (left != 0) {
				fprintf(stderr, "%s through %s left %d objects behind\n", f.utf8().get_data(), target_names[t], (int)left);
			}
			r_leaked += left;
		}
		ran++;
	}
	return ran;
}

static String corpus_dir(const char *p_sub) {
	String base = OS::get_singleton()->get_environment("HTML_UI_FUZZ_CORPUS");
	if (base.is_empty()) {
		base = "modules/html_ui/tests/fuzz/corpus";
	}
	return base.path_join(p_sub);
}

TEST_CASE("[HtmlUI][Fuzz] replay the regression corpus: what past fuzzing found stays fixed, and no run leaves an object behind") {
	Quiet quiet;
	int64_t leaked = 0;
	const int ran = replay_corpus(corpus_dir("regression"), leaked);
	if (ran == 0) {
		MESSAGE("no corpus at ", corpus_dir("regression").utf8().get_data(), " (run from the repository root)");
	}
	CHECK(leaked == 0);
}

TEST_CASE("[HtmlUI][Fuzz] the shared user-agent sheets built by the first run after they were released are not a leak") {
	// The replay above passes in a full run only because an earlier test has built the sheets; released first, the same inputs
	// must still leave nothing, whichever test ran before (task 752).
	Quiet quiet;
	const String page = "<div class=a><div class=b></div></div>";
	const String sheet = ".a{position:absolute;width:50%;height:calc(100% - 9999px)}";
	const String input = page + String::chr(0x1F) + sheet; // the page, then the sheet
	const CharString utf8 = input.utf8();
	for (int t = 0; t < TARGET_COUNT; t++) {
		StyleEngine::release_shared_sheets();
		CHECK_MESSAGE(run_target((Target)t, (const uint8_t *)utf8.get_data(), utf8.length()) == 0, target_names[t]);
	}
	StyleEngine::release_shared_sheets();
	const String quirks_page = "<table><tr><td>x</td></tr></table>"; // no doctype: quirks mode
	const CharString quirks_utf8 = quirks_page.utf8();
	CHECK(run_target(TARGET_LAYOUT, (const uint8_t *)quirks_utf8.get_data(), quirks_utf8.length()) == 0);
}

TEST_CASE("[HtmlUI][Fuzz] what a first run keeps for later ones is not a leak: typed values, scratch styles") {
	// Each of these was counted against whichever input met it first, so the replay failed when run alone (task 1154). Released
	// first, so the result does not depend on which test ran before.
	Quiet quiet;
	String large; // 256 elements and more: the values of the sheets are typed ahead and kept with their indexes
	for (int i = 0; i < 300; i++) {
		large += "<div class=a></div>";
	}
	const String grid_sheet = ".a{display:grid;grid-template-columns:repeat(400,1fr);width:calc(10px + 2px)}";
	const String inputs[] = {
		large + String::chr(0x1F) + grid_sheet, // quirks mode (no doctype)
		"<!doctype html>" + large + String::chr(0x1F) + grid_sheet,
		"<div class=a></div>" + String::chr(0x1F) + grid_sheet, // a small page: only the scratch styles keep a record
	};
	for (const String &input : inputs) {
		const CharString utf8 = input.utf8();
		for (int t = 0; t < TARGET_COUNT; t++) {
			StyleEngine::release_shared_sheets();
			CHECK_MESSAGE(run_target((Target)t, (const uint8_t *)utf8.get_data(), utf8.length()) == 0, target_names[t]);
		}
	}
}

TEST_CASE("[HtmlUI][Fuzz] replay the seed corpus (made from the parity fixtures by tests/fuzz/make_seeds.py) when it is there") {
	Quiet quiet;
	int64_t leaked = 0;
	const int ran = replay_corpus(corpus_dir("seed"), leaked);
	MESSAGE("seed inputs replayed: ", ran);
	CHECK(leaked == 0);
}

TEST_CASE("[HtmlUI][Fuzz] run the target named by HTML_UI_FUZZ under libFuzzer") {
	const String name = OS::get_singleton()->get_environment("HTML_UI_FUZZ");
	if (name.is_empty()) {
		return; // not a fuzzing run
	}
#ifdef HTML_UI_FUZZ
	fuzz_target = TARGET_COUNT;
	for (int t = 0; t < TARGET_COUNT; t++) {
		if (name == target_names[t]) {
			fuzz_target = (Target)t;
		}
	}
	REQUIRE_MESSAGE(fuzz_target != TARGET_COUNT, "HTML_UI_FUZZ must be html, css, cascade, layout or text");
	Quiet quiet;
	Vector<String> args = OS::get_singleton()->get_environment("HTML_UI_FUZZ_ARGS").split(" ", false);
	Vector<CharString> storage;
	storage.push_back(CharString("godot"));
	for (const String &a : args) {
		storage.push_back(a.utf8());
	}
	Vector<char *> argv;
	for (CharString &s : storage) {
		argv.push_back(const_cast<char *>(s.get_data()));
	}
	argv.push_back(nullptr);
	int argc = storage.size();
	char **argv_ptr = argv.ptrw();
	LLVMFuzzerRunDriver(&argc, &argv_ptr, fuzz_callback);
#else
	FAIL("this engine was not built with html_ui_fuzz=yes");
#endif
}

// ---- What fuzzing found: each is the smallest page that did it, and the check that it no longer does ----

static int64_t run_page(Target p_target, const String &p_html, const String &p_css = String()) {
	Quiet quiet;
	const CharString text = (p_html + "\x1f" + p_css + "\x1f").utf8();
	return run_target(p_target, reinterpret_cast<const uint8_t *>(text.get_data()), text.length());
}

TEST_CASE("[HtmlUI][Fuzz] regression: a font size of a billion pixels is clamped, not multiplied by 64 in an int") {
	// UBSan: signed integer overflow in text_server_fb (1000000000 * 64), and a negative size cast to unsigned in the metrics cache.
	CHECK(run_page(TARGET_LAYOUT, "<p style='font-size:1000000000px'>text</p><p style='font-size:calc(-5px)'>x</p><p style='font-size:1e30px'>y</p>") == 0);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 300));
	view->load_html_string("<p id='a' style='font-size:1000000000px'>text</p><p id='b' style='font-size:-5px'>x</p>");
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("a"), "font-size") == "16384px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Fuzz] regression: numbers and lengths past what a float holds are clamped, so layout and paint stay finite") {
	// UBSan: String::to_float overflowed an int on a seven hundred million exponent; a billion-px margin minus another gave NaN
	// positions, which the text server turned into an int.
	CssTokenList tokens;
	css_tokenize("1e777777777 1e-777777777 -1e999999999 1e400", tokens);
	Vector<double> numbers;
	for (const CssToken &t : tokens) {
		if (t.type == CSS_TOKEN_NUMBER) {
			numbers.push_back(t.number);
		}
	}
	REQUIRE(numbers.size() == 4);
	CHECK(numbers[0] == doctest::Approx(3.4e38));
	CHECK(numbers[1] == 0.0);
	CHECK(numbers[2] == doctest::Approx(-3.4e38));
	CHECK(numbers[3] == doctest::Approx(3.4e38));
	Quiet quiet;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 300));
	view->load_html_string("<div id='a' style='width:1e30px;margin-left:-1e30px;margin-right:1e30px;padding:1e300px'>text</div><p id='b' style='margin:calc(1e30px - 1e30px);width:calc(0px / 0)'>y</p>");
	view->update_now();
	for (const char *id : { "a", "b" }) {
		const Rect2 r = view->get_element_by_id(id)->get_bounding_rect();
		CHECK(r.position.is_finite());
		CHECK(r.size.is_finite());
		CHECK(Math::abs(r.size.x) <= 1e9f);
	}
	memdelete(view);
}

// ---- The editor's text tools: random edits from fixed seeds ----

// Bytes for run_text() made from a seed: `page 0x1F sheet 0x1F ops`, the page and the sheet being the samples (empty parts), the ops random.
static int64_t run_text_seed(uint32_t p_seed, int p_length) {
	RandomPCG random(p_seed, 0);
	Vector<uint8_t> data;
	data.push_back(0x1F);
	data.push_back(0x1F);
	for (int i = 0; i < p_length; i++) {
		data.push_back((uint8_t)(random.rand() & 0xFF));
	}
	return run_target(TARGET_TEXT, data.ptr(), data.size());
}

TEST_CASE("[HtmlUI][Fuzz] the text tools take 64 seeded runs of random edits (typing, cuts, copies) without a crash, a wrong range or edits that overlap") {
	Quiet quiet;
	int64_t wrong = 0;
	for (uint32_t seed = 1; seed <= 64; seed++) {
		wrong += run_text_seed(seed, 400);
	}
	CHECK(wrong == 0);
}

TEST_CASE("[HtmlUI][Fuzz] the text tools take the pages and sheets of the corpus with random edits made to them") {
	Quiet quiet;
	int64_t wrong = 0;
	int ran = 0;
	Ref<DirAccess> dir = DirAccess::open(corpus_dir("regression"));
	if (dir.is_null()) {
		MESSAGE("no corpus at ", corpus_dir("regression").utf8().get_data(), " (run from the repository root)");
		return;
	}
	Vector<String> files;
	dir->list_dir_begin();
	for (String f = dir->get_next(); !f.is_empty(); f = dir->get_next()) {
		if (!dir->current_is_dir()) {
			files.push_back(f);
		}
	}
	dir->list_dir_end();
	files.sort();
	for (const String &f : files) {
		Vector<uint8_t> data = FileAccess::get_file_as_bytes(corpus_dir("regression").path_join(f));
		int separators = 0;
		for (const uint8_t b : data) {
			separators += b == 0x1F ? 1 : 0;
		}
		for (; separators < 2; separators++) {
			data.push_back(0x1F); // a file with one part (or none) is the page, then the sheet is the sample
		}
		RandomPCG random(7, 0);
		for (int i = 0; i < 200; i++) {
			data.push_back((uint8_t)(random.rand() & 0xFF)); // the edits to make to it
		}
		wrong += run_target(TARGET_TEXT, data.ptr(), data.size());
		ran++;
	}
	MESSAGE("corpus files run through the text tools: ", ran);
	CHECK(wrong == 0);
}

TEST_CASE("[HtmlUI][Fuzz] the text tools' check can fail: edits that overlap or leave the text are counted") {
	Quiet quiet;
	text_violations = 0;
	Vector<SourceEdit> overlapping;
	overlapping.push_back(SourceEdit(0, 5, "a"));
	overlapping.push_back(SourceEdit(3, 6, "b"));
	CHECK(text_apply("probe", "0123456789", overlapping) == "0123456789");
	CHECK(text_violations == 1);
	Vector<SourceEdit> outside;
	outside.push_back(SourceEdit(8, 12, "x"));
	(void)text_apply("probe", "0123456789", outside);
	CHECK(text_violations == 2);
	CHECK_FALSE(text_range_ok(LangRange(4, 2), 10));
	CHECK_FALSE(text_range_ok(LangRange(0, 11), 10));
	CHECK(text_range_ok(LangRange(0, 10), 10));
	text_violations = 0;
}

TEST_CASE("[HtmlUI][Fuzz] regression: Reformat Code of a sheet that ends inside a comment with no end does not add a line break to it every time") {
	// Found by the text tools target: the comment is written as it is, its last line break included, and the final newline was added after it.
	const Ref<LangDocument> doc = LangDocument::analyse("res://a.css", "@k/*eyframes pulse { from { opacity: 0 } }\n.btn { color: red }\n");
	const LangFormatResult first = lang_format(**doc, LangFormatOptions());
	REQUIRE(first.error == OK);
	const LangFormatResult second = lang_format(**LangDocument::analyse("res://a.css", first.text), LangFormatOptions());
	REQUIRE(second.error == OK);
	CHECK(second.text == first.text);
	CHECK(first.text.ends_with("}\n"));
	CHECK_FALSE(first.text.ends_with("\n\n"));
}

} // namespace TestHtmlUIFuzz

#endif // TOOLS_ENABLED
