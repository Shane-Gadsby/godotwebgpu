/**************************************************************************/
/*  test_html_ui_structure.h                                              */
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

#include "../editor/html_breadcrumbs.h"
#include "../editor/html_code_editor.h"
#include "../editor/html_go_to.h"
#include "../editor/html_outline.h"
#include "../language/lang_document.h"
#include "../language/lang_structure.h"
#include "../language/project_index.h"

#include "core/os/os.h"
#include "scene/gui/box_container.h"
#include "scene/gui/code_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

// The structure of a file for the editor (task 285): the outline panel's rows, the breadcrumb trail under the code, fuzzy matching and
// go to symbol over the project index; and the editor classes that carry them (the outline provider, the breadcrumb bar).

namespace TestHtmlUIStructure {

using namespace HtmlUI;

static const char *PAGE =
		"<html>\n"
		"<head>\n"
		"<style>\n"
		".card { color: red; }\n"
		"</style>\n"
		"</head>\n"
		"<body>\n"
		"<div id=\"main\" class=\"card big\">\n"
		"<p>hello</p>\n"
		"<inventory-slot count=\"2\"></inventory-slot>\n"
		"</div>\n"
		"</body>\n"
		"</html>\n";

static const char *SHEET =
		":root { --brand: #36f; --gap: 4px; }\n"
		".card {\n"
		"\tcolor: var(--brand);\n"
		"\t&:hover { color: blue; }\n"
		"\t@media (min-width: 600px) { padding: 1px; }\n"
		"}\n"
		"@layer base {\n"
		"\t.btn { margin: 0 }\n"
		"}\n"
		"@keyframes spin { to { opacity: 0 } }\n"
		"@font-face { font-family: \"Fancy Font\"; src: url(f.ttf) }\n";

// The offset of the p_nth (1-based) p_what in p_text, then one character in (so a caret there is inside what was found).
static int at(const String &p_text, const String &p_what, int p_nth = 1) {
	int from = 0;
	int found = -1;
	for (int i = 0; i < p_nth; i++) {
		found = p_text.find(p_what, from);
		REQUIRE_GE(found, 0);
		from = found + 1;
	}
	return found + 1;
}

static String trail_of(const Ref<LangDocument> &p_doc, int p_offset) {
	String out;
	const Vector<int> items = lang_breadcrumb_items(p_doc->get_outline(), p_offset);
	for (int i = 0; i < items.size(); i++) {
		out += (i ? " > " : "") + lang_crumb_text(p_doc->get_outline()[items[i]]);
	}
	return out;
}

static String names_of_rows(const Ref<LangDocument> &p_doc, const Vector<LangOutlineRow> &p_rows) {
	String out;
	for (const LangOutlineRow &row : p_rows) {
		out += (out.is_empty() ? "" : "|") + String("  ").repeat(row.depth) + p_doc->get_outline()[row.item].name + (row.matched ? "" : "~");
	}
	return out;
}

TEST_CASE("[HtmlUI][Structure] the outline of a page is the element tree, with the style sheet in its <style>") {
	const String page = PAGE;
	const Ref<LangDocument> doc = LangDocument::analyse("res://page.html", page);
	const Vector<LangOutlineRow> rows = lang_outline_rows(doc->get_outline(), "");
	CHECK_EQ(names_of_rows(doc, rows), String("html|  head|    style|      .card|  body|    div#main.card.big|      p|      inventory-slot"));
	// A component is told from an element.
	for (const LangOutlineRow &row : rows) {
		const LangOutlineItem &item = doc->get_outline()[row.item];
		CHECK_EQ(item.kind == OUTLINE_COMPONENT, item.name == "inventory-slot");
	}
}

TEST_CASE("[HtmlUI][Structure] the outline of a sheet: rules, nested rules, at-rule groups, keyframes and font faces") {
	const String sheet = SHEET;
	const Ref<LangDocument> doc = LangDocument::analyse("res://theme.css", sheet);
	const Vector<LangOutlineRow> rows = lang_outline_rows(doc->get_outline(), "");
	CHECK_EQ(names_of_rows(doc, rows), String(":root|  --brand|  --gap|.card|  &:hover|  @media (min-width: 600px)|@layer base|  .btn|@keyframes spin|@font-face \"Fancy Font\""));
}

TEST_CASE("[HtmlUI][Structure] the breadcrumbs are the chain to the innermost item: elements, then rules and their at-rules") {
	const String page = PAGE;
	const Ref<LangDocument> doc = LangDocument::analyse("res://page.html", page);
	CHECK_EQ(trail_of(doc, at(page, "hello")), String("html > body > div#main.card.big > p"));
	CHECK_EQ(trail_of(doc, at(page, "count")), String("html > body > div#main.card.big > inventory-slot"));
	CHECK_EQ(trail_of(doc, at(page, "color: red")), String("html > head > style > .card"));
	CHECK_EQ(trail_of(doc, at(page, "<head>")), String("html > head"));
	CHECK_EQ(trail_of(doc, 0), String("html"));

	const String sheet = SHEET;
	const Ref<LangDocument> css = LangDocument::analyse("res://theme.css", sheet);
	CHECK_EQ(trail_of(css, at(sheet, "color: blue")), String(".card > &:hover"));
	CHECK_EQ(trail_of(css, at(sheet, "padding: 1px")), String(".card > @media (min-width: 600px)"));
	CHECK_EQ(trail_of(css, at(sheet, ".btn")), String("@layer base > .btn"));
	// A custom property is declared in a rule: the trail stops at the rule, the outline panel does not.
	CHECK_EQ(trail_of(css, at(sheet, "--gap")), String(":root"));
	const int in_gap = lang_outline_innermost(css->get_outline(), at(sheet, "--gap"), false);
	CHECK_EQ(css->get_outline()[in_gap].name, String("--gap"));
	// Between rules, and past the end of the text, there is nothing.
	CHECK_EQ(trail_of(css, sheet.length() + 40), String());
}

TEST_CASE("[HtmlUI][Structure] a crumb is one line, cut to fit with an ellipsis") {
	LangOutlineItem item;
	item.name = "div#main.a.b.c.d.e.f.g.h.i.j.k.l.m.n.o.p.q.r.s.t";
	const String cut = lang_crumb_text(item, 20);
	CHECK_EQ(cut.length(), 20);
	CHECK(cut.ends_with(String::chr(0x2026)));
	item.name = "@media\n\t(min-width:   600px)";
	CHECK_EQ(lang_crumb_text(item), String("@media (min-width: 600px)"));
}

TEST_CASE("[HtmlUI][Structure] fuzzy matching: in order, any case, starts of words and runs score, and a miss is a miss") {
	int score = 0;
	Vector<int> positions;
	CHECK(lang_fuzzy_match("dc", "div#main.card", &score, &positions));
	CHECK_EQ(positions.size(), 2);
	CHECK(lang_fuzzy_match("cd", "div#main.card.d")); // c ... d exists in order.
	CHECK(!lang_fuzzy_match("xyz", "div#main"));
	CHECK(!lang_fuzzy_match("nm", "main-nav"));
	CHECK(!lang_fuzzy_match("abc", "a-c-b")); // The third character has to come after the second, not anywhere.
	CHECK(lang_fuzzy_match("abc", "a-b-c"));
	CHECK(lang_fuzzy_match("mn", "main-nav"));
	CHECK(lang_fuzzy_match("", "anything"));

	// A prefix beats a middle; a shorter name beats a longer one; a word start beats a run in the middle of a word.
	int prefix = 0, middle = 0, shorter = 0, longer = 0, word_start = 0, inside = 0;
	lang_fuzzy_match("card", "card-title", &prefix);
	lang_fuzzy_match("card", "the-big-card", &middle);
	CHECK_GT(prefix, middle);
	lang_fuzzy_match("card", ".card", &shorter);
	lang_fuzzy_match("card", ".card-footer-actions", &longer);
	CHECK_GT(shorter, longer);
	lang_fuzzy_match("ta", "main-tab", &word_start);
	lang_fuzzy_match("ta", "details", &inside);
	CHECK_GT(word_start, inside);
	// Case is ignored and so is white space in the query.
	CHECK(lang_fuzzy_match("BTN prim", "btn-primary"));
}

TEST_CASE("[HtmlUI][Structure] the filter keeps what matches and the way to it") {
	const String page = PAGE;
	const Ref<LangDocument> doc = LangDocument::analyse("res://page.html", page);
	CHECK_EQ(names_of_rows(doc, lang_outline_rows(doc->get_outline(), "inv")), String("html~|  body~|    div#main.card.big~|      inventory-slot"));
	// The ancestors are shown dimmed, the match is not.
	const Vector<LangOutlineRow> rows = lang_outline_rows(doc->get_outline(), "card");
	CHECK_EQ(names_of_rows(doc, rows), String("html~|  head~|    style~|      .card|  body~|    div#main.card.big"));
	CHECK_EQ(lang_outline_rows(doc->get_outline(), "zzzz").size(), 0);
	CHECK_EQ(lang_outline_rows(doc->get_outline(), "  ").size(), doc->get_outline().size());
}

TEST_CASE("[HtmlUI][Structure] the signature moves with what the panel shows and not with where it is") {
	const String page = PAGE;
	const uint32_t base = lang_outline_signature(LangDocument::analyse("res://page.html", page)->get_outline());
	// Text and blank lines move everything and change nothing the panel shows.
	String moved = page.replace("hello", "goodbye, a longer line of text");
	moved = "\n\n" + moved.replace("<p>", "\n\n<p>");
	CHECK_EQ(lang_outline_signature(LangDocument::analyse("res://page.html", moved)->get_outline()), base);
	// A class, an element, a rule, a different nesting, do.
	CHECK_NE(lang_outline_signature(LangDocument::analyse("res://page.html", page.replace("card big", "card"))->get_outline()), base);
	CHECK_NE(lang_outline_signature(LangDocument::analyse("res://page.html", page.replace("<p>hello</p>", "<p>hello</p><p>b</p>"))->get_outline()), base);
	CHECK_NE(lang_outline_signature(LangDocument::analyse("res://page.html", page.replace(".card {", ".card, .big {"))->get_outline()), base);
	CHECK_NE(lang_outline_signature(LangDocument::analyse("res://page.html", page.replace("</p>", "</p></div><div>"))->get_outline()), base);
}

// ---- Go to symbol ----

static Ref<ProjectIndex> make_index() {
	Ref<ProjectIndex> index;
	index.instantiate();
	Vector<Ref<LangDocument>> docs;
	docs.push_back(LangDocument::analyse("res://theme.css", SHEET));
	docs.push_back(LangDocument::analyse("res://page.html", "<style>.local { margin: 0 }</style>\n<div class=\"card local\" id=\"hero\" style=\"color: var(--brand)\" on:click=\"_on_pick\"><span class=\"nothing-declares-this\"></span></div>\n"));
	docs.push_back(LangDocument::analyse("res://components/inventory-slot.html", "<div class=\"slot\"></div>\n"));
	docs.push_back(LangDocument::analyse("res://screen.gd", "extends Control\n\nvar score := 0\n\nfunc _on_pick():\n\tpass\n"));
	index->update_documents(docs);
	return index;
}

static const LangGotoEntry *entry_named(const Vector<LangGotoEntry> &p_entries, LangGotoKind p_kind, const String &p_display) {
	for (const LangGotoEntry &e : p_entries) {
		if (e.kind == p_kind && e.display == p_display) {
			return &e;
		}
	}
	return nullptr;
}

TEST_CASE("[HtmlUI][Structure] go to symbol lists what the project declares, once per name, with where and how often it is used") {
	const Ref<ProjectIndex> index = make_index();
	const Vector<LangGotoEntry> entries = lang_collect_goto_entries(**index->get_snapshot());

	const LangGotoEntry *card = entry_named(entries, GOTO_CLASS, ".card");
	REQUIRE(card);
	CHECK_EQ(card->file, String("res://theme.css"));
	CHECK_EQ(card->line, 2);
	CHECK_EQ(card->usages, 1);
	CHECK_EQ(card->name, String("card"));
	CHECK(entry_named(entries, GOTO_CLASS, ".local")); // Declared by the page's own <style>.
	CHECK(entry_named(entries, GOTO_ID, "#hero"));
	CHECK(entry_named(entries, GOTO_CUSTOM_PROPERTY, "--brand"));
	CHECK(entry_named(entries, GOTO_KEYFRAMES, "spin"));
	CHECK(entry_named(entries, GOTO_FONT_FAMILY, "Fancy Font"));
	CHECK(entry_named(entries, GOTO_COMPONENT, "inventory-slot"));
	CHECK(entry_named(entries, GOTO_HANDLER, "_on_pick"));
	CHECK(entry_named(entries, GOTO_MEMBER, "score"));
	// A name nothing declares is not a place.
	CHECK(!entry_named(entries, GOTO_CLASS, ".nothing-declares-this"));
	// Rules: each one, nested ones and at-rules too.
	CHECK(entry_named(entries, GOTO_RULE, ":root"));
	CHECK(entry_named(entries, GOTO_RULE, "&:hover"));
	CHECK(entry_named(entries, GOTO_AT_RULE, "@layer base"));
	CHECK(entry_named(entries, GOTO_AT_RULE, "@media (min-width: 600px)"));
	const LangGotoEntry *hover = entry_named(entries, GOTO_RULE, "&:hover");
	REQUIRE(hover);
	CHECK_EQ(hover->line, 4);
	CHECK_EQ(hover->column, 2);
}

TEST_CASE("[HtmlUI][Structure] go to symbol searches fuzzily and ranks: a prefix, then the shorter name") {
	const Ref<ProjectIndex> index = make_index();
	Vector<LangGotoEntry> entries = lang_collect_goto_entries(**index->get_snapshot());
	Vector<Vector<int>> positions;
	Vector<int> found = lang_goto_search(entries, "card", 10, &positions);
	REQUIRE_GE(found.size(), 1);
	CHECK_EQ(entries[found[0]].display, String(".card")); // Of the class and the rules the class is in.
	CHECK_EQ(positions.size(), found.size());
	CHECK_EQ(positions[0].size(), 4);

	found = lang_goto_search(entries, "inv", 10);
	REQUIRE_EQ(found.size(), 1);
	CHECK_EQ(entries[found[0]].display, String("inventory-slot"));
	found = lang_goto_search(entries, "--br", 10);
	REQUIRE_GE(found.size(), 1);
	CHECK_EQ(entries[found[0]].display, String("--brand"));
	found = lang_goto_search(entries, "#he", 10);
	REQUIRE_GE(found.size(), 1);
	CHECK_EQ(entries[found[0]].display, String("#hero"));
	CHECK_EQ(lang_goto_search(entries, "qqqq", 10).size(), 0);
	// An empty query lists from the top, up to the limit.
	CHECK_EQ(lang_goto_search(entries, "", 5).size(), 5);
	CHECK_EQ(lang_goto_search(entries, "", 5000).size(), entries.size());
}

TEST_CASE("[HtmlUI][Structure] go to file lists the .html and .css files by path and nothing else") {
	const Ref<ProjectIndex> index = make_index();
	const Vector<LangGotoEntry> files = lang_collect_file_entries(**index->get_snapshot());
	Vector<String> shown;
	for (const LangGotoEntry &f : files) {
		CHECK_EQ(f.kind, GOTO_FILE);
		shown.push_back(f.display);
	}
	// Sorted by path; the script is not a page or a sheet.
	CHECK_EQ(String(",").join(shown), String("components/inventory-slot.html,page.html,theme.css"));
	Vector<int> found = lang_goto_search(files, "inv", 10);
	REQUIRE_EQ(found.size(), 1);
	CHECK_EQ(files[found[0]].file, String("res://components/inventory-slot.html"));
	CHECK_EQ(files[found[0]].detail, String("HTML"));
	// The name beats a path that only has the letters somewhere: "theme" is the sheet, not a path that happens to contain it.
	found = lang_goto_search(files, "theme", 10);
	REQUIRE_GE(found.size(), 1);
	CHECK_EQ(files[found[0]].file, String("res://theme.css"));
	// Fuzzy: "css" is also letters in order inside the component's path, but the extension ranks first.
	found = lang_goto_search(files, "css", 10);
	REQUIRE_GE(found.size(), 1);
	CHECK_EQ(files[found[0]].detail, String("CSS"));
}

TEST_CASE("[HtmlUI][Structure] go to symbol follows the index as files change") {
	const Ref<ProjectIndex> index = make_index();
	CHECK(!entry_named(lang_collect_goto_entries(**index->get_snapshot()), GOTO_CLASS, ".fresh"));
	index->update_file("res://extra.css", ".fresh { color: red }\n");
	const Vector<LangGotoEntry> after = lang_collect_goto_entries(**index->get_snapshot());
	const LangGotoEntry *fresh = entry_named(after, GOTO_CLASS, ".fresh");
	REQUIRE(fresh);
	CHECK_EQ(fresh->file, String("res://extra.css"));
	index->remove_file("res://extra.css");
	CHECK(!entry_named(lang_collect_goto_entries(**index->get_snapshot()), GOTO_CLASS, ".fresh"));
}

// ---- The editor classes ----

static CodeEdit *make_edit(const String &p_path, const String &p_text, Control **r_box = nullptr) {
	VBoxContainer *box = memnew(VBoxContainer);
	CodeEdit *edit = memnew(CodeEdit);
	edit->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	box->add_child(edit);
	HtmlCodeEditor::attach(edit, p_path);
	edit->set_text(p_text);
	SceneTree::get_singleton()->get_root()->add_child(box);
	box->set_size(Size2(700, 300));
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	for (int i = 0; i < 400 && !editor->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	REQUIRE(editor->is_document_current());
	MessageQueue::get_singleton()->flush();
	if (r_box) {
		*r_box = box;
	}
	return edit;
}

static void close_box(Control *p_box) {
	SceneTree::get_singleton()->get_root()->remove_child(p_box);
	memdelete(p_box);
}

static void caret_to(CodeEdit *p_edit, const String &p_text, int p_offset) {
	const Ref<LangDocument> doc = LangDocument::analyse("res://x.html", p_text);
	const LangPosition position = doc->get_lines().position_at(p_offset);
	p_edit->set_caret_line(position.line);
	p_edit->set_caret_column(position.column);
	MessageQueue::get_singleton()->flush(); // caret_changed is deferred.
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Structure] the provider gives the panel its rows, follows the caret and takes it to a row") {
	const String page = PAGE;
	Control *box = nullptr;
	CodeEdit *edit = make_edit("res://page.html", page, &box);
	HtmlOutlineProvider *provider = HtmlOutlineProvider::get_for(edit);
	REQUIRE(provider);
	CHECK(provider->is_outline_active());

	Vector<DocumentOutlineProvider::Row> rows;
	provider->get_outline_rows("", rows);
	REQUIRE_EQ(rows.size(), 8);
	CHECK_EQ(rows[0].label, String("html"));
	CHECK_EQ(rows[0].depth, 0);
	CHECK_EQ(rows[5].label, String("div#main.card.big"));
	CHECK_EQ(rows[5].depth, 2);
	CHECK_EQ(rows[7].label, String("inventory-slot"));
	CHECK_NE(rows[5].icon, rows[7].icon); // An element and a component look different.
	CHECK(rows[5].tooltip.is_empty()); // A short name says it all: no tooltip to make for thousands of rows.
	const uint32_t signature = provider->get_outline_signature();

	// The caret names the innermost entry.
	caret_to(edit, page, at(page, "hello"));
	CHECK_EQ(rows[provider->get_outline_caret_entry()].label, String("p"));
	caret_to(edit, page, at(page, "color: red"));
	CHECK_EQ(rows[provider->get_outline_caret_entry()].label, String(".card"));

	// A row takes the caret to the element's name.
	provider->go_to_outline_entry(rows[7].entry);
	MessageQueue::get_singleton()->flush();
	CHECK_EQ(edit->get_caret_line(), 9);
	CHECK_EQ(edit->get_caret_column(), 1);
	CHECK_EQ(rows[provider->get_outline_caret_entry()].label, String("inventory-slot"));

	// Typing text changes no row, so the signature is kept; a new element changes it.
	edit->insert_text("more ", 8, 3);
	MessageQueue::get_singleton()->flush();
	for (int i = 0; i < 400 && !HtmlCodeEditor::get_for(edit)->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK_EQ(provider->get_outline_signature(), signature);
	edit->insert_text("<b>x</b>", 8, 3);
	for (int i = 0; i < 400 && !HtmlCodeEditor::get_for(edit)->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	CHECK_NE(provider->get_outline_signature(), signature);
	close_box(box);

	// A text that is neither a page nor a sheet has no outline to offer.
	CodeEdit *plain = memnew(CodeEdit);
	HtmlCodeEditor::attach(plain, "res://notes.txt");
	plain->set_text("hello\n");
	SceneTree::get_singleton()->get_root()->add_child(plain);
	MessageQueue::get_singleton()->flush();
	CHECK(!HtmlOutlineProvider::get_for(plain)->is_outline_active());
	SceneTree::get_singleton()->get_root()->remove_child(plain);
	memdelete(plain);
}

class StructureListener : public Object {
	GDCLASS(StructureListener, Object);

public:
	int changed = 0;
	int caret = 0;
	void heard(int64_t p_id, int p_event) {
		(p_event == DocumentOutlineProvider::EVENT_CHANGED ? changed : caret)++;
	}
};

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Structure] the provider tells the panel when the rows or the caret change") {
	StructureListener *listener = memnew(StructureListener);
	const Callable callable = callable_mp(listener, &StructureListener::heard);
	DocumentOutlineProvider::add_listener(callable);
	const String page = PAGE;
	Control *box = nullptr;
	CodeEdit *edit = make_edit("res://page.html", page, &box);
	CHECK_GT(listener->changed, 0); // The provider came to be, and the document was made.
	const int caret_before = listener->caret;
	caret_to(edit, page, at(page, "hello"));
	CHECK_GT(listener->caret, caret_before);
	const int after_move = listener->caret;
	caret_to(edit, page, at(page, "hello") + 1); // Still the same element: nothing to say.
	CHECK_EQ(listener->caret, after_move);
	DocumentOutlineProvider::remove_listener(callable);
	close_box(box);
	memdelete(listener);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Structure] the breadcrumbs follow the caret and a click selects the element or rule") {
	const String page = PAGE;
	Control *box = nullptr;
	CodeEdit *edit = make_edit("res://page.html", page, &box);
	HtmlBreadcrumbs *crumbs = HtmlBreadcrumbs::get_for(edit);
	REQUIRE(crumbs);
	// The bar is placed under the editor, in its box.
	HtmlBreadcrumbBar *bar = crumbs->get_bar();
	REQUIRE(bar);
	CHECK_EQ(bar->get_parent(), box);
	CHECK_EQ(bar->get_index(), edit->get_index() + 1);
	CHECK(bar->is_visible());

	caret_to(edit, page, at(page, "hello"));
	CHECK_EQ(crumbs->get_trail_text(), String("html > body > div#main.card.big > p"));
	MessageQueue::get_singleton()->flush();
	REQUIRE_EQ(bar->get_crumb_count(), 4);
	CHECK_EQ(bar->get_crumb_text(3), String("p"));
	CHECK_LT(bar->get_crumb_rect(0).position.x, bar->get_crumb_rect(1).position.x);
	CHECK_LT(bar->get_crumb_rect(1).position.x, bar->get_crumb_rect(2).position.x);

	// A click on a crumb selects the whole element and leaves the caret at its start, where the trail ends at that element.
	crumbs->select_crumb(2);
	MessageQueue::get_singleton()->flush();
	CHECK(edit->has_selection());
	const String selected = edit->get_selected_text();
	CHECK(selected.begins_with("<div id=\"main\""));
	CHECK(selected.ends_with("</div>"));
	CHECK_EQ(edit->get_caret_line(), 7);
	CHECK_EQ(edit->get_caret_column(), 0);
	CHECK_EQ(crumbs->get_trail_text(), String("html > body > div#main.card.big"));

	// In a bar too narrow for the trail, the start gives way to an ellipsis and the end stays.
	caret_to(edit, page, at(page, "hello"));
	MessageQueue::get_singleton()->flush();
	bar->set_size(Size2(100, bar->get_size().y));
	MessageQueue::get_singleton()->flush();
	REQUIRE_GE(bar->get_crumb_count(), 2);
	CHECK_EQ(bar->get_crumb_text(0), String::chr(0x2026));
	CHECK_EQ(bar->get_crumb_text(bar->get_crumb_count() - 1), String("p"));
	CHECK_EQ(bar->get_crumb_item(0), -1);
	close_box(box);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Structure] the breadcrumbs of a style sheet name rules and their at-rules") {
	const String sheet = SHEET;
	Control *box = nullptr;
	CodeEdit *edit = make_edit("res://theme.css", sheet, &box);
	HtmlBreadcrumbs *crumbs = HtmlBreadcrumbs::get_for(edit);
	REQUIRE(crumbs);
	caret_to(edit, sheet, at(sheet, "padding: 1px"));
	CHECK_EQ(crumbs->get_trail_text(), String(".card > @media (min-width: 600px)"));
	crumbs->select_crumb(1);
	MessageQueue::get_singleton()->flush();
	CHECK(edit->get_selected_text().begins_with("@media"));
	// A hidden editor hides the bar with it (the UI screen swaps its source and its preview).
	edit->hide();
	CHECK(!crumbs->get_bar()->is_visible());
	edit->show();
	CHECK(crumbs->get_bar()->is_visible());
	close_box(box);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][Structure] an editor outside a vertical box keeps its trail and has no bar") {
	const String page = PAGE;
	CodeEdit *edit = memnew(CodeEdit);
	HtmlCodeEditor::attach(edit, "res://page.html");
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_text(page);
	edit->set_size(Size2(300, 200));
	HtmlCodeEditor *editor = HtmlCodeEditor::get_for(edit);
	for (int i = 0; i < 400 && !editor->is_document_current(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(2000);
	}
	HtmlBreadcrumbs *crumbs = HtmlBreadcrumbs::get_for(edit);
	REQUIRE(crumbs);
	CHECK(!crumbs->get_bar());
	caret_to(edit, page, at(page, "hello"));
	CHECK_EQ(crumbs->get_trail_text(), String("html > body > div#main.card.big > p"));
	SceneTree::get_singleton()->get_root()->remove_child(edit);
	memdelete(edit);
}

// ---- Cost on a big file ----

static String big_sheet(int p_rules) {
	String out = ":root { --a: 1px; --b: 2px; }\n";
	for (int i = 0; i < p_rules; i++) {
		out += vformat(".block-%d { color: #%06x; margin: %dpx; }\n.block-%d:hover { color: red; }\n@media (min-width: %dpx) { .block-%d { padding: 1px } }\n", i, i * 977 & 0xffffff, i % 9, i, 300 + i, i);
	}
	return out;
}

static String big_page(int p_elements) {
	String out = "<html><body>\n";
	int made = 0;
	int section = 0;
	while (made < p_elements) {
		out += vformat("<section id=\"s%d\" class=\"panel\">\n", section++);
		made++;
		for (int i = 0; i < 20 && made < p_elements; i++) {
			out += vformat("<div class=\"row r%d\"><span>item %d</span><button on:click=\"pick\">Go</button></div>\n", i, made);
			made += 3;
		}
		out += "</section>\n";
	}
	return out + "</body></html>\n";
}

TEST_CASE_TIMING("[HtmlUI][Structure][Perf] the outline costs next to nothing on a 3,000 line sheet and a 9,000 element page") {
	const String sheet = big_sheet(1000); // About 3,000 lines.
	const String page = big_page(9000);
	const Ref<LangDocument> css = LangDocument::analyse("res://big.css", sheet);
	const Ref<LangDocument> html = LangDocument::analyse("res://big.html", page);
	print_line(vformat("[structure perf] sheet: %d lines, %d outline items; page: %d lines, %d outline items", css->get_lines().get_line_count(), css->get_outline().size(), html->get_lines().get_line_count(), html->get_outline().size()));
	CHECK_GE(css->get_lines().get_line_count(), 3000);
	CHECK_GE(html->get_outline().size(), 9000);

	struct Timed {
		double rows = 0, signature = 0, caret = 0, crumbs = 0, filter = 0;
	};
	Timed t[2];
	const Ref<LangDocument> docs[2] = { css, html };
	for (int d = 0; d < 2; d++) {
		const Vector<LangOutlineItem> &outline = docs[d]->get_outline();
		const int middle = docs[d]->get_text().length() / 2;
		const int runs = 20;
		uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		int sink = 0;
		for (int i = 0; i < runs; i++) {
			sink += lang_outline_rows(outline, "").size();
		}
		t[d].rows = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0 / runs;
		t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < runs; i++) {
			sink += lang_outline_signature(outline);
		}
		t[d].signature = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0 / runs;
		t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 200; i++) {
			sink += lang_outline_innermost(outline, middle + i, false);
		}
		t[d].caret = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0 / 200;
		t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 200; i++) {
			sink += lang_breadcrumb_items(outline, middle + i).size();
		}
		t[d].crumbs = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0 / 200;
		t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < runs; i++) {
			sink += lang_outline_rows(outline, d == 0 ? "block hov" : "row r1").size();
		}
		t[d].filter = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0 / runs;
		CHECK_NE(sink, -1);
	}
	print_line(vformat("[structure perf] ms per call, sheet / page: rows %.3f / %.3f, signature %.3f / %.3f, caret entry %.4f / %.4f, breadcrumbs %.4f / %.4f, filter %.3f / %.3f", t[0].rows, t[1].rows, t[0].signature, t[1].signature, t[0].caret, t[1].caret, t[0].crumbs, t[1].crumbs, t[0].filter, t[1].filter));
	// Loose limits: they fail on a slip into something quadratic, not on a slow machine.
	for (int d = 0; d < 2; d++) {
		CHECK_LT(t[d].rows, 20.0);
		CHECK_LT(t[d].signature, 10.0);
		CHECK_LT(t[d].caret, 1.0);
		CHECK_LT(t[d].crumbs, 1.0);
		CHECK_LT(t[d].filter, 100.0);
	}

	// Go to symbol over the same two files.
	Ref<ProjectIndex> index;
	index.instantiate();
	Vector<Ref<LangDocument>> project;
	project.push_back(css);
	project.push_back(html);
	index->update_documents(project);
	uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const Vector<LangGotoEntry> entries = lang_collect_goto_entries(**index->get_snapshot());
	const double collect_ms = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	t0 = OS::get_singleton()->get_ticks_usec();
	int hits = 0;
	for (int i = 0; i < 10; i++) {
		hits += lang_goto_search(entries, "blk 42", 200).size();
	}
	const double search_ms = (OS::get_singleton()->get_ticks_usec() - t0) / 1000.0 / 10;
	print_line(vformat("[structure perf] go to symbol: %d entries collected in %.1f ms, one search %.2f ms (%d hits)", entries.size(), collect_ms, search_ms, hits / 10));
	CHECK_GT(entries.size(), 2000);
	CHECK_GT(hits, 0);
	CHECK_LT(collect_ms, 1000.0);
	CHECK_LT(search_ms, 100.0);
}

} // namespace TestHtmlUIStructure

#endif // TOOLS_ENABLED
