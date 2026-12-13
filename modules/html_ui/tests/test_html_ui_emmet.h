/**************************************************************************/
/*  test_html_ui_emmet.h                                                  */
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

#include "../editor/editor_html_language.h"
#include "../editor/html_code_completion.h"
#include "../editor/html_code_editor.h"
#include "../editor/html_code_snippets.h"
#include "../language/lang_completion.h"
#include "../language/lang_emmet.h"
#include "../language/lang_snippet.h"
#include "../language/project_index.h"

#include "core/input/input_event.h"
#include "core/os/os.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"
#include "tests/test_macros.h"

// Emmet abbreviations, live templates and Wrap with Abbreviation (task 284). The expectations are written out from the abbreviation
// syntax Emmet documents (docs.emmet.io, "Abbreviations" and the cheat sheet): none of Emmet's source or test files is used, so their
// licence (MIT) does not come into it.

namespace TestHtmlUIEmmet {

using namespace HtmlUI;

// The text of a snippet with every stop (the fields in order, then the exit) shown as a bar.
static String show(const LangSnippet &p_snippet) {
	Vector<int> marks;
	for (const LangSnippetField &f : p_snippet.fields) {
		marks.push_back(f.ranges[0].begin);
	}
	if (p_snippet.exit >= 0) {
		marks.push_back(p_snippet.exit);
	}
	String out;
	for (int i = 0; i <= p_snippet.text.length(); i++) {
		for (const int m : marks) {
			if (m == i) {
				out += "|";
			}
		}
		if (i < p_snippet.text.length()) {
			out += p_snippet.text[i];
		}
	}
	return out;
}

static LangEmmetOptions options() {
	LangEmmetOptions o;
	return o;
}

// The expansion of an HTML abbreviation, stops as bars; a message when it does not expand.
static String html(const String &p_abbreviation, const LangEmmetOptions &p_options = options()) {
	const LangEmmetResult r = lang_emmet_expand_html(p_abbreviation, p_options);
	return r.ok ? show(r.snippet) : "ERROR: " + r.error;
}

static String css(const String &p_abbreviation) {
	const LangEmmetResult r = lang_emmet_expand_css(p_abbreviation, options());
	return r.ok ? show(r.snippet) : "ERROR: " + r.error;
}

static String wrap(const String &p_abbreviation, const String &p_content) {
	const LangEmmetResult r = lang_emmet_expand_html(p_abbreviation, options(), &p_content);
	return r.ok ? show(r.snippet) : "ERROR: " + r.error;
}

// ---- HTML: the syntax ----

TEST_CASE("[HtmlUI][EditorTools][Emmet] elements: child, sibling and climb") {
	CHECK_EQ(html("div"), String("<div>|</div>"));
	CHECK_EQ(html("nav>ul>li"), String("<nav>\n\t<ul>\n\t\t<li>|</li>\n\t</ul>\n</nav>"));
	CHECK_EQ(html("div+p+bq"), String("<div>|</div>\n<p>|</p>\n<blockquote>|</blockquote>"));
	// `^` goes up one level: bq is a sibling of the p.
	CHECK_EQ(html("div+div>p>span+em^bq"), String("<div>|</div>\n<div>\n\t<p><span>|</span><em>|</em></p>\n\t<blockquote>|</blockquote>\n</div>"));
	// `^^` goes up two: bq is a sibling of the second div.
	CHECK_EQ(html("div+div>p>span+em^^bq"), String("<div>|</div>\n<div>\n\t<p><span>|</span><em>|</em></p>\n</div>\n<blockquote>|</blockquote>"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] multiplication and groups") {
	CHECK_EQ(html("ul>li*3"), String("<ul>\n\t<li>|</li>\n\t<li>|</li>\n\t<li>|</li>\n</ul>"));
	CHECK_EQ(html("div>(header>ul>li*2>a)+footer>p"),
			String("<div>\n\t<header>\n\t\t<ul>\n\t\t\t<li><a href=\"|\">|</a></li>\n\t\t\t<li><a href=\"|\">|</a></li>\n\t\t</ul>\n\t</header>\n\t<footer>\n\t\t<p>|</p>\n\t</footer>\n</div>"));
	CHECK_EQ(html("(div>dl>(dt+dd)*2)+footer>p"),
			String("<div>\n\t<dl>\n\t\t<dt>|</dt>\n\t\t<dd>|</dd>\n\t\t<dt>|</dt>\n\t\t<dd>|</dd>\n\t</dl>\n</div>\n<footer>\n\t<p>|</p>\n</footer>"));
	CHECK_EQ(html("li*0"), String("ERROR: nothing to write"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] ids, classes, attributes and text") {
	CHECK_EQ(html("#header"), String("<div id=\"header\">|</div>"));
	CHECK_EQ(html(".title"), String("<div class=\"title\">|</div>"));
	CHECK_EQ(html("p.one.two.three"), String("<p class=\"one two three\">|</p>"));
	CHECK_EQ(html("div#page.section.main"), String("<div id=\"page\" class=\"section main\">|</div>"));
	CHECK_EQ(html("td[title=\"Hello world!\" colspan=3]"), String("<td title=\"Hello world!\" colspan=\"3\">|</td>"));
	CHECK_EQ(html("[a='value1' b=\"value2\"]"), String("<div a=\"value1\" b=\"value2\">|</div>"));
	// An attribute without a value is one to fill in; a known boolean one is written bare.
	CHECK_EQ(html("div[data-id]"), String("<div data-id=\"|\">|</div>"));
	CHECK_EQ(html("input[disabled]"), String("<input type=\"text\" disabled>"));
	CHECK_EQ(html("a{Click me}"), String("<a href=\"|\">Click me</a>"));
	CHECK_EQ(html("p>{Click }+a{here}+{ to continue}"), String("<p>Click <a href=\"|\">here</a> to continue</p>"));
	// The text may hold braces of its own, as {{ }} does.
	CHECK_EQ(html("p{Hi {{ name }}}"), String("<p>Hi {{ name }}</p>"));
	CHECK_EQ(html("p{a\\}b}"), String("<p>a}b</p>"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] numbering with $") {
	CHECK_EQ(html("ul>li.item$*3"), String("<ul>\n\t<li class=\"item1\">|</li>\n\t<li class=\"item2\">|</li>\n\t<li class=\"item3\">|</li>\n</ul>"));
	CHECK_EQ(html("h$[title=item$]{Header $}*3"), String("<h1 title=\"item1\">Header 1</h1>\n<h2 title=\"item2\">Header 2</h2>\n<h3 title=\"item3\">Header 3</h3>"));
	CHECK_EQ(html("ul>li.item$$$*2"), String("<ul>\n\t<li class=\"item001\">|</li>\n\t<li class=\"item002\">|</li>\n</ul>"));
	CHECK_EQ(html("ul>li.item$@-*3"), String("<ul>\n\t<li class=\"item3\">|</li>\n\t<li class=\"item2\">|</li>\n\t<li class=\"item1\">|</li>\n</ul>"));
	CHECK_EQ(html("ul>li.item$@3*3"), String("<ul>\n\t<li class=\"item3\">|</li>\n\t<li class=\"item4\">|</li>\n\t<li class=\"item5\">|</li>\n</ul>"));
	CHECK_EQ(html("ul>li.item$@-3*3"), String("<ul>\n\t<li class=\"item5\">|</li>\n\t<li class=\"item4\">|</li>\n\t<li class=\"item3\">|</li>\n</ul>"));
	// A child of a repeated element counts with it; an escaped dollar is a dollar.
	CHECK_EQ(html("ul>li*2>b{$}"), String("<ul>\n\t<li><b>1</b></li>\n\t<li><b>2</b></li>\n</ul>"));
	CHECK_EQ(html("p{\\$5}"), String("<p>$5</p>"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] implicit tag names follow the parent") {
	CHECK_EQ(html(".wrap>.content"), String("<div class=\"wrap\">\n\t<div class=\"content\">|</div>\n</div>"));
	CHECK_EQ(html("em>.info"), String("<em><span class=\"info\">|</span></em>"));
	CHECK_EQ(html("ul>.item*2"), String("<ul>\n\t<li class=\"item\">|</li>\n\t<li class=\"item\">|</li>\n</ul>"));
	CHECK_EQ(html("table>.row>.col"), String("<table>\n\t<tr class=\"row\">\n\t\t<td class=\"col\">|</td>\n\t</tr>\n</table>"));
	CHECK_EQ(html("select>.o"), String("<select name=\"|\" id=\"|\">\n\t<option value=\"|\" class=\"o\">|</option>\n</select>"));
	// Typed inside an element, the first one follows that element.
	LangEmmetOptions in_list;
	in_list.parent_tag = "ul";
	CHECK_EQ(html(".item", in_list), String("<li class=\"item\">|</li>"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] the snippets Emmet knows") {
	CHECK_EQ(html("a"), String("<a href=\"|\">|</a>"));
	CHECK_EQ(html("a:link"), String("<a href=\"http://\">|</a>"));
	CHECK_EQ(html("img"), String("<img src=\"|\" alt=\"|\">"));
	CHECK_EQ(html("bq"), String("<blockquote>|</blockquote>"));
	CHECK_EQ(html("btn"), String("<button>|</button>"));
	CHECK_EQ(html("btn:s"), String("<button type=\"submit\">|</button>"));
	CHECK_EQ(html("input:c"), String("<input type=\"checkbox\" name=\"|\" id=\"|\">"));
	CHECK_EQ(html("input:s"), String("<input type=\"submit\" value=\"|\">"));
	CHECK_EQ(html("ul+"), String("<ul>\n\t<li>|</li>\n</ul>"));
	CHECK_EQ(html("table+"), String("<table>\n\t<tr>\n\t\t<td>|</td>\n\t</tr>\n</table>"));
	CHECK_EQ(html("link:css"), String("<link rel=\"stylesheet\" href=\"style.css\">"));
	// A tag Emmet does not know is a tag.
	CHECK_EQ(html("my-card"), String("<my-card>|</my-card>"));
	CHECK_EQ(html("br"), String("<br>"));
	CHECK_EQ(html("p>br+a"), String("<p><br><a href=\"|\">|</a></p>"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] the page skeleton: html:5 and !") {
	const String page = "<!DOCTYPE html>\n<html lang=\"en\">\n\t<head>\n\t\t<meta charset=\"utf-8\">\n\t\t<title>|</title>\n\t</head>\n\t<body>\n\t\t|\n\t</body>\n</html>";
	CHECK_EQ(html("html:5"), page);
	CHECK_EQ(html("!"), page);
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] lorem") {
	const String text = html("p>lorem10");
	CHECK(text.begins_with("<p>Lorem ipsum dolor sit amet consectetur adipisicing elit"));
	CHECK(text.ends_with(".</p>"));
	CHECK_EQ(text.get_slice(">", 1).get_slice("<", 0).split(" ").size(), 10);
	// The default is thirty words, and every copy of a repeated one is different.
	const String thirty = html("lorem");
	CHECK_EQ(thirty.split(" ").size(), 30);
	const String two = html("p*2>lorem5");
	const Vector<String> lines = two.split("\n");
	REQUIRE_EQ(lines.size(), 2);
	CHECK_NE(lines[0], lines[1]);
	CHECK_EQ(html("lipsum3").split(" ").size(), 3);
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] the dialect: bind: and on: attributes, components, dialect elements") {
	CHECK_EQ(html("button[on:click=_on_buy bind:disabled=locked]{Buy}"), String("<button on:click=\"_on_buy\" bind:disabled=\"locked\">Buy</button>"));
	CHECK_EQ(html("template[bind:for=\"item in items\" bind:key=item.id]>li{{{ item.name }}}"),
			String("<template bind:for=\"item in items\" bind:key=\"item.id\">\n\t<li>{{ item.name }}</li>\n</template>"));
	CHECK_EQ(html("godot-input"), String("<godot-input action=\"|\">|</godot-input>"));
	CHECK_EQ(html("lottie"), String("<lottie src=\"|\">|</lottie>"));
	Ref<ProjectIndex> index;
	index.instantiate();
	index->update_file("res://components/inventory-slot.html", "<div class=\"slot\"><slot name=\"icon\"></slot></div>");
	index->update_file("res://components/inventory-slot.gd", "extends Node\nfunc _ready():\n\tvar label = get_attribute(\"label\")\n\tvar count = get_attribute(\"count\")\n");
	LangEmmetOptions with_project;
	with_project.snapshot = index->get_snapshot();
	CHECK_EQ(html("inventory-slot", with_project), String("<inventory-slot count=\"|\" label=\"|\">|</inventory-slot>"));
	CHECK_EQ(html("inventory-slot[label=Sword]", with_project), String("<inventory-slot count=\"|\" label=\"Sword\">|</inventory-slot>"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] what is not an abbreviation") {
	for (const char *bad_text : { "", "a>", "a++b", "(a", "a)", "a[b", "a{b", "a>{x}>b", "*3", ">a", "a b", "10", "a#", "a.", "li*", "a*x" }) {
		const String bad = bad_text;
		CAPTURE(bad);
		CHECK(html(bad).begins_with("ERROR"));
	}
}

// ---- Wrap with Abbreviation ----

TEST_CASE("[HtmlUI][EditorTools][Emmet] wrap: the text goes in the innermost last element, or where $# is") {
	CHECK_EQ(wrap("div.box", "Hello"), String("<div class=\"box\">Hello</div>"));
	CHECK_EQ(wrap("ul>li", "Hello"), String("<ul>\n\t<li>Hello</li>\n</ul>"));
	CHECK_EQ(wrap("a[href=$#]{$#}", "http://x"), String("<a href=\"http://x\">http://x</a>"));
	CHECK_EQ(wrap("div.box", "a\nb"), String("<div class=\"box\">\n\ta\n\tb\n</div>"));
	// The lines of an indented block keep their own indentation relative to each other.
	CHECK_EQ(wrap("div", "  one\n    two"), String("<div>\n\tone\n\t  two\n</div>"));
	// A * without a number makes one element for each line.
	CHECK_EQ(wrap("ul>li*", "a\nb\nc"), String("<ul>\n\t<li>a</li>\n\t<li>b</li>\n\t<li>c</li>\n</ul>"));
	CHECK_EQ(wrap("ul>li.item$*>a", "x\ny"), String("<ul>\n\t<li class=\"item1\"><a href=\"|\">x</a></li>\n\t<li class=\"item2\"><a href=\"|\">y</a></li>\n</ul>"));
	// Without wrapping a * with no number is not an abbreviation.
	CHECK(html("ul>li*").begins_with("ERROR"));
}

// ---- CSS ----

TEST_CASE("[HtmlUI][EditorTools][Emmet] css: a property and its values") {
	CHECK_EQ(css("m10"), String("margin: 10px;"));
	CHECK_EQ(css("m10-20"), String("margin: 10px 20px;"));
	CHECK_EQ(css("m-10"), String("margin: -10px;"));
	CHECK_EQ(css("m10--20"), String("margin: 10px -20px;"));
	CHECK_EQ(css("m0-auto"), String("margin: 0 auto;"));
	CHECK_EQ(css("m1.5"), String("margin: 1.5em;"));
	CHECK_EQ(css("p10p"), String("padding: 10%;"));
	CHECK_EQ(css("w100p"), String("width: 100%;"));
	CHECK_EQ(css("h50e"), String("height: 50em;"));
	CHECK_EQ(css("mt2rem"), String("margin-top: 2rem;"));
	CHECK_EQ(css("z10"), String("z-index: 10;"));
	CHECK_EQ(css("op.5"), String("opacity: 0.5;"));
	CHECK_EQ(css("lh1.5"), String("line-height: 1.5;"));
	CHECK_EQ(css("fw700"), String("font-weight: 700;"));
	CHECK_EQ(css("m10!"), String("margin: 10px !important;"));
	CHECK_EQ(css("m"), String("margin: |;"));
	CHECK_EQ(css("color"), String("color: |;"));
	CHECK_EQ(css("m:10"), String("margin: 10px;"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] css: colours") {
	CHECK_EQ(css("c#f00"), String("color: #f00;"));
	CHECK_EQ(css("c#"), String("color: #000;"));
	CHECK_EQ(css("c#1"), String("color: #111;"));
	CHECK_EQ(css("c#12"), String("color: #121212;"));
	CHECK_EQ(css("c#ABCDEF"), String("color: #abcdef;"));
	CHECK_EQ(css("bgc#fc0"), String("background-color: #fc0;"));
	CHECK_EQ(css("c#fff.5"), String("color: rgba(255, 255, 255, 0.5);"));
	CHECK_EQ(css("bd1-s#000"), String("border: 1px solid #000;"));
	CHECK_EQ(css("bd"), String("border: 1px solid #000;"));
	CHECK_EQ(css("bgi"), String("background-image: url(|);"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] css: keywords, fuzzy, against the engine's properties only") {
	CHECK_EQ(css("dib"), String("display: inline-block;"));
	CHECK_EQ(css("df"), String("display: flex;"));
	CHECK_EQ(css("db"), String("display: block;"));
	CHECK_EQ(css("dn"), String("display: none;"));
	CHECK_EQ(css("posa"), String("position: absolute;"));
	CHECK_EQ(css("pos:r"), String("position: relative;"));
	CHECK_EQ(css("tac"), String("text-align: center;"));
	CHECK_EQ(css("fwb"), String("font-weight: bold;"));
	CHECK_EQ(css("m-a"), String("margin: auto;"));
	CHECK_EQ(css("jc:c"), String("justify-content: center;"));
	CHECK_EQ(css("cur:p"), String("cursor: pointer;"));
	// Abbreviations that are not in the table are matched against the property names by their letters.
	CHECK_EQ(lang_emmet_css_property("bgc"), String("background-color"));
	CHECK_EQ(lang_emmet_css_property("pev"), String("pointer-events"));
	CHECK_EQ(lang_emmet_css_property("fsz"), String("font-size"));
	CHECK_EQ(lang_emmet_css_property("ovx"), String("overflow-x"));
	// A property the engine does not have is never produced, however the letters fit.
	CHECK_EQ(lang_emmet_css_property("zzz"), String());
	CHECK(css("qqqq").begins_with("ERROR"));
	CHECK(css("123").begins_with("ERROR"));
}

// ---- Where an abbreviation is ----

static LangEmmetMatch find_in(const String &p_path, const String &p_marked) {
	const int caret = p_marked.find("|");
	REQUIRE(caret >= 0);
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_marked.replace("|", ""));
	return lang_emmet_find(**doc, caret, Ref<ProjectIndexSnapshot>());
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] finding the abbreviation before the caret") {
	LangEmmetMatch m = find_in("res://p.html", "<body>\n\tul>li*3|\n</body>");
	CHECK(m.found);
	CHECK_EQ(m.abbreviation, String("ul>li*3"));
	CHECK(m.syntax);
	CHECK(m.at_start);
	CHECK_FALSE(m.css);
	m = find_in("res://p.html", "<ul>\n\t.item[data-x=\"a b\"]{hi there}|\n</ul>");
	CHECK_EQ(m.abbreviation, String(".item[data-x=\"a b\"]{hi there}"));
	CHECK_EQ(m.parent_tag, String("ul"));
	// A tag before it ends the search; so does white space.
	m = find_in("res://p.html", "<p>div>p|</p>");
	CHECK_EQ(m.abbreviation, String("div>p"));
	m = find_in("res://p.html", "<p>hello div.a|</p>");
	CHECK_EQ(m.abbreviation, String("div.a"));
	CHECK_FALSE(m.at_start);
	// Plain words are only abbreviations when they name something.
	m = find_in("res://p.html", "<p>\n\thello|\n</p>");
	CHECK(m.found);
	CHECK_FALSE(m.syntax);
	CHECK_FALSE(m.known);
	m = find_in("res://p.html", "<p>\n\tform|\n</p>");
	CHECK(m.known);
	// Not in a tag, an attribute, a comment, a script or the middle of a word.
	CHECK_FALSE(find_in("res://p.html", "<div cl|ass=\"a\"></div>").found);
	CHECK_FALSE(find_in("res://p.html", "<div class=\"ul>li|\"></div>").found);
	CHECK_FALSE(find_in("res://p.html", "<!-- ul>li| -->").found);
	CHECK_FALSE(find_in("res://p.html", "<script>ul>li|</script>").found);
	CHECK_FALSE(find_in("res://p.html", "<p>ab|cd</p>").found);
	// CSS: where a declaration goes.
	m = find_in("res://t.css", ".a { m10-20| }");
	CHECK(m.found);
	CHECK(m.css);
	CHECK_EQ(m.abbreviation, String("m10-20"));
	m = find_in("res://t.css", ".a { color: red; bgc#f00| }");
	CHECK_EQ(m.abbreviation, String("bgc#f00"));
	m = find_in("res://p.html", "<div style=\"m10|\"></div>");
	CHECK(m.css);
	CHECK_FALSE(find_in("res://t.css", ".a { color: m10| }").found);
	CHECK_FALSE(find_in("res://t.css", "m10|").found);
}

// ---- Templates ----

TEST_CASE("[HtmlUI][EditorTools][Emmet] live templates: variables, the end, repeats and dollar signs") {
	LangTemplate t;
	t.abbreviation = "t";
	t.text = "<div class=\"$NAME$\">\n\t$BODY$ and $NAME$ at $$5, $index\n</div>$END$";
	t.variables = { { "NAME", "box" }, { "BODY", "x" } };
	const LangSnippet s = lang_template_expand(t);
	CHECK_EQ(s.text, String("<div class=\"box\">\n\tx and box at $5, $index\n</div>"));
	REQUIRE_EQ(s.fields.size(), 2);
	CHECK_EQ(s.fields[0].name, String("NAME"));
	REQUIRE_EQ(s.fields[0].ranges.size(), 2); // Written twice: the second follows the first.
	CHECK_EQ(s.text.substr(s.fields[0].ranges[0].begin, s.fields[0].ranges[0].length()), String("box"));
	CHECK_EQ(s.text.substr(s.fields[0].ranges[1].begin, s.fields[0].ranges[1].length()), String("box"));
	CHECK_EQ(s.fields[1].name, String("BODY"));
	CHECK_EQ(s.exit, s.text.length());
	CHECK_EQ(lang_template_expand(t, "sel").text, s.text);
	t.text = "[$SELECTION$]";
	CHECK_EQ(lang_template_expand(t, "sel").text, String("[sel]"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] live templates: the built-in set and the user's file") {
	const Vector<LangTemplate> &builtin = lang_builtin_templates();
	HashSet<String> names;
	for (const LangTemplate &t : builtin) {
		CHECK(t.builtin);
		CHECK_FALSE(t.description.is_empty());
		names.insert(t.abbreviation);
		// Each one expands to text with its fields placed and no variable left over.
		const LangSnippet s = lang_template_expand(t);
		CHECK_FALSE(s.text.contains("$"));
	}
	for (const char *n : { "htmlview", "component", "bindfor", "media", "keyframes", "flexrule", "flexbox", "gridrule", "gridbox" }) {
		CAPTURE(n);
		CHECK(names.has(n));
	}
	Vector<LangTemplate> user;
	Vector<String> disabled;
	String error;
	const String json = "{\"templates\": [{\"abbreviation\": \"card\", \"description\": \"A card\", \"contexts\": [\"html\"], \"text\": [\"<div class=\\\"$NAME$\\\">\", \"\\t$END$\", \"</div>\"], \"variables\": {\"NAME\": \"card\"}},"
						"{\"abbreviation\": \"media\", \"contexts\": [\"css-sheet\"], \"text\": \"@media (max-width: $W$) {}\", \"variables\": {\"W\": \"480px\"}},"
						"{\"abbreviation\": \"slot\", \"disabled\": true}]}";
	REQUIRE(lang_templates_parse_json(json, user, disabled, error));
	CHECK_EQ(error, String());
	REQUIRE_EQ(user.size(), 2);
	CHECK_EQ(lang_template_expand(user[0]).text, String("<div class=\"card\">\n\t\n</div>"));
	const Vector<LangTemplate> merged = lang_templates_merge(user, disabled);
	int media = 0;
	bool has_slot = false;
	bool has_card = false;
	for (const LangTemplate &t : merged) {
		media += t.abbreviation == "media";
		has_slot = has_slot || t.abbreviation == "slot";
		has_card = has_card || t.abbreviation == "card";
		if (t.abbreviation == "media") {
			CHECK_FALSE(t.builtin); // The user's replaced the built-in one.
		}
	}
	CHECK_EQ(media, 1);
	CHECK_FALSE(has_slot);
	CHECK(has_card);
	// The built-ins as a file, read back, are the same templates.
	Vector<LangTemplate> back;
	Vector<String> none;
	REQUIRE(lang_templates_parse_json(lang_templates_to_json(builtin), back, none, error));
	REQUIRE_EQ(back.size(), builtin.size());
	for (int i = 0; i < back.size(); i++) {
		CHECK_EQ(back[i].text, builtin[i].text);
		CHECK_EQ(back[i].contexts, builtin[i].contexts);
	}
	// A broken file says where.
	Vector<LangTemplate> none_user;
	CHECK_FALSE(lang_templates_parse_json("{\"templates\": [", none_user, none, error));
	CHECK_FALSE(error.is_empty());
	CHECK_FALSE(lang_templates_parse_json("{\"templates\": [{\"abbreviation\": \"a b\", \"text\": \"x\"}]}", none_user, none, error));
	CHECK(error.contains("abbreviation"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] reindenting a snippet keeps its fields on their text") {
	LangTemplate t;
	t.abbreviation = "t";
	t.text = "<ul>\n\t<li>$A$</li>\n\n</ul>$END$";
	t.variables = { { "A", "x" } };
	const LangSnippet s = lang_template_expand(t);
	const LangSnippet r = lang_snippet_reindent(s, "  ", "    ");
	CHECK_EQ(r.text, String("<ul>\n      <li>x</li>\n\n  </ul>"));
	CHECK_EQ(r.text.substr(r.fields[0].ranges[0].begin, r.fields[0].ranges[0].length()), String("x"));
	CHECK_EQ(r.exit, r.text.length());
}

// ---- The completion list ----

static Ref<ProjectIndexSnapshot> empty_project() {
	Ref<ProjectIndex> index;
	index.instantiate();
	return index->get_snapshot();
}

static LangCompletionResult complete(const String &p_path, const String &p_marked, bool p_forced = false, bool p_templates_only = false) {
	// Not a static: a Ref held by a function-local static is released at process exit, after ObjectDB has gone (task 337).
	const Ref<ProjectIndexSnapshot> snapshot = empty_project();
	const int caret = p_marked.find("|");
	REQUIRE(caret >= 0);
	const Ref<LangDocument> doc = LangDocument::analyse(p_path, p_marked.replace("|", ""));
	LangCompletionEnvironment env;
	env.templates = lang_builtin_templates();
	env.templates_only = p_templates_only;
	return lang_complete(**doc, caret, snapshot, env, p_forced);
}

static const LangCompletionItem *find_item(const LangCompletionResult &p_result, LangCompletionKind p_kind, const String &p_label) {
	for (const LangCompletionItem &item : p_result.items) {
		if (item.kind == p_kind && item.label == p_label) {
			return &item;
		}
	}
	return nullptr;
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] the list: an abbreviation with syntax is offered by itself, at the start of a line") {
	LangCompletionResult r = complete("res://p.html", "<body>\n\tul>li*2|\n</body>");
	const LangCompletionItem *item = find_item(r, COMPLETION_EMMET, "ul>li*2");
	REQUIRE(item);
	CHECK(item->is_snippet);
	CHECK_EQ(show(item->snippet), String("<ul>\n\t<li>|</li>\n\t<li>|</li>\n</ul>"));
	CHECK_EQ(r.replace.length(), 7);
	// A bare word does not open a list on its own (ordinary text), but Ctrl+Space finds it.
	r = complete("res://p.html", "<body>\n\tform|\n</body>");
	CHECK(r.items.is_empty());
	r = complete("res://p.html", "<body>\n\tform|\n</body>", true);
	CHECK(find_item(r, COMPLETION_EMMET, "form"));
	// Not in the middle of a line of text.
	r = complete("res://p.html", "<p>some text ul>li|</p>");
	CHECK(r.items.is_empty());
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] the list: css abbreviations replace the whole abbreviation, beside the ordinary names") {
	LangCompletionResult r = complete("res://t.css", ".a { m10-20| }");
	const LangCompletionItem *item = find_item(r, COMPLETION_EMMET, "m10-20");
	REQUIRE(item);
	CHECK_EQ(show(item->snippet), String("margin: 10px 20px;"));
	r = complete("res://t.css", ".a { bgc#f00| }");
	REQUIRE(find_item(r, COMPLETION_EMMET, "bgc#f00"));
	CHECK_EQ(r.replace.length(), 7); // The whole abbreviation, not the f00 after the hash.
	CHECK(r.items.size() == 1);
	// A word is the property list; the abbreviation joins when it is more than a word.
	r = complete("res://t.css", ".a { mar| }");
	CHECK(find_item(r, COMPLETION_PROPERTY, "margin"));
	CHECK_FALSE(find_item(r, COMPLETION_EMMET, "mar"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] the list: live templates of the place") {
	LangCompletionResult r = complete("res://t.css", "med|");
	CHECK(find_item(r, COMPLETION_TEMPLATE, "media"));
	CHECK_FALSE(find_item(r, COMPLETION_TEMPLATE, "flexbox")); // A declaration template does not belong between rules.
	r = complete("res://t.css", ".a { fl| }");
	CHECK(find_item(r, COMPLETION_TEMPLATE, "flexbox"));
	CHECK_FALSE(find_item(r, COMPLETION_TEMPLATE, "media"));
	// The same label may come twice (a template and a property); both stay.
	CHECK(find_item(r, COMPLETION_PROPERTY, "flex"));
	// In HTML text templates are offered when asked for (Ctrl+Space, Ctrl+J), not while typing prose.
	r = complete("res://p.html", "<body>\n\tbind|\n</body>");
	CHECK(r.items.is_empty());
	r = complete("res://p.html", "<body>\n\tbind|\n</body>", true);
	CHECK(find_item(r, COMPLETION_TEMPLATE, "bindfor"));
	r = complete("res://p.html", "<body>\n\t|\n</body>", true, true);
	CHECK(find_item(r, COMPLETION_TEMPLATE, "htmlview"));
	CHECK(find_item(r, COMPLETION_TEMPLATE, "component"));
	CHECK_FALSE(find_item(r, COMPLETION_TEMPLATE, "media"));
	// Never after `.`, `#`, `:` or `@`, which have lists of their own.
	r = complete("res://t.css", ".med|");
	CHECK_FALSE(find_item(r, COMPLETION_TEMPLATE, "media"));
	// Not in a tag or a comment.
	CHECK(complete("res://p.html", "<div bind|></div>", true).items.size() > 0);
	CHECK_FALSE(find_item(complete("res://p.html", "<div bind|></div>", true), COMPLETION_TEMPLATE, "bindfor"));
	CHECK(complete("res://t.css", "/* med| */", true).items.is_empty());
}

// ---- In a real editor ----

static void send_char(char32_t p_char) {
	Ref<InputEventKey> event;
	event.instantiate();
	event->set_keycode((Key)p_char);
	event->set_unicode(p_char);
	event->set_pressed(true);
	((DisplayServerMock *)(DisplayServer::get_singleton()))->simulate_event(event);
	MessageQueue::get_singleton()->flush();
}

static void send_text(const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		send_char(p_text[i]);
	}
}

struct Session {
	CodeEdit *edit = nullptr;
	HtmlCodeCompletion *completion = nullptr;
	HtmlCodeSnippets *snippets = nullptr;

	Session(const String &p_path, const String &p_text = String(), int p_caret_column = -1) {
		if (!EditorHtmlLanguage::get_singleton()) {
			EditorHtmlLanguage::create();
		}
		edit = memnew(CodeEdit);
		SceneTree::get_singleton()->get_root()->add_child(edit);
		edit->set_auto_brace_completion_enabled(true);
		edit->set_auto_indent_enabled(true);
		edit->set_indent_using_spaces(false);
		HtmlCodeEditor *editor = HtmlCodeEditor::attach(edit, p_path);
		completion = editor->get_completion();
		snippets = editor->get_snippets();
		edit->set_text(p_text);
		edit->set_caret_line(edit->get_line_count() - 1);
		edit->set_caret_column(p_caret_column >= 0 ? p_caret_column : edit->get_line(edit->get_line_count() - 1).length());
		edit->grab_focus();
	}
	~Session() {
		SceneTree::get_singleton()->get_root()->remove_child(edit);
		memdelete(edit);
		EditorHtmlLanguage::destroy();
	}
	String text() const { return edit->get_text(); }
	// The text with the caret as a bar, or the selection between two.
	String where() const {
		String t = edit->get_text();
		if (edit->has_selection()) {
			const LineIndex lines(t);
			const int a = lines.offset_at(edit->get_selection_from_line(), edit->get_selection_from_column(), t);
			const int b = lines.offset_at(edit->get_selection_to_line(), edit->get_selection_to_column(), t);
			return t.insert(b, "]").insert(a, "[");
		}
		const LineIndex lines(t);
		return t.insert(lines.offset_at(edit->get_caret_line(), edit->get_caret_column(), t), "|");
	}
};

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] typing an abbreviation and pressing Tab expands it, and Tab goes to the last stop") {
	Session s("res://p.html", "<body>\n\t");
	send_text("ul>li*2");
	CHECK_EQ(s.text(), String("<body>\n\tul>li*2"));
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(s.text(), String("<body>\n\t<ul>\n\t\t<li></li>\n\t\t<li></li>\n\t</ul>"));
	CHECK_EQ(s.where(), String("<body>\n\t<ul>\n\t\t<li>|</li>\n\t\t<li></li>\n\t</ul>"));
	CHECK(s.snippets->is_active());
	send_text("one");
	// The last stop is the exit: Tab goes there and the session is over, as in any editor's snippets.
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_FALSE(s.snippets->is_active());
	CHECK_EQ(s.where(), String("<body>\n\t<ul>\n\t\t<li>one</li>\n\t\t<li>|</li>\n\t</ul>"));
	send_text("two");
	CHECK_EQ(s.where(), String("<body>\n\t<ul>\n\t\t<li>one</li>\n\t\t<li>two|</li>\n\t</ul>"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] Tab walks a tag's attributes, Shift+Tab goes back, Escape stops") {
	Session s("res://p.html", "");
	send_text("a[title]");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(s.where(), String("<a href=\"|\" title=\"\"></a>"));
	send_text("go.html");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(s.where(), String("<a href=\"go.html\" title=\"|\"></a>"));
	SEND_GUI_ACTION("ui_text_dedent");
	CHECK_EQ(s.where(), String("<a href=\"[go.html]\" title=\"\"></a>"));
	CHECK(s.snippets->is_active());
	SEND_GUI_ACTION("ui_cancel");
	CHECK_FALSE(s.snippets->is_active());
	// With no session Tab is a tab again.
	Session t("res://p.html", "<p>\n\t");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(t.text(), String("<p>\n\t\t"));
	// Moving away from the stops ends the session.
	Session u("res://p.html", "");
	send_text("div>a");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK(u.snippets->is_active());
	u.edit->set_caret_line(0);
	u.edit->set_caret_column(0);
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(u.snippets->is_active());
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] a bare word expands only when it names something; a word that does not is left alone") {
	Session s("res://p.html", "<p>\n\t");
	send_text("hello");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(s.text(), String("<p>\n\thello\t"));
	Session t("res://p.html", "<p>\n\t");
	send_text("form");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(t.text(), String("<p>\n\t<form action=\"\"></form>"));
	Session u("res://p.html", "<p>\n\t");
	send_text("a>");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(u.text(), String("<p>\n\ta>\t")); // Not an abbreviation: a tab.
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] the popup shows the abbreviation, and Enter expands it") {
	Session s("res://p.html", "<body>\n\t");
	send_text("ul>li");
	CHECK(s.completion->is_open());
	CHECK(s.completion->get_open_labels().has("ul>li  [Emmet]"));
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(s.text(), String("<body>\n\t<ul>\n\t\t<li></li>\n\t</ul>"));
	CHECK_EQ(s.where(), String("<body>\n\t<ul>\n\t\t<li>|</li>\n\t</ul>"));
	CHECK_FALSE(s.completion->is_open());
	// A bare word in text opens nothing, so Enter is a new line.
	Session t("res://p.html", "<p>\n\t");
	send_text("form");
	CHECK_FALSE(t.completion->is_open());
	SEND_GUI_ACTION("ui_text_newline");
	CHECK_EQ(t.edit->get_line_count(), 3);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] css: m10-20 and Tab, and in the popup") {
	Session s("res://t.css", ".a {\n\t");
	send_text("m10-20");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(s.where(), String(".a {\n\tmargin: 10px 20px;|"));
	Session t("res://t.css", ".a {\n\t");
	send_text("bgc#f00");
	CHECK(t.completion->is_open());
	CHECK(t.completion->get_open_labels().has("bgc#f00  [Emmet]"));
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK_EQ(t.text(), String(".a {\n\tbackground-color: #f00;"));
	// In style="".
	Session v("res://p.html", "<div style=\"\"></div>", 12);
	send_text("w100p");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(v.where(), String("<div style=\"width: 100%;|\"></div>"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] a live template: fields in order, mirrors follow, the end is where Tab stops") {
	Session s("res://p.html", "<body>\n\t");
	send_text("component");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK(s.snippets->is_active());
	CHECK_EQ(s.snippets->get_active_text(), String("component"));
	CHECK(s.text().contains("<div class=\"component\">\n\t\t<slot></slot>\n\t</div>"));
	// The default is selected: typing replaces it, in every place the variable is written.
	send_text("card");
	CHECK_EQ(s.text(), String("<body>\n\t<div class=\"card\">\n\t\t<slot></slot>\n\t</div>\n\n\t<style>\n\t\t.card {\n\t\t\t\n\t\t}\n\t</style>"));
	CHECK_EQ(s.snippets->get_active_text(), String("card"));
	SEND_GUI_ACTION("ui_text_indent"); // Past the last field: the caret goes to the end ($END$).
	CHECK_FALSE(s.snippets->is_active());
	CHECK_EQ(s.where(), String("<body>\n\t<div class=\"card\">\n\t\t<slot></slot>\n\t</div>\n\n\t<style>\n\t\t.card {\n\t\t\t|\n\t\t}\n\t</style>"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] a live template: several fields, each selected with its default") {
	Session s("res://t.css", "");
	send_text("media");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(s.where(), String("@media ([min-width]: 600px) {\n\t.panel {\n\t\t\n\t}\n}"));
	send_text("max-width");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(s.where(), String("@media (max-width: [600px]) {\n\t.panel {\n\t\t\n\t}\n}"));
	send_text("480px");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK_EQ(s.where(), String("@media (max-width: 480px) {\n\t[.panel] {\n\t\t\n\t}\n}"));
	// Enter finishes: the caret goes to the end place and nothing else happens.
	SEND_GUI_ACTION("ui_text_newline");
	CHECK_FALSE(s.snippets->is_active());
	CHECK_EQ(s.where(), String("@media (max-width: 480px) {\n\t.panel {\n\t\t|\n\t}\n}"));
	CHECK_EQ(s.edit->get_line_count(), 5);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] a live template through the popup, and Ctrl+J lists them all") {
	Session s("res://t.css", ".a {\n\t");
	send_text("flexb");
	CHECK(s.completion->is_open());
	CHECK(s.completion->get_open_labels().has("flexbox"));
	SEND_GUI_ACTION("ui_text_completion_accept");
	CHECK(s.text().begins_with(".a {\n\tdisplay: flex;\n\tflex-direction: row;"));
	CHECK(s.snippets->is_active());
	s.snippets->cancel();
	Session t("res://p.html", "<body>\n\t");
	t.completion->request_templates();
	CHECK(t.completion->is_open());
	CHECK(t.completion->get_open_labels().has("htmlview"));
	CHECK_FALSE(t.completion->get_open_labels().has("media"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] the whole expansion is one undo step") {
	Session s("res://p.html", "<body>\n\t");
	send_text("ul>li*2");
	SEND_GUI_ACTION("ui_text_indent");
	s.snippets->cancel();
	CHECK(s.text().contains("<li></li>"));
	s.edit->undo();
	CHECK_EQ(s.text(), String("<body>\n\tul>li*2"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] wrap with abbreviation: a selection, a line, several lines") {
	Session s("res://p.html", "<body>\n\tHello\n</body>");
	s.edit->select(1, 1, 1, 6);
	CHECK(s.snippets->wrap_with_abbreviation("div.box"));
	CHECK_EQ(s.text(), String("<body>\n\t<div class=\"box\">Hello</div>\n</body>"));
	// With no selection the caret's line is wrapped, and the indentation stays outside.
	Session t("res://p.html", "<ul>\n\t\tone\n</ul>");
	t.edit->set_caret_line(1);
	CHECK(t.snippets->wrap_with_abbreviation("li"));
	CHECK_EQ(t.text(), String("<ul>\n\t\t<li>one</li>\n</ul>"));
	// Several lines: each stays on its own line inside, one level deeper; * makes an element of each.
	Session u("res://p.html", "<body>\n\ta\n\tb\n</body>");
	u.edit->select(1, 0, 2, 2);
	CHECK(u.snippets->wrap_with_abbreviation("div>p"));
	CHECK_EQ(u.text(), String("<body>\n\t<div>\n\t\t<p>\n\t\t\ta\n\t\t\tb\n\t\t</p>\n\t</div>\n</body>"));
	Session v("res://p.html", "<body>\n\ta\n\tb\n</body>");
	v.edit->select(1, 0, 3, 0);
	CHECK(v.snippets->wrap_with_abbreviation("ul>li*"));
	CHECK_EQ(v.text(), String("<body>\n\t<ul>\n\t\t<li>a</li>\n\t\t<li>b</li>\n\t</ul>\n</body>"));
	// Not an abbreviation: nothing changes.
	Session w("res://p.html", "<p>x</p>");
	w.edit->select(0, 3, 0, 4);
	CHECK_FALSE(w.snippets->wrap_with_abbreviation("a>"));
	CHECK_EQ(w.text(), String("<p>x</p>"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] the wrap prompt previews what the abbreviation makes") {
	Session s("res://p.html", "<body>\n\tHello\n</body>");
	s.edit->select(1, 1, 1, 6);
	s.snippets->open_wrap_prompt();
	REQUIRE(s.snippets->get_wrap_edit());
	s.snippets->get_wrap_edit()->set_text("p.a");
	s.snippets->get_wrap_edit()->emit_signal(SceneStringName(text_changed), "p.a");
	CHECK_EQ(s.snippets->get_wrap_preview()->get_text(), String("<p class=\"a\">Hello</p>"));
	s.snippets->get_wrap_edit()->emit_signal(SceneStringName(text_changed), "p>");
	CHECK_EQ(s.snippets->get_wrap_preview()->get_text(), String("Not an abbreviation"));
	s.snippets->get_wrap_edit()->emit_signal("text_submitted", "p.a");
	CHECK_EQ(s.text(), String("<body>\n\t<p class=\"a\">Hello</p>\n</body>"));
}

// ---- Task 319: filters, lorem in other languages, at-rules, wrapping in a style sheet, the undo step of a mirrored field ----

static String css_wrap(const String &p_abbreviation, const String &p_content) {
	const LangEmmetResult r = lang_emmet_expand_css(p_abbreviation, options(), &p_content);
	return r.ok ? show(r.snippet) : "ERROR: " + r.error;
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] the c filter puts a comment after an element that has an id or a class") {
	CHECK_EQ(html("ul>li.item$*2|c"), String("<ul>\n\t<li class=\"item1\">|</li>\n\t<!-- /.item1 -->\n\t<li class=\"item2\">|</li>\n\t<!-- /.item2 -->\n</ul>"));
	CHECK_EQ(html("div#page.wide.dark>p|c"), String("<div id=\"page\" class=\"wide dark\">\n\t<p>|</p>\n</div>\n<!-- /#page.wide.dark -->"));
	// No id or class, no comment; a void element has nothing to close.
	CHECK_EQ(html("div>img.x+br|c"), String("<div><img src=\"|\" alt=\"|\" class=\"x\"><br></div>"));
	// A | inside brackets or braces is not a filter.
	CHECK_EQ(html("p{a|b}"), String("<p>a|b</p>"));
	CHECK_EQ(html("div|nope").begins_with("ERROR: unknown filter"), true);
	CHECK_EQ(html("div|").begins_with("ERROR:"), true);
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] the bem filter: - is an element of the nearest block, _ a modifier") {
	CHECK_EQ(html("div.menu>ul.-list>li.-item._active|bem"), String("<div class=\"menu\">\n\t<ul class=\"menu__list\">\n\t\t<li class=\"menu__item menu__item_active\">|</li>\n\t</ul>\n</div>"));
	// A modifier on its own is of the block it is in; -- is the block above that.
	CHECK_EQ(html("div.b>div.-e>div.c>div.--f|bem"), String("<div class=\"b\">\n\t<div class=\"b__e\">\n\t\t<div class=\"c\">\n\t\t\t<div class=\"b__f\">|</div>\n\t\t</div>\n\t</div>\n</div>"));
	CHECK_EQ(html("div.b>p._big|bem"), String("<div class=\"b\">\n\t<p class=\"b b_big\">|</p>\n</div>"));
	// Both filters, in order.
	CHECK(html("div.b>p.-t|bem|c").contains("<!-- /.b__t -->"));
	// Without the filter nothing changes.
	CHECK_EQ(html("div.b>p.-t"), String("<div class=\"b\">\n\t<p class=\"-t\">|</p>\n</div>"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] lorem in other languages: a code after lorem picks the words") {
	const String latin = html("p>lorem4");
	CHECK(latin.contains("Lorem ipsum dolor sit"));
	for (const char *code : { "de", "es", "fr", "it", "pt", "nl", "ru" }) {
		const String text = html(String("p>lorem") + code + "12");
		INFO(code);
		CHECK_FALSE(text.begins_with("ERROR"));
		CHECK_FALSE(text.contains("ipsum"));
		CHECK_FALSE(text.contains("dolor"));
		// 12 words, a capital at the start and a full stop at the end.
		const String inner = text.substr(3, text.length() - 3 - String("</p>").length());
		CHECK_EQ(inner.split(" ", false).size(), 12);
		CHECK(inner.ends_with("."));
		CHECK_EQ(inner.substr(0, 1), inner.substr(0, 1).to_upper());
	}
	// The word count alone, and the same text every time.
	CHECK_EQ(html("p>loremfr5"), html("p>loremfr5"));
	CHECK_FALSE(html("p>lorem30").is_empty());
	// A name that only looks like one is a tag.
	CHECK_EQ(html("loremxx3"), String("<loremxx3>|</loremxx3>"));
	// Bare, it is known to the editor as an abbreviation.
	CHECK_EQ(html("p*2>loremde3").count("<p>"), 2);
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] CSS at-rule abbreviations") {
	CHECK_EQ(css("@i"), String("@import url(|);"));
	CHECK_EQ(css("@media"), String("@media |screen {\n\t|\n}"));
	CHECK_EQ(css("@m"), css("@media"));
	CHECK_EQ(css("@mq"), css("@media"));
	CHECK_EQ(css("@f"), String("@font-face {\n\tfont-family: |name;\n\tsrc: url(|);\n}"));
	CHECK(css("@kf").begins_with("@keyframes |name {\n\tfrom {"));
	CHECK(css("@s").contains("@supports (|display: grid)"));
	CHECK(css("@c").contains("@container (|min-width: 400px)"));
	CHECK(css("@l").contains("@layer |name"));
	CHECK(css("@nope").begins_with("ERROR"));
	// The first stop selects its words.
	const LangEmmetResult media = lang_emmet_expand_css("@m", options());
	REQUIRE(media.ok);
	REQUIRE_EQ(media.snippet.fields.size(), 1);
	CHECK_EQ(media.snippet.text.substr(media.snippet.fields[0].ranges[0].begin, media.snippet.fields[0].ranges[0].length()), String("screen"));
	// A property abbreviation is as it was.
	CHECK_EQ(css("m10"), String("margin: 10px;"));
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] an at-rule abbreviation is found between rules and inside a rule") {
	const Ref<LangDocument> sheet = LangDocument::analyse("res://t.css", ".a { color: red }\n@m");
	const LangEmmetMatch top = lang_emmet_find(**sheet, sheet->get_text().length(), Ref<ProjectIndexSnapshot>());
	REQUIRE(top.found);
	CHECK(top.css);
	CHECK(top.known);
	CHECK_EQ(top.abbreviation, String("@m"));
	CHECK_EQ(top.range.begin, sheet->get_text().length() - 2);
	const Ref<LangDocument> nested = LangDocument::analyse("res://t.css", ".a {\n\t@m\n}");
	const LangEmmetMatch inner = lang_emmet_find(**nested, nested->get_text().find("@m") + 2, Ref<ProjectIndexSnapshot>());
	REQUIRE(inner.found);
	CHECK_EQ(inner.abbreviation, String("@m"));
	// Not one: an at-rule that is not an abbreviation.
	const Ref<LangDocument> other = LangDocument::analyse("res://t.css", "@page");
	CHECK_FALSE(lang_emmet_find(**other, 5, Ref<ProjectIndexSnapshot>()).found);
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] wrapping in a style sheet: a selector, or an at-rule with its own prelude") {
	CHECK_EQ(css_wrap(".card", "color: red;\nmargin: 0;"), String(".card {\n\tcolor: red;\n\tmargin: 0;\n}"));
	CHECK_EQ(css_wrap("ul > li:hover", "color: red;"), String("ul > li:hover {\n\tcolor: red;\n}"));
	CHECK_EQ(css_wrap("@media (min-width: 600px)", ".a { color: red }"), String("@media (min-width: 600px) {\n\t.a { color: red }\n}"));
	// An abbreviation of the at-rule: its stop first, then the end.
	CHECK_EQ(css_wrap("@m", ".a { color: red }"), String("@media |screen {\n\t.a { color: red }\n}|"));
	CHECK(css_wrap("@nope", "x").begins_with("ERROR"));
	CHECK(css_wrap("a(b", "x").begins_with("ERROR"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] wrap with abbreviation in a .css file and in a <style> element") {
	Session s("res://t.css", ".a { color: red }\n.b { margin: 0 }\n");
	s.edit->select(0, 0, 1, 14);
	CHECK(s.snippets->wrap_with_abbreviation("@media (min-width: 600px)"));
	CHECK(s.text().begins_with("@media (min-width: 600px) {\n\t.a { color: red }\n\t.b { margin: 0 }\n}"));
	Session t("res://t.css", "\tcolor: red;\n");
	t.edit->select(0, 1, 0, 12);
	CHECK(t.snippets->wrap_with_abbreviation(".x"));
	CHECK(t.text().begins_with("\t.x {\n\t\tcolor: red;\n\t}"));
	Session h("res://p.html", "<style>\n\t.a { color: red }\n</style>\n");
	h.edit->select(1, 1, 1, 17);
	CHECK(h.snippets->wrap_with_abbreviation("@media print"));
	CHECK(h.text().contains("@media print {"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] an at-rule abbreviation expands with Tab, and the setting turns Emmet's Tab off but not live templates") {
	Session s("res://t.css", ".a { color: red }\n@m");
	SEND_GUI_ACTION("ui_text_indent");
	CHECK(s.text().contains("@media screen {"));
	CHECK(s.snippets->is_active());
	s.snippets->cancel();
	HtmlCodeSnippets::set_emmet_tab_override(0);
	Session t("res://p.html", "<body>\n\t");
	send_text("ul>li");
	CHECK_FALSE(t.snippets->expand_at_caret());
	CHECK_EQ(t.text(), String("<body>\n\tul>li"));
	// A live template is a word chosen on purpose: it still expands.
	Session u("res://t.css", "");
	send_text("media");
	CHECK(u.snippets->expand_at_caret());
	u.snippets->cancel();
	HtmlCodeSnippets::set_emmet_tab_override(1);
	Session v("res://p.html", "<body>\n\t");
	send_text("ul>li");
	CHECK(v.snippets->expand_at_caret());
	v.snippets->cancel();
	HtmlCodeSnippets::set_emmet_tab_override(-1);
}

TEST_CASE("[HtmlUI][EditorTools][Emmet] two layers of live templates: the project's file over the editor-wide one") {
	LangTemplate a;
	a.abbreviation = "card";
	a.text = "<div>editor</div>";
	a.contexts = TEMPLATE_HTML;
	LangTemplate b = a;
	b.text = "<div>project</div>";
	LangTemplate other;
	other.abbreviation = "row";
	other.text = "<tr></tr>";
	other.contexts = TEMPLATE_HTML;
	Vector<LangTemplate> user;
	user.push_back(a);
	user.push_back(other);
	Vector<String> disabled;
	disabled.push_back("htmlview");
	Vector<LangTemplate> over;
	over.push_back(b);
	Vector<String> over_disabled;
	over_disabled.push_back("media");
	lang_templates_layer(user, disabled, over, over_disabled);
	REQUIRE_EQ(user.size(), 2);
	CHECK_EQ(user[0].abbreviation, String("row"));
	CHECK_EQ(user[1].text, String("<div>project</div>"));
	CHECK(disabled.has("htmlview"));
	CHECK(disabled.has("media"));
	const Vector<LangTemplate> merged = lang_templates_merge(user, disabled);
	int cards = 0;
	bool has_media = false;
	for (const LangTemplate &t : merged) {
		cards += t.abbreviation == "card";
		has_media = has_media || (t.builtin && t.abbreviation == "media");
	}
	CHECK_EQ(cards, 1);
	CHECK_FALSE(has_media);
	// Same abbreviation in another context does not replace it.
	LangTemplate sheet = b;
	sheet.contexts = TEMPLATE_CSS_SHEET;
	Vector<LangTemplate> under;
	under.push_back(a);
	Vector<LangTemplate> over_sheet;
	over_sheet.push_back(sheet);
	Vector<String> none;
	Vector<String> none2;
	lang_templates_layer(under, none, over_sheet, none2);
	CHECK_EQ(under.size(), 2);
	// The editor-wide file's path is in the editor's config folder, whatever the project says.
	const String editor_path = HtmlCodeSnippets::get_editor_templates_path();
	CHECK((editor_path.is_empty() || editor_path.get_file() == "html_ui_templates.json")); // Empty where the editor has no paths (a test run).
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] typing in a field that is written twice is one undo step with its mirror") {
	Session s("res://p.html", "<body>\n\t");
	// A live template with a mirrored field: `$NAME$` twice.
	LangTemplate t;
	t.abbreviation = "pair";
	t.text = "<$NAME$>$END$</$NAME$>";
	t.contexts = TEMPLATE_HTML;
	LangSnippet snippet = lang_template_expand(t);
	s.edit->set_text("<body>\n\t");
	s.edit->set_caret_line(1);
	s.edit->set_caret_column(1);
	s.snippets->insert(snippet, 1, 1, 1);
	REQUIRE(s.snippets->is_active());
	CHECK_EQ(s.text(), String("<body>\n\t<></>"));
	send_text("b");
	MessageQueue::get_singleton()->flush();
	CHECK_EQ(s.text(), String("<body>\n\t<b></b>"));
	send_text("c");
	MessageQueue::get_singleton()->flush();
	CHECK_EQ(s.text(), String("<body>\n\t<bc></bc>"));
	// One undo takes the last key and its mirror away together.
	s.edit->undo();
	CHECK_EQ(s.text(), String("<body>\n\t<b></b>"));
	s.edit->undo();
	CHECK_EQ(s.text(), String("<body>\n\t<></>"));
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Emmet] surround with live template: the selection goes where $SELECTION$ is, and the template's fields follow") {
	Session s("res://p.html", "<body>\n\ta\n\tb\n</body>");
	s.edit->select(1, 0, 2, 2);
	CHECK(s.snippets->surround_with_template("wrapdiv"));
	CHECK_EQ(s.text(), String("<body>\n\t<div class=\"box\">\n\t\ta\n\t\tb\n\t</div>\n</body>"));
	CHECK(s.snippets->is_active());
	CHECK_EQ(s.snippets->get_active_text(), String("box"));
	s.snippets->cancel();
	// A template with no $SELECTION$ is not one that surrounds, and an unknown name is nothing.
	Session t("res://p.html", "<body>\n\tx\n</body>");
	t.edit->select(1, 1, 1, 2);
	CHECK_FALSE(t.snippets->surround_with_template("button"));
	CHECK_FALSE(t.snippets->surround_with_template("nope"));
	CHECK_EQ(t.text(), String("<body>\n\tx\n</body>"));
	// A style sheet: rules inside a media query.
	Session u("res://t.css", ".a { color: red }\n");
	u.edit->select(0, 0, 0, 17);
	CHECK(u.snippets->surround_with_template("wrapmedia"));
	CHECK(u.text().begins_with("@media (min-width: 600px) {\n\t.a { color: red }\n}"));
	// One undo step.
	u.snippets->cancel();
	u.edit->undo();
	CHECK_EQ(u.text(), String(".a { color: red }\n"));
	// The prompt previews what it would make and refuses what is not a surrounding template.
	Session v("res://p.html", "<body>\n\tHello\n</body>");
	v.edit->select(1, 1, 1, 6);
	v.snippets->open_surround_prompt();
	REQUIRE(v.snippets->get_wrap_edit());
	v.snippets->get_wrap_edit()->emit_signal(SceneStringName(text_changed), "wrapdiv");
	CHECK(v.snippets->get_wrap_preview()->get_text().contains("Hello"));
	v.snippets->get_wrap_edit()->emit_signal(SceneStringName(text_changed), "button");
	CHECK(v.snippets->get_wrap_preview()->get_text().contains("$SELECTION$"));
	v.snippets->get_wrap_edit()->emit_signal("text_submitted", "wrapdiv");
	CHECK(v.text().contains("<div class=\"box\">"));
}

} // namespace TestHtmlUIEmmet

#endif // TOOLS_ENABLED
