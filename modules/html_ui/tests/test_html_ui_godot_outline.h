/**************************************************************************/
/*  test_html_ui_godot_outline.h                                          */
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

#include "core/io/image.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_view.h"

// Task 661: -godot-outline, a ring round the glyphs of the text and the raster pictures of an element, drawn with no filter group.

namespace TestHtmlUIGodotOutline {

using namespace HtmlUI;

static String make_png(const String &p_name) {
	Ref<Image> img = Image::create_empty(8, 8, false, Image::FORMAT_RGBA8);
	img->fill(Color(1, 0, 0, 1));
	const String path = OS::get_singleton()->get_temp_path().path_join("html_ui_godot_outline_" + p_name);
	img->save_png(path);
	return path;
}

static HtmlView *make_view(const String &p_html, const String &p_css = String()) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(300, 200));
	view->set_allowed_roots(PackedStringArray({ "res://", OS::get_singleton()->get_temp_path() }));
	if (!p_css.is_empty()) {
		view->add_stylesheet_string(p_css);
	}
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][GodotOutline] the value parses, serialises, inherits and keeps no record when it is none") {
	TestHtmlUIStyle::Page p("<div id=a><span id=b>x</span></div><div id=c>y</div><div id=d>z</div>",
			"#a { -godot-outline: 2px #f00 } #d { -godot-outline: 1px }");
	CHECK(p.style("a").inherited_ui().godot_outline.width == 2.0f);
	CHECK(p.style("a").inherited_ui().godot_outline.color == Color(1, 0, 0));
	CHECK(p.style("b").inherited_ui().godot_outline.width == 2.0f); // inherited, as -webkit-text-stroke is
	CHECK(p.style("c").inherited_ui_box.is_null());
	CHECK(p.computed("a", "-godot-outline") == "2px rgb(255, 0, 0)");
	CHECK(p.computed("c", "-godot-outline") == "none");
	CHECK(p.style("d").inherited_ui().godot_outline.current); // no colour: currentcolor, which follows the element's own `color`
	TestHtmlUIStyle::Page q("<div id=e>x</div>", "#e { color: #0f0; -godot-outline: 3px } #e.on { color: #00f }");
	CHECK(q.computed("e", "-godot-outline") == "3px rgb(0, 255, 0)");
	q.set_attr("e", "class", "on");
	CHECK(q.computed("e", "-godot-outline") == "3px rgb(0, 0, 255)");
	// Either order, none, and what is not a value.
	CHECK(TestHtmlUIStyle::value_of("-godot-outline", "#00f 3px") == "3px rgb(0, 0, 255)");
	CHECK(TestHtmlUIStyle::value_of("-godot-outline", "currentcolor 3px") == "3px rgb(0, 0, 0)");
	CHECK(TestHtmlUIStyle::value_of("-godot-outline", "none") == "none");
	CHECK(TestHtmlUIStyle::value_of("-godot-outline", "0px red") == "none");
	CHECK(TestHtmlUIStyle::value_of("-godot-outline", "red") == "<invalid>");
	CHECK(TestHtmlUIStyle::value_of("-godot-outline", "-1px red") == "<invalid>");
	CHECK(TestHtmlUIStyle::value_of("-godot-outline", "1px 2px") == "<invalid>");
	CHECK(TestHtmlUIStyle::value_of("-godot-outline", "1px red none") == "<invalid>");
}

TEST_CASE("[HtmlUI][GodotOutline] the width and the colour transition, and none grows from nothing") {
	TestHtmlUIStyle::Page p("<div id=a></div><div id=b></div>",
			"#a { -godot-outline: 0px #000; transition: -godot-outline 1s linear } #a.on { -godot-outline: 4px #fff }"
			"#b { -godot-outline: 2px #000; transition: -godot-outline 1s linear } #b.on { -godot-outline: 6px #fff }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.set_attr("a", "class", "on");
	p.set_attr("b", "class", "on");
	p.engine.animate(p.dom, p.result, 0.0);
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK(p.style("b").inherited_ui().godot_outline.width == doctest::Approx(4.0f));
	CHECK(p.style("b").inherited_ui().godot_outline.color.r == doctest::Approx(0.5f));
	// From none (the initial value of a style that names none, here 0px) the ring is a ring of no width in the target's colour.
	CHECK(p.style("a").inherited_ui().godot_outline.width == doctest::Approx(2.0f));
	p.engine.animate(p.dom, p.result, 1.5);
	CHECK(p.style("b").inherited_ui().godot_outline.width == doctest::Approx(6.0f));
	CHECK(p.style("b").inherited_ui().godot_outline.color == Color(1, 1, 1));
}

TEST_CASE("[HtmlUI][GodotOutline] a picture is drawn again as silhouettes in the outline's colour, with no group") {
	const String png = make_png("a.png");
	const String img = "<img id=i src='" + png + "' width=8 height=8>";
	HtmlView *plain = make_view(img);
	int plain_images = 0;
	for (const PaintOp &op : plain->get_display_list().ops) {
		plain_images += op.type == PAINT_IMAGE ? 1 : 0;
	}
	CHECK(plain_images == 1);
	memdelete(plain);

	HtmlView *one = make_view(img, "#i { -godot-outline: 1px #00f }");
	int images = 0, silhouettes = 0, layers = 0;
	for (const PaintOp &op : one->get_display_list().ops) {
		images += op.type == PAINT_IMAGE ? 1 : 0;
		silhouettes += op.type == PAINT_IMAGE && op.silhouette ? 1 : 0;
		layers += op.type == PAINT_PUSH_LAYER ? 1 : 0;
		if (op.silhouette) {
			CHECK(op.color == Color(0, 0, 1));
		}
	}
	CHECK(silhouettes == 8);
	CHECK(images == 9); // eight shifted copies and the picture
	CHECK(layers == 0);
	CHECK(one->get_display_list().filters.size() == 0);
	memdelete(one);

	// A wide ring has an inner one, and no condition of the drop-shadow chain's special case applies: a blurred, scaled, faded picture takes it.
	HtmlView *wide = make_view(img, "#i { -godot-outline: 4px red; opacity: 0.5; transform: scale(2); filter: blur(1px) }");
	int copies = 0;
	for (const PaintOp &op : wide->get_display_list().ops) {
		copies += op.type == PAINT_IMAGE && op.silhouette ? 1 : 0;
	}
	CHECK(copies == 24 + 12);
	memdelete(wide);

	HtmlView *inherited = make_view("<div style='-godot-outline: 1px #000'>" + img + "</div>");
	int inner = 0;
	for (const PaintOp &op : inherited->get_display_list().ops) {
		inner += op.type == PAINT_IMAGE && op.silhouette ? 1 : 0;
	}
	CHECK(inner == 8);
	memdelete(inherited);
}

TEST_CASE("[HtmlUI][GodotOutline] text gets a stroke under its fill, and an element without an outline none") {
	HtmlView *view = make_view("<p id=t style='margin:0;font-size:20px'>Hi</p><p id=u style='margin:0;font-size:20px;-godot-outline: 2px #f80'>Hi</p><p id=v style='margin:0;font-size:20px;color:#0a0;-godot-outline: 1px'>Hi</p>");
	int stroked = 0, plain = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type != PAINT_TEXT) {
			continue;
		}
		if (op.x().stroke_width > 0.0f) {
			stroked++;
			if (op.x().stroke_width == 2.0f) {
				CHECK(op.x().stroke_color == op.color); // no colour: the text's own
				continue;
			}
			CHECK(op.x().stroke_width == doctest::Approx(4.0f)); // a stroke is centred on the glyph's edge: twice the ring
			CHECK(op.x().stroke_color == Color(1, 136.0f / 255.0f, 0));
			CHECK(op.stroke_first);
		} else {
			plain++;
		}
	}
	CHECK(stroked == 2);
	CHECK(plain == 1);
	memdelete(view);
}

} // namespace TestHtmlUIGodotOutline
