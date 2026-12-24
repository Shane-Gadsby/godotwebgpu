/**************************************************************************/
/*  test_html_ui_design_exports.h                                         */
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

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// What the exports of design tools need from the engine (task 659).

namespace TestHtmlUIDesignExports {

TEST_CASE("[HtmlUI][DesignExports] `all: unset`, as Anima writes it on its buttons") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>#p { color: rgb(10, 20, 30); font-size: 20px; } button { all: unset; box-sizing: border-box; display: inline-flex; } #i { padding: 4px; all: initial; }</style>"
						   "<div id=\"p\"><button id=\"b\">x</button><div id=\"i\">y</div></div>",
			"res://t.html");
	view->update_now();
	Ref<HtmlElement> b = view->get_element_by_id("b");
	CHECK(b->get_computed_style("font-size") == "20px"); // Inherited again, not the button's own.
	CHECK(b->get_computed_style("color") == "rgb(10, 20, 30)");
	CHECK(b->get_computed_style("padding-left") == "0px");
	CHECK(b->get_computed_style("border-top-style") == "none");
	CHECK(b->get_computed_style("display") == "inline-flex"); // Declared after it.
	Ref<HtmlElement> i = view->get_element_by_id("i");
	CHECK(i->get_computed_style("display") == "inline");
	CHECK(i->get_computed_style("padding-left") == "0px");
	CHECK(view->get_css_warnings().is_empty());
	b.unref();
	i.unref();
	memdelete(view);
}

TEST_CASE("[HtmlUI][DesignExports] a style sheet on a web address is reported: nothing is fetched") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<link rel=\"stylesheet\" href=\"https://fonts.googleapis.com/css2?family=Inter\"><style>@import url(\"//fonts.example/a.css\");\nbody { margin: 0 }</style><p>x</p>", "res://t.html");
	view->update_now();
	const Array found = view->get_css_warnings();
	REQUIRE(found.size() == 2);
	for (const Variant &w : found) {
		CHECK(String(Dictionary(w)["kind"]) == "remote-file");
		CHECK(int(Dictionary(w)["line"]) >= 1);
	}
	memdelete(view);
}

} // namespace TestHtmlUIDesignExports
