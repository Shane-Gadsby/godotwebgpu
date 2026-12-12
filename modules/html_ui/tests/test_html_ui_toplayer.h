/**************************************************************************/
/*  test_html_ui_toplayer.h                                               */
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

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_screens.h"
#include "modules/html_ui/view/html_view.h"

// The top layer: dialogs shown modally, popovers and the parts of form controls are drawn above everything else, contained by
// the view, each with a ::backdrop box.

namespace TestHtmlUITopLayer {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

struct Log_ : public Object {
	Vector<String> log;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name + ":" + p_event->get_return_value());
	}
	void prevent(const Ref<HtmlEvent> &p_event) { p_event->prevent_default(); }
	String joined() const { return String(",").join(log); }
};

static Ref<InputEventMouseButton> mouse(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	return mb;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	return e.is_valid() ? e->get_bounding_rect() : Rect2();
}

// The element the pointer is over: the node of the box the layout tree's hit test answers.
static String hit_id(HtmlView *p_view, const Vector2 &p_point) {
	const LayoutTree &t = p_view->get_layout_tree();
	const BoxId b = t.hit_test(p_point);
	if (b == INVALID_BOX || t.boxes[b].node == INVALID_NODE) {
		return String();
	}
	return String(p_view->get_dom().get(t.boxes[b].node).id);
}

TEST_CASE("[HtmlUI][TopLayer] a modal dialog is laid out against the view, whatever its ancestors do") {
	HtmlView *view = make_view("<style>body{margin:0} #panel{position:relative;left:50px;top:40px;width:120px;height:60px;overflow:hidden;transform:translate(10px,10px);opacity:0.9}"
							   " #dlg{width:100px;height:50px;padding:0;border:0}</style><div id='panel'><dialog id='dlg'>hi</dialog></div>",
			Size2(400, 300));
	Ref<HtmlElement> dlg = view->get_element_by_id("dlg");
	dlg->show_modal();
	view->update_now();
	// Centred in the 400x300 view (fixed, inset 0, margin auto), not in the clipped, transformed panel.
	const Rect2 r = rect_of(view, "dlg");
	CHECK(r.position.x == doctest::Approx(150.0f));
	CHECK(r.position.y == doctest::Approx(125.0f));
	CHECK(view->get_dom().is_in_top_layer(dlg->get_node()));
	CHECK(view->get_layout_tree().top_layer.size() == 1);
	CHECK(view->get_layout_tree().top_layer[0].backdrop != INVALID_BOX);
	// The backdrop is the whole view.
	const Box &bd = view->get_layout_tree().boxes[view->get_layout_tree().top_layer[0].backdrop];
	CHECK(bd.border_rect == Rect2(0, 0, 400, 300));
	// Outside the panel's clip and over everything below, the pointer still finds the dialog.
	CHECK(hit_id(view, Vector2(200, 150)) == "dlg");
	// The backdrop belongs to the dialog: a click beside it is aimed at the dialog element.
	CHECK(hit_id(view, Vector2(10, 10)) == "dlg");
	dlg->close();
	view->update_now();
	CHECK(!view->get_dom().is_in_top_layer(dlg->get_node()));
	CHECK(view->get_layout_tree().top_layer.is_empty());
	CHECK(hit_id(view, Vector2(10, 10)) != "dlg");
	memdelete(view);
}

// Where in the display list (ops are in paint order) the first box of this background colour is; -1 when none.
static int first_op_of(HtmlView *p_view, uint32_t p_rgb) {
	const Color c = Color::from_rgba8((p_rgb >> 16) & 255, (p_rgb >> 8) & 255, p_rgb & 255);
	const Vector<PaintOp> &ops = p_view->get_display_list().ops;
	for (int i = 0; i < ops.size(); i++) {
		if (ops[i].type == PAINT_BOX && ops[i].color == c) {
			return i;
		}
	}
	return -1;
}

TEST_CASE("[HtmlUI][TopLayer] painted last, in the layer's order, over a fixed box with a bigger z-index") {
	HtmlView *view = make_view("<style>body{margin:0} #fix{position:fixed;left:0;top:0;width:400px;height:300px;z-index:99999;background:#f00}"
							   " dialog{width:100px;height:50px;padding:0;border:0;margin:0;inset:auto;left:20px;top:20px} #d1{background:#0f0} #d2{background:#00f;left:40px;top:40px}</style>"
							   "<div id='fix'></div><dialog id='d1'></dialog><dialog id='d2'></dialog>");
	view->get_element_by_id("d2")->show_modal();
	view->get_element_by_id("d1")->show_modal(); // opened after d2: it is on top of it
	view->update_now();
	const int fix = first_op_of(view, 0xff0000), d1 = first_op_of(view, 0x00ff00), d2 = first_op_of(view, 0x0000ff);
	CHECK(fix >= 0);
	CHECK(d2 > fix);
	CHECK(d1 > d2);
	// The pointer finds the one on top; d1's backdrop covers the whole view, d2 included.
	CHECK(hit_id(view, Vector2(30, 30)) == "d1");
	CHECK(hit_id(view, Vector2(130, 80)) == "d1");
	// Showing d2 again (it is already open) changes nothing, closing d1 uncovers d2.
	view->get_element_by_id("d1")->close();
	view->update_now();
	CHECK(hit_id(view, Vector2(130, 80)) == "d2"); // with d1 closed its backdrop is gone: d2 is on top
	memdelete(view);
}

TEST_CASE("[HtmlUI][TopLayer] ::backdrop is styleable, covers the view and belongs to its dialog") {
	HtmlView *view = make_view("<style>body{margin:0} dialog{width:100px;height:50px;padding:0;border:0} dialog::backdrop{background:#123456} #p{width:50px;height:50px}</style>"
							   "<dialog id='d'></dialog><div id='p' popover=manual></div><div id='below' style='position:absolute;left:300px;top:200px;width:10px;height:10px'></div>");
	view->get_element_by_id("d")->show_modal();
	view->get_element_by_id("p")->show_popover();
	view->update_now();
	const LayoutTree &t = view->get_layout_tree();
	REQUIRE(t.top_layer.size() == 2);
	const int bd = first_op_of(view, 0x123456);
	REQUIRE(bd >= 0);
	CHECK(view->get_display_list().ops[bd].color == Color::from_rgba8(0x12, 0x34, 0x56));
	CHECK(view->get_display_list().ops[bd].shape.rect == Rect2(0, 0, 400, 300));
	// A popover's backdrop is there, transparent and invisible to the pointer: the dialog's backdrop is under it and takes the hit.
	CHECK(t.top_layer[1].backdrop != INVALID_BOX);
	CHECK(hit_id(view, Vector2(300, 200)) == "d");
	// Closing the dialog takes the backdrop away.
	view->get_element_by_id("d")->close();
	view->update_now();
	CHECK(view->get_layout_tree().top_layer.size() == 1);
	CHECK(hit_id(view, Vector2(305, 205)) == "below");
	memdelete(view);
}

TEST_CASE("[HtmlUI][TopLayer] ::backdrop of a non-modal or closed dialog does not exist") {
	HtmlView *view = make_view("<style>dialog::backdrop{background:#f00}</style><dialog id='d' open>x</dialog>");
	CHECK(view->get_layout_tree().top_layer.is_empty());
	memdelete(view);
}

TEST_CASE("[HtmlUI][TopLayer] a select's picker inside a modal dialog inside a clipped panel opens above the dialog, uncut") {
	HtmlView *view = make_view("<style>body{margin:0} #panel{position:absolute;left:20px;top:20px;width:200px;height:100px;overflow:hidden;transform:translate(0px,0px)}"
							   " dialog{width:180px;height:60px;padding:0;border:0;margin:0;inset:auto;left:10px;top:10px} select{margin:0;width:120px}</style>"
							   "<div id='panel'><dialog id='d'><select id='s'><option>One</option><option>Two</option><option>Three</option><option>Four</option><option>Five</option><option>Six</option><option>Seven</option><option>Eight</option></select></dialog></div>",
			Size2(400, 300));
	view->get_element_by_id("d")->show_modal();
	view->update_now();
	const Rect2 sr = rect_of(view, "s");
	for (int i = 0; i < 2; i++) {
		view->gui_input(mouse(sr.get_center(), i == 0));
		view->update_now();
	}
	Ref<HtmlElement> s = view->get_element_by_id("s");
	REQUIRE(s->matches(":open"));
	const Dom &dom = view->get_dom();
	REQUIRE(dom.get_top_layer().size() == 2);
	CHECK(dom.get_top_layer()[0] == view->get_element_by_id("d")->get_node());
	const NodeId picker = dom.get_top_layer()[1];
	const LayoutTree &t = view->get_layout_tree();
	const Rect2 pr = t.boxes[t.node_to_box[picker]].border_rect;
	CHECK(pr.position.y == doctest::Approx(sr.position.y + sr.size.y).epsilon(0.01));
	CHECK(pr.position.y + pr.size.y > 125.0f); // lower than the panel's clip (20 + 100): the picker is not cut by it
	// An option below the panel's edge can be hit.
	CHECK(hit_id(view, Vector2(pr.position.x + 5, pr.position.y + pr.size.y - 5)) != "d");
	// The picker does not make the dialog (a scroll container) scrollable.
	const Box &db = t.boxes[t.node_to_box[view->get_element_by_id("d")->get_node()]];
	CHECK(db.scroll_size.y <= db.padding_rect().size.y + 0.01f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][TopLayer] leaving the document takes an element out of the top layer") {
	HtmlView *view = make_view("<dialog id='d'>x</dialog><div id='wrap'><div id='p' popover=manual>p</div></div>");
	view->get_element_by_id("d")->show_modal();
	view->get_element_by_id("p")->show_popover();
	CHECK(view->get_dom().get_top_layer().size() == 2);
	Ref<HtmlElement> wrap = view->get_element_by_id("wrap");
	wrap->remove();
	view->update_now();
	CHECK(view->get_dom().get_top_layer().size() == 1);
	CHECK(view->get_element_by_id("d")->is_modal());
	memdelete(view);
}

TEST_CASE("[HtmlUI][TopLayer] <form method=dialog> closes its dialog with the submitter's value") {
	HtmlView *view = make_view("<dialog id='d'><form method='dialog'><button id='ok' value='yes'>OK</button><button id='no' value='no' formnovalidate>No</button></form></dialog>"
							   "<dialog id='e'><form method='dialog' id='f'><input id='i' required><button id='go' value='go'>Go</button></form></dialog>");
	Log_ rec;
	Ref<HtmlElement> d = view->get_element_by_id("d");
	d->add_event_listener("close", callable_mp(&rec, &Log_::on).bind("close"));
	d->show_modal();
	view->update_now();
	view->get_element_by_id("ok")->click();
	view->update_now();
	CHECK_FALSE(d->is_open());
	CHECK(d->get_return_value() == "yes");
	CHECK(rec.joined() == "close:yes");
	d->show_modal();
	view->get_element_by_id("no")->click();
	view->update_now();
	CHECK(d->get_return_value() == "no");
	// An invalid form does not submit, so the dialog stays.
	Ref<HtmlElement> e = view->get_element_by_id("e");
	e->show_modal();
	view->update_now();
	view->get_element_by_id("go")->click();
	view->update_now();
	CHECK(e->is_open());
	// The submit can be cancelled, and then nothing closes.
	view->get_element_by_id("i")->set_attribute("value", "x");
	view->get_element_by_id("f")->add_event_listener("submit", callable_mp(&rec, &Log_::prevent));
	view->get_element_by_id("go")->click();
	view->update_now();
	CHECK(e->is_open());
	memdelete(view);
}

TEST_CASE("[HtmlUI][TopLayer] a screen pushed with hide_below hides the screens under it once it is active, and shows them on pop") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	Ref<HtmlDocument> d1, d2, d3;
	d1.instantiate();
	d1->set_source("<button id='a'>a</button>");
	d2.instantiate();
	d2->set_source("<button id='b'>b</button>");
	d3.instantiate();
	d3->set_source("<button id='c'>c</button>");
	HtmlView *v1 = stack->push(d1);
	stack->process_for_test(0.016);
	stack->process_for_test(0.016);
	Dictionary opts;
	opts["hide_below"] = true;
	HtmlView *v2 = stack->push(d2, opts);
	stack->process_for_test(0.016);
	CHECK(v1->is_visible()); // still entering: the screen below shows through the transition
	stack->process_for_test(0.016);
	stack->process_for_test(0.016);
	CHECK_FALSE(v1->is_visible());
	CHECK(v2->is_visible());
	HtmlView *v3 = stack->push(d3);
	stack->process_for_test(0.016);
	stack->process_for_test(0.016);
	CHECK_FALSE(v1->is_visible());
	CHECK(v2->is_visible()); // v3 does not hide below: v2 is still drawn
	stack->pop();
	stack->process_for_test(0.016);
	CHECK_FALSE(v1->is_visible());
	stack->pop();
	CHECK(v1->is_visible()); // as the covering screen leaves, what it covered is back
	(void)v3;
	memdelete(stack);
}

// Whether the box op at p_index lies inside every clip that is open at that point of the display list.
static bool inside_clips(HtmlView *p_view, int p_index) {
	const Vector<PaintOp> &ops = p_view->get_display_list().ops;
	Vector<Rect2> clips;
	for (int i = 0; i < p_index; i++) {
		if (ops[i].type == PAINT_PUSH_CLIP) {
			clips.push_back(ops[i].shape.rect);
		} else if (ops[i].type == PAINT_POP_CLIP && !clips.is_empty()) {
			clips.remove_at(clips.size() - 1);
		}
	}
	for (const Rect2 &c : clips) {
		if (!c.intersects(ops[p_index].shape.rect)) {
			return false;
		}
	}
	return true;
}

TEST_CASE("[HtmlUI][TopLayer] html{overflow:hidden} does not clip absolutely positioned boxes below the root's content") {
	// The root's overflow belongs to the viewport: it clips nothing of the page, so a box far below the (short) html box paints.
	HtmlView *view = make_view("<style>html{overflow:hidden} body{margin:0;padding:24px} #a{position:absolute;left:100px;top:400px;width:50px;height:30px;background:#0f0}"
							   " #f{position:fixed;left:200px;top:500px;width:50px;height:30px;background:#00f}</style><h1>t</h1><div id='a'></div><div id='f'></div>");
	const int a = first_op_of(view, 0x00ff00), f = first_op_of(view, 0x0000ff);
	REQUIRE(a >= 0);
	REQUIRE(f >= 0);
	CHECK(inside_clips(view, a));
	CHECK(inside_clips(view, f));
	memdelete(view);
}

} // namespace TestHtmlUITopLayer
