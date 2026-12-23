/**************************************************************************/
/*  test_html_ui_sheet_edits.h                                            */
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

#include "core/io/json.h"
#include "core/os/os.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_stats.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/theme/stylesheet_links.h"
#include "modules/html_ui/theme/theme_stylesheet.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 688: a style sheet edit or a theme variable change is not a new page. Counts of one rule edit (a sheet in `stylesheets`, and the text
// of a <style> element) and of one variable change, on a page of about 2,000 elements with three sheets: sheets parsed, sheets handed to
// the style engine again, indexes made, elements restyled and blocks laid out. Counts, never times. The "before" is the same binary with
// HtmlView::sheet_edits_incremental switched off. Every incremental result is also held against the whole job (same page, same edits, the
// same update with the switch off): the layout of the page and the computed style of every element are equal.

namespace TestHtmlUISheetEdits {

using namespace HtmlUI;

static String page_css(int p_filler) {
	String css = "body{margin:0;font:14px sans-serif} .grid{display:flex;flex-wrap:wrap} .card{width:120px;margin:2px;padding:2px;background:#246;border:1px solid #fff}"
				 " .card span{color:#fff} .card b{color:#eee} .card i{color:#ddd}\n";
	for (int i = 0; i < p_filler; i++) {
		css += vformat(".k%d .c%d{color:#%06x;margin-left:%dpx}\n", i, i % 7, (i * 2654435) & 0xffffff, i % 9);
	}
	return css;
}

static String theme_css() {
	return ":root{--accent:#2a6;--gap:4px;--wide:90px} .card b{color:var(--accent)} .card.hot b{border-bottom:2px solid var(--accent)} .card{margin:var(--gap)} .card i{width:var(--wide)}\n";
}

static String cards_html(int p_cards) {
	String h = "<div class='grid' id='grid'>";
	for (int i = 0; i < p_cards; i++) {
		h += vformat("<div class='card%s' id='c%d'><span>item %d</span><b>b</b><i>i</i></div>", i % 25 == 0 ? " hot" : "", i, i);
	}
	return h + "</div>";
}

// The sheet of `stylesheets`: a couple of hundred rules, some of which reach the page.
static String linked_css(int p_filler, const String &p_hot) {
	String css;
	for (int i = 0; i < p_filler; i++) {
		css += vformat(".q%d > .r%d{background:#%06x}\n", i, i % 5, (i * 40503) & 0xffffff);
	}
	return css + ".card.hot{outline:1px solid #f80}\n" + p_hot + "\n.tail{color:#000}\n";
}

struct PageSpec {
	int cards = 500;
	int filler = 400;
	int linked_filler = 200;
};

struct Page {
	Control *holder = nullptr;
	HtmlView *view = nullptr;
	Ref<CssStyleSheet> linked;
	Ref<HtmlElement> theme_style;
	String hot = ".card.hot span{color:#f00}";

	Page(const PageSpec &p_spec, bool p_in_tree) {
		holder = memnew(Control);
		if (p_in_tree) {
			SceneTree::get_singleton()->get_root()->add_child(holder);
		}
		view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(800, 600));
		holder->add_child(view);
		linked.instantiate();
		linked->set_source(linked_css(p_spec.linked_filler, hot));
		TypedArray<CssStyleSheet> sheets;
		sheets.push_back(linked);
		view->set_stylesheets(sheets);
		view->load_html_string("<html><head><style id='base'>" + page_css(p_spec.filler) + "</style><style id='theme'>" + theme_css() + "</style></head><body>" + cards_html(p_spec.cards) + "</body></html>");
		view->update_now();
		view->update_now();
	}
	~Page() {
		memdelete(holder);
	}
};

struct Counts {
	uint64_t parses = 0;
	uint64_t restyled = 0;
	uint32_t rebuilds = 0;
	uint32_t edits = 0;
	uint32_t marked = 0;
	uint32_t indexes = 0;
	uint32_t blocks = 0;
	uint32_t full_layouts = 0;
	String text() const {
		return vformat("sheets parsed %d, sheets handed over whole %d, handed over as an edit %d (marked %d), indexes %d, restyled %d, blocks laid out %d, full layouts %d", (int64_t)parses, rebuilds, edits, marked, indexes, (int64_t)restyled, blocks, full_layouts);
	}
};

struct Mark {
	HtmlView *view;
	uint64_t parses, restyled;
	uint32_t rebuilds, edits, indexes, blocks, full_layouts;
	Mark(HtmlView *p_view) :
			view(p_view) {
		parses = CssStyleSheet::get_parse_count_for_test();
		restyled = p_view->get_style_engine().get_restyled_element_count();
		rebuilds = p_view->get_update_stats()["sheet_rebuilds"];
		edits = p_view->get_update_stats()["sheet_edits"];
		indexes = p_view->get_style_engine().get_index_builds_for_test();
		blocks = p_view->get_layout_tree().blocks_laid_out;
		full_layouts = p_view->get_layout_tree().full_layouts;
	}
	Counts since() const {
		Counts c;
		c.parses = CssStyleSheet::get_parse_count_for_test() - parses;
		c.restyled = view->get_style_engine().get_restyled_element_count() - restyled;
		const Dictionary stats = view->get_update_stats();
		c.rebuilds = uint32_t(stats["sheet_rebuilds"]) - rebuilds;
		c.edits = uint32_t(stats["sheet_edits"]) - edits;
		c.marked = stats["sheet_edit_marked"];
		c.indexes = view->get_style_engine().get_index_builds_for_test() - indexes;
		c.blocks = view->get_layout_tree().blocks_laid_out - blocks;
		c.full_layouts = view->get_layout_tree().full_layouts - full_layouts;
		return c;
	}
};

// The layout of the page and the computed style of every element, as one text.
static String snapshot(HtmlView *p_view) {
	String out = JSON::stringify(p_view->dump_layout(), "", true);
	TypedArray<HtmlElement> all = p_view->query_selector_all("*");
	for (int i = 0; i < all.size(); i++) {
		Ref<HtmlElement> e = all[i];
		out += "\n" + JSON::stringify(p_view->get_computed_styles(e), "", true);
	}
	return out;
}

static void set_incremental(bool p_on) {
	HtmlView::sheet_edits_incremental = p_on;
}

struct Restore {
	~Restore() { set_incremental(true); }
};

// One step: the edit, then the update that takes it.
template <typename F>
static Counts step(Page &p_page, F p_edit, bool p_incremental) {
	set_incremental(p_incremental);
	Mark mark(p_page.view);
	p_edit();
	p_page.view->update_now();
	return mark.since();
}

static bool want_old() {
	return !OS::get_singleton()->get_environment("HTML_UI_SHEET_EDIT_OLD").is_empty();
}

// The edits of the three counted steps, as a function of the page.
static void edit_linked_rule(Page &p_page, const String &p_hot) {
	p_page.hot = p_hot;
	p_page.linked->set_source(linked_css(200, p_hot));
}

static void edit_style_element(Page &p_page, const String &p_css) {
	Ref<HtmlElement> e = p_page.view->get_element_by_id("theme");
	REQUIRE(e.is_valid());
	e->set_text_content(p_css);
}

static void set_accent(const Color &p_color) {
	ThemeDB::get_singleton()->set_style_variable("--accent", p_color);
}

struct VariableScope {
	~VariableScope() { ThemeDB::get_singleton()->clear_style_variable("--accent"); }
};

static String describe(const char *p_what, const Counts &p_counts) {
	return vformat("%s: %s", p_what, p_counts.text());
}

TEST_CASE("[HtmlUI][SheetEdit][SceneTree] counts of a rule edit and of a variable change on a page of 2,000 elements") {
	Restore restore;
	VariableScope variables;
	const bool report = !OS::get_singleton()->get_environment("HTML_UI_SHEET_EDIT_REPORT").is_empty();
	const bool incremental = !want_old();
	Page page(PageSpec(), true);
	REQUIRE(page.view->query_selector_all("*").size() > 2000);
	const int hot_spans = page.view->query_selector_all(".card.hot span").size();
	REQUIRE(hot_spans == 20);

	const Counts linked = step(page, [&]() { edit_linked_rule(page, ".card.hot span{color:#00f}"); }, incremental);
	if (report) {
		print_line(describe(incremental ? "new: one rule of a linked sheet edited" : "old: one rule of a linked sheet edited", linked));
	}
	const Counts element = step(page, [&]() { edit_style_element(page, theme_css() + ".card.hot b{outline:2px solid #0f0}\n"); }, incremental);
	if (report) {
		print_line(describe(incremental ? "new: one rule of a <style> element edited" : "old: one rule of a <style> element edited", element));
	}
	const Counts variable = step(page, [&]() { set_accent(Color::html("#ff8800")); }, incremental);
	if (report) {
		print_line(describe(incremental ? "new: --accent set at runtime" : "old: --accent set at runtime", variable));
	}
	const Counts variable_again = step(page, [&]() { set_accent(Color::html("#0088ff")); }, incremental);
	if (report) {
		print_line(describe(incremental ? "new: --accent set again" : "old: --accent set again", variable_again));
	}
	const Counts untouched = step(page, [&]() { ThemeDB::get_singleton()->set_style_variable("--not-on-this-page-at-all", 3); }, incremental);
	ThemeDB::get_singleton()->clear_style_variable("--not-on-this-page-at-all");
	if (report) {
		print_line(describe(incremental ? "new: a variable the page does not read" : "old: a variable the page does not read", untouched));
	}

	// A rule edit parses one sheet (the one edited), hands the sheets over as an edit, and restyles the elements the two rules match.
	CHECK(linked.parses == 1);
	CHECK(linked.rebuilds == 0);
	CHECK(linked.edits == 1);
	CHECK(linked.restyled == uint64_t(hot_spans));
	CHECK(element.parses == 1);
	CHECK(element.rebuilds == 0);
	CHECK(element.edits == 1);
	CHECK(element.restyled == 20); // the 20 `.card.hot b`
	// A variable that moved: the page's theme sheet of values is made again (one parse), and the elements that read a custom property
	// restyle, not the page.
	CHECK(variable.parses <= 2);
	CHECK(variable.rebuilds == 0);
	CHECK(variable.edits == 1);
	CHECK(variable.restyled <= 1002); // the root, the 500 `.card` that read --gap and the 500 `.card b` that read --accent
	CHECK(variable.blocks < 2200);
	// ... and a value no sheet or markup of the page names costs the page nothing.
	CHECK(untouched.restyled <= 1); // (the root; no element reads the name)
	CHECK(untouched.rebuilds == 0);
	CHECK(untouched.blocks == 0);
}

struct Edit {
	const char *name;
	bool whole_job; // the edit is one the whole job takes (an at-rule, a sheet that comes or goes)
	void (*apply)(Page &);
};

static void linked_with(Page &p_page, const String &p_extra, const String &p_hot = ".card.hot span{color:#f00}") {
	p_page.linked->set_source(linked_css(20, p_hot) + p_extra);
}

static const Edit EDITS[] = {
	{ "a declaration of a rule", false, [](Page &p) { linked_with(p, "", ".card.hot span{color:#00f;margin-left:3px}"); } },
	{ "a rule added", false, [](Page &p) { linked_with(p, ".card:nth-child(3n) b{color:#0f0}\n"); } },
	{ "a rule removed", false, [](Page &p) { linked_with(p, ""); } },
	{ "two rules that tie, in one order", false, [](Page &p) { linked_with(p, ".card span{color:#111}\n.card span{color:#222;margin-top:2px}\n"); } },
	{ "the same two rules, swapped", false, [](Page &p) { linked_with(p, ".card span{color:#222;margin-top:2px}\n.card span{color:#111}\n"); } },
	{ "a ::before rule", false, [](Page &p) { linked_with(p, ".card::before{content:'x';color:red}\n"); } },
	{ "the ::before rule changed", false, [](Page &p) { linked_with(p, ".card::before{content:'xyz';color:blue;padding:2px}\n"); } },
	{ "a ::first-letter rule", false, [](Page &p) { linked_with(p, ".card span::first-letter{color:#0f0;font-size:20px}\n"); } },
	{ "a sibling combinator", false, [](Page &p) { linked_with(p, ".card + .card i{color:#abc}\n.card ~ .hot span{opacity:.8}\n"); } },
	{ "a :has() rule", false, [](Page &p) { linked_with(p, ".card:has(> b){padding:5px}\n"); } },
	{ "a :not() rule", false, [](Page &p) { linked_with(p, ".card:not(.hot) span{font-weight:700}\n"); } },
	{ "a custom property declared on the cards", false, [](Page &p) { linked_with(p, ".card{--accent:#f0f;--gap:9px}\n"); } },
	{ "the same, with another value", false, [](Page &p) { linked_with(p, ".card{--accent:#0ff;--gap:1px}\n"); } },
	{ "the custom property rule removed", false, [](Page &p) { linked_with(p, ""); } },
	{ "a value in the page's theme <style>", false, [](Page &p) { edit_style_element(p, String(theme_css()).replace("--wide:90px", "--wide:60px")); } },
	{ "a rule of the page's base <style>", false, [](Page &p) {
		 Ref<HtmlElement> e = p.view->get_element_by_id("base");
		 e->set_text_content(page_css(60).replace(".card b{color:#eee}", ".card b{color:#e00}")); } },
	{ "a filler rule nothing matches", false, [](Page &p) {
		 Ref<HtmlElement> e = p.view->get_element_by_id("base");
		 e->set_text_content(page_css(60).replace(".card b{color:#eee}", ".card b{color:#e00}").replace(".k3 .c3{", ".k3 .c3{background:red;")); } },
	{ "a variable set at runtime", false, [](Page &) { set_accent(Color::html("#ff8800")); } },
	{ "the variable set again", false, [](Page &) { set_accent(Color::html("#3366ff")); } },
	{ "the variable cleared", false, [](Page &) { ThemeDB::get_singleton()->clear_style_variable("--accent"); } },
	{ "two sheets edited before one update", false, [](Page &p) {
		 linked_with(p, ".card i{color:#fa0}\n");
		 edit_style_element(p, String(theme_css()) + ".hot{--gap:2px}\n"); } },
	{ "the sheet edited twice before one update", false, [](Page &p) {
		 linked_with(p, ".card i{color:#f00}\n");
		 p.view->update_now();
		 linked_with(p, ".card i{color:#0f0}\n");
		 p.linked->set_source(linked_css(20, p.hot) + ".card i{color:#00f}\n"); } },
	{ "an @media rule added", true, [](Page &p) { linked_with(p, "@media (min-width: 500px){.card i{color:#0ff}}\n"); } },
	{ "a rule inside it", true, [](Page &p) { linked_with(p, "@media (min-width: 500px){.card i{color:#0f0;margin:1px}}\n"); } },
	{ "a nested rule", true, [](Page &p) { linked_with(p, ".card{color:#123; & b{color:#456}}\n"); } },
	{ "a scrollbar rule", true, [](Page &p) { linked_with(p, ".grid::-webkit-scrollbar{width:4px}\n"); } },
	{ "a string sheet added", true, [](Page &p) { p.view->add_stylesheet_string(".added{color:red} .card.hot i{margin-top:1px}"); } },
};

TEST_CASE("[HtmlUI][SheetEdit][SceneTree] an edit that restyles only what the changed rules reach gives the page the whole job gives") {
	Restore restore;
	VariableScope variables;
	PageSpec spec;
	spec.cards = 120;
	spec.filler = 60;
	spec.linked_filler = 20;
	Page incremental(spec, true);
	Page whole(spec, true);
	int edits_taken = 0;
	int whole_jobs = 0;
	for (const Edit &edit : EDITS) {
		const Counts a = step(incremental, [&]() { edit.apply(incremental); }, true);
		const Counts b = step(whole, [&]() { edit.apply(whole); }, false);
		INFO(String(edit.name).utf8().get_data());
		INFO(describe("incremental", a).utf8().get_data());
		INFO(describe("whole job", b).utf8().get_data());
		CHECK(b.edits == 0);
		CHECK(b.rebuilds >= 1);
		if (edit.whole_job) {
			CHECK(a.rebuilds == 1);
			whole_jobs++;
		} else if (a.edits == 1) {
			edits_taken++;
			CHECK(a.restyled <= b.restyled);
		}
		set_incremental(true);
		const String sa = snapshot(incremental.view);
		set_incremental(false);
		const String sb = snapshot(whole.view);
		CHECK(sa == sb);
	}
	// A change that quietly gives up (always the whole job) fails here: nearly every edit above is taken as an edit.
	CHECK(edits_taken >= 18);
	CHECK(whole_jobs == 5);
}

TEST_CASE("[HtmlUI][SheetEdit][SceneTree] sheets handed over again with the same @font-face rules register no face and measure nothing again") {
	Restore restore;
	Control *holder = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(holder);
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(800, 600));
	holder->add_child(view);
	const String face = "@font-face{font-family:SheetEditFace;src:url(thirdparty/fonts/Inter_Regular.woff2)}";
	view->load_html_string("<html><head><style>" + face + " body{font-family:SheetEditFace,sans-serif;margin:0}</style></head><body>" + cards_html(40) + "</body></html>");
	for (int i = 0; i < 6; i++) {
		view->update_now(); // (the face arrives, and the page is laid out for it)
	}
	const bool incremental = !want_old();
	set_incremental(incremental);
	// A sheet that comes is the whole job, which restyles every element (and lays the page out, whatever it says about fonts); the faces
	// are the ones the page has, and none is registered again for it.
	const uint32_t kept = uint32_t(view->get_update_stats()["font_faces_kept"]);
	view->add_stylesheet_string(".x{color:red}");
	view->update_now();
	CHECK(uint32_t(view->get_update_stats()["sheet_rebuilds"]) >= 2);
	CHECK(uint32_t(view->get_update_stats()["font_faces_kept"]) == kept + 1);
	// A face that changes (another file) is registered again.
	view->clear_stylesheet_strings();
	view->update_now();
	const uint32_t kept_before = uint32_t(view->get_update_stats()["font_faces_kept"]);
	Ref<HtmlElement> style = view->query_selector("style");
	REQUIRE(style.is_valid());
	style->set_text_content(String(face).replace("Inter_Regular", "Inter_Bold") + " body{font-family:SheetEditFace,sans-serif;margin:0}");
	view->update_now();
	CHECK(uint32_t(view->get_update_stats()["font_faces_kept"]) == kept_before);
	memdelete(holder);
}

// A Theme made of a style sheet resolves again at each change of a runtime variable. The sheet's text is not parsed again for it: only the
// rule the variable makes is.
TEST_CASE("[HtmlUI][SheetEdit] a variable set at runtime resolves a Theme's sheet without its text parsed again") {
	String css = ":root{--a:#ff0000;--b:#00ff00;--pad:4px} Label{color:var(--a)} Button{color:var(--b)}\n";
	for (int i = 0; i < 1500; i++) {
		css += vformat(".f%d .g%d{color:#%06x;margin:%dpx}\n", i, i % 3, (i * 40503) & 0xffffff, i % 7);
	}
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source(css);
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_stylesheet(sheet);
	uint64_t tokens[2] = { 0, 0 };
	Vector<Color> colors[2];
	for (int mode = 0; mode < 2; mode++) {
		ThemeStylesheet::merge_overrides_without_parse = mode == 0 && !want_old();
		theme->clear_stylesheet_variable_override("--a");
		theme->set_stylesheet_variable_override("--a", Color::html("#101010")); // (the first one is the one that makes the sheet's own resolve)
		const uint64_t before = css_work_snapshot().tokens_made;
		for (int i = 0; i < 6; i++) {
			theme->set_stylesheet_variable_override("--a", Color(0.1f * i, 0.2f, 0.3f));
			colors[mode].push_back(theme->get_color("font_color", "Label"));
		}
		tokens[mode] = css_work_snapshot().tokens_made - before;
	}
	ThemeStylesheet::merge_overrides_without_parse = true;
	CHECK(colors[0] == colors[1]); // the same items
	CHECK(Math::abs(colors[0][3].r - 0.3f) < 0.01f);
	CHECK(Math::abs(colors[0][3].g - 0.2f) < 0.01f);
	print_line(vformat("theme variable changes: tokens made, sheet and overrides parsed apart %d, parsed whole %d (6 changes of a sheet of 1,500 rules)", (int64_t)tokens[0], (int64_t)tokens[1]));
	CHECK(tokens[0] * 20 < tokens[1]); // (the overrides' own few tokens, six times)
}

// A value of the theme that moves reads the links to that variable, not every link of every object.
TEST_CASE("[HtmlUI][SheetEdit][SceneTree] a variable that moves reads only the properties linked to it") {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source(":root{--accent:#3366ff;--other:#00ff00}");
	Ref<Theme> project;
	project.instantiate();
	project->set_stylesheet(sheet);
	ThemeDB *db = ThemeDB::get_singleton();
	Ref<Theme> previous = db->get_project_theme();
	db->set_project_theme(project);
	Vector<Control *> accent_users, other_users;
	for (int i = 0; i < 100; i++) {
		Control *a = memnew(Control);
		Control *b = memnew(Control);
		SceneTree::get_singleton()->get_root()->add_child(a);
		SceneTree::get_singleton()->get_root()->add_child(b);
		CHECK(db->link_property(a, "modulate", "--accent"));
		CHECK(db->link_property(b, "modulate", "--other"));
		accent_users.push_back(a);
		other_users.push_back(b);
	}
	StylesheetLinks::read_only_moved_variable = !want_old();
	const uint64_t before = StylesheetLinks::get_links_read_for_test();
	db->set_style_variable("--accent", Color::html("#ff0000"));
	const uint64_t read = StylesheetLinks::get_links_read_for_test() - before;
	StylesheetLinks::read_only_moved_variable = true;
	print_line(vformat("a variable that moved, 100 properties linked to it and 100 to another: links read %d", (int64_t)read));
	CHECK(read == 100);
	CHECK(accent_users[0]->get_modulate().is_equal_approx(Color(1, 0, 0)));
	CHECK(other_users[0]->get_modulate().is_equal_approx(Color::html("#00ff00")));
	db->clear_style_variable("--accent");
	CHECK(accent_users[7]->get_modulate().is_equal_approx(Color::html("#3366ff"))); // the sheet's own again
	for (Control *c : accent_users) {
		memdelete(c);
	}
	for (Control *c : other_users) {
		memdelete(c);
	}
	db->set_project_theme(previous);
}

} // namespace TestHtmlUISheetEdits
