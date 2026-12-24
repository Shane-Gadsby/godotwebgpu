/**************************************************************************/
/*  test_html_ui_font_faces.h                                             */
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

#pragma once

#include "core/object/object.h"
#include "core/os/os.h"
#include "scene/resources/font.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_view.h"

// Task 505 (and 509): a view that registers the @font-face rules another view registered already must not throw away what the other
// views resolved from them. Every new view of a page with @font-face rules used to empty the global font caches, so each of Tuckr's
// ghosts (a two element page made every 100 ms) cost every view a font lookup again (fontconfig for the generic families), and a
// long-lived view that laid out its text next made new font objects and kept the old ones.

namespace TestHtmlUIFontFaces {

using namespace HtmlUI;

static const char *FACE_PATH = "res://modules/html_ui/tests/pixel/fonts/Inter_Regular.woff2";

// The font a page's @font-face names, in the resource cache under its path as a game that loaded it already has it (the views take
// it from there at once; a file they have to read on a worker arrives a frame later).
static Ref<FontFile> held_face() {
	Ref<FontFile> f;
	f.instantiate();
	REQUIRE_MESSAGE(f->load_dynamic_font(FACE_PATH) == OK, "cannot load the test font");
	f->set_path(FACE_PATH, true);
	return f;
}

static String page(const String &p_text) {
	return String("<style>@font-face{font-family:Ghost;src:url(") + FACE_PATH + ")}body{margin:0;font-family:Ghost,sans-serif}</style><p id='t'>" + p_text + "</p>";
}

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 100));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static ComputedStyle ghost_style() {
	ComputedStyle s;
	s.font_family.push_back("Ghost");
	s.font_family.push_back("sans-serif");
	return s;
}

TEST_CASE("[HtmlUI][FontFaces] registering the same faces again keeps what was resolved from them; a different list does not") {
	FontResolver::clear_font_faces(true);
	Ref<FontFile> a = held_face();
	Ref<FontFile> b = held_face();
	const ComputedStyle s = ghost_style();

	FontResolver::register_font_face("Ghost", 400, FONT_STYLE_NORMAL, a);
	const Ref<Font> first = FontResolver::resolve(s);
	REQUIRE(first.is_valid());

	// What every new view does: clear, then register its rules.
	FontResolver::clear_font_faces();
	FontResolver::register_font_face("Ghost", 400, FONT_STYLE_NORMAL, a);
	CHECK(FontResolver::resolve(s) == first);

	// The same face with another weight, or another font file, is a different list.
	FontResolver::clear_font_faces();
	FontResolver::register_font_face("Ghost", 700, FONT_STYLE_NORMAL, a);
	CHECK(FontResolver::resolve(s) != first);
	FontResolver::clear_font_faces();
	FontResolver::register_font_face("Ghost", 700, FONT_STYLE_NORMAL, a);
	const Ref<Font> second = FontResolver::resolve(s);
	FontResolver::clear_font_faces();
	FontResolver::register_font_face("Ghost", 700, FONT_STYLE_NORMAL, b);
	CHECK(FontResolver::resolve(s) != second);

	// A face that is not registered again is gone, and so is what was resolved with it.
	const Ref<Font> with_b = FontResolver::resolve(s);
	FontResolver::clear_font_faces();
	CHECK(FontResolver::resolve(s) != with_b);

	// A list that stops short, or has more, is a different one.
	FontResolver::register_font_face("Ghost", 400, FONT_STYLE_NORMAL, a);
	FontResolver::register_font_face("Ghost", 700, FONT_STYLE_NORMAL, a);
	const Ref<Font> two = FontResolver::resolve(s);
	FontResolver::clear_font_faces();
	FontResolver::register_font_face("Ghost", 400, FONT_STYLE_NORMAL, a);
	CHECK(FontResolver::resolve(s) != two);
	FontResolver::clear_font_faces();
	FontResolver::register_font_face("Ghost", 400, FONT_STYLE_NORMAL, a);
	const Ref<Font> one = FontResolver::resolve(s);
	FontResolver::clear_font_faces();
	FontResolver::register_font_face("Ghost", 400, FONT_STYLE_NORMAL, a);
	FontResolver::register_font_face("Ghost", 700, FONT_STYLE_NORMAL, a);
	CHECK(FontResolver::resolve(s) != one);
	FontResolver::clear_font_faces(true);
}

// Task 663: italics and bold made from an upright face reach the text server: the glyphs lean sideways (x grows with y), as in the engine's default
// italics, and the view's wrapper round the fallback chain keeps what the face was given.
TEST_CASE("[HtmlUI][FontFaces] italics and bold of an upright face are slanted and emboldened where the glyphs are drawn") {
	FontResolver::clear_font_faces(true);
	FontResolver::register_font_face("Ghost", 400, FONT_STYLE_NORMAL, held_face());
	ComputedStyle s = ghost_style();
	s.font_style = FONT_STYLE_ITALIC;
	s.font_weight = 700;
	const Ref<Font> font = FontResolver::resolve(s);
	REQUIRE(font.is_valid());
	const TypedArray<RID> rids = font->get_rids();
	REQUIRE(!rids.is_empty());
	const Transform2D t = TS->font_get_transform(rids[0]);
	CHECK(t.columns[0].y == doctest::Approx(0.2));
	CHECK(t.columns[1].x == 0);
	CHECK(TS->font_get_embolden(rids[0]) == doctest::Approx(0.4));
	FontResolver::clear_font_faces(true);
}

TEST_CASE("[HtmlUI][FontFaces] a new view with the page's @font-face rules leaves the fonts of the views before it resolved") {
	FontResolver::clear_font_faces(true);
	Ref<FontFile> face = held_face();
	HtmlView *long_lived = make_view(page("Hello"));
	const ComputedStyle s = ghost_style();
	const Ref<Font> before = FontResolver::resolve(s);
	REQUIRE(before.is_valid());
	for (int i = 0; i < 5; i++) {
		HtmlView *ghost = make_view(page("x"));
		memdelete(ghost);
		CHECK(FontResolver::resolve(s) == before);
	}
	memdelete(long_lived);
	FontResolver::clear_font_faces(true);
}

TEST_CASE("[HtmlUI][FontFaces] views made and freed beside a long-lived one leave no fonts behind (task 509)") {
	FontResolver::clear_font_faces(true);
	Ref<FontFile> face = held_face();
	HtmlView *long_lived = make_view(page("Hello"));
	Ref<HtmlElement> text = long_lived->get_element_by_id("t");
	REQUIRE(text.is_valid());
	const auto round = [&](int p_i) {
		HtmlView *ghost = make_view(page("x"));
		memdelete(ghost);
		text->set_text_content(String::num_int64(p_i)); // the long-lived view lays its text out again
		long_lived->update_now();
	};
	for (int i = 0; i < 10; i++) {
		round(i); // (the caches fill and the first ghosts settle)
	}
	const int objects = ObjectDB::get_object_count();
	for (int i = 10; i < 70; i++) {
		round(i);
	}
	// 60 ghosts: each one used to leave about eight objects behind.
	CHECK_MESSAGE(ObjectDB::get_object_count() - objects < 30, "objects gained over 60 views: ", ObjectDB::get_object_count() - objects);
	memdelete(long_lived);
	FontResolver::clear_font_faces(true);
}

} // namespace TestHtmlUIFontFaces
