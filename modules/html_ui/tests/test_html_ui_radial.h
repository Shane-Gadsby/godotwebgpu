/**************************************************************************/
/*  test_html_ui_radial.h                                                 */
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

#include "modules/html_ui/style/computed_style.h"
#include "modules/html_ui/view/html_view.h"

// Task 311: a radial gradient written with no configuration part, `radial-gradient(#ff0, #c00)`, is a farthest-corner ellipse. Its explicit
// size used to be left at a zero length (the parser only filled it in for a gradient with a shape or size), so the ellipse had no size and
// the box showed the last stop. The pixel fixtures radial_sizes and radial_off_centre check the pictures against Chrome.

namespace TestHtmlUIRadial {

using namespace HtmlUI;

static Vector<Gradient> gradients_of(const String &p_background) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(1.0f);
	view->load_html_string("<body style='margin:0'><div style='width:90px;height:60px;background:" + p_background + "'></div></body>");
	view->update_now();
	view->update_now();
	Vector<Gradient> out;
	for (const Gradient &g : view->get_display_list().gradients) {
		out.push_back(g);
	}
	memdelete(view);
	return out;
}

TEST_CASE("[HtmlUI][Radial] a radial gradient with no configuration part has no explicit size") {
	const char *forms[] = { "radial-gradient(#ff0, #c00)", "radial-gradient(#ff0 10%, #c00 90%)", "repeating-radial-gradient(#ff0, #c00 20px)", "radial-gradient(circle, #ff0, #c00)", "radial-gradient(ellipse farthest-side, #ff0, #c00)", "radial-gradient(at 20% 30%, #ff0, #c00)" };
	for (const char *form : forms) {
		const Vector<Gradient> list = gradients_of(form);
		REQUIRE_MESSAGE(list.size() == 1, form);
		CHECK_MESSAGE(list[0].kind == Gradient::RADIAL, form);
		CHECK_MESSAGE(list[0].radial_size[0].kind == Length::AUTO, form);
		CHECK_MESSAGE(list[0].radial_size[1].kind == Length::AUTO, form);
	}
}

TEST_CASE("[HtmlUI][Radial] the default shape is a farthest-corner ellipse, and an explicit size is kept") {
	const Vector<Gradient> plain = gradients_of("radial-gradient(#ff0, #c00)");
	REQUIRE(plain.size() == 1);
	CHECK(!plain[0].radial_circle);
	CHECK(plain[0].radial_extent == 3);
	const Vector<Gradient> sized = gradients_of("radial-gradient(ellipse 40px 20px, #ff0, #c00)");
	REQUIRE(sized.size() == 1);
	CHECK(sized[0].radial_size[0].kind == Length::FIXED);
	CHECK(sized[0].radial_size[0].px == 40.0f);
	CHECK(sized[0].radial_size[1].px == 20.0f);
}

} // namespace TestHtmlUIRadial
