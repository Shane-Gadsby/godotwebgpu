/**************************************************************************/
/*  test_html_ui_anchor_overflow.h                                        */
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

// Task 333, the leftovers of task 232: the try tactics (flip-block, flip-inline, flip-start) on a box whose writing mode is not its
// containing block's, and a box larger than its position-area cell. Every expectation was read from Chrome 159 (the parity fixtures
// pos_anchor_try_wm_* and pos_anchor_*oversize* hold the geometry of the whole matrix).

namespace TestHtmlUIAnchorOverflow {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	return e.is_valid() ? e->get_bounding_rect() : Rect2();
}

// A 190x190 containing block at the page's origin, an anchor in it, and one box with the given style.
static String tactic_page(const String &p_cb_mode, const String &p_box_mode, const String &p_anchor_pos, const String &p_box_style) {
	return "<style>body{margin:0} .w{position:absolute;left:0;top:0;width:190px;height:190px;writing-mode:" + p_cb_mode + "}"
																														  " .a{position:absolute;width:60px;height:30px;anchor-name:--a;" +
			p_anchor_pos + "}"
						   " .t{position:absolute;width:40px;height:80px;position-anchor:--a;writing-mode:" +
			p_box_mode + ";" + p_box_style + "}</style>"
											 "<div class='w'><div class='a'></div><div class='t' id='t'></div></div>";
}

TEST_CASE("[HtmlUI][Anchor] a try tactic trades the insets of the box's own writing mode, and mirrors the anchor() sides of the containing block's") {
	const String insets = "top:anchor(bottom);left:anchor(right);";
	// A vertical box in a horizontal block: its block axis is the horizontal one, so flip-block moves it sideways, and its right edge
	// then sits on the anchor's right edge (the sides anchor() names are mirrored in the vertical axis, the block's, so `right` stays).
	HtmlView *view = make_view(tactic_page("horizontal-tb", "vertical-rl", "left:125px;top:60px", insets + "position-try-fallbacks:flip-block"));
	CHECK(rect_of(view, "t") == Rect2(145, 90, 40, 80));
	memdelete(view);
	// flip-inline of the same box is vertical (its inline axis).
	view = make_view(tactic_page("horizontal-tb", "vertical-rl", "left:60px;top:155px", insets + "position-try-fallbacks:flip-inline"));
	CHECK(rect_of(view, "t") == Rect2(120, 105, 40, 80));
	memdelete(view);
	// A horizontal box in a vertical block does the same the other way round.
	view = make_view(tactic_page("vertical-rl", "horizontal-tb", "left:60px;top:155px", insets + "position-try-fallbacks:flip-block"));
	CHECK(rect_of(view, "t") == Rect2(120, 105, 40, 80));
	memdelete(view);
	view = make_view(tactic_page("vertical-rl", "horizontal-tb", "left:125px;top:60px", insets + "position-try-fallbacks:flip-inline"));
	CHECK(rect_of(view, "t") == Rect2(145, 90, 40, 80));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] flip-start swaps the box's own block-start and inline-start insets") {
	const String insets = "top:anchor(bottom);left:anchor(right);position-try-fallbacks:flip-start;";
	// Vertical box (block-start right, inline-start top) in a horizontal block: left and bottom, top and right trade places, and the
	// anchor() sides follow the block's own start sides; the box's width and height swap.
	HtmlView *view = make_view(tactic_page("horizontal-tb", "vertical-rl", "left:125px;top:60px", insets));
	CHECK(rect_of(view, "t") == Rect2(105, 50, 80, 40));
	memdelete(view);
	view = make_view(tactic_page("horizontal-tb", "vertical-rl", "left:60px;top:155px", insets));
	CHECK(rect_of(view, "t") == Rect2(40, 145, 80, 40));
	memdelete(view);
	// Vertical in vertical: the same as the block's own sides.
	view = make_view(tactic_page("vertical-rl", "vertical-rl", "left:125px;top:60px", insets));
	CHECK(rect_of(view, "t") == Rect2(45, 20, 80, 40));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] a position-area flips in the containing block's writing mode, a self-* area in the box's own") {
	HtmlView *view = make_view(tactic_page("horizontal-tb", "vertical-rl", "left:125px;top:60px", "position-area:right;position-try-fallbacks:flip-inline"));
	CHECK(rect_of(view, "t") == Rect2(85, 35, 40, 80));
	memdelete(view);
	// `self-block-end` of a vertical-rl box is its left: flip-block (its own block axis, the horizontal one) takes it to the right.
	view = make_view(tactic_page("horizontal-tb", "vertical-rl", "left:125px;top:60px", "position-area:self-block-end;position-try-fallbacks:flip-block"));
	CHECK(rect_of(view, "t") == Rect2(85, 35, 40, 80));
	memdelete(view);
	view = make_view(tactic_page("horizontal-tb", "vertical-rl", "left:60px;top:155px", "position-area:self-inline-end;position-try-fallbacks:flip-inline"));
	CHECK(rect_of(view, "t") == Rect2(70, 75, 40, 80));
	memdelete(view);
	view = make_view(tactic_page("vertical-rl", "horizontal-tb", "left:125px;top:60px", "position-area:self-inline-end;position-try-fallbacks:flip-inline"));
	CHECK(rect_of(view, "t") == Rect2(85, 35, 40, 80));
	memdelete(view);
}

// A 300px containing block with an anchor 60px wide at 120px, and a box 20px tall and p_width wide in a position-area.
static String oversize_page(const String &p_style) {
	return "<style>body{margin:0} .w{position:absolute;left:0;top:0;width:300px;height:50px;anchor-scope:--a}"
		   " .a{position:absolute;left:120px;top:10px;width:60px;height:30px;anchor-name:--a}"
		   " .t{position:absolute;position-anchor:--a;height:20px;" +
			p_style + "}</style>"
					  "<div class='w'><div class='a'></div><div class='t' id='t'></div></div>";
}

static float x_of(const String &p_style) {
	HtmlView *view = make_view(oversize_page(p_style));
	const float x = rect_of(view, "t").position.x;
	memdelete(view);
	return x;
}

TEST_CASE("[HtmlUI][Anchor] a box wider than its position-area cell is kept inside the containing block, unless it is unsafe") {
	// The cell right of the anchor is 120px wide, a 250px box is not.
	CHECK(x_of("width:100px;position-area:right") == doctest::Approx(180.0f));
	CHECK(x_of("width:150px;position-area:right") == doctest::Approx(150.0f)); // shifted back by the 30px it overflowed
	CHECK(x_of("width:250px;position-area:right") == doctest::Approx(50.0f));
	CHECK(x_of("width:350px;position-area:right") == doctest::Approx(0.0f)); // wider than the block: its start wins
	CHECK(x_of("width:250px;position-area:right;justify-self:start") == doctest::Approx(50.0f));
	CHECK(x_of("width:250px;position-area:right;justify-self:end") == doctest::Approx(50.0f));
	CHECK(x_of("width:250px;position-area:right;justify-self:center") == doctest::Approx(50.0f));
	// The cell on the other side: the end alignment would put the box off the block's start.
	CHECK(x_of("width:250px;position-area:left") == doctest::Approx(0.0f));
	CHECK(x_of("width:250px;position-area:left;justify-self:end") == doctest::Approx(0.0f));
	CHECK(x_of("width:150px;position-area:center;justify-self:end") == doctest::Approx(30.0f));
	CHECK(x_of("width:250px;position-area:center;justify-self:end") == doctest::Approx(0.0f));
}

TEST_CASE("[HtmlUI][Anchor] unsafe and safe alignment of a box wider than its position-area cell") {
	// unsafe: where the alignment says, wherever that is.
	CHECK(x_of("width:250px;position-area:right;justify-self:unsafe end") == doctest::Approx(50.0f));
	CHECK(x_of("width:250px;position-area:right;justify-self:unsafe center") == doctest::Approx(115.0f));
	CHECK(x_of("width:250px;position-area:right;justify-self:unsafe start") == doctest::Approx(180.0f));
	CHECK(x_of("width:250px;position-area:left;justify-self:unsafe end") == doctest::Approx(-130.0f));
	CHECK(x_of("width:350px;position-area:right;justify-self:unsafe end") == doctest::Approx(-50.0f));
	CHECK(x_of("width:250px;position-area:left;justify-self:unsafe center") == doctest::Approx(-65.0f));
	// safe: against the cell, what does not fit starts at the cell's start, and the block does not matter.
	CHECK(x_of("width:250px;position-area:right;justify-self:safe end") == doctest::Approx(180.0f));
	CHECK(x_of("width:250px;position-area:right;justify-self:safe center") == doctest::Approx(180.0f));
	CHECK(x_of("width:150px;position-area:right;justify-self:safe end") == doctest::Approx(180.0f));
	CHECK(x_of("width:100px;position-area:right;justify-self:safe end") == doctest::Approx(200.0f)); // it fits
	CHECK(x_of("width:250px;position-area:left;justify-self:safe end") == doctest::Approx(0.0f));
	// anchor-center: a box that does not fit its cell is centred on the anchor and kept inside the block.
	CHECK(x_of("width:150px;position-area:right;justify-self:anchor-center") == doctest::Approx(75.0f));
	CHECK(x_of("width:350px;position-area:right;justify-self:anchor-center") == doctest::Approx(0.0f));
	CHECK(x_of("width:100px;position-area:right;justify-self:anchor-center") == doctest::Approx(180.0f)); // it fits: kept in the cell
}

TEST_CASE("[HtmlUI][Anchor] margins, and one inset, in a position-area cell the box is too big for") {
	// The margin box is what is kept inside the block.
	CHECK(x_of("width:250px;position-area:right;margin-right:10px;margin-left:5px") == doctest::Approx(40.0f));
	CHECK(x_of("width:250px;position-area:right;margin-left:10px;justify-self:safe end") == doctest::Approx(190.0f));
	// `normal` with exactly one inset puts the box at that inset, as for any absolutely positioned box, and overflows with it.
	CHECK(x_of("width:250px;position-area:right;right:40px") == doctest::Approx(10.0f));
	CHECK(x_of("width:150px;position-area:right;left:60px") == doctest::Approx(240.0f));
	CHECK(x_of("width:30px;position-area:right;right:40px") == doctest::Approx(230.0f));
	CHECK(x_of("width:250px;position-area:left;right:40px") == doctest::Approx(-170.0f));
	// With both, the cell's own side.
	CHECK(x_of("width:150px;position-area:left;left:60px;right:40px") == doctest::Approx(0.0f));
	// A box that is aligned with an end alignment is kept inside the block, an inset or not.
	CHECK(x_of("width:150px;position-area:right;left:60px;justify-self:end") == doctest::Approx(150.0f));
}

TEST_CASE("[HtmlUI][Anchor] a box wider than its containing block, without a position-area") {
	const String ins = "left:40px;right:40px;";
	CHECK(x_of(ins + "width:300px;justify-self:normal") == doctest::Approx(40.0f)); // normal: the start inset
	CHECK(x_of(ins + "width:300px;justify-self:end") == doctest::Approx(0.0f)); // kept inside the block
	CHECK(x_of(ins + "width:300px;justify-self:unsafe end") == doctest::Approx(-40.0f));
	CHECK(x_of(ins + "width:300px;justify-self:safe end") == doctest::Approx(40.0f));
	CHECK(x_of(ins + "width:350px;justify-self:unsafe center") == doctest::Approx(-25.0f));
	CHECK(x_of(ins + "width:150px;justify-self:end") == doctest::Approx(110.0f));
}

TEST_CASE("[HtmlUI][Anchor] a scroll container, and the viewport, let a box overflow where they scroll") {
	// Beyond its end (right here) the box is left where the alignment puts it; beyond its start it is still kept in.
	CHECK(x_of("width:250px;position-area:right") == doctest::Approx(50.0f));
	HtmlView *view = make_view(oversize_page("width:250px;position-area:right").replace(".w{", ".w{overflow:auto;"));
	CHECK(rect_of(view, "t").position.x == doctest::Approx(180.0f));
	memdelete(view);
	view = make_view(oversize_page("width:250px;position-area:left").replace(".w{", ".w{overflow:hidden;"));
	CHECK(rect_of(view, "t").position.x == doctest::Approx(0.0f));
	memdelete(view);
	// overflow: clip is no scroll container.
	view = make_view(oversize_page("width:250px;position-area:right").replace(".w{", ".w{overflow:clip;"));
	CHECK(rect_of(view, "t").position.x == doctest::Approx(50.0f));
	memdelete(view);
	// The viewport is one: a box in the cell right of an anchor at the edge of the page overflows the page.
	view = make_view("<style>body{margin:0} .a{position:absolute;left:700px;top:500px;width:60px;height:30px;anchor-name:--b} .t{position:absolute;width:250px;height:20px;position-anchor:--b;position-area:right}</style><div class='a'></div><div class='t' id='t'></div>");
	CHECK(rect_of(view, "t").position.x == doctest::Approx(760.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Anchor] a box with one auto inset is at the other, whatever its alignment, unless it is anchor-centred") {
	CHECK(x_of("width:150px;left:60px;right:auto;justify-self:end") == doctest::Approx(60.0f));
	CHECK(x_of("width:300px;left:auto;right:60px;justify-self:center") == doctest::Approx(-60.0f));
	CHECK(x_of("width:300px;left:60px;right:auto;justify-self:anchor-center") == doctest::Approx(0.0f));
	CHECK(x_of("width:150px;left:60px;right:auto;justify-self:anchor-center") == doctest::Approx(75.0f));
}

} // namespace TestHtmlUIAnchorOverflow
