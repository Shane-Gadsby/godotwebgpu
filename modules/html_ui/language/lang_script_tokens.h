/**************************************************************************/
/*  lang_script_tokens.h                                                  */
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

namespace HtmlUI {

// The words of a <script> element, for colour only (the dialect runs no script, so nothing reads them further): comments, strings,
// numbers, keywords and punctuation, with everything between them as plain script text so no character of the body is left without
// a token. A tokenizer, not a parser: a regular expression literal is read as the operators and words it is made of.

enum LangScriptDialect : uint8_t {
	SCRIPT_PLAIN, // A type the engine knows nothing of (a template): one plain token.
	SCRIPT_JAVASCRIPT, // No type, `module`, `text/javascript` and the like.
	SCRIPT_JSON, // `application/json`, `application/ld+json`, `importmap`: the keywords are true, false and null.
};

struct LangScriptToken {
	int begin = 0;
	int end = 0;
	LangTokenKind kind = TOKEN_SCRIPT_TEXT;
};

// What the `type` attribute of a <script> says the text is.
LangScriptDialect lang_script_dialect_for_type(const String &p_type);

// The tokens of p_text[p_begin, p_end) in order, without overlap. Blank space at the ends of a plain run is not part of its token.
Vector<LangScriptToken> lang_tokenize_script(const String &p_text, int p_begin, int p_end, LangScriptDialect p_dialect);

} // namespace HtmlUI
