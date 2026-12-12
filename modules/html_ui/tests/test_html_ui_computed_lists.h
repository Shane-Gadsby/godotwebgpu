/**************************************************************************/
/*  test_html_ui_computed_lists.h                                         */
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

// getComputedStyle leftovers of task 269 (task 339), each expected value being what Chrome 159 reports for the same markup: a background
// longhand keeps the list it was written with whatever the number of images (a position list longer than the layers, one size for two
// images, `none, none`), and a specified width, height or padding is truncated to 1/64 px wherever it is read (a container query's
// width, the cqw unit, a grid's own width and so the last fr track).

namespace TestHtmlUIComputedLists {

using namespace HtmlUI;

static const char *STANDARDS = "<!DOCTYPE html>";

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(1000, 600));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String computed(HtmlView *p_view, const String &p_id, const String &p_prop) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_computed_style(p_prop);
}

struct Row {
	const char *id;
	const char *prop;
	const char *expected;
};

static void check_rows(HtmlView *p_view, const Row *p_rows, int p_count) {
	for (int i = 0; i < p_count; i++) {
		CHECK_MESSAGE(computed(p_view, p_rows[i].id, p_rows[i].prop) == p_rows[i].expected, p_rows[i].id, " ", p_rows[i].prop);
	}
}

TEST_CASE("[HtmlUI][ComputedLists] a background-position list longer than the layers keeps every entry") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<body>
<div id="a" style="background-image:linear-gradient(red,blue),linear-gradient(blue,red);background-position:1px 2px,3px 4px,5px 6px"></div>
<div id="b" style="background-image:linear-gradient(red,blue);background-position:1px 2px,3px 4px,5px 6px"></div>
<div id="c" style="background-position-x:1px,2px,3px"></div>
<div id="d" style="background-position-x:1px,2px,3px;background-position-y:5px,6px"></div>
<div id="e" style="background-position-x:1px,2px;background-position-y:5px,6px,7px"></div>
<div id="f" style="background-image:linear-gradient(red,blue),linear-gradient(blue,red),linear-gradient(red,blue);background-position:1px 2px"></div>
<div id="g" style="background-image:linear-gradient(red,blue),linear-gradient(blue,red),linear-gradient(red,blue);background-position-x:1px,2px"></div>
</body>)HTML");
	static const Row ROWS[] = {
		{ "a", "background-position", "1px 2px, 3px 4px, 5px 6px" },
		{ "a", "background-position-x", "1px, 3px, 5px" },
		{ "a", "background-position-y", "2px, 4px, 6px" },
		{ "b", "background-position", "1px 2px, 3px 4px, 5px 6px" },
		{ "b", "background-position-x", "1px, 3px, 5px" },
		{ "c", "background-position-x", "1px, 2px, 3px" },
		{ "c", "background-position", "1px 0%, 2px 0%, 3px 0%" },
		{ "d", "background-position", "1px 5px, 2px 6px, 3px 5px" },
		{ "e", "background-position", "1px 5px, 2px 6px, 1px 7px" },
		{ "f", "background-position-x", "1px" },
		{ "f", "background-position-y", "2px" },
		{ "g", "background-position-x", "1px, 2px" },
		{ "g", "background-position", "1px 0%, 2px 0%" },
	};
	check_rows(view, ROWS, sizeof(ROWS) / sizeof(Row));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ComputedLists] background-size, -repeat and the other lists print what was written, one initial value when nothing was") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<body>
<div id="a" style="background-image:linear-gradient(red,blue),linear-gradient(blue,red)"></div>
<div id="b" style="background-image:linear-gradient(red,blue),linear-gradient(blue,red),linear-gradient(red,blue);background-size:10px,20px 30px;background-repeat:no-repeat;background-origin:border-box,content-box;background-position-x:4px"></div>
<div id="c" style="background:linear-gradient(red,blue) no-repeat,none"></div>
<div id="d" style="background-image:none,none;background-size:5px,6px,7px;background-repeat:space,round"></div>
<div id="e" style="background-image:linear-gradient(red,blue),linear-gradient(blue,red);background-clip:content-box;background-attachment:fixed;background-blend-mode:multiply"></div>
<div id="f" style="background-size:10px,20px 30px,cover;background-repeat:no-repeat,repeat-x"></div>
<div id="g" style="background-image:linear-gradient(red,blue);background-repeat:repeat repeat,no-repeat no-repeat,repeat no-repeat"></div>
</body>)HTML");
	static const Row ROWS[] = {
		{ "a", "background-size", "auto" },
		{ "a", "background-repeat", "repeat" },
		{ "a", "background-origin", "padding-box" },
		{ "a", "background-clip", "border-box" },
		{ "a", "background-attachment", "scroll" },
		{ "a", "background-blend-mode", "normal" },
		{ "a", "background-position", "0% 0%" },
		{ "b", "background-size", "10px auto, 20px 30px" },
		{ "b", "background-repeat", "no-repeat" },
		{ "b", "background-origin", "border-box, content-box" },
		{ "b", "background-position", "4px 0%" },
		{ "b", "background-clip", "border-box" },
		{ "c", "background-size", "auto, auto" },
		{ "c", "background-repeat", "no-repeat, repeat" },
		{ "c", "background-position", "0% 0%, 0% 0%" },
		{ "c", "background-origin", "padding-box, padding-box" },
		{ "d", "background-size", "5px auto, 6px auto, 7px auto" },
		{ "d", "background-repeat", "space, round" },
		{ "e", "background-clip", "content-box" },
		{ "e", "background-attachment", "fixed" },
		{ "e", "background-blend-mode", "multiply" },
		{ "f", "background-size", "10px auto, 20px 30px, cover" },
		{ "f", "background-repeat", "no-repeat, repeat-x" },
		{ "g", "background-repeat", "repeat, no-repeat, repeat-x" },
	};
	check_rows(view, ROWS, sizeof(ROWS) / sizeof(Row));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ComputedLists] background-image: none, none keeps both entries") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<body>
<div id="a" style="background-image:none,none"></div>
<div id="b" style="background-image:none"></div>
<div id="c" style="background-image:none,none,none"></div>
<div id="d" style="background:none,none"></div>
<div id="e" style="background:red"></div>
<div id="f" style="background-image:none,linear-gradient(red,blue)"></div>
<div id="g"></div>
</body>)HTML");
	static const Row ROWS[] = {
		{ "a", "background-image", "none, none" },
		{ "b", "background-image", "none" },
		{ "c", "background-image", "none, none, none" },
		{ "c", "background-repeat", "repeat" },
		{ "c", "background-size", "auto" },
		{ "d", "background-image", "none, none" },
		{ "d", "background-repeat", "repeat, repeat" },
		{ "d", "background-position", "0% 0%, 0% 0%" },
		{ "e", "background-image", "none" },
		{ "e", "background-repeat", "repeat" },
		{ "f", "background-image", "none, linear-gradient(rgb(255, 0, 0), rgb(0, 0, 255))" },
		{ "g", "background-image", "none" },
	};
	check_rows(view, ROWS, sizeof(ROWS) / sizeof(Row));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ComputedLists] an inherited background list keeps its length") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<body>
<div style="background-position-x:1px,2px,3px;background-size:5px"><div id="a" style="background-position-x:inherit;background-size:inherit"></div><div id="b" style="background-position-x:initial"></div></div>
</body>)HTML");
	static const Row ROWS[] = {
		{ "a", "background-position-x", "1px, 2px, 3px" },
		{ "a", "background-size", "5px auto" },
		{ "b", "background-position-x", "0%" },
	};
	check_rows(view, ROWS, sizeof(ROWS) / sizeof(Row));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ComputedLists] container query sizes, cqw and grid tracks use Blink's 1/64 px truncation, and an item with a definite size holds its fr track open") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<html><head><style>*{margin:0}</style></head><body>
<div id="a" style="container-type:inline-size;width:777.7px"><div id="a1" style="width:100cqw">x</div></div>
<div style="display:flex"><div id="b0" style="container-type:inline-size;width:777.7px"><div id="b1" style="width:100cqw">x</div></div></div>
<div style="display:grid"><div id="c0" style="container-type:inline-size;width:777.7px"><div id="c1" style="width:100cqw">x</div></div></div>
<div id="d" style="display:grid;container-type:inline-size;width:777.7px;grid-template-columns:1fr 1fr 1fr"><div id="d1" style="width:100cqw">x</div></div>
<div id="e" style="display:grid;width:777.7px;grid-template-columns:1fr 1fr 1fr"><div id="e1">x</div></div>
<div id="f" style="container-type:inline-size;width:50.1234%"><div id="f1" style="width:100cqw">x</div></div>
<div id="g" style="container-type:inline-size;width:123.45px"><div id="g1" style="width:100cqw">x</div></div>
<div id="h" style="display:flex;container-type:inline-size;width:777.7px;padding:0 10.3px"><div id="h1" style="width:100cqw">x</div></div>
<div id="i" style="display:flex;container-type:size;width:777.7px;height:333.3px"><div id="i1" style="width:100cqw;height:100cqh">x</div></div>
<div style="display:grid;grid-template-columns:200.3px"><div id="j0" style="container-type:inline-size"><div id="j1" style="width:100cqw">x</div></div></div>
<div style="display:flex;width:777.7px"><div id="k0" style="container-type:inline-size;flex:1"><div id="k1" style="width:100cqw">x</div></div></div>
<div id="m" style="display:grid;width:500px;grid-template-columns:1fr 1fr 1fr"><div style="width:300px">x</div></div>
<div id="n" style="display:grid;width:500px;grid-template-columns:1fr 1fr 1fr"><div style="width:300px;overflow:hidden">x</div></div>
<div id="o" style="display:grid;width:500px;grid-template-columns:1fr 1fr 1fr"><div style="width:300px;max-width:200px">x</div></div>
<div id="p" style="display:grid;width:500px;grid-template-columns:1fr 1fr 1fr"><div style="width:60%">x</div></div>
<div id="q" style="display:grid;width:500px;height:500px;grid-template-rows:1fr 1fr 1fr"><div style="height:300px">x</div></div>
<div id="r" style="display:grid;width:500px;height:500px;grid-template-rows:1fr 1fr 1fr"><div style="height:30%">x</div></div>
<div id="l" style="display:grid;container-type:inline-size;width:123.45px;grid-template-columns:1fr 2fr"><div id="l1">x</div></div>
</body></html>)HTML");
	static const Row ROWS[] = {
		{ "a1", "width", "777.688px" },
		{ "b0", "width", "777.688px" },
		{ "b1", "width", "777.688px" },
		{ "c0", "width", "777.688px" },
		{ "c1", "width", "777.688px" },
		{ "d", "width", "777.688px" },
		{ "d", "grid-template-columns", "777.688px 0px 0px" },
		{ "d1", "width", "777.688px" },
		{ "e", "width", "777.688px" },
		{ "e", "grid-template-columns", "259.219px 259.234px 259.219px" },
		{ "e1", "width", "259.219px" },
		{ "f1", "width", "501.219px" },
		{ "g1", "width", "123.438px" },
		{ "h", "width", "777.688px" },
		{ "h1", "width", "777.688px" },
		{ "i", "height", "333.297px" },
		{ "i1", "width", "777.688px" },
		{ "i1", "height", "333.297px" },
		{ "j1", "width", "200.297px" },
		{ "k1", "width", "777.688px" },
		{ "m", "grid-template-columns", "300px 100px 100px" },
		{ "n", "grid-template-columns", "300px 100px 100px" },
		{ "o", "grid-template-columns", "200px 150px 150px" },
		{ "p", "grid-template-columns", "166.656px 166.672px 166.672px" },
		{ "q", "grid-template-rows", "300px 100px 100px" },
		{ "r", "grid-template-rows", "166.656px 166.672px 166.672px" },
		{ "l", "grid-template-columns", "41.1406px 82.2969px" },
		{ "l1", "width", "41.1406px" },
	};
	check_rows(view, ROWS, sizeof(ROWS) / sizeof(Row));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ComputedLists] @container conditions see the truncated width") {
	HtmlView *view = make_view(String(STANDARDS) + R"HTML(<html><head><style>*{margin:0}
.p{container-type:inline-size;width:777.7px}
.c{width:10px}
@container (width: 777.6875px) { .c{width:20px} }
</style></head><body>
<div class="p" style="display:grid"><div id="a" class="c">x</div></div>
<div class="p" style="display:flex"><div id="b" class="c">x</div></div>
</body></html>)HTML");
	CHECK(computed(view, "a", "width") == "20px");
	CHECK(computed(view, "b", "width") == "20px");
	memdelete(view);
}

} // namespace TestHtmlUIComputedLists
