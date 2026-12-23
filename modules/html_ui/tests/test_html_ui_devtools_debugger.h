/**************************************************************************/
/*  test_html_ui_devtools_debugger.h                                      */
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

// The DevTools server is editor code (editor/cdp/, built only in editor builds).
#ifdef TOOLS_ENABLED

#include "tests/test_macros.h"

#include "modules/html_ui/editor/cdp/cdp_debugger.h"

namespace TestHtmlUIDevtoolsDebugger {

// Board task 671: the lines of a script where a breakpoint can stop are the lines of its statements as the GDScript compiler gives them a line
// marker, not whatever looks like code. Lines are 1-based, as in the editor's breakpoint list.
static const char *SCRIPT =
		"extends Node\n" // 1
		"\n" // 2
		"var gold := 120\n" // 3: a member's first value is a statement (it runs in _init)
		"var plain\n" // 4: nothing runs here
		"var typed: int\n" // 5: a typed member gets its default value there
		"var watched := 1:\n" // 6: its first value is one too
		"\tset(value):\n" // 7
		"\t\twatched = value\n" // 8: an inline setter's body
		"\n" // 9
		"\n" // 10
		"func describe(n: int) -> String:\n" // 11: the header is not
		"\t# a comment\n" // 12
		"\tvar text := \"\"\n" // 13
		"\tif n < 0:\n" // 14
		"\t\ttext = \"negative\"\n" // 15
		"\telif n == 0:\n" // 16: an elif is a statement of its own
		"\t\ttext = \"zero\"\n" // 17
		"\telse:\n" // 18: an else is not
		"\t\ttext = \"positive\"\n" // 19
		"\tvar parts := [\n" // 20
		"\t\tn,\n" // 21: a continuation of a statement is not
		"\t\ttext,\n" // 22
		"\t]\n" // 23
		"\tmatch n:\n" // 24
		"\t\t1:\n" // 25: a branch is
		"\t\t\ttext += \"!\"\n" // 26
		"\t\t_:\n" // 27
		"\t\t\tpass\n" // 28
		"\tfor i in 3:\n" // 29
		"\t\ttext += str(i)\n" // 30
		"\twhile n > 10:\n" // 31
		"\t\tn -= 1\n" // 32
		"\tvar f := func(x):\n" // 33
		"\t\tvar y = x + 1\n" // 34: the body of a lambda
		"\t\treturn y\n" // 35
		"\treturn text\n" // 36
		"\n" // 37
		"\n" // 38
		"class Inner:\n" // 39
		"\tfunc go() -> int:\n" // 40
		"\t\treturn 1\n"; // 41

TEST_CASE("[HtmlUI][DevTools][Debugger] the lines of a script a breakpoint can stop on are its statements") {
	HashSet<int> lines;
	REQUIRE(HtmlUI::CdpGameDebugger::statement_lines(SCRIPT, "res://describe.gd", lines));
	const int expected[] = { 3, 5, 6, 8, 13, 14, 15, 16, 17, 19, 20, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 41 };
	String got;
	for (int line = 1; line <= 41; line++) {
		got += lines.has(line) ? itos(line) + " " : "";
	}
	String want;
	for (int line : expected) {
		want += itos(line) + " ";
	}
	CHECK(got == want);
	// What is not a statement: the header, a comment, an else, the lines of a multi-line value, a member with no value.
	for (int not_a_statement : { 1, 2, 4, 7, 11, 12, 18, 21, 22, 23, 39, 40 }) {
		CHECK_FALSE(lines.has(not_a_statement));
	}
}

TEST_CASE("[HtmlUI][DevTools][Debugger] a script that does not parse has no statement lines to give") {
	HashSet<int> lines;
	CHECK_FALSE(HtmlUI::CdpGameDebugger::statement_lines("func (:\n\tpass pass\n", "res://broken.gd", lines));
}

} // namespace TestHtmlUIDevtoolsDebugger

#endif // TOOLS_ENABLED
