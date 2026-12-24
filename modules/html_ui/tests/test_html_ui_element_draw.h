/**************************************************************************/
/*  test_html_ui_element_draw.h                                           */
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

#include "core/error/error_macros.h"
#include "core/object/callable_mp.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/paint/element_draw.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// HtmlElement.on_draw() and queue_draw() (task 641): drawing inside an element with CanvasItem's calls. The callback goes through the
// paint ops of a -godot-stylebox, so where it sits (after the background, under the text and the children, inside the clips of the
// elements around it) is the op order of the display list, and when it is called is when the painter records the element's chunk.
// How it looks on each renderer is tests/pixel/on_draw_run.sh.

namespace TestHtmlUIElementDraw {

using namespace HtmlUI;

struct Drawer : public Object {
	int calls = 0;
	Size2 last_size;
	Ref<HtmlDrawContext> kept;
	void draw(const Ref<HtmlDrawContext> &p_context) {
		calls++;
		last_size = p_context->get_size();
		kept = p_context;
		p_context->draw_rect(Rect2(0, 0, 10, 10), Color(1, 0, 0));
	}
};

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>", "res://element_draw.html");
	view->update_now();
	return view;
}

static int index_of(const DisplayList &p_list, PaintOpType p_type, int p_from = 0) {
	for (int i = p_from; i < p_list.ops.size(); i++) {
		if (p_list.ops[i].type == p_type) {
			return i;
		}
	}
	return -1;
}

static int count_ops(const DisplayList &p_list, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][ElementDraw] the callback is called when the element is painted, with the size of its border box") {
	HtmlView *view = make_view("<div id='a' style='width:120px;height:80px;padding:5px'></div>");
	Drawer drawer;
	Ref<HtmlElement> a = view->get_element_by_id("a");
	REQUIRE(a.is_valid());
	CHECK(count_ops(view->get_display_list(), PAINT_STYLEBOX) == 0);
	a->on_draw(callable_mp(&drawer, &Drawer::draw));
	view->update_now();
	CHECK(drawer.calls == 1);
	CHECK(drawer.last_size == Size2(130, 90));
	CHECK(count_ops(view->get_display_list(), PAINT_STYLEBOX) == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ElementDraw] queue_draw calls the callback again, and the builder makes the chunk of the element again and no other") {
	// Two positioned cards, each a chunk of its own: the second has boxes in it that a rebuild would count.
	HtmlView *view = make_view("<div style='position:relative;width:60px;height:60px'><div id='a' style='width:50px;height:50px'></div></div><div style='position:relative;width:60px;height:60px;background:#eee'><div style='height:40px;background:#ddd'><div style='height:30px;background:#ccc'><div style='height:20px;background:#bbb'></div></div></div></div>");
	Drawer da;
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->on_draw(callable_mp(&da, &Drawer::draw));
	view->update_now();
	REQUIRE(da.calls == 1);
	view->update_now();
	CHECK(da.calls == 1); // nothing changed: nothing is drawn again
	a->queue_draw();
	view->update_now();
	CHECK(da.calls == 2);
	const PaintCache &pc = view->get_paint_cache();
	CHECK_MESSAGE(!pc.full_rebuild, "the page was built again whole");
	CHECK_MESSAGE(pc.chunks_rebuilt == 1, "chunks_rebuilt=", pc.chunks_rebuilt);
	CHECK_MESSAGE(pc.ops_rebuilt <= 2, "ops_rebuilt=", pc.ops_rebuilt);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ElementDraw] the drawing sits after the background and before the text of the element, inside the clips around it") {
	HtmlView *view = make_view("<div id='clip' style='width:100px;height:100px;overflow:hidden;border-radius:30px'><div id='g' style='height:100px;background:#eee'><span>text</span></div></div>");
	Drawer drawer;
	view->get_element_by_id("g")->on_draw(callable_mp(&drawer, &Drawer::draw));
	view->update_now();
	REQUIRE(drawer.calls >= 1);
	const DisplayList &list = view->get_display_list();
	const int clip = index_of(list, PAINT_PUSH_CLIP);
	const int draw = index_of(list, PAINT_STYLEBOX);
	const int text = index_of(list, PAINT_TEXT);
	const int pop = index_of(list, PAINT_POP_CLIP, MAX(draw, 0));
	REQUIRE(clip >= 0);
	REQUIRE(draw >= 0);
	REQUIRE(text >= 0);
	CHECK(clip < draw);
	CHECK(draw < text);
	CHECK(pop > draw);
	// The background of the same element is under it.
	bool background_before = false;
	for (int i = clip; i < draw; i++) {
		background_before = background_before || list.ops[i].type == PAINT_BOX;
	}
	CHECK(background_before);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ElementDraw] an element that clips has its drawing inside its own clip, before its children") {
	HtmlView *view = make_view("<div id='g' style='width:100px;height:60px;overflow:hidden;border-radius:30px'><span>text</span></div>");
	Drawer drawer;
	view->get_element_by_id("g")->on_draw(callable_mp(&drawer, &Drawer::draw));
	view->update_now();
	REQUIRE(drawer.calls >= 1);
	const DisplayList &list = view->get_display_list();
	const int clip = index_of(list, PAINT_PUSH_CLIP);
	const int draw = index_of(list, PAINT_STYLEBOX);
	const int text = index_of(list, PAINT_TEXT);
	const int pop = index_of(list, PAINT_POP_CLIP, MAX(draw, 0));
	REQUIRE(clip >= 0);
	REQUIRE(draw >= 0);
	REQUIRE(text >= 0);
	CHECK(clip < draw);
	CHECK(draw < text);
	CHECK(pop > text);
	CHECK(count_ops(list, PAINT_STYLEBOX) == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ElementDraw] an empty Callable takes the drawing away") {
	HtmlView *view = make_view("<div id='a' style='width:50px;height:50px'></div>");
	Drawer drawer;
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->on_draw(callable_mp(&drawer, &Drawer::draw));
	view->update_now();
	REQUIRE(drawer.calls == 1);
	a->on_draw(Callable());
	view->update_now();
	CHECK(count_ops(view->get_display_list(), PAINT_STYLEBOX) == 0);
	a->queue_draw();
	view->update_now();
	CHECK(drawer.calls == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ElementDraw] a context kept past the callback refuses to draw") {
	HtmlView *view = make_view("<div id='a' style='width:50px;height:50px'></div>");
	Drawer drawer;
	view->get_element_by_id("a")->on_draw(callable_mp(&drawer, &Drawer::draw));
	view->update_now();
	REQUIRE(drawer.kept.is_valid());
	ERR_PRINT_OFF;
	drawer.kept->draw_line(Vector2(), Vector2(5, 5), Color(1, 1, 1));
	ERR_PRINT_ON;
	// (The call printed an error and drew nothing; the context is still the one the next paint hands over.)
	view->get_element_by_id("a")->queue_draw();
	view->update_now();
	CHECK(drawer.calls == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ElementDraw] an element that was freed is not drawn, and a new one in its place is not either") {
	HtmlView *view = make_view("<div id='a' style='width:50px;height:50px'></div><div id='b' style='width:50px;height:50px'></div>");
	Drawer drawer;
	view->get_element_by_id("a")->on_draw(callable_mp(&drawer, &Drawer::draw));
	view->update_now();
	REQUIRE(drawer.calls == 1);
	view->get_element_by_id("a")->remove();
	view->get_element_by_id("b")->set_style("height", "60px");
	view->update_now();
	CHECK(count_ops(view->get_display_list(), PAINT_STYLEBOX) == 0);
	CHECK(drawer.calls == 1);
	memdelete(view);
}

} // namespace TestHtmlUIElementDraw
