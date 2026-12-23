/**************************************************************************/
/*  test_html_ui_compositing.h                                            */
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

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_view.h"

// How opacity, filters and clips are put into canvas groups and offscreen pictures (task 224): what the display list holds for a page.
// How it looks is the pixel harness's job (tests/pixel/fixtures/opacity_group, filter_nested_clip, backdrop_in_group, ...), against Chrome.

namespace TestHtmlUICompositing {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

struct Counts {
	int plain_layers = 0; // opacity < 1 layers that are modulates
	int group_layers = 0; // opacity < 1 layers that are canvas groups
	int viewports = 0;
	int filtered_viewports = 0;
	int filters = 0;
	int backdrops = 0;
	int polygons_or_clips_rounded = 0;
};

static Counts count(const DisplayList &p_list) {
	Counts c;
	for (const PaintOp &op : p_list.ops) {
		if (op.type == PAINT_PUSH_LAYER) {
			if (op.x().viewport_index >= 0) {
				c.viewports++;
				c.filtered_viewports += p_list.viewports[op.x().viewport_index].filter >= 0 ? 1 : 0;
			} else if (op.x().filter_index >= 0) {
				c.filters++;
			} else if (op.x().opacity < 1.0f && op.resource_index < 0 && op.x().mask_index < 0) {
				(op.group_opacity ? c.group_layers : c.plain_layers)++;
			}
		} else if (op.type == PAINT_BACKDROP_FILTER) {
			c.backdrops++;
		} else if (op.type == PAINT_PUSH_CLIP && op.shape.is_rounded()) {
			c.polygons_or_clips_rounded++;
		}
	}
	return c;
}

TEST_CASE("[HtmlUI][Compositing] opacity is a group only where what is inside overlaps") {
	// A lone box, and text-free siblings that do not touch: the modulate is right, and costs nothing more.
	HtmlView *a = make_view("<div style='opacity:.5;width:50px;height:50px;background:#c33'></div>");
	Counts c = count(a->get_display_list());
	CHECK(c.plain_layers == 1);
	CHECK(c.group_layers == 0);
	memdelete(a);
	HtmlView *b = make_view("<div style='opacity:.5;position:relative;height:60px'><div style='position:absolute;left:0;top:0;width:50px;height:50px;background:#c33'></div><div style='position:absolute;left:60px;top:0;width:50px;height:50px;background:#36c'></div></div>");
	c = count(b->get_display_list());
	CHECK(c.plain_layers == 1);
	CHECK(c.group_layers == 0);
	memdelete(b);

	// A box with something over it: one picture that fades, a canvas group.
	HtmlView *d = make_view("<div style='opacity:.5;width:80px;height:60px;background:#c33'><div style='width:40px;height:30px;background:#36c'></div></div>");
	c = count(d->get_display_list());
	CHECK(c.group_layers == 1);
	CHECK(c.plain_layers == 0);
	CHECK(c.viewports == 0);
	memdelete(d);

	// A border alone has an empty middle: what is inside it is not under it.
	HtmlView *e = make_view("<div style='opacity:.5;width:80px;height:60px;border:4px solid #c33'><div style='width:40px;height:30px;background:#36c'></div></div>");
	c = count(e->get_display_list());
	CHECK(c.group_layers == 0);
	memdelete(e);

	// Overlap with something a canvas group cannot hold (a rounded clip): an offscreen picture of its own.
	HtmlView *f = make_view("<div style='opacity:.5;width:80px;height:60px;background:#c33'><div style='width:40px;height:30px;border-radius:12px;overflow:hidden;background:#36c'></div></div>");
	c = count(f->get_display_list());
	CHECK(c.viewports == 1);
	CHECK(c.group_layers == 0);
	memdelete(f);
}

TEST_CASE("[HtmlUI][Compositing] a filter around a rounded clip takes the picture of the element in a viewport") {
	HtmlView *a = make_view("<div style='filter:blur(2px);width:80px;height:60px'><div style='width:70px;height:50px;border-radius:12px;overflow:hidden;background:#36c'></div></div>");
	Counts c = count(a->get_display_list());
	CHECK(c.filtered_viewports == 1);
	CHECK(c.filters == 0); // the filter is the viewport's, not a group of the page
	memdelete(a);
	HtmlView *b = make_view("<div style='filter:blur(2px);width:80px;height:60px'><div style='width:70px;height:50px;background:#36c'></div></div>");
	c = count(b->get_display_list());
	CHECK(c.filtered_viewports == 0);
	CHECK(c.filters == 1);
	memdelete(b);
}

TEST_CASE("[HtmlUI][Compositing] a backdrop-filter inside an opacity or a filter keeps its pass, in the picture it fades") {
	HtmlView *a = make_view("<div style='opacity:.8;width:120px;height:90px;background:#c33'><div style='width:60px;height:40px;backdrop-filter:blur(4px)'></div></div>");
	Counts c = count(a->get_display_list());
	CHECK(c.viewports == 1);
	CHECK(c.backdrops == 1);
	memdelete(a);
	HtmlView *b = make_view("<div style='filter:saturate(2);width:120px;height:90px;background:#c33'><div style='width:60px;height:40px;backdrop-filter:blur(4px)'></div></div>");
	c = count(b->get_display_list());
	CHECK(c.filtered_viewports == 1);
	CHECK(c.backdrops == 1);
	memdelete(b);
}

TEST_CASE("[HtmlUI][Compositing] background-blend-mode is a list that repeats over the layers") {
	TestHtmlUIStyle::Page p("<div id=a></div><div id=b></div>", "#a { background-image: linear-gradient(red, blue), linear-gradient(blue, red), linear-gradient(red, red); background-blend-mode: multiply, screen }"
																" #b { background-image: linear-gradient(red, blue); background-blend-mode: wobble }");
	CHECK(p.computed("a", "background-blend-mode") == "multiply, screen"); // Chrome keeps the list as written, it is only cycled when painting
	CHECK(p.computed("b", "background-blend-mode") == "normal");
}

TEST_CASE("[HtmlUI][Compositing] background-blend-mode makes the background a picture with a layer per blended image") {
	HtmlView *a = make_view("<div style='width:80px;height:60px;background-color:#c33;background-image:linear-gradient(#36c,#fc0);background-blend-mode:multiply'></div>");
	CHECK(count(a->get_display_list()).viewports == 2); // the isolated background, and the image blending in it
	memdelete(a);
	HtmlView *b = make_view("<div style='width:80px;height:60px;background-color:#c33;background-image:linear-gradient(#36c,#fc0),linear-gradient(#fc0,#36c);background-blend-mode:normal,screen'></div>");
	CHECK(count(b->get_display_list()).viewports == 2);
	memdelete(b);
	HtmlView *c = make_view("<div style='width:80px;height:60px;background-color:#c33;background-image:linear-gradient(#36c,#fc0)'></div>");
	CHECK(count(c->get_display_list()).viewports == 0); // nothing blends: no picture
	memdelete(c);
}

TEST_CASE("[HtmlUI][Compositing] a filter list of a shader and CSS functions is a chain of steps, one picture each") {
	const String shader = OS::get_singleton()->get_temp_path().path_join("html_ui_compositing_tint.gdshader");
	Ref<FileAccess> f = FileAccess::open(shader, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string("shader_type canvas_item;\nvoid fragment() { COLOR = vec4(1.0, 0.0, 0.0, 1.0); }\n");
	f.unref();
	auto chain_of = [&](const String &p_filter) {
		HtmlView *view = memnew(HtmlView);
		view->set_content_minimum_size(false);
		view->set_size(Size2(400, 300));
		view->set_allowed_roots(PackedStringArray({ "res://", OS::get_singleton()->get_temp_path() }));
		view->load_html_string("<body style='margin:0'><div style='width:80px;height:60px;background:#36c;filter:" + p_filter + "'></div></body>");
		view->update_now();
		Vector<int> kinds; // 0 filter, 1 material
		for (const ViewportSpec &vs : view->get_display_list().viewports) {
			for (const ViewportStage &st : vs.stages) {
				kinds.push_back(st.filter >= 0 ? 0 : 1);
			}
		}
		memdelete(view);
		return kinds;
	};
	Vector<int> kinds = chain_of("url(" + shader + ") blur(2px)");
	REQUIRE(kinds.size() == 2);
	CHECK(kinds[0] == 1);
	CHECK(kinds[1] == 0);
	kinds = chain_of("blur(2px) url(" + shader + ") drop-shadow(2px 2px 2px #000)");
	REQUIRE(kinds.size() == 3);
	CHECK(kinds[0] == 0);
	CHECK(kinds[1] == 1);
	CHECK(kinds[2] == 0);
	// Two drop-shadows with a blur are a chain too: the second is cast by a picture with the first in it. Hard ones are not.
	kinds = chain_of("drop-shadow(2px 2px 3px #000) drop-shadow(0 0 8px #0ff) drop-shadow(0 0 16px #ff0)");
	CHECK(kinds.size() == 3);
	CHECK(chain_of("drop-shadow(2px 2px 0 #000) drop-shadow(4px 4px 0 #0ff) drop-shadow(0 0 8px #ff0)").size() == 0);
	// A shader alone, or CSS functions alone, is the layer it always was.
	CHECK(chain_of("url(" + shader + ")").size() == 0);
	CHECK(chain_of("blur(2px) saturate(2)").size() == 0);
}

} // namespace TestHtmlUICompositing
