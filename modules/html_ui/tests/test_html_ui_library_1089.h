/**************************************************************************/
/*  test_html_ui_library_1089.h                                           */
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

#include "core/config/project_settings.h"
#include "core/input/input_map.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_input_glyphs.h"
#include "modules/html_ui/view/html_view.h"

// Board task 1089, found by a game: large print (text_scale) and fixed line heights, arrow keys in a scrolling panel, and the key
// caps of punctuation keys.

namespace TestHtmlUILibrary1089 {

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(600, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_update_budget_ms(0);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String computed(HtmlView *p_view, const char *p_id, const char *p_property) {
	return p_view->get_element_by_id(p_id)->get_computed_style(p_property);
}

TEST_CASE("[SceneTree][HtmlUI][Library1089] the text scale scales fixed line heights as a browser's text-only zoom does") {
	const char *page = R"(<style>
body { margin: 0; font-size: 20px; --lh: 24px; }
div { letter-spacing: 2px; word-spacing: 3px; text-indent: 4px; }
#px { line-height: 30px; height: 100px; }
#pt { line-height: 12pt; }
#calc { line-height: calc(10px + 1em); }
#var { line-height: var(--lh); }
#short { font: 16px/22px sans-serif; }
#num { line-height: 1.5; }
#pc { line-height: 150%; }
#em { line-height: 2em; }
#again { line-height: 30px; }
</style><body><div id="px">a</div><div id="pt">b</div><div id="calc">c</div><div id="var">d</div><div id="short">e</div>
<div id="num">f</div><div id="pc">g</div><div id="em">h</div><div id="again">i<span id="child">j</span></div></body>)";
	HtmlView *plain = make_view(page);
	HtmlView *v = make_view(page);
	CHECK(computed(v, "px", "line-height") == "30px");
	v->set_text_scale(1.5f);
	v->update_now();
	CHECK(computed(v, "px", "line-height") == "45px");
	CHECK(computed(v, "again", "line-height") == "45px");
	CHECK(computed(v, "child", "line-height") == "45px"); // inherited, not scaled twice
	CHECK(computed(v, "pt", "line-height") == "24px");
	CHECK(computed(v, "calc", "line-height") == "45px"); // 15px + 1em of 30px
	CHECK(computed(v, "var", "line-height") == "36px");
	CHECK(computed(v, "short", "line-height") == "33px");
	CHECK(computed(v, "num", "line-height") == "45px"); // 1.5 x the scaled 30px, once
	CHECK(computed(v, "pc", "line-height") == "45px");
	CHECK(computed(v, "em", "line-height") == "60px");
	// What a browser's text zoom leaves alone.
	CHECK(computed(v, "px", "letter-spacing") == "2px");
	CHECK(computed(v, "px", "word-spacing") == "3px");
	CHECK(computed(v, "px", "text-indent") == "4px");
	CHECK(computed(v, "px", "height") == "100px");
	// The other view of the same page is not scaled: typed values are not shared across a scale.
	CHECK(computed(plain, "px", "line-height") == "30px");
	plain->update_now();
	CHECK(computed(plain, "again", "line-height") == "30px");
	// A change after the first style, and back.
	v->get_element_by_id("px")->set_style("line-height", "20px");
	v->update_now();
	CHECK(computed(v, "px", "line-height") == "30px");
	v->set_text_scale(1.0f);
	v->update_now();
	CHECK(computed(v, "px", "line-height") == "20px");
	CHECK(computed(v, "again", "line-height") == "30px");
	memdelete(v);
	memdelete(plain);
}

} // namespace TestHtmlUILibrary1089
