/**************************************************************************/
/*  test_html_ui_scale_transitions.h                                      */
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

#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style.h"

// Running transitions (task 624): the properties that start together on one element share the two computed styles they run between
// (the style before and the style after), instead of a pair each (about 9 KB a property). A count of copies, never bytes measured.

namespace TestHtmlUIScaleTransitions {

using namespace HtmlUI;
using TestHtmlUIStyle::Page;

#undef CHECK_NEAR
#define CHECK_NEAR(m_got, m_want) CHECK_MESSAGE(Math::abs((double)(m_got) - (double)(m_want)) < 0.01, "got ", (double)(m_got), ", expected ", (double)(m_want))

static const char *BEFORE = "#a { opacity: 1; width: 10px; height: 10px; margin-left: 1px; margin-top: 2px; padding-left: 3px; padding-top: 4px; "
							"border-top-width: 1px; border-left-width: 2px; left: 0px; top: 0px; transition: all 1s linear }";
static const char *AFTER = "#a { opacity: 0; width: 20px; height: 30px; margin-left: 11px; margin-top: 12px; padding-left: 13px; padding-top: 14px; "
						   "border-top-width: 5px; border-left-width: 6px; left: 7px; top: 8px; transition: all 1s linear }";

TEST_CASE("[HtmlUI][Scale][Transitions] nine properties that start together share one pair of styles") {
	Page p("<div id=a></div>", BEFORE);
	p.engine.animate(p.dom, p.result, 0.0);
	p.restyle(AFTER);
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK(p.engine.get_animations(p.dom, p.id("a"), false).size() >= 9);
	CHECK_MESSAGE(p.engine.get_transition_style_copies() <= 2, "style copies held by the transitions ", (int)p.engine.get_transition_style_copies());
	// The values are what they were: halfway through, everything is halfway.
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK_NEAR(p.style("a").opacity, 0.5);
	CHECK_NEAR(p.style("a").width.px, 15.0);
	CHECK_NEAR(p.style("a").height.px, 20.0);
	CHECK_NEAR(p.style("a").margin[3].px, 6.0);
	CHECK_NEAR(p.style("a").padding[0].px, 9.0);
	p.engine.animate(p.dom, p.result, 1.0);
	CHECK_NEAR(p.style("a").width.px, 20.0);
	CHECK_NEAR(p.style("a").inset[0].px, 8.0);
	CHECK_FALSE(p.engine.has_active_animations());
	CHECK(p.engine.get_transition_style_copies() == 0);
}

TEST_CASE("[HtmlUI][Scale][Transitions] a change in the middle of a transition runs from where it is, and a reversal shortens") {
	Page p("<div id=a></div>", "#a { opacity: 1; width: 100px; height: 10px; transition: all 1s linear }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.restyle("#a { opacity: 0; width: 0px; height: 10px; transition: all 1s linear }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.engine.animate(p.dom, p.result, 0.25);
	CHECK_NEAR(p.style("a").opacity, 0.75);
	CHECK_NEAR(p.style("a").width.px, 75.0);
	// Back to the start a quarter of the way in: the way back takes a quarter of the time.
	p.restyle("#a { opacity: 1; width: 100px; height: 10px; transition: all 1s linear }");
	p.engine.animate(p.dom, p.result, 0.25);
	CHECK_NEAR(p.style("a").opacity, 0.75);
	p.engine.animate(p.dom, p.result, 0.375);
	CHECK_NEAR(p.style("a").opacity, 0.875);
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK_NEAR(p.style("a").opacity, 1.0);
	CHECK_NEAR(p.style("a").width.px, 100.0);
	CHECK_FALSE(p.engine.has_active_animations());
}

} // namespace TestHtmlUIScaleTransitions
