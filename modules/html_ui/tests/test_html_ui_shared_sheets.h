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

	const uint64_t hits_before = StyleEngine::get_shared_expansion_hits_for_test();
	View first(sheet->get_data(), Vector2(1280, 720));
	first.update();
	CHECK_MESSAGE(StyleEngine::get_shared_expansion_hits_for_test() == hits_before, "the first view made the expansion itself");
	View second(sheet->get_data(), Vector2(1280, 720));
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

} // namespace TestHtmlUISharedSheets
