/**************************************************************************/
/*  test_html_ui_new_file.h                                               */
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

#ifdef TOOLS_ENABLED
#include "modules/html_ui/editor/theme_stylesheet_export.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"
#endif

// The FileSystem dock's "HTML Page..." and "Stylesheet..." start a file from HtmlUINewFile::starter_text().

namespace TestHtmlUINewFile {

#ifdef TOOLS_ENABLED
TEST_CASE("[HtmlUI][EditorTools][NewFile] a new page is a whole document and a new style sheet styles it") {
	const String sheet = HtmlUINewFile::starter_text("css", "menu");
	CHECK(sheet.contains("body {"));

	SUBCASE("angle brackets in the file name do not open an element") {
		const String page = HtmlUINewFile::starter_text("html", "main <menu>");
		CHECK(page.begins_with("<!DOCTYPE html>"));
		CHECK(page.contains("<title>main &lt;menu&gt;</title>"));

		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(200, 100));
		view->load_html_string(page.replace("</body>", "<p id='p'>hi</p></body>"));
		view->update_now();
		const Ref<HtmlElement> title = view->query_selector("head > title");
		REQUIRE(title.is_valid());
		// <title> is raw text to the parser, so an unescaped "<menu>" would not open an element either: the check on the page's
		// text above is the one that fails when the name is not escaped.
		CHECK(title->get_text_content() == "main <menu>");
		CHECK(view->query_selector("body > p#p").is_valid());
		CHECK(view->query_selector("menu").is_null());
		memdelete(view);
	}

	SUBCASE("an HTML entity in the file name stays literal text") {
		const String page = HtmlUINewFile::starter_text("html", "tom &amp; jerry");
		CHECK(page.begins_with("<!DOCTYPE html>"));

		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(200, 100));
		view->load_html_string(page.replace("</body>", "<p id='p'>hi</p></body>"));
		view->update_now();
		const Ref<HtmlElement> title = view->query_selector("head > title");
		REQUIRE(title.is_valid());
		// The name is escaped: a file called "tom &amp; jerry" keeps its name instead of becoming "tom & jerry".
		CHECK(title->get_text_content() == "tom &amp; jerry");
		CHECK(view->query_selector("body > p#p").is_valid());
		memdelete(view);
	}
}
#endif

} // namespace TestHtmlUINewFile
