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

// The addresses get_css_warnings() reports as remote-file, each with its line.
inline Vector<Pair<String, int>> remote_files(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html, "res://t.html");
	view->update_now();
	Vector<Pair<String, int>> found;
	for (const Variant &v : view->get_css_warnings()) {
		const Dictionary w = v;
		if (String(w["kind"]) == "remote-file") {
			found.push_back(Pair<String, int>(String(w["value"]), int(w["line"])));
		}
	}
	memdelete(view);
	return found;
}

inline void check_one_remote_file(const String &p_html, const String &p_url, int p_line) {
	INFO(p_html.utf8().get_data());
	const Vector<Pair<String, int>> found = remote_files(p_html);
	REQUIRE(found.size() == 1);
	CHECK(found[0].first == p_url);
	CHECK(found[0].second == p_line);
}

TEST_CASE("[HtmlUI][DesignExports] an element that loads a file from a web address is reported, with its line") {
	check_one_remote_file("<p>x</p>\n<img src=\"https://cdn.example/a.png\">", "https://cdn.example/a.png", 2);
	check_one_remote_file("<picture>\n<source srcset=\"//cdn.example/w_10,h_10/a.webp 1x, a@2.webp 2x\"><img src=\"a.png\"></picture>", "//cdn.example/w_10,h_10/a.webp", 2);
	check_one_remote_file("<img srcset=\"a.png 1x, HTTP://cdn.example/b.png 2x\">", "HTTP://cdn.example/b.png", 1);
	check_one_remote_file("<video src=\"https://cdn.example/a.ogv\"></video>", "https://cdn.example/a.ogv", 1);
	check_one_remote_file("<video poster=\"https://cdn.example/p.png\"></video>", "https://cdn.example/p.png", 1);
	check_one_remote_file("<video>\n<source src=\"http://cdn.example/a.ogv\"></video>", "http://cdn.example/a.ogv", 2);
	check_one_remote_file("<audio src=\"//cdn.example/a.ogg\"></audio>", "//cdn.example/a.ogg", 1);
	check_one_remote_file("<input type=\"image\" src=\"https://cdn.example/go.png\">", "https://cdn.example/go.png", 1);
}

TEST_CASE("[HtmlUI][DesignExports] a url() of a web address is reported, with its line") {
	const char *properties[] = { "background-image: url(https://x.example/a.png)", "background: url(\"https://x.example/a.png\") no-repeat",
		"border-image: url(https://x.example/a.png) 30", "mask-image: url(https://x.example/a.png)", "mask: url(https://x.example/a.png)",
		"list-style-image: url(https://x.example/a.png)", "list-style: square url(https://x.example/a.png)", "cursor: url(https://x.example/a.png), pointer" };
	for (const char *property : properties) {
		check_one_remote_file("<style>\np {\n" + String(property) + ";\n}\n</style><p>x</p>", "https://x.example/a.png", 3);
		check_one_remote_file("<p>x</p>\n<p style='" + String(property) + "'>y</p>", "https://x.example/a.png", 2);
	}
	check_one_remote_file("<style>\n@media (min-width: 10px) { @keyframes k { to { background-image: url(//x.example/k.png) } } }</style>", "//x.example/k.png", 2);
	check_one_remote_file("<style>\n@font-face { font-family: F;\nsrc: url(\"https://x.example/f.woff2\"); }</style>", "https://x.example/f.woff2", 3);
	check_one_remote_file("<style>@font-face { font-family: F; src: url(//x.example/f.woff2) }</style>", "//x.example/f.woff2", 1);
}

TEST_CASE("[HtmlUI][DesignExports] a web address is reported once, and data: URIs and project files are not reported") {
	CHECK(remote_files("<img src=\"https://x.example/a.png\"><img src=\"https://x.example/a.png\"><p style=\"background-image: url(https://x.example/a.png)\">x</p>"
					   "<style>p { cursor: url(https://x.example/a.png), auto }</style>")
					.size() == 1);
	CHECK(remote_files("<img src=\"data:image/png;base64,AAAA\" srcset=\"data:image/png;base64,AAAA 2x\"><img src=\"res://a.png\"><img src=\"a.png\">"
					   "<a href=\"https://x.example/\">link</a><video src=\"a.ogv\" poster=\"b.png\"></video>"
					   "<style>p { background-image: url(data:image/svg+xml,x), url(a.png), url(res://b.png), url(#c) } @font-face { font-family: F; src: url(f.woff2) }</style><p>x</p>")
					.is_empty());
}

} // namespace TestHtmlUIDesignExports
