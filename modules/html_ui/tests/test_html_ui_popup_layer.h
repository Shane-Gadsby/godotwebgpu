/**************************************************************************/
/*  test_html_ui_popup_layer.h                                            */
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
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The viewport layer (task 632, modules/html_ui/view/html_view_popup_layer.cpp): a select's list, a menu, a tooltip or an anchored popover
// is laid out against the viewport instead of the view, so a small view does not cut it off.

namespace TestHtmlUIPopupLayer {

using namespace HtmlUI;

// A view in a viewport of its own (a SubViewport, 400 by 300: what the window is for a view on screen).
struct Fixture {
	SubViewport *vp = nullptr;
	HtmlView *view = nullptr;
	Fixture(const String &p_html, const Vector2 &p_at, const Size2 &p_size) {
		vp = memnew(SubViewport);
		vp->set_size(Size2i(400, 300));
		SceneTree::get_singleton()->get_root()->add_child(vp);
		view = memnew(HtmlView);
		view->set_position(p_at);
		view->set_size(p_size);
		vp->add_child(view);
		view->set_manual_clock(true);
		view->load_html_string(p_html);
		view->update_now();
	}
	~Fixture() {
		SceneTree::get_singleton()->get_root()->remove_child(vp);
		memdelete(vp);
	}
	const LayoutTree &tree() const { return view->get_layout_tree(); }
	Rect2 rect_of(const String &p_id) const {
		Ref<HtmlElement> e = view->get_element_by_id(p_id);
		return e.is_valid() ? e->get_bounding_rect() : Rect2();
	}
	// The border box of the top layer's last element (a picker, a menu, a popover), in the view's own coordinates.
	Rect2 top_rect() const {
		const LayoutTree &t = tree();
		if (t.top_layer.is_empty()) {
			return Rect2();
		}
		return t.boxes[t.top_layer[t.top_layer.size() - 1].box].border_rect;
	}
	Rect2 top_rect_in_viewport() const {
		Rect2 r = top_rect();
		r.position += view->get_position();
		return r;
	}
	void press(const Vector2 &p_pos, bool p_pressed) {
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(p_pos);
		mb->set_global_position(p_pos);
		mb->set_button_index(MouseButton::LEFT);
		mb->set_pressed(p_pressed);
		view->gui_input(mb);
		view->update_now();
	}
	void click(const Vector2 &p_pos) {
		press(p_pos, true);
		press(p_pos, false);
	}
	void move_pointer(const Vector2 &p_pos) {
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();
		mm->set_position(p_pos);
		mm->set_global_position(p_pos);
		view->gui_input(mm);
	}
	bool is_open(const String &p_id) const { return view->get_element_by_id(p_id)->matches(":open"); }
};

static const char *SELECT_PAGE =
		"<style>body{margin:0} select{margin:0;width:100px;height:24px}</style>"
		"<select id='s'><option id='o1'>One</option><option id='o2'>Two</option><option id='o3'>Three</option><option id='o4'>Four</option>"
		"<option id='o5'>Five</option><option id='o6'>Six</option><option id='o7'>Seven</option><option id='o8'>Eight</option></select>";

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] a select's list is not cut off by a small view") {
	Fixture f(SELECT_PAGE, Vector2(50, 20), Size2(120, 40));
	CHECK(f.view->is_clipping_contents());
	CHECK_FALSE(f.tree().layer_active);
	f.click(f.rect_of("s").get_center());
	REQUIRE(f.is_open("s"));
	const Rect2 pr = f.top_rect();
	CHECK(f.tree().layer_active);
	CHECK(pr.position.y + pr.size.y > 40.0f); // past the view's bottom edge
	CHECK(pr.size.y > 100.0f); // all eight options show
	CHECK(Rect2(0, 0, 400, 300).encloses(f.top_rect_in_viewport())); // and it is inside the viewport
	CHECK_FALSE(f.view->is_clipping_contents()); // the view clips nothing while it is open: the paint clips the page to the view
	f.click(Vector2(60, 70)); // an option of the list, below the view
	f.view->update_now();
	CHECK_FALSE(f.is_open("s"));
	CHECK(f.view->is_clipping_contents()); // and the view's own clip is back
	CHECK_FALSE(f.tree().layer_active);
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] the list flips above the select at the bottom of the viewport and a click in it chooses an option") {
	Fixture f(SELECT_PAGE, Vector2(50, 250), Size2(120, 40));
	f.click(f.rect_of("s").get_center());
	REQUIRE(f.is_open("s"));
	const Rect2 g = f.top_rect_in_viewport();
	const Rect2 s = Rect2(f.rect_of("s").position + f.view->get_position(), f.rect_of("s").size);
	CHECK(Rect2(0, 0, 400, 300).encloses(g));
	CHECK(g.position.y + g.size.y <= s.position.y + 0.5f); // it hangs above the select: there is no room below
	// The option under the pointer is the one chosen, whichever side of the view's edge it is on.
	const Rect2 o2 = f.rect_of("o2");
	CHECK(o2.position.y < 0.0f); // above the view's top edge
	f.click(o2.get_center());
	CHECK_FALSE(f.is_open("s"));
	CHECK(f.view->get_element_by_id("s")->get_value() == "Two");
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] the viewport sends the pointer to the view where the list is, and only there") {
	Fixture f(SELECT_PAGE, Vector2(50, 20), Size2(120, 40));
	f.click(f.rect_of("s").get_center());
	REQUIRE(f.is_open("s"));
	CHECK(f.view->has_point_for_test(Vector2(60, 70))); // over the list, below the view
	CHECK_FALSE(f.view->has_point_for_test(Vector2(300, 250))); // nothing there
	CHECK_FALSE(f.view->has_point_for_test(Vector2(60, 400))); // under the list
	// Under the list's own box the page is not hit: the page ends at the view's edge.
	const Rect2 pr = f.top_rect();
	CHECK(f.view->has_point_for_test(pr.get_center()));
	f.click(Vector2(60, 70));
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] a press on the game outside the view and the list closes the list") {
	Fixture f(SELECT_PAGE, Vector2(50, 20), Size2(120, 40));
	f.click(f.rect_of("s").get_center());
	REQUIRE(f.is_open("s"));
	// A press inside the list (in viewport coordinates) is not outside.
	Ref<InputEventMouseButton> in;
	in.instantiate();
	in->set_position(Vector2(110, 90));
	in->set_global_position(Vector2(110, 90));
	in->set_button_index(MouseButton::LEFT);
	in->set_pressed(true);
	f.view->input(in);
	CHECK(f.is_open("s"));
	Ref<InputEventMouseButton> out;
	out.instantiate();
	out->set_position(Vector2(350, 280));
	out->set_global_position(Vector2(350, 280));
	out->set_button_index(MouseButton::LEFT);
	out->set_pressed(true);
	f.view->input(out);
	f.view->update_now();
	CHECK_FALSE(f.is_open("s"));
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] moving the view places the list again") {
	Fixture f(SELECT_PAGE, Vector2(50, 250), Size2(120, 40));
	f.click(f.rect_of("s").get_center());
	REQUIRE(f.is_open("s"));
	CHECK(f.top_rect_in_viewport().position.y < 250.0f); // above
	f.view->set_position(Vector2(50, 20));
	f.view->process_frame_for_test(0.016);
	f.view->update_now();
	const Rect2 g = f.top_rect_in_viewport();
	CHECK(Rect2(0, 0, 400, 300).encloses(g));
	CHECK(g.position.y >= 20.0f + f.rect_of("s").size.y - 0.5f); // below it now
	f.click(Vector2(60, 70) + Vector2(0, 0));
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] popups_leave_view off keeps the list in the view") {
	Fixture f(SELECT_PAGE, Vector2(50, 20), Size2(120, 40));
	f.view->set_popups_leave_view(false);
	f.view->update_now();
	f.click(f.rect_of("s").get_center());
	REQUIRE(f.is_open("s"));
	CHECK_FALSE(f.tree().layer_active);
	CHECK(f.view->is_clipping_contents());
	CHECK(Rect2(Vector2(), f.view->get_size()).encloses(f.top_rect()));
	CHECK_FALSE(f.view->has_point_for_test(Vector2(60, 70)));
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] a view in a viewport as small as itself has nothing to leave into") {
	Fixture f(SELECT_PAGE, Vector2(0, 0), Size2(400, 300));
	f.click(f.rect_of("s").get_center());
	REQUIRE(f.is_open("s"));
	CHECK(Rect2(0, 0, 400, 300).encloses(f.top_rect()));
	f.click(Vector2(10, 60));
}

static const char *POPOVER_PAGE =
		"<style>body{margin:0} #b{anchor-name:--a;width:60px;height:20px;margin:0}"
		" #p{position-anchor:--a;position-area:bottom;margin:0;width:90px;height:120px;padding:0;border:0}"
		" #q{width:90px;height:20px;padding:0;border:0}</style>"
		"<button id='b'>Open</button><div id='p' popover>menu</div><div id='q' popover>centred</div>";

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] a popover placed against an anchor leaves the view, one that is not does not") {
	Fixture f(POPOVER_PAGE, Vector2(50, 20), Size2(120, 40));
	f.view->get_element_by_id("p")->show_popover();
	f.view->update_now();
	CHECK(f.tree().layer_active);
	const Rect2 pr = f.top_rect();
	CHECK(pr.position.y >= 20.0f - 0.5f); // under the button
	CHECK(pr.position.y + pr.size.y > 40.0f);
	CHECK(f.view->has_point_for_test(Vector2(40, 100)));
	f.view->get_element_by_id("p")->hide_popover();
	f.view->update_now();
	CHECK_FALSE(f.tree().layer_active);
	f.view->get_element_by_id("q")->show_popover();
	f.view->update_now();
	CHECK_FALSE(f.tree().layer_active); // centred in the view as before
	CHECK(Rect2(Vector2(), f.view->get_size()).encloses(f.top_rect()));
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] -godot-layer says which rectangle a popover is laid out in") {
	Fixture f(String(POPOVER_PAGE) + "<style>#p{-godot-layer:view} #q{-godot-layer:viewport}</style>", Vector2(50, 20), Size2(120, 40));
	f.view->get_element_by_id("p")->show_popover();
	f.view->update_now();
	CHECK_FALSE(f.tree().layer_active); // anchored, but asked to stay in the view
	f.view->get_element_by_id("p")->hide_popover();
	f.view->get_element_by_id("q")->show_popover();
	f.view->update_now();
	CHECK(f.tree().layer_active); // centred in the viewport, not the view
	const Rect2 g = f.top_rect_in_viewport();
	CHECK(g.get_center().x == doctest::Approx(200.0f).epsilon(0.02));
	CHECK(g.get_center().y == doctest::Approx(150.0f).epsilon(0.02));
	CHECK(f.view->get_computed_style(f.view->get_element_by_id("q"), "-godot-layer") == "viewport");
	CHECK(f.view->get_computed_style(f.view->get_element_by_id("p"), "-godot-layer") == "view");
	CHECK(f.view->get_computed_style(f.view->get_element_by_id("b"), "-godot-layer") == "auto");
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] a title tooltip above an element at the top of a small view is drawn above the view") {
	Fixture f("<style>body{margin:0} button{display:block;margin:0;width:80px;height:20px}</style><button id='a' title='Saves it all'>Save</button>", Vector2(50, 100), Size2(120, 40));
	f.move_pointer(f.rect_of("a").get_center());
	f.view->update_now();
	f.view->process_frame_for_test(0.7);
	f.view->update_now();
	const LayoutTree &t = f.tree();
	REQUIRE(t.top_layer.size() == 1);
	const Rect2 tip = t.boxes[t.top_layer[0].box].border_rect;
	CHECK(f.tree().layer_active);
	CHECK(tip.position.y + tip.size.y <= 0.5f); // above the view's top edge, beside the element it describes
	CHECK(Rect2(0, 0, 400, 300).encloses(Rect2(tip.position + f.view->get_position(), tip.size)));
}

static void collect_bounds(const Dictionary &p_node, Vector<Pair<String, Rect2>> &r_out) {
	r_out.push_back(Pair<String, Rect2>(p_node.get("name", ""), p_node.get("bounds", Rect2())));
	Array kids = p_node.get("children", Array());
	for (int i = 0; i < kids.size(); i++) {
		collect_bounds(kids[i], r_out);
	}
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] the accessibility tree holds the popup, with its bounds past the view") {
	Fixture f("<style>body{margin:0} #b{anchor-name:--a;width:60px;height:20px;margin:0} #m{position-anchor:--a;position-area:bottom;margin:0;padding:0;border:0;width:90px}"
			  " #m button{display:block;width:90px;height:30px;margin:0}</style>"
			  "<button id='b' popovertarget='m' aria-haspopup='menu'>File</button>"
			  "<div id='m' role='menu' popover><button role='menuitem'>New</button><button role='menuitem'>Open</button><button role='menuitem'>Quit</button></div>",
			Vector2(50, 20), Size2(120, 40));
	f.view->get_element_by_id("m")->show_popover();
	f.view->update_now();
	REQUIRE(f.tree().layer_active);
	Vector<Pair<String, Rect2>> all;
	collect_bounds(f.view->get_accessibility_tree(), all);
	bool quit = false;
	for (const Pair<String, Rect2> &p : all) {
		if (p.first == "Quit") {
			quit = true;
			CHECK(p.second.position.y >= 40.0f); // below the view's bottom edge, and still in the tree
		}
	}
	CHECK(quit);
}

TEST_CASE("[SceneTree][HtmlUI][PopupLayer] the page is clipped to the view by the paint while a popup is out of it") {
	Fixture f("<style>body{margin:0} #big{position:absolute;left:100px;top:0;width:400px;height:400px;background:red}</style>"
			  "<div id='big'></div><select id='s' style='position:absolute;left:0;top:0;width:90px;height:24px'><option>A</option><option>B</option><option>C</option><option>D</option></select>",
			Vector2(50, 20), Size2(120, 40));
	auto push_clips = [&]() {
		int n = 0;
		const DisplayList &dl = f.view->get_display_list();
		for (uint32_t i = 0; i < dl.ops.size(); i++) {
			n += dl.ops[i].type == PAINT_PUSH_CLIP && dl.ops[i].shape.rect == Rect2(Vector2(), f.view->get_size());
		}
		return n;
	};
	const int before = push_clips();
	f.click(f.rect_of("s").get_center());
	REQUIRE(f.is_open("s"));
	CHECK(push_clips() > before); // the view's rectangle is a clip of the display list now
	f.click(Vector2(10, 200)); // away
	CHECK(push_clips() == before);
}

} // namespace TestHtmlUIPopupLayer
