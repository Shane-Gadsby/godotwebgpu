/**************************************************************************/
/*  test_html_ui_leftovers.h                                              */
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

#include "core/string/translation.h"
#include "core/string/translation_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_locale_format.h"
#include "modules/html_ui/view/html_view.h"

// The leftovers of the localisation work (board task 217): text-overflow on form controls, scroll origin and range direction in
// right-to-left, line-break, whole-paragraph translation, title tooltips, alt text of a broken image, currency and relative time.

namespace TestHtmlUILeftovers {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static const Box *box_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const BoxId *b = p_view->get_layout_tree().node_to_box.getptr(e->get_node());
	REQUIRE(b);
	return &p_view->get_layout_tree().boxes[*b];
}

// Text-overflow on form controls: a field that is not being edited gets an ellipsis fragment after its line, as a block does.
TEST_CASE("[HtmlUI][Leftovers] text-overflow: ellipsis on inputs, input buttons and placeholders") {
	HtmlView *view = make_view(
			"<style>input{width:90px;font:16px sans-serif}</style>"
			"<input id='a' value='A long input value that does not fit' style='text-overflow:ellipsis'>"
			"<input id='b' value='A long input value that does not fit'>"
			"<input id='c' value='Fits' style='text-overflow:ellipsis'>"
			"<input id='d' placeholder='A long placeholder that does not fit' style='text-overflow:ellipsis'>"
			"<input id='e' type='submit' value='A long button label that does not fit' style='text-overflow:ellipsis'>"
			"<input id='f' value='A long input value that does not fit' style='text-overflow:ellipsis;direction:rtl'>");
	const Box *a = box_of(view, "a");
	REQUIRE(a->text_fragments.size() == 2);
	CHECK(a->text_fragments[1].rect.position.x + a->text_fragments[1].rect.size.x <= a->content_rect().position.x + a->content_rect().size.x + 0.5f);
	CHECK(a->text_fragments[1].rect.position.x >= a->content_rect().position.x); // after the visible start of the line
	CHECK(box_of(view, "b")->text_fragments.size() == 1); // clip, the default
	CHECK(box_of(view, "c")->text_fragments.size() == 1); // it fits
	CHECK(box_of(view, "d")->text_fragments.size() == 2);
	CHECK(box_of(view, "e")->text_fragments.size() == 2);
	const Box *f = box_of(view, "f");
	REQUIRE(f->text_fragments.size() == 2);
	// Right-to-left: the ellipsis is before the visible text, at the left.
	CHECK(f->text_fragments[1].rect.position.x < f->text_fragments[0].rect.position.x + f->text_fragments[0].rect.size.x - 20.0f);
	CHECK(f->text_fragments[1].rect.position.x + f->text_fragments[1].rect.size.x <= f->content_rect().position.x + f->content_rect().size.x);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Leftovers] a select clips unless text-overflow says ellipsis") {
	HtmlView *view = make_view(
			"<style>select{width:80px;font:16px sans-serif}</style>"
			"<select id='a'><option>A long option label that does not fit</option></select>"
			"<select id='b' style='text-overflow:ellipsis'><option>A long option label that does not fit</option></select>");
	auto ellipsised = [&](const String &p_id) {
		Ref<HtmlElement> e = view->get_element_by_id(p_id);
		const LayoutTree &t = view->get_layout_tree();
		for (uint32_t i = 0; i < t.boxes.size(); i++) {
			const Box &bx = t.boxes[i];
			if (bx.type != BOX_TEXT) {
				continue;
			}
			for (NodeId n = bx.node; n != INVALID_NODE; n = view->get_dom().get(n).parent) {
				if (n == e->get_node()) {
					for (int f = 0; f < bx.text_fragments.size(); f++) {
						if (bx.text_fragments[f].ellipsis) {
							return true;
						}
					}
				}
			}
		}
		return false;
	};
	CHECK_FALSE(ellipsised("a"));
	CHECK(ellipsised("b"));
	memdelete(view);
}

} // namespace TestHtmlUILeftovers
