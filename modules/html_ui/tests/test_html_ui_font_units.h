/**************************************************************************/
/*  test_html_ui_font_units.h                                             */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "scene/resources/font.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_internal.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_font_display.h"
#include "modules/html_ui/view/html_view.h"

// Task 736: a length in ch, ex or ic is a number of the font's own measures, so a page whose web font arrives after the style was worked out
// must work those lengths out again against the font that arrived (they were left at the fallback font's: the style stage of the first
// update ran before the faces were registered, and the arrival of a face only laid the text out again). Only the elements that read those
// units are restyled; the rest of the page keeps its styles.

namespace TestHtmlUIFontUnits {

using namespace HtmlUI;

static const String DIR = "user://html_ui_font_units";

static void put_font() {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(DIR));
	Ref<FileAccess> in = FileAccess::open("thirdparty/fonts/Inter_Regular.woff2", FileAccess::READ);
	REQUIRE(in.is_valid());
	const Vector<uint8_t> bytes = in->get_buffer(in->get_length());
	Ref<FileAccess> out = FileAccess::open(DIR.path_join("units.woff2"), FileAccess::WRITE);
	REQUIRE(out.is_valid());
	out->store_buffer(bytes.ptr(), bytes.size());
}

static String page() {
	String html = "<style>@font-face { font-family: Units; src: url('" + DIR.path_join("units.woff2") + "') } body { font-family: Units, serif; font-size: 20px; margin: 0 }</style><body>"
																										"<div id='a' style='width:20ch;height:10px'></div>"
																										"<div id='b' style='width:10ex;height:10px'></div>"
																										"<div id='d' style='width:5ic;height:10px'></div>"
																										"<p id='t'>text <span id='u' style='margin-left:2ch'>x</span></p>";
	for (int i = 0; i < 40; i++) {
		html += vformat("<div class='f' id='f%d' style='width:50px;height:4px'></div>", i);
	}
	return html + "</body>";
}

static HtmlView *make_view(float p_load_delay) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 400));
	view->set_manual_clock(true);
	view->set_font_load_delay(p_load_delay);
	PackedStringArray roots;
	roots.push_back("user://");
	view->set_allowed_roots(roots);
	view->load_html_string(page(), DIR.path_join("units.html"));
	return view;
}

static float width_of(HtmlView *p_view, const char *p_id) {
	return p_view->get_element_by_id(p_id)->get_bounding_rect().size.x;
}

// What the units are worth in the face the page names, and in the fallback.
struct Expected {
	float ch = 0.0f;
	float ex = 0.0f;
	float fallback_ch = 0.0f;
	float fallback_ex = 0.0f;
};

static Expected expected_widths(const Ref<FontFile> &p_face = Ref<FontFile>()) {
	if (p_face.is_valid()) {
		FontResolver::register_font_face("Units", 400, FONT_STYLE_NORMAL, p_face);
	}
	ComputedStyle s;
	s.font_family.push_back("Units");
	s.font_family.push_back("serif");
	s.font_size = 20.0f;
	ComputedStyle fallback;
	fallback.font_family.push_back("serif");
	fallback.font_size = 20.0f;
	Expected e;
	e.ch = 20.0f * measure_zero_advance(s);
	e.ex = 10.0f * measure_x_height(s);
	e.fallback_ch = 20.0f * measure_zero_advance(fallback);
	e.fallback_ex = 10.0f * measure_x_height(fallback);
	if (p_face.is_valid()) {
		FontResolver::clear_font_faces(true);
	}
	return e;
}

TEST_CASE("[HtmlUI][FontUnits] where the first layout waits for the faces, ch and ex lengths are the web font's in the first frame") {
	put_font();
	FontResolver::clear_font_faces(true);
	FontDisplay::set_first_layout_waits(true);
	HtmlView *view = make_view(0.0f);
	view->process_frame_for_test(0.0);
	const Expected e = expected_widths();
	MESSAGE("20ch: ", width_of(view, "a"), " (web font ", e.ch, ", fallback ", e.fallback_ch, "); 10ex: ", width_of(view, "b"), " (web font ", e.ex, ", fallback ", e.fallback_ex, ")");
	REQUIRE_MESSAGE(Math::abs(e.ch - e.fallback_ch) > 2.0f, "the test font and the fallback measure the same: the case proves nothing");
	CHECK(width_of(view, "a") == doctest::Approx(e.ch).epsilon(0.001));
	CHECK(width_of(view, "b") == doctest::Approx(e.ex).epsilon(0.001));
	CHECK(width_of(view, "d") == doctest::Approx(100.0f));
	CHECK(width_of(view, "f0") == doctest::Approx(50.0f));
	memdelete(view);
	FontDisplay::set_first_layout_waits(false);
	FontResolver::clear_font_faces(true);
}

TEST_CASE("[HtmlUI][FontUnits] a web font that arrives after the first frame gives ch and ex lengths its measures, and restyles only the elements that read them") {
	put_font();
	FontResolver::clear_font_faces(true);
	FontDisplay::set_first_layout_waits(false);
	Ref<FontFile> face;
	face.instantiate();
	REQUIRE(face->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2") == OK);
	const Expected e = expected_widths(face); // what the face is worth, before any view has it
	HtmlView *view = make_view(0.5f);
	view->process_frame_for_test(0.0);
	// The face has not come: the lengths are the fallback's (that is what a block period shows).
	CHECK(width_of(view, "a") == doctest::Approx(e.fallback_ch).epsilon(0.001));
	const uint64_t restyled_before = view->get_style_engine().get_restyled_element_count();
	for (int i = 0; i < 30 && Math::abs(width_of(view, "a") - e.ch) > 0.01f; i++) {
		view->process_frame_for_test(0.1);
	}
	const uint64_t restyled = view->get_style_engine().get_restyled_element_count() - restyled_before;
	MESSAGE("after the face arrived: 20ch ", width_of(view, "a"), " (web font ", e.ch, "), 10ex ", width_of(view, "b"), " (", e.ex, "), margin-left of u ", view->get_element_by_id("u")->get_computed_style("margin-left"), "; elements restyled: ", restyled);
	CHECK(width_of(view, "a") == doctest::Approx(e.ch).epsilon(0.001));
	CHECK(width_of(view, "b") == doctest::Approx(e.ex).epsilon(0.001));
	CHECK(view->get_element_by_id("u")->get_computed_style("margin-left").to_float() == doctest::Approx(2.0f * (e.ch / 20.0f)).epsilon(0.001));
	CHECK(width_of(view, "f0") == doctest::Approx(50.0f));
	// The four readers of a font unit (and nothing of the 40 other boxes): a handful, not the page.
	CHECK_MESSAGE(restyled <= 6, "elements restyled for the face: ", restyled);
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

} // namespace TestHtmlUIFontUnits
