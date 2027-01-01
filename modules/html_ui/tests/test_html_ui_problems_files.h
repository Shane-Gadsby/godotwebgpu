/**************************************************************************/
/*  test_html_ui_problems_files.h                                         */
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

#include "modules/html_ui/language/lang_document.h"
#include "modules/html_ui/language/lang_navigation.h"
#include "modules/html_ui/language/lang_problems.h"
#include "modules/html_ui/language/project_index.h"

// Problems and quick fixes that reach other files (task 316): a method created in the page's script, a rule created in a linked
// style sheet, a url() to a file that is not there, and class names a script builds at run time.

namespace TestHtmlUIProblemsFiles {

using namespace HtmlUI;

static const char *SCENE = "[gd_scene load_steps=3 format=3]\n\n"
						   "[ext_resource type=\"Script\" path=\"res://menu/menu.gd\" id=\"1_a\"]\n"
						   "[ext_resource type=\"HtmlDocument\" path=\"res://menu/menu.html\" id=\"2_b\"]\n\n"
						   "[node name=\"Menu\" type=\"HtmlView\"]\n"
						   "script = ExtResource(\"1_a\")\n"
						   "document = ExtResource(\"2_b\")\n";

static const char *PAGE = "<link rel=\"stylesheet\" href=\"menu.css\">\n"
						  "<button class=\"fancy\" on:click=\"_on_pick\">A</button>\n"
						  "<button on:click=\"_on_two(item, 3)\">B</button>\n"
						  "<img src=\"missing.png\"><img src=\"menu.css\"><a href=\"https://example.com/x.png\">c</a>\n";

static const char *SCRIPT = "extends HtmlView\nvar score = 1\nfunc _ready():\n\tadd_class(\"btn-\" + kind)\n";

static const char *SHEET = ".other { color: red; }\n.btn-primary { color: blue; }\n.btn-danger { color: red; }\n.solo { color: red; }\n@font-face { font-family: X; src: url(fonts/none.ttf); }\n";

static Ref<ProjectIndex> make_index() {
	Ref<ProjectIndex> index;
	index.instantiate();
	Vector<Ref<LangDocument>> docs;
	docs.push_back(LangDocument::analyse("res://menu/menu.tscn", SCENE));
	docs.push_back(LangDocument::analyse("res://menu/menu.gd", SCRIPT));
	docs.push_back(LangDocument::analyse("res://menu/menu.html", PAGE));
	docs.push_back(LangDocument::analyse("res://menu/menu.css", SHEET));
	index->update_documents(docs);
	return index;
}

static const LangDiagnostic *find_code(const Vector<LangDiagnostic> &p_problems, const String &p_code, int p_nth = 0) {
	for (const LangDiagnostic &d : p_problems) {
		if (d.code == p_code && p_nth-- == 0) {
			return &d;
		}
	}
	return nullptr;
}

TEST_CASE("[HtmlUI][Problems][Files] the page's script is where a missing method is created") {
	const Ref<ProjectIndex> index = make_index();
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();
	CHECK(s->get_own_script("res://menu/menu.html") == "res://menu/menu.gd");
	CHECK(s->get_own_script("res://other.html") == "");

	const Ref<LangDocument> page = s->get_document("res://menu/menu.html");
	const Vector<LangDiagnostic> problems = lang_find_problems(**page, s.ptr());
	const LangDiagnostic *pick = find_code(problems, "html.unknown-handler", 0);
	REQUIRE(pick != nullptr);
	String created;
	for (const LangQuickFix &f : lang_quick_fixes(**page, s.ptr(), *pick)) {
		if (f.title.begins_with("Create method")) {
			CHECK(f.title == "Create method '_on_pick' in menu.gd");
			REQUIRE(f.file_edits.size() == 1);
			CHECK(f.edits.is_empty());
			CHECK(f.file_edits[0].file == "res://menu/menu.gd");
			const String text = SCRIPT;
			created = text.substr(0, f.file_edits[0].edit.begin) + f.file_edits[0].edit.replacement + text.substr(f.file_edits[0].edit.end);
		}
	}
	CHECK(created.ends_with("\n\nfunc _on_pick(event: HtmlEvent):\n\tpass\n"));
	// With arguments written in the page the method takes as many.
	const LangDiagnostic *two = find_code(problems, "html.unknown-handler", 1);
	REQUIRE(two != nullptr);
	bool made = false;
	for (const LangQuickFix &f : lang_quick_fixes(**page, s.ptr(), *two)) {
		if (f.title.begins_with("Create method")) {
			made = true;
			CHECK(f.file_edits[0].edit.replacement.contains("func _on_two(arg1, arg2):"));
		}
	}
	CHECK(made);
	// A page no scene shows has no script to put it in: the other fixes remain.
	const Ref<LangDocument> lone = LangDocument::analyse("res://lone.html", "<button on:click=\"_nope\">x</button>");
	const Vector<LangDiagnostic> lone_problems = lang_find_problems(**lone, s.ptr());
	const LangDiagnostic *nope = find_code(lone_problems, "html.unknown-handler");
	REQUIRE(nope != nullptr);
	for (const LangQuickFix &f : lang_quick_fixes(**lone, s.ptr(), *nope)) {
		CHECK(!f.title.begins_with("Create method"));
	}
}

// Task 637: the problem for a method no script has says the nearest one a script does, so a typo in --html-check and in the editor is one look.
TEST_CASE("[HtmlUI][Problems][Files] an unknown handler names the nearest method of the project's scripts") {
	Ref<ProjectIndex> index;
	index.instantiate();
	Vector<Ref<LangDocument>> docs;
	docs.push_back(LangDocument::analyse("res://shop.gd", "extends HtmlView\nfunc buy_item(event):\n\tpass\nfunc leave():\n\tpass\n"));
	docs.push_back(LangDocument::analyse("res://shop.html", "<button on:click=\"buy_itme\">a</button><button on:click=\"leave\">b</button><button on:click=\"zzzzzz\">c</button>"));
	index->update_documents(docs);
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();
	const Ref<LangDocument> page = s->get_document("res://shop.html");
	const Vector<LangDiagnostic> problems = lang_find_problems(**page, s.ptr());
	const LangDiagnostic *typo = find_code(problems, "html.unknown-handler", 0);
	REQUIRE(typo != nullptr);
	CHECK(typo->message == "No script of the project has a method 'buy_itme'. Did you mean 'buy_item'?");
	const LangDiagnostic *unknown = find_code(problems, "html.unknown-handler", 1);
	REQUIRE(unknown != nullptr);
	CHECK(unknown->message == "No script of the project has a method 'zzzzzz'.");
}

TEST_CASE("[HtmlUI][Problems][Files] a class with no rule can get its rule in a style sheet the page links") {
	const Ref<ProjectIndex> index = make_index();
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();
	const Ref<LangDocument> page = s->get_document("res://menu/menu.html");
	const Vector<LangDiagnostic> problems = lang_find_problems(**page, s.ptr());
	const LangDiagnostic *fancy = find_code(problems, "html.unknown-class");
	REQUIRE(fancy != nullptr);
	bool found = false;
	for (const LangQuickFix &f : lang_quick_fixes(**page, s.ptr(), *fancy)) {
		if (f.title == "Create the rule '.fancy' in menu.css") {
			found = true;
			REQUIRE(f.file_edits.size() == 1);
			CHECK(f.file_edits[0].file == "res://menu/menu.css");
			const String text = SHEET;
			CHECK(f.file_edits[0].edit.begin == text.length());
			CHECK(f.file_edits[0].edit.replacement == "\n.fancy {\n\t\n}\n");
		}
	}
	CHECK(found);
}

TEST_CASE("[HtmlUI][Problems][Files] a url(), src or href to a file that is not there is a problem") {
	const Ref<ProjectIndex> index = make_index();
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();
	const Ref<LangDocument> page = s->get_document("res://menu/menu.html");
	const Vector<LangDiagnostic> page_problems = lang_find_problems(**page, s.ptr());
	const LangDiagnostic *img = find_code(page_problems, "html.missing-file");
	REQUIRE(img != nullptr);
	CHECK(page->get_text_in(img->range) == "missing.png");
	CHECK(img->message == "There is no file 'res://menu/missing.png'.");
	CHECK(find_code(page_problems, "html.missing-file", 1) == nullptr); // menu.css is there; an https link is not the project's
	const Ref<LangDocument> sheet = s->get_document("res://menu/menu.css");
	const Vector<LangDiagnostic> sheet_problems = lang_find_problems(**sheet, s.ptr());
	const LangDiagnostic *font = find_code(sheet_problems, "css.missing-file");
	REQUIRE(font != nullptr);
	CHECK(sheet->get_text_in(font->range) == "fonts/none.ttf");
	// The check can be turned off.
	LangProblemOptions off;
	off.missing_files = false;
	CHECK(find_code(lang_find_problems(**sheet, s.ptr(), off), "css.missing-file") == nullptr);
}

TEST_CASE("[HtmlUI][Problems][Files] a web address that would be loaded is a problem, once, at its place") {
	const Ref<LangDocument> page = LangDocument::analyse("res://p.html",
			"<link rel=\"stylesheet\" href=\"https://x.example/a.css\">\n<a href=\"https://x.example/\">go</a>\n"
			"<img src=\"https://x.example/a.png\" srcset=\"a.png 1x, //x.example/b.png 2x\">\n<img src=\"https://x.example/a.png\">\n"
			"<style>p { background-image: url(https://x.example/c.png), url(data:image/png;base64,AAAA) }</style>");
	Ref<ProjectIndex> index;
	index.instantiate();
	Vector<Ref<LangDocument>> docs;
	docs.push_back(page);
	index->update_documents(docs);
	const Vector<LangDiagnostic> problems = lang_find_problems(**page, index->get_snapshot().ptr());
	Vector<String> found;
	for (const LangDiagnostic &d : problems) {
		if (d.code.ends_with(".remote-file")) {
			found.push_back(page->get_text_in(d.range));
		}
	}
	found.sort();
	CHECK(String(" ").join(found) == "//x.example/b.png https://x.example/a.css https://x.example/a.png https://x.example/c.png");
}

TEST_CASE("[HtmlUI][Problems][Files] a class name a script builds at run time keeps its rules from being unused") {
	const Ref<ProjectIndex> index = make_index();
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();
	CHECK(s->is_named_by_script("btn-primary")); // "btn-" + kind
	CHECK(s->is_named_by_script("btn-danger"));
	CHECK(!s->is_named_by_script("btn")); // the prefix alone says nothing of a name without it
	CHECK(!s->is_named_by_script("solo"));
	const Ref<LangDocument> sheet = s->get_document("res://menu/menu.css");
	String unused;
	for (const LangDiagnostic &d : lang_find_problems(**sheet, s.ptr())) {
		if (d.code == "css.unused-rule") {
			unused += sheet->get_text_in(d.scope.is_valid() ? d.scope : d.range) + "|";
		}
	}
	CHECK(unused.contains(".solo"));
	CHECK(!unused.contains("btn-primary"));
	CHECK(!unused.contains("btn-danger"));
}

TEST_CASE("[HtmlUI][Problems][Files] a scene's values and a <script> element's strings name classes too") {
	Ref<ProjectIndex> index;
	index.instantiate();
	Vector<Ref<LangDocument>> docs;
	docs.push_back(LangDocument::analyse("res://a.tscn", "[gd_scene format=3]\n[node name=\"scenery\" type=\"HtmlView\"]\nmeta_class = \"tile\"\n"));
	docs.push_back(LangDocument::analyse("res://b.html", "<script>el.classList.add('glow')</script><p>x</p>"));
	index->update_documents(docs);
	const Ref<ProjectIndexSnapshot> s = index->get_snapshot();
	CHECK(s->is_named_by_script("tile"));
	CHECK(s->is_named_by_script("glow"));
	CHECK(!s->is_named_by_script("scenery")); // node names are not values
}

} // namespace TestHtmlUIProblemsFiles

#endif // TOOLS_ENABLED
