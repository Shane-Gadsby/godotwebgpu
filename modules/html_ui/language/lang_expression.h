/**************************************************************************/
/*  lang_expression.h                                                     */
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

#include "core/templates/hash_map.h"

namespace HtmlUI {

// The lexical side of bind:, on: and {{ }} (Godot Expression syntax, a dotted path in most cases). It finds tokens and where
// an interpolation starts and ends; it does not evaluate or fully parse (the engine's own Expression does that when the binding
// is made).
struct LangExprToken {
	int begin = 0; // Offsets in the file.
	int end = 0;
	LangTokenKind kind = TOKEN_EXPR_IDENT;
	String text;
};

struct LangInterpolation {
	LangRange open; // The "{{".
	LangRange inner; // Between the braces, not trimmed.
	LangRange close; // The "}}"; invalid when the text ends first.
	bool is_empty = false; // Only white space inside.
};

class LangExpression {
public:
	// Splits p_text (whose first character is at file offset p_base) into tokens; white space is skipped.
	static void tokenize(const String &p_text, int p_base, Vector<LangExprToken> &r_tokens);

	// The `{{ }}` pairs of p_text[p_begin, p_end). A "}}" inside quotes or inside a braced dictionary literal does not close one,
	// as in the engine (view/html_binding.cpp); a "{{" with no close ends the list with close invalid.
	static void find_interpolations(const String &p_text, int p_begin, int p_end, Vector<LangInterpolation> &r_out);

	// Indices of the identifiers that start a path (`items` in `items[0].name`, `a` and `b` in `a + b`): not after a '.', not a
	// keyword, not inside a string.
	static void find_roots(const Vector<LangExprToken> &p_tokens, Vector<int> &r_roots);
	// Whether a root names an autoload of the project or an engine singleton, which handlers and bindings read by name (`gm.load()`,
	// `Input.is_action_pressed("x")`), so it is not a model member.
	static bool is_global_name(const String &p_name);
	// The project's autoloads, name -> `res://` path of the script or scene (uid:// resolved where it can be). In the editor they are read
	// from ProjectSettings; the language server, which reads project.godot itself, sets them with set_project_autoloads().
	static HashMap<String, String> get_autoloads();
	static String get_autoload_path(const String &p_name);
	static void set_project_autoloads(const HashMap<String, String> &p_autoloads);
	// The token of the method an `on:*` value calls: `go` in `go`, `go(1)`, `gm.go(1)`, `get_tree().quit()`; -1 when there is none.
	static int handler_method_token(const Vector<LangExprToken> &p_tokens);

	// The path the token at p_index belongs to, as written: from the root through that token (`a.b[0].c`). Returns the root's token
	// index (-1 when the token is not part of a path); the range covers the path text.
	static int path_through(const Vector<LangExprToken> &p_tokens, int p_index, const String &p_source, LangRange &r_range, String &r_path);

	static bool is_keyword(const String &p_word);
};

} // namespace HtmlUI
