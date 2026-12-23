/**************************************************************************/
/*  cdp_snippet.h                                                         */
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

#include "core/object/ref_counted.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// Statements in the console of a running game (DESIGN.md, "Values in the console"): an input that is not one expression is the body of a
// small GDScript compiled when it is typed, with the console's names (`view`, `model`, the console's variables, the locals of a paused
// frame) as its members. It is compiled through the engine's script classes by name, so modules/html_ui needs no GDScript of its own.

namespace HtmlUI {

enum CdpSnippetState {
	SNIPPET_DONE,
	SNIPPET_COMPILE_ERROR,
	SNIPPET_RUN_ERROR,
	SNIPPET_PENDING, // The input awaits a signal: `waiting` is its state and `instance` must be kept until it completes.
	SNIPPET_UNAVAILABLE, // No GDScript in this game.
};

struct CdpSnippetResult {
	CdpSnippetState state = SNIPPET_UNAVAILABLE;
	bool has_value = false; // The last line was an expression (or an assignment, which is read back): `value` is its value.
	Variant value;
	String message;
	int line = 0; // Of the input, 1-based; 0 when not known.
	int column = 0;
	Vector<String> declared; // The names the input declared with `var` at its top level.
	Ref<RefCounted> instance;
	Variant waiting;
};

// Runs the lines of p_body. r_members holds the names the script can use (name -> value) and gets the values the members have after the
// run, plus the names the input declared. Script errors the run raises are in the result and not in the game's output.
CdpSnippetResult cdp_snippet_run(const String &p_body, Dictionary &r_members);
// The members of a script object that waited, read after it completed.
void cdp_snippet_read_members(const Ref<RefCounted> &p_instance, Dictionary &r_members);

// Whether the text is not one Expression although Expression's parser accepts it: it reads the first expression and ignores what follows (`a b`,
// `var x = 3`, `await model.done`, `for i in 3:`). True when two operands follow each other at the top level or it starts with a statement
// keyword; the console then runs it as statements.
bool cdp_snippet_is_statements(const String &p_text);

// Whether an input stops in the middle of something (an open bracket or string, a line that ends with an operator, a comma, a dot or the
// colon of a block): the prompt adds a line instead of running it.
bool cdp_snippet_incomplete(const String &p_text);

// The input's text with the console's shorthands (`$0` to `$4`, `$_`, `$('x')`, `$$('x')`) as names a script has; strings are left alone.
String cdp_snippet_rewrite(const String &p_text);

} // namespace HtmlUI
