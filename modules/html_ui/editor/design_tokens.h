/**************************************************************************/
/*  design_tokens.h                                                       */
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

#include "source_edit.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// The design tokens of a style sheet (task 649): the custom properties that :root, html, body and the theme variants of the sheet
// declare, grouped by what their values are, for the UI screen's Tokens tab (the Theme editor's counterpart). Pure text work: it reads
// a sheet, and an edit of one token is a text patch of that declaration's value, the rest of the file untouched.

namespace HtmlUI {

struct DesignToken {
	enum Kind {
		COLOUR,
		SIZE, // A number, with or without a unit (px, rem, %, ms, deg...).
		FONT,
		OTHER,
	};
	String name; // "--ink".
	String value; // As written, without !important.
	Kind kind = OTHER;
	bool alias = false; // The value is var(--other): it is shown by what it names, and edited as text, so the alias is not lost.
	String selector; // ":root", "[data-theme=\"dark\"]".
	int rule = -1; // Index into the scan of the sheet (the patch finds the declaration again by selector and name instead).
	bool important = false;
};

class DesignTokens {
public:
	// The tokens of a sheet in source order. A rule is a token rule when each selector of it is :root, html or body (with anything after
	// it), or an attribute or class that names a theme (`[data-theme="dark"]`, `.dark`, `.theme-sepia`): other rules with custom properties
	// are a component's own and are not listed.
	static Vector<DesignToken> read(const String &p_text);
	// What kind of value p_value is for the token p_name; p_resolve gives the value of a var() it names (empty when unknown).
	static DesignToken::Kind kind_of(const String &p_name, const String &p_value);
	static String kind_name(DesignToken::Kind p_kind);
	// "12px" -> 12, "px"; "1.5" -> 1.5, ""; false when the value is not a number with a unit.
	static bool parse_number(const String &p_value, double &r_number, String &r_unit);
	// 12.0 -> "12", 1.5 -> "1.5": a number as a person writes it.
	static String format_number(double p_number);
	// The patch that gives the token (the first declaration of p_name in a token rule whose selector is p_selector) p_value, keeping
	// !important and the file's spacing. Empty with r_error set when there is no such token.
	static Vector<SourceEdit> set_value(const String &p_text, const String &p_selector, const String &p_name, const String &p_value, String *r_error = nullptr);
};

} // namespace HtmlUI
