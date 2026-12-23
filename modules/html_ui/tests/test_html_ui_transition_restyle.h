/**************************************************************************/
/*  test_html_ui_transition_restyle.h                                     */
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

#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style.h"

// A transition starts across a full restyle (a sheet changed, the viewport flipped an @media rule) exactly as it does across an
// incremental one: a full pass keeps the styles of before for the elements to compare with (task 616), and starts none when nothing
// changed. The first style of a page starts none.

namespace TestHtmlUITransitionRestyle {

using namespace HtmlUI;
using TestHtmlUIStyle::Page;

#undef CHECK_NEAR
#define CHECK_NEAR(m_got, m_want) CHECK_MESSAGE(Math::abs((double)(m_got) - (double)(m_want)) < 0.01, "got ", (double)(m_got), ", expected ", (double)(m_want))

static const char *FADE = "#a { opacity: 1; transition: opacity 1s linear }";

TEST_CASE("[HtmlUI][Transition] a sheet change that is a full restyle starts the transition") {
	Page p("<div id=a></div>", FADE);
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK_FALSE(p.engine.has_active_animations()); // the first style started nothing
	p.restyle("#a { opacity: 0; transition: opacity 1s linear }");
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK(p.engine.has_active_animations());
	CHECK_NEAR(p.style("a").opacity, 1.0);
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK_NEAR(p.style("a").opacity, 0.5);
	p.engine.animate(p.dom, p.result, 1.0);
	CHECK_NEAR(p.style("a").opacity, 0.0);
	CHECK_FALSE(p.engine.has_active_animations());
}

TEST_CASE("[HtmlUI][Transition] a full restyle with nothing changed starts no transition") {
	Page p("<div id=a></div>", FADE);
	p.engine.animate(p.dom, p.result, 0.0);
	p.restyle(FADE);
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK_FALSE(p.engine.has_active_animations());
	CHECK_NEAR(p.style("a").opacity, 1.0);
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK_NEAR(p.style("a").opacity, 1.0);
}

TEST_CASE("[HtmlUI][Transition] a sheet that adds the transition and the change together starts it (the after-change style says)") {
	Page p("<div id=a></div>", "#a { opacity: 1 }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.restyle("#a { opacity: 0; transition: opacity 1s linear }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK_NEAR(p.style("a").opacity, 0.5);
}

TEST_CASE("[HtmlUI][Transition] a full restyle changing a property without a transition changes it at once") {
	Page p("<div id=a></div>", FADE);
	p.engine.animate(p.dom, p.result, 0.0);
	p.restyle("#a { opacity: 1; width: 50px; transition: opacity 1s linear }");
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK(p.style("a").width.px == 50.0f);
	CHECK_FALSE(p.engine.has_active_animations());
}

TEST_CASE("[HtmlUI][Transition] a viewport change that flips an @media rule starts the transition") {
	const char *css = "#a { opacity: 1; transition: opacity 1s linear } @media (max-width: 600px) { #a { opacity: 0 } }";
	Page p("<div id=a></div>", css);
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK_FALSE(p.engine.has_active_animations());
	MediaEnvironment env;
	env.viewport_size = Vector2(500, 400);
	p.engine.set_environment(env);
	p.update();
	p.engine.animate(p.dom, p.result, 0.0);
	CHECK(p.engine.has_active_animations());
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK_NEAR(p.style("a").opacity, 0.5);
	// And a resize that flips nothing starts nothing.
	env.viewport_size = Vector2(450, 400);
	p.engine.set_environment(env);
	p.update();
	p.engine.animate(p.dom, p.result, 1.5);
	CHECK_NEAR(p.style("a").opacity, 0.0);
	CHECK_FALSE(p.engine.has_active_animations());
}

TEST_CASE("[HtmlUI][Transition] a full restyle in the middle of a transition carries on from the value shown") {
	Page p("<div id=a></div>", FADE);
	p.engine.animate(p.dom, p.result, 0.0);
	p.restyle("#a { opacity: 0; transition: opacity 1s linear }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK_NEAR(p.style("a").opacity, 0.5);
	p.restyle("#a { opacity: 0; transition: opacity 1s linear; width: 40px }");
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK_NEAR(p.style("a").opacity, 0.5);
	p.engine.animate(p.dom, p.result, 1.0);
	CHECK_NEAR(p.style("a").opacity, 0.0);
}

} // namespace TestHtmlUITransitionRestyle
