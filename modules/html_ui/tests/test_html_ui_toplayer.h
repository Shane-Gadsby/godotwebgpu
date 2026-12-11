/**************************************************************************/
/*  test_html_ui_toplayer.h                                               */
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
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// The top layer: dialogs shown modally, popovers and the parts of form controls are drawn above everything else, contained by
// the view, each with a ::backdrop box.

namespace TestHtmlUITopLayer {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<InputEventMouseButton> mouse(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	return mb;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	return e.is_valid() ? e->get_bounding_rect() : Rect2();
}

// The element the pointer is over: the node of the box the layout tree's hit test answers.
static String hit_id(HtmlView *p_view, const Vector2 &p_point) {
	const LayoutTree &t = p_view->get_layout_tree();
	const BoxId b = t.hit_test(p_point);
	if (b == INVALID_BOX || t.boxes[b].node == INVALID_NODE) {
		return String();
	}
	return String(p_view->get_dom().get(t.boxes[b].node).id);
}

TEST_CASE("[HtmlUI][TopLayer] a modal dialog is laid out against the view, whatever its ancestors do") {
	HtmlView *view = make_view("<style>body{margin:0} #panel{position:relative;left:50px;top:40px;width:120px;height:60px;overflow:hidden;transform:translate(10px,10px);opacity:0.9}"
							   " #dlg{width:100px;height:50px;padding:0;border:0}</style><div id='panel'><dialog id='dlg'>hi</dialog></div>",
			Size2(400, 300));
	Ref<HtmlElement> dlg = view->get_element_by_id("dlg");
	dlg->show_modal();
	view->update_now();
	// Centred in the 400x300 view (fixed, inset 0, margin auto), not in the clipped, transformed panel.
	const Rect2 r = rect_of(view, "dlg");
	CHECK(r.position.x == doctest::Approx(150.0f));
	CHECK(r.position.y == doctest::Approx(125.0f));
	CHECK(view->get_dom().is_in_top_layer(dlg->get_node()));
	CHECK(view->get_layout_tree().top_layer.size() == 1);
	CHECK(view->get_layout_tree().top_layer[0].backdrop != INVALID_BOX);
	// The backdrop is the whole view.
	const Box &bd = view->get_layout_tree().boxes[view->get_layout_tree().top_layer[0].backdrop];
	CHECK(bd.border_rect == Rect2(0, 0, 400, 300));
	// Outside the panel's clip and over everything below, the pointer still finds the dialog.
	CHECK(hit_id(view, Vector2(200, 150)) == "dlg");
	// The backdrop belongs to the dialog: a click beside it is aimed at the dialog element.
	CHECK(hit_id(view, Vector2(10, 10)) == "dlg");
	dlg->close();
	view->update_now();
	CHECK(!view->get_dom().is_in_top_layer(dlg->get_node()));
	CHECK(view->get_layout_tree().top_layer.is_empty());
	CHECK(hit_id(view, Vector2(10, 10)) != "dlg");
	memdelete(view);
}

} // namespace TestHtmlUITopLayer
