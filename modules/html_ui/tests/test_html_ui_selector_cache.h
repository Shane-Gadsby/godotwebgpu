/**************************************************************************/
/*  test_html_ui_selector_cache.h                                         */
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

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The parsed selectors that query_selector(), query_selector_all() and matches() ask for again and again are kept (task 533): a script's
// _process() that looks up ".line" every frame parsed it every frame. The answers must be those of a fresh parse.

namespace TestHtmlUISelectorCache {

TEST_CASE("[HtmlUI][SelectorCache] a selector asked again answers from the document as it is now") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->load_html_string("<body><p class='a' id='one'>one</p><p class='b'>two</p></body>");
	view->update_now();

	Ref<HtmlElement> first = view->query_selector(".a");
	REQUIRE(first.is_valid());
	CHECK(first->get_attribute("id") == "one");
	CHECK(view->query_selector(".a").is_valid());
	CHECK(view->query_selector_all("p").size() == 2);
	CHECK(view->query_selector_all("p").size() == 2);
	CHECK(first->matches("p.a"));
	CHECK_FALSE(first->matches("p.b"));
	CHECK(first->matches("p.a"));

	// The parse is kept, the document is not: what the selector finds follows the page.
	first->set_attribute("class", "b");
	view->update_now();
	CHECK_FALSE(view->query_selector(".a").is_valid());
	CHECK(view->query_selector_all(".b").size() == 2);

	// An invalid selector fails every time, and is not kept as a good one.
	ERR_PRINT_OFF;
	CHECK_FALSE(view->query_selector("p[").is_valid());
	CHECK_FALSE(view->query_selector("p[").is_valid());
	ERR_PRINT_ON;
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelectorCache] many different selectors, then the first again") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->load_html_string("<body><p id='x0'>0</p><p id='x299'>299</p></body>");
	view->update_now();
	for (int i = 0; i < 300; i++) { // more than the cache holds
		Ref<HtmlElement> e = view->query_selector("#x" + itos(i));
		CHECK(e.is_valid() == (i == 0 || i == 299));
	}
	CHECK(view->query_selector("#x0").is_valid());
	CHECK(view->query_selector("#x299").is_valid());
	HtmlUI::css_selector_cache_clear();
	CHECK(view->query_selector("#x0").is_valid());
	memdelete(view);
}

} // namespace TestHtmlUISelectorCache
