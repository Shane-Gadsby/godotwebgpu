/**************************************************************************/
/*  test_html_ui_component_extract.h                                      */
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

#include "tests/test_macros.h"

#include "modules/html_ui/editor/component_extract.h"
#include "modules/html_ui/editor/html_source_tree.h"

// "Extract a component from the selection" (task 649): the text of the new files and the patches of the page and its sheets.

namespace TestHtmlUIComponentExtract {

using namespace HtmlUI;

static const char *PAGE = "<!DOCTYPE html>\n"
						  "<html>\n"
						  "<head>\n"
						  "\t<link rel=\"stylesheet\" href=\"page.css\">\n"
						  "</head>\n"
						  "<body>\n"
						  "\t<header class=\"bar\" id=\"top\">\n"
						  "\t\t<h1 class=\"bar-title\">Options</h1>\n"
						  "\t\t<button class=\"btn\" on:click=\"go_back\">Back</button>\n"
						  "\t\t<button class=\"btn\" on:click=\"pick('a', 2)\" bind:class.on=\"picked\">{{ label }}</button>\n"
						  "\t</header>\n"
						  "\t<p class=\"btn\">Outside</p>\n"
						  "</body>\n"
						  "</html>\n";

static const char *SHEET = "body { margin: 0; }\n"
						   "\n"
						   ".bar { display: flex; gap: 8px; }\n"
						   "\n"
						   ".btn { color: red; }\n"
						   "\n"
						   ".bar .btn { padding: 2px; }\n"
						   "\n"
						   "#top, .bar-title { margin: 0; }\n"
						   "\n"
						   "h1 { font-size: 2em; }\n"
						   "\n"
						   ".bar-title:hover { color: blue; }\n"
						   "\n"
						   ".on { outline: 1px solid; }\n";

static ComponentExtractResult extract(const String &p_tag = "my-bar", bool p_shared = false) {
	const String page = PAGE;
	const HtmlSourceTree tree = HtmlSourceTree::scan(page);
	Vector<int> elements;
	tree.get_elements(elements);
	int header = -1;
	for (int e : elements) {
		if (tree.get(e).tag == "header") {
			header = e;
		}
	}
	REQUIRE(header >= 0);
	Vector<ComponentSheet> sheets;
	ComponentSheet s;
	s.file = "res://css/page.css";
	s.text = SHEET;
	s.shared = p_shared;
	sheets.push_back(s);
	return ComponentExtract::make(page, tree, header, p_tag, "res://components/", "res://screens/options.html", sheets);
}

TEST_CASE("[HtmlUI][EditorTools][Component] a component's name needs a hyphen and lower case, and is offered from the element") {
	CHECK(ComponentExtract::check_tag("my-bar").is_empty());
	CHECK(ComponentExtract::check_tag("a-1-b").is_empty());
	CHECK_FALSE(ComponentExtract::check_tag("").is_empty());
	CHECK_FALSE(ComponentExtract::check_tag("bar").is_empty());
	CHECK_FALSE(ComponentExtract::check_tag("My-bar").is_empty());
	CHECK_FALSE(ComponentExtract::check_tag("my bar").is_empty());
	CHECK_FALSE(ComponentExtract::check_tag("1-bar").is_empty());
	CHECK_FALSE(ComponentExtract::check_tag("bar-").is_empty());
	CHECK_FALSE(ComponentExtract::check_tag("font-face").is_empty());
	const HtmlSourceTree tree = HtmlSourceTree::scan(PAGE);
	Vector<int> elements;
	tree.get_elements(elements);
	String suggested;
	for (int e : elements) {
		if (tree.get(e).tag == "header") {
			suggested = ComponentExtract::suggest_tag(tree, e);
		}
	}
	CHECK(suggested == "my-bar");
	CHECK(ComponentExtract::check_tag(suggested).is_empty());
}

TEST_CASE("[HtmlUI][EditorTools][Component] the selection becomes the template, the rules only it uses move, and the page gets the tag") {
	const ComponentExtractResult r = extract();
	REQUIRE(r.error.is_empty());
	CHECK(r.html_file == "res://components/my-bar.html");
	CHECK(r.css_file == "res://components/my-bar.css");
	CHECK(r.script_file == "res://components/my-bar.gd");

	// The template: the sheet, then the markup as it was written.
	CHECK(r.html_text.begins_with("<link rel=\"stylesheet\" href=\"my-bar.css\">\n\n<header class=\"bar\" id=\"top\">\n"));
	CHECK(r.html_text.contains("<button class=\"btn\" on:click=\"go_back\">Back</button>"));
	CHECK(r.html_text.ends_with("</header>\n"));

	// The page: the element is replaced where it stood, nothing else changes.
	CHECK(r.page_text == String(PAGE).replace(String(PAGE).substr(String(PAGE).find("<header"), String(PAGE).find("</header>") + 9 - String(PAGE).find("<header")), "<my-bar></my-bar>"));
	CHECK(r.page_text.contains("\t<my-bar></my-bar>\n\t<p class=\"btn\">Outside</p>"));
	CHECK(r.page_text.substr(r.page_offset, 8) == "<my-bar>");

	// Moved: .bar, the id and class list, the hover rule, and .on (a class the selection's bind:class.on toggles). Kept: body, .btn (the page's
	// p uses it), `.bar .btn` (names .btn, which is used outside) and h1 (a tag: it would restyle every h1).
	CHECK(r.moved_rules == 4);
	CHECK(r.css_text == ".bar { display: flex; gap: 8px; }\n\n#top, .bar-title { margin: 0; }\n\n.bar-title:hover { color: blue; }\n\n.on { outline: 1px solid; }\n");
	REQUIRE(r.sheet_writes.size() == 1);
	CHECK(r.sheet_writes[0].file == "res://css/page.css");
	CHECK(r.sheet_writes[0].old_text == SHEET);
	CHECK(r.sheet_writes[0].new_text.contains("body { margin: 0; }"));
	CHECK(r.sheet_writes[0].new_text.contains(".btn { color: red; }"));
	CHECK(r.sheet_writes[0].new_text.contains(".bar .btn { padding: 2px; }"));
	CHECK(r.sheet_writes[0].new_text.contains("h1 { font-size: 2em; }"));
	CHECK_FALSE(r.sheet_writes[0].new_text.contains(".bar {"));
	CHECK_FALSE(r.sheet_writes[0].new_text.contains("#top"));
	CHECK_FALSE(r.sheet_writes[0].new_text.contains("hover"));
	CHECK_FALSE(r.sheet_writes[0].new_text.contains(".on"));
}

TEST_CASE("[HtmlUI][EditorTools][Component] rules of a sheet other pages link are copied, so those pages lose nothing") {
	const ComponentExtractResult moved = extract("my-bar", false);
	const ComponentExtractResult copied = extract("my-bar", true);
	REQUIRE(copied.error.is_empty());
	CHECK(copied.css_text == moved.css_text); // The component has the same rules either way.
	CHECK(copied.moved_rules == 4);
	CHECK(copied.copied_rules == 4);
	CHECK(copied.sheet_writes.is_empty()); // The shared sheet is not touched.
	CHECK(moved.copied_rules == 0);
	CHECK(copied.page_text == moved.page_text);
}

TEST_CASE("[HtmlUI][EditorTools][Component] the script stub has an empty method for each handler the markup calls, with its arguments") {
	const ComponentExtractResult r = extract();
	REQUIRE(r.error.is_empty());
	CHECK(r.script_text.begins_with("extends HtmlComponent\n"));
	CHECK(r.script_text.contains("func _ready(_host_element: HtmlElement) -> void:\n\tpass\n"));
	CHECK(r.script_text.contains("func go_back() -> void:\n\tpass\n"));
	CHECK(r.script_text.contains("func pick(_arg0, _arg1) -> void:\n\tpass\n"));
	CHECK(r.handlers.size() == 2);
	// The bindings read the page's model, which the component does not have: it says how many so the editor can tell the user.
	CHECK(r.bindings == 2);
}

TEST_CASE("[HtmlUI][EditorTools][Component] what cannot be a component is refused, with the reason") {
	CHECK_FALSE(extract("bar").error.is_empty());
	const String page = PAGE;
	const HtmlSourceTree tree = HtmlSourceTree::scan(page);
	const int body = tree.find_element_by_tag("body");
	REQUIRE(body >= 0);
	const ComponentExtractResult r = ComponentExtract::make(page, tree, body, "my-body", "res://components/", "res://p.html", Vector<ComponentSheet>());
	CHECK_FALSE(r.error.is_empty());
	CHECK(r.page_text.is_empty());
	const ComponentExtractResult none = ComponentExtract::make(page, tree, -1, "my-x", "res://components/", "res://p.html", Vector<ComponentSheet>());
	CHECK_FALSE(none.error.is_empty());
}

TEST_CASE("[HtmlUI][EditorTools][Component] with no sheet to take rules from the stylesheet is an empty one with a note") {
	const String page = PAGE;
	const HtmlSourceTree tree = HtmlSourceTree::scan(page);
	const ComponentExtractResult r = ComponentExtract::make(page, tree, tree.find_element_by_tag("header"), "my-bar", "res://components/", "res://p.html", Vector<ComponentSheet>());
	REQUIRE(r.error.is_empty());
	CHECK(r.moved_rules == 0);
	CHECK(r.sheet_writes.is_empty());
	CHECK(r.css_text.begins_with("/* The styles of <my-bar>."));
}

} // namespace TestHtmlUIComponentExtract

#endif // TOOLS_ENABLED
