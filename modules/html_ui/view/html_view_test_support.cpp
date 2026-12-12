/**************************************************************************/
/*  html_view_test_support.cpp                                            */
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

#include "html_view.h"

#include "core/object/class_db.h"

// What HtmlUITester needs of the view (view/html_ui_tester.cpp), and what is useful to any script that drives a view by hand.

using namespace HtmlUI;

Ref<HtmlElement> HtmlView::get_element_at_point(const Vector2 &p_point) {
	update_now();
	return get_element_handle(_node_at(p_point));
}

void HtmlView::set_manual_clock(bool p_manual) {
	manual_clock = p_manual;
	forms.set_caret_blink_enabled(!p_manual);
}

void HtmlView::_bind_test_methods() {
	ClassDB::bind_method(D_METHOD("get_element_at_point", "point"), &HtmlView::get_element_at_point);
	ClassDB::bind_method(D_METHOD("set_manual_clock", "enabled"), &HtmlView::set_manual_clock);
	ClassDB::bind_method(D_METHOD("is_manual_clock"), &HtmlView::is_manual_clock);
	ClassDB::bind_method(D_METHOD("process_frame_for_test", "delta"), &HtmlView::process_frame_for_test);
}
