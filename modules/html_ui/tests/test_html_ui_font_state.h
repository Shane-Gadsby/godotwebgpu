/**************************************************************************/
/*  test_html_ui_font_state.h                                             */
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

#include "core/os/os.h"
#include "scene/gui/label.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_view.h"

// Controls made after HtmlViews (task 259). A Label or RichTextLabel made in a test case that is not tagged [SceneTree] crashes with
// SIGSEGV in ThemeContext::get_themes() whenever any test case ran before it, HtmlView or not: tests/test_main.cpp's
// test_case_end() finalises the ThemeDB after every case, and only a [SceneTree] case initialises it again, so the default theme
// context is null. A game never finalises its theme, so this cannot happen there. These tests are [SceneTree] and check what an
// HtmlView could leave behind for Controls: the theme's default font (HtmlView copies it when the platform's fonts are off), its
// fallback list and glyph caches, so a Control measures the same text after the pages as before them.

namespace TestHtmlUIFontState {

using namespace HtmlUI;

struct Measures {
	Size2 label;
	float rich = 0;
	Size2 emoji_label;
};

static Measures measure() {
	Window *root = SceneTree::get_singleton()->get_root();
	Label *label = memnew(Label);
	label->set_text("Hello, world: fonts after pages");
	root->add_child(label);
	Label *emoji = memnew(Label);
	emoji->set_text(String::chr(0x1F600) + String::chr(0x2764) + " ok");
	root->add_child(emoji);
	RichTextLabel *rich = memnew(RichTextLabel);
	rich->set_fit_content(true);
	rich->set_custom_minimum_size(Size2(200, 0));
	rich->set_text("[b]bold[/b] and [i]italic[/i] text that wraps over a few lines of a narrow label");
	root->add_child(rich);
	rich->set_size(Size2(200, 10));
	Measures m;
	m.label = label->get_combined_minimum_size();
	m.emoji_label = emoji->get_combined_minimum_size();
	m.rich = rich->get_content_height();
	root->remove_child(label);
	root->remove_child(emoji);
	root->remove_child(rich);
	memdelete(label);
	memdelete(emoji);
	memdelete(rich);
	return m;
}

static void run_page(bool p_system_fonts, bool p_in_tree) {
	const bool restore = HtmlView::is_system_fonts_enabled();
	HtmlView::set_system_fonts_enabled(p_system_fonts);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->load_html_string("<style>p{font:16px sans-serif}</style><p>Hello " + String::chr(0x1F600) + " <b>bold</b> " + String::chr(0x2764) + " world</p>");
	if (p_in_tree) {
		SceneTree::get_singleton()->get_root()->add_child(view);
	}
	view->update_now();
	if (p_in_tree) {
		SceneTree::get_singleton()->get_root()->remove_child(view);
	}
	memdelete(view);
	FontResolver::clear_font_faces();
	HtmlView::set_system_fonts_enabled(restore);
}

TEST_CASE("[HtmlUI][FontState][SceneTree] Labels and a RichTextLabel made after HtmlView pages measure as before them") {
	const Measures before = measure();
	CHECK(before.label.x > 0);
	CHECK(before.rich > 0);
	for (int round = 0; round < 3; round++) {
		run_page(false, round == 1); // the theme's default font is copied with the system fallback off
		run_page(true, round != 1);
		const Measures after = measure();
		CHECK(after.label == before.label);
		CHECK(after.emoji_label == before.emoji_label);
		CHECK(after.rich == before.rich);
	}
}

TEST_CASE("[HtmlUI][FontState][SceneTree] a Label made while an HtmlView page is alive and after it is freed") {
	HtmlView::set_system_fonts_enabled(false);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->load_html_string("<p>" + String::chr(0x1F600) + " text</p>");
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->update_now();
	Label *alive = memnew(Label);
	alive->set_text("with a page alive " + String::chr(0x1F600));
	SceneTree::get_singleton()->get_root()->add_child(alive);
	const Size2 s_alive = alive->get_combined_minimum_size();
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
	CHECK(alive->get_combined_minimum_size() == s_alive); // the page's font copies went, the Label's font is the theme's own
	alive->set_text("after it was freed " + String::chr(0x2764));
	CHECK(alive->get_combined_minimum_size().x > 0);
	SceneTree::get_singleton()->get_root()->remove_child(alive);
	memdelete(alive);
	FontResolver::clear_font_faces();
	HtmlView::set_system_fonts_enabled(true);
}

} // namespace TestHtmlUIFontState
