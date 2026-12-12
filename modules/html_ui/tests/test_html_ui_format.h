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
    <header class="title">
        <p class="eyebrow">A game jam game</p>
        <h1>Lantern Run</h1>
    </header>
    <nav class="buttons">
        <button id="play" class="btn" on:click="_on_play">Play</button><button class="btn" on:click="_on_inventory">Inventory</button>
        <button class="btn danger" on:click="_on_quit">Quit</button>
    </nav>
    <ul>
        <li>One</li>
        <li>Two <b>bold</b> text</li>
    </ul>
    <p>Hello {{ user.name  }}!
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
	// A page that makes something inline adds no white space between elements that touch.
	CHECK_EQ(format("a.html", "<style>li{display:inline}</style><ul><li>a</li><li>b</li></ul>"), String("<style>\n    li {\n        display: inline\n    }\n</style><ul>\n    <li>a</li><li>b</li>\n</ul>"));
	// A span's space inside stays; a div's goes.
	CHECK_EQ(format("a.html", "<span> x </span><div> y </div>"), String("<span> x </span>\n<div>y</div>"));
}

TEST_CASE("[HtmlUI][Format] HTML: attributes wrap where they pass the margin, aligned under the first, and keep their line breaks") {
	LangFormatOptions narrow = rider();
	narrow.max_line_length = 39;
	CHECK_EQ(format("a.html", "<div aaaa=\"1111\" bbbb=\"2222\" cccc=\"3333\" dddd=\"4444\">x</div>", narrow),
			String("<div aaaa=\"1111\" bbbb=\"2222\"\n     cccc=\"3333\" dddd=\"4444\">x</div>"));
	CHECK_EQ(format("a.html", "<div a=\"1\"\n  b=\"2\">x</div>"), String("<div a=\"1\"\n     b=\"2\">x</div>"));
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
	CHECK_EQ(format("a.html", html, unwrapped), String("<my-card bind:text=\"label\" bind:class.active=\"on\" on:click='go( 1, \"a\" )'><slot name=\"x\"></slot>{{  a  +  b  }} and {{ c }}</my-card>"));
	CHECK_EQ(format("a.css", "button{-godot-icon-max-width:4px;-godot-theme-type:Button}:-godot-gamepad{outline:0}"),
			String("button {\n    -godot-icon-max-width: 4px;\n    -godot-theme-type: Button\n}\n:-godot-gamepad {\n    outline: 0\n}"));
	// A style element inside a page, and a style attribute, which is left as written.
	CHECK_EQ(format("a.html", "<div style=\"color:red;  margin:0\"><style>a{b:c}</style></div>"), String("<div style=\"color:red;  margin:0\">\n    <style>\n        a {\n            b: c\n        }\n    </style>\n</div>"));
}

TEST_CASE("[HtmlUI][Format] Indentation, line ends and the final line break follow the options") {
	LangFormatOptions tabs = rider();
	tabs.indent = "\t";
	CHECK_EQ(format("a.html", "<div><p>x</p></div>", tabs), String("<div>\n\t<p>x</p>\n</div>"));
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
	CHECK_EQ(format("a.html", "<html><body><p>x</p></body></html>", flat), String("<html>\n    <body>\n        <p>x</p>\n    </body>\n</html>"));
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

} // namespace TestHtmlUIFormat

#endif // TOOLS_ENABLED
