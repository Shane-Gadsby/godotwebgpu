/**************************************************************************/
/*  test_gdscript_formatter.h                                             */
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

// GDB: Formatter tests. This header is compiled into `tests/test_main.cpp`, where the module-local
// `GDSCRIPT_BRACES_ENABLED` is not defined, so `.gdb` cases check `is_braced_path()` at run time instead.

#include "tests/test_macros.h"

#include "modules/gdscript/gdscript_formatter.h"
#include "modules/gdscript/gdscript_tokenizer.h"

#ifdef TOOLS_ENABLED
#include "modules/gdscript/editor/gdscript_braced_conversion.h"
#include "modules/gdscript/editor/gdscript_editor_language.h"
#endif // TOOLS_ENABLED

namespace GDScriptTests {

static String _format_or_fail(const String &p_source, const String &p_path, const String &p_preset) {
	const GDScriptFormatter::Result result = GDScriptFormatter::format(p_source, p_path, GDScriptFormatter::get_preset(p_preset));
	CHECK_MESSAGE(result.error == OK, vformat("Formatting failed at line %d: %s", result.line, result.message));
	// Formatting is idempotent.
	const GDScriptFormatter::Result again = GDScriptFormatter::format(result.output, p_path, GDScriptFormatter::get_preset(p_preset));
	CHECK(again.error == OK);
	CHECK_MESSAGE(again.output == result.output, "Formatting the formatted code changed it again.");
	return result.output;
}

TEST_CASE("[Modules][GDScript] Formatter: .gd spacing, operators and member spacing (Godot preset)") {
	const String source =
			"extends Node\n"
			"var speed:int=10\n"
			"func a()->int:\n"
			"\tif speed>1 && !is_inside_tree():\n"
			"\t\treturn -speed\n"
			"\treturn speed%3\n"
			"func b(x:=2):\n"
			"\tprint( [1,2] , {\"k\":x} )\n";
	const String expected =
			"extends Node\n"
			"var speed: int = 10\n"
			"\n"
			"\n"
			"func a() -> int:\n"
			"\tif speed > 1 and not is_inside_tree():\n"
			"\t\treturn -speed\n"
			"\treturn speed % 3\n"
			"\n"
			"\n"
			"func b(x := 2):\n"
			"\tprint([1, 2], {\"k\": x})\n";
	CHECK(_format_or_fail(source, "res://a.gd", "godot") == expected);
}

TEST_CASE("[Modules][GDScript] Formatter: .gd indentation is converted, never restructured") {
	const String source =
			"func f():\n"
			"\tvar total = 0\n"
			"\tfor i in range(3):\n"
			"\t\ttotal += i\n"
			"\treturn total\n";
	const String expected =
			"func f():\n"
			"    var total = 0\n"
			"    for i in range(3):\n"
			"        total += i\n"
			"    return total\n";
	CHECK(_format_or_fail(source, "res://a.gd", "js") == expected);
}

TEST_CASE("[Modules][GDScript] Formatter: tokens are never merged or split") {
	// `- 2` is a minus and a number; `-2` would be one literal. `$A/B` and `%Unique` keep their spacing.
	const String source =
			"func f():\n"
			"\tprint(- 2, 3-2, -x(), $A/B, %Unique, 1 if x is not int else 2, x not in [1])\n";
	const String expected =
			"func f():\n"
			"\tprint(- 2, 3 - 2, -x(), $A/B, %Unique, 1 if x is not int else 2, x not in [1])\n";
	CHECK(_format_or_fail(source, "res://a.gd", "godot") == expected);
	// The symbols preset must not touch `is not` or `not in`.
	CHECK(_format_or_fail(source, "res://a.gd", "js").contains("x is not int else 2, x not in [1]"));
}

TEST_CASE("[Modules][GDScript] Formatter: refuses code that does not parse") {
	const GDScriptFormatter::Result result = GDScriptFormatter::format("func f(:\n\tpass\n", "res://a.gd", GDScriptFormatter::get_preset("godot"));
	CHECK(result.error != OK);
	CHECK(result.output.is_empty());
}

TEST_CASE("[Modules][GDScript] Formatter: braced GDScript (JS-like preset)") {
	if (!GDScriptTokenizer::is_braced_path("a.gdb")) {
		return; // Braced GDScript is compiled out.
	}

	SUBCASE("Indentation comes from braces, and multi-line blocks get their own lines") {
		const String source =
				"extends Node\n"
				"# A comment\n"
				"func _ready()->void{\n"
				"print(\"hi\")\n"
				"      if speed>5 and not ok(){\n"
				"  print( \"fast\" )\n"
				"}\n"
				"else{\n"
				"print(\"slow\")}\n"
				"for i in range(3){if i==1{continue}\n"
				"print(i)}\n"
				"}\n"
				"func helper(a:int,b:=2)->int{return a+b}\n";
		const String expected =
				"extends Node\n"
				"\n"
				"// A comment\n"
				"func _ready() -> void {\n"
				"    print(\"hi\")\n"
				"    if speed > 5 && !ok() {\n"
				"        print(\"fast\")\n"
				"    } else {\n"
				"        print(\"slow\")\n"
				"    }\n"
				"    for i in range(3) {\n"
				"        if i == 1 { continue }\n"
				"        print(i)\n"
				"    }\n"
				"}\n"
				"\n"
				"func helper(a: int, b := 2) -> int { return a + b }\n";
		CHECK(_format_or_fail(source, "res://a.gdb", "js") == expected);
	}

	SUBCASE("Lambdas in calls and dictionaries") {
		const String source =
				"func f(){\n"
				"print(apply(func(x){\n"
				"var r=x*x\n"
				"return r\n"
				"},6))\n"
				"var table={\"inc\":func(x){return x+1},\n"
				"\"dec\":func(x){\n"
				"return x-1\n"
				"},\n"
				"}\n"
				"}\n";
		const String expected =
				"func f() {\n"
				"    print(apply(func(x) {\n"
				"        var r = x * x\n"
				"        return r\n"
				"    }, 6))\n"
				"    var table = { \"inc\": func(x) { return x + 1 },\n"
				"        \"dec\": func(x) {\n"
				"            return x - 1\n"
				"        },\n"
				"    }\n"
				"}\n";
		CHECK(_format_or_fail(source, "res://a.gdb", "js") == expected);
	}

	SUBCASE("Godot preset on braced GDScript: tabs, words, double paren continuation") {
		const String source =
				"func f(){\n"
				"if a && b {\n"
				"call(1,\n"
				"2)\n"
				"}\n"
				"}\n";
		const String expected =
				"func f() {\n"
				"\tif a and b {\n"
				"\t\tcall(1,\n"
				"\t\t\t\t2)\n"
				"\t}\n"
				"}\n";
		CHECK(_format_or_fail(source, "res://a.gdb", "godot") == expected);
	}

	SUBCASE("Comment styles; region markers are kept") {
		const String source =
				"#region Setup\n"
				"## Documented.\n"
				"var x = 1 # trailing\n"
				"/* block\n"
				"   comment */\n"
				"#endregion\n";
		const String expected =
				"#region Setup\n"
				"/// Documented.\n"
				"var x = 1 // trailing\n"
				"/* block\n"
				"   comment */\n"
				"#endregion\n";
		CHECK(_format_or_fail(source, "res://a.gdb", "js") == expected);
	}

	SUBCASE("Refuses unbalanced braces") {
		const GDScriptFormatter::Result result = GDScriptFormatter::format("func f() {\n\tif x {\n}\n", "res://a.gdb", GDScriptFormatter::get_preset("js"));
		CHECK(result.error != OK);
		CHECK(result.message.contains("opened on line 1"));
	}
}

static String _format_with(const String &p_source, const String &p_path, const GDScriptFormatter::Options &p_options) {
	const GDScriptFormatter::Result result = GDScriptFormatter::format(p_source, p_path, p_options);
	CHECK_MESSAGE(result.error == OK, vformat("Formatting failed at line %d: %s", result.line, result.message));
	CHECK_MESSAGE(result.note.is_empty(), result.note);
	const GDScriptFormatter::Result again = GDScriptFormatter::format(result.output, p_path, p_options);
	CHECK_MESSAGE(again.output == result.output, "Formatting the formatted code changed it again.");
	return result.output;
}

TEST_CASE("[Modules][GDScript] Formatter: line wrapping, trailing commas and alignment") {
	if (GDScriptFormatter::get_braces_grammar_version() == 0) {
		return; // Uses braced GDScript, which this build does not have.
	}
	SUBCASE("A long line is wrapped at its last outermost list, with a trailing comma (JS-like preset)") {
		GDScriptFormatter::Options options = GDScriptFormatter::get_preset("js");
		options.max_line_length = 40;
		CHECK(_format_with("var stats = {\"health\": 100, \"mana\": 50, \"speed\": 3}\n", "res://a.gd", options) ==
				"var stats = {\n"
				"    \"health\": 100,\n"
				"    \"mana\": 50,\n"
				"    \"speed\": 3,\n"
				"}\n");
		CHECK(_format_with("func f() {\n    spawn(enemy_kind, spawn_position, 100)\n}\n", "res://a.gdb", options) ==
				"func f() {\n"
				"    spawn(\n"
				"        enemy_kind,\n"
				"        spawn_position,\n"
				"        100,\n"
				"    )\n"
				"}\n");
	}

	SUBCASE("The Godot preset wraps with its own continuation and only gives literals trailing commas") {
		GDScriptFormatter::Options options = GDScriptFormatter::get_preset("godot");
		options.max_line_length = 30;
		CHECK(_format_with("func f():\n\tspawn(enemy_kind, spawn_position)\n", "res://a.gd", options) ==
				"func f():\n"
				"\tspawn(\n"
				"\t\t\tenemy_kind,\n"
				"\t\t\tspawn_position\n"
				"\t)\n");
	}

	SUBCASE("A block written on one line that a wrap opens up gets its own lines") {
		GDScriptFormatter::Options options = GDScriptFormatter::get_preset("js");
		options.max_line_length = 30;
		CHECK(_format_with("func f() {\n    if ready { start(first_arg, second_arg) }\n}\n", "res://a.gdb", options) ==
				"func f() {\n"
				"    if ready {\n"
				"        start(\n"
				"            first_arg,\n"
				"            second_arg,\n"
				"        )\n"
				"    }\n"
				"}\n");
	}

	SUBCASE("Subscripts, grouping parentheses and lists holding a .gd lambda are not wrapped") {
		GDScriptFormatter::Options options = GDScriptFormatter::get_preset("godot");
		options.max_line_length = 10;
		CHECK(_format_with("var x = values[index_of_the_value]\n", "res://a.gd", options) == "var x = values[index_of_the_value]\n");
		CHECK(_format_with("var y = (first_value + second_value)\n", "res://a.gd", options) == "var y = (first_value + second_value)\n");
		CHECK(_format_with("var f = call_it(func(): return 1, 2)\n", "res://a.gd", options) == "var f = call_it(func(): return 1, 2)\n");
	}

	SUBCASE("Existing multi-line lists get trailing commas, but not after a rest pattern") {
		CHECK(_format_or_fail("var a = [\n\t1,\n\t2\n]\n", "res://a.gd", "godot") == "var a = [\n\t1,\n\t2,\n]\n");
		CHECK(_format_or_fail("func f():\n\tg(\n\t\t\t1\n\t)\n", "res://a.gd", "godot") == "func f():\n\tg(\n\t\t\t1\n\t)\n");
		CHECK(_format_or_fail("func f() {\n    g(\n        1\n    )\n}\n", "res://a.gdb", "js") == "func f() {\n    g(\n        1,\n    )\n}\n");
		CHECK(_format_or_fail("func f(v):\n\tmatch v:\n\t\t[\n\t\t\t1,\n\t\t\t..\n\t\t]:\n\t\t\tpass\n", "res://a.gd", "godot").contains("\t\t\t..\n"));
	}

	SUBCASE("Alignment, rule by rule") {
		GDScriptFormatter::Options options = GDScriptFormatter::get_preset("js");
		options.align_assignments = true;
		options.align_comments = true;
		CHECK(_format_with("var a = 1 // one\nvar long_name := 2 // two\nconst C = 3\n", "res://a.gdb", options) ==
				"var a         = 1  // one\n"
				"var long_name := 2 // two\n"
				"const C       = 3\n");
		options = GDScriptFormatter::get_preset("js");
		options.align_dictionary_values = true;
		CHECK(_format_with("var d = {\n    \"hp\": 1,\n    \"mana_points\": 2,\n}\n", "res://a.gdb", options) ==
				"var d = {\n    \"hp\":          1,\n    \"mana_points\": 2,\n}\n");
		options = GDScriptFormatter::get_preset("js");
		options.align_match_branches = true;
		CHECK(_format_with("func f(v) {\n    match v {\n        0 { return 0 }\n        100, 200 { return 1 }\n    }\n}\n", "res://a.gdb", options) ==
				"func f(v) {\n    match v {\n        0        { return 0 }\n        100, 200 { return 1 }\n    }\n}\n");
	}
}

TEST_CASE("[Modules][GDScript] Formatter: line ranges and diffs") {
	if (GDScriptFormatter::get_braces_grammar_version() == 0) {
		return; // Uses braced GDScript, which this build does not have.
	}
	const String source = "func a() {\nvar x=1\nvar y=2\n}\n\nfunc b() {\nvar z=3\n}\n";
	const GDScriptFormatter::Options options = GDScriptFormatter::get_preset("js");

	SUBCASE("Only the lines in the ranges change") {
		GDScriptFormatter::Result result = GDScriptFormatter::format_ranges(source, "res://a.gdb", options, { Vector2i(2, 2) });
		CHECK(result.error == OK);
		CHECK(result.output == "func a() {\n    var x = 1\nvar y=2\n}\n\nfunc b() {\nvar z=3\n}\n");
		result = GDScriptFormatter::format_ranges(source, "res://a.gdb", options, { Vector2i(6, 8), Vector2i(3, 3) });
		CHECK(result.output == "func a() {\nvar x=1\n    var y = 2\n}\n\nfunc b() {\n    var z = 3\n}\n");
	}

	SUBCASE("A range that would leave .gd indentation inconsistent is refused") {
		const String gd = "func f():\n    if true:\n        pass\n";
		GDScriptFormatter::Options godot = GDScriptFormatter::get_preset("godot");
		const GDScriptFormatter::Result result = GDScriptFormatter::format_ranges(gd, "res://a.gd", godot, { Vector2i(2, 2) });
		CHECK(result.error != OK);
	}

	SUBCASE("Unified diff") {
		const String after = GDScriptFormatter::format(source, "res://a.gdb", options).output;
		const String diff = GDScriptFormatter::unified_diff(source, after, "a.gdb");
		CHECK(diff.begins_with("--- a.gdb\n+++ a.gdb\n@@ -1,9 +1,9 @@\n func a() {\n-var x=1\n-var y=2\n+    var x = 1\n+    var y = 2\n"));
		CHECK(GDScriptFormatter::unified_diff(after, after, "a.gdb").is_empty());
	}
}

// GDScriptFormatter::convert() needs a debug or editor build.
static bool _converter_available() {
#ifdef DEBUG_ENABLED
	return true;
#else
	return false;
#endif
}

TEST_CASE("[Modules][GDScript] Formatter: cases found by fuzzing") {
	if (GDScriptFormatter::get_braces_grammar_version() == 0) {
		return; // Uses braced GDScript, which this build does not have.
	}
	SUBCASE("A file without a final line break") {
		CHECK(_format_or_fail("var a = b", "res://a.gd", "godot") == "var a = b\n");
		CHECK(_format_or_fail("func f() {\n}\nvar d = { \"a\": 1 }", "res://a.gdb", "js") == "func f() {\n}\n\nvar d = { \"a\": 1 }\n");
		if (_converter_available()) {
			const GDScriptFormatter::Result converted = GDScriptFormatter::convert("var p = n ? 1 : 2", "res://a.gdb", false, GDScriptFormatter::get_preset("godot"));
			CHECK(converted.error == OK);
			CHECK(converted.output == "var p = 1 if n else 2\n");
		}
	}

	SUBCASE("A respelled operator never touches a word") {
		CHECK(_format_or_fail("func f(v):\n\treturn \"a\" if v else! \"b\"\n", "res://a.gd", "godot") == "func f(v):\n\treturn \"a\" if v else not \"b\"\n");
	}

	SUBCASE("A statement after a `}` gets its own line, and the blocks around it span lines") {
		CHECK(_format_or_fail("func f(x) {\n\tif x { if x { g() } h() }\n}\n", "res://a.gdb", "js") == "func f(x) {\n    if x {\n        if x { g() }\n        h()\n    }\n}\n");
		CHECK(_format_or_fail("func f() {\n}func g() {\n}\n", "res://a.gdb", "js") == "func f() {\n}\n\nfunc g() {\n}\n");
	}
}

TEST_CASE("[Modules][GDScript] Converter between .gd and .gdb") {
	if (!GDScriptTokenizer::is_braced_path("a.gdb")) {
		return; // Braced GDScript is compiled out.
	}
	if (!_converter_available()) {
		return; // A release template runs the tests too.
	}

	SUBCASE(".gd to .gdb keeps every line") {
		const String source =
				"class Inner extends RefCounted:\n"
				"\tvar p: int:\n"
				"\t\tget:\n"
				"\t\t\treturn 1\n"
				"\n"
				"\n"
				"func f(x):\n"
				"\tif x: print(1)\n"
				"\telif x == 2:\n"
				"\t\tprint(2) # two\n"
				"\telse:\n"
				"\t\tmatch x:\n"
				"\t\t\t_:\n"
				"\t\t\t\tpass\n"
				"\tvar arr = [1].map(func(v): return v * 2)\n"
				"\treturn arr\n";
		const String expected =
				"class Inner extends RefCounted {\n"
				"\tvar p: int {\n"
				"\t\tget {\n"
				"\t\t\treturn 1 } } }\n"
				"\n"
				"\n"
				"func f(x) {\n"
				"\tif x { print(1) }\n"
				"\telif x == 2 {\n"
				"\t\tprint(2) } # two\n"
				"\telse {\n"
				"\t\tmatch x {\n"
				"\t\t\t_ {\n"
				"\t\t\t\tpass } } }\n"
				"\tvar arr = [1].map(func(v) { return v * 2 })\n"
				"\treturn arr }\n";
		const GDScriptFormatter::Result result = GDScriptFormatter::convert(source, "res://a.gd", true, GDScriptFormatter::get_preset("js"));
		CHECK_MESSAGE(result.error == OK, result.message);
		CHECK(result.output == expected);
	}

	SUBCASE(".gdb to .gd") {
		const String source =
				"func f(x) {\n"
				"    if x { print(1) } else if x == 2 { print(2) }\n"
				"    if x { if x { print(3) } }\n"
				"    var fns = [\n"
				"        func() {\n"
				"            return 1 },\n"
				"    ]\n"
				"    var y = 1 /* inline */ + 2 // trailing\n"
				"    var empty = func() {}\n"
				"    return [fns, y, empty]\n"
				"}\n";
		const String expected =
				"func f(x):\n"
				"\tif x: print(1)\n"
				"\telif x == 2: print(2)\n"
				"\tif x:\n"
				"\t\tif x: print(3)\n"
				"\tvar fns = [\n"
				"\t\tfunc():\n"
				"\t\t\treturn 1,\n"
				"\t]\n"
				"\tvar y = 1 + 2 # trailing  # inline\n"
				"\tvar empty = func(): pass\n"
				"\treturn [fns, y, empty]\n";
		const GDScriptFormatter::Result result = GDScriptFormatter::convert(source, "res://a.gdb", false, GDScriptFormatter::get_preset("godot"));
		CHECK_MESSAGE(result.error == OK, result.message);
		CHECK(result.output == expected);
	}

	SUBCASE("Refuses code that does not parse") {
		CHECK(GDScriptFormatter::convert("func f(:\n", "res://a.gd", true, GDScriptFormatter::get_preset("godot")).error != OK);
		CHECK(GDScriptFormatter::convert("func f() {\n", "res://a.gdb", false, GDScriptFormatter::get_preset("godot")).error != OK);
	}

	SUBCASE("A negative number pattern after a branch") {
		// The block's "}" ends a statement, so `-1` after it is one number however the braces are laid out; it used
		// to read as a minus and a number after `r = 1 }`, and the formatter refused the conversion.
		const String source =
				"func f(v):\n"
				"\tvar r = 0\n"
				"\tmatch v:\n"
				"\t\t3.0:\n"
				"\t\t\tr = 1\n"
				"\t\t-1:\n"
				"\t\t\tr = 2\n"
				"\treturn r\n";
		const GDScriptFormatter::Result result = GDScriptFormatter::convert(source, "res://a.gd", false, GDScriptFormatter::get_preset("godot"));
		CHECK_MESSAGE(result.error == OK, result.message);
		CHECK(result.output.contains("\t\t-1 {\n"));
	}
}

#ifdef TOOLS_ENABLED
TEST_CASE("[Modules][GDScript] Braced GDScript documentation comments") {
	if (!GDScriptTokenizer::is_braced_path("a.gdb")) {
		return; // Braced GDScript is compiled out.
	}
	const String code =
			"/** A braced class. */\n"
			"extends Node\n"
			"\n"
			"/**\n"
			" * Adds one.\n"
			" * @deprecated: Use add_two.\n"
			" */\n"
			"func add_one(x: int) -> int { return x + 1 }\n"
			"\n"
			"/// Doubles.\n"
			"func double(x: int) -> int { return x * 2 }\n";
	GDScriptParser parser;
	REQUIRE(parser.parse(code, "res://docs.gdb", false) == OK);
	const GDScriptParser::ClassNode *head = parser.get_tree();
	CHECK(head->doc_data.brief == "A braced class.");
	const GDScriptParser::FunctionNode *add_one = head->get_member("add_one").function;
	CHECK(add_one->doc_data.description == "Adds one.");
	CHECK(add_one->doc_data.is_deprecated);
	CHECK(add_one->doc_data.deprecated_message == "Use add_two.");
	CHECK(head->get_member("double").function->doc_data.description == "Doubles.");

	// Converting to `.gd` keeps them as `##` comments.
	const GDScriptFormatter::Result result = GDScriptFormatter::convert(code, "res://docs.gdb", false, GDScriptFormatter::get_preset("godot"));
	REQUIRE(result.error == OK);
	CHECK(result.output.contains("## Adds one.\n## @deprecated: Use add_two.\nfunc add_one(x: int) -> int:"));
}

TEST_CASE("[Modules][GDScript] Script editor hooks for braced GDScript") {
	const GDScriptEditorLanguage *language = GDScriptEditorLanguage::get_singleton();
	REQUIRE(language != nullptr);

	// `.gd` keeps the language's own behavior.
	CHECK(language->get_comment_delimiters_for_path("res://a.gd").is_empty());
	CHECK_FALSE(language->uses_brace_blocks("res://a.gd"));
	CHECK(language->can_reformat_code("res://a.gd"));

	if (!GDScriptTokenizer::is_braced_path("a.gdb")) {
		return; // Braced GDScript is compiled out.
	}

	CHECK(language->get_comment_delimiters_for_path("res://a.gdb")[0] == "//");
	CHECK(language->get_doc_comment_delimiters_for_path("res://a.gdb")[0] == "///");
	CHECK(language->uses_brace_blocks("res://a.gdb"));

	SUBCASE("Auto Indent follows braces and skips strings and comments") {
		String code =
				"func f() {\n"
				"        if x {\n"
				"a(\"{\") // {\n"
				"  }\n"
				"/* { */ b(\n"
				"c)\n"
				"}\n";
		language->format_code_for_path(code, 0, 6, "res://a.gdb");
		CHECK(code ==
				"func f() {\n"
				"\tif x {\n"
				"\t\ta(\"{\") // {\n"
				"\t}\n"
				"\t/* { */ b(\n"
				"\t\tc)\n"
				"}\n");
	}

	SUBCASE("A signal's callback is found and written in the file's own form") {
		const String code =
				"extends Node\n"
				"\n"
				"// It's a comment.\n"
				"class Inner {\n"
				"\tfunc _on_pressed() {\n"
				"\t}\n"
				"}\n"
				"\n"
				"func _ready() -> void {\n"
				"\tvar d = { \"a\": 1 }\n"
				"}\n"
				"\n"
				"func _on_timeout() -> void {\n"
				"\tpass\n"
				"}\n";
		CHECK(language->find_function_for_path("_ready", code, "res://a.gdb") == 9);
		CHECK(language->find_function_for_path("_on_timeout", code, "res://a.gdb") == 13);
		CHECK(language->find_function_for_path("_on_pressed", code, "res://a.gdb") == -1); // Not top level.
		CHECK(language->find_function_for_path("_ready", "func _ready():\n\tpass\n", "res://a.gd") == 1);

		// What GDScriptLanguage::make_function() writes (it reads the editor settings, which tests do not have).
		const String func = "func _on_button_pressed() -> void:\n\tpass # Replace with function body.\n";
		const String braced = language->adapt_template_for_path(func, "res://a.gdb");
		CHECK(braced.begins_with("func _on_button_pressed()"));
		CHECK(braced.contains("{"));
		CHECK(braced.strip_edges().ends_with("}"));
		CHECK(language->adapt_template_for_path(func, "res://a.gd") == func);
		CHECK(language->find_function_for_path("_on_button_pressed", code + "\n" + braced, "res://a.gdb") == 17);
	}

	SUBCASE("Path strings follow a conversion") {
		HashMap<String, String> renames;
		renames["res://scripts/a.gd"] = "res://scripts/a.gdb";
		String code =
				"const A = preload(\"res://scripts/a.gd\")\n"
				"const B = preload(\"a.gd\")\n"
				"const C = preload('../scripts/a.gd')\n"
				"var other = \"res://scripts/b.gd\" # \"res://scripts/a.gd\" in a comment stays\n";
		CHECK(GDScriptBracedConversion::update_path_strings(code, "res://scripts/user.gd", renames) == 3);
		CHECK(code ==
				"const A = preload(\"res://scripts/a.gdb\")\n"
				"const B = preload(\"a.gdb\")\n"
				"const C = preload('../scripts/a.gdb')\n" // Kept as written; only the extension changes.
				"var other = \"res://scripts/b.gd\" # \"res://scripts/a.gd\" in a comment stays\n");
	}

	SUBCASE("Templates follow the file they create") {
		const String indented = "extends Node\n\n\nfunc _ready() -> void:\n\tpass\n";
		const String braced = language->adapt_template_for_path(indented, "res://new.gdb");
		CHECK(braced.contains("func _ready() -> void {"));
		CHECK(language->adapt_template_for_path(indented, "res://new.gd") == indented);
		CHECK(language->adapt_template_for_path(braced, "res://new.gd").contains("func _ready() -> void:"));
	}

	SUBCASE("A comment ending a block's last line stays on that line (task 239)") {
		const String indented = "extends Node\n\n\nfunc _ready() -> void:\n\tpass # Replace with function body.\n\n\nfunc f(a):\n\tif a:\n\t\tprint(a) # said\n\telse:\n\t\tpass # nothing\n";
		const String braced = language->adapt_template_for_path(indented, "res://new.gdb");
		CHECK(braced.contains("Replace with function body.\n}"));
		CHECK_FALSE(braced.contains("} # Replace"));
		CHECK_FALSE(braced.contains("}  # Replace"));
		CHECK(braced.contains("# said\n\t}"));
		CHECK(braced.contains("# nothing\n\t}\n}"));
		// And back: the comments are where they were.
		const String back = language->adapt_template_for_path(braced, "res://new.gd");
		CHECK(back.contains("# Replace with function body.\n\n"));
		CHECK(back.contains("# said\n\telse:"));
	}

	SUBCASE("Reformat Code") {
		String formatted;
		int error_line = 0;
		String error;
		CHECK(language->reformat_code("func f(){\nif a{b()}\n}\n", "res://a.gdb", formatted, error_line, error) == OK);
		// The indentation depends on whichever `.editorconfig` applies to `res://`, so only the layout is checked.
		const Vector<String> lines = formatted.split("\n");
		REQUIRE(lines.size() == 4);
		CHECK(lines[0] == "func f() {");
		CHECK(lines[1].strip_edges() == "if a { b() }");
		CHECK(lines[1] != lines[1].strip_edges()); // Indented.
		CHECK(lines[2] == "}");
		CHECK(language->reformat_code("func f(){\n", "res://a.gdb", formatted, error_line, error) != OK);
		CHECK(error_line == 1);
	}

	SUBCASE("Reformat Code on selected lines") {
		String formatted;
		int error_line = 0;
		String error;
		CHECK(language->reformat_code("func f() {\nvar x=1\nvar y=2\n}\n", "res://a.gdb", formatted, error_line, error, { Vector2i(3, 3) }) == OK);
		const Vector<String> lines = formatted.split("\n");
		REQUIRE(lines.size() == 5);
		CHECK(lines[1] == "var x=1"); // Not selected.
		CHECK(lines[2].strip_edges() == "var y = 2");
	}
}
#endif // TOOLS_ENABLED

// The `rider` preset (board task 308): what Rider's own GDScript formatter makes of a `.gd` file. Every expected text below
// is Rider's output for that source, recorded by `webgpu_tests/gdscript_rider_format/record.sh`; the corpus tier there holds
// many more files.
TEST_CASE("[Modules][GDScript] Formatter: the rider preset lays code out as Rider does") {
	SUBCASE("Spacing: `a: int=1`, `{a: 1}`, `if (x)`, one space inside calls") {
		const String source =
				"extends Node\n"
				"var table={\"a\":1,\"b\":[1,2,3]}\n"
				"enum E {A,B}\n"
				"signal sig(a,b)\n"
				"func f(a:int=1,b:=2,c=3)->int:\n"
				"\tvar x=a+b*c\n"
				"\tvar y = foo( 1,2 )[ 0 ]\n"
				"\tif(x>1):\n"
				"\t\treturn (x)\n"
				"\twhile (x):\n"
				"\t\tx-=1\n"
				"\tassert( x )\n"
				"\treturn x\n";
		const String expected =
				"extends Node\n"
				"\n"
				"var table = {\"a\": 1, \"b\": [1, 2, 3]}\n"
				"enum E {A, B}\n"
				"signal sig(a, b)\n"
				"func f(a: int=1, b:=2, c=3) -> int:\n"
				"\tvar x = a + b * c\n"
				"\tvar y = foo(1, 2)[0]\n"
				"\tif (x > 1):\n"
				"\t\treturn (x)\n"
				"\twhile (x):\n"
				"\t\tx -= 1\n"
				"\tassert(x)\n"
				"\treturn x\n";
		CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
	}

	SUBCASE("Comments: two spaces before a trailing one, own-line comments between the blocks around them") {
		const String source =
				"extends Node\n"
				"var a = 1 # one space\n"
				"var b = 2 #no space\n"
				"var c = 3    # many spaces\n"
				"func f(): # after colon\n"
				"\tpass # after pass\n"
				"\t# own line\n"
				"\t\t# deeper own line\n"
				"\tvar x = 1\n"
				"\t# col one comment\n"
				"# col zero comment in the function\n"
				"\treturn x\n"
				"# col zero after the function\n";
		const String expected =
				"extends Node\n"
				"\n"
				"var a = 1  # one space\n"
				"var b = 2  #no space\n"
				"var c = 3  # many spaces\n"
				"func f():  # after colon\n"
				"\tpass  # after pass\n"
				"\t# own line\n"
				"\t# deeper own line\n"
				"\tvar x = 1\n"
				"\t# col one comment\n"
				"\t# col zero comment in the function\n"
				"\treturn x\n"
				"# col zero after the function\n";
		CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
	}

	SUBCASE("Blank lines around members: only the excess goes, the header gets one, annotations keep their member") {
		const String source =
				"extends Node\n"
				"class_name Foo\n"
				"var a = 1\n"
				"var b = 2\n"
				"func f():\n"
				"\tpass\n"
				"func g():\n"
				"\tpass\n"
				"\n"
				"\n"
				"\n"
				"func h():\n"
				"\tpass\n"
				"var c = 3\n"
				"signal s\n"
				"enum E {A}\n"
				"class Inner:\n"
				"\n"
				"\tvar x = 1\n"
				"\tfunc m():\n"
				"\t\tpass\n"
				"\n"
				"\n"
				"\tfunc n():\n"
				"\t\tpass\n"
				"\tvar y = 2\n"
				"@export_group(\"G\")\n"
				"\n"
				"@export var z = 3\n"
				"@export var tail = 4\n";
		const String expected =
				"extends Node\n"
				"class_name Foo\n"
				"\n"
				"var a = 1\n"
				"var b = 2\n"
				"func f():\n"
				"\tpass\n"
				"func g():\n"
				"\tpass\n"
				"\n"
				"\n"
				"func h():\n"
				"\tpass\n"
				"var c = 3\n"
				"signal s\n"
				"enum E {A}\n"
				"class Inner:\n"
				"\tvar x = 1\n"
				"\tfunc m():\n"
				"\t\tpass\n"
				"\n"
				"\tfunc n():\n"
				"\t\tpass\n"
				"\tvar y = 2\n"
				"@export_group(\"G\")\n"
				"@export var z = 3\n"
				"@export var tail = 4\n";
		CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
	}

	SUBCASE("Blank lines in code: one in a block, two inside brackets") {
		const String source =
				"func f():\n"
				"\n"
				"\tvar a = 1\n"
				"\n"
				"\n"
				"\tvar b = 2\n"
				"\tif a:\n"
				"\n"
				"\t\tpass\n"
				"\tvar c = [\n"
				"\t\t1,\n"
				"\n"
				"\n"
				"\t\t2,\n"
				"\t]\n"
				"\treturn b\n";
		const String expected =
				"func f():\n"
				"\n"
				"\tvar a = 1\n"
				"\n"
				"\tvar b = 2\n"
				"\tif a:\n"
				"\n"
				"\t\tpass\n"
				"\tvar c = [\n"
				"\t\t1,\n"
				"\n"
				"\n"
				"\t\t2,\n"
				"\t]\n"
				"\treturn b\n";
		CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
	}

	SUBCASE("Continuation lines: two levels in calls, parameter lists and after a backslash, the closing bracket at the opener") {
		const String source =
				"func f(a, b):\n"
				"\tvar x = foo(\n"
				"\t1,\n"
				"\t2\n"
				"\t)\n"
				"\tvar y = foo(1,\n"
				"\t2)\n"
				"\tvar v = 1 + \\\n"
				"\t2\n"
				"\tif (a and\n"
				"\tb):\n"
				"\t\tpass\n"
				"\treturn foo(bar(\n"
				"\t1,\n"
				"\t2))\n"
				"func g(\n"
				"a,\n"
				"b\n"
				") -> void:\n"
				"\tpass\n";
		const String expected =
				"func f(a, b):\n"
				"\tvar x = foo(\n"
				"\t\t\t1,\n"
				"\t\t\t2\n"
				"\t)\n"
				"\tvar y = foo(1,\n"
				"\t\t\t2)\n"
				"\tvar v = 1 + \\\n"
				"\t\t\t2\n"
				"\tif (a and\n"
				"\t\t\tb):\n"
				"\t\tpass\n"
				"\treturn foo(bar(\n"
				"\t\t\t1,\n"
				"\t\t\t2))\n"
				"func g(\n"
				"\t\ta,\n"
				"\t\tb\n"
				") -> void:\n"
				"\tpass\n";
		CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
	}

	SUBCASE("Continuation lines: one level in arrays, dictionaries and enums") {
		const String source =
				"func f(a, b):\n"
				"\tvar z = [\n"
				"1,\n"
				"[\n"
				"2,\n"
				"3\n"
				"]\n"
				"]\n"
				"\tvar w = {\n"
				"\"a\": 1,\n"
				"\"b\": [\n"
				"1,\n"
				"],\n"
				"}\n"
				"\treturn z\n"
				"enum E {\n"
				"A,\n"
				"B\n"
				"}\n";
		const String expected =
				"func f(a, b):\n"
				"\tvar z = [\n"
				"\t\t1,\n"
				"\t\t[\n"
				"\t\t\t2,\n"
				"\t\t\t3\n"
				"\t\t]\n"
				"\t]\n"
				"\tvar w = {\n"
				"\t\t\"a\": 1,\n"
				"\t\t\"b\": [\n"
				"\t\t\t1,\n"
				"\t\t],\n"
				"\t}\n"
				"\treturn z\n"
				"enum E {\n"
				"\tA,\n"
				"\tB\n"
				"}\n";
		CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
	}

	SUBCASE("Continuation lines: annotation arguments are indented like an array") {
		const String source =
				"@export_custom(\n"
				"PROPERTY_HINT_ENUM,\n"
				"\"a,b\") var p\n";
		const String expected =
				"@export_custom(\n"
				"\tPROPERTY_HINT_ENUM,\n"
				"\t\"a,b\") var p\n";
		CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
	}

	SUBCASE("Long lines (120 columns): filled item by item, a trailing comment counts, strings and operators are not broken") {
		const String source =
				"func very_long_function_name_with_many_parameters(first_parameter: int, second_parameter: String, third_parameter: Array, fourth: Dictionary) -> void:\n"
				"\tpass\n"
				"func f():\n"
				"\tvar result = some_object.some_method(first_argument_value, second_argument_value, third_argument_value, fourth_argument_value)\n"
				"\tvar arr = [first_element_value, second_element_value, third_element_value, fourth_element_value, fifth_element_value]\n"
				"\tvar d = {\"first_key\": first_value_expression, \"second_key\": [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23], \"third\": 3}\n"
				"\tvar cond = first_condition_is_true and second_condition_is_true and third_condition_is_true and fourth_condition_is_true\n"
				"\tvar s = \"a very long string literal that goes on and on and on and on and on and on and on and on and on and on and on\"\n"
				"\tsome_function_call(arg1, other_function_call(arg2, arg3, arg4, arg5, arg6, arg7, arg8, arg9, arg10, arg11, arg12), arg13)\n"
				"\tvar t = foo(first_argument_value_to_the_function, second_argument_value_to_the_function)  # a comment that makes the line longer\n"
				"\treturn\n"
				"static func flat(p_color: Color, p_radius:=0, p_border:=Color(0, 0, 0, 0), p_border_w:=0, p_pad:=Vector4(0, 0, 0, 0)) -> StyleBoxFlat:\n"
				"\tpass\n";
		const String expected =
				"func very_long_function_name_with_many_parameters(first_parameter: int, second_parameter: String,\n"
				"\t\tthird_parameter: Array, fourth: Dictionary) -> void:\n"
				"\tpass\n"
				"func f():\n"
				"\tvar result = some_object.some_method(first_argument_value, second_argument_value, third_argument_value,\n"
				"\t\t\tfourth_argument_value)\n"
				"\tvar arr = [first_element_value, second_element_value, third_element_value, fourth_element_value,\n"
				"\t\tfifth_element_value]\n"
				"\tvar d = {\"first_key\": first_value_expression,\n"
				"\t\t\"second_key\": [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23], \"third\": 3}\n"
				"\tvar cond = first_condition_is_true and second_condition_is_true and third_condition_is_true and fourth_condition_is_true\n"
				"\tvar s = \"a very long string literal that goes on and on and on and on and on and on and on and on and on and on and on\"\n"
				"\tsome_function_call(arg1, other_function_call(arg2, arg3, arg4, arg5, arg6, arg7, arg8, arg9, arg10, arg11, arg12),\n"
				"\t\t\targ13)\n"
				"\tvar t = foo(first_argument_value_to_the_function,\n"
				"\t\t\tsecond_argument_value_to_the_function)  # a comment that makes the line longer\n"
				"\treturn\n"
				"static func flat(p_color: Color, p_radius:=0, p_border:=Color(0, 0, 0, 0), p_border_w:=0,\n"
				"\t\tp_pad:=Vector4(0, 0, 0, 0)) -> StyleBoxFlat:\n"
				"\tpass\n";
		CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
	}
}

TEST_CASE("[Modules][GDScript] Formatter: the rider preset wraps a call that is the only argument of another call") {
	// Rider puts the inner call on its own line (Rider 2026.3.1, `webgpu_tests/gdscript_rider_format` rules/wrap_nested.gd), then
	// fills it. A member call (`a.g(...)`) is not moved, and a call with an argument before it is broken at the comma instead.
	const String source =
			"func f():\n"
			"\tvar a = outer_function(inner_function(second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value, sixth_argument_value_that_is_long))\n"
			"\tvar b = outer_function(inner_function(single_argument_that_is_very_long_indeed_and_more_and_more_and_more_and_more_long_ident))\n"
			"\tvar c = outer_function(short_arg, inner_function(second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value, sixth_argument_value_that_is_long))\n"
			"\tvar d = object.method_name(other.inner_function(second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value, sixth_argument_value_that_is_long))\n";
	const String expected =
			"func f():\n"
			"\tvar a = outer_function(\n"
			"\t\t\tinner_function(second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value,\n"
			"\t\t\t\t\tsixth_argument_value_that_is_long))\n"
			"\tvar b = outer_function(\n"
			"\t\t\tinner_function(single_argument_that_is_very_long_indeed_and_more_and_more_and_more_and_more_long_ident))\n"
			"\tvar c = outer_function(short_arg,\n"
			"\t\t\tinner_function(second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value,\n"
			"\t\t\t\t\tsixth_argument_value_that_is_long))\n"
			"\tvar d = object.method_name(other.inner_function(second_argument_value, third_argument_value, fourth_argument_value,\n"
			"\t\t\tfifth_argument_value, sixth_argument_value_that_is_long))\n";
	CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
}

TEST_CASE("[Modules][GDScript] Formatter: the rider preset keeps what Rider's own output gets wrong") {
	// Rider (2026.3.1) writes `! a` and `~ a` (against its own "around unary operators" setting), `a %b` (it reads `%b` as a
	// node path), ` ;`, drops the indentation of an inner class's first `enum` or `const` (which no longer parses) and
	// splits `a ??= 1`. None of that is copied.
	const String source =
			"func f(a, b):\n"
			"\tvar x = !a\n"
			"\tvar y = a<b\n"
			"\tvar z = a%b\n"
			"\tvar w = ~a\n"
			"\tprint(x); print(y)\n"
			"class A:\n"
			"\tenum E {A}\n"
			"\tconst C = 1\n";
	const String expected =
			"func f(a, b):\n"
			"\tvar x = !a\n"
			"\tvar y = a < b\n"
			"\tvar z = a % b\n"
			"\tvar w = ~a\n"
			"\tprint(x); print(y)\n"
			"class A:\n"
			"\tenum E {A}\n"
			"\tconst C = 1\n";
	CHECK(_format_or_fail(source, "res://a.gd", "rider") == expected);
}

TEST_CASE("[Modules][GDScript] Formatter: the rider preset follows Rider's code style settings") {
	// The settings a Rider plugin sends (`.editorconfig` spelling), one at a time against the defaults. A setting that
	// changed nothing would fail here.
	const String path = OS::get_singleton()->get_user_data_dir().path_join("rider_style_test").path_join("a.gd");
	auto format = [&](const String &p_source, const HashMap<String, String> &p_settings) {
		const GDScriptFormatter::Options options = GDScriptFormatter::get_options_for_path(path, String(), p_settings);
		const GDScriptFormatter::Result result = GDScriptFormatter::format(p_source, path, options);
		CHECK_MESSAGE(result.error == OK, vformat("Formatting failed at line %d: %s", result.line, result.message));
		return result.output;
	};
	auto with = [](const String &p_key, const String &p_value) {
		HashMap<String, String> settings;
		settings[p_key] = p_value;
		return settings;
	};
	const HashMap<String, String> none;

	const String parameters = "func f(a: int=1, b:=2):\n\tpass\n";
	CHECK(format(parameters, none) == parameters);
	CHECK(format(parameters, with("gdscript_space_around_eq_in_parameter", "true")) == "func f(a: int = 1, b := 2):\n\tpass\n");

	const String braces = "var d = {\"a\": 1}\n";
	CHECK(format(braces, none) == braces);
	CHECK(format(braces, with("gdscript_spaces_in_braces", "true")) == "var d = { \"a\": 1 }\n");

	const String spacing = "var a = [1, 2]\nvar b = f(1+2*3)\nvar c = 1<2\nfunc g() -> int:\n\treturn 1\n";
	CHECK(format(spacing, none).contains("var b = f(1 + 2 * 3)"));
	CHECK(format(spacing, with("gdscript_space_around_additive", "false")).contains("var b = f(1+2 * 3)"));
	CHECK(format(spacing, with("gdscript_space_around_multiplicative", "false")).contains("var b = f(1 + 2*3)"));
	CHECK(format(spacing, with("gdscript_space_around_relational", "false")).contains("var c = 1<2"));
	CHECK(format(spacing, with("gdscript_space_around_arrow", "false")).contains("func g()->int:"));
	CHECK(format(spacing, with("gdscript_space_after_comma", "false")).contains("var a = [1,2]"));
	CHECK(format(spacing, with("gdscript_space_within_brackets", "true")).contains("var a = [ 1, 2 ]"));
	CHECK(format(spacing, with("gdscript_space_within_parentheses", "true")).contains("var b = f( 1 + 2 * 3 )"));
	CHECK(format("var a=1\n", with("gdscript_space_around_assignment", "false")) == "var a=1\n");

	const String blanks = "var a = 1\nfunc f():\n\tpass\n\n\n\n\nfunc g():\n\tpass\n";
	CHECK(format(blanks, none) == "var a = 1\nfunc f():\n\tpass\n\n\nfunc g():\n\tpass\n");
	CHECK(format(blanks, with("gdscript_blank_max_around_top_level", "1")) == "var a = 1\nfunc f():\n\tpass\n\nfunc g():\n\tpass\n");
	CHECK(format(blanks, with("gdscript_blank_min_around_top_level", "1")) == "var a = 1\n\nfunc f():\n\tpass\n\n\nfunc g():\n\tpass\n");
	const String variables = "var a = 1\n\n\nvar b = 2\n";
	CHECK(format(variables, none) == "var a = 1\n\nvar b = 2\n");
	CHECK(format(variables, with("gdscript_blank_max_between_variables", "2")) == variables);
	const String suite = "func f():\n\tvar a = 1\n\n\n\tvar b = 2\n\treturn [\n\t\ta,\n\n\n\n\t\tb]\n";
	CHECK(format(suite, none) == "func f():\n\tvar a = 1\n\n\tvar b = 2\n\treturn [\n\t\ta,\n\n\n\t\tb]\n");
	CHECK(format(suite, with("gdscript_blank_max_in_suite", "2")).contains("var a = 1\n\n\n\tvar b = 2"));
	CHECK(format(suite, with("gdscript_blank_max_in_brackets", "1")).contains("a,\n\n\t\tb]"));
	CHECK(format("extends Node\nvar a = 1\n", none) == "extends Node\n\nvar a = 1\n");
	CHECK(format("extends Node\nvar a = 1\n", with("gdscript_blank_min_after_header", "0")) == "extends Node\nvar a = 1\n");

	const String continuation = "var a = f(\n1,\n2\n)\nvar b = [\n1,\n2\n]\n";
	CHECK(format(continuation, none) == "var a = f(\n\t\t1,\n\t\t2\n)\nvar b = [\n\t1,\n\t2\n]\n");
	CHECK(format(continuation, with("gdscript_paren_continuation", "1")) == "var a = f(\n\t1,\n\t2\n)\nvar b = [\n\t1,\n\t2\n]\n");
	CHECK(format(continuation, with("gdscript_bracket_continuation", "2")).contains("var b = [\n\t\t1,"));

	const String longer = "var a = f(first_argument_value, second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value)\n";
	CHECK(format(longer, none).count("\n") == 2); // Wrapped once, at 120.
	CHECK(format(longer, with("max_line_length", "off")) == longer);
	CHECK(format(longer, with("max_line_length", "60")).count("\n") > 2);
	CHECK(format("var a = 1 # c\n", with("gdscript_comment_gap", "1")) == "var a = 1 # c\n");
	CHECK(format("var a = 1 # c\n", none) == "var a = 1  # c\n");

	CHECK(format("func f():\n\tpass\n", with("indent_style", "space")) == "func f():\n    pass\n");
	CHECK(format("func f():\n\tpass\n", with("indent_size", "2")) == "func f():\n\tpass\n");
	// Another preset replaces the layout as a whole.
	CHECK(format("var a = 1\nfunc f(a: int=1):\n\tpass\n", with("gdscript_preset", "godot")) == "var a = 1\n\n\nfunc f(a: int = 1):\n\tpass\n");

	// `.editorconfig` is above the settings an editor passes.
	const String directory = path.get_base_dir();
	DirAccess::make_dir_recursive_absolute(directory);
	{
		Ref<FileAccess> file = FileAccess::open(directory.path_join(".editorconfig"), FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("root = true\n[*.gd]\ngdscript_space_around_eq_in_parameter = true\ngdscript_blank_max_around_top_level = 1\n");
	}
	HashMap<String, String> editor;
	editor["gdscript_space_around_eq_in_parameter"] = "false";
	editor["gdscript_blank_max_around_top_level"] = "2";
	editor["gdscript_space_around_additive"] = "false";
	const GDScriptFormatter::Options options = GDScriptFormatter::get_options_for_path(path, String(), editor);
	CHECK(options.space_around_eq_in_parameter);
	CHECK(options.blank_max_around_top_level == 1);
	CHECK(!options.space_around_additive); // Not in `.editorconfig`: the editor's stays.
	DirAccess::remove_absolute(directory.path_join(".editorconfig"));
	DirAccess::remove_absolute(directory);
}

TEST_CASE("[Modules][GDScript] Formatter: the rider preset on braced GDScript") {
	if (!GDScriptTokenizer::is_braced_path("a.gdb")) {
		return; // Built without braced GDScript.
	}
	// The same layout as `.gd`, with the braces on the header line. The spellings (`&&`, `//`) are the file's own.
	const String source =
			"extends Node\n"
			"var table={\"a\":1}\n"
			"func f(a:int=1,b:=2)->int{\n"
			"if a&&b{return 1}\n"
			"var x=[\n1,\n2\n]\n"
			"foo(1,\n2) // trailing\n"
			"return x\n"
			"}\n";
	const String expected =
			"extends Node\n"
			"\n"
			"var table = {\"a\": 1}\n"
			"func f(a: int=1, b:=2) -> int {\n"
			"\tif a && b { return 1 }\n"
			"\tvar x = [\n"
			"\t\t1,\n"
			"\t\t2\n"
			"\t]\n"
			"\tfoo(1,\n"
			"\t\t\t2)  // trailing\n"
			"\treturn x\n"
			"}\n";
	CHECK(_format_or_fail(source, "res://a.gdb", "rider") == expected);
	// Long lines fill and blank lines are clamped as in `.gd`.
	const String longer =
			"func f() {\n"
			"var a = f(first_argument_value, second_argument_value, third_argument_value, fourth_argument_value, fifth_argument_value)\n"
			"\n\n\n"
			"var b = 1\n"
			"}\n";
	const String expected_longer =
			"func f() {\n"
			"\tvar a = f(first_argument_value, second_argument_value, third_argument_value, fourth_argument_value,\n"
			"\t\t\tfifth_argument_value)\n"
			"\n"
			"\tvar b = 1\n"
			"}\n";
	CHECK(_format_or_fail(longer, "res://a.gdb", "rider") == expected_longer);
}

} // namespace GDScriptTests
