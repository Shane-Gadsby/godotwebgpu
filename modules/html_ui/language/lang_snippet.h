/**************************************************************************/
/*  lang_snippet.h                                                        */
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

#include "lang_types.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"

namespace HtmlUI {

// Text with places to step through (task 284): what an Emmet abbreviation or a live template expands to. Pure: the editor inserts
// `text` and walks `fields` with Tab (editor/html_code_snippets.*). Offsets are code points of `text`.

struct LangSnippetField {
	String name; // The template variable's name; empty for an Emmet stop.
	// ranges[0] is the one the user types into (it holds the default text, selected when the field is entered); the others mirror it.
	Vector<LangRange> ranges;
};

struct LangSnippet {
	String text;
	Vector<LangSnippetField> fields; // In the order Tab visits them.
	// Where the caret ends once the last field is left; -1 is the end of the text.
	int exit = -1;

	int get_exit() const { return exit < 0 ? text.length() : exit; }
};

// The snippet put on a line that is indented by p_line_indent: every line after the first gets that indent, and each tab at the start
// of a line (the snippet's own indentation) becomes p_indent_unit. Fields and the exit move with their text.
LangSnippet lang_snippet_reindent(const LangSnippet &p_snippet, const String &p_line_indent, const String &p_indent_unit);

// The text with no places in it, for a preview.
String lang_snippet_preview(const LangSnippet &p_snippet, int p_max_lines = 12);

// ---- Live templates ----

enum LangTemplateContext : uint32_t {
	TEMPLATE_HTML = 1 << 0, // Where element content goes in an .html file.
	TEMPLATE_CSS_SHEET = 1 << 1, // Between the rules of a style sheet, where a selector or an at-rule goes.
	TEMPLATE_CSS_BLOCK = 1 << 2, // Inside a rule, where a declaration goes (and in style="").
	TEMPLATE_ALL = TEMPLATE_HTML | TEMPLATE_CSS_SHEET | TEMPLATE_CSS_BLOCK,
};

struct LangTemplateVariable {
	String name;
	String default_value;
};

// A live template: an abbreviation that expands to text with $VAR$ fields. `$END$` is where the caret ends, `$SELECTION$` the text that
// was selected, `$$` a dollar sign; a `$` that does not open a variable stays a `$` ($index is text).
struct LangTemplate {
	String abbreviation; // Letters, digits and - _ : . ! only.
	String description;
	String text;
	uint32_t contexts = TEMPLATE_ALL;
	Vector<LangTemplateVariable> variables; // Defaults; a variable that is not listed starts empty.
	bool builtin = false;

	String get_default(const String &p_name) const;
};

const char *lang_template_context_name(LangTemplateContext p_context);

// The text of a template with its fields placed. p_selection fills $SELECTION$.
LangSnippet lang_template_expand(const LangTemplate &p_template, const String &p_selection = String());

// The templates that ship, for the HtmlUI page, a component, bind:for, @media, @keyframes and flex and grid containers.
const Vector<LangTemplate> &lang_builtin_templates();

// The user's file: {"templates": [{"abbreviation": "card", "description": "A card", "contexts": ["html"], "text": ["<div>", "\t$END$", "</div>"],
// "variables": {"NAME": "default"}}]}. `text` is a string or an array of lines. An entry with "disabled": true removes the built-in
// template of the same abbreviation. Returns false with a message (line numbers where the JSON parser has them) when it is not valid.
bool lang_templates_parse_json(const String &p_json, Vector<LangTemplate> &r_templates, Vector<String> &r_disabled, String &r_error);
// The built-in templates as such a file: what "Edit Live Templates" starts a new file from.
String lang_templates_to_json(const Vector<LangTemplate> &p_templates);
// Two user files, the one for the whole editor under the one for the project: r_user and r_disabled hold the first file's entries on the
// way in and the layers' result on the way out. A template of p_over_user replaces one of r_user with the same abbreviation and an
// overlapping context; both files' disabled lists count.
void lang_templates_layer(Vector<LangTemplate> &r_user, Vector<String> &r_disabled, const Vector<LangTemplate> &p_over_user, const Vector<String> &p_over_disabled);
// The built-ins, with the user's replacing the built-in of the same abbreviation and context and the disabled ones removed.
Vector<LangTemplate> lang_templates_merge(const Vector<LangTemplate> &p_user, const Vector<String> &p_disabled);

} // namespace HtmlUI
