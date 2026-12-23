/**************************************************************************/
/*  test_html_ui_editor.h                                                 */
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

#include "../editor/css_source_patcher.h"
#include "../editor/html_source_patcher.h"
#include "../editor/html_ui_editor_plugin.h"

#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/math/random_pcg.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_user_dir.h"

namespace TestHtmlUIEditor {

using namespace HtmlUI;

// ---- Helpers ----

static Vector<String> _lines(const String &p_text) {
	return p_text.split("\n", true);
}

// How many lines differ between two texts, as the size of the changed middle once the common leading and trailing
// lines are removed: r_old and r_new.
static void _diff_lines(const String &p_a, const String &p_b, int &r_old, int &r_new) {
	Vector<String> a = _lines(p_a), b = _lines(p_b);
	int pre = 0;
	while (pre < a.size() && pre < b.size() && a[pre] == b[pre]) {
		pre++;
	}
	int suf = 0;
	while (suf < a.size() - pre && suf < b.size() - pre && a[a.size() - 1 - suf] == b[b.size() - 1 - suf]) {
		suf++;
	}
	r_old = a.size() - pre - suf;
	r_new = b.size() - pre - suf;
}

static String _crlf(const String &p_text) {
	return p_text.replace("\n", "\r\n");
}

static String _patch_html(const String &p_source, const Vector<SourceEdit> &p_edits) {
	return HtmlSourcePatcher::apply_edits(p_source, p_edits);
}

// The first element with this tag in tree order.
static int _el(const HtmlSourceTree &p_tree, const String &p_tag, int p_nth = 0) {
	Vector<int> els;
	p_tree.get_elements(els);
	int n = 0;
	for (int i = 0; i < els.size(); i++) {
		if (p_tree.get(els[i]).tag == p_tag && n++ == p_nth) {
			return els[i];
		}
	}
	return -1;
}

// ---- Corpus ----

static const char *HTML_CORPUS[] = {
	"<div id=\"a\" class=\"box\">Hello</div>\n",
	"<!DOCTYPE html>\n<html>\n<head>\n\t<title>Menu</title>\n\t<link rel=\"stylesheet\" href=\"menu.css\">\n</head>\n<body>\n\t<h1 class=\"title\">Main menu</h1>\n\t<button id=\"play\" on:click=\"_on_play_click\">Play</button>\n</body>\n</html>\n",
	"<ul class='list'>\n  <li>One</li>\n  <li class='sel'>Two</li>\n  <li>Three</li>\n</ul>\n",
	"<div\n\tid=\"panel\"\n\tclass=\"a b c\"\n\tdata-x=\"1\"\n>\n\t<span>x</span>\n</div>\n",
	"<!-- header -->\n<div class=\"row\">\n\n\n   <p>odd   indentation</p>\n\t<p class=odd>unquoted</p>\n</div>\n<!-- footer -->\n",
	"<p>Some <b>bold</b> and <i class=\"it\">italic</i> text</p>\n",
	"<img src=\"a.png\" alt=\"A\"><br><input type=\"text\" name=\"n\" disabled>\n",
	"<div class=\"grid\">\n    <div class=\"cell\" style=\"color: red; width: 10px\">1</div>\n    <div class=\"cell\" style=\"color:blue\">2</div>\n</div>\n",
	"<section id=\"s\">\n  <h2>Title</h2>\n  <p>First</p>\n  <p>Second <a href=\"x\">link</a></p>\n</section>\n",
	"<godot-slot name=\"hud\"></godot-slot>\n<div class=\"hud\" id=\"h\"></div>\n",
	"<table>\n<tr><td>a</td><td>b</td></tr>\n<tr><td>c</td><td>d</td></tr>\n</table>\n",
	"<button class=\"btn primary\" id=\"ok\" on:click=\"_ok\" title=\"Say &quot;ok&quot; &amp; go\">OK</button>\n",
	"<div id=\"outer\">\n\t<div id=\"inner\">\n\t\t<span id=\"leaf\">deep</span>\n\t</div>\n</div>\n",
	"<style>\n\t.a { color: red; }\n</style>\n<div class=\"a\">styled</div>\n",
	"<ul>\n\t<li>a\n\t<li>b\n\t<li>c\n</ul>\n",
	"<div class=\"x\"><span class=\"y\">inline</span><span class=\"z\">siblings</span></div>\n",
	"<h1 id=\"t\">T</h1><p id=\"p\">P</p>\n",
	"<form>\n  <label for=\"n\">Name</label>\n  <input id=\"n\" type=\"text\" value=\"it's\">\n  <input type=\"checkbox\" checked>\n</form>\n",
	"<div data-json='{\"a\": 1}' class=\"j\">\n\t<!-- inner comment -->\n\t<span>after</span>\n</div>\n",
	"<main>\n\n\t<article class=\"post\" id=\"p1\">\n\n\t\t<h2>Post</h2>\n\n\t</article>\n\n</main>\n",
	"<div class=\"a\">\n\tText line one\n\tText line two\n</div>\n",
	"<nav><a href=\"#1\">1</a> <a href=\"#2\">2</a> <a href=\"#3\" class=\"cur\">3</a></nav>",
	"<div id=\"w\">\n    <div class=\"c1\"></div>\n    <div class=\"c2\"></div>\n</div>\n",
	"<p class=\"msg\"   id=\"m\"  >spaced   tag</p>\n",
	"<div\n    class=\"multi\"\n    id=\"m\">\n    <p>x</p>\n</div>\n",
};
static const int HTML_CORPUS_SIZE = sizeof(HTML_CORPUS) / sizeof(HTML_CORPUS[0]);

static const char *CSS_CORPUS[] = {
	"body { margin: 0; padding: 0 }\n",
	"/* theme */\n.btn {\n\tcolor: #fff;\n\tbackground: #333;\n\tpadding: 4px 8px;\n}\n\n.btn:hover {\n\tbackground: #555;\n}\n",
	".a{color:red;width:10px}\n.b{color:blue}\n",
	"h1 , h2 {\n    font-size: 2em;   /* big */\n    margin : 0 0 8px;\n}\n",
	"@media (min-width: 600px) {\n\t.panel {\n\t\twidth: 50%;\n\t\tdisplay: flex;\n\t}\n}\n",
	".x {\n  color: red !important;\n  margin: 1px;\n}\n.y { margin: 2px !IMPORTANT; }\n",
	":root {\n\t--accent: #09f;\n\t--gap: 8px;\n}\n.z { color: var(--accent); gap: var(--gap); }\n",
	".empty {}\n.empty2 {\n}\n.empty3 { }\n",
	"a[href^=\"http\"]::after {\n\tcontent: \"; not a ; separator\";\n\tcolor: green;\n}\n",
	".one { color: red; }\n.two { color: blue; }\n.three { color: green; }\n",
	"\n\n   .odd   {\n\t color : red ;\n   background:url(\"a;b.png\");\n  }\n\n",
	".c { /* first */ color: red; /* second */ width: 1px; /* third */ }\n",
	".d {\n\tcolor: red; /* keep me */\n\twidth: 5px;\n}\n",
	"@font-face {\n\tfont-family: \"X\";\n\tsrc: url(x.ttf);\n}\n.e { font-family: X }\n",
	".parent {\n\tcolor: red;\n\t& .child {\n\t\tcolor: blue;\n\t}\n\twidth: 1px;\n}\n",
	"@import url(\"a.css\");\n.f { top: 0 }\n",
	"#id.cls > p + span ~ i { margin: 0 auto }\n",
	".g {\n\tgrid-template-columns: repeat(2, 1fr);\n\ttransition: color .2s ease, background .2s ease;\n}\n",
	"@keyframes spin {\n\tfrom { transform: rotate(0deg); }\n\tto { transform: rotate(360deg); }\n}\n.h { animation: spin 1s infinite; }\n",
	".i{\n\tcolor:red;\n\tfont:12px/1.5 \"A B\", serif;\n}",
	".j { color: red;\n      width: 3px;\n      height: 4px; }\n",
	".k\n{\n\tcolor: red;\n\twidth: 3px\n}\n",
	"/* only a comment */\n",
	".l { color: red; }",
};
static const int CSS_CORPUS_SIZE = sizeof(CSS_CORPUS) / sizeof(CSS_CORPUS[0]);

// ---- Scanner ----

TEST_CASE("[HtmlUI][EditorTools] The source scanner records spans of elements and attributes") {
	String src = "<div id=\"a\" class='b c' hidden>Hi <b>x</b><br></div>";
	HtmlSourceTree tree = HtmlSourceTree::scan(src);
	int div = _el(tree, "div");
	REQUIRE(div >= 0);
	const HtmlSourceNode &d = tree.get(div);
	CHECK_EQ(src.substr(d.span.begin, d.span.end - d.span.begin), src);
	CHECK_EQ(src.substr(d.start_tag_span.begin, d.start_tag_span.end - d.start_tag_span.begin), String("<div id=\"a\" class='b c' hidden>"));
	REQUIRE_EQ(d.attributes.size(), 3);
	CHECK_EQ(src.substr(d.attributes[0].span.begin, d.attributes[0].span.end - d.attributes[0].span.begin), String("id=\"a\""));
	CHECK_EQ(src.substr(d.attributes[1].value_span.begin, d.attributes[1].value_span.end - d.attributes[1].value_span.begin), String("b c"));
	CHECK_EQ(d.attributes[1].value, String("b c"));
	CHECK_EQ(src.substr(d.attributes[2].span.begin, d.attributes[2].span.end - d.attributes[2].span.begin), String("hidden"));
	CHECK_FALSE(d.attributes[2].value_span.is_valid());
	const HtmlSourceNode &br = tree.get(_el(tree, "br"));
	CHECK_EQ(br.span.end, br.start_tag_span.end);
}

TEST_CASE("[HtmlUI][EditorTools] The source scanner handles optional end tags, raw text and comments") {
	String src = "<ul>\n<li>a\n<li>b\n</ul><script>if (a < b) { x(\"</p>\"); }</script><!-- c -->";
	HtmlSourceTree tree = HtmlSourceTree::scan(src);
	int li0 = _el(tree, "li", 0);
	int li1 = _el(tree, "li", 1);
	REQUIRE(li0 >= 0);
	REQUIRE(li1 >= 0);
	CHECK_EQ(src.substr(tree.get(li0).span.begin, tree.get(li0).span.end - tree.get(li0).span.begin), String("<li>a"));
	CHECK_EQ(src.substr(tree.get(li1).span.begin, tree.get(li1).span.end - tree.get(li1).span.begin), String("<li>b"));
	int ul = _el(tree, "ul");
	CHECK(src.substr(tree.get(ul).span.begin, tree.get(ul).span.end - tree.get(ul).span.begin).ends_with("</ul>"));
	int script = _el(tree, "script");
	REQUIRE(script >= 0);
	CHECK_EQ(tree.get(script).children.size(), 1);
}

// ---- HTML patcher: attributes ----

TEST_CASE("[HtmlUI][EditorTools] Setting an attribute keeps the quote style and touches only the value") {
	String src = "<div id=\"a\" class='b' title=c data-d>x</div>";
	HtmlSourceTree tree = HtmlSourceTree::scan(src);
	int div = _el(tree, "div");
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "id", "z")), String("<div id=\"z\" class='b' title=c data-d>x</div>"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "class", "q r")), String("<div id=\"a\" class='q r' title=c data-d>x</div>"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "title", "t2")), String("<div id=\"a\" class='b' title=t2 data-d>x</div>"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "title", "two words")), String("<div id=\"a\" class='b' title='two words' data-d>x</div>"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "data-d", "1")), String("<div id=\"a\" class='b' title=c data-d='1'>x</div>"));
	// Quotes in the value: switch to the other quote, escape when both occur.
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "id", "it's")), String("<div id=\"it's\" class='b' title=c data-d>x</div>"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "class", "say \"hi\" & 'bye'")), String("<div id=\"a\" class='say \"hi\" &amp; &#39;bye&#39;' title=c data-d>x</div>"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "class", "say \"hi\"")), String("<div id=\"a\" class='say \"hi\"' title=c data-d>x</div>"));
}

TEST_CASE("[HtmlUI][EditorTools] Setting an attribute to its current value is a no-op") {
	for (int i = 0; i < HTML_CORPUS_SIZE; i++) {
		String src = HTML_CORPUS[i];
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		Vector<int> els;
		tree.get_elements(els);
		for (int e = 0; e < els.size(); e++) {
			const HtmlSourceNode &n = tree.get(els[e]);
			for (int a = 0; a < n.attributes.size(); a++) {
				if (!n.attributes[a].value_span.is_valid()) {
					continue;
				}
				Vector<SourceEdit> edits = HtmlSourcePatcher::set_attribute(src, tree, els[e], n.attributes[a].name, n.attributes[a].value);
				CHECK_MESSAGE(edits.is_empty(), "snippet ", i);
				CHECK_EQ(_patch_html(src, edits), src);
			}
		}
	}
}

TEST_CASE("[HtmlUI][EditorTools] Adding an attribute appends it after the last one") {
	{
		String src = "<img src=\"a.png\" alt='A'>";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, _el(tree, "img"), "width", "32")), String("<img src=\"a.png\" alt='A' width='32'>"));
	}
	{
		String src = "<br/><p>x</p>";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, _el(tree, "br"), "id", "b")), String("<br id=\"b\"/><p>x</p>"));
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, _el(tree, "p"), "class", "m")), String("<br/><p class=\"m\">x</p>"));
	}
	{
		String src = "<img src=\"a\"/>";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, _el(tree, "img"), "alt", "x")), String("<img src=\"a\" alt=\"x\"/>"));
	}
	{
		// One attribute per line stays one per line.
		String src = "<div\n\tid=\"a\"\n\tclass=\"b\"\n>x</div>\n";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, _el(tree, "div"), "title", "t")), String("<div\n\tid=\"a\"\n\tclass=\"b\"\n\ttitle=\"t\"\n>x</div>\n"));
	}
	{
		// A bare attribute given a value.
		String src = "<input disabled>";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, _el(tree, "input"), "disabled", "disabled")), String("<input disabled=\"disabled\">"));
		CHECK(HtmlSourcePatcher::set_attribute(src, tree, _el(tree, "input"), "disabled", "").is_empty());
	}
}

TEST_CASE("[HtmlUI][EditorTools] Removing an attribute removes the space before it") {
	String src = "<div id=\"a\" class='b' hidden>x</div>";
	HtmlSourceTree tree = HtmlSourceTree::scan(src);
	int div = _el(tree, "div");
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::remove_attribute(src, tree, div, "id")), String("<div class='b' hidden>x</div>"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::remove_attribute(src, tree, div, "class")), String("<div id=\"a\" hidden>x</div>"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::remove_attribute(src, tree, div, "hidden")), String("<div id=\"a\" class='b'>x</div>"));
	CHECK(HtmlSourcePatcher::remove_attribute(src, tree, div, "nope").is_empty());

	String ml = "<div\n\tid=\"a\"\n\tclass=\"b\"\n>x</div>\n";
	HtmlSourceTree mt = HtmlSourceTree::scan(ml);
	CHECK_EQ(_patch_html(ml, HtmlSourcePatcher::remove_attribute(ml, mt, _el(mt, "div"), "id")), String("<div\n\tclass=\"b\"\n>x</div>\n"));
	CHECK_EQ(_patch_html(ml, HtmlSourcePatcher::remove_attribute(ml, mt, _el(mt, "div"), "class")), String("<div\n\tid=\"a\"\n>x</div>\n"));
}

// ---- HTML patcher: text, insert, remove, move ----

TEST_CASE("[HtmlUI][EditorTools] Setting element text escapes it and keeps the whitespace around") {
	String src = "<div>\n\t<p>Hello</p>\n\t<p>\n\t\told\n\t</p>\n\t<p></p>\n</div>\n";
	HtmlSourceTree tree = HtmlSourceTree::scan(src);
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_element_text(src, tree, _el(tree, "p", 0), "a < b & c")), String("<div>\n\t<p>a &lt; b &amp; c</p>\n\t<p>\n\t\told\n\t</p>\n\t<p></p>\n</div>\n"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_element_text(src, tree, _el(tree, "p", 1), "new")), String("<div>\n\t<p>Hello</p>\n\t<p>\n\t\tnew\n\t</p>\n\t<p></p>\n</div>\n"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::set_element_text(src, tree, _el(tree, "p", 2), "filled")), String("<div>\n\t<p>Hello</p>\n\t<p>\n\t\told\n\t</p>\n\t<p>filled</p>\n</div>\n"));
	CHECK(HtmlSourcePatcher::set_element_text(src, tree, _el(tree, "p", 0), "Hello").is_empty());
	String voidsrc = "<br>";
	HtmlSourceTree vt = HtmlSourceTree::scan(voidsrc);
	String err;
	CHECK(HtmlSourcePatcher::set_element_text(voidsrc, vt, _el(vt, "br"), "x", &err).is_empty());
	CHECK_FALSE(err.is_empty());
}

TEST_CASE("[HtmlUI][EditorTools] Inserting an element follows the siblings' layout") {
	String src = "<ul>\n  <li>a</li>\n  <li>b</li>\n</ul>\n";
	HtmlSourceTree tree = HtmlSourceTree::scan(src);
	int ul = _el(tree, "ul");
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, ul, -1, "<li>c</li>")), String("<ul>\n  <li>a</li>\n  <li>b</li>\n  <li>c</li>\n</ul>\n"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, ul, _el(tree, "li", 1), "<li>x</li>")), String("<ul>\n  <li>a</li>\n  <li>x</li>\n  <li>b</li>\n</ul>\n"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, ul, _el(tree, "li", 0), "<li>x</li>")), String("<ul>\n  <li>x</li>\n  <li>a</li>\n  <li>b</li>\n</ul>\n"));
	// CRLF files get CRLF.
	String crlf = _crlf(src);
	HtmlSourceTree ct = HtmlSourceTree::scan(crlf);
	CHECK_EQ(_patch_html(crlf, HtmlSourcePatcher::insert_element(crlf, ct, _el(ct, "ul"), -1, "<li>c</li>")), _crlf("<ul>\n  <li>a</li>\n  <li>b</li>\n  <li>c</li>\n</ul>\n"));
}

TEST_CASE("[HtmlUI][EditorTools] Inserting inline, into empty parents and at the document level") {
	{
		String src = "<p>Some <b>bold</b> text</p>";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, _el(tree, "p"), _el(tree, "b"), "<i>it</i>")), String("<p>Some <i>it</i><b>bold</b> text</p>"));
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, _el(tree, "p"), -1, "<i>it</i>")), String("<p>Some <b>bold</b> text<i>it</i></p>"));
	}
	{
		String src = "<div>\n\t<section></section>\n</div>\n";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, _el(tree, "section"), -1, "<p>x</p>")), String("<div>\n\t<section>\n\t\t<p>x</p>\n\t</section>\n</div>\n"));
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, _el(tree, "div"), -1, "<p>y</p>")), String("<div>\n\t<section></section>\n\t<p>y</p>\n</div>\n"));
	}
	{
		String src = "<p></p>";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, _el(tree, "p"), -1, "<b>x</b>")), String("<p><b>x</b></p>"));
	}
	{
		String src = "<div>\n</div>\n";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, _el(tree, "div"), -1, "<p>x</p>")), String("<div>\n\t<p>x</p>\n</div>\n"));
	}
	{
		String src = "<div>a</div>";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, 0, -1, "<p>b</p>")), String("<div>a</div>\n<p>b</p>"));
		CHECK_EQ(_patch_html("", HtmlSourcePatcher::insert_element("", HtmlSourceTree::scan(""), 0, -1, "<p>b</p>")), String("<p>b</p>\n"));
	}
	{
		// A multi-line element is indented as a whole.
		String src = "<div>\n\t<p>a</p>\n</div>\n";
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		CHECK_EQ(_patch_html(src, HtmlSourcePatcher::insert_element(src, tree, _el(tree, "div"), -1, "<ul>\n\t<li>x</li>\n</ul>")), String("<div>\n\t<p>a</p>\n\t<ul>\n\t\t<li>x</li>\n\t</ul>\n</div>\n"));
	}
}

TEST_CASE("[HtmlUI][EditorTools] Removing an element removes its line when it was alone on it") {
	String src = "<ul>\n  <li>a</li>\n  <li>b</li>\n</ul>\n";
	HtmlSourceTree tree = HtmlSourceTree::scan(src);
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::remove_element(src, tree, _el(tree, "li", 0))), String("<ul>\n  <li>b</li>\n</ul>\n"));
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::remove_element(src, tree, _el(tree, "li", 1))), String("<ul>\n  <li>a</li>\n</ul>\n"));
	String inl = "<p>a <b>b</b> c</p>";
	HtmlSourceTree it = HtmlSourceTree::scan(inl);
	CHECK_EQ(_patch_html(inl, HtmlSourcePatcher::remove_element(inl, it, _el(it, "b"))), String("<p>a  c</p>"));
	String multi = "<div>\n\t<section>\n\t\t<p>x</p>\n\t</section>\n\t<p>y</p>\n</div>\n";
	HtmlSourceTree mt = HtmlSourceTree::scan(multi);
	CHECK_EQ(_patch_html(multi, HtmlSourcePatcher::remove_element(multi, mt, _el(mt, "section"))), String("<div>\n\t<p>y</p>\n</div>\n"));
}

TEST_CASE("[HtmlUI][EditorTools] Moving an element re-indents it and a move to the same place is a no-op") {
	String src = "<div>\n\t<section>\n\t\t<p>x</p>\n\t</section>\n\t<aside>\n\t\t<b>y</b>\n\t</aside>\n</div>\n";
	HtmlSourceTree tree = HtmlSourceTree::scan(src);
	int section = _el(tree, "section");
	int aside = _el(tree, "aside");
	// Into the aside.
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::move_element(src, tree, section, aside, -1)), String("<div>\n\t<aside>\n\t\t<b>y</b>\n\t\t<section>\n\t\t\t<p>x</p>\n\t\t</section>\n\t</aside>\n</div>\n"));
	// The aside before the section.
	CHECK_EQ(_patch_html(src, HtmlSourcePatcher::move_element(src, tree, aside, _el(tree, "div"), section)), String("<div>\n\t<aside>\n\t\t<b>y</b>\n\t</aside>\n\t<section>\n\t\t<p>x</p>\n\t</section>\n</div>\n"));
	CHECK(HtmlSourcePatcher::move_element(src, tree, section, _el(tree, "div"), aside).is_empty());
	CHECK(HtmlSourcePatcher::move_element(src, tree, aside, _el(tree, "div"), -1).is_empty());
	String err;
	CHECK(HtmlSourcePatcher::move_element(src, tree, section, _el(tree, "p"), -1, &err).is_empty());
	CHECK_FALSE(err.is_empty());
}

TEST_CASE("[HtmlUI][EditorTools] HTML edits keep CRLF line endings, comments and blank lines") {
	String src = _crlf("<!-- top -->\n<div\n\tid=\"a\"\n\tclass=\"b\">\n\n\t<p>one</p>\n\n\t<!-- mid -->\n\t<p>two</p>\n</div>\n");
	HtmlSourceTree tree = HtmlSourceTree::scan(src);
	int div = _el(tree, "div");
	String r = _patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "class", "c"));
	CHECK_EQ(r, src.replace("class=\"b\"", "class=\"c\""));
	r = _patch_html(src, HtmlSourcePatcher::set_attribute(src, tree, div, "title", "t"));
	CHECK_EQ(r, src.replace("\tclass=\"b\"", "\tclass=\"b\"\r\n\ttitle=\"t\""));
	r = _patch_html(src, HtmlSourcePatcher::remove_element(src, tree, _el(tree, "p", 1)));
	CHECK_EQ(r, src.replace("\t<p>two</p>\r\n", ""));
	CHECK_EQ(r.find("\r\n\r\n"), src.find("\r\n\r\n"));
}

// ---- CSS patcher ----

static String _patch_css(const String &p_source, const Vector<SourceEdit> &p_edits) {
	return CssSourcePatcher::apply_edits(p_source, p_edits);
}

static int _rule(const CssStyleSheetData &p_sheet, const String &p_source, const String &p_selector) {
	for (int i = 0; i < p_sheet.rules.size(); i++) {
		if (CssSourceScanner::get_prelude_text(p_source, p_sheet.rules[i]) == p_selector) {
			return i;
		}
	}
	return -1;
}

TEST_CASE("[HtmlUI][EditorTools] The CSS scanner records rule and declaration spans") {
	String src = "/* c */\n.a, .b { color: red; width : 1px !important }\n@media (min-width: 5px) { .c { x: \"a;b\" } }\n";
	CssStyleSheetData sheet;
	CssSourceScanner::scan(src, sheet);
	REQUIRE_EQ(sheet.top_level.size(), 2);
	const CssRule &a = sheet.rules[sheet.top_level[0]];
	CHECK_EQ(CssSourceScanner::get_prelude_text(src, a), String(".a, .b"));
	REQUIRE_EQ(a.declarations.size(), 2);
	CHECK_EQ(src.substr(a.declarations[0].span.begin, a.declarations[0].span.end - a.declarations[0].span.begin), String("color: red;"));
	CHECK_EQ(src.substr(a.declarations[1].span.begin, a.declarations[1].span.end - a.declarations[1].span.begin), String("width : 1px !important"));
	CHECK(a.declarations[1].important);
	CHECK_EQ(src.substr(a.declarations[1].value_span.begin, a.declarations[1].value_span.end - a.declarations[1].value_span.begin), String("1px"));
	const CssRule &media = sheet.rules[sheet.top_level[1]];
	CHECK_EQ(media.type, CSS_RULE_MEDIA);
	REQUIRE_EQ(media.at().child_rules.size(), 1);
	const CssRule &c = sheet.rules[media.at().child_rules[0]];
	REQUIRE_EQ(c.declarations.size(), 1);
	CHECK_EQ(src.substr(c.declarations[0].span.begin, c.declarations[0].span.end - c.declarations[0].span.begin), String("x: \"a;b\""));
}

TEST_CASE("[HtmlUI][EditorTools] Setting a CSS declaration changes only its value") {
	String src = ".btn {\n\tcolor: #fff;\n\tpadding : 4px 8px !important;\n\tmargin:0\n}\n";
	CssStyleSheetData sheet;
	CssSourceScanner::scan(src, sheet);
	int r = _rule(sheet, src, ".btn");
	CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, r, "color", "red")), String(".btn {\n\tcolor: red;\n\tpadding : 4px 8px !important;\n\tmargin:0\n}\n"));
	CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, r, "padding", "1px")), String(".btn {\n\tcolor: #fff;\n\tpadding : 1px !important;\n\tmargin:0\n}\n"));
	CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, r, "padding", "1px", 0)), String(".btn {\n\tcolor: #fff;\n\tpadding : 1px;\n\tmargin:0\n}\n"));
	CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, r, "color", "#fff", 1)), String(".btn {\n\tcolor: #fff !important;\n\tpadding : 4px 8px !important;\n\tmargin:0\n}\n"));
	CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, r, "margin", "1px 2px")), String(".btn {\n\tcolor: #fff;\n\tpadding : 4px 8px !important;\n\tmargin:1px 2px\n}\n"));
	CHECK(CssSourcePatcher::set_declaration(src, sheet, r, "color", "#fff").is_empty());
	CHECK(CssSourcePatcher::set_declaration(src, sheet, r, "COLOR", "#fff").is_empty());
}

TEST_CASE("[HtmlUI][EditorTools] Adding a CSS declaration matches the rule's layout") {
	{
		String src = ".a {\n\tcolor: red;\n\twidth: 1px;\n}\n";
		CssStyleSheetData sheet;
		CssSourceScanner::scan(src, sheet);
		CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 0, "height", "2px")), String(".a {\n\tcolor: red;\n\twidth: 1px;\n\theight: 2px;\n}\n"));
	}
	{
		// No trailing ';': the old last gets one, the new one has none.
		String src = ".a {\n    color:red;\n    width:1px\n}\n";
		CssStyleSheetData sheet;
		CssSourceScanner::scan(src, sheet);
		CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 0, "height", "2px")), String(".a {\n    color:red;\n    width:1px;\n    height:2px\n}\n"));
	}
	{
		String src = ".a { color: red; }\n.b{color:blue}\n";
		CssStyleSheetData sheet;
		CssSourceScanner::scan(src, sheet);
		CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 0, "width", "1px")), String(".a { color: red; width: 1px; }\n.b{color:blue}\n"));
		CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 1, "width", "1px")), String(".a { color: red; }\n.b{color:blue; width:1px}\n"));
	}
	{
		String src = ".a {}\n.b {\n}\n.c { }\n";
		CssStyleSheetData sheet;
		CssSourceScanner::scan(src, sheet);
		CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 0, "color", "red")), String(".a { color: red; }\n.b {\n}\n.c { }\n"));
		CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 1, "color", "red")), String(".a {}\n.b {\n\tcolor: red;\n}\n.c { }\n"));
		CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 2, "color", "red")), String(".a {}\n.b {\n}\n.c { color: red; }\n"));
	}
	{
		// A trailing comment on the last line stays with that line.
		String src = ".a {\n\tcolor: red; /* keep */\n}\n";
		CssStyleSheetData sheet;
		CssSourceScanner::scan(src, sheet);
		CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 0, "width", "1px")), String(".a {\n\tcolor: red; /* keep */\n\twidth: 1px;\n}\n"));
	}
	{
		// Indented in a media block.
		String src = "@media print {\n\t.a {\n\t\tcolor: red;\n\t}\n}\n";
		CssStyleSheetData sheet;
		CssSourceScanner::scan(src, sheet);
		CHECK_EQ(_patch_css(src, CssSourcePatcher::set_declaration(src, sheet, _rule(sheet, src, ".a"), "width", "1px")), String("@media print {\n\t.a {\n\t\tcolor: red;\n\t\twidth: 1px;\n\t}\n}\n"));
	}
}

TEST_CASE("[HtmlUI][EditorTools] Removing a CSS declaration, a rule, and renaming a selector") {
	String src = ".a {\n\tcolor: red;\n\twidth: 1px;\n}\n.b { color: blue; width: 2px }\n";
	CssStyleSheetData sheet;
	CssSourceScanner::scan(src, sheet);
	CHECK_EQ(_patch_css(src, CssSourcePatcher::remove_declaration(src, sheet, 0, 0)), String(".a {\n\twidth: 1px;\n}\n.b { color: blue; width: 2px }\n"));
	CHECK_EQ(_patch_css(src, CssSourcePatcher::remove_declaration(src, sheet, 1, 0)), String(".a {\n\tcolor: red;\n\twidth: 1px;\n}\n.b { width: 2px }\n"));
	CHECK_EQ(_patch_css(src, CssSourcePatcher::remove_declaration(src, sheet, 1, 1)), String(".a {\n\tcolor: red;\n\twidth: 1px;\n}\n.b { color: blue; }\n"));
	CHECK_EQ(_patch_css(src, CssSourcePatcher::remove_rule(src, sheet, 0)), String(".b { color: blue; width: 2px }\n"));
	CHECK_EQ(_patch_css(src, CssSourcePatcher::rename_selector(src, sheet, 1, ".c > p")), String(".a {\n\tcolor: red;\n\twidth: 1px;\n}\n.c > p { color: blue; width: 2px }\n"));
	CHECK(CssSourcePatcher::rename_selector(src, sheet, 1, ".b").is_empty());
}

TEST_CASE("[HtmlUI][EditorTools] Adding a CSS rule appends it after a blank line") {
	Vector<String> names, values;
	names.push_back("color");
	values.push_back("red");
	names.push_back("width");
	values.push_back("1px");
	CHECK_EQ(_patch_css("", CssSourcePatcher::add_rule("", ".n", names, values)), String(".n {\n\tcolor: red;\n\twidth: 1px;\n}\n"));
	CHECK_EQ(_patch_css(".a { x: y }\n", CssSourcePatcher::add_rule(".a { x: y }\n", ".n", names, values)), String(".a { x: y }\n\n.n {\n\tcolor: red;\n\twidth: 1px;\n}\n"));
	CHECK_EQ(_patch_css(".a { x: y }", CssSourcePatcher::add_rule(".a { x: y }", ".n", Vector<String>(), Vector<String>())), String(".a { x: y }\n\n.n {\n}\n"));
	String crlf = _crlf(".a {\n    x: y;\n}\n");
	CHECK_EQ(_patch_css(crlf, CssSourcePatcher::add_rule(crlf, ".n", names, values)), _crlf(".a {\n    x: y;\n}\n\n.n {\n    color: red;\n    width: 1px;\n}\n"));
}

TEST_CASE("[HtmlUI][EditorTools] Style attribute declaration lists") {
	CHECK_EQ(CssSourcePatcher::set_declaration_in_list("color: red; width: 1px", "color", "blue"), String("color: blue; width: 1px"));
	CHECK_EQ(CssSourcePatcher::set_declaration_in_list("color:red", "width", "1px"), String("color:red; width:1px"));
	CHECK_EQ(CssSourcePatcher::set_declaration_in_list("color: red;", "width", "1px"), String("color: red; width: 1px;"));
	CHECK_EQ(CssSourcePatcher::set_declaration_in_list("", "width", "1px"), String("width: 1px;"));
	CHECK_EQ(CssSourcePatcher::remove_declaration_from_list("color: red; width: 1px", "color"), String("width: 1px"));
	CHECK_EQ(CssSourcePatcher::remove_declaration_from_list("color: red; width: 1px", "width"), String("color: red;"));
}

TEST_CASE("[HtmlUI][EditorTools] CSS edits keep CRLF, comments and odd indentation") {
	String src = _crlf("/* head */\n\n   .odd {\n\t color : red ;  /* c */\n  background:blue;\n  }\n\n/* tail */\n");
	CssStyleSheetData sheet;
	CssSourceScanner::scan(src, sheet);
	String r = _patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 0, "color", "green"));
	CHECK_EQ(r, src.replace("red", "green"));
	r = _patch_css(src, CssSourcePatcher::set_declaration(src, sheet, 0, "width", "1px"));
	CHECK_EQ(r, src.replace("  background:blue;\r\n", "  background:blue;\r\n  width:1px;\r\n"));
	r = _patch_css(src, CssSourcePatcher::remove_declaration(src, sheet, 0, 1));
	CHECK_EQ(r, src.replace("  background:blue;\r\n", ""));
}

// ---- Round-trip properties ----

TEST_CASE("[HtmlUI][EditorTools] A no-op edit leaves every corpus text byte-identical") {
	for (int i = 0; i < HTML_CORPUS_SIZE; i++) {
		String src = HTML_CORPUS[i];
		CHECK_EQ(_patch_html(src, Vector<SourceEdit>()), src);
		String crlf = _crlf(src);
		HtmlSourceTree tree = HtmlSourceTree::scan(crlf);
		// A tree built from CRLF text describes the same nodes.
		CHECK_EQ(tree.nodes.size(), HtmlSourceTree::scan(src).nodes.size());
		CHECK_EQ(_patch_html(crlf, Vector<SourceEdit>()), crlf);
	}
	for (int i = 0; i < CSS_CORPUS_SIZE; i++) {
		String src = CSS_CORPUS[i];
		CssStyleSheetData sheet;
		CssSourceScanner::scan(src, sheet);
		for (int r = 0; r < sheet.rules.size(); r++) {
			for (int d = 0; d < sheet.rules[r].declarations.size(); d++) {
				const CssDeclaration &decl = sheet.rules[r].declarations[d];
				String value = src.substr(decl.value_span.begin, decl.value_span.end - decl.value_span.begin);
				Vector<SourceEdit> edits = CssSourcePatcher::set_declaration_at(src, sheet, r, d, value);
				CHECK_MESSAGE(edits.is_empty(), "css snippet ", i, " rule ", r, " declaration ", d);
				CHECK_EQ(_patch_css(src, edits), src);
			}
		}
	}
}

static const char *ATTR_VALUES[] = { "x", "", "two words", "a&b", "say \"hi\"", "it's", "<tag>", "line\nbreak", "--", "0", nullptr };

TEST_CASE("[HtmlUI][EditorTools] Random attribute edits change one line and invert exactly") {
	RandomPCG rng(1234);
	int checked = 0;
	for (int iter = 0; iter < 1500; iter++) {
		String src = HTML_CORPUS[rng.rand() % HTML_CORPUS_SIZE];
		if (rng.rand() % 3 == 0) {
			src = _crlf(src);
		}
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		Vector<int> els;
		tree.get_elements(els);
		if (els.is_empty()) {
			continue;
		}
		int node = els[rng.rand() % els.size()];
		const HtmlSourceNode &n = tree.get(node);
		int nvalues = 0;
		while (ATTR_VALUES[nvalues]) {
			nvalues++;
		}
		String value = ATTR_VALUES[rng.rand() % nvalues];
		int op = rng.rand() % 3;
		String name;
		Vector<SourceEdit> edits;
		String err;
		if (op == 0 && !n.attributes.is_empty()) {
			name = n.attributes[rng.rand() % n.attributes.size()].name;
			edits = HtmlSourcePatcher::set_attribute(src, tree, node, name, value, &err);
		} else if (op == 1) {
			name = "data-new";
			if (n.find_attribute(name)) {
				continue;
			}
			edits = HtmlSourcePatcher::set_attribute(src, tree, node, name, value, &err);
		} else if (!n.attributes.is_empty()) {
			op = 2;
			name = n.attributes[rng.rand() % n.attributes.size()].name;
			edits = HtmlSourcePatcher::remove_attribute(src, tree, node, name, &err);
		} else {
			continue;
		}
		CHECK_MESSAGE(err.is_empty(), err);
		String out = _patch_html(src, edits);
		// Edits stay inside the element's start tag.
		for (int e = 0; e < edits.size(); e++) {
			CHECK_GE(edits[e].begin, n.start_tag_span.begin);
			CHECK_LE(edits[e].end, n.start_tag_span.end);
		}
		int removed, added;
		_diff_lines(src, out, removed, added);
		if (value.find_char('\n') < 0) {
			// An attribute that shares its line with the tag's '>' moves it: removing joins two lines, a new attribute after it splits one.
			CHECK_MESSAGE(removed <= (op == 2 ? 2 : 1), "op ", op, " ", name, "=", value, " in [", src, "] gave [", out, "]");
			CHECK_MESSAGE(added <= (op == 1 ? 2 : 1), "op ", op, " ", name, "=", value, " in [", src, "] gave [", out, "]");
		}
		// The new text means what was asked.
		HtmlSourceTree after = HtmlSourceTree::scan(out);
		Vector<int> after_els;
		after.get_elements(after_els);
		REQUIRE_EQ(after_els.size(), els.size());
		const HtmlSourceNode::Attr *a = after.get(after_els[els.find(node)]).find_attribute(name);
		if (op == 2) {
			CHECK(a == nullptr);
		} else {
			REQUIRE_MESSAGE(a != nullptr, src, " -> ", out);
			String expected = value;
			if (a->value.is_empty() && value.is_empty()) {
				expected = String();
			}
			CHECK_MESSAGE(a->value == expected, "set ", name, "=", value, " in ", src, " gave ", out);
		}
		// The inverse restores the original exactly.
		CHECK_EQ(_patch_html(out, SourceText::invert_edits(src, edits)), src);
		checked++;
	}
	CHECK_GT(checked, 500);
}

TEST_CASE("[HtmlUI][EditorTools] Random element edits keep the rest of the text and invert exactly") {
	RandomPCG rng(99);
	int checked = 0;
	for (int iter = 0; iter < 1500; iter++) {
		String src = HTML_CORPUS[rng.rand() % HTML_CORPUS_SIZE];
		if (rng.rand() % 3 == 0) {
			src = _crlf(src);
		}
		HtmlSourceTree tree = HtmlSourceTree::scan(src);
		Vector<int> els;
		tree.get_elements(els);
		if (els.size() < 2) {
			continue;
		}
		int node = els[rng.rand() % els.size()];
		Vector<SourceEdit> edits;
		int op = rng.rand() % 3;
		if (op == 0) {
			edits = HtmlSourcePatcher::remove_element(src, tree, node);
		} else if (op == 1) {
			const HtmlSourceNode &nn = tree.get(node);
			if (HtmlSourceTree::is_void_tag(nn.tag) || !nn.start_tag_span.is_valid() || nn.tag == "script" || nn.tag == "style" || nn.tag == "title" || nn.tag == "textarea") {
				continue;
			}
			edits = HtmlSourcePatcher::insert_element(src, tree, node, -1, "<em class=\"new\">added</em>");
		} else {
			int to = els[rng.rand() % els.size()];
			edits = HtmlSourcePatcher::move_element(src, tree, node, to, -1);
		}
		if (edits.is_empty()) {
			continue;
		}
		String out = _patch_html(src, edits);
		// Bytes outside the edited ranges are untouched: the inverse restores them exactly.
		CHECK_EQ(_patch_html(out, SourceText::invert_edits(src, edits)), src);
		if (op == 0) {
			int removed, added;
			_diff_lines(src, out, removed, added);
			CHECK_LE(added, 1);
			// The element's text is what disappeared.
			String text = src.substr(tree.get(node).span.begin, tree.get(node).span.end - tree.get(node).span.begin);
			CHECK_EQ(out.length(), src.length() - (edits[0].end - edits[0].begin));
			CHECK(src.substr(edits[0].begin, edits[0].end - edits[0].begin).contains(text));
		} else if (op == 1) {
			CHECK_MESSAGE(out.contains("<em class=\"new\">added</em>"), "[", src, "] -> [", out, "]");
			HtmlSourceTree after = HtmlSourceTree::scan(out);
			CHECK_MESSAGE(after.find_element_by_tag("em") >= 0, "[", src, "] -> [", out, "]");
		}
		checked++;
	}
	CHECK_GT(checked, 500);
}

static const char *CSS_VALUES[] = { "red", "1px 2px", "calc(1px + 2px)", "url(\"a;b.png\")", "var(--x)", "#abc", "0", nullptr };

TEST_CASE("[HtmlUI][EditorTools] Random CSS edits change one line and invert exactly") {
	RandomPCG rng(4321);
	int checked = 0;
	for (int iter = 0; iter < 2000; iter++) {
		String src = CSS_CORPUS[rng.rand() % CSS_CORPUS_SIZE];
		if (rng.rand() % 3 == 0) {
			src = _crlf(src);
		}
		CssStyleSheetData sheet;
		CssSourceScanner::scan(src, sheet);
		Vector<int> rules;
		for (int r = 0; r < sheet.rules.size(); r++) {
			if (sheet.rules[r].type == CSS_RULE_STYLE || sheet.rules[r].type == CSS_RULE_FONT_FACE) {
				rules.push_back(r);
			}
		}
		if (rules.is_empty()) {
			continue;
		}
		int r = rules[rng.rand() % rules.size()];
		const CssRule &rule = sheet.rules[r];
		int nvalues = 0;
		while (CSS_VALUES[nvalues]) {
			nvalues++;
		}
		String value = CSS_VALUES[rng.rand() % nvalues];
		int op = rng.rand() % 3;
		Vector<SourceEdit> edits;
		String name;
		int old_lines = 1, new_lines = 1;
		if (op == 0 && !rule.declarations.is_empty()) {
			int d = rng.rand() % rule.declarations.size();
			name = String(rule.declarations[d].name);
			edits = CssSourcePatcher::set_declaration_at(src, sheet, r, d, value);
		} else if (op == 1) {
			name = "z-new";
			edits = CssSourcePatcher::add_declaration(src, sheet, r, name, value);
			new_lines = 2; // A last declaration without ';' needs one.
		} else if (!rule.declarations.is_empty()) {
			op = 2;
			int d = rng.rand() % rule.declarations.size();
			name = String(rule.declarations[d].name);
			edits = CssSourcePatcher::remove_declaration(src, sheet, r, d);
		} else {
			continue;
		}
		String out = CssSourcePatcher::apply_edits(src, edits);
		int removed, added;
		_diff_lines(src, out, removed, added);
		CHECK_MESSAGE(removed <= old_lines, "op ", op, " ", src, " => ", out);
		CHECK_MESSAGE(added <= new_lines, "op ", op, " ", src, " => ", out);
		if (op != 1) {
			CHECK_LE(removed, 1);
			CHECK_LE(added, 1);
		}
		// The sheet still scans, with the declaration as asked.
		CssStyleSheetData after;
		CssSourceScanner::scan(out, after);
		CHECK_EQ(after.rules.size(), sheet.rules.size());
		if (op != 2 && r < after.rules.size()) {
			bool found = false;
			for (int d = 0; d < after.rules[r].declarations.size(); d++) {
				const CssDeclaration &decl = after.rules[r].declarations[d];
				if (String(decl.name) == name && out.substr(decl.value_span.begin, decl.value_span.end - decl.value_span.begin) == value) {
					found = true;
				}
			}
			CHECK_MESSAGE(found, "set ", name, ": ", value, " in ", src, " gave ", out);
		}
		CHECK_EQ(CssSourcePatcher::apply_edits(out, SourceText::invert_edits(src, edits)), src);
		checked++;
	}
	CHECK_GT(checked, 800);
}

TEST_CASE("[HtmlUI][EditorTools] Overlapping edits are rejected") {
	Vector<SourceEdit> edits;
	edits.push_back(SourceEdit(0, 5, "a"));
	edits.push_back(SourceEdit(3, 6, "b"));
	ERR_PRINT_OFF;
	CHECK_EQ(SourceText::apply_edits("0123456789", edits), String("0123456789"));
	ERR_PRINT_ON;
}

// ---- The editor dock, without a preview (no HtmlView in this build or in the test) ----

TEST_CASE("[SceneTree][HtmlUI][EditorTools] The editor dock opens a document and follows a text change") {
	const String file = "user://html_ui_editor_test.html";
	TestHtmlUIUserDir::ensure();
	{
		Ref<FileAccess> f = FileAccess::open(file, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("<body>\n\t<div id=\"a\">\n\t\t<p>x</p>\n\t</div>\n</body>\n");
	}
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(file, true);
	editor->edit_document(doc);
	CHECK(editor->is_editing(doc.ptr()));
	// The path a patch writes to is the document's; a changed text lands in the file.
	editor->call("set_file_text", file, String("<body>\n\t<div id=\"b\">\n\t</div>\n</body>\n"));
	CHECK_EQ(FileAccess::get_file_as_string(file), String("<body>\n\t<div id=\"b\">\n\t</div>\n</body>\n"));
	editor->clear_document();
	CHECK_FALSE(editor->is_editing(doc.ptr()));
	memdelete(editor);
}

} // namespace TestHtmlUIEditor

#endif // TOOLS_ENABLED
