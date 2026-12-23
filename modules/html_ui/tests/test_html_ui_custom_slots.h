/**************************************************************************/
/*  test_html_ui_custom_slots.h                                           */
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

#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style_pool.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 684: a custom property changed on an ancestor does not give every element below it a style copy of its own, and an element
// with nothing to add does not build a map. Counts, never times: the styles elements point at, the maps and the copies made.

namespace TestHtmlUICustomSlots {

using namespace HtmlUI;

// A theme root with cards that read nothing (600 of them, each with two children) and a few labels that read --accent.
static String page_html(int p_cards, const String &p_extra_css = String(), const String &p_root_attr = String(), bool p_unique = false) {
	String html = "<style>:root{--accent:#f00;--gap:4px} .card{padding:2px;background:#246} .card span{color:#fff} .card b{color:#eee}"
				  " .label{color:var(--accent)} " +
			p_extra_css + "</style><div id='root' " + p_root_attr + ">";
	for (int i = 0; i < p_cards; i++) {
		html += vformat("<div class='card' id='c%d'%s><span>item %d</span><b>b</b></div>", i, p_unique ? vformat(" style='margin-left:%dpx'", i + 1) : String(), i);
	}
	for (int i = 0; i < 5; i++) {
		html += vformat("<p class='label' id='l%d'>label</p>", i);
	}
	return html + "</div>";
}

static HtmlView *make(const String &p_html, bool p_shared) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(800, 600));
	view->get_style_engine().set_shared_custom_slots_for_test(p_shared);
	view->get_style_engine().set_skip_custom_subtrees_for_test(false); // (this case is about the styles the elements move to: every element is visited)
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

struct Result {
	int64_t unique_before = 0;
	int64_t unique_after = 0;
	uint64_t restyled = 0;
	StyleEngine::CustomCounts counts;
	int stale = 0;
};

static int64_t unique_styles(HtmlView *p_view) {
	return p_view->get_style_engine().count_styles(p_view->get_dom(), p_view->get_style_result()).unique_styles;
}

// Sets --accent on the root of the page and reports what that cost.
static Result change_accent(HtmlView *p_view) {
	Result r;
	r.unique_before = unique_styles(p_view);
	const uint64_t restyled = p_view->get_style_engine().get_restyled_element_count();
	const StyleEngine::CustomCounts before = p_view->get_style_engine().get_custom_counts();
	p_view->get_element_by_id("root")->set_style("--accent", "#0f0");
	p_view->update_now();
	r.unique_after = unique_styles(p_view);
	r.restyled = p_view->get_style_engine().get_restyled_element_count() - restyled;
	const StyleEngine::CustomCounts after = p_view->get_style_engine().get_custom_counts();
	r.counts.maps_built = after.maps_built - before.maps_built;
	r.counts.maps_reused = after.maps_reused - before.maps_reused;
	r.counts.slot_copies = after.slot_copies - before.slot_copies;
	r.counts.slot_moves = after.slot_moves - before.slot_moves;
	r.stale = TestHtmlUIStylePool::stale_boxes(p_view);
	return r;
}

static String text(const Result &r) {
	return vformat("unique styles %d -> %d, restyled %d, maps built %d reused %d, style copies %d moved %d, stale boxes %d", r.unique_before, r.unique_after, (int64_t)r.restyled, (int64_t)r.counts.maps_built, (int64_t)r.counts.maps_reused, (int64_t)r.counts.slot_copies, (int64_t)r.counts.slot_moves, r.stale);
}

TEST_CASE("[HtmlUI][CustomSlots] a custom property changed on the root leaves the elements that read none on shared styles") {
	const bool report = !OS::get_singleton()->get_environment("HTML_UI_CUSTOM_SLOTS_REPORT").is_empty();
	const int cards = 600;
	HtmlView *shared = make(page_html(cards), true);
	HtmlView *control = make(page_html(cards), false);
	const Result a = change_accent(shared);
	const Result b = change_accent(control);
	if (report) {
		print_line("shared: " + text(a));
		print_line("control: " + text(b));
	}
	// The control: a private style for each of the 1,800 elements that read nothing.
	CHECK(b.unique_after > 3 * cards);
	CHECK(b.counts.slot_copies >= uint64_t(3 * cards - 3));
	// Shared: the styles stay as many as they were (a few more for the labels and the root), and a copy is made once per style.
	CHECK(a.unique_after <= a.unique_before + 4);
	CHECK(a.counts.slot_copies <= 8);
	CHECK(a.counts.slot_moves >= uint64_t(3 * cards - 8));
	CHECK(a.stale == 0);
	// The same elements restyled either way: only what reads the property.
	CHECK(a.restyled == b.restyled);

	// ... and the same page as one made after the change.
	HtmlView *fresh = make(page_html(cards, String(), "style='--accent:#0f0'"), true);
	for (const String &id : Vector<String>({ "root", "c0", "c17", "c599", "l0", "l4" })) {
		for (const String &prop : Vector<String>({ "--accent", "--gap", "color", "background-color" })) {
			CHECK(shared->get_computed_style(shared->get_element_by_id(id), prop) == fresh->get_computed_style(fresh->get_element_by_id(id), prop));
		}
	}
	CHECK(shared->get_computed_style(shared->get_element_by_id("l2"), "color") == "rgb(0, 255, 0)");
	CHECK(shared->get_computed_style(shared->get_element_by_id("c5"), "--accent") == "#0f0");
	// The elements on a style are counted, so a change to one of them copies the style and leaves the rest as they are.
	const int32_t card_slot = TestHtmlUIStylePool::slot_of(shared, "c0");
	CHECK(shared->get_style_result().styles.refs(card_slot) == uint32_t(cards));
	shared->get_element_by_id("c7")->set_style("padding", "9px");
	shared->update_now();
	CHECK(shared->get_computed_style(shared->get_element_by_id("c7"), "padding-top") == "9px");
	CHECK(shared->get_computed_style(shared->get_element_by_id("c8"), "padding-top") == "2px");
	CHECK(shared->get_style_result().styles.refs(card_slot) == uint32_t(cards - 1));
	// A second change and one back: still shared.
	const Result c = change_accent(shared);
	CHECK(c.unique_after <= c.unique_before + 4);
	memdelete(shared);
	memdelete(control);
	memdelete(fresh);
}

TEST_CASE("[HtmlUI][CustomSlots] an element with a non-inheriting @property and nothing to add takes its parent's map") {
	const bool report = !OS::get_singleton()->get_environment("HTML_UI_CUSTOM_SLOTS_REPORT").is_empty();
	const String css = "@property --ring { syntax: '<color>'; inherits: false; initial-value: #333 }"
					   " .label{border-color:var(--ring)}";
	const int cards = 300;
	// (Cards that differ by an inline style: each runs its own cascade, and so does what is inside it, as a page of elements that differ does.)
	HtmlView *shared = make(page_html(cards, css, String(), true), true);
	HtmlView *control = make(page_html(cards, css, String(), true), false);
	const StyleEngine::CustomCounts s0 = shared->get_style_engine().get_custom_counts();
	const StyleEngine::CustomCounts c0 = control->get_style_engine().get_custom_counts();
	// (the maps the first style pass made, counted from the load: both views were made with the same page)
	if (report) {
		print_line(vformat("load: shared maps built %d reused %d; control maps built %d reused %d", (int64_t)s0.maps_built, (int64_t)s0.maps_reused, (int64_t)c0.maps_built, (int64_t)c0.maps_reused));
	}
	CHECK(c0.maps_built >= uint64_t(3 * cards));
	CHECK(s0.maps_built <= 10);
	CHECK(s0.maps_reused >= uint64_t(3 * cards - 10));
	// Same values for what the page reads.
	for (const String &id : Vector<String>({ "root", "c0", "c299", "l0" })) {
		for (const String &prop : Vector<String>({ "--accent", "--ring", "border-top-color", "color" })) {
			CHECK(shared->get_computed_style(shared->get_element_by_id(id), prop) == control->get_computed_style(control->get_element_by_id(id), prop));
		}
	}
	// A non-inheriting value declared on a card resets for its children, and they build the map that says so.
	HtmlView *declared = make(page_html(20, css + " #c3{--ring:#0f0}", String(), true), true);
	CHECK(declared->get_computed_style(declared->get_element_by_id("c3"), "--ring") == "rgb(0, 255, 0)");
	CHECK(declared->get_computed_style(declared->get_element_by_id("c4"), "--ring") == "rgb(51, 51, 51)");
	CHECK(declared->get_computed_style(declared->get_element_by_id("c3")->query_selector("span"), "--ring") == "rgb(51, 51, 51)");
	memdelete(shared);
	memdelete(control);
	memdelete(declared);
}

} // namespace TestHtmlUICustomSlots
