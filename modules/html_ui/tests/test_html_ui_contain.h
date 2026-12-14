/**************************************************************************/
/*  test_html_ui_contain.h                                                */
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

#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The `contain` property (board task 343, leftover of 324): size, inline-size, layout, paint and style containment, strict and content,
// and what each does to layout, painting and incremental layout; and content-visibility on tables (Chrome ignores it on a table and
// skips what is in a cell or a caption).

namespace TestHtmlUIContain {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string("<style>body{margin:0}</style>" + p_html, String());
	view->update_now();
	return view;
}

static const Box &box_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const BoxId *b = p_view->get_layout_tree().node_to_box.getptr(e->get_node());
	REQUIRE(b);
	return p_view->get_layout_tree().boxes[*b];
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	return box_of(p_view, p_id).border_rect;
}

static String computed(HtmlView *p_view, const String &p_id, const String &p_property) {
	return p_view->get_computed_style(p_view->get_element_by_id(p_id), p_property);
}

static int count_text(const DisplayList &p_list) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == PAINT_TEXT ? 1 : 0;
	}
	return n;
}

static int count_clips(const DisplayList &p_list) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == PAINT_PUSH_CLIP ? 1 : 0;
	}
	return n;
}

// The index of the first box op painted with this colour, or -1.
static int box_op_index(const DisplayList &p_list, const Color &p_color) {
	for (int i = 0; i < p_list.ops.size(); i++) {
		if (p_list.ops[i].type == PAINT_BOX && p_list.ops[i].color.is_equal_approx(p_color)) {
			return i;
		}
	}
	return -1;
}

TEST_CASE("[HtmlUI][Contain] contain parses, serialises as Chrome does and is not inherited") {
	HtmlView *view = make_view(
			"<div id='a' style='contain:strict'><i id='ai'></i></div>"
			"<div id='b' style='contain:content'></div>"
			"<div id='c' style='contain:paint layout'></div>"
			"<div id='d' style='contain:style paint size layout'></div>"
			"<div id='e' style='contain:inline-size'></div>"
			"<div id='f' style='contain:size inline-size'></div>"
			"<div id='g' style='contain:paint paint'></div>"
			"<div id='h' style='contain:none paint'></div>"
			"<div id='i' style='contain:foo'></div>"
			"<div id='j' style='contain:layout style'></div>"
			"<div id='k' style='contain:strict;contain:'></div>"
			"<div id='l' style='contain:inline-size paint'></div>");
	CHECK(computed(view, "a", "contain") == "strict");
	CHECK(computed(view, "ai", "contain") == "none");
	CHECK(computed(view, "b", "contain") == "content");
	CHECK(computed(view, "c", "contain") == "layout paint");
	CHECK(computed(view, "d", "contain") == "strict"); // size layout style paint
	CHECK(computed(view, "e", "contain") == "inline-size");
	CHECK(computed(view, "f", "contain") == "none"); // size and inline-size are alternatives
	CHECK(computed(view, "g", "contain") == "none");
	CHECK(computed(view, "h", "contain") == "none"); // none stands alone
	CHECK(computed(view, "i", "contain") == "none");
	CHECK(computed(view, "j", "contain") == "layout style");
	CHECK(computed(view, "k", "contain") == "strict"); // an empty value is not valid: the earlier one stays
	CHECK(computed(view, "l", "contain") == "inline-size paint");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Contain] contain: size lays the box out as if it were empty, and contain-intrinsic-size gives it a size") {
	HtmlView *view = make_view(
			"<div id='a' style='contain:size;padding:5px'>some text<p>and a paragraph</p></div>"
			"<div id='b' style='contain:size;contain-intrinsic-size:100px 70px'>x</div>"
			"<div id='c' style='contain:size;display:inline-block'>zero</div>"
			"<div id='d' style='contain:size;display:inline-block;contain-intrinsic-size:120px 40px'>x</div>"
			"<div id='e' style='contain:size;display:flex;contain-intrinsic-height:44px'><div>a</div></div>"
			"<div id='f' style='contain:size;width:200px;min-height:50px'>x</div>"
			"<div id='g' style='contain:size;contain-intrinsic-size:100px 90px;height:30px'>x</div>");
	CHECK(rect_of(view, "a").size == Vector2(400, 10)); // padding only
	CHECK(rect_of(view, "b").size == Vector2(400, 70)); // a block still fills its width: the intrinsic width is for shrink-to-fit
	CHECK(rect_of(view, "c").size == Vector2(0, 0));
	CHECK(rect_of(view, "d").size == Vector2(120, 40));
	CHECK(rect_of(view, "e").size == Vector2(400, 44));
	CHECK(rect_of(view, "f").size == Vector2(200, 50));
	CHECK(rect_of(view, "g").size == Vector2(400, 30)); // a height beats the intrinsic one
	// The contents are still laid out (only the box's size ignores them), and they are not clipped by size containment.
	CHECK(box_of(view, "a").first_child != INVALID_BOX);
	CHECK(rect_of(view, "a").size.y == doctest::Approx(10.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Contain] the block size of a size-contained flex container is definite: its items stretch to it") {
	HtmlView *view = make_view(
			"<div id='e' style='contain:size;display:flex;contain-intrinsic-height:44px'><div id='i'>a</div><div id='j'>b</div></div>"
			"<div id='f' style='contain:size;display:flex'><div id='k'>a</div></div>"
			"<div id='g' style='contain:size;display:grid;contain-intrinsic-height:36px'><div id='l'>a</div></div>");
	CHECK(rect_of(view, "i").size.y == doctest::Approx(44.0f));
	CHECK(rect_of(view, "j").size.y == doctest::Approx(44.0f));
	CHECK(rect_of(view, "k").size.y == doctest::Approx(0.0f));
	CHECK(rect_of(view, "l").size.y == doctest::Approx(36.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Contain] contain: inline-size ignores the contents' width only") {
	HtmlView *view = make_view(
			"<div id='a' style='contain:inline-size;display:inline-block'>some text here<br>and more</div>"
			"<div id='b' style='contain:inline-size;width:300px'>text<p>second paragraph</p></div>");
	CHECK(rect_of(view, "a").size.x == doctest::Approx(0.0f));
	CHECK(rect_of(view, "a").size.y > 30.0f); // the block size is the contents'
	CHECK(rect_of(view, "b").size.x == doctest::Approx(300.0f));
	CHECK(rect_of(view, "b").size.y > 30.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Contain] size and inline-size containment do not make an independent formatting context") {
	// Chrome: `contain: size` lets a float beside it overlap it and a child's margin collapse through; container-type: size does not.
	HtmlView *view = make_view(
			"<div style='float:left;width:60px;height:40px'></div>"
			"<div id='a' style='contain:size;height:50px;width:200px'><p id='p' style='margin:25px 0 0'>x</p></div>"
			"<div style='clear:both'></div>"
			"<div style='float:left;width:60px;height:40px'></div>"
			"<div id='b' style='container-type:size;height:50px;width:200px'><p id='q' style='margin:25px 0 0'>x</p></div>");
	CHECK(rect_of(view, "a").position.x == doctest::Approx(0.0f));
	CHECK(rect_of(view, "p").position.y == doctest::Approx(rect_of(view, "a").position.y));
	CHECK(rect_of(view, "b").position.x == doctest::Approx(60.0f));
	CHECK(rect_of(view, "q").position.y == doctest::Approx(rect_of(view, "b").position.y + 25.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Contain] contain: layout and paint make a containing block for absolute and fixed boxes") {
	for (const char *value : { "layout", "paint", "strict", "content" }) {
		HtmlView *view = make_view(String("<div id='h' style='margin-left:20px;width:100px;height:60px;contain:") + value + "'>"
																															"<div id='a' style='position:absolute;right:0;bottom:0;width:20px;height:10px'></div>"
																															"<div id='x' style='position:fixed;left:0;top:0;width:15px;height:15px'></div></div>");
		INFO(value);
		CHECK(rect_of(view, "a").position == Vector2(100, 50));
		CHECK(rect_of(view, "x").position == Vector2(20, 0));
		memdelete(view);
	}
	// style and size alone do not.
	for (const char *value : { "style", "size", "inline-size" }) {
		HtmlView *view = make_view(String("<div id='h' style='margin-left:20px;width:100px;height:60px;contain:") + value + "'>"
																															"<div id='a' style='position:absolute;right:0;bottom:0;width:20px;height:10px'></div></div>");
		INFO(value);
		CHECK(rect_of(view, "a").position == Vector2(380, 290));
		memdelete(view);
	}
	// Not on a non-atomic inline: it has no box to be a containing block.
	HtmlView *view = make_view("<span id='s' style='contain:layout'>text<div id='a' style='position:absolute;right:0;bottom:0;width:20px;height:10px'></div></span>");
	CHECK(rect_of(view, "a").position == Vector2(380, 290));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Contain] contain: layout and paint make an independent formatting context") {
	HtmlView *view = make_view(
			"<div id='f' style='contain:layout;width:200px'><div style='float:left;width:30px;height:50px'></div></div>"
			"<div id='m' style='contain:paint;width:200px'><p id='p' style='margin:25px 0 0;height:10px'></p></div>"
			"<div id='after' style='height:5px'></div>"
			"<div style='float:left;width:60px;height:40px'></div>"
			"<div id='b' style='contain:layout;width:150px;height:30px'>beside a float</div>");
	CHECK(rect_of(view, "f").size.y == doctest::Approx(50.0f)); // the float is contained
	CHECK(rect_of(view, "m").size.y == doctest::Approx(35.0f)); // the child's margin does not collapse through
	CHECK(rect_of(view, "b").position.x == doctest::Approx(60.0f)); // it does not overlap the float beside it
	memdelete(view);
}

TEST_CASE("[HtmlUI][Contain] a layout-contained inline-block sits on its bottom margin edge, a paint-contained one keeps its baseline") {
	const String html = "<div style='font-size:16px;line-height:20px'><span style='display:inline-block;width:40px;height:50px'></span>"
						"<span id='b' style='display:inline-block;width:90px;%s'><span style='display:block;height:12px'>line one</span><span style='display:block;height:12px'>line two</span></span></div>";
	HtmlView *plain = make_view(vformat(html, ""));
	HtmlView *layout = make_view(vformat(html, "contain:layout"));
	HtmlView *paint = make_view(vformat(html, "contain:paint"));
	// The block of the layout-contained box ends on the baseline (the bottom of the 50px box beside it).
	CHECK(rect_of(layout, "b").position.y + rect_of(layout, "b").size.y == doctest::Approx(50.0f));
	CHECK(rect_of(plain, "b").position.y + rect_of(plain, "b").size.y != doctest::Approx(50.0f));
	CHECK(rect_of(paint, "b").position.y == doctest::Approx(rect_of(plain, "b").position.y));
	memdelete(plain);
	memdelete(layout);
	memdelete(paint);
}

TEST_CASE("[HtmlUI][Contain] contain: paint and layout make a stacking context") {
	const String html = "<div style='background:#ff0000;width:100px;height:100px'><div id='p' style='width:50px;height:50px;background:#00ff00;%s'>"
						"<div style='position:relative;z-index:-1;background:#0000ff;width:20px;height:20px'></div></div></div>";
	for (const char *value : { "contain:paint", "contain:layout" }) {
		HtmlView *with = make_view(vformat(html, value));
		HtmlView *without = make_view(vformat(html, "contain:style"));
		const DisplayList &a = with->get_display_list();
		const DisplayList &b = without->get_display_list();
		INFO(value);
		// A negative z-index child paints behind its ancestors' backgrounds, unless an ancestor is a stacking context: then it paints
		// over that ancestor's background.
		CHECK(box_op_index(a, Color(0, 0, 1)) > box_op_index(a, Color(0, 1, 0)));
		CHECK(box_op_index(b, Color(0, 0, 1)) < box_op_index(b, Color(1, 0, 0)));
		memdelete(with);
		memdelete(without);
	}
}

TEST_CASE("[HtmlUI][Contain] contain: paint clips what overflows the padding box, in painting, hit testing and scrollable overflow") {
	const String html = "<div id='box' style='width:100px;height:100px;%s'><div id='k' style='margin-left:150px;width:80px;height:40px;background:#ff00ff'></div>"
						"<div id='tall' style='height:700px'></div></div>";
	HtmlView *plain = make_view(vformat(html, ""));
	HtmlView *paint = make_view(vformat(html, "contain:paint"));
	HtmlView *clip = make_view(vformat(html, "overflow:clip"));
	CHECK(count_clips(paint->get_display_list()) > count_clips(plain->get_display_list()));
	CHECK(count_clips(paint->get_display_list()) == count_clips(clip->get_display_list()));
	// The overflow does not reach the document's scrollable area.
	CHECK(plain->get_layout_tree().document_scroll_size.y > 600.0f);
	CHECK(paint->get_layout_tree().document_scroll_size.y == doctest::Approx(clip->get_layout_tree().document_scroll_size.y));
	CHECK(paint->get_layout_tree().document_scroll_size.y < 400.0f);
	// A pointer over the part that sticks out of the box hits nothing of it.
	CHECK(plain->get_element_at(Vector2(200, 20)).is_valid());
	CHECK(plain->get_element_at(Vector2(200, 20))->get_id() == "k");
	CHECK(paint->get_element_at(Vector2(200, 20)).is_valid());
	CHECK(paint->get_element_at(Vector2(200, 20))->get_id() != "k");
	// It is not a scroll container: no scrollbars, and the computed overflow stays visible.
	CHECK(computed(paint, "box", "overflow") == "visible");
	CHECK_FALSE(box_of(paint, "box").style->is_scroll_container());
	memdelete(plain);
	memdelete(paint);
	memdelete(clip);
}

TEST_CASE("[HtmlUI][Contain] contain: strict and content are the keywords they stand for") {
	HtmlView *view = make_view(
			"<div id='s' style='contain:strict;width:100px'>x<p>y</p></div>"
			"<div id='c' style='contain:content;width:100px'>x<p>y</p></div>"
			"<div id='h' style='margin-left:20px;width:100px;height:60px;contain:strict'><div id='a' style='position:absolute;right:0;bottom:0;width:20px;height:10px'></div></div>");
	CHECK(rect_of(view, "s").size == Vector2(100, 0)); // size containment: no height from the contents
	CHECK(rect_of(view, "c").size.y > 20.0f); // content has none
	CHECK(rect_of(view, "a").position == Vector2(100, rect_of(view, "h").position.y + 50.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Contain] a change inside a size and layout contained box is confined to it") {
	// An auto-width, auto-height box is a region root of the incremental layout once size containment stands for its fixed size: nothing
	// outside it is laid out again. The box after it is moved by hand, and stays where it was put when the layout stops at the region.
	const char *text = "a much longer text that wraps onto several lines in the box and changes what is in it, and goes on and on a good deal more";
	auto run = [&](const char *p_style, float &r_after_y, float &r_box_h) {
		TestHtmlUIIncremental::IncPage page(
				String("<div id='before'>before</div><div id='c' style='") + p_style + "'><p id='t'>text in the box</p></div><div id='after' class='card'>after</div>", "");
		REQUIRE(page.id("t") != INVALID_NODE);
		const BoxId after = page.tree.node_to_box[page.id("after")];
		const float y = page.tree.boxes[after].border_rect.position.y;
		page.tree.boxes[after].border_rect.position.y = y + 1000.0f;
		page.dom.set_text(page.dom.get(page.id("t")).first_child, text);
		page.update();
		CHECK(page.layout_was_incremental);
		r_after_y = page.tree.boxes[after].border_rect.position.y - y;
		r_box_h = page.tree.boxes[page.tree.node_to_box[page.id("c")]].border_rect.size.y;
	};
	float after_y = 0.0f, box_h = 0.0f;
	run("contain:strict;contain-intrinsic-size:200px 60px", after_y, box_h);
	CHECK(after_y == doctest::Approx(1000.0f)); // not touched
	CHECK(box_h == doctest::Approx(60.0f));
	// Without size containment the box grows with its text, and what follows is placed again.
	run("contain:layout;width:150px", after_y, box_h);
	CHECK(after_y < 500.0f);
	CHECK(box_h > 60.0f);
	// Size containment on the one axis is not enough: the other still depends on the contents.
	run("contain:size;contain-intrinsic-size:200px 60px", after_y, box_h); // no layout containment: no formatting context of its own
	CHECK(after_y < 500.0f);
	// And a page that agrees with a layout from scratch.
	TestHtmlUIIncremental::IncPage page(
			"<div id='before'>before</div><div id='c' style='contain:strict;contain-intrinsic-size:200px 60px'><p id='t'>text in the box</p></div><div id='after' class='card'>after</div>", "");
	page.dom.set_text(page.dom.get(page.id("t")).first_child, text);
	page.update();
	CHECK(page.diff_from_scratch() == String());
}

TEST_CASE("[HtmlUI][Contain] incremental layout around contained boxes agrees with a layout from scratch after every edit") {
	using TestHtmlUIIncremental::Fixture;
	TestHtmlUIIncremental::IncPage page(
			"<div id='o' class='card'>outside</div>"
			"<div id='c' style='contain:strict;contain-intrinsic-size:auto 80px;position:relative'><p id='t'>inside the first box</p><div id='in' class='card'>card</div><div id='ab' class='abs'>abs</div></div>"
			"<div id='d' style='contain:layout paint;width:300px'><div id='e' class='flex'><div class='item' id='i1'>one</div><div class='item grow' id='i2'>two</div></div></div>"
			"<div id='f' class='flex'><div id='g' style='contain:size;contain-intrinsic-size:100px 40px' class='item'>g<span>in</span></div><div id='h' style='contain:layout' class='item'>h text</div></div>"
			"<div id='z' class='card'>after</div>",
			"");
	const char *texts[] = { "short", "a much longer text that wraps onto several lines in the box and changes what is in it", "x", "two words" };
	const char *styles[] = { "height:30px", "padding:12px", "margin:9px 0 4px", "", "width:50px" };
	int edits = 0, incremental = 0;
	for (int i = 0; i < 40; i++) {
		Fixture::Edit e;
		switch (i % 8) {
			case 0:
				e = { "t", "t", texts[i % 4] };
				break;
			case 1:
				e = { "in", "s", styles[i % 5] };
				break;
			case 2:
				e = { "c", "a", texts[(i + 1) % 4] };
				break;
			case 3:
				e = { "i1", "t", texts[(i + 2) % 4] };
				break;
			case 4:
				e = { "e", "a", texts[i % 4] };
				break;
			case 5:
				e = { "h", "t", texts[(i + 3) % 4] };
				break;
			case 6:
				e = { "c", "r", "" };
				break; // (what case 2 appended, then the absolute box, then the card)
			default:
				e = { "g", "s", styles[i % 5] };
				break;
		}
		TestHtmlUIIncremental::apply_edit(page, e);
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("edit %d (%s %s): %s", i, e.id, e.kind, diff));
		edits++;
		incremental += page.layout_was_incremental ? 1 : 0;
	}
	CHECK(incremental > edits / 2); // the layout does not give up on them
}

TEST_CASE("[HtmlUI][Contain] content-visibility does nothing to a table, and hides what is in a cell or a caption") {
	HtmlView *view = make_view(
			"<table id='t' style='content-visibility:hidden;contain-intrinsic-size:300px 100px'><tr><td id='c'>table cell text</td></tr></table>"
			"<div id='it' style='display:inline-table;content-visibility:hidden'><div style='display:table-row'><div style='display:table-cell'>inline table text</div></div></div>"
			"<table><tr><td id='d' style='content-visibility:hidden;contain-intrinsic-size:100px 50px'>cell with text</td><td id='e'>b</td></tr></table>"
			"<table style='width:200px'><caption id='cap' style='content-visibility:hidden;contain-intrinsic-size:100px 33px'>caption text</caption><tr><td>x</td></tr></table>");
	// The table is laid out and painted whatever content-visibility says, and keeps its own size.
	CHECK_FALSE(box_of(view, "t").contents_skipped);
	CHECK(rect_of(view, "t").size.x < 200.0f);
	CHECK(rect_of(view, "c").size.x > 50.0f);
	CHECK_FALSE(box_of(view, "it").contents_skipped);
	// A cell skips its contents: no width of its own text, and contain-intrinsic-size is ignored on a cell.
	CHECK(box_of(view, "d").contents_skipped);
	CHECK(rect_of(view, "d").size.x < 20.0f);
	// A caption skips them and takes its intrinsic block size.
	CHECK(box_of(view, "cap").contents_skipped);
	CHECK(rect_of(view, "cap").size.y == doctest::Approx(33.0f));
	// "table cell text", "inline table text" and "b" and "x" are painted; "cell with text" and "caption text" are not.
	CHECK(count_text(view->get_display_list()) == 4);
	memdelete(view);
}

} // namespace TestHtmlUIContain
