/**************************************************************************/
/*  lang_emmet.h                                                          */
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

#include "lang_document.h"
#include "lang_snippet.h"
#include "project_index.h"

namespace HtmlUI {

// Emmet abbreviations for HTML and CSS (task 284), written from the abbreviation syntax Emmet documents (docs.emmet.io): none of
// Emmet's source or tests is used. HTML: child >, sibling +, climb ^, multiply *N, groups (), #id, .class, [attrs], {text}, $
// numbering with @ offsets, implicit tags, lorem. CSS: a property abbreviation and values (m10 -> margin: 10px;), fuzzy, against the
// properties the engine has. Pure: text in, a snippet with tab stops out.

struct LangEmmetOptions {
	String indent = "\t"; // One level of indentation in the output.
	String parent_tag; // The element the abbreviation is typed in: `.item` inside <ul> is an <li>.
	Ref<ProjectIndexSnapshot> snapshot; // Component tags: a component's props become attributes to fill in.
};

struct LangEmmetResult {
	bool ok = false;
	String error; // Why it is not an abbreviation: for tests and tools; the editor shows nothing.
	LangSnippet snippet;
};

// p_wrap_content: the text to wrap (Wrap with Abbreviation): it goes where `$#` is, else into the innermost last element; with a
// `*` that has no number the element is repeated for each line.
LangEmmetResult lang_emmet_expand_html(const String &p_abbreviation, const LangEmmetOptions &p_options, const String *p_wrap_content = nullptr);
// An abbreviation starting with `@` is an at-rule (`@m` is `@media screen { }`, also @i, @f, @kf, @s, @c, @l). p_wrap_content (Wrap with
// Abbreviation in a style sheet): the text goes inside a rule: the abbreviation is its selector, or an at-rule with a prelude of the
// author's (`@media (min-width: 600px)`), and the text is indented one level under it.
LangEmmetResult lang_emmet_expand_css(const String &p_abbreviation, const LangEmmetOptions &p_options, const String *p_wrap_content = nullptr);

// An abbreviation at a caret: the characters before it that make one, in the language the position is in.
struct LangEmmetMatch {
	bool found = false;
	bool css = false;
	LangRange range; // The abbreviation: [begin, caret).
	String abbreviation;
	// More than a word: it has an operator, a class, an id, brackets, a number ... A bare word is an abbreviation only when it names a
	// tag, a snippet or a component (is_known), so ordinary text is not taken for one.
	bool syntax = false;
	bool known = false;
	// The abbreviation starts its line (white space before it) or follows a tag: where a list may open by itself.
	bool at_start = false;
	String parent_tag;
};

LangEmmetMatch lang_emmet_find(const LangDocument &p_document, int p_offset, const Ref<ProjectIndexSnapshot> &p_snapshot);

// Which live templates fit at an offset (LangTemplateContext bits): element content of an .html file, between the rules of a style
// sheet, or where a declaration goes; 0 anywhere else (a tag, a value, a comment, a script).
uint32_t lang_template_context_at(const LangDocument &p_document, int p_offset);

// The tag names and snippet names of the HTML table: for tests that check them against the standard tag list.
Vector<String> lang_emmet_html_names();
// The CSS property an abbreviation stands for ("m" -> "margin"), empty when none.
String lang_emmet_css_property(const String &p_abbreviation);

} // namespace HtmlUI
