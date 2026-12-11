/**************************************************************************/
/*  test_html_ui_paint.h                                                  */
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

#include "modules/html_ui/view/html_view.h"

namespace TestHtmlUIPaint {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static int count_ops(const DisplayList &p_list, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Paint] text inside a stacking context, a transform or an overflow clip is still painted") {
	const char *wrappers[] = {
		"opacity:0.5",
		"transform:translateY(2px)",
		"position:relative;z-index:1",
		"overflow:hidden;border-radius:6px",
		"position:relative",
	};
	for (const char *w : wrappers) {
		HtmlView *view = make_view(String("<p><span style='") + w + "'>label</span></p><div style='" + w + "'>hello</div>");
		CHECK_MESSAGE(count_ops(view->get_display_list(), PAINT_TEXT) == 2, w);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Paint] a border-only box has a transparent fill") {
	HtmlView *view = make_view("<div style='height:20px;border-bottom:1px solid red'></div>");
	int found = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_BOX && op.border_widths[2] > 0.0f) {
			found++;
			CHECK(op.color.a == doctest::Approx(0.0f));
		}
	}
	CHECK(found == 1);
	memdelete(view);
}

} // namespace TestHtmlUIPaint
