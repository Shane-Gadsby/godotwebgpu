/**************************************************************************/
/*  test_html_ui_format.h                                                 */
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

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/gui/code_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/editor/html_code_editor.h"
#include "modules/html_ui/language/lang_format.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"

// Reformat Code for .html and .css (task 283): the text laid out as Rider's default HTML and CSS style does, only white space
// changed, the same again when formatted twice, the page laid out the same afterwards, and the editor's action on top of it. The
// corpus tests (the parity fixtures, the examples, the user agent style sheets) look for their folder like the parity dump does:
// HTML_UI_PARITY_DIR, else modules/html_ui/tests/parity under the working folder.

namespace TestHtmlUIFormat {

using namespace HtmlUI;

static LangFormatOptions rider() {
	return LangFormatOptions(); // Four spaces, 120 columns, Rider's blank line limits.
}

static LangFormatResult run(const String &p_path, const String &p_text, const LangFormatOptions &p_options = rider(), const Vector<Vector2i> &p_ranges = Vector<Vector2i>()) {
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text);
	return lang_format(**doc, p_options, p_ranges);
}

static String format(const String &p_path, const String &p_text, const LangFormatOptions &p_options = rider()) {
	const LangFormatResult result = run(p_path, p_text, p_options);
	INFO(result.message);
	REQUIRE_EQ(result.error, OK);
	return result.text;
}

// ---- Rider's layout ----

TEST_CASE("[HtmlUI][Format] CSS: one declaration a line, spaces after colons and commas, a rule's braces opened and closed on their own lines") {
	const String input = R"FX(/* header */
.a{color:red;background:url(x.png) no-repeat}.b{margin:0 auto}


h1,h2,
h3>p , a:hover{font-size:2em;  line-height : 1.5; /* trailing */
transition:color .2s ease-in-out,
background .3s;}
@media (min-width:600px) and (max-width:900px){.card{padding:4px 8px!important}}
@keyframes spin{from{transform:rotate(0)}to{transform:rotate(360deg)}}
.empty{}
:root{--x:  #AbC;--json:{"a":1};--blank: ;--none:;-godot-theme:Button}
)FX";
	const String expected = R"FX(/* header */
.a {
    color: red;
    background: url(x.png) no-repeat
}

.b {
    margin: 0 auto
}


h1, h2,
h3 > p, a:hover {
    font-size: 2em;
    line-height: 1.5; /* trailing */
    transition: color .2s ease-in-out,
    background .3s;
}

@media (min-width: 600px) and (max-width: 900px) {
    .card {
        padding: 4px 8px !important
    }
}

@keyframes spin {
    from {
        transform: rotate(0)
    }
    to {
        transform: rotate(360deg)
    }
}

.empty {
}

:root {
    --x: #AbC;
    --json: {"a":1};
    --blank: ;
    --none:;
    -godot-theme: Button
}
)FX";
	CHECK_EQ(format("a.css", input), expected);
	// Formatted text is its own fixed point.
	CHECK_EQ(format("a.css", expected), expected);
}

TEST_CASE("[HtmlUI][Format] CSS: what Rider leaves alone stays: hex case, the last semicolon, values with their own colons") {
	// A hex colour keeps its case, a declaration its missing last semicolon, and `--j:{"a":1}` its text.
	const String out = format("a.css", "a{color:#ABC;--j:{\"a\":1}}");
	CHECK(out.contains("color: #ABC;"));
	CHECK(out.contains("--j: {\"a\":1}\n"));
	CHECK_FALSE(out.contains("{\"a\": 1}"));

	LangFormatOptions lower = rider();
	lower.hex_case = HEX_CASE_LOWER;
	CHECK(format("a.css", "a{color:#ABCDEF;background:#FfF}", lower).contains("color: #abcdef;"));
	LangFormatOptions upper = rider();
	upper.hex_case = HEX_CASE_UPPER;
	CHECK(format("a.css", "a{color:#abcdef}", upper).contains("color: #ABCDEF"));
	// The case of an id selector or a url is not a colour.
	CHECK(format("a.css", "#AbC{background:url(#Abc)}", lower).contains("#AbC {"));
}

TEST_CASE("[HtmlUI][Format] CSS: comments stay where they were, blank lines are kept up to the limit") {
	const String out = format("a.css", "a{/* first */color:red;/* after */\n\n\n\n/* own line */\nb:c}\n\n\n\n\nd{e:f}\n");
	CHECK_EQ(out, String("a { /* first */\n    color: red; /* after */\n\n\n    /* own line */\n    b: c\n}\n\n\nd {\n    e: f\n}\n"));
	LangFormatOptions tight = rider();
	tight.css_blank_lines_max = 1;
	tight.css_blank_lines_between_rules_min = 1;
	CHECK_EQ(format("a.css", "a{b:c}d{e:f}\n\n\n\ng{h:i}", tight), String("a {\n    b: c\n}\n\nd {\n    e: f\n}\n\ng {\n    h: i\n}"));
}

TEST_CASE("[HtmlUI][Format] HTML: block elements on their own lines, indented, except the children of html and body") {
	const String input = R"FX(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Messy   page</title>
<style>
body{margin:0}
.card,.panel>p{color:#FFF}
</style>
</head>
<body class="x">
<main class="menu"><header class="title"><p class="eyebrow">A game jam game</p>
<h1>Lantern Run</h1></header>
<nav class="buttons">
<button id="play" class="btn" on:click="_on_play">Play</button><button class="btn" on:click="_on_inventory">Inventory</button>
   <button class="btn danger"    on:click = "_on_quit">Quit</button>
</nav>
<ul><li>One</li><li>Two <b>bold</b> text</li></ul>
<p>Hello {{ user.name  }}!
   second line</p>
<img src="a.png"   />
<input type="text" name="field" class="a-very-long-class-name another-long-class-name" placeholder="Some placeholder text here" data-extra="1">
</main>
</body>
</html>
)FX";
	// Rider's layout, but for what would show on the page: the two buttons touch, so no line break is put between them (Rider breaks
	// there), and a `{{ }}` binding is one word whatever is inside it.
	const String expected = R"FX(<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="utf-8">
    <title>Messy page</title>
    <style>
        body {
            margin: 0
        }

        .card, .panel > p {
            color: #FFF
        }
    </style>
</head>
<body class="x">
<main class="menu">
    <header class="title"><p class="eyebrow">A game jam game</p>
        <h1>Lantern Run</h1></header>
    <nav class="buttons">
        <button id="play" class="btn" on:click="_on_play">Play</button><button class="btn" on:click="_on_inventory">
        Inventory
    </button>
        <button class="btn danger" on:click="_on_quit">Quit</button>
    </nav>
    <ul>
        <li>One</li>
        <li>Two <b>bold</b> text</li>
    </ul>
    <p>Hello {{ user.name }}!
        second line</p>
    <img src="a.png"/>
    <input type="text" name="field" class="a-very-long-class-name another-long-class-name"
           placeholder="Some placeholder text here" data-extra="1">
</main>
</body>
</html>
)FX";
	CHECK_EQ(format("a.html", input), expected);
	CHECK_EQ(format("a.html", expected), expected);
}

TEST_CASE("[HtmlUI][Format] HTML: preformatted text, scripts and comments keep their content") {
	const String input = R"FX(<div>
<!-- a comment
     over two lines -->
<pre>
   keep   this
      as is   </pre>
<textarea rows="2">  keep
   me </textarea>
<script>
    func _on_play():
        pass
</script>
<my-card bind:text="label" on:click="go( 1 )"><slot name="x"></slot></my-card>
<my-icon name="star"/>
<span> inline </span><span>two</span>
</div>
)FX";
	// A comment's lines are not moved, a script's text moves as a block (it is not formatted), a component's tag is part of its line.
	const String expected = R"FX(<div>
    <!-- a comment
     over two lines -->
    <pre>
   keep   this
      as is   </pre>
    <textarea rows="2">  keep
   me </textarea>
    <script>
        func _on_play():
            pass
    </script>
    <my-card bind:text="label" on:click="go( 1 )"><slot name="x"></slot></my-card>
    <my-icon name="star"/>
    <span> inline </span><span>two</span>
</div>
)FX";
	CHECK_EQ(format("a.html", input), expected);
	CHECK_EQ(format("a.html", expected), expected);
	// Inside <pre> and <textarea> every character stays.
	const String out = format("a.html", "<div><pre>\n  a   b\n\tc</pre><textarea>\n  x   y </textarea></div>");
	CHECK(out.contains("<pre>\n  a   b\n\tc</pre>"));
	CHECK(out.contains("<textarea>\n  x   y </textarea>"));
}

TEST_CASE("[HtmlUI][Format] HTML: white space that means something is not added or removed") {
	// Between inline things only an existing white space is kept (as one space, or the line break that was there).
	CHECK_EQ(format("a.html", "<p>a<b>b</b>c <i>d</i>\n\n\n\ne</p>"), String("<p>a<b>b</b>c <i>d</i>\n\n\n    e</p>"));
	// An element the page makes inline gets no white space between it and its neighbours where there was none (the edges of the list
	// are a block's, so those are laid out).
	CHECK_EQ(format("a.html", "<style>li{display:inline}</style><ul><li>a</li><li>b</li></ul>"), String("<style>li {\n    display: inline\n}</style>\n<ul>\n    <li>a</li><li>b</li>\n</ul>"));
	// A rule that reaches no element changes nothing: the blocks are laid out as Rider does.
	CHECK_EQ(format("a.html", "<style>.x{display:inline-block}</style><div>a</div><div>b</div>"), String("<style>.x {\n    display: inline-block\n}</style>\n<div>a</div>\n<div>b</div>"));
	// By class, by id and by the element's own style attribute: two of them that touch stay touching (one next to a block is at the
	// end of its line, and white space there shows nothing).
	CHECK_EQ(format("a.html", "<style>.x{display:inline-block}</style><div class=\"a x\">a</div><div class=\"x\">b</div>"), String("<style>.x {\n    display: inline-block\n}</style>\n<div class=\"a x\">a</div><div class=\"x\">b</div>"));
	CHECK_EQ(format("a.html", "<style>div{display:inline}</style><div>a</div><div>b</div>"), String("<style>div {\n    display: inline\n}</style>\n<div>a</div><div>b</div>"));
	CHECK_EQ(format("a.html", "<style>#i,#j{display:inline}</style><div id=\"i\">a</div><div id=\"j\">b</div>"), String("<style>#i, #j {\n    display: inline\n}</style>\n<div id=\"i\">a</div><div id=\"j\">b</div>"));
	CHECK_EQ(format("a.html", "<div style=\"display:inline\">a</div><div style=\"display:inline-block\">b</div>"), String("<div style=\"display:inline\">a</div><div style=\"display:inline-block\">b</div>"));
	CHECK_EQ(format("a.html", "<style>.x{display:inline-block}</style><div class=\"a x\">a</div><div>b</div>"), String("<style>.x {\n    display: inline-block\n}</style>\n<div class=\"a x\">a</div>\n<div>b</div>"));
	// The children of a flex container are blocks of their own: a line break between them shows nothing.
	CHECK_EQ(format("a.html", "<div style=\"display:flex\"><button>a</button><button>b</button></div>"), String("<div style=\"display:flex\">\n    <button>a</button>\n    <button>b</button>\n</div>"));
	CHECK_EQ(format("a.html", "<div><button>a</button><button>b</button></div>"), String("<div>\n    <button>a</button><button>b</button>\n</div>"));
	// A span's space inside stays; a div's goes.
	CHECK_EQ(format("a.html", "<span> x </span><div> y </div>"), String("<span> x </span>\n<div> y</div>"));
}

TEST_CASE("[HtmlUI][Format] HTML: attributes wrap where they pass the margin, aligned under the first, and keep their line breaks") {
	LangFormatOptions narrow = rider();
	narrow.max_line_length = 39;
	CHECK_EQ(format("a.html", "<div aaaa=\"1111\" bbbb=\"2222\" cccc=\"3333\" dddd=\"4444\">x</div>", narrow),
			String("<div aaaa=\"1111\" bbbb=\"2222\"\n     cccc=\"3333\" dddd=\"4444\">x\n</div>"));
	CHECK_EQ(format("a.html", "<div a=\"1\"\n  b=\"2\">x</div>"), String("<div a=\"1\"\n     b=\"2\">x\n</div>"));
	// Spaces around = and in the tag go; the value is as written.
	CHECK_EQ(format("a.html", "<a  href = 'x y'   class=b >t</a >"), String("<a href='x y' class=b>t</a>"));
	// Text wraps at a space.
	LangFormatOptions text = rider();
	text.max_line_length = 20;
	CHECK_EQ(format("a.html", "<p>aaa bbb ccc ddd eee fff</p>", text), String("<p>aaa bbb ccc ddd\n    eee fff</p>"));
}

TEST_CASE("[HtmlUI][Format] HTML and CSS: the dialect survives: {{ }}, bind:, on:, components, slots and -godot- properties") {
	const String html = "<my-card  bind:text = \"label\"   bind:class.active=\"on\" on:click='go( 1, \"a\" )'><slot  name=\"x\"></slot>{{  a  +  b  }} and {{ c }}</my-card>";
	LangFormatOptions unwrapped = rider();
	unwrapped.max_line_length = 0;
	CHECK_EQ(format("a.html", html, unwrapped), String("<my-card bind:text=\"label\" bind:class.active=\"on\" on:click='go( 1, \"a\" )'><slot name=\"x\"></slot>{{ a + b }} and {{ c }}</my-card>"));
	// Spaces in a binding are collapsed like any text's, except inside a string.
	CHECK_EQ(format("a.html", "<p>{{  a  +  \"b  c\"  }}</p>"), String("<p>{{ a + \"b  c\" }}</p>"));
	// A binding wraps at its spaces, and `(x{{ a }})` is one word.
	CHECK_EQ(format("a.html", "<p>(x{{ a }})</p>"), String("<p>(x{{ a }})</p>"));
	CHECK_EQ(format("a.css", "button{-godot-icon-max-width:4px;-godot-theme-type:Button}:-godot-gamepad{outline:0}"),
			String("button {\n    -godot-icon-max-width: 4px;\n    -godot-theme-type: Button\n}\n\n:-godot-gamepad {\n    outline: 0\n}"));
	// A style element inside a page, and a style attribute, which is left as written.
	CHECK_EQ(format("a.html", "<div style=\"color:red;  margin:0\"><style>a{b:c}</style></div>"), String("<div style=\"color:red;  margin:0\">\n    <style>a {\n        b: c\n    }</style>\n</div>"));
}

TEST_CASE("[HtmlUI][Format] Indentation, line ends and the final line break follow the options") {
	LangFormatOptions tabs = rider();
	tabs.indent = "\t";
	CHECK_EQ(format("a.html", "<div><ul><li>x</li></ul></div>", tabs), String("<div>\n\t<ul>\n\t\t<li>x</li>\n\t</ul>\n</div>"));
	LangFormatOptions crlf = rider();
	crlf.eol = "\r\n";
	crlf.final_newline = 1;
	CHECK_EQ(format("a.css", "a{b:c}", crlf), String("a {\r\n    b: c\r\n}\r\n"));
	// The text's own line ends are kept when none is asked for.
	CHECK_EQ(format("a.css", "a{b:c}\r\n"), String("a {\r\n    b: c\r\n}\r\n"));
	LangFormatOptions none = rider();
	none.final_newline = 0;
	CHECK_EQ(format("a.css", "a{b:c}\n\n\n", none), String("a {\n    b: c\n}"));
	LangFormatOptions flat = rider();
	flat.html_no_indent_children = "";
	CHECK_EQ(format("a.html", "<html><body><p>x</p></body></html>", flat), String("<html>\n    <body><p>x</p></body>\n</html>"));
}

TEST_CASE("[HtmlUI][Format] A file that cannot be read cleanly is refused with its line, never guessed at") {
	const char *broken[][2] = {
		{ "a.html", "<p>a</p>\n<!-- never closed\n<p>b</p>" },
		{ "a.html", "<p>a</p>\n</div>" },
		{ "a.html", "<p>a</p>\n<div class=\"x" },
		{ "a.css", "a{b:c\n" },
		{ "a.css", "a{b:c}\n}" },
		{ "a.css", "a{b:\"never closed\n}" },
	};
	const int lines[] = { 2, 2, 2, 1, 2, 1 };
	for (int i = 0; i < 6; i++) {
		const LangFormatResult result = run(broken[i][0], broken[i][1]);
		INFO(String(broken[i][1]));
		CHECK_NE(result.error, OK);
		CHECK_EQ(result.line, lines[i]);
		CHECK(result.text.is_empty());
	}
	CHECK_EQ(run("a.txt", "x").error, ERR_UNAVAILABLE);
}

TEST_CASE("[HtmlUI][Format] Only the lines asked for are laid out, and offsets follow their tokens") {
	const String text = "<div>\n<p>keep   this</p>\n<ul><li>a</li><li>b</li></ul>\n<p>and   this</p>\n</div>";
	Vector<Vector2i> ranges;
	ranges.push_back(Vector2i(3, 3));
	const LangFormatResult result = run("a.html", text, rider(), ranges);
	REQUIRE_EQ(result.error, OK);
	CHECK_EQ(result.text, String("<div>\n<p>keep   this</p>\n    <ul>\n        <li>a</li>\n        <li>b</li>\n    </ul>\n<p>and   this</p>\n</div>"));
	// The caret on the `b` of the second item.
	const int b = text.find("<li>b") + 4;
	CHECK_EQ(result.text.substr(result.map_offset(b), 1), String("b"));
	// And a caret before the range, and after it, stays on its character.
	const int p = text.find("keep");
	CHECK_EQ(result.text.substr(result.map_offset(p), 4), String("keep"));
	const int and_ = text.find("and");
	CHECK_EQ(result.text.substr(result.map_offset(and_), 3), String("and"));
	// A whole file: every token's characters are where the map says.
	const String page = "<ul><li>one</li>   <li>two   words</li></ul>";
	const LangFormatResult all = run("a.html", page);
	REQUIRE_EQ(all.error, OK);
	for (const String word : { "one", "two", "words", "ul>" }) {
		const int at = page.rfind(word);
		CHECK_EQ(all.text.substr(all.map_offset(at), word.length()), word);
	}
}

TEST_CASE("[HtmlUI][Format] .editorconfig sets the indentation, the margin and the final line break") {
	const String dir = OS::get_singleton()->get_cache_path().path_join("html_ui_format_test");
	DirAccess::make_dir_recursive_absolute(dir.path_join("sub"));
	{
		Ref<FileAccess> f = FileAccess::open(dir.path_join(".editorconfig"), FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("root = true\n[*]\nindent_style = tab\ninsert_final_newline = true\nmax_line_length = 50\n[*.css]\nindent_style = space\nindent_size = 2\n[sub/*.html]\nindent_size = 3\nindent_style = space\n");
	}
	LangFormatOptions html = lang_format_options_for_path(dir.path_join("a.html"));
	CHECK_EQ(html.indent, String("\t"));
	CHECK_EQ(html.max_line_length, 50);
	CHECK_EQ(html.final_newline, 1);
	LangFormatOptions css = lang_format_options_for_path(dir.path_join("a.css"));
	CHECK_EQ(css.indent, String("  "));
	LangFormatOptions sub = lang_format_options_for_path(dir.path_join("sub").path_join("a.html"));
	CHECK_EQ(sub.indent, String("   "));
	// Without a file that says otherwise, the defaults given.
	LangFormatOptions given = rider();
	given.indent = "\t";
	CHECK_EQ(lang_format_options_for_path(OS::get_singleton()->get_cache_path().path_join("nowhere_a").path_join("x.css"), given).indent, String("\t"));
	DirAccess::remove_absolute(dir.path_join("sub"));
	DirAccess::remove_absolute(dir.path_join(".editorconfig"));
	DirAccess::remove_absolute(dir);
}

// ---- The corpus ----

static String parity_dir() {
	String dir = OS::get_singleton()->get_environment("HTML_UI_PARITY_DIR");
	if (dir.is_empty()) {
		dir = "modules/html_ui/tests/parity";
	}
	return DirAccess::dir_exists_absolute(dir.path_join("fixtures")) ? dir : String();
}

static void list_files(const String &p_dir, Vector<String> &r_files) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	Vector<String> files;
	da->list_dir_begin();
	for (String f = da->get_next(); !f.is_empty(); f = da->get_next()) {
		if (f.begins_with(".")) {
			continue;
		}
		if (da->current_is_dir()) {
			list_files(p_dir.path_join(f), r_files);
		} else {
			const String ext = f.get_extension().to_lower();
			if (ext == "html" || ext == "css") {
				files.push_back(p_dir.path_join(f));
			}
		}
	}
	files.sort();
	r_files.append_array(files);
}

static Vector<String> corpus() {
	Vector<String> files;
	const String dir = parity_dir();
	if (dir.is_empty()) {
		return files;
	}
	list_files(dir.path_join("fixtures"), files);
	list_files(dir.path_join("../../examples"), files);
	list_files(dir.path_join("../../style"), files);
	return files;
}

TEST_CASE("[HtmlUI][Format] Every fixture, example and style sheet formats, reads the same, and formats to itself") {
	const Vector<String> files = corpus();
	if (files.is_empty()) {
		return;
	}
	CHECK_GT(files.size(), 400);
	int refused = 0;
	for (const String &path : files) {
		const String text = FileAccess::get_file_as_string(path);
		const LangFormatResult once = run(path, text);
		if (once.error != OK) {
			INFO(path, once.message);
			CHECK_EQ(once.error, OK);
			refused++;
			continue;
		}
		const LangFormatResult twice = run(path, once.text);
		INFO(path);
		CHECK_EQ(twice.error, OK);
		CHECK_EQ(twice.text, once.text);
		// Tabs as well as spaces.
		LangFormatOptions tabs = rider();
		tabs.indent = "\t";
		const LangFormatResult tabbed = run(path, text, tabs);
		CHECK_EQ(tabbed.error, OK);
		CHECK_EQ(run(path, tabbed.text, tabs).text, tabbed.text);
	}
	CHECK_EQ(refused, 0);
}

// The layout of a page as the parity harness dumps it: parse, style, lay out, no view.
static String layout_dump(const String &p_dir, const String &p_fixture_path, const String &p_source, HashMap<String, Ref<FontFile>> &r_fonts) {
	Dom dom;
	REQUIRE(html_parse_document(p_source, dom) == OK);
	Vector<CssStyleSheetData *> sheets;
	for (NodeId n = dom.get_document(); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == "style") {
			CssStyleSheetData *sheet = memnew(CssStyleSheetData);
			css_parse_stylesheet(dom.get_text_content(n), *sheet);
			sheets.push_back(sheet);
		}
	}
	FontResolver::clear_font_faces();
	for (CssStyleSheetData *sheet : sheets) {
		for (const CssRule &rule : sheet->rules) {
			if (rule.type != CSS_RULE_FONT_FACE) {
				continue;
			}
			String family, url;
			int weight = 400;
			for (const CssDeclaration &d : rule.declarations) {
				for (int i = 0; i < d.value.size(); i++) {
					const CssToken &t = d.value[i];
					if (d.name == "font-family" && (t.type == CSS_TOKEN_IDENT || t.type == CSS_TOKEN_STRING)) {
						family = t.value;
						break;
					}
					if (d.name == "src" && (t.type == CSS_TOKEN_URL || (t.type == CSS_TOKEN_FUNCTION && t.value.to_lower() == "url" && i + 1 < d.value.size()))) {
						url = t.type == CSS_TOKEN_URL ? t.value : d.value[i + 1].value;
						break;
					}
					if (d.name == "font-weight" && t.type == CSS_TOKEN_NUMBER) {
						weight = (int)t.number;
						break;
					}
				}
			}
			if (family.is_empty() || url.is_empty()) {
				continue;
			}
			const String path = p_dir.path_join("fixtures").path_join(url).simplify_path();
			Ref<FontFile> *cached = r_fonts.getptr(path);
			if (!cached) {
				Ref<FontFile> ff;
				ff.instantiate();
				ff->load_dynamic_font(path);
				cached = &r_fonts.insert(path, ff)->value;
			}
			FontResolver::register_font_face(family, weight, FONT_STYLE_NORMAL, *cached);
		}
	}
	StyleEngine engine;
	Vector<StyleSheetEntry> entries;
	for (int i = 0; i < sheets.size(); i++) {
		StyleSheetEntry e;
		e.sheet = sheets[i];
		e.order = i;
		entries.push_back(e);
	}
	engine.set_sheets(entries);
	MediaEnvironment env;
	env.viewport_size = Vector2(800, 600);
	engine.set_environment(env);
	StyleResult styles;
	engine.update(dom, styles, true);
	LayoutTree tree;
	LayoutEngine layout;
	layout.base_path = p_fixture_path;
	layout.layout(dom, styles, Vector2(800, 600), tree);
	layout.apply_sticky_offsets(dom, styles, tree);
	const String dump = JSON::stringify(tree.dump(dom), " ");
	tree.clear();
	for (CssStyleSheetData *sheet : sheets) {
		memdelete(sheet);
	}
	FontResolver::clear_font_faces();
	return dump;
}

TEST_CASE("[HtmlUI][Format] A page is laid out the same after it is formatted") {
	const String dir = parity_dir();
	if (dir.is_empty()) {
		return;
	}
	Vector<String> files;
	list_files(dir.path_join("fixtures"), files);
	HashMap<String, Ref<FontFile>> fonts;
	int compared = 0;
	for (const String &path : files) {
		if (!path.ends_with(".html")) {
			continue;
		}
		const String source = FileAccess::get_file_as_string(path);
		const LangFormatResult formatted = run(path, source);
		REQUIRE_EQ(formatted.error, OK);
		INFO(path);
		CHECK_EQ(layout_dump(dir, path, formatted.text, fonts), layout_dump(dir, path, source, fonts));
		compared++;
	}
	CHECK_GT(compared, 400);
}

// ---- The editor ----

TEST_CASE("[SceneTree][HtmlUI][Format][EditorTools] The editor's action formats the selection or the file as one undo step, with the caret on its token") {
	CodeEdit *edit = memnew(CodeEdit);
	HtmlCodeEditor *editor = HtmlCodeEditor::attach(edit, OS::get_singleton()->get_cache_path().path_join("html_ui_format_editor_test.html")); // No .editorconfig up there.
	REQUIRE(editor);
	edit->set_indent_using_spaces(true);
	edit->set_indent_size(4);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_size(Size2(700, 300));
	const String original = "<div>\n<p>keep   this</p>\n<ul><li>a</li><li>b</li></ul>\n</div>";
	edit->set_text(original);
	edit->queue_redraw();
	for (int i = 0; i < 400 && !(editor->is_active() && editor->is_document_current()); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	REQUIRE(editor->is_active());
	edit->clear_undo_history();

	// A selection of one line: only that line.
	edit->select(2, 0, 2, 5);
	editor->reformat_code(true);
	CHECK_EQ(edit->get_text(), String("<div>\n<p>keep   this</p>\n    <ul>\n        <li>a</li>\n        <li>b</li>\n    </ul>\n</div>"));
	edit->undo();
	CHECK_EQ(edit->get_text(), original);

	// No selection: the whole file, the caret still before the `b`.
	edit->deselect();
	edit->set_caret_line(2);
	edit->set_caret_column(String("<ul><li>a</li><li>").length());
	editor->reformat_code(true);
	CHECK_EQ(edit->get_text(), String("<div>\n    <p>keep this</p>\n    <ul>\n        <li>a</li>\n        <li>b</li>\n    </ul>\n</div>"));
	CHECK_EQ(edit->get_line(edit->get_caret_line()).substr(edit->get_caret_column(), 1), String("b"));
	// One undo step puts everything back.
	edit->undo();
	CHECK_EQ(edit->get_text(), original);

	// Formatting what is formatted changes nothing.
	editor->reformat_code(true);
	const String formatted = edit->get_text();
	editor->reformat_code(true);
	CHECK_EQ(edit->get_text(), formatted);
	// The CodeEdit carries the action for the script editor's text tab.
	CHECK(edit->has_meta(SNAME("reformat_code")));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

// ---- Task 318: what a real Rider does (webgpu_tests/html_rider_format records it) ----

TEST_CASE("[HtmlUI][Format][Rider] CSS: blank lines between rules and around nested ones, none between keyframes, an empty rule's own lines") {
	CHECK_EQ(format("a.css", ".a{}.b{ }\n.c{\n\n}"), String(".a {\n}\n\n.b {\n}\n\n.c {\n\n}"));
	CHECK_EQ(format("a.css", ".a{color:red;&:hover{color:blue}.t{x:y}}"), String(".a {\n    color: red;\n\n    &:hover {\n        color: blue\n    }\n\n    .t {\n        x: y\n    }\n}"));
	CHECK_EQ(format("a.css", "@keyframes k{from{a:b}50%{a:c}to{a:d}}"), String("@keyframes k {\n    from {\n        a: b\n    }\n    50% {\n        a: c\n    }\n    to {\n        a: d\n    }\n}"));
	CHECK_EQ(format("a.css", "@layer a,b;@layer a{x{y:z}}@import url(a.css);.q{r:s}"), String("@layer a, b;\n@layer a {\n    x {\n        y: z\n    }\n}\n@import url(a.css);\n\n.q {\n    r: s\n}"));
	// A comment on the line of a closing brace is the next block's, on a line of its own.
	CHECK_EQ(format("a.css", ".a{b:c} /* after */\n.d{e:f}"), String(".a {\n    b: c\n}\n\n/* after */\n.d {\n    e: f\n}"));
}

TEST_CASE("[HtmlUI][Format][Rider] CSS: values, conditions and selectors as Rider spaces them") {
	// A line break after a comma stays, under the property; one anywhere else is joined.
	CHECK_EQ(format("a.css", "a{transition:color .2s,\nbackground .3s;margin:0\n10px}"), String("a {\n    transition: color .2s,\n    background .3s;\n    margin: 0 10px\n}"));
	// calc() and its operators, and white space inside url().
	CHECK_EQ(format("a.css", "a{w:calc(100%/3);h:calc(1px*2);b:url( x.png )}"), String("a {\n    w: calc(100% / 3);\n    h: calc(1px * 2);\n    b: url(x.png)\n}"));
	// grid-template* gets no space after its colon, and keeps one it has.
	CHECK_EQ(format("a.css", "a{grid-template-columns:repeat(2,1fr);grid-template-rows: 1fr 2fr}"), String("a {\n    grid-template-columns:repeat(2, 1fr);\n    grid-template-rows: 1fr 2fr\n}"));
	// @media is laid out, with a space after the keyword and around range operators; @supports and @container are left as written.
	CHECK_EQ(format("a.css", "@media(min-width:1px) and (width>=2px){a{b:c}}"), String("@media (min-width: 1px) and (width >= 2px) {\n    a {\n        b: c\n    }\n}"));
	CHECK_EQ(format("a.css", "@supports (display:grid){a{b:c}}@container (min-width:400px){a{b:c}}"), String("@supports (display:grid) {\n    a {\n        b: c\n    }\n}\n\n@container (min-width:400px) {\n    a {\n        b: c\n    }\n}"));
	// The arguments of a pseudo-class keep their spacing.
	CHECK_EQ(format("a.css", "a:is(.x,.y), b:where(.x , .y){c:d}"), String("a:is(.x,.y), b:where(.x , .y) {\n    c: d\n}"));
}

TEST_CASE("[HtmlUI][Format][Rider] HTML: attributes on lines of their own stay so, two levels in; a wrapped block's end tag has its own line") {
	CHECK_EQ(format("a.html", "<div\n   class=\"a\"\n   id=\"b\">text</div>"), String("<div\n        class=\"a\"\n        id=\"b\">text\n</div>"));
	// An inline element does not move its end tag.
	CHECK_EQ(format("a.html", "<a\n href=\"x\">t</a>"), String("<a\n        href=\"x\">t</a>"));
	// And it is a fixed point.
	const String once = format("a.html", "<div\n   class=\"a\"\n   id=\"b\">text</div>");
	CHECK_EQ(format("a.html", once), once);
}

TEST_CASE("[HtmlUI][Format][Rider] HTML: a script moves as a block under its tag unless its text depends on its white space") {
	CHECK_EQ(format("a.html", "<div>\n<script>\nfunction f() {\n    return 1;\n}\n\nvar a = 2;\n</script>\n</div>"),
			String("<div>\n    <script>\n        function f() {\n            return 1;\n        }\n\n        var a = 2;\n    </script>\n</div>"));
	// A template literal holds new lines that are part of the string: left alone.
	const String literal = "<div>\n<script>\nvar t = `a\n   b`;\n</script>\n</div>";
	CHECK(format("a.html", literal).contains("var t = `a\n   b`;"));
}

TEST_CASE("[HtmlUI][Format][Rider] Lines asked for: each range by itself, and the indentation follows the line that holds them as it is") {
	// Two ranges, the lines between them untouched.
	Vector<Vector2i> two;
	two.push_back(Vector2i(2, 2));
	two.push_back(Vector2i(4, 4));
	const LangFormatResult result = run("a.html", "<div>\n<ul><li>a</li></ul>\n<p>b</p>\n<ul><li>c</li></ul>\n</div>", rider(), two);
	REQUIRE_EQ(result.error, OK);
	CHECK_EQ(result.text, String("<div>\n    <ul>\n        <li>a</li>\n    </ul>\n<p>b</p>\n    <ul>\n        <li>c</li>\n    </ul>\n</div>"));
	CHECK_EQ(result.pieces.size(), 2);
	// Offsets of both pieces and of what lies between them follow their characters.
	for (const String word : { "a</li>", "b</p>", "c</li>", "</div>" }) {
		const String source = "<div>\n<ul><li>a</li></ul>\n<p>b</p>\n<ul><li>c</li></ul>\n</div>";
		const int at = source.find(word);
		CHECK_EQ(result.text.substr(result.map_offset(at), word.length()), word);
	}
	// A holder that is misindented in the text: its children are indented from where it is, not from where the file would put it.
	Vector<Vector2i> inner;
	inner.push_back(Vector2i(3, 4));
	const LangFormatResult nested = run("a.html", "<div>\n          <section>\n<p>x</p>\n<p>y</p>\n          </section>\n</div>", rider(), inner);
	REQUIRE_EQ(nested.error, OK);
	CHECK_EQ(nested.text, String("<div>\n          <section>\n              <p>x</p>\n              <p>y</p>\n          </section>\n</div>"));
	Vector<Vector2i> css_lines;
	css_lines.push_back(Vector2i(3, 4));
	CHECK_EQ(run("a.css", ".a{color:red}\n          .b{\nmargin:0;\npadding:0\n          }\n.c{color:blue}", rider(), css_lines).text,
			String(".a{color:red}\n          .b{\n              margin: 0;\n              padding: 0\n          }\n.c{color:blue}"));
	// In a style sheet the blank line before the first rule of a range is the layout's too (and none is added after its last).
	Vector<Vector2i> sheet;
	sheet.push_back(Vector2i(1, 1));
	sheet.push_back(Vector2i(3, 3));
	CHECK_EQ(run("a.css", "a{b:c}\nd{e:f}\ng{h:i}", rider(), sheet).text, String("a {\n    b: c\n}\nd{e:f}\n\ng {\n    h: i\n}"));
}

// ---- Task 373: Rider's HTML layout (webgpu_tests/html_rider_format records it) ----

TEST_CASE("[HtmlUI][Format][Rider] HTML: a block breaks the line before it, what is inline or holds only inline things stays on the line") {
	const char *cases[][2] = {
		// The paragraph holds only inline things, so it stays where it is; the list is a block and goes to a line of its own.
		{ "<div><p>hi</p>\n<ul><li>1</li><li>2</li></ul></div>", "<div><p>hi</p>\n    <ul>\n        <li>1</li>\n        <li>2</li>\n    </ul>\n</div>" },
		{ "<ul> <li>a</li> <li>b</li> </ul>", "<ul>\n    <li>a</li>\n    <li>b</li>\n</ul>" },
		// Text and inline tags are laid out as one line; white space between them is one space, or the line break there was.
		{ "<div>a<b>x</b>c</div>", "<div>a<b>x</b>c</div>" },
		{ "<div>a   b    c</div>", "<div>a b c</div>" },
		{ "<div><b>x</b>\n<i>y</i></div>", "<div><b>x</b>\n    <i>y</i></div>" },
		// A block's end tag has a line of its own when its text does, and when it holds a block last.
		{ "<div> text </div>", "<div> text</div>" },
		{ "<div>\ntext</div>", "<div>\n    text\n</div>" },
		{ "<div>text\n</div>", "<div>text\n</div>" },
		{ "<p>\ntext</p>", "<p>\n    text</p>" },
		{ "<div><div>x</div></div>", "<div>\n    <div>x</div>\n</div>" },
		// What a span holds is left as written.
		{ "<span>\n  a   b\n</span>", "<span>\n  a   b\n</span>" },
		// A tag's own line breaks are kept, the attributes wrapped under the first.
		{ "<div class=\"a\"\n id=\"b\"><b>x</b></div>", "<div class=\"a\"\n     id=\"b\"><b>x</b></div>" },
		{ "<div\nclass=\"a\" id=\"b\">x</div>", "<div\n        class=\"a\" id=\"b\">x\n</div>" },
	};
	for (const auto &c : cases) {
		INFO(String(c[0]));
		CHECK_EQ(format("a.html", c[0]), String(c[1]));
		CHECK_EQ(format("a.html", String(c[1])), String(c[1]));
	}
}

TEST_CASE("[HtmlUI][Format][Rider] HTML: a line that runs over the margin breaks at the last place it can, an end tag that does not fit goes to a line of its own") {
	const String head = "<div id=\"d0\" style=\"width:110px\">aaaaaaa bbbbbbbbb ccccc dddd eeeeeeee ff gggggg aaaaaaa bbbbbbbbb ccccc dddd ";
	// The end tag's `</` fits but not its name: the end tag moves, the word stays.
	CHECK_EQ(format("a.html", head + "zzzzzzzz</div>"), head + "zzzzzzzz\n</div>");
	// The `</` itself runs over: the word before it goes to the next line first, and the end tag follows it.
	CHECK_EQ(format("a.html", head + "zzzzzzzzz</div>"), head.substr(0, head.length() - 1) + "\n    zzzzzzzzz\n</div>");
	// It all fits.
	const String fits = "<div id=\"d0\" style=\"width:110px\">aaaaaaa bbbbbbbbb ccccc dddd eeeeeeee ff gggggg aaaaaaa bbbbbbbbb ccccc dd zz</div>";
	CHECK_EQ(format("a.html", fits), fits);
}

TEST_CASE("[HtmlUI][Format][Rider] HTML: the code style options of Rider's HTML page are .editorconfig keys") {
	LangFormatOptions options;
	CHECK(lang_format_set_option(options, "html_keep_line_breaks_in_text", "false"));
	CHECK(lang_format_set_option(options, "html_align_attributes", "false"));
	CHECK(lang_format_set_option(options, "html_inline_elements", "span,b"));
	CHECK(lang_format_set_option(options, "continuation_indent_size", "4"));
	CHECK(lang_format_set_option(options, "html_render_safe", "false"));
	CHECK_FALSE(options.html_keep_line_breaks_in_text);
	CHECK_FALSE(options.html_align_attributes);
	CHECK_EQ(options.html_inline_elements, String("span,b"));
	CHECK_EQ(options.continuation_indent, 4);
	CHECK_FALSE(options.html_render_safe);
	// A line break in text is not kept without the option, and a tag of the inline list is not one that breaks the line.
	LangFormatOptions text = rider();
	text.html_keep_line_breaks_in_text = false;
	CHECK_EQ(format("a.html", "<div>a\nb</div>", text), String("<div>a b</div>"));
	LangFormatOptions inlines = rider();
	inlines.html_render_safe = false;
	inlines.html_inline_elements = "span,b,i";
	CHECK_EQ(format("a.html", "<div><a href=\"#\">one</a><a href=\"#\">two</a></div>", inlines), String("<div>\n    <a href=\"#\">one</a>\n    <a href=\"#\">two</a>\n</div>"));
	LangFormatOptions wide = rider();
	wide.continuation_indent = 4;
	CHECK_EQ(format("a.html", "<div\n a=\"1\">x</div>", wide), String("<div\n    a=\"1\">x\n</div>"));
}

TEST_CASE("[HtmlUI][Format][Rider] HTML: white space that would show on the page is not added or taken away, and Rider's exact layout is an option") {
	// A button next to a button, a component and text next to an element, a page that makes things inline.
	CHECK_EQ(format("a.html", "<div><button>a</button><button>b</button></div>"), String("<div>\n    <button>a</button><button>b</button>\n</div>"));
	CHECK_EQ(format("a.html", "<div><my-a>x</my-a><my-b>y</my-b></div>"), String("<div>\n    <my-a>x</my-a><my-b>y</my-b>\n</div>"));
	CHECK_EQ(format("a.html", "<b> </b>x"), String("<b> </b>x"));
	CHECK_EQ(format("a.html", "<style>div{position:absolute}</style><div>t<div>a</div>u</div>"), String("<style>div {\n    position: absolute\n}</style>\n<div>t<div>a</div>u</div>"));
	LangFormatOptions exact = rider();
	exact.html_render_safe = false;
	CHECK_EQ(format("a.html", "<div><button>a</button><button>b</button></div>", exact), String("<div>\n    <button>a</button>\n    <button>b</button>\n</div>"));
	// With no risk in the page, a block after text gets its line.
	CHECK_EQ(format("a.html", "<li>one<ul><li>nested</li></ul></li>"), String("<li>one\n    <ul>\n        <li>nested</li>\n    </ul>\n</li>"));
}

TEST_CASE("[HtmlUI][Format][Rider] HTML: line ends, tabs and a document with no end tags") {
	LangFormatOptions crlf = rider();
	crlf.eol = "\r\n";
	CHECK_EQ(format("a.html", "<ul>\r\n<li>a</li></ul>\r\n<!-- c\r\n  d -->", crlf), String("<ul>\r\n    <li>a</li>\r\n</ul>\r\n<!-- c\r\n  d -->"));
	LangFormatOptions tabs = rider();
	tabs.indent = "\t";
	// An attribute on a line of its own is indented by a continuation of 8 columns, two tabs more.
	CHECK_EQ(format("a.html", "<div>\n<p\nclass=\"a\">x</p></div>", tabs), String("<div>\n\t<p\n\t\t\tclass=\"a\">x</p></div>"));
	CHECK_EQ(format("a.html", "<ul><li>a<li>b</ul>"), String("<ul>\n    <li>a\n    <li>b\n</ul>"));
}

TEST_CASE("[HtmlUI][Format][Rider] JavaScript in a script: statements, spaces, braces and blank lines as Rider lays them out (task 383)") {
	// One statement to a line, spaces around operators and after commas, braces at the end of the line.
	CHECK_EQ(format("a.html", "<script>\nvar a=1,b = 2 ;a+=1;b-=2;\nx = new Foo(1,2);z = a in b;\n</script>"),
			String("<script>\n    var a = 1, b = 2;\n    a += 1;\n    b -= 2;\n    x = new Foo(1, 2);\n    z = a in b;\n</script>"));
	CHECK_EQ(format("a.html", "<script>\nif(a){b()}else if(c){d()}else{e()}\n</script>"),
			String("<script>\n    if (a) {\n        b()\n    } else if (c) {\n        d()\n    } else {\n        e()\n    }\n</script>"));
	// Blank lines are kept up to two, one is added around a function, an empty body has its own lines.
	CHECK_EQ(format("a.html", "<script>\nvar a=1;\n\n\n\nvar b=2;\nfunction f(){}\nvar c=3;\n</script>"),
			String("<script>\n    var a = 1;\n\n\n    var b = 2;\n\n    function f() {\n    }\n\n    var c = 3;\n</script>"));
	// A block keeps the line of what it belongs to, a chain and a wrapped list hang from it, parameters line up.
	CHECK_EQ(format("a.html", "<script>\npromise\n.then(r=>r.json())\n.then(d=>{use(d)});\n</script>"),
			String("<script>\n    promise\n        .then(r => r.json())\n        .then(d => {\n            use(d)\n        });\n</script>"));
	CHECK_EQ(format("a.html", "<script>\nfunction f(a,\n b){\nreturn 1;\n}\n</script>"),
			String("<script>\n    function f(a,\n               b) {\n        return 1;\n    }\n</script>"));
	CHECK_EQ(format("a.html", "<script>\nif (a &&\n b) {\n}\n</script>"), String("<script>\n    if (a &&\n        b) {\n    }\n</script>"));
	// A template literal is as written, what is in its ${ } is laid out.
	CHECK_EQ(format("a.html", "<script>\nvar t=`a\n  ${b+c} d`;\n</script>"), String("<script>\n    var t = `a\n  ${b + c} d`;\n</script>"));
	// A one line script starts on the tag's line, the rest hangs from the tag.
	CHECK_EQ(format("a.html", "<script>function f(){return 1}</script>"), String("<script>function f() {\n    return 1\n}</script>"));
	CHECK_EQ(format("a.html", "<script>var a=1;</script>"), String("<script>var a = 1;</script>"));
	// Tabs follow the options.
	LangFormatOptions tabs = rider();
	tabs.indent = "\t";
	CHECK_EQ(format("a.html", "<script>\nif(a){b()}\n</script>", tabs), String("<script>\n    if (a) {\n        b()\n    }\n</script>")); // Rider's JavaScript keeps its own four spaces.
	tabs.embedded_indent_size = 0;
	CHECK_EQ(format("a.html", "<script>\nif(a){b()}\n</script>", tabs), String("<script>\n\tif (a) {\n\t\tb()\n\t}\n</script>"));
	// What it cannot read is left as it was, moved with its tag.
	CHECK_EQ(format("a.html", "<div>\n<script>\n@dec class A {}\n</script>\n</div>"), String("<div>\n    <script>\n        @dec class A {}\n    </script>\n</div>"));
	CHECK_EQ(format("a.html", "<script type=\"text/plain\">\n<b>  x </b>\n</script>"), String("<script type=\"text/plain\">\n    <b>  x </b>\n</script>"));
}

TEST_CASE("[HtmlUI][Format][Rider] JavaScript: object literals, comments and classes (task 383)") {
	// Braces of an object that spans lines are on lines of their own, its properties stay where they are.
	CHECK_EQ(format("a.html", "<script>\nvar big = {a: function(){ return 1 }, b: () => 2, c(){ return 3 }};\n</script>"),
			String("<script>\n    var big = {\n        a: function () {\n            return 1\n        }, b: () => 2, c() {\n            return 3\n        }\n    };\n</script>"));
	CHECK_EQ(format("a.html", "<script>\nx = {a:1,\n b:2};\ny = {a:1, b:2};\n</script>"), String("<script>\n    x = {\n        a: 1,\n        b: 2\n    };\n    y = {a: 1, b: 2};\n</script>"));
	// One that runs over the margin gives every property a line.
	LangFormatOptions narrow = rider();
	narrow.max_line_length = 20;
	CHECK_EQ(format("a.html", "<script>\nvar o = {a: 1, b: 2, c: 3};\n</script>", narrow), String("<script>\n    var o = {\n        a: 1,\n        b: 2,\n        c: 3\n    };\n</script>"));
	// A comment keeps its spaces before it, a doc comment is lined up.
	CHECK_EQ(format("a.html", "<script>\nvar a=1;   // c\n/**\n   * doc\n */\nfunction f(){}\n</script>"),
			String("<script>\n    var a = 1;   // c\n    /**\n     * doc\n     */\n    function f() {\n    }\n</script>"));
	CHECK_EQ(format("a.html", "<script>\nclass A extends B{constructor(x){super(x)}\nm(){return 1}\nstatic s=1;\n}\n</script>"),
			String("<script>\n    class A extends B {\n        constructor(x) {\n            super(x)\n        }\n\n        m() {\n            return 1\n        }\n\n        static s = 1;\n    }\n</script>"));
	// Formatting twice changes nothing.
	const String once = format("a.html", "<script>\nvar o={a:1,\n b:{c:function(){return 1}}};\nfoo(function(){x()},\n 2);\n</script>");
	CHECK_EQ(format("a.html", once), once);
}

TEST_CASE("[HtmlUI][Format][Rider] JSON in a script: every member and element on a line (task 383)") {
	CHECK_EQ(format("a.html", "<script type=\"application/json\">{\"a\":[1,{\"b\":2}],\"c\":{},\"d\":[]}</script>"),
			String("<script type=\"application/json\">{\n    \"a\": [\n        1,\n        {\n            \"b\": 2\n        }\n    ],\n    \"c\": {},\n    \"d\": []\n}</script>"));
	CHECK_EQ(format("a.html", "<div>\n<script type=\"application/ld+json\">\n{\"a\":-1.5e3}\n</script>\n</div>"),
			String("<div>\n    <script type=\"application/ld+json\">\n        {\n            \"a\": -1.5e3\n        }\n    </script>\n</div>"));
	// JSON the formatter does not read (a trailing comma) stays as it was.
	CHECK_EQ(format("a.html", "<script type=\"application/json\">\n{\"a\":1,}\n</script>"), String("<script type=\"application/json\">\n    {\"a\":1,}\n</script>"));
}

TEST_CASE("[HtmlUI][Format][Rider] JSON with comments: inside a value they have lines of their own, outside they stay (task 390)") {
	CHECK_EQ(format("a.html", "<script type=\"application/json\">\n// c\n{\"a\":1} // d\n</script>"),
			String("<script type=\"application/json\">\n    // c\n    {\n        \"a\": 1\n    } // d\n</script>"));
	CHECK_EQ(format("a.html", "<script type=\"application/json\">\n{\"a\":1, // x\n\"b\":2 /* y */,\n\"c\": /* v */ 3 /* z */}\n</script>"),
			String("<script type=\"application/json\">\n    {\n        \"a\": 1,\n        // x\n        \"b\": 2\n        /* y */,\n        \"c\": /* v */ 3\n        /* z */\n    }\n</script>"));
	CHECK_EQ(format("a.html", "<script type=\"application/json\">\n{ /* in */ }\n</script>"), String("<script type=\"application/json\">\n    {\n        /* in */\n    }\n</script>"));
}

TEST_CASE("[HtmlUI][Format][Rider] A script of type text/template (or any other with 'template' in it, or text/html) is laid out as HTML (task 390)") {
	CHECK_EQ(format("a.html", "<script type=\"text/template\">\n<div>   {{ a }}   </div>\n  <p>x</p>\n</script>"), String("<script type=\"text/template\">\n    <div> {{ a }}</div>\n    <p>x</p>\n</script>"));
	CHECK_EQ(format("a.html", "<script type=\"text/x-handlebars-template\"><ul><li>a</li></ul></script>"), String("<script type=\"text/x-handlebars-template\">\n    <ul>\n        <li>a</li>\n    </ul></script>"));
	// A first child that is not a block stays on the line of the tag.
	CHECK_EQ(format("a.html", "<script type=\"text/html\"><span>a</span></script>"), String("<script type=\"text/html\"><span>a</span></script>"));
	// Other types (a Handlebars one, text/plain) are not HTML.
	CHECK_EQ(format("a.html", "<script type=\"text/x-handlebars\">\n<b>  x </b>\n</script>"), String("<script type=\"text/x-handlebars\">\n    <b>  x </b>\n</script>"));
}

TEST_CASE("[HtmlUI][Format][Rider] JavaScript: a line comment at the first column inside a statement stays there, a line that starts with ( is not a continuation (task 390)") {
	CHECK_EQ(format("a.html", "<script>\nif(a){\nb()\n}\n// c\nelse{\nd()\n}\n// e\nf()\n</script>"),
			String("<script>\n    if (a) {\n        b()\n    }\n// c\n    else {\n        d()\n    }\n    // e\n    f()\n</script>"));
	CHECK_EQ(format("a.html", "<script>\nfunction g(){\na()\n// c\n}\n</script>"), String("<script>\n    function g() {\n        a()\n// c\n    }\n</script>"));
	CHECK_EQ(format("a.html", "<script>\na\n(b)\n</script>"), String("<script>\n    a\n    (b)\n</script>"));
	CHECK_EQ(format("a.html", "<script>\na.b\n(c)\n.d\n(e)\n</script>"), String("<script>\n    a.b\n    (c)\n        .d\n        (e)\n</script>"));
}

TEST_CASE("[HtmlUI][Format][Rider] A script and a style sheet keep their own indent of four spaces under another HTML indent (task 390)") {
	LangFormatOptions two = rider();
	two.indent = "  ";
	two.tab_width = 2;
	CHECK_EQ(format("a.html", "<div>\n<script>\nif(a){b()}\n</script>\n<style>\na{b:c}\n</style>\n</div>", two), String("<div>\n  <script>\n      if (a) {\n          b()\n      }\n  </script>\n  <style>\n      a {\n          b: c\n      }\n  </style>\n</div>"));
	// JSON follows the HTML's indent.
	CHECK_EQ(format("a.html", "<script type=\"application/json\">{\"a\":1}</script>", two), String("<script type=\"application/json\">{\n  \"a\": 1\n}</script>"));
	two.embedded_indent_size = 0;
	CHECK_EQ(format("a.html", "<script>\nif(a){b()}\n</script>", two), String("<script>\n  if (a) {\n    b()\n  }\n</script>"));
}

TEST_CASE("[HtmlUI][Format][Rider] CSS: which at-rules get blank lines around them, how @import and @layer open a sheet, a declaration with a bracket after its colon (task 390)") {
	// Leading @import and @layer: none between them, one before the first rule.
	CHECK_EQ(format("a.css", "@import \"a\";@layer x;@layer y{p{a:b}}q{a:b}"), String("@import \"a\";\n@layer x;\n@layer y {\n    p {\n        a: b\n    }\n}\n\nq {\n    a: b\n}"));
	// After a rule they get blank lines like a rule.
	CHECK_EQ(format("a.css", "p{a:b}@layer x;q{a:b}@layer y{r{a:b}}"), String("p {\n    a: b\n}\n\n@layer x;\n\nq {\n    a: b\n}\n\n@layer y {\n    r {\n        a: b\n    }\n}"));
	// @position-try and unknown at-rules: a blank line before after a rule, none after them.
	CHECK_EQ(format("a.css", "p{a:b}@position-try --a{top:1px}@position-try --b{top:2px}q{a:b}"), String("p {\n    a: b\n}\n\n@position-try --a {\n    top: 1px\n}\n@position-try --b {\n    top: 2px\n}\nq {\n    a: b\n}"));
	// @scope holds its rules with no blank line between them.
	CHECK_EQ(format("a.css", "@scope (.a){p{a:b}q{a:b}}r{a:b}"), String("@scope (.a) {\n    p {\n        a: b\n    }\n    q {\n        a: b\n    }\n}\n\nr {\n    a: b\n}"));
	// A nested at-rule has none around it, a nested rule has.
	CHECK_EQ(format("a.css", "p{a:b;@media (x){c:d}&q{a:b}}"), String("p {\n    a: b;\n    @media (x) {\n        c: d\n    }\n\n    &q {\n        a: b\n    }\n}"));
	// Rider reads `name:value [line]` as a selector.
	CHECK_EQ(format("a.css", ".s{margin:0;grid-template-columns:subgrid [x] [y];color:red}"), String(".s {\n    margin: 0;\n\n    grid-template-columns:subgrid [x] [y]\n;\n    color: red\n}"));
	CHECK_EQ(format("a.css", ".s{grid-template-columns: subgrid [x] [y];color:red}"), String(".s {\n    grid-template-columns: subgrid [x] [y];\n    color: red\n}"));
}

TEST_CASE("[HtmlUI][Format][Rider] HTML: an unclosed <head> ends at the <body>, hiragana, katakana and ideographs are two columns wide (task 390)") {
	CHECK_EQ(format("a.html", "<html>\n<head>\n<title>t</title>\n<body>\n<div>x</div>\n</body>\n</html>"), String("<html>\n<head>\n    <title>t</title>\n<body>\n<div>x</div>\n</body>\n</html>"));
	// Seven words of ten ideographs: six fit in 120 columns, hangul counts one column a character, so ten words do.
	String wide, hangul;
	for (int i = 0; i < 7; i++) {
		wide += String(i > 0 ? " " : "") + String::utf8("語").repeat(10);
	}
	for (int i = 0; i < 12; i++) {
		hangul += String(i > 0 ? " " : "") + String::utf8("한").repeat(10);
	}
	const String wide_out = format("a.html", "<p>" + wide + "</p>");
	CHECK_EQ(wide_out.split("\n").size(), 2);
	CHECK_EQ(wide_out.split("\n")[0].split(" ").size(), 6);
	CHECK_EQ(format("a.html", "<p>" + hangul + "</p>").split("\n")[0].split(" ").size(), 10);
}

TEST_CASE("[HtmlUI][Format][Rider] A doctype keeps its spaces, a line break stays and a line too long breaks before its last word (task 383)") {
	CHECK_EQ(format("a.html", "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\" \"http://www.w3.org/TR/xhtml1/DTD/xhtml1-transitional.dtd\">\n<html></html>"),
			String("<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\"\n        \"http://www.w3.org/TR/xhtml1/DTD/xhtml1-transitional.dtd\">\n<html></html>"));
	CHECK_EQ(format("a.html", "<!DOCTYPE   html   >\n<html></html>"), String("<!DOCTYPE   html   >\n<html></html>"));
	CHECK_EQ(format("a.html", "<!DOCTYPE html PUBLIC \"-//W3C//DTD HTML 4.01//EN\"\n   \"http://www.w3.org/TR/html4/strict.dtd\">\n<html></html>"),
			String("<!DOCTYPE html PUBLIC \"-//W3C//DTD HTML 4.01//EN\"\n        \"http://www.w3.org/TR/html4/strict.dtd\">\n<html></html>"));
}

} // namespace TestHtmlUIFormat

#endif // TOOLS_ENABLED
