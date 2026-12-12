/**************************************************************************/
/*  css_lint.h                                                            */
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

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// What the CSS parser and the cascade drop, as a list: every ignored property, value, selector and at-rule of a sheet (or of a style
// attribute) with where it is. The cascade makes the same decisions (style_engine.cpp: expand_declaration() keeps a declaration
// only when css_declaration_is_valid() says so), so a finding here is exactly a declaration that has no effect.

namespace HtmlUI {

struct CssWarning {
	enum Kind : uint8_t {
		SYNTAX, // the parser recovered from something it could not read
		INVALID_SELECTOR, // the whole rule was dropped
		UNKNOWN_PROPERTY, // the property is not one this engine has
		INVALID_VALUE, // the property is known, the value does not parse for it
		UNSUPPORTED_AT_RULE, // the at-rule (and what is inside it) is ignored
		UNKNOWN_MEDIA_FEATURE, // a @media condition the engine cannot evaluate: it is never true, so the rules inside never apply
	};
	Kind kind = SYNTAX;
	String message;
	String property;
	String value;
	String selector; // the rule's selector or at-rule prelude, when there is one
	int offset = -1; // Into the source that was linted (code points).
	// What the message is about, when the linter knows it exactly (the property name of an unknown property, the value of an invalid
	// one, the at-keyword of an unsupported at-rule); -1 for a syntax finding, which has only `offset`.
	int range_begin = -1;
	int range_end = -1;
	int line = 1; // 1-based, in that source.
	int column = 1;

	static const char *kind_name(Kind p_kind);
};

// Why the cascade drops a declaration, in the words the Styles pane shows ("Unknown property name.", "Invalid property value."); empty
// for a declaration that has an effect (or is a custom property).
String css_declaration_invalid_reason(const StringName &p_name, const CssTokenList &p_value);

// Line and column (1-based) of a code point offset in p_source; a lone "\r", "\n", "\r\n" and "\f" each end a line.
void css_offset_to_line_column(const String &p_source, int p_offset, int &r_line, int &r_column);

// Lints a parsed sheet: the parser's own errors, then every declaration of every style rule and @keyframes block and every at-rule
// the cascade ignores. Findings come in source order.
void css_lint_sheet(const CssStyleSheetData &p_sheet, Vector<CssWarning> &r_warnings);
// Lints a declaration list (a style attribute). Offsets are into p_text.
void css_lint_declaration_text(const String &p_text, Vector<CssWarning> &r_warnings);

} // namespace HtmlUI
