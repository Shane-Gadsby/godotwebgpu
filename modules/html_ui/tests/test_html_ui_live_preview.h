/**************************************************************************/
/*  test_html_ui_live_preview.h                                           */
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

#include "../editor/html_code_editor.h"
#include "../editor/html_preview_map.h"
#include "../editor/html_ui_editor_plugin.h"
#include "../language/lang_document.h"
#include "test_html_ui_timing.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/os/os.h"
#include "scene/gui/code_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

// The live preview and picking of the UI screen (task 279): the map from a text offset to an element or a style rule, the rule of
// the running page for an element, the layout rule that keeps the preview usable, and the screen following typed text without
// analysing it again, in both directions.

namespace TestHtmlUILivePreview {

using namespace HtmlUI;

static const char *PAGE =
		"<!DOCTYPE html>\n"
		"<html>\n"
		"<head>\n"
		"<style>\n"
		".card { color: red; }\n"
		".card:hover { color: blue; }\n"
		".card .title { font-weight: bold; }\n"
		"#last { margin: 2px; }\n"
		".list { & .item { color: green; } }\n"
		"</style>\n"
		"</head>\n"
		"<body>\n"
		"<div class=\"card\" id=\"first\"><p class=\"title\">One</p></div>\n"
		"<div class=\"card\" id=\"second\" style=\"padding: 3px\"><p class=\"title\">Two</p></div>\n"
		"<ul class=\"list\"><li class=\"item\">a</li></ul>\n"
		"<p id=\"last\">Last</p>\n"
		"</body>\n"
		"</html>\n";

static int offset_of(const String &p_text, const String &p_needle, int p_add = 0) {
	const int at = p_text.find(p_needle);
	REQUIRE_MESSAGE(at >= 0, p_needle);
	return at + p_add;
}

static int element_by_id(const HtmlSourceTree &p_tree, const String &p_id) {
	Vector<int> els;
	p_tree.get_elements(els);
	for (int n : els) {
		const HtmlSourceNode::Attr *id = p_tree.get(n).find_attribute("id");
		if (id && id->value == p_id) {
			return n;
		}
	}
	return -1;
}

static void write_text(const String &p_path, const String &p_text) {
	// The user data folder itself may not exist yet (a run of this test alone, in a fresh home): user:// paths cannot make it, the real
	// path can.
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir());
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

// ---- The map ----

TEST_CASE("[HtmlUI][EditorTools][LivePreview] an offset in a page is an element, and in a <style> element a rule") {
	const String page = PAGE;
	const Ref<LangDocument> doc = LangDocument::analyse("res://page.html", page);
	const HtmlSourceTree &tree = doc->get_tree();
	const int first = element_by_id(tree, "first");
	const int second = element_by_id(tree, "second");
	REQUIRE(first > 0);
	REQUIRE(second > 0);

	// The start tag, the attribute, the text of a child (its own element), the gap between children.
	PreviewPoint p = PreviewMap::at_offset(**doc, offset_of(page, "class=\"card\" id=\"first\"", 3));
	CHECK_EQ(p.kind, PreviewPoint::ELEMENT);
	CHECK_EQ(p.node, first);
	p = PreviewMap::at_offset(**doc, offset_of(page, "One", 1));
	CHECK_EQ(p.kind, PreviewPoint::ELEMENT);
	CHECK_EQ(tree.get(p.node).tag, String("p"));
	CHECK_EQ(tree.get(tree.get(p.node).parent).tag, String("div"));
	// Just after the closing tag still belongs to the element.
	p = PreviewMap::at_offset(**doc, offset_of(page, "One</p></div>", 13));
	CHECK_EQ(p.node, first);
	// Right after a start tag: that element, not the child that begins there.
	p = PreviewMap::at_offset(**doc, offset_of(page, "<p class=\"title\">One", 0));
	CHECK_EQ(p.node, first);
	// style="" is its element.
	p = PreviewMap::at_offset(**doc, offset_of(page, "padding: 3px", 4));
	CHECK_EQ(p.kind, PreviewPoint::ELEMENT);
	CHECK_EQ(p.node, second);

	// The declarations and the selector of a rule are the rule.
	p = PreviewMap::at_offset(**doc, offset_of(page, "color: red", 2));
	CHECK_EQ(p.kind, PreviewPoint::RULE);
	CHECK_EQ(p.rule.own_selector, String(".card"));
	CHECK_EQ(doc->get_text_in(p.rule.selector_range), String(".card"));
	p = PreviewMap::at_offset(**doc, offset_of(page, ".card .title", 4));
	CHECK_EQ(p.rule.own_selector, String(".card .title"));
	// A pseudo-class rule asks the page for its element in no state.
	p = PreviewMap::at_offset(**doc, offset_of(page, "color: blue", 1));
	CHECK_EQ(p.rule.own_selector, String(".card:hover"));
	CHECK_EQ(p.rule.query, String(".card"));
	// A nested rule is composed with the rule it sits in.
	p = PreviewMap::at_offset(**doc, offset_of(page, "color: green", 1));
	CHECK_EQ(p.kind, PreviewPoint::RULE);
	CHECK_EQ(p.rule.own_selector, String("& .item"));
	CHECK_EQ(p.rule.selector, String(":is(.list) .item"));
	// Between rules, and in the markup, there is no rule.
	p = PreviewMap::at_offset(**doc, offset_of(page, "<body>", 2));
	CHECK_EQ(p.kind, PreviewPoint::ELEMENT);
	CHECK_EQ(tree.get(p.node).tag, String("body"));
}

TEST_CASE("[HtmlUI][EditorTools][LivePreview] an offset in a .css file is its rule") {
	const String css = ".a, .b { color: red; }\n\n@media (min-width: 400px) {\n\t.c > .d { margin: 0; }\n}\n";
	const Ref<LangDocument> doc = LangDocument::analyse("res://s.css", css);
	PreviewPoint p = PreviewMap::at_offset(**doc, offset_of(css, "color", 1));
	CHECK_EQ(p.kind, PreviewPoint::RULE);
	CHECK_EQ(p.rule.own_selector, String(".a, .b"));
	CHECK_EQ(p.rule.query, String(".a, .b"));
	p = PreviewMap::at_offset(**doc, offset_of(css, "margin", 1));
	CHECK_EQ(p.rule.own_selector, String(".c > .d"));
	// The at-rule's own line is no style rule.
	p = PreviewMap::at_offset(**doc, offset_of(css, "min-width", 1));
	CHECK_EQ(p.kind, PreviewPoint::NONE);
	// The rules of the file, in order, with the range of their selectors.
	const Vector<PreviewRule> rules = PreviewMap::get_rules(**doc);
	REQUIRE_EQ(rules.size(), 2);
	CHECK_EQ(doc->get_text_in(rules[1].selector_range), String(".c > .d"));
}

TEST_CASE("[HtmlUI][EditorTools][LivePreview] the selector asked of the page leaves out what only a state or a pseudo-element changes") {
	CHECK_EQ(PreviewMap::matching_query("a:hover"), String("a"));
	CHECK_EQ(PreviewMap::matching_query(".card::before"), String(".card"));
	CHECK_EQ(PreviewMap::matching_query(":focus"), String("*"));
	CHECK_EQ(PreviewMap::matching_query(".a > :hover"), String(".a > *"));
	CHECK_EQ(PreviewMap::matching_query("li:nth-child(2):hover, .b::after"), String("li:nth-child(2), .b"));
	CHECK_EQ(PreviewMap::matching_query("input:not(:checked)"), String("input:not(:checked)"));
	CHECK_EQ(PreviewMap::simplify_selector("  .a\n\t> /* x */ .b  "), String(".a > .b"));
}

TEST_CASE("[HtmlUI][EditorTools][LivePreview] a rule of the page is found in the text by its selector, the nearest to the line") {
	const String css = ".x { a: b; }\n.y { a: b; }\n.x { c: d; }\n";
	const Ref<LangDocument> doc = LangDocument::analyse("res://s.css", css);
	CHECK_EQ(PreviewMap::find_rule(**doc, ".x", 0).selector_range.begin, 0);
	CHECK_EQ(PreviewMap::find_rule(**doc, ".x", 2).selector_range.begin, 26);
	CHECK_EQ(PreviewMap::find_rule(**doc, " .x ", -1).selector_range.begin, 0);
	CHECK_FALSE(PreviewMap::find_rule(**doc, ".z", 0).valid);
}

static Dictionary entry(const String &p_kind, const String &p_selector, bool p_overridden, int p_specificity, const String &p_file, int p_line) {
	Dictionary d;
	d["kind"] = p_kind;
	d["selector"] = p_selector;
	d["overridden"] = p_overridden;
	d["specificity"] = p_specificity;
	d["file"] = p_file;
	d["line"] = p_line;
	return d;
}

TEST_CASE("[HtmlUI][EditorTools][LivePreview] the rule shown for an element is the strongest that applies, never inline or user agent") {
	Array entries;
	entries.push_back(entry("ua", "div", false, 1, "", 0));
	entries.push_back(entry("inline", "element.style", false, 1000, "", 0));
	entries.push_back(entry("style", ".card", true, 10, "res://p.html", 5));
	entries.push_back(entry("link", "#a", false, 100, "res://s.css", 7));
	entries.push_back(entry("style", ".card .title", false, 20, "res://p.html", 6));
	PreviewRuleHit hit = PreviewMap::pick_rule(entries);
	REQUIRE(hit.found);
	CHECK_EQ(hit.selector, String("#a"));
	CHECK_EQ(hit.file, String("res://s.css"));
	CHECK_EQ(hit.line, 7);
	// Only overridden ones: the first of them; only inline ones: nothing.
	Array weak;
	weak.push_back(entry("style", ".a", true, 10, "res://p.html", 1));
	weak.push_back(entry("style", ".b", true, 30, "res://p.html", 2));
	CHECK_EQ(PreviewMap::pick_rule(weak).selector, String(".b"));
	Array none;
	none.push_back(entry("inline", "element.style", false, 1000, "", 0));
	CHECK_FALSE(PreviewMap::pick_rule(none).found);
}

TEST_CASE("[HtmlUI][EditorTools][LivePreview] pages that use a style sheet or a component") {
	Vector<Ref<LangDocument>> docs;
	docs.push_back(LangDocument::analyse("res://ui/menu.html", "<link rel=\"stylesheet\" href=\"../css/theme.css\"><my-card></my-card>"));
	docs.push_back(LangDocument::analyse("res://ui/hud.html", "<link rel='stylesheet' href='res://css/theme.css'>"));
	docs.push_back(LangDocument::analyse("res://ui/other.html", "<link rel=\"stylesheet\" href=\"other.css\"><div></div>"));
	docs.push_back(LangDocument::analyse("res://ui/icon.html", "<link rel=\"icon\" href=\"../css/theme.css\">"));
	const Vector<String> pages = PreviewMap::pages_using_stylesheet(docs, "res://css/theme.css");
	REQUIRE_EQ(pages.size(), 2);
	CHECK_EQ(pages[0], String("res://ui/hud.html"));
	CHECK_EQ(pages[1], String("res://ui/menu.html"));
	CHECK_EQ(PreviewMap::pages_using_component(docs, "my-card").size(), 1);
	CHECK_EQ(PreviewMap::resolve_path("res://ui/menu.html", "a/../b.css"), String("res://ui/b.css"));
}

TEST_CASE("[HtmlUI][EditorTools][LivePreview] the layout keeps the preview and the source a usable size with the Styles pane open") {
	const float min_source = PreviewLayout::MIN_SOURCE;
	// Wide: everything fits, the source beside the preview.
	PreviewLayout wide = PreviewLayout::compute(2000, true, true, true);
	CHECK(wide.source_beside);
	CHECK(wide.show_dom);
	CHECK(wide.panels_beside);
	CHECK_GE(wide.preview_width, PreviewLayout::MIN_PREVIEW_BESIDE);
	CHECK_GE(wide.source_width, min_source);
	// Narrower: the element list goes first, the source stays beside the preview at its minimum...
	PreviewLayout list_hidden = PreviewLayout::compute(1500, true, true, true);
	CHECK(list_hidden.source_beside);
	CHECK_FALSE(list_hidden.show_dom);
	CHECK_EQ(list_hidden.panels_width, PreviewLayout::MIN_PANELS);
	// ... then the Styles pane narrows (a width where only that makes the source fit) ...
	PreviewLayout narrowed = PreviewLayout::compute(1330, true, true, true);
	CHECK(narrowed.source_beside);
	CHECK_FALSE(narrowed.show_dom);
	CHECK_EQ(narrowed.panels_width, PreviewLayout::MIN_PANELS_NARROW);
	// ... and only then is the source put under the preview, never squeezed.
	PreviewLayout below = PreviewLayout::compute(1300, true, true, true);
	CHECK_FALSE(below.source_beside);
	CHECK(below.show_dom);
	CHECK_GE(below.preview_width, PreviewLayout::MIN_PREVIEW);
	CHECK_GE(below.source_width, min_source); // The column under the preview is as wide as the source needs.
	CHECK_EQ(below.source_width, 1300.0f - 300 - PreviewLayout::MIN_DOM);
	PreviewLayout narrow = PreviewLayout::compute(1000, true, true, true);
	CHECK_FALSE(narrow.show_dom);
	CHECK(narrow.panels_beside);
	CHECK_GE(narrow.source_width, min_source);
	PreviewLayout tiny = PreviewLayout::compute(700, true, true, true);
	CHECK_FALSE(tiny.show_dom);
	CHECK_FALSE(tiny.panels_beside);
	CHECK_GE(tiny.preview_width, PreviewLayout::MIN_PREVIEW);
	// The user's choice stands when it fits, and a hidden source takes no room.
	CHECK_FALSE(PreviewLayout::compute(2000, false, true, true).source_beside);
	CHECK(PreviewLayout::compute(1000, true, false, true).show_dom);
	// A wider minimum (bigger font) moves the source under the preview sooner, never below its minimum beside it.
	CHECK_FALSE(PreviewLayout::compute(1500, true, true, true, true, 800).source_beside);
	// Every width from 360 up: the preview has its minimum, and a source beside it has its columns, never less.
	for (float source_min : { 500.0f, 600.0f, 800.0f }) {
		for (int w = 360; w <= 2800; w += 20) {
			const PreviewLayout l = PreviewLayout::compute(w, true, true, true, true, source_min);
			CHECK_GE(l.preview_width, l.source_beside ? PreviewLayout::MIN_PREVIEW_BESIDE : PreviewLayout::MIN_PREVIEW);
			CHECK_LE(l.preview_width, (float)w);
			if (l.source_beside) {
				CHECK_GE(l.source_width, source_min);
			} else if (w >= source_min + PreviewLayout::MIN_DOM + PreviewLayout::MIN_PANELS) {
				CHECK_GE(l.source_width, source_min); // Under the preview it has its columns too whenever the window is wide enough.
			}
		}
	}
}

TEST_CASE("[HtmlUI][EditorTools][LivePreview] the layout counts the Styles pane at the width the user gave it") {
	// The default is the old width, so nothing moves for a user who never drags the splitter.
	const PreviewLayout plain = PreviewLayout::compute(1500, true, true, true);
	const PreviewLayout same = PreviewLayout::compute(1500, true, true, true, true, PreviewLayout::MIN_SOURCE, PreviewLayout::MIN_PANELS);
	CHECK_EQ(plain.panels_width, same.panels_width);
	CHECK_EQ(plain.preview_width, same.preview_width);
	// A wider pane takes its width from the preview. A window that cannot give it keeps it and puts the source under the preview: only the
	// default width is taken back to the narrow one to keep the source beside.
	const PreviewLayout wide = PreviewLayout::compute(2000, true, true, true, true, PreviewLayout::MIN_SOURCE, 500);
	CHECK_EQ(wide.panels_width, 500.0f);
	CHECK(wide.source_beside);
	const PreviewLayout squeezed = PreviewLayout::compute(1420, true, true, true, true, PreviewLayout::MIN_SOURCE, 500);
	CHECK_FALSE(squeezed.source_beside);
	CHECK_EQ(squeezed.panels_width, 500.0f);
	const PreviewLayout narrowed_default = PreviewLayout::compute(1360, true, true, true, true, PreviewLayout::MIN_SOURCE, PreviewLayout::MIN_PANELS);
	CHECK(narrowed_default.source_beside);
	CHECK_EQ(narrowed_default.panels_width, PreviewLayout::MIN_PANELS_NARROW);
	// A width under the narrow one is the narrow one.
	CHECK_EQ(PreviewLayout::compute(2000, true, true, true, true, PreviewLayout::MIN_SOURCE, 100).panels_width, PreviewLayout::MIN_PANELS_NARROW);
	// Every width: the preview and the source still have their sizes with a wide pane.
	for (int w = 360; w <= 2800; w += 20) {
		const PreviewLayout l = PreviewLayout::compute(w, true, true, true, true, PreviewLayout::MIN_SOURCE, 600);
		CHECK_GE(l.preview_width, l.source_beside ? PreviewLayout::MIN_PREVIEW_BESIDE : PreviewLayout::MIN_PREVIEW);
		if (l.source_beside) {
			CHECK_GE(l.source_width, PreviewLayout::MIN_SOURCE);
		}
	}
}

// ---- The screen ----

static const char *SHEET =
		".card { color: red; }\n"
		".card:hover { color: blue; }\n"
		".title { font-weight: bold; }\n"
		"#last { margin: 2px; }\n";

static const char *SHEET_PAGE =
		"<!DOCTYPE html>\n"
		"<html>\n"
		"<head>\n"
		"<link rel=\"stylesheet\" href=\"live.css\">\n"
		"</head>\n"
		"<body>\n"
		"<div class=\"card\" id=\"first\"><p class=\"title\">One</p></div>\n"
		"<div class=\"card\" id=\"second\"><p class=\"title\">Two</p></div>\n"
		"<p id=\"last\">Last</p>\n"
		"</body>\n"
		"</html>\n";

// The text of the document, and the screen, once the code editor's analysis of the typed text has arrived.
static void settle(HtmlUIEditor *p_editor) {
	HtmlCodeEditor *code = p_editor->get_html_code_editor();
	for (int i = 0; i < 500 && !code->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	MessageQueue::get_singleton()->flush();
	REQUIRE(code->is_document_current());
}

static HtmlUIEditor *open_screen(const String &p_class, const String &p_path) {
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->set_size(Size2(1200, 800));
	Ref<Resource> doc = Ref<Resource>(Object::cast_to<Resource>(ClassDB::instantiate(p_class)));
	REQUIRE(doc.is_valid());
	doc->set_path(p_path, true);
	editor->edit_document(doc);
	return editor;
}

static void close_screen(HtmlUIEditor *p_editor) {
	p_editor->clear_document();
	SceneTree::get_singleton()->get_root()->remove_child(p_editor);
	memdelete(p_editor);
}

static String element_text(HtmlUIEditor *p_editor, const String &p_selector) {
	const Variant found = p_editor->get_preview()->call("query_selector", p_selector); // Keeps the handle alive.
	Object *el = found;
	return el ? String(el->get("text_content")) : String("<none>");
}

static void caret_to(CodeEdit *p_edit, const String &p_needle, int p_add = 0) {
	const String text = p_edit->get_text();
	const int at = text.find(p_needle) + p_add;
	REQUIRE(at >= p_add);
	int line = 0;
	int column = at;
	int pos = 0;
	while (true) {
		const int nl = text.find("\n", pos);
		if (nl < 0 || nl >= at) {
			break;
		}
		column = at - (nl + 1);
		pos = nl + 1;
		line++;
	}
	p_edit->set_caret_line(line, false);
	p_edit->set_caret_column(column, false);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][LivePreview] typing in the source changes the page without a new analysis, a reload for a pause in typing") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	const String file = "user://html_ui_live/typing.html";
	write_text(file, PAGE);
	HtmlUIEditor *editor = open_screen("HtmlDocument", file);
	CodeEdit *code = editor->get_code_edit();
	CHECK(editor->is_code_page());
	CHECK_EQ(element_text(editor, "#first p"), String("One"));
	settle(editor);
	const HtmlUIEditor::PreviewStats before = editor->get_preview_stats();

	// Type into the text of the first element, one character at a time.
	caret_to(code, "One", 3);
	for (const char *c : { " ", "m", "o", "r", "e" }) {
		code->insert_text_at_caret(c);
		MessageQueue::get_singleton()->flush();
	}
	// The page waits for the analysis and for the pause: nothing has reloaded while keys were coming.
	CHECK_EQ(editor->get_preview_stats().reloads, before.reloads);
	CHECK_EQ(element_text(editor, "#first p"), String("One"));
	settle(editor);
	editor->flush_preview();
	CHECK_EQ(element_text(editor, "#first p"), String("One more"));
	// One reload for the lot, and the text was not scanned again: the preview took the code editor's document.
	CHECK_EQ(editor->get_preview_stats().reloads, before.reloads + 1);
	CHECK_EQ(editor->get_preview_stats().scans, before.scans);
	CHECK_EQ(editor->get_source(), code->get_text());
	CHECK_EQ(editor->get_source_tree().nodes.size(), editor->get_html_code_editor()->get_document()->get_tree().nodes.size());

	// A tag typed in: the element is in the page and the DOM tree follows.
	caret_to(code, "<p id=\"last\">", 0);
	code->insert_text_at_caret("<section id=\"fresh\">New</section>\n");
	settle(editor);
	editor->flush_preview();
	CHECK_EQ(element_text(editor, "#fresh"), String("New"));
	CHECK_EQ(editor->get_preview_stats().scans, before.scans);
	close_screen(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][LivePreview] the caret in the source selects its element, and in a rule outlines its matches") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	const String file = "user://html_ui_live/caret.html";
	write_text(file, PAGE);
	HtmlUIEditor *editor = open_screen("HtmlDocument", file);
	CodeEdit *code = editor->get_code_edit();
	settle(editor);

	// In the rule of .card: the two cards are outlined.
	caret_to(code, "color: red", 3);
	editor->flush_caret();
	Dictionary state = editor->get_preview_state();
	CHECK_EQ(int(state["match_count"]), 2);
	for (const Variant &r : Array(state["match_rects"])) {
		CHECK_GT(Rect2(r).size.x, 0);
	}
	// In the rule of #last: the one element. In a rule that matches nothing: none.
	caret_to(code, "margin: 2px", 2);
	editor->flush_caret();
	CHECK_EQ(int(editor->get_preview_state()["match_count"]), 1);
	caret_to(code, "color: green", 2); // `.list { & .item }`: composed with its parent.
	editor->flush_caret();
	CHECK_EQ(int(editor->get_preview_state()["match_count"]), 1);
	// A pseudo-class rule shows the elements that would get it.
	caret_to(code, "color: blue", 2);
	editor->flush_caret();
	CHECK_EQ(int(editor->get_preview_state()["match_count"]), 2);

	// In the markup: that element is selected, with no outline of matches.
	caret_to(code, "id=\"last\"", 1);
	editor->flush_caret();
	state = editor->get_preview_state();
	CHECK_EQ(int(state["match_count"]), 0);
	CHECK_EQ(String(state["selected_id"]), String("last"));
	caret_to(code, "Two", 1);
	editor->flush_caret();
	state = editor->get_preview_state();
	CHECK_EQ(String(state["selected_tag"]), String("p"));
	CHECK_EQ(String(state["selected_id"]), String());
	caret_to(code, "padding: 3px", 2);
	editor->flush_caret();
	CHECK_EQ(String(editor->get_preview_state()["selected_id"]), String("second"));
	close_screen(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][LivePreview] a click in the preview selects the element and its rule in the source") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	const String file = "user://html_ui_live/click.html";
	write_text(file, PAGE);
	HtmlUIEditor *editor = open_screen("HtmlDocument", file);
	CodeEdit *code = editor->get_code_edit();
	settle(editor);
	const int last = element_by_id(editor->get_source_tree(), "last");
	REQUIRE(last > 0);
	editor->test_click_node(last);
	Dictionary state = editor->get_preview_state();
	CHECK_EQ(String(state["selected_id"]), String("last"));
	CHECK_EQ(String(state["selected_text"]), String("<p id=\"last\">"));
	// Its rule is #last { margin: 2px }, on line 8 of the text (index 7), and the line is tinted.
	CHECK_EQ(int(state["tinted_line"]), 7);
	CHECK_EQ(code->get_line(int(state["tinted_line"])), String("#last { margin: 2px; }"));
	CHECK_GT(code->get_line_background_color(int(state["tinted_line"])).a, 0.0f); // Painted, not just recorded.
	// Another element: the tint moves with it, and a text edit takes it away.
	editor->test_click_node(element_by_id(editor->get_source_tree(), "first"));
	state = editor->get_preview_state();
	CHECK_EQ(int(state["tinted_line"]), 4);
	code->insert_text_at_caret(" ");
	MessageQueue::get_singleton()->flush(); // text_changed is queued.
	CHECK_EQ(int(editor->get_preview_state()["tinted_line"]), -1);
	close_screen(editor);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][LivePreview] a style sheet is edited on a page that uses it, in both directions") {
	if (!ClassDB::class_exists("HtmlView") || !ClassDB::class_exists("CssStyleSheet")) {
		return;
	}
	const String css = "user://html_ui_live/live.css";
	const String page = "user://html_ui_live/sheet_page.html";
	write_text(css, SHEET);
	write_text(page, SHEET_PAGE);
	// The page links live.css by its own name: a copy beside it that the page would use.
	write_text("user://html_ui_live/live.css", SHEET);
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	editor->set_size(Size2(1200, 800));
	Vector<String> pages;
	pages.push_back(page);
	editor->test_set_page_candidates(pages);
	Ref<Resource> sheet = ResourceLoader::load(css, "CssStyleSheet", ResourceFormatLoader::CACHE_MODE_IGNORE); // Not the page's: a user:// file is never reloaded in the cache.
	REQUIRE(sheet.is_valid());
	editor->edit_document(sheet);
	CodeEdit *code = editor->get_code_edit();
	CHECK_FALSE(editor->is_code_page());
	CHECK_EQ(editor->get_code_path(), css);
	CHECK_EQ(editor->get_page_path(), page);
	CHECK_EQ(code->get_text(), String(SHEET));
	settle(editor);
	Variant first = editor->get_preview()->call("query_selector", "#first");
	REQUIRE(first.get_type() == Variant::OBJECT);
	const String red = editor->get_preview()->call("get_computed_style", first, "color");

	// A click on an element selects its rule in the sheet.
	editor->test_click_node(element_by_id(editor->get_source_tree(), "last"));
	Dictionary state = editor->get_preview_state();
	CHECK_EQ(String(state["selected_text"]), String("#last"));
	editor->test_click_node(element_by_id(editor->get_source_tree(), "first"));
	CHECK_EQ(String(editor->get_preview_state()["selected_text"]), String(".card"));
	// The caret in a rule outlines its elements on the page.
	caret_to(code, "font-weight", 2);
	editor->flush_caret();
	CHECK_EQ(int(editor->get_preview_state()["match_count"]), 2);

	// Typing into the sheet changes the page.
	const int writes = editor->get_preview_stats().writes;
	caret_to(code, "red", 0);
	code->select(code->get_caret_line(), code->get_caret_column(), code->get_caret_line(), code->get_caret_column() + 3);
	code->insert_text_at_caret("green");
	settle(editor);
	editor->flush_preview();
	first = editor->get_preview()->call("query_selector", "#first");
	const String green = editor->get_preview()->call("get_computed_style", first, "color");
	CHECK_NE(green, red);
	CHECK(green.contains("128"));
	CHECK_EQ(FileAccess::get_file_as_string(css), String(SHEET).replace("red", "green"));
	CHECK_GT(editor->get_preview_stats().writes, writes);
	close_screen(editor);
}

static String big_page(int p_cards) {
	String text = "<!DOCTYPE html>\n<html>\n<head>\n<style>\n";
	for (int i = 0; i < 60; i++) {
		text += vformat(".c%d { color: #%02x3344; padding: %dpx; }\n", i, i * 4, i % 9);
	}
	text += "</style>\n</head>\n<body>\n";
	for (int i = 0; i < p_cards; i++) {
		text += vformat("<section class=\"c%d\" id=\"s%d\"><h3>Card %d</h3><p>Some text for card %d, long enough to wrap now and then.</p><button>Go</button></section>\n", i % 60, i, i, i);
	}
	text += "<p id=\"typehere\">end</p>\n</body>\n</html>\n";
	return text;
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][LivePreview] cost: typing into a large page waits for its pause, and the pause grows with the page") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	const String file = "user://html_ui_live/large.html";
	const String text = big_page(1200);
	write_text(file, text);
	HtmlUIEditor *editor = open_screen("HtmlDocument", file);
	CodeEdit *code = editor->get_code_edit();
	settle(editor);
	const HtmlUIEditor::PreviewStats before = editor->get_preview_stats();
	print_line(vformat("[live preview perf] %d lines, %d elements, opening: %.0f ms", code->get_line_count(), editor->get_source_tree().nodes.size(), before.last_reload_ms));

	// What the main thread pays for one typed character: the edit, the signals, no analysis, no reload.
	caret_to(code, "end</p>", 3);
	Vector<double> typing_ms;
	for (int i = 0; i < 40; i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		code->insert_text_at_caret(i % 7 == 6 ? "\n" : "x");
		MessageQueue::get_singleton()->flush();
		typing_ms.push_back((OS::get_singleton()->get_ticks_usec() - t0) / 1000.0);
		OS::get_singleton()->delay_usec(3000);
	}
	typing_ms.sort();
	print_line(vformat("[live preview perf] one typed character, main thread: median %.2f ms, worst %.2f ms", typing_ms[typing_ms.size() / 2], typing_ms[typing_ms.size() - 1]));
	CHECK_EQ(editor->get_preview_stats().reloads, before.reloads);
	const double typing_median = typing_ms[typing_ms.size() / 2];

	// The reload that follows the pause: one for all 40 keys.
	settle(editor);
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	editor->flush_preview();
	const double reload = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	print_line(vformat("[live preview perf] the reload after the pause: %.0f ms (page load %.0f ms)", reload, editor->get_preview_stats().last_reload_ms));
	// A keystroke that waited for the preview would cost the reload that follows the pause, so that is what it is held against, measured
	// here and now (an absolute 8 ms failed whenever the machine was busy). It costs 3 to 5% of one; an eighth leaves room for noise
	// and still fails on a reload, a re-scan or an analysis made on the key.
	CHECK_MESSAGE(typing_median < reload / 8.0, vformat("a keystroke took %.2f ms (median) beside %.0f ms for the reload it must not wait for", typing_median, reload));
	CHECK_EQ(editor->get_preview_stats().reloads, before.reloads + 1);
	CHECK_EQ(editor->get_preview_stats().scans, before.scans);
	CHECK(element_text(editor, "#typehere").contains("xxxxxx"));
	close_screen(editor);
}

} // namespace TestHtmlUILivePreview

#endif // TOOLS_ENABLED
