/**************************************************************************/
/*  css_source_patcher.h                                                  */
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

#include "../css/css_types.h"
#include "source_edit.h"

// Minimal, lossless edits to CSS source text from the spans a stylesheet parser recorded (CssRule::span,
// prelude_span, block_span, CssDeclaration::span). As with HtmlSourcePatcher, an edit touches only the bytes of what
// it changes, matches the rule's own indentation, `:` spacing and `;` style, and an empty result with no error means
// "already so". CssSourceScanner builds the spans from the text alone: the editor uses it so the patchers do not
// depend on the full parser, and the unit tests use it as the stand-in for it.

namespace HtmlUI {

class CssSourceScanner {
public:
	// Fills rules, top_level and the spans of rules and declarations (not selectors or value tokens). Rules are listed
	// in pre-order: a rule's index is smaller than those of the rules nested in it.
	static void scan(const String &p_source, CssStyleSheetData &r_sheet);
	// A declaration list (a style="" attribute, or the inside of a block), spans relative to p_text.
	static void scan_declaration_list(const String &p_text, Vector<CssDeclaration> &r_declarations);
	// The selector text of a style rule, or the prelude of an at-rule, trimmed.
	static String get_prelude_text(const String &p_source, const CssRule &p_rule);
};

class CssSourcePatcher {
public:
	// -1 keeps the existing !important state; 0 removes it; 1 sets it.
	static Vector<SourceEdit> set_declaration(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, const String &p_name, const String &p_value, int p_important = -1, String *r_error = nullptr);
	static Vector<SourceEdit> set_declaration_at(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, int p_declaration, const String &p_value, int p_important = -1, String *r_error = nullptr);
	static Vector<SourceEdit> add_declaration(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, const String &p_name, const String &p_value, bool p_important = false, String *r_error = nullptr);
	static Vector<SourceEdit> remove_declaration(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, int p_declaration, String *r_error = nullptr);

	// Adds a style rule at the end of the sheet (a blank line apart from what is there). p_names/p_values may be empty.
	static Vector<SourceEdit> add_rule(const String &p_source, const String &p_selector, const Vector<String> &p_names, const Vector<String> &p_values);
	static Vector<SourceEdit> remove_rule(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, String *r_error = nullptr);
	static Vector<SourceEdit> rename_selector(const String &p_source, const CssStyleSheetData &p_sheet, int p_rule, const String &p_selector, String *r_error = nullptr);

	// The same edits for a declaration list that is not in a rule: the value of a style="" attribute. p_text is the
	// attribute's value (unescaped); the result is the new value.
	static String set_declaration_in_list(const String &p_text, const String &p_name, const String &p_value);
	static String remove_declaration_from_list(const String &p_text, const String &p_name);

	static String apply_edits(const String &p_source, const Vector<SourceEdit> &p_edits) { return SourceText::apply_edits(p_source, p_edits); }
};

} // namespace HtmlUI
