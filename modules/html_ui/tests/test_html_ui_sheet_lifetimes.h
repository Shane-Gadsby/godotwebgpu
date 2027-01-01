/**************************************************************************/
/*  test_html_ui_sheet_lifetimes.h                                        */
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

#include "core/input/input_event.h"
#include "core/math/random_pcg.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 934: the lifetimes of the sheets views share (task 923) and of the sheets a view's rules point into. Most of what these
// look for is a read of freed memory, which only a sanitiser build (use_asan=yes) reports.

namespace TestHtmlUISheetLifetimes {

using namespace HtmlUI;

static const char *TEXTS[4] = {
	".card { width: 100px; color: var(--theme-font-color, red) } .name { font-weight: bold } :root { --a: 1px }",
	".card { width: 120px; background: url(a.png) } .card:hover { color: blue } @keyframes k { to { opacity: 0 } }",
	"@font-face { font-family: f; src: url(f.woff) } .name::before { content: '>' } [data-v] .card { color: green }",
	"@media (min-width: 10px) { .card { height: 30px } } .card:has(.name) { margin: 2px } .card:focus-within .name { top: 1px }",
};

static const char *PAGE = "<html><head><style id='s'>.card { padding: 1px } .name { color: var(--a) }</style></head><body><div class='card' id='card'><span class='name' id='name'>n</span></div></body></html>";

static HtmlView *make_view() {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(200, 100));
	SceneTree::get_singleton()->get_root()->add_child(view);
	return view;
}

static Ref<CssStyleSheet> make_sheet(int p_text) {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source(TEXTS[p_text]);
	return sheet;
}

static TypedArray<CssStyleSheet> one_sheet(const Ref<CssStyleSheet> &p_sheet) {
	TypedArray<CssStyleSheet> sheets;
	sheets.push_back(p_sheet);
	return sheets;
}

// Reads what the view answers from the sheets it last took, without an update first.
static void read_sheets(HtmlView *p_view) {
	p_view->get_theme_variants();
	Vector<StylesheetFontFace> faces;
	p_view->collect_font_faces(faces);
}

TEST_CASE("[HtmlUI][SheetLifetimes][SceneTree] a sheet taken from a view is not read after it is freed") {
	HtmlView *view = make_view();
	view->load_html_string(PAGE);
	view->set_stylesheets(one_sheet(make_sheet(2))); // only the view holds it
	view->update_now();

	SUBCASE("stylesheets replaced") {
		view->set_stylesheets(TypedArray<CssStyleSheet>());
		read_sheets(view);
	}
	SUBCASE("string sheets cleared") {
		view->add_stylesheet_string(TEXTS[0]);
		view->update_now();
		view->clear_stylesheet_strings();
		read_sheets(view);
	}
	SUBCASE("the page loaded again") {
		view->load_html_string(PAGE);
		read_sheets(view);
	}
	view->update_now();
	CHECK(view->get_element_by_id("card").is_valid());
	memdelete(view);
}

TEST_CASE("[HtmlUI][SheetLifetimes][SceneTree] sheets shared, edited, dropped and views freed in any order") {
	RandomPCG rng(934);
	const auto pick = [&](int p_count) { return int(rng.rand() % uint32_t(p_count)); };
	LocalVector<HtmlView *> views;
	Ref<CssStyleSheet> linked[3];
	for (int i = 0; i < 3; i++) {
		linked[i] = make_sheet(i);
	}
	for (int step = 0; step < 6000; step++) {
		if (views.size() < 2 || (views.size() < 8 && pick(12) == 0)) {
			HtmlView *view = make_view();
			view->load_html_string(PAGE);
			if (pick(2) == 0) {
				view->add_stylesheet_string(TEXTS[pick(4)]);
			}
			view->update_now();
			views.push_back(view);
		}
		const int at = pick(views.size());
		HtmlView *view = views[at];
		switch (pick(17)) {
			case 0: {
				memdelete(view);
				views.remove_at_unordered(at);
				continue;
			}
			case 1: {
				view->add_stylesheet_string(TEXTS[pick(4)]);
			} break;
			case 2: {
				view->clear_stylesheet_strings();
			} break;
			case 3: {
				TypedArray<CssStyleSheet> sheets;
				for (int i = 0, n = pick(3); i < n; i++) {
					sheets.push_back(linked[pick(3)]);
				}
				view->set_stylesheets(sheets);
			} break;
			case 4: {
				const int i = pick(3);
				linked[i]->set_source(TEXTS[pick(4)]);
			} break;
			case 5: {
				linked[pick(3)] = make_sheet(pick(4));
			} break;
			case 6: {
				Ref<HtmlElement> style = view->get_element_by_id("s");
				if (style.is_valid()) {
					style->set_text_content(TEXTS[pick(4)]);
				}
			} break;
			case 7: {
				view->load_html_string(PAGE);
			} break;
			case 8: {
				read_sheets(view);
			} break;
			case 9: {
				view->get_sheet_list();
			} break;
			case 10: {
				Ref<HtmlElement> card = view->get_element_by_id("card");
				if (card.is_valid()) {
					card->get_computed_styles();
					view->get_matched_declarations(card);
				}
			} break;
			case 11: {
				Ref<HtmlElement> name = view->get_element_by_id("name");
				if (name.is_valid()) {
					name->set_attribute("class", pick(2) == 0 ? "name" : "card");
				}
			} break;
			case 12: { // edited twice before anyone looks
				const int i = pick(3);
				linked[i]->set_source(TEXTS[pick(4)]);
				linked[i]->set_source(TEXTS[pick(4)]);
			}
				[[fallthrough]];
			case 13: { // what the pointer and the focus change is told to the rules the view last took
				Ref<InputEventMouseMotion> motion;
				motion.instantiate();
				motion->set_position(Vector2(pick(60), pick(30)));
				motion->set_global_position(motion->get_position());
				view->get_viewport()->push_input(motion);
			} break;
			case 14: {
				Ref<HtmlElement> name = view->get_element_by_id("name");
				if (name.is_valid()) {
					name->set_attribute("tabindex", "0");
					name->focus();
				}
			} break;
			default: {
				view->update_now();
			} break;
		}
		if (pick(3) == 0) {
			views[pick(views.size())]->update_now();
		}
	}
	while (!views.is_empty()) {
		const int at = pick(views.size());
		memdelete(views[at]);
		views.remove_at_unordered(at);
	}
}

} // namespace TestHtmlUISheetLifetimes
