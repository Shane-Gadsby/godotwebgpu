/**************************************************************************/
/*  test_html_ui_scale_has_budget.h                                       */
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

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style_sharing.h"

// A :has() that runs out of the step budget of one match (task 624) is not true, and neither is the :not() around it, and the console says so.

namespace TestHtmlUIScaleHasBudget {

using namespace HtmlUI;
using TestHtmlUIStyleSharing::Rig;

static String prop(Rig &p_rig, const String &p_id, const String &p_property) {
	return p_rig.engine.get_computed_value_text(p_rig.dom, p_rig.result, p_rig.dom.get_element_by_id(StringName(p_id)), StringName(p_property));
}

// A section with more descendants than the 50,000-step budget of one match, the thing asked for at its very end.
static String big_section(int p_spans) {
	String h = "<section id='s'>";
	for (int i = 0; i < p_spans; i++) {
		h += "<i></i>";
	}
	return h + "<b class='late'></b></section><section id='t'><b class='late'></b></section>";
}

TEST_CASE("[HtmlUI][Scale][Has] a :has() past its step budget is not true, and neither is the :not() around it") {
	const String css = "section:has(.late) { width: 11px; } section:not(:has(.late)) { height: 12px; } section:is(:has(.late)) { margin-left: 13px; } "
					   "section:not(:has(.never)) { margin-top: 14px; }";
	Rig r(big_section(60000), css, false);
	r.update(true);
	const uint32_t exhausted = css_selector_budget_exhaustions();
	CHECK_MESSAGE(exhausted > 0, "the budget ran out and was counted");
	// The small section is answered in full.
	CHECK(prop(r, "t", "width") == "11px");
	CHECK(prop(r, "t", "height") == "auto");
	CHECK(prop(r, "t", "margin-top") == "14px");
	// The big one is not known: the :has() is not true, and `:not(:has())` is not true either (it was).
	CHECK(prop(r, "s", "width") == "auto");
	CHECK(prop(r, "s", "height") == "auto");
	CHECK(prop(r, "s", "margin-left") == "0px");
	CHECK(prop(r, "s", "margin-top") == "0px");
}

TEST_CASE("[HtmlUI][Scale][Has] under the budget the answers are the plain ones") {
	Rig r(big_section(2000), "section:has(.late) { width: 11px; } section:not(:has(.late)) { height: 12px; } section:not(:has(.never)) { margin-top: 14px; }", false);
	const uint32_t before = css_selector_budget_exhaustions();
	r.update(true);
	CHECK(css_selector_budget_exhaustions() == before);
	CHECK(prop(r, "s", "width") == "11px");
	CHECK(prop(r, "s", "height") == "auto");
	CHECK(prop(r, "s", "margin-top") == "14px");
}

} // namespace TestHtmlUIScaleHasBudget
