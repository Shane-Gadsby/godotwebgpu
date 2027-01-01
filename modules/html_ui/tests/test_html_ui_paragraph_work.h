/**************************************************************************/
/*  test_html_ui_paragraph_work.h                                         */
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

#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/layout/text_stats.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 707 (item 30 of the first-principles review, TXT-4, 11, 15, 20): a paragraph is shaped once for what shaping reads, the metrics of
// a fallback font are asked for once, the ::first-line styles of a block do not pile up, and the run of a glyph is not searched for from the
// first item. Each case counts the work (layout/text_stats.h) and asserts the count that follows; the count before the change is in the
// message of the case (see the pending note).

namespace TestHtmlUIParagraphWork {

using namespace HtmlUI;

static const char *INTER = "res://modules/html_ui/tests/pixel/fonts/Inter_Regular.woff2";
static const char *HEBREW = "res://modules/html_ui/tests/pixel/fonts/NotoSansHebrew_Regular.woff2";

static HtmlView *page(const String &p_css, const String &p_body, int p_width = 600, int p_height = 800) {
	FontResolver::clear_font_faces(true);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(p_width, p_height));
	view->load_html_string(String("<style>@font-face{font-family:Lat;src:url(") + INTER + ")}@font-face{font-family:Heb;src:url(" + HEBREW + ")}body{margin:0;font-family:Lat,Heb;font-size:16px}" + p_css + "</style>" + p_body);
	view->update_now();
	return view;
}

// TXT-4. Before: an icon's box id and size were in the signature of the paragraph beside it, so no two rows shared one, and an icon that grew
// made its text shape again.
TEST_CASE("[HtmlUI][TextWork][Paragraph] text beside an icon is shaped once for all the rows, and not again when the icon grows") {
	paragraph_cache_clear();
	String body;
	for (int i = 0; i < 100; i++) {
		body += vformat("<div class='r'><div class='c' id='c%d'><span class='ic' id='i%d'></span> Same label here</div></div>", i, i);
	}
	const String css = ".r{display:flex}.c{padding:2px}.ic{display:inline-block;width:16px;height:16px}";
	const TextWorkStats start = text_work();
	HtmlView *view = page(css, body);
	const int64_t shaped = text_work().paragraphs_shaped - start.paragraphs_shaped;
	MESSAGE("TXT-4: 100 rows of an icon and the same label: ", shaped, " paragraphs shaped, ", text_work().ifc_builds - start.ifc_builds, " paragraphs built");
	CHECK_MESSAGE(shaped <= 2, "paragraphs shaped: ", shaped);
	const float w4 = view->get_element_by_id("c4")->get_bounding_rect().size.x;
	const float w5 = view->get_element_by_id("c5")->get_bounding_rect().size.x;
	CHECK(Math::abs(w4 - w5) < 0.01f);
	// One icon grows: the text beside it is as shaped as it was, and the row is wider by what the icon grew.
	const int64_t before_growth = text_work().paragraphs_shaped;
	view->get_element_by_id("i5")->set_attribute("style", "width:40px;height:20px");
	view->update_now();
	const int64_t reshaped = text_work().paragraphs_shaped - before_growth;
	MESSAGE("TXT-4: one icon grows: ", reshaped, " paragraphs shaped");
	CHECK_MESSAGE(reshaped == 0, "paragraphs shaped for a bigger icon: ", reshaped);
	const float grown = view->get_element_by_id("c5")->get_bounding_rect().size.x;
	CHECK_MESSAGE(Math::abs(grown - w5 - 24.0f) < 0.01f, "the row is ", grown, " wide, was ", w5);
	CHECK(Math::abs(view->get_element_by_id("c6")->get_bounding_rect().size.x - w4) < 0.01f);
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

// TXT-11. Before: two TextServer calls for every glyph the primary font did not draw, at every build.
TEST_CASE("[HtmlUI][TextWork][Paragraph] a fallback font is asked for its metrics once for a paragraph, not for every glyph") {
	paragraph_cache_clear();
	String hebrew;
	for (int i = 0; i < 40; i++) {
		hebrew += String::utf8("שלום עולם ");
	}
	HtmlView *view = page("p{width:300px}", "<p id='p'>" + hebrew + "</p><p id='q'>Latin text only, set in the first font</p>");
	const TextWorkStats start = text_work();
	view->get_element_by_id("p")->set_attribute("style", "width:310px");
	view->update_now();
	view->get_element_by_id("p")->set_attribute("style", "width:290px");
	view->update_now();
	const int64_t calls = text_work().fallback_metric_calls - start.fallback_metric_calls;
	const int64_t builds = text_work().ifc_builds - start.ifc_builds;
	MESSAGE("TXT-11: two layouts of 360 glyphs drawn by a fallback font: ", calls, " metric calls in ", builds, " paragraph builds");
	CHECK(builds > 0);
	CHECK_MESSAGE(calls > 0, "no glyph was drawn by a fallback font, the page does not test what it should");
	CHECK_MESSAGE(calls <= 4 * builds, "metric calls: ", calls, " for ", builds, " builds");
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

// TXT-15. Before: a copy of the root's computed style (and one for each inline box) at every layout of a block that ::first-line reaches,
// kept until the whole tree was cleared.
TEST_CASE("[HtmlUI][TextWork][Paragraph] the ::first-line styles of a block do not pile up with every layout of it") {
	HtmlView *view = page("p::first-line{color:#c00;font-weight:bold}p{width:200px}", "<p id='p'>The first line of this text is styled <b>apart</b> from the rest of what is written here and goes on and on</p><p id='q'>another</p>");
	const int start = (int)view->get_layout_tree().anonymous_styles.size();
	const int64_t copies_start = text_work().first_line_style_copies;
	for (int i = 0; i < 60; i++) {
		view->get_element_by_id("p")->set_inner_html(vformat("The first line %d of this text is styled <b>apart</b> from the rest of what is written here and goes on and on", i));
		view->update_now();
	}
	const int grown = (int)view->get_layout_tree().anonymous_styles.size() - start;
	MESSAGE("TXT-15: 60 edits of a block with ::first-line: ", grown, " styles kept more than at the start, ", text_work().first_line_style_copies - copies_start, " of them for first lines, ", (int)view->get_layout_tree().first_line_styles.size(), " blocks with slots");
	CHECK_MESSAGE(grown <= 8, "styles kept: ", grown);
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

// TXT-20 item 6. Before: the run a glyph belongs to was looked for from the first item, at every change of run.
TEST_CASE("[HtmlUI][TextWork][Paragraph] the run of a glyph is found from the run before it, not from the first one") {
	paragraph_cache_clear();
	String body = "<p id='p'>";
	for (int i = 0; i < 300; i++) {
		body += vformat("<span>w%d</span> ", i);
	}
	body += "</p>";
	const TextWorkStats start = text_work();
	HtmlView *view = page("p{width:400px}", body);
	const int64_t steps = text_work().run_search_steps - start.run_search_steps;
	const int64_t builds = text_work().ifc_builds - start.ifc_builds;
	MESSAGE("TXT-20: a paragraph of 300 runs: ", steps, " items looked at in ", builds, " builds");
	CHECK(builds > 0);
	CHECK_MESSAGE(steps <= builds * 300 * 8, "items looked at: ", steps);
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

// A counter in a view keeps taking the digit path (a copy of the shaped text, then the digits written into it) with the page's text translated
// or not: a text next to others is shown by what its paragraph says, which only a mixed paragraph needs to look at again. (Guards the cost of
// the localiser's answer for every text of every view: that path went missing once, and the page's counters were all shaped again.)
TEST_CASE("[HtmlUI][TextWork][Paragraph] counters in a view are patched, not shaped again") {
	paragraph_cache_clear();
	String body;
	for (int i = 0; i < 20; i++) {
		body += vformat("<div id='t%d'>HP %03d</div>", i, i);
	}
	HtmlView *view = page("@font-face{font-family:Dig;src:url(res://thirdparty/fonts/OpenSans_SemiBold.woff2)}div{font-family:Dig}", body, 400); // (its digits are alike, which the system font's may not be: macOS's are not)
	auto frame = [&](int p_frame) {
		for (int i = 0; i < 20; i++) {
			view->get_element_by_id(vformat("t%d", i))->set_text_content(vformat("HP %03d", (p_frame * 37 + i * 11) % 1000));
		}
		view->update_now();
	};
	frame(1);
	const TextWorkStats start = text_work();
	for (int f = 2; f < 12; f++) {
		frame(f);
	}
	const int64_t patched = text_work().digit_objects_made - start.digit_objects_made + text_work().digits_in_place - start.digits_in_place;
	const int64_t shaped = text_work().paragraphs_shaped - start.paragraphs_shaped;
	MESSAGE("10 frames of 20 counters in a view: ", patched, " digit changes patched, ", shaped, " paragraphs shaped");
	CHECK_MESSAGE(patched >= 190, "digit changes patched: ", patched);
	// One shaping a change, for the scratch tree that measures the page (its minimum size); the page's own tree shapes none.
	CHECK_MESSAGE(shaped <= 220, "paragraphs shaped: ", shaped);
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

} // namespace TestHtmlUIParagraphWork
