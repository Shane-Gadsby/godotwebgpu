/**************************************************************************/
/*  test_html_ui_editing.h                                                */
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

#ifdef TOOLS_ENABLED

#include "../editor/html_code_editor.h"
#include "../editor/source_edit.h"
#include "../language/lang_document.h"
#include "../language/lang_editing.h"
#include "test_html_ui_timing.h"

#include "core/input/input_event.h"
#include "core/os/os.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"
#include "tests/test_macros.h"

// Editing basics of .html and .css (task 274): bracket and tag matching, fold ranges, comment toggling, the smart typing rules,
// the colours the highlighter paints from the language service's tokens, and the editor component that applies them to a
// CodeEdit (a stale document shifted while the new one is made, folding, keys).

namespace TestHtmlUIEditing {

using namespace HtmlUI;

// "text|more": the text without the bar, and the offset of the bar.
static Ref<LangDocument> doc_with_caret(const String &p_path, const String &p_marked, int &r_offset) {
	r_offset = p_marked.find("|");
	return LangDocument::analyse(p_path, p_marked.replace("|", ""));
}

static String text_with_caret(const String &p_text, int p_caret) {
	return p_text.substr(0, p_caret) + "|" + p_text.substr(p_caret);
}

// What the caret at "|" is next to, as "kind from@begin -> to@begin" ("-> none" for an unmatched bracket, "none" for nothing).
static String match_of(const String &p_path, const String &p_marked) {
	int caret = 0;
	const Ref<LangDocument> doc = doc_with_caret(p_path, p_marked, caret);
	const LangMatch m = lang_find_match(**doc, caret);
	if (m.kind == MATCH_NONE) {
		return "none";
	}
	String out = String(m.kind == MATCH_BRACKET ? "bracket" : (m.kind == MATCH_QUOTE ? "quote" : "tag")) + " '" + doc->get_text_in(m.from) + "'@" + itos(m.from.begin) + " -> ";
	if (!m.is_matched()) {
		return out + "none";
	}
	return out + "'" + doc->get_text_in(m.to) + "'@" + itos(m.to.begin);
}

static String folds_of(const String &p_path, const String &p_text) {
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text);
	String out;
	for (const LangFoldRange &r : lang_fold_ranges(**doc)) {
		const char *kind = r.kind == FOLD_ELEMENT ? "e" : (r.kind == FOLD_BLOCK ? "b" : "c");
		out += vformat("%s%d-%d ", kind, r.start_line, r.end_line);
	}
	return out.strip_edges();
}

// The text after toggling comments over the selection [begin, end) written as "[...]" (or a bar for a caret).
static String toggled(const String &p_path, const String &p_marked) {
	int begin = p_marked.find("[");
	int end = p_marked.find("]");
	String text = p_marked;
	if (begin >= 0) {
		text = p_marked.replace("[", "").replace("]", "");
		end -= 1;
	} else {
		begin = end = p_marked.find("|");
		text = p_marked.replace("|", "");
	}
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, text);
	const Vector<SourceEdit> edits = lang_toggle_comment(**doc, begin, end);
	return SourceText::apply_edits(text, edits);
}

// The text and caret after p_replacement typed over the selection [..] (or at the bar) in a tag name, "<plain>" when the editor would
// do it alone. The other tag of the pair follows.
static String renamed(const String &p_marked, const String &p_replacement) {
	int begin = p_marked.find("[");
	int end = p_marked.find("]");
	String text;
	if (begin >= 0) {
		text = p_marked.replace("[", "").replace("]", "");
		end -= 1;
	} else {
		begin = end = p_marked.find("|");
		text = p_marked.replace("|", "");
	}
	const Ref<LangDocument> doc = LangDocument::analyse("res://t.html", text);
	const LangTyped t = lang_replace_in_tag_name(**doc, begin, end, p_replacement);
	if (!t.handled) {
		return "<plain>";
	}
	return text_with_caret(SourceText::apply_edits(text, t.edits), t.caret);
}

// The text and caret after typing p_char at the bar (or over the selection [..]), "<plain>" when the editor would insert it itself.
static String typed(const String &p_path, const String &p_marked, char32_t p_char, bool p_pair = true) {
	int begin = p_marked.find("[");
	int end = p_marked.find("]");
	String text;
	if (begin >= 0) {
		text = p_marked.replace("[", "").replace("]", "");
		end -= 1;
	} else {
		begin = end = p_marked.find("|");
		text = p_marked.replace("|", "");
	}
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, text);
	const LangTyped t = lang_type_char(**doc, begin, end, p_char, p_pair);
	if (!t.handled) {
		return "<plain>";
	}
	const String result = SourceText::apply_edits(text, t.edits);
	if (t.selection_begin >= 0) {
		return result.substr(0, t.selection_begin) + "[" + result.substr(t.selection_begin, t.caret - t.selection_begin) + "]" + result.substr(t.caret);
	}
	return text_with_caret(result, t.caret);
}

static String entered(const String &p_marked, const String &p_unit = "\t") {
	int caret = 0;
	const Ref<LangDocument> doc = doc_with_caret("res://t.html", p_marked, caret);
	const LangTyped t = lang_enter(**doc, caret, p_unit);
	if (!t.handled) {
		return "<plain>";
	}
	return text_with_caret(SourceText::apply_edits(doc->get_text(), t.edits), t.caret);
}

// ---- Matching ----

TEST_CASE("[HtmlUI][EditorTools][Editing] matching: CSS brackets, before or after the caret, nested, in at-rules and functions") {
	CHECK_EQ(match_of("res://t.css", ".a { x: y }|"), String("bracket '}'@10 -> '{'@3"));
	CHECK_EQ(match_of("res://t.css", ".a |{ x: y }"), String("bracket '{'@3 -> '}'@10"));
	// A closer before the caret wins over an opener after it.
	CHECK_EQ(match_of("res://t.css", ".a { .b { } }|{"), String("bracket '}'@12 -> '{'@3"));
	CHECK_EQ(match_of("res://t.css", "@media (a) { .a { x: y|} }"), String("bracket '}'@22 -> '{'@16"));
	CHECK_EQ(match_of("res://t.css", ".a { width: calc(1px + (2px|)) }"), String("bracket ')'@27 -> '('@23"));
	CHECK_EQ(match_of("res://t.css", ".a { width: calc(1px + (2px))| }"), String("bracket ')'@28 -> '('@16"));
	CHECK_EQ(match_of("res://t.css", "a:not(.b|)"), String("bracket ')'@8 -> '('@5"));
	CHECK_EQ(match_of("res://t.css", "a[href|]"), String("bracket ']'@6 -> '['@1"));
	// Nothing next to the caret.
	CHECK_EQ(match_of("res://t.css", ".a| { x: y }"), String("none"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] matching: a pseudo-class before the brace, tabs in the block, and offsets that line up with the lines") {
	const String text = ".btn:active {\n\ttransform: translateY(1px);\n}\n";
	const Ref<LangDocument> doc = LangDocument::analyse("res://t.css", text);
	const LangMatch m = lang_find_match(**doc, text.find("}") + 1);
	REQUIRE(m.is_matched());
	CHECK_EQ(doc->get_text_in(m.from), String("}"));
	CHECK_EQ(doc->get_text_in(m.to), String("{"));
	CHECK_EQ(doc->get_lines().position_at(m.to.begin).line, 0);
	CHECK_EQ(doc->get_lines().position_at(m.to.begin).column, 12);
	CHECK_EQ(doc->get_lines().position_at(m.from.begin).line, 2);
}

TEST_CASE("[HtmlUI][EditorTools][Editing] matching: brackets in strings and comments are not brackets; an unmatched one says so") {
	// The brace in the string and the one in the comment are not part of the pair.
	CHECK_EQ(match_of("res://t.css", ".a { content: \"}\"; }|"), String("bracket '}'@19 -> '{'@3"));
	CHECK_EQ(match_of("res://t.css", "/* { */ .a { }|"), String("bracket '}'@13 -> '{'@11"));
	CHECK_EQ(match_of("res://t.css", ".a |{ x: y"), String("bracket '{'@3 -> none"));
	CHECK_EQ(match_of("res://t.css", ".a { x: y }|}"), String("bracket '}'@10 -> '{'@3"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] matching: brackets of bind:, on: and {{ }} expressions, and the {{ }} pair itself") {
	CHECK_EQ(match_of("res://t.html", "<p bind:text=\"a[0] + f(1)|\">x</p>"), String("bracket ')'@24 -> '('@22"));
	CHECK_EQ(match_of("res://t.html", "<p bind:text=\"a|[0]\">x</p>"), String("bracket '['@15 -> ']'@17"));
	CHECK_EQ(match_of("res://t.html", "<p>|{{ x }}</p>"), String("bracket '{{'@3 -> '}}'@8"));
	CHECK_EQ(match_of("res://t.html", "<p>{{ x }}|</p>"), String("bracket '}}'@8 -> '{{'@3"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] matching: the names of a start tag and its end tag") {
	CHECK_EQ(match_of("res://t.html", "<d|iv><p>x</p></div>"), String("tag 'div'@1 -> 'div'@15"));
	CHECK_EQ(match_of("res://t.html", "<div><p>x</p></d|iv>"), String("tag 'div'@15 -> 'div'@1"));
	// The inner pair when the names repeat.
	CHECK_EQ(match_of("res://t.html", "<div><div>x</di|v></div>"), String("tag 'div'@13 -> 'div'@6"));
	// Next to the angle brackets, too.
	CHECK_EQ(match_of("res://t.html", "|<p>x</p>"), String("tag 'p'@1 -> 'p'@6"));
	// Void, self-closing and never closed elements have no partner to show.
	CHECK_EQ(match_of("res://t.html", "<b|r>"), String("none"));
	CHECK_EQ(match_of("res://t.html", "<ul><l|i>one<li>two</ul>"), String("none"));
	CHECK_EQ(match_of("res://t.html", "<p>te|xt</p>"), String("none"));
}

// ---- Folding ----

TEST_CASE("[HtmlUI][EditorTools][Editing] folding: elements, CSS blocks, at-rules and comments that span lines") {
	CHECK_EQ(folds_of("res://t.css", ".a {\n\tx: y;\n}\n/* one\n two */\n@media (a) {\n\t.b {\n\t\tx: y;\n\t}\n}\n.c { x: y }\n"), String("b0-2 c3-4 b5-9 b6-8"));
	CHECK_EQ(folds_of("res://t.html", "<div>\n\t<p>one</p>\n\t<ul>\n\t\t<li>a</li>\n\t</ul>\n</div>\n<!-- a\nb -->\n"), String("e0-5 e2-4 c6-7"));
	// A <style> block folds as an element and its rules as blocks, at the file's lines.
	CHECK_EQ(folds_of("res://t.html", "<style>\n.a {\n\tx: y;\n}\n</style>\n"), String("e0-4 b1-3"));
	// One line, nothing to fold; a rule that never closes is not a range.
	CHECK_EQ(folds_of("res://t.css", ".a { x: y }\n.b {\n x: y;\n"), String(""));
}

// ---- Comments ----

TEST_CASE("[HtmlUI][EditorTools][Editing] comment toggle: HTML and CSS by region, line by line, and back") {
	CHECK_EQ(toggled("res://t.css", ".a { |x: y }"), String("/* .a { x: y } */"));
	CHECK_EQ(toggled("res://t.css", "/* .a { |x: y } */"), String(".a { x: y }"));
	CHECK_EQ(toggled("res://t.html", "<div>|x</div>"), String("<!-- <div>x</div> -->"));
	CHECK_EQ(toggled("res://t.html", "<!-- <div>|x</div> -->"), String("<div>x</div>"));
	// Indentation stays where it is; every selected line is commented on its own, blank ones are left.
	CHECK_EQ(toggled("res://t.css", "[.a {\n\tx: y;\n\n}]"), String("/* .a { */\n\t/* x: y; */\n\n/* } */"));
	CHECK_EQ(toggled("res://t.css", "[/* .a { */\n\t/* x: y; */\n\n/* } */]"), String(".a {\n\tx: y;\n\n}"));
	// Mixed lines are commented; the one that already is stays as it is (comments do not nest in CSS).
	CHECK_EQ(toggled("res://t.css", "[.a {\n/* x: y; */\n}]"), String("/* .a { */\n/* x: y; */\n/* } */"));
	// A selection that ends at the start of a line does not take that line.
	CHECK_EQ(toggled("res://t.css", "[.a {\n]x: y;"), String("/* .a { */\nx: y;"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] comment toggle: the region decides, and a multi-line comment is taken off whole") {
	// <style> and style="" are CSS; the markup around them is HTML.
	CHECK_EQ(toggled("res://t.html", "<style>\n.a { |x: y }\n</style>"), String("<style>\n/* .a { x: y } */\n</style>"));
	CHECK_EQ(toggled("res://t.html", "<style>\n|.a { x: y }\n</style>"), String("<style>\n/* .a { x: y } */\n</style>"));
	CHECK_EQ(toggled("res://t.html", "|<style>\n.a { x: y }\n</style>"), String("<!-- <style> -->\n.a { x: y }\n</style>"));
	// A script is not ours.
	CHECK_EQ(toggled("res://t.html", "<script>\nfunc f():\n\t|pass\n</script>"), String("<script>\nfunc f():\n\tpass\n</script>"));
	// The caret inside a comment that spans lines takes that comment's delimiters off.
	CHECK_EQ(toggled("res://t.css", "/* one\n t|wo\n three */\n.a { }"), String("one\n two\n three\n.a { }"));
	CHECK_EQ(toggled("res://t.html", "<!-- one\n t|wo -->\n<p>x</p>"), String("one\n two\n<p>x</p>"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] comment toggle: an offset follows the edits") {
	Vector<SourceEdit> edits;
	edits.push_back(SourceEdit(2, 2, "/* "));
	edits.push_back(SourceEdit(8, 8, " */"));
	edits.push_back(SourceEdit(12, 14, ""));
	CHECK_EQ(lang_map_offset(edits, 1, true), 1);
	CHECK_EQ(lang_map_offset(edits, 2, false), 2);
	CHECK_EQ(lang_map_offset(edits, 2, true), 5);
	CHECK_EQ(lang_map_offset(edits, 9, true), 15);
	CHECK_EQ(lang_map_offset(edits, 20, true), 24);
}

TEST_CASE("[HtmlUI][EditorTools][Editing] matching: the quotes of an attribute value, a CSS string and an expression string") {
	// Next to a closing quote it is the opening one that answers, next to an opening quote the closing one.
	CHECK_EQ(match_of("res://t.html", "<a href=\"x\"|>y</a>"), String("quote '\"'@10 -> '\"'@8"));
	CHECK_EQ(match_of("res://t.html", "<a href=|\"x\">y</a>"), String("quote '\"'@8 -> '\"'@10"));
	CHECK_EQ(match_of("res://t.html", "<a href='x'|>y</a>"), String("quote '''@10 -> '''@8"));
	CHECK_EQ(match_of("res://t.html", "<p class=\"a b\"|>y</p>"), String("quote '\"'@13 -> '\"'@9"));
	CHECK_EQ(match_of("res://t.css", ".a { content: |\"x\" }"), String("quote '\"'@14 -> '\"'@16"));
	CHECK_EQ(match_of("res://t.css", ".a { content: 'x'| }"), String("quote '''@16 -> '''@14"));
	// The string of an expression inside the quotes of its attribute: the caret between the two closers goes with the nearer.
	CHECK_EQ(match_of("res://t.html", "<p bind:text=\"'a'|\">y</p>"), String("quote '''@16 -> '''@14"));
	// A string that is never closed has no partner, and a quote inside a string, in text or in a comment is none.
	CHECK_EQ(match_of("res://t.css", ".a { content: |\"x }"), String("quote '\"'@14 -> none"));
	CHECK_EQ(match_of("res://t.html", "<p>it'|s</p>"), String("none"));
	CHECK_EQ(match_of("res://t.css", "/* \"x\"| */"), String("none"));
	CHECK_EQ(match_of("res://t.css", ".a { content: \"it'|s\" }"), String("none"));
	// A bracket in a tag still answers first, and the tag name when no quote is near.
	CHECK_EQ(match_of("res://t.html", "<p on:click=\"go(|)\">y</p>"), String("bracket '('@15 -> ')'@16"));
	CHECK_EQ(match_of("res://t.html", "<di|v class=\"a\">y</div>"), String("tag 'div'@1 -> 'div'@18"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] folding: the ranges of a document that is behind follow the lines typed since") {
	const Ref<LangDocument> doc = LangDocument::analyse("res://t.css", ".a {\n\tx: y;\n}\n.b {\n\tx: y;\n}\n");
	const Vector<LangFoldRange> ranges = lang_fold_ranges(**doc);
	REQUIRE_EQ(ranges.size(), 2);
	const auto show = [](const Vector<LangFoldRange> &p_ranges) {
		String out;
		for (const LangFoldRange &r : p_ranges) {
			out += vformat("%d-%d ", r.start_line, r.end_line);
		}
		return out.strip_edges();
	};
	CHECK_EQ(show(lang_shift_fold_ranges(ranges, Vector<int>())), String("0-2 3-5"));
	// A line typed above, between two rules, inside a rule.
	CHECK_EQ(show(lang_shift_fold_ranges(ranges, Vector<int>{ -1, 0, 1, 2, 3, 4, 5 })), String("1-3 4-6"));
	CHECK_EQ(show(lang_shift_fold_ranges(ranges, Vector<int>{ 0, 1, 2, -1, 3, 4, 5 })), String("0-2 4-6"));
	CHECK_EQ(show(lang_shift_fold_ranges(ranges, Vector<int>{ 0, 1, -1, 2, 3, 4, 5 })), String("0-3 4-6"));
	// A range that lost an end waits for the analysis, and a line split in two keeps its first part as the start and its last as the end.
	CHECK_EQ(show(lang_shift_fold_ranges(ranges, Vector<int>{ 0, 1, 3, 4, 5 })), String("2-4"));
	CHECK_EQ(show(lang_shift_fold_ranges(ranges, Vector<int>{ 0, 0, 1, 2, 3, 4, 5, 5 })), String("0-3 4-7"));
	// ... unless one of the two is empty: then the range stays with the code (Enter at the start of a line, Enter at the end of one).
	CHECK_EQ(show(lang_shift_fold_ranges(ranges, Vector<int>{ 0, 0, 1, 2, 3, 4, 5 }, Vector<bool>{ true, false, false, false, false, false, false })), String("1-3 4-6"));
	CHECK_EQ(show(lang_shift_fold_ranges(ranges, Vector<int>{ 0, 0, 1, 2, 3, 4, 5 }, Vector<bool>{ false, true, false, false, false, false, false })), String("0-3 4-6"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] comment toggle: a close inside a line is written escaped, and back") {
	// The comment already in the line would end the new one at its own `*/`.
	CHECK_EQ(toggled("res://t.css", "[.a { color: red; } /* note */\n.b { x: y }]"), String("/* .a { color: red; } /* note *\\/ */\n/* .b { x: y } */"));
	CHECK_EQ(toggled("res://t.css", "[/* .a { color: red; } /* note *\\/ */\n/* .b { x: y } */]"), String(".a { color: red; } /* note */\n.b { x: y }"));
	CHECK_EQ(toggled("res://t.css", "[/* x */ .a { }]"), String("/* /* x *\\/ .a { } */"));
	CHECK_EQ(toggled("res://t.css", "[/* /* x *\\/ .a { } */]"), String("/* x */ .a { }"));
	CHECK_EQ(toggled("res://t.html", "[<p>a</p> <!-- b -->]"), String("<!-- <p>a</p> <!-- b --&gt; -->"));
	CHECK_EQ(toggled("res://t.html", "[<!-- <p>a</p> <!-- b --&gt; -->]"), String("<p>a</p> <!-- b -->"));
	// A caret in the line toggles that line the same way.
	CHECK_EQ(toggled("res://t.css", ".a { |x: y; } /* z */"), String("/* .a { x: y; } /* z *\\/ */"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] comment toggle: a selection that enters or leaves a comment of several lines") {
	// The selection starts inside the comment and ends after it: the comment stays whole, the code after it is commented.
	CHECK_EQ(toggled("res://t.css", "/* one\nt[wo */ .a { x: y }\n.b { }]"), String("/* one\ntwo */ /* .a { x: y } */\n/* .b { } */"));
	// It starts before the comment and ends inside it: the code before the comment is commented, the comment is not touched.
	CHECK_EQ(toggled("res://t.css", "[.a { x: y } /* one\ntw]o */\n.b { }"), String("/* .a { x: y } */ /* one\ntwo */\n.b { }"));
	// A comment of several lines the selection holds whole is taken off as one, and with code beside it the code is commented.
	CHECK_EQ(toggled("res://t.css", "[/* one\ntwo */]"), String("one\ntwo"));
	CHECK_EQ(toggled("res://t.css", "[.a {\n/* one\ntwo */\n}]"), String("/* .a { */\n/* one\ntwo */\n/* } */"));
	// Lines wholly inside a comment the selection only touches are the comment's: its delimiters go.
	CHECK_EQ(toggled("res://t.css", "/* one\n[two\nthree]\nfour */"), String("one\ntwo\nthree\nfour"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] tag pairs: typing in a start or end tag name renames the other one") {
	CHECK_EQ(renamed("<div|>x</div>", "s"), String("<divs|>x</divs>"));
	CHECK_EQ(renamed("<div>x</div|>", "s"), String("<divs>x</divs|>"));
	CHECK_EQ(renamed("<|div>x</div>", "x"), String("<x|div>x</xdiv>"));
	CHECK_EQ(renamed("<di|v>x</div>", "z"), String("<diz|v>x</dizv>"));
	// A deletion, and a selection typed over.
	CHECK_EQ(renamed("<di[v]>x</div>", ""), String("<di|>x</di>"));
	CHECK_EQ(renamed("<[div]>x</div>", "p"), String("<p|>x</p>"));
	CHECK_EQ(renamed("<ul>\n\t<li|>a</li>\n</ul>", "x"), String("<ul>\n\t<lix|>a</lix>\n</ul>"));
	CHECK_EQ(renamed("<my-card|>a</my-card>", "s"), String("<my-cards|>a</my-cards>"));
	// The caret comes out where the text is, with the partner before it too.
	CHECK_EQ(renamed("<p>a</p|>", "r"), String("<pr>a</pr|>"));
	// Not a name: a space, an attribute, the text, a tag with no end tag or a void one, and a name that would be empty.
	CHECK_EQ(renamed("<div|>x</div>", " "), String("<plain>"));
	CHECK_EQ(renamed("<div cla|ss=\"a\">x</div>", "z"), String("<plain>"));
	CHECK_EQ(renamed("<div>x|</div>", "z"), String("<plain>"));
	CHECK_EQ(renamed("<div|>x", "s"), String("<plain>"));
	CHECK_EQ(renamed("<br|>", "s"), String("<plain>"));
	CHECK_EQ(renamed("<[d]>x</d>", ""), String("<plain>"));
	// A selection that reaches out of the name is the editor's own.
	CHECK_EQ(renamed("<di[v>x</di]v>", "s"), String("<plain>"));
}

// The tokens of a <script> body as "kind:text" words.
static String script_words(const String &p_html) {
	const Ref<LangDocument> doc = LangDocument::analyse("res://t.html", p_html);
	String out;
	for (const LangToken &t : doc->get_tokens()) {
		const String kind = lang_token_kind_name(t.kind);
		if (kind.begins_with("script.")) {
			out += (out.is_empty() ? "" : " ") + kind.substr(7) + ":" + doc->get_text_in(t.range());
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][EditorTools][Editing] script bodies: JavaScript and JSON are coloured by word, any other type is plain") {
	CHECK_EQ(script_words("<script>const a = \"x\"; // note\n</script>"), String("keyword:const text:a punct:= string:\"x\" punct:; comment:// note"));
	CHECK_EQ(script_words("<script>/* one\ntwo */ f(1.5e+3, 0x1F, 'q', `t\n${a}`);</script>"), String("comment:/* one\ntwo */ text:f punct:( number:1.5e+3 punct:, number:0x1F punct:, string:'q' punct:, string:`t\n${a}` punct:) punct:;"));
	CHECK_EQ(script_words("<script>if (a >= b && !c) { return a / 2; }</script>"), String("keyword:if punct:( text:a punct:>= text:b punct:&& punct:! text:c punct:) punct:{ keyword:return text:a punct:/ number:2 punct:; punct:}"));
	CHECK_EQ(script_words("<script type=\"module\">import x from './x.js';</script>"), String("keyword:import text:x keyword:from string:'./x.js' punct:;"));
	CHECK_EQ(script_words("<script type=\"application/json\" id=\"html-sample-model\">{\"a\": [1, true, null, \"b\\\"c\"]}</script>"), String("punct:{ string:\"a\" punct:: punct:[ number:1 punct:, keyword:true punct:, keyword:null punct:, string:\"b\\\"c\" punct:] punct:}"));
	// JSON has three keywords, not JavaScript's.
	CHECK_EQ(script_words("<script type=\"application/json\">[return, false]</script>"), String("punct:[ text:return punct:, keyword:false punct:]"));
	// A type the engine knows nothing of is one plain run; a script with no text has no token.
	CHECK_EQ(script_words("<script type=\"text/template\">if (a) { b }</script>"), String("text:if (a) { b }"));
	CHECK_EQ(script_words("<script></script>"), String(""));
	// An unterminated string or comment ends with the line or the body, and does not take the tag with it.
	CHECK_EQ(script_words("<script>var a = 'oops\nvar b;</script><p>x</p>"), String("keyword:var text:a punct:= string:'oops keyword:var text:b punct:;"));
	CHECK_EQ(script_words("<script>a /* open</script><p>x</p>"), String("text:a comment:/* open"));
}

// ---- Typing ----

TEST_CASE("[HtmlUI][EditorTools][Editing] typing: > closes the tag being typed, except for void, closed and self-closing ones") {
	CHECK_EQ(typed("res://t.html", "<div|", '>'), String("<div>|</div>"));
	CHECK_EQ(typed("res://t.html", "<div class=\"a\"|", '>'), String("<div class=\"a\">|</div>"));
	CHECK_EQ(typed("res://t.html", "<DIV|", '>'), String("<DIV>|</DIV>"));
	CHECK_EQ(typed("res://t.html", "<ul>\n\t<li|\n</ul>", '>'), String("<ul>\n\t<li>|</li>\n</ul>"));
	CHECK_EQ(typed("res://t.html", "<br|", '>'), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<img src=\"a.png\"|", '>'), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<br /|", '>'), String("<plain>"));
	// Its end tag is there already; the user is typing over a tag that was complete; or the setting is off.
	CHECK_EQ(typed("res://t.html", "<div|></div>", '>'), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<div class=\"a|\"></div>", '>'), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<div|", '>', false), String("<plain>"));
	// In text, in a comment, and in CSS a > is a character.
	CHECK_EQ(typed("res://t.html", "<p>1 |</p>", '>'), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<style>a |</style>", '>'), String("<plain>"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] typing: </ names the innermost element still open") {
	CHECK_EQ(typed("res://t.html", "<div><p>x<|", '/'), String("<div><p>x</p>|"));
	CHECK_EQ(typed("res://t.html", "<div>\n\t<span>x<|\n</div>", '/'), String("<div>\n\t<span>x</span>|\n</div>"));
	// On a line of its own, the end tag lines up with its start tag.
	CHECK_EQ(typed("res://t.html", "<div>\n\t<ul>\n\t\t<li>a</li>\n\t\t<|\n\t</ul>\n</div>", '/'), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<div>\n\t<ul>\n\t\t<li>a</li>\n\t\t<|", '/'), String("<div>\n\t<ul>\n\t\t<li>a</li>\n\t</ul>|"));
	// The element the caret is in has its end tag already (the one > added): nothing to close, though the lone < makes a mess of
	// what follows it. An outer element that is closed is not offered either.
	CHECK_EQ(typed("res://t.html", "<main>\n\t<h1>Inventory</h1>\n\t<ul>\n\t\t<li>Sword<|</li>\n\t</ul>\n</main>", '/'), String("<plain>"));
	// Nothing is open, or it is not a tag.
	CHECK_EQ(typed("res://t.html", "<p>x</p>\n<|", '/'), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "a <|", '/'), String("<plain>"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] typing: = after an attribute name and quotes in tags") {
	CHECK_EQ(typed("res://t.html", "<div class|", '='), String("<div class=\"|\""));
	CHECK_EQ(typed("res://t.html", "<div bind:text|>", '='), String("<div bind:text=\"|\">"));
	CHECK_EQ(typed("res://t.html", "<div |", '='), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<div class|=\"a\">", '='), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<div class=|", '"'), String("<div class=\"|\""));
	CHECK_EQ(typed("res://t.html", "<div class=|>", '\''), String("<div class='|'>"));
	// Typing the closing quote of a value that is there already steps over it; other quotes inside it are text.
	CHECK_EQ(typed("res://t.html", "<div class=\"a|\">", '"'), String("<div class=\"a\"|>"));
	CHECK_EQ(typed("res://t.html", "<div title=\"it|\">", '\''), String("<plain>"));
	// In text there is no pairing: an apostrophe is an apostrophe.
	CHECK_EQ(typed("res://t.html", "<p>it|</p>", '\''), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<p>say |</p>", '"'), String("<plain>"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] typing: brackets and quotes in CSS and expressions pair, step over, and surround") {
	CHECK_EQ(typed("res://t.css", ".a |", '{'), String(".a {|}"));
	CHECK_EQ(typed("res://t.css", ".a { width: calc|", '('), String(".a { width: calc(|)"));
	CHECK_EQ(typed("res://t.css", "a|", '['), String("a[|]"));
	// Before a word the bracket stands alone.
	CHECK_EQ(typed("res://t.css", ".a { x: |y }", '('), String("<plain>"));
	CHECK_EQ(typed("res://t.css", ".a { x: |}", '('), String(".a { x: (|)}"));
	// A closer typed over the one that closes the bracket is a step.
	CHECK_EQ(typed("res://t.css", ".a { width: calc(1px|) }", ')'), String(".a { width: calc(1px)| }"));
	CHECK_EQ(typed("res://t.css", ".a {|}", '}'), String(".a {}|"));
	// A closer with no opener is a character.
	CHECK_EQ(typed("res://t.css", "a|)", ')'), String("<plain>"));
	// Quotes: a pair at a value, a step over the closing one, text inside a string and in a comment.
	CHECK_EQ(typed("res://t.css", ".a { font-family: |}", '"'), String(".a { font-family: \"|\"}"));
	CHECK_EQ(typed("res://t.css", ".a { content: \"x|\" }", '"'), String(".a { content: \"x\"| }"));
	CHECK_EQ(typed("res://t.css", ".a { content: \"x|\" }", '\''), String("<plain>"));
	CHECK_EQ(typed("res://t.css", "/* it|", '\''), String("<plain>"));
	CHECK_EQ(typed("res://t.css", "/* a (|", '('), String("<plain>"));
	// A selection is surrounded and stays selected.
	CHECK_EQ(typed("res://t.css", ".a { content: [x] }", '"'), String(".a { content: \"[x]\" }"));
	CHECK_EQ(typed("res://t.css", ".a { width: [1px + 2px] }", '('), String(".a { width: ([1px + 2px]) }"));
	// Expressions in attributes.
	CHECK_EQ(typed("res://t.html", "<p bind:text=\"f|\">x</p>", '('), String("<p bind:text=\"f(|)\">x</p>"));
	CHECK_EQ(typed("res://t.html", "<p bind:text=\"f(1|)\">x</p>", ')'), String("<p bind:text=\"f(1)|\">x</p>"));
	CHECK_EQ(typed("res://t.html", "<p bind:text=\"a == |\">x</p>", '\''), String("<p bind:text=\"a == '|'\">x</p>"));
	// And in a <style> element, not around it.
	CHECK_EQ(typed("res://t.html", "<style>\n.a |\n</style>", '{'), String("<style>\n.a {|}\n</style>"));
	CHECK_EQ(typed("res://t.html", "<p>a |</p>", '('), String("<plain>"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] typing: {{ opens an interpolation in text and steps over its }}") {
	CHECK_EQ(typed("res://t.html", "<p>{|</p>", '{'), String("<p>{{|}}</p>"));
	CHECK_EQ(typed("res://t.html", "<p>|</p>", '{'), String("<plain>"));
	CHECK_EQ(typed("res://t.html", "<p>{{ a |}}</p>", '}'), String("<p>{{ a }|}</p>"));
	CHECK_EQ(typed("res://t.html", "<p>{{ a }|}</p>", '}'), String("<p>{{ a }}|</p>"));
}

TEST_CASE("[HtmlUI][EditorTools][Editing] Enter: one level in after a start tag, and the three line form between a tag pair") {
	CHECK_EQ(entered("<div>|</div>"), String("<div>\n\t|\n</div>"));
	CHECK_EQ(entered("<ul>\n\t<li>|</li>\n</ul>"), String("<ul>\n\t<li>\n\t\t|\n\t</li>\n</ul>"));
	CHECK_EQ(entered("<div>|hello</div>"), String("<div>\n\t|hello</div>"));
	CHECK_EQ(entered("<div>\n  <p class=\"a\">|", "  "), String("<div>\n  <p class=\"a\">\n    |"));
	// The indentation is that of the line the tag starts on, even when the tag runs over several lines.
	CHECK_EQ(entered("<div>\n\t<p\n\t\tclass=\"a\">|</p>\n</div>"), String("<div>\n\t<p\n\t\tclass=\"a\">\n\t\t|\n\t</p>\n</div>"));
	// Void and self-closing tags, and everything that is not the end of a start tag.
	CHECK_EQ(entered("<br>|"), String("<plain>"));
	CHECK_EQ(entered("<div />|"), String("<plain>"));
	CHECK_EQ(entered("<p>x|</p>"), String("<plain>"));
	CHECK_EQ(entered("|<p>x</p>"), String("<plain>"));
}

// ---- The editor component ----

static Color color_at(CodeEdit *p_edit, int p_line, int p_column) {
	const Dictionary colors = p_edit->get_syntax_highlighter()->get_line_syntax_highlighting(p_line);
	Color color;
	for (int i = 0; i < colors.size(); i++) {
		const int column = colors.get_key_at_index(i);
		if (column > p_column) {
			break;
		}
		color = Dictionary(colors.get_value_at_index(i))["color"];
	}
	return color;
}

static Color color_of(const String &p_text, int p_line, const String &p_needle, const String &p_path, CodeEdit *p_edit) {
	const int column = p_text.split("\n")[p_line].find(p_needle);
	REQUIRE(column >= 0);
	return color_at(p_edit, p_line, column);
}

static CodeEdit *make_edit(const String &p_path, const String &p_text) {
	CodeEdit *edit = memnew(CodeEdit);
	HtmlCodeEditor::attach(edit, p_path);
	edit->set_text(p_text);
	return edit;
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] highlighting: each region gets the colours of its own language") {
	const String page =
			"<div class=\"card\" id=\"main\" bind:text=\"score + 1\" on:click=\"_on_pick\">{{ name }}</div>\n"
			"<!-- note -->\n"
			"<p style=\"color: #fff; margin: 4px\">x</p>\n"
			"<style>\n"
			".btn:hover { color: var(--ink); width: calc(1px + 2px) }\n"
			"</style>\n";
	CodeEdit *edit = make_edit("res://page.html", page);
	Ref<HtmlCodeHighlighter> h = edit->get_syntax_highlighter();
	REQUIRE(h.is_valid());
	const Color text = h->get_token_color(TOKEN_HTML_TEXT);

	// Markup.
	CHECK_EQ(color_of(page, 0, "div", "", edit), h->get_token_color(TOKEN_HTML_TAG_NAME));
	CHECK_EQ(color_of(page, 0, "id=", "", edit), h->get_token_color(TOKEN_HTML_ATTRIBUTE_NAME));
	CHECK_EQ(color_of(page, 0, "\"main\"", "", edit), h->get_token_color(TOKEN_HTML_ATTRIBUTE_VALUE));
	CHECK_EQ(color_of(page, 0, "card", "", edit), h->get_token_color(TOKEN_HTML_CLASS_NAME));
	CHECK_EQ(color_of(page, 0, "bind:text", "", edit), h->get_token_color(TOKEN_HTML_BIND_NAME));
	CHECK_EQ(color_of(page, 0, "on:click", "", edit), h->get_token_color(TOKEN_HTML_ON_NAME));
	// Expressions in a binding and in an interpolation.
	CHECK_EQ(color_of(page, 0, "1\" on", "", edit), h->get_token_color(TOKEN_EXPR_NUMBER));
	CHECK_EQ(color_of(page, 0, "{{", "", edit), h->get_token_color(TOKEN_EXPR_DELIMITER));
	CHECK_EQ(color_of(page, 0, "name", "", edit), h->get_token_color(TOKEN_EXPR_IDENT));
	CHECK_EQ(color_of(page, 1, "note", "", edit), h->get_token_color(TOKEN_HTML_COMMENT));
	// CSS in style="" and in <style>.
	CHECK_EQ(color_of(page, 2, "color", "", edit), h->get_token_color(TOKEN_CSS_PROPERTY));
	CHECK_EQ(color_of(page, 2, "#fff", "", edit), h->get_token_color(TOKEN_CSS_VALUE_COLOR));
	CHECK_EQ(color_of(page, 2, "4px", "", edit), h->get_token_color(TOKEN_CSS_VALUE_NUMBER));
	CHECK_EQ(color_of(page, 4, ".btn", "", edit), h->get_token_color(TOKEN_CSS_SELECTOR_CLASS));
	CHECK_EQ(color_of(page, 4, ":hover", "", edit), h->get_token_color(TOKEN_CSS_SELECTOR_PSEUDO));
	CHECK_EQ(color_of(page, 4, "--ink", "", edit), h->get_token_color(TOKEN_CSS_VAR_NAME));
	CHECK_EQ(color_of(page, 4, "calc(", "", edit), h->get_token_color(TOKEN_CSS_VALUE_FUNCTION));
	// The kinds are told apart by colour: a tag, an attribute, a value, a comment and plain text are five different colours.
	Vector<Color> distinct = { h->get_token_color(TOKEN_HTML_TAG_NAME), h->get_token_color(TOKEN_HTML_ATTRIBUTE_NAME), h->get_token_color(TOKEN_HTML_ATTRIBUTE_VALUE), h->get_token_color(TOKEN_HTML_COMMENT), text };
	for (int i = 0; i < distinct.size(); i++) {
		for (int j = i + 1; j < distinct.size(); j++) {
			CHECK_NE(distinct[i], distinct[j]);
		}
	}
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] highlighting: a .css file, and a file the editor has no language for") {
	const String sheet = "/* c */\n.a:hover > #b { margin: -1px; color: red !important }\n@media (min-width: 600px) { .x { } }\n";
	CodeEdit *edit = make_edit("res://t.css", sheet);
	Ref<HtmlCodeHighlighter> h = edit->get_syntax_highlighter();
	CHECK_EQ(color_of(sheet, 0, "c */", "", edit), h->get_token_color(TOKEN_CSS_COMMENT));
	CHECK_EQ(color_of(sheet, 1, "#b", "", edit), h->get_token_color(TOKEN_CSS_SELECTOR_ID));
	CHECK_EQ(color_of(sheet, 1, "margin", "", edit), h->get_token_color(TOKEN_CSS_PROPERTY));
	CHECK_EQ(color_of(sheet, 1, "!important", "", edit), h->get_token_color(TOKEN_CSS_IMPORTANT));
	CHECK_EQ(color_of(sheet, 2, "@media", "", edit), h->get_token_color(TOKEN_CSS_AT_KEYWORD));
	// Not the colour of plain text: the table is read from the settings, so this is what a flat table would fail.
	for (const char *word : { "#b", "margin", "!important", "@media" }) {
		CHECK_NE(color_of(sheet, sheet.split("\n")[1].contains(word) ? 1 : 2, word, "", edit), h->get_token_color(TOKEN_HTML_TEXT));
	}
	memdelete(edit);

	// An unknown extension is plain text: the highlighter paints nothing.
	CodeEdit *plain = make_edit("res://t.txt", "<div class=\"a\">");
	CHECK_EQ(plain->get_syntax_highlighter()->get_line_syntax_highlighting(0).size(), 0);
	HtmlCodeEditor *plain_editor = HtmlCodeEditor::get_for(plain);
	REQUIRE(plain_editor);
	CHECK_FALSE(plain_editor->is_active());
	memdelete(plain);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] the document follows typing: lines shift at once, the new analysis replaces them") {
	const String page = "<div>\n<p class=\"a\">x</p>\n<p>y</p>\n</div>\n";
	CodeEdit *edit = make_edit("res://page.html", page);
	SceneTree::get_singleton()->get_root()->add_child(edit); // The text's changed signal comes only to a node in the tree.
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	REQUIRE(editor);
	Ref<HtmlCodeHighlighter> h = edit->get_syntax_highlighter();
	CHECK(editor->is_document_current());
	const Color tag = h->get_token_color(TOKEN_HTML_TAG_NAME);
	const Color klass = h->get_token_color(TOKEN_HTML_CLASS_NAME);
	REQUIRE_EQ(color_at(edit, 1, 1), tag);

	// A line typed above: the document is a change behind, but line 2 still shows what was line 1.
	edit->insert_text("\n", 0, 5);
	CHECK_FALSE(editor->is_document_current());
	CHECK_EQ(editor->get_document_line(2), 1);
	CHECK_EQ(editor->get_document_line(1), 0); // The line typed holds what followed the caret on line 0.
	CHECK_EQ(color_at(edit, 2, 1), tag);
	CHECK_EQ(color_at(edit, 2, 10), klass);
	CHECK_EQ(editor->get_document_line(4), 3);

	// The worker's result arrives with the next frame and is exactly the text.
	for (int i = 0; i < 400 && !editor->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK(editor->is_document_current());
	CHECK_EQ(editor->get_document_line(2), 2);
	CHECK_EQ(editor->get_document()->get_text(), edit->get_text());
	CHECK_EQ(color_at(edit, 2, 1), tag);

	// A line removed: the lines below move up.
	edit->remove_text(0, 5, 1, 0);
	CHECK_EQ(editor->get_document_line(1), 2);
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] folding: the editor folds the language's ranges, through the closing line") {
	const String sheet = ".a {\n\tx: y;\n}\n.b {\n\t.c {\n\t\tx: y;\n\t}\n}\n/* one\ntwo */\n";
	CodeEdit *edit = make_edit("res://t.css", sheet);
	edit->set_line_folding_enabled(true);
	CHECK(edit->can_fold_line(0));
	CHECK_FALSE(edit->can_fold_line(1));
	CHECK(edit->can_fold_line(3));
	CHECK(edit->can_fold_line(4));
	CHECK(edit->can_fold_line(8));
	// An indentation rule would stop at the last indented line and leave the closing brace; the language's folds hide it.
	edit->fold_line(0);
	CHECK(edit->is_line_folded(0));
	CHECK_EQ(edit->get_visible_line_count_in_range(0, 2), 1);
	edit->fold_line(3);
	CHECK(edit->is_line_folded(3));
	CHECK_EQ(edit->get_visible_line_count_in_range(3, 7), 1);
	edit->unfold_all_lines();
	edit->fold_line(4);
	CHECK(edit->is_line_folded(4));
	CHECK_EQ(edit->get_visible_line_count_in_range(4, 6), 1); // Lines 5 and 6 are hidden with the .c block's closer.
	CHECK_EQ(edit->get_visible_line_count_in_range(3, 7), 3);
	memdelete(edit);
}

// ---- Keys, through the real text edit ----

static void send_char(char32_t p_char) {
	Ref<InputEventKey> event;
	event.instantiate();
	event->set_keycode((Key)p_char);
	event->set_unicode(p_char);
	event->set_pressed(true);
	((DisplayServerMock *)(DisplayServer::get_singleton()))->simulate_event(event);
	MessageQueue::get_singleton()->flush();
}

static void send_key(Key p_key) {
	Ref<InputEventKey> event;
	event.instantiate();
	event->set_keycode(p_key);
	event->set_pressed(true);
	((DisplayServerMock *)(DisplayServer::get_singleton()))->simulate_event(event);
	MessageQueue::get_singleton()->flush();
}

static void send_text(const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		send_char(p_text[i]);
	}
}

static CodeEdit *make_focused_edit(const String &p_path, const String &p_text) {
	CodeEdit *edit = memnew(CodeEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_auto_brace_completion_enabled(true);
	edit->set_auto_indent_enabled(true);
	HtmlCodeEditor::attach(edit, p_path);
	edit->set_text(p_text);
	edit->grab_focus();
	return edit;
}

static String edit_text(CodeEdit *p_edit) {
	return text_with_caret(p_edit->get_text(), 0).substr(1);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] typing a page: tags close, quotes pair, Enter indents, </ completes") {
	CodeEdit *edit = make_focused_edit("res://page.html", "");
	send_text("<div class");
	send_char('=');
	CHECK_EQ(edit->get_text(), String("<div class=\"\""));
	send_text("card");
	send_char('"'); // Over the closing quote.
	CHECK_EQ(edit->get_text(), String("<div class=\"card\""));
	send_char('>');
	CHECK_EQ(edit->get_text(), String("<div class=\"card\"></div>"));
	CHECK_EQ(edit->get_caret_column(), 18);
	SEND_GUI_ACTION("ui_text_newline");
	CHECK_EQ(edit->get_text(), String("<div class=\"card\">\n\t\n</div>"));
	CHECK_EQ(edit->get_caret_line(), 1);
	CHECK_EQ(edit->get_caret_column(), 1);
	send_text("<ul>");
	CHECK_EQ(edit->get_text(), String("<div class=\"card\">\n\t<ul></ul>\n</div>"));
	SEND_GUI_ACTION("ui_text_newline");
	send_text("<li>one");
	CHECK_EQ(edit->get_text(), String("<div class=\"card\">\n\t<ul>\n\t\t<li>one</li>\n\t</ul>\n</div>"));
	// An apostrophe in text is just one.
	send_text(" isn't");
	CHECK_EQ(edit_text(edit).split("\n")[2], String("\t\t<li>one isn't</li>"));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] typing a nested list, end of line to end of line") {
	CodeEdit *edit = make_focused_edit("res://page.html", "");
	send_text("<main class");
	send_char('=');
	send_text("page");
	send_char('"');
	send_char('>');
	SEND_GUI_ACTION("ui_text_newline");
	send_text("<h1>Inventory");
	send_key(Key::END);
	SEND_GUI_ACTION("ui_text_newline");
	send_text("<ul class");
	send_char('=');
	send_text("items");
	send_char('"');
	send_char('>');
	SEND_GUI_ACTION("ui_text_newline");
	send_text("<li>Sword");
	send_key(Key::END);
	SEND_GUI_ACTION("ui_text_newline");
	send_text("<li>Shield");
	CHECK_EQ(edit->get_text(), String("<main class=\"page\">\n\t<h1>Inventory</h1>\n\t<ul class=\"items\">\n\t\t<li>Sword</li>\n\t\t<li>Shield</li>\n\t</ul>\n</main>"));
	// Typing </ where the end tag is not there yet completes it: the line is a start tag with no end.
	edit->select_all();
	edit->delete_selection();
	send_text("<div>");
	edit->set_text("<div>\n\t<p>x");
	edit->set_caret_line(1);
	edit->set_caret_column(7);
	send_text("</");
	CHECK_EQ(edit->get_text(), String("<div>\n\t<p>x</p>"));
	send_key(Key::END);
	SEND_GUI_ACTION("ui_text_newline");
	send_text("</");
	CHECK_EQ(edit->get_text(), String("<div>\n\t<p>x</p>\n</div>"));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] typing: a closing tag added by > is one undo step with the >") {
	CodeEdit *edit = make_focused_edit("res://page.html", "");
	send_text("<p");
	send_char('>');
	CHECK_EQ(edit->get_text(), String("<p></p>"));
	edit->undo();
	CHECK_EQ(edit->get_text(), String("<p"));
	edit->redo();
	CHECK_EQ(edit->get_text(), String("<p></p>"));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] typing a stylesheet: braces pair and Enter opens the block") {
	CodeEdit *edit = make_focused_edit("res://t.css", "");
	send_text(".btn ");
	send_char('{');
	CHECK_EQ(edit->get_text(), String(".btn {}"));
	SEND_GUI_ACTION("ui_text_newline");
	CHECK_EQ(edit->get_text(), String(".btn {\n\t\n}"));
	CHECK_EQ(edit->get_caret_line(), 1);
	send_text("color: ");
	send_text("var(");
	CHECK_EQ(edit->get_line(1), String("\tcolor: var()"));
	send_text("--ink");
	send_char(')');
	CHECK_EQ(edit->get_line(1), String("\tcolor: var(--ink)"));
	CHECK_EQ(edit->get_caret_column(), 18);
	send_char(';');
	// A quote in a comment is a quote.
	SEND_GUI_ACTION("ui_text_newline");
	send_text("/* it");
	send_char('\'');
	CHECK_EQ(edit->get_line(2), String("\t/* it'"));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] commands: toggle comment keeps the selection, jump goes to the partner") {
	CodeEdit *edit = make_focused_edit("res://t.css", ".a {\n\tx: y;\n}\n");
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	edit->select(0, 0, 2, 1);
	editor->toggle_comment();
	CHECK_EQ(edit->get_text(), String("/* .a { */\n\t/* x: y; */\n/* } */\n"));
	CHECK(edit->has_selection());
	CHECK_EQ(edit->get_selection_from_line(), 0);
	CHECK_EQ(edit->get_selection_to_line(), 2);
	editor->toggle_comment();
	CHECK_EQ(edit->get_text(), String(".a {\n\tx: y;\n}\n"));
	// One undo step for the whole toggle.
	edit->undo();
	CHECK_EQ(edit->get_text(), String("/* .a { */\n\t/* x: y; */\n/* } */\n"));
	edit->undo();
	CHECK_EQ(edit->get_text(), String(".a {\n\tx: y;\n}\n"));

	edit->deselect();
	edit->set_caret_line(0);
	edit->set_caret_column(3);
	editor->jump_to_match();
	CHECK_EQ(edit->get_caret_line(), 2);
	CHECK_EQ(edit->get_caret_column(), 1);
	editor->jump_to_match();
	CHECK_EQ(edit->get_caret_line(), 0);
	CHECK_EQ(edit->get_caret_column(), 3);
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] commands: jump goes between the two quotes of a value") {
	CodeEdit *edit = make_focused_edit("res://t.html", "<a href=\"x\">y</a>");
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	edit->set_caret_line(0);
	edit->set_caret_column(8);
	editor->jump_to_match();
	CHECK_EQ(edit->get_caret_column(), 11);
	editor->jump_to_match();
	CHECK_EQ(edit->get_caret_column(), 8);
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] tag pairs: typing, Backspace and Delete in a name rename the other tag, in one undo step") {
	CodeEdit *edit = make_focused_edit("res://page.html", "<div>\n\tx\n</div>\n");
	edit->set_caret_line(0);
	edit->set_caret_column(4);
	send_text("s");
	CHECK_EQ(edit->get_text(), String("<divs>\n\tx\n</divs>\n"));
	CHECK_EQ(edit->get_caret_column(), 5);
	edit->undo();
	CHECK_EQ(edit->get_text(), String("<div>\n\tx\n</div>\n"));
	edit->redo();
	CHECK_EQ(edit->get_text(), String("<divs>\n\tx\n</divs>\n"));
	SEND_GUI_ACTION("ui_text_backspace");
	CHECK_EQ(edit->get_text(), String("<div>\n\tx\n</div>\n"));
	CHECK_EQ(edit->get_caret_column(), 4);

	// The end tag leads the start tag, Delete included, and the caret stays in the name it is in.
	edit->set_caret_line(2);
	edit->set_caret_column(2);
	SEND_GUI_ACTION("ui_text_delete");
	CHECK_EQ(edit->get_text(), String("<iv>\n\tx\n</iv>\n"));
	CHECK_EQ(edit->get_caret_line(), 2);
	CHECK_EQ(edit->get_caret_column(), 2);

	// Outside a name the editor types as it always did: a space ends the name, an attribute is no name, and the text is text.
	edit->set_text("<p>a</p>");
	edit->set_caret_line(0);
	edit->set_caret_column(2);
	send_text(" x");
	CHECK_EQ(edit->get_text(), String("<p x>a</p>"));
	edit->set_caret_column(5);
	send_text("y");
	CHECK_EQ(edit->get_text(), String("<p x>ya</p>"));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] tag pairs: pasting or cutting inside a name renames the other tag too, in one undo step") {
	CodeEdit *edit = make_focused_edit("res://page.html", "<div>\n\tx\n</div>\n");
	DisplayServer::get_singleton()->clipboard_set("section");
	// A name pasted over the selected name.
	edit->select(0, 1, 0, 4);
	SEND_GUI_ACTION("ui_paste");
	CHECK_EQ(edit->get_text(), String("<section>\n\tx\n</section>\n"));
	CHECK_EQ(edit->get_caret_column(), 8);
	edit->undo();
	CHECK_EQ(edit->get_text(), String("<div>\n\tx\n</div>\n"));
	// Pasted into the end tag's name, with nothing selected.
	DisplayServer::get_singleton()->clipboard_set("ab");
	edit->deselect();
	edit->set_caret_line(2);
	edit->set_caret_column(5);
	SEND_GUI_ACTION("ui_paste");
	CHECK_EQ(edit->get_text(), String("<divab>\n\tx\n</divab>\n"));
	edit->undo();
	// Cutting part of a name takes it from both tags and keeps it on the clipboard.
	edit->select(0, 2, 0, 4);
	SEND_GUI_ACTION("ui_cut");
	CHECK_EQ(edit->get_text(), String("<d>\n\tx\n</d>\n"));
	CHECK_EQ(DisplayServer::get_singleton()->clipboard_get(), String("iv"));
	edit->undo();
	CHECK_EQ(edit->get_text(), String("<div>\n\tx\n</div>\n"));
	// Not a name (a space, a line break) or not in one: the paste is the editor's own.
	DisplayServer::get_singleton()->clipboard_set("a b");
	edit->deselect();
	edit->set_caret_line(0);
	edit->set_caret_column(4);
	SEND_GUI_ACTION("ui_paste");
	CHECK_EQ(edit->get_text(), String("<diva b>\n\tx\n</div>\n"));
	edit->undo();
	DisplayServer::get_singleton()->clipboard_set("zz");
	edit->set_caret_line(1);
	edit->set_caret_column(2);
	SEND_GUI_ACTION("ui_paste");
	CHECK_EQ(edit->get_text(), String("<div>\n\tx"
									  "zz\n</div>\n"));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] folding: the folds follow a line typed while the new analysis is on its way") {
	CodeEdit *edit = make_edit("res://t.css", ".a {\n\tx: y;\n}\n.b {\n\tx: y;\n}\n");
	SceneTree::get_singleton()->get_root()->add_child(edit);
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	REQUIRE(editor);
	edit->set_line_folding_enabled(true);
	CHECK(edit->can_fold_line(0));
	CHECK(edit->can_fold_line(3));

	// A line typed above both rules: the document is behind, and the folds are already on the lines the rules moved to.
	edit->insert_text("\n", 0, 0);
	CHECK_FALSE(editor->is_document_current());
	CHECK_FALSE(edit->can_fold_line(0));
	CHECK(edit->can_fold_line(1));
	CHECK(edit->can_fold_line(4));
	CHECK_FALSE(edit->can_fold_line(3));
	edit->fold_line(1);
	CHECK_EQ(edit->get_visible_line_count_in_range(1, 3), 1);
	edit->unfold_all_lines();

	// A line typed inside the first rule makes its fold longer, and Enter at the end of the line that opens one keeps it there.
	edit->insert_text("\n", 2, 0);
	CHECK(edit->can_fold_line(1));
	edit->fold_line(1);
	CHECK_EQ(edit->get_visible_line_count_in_range(1, 4), 1);
	edit->unfold_all_lines();
	edit->insert_text("\n", 1, 4);
	CHECK(edit->can_fold_line(1));
	CHECK_FALSE(edit->can_fold_line(2));

	// The analysis lands on the same folds.
	for (int i = 0; i < 400 && !editor->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK(editor->is_document_current());
	CHECK(edit->can_fold_line(1));
	CHECK_FALSE(edit->can_fold_line(2));
	CHECK(edit->can_fold_line(6));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] the context menu of a text edit gets the commands, once") {
	CodeEdit *edit = make_focused_edit("res://t.css", ".a {\n\tx: y;\n}\n");
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	editor->add_context_menu_entries();
	editor->add_context_menu_entries();
	PopupMenu *menu = edit->get_menu();
	const auto find = [&](const String &p_text) {
		int found = -1;
		for (int i = 0; i < menu->get_item_count(); i++) {
			if (menu->get_item_text(i) == p_text) {
				CHECK_EQ(found, -1);
				found = i;
			}
		}
		return found;
	};
	const int toggle = find("Toggle Comment");
	const int jump = find("Jump to Matching Bracket or Tag");
	const int fold = find("Fold/Unfold Line");
	const int fold_all = find("Fold All Lines");
	const int unfold_all = find("Unfold All Lines");
	REQUIRE_GE(toggle, 0);
	REQUIRE_GE(jump, 0);
	REQUIRE_GE(fold, 0);
	REQUIRE_GE(fold_all, 0);
	REQUIRE_GE(unfold_all, 0);
	CHECK_GE(find("Reformat Code"), 0);
	const auto press = [&](int p_index) {
		menu->emit_signal(SceneStringName(id_pressed), menu->get_item_id(p_index));
	};

	// Fold/Unfold Line is for a line that can fold.
	edit->set_caret_line(1);
	menu->emit_signal("about_to_popup");
	CHECK(menu->is_item_disabled(fold));
	edit->set_caret_line(0);
	menu->emit_signal("about_to_popup");
	CHECK_FALSE(menu->is_item_disabled(fold));
	press(fold);
	CHECK(edit->is_line_folded(0));
	press(fold);
	CHECK_FALSE(edit->is_line_folded(0));
	press(fold_all);
	CHECK(edit->is_line_folded(0));
	press(unfold_all);
	CHECK_FALSE(edit->is_line_folded(0));

	// Toggle Comment on the selection, Jump to the partner of the bracket the caret is next to.
	edit->select(0, 0, 2, 1);
	press(toggle);
	CHECK_EQ(edit->get_text(), String("/* .a { */\n\t/* x: y; */\n/* } */\n"));
	press(toggle);
	CHECK_EQ(edit->get_text(), String(".a {\n\tx: y;\n}\n"));
	edit->deselect();
	edit->set_caret_line(0);
	edit->set_caret_column(3);
	press(jump);
	CHECK_EQ(edit->get_caret_line(), 2);
	edit->set_editable(false);
	menu->emit_signal("about_to_popup");
	CHECK(menu->is_item_disabled(toggle));
	CHECK_FALSE(menu->is_item_disabled(jump));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

// ---- Cost ----

static String big_page(int p_lines) {
	String text = "<!DOCTYPE html>\n<style>\n";
	int line = 2;
	for (int i = 0; line < p_lines / 3; i++) {
		text += vformat(".card-%d:hover > .title {\n\tcolor: var(--ink-%d);\n\tpadding: %dpx calc(1rem + 2px);\n}\n", i % 40, i % 12, i % 9);
		line += 4;
	}
	text += "</style>\n<body>\n";
	line += 2;
	for (int i = 0; line < p_lines - 4; i++) {
		text += vformat("\t<section class=\"card-%d\" id=\"s%d\" bind:text=\"items[%d].name\" on:click=\"_pick(%d)\">\n\t\t<p style=\"margin: 0\">{{ label %d }}</p>\n\t</section>\n", i % 40, i, i % 7, i, i);
		line += 3;
	}
	text += "</body>\n";
	return text;
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Editing] cost: a 3000 line page is analysed in the background, painted and edited without waiting") {
	const String page = big_page(3000);
	CodeEdit *edit = make_edit("res://big.html", page);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_size(Size2(1200, 900));
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	REQUIRE(editor);
	Ref<HtmlCodeHighlighter> h = edit->get_syntax_highlighter();
	print_line(vformat("[editing perf] %d lines, %d characters", edit->get_line_count(), page.length()));

	const uint64_t a0 = OS::get_singleton()->get_ticks_usec();
	const Ref<LangDocument> doc = LangDocument::analyse("res://big.html", page);
	const uint64_t a1 = OS::get_singleton()->get_ticks_usec();
	const Vector<LangFoldRange> folds = lang_fold_ranges(**doc);
	const uint64_t a2 = OS::get_singleton()->get_ticks_usec();
	int sink = 0;
	for (int i = 0; i < 200; i++) {
		sink += lang_find_match(**doc, (i * 7919) % page.length()).kind;
	}
	const uint64_t a3 = OS::get_singleton()->get_ticks_usec();
	for (int i = 0; i < 60; i++) { // A screenful.
		sink += h->get_line_syntax_highlighting(1000 + i).size();
	}
	const uint64_t a4 = OS::get_singleton()->get_ticks_usec();
	print_line(vformat("[editing perf] analyse (any thread): %.1f ms; fold ranges (%d): %.2f ms; find match: %.1f us; 60 painted lines: %.2f ms", (a1 - a0) / 1000.0, folds.size(), (a2 - a1) / 1000.0, (a3 - a2) / 200.0, (a4 - a3) / 1000.0));

	// What the main thread pays for one typed character in the middle of the file: the edit, the line shift, a screenful repainted
	// from the stale document. The analysis is somewhere else.
	// The cost to compare it with, taken now, on the same machine in the same state: the analysis a slip would make the keystroke wait for.
	Vector<double> analyse_runs;
	for (int i = 0; i < 5; i++) {
		const uint64_t r0 = OS::get_singleton()->get_ticks_usec();
		sink += LangDocument::analyse("res://big.html", page)->get_lines().get_line_count();
		analyse_runs.push_back((OS::get_singleton()->get_ticks_usec() - r0) / 1000.0);
	}
	Vector<double> typing_ms;
	int background_runs = 0;
	for (int i = 0; i < 30; i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		edit->insert_text(i % 5 == 0 ? "\n" : "x", 1500 + (i % 3), 3);
		MessageQueue::get_singleton()->flush();
		for (int l = 1480; l < 1540; l++) {
			sink += h->get_line_syntax_highlighting(l).size();
		}
		typing_ms.push_back((OS::get_singleton()->get_ticks_usec() - t0) / 1000.0);
		OS::get_singleton()->delay_usec(15000);
		if (editor->is_document_current()) {
			background_runs++;
		}
	}
	typing_ms.sort();
	print_line(vformat("[editing perf] one typed character, main thread: median %.2f ms, worst %.2f ms; the background analysis kept up %d of 30 times", typing_ms[typing_ms.size() / 2], typing_ms[typing_ms.size() - 1], background_runs));
	CHECK(sink != 0);
	// A slip into something that waits for the analysis makes a keystroke cost at least one analysis more. Both are measured here and
	// now, so a busy machine slows them alike (an absolute limit of 8 ms failed on every loaded run); a keystroke is a fifth to
	// half of an analysis (the worker analysing the last one shares the machine with it), so one analysis has room for the noise.
	const double analysis_ms = TestHtmlUITiming::median(analyse_runs);
	CHECK_MESSAGE(typing_ms[typing_ms.size() / 2] < analysis_ms * 0.8, vformat("a keystroke took %.2f ms (median) beside %.2f ms for the analysis it must not wait for", typing_ms[typing_ms.size() / 2], analysis_ms));
	// Up to 30 s by the clock, not 400 turns of the loop: the last analysis takes about 0.75 s in a ThreadSanitizer build, which is
	// longer than 400 turns of 2 ms (CI run 51337748500).
	const uint64_t give_up = OS::get_singleton()->get_ticks_msec() + 30000;
	while (!editor->is_document_current() && OS::get_singleton()->get_ticks_msec() < give_up) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK(editor->is_document_current());
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

} // namespace TestHtmlUIEditing

#endif // TOOLS_ENABLED
