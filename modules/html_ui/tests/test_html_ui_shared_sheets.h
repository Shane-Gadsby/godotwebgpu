/**************************************************************************/
/*  test_html_ui_shared_sheets.h                                          */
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

#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

#include <functional>

// What views of one page share (task 524): a style sheet that is a file is checked and expanded once for every view that links it,
// and a view that grows or shrinks keeps its rule index unless a media query is in it.

namespace TestHtmlUISharedSheets {

using namespace HtmlUI;

// One view's style engine over a sheet it was given (the page is a few paragraphs).
struct View {
	Dom dom;
	StyleEngine engine;
	StyleResult result;

	View(const CssStyleSheetData &p_sheet, const Vector2 &p_size) {
		html_parse_document("<html><body><div id='d'><p id='p' class='a'>x</p><p id='q'>y</p></div></body></html>", dom);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &p_sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
		resize(p_size);
	}

	void resize(const Vector2 &p_size) {
		MediaEnvironment env;
		env.viewport_size = p_size;
		engine.set_environment(env);
	}

	void update(bool p_full = true) {
		engine.update(dom, result, p_full);
	}

	const ComputedStyle *style(const char *p_id) {
		return result.get(dom, dom.get_element_by_id(p_id));
	}
};

static const char *FILE_CSS =
		"p { color: #123456; margin: 3px 5px; padding-left: 9px !important; --gap: 4px; border: 2px solid #abcdef }\n"
		".a { width: 40cqw; color: #654321 }\n"
		"#q { height: calc(10px + 2vh); color: var(--missing, #0f0) }\n"
		"div > p:first-child { margin-top: 11px }\n"
		"p { bogus: nonsense; color: not-a-colour }\n";

static Ref<CssStyleSheet> file_sheet(const String &p_path, const String &p_css) {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_path_cache(p_path);
	sheet->set_source(p_css);
	return sheet;
}

static String diff_views(View &p_a, View &p_b) {
	for (const char *id : { "d", "p", "q" }) {
		const ComputedStyle *a = p_a.style(id);
		const ComputedStyle *b = p_b.style(id);
		if (!a || !b) {
			return String("no style for #") + id;
		}
		if (css_diff_styles(*a, *b) != 0) {
			return vformat("#%s: css_diff_styles %d", id, (int)css_diff_styles(*a, *b));
		}
	}
	return String();
}

TEST_CASE("[HtmlUI][SharedSheets] a second view of a style sheet file takes its expansion and computes the same styles") {
	Ref<CssStyleSheet> sheet = file_sheet("res://shared_sheets_a.css", FILE_CSS);
	// The same text with no path: nothing of it can be shared, each rule is expanded by the view itself.
	Ref<CssStyleSheet> inline_sheet = file_sheet(String(), FILE_CSS);

	// (the views register their own rules here: with the index shared, the second view would take the whole index and expand nothing)
	const uint64_t hits_before = StyleEngine::get_shared_expansion_hits_for_test();
	View first(sheet->get_data(), Vector2(1280, 720));
	first.engine.set_author_index_shared_for_test(false);
	first.update();
	CHECK_MESSAGE(StyleEngine::get_shared_expansion_hits_for_test() == hits_before, "the first view made the expansion itself");
	View second(sheet->get_data(), Vector2(1280, 720));
	second.engine.set_author_index_shared_for_test(false);
	second.update();
	CHECK_MESSAGE(StyleEngine::get_shared_expansion_hits_for_test() > hits_before, "the second view took it from the first");
	const uint64_t after_second = StyleEngine::get_shared_expansion_hits_for_test();
	View own(inline_sheet->get_data(), Vector2(1280, 720));
	own.update();
	CHECK_MESSAGE(StyleEngine::get_shared_expansion_hits_for_test() == after_second, "a sheet with no file shares nothing");

	CHECK_MESSAGE(diff_views(first, second).is_empty(), "shared: ", diff_views(first, second));
	CHECK_MESSAGE(diff_views(first, own).is_empty(), "own: ", diff_views(first, own));
	const ComputedStyle *p = second.style("p");
	REQUIRE(p);
	CHECK_MESSAGE(p->color.to_html(false) == "654321", "a later rule wins as it did: ", p->color.to_html(false));
	CHECK_MESSAGE(second.style("q")->color.to_html(false) == "00ff00", "var() with a fallback still works from a shared expansion");
}

TEST_CASE("[HtmlUI][SharedSheets] a sheet that is parsed again is expanded again") {
	Ref<CssStyleSheet> sheet = file_sheet("res://shared_sheets_b.css", "p { color: #111111 }");
	View first(sheet->get_data(), Vector2(800, 600));
	first.update();
	sheet->set_source("p { color: #222222; margin: 4px }");
	View second(sheet->get_data(), Vector2(800, 600));
	second.update();
	CHECK_MESSAGE(second.style("p")->color.to_html(false) == "222222", "the new rules, not the old expansion: ", second.style("p")->color.to_html(false));
	View third(sheet->get_data(), Vector2(800, 600));
	third.update();
	CHECK(css_diff_styles(*second.style("p"), *third.style("p")) == 0);
	sheet->set_source("p { color: #333333 }");
	View fourth(sheet->get_data(), Vector2(800, 600));
	fourth.update();
	CHECK_MESSAGE(fourth.style("p")->color.to_html(false) == "333333", "and again: ", fourth.style("p")->color.to_html(false));
}

TEST_CASE("[HtmlUI][SharedSheets] a view that only changes size keeps its rule index unless a media query is in it") {
	// Values that read the viewport (vh, vw) are computed per element, so the index is still good when the size moves.
	Ref<CssStyleSheet> plain = file_sheet("res://shared_sheets_c.css", "#q { height: 50vh; width: calc(10vw + 1px) } p { color: #123456 }");
	View a(plain->get_data(), Vector2(1280, 720));
	a.update();
	CHECK(a.engine.get_index_build_count_for_test() == 1);
	a.resize(Vector2(640, 360));
	a.update(false);
	CHECK_MESSAGE(a.engine.get_index_build_count_for_test() == 1, "a resize built the index again: ", a.engine.get_index_build_count_for_test());
	// ... and it restyled: the height comes from the new size.
	View fresh(plain->get_data(), Vector2(640, 360));
	fresh.update();
	CHECK_MESSAGE(css_diff_styles(*a.style("q"), *fresh.style("q")) == 0, "the resized view styles like one made at that size");

	// A media query on the width is evaluated when the index is built: a resize past it must build it again.
	Ref<CssStyleSheet> media = file_sheet("res://shared_sheets_d.css", "p { color: #111111 } @media (min-width: 1000px) { p { color: #222222 } }");
	View b(media->get_data(), Vector2(1280, 720));
	b.update();
	CHECK_MESSAGE(b.style("p")->color.to_html(false) == "222222", "wide: ", b.style("p")->color.to_html(false));
	b.resize(Vector2(640, 360));
	b.update(false);
	CHECK_MESSAGE(b.style("p")->color.to_html(false) == "111111", "narrow: ", b.style("p")->color.to_html(false));
	CHECK_MESSAGE(b.engine.get_index_build_count_for_test() == 2, "the media query built the index again: ", b.engine.get_index_build_count_for_test());
}

// ---- The index of a page's sheets (task 564): views that link the same files read one index ----

// A page that wants the index to do its work: a descendant rule, a state rule, :has(), a pseudo-element, a structural pseudo-class, a
// keyframes rule, a font face and a registered property.
static const char *PAGE_HTML = "<html><body><div id='d'><p id='p' class='a'>x</p><p id='q'>y</p><p id='r' class='a'>z</p></div><div id='e'><span id='s'>w</span></div></body></html>";
static const char *PAGE_CSS =
		"p { color: #123456; margin: 3px 5px; --gap: 4px }\n"
		".on p { color: #aa0000 }\n"
		"#d:hover > p { color: #00aa00; padding-top: 6px }\n"
		"#e:has(.flag) { padding-top: 11px }\n"
		"#e:is(:hover) span { padding-left: 9px }\n"
		"p::before { content: \"x\"; color: #ff00ff }\n"
		"p:nth-child(2) { margin-left: 7px }\n"
		"p:nth-last-child(1) { margin-right: 8px }\n"
		".a { width: 40px; animation: k 1s linear }\n"
		"span { color: var(--gap, #010203) !important }\n"
		"@keyframes k { from { opacity: 0 } to { opacity: 1 } }\n"
		"@font-face { font-family: \"Face\"; src: url(\"face.ttf\") }\n"
		"@property --size { syntax: \"<length>\"; inherits: false; initial-value: 5px }\n";

struct Page {
	Dom dom;
	StyleEngine engine;
	StyleResult result;

	Page(const Vector<const CssStyleSheetData *> &p_sheets, bool p_shared = true, const char *p_html = PAGE_HTML) {
		html_parse_document(p_html, dom);
		Vector<StyleSheetEntry> entries;
		for (const CssStyleSheetData *d : p_sheets) {
			StyleSheetEntry e;
			e.sheet = d;
			entries.push_back(e);
		}
		engine.set_sheets(entries);
		engine.set_author_index_shared_for_test(p_shared);
		MediaEnvironment env;
		env.viewport_size = Vector2(800, 600);
		engine.set_environment(env);
	}

	void update(bool p_full = true) {
		engine.update(dom, result, p_full);
	}

	NodeId id(const char *p_id) {
		return dom.get_element_by_id(p_id);
	}

	const ComputedStyle *style(const char *p_id) {
		return result.get(dom, id(p_id));
	}
};

static const char *PAGE_IDS[] = { "d", "p", "q", "r", "e", "s" };

// Every element's style, and the rules that match each, as one string per page, so two pages are the same when the strings are.
static String describe(Page &p_page) {
	String out;
	for (const char *id : PAGE_IDS) {
		const ComputedStyle *s = p_page.style(id);
		out += String(id) + ": ";
		if (!s) {
			out += "none\n";
			continue;
		}
		out += s->color.to_html(true) + " w" + String::num(s->width.px) + " p" + String::num(s->padding[0].px) + "/" + String::num(s->padding[3].px) + " m" + String::num(s->margin[0].px) + "/" + String::num(s->margin[1].px) + "/" + String::num(s->margin[2].px) + "/" + String::num(s->margin[3].px) + " ";
		for (const MatchedRule &m : p_page.engine.get_matched_rules(p_page.dom, p_page.id(id))) {
			out += itos(m.rule_index) + (m.origin == ORIGIN_USER_AGENT ? "u" : "a") + ",";
		}
		out += "\n";
	}
	return out;
}

static Ref<CssStyleSheet> page_sheet(const String &p_name) {
	return file_sheet("res://shared_index_" + p_name + ".css", PAGE_CSS);
}

TEST_CASE("[HtmlUI][SharedSheets] views that link the same sheet files read one index") {
	Ref<CssStyleSheet> theme = file_sheet("res://shared_index_theme.css", "html { --gap: 5px } p { color: #123456 }");
	Ref<CssStyleSheet> page = page_sheet("a");
	Ref<CssStyleSheet> other = page_sheet("b"); // the same text in another file: another index
	const uint64_t builds = StyleEngine::get_shared_index_builds_for_test();
	const uint64_t hits = StyleEngine::get_shared_index_hits_for_test();

	Page first({ &theme->get_data(), &page->get_data() });
	first.update();
	CHECK_MESSAGE(first.engine.get_shared_index_for_test() != nullptr, "the first view keeps what it indexed for the next");
	CHECK(StyleEngine::get_shared_index_builds_for_test() == builds + 1);
	CHECK(StyleEngine::get_shared_index_hits_for_test() == hits);

	Page second({ &theme->get_data(), &page->get_data() });
	second.update();
	CHECK_MESSAGE(second.engine.get_shared_index_for_test() == first.engine.get_shared_index_for_test(), "the second view reads the first one's index");
	CHECK(StyleEngine::get_shared_index_hits_for_test() == hits + 1);
	CHECK_MESSAGE(StyleEngine::get_shared_index_builds_for_test() == builds + 1, "and made none");
	CHECK_MESSAGE(second.engine.get_own_rule_count_for_test() == first.engine.get_own_rule_count_for_test(), "it counts the same rules");
	CHECK_MESSAGE(second.engine.get_own_rule_count_for_test() > 5, "(they are there)");

	// The same sheets in another order, another sheet, or the other mode, are another index.
	Page reversed({ &page->get_data(), &theme->get_data() });
	reversed.update();
	CHECK_MESSAGE(reversed.engine.get_shared_index_for_test() != first.engine.get_shared_index_for_test(), "the order of the sheets is part of the key");
	Page elsewhere({ &theme->get_data(), &other->get_data() });
	elsewhere.update();
	CHECK_MESSAGE(elsewhere.engine.get_shared_index_for_test() != first.engine.get_shared_index_for_test(), "another file is another index");
	CHECK(elsewhere.engine.get_shared_index_for_test() != nullptr);
	Page alone({ &theme->get_data() });
	alone.update();
	CHECK_MESSAGE(alone.engine.get_shared_index_for_test() != first.engine.get_shared_index_for_test(), "fewer sheets is another index");

	// What cannot be shared is not: a sheet with no file, and a sheet with a media query (the index depends on the size).
	Ref<CssStyleSheet> inline_sheet = file_sheet(String(), PAGE_CSS);
	Page own({ &inline_sheet->get_data() });
	own.update();
	CHECK_MESSAGE(own.engine.get_shared_index_for_test() == nullptr, "a sheet with no file is the view's own");
	Ref<CssStyleSheet> media = file_sheet("res://shared_index_media.css", "p { color: #111111 } @media (min-width: 1000px) { p { color: #222222 } }");
	Page sized({ &media->get_data() });
	sized.update();
	CHECK_MESSAGE(sized.engine.get_shared_index_for_test() == nullptr, "a sheet with a media query is the view's own");
	Page sized_again({ &media->get_data() });
	sized_again.update();
	CHECK(sized_again.engine.get_shared_index_for_test() == nullptr);
	Page unshared({ &theme->get_data(), &page->get_data() }, false);
	unshared.update();
	CHECK_MESSAGE(unshared.engine.get_shared_index_for_test() == nullptr, "and a view told not to share keeps its own");
}

TEST_CASE("[HtmlUI][SharedSheets] a sheet that changes is not served from the index made of its old text") {
	Ref<CssStyleSheet> sheet = file_sheet("res://shared_index_stale.css", "p { color: #111111 }");
	Page first({ &sheet->get_data() });
	first.update();
	Page second({ &sheet->get_data() });
	second.update();
	const void *old_index = first.engine.get_shared_index_for_test();
	REQUIRE(old_index != nullptr);
	CHECK(second.engine.get_shared_index_for_test() == old_index);

	// The sheet is parsed again (a hot reload): a view made now gets the new rules, from an index of their own.
	sheet->set_source("p { color: #222222; margin: 4px }");
	Page third({ &sheet->get_data() });
	third.update();
	CHECK_MESSAGE(third.style("p")->color.to_html(false) == "222222", "the new rules, not the old index: ", third.style("p")->color.to_html(false));
	CHECK(third.engine.get_shared_index_for_test() != old_index);
	CHECK(third.engine.get_shared_index_for_test() != nullptr);

	// A view that read the old index and is told its sheets changed (as a view is when its sheet emits `changed`) takes the new one.
	Vector<StyleSheetEntry> entries;
	StyleSheetEntry e;
	e.sheet = &sheet->get_data();
	entries.push_back(e);
	first.engine.set_sheets(entries);
	first.update();
	CHECK_MESSAGE(first.style("p")->color.to_html(false) == "222222", "the view that held the old index: ", first.style("p")->color.to_html(false));
	CHECK(first.engine.get_shared_index_for_test() == third.engine.get_shared_index_for_test());
	// ... and one that was not told keeps the styles it computed until it is, but is not on the old index any more (the edit freed the
	// rules that index points into: the engine drops that sheet, and reads nothing from the old index) and not on the new one either.
	CHECK(second.style("p")->color.to_html(false) == "111111");
	CHECK(second.engine.get_own_rule_count_for_test() == 0); // (reading the index drops the edited sheet; the old index may be freed and its address used again, so the pointer says nothing)
	CHECK(second.engine.get_shared_index_for_test() != first.engine.get_shared_index_for_test());

	// Another edit, and again.
	sheet->set_source("p { color: #333333 }");
	Page fourth({ &sheet->get_data() });
	fourth.update();
	CHECK_MESSAGE(fourth.style("p")->color.to_html(false) == "333333", "and again: ", fourth.style("p")->color.to_html(false));
	CHECK(fourth.engine.get_shared_index_for_test() != third.engine.get_shared_index_for_test());

	// A sheet that is gone takes its index with it: another sheet of the same path and text is indexed again.
	const uint64_t builds = StyleEngine::get_shared_index_builds_for_test();
	const uint32_t cached = StyleEngine::get_shared_index_count_for_test();
	{
		Ref<CssStyleSheet> temporary = file_sheet("res://shared_index_gone.css", "p { color: #444444 }");
		Page a({ &temporary->get_data() });
		a.update();
		CHECK(StyleEngine::get_shared_index_builds_for_test() == builds + 1);
		CHECK(StyleEngine::get_shared_index_count_for_test() == cached + 1);
	}
	CHECK_MESSAGE(StyleEngine::get_shared_index_count_for_test() == cached, "the cache let go of the index of the sheet that died");
	Ref<CssStyleSheet> again = file_sheet("res://shared_index_gone.css", "p { color: #444444 }");
	Page b({ &again->get_data() });
	b.update();
	CHECK_MESSAGE(StyleEngine::get_shared_index_builds_for_test() == builds + 2, "the dead sheet's index was not found for the new one");
	CHECK(b.style("p")->color.to_html(false) == "444444");
}

TEST_CASE("[HtmlUI][SharedSheets] a style from the shared index is the style from the view's own index, before and after changes") {
	Ref<CssStyleSheet> theme = file_sheet("res://shared_index_same_theme.css", "html { --gap: 5px } p { margin-bottom: 2px }");
	Ref<CssStyleSheet> page = file_sheet("res://shared_index_same.css", PAGE_CSS);
	const Vector<const CssStyleSheetData *> sheets = { &theme->get_data(), &page->get_data() };
	Page maker(sheets); // (makes the index the others read)
	maker.update();
	Page shared(sheets);
	Page own(sheets, false);
	shared.update();
	own.update();
	REQUIRE(shared.engine.get_shared_index_for_test() == maker.engine.get_shared_index_for_test());
	REQUIRE(shared.engine.get_shared_index_for_test() != nullptr);
	REQUIRE(own.engine.get_shared_index_for_test() == nullptr);
	String expect = describe(own);
	CHECK_MESSAGE(describe(shared) == expect, "first style:\nshared\n", describe(shared), "own\n", expect);
	CHECK_MESSAGE(expect.contains("p: 123456ff"), expect);
	CHECK(shared.engine.find_keyframes(StringName("k")) != nullptr);
	CHECK(shared.engine.find_keyframes(StringName("k")) == own.engine.find_keyframes(StringName("k")));
	CHECK(shared.engine.get_font_face_rules().size() == 1);
	CHECK(shared.engine.get_font_face_rules() == own.engine.get_font_face_rules());

	// What the invalidation tables decide: a class that a descendant rule reads, a state, a class a :has() reads, a sibling's removal.
	const Vector<std::function<void(Page &)>> edits = {
		[](Page &p) { p.dom.set_attribute(p.id("d"), "class", "on"); },
		[](Page &p) { p.dom.set_state(p.id("d"), STATE_HOVER, true); },
		[](Page &p) { p.dom.set_attribute(p.id("s"), "class", "flag"); },
		[](Page &p) { p.dom.set_state(p.id("e"), STATE_HOVER, true); },
		[](Page &p) { p.dom.set_attribute(p.id("q"), "class", "a"); },
		[](Page &p) { p.dom.set_attribute(p.id("d"), "class", ""); p.dom.set_state(p.id("d"), STATE_HOVER, false); },
		[](Page &p) { p.dom.remove_child(p.id("r")); },
	};
	for (int i = 0; i < edits.size(); i++) {
		edits[i](shared);
		edits[i](own);
		shared.update(false);
		own.update(false);
		const String a = describe(shared), b = describe(own);
		CHECK_MESSAGE(a == b, "after edit ", i, ":\nshared\n", a, "own\n", b);
	}
	// The same page restyled in full gives the same answer as the incremental one.
	shared.update(true);
	CHECK(describe(shared) == describe(own));
}

// Task 923: the sheets views make from text (<style>, add_stylesheet_string()) are parsed once for every view with the same text,
// and indexed once. An edit gives the edited sheet a parse of its own.

struct Card {
	Control *holder = nullptr;
	HtmlView *view = nullptr;

	Card(const String &p_css, const String &p_string_css) {
		holder = memnew(Control);
		SceneTree::get_singleton()->get_root()->add_child(holder);
		view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(200, 120));
		holder->add_child(view);
		view->add_stylesheet_string(p_string_css);
		view->load_html_string("<html><head>" + p_css + "</head><body><div class='card' id='card'><div class='name'>Unit</div></div></body></html>");
		view->update_now();
	}
	~Card() {
		memdelete(holder);
	}
	String snapshot() {
		view->update_now();
		String out = JSON::stringify(view->dump_layout(), "", true);
		TypedArray<HtmlElement> all = view->query_selector_all("*");
		for (int i = 0; i < all.size(); i++) {
			out += "\n" + JSON::stringify(view->get_computed_styles(all[i]), "", true);
		}
		return out;
	}
	void set_style_text(const String &p_css) {
		Ref<HtmlElement> e = view->query_selector("style");
		REQUIRE(e.is_valid());
		e->set_text_content(p_css);
		view->update_now();
	}
};

static const char *CARD_CSS = ".card { width: 90px; padding: 4px; background: #246 } .name { color: #eee }";
static const char *CARD_STRING_CSS = ".card { border: 2px solid #fff }";

TEST_CASE("[HtmlUI][SharedSheets][SceneTree] views with the same style text parse and index it once, and an edit stays in its view") {
	const String style = String("<style>") + CARD_CSS + "</style>";
	const uint64_t parses_before = CssStyleSheet::get_parse_count_for_test();
	Card *first = memnew(Card(style, CARD_STRING_CSS));
	const uint64_t parses_first = CssStyleSheet::get_parse_count_for_test() - parses_before;
	const uint64_t builds = StyleEngine::get_shared_index_builds_for_test();
	const uint64_t hits = StyleEngine::get_shared_index_hits_for_test();
	const uint64_t parses_after_first = CssStyleSheet::get_parse_count_for_test();
	Card *second = memnew(Card(style, CARD_STRING_CSS));
	CHECK(parses_first >= 2);
	CHECK_MESSAGE(CssStyleSheet::get_parse_count_for_test() == parses_after_first, "the second view parses nothing");
	CHECK_MESSAGE(StyleEngine::get_shared_index_hits_for_test() == hits + 1, "and reads the first one's index");
	CHECK(StyleEngine::get_shared_index_builds_for_test() == builds);
	const String original = first->snapshot();
	CHECK(second->snapshot() == original);

	const uint32_t edits = first->view->get_update_stats()["sheet_edits"];
	first->set_style_text(".card { width: 150px; padding: 4px; background: #246 } .name { color: #f00 }");
	const String edited = first->snapshot();
	CHECK(edited != original);
	CHECK_MESSAGE(uint32_t(first->view->get_update_stats()["sheet_edits"]) == edits + 1, "the edit restyles what it reaches, as for a sheet of one view's own");
	// The other view restyles everything and is still what it was.
	second->view->add_stylesheet_string(".nothing { color: red }");
	CHECK(second->snapshot() == original);

	// A view made with the edited text is the edited view, and the one that lent the first parse may go.
	memdelete(first);
	second->set_style_text(".card { width: 150px; padding: 4px; background: #246 } .name { color: #f00 }");
	Card third(style, CARD_STRING_CSS);
	CHECK(third.snapshot() == original);
	memdelete(second);
	third.view->add_stylesheet_string(".nothing { color: red }");
	CHECK(third.snapshot() == original);
}

TEST_CASE("[HtmlUI][SharedSheets][SceneTree] two equal style elements of one view are two sheets") {
	const String style = "<style>.card { width: 90px }</style>";
	Card card(style + style, String());
	const Array sheets = card.view->get_sheet_list();
	Vector<int> style_indices;
	for (int i = 0; i < sheets.size(); i++) {
		const Dictionary d = sheets[i];
		if (String(d["kind"]) == "style" && int(d["style_index"]) >= 0) {
			style_indices.push_back(d["style_index"]);
		}
	}
	CHECK(style_indices == Vector<int>({ 0, 1 }));
	TypedArray<HtmlElement> styles = card.view->query_selector_all("style");
	REQUIRE(styles.size() == 2);
	Ref<HtmlElement> second_style = styles[1];
	second_style->set_text_content(".card { width: 120px }");
	card.view->update_now();
	Ref<HtmlElement> box = card.view->get_element_by_id("card");
	CHECK(String(card.view->get_computed_styles(box)["width"]) == "120px");
}

TEST_CASE("[HtmlUI][SharedSheets] a shared text resolves its url() against each page") {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_limits(Limits::from_project_settings());
	sheet->set_source("#d { background-image: url(a.png) }");
	String seen[2];
	LocalVector<View *> views;
	const char *pages[2] = { "res://one/page.html", "res://two/page.html" };
	for (int i = 0; i < 2; i++) {
		View *v = memnew(View(sheet->get_data(), Vector2(100, 100)));
		v->engine.set_document_base_path(pages[i]);
		v->update();
		seen[i] = v->engine.get_computed_value_text(v->dom, v->result, v->dom.get_element_by_id("d"), "background-image");
		views.push_back(v);
	}
	CHECK(seen[0].contains("res://one/a.png"));
	CHECK(seen[1].contains("res://two/a.png"));
	// The first goes: the second's index keeps nothing of it.
	memdelete(views[0]);
	views[1]->update(true);
	CHECK(views[1]->engine.get_computed_value_text(views[1]->dom, views[1]->result, views[1]->dom.get_element_by_id("d"), "background-image").contains("res://two/a.png"));
	memdelete(views[1]);
}

} // namespace TestHtmlUISharedSheets
