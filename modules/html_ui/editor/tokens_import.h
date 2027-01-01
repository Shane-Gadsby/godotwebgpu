/**************************************************************************/
/*  tokens_import.h                                                       */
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

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// Design token files (the W3C Design Tokens Community Group format, .tokens.json, as Figma and Tokens Studio write it) into the custom
// properties of a style sheet (task 659). Pure text work: nothing is read from disk or written to it. A property the sheet already has
// gets the new value where it is, the others are added to the rule of the chosen selector, and the rest of the file is untouched.

namespace HtmlUI {

struct TokenImportSource {
	String name; // The file's name, for messages.
	String json;
};

struct TokenImportOptions {
	String selector = ":root";
	// Figma exports spacing, radii and sizes as bare numbers, which CSS would not take as lengths.
	bool figma_numbers_are_px = true;
};

struct TokenImportResult {
	String error; // Nothing to write when set.
	String text; // The new sheet.
	Vector<String> changed; // "--ui-accent: #4f8cff -> #ff0000"
	Vector<String> added; // "--color-accent: var(--ui-accent)"
	Vector<String> skipped; // "duration.spring: why"
	int unchanged = 0;
};

class TokensImport {
public:
	static TokenImportResult apply(const String &p_sheet_text, const Vector<TokenImportSource> &p_sources, const TokenImportOptions &p_options);
	// The selector a token file is likely meant for: `[data-theme="dark"]` when Figma names its mode dark, else ":root".
	static String suggest_selector(const Vector<TokenImportSource> &p_sources);
};

} // namespace HtmlUI
