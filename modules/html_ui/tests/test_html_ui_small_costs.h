/**************************************************************************/
/*  test_html_ui_small_costs.h                                            */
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

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/message_queue.h"
#include "core/os/memory.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_accessibility.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_font_display.h"
#include "modules/html_ui/view/html_input_glyphs.h"
#include "modules/html_ui/view/html_view.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

#include "modules/html_ui/view/html_pointer_3d.h"
#include "modules/html_ui/view/html_view_3d.h"
#endif

// Task 727 (item 50 of the first-principles review): the accessibility tree, 3D panels and the small costs outside bindings. Each case
// counts what the code does for one thing (a rebuild of the tree, one mouse event over several panels, a joypad event, an image that
// arrived) as a count the code gives, and says what it must come to. The figures before the change are in
// webgpu_notes/pending/727.md.

namespace Memory {
uint64_t get_thread_alloc_calls();
} // namespace Memory

namespace TestHtmlUISmallCosts {

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// The accessibility tree

static String list_page(int p_rows) {
	String html = "<main aria-label='all'>";
	for (int i = 0; i < p_rows; i++) {
		html += vformat("<div class='row'><a href='#r%d' aria-label='row %d'>link %d</a><button aria-pressed='false'>b</button></div>", i, i, i);
	}
	return html + "</main>";
}

TEST_CASE("[HtmlUI][SmallCosts][A11y] a rebuild of the tree moves it into place and makes one block per node, not two") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 400));
	view->load_html_string(list_page(300));
	view->update_now();
	Accessibility &a11y = view->get_accessibility();
	a11y.get_tree(true); // (warms what a thread keeps)
	const uint32_t rebuilds = a11y.get_rebuild_count_for_test();
	const uint64_t a0 = Memory::get_thread_alloc_calls();
	const A11yTree &tree = a11y.get_tree(true);
	const uint64_t allocs = Memory::get_thread_alloc_calls() - a0;
	const int nodes = tree.nodes.size();
	REQUIRE(nodes > 600);
	CHECK(a11y.get_rebuild_count_for_test() == rebuilds + 1);
	print_line(vformat("SMALLCOSTS727 a11y: %d nodes, %d allocations for one rebuild (%.2f a node)", nodes, (int64_t)allocs, (double)allocs / nodes));
	// The tree is the same one: every element is found by its DOM node, and a button keeps its state.
	Ref<HtmlElement> link = view->query_selector("a");
	REQUIRE(link.is_valid());
	CHECK(tree.find(link->get_node()) > 0);
	CHECK(tree.nodes[tree.find(link->get_node())].name == "row 0");
	// Nothing changed: asking again does not build again.
	a11y.get_tree();
	CHECK(a11y.get_rebuild_count_for_test() == rebuilds + 1);
	CHECK((double)allocs / nodes < 12.0); // (it was 37.8: the names asked for and the copy of the two lookup tables)
	memdelete(view);
}

TEST_CASE("[HtmlUI][SmallCosts][A11y] a view nobody reads aloud never makes the accessibility state, and one that is asked does") {
	print_line(vformat("SMALLCOSTS727 sizeof(HtmlView) %d, sizeof(Accessibility) %d", (int64_t)sizeof(HtmlView), (int64_t)sizeof(Accessibility)));
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<div style='height:1000px'><input id='t' value='x'><button id='b'>b</button></div>");
	view->update_now();
	view->get_element_by_id("t")->focus();
	view->process_frame_for_test(0.6); // (the caret blinks)
	view->scroll_by(Vector2(0, 40), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	view->process_frame_for_test(0.016);
	CHECK_FALSE(view->has_accessibility_state());
	CHECK(view->get_a11y_dirty_marks_for_test() == 0);
	// A script (or a screen reader) asks: the state is made, and the tree is built whole from the page as it is.
	const String text = view->get_accessibility_tree_text();
	CHECK(view->has_accessibility_state());
	CHECK(text.contains("button"));
	CHECK(text.contains("textbox"));
	// From then on what changes is noticed.
	const uint32_t marks = view->get_a11y_dirty_marks_for_test();
	view->scroll_by(Vector2(0, 40), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	CHECK(view->get_a11y_dirty_marks_for_test() > marks);
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// 3D panels

#ifndef _3D_DISABLED

struct Stack {
	Vector<HtmlView3D *> panels;
	Camera3D *camera = nullptr;
	// p_spread: the panels stand side by side (2.2 m apart); else they are stacked in front of each other.
	Stack(int p_count, bool p_spread) {
		for (int i = 0; i < p_count; i++) {
			HtmlView3D *panel = memnew(HtmlView3D);
			panel->set_size(Vector2(2, 1));
			panel->set_resolution(Vector2i(400, 200));
			panel->set_position(p_spread ? Vector3((i - p_count / 2) * 2.2f, 0, 0) : Vector3(0, 0, i * 0.05f));
			SceneTree::get_singleton()->get_root()->add_child(panel);
			panel->load_html_string("<style>body{margin:0;background:#222}</style><div style='width:400px;height:200px'>x</div>");
			panel->get_view()->update_now();
			panels.push_back(panel);
		}
		camera = memnew(Camera3D);
		SceneTree::get_singleton()->get_root()->add_child(camera);
		camera->set_position(Vector3(0, 0, p_spread ? 12 : 4));
		camera->make_current();
	}
	~Stack() {
		for (HtmlView3D *panel : panels) {
			SceneTree::get_singleton()->get_root()->remove_child(panel);
			memdelete(panel);
		}
		SceneTree::get_singleton()->get_root()->remove_child(camera);
		memdelete(camera);
	}
	// A mouse motion over the middle of panel p_index, handed to every panel as the viewport hands an event to every node.
	void move_mouse_over(int p_index, const Vector2 &p_nudge = Vector2()) {
		const Vector2 screen = camera->unproject_position(panels[p_index]->page_to_world(Vector2(200, 100))) + p_nudge;
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();
		mm->set_position(screen);
		mm->set_global_position(screen);
		for (HtmlView3D *panel : panels) {
			panel->input(mm);
		}
	}
};

TEST_CASE("[HtmlUI][SmallCosts][World][SceneTree] one mouse event tests each panel's surface once, however many are stacked") {
	Stack stack(8, false);
	stack.move_mouse_over(7, Vector2(3, 0)); // (another place first, so what is made on the first event is there)
	const uint64_t before = HtmlView3D::get_ray_tests_for_test();
	stack.move_mouse_over(7);
	const uint64_t tests = HtmlView3D::get_ray_tests_for_test() - before;
	print_line(vformat("SMALLCOSTS727 3d stacked: %d ray tests for one mouse event over 8 panels", (int64_t)tests));
	// The nearest panel takes the pointer, the ones behind it do not.
	for (int i = 0; i < 8; i++) {
		CHECK(stack.panels[i]->is_pointer_inside(0) == (i == 7));
	}
	CHECK(tests == 8);
}

TEST_CASE("[HtmlUI][SmallCosts][World][SceneTree] one mouse event over panels side by side tests each surface once") {
	Stack stack(8, true);
	stack.move_mouse_over(3, Vector2(3, 0));
	const uint64_t before = HtmlView3D::get_ray_tests_for_test();
	stack.move_mouse_over(3);
	const uint64_t tests = HtmlView3D::get_ray_tests_for_test() - before;
	print_line(vformat("SMALLCOSTS727 3d spread: %d ray tests for one mouse event over 8 panels", (int64_t)tests));
	for (int i = 0; i < 8; i++) {
		CHECK(stack.panels[i]->is_pointer_inside(0) == (i == 3));
	}
	CHECK(tests == 8);
}

TEST_CASE("[HtmlUI][SmallCosts][World][SceneTree] a ray is tested again when the panel moved, was resized or turned away, and not otherwise") {
	Stack stack(1, true);
	HtmlView3D *panel = stack.panels[0];
	const Vector3 origin(0, 0, 5), direction(0, 0, -1);
	CHECK(panel->raycast(origin, direction)["hit"]);
	const uint64_t before = HtmlView3D::get_ray_tests_for_test();
	CHECK(panel->raycast(origin, direction)["hit"]);
	CHECK(HtmlView3D::get_ray_tests_for_test() == before); // the same ray at the same panel: the answer it gave
	panel->set_position(Vector3(10, 0, 0));
	CHECK_FALSE(panel->raycast(origin, direction)["hit"]); // it moved away
	panel->set_position(Vector3(0, 0, 0));
	CHECK(panel->raycast(origin, direction)["hit"]);
	panel->set_size(Vector2(0.01f, 0.01f)); // far too small to be hit off its middle
	CHECK_FALSE(panel->raycast(Vector3(0.5f, 0, 5), direction)["hit"]);
	panel->set_size(Vector2(2, 1));
	CHECK(panel->raycast(Vector3(0.5f, 0, 5), direction)["hit"]);
	panel->set_double_sided(false);
	CHECK_FALSE(panel->raycast(Vector3(0, 0, -5), Vector3(0, 0, 1))["hit"]); // from behind
	panel->set_double_sided(true);
	CHECK(panel->raycast(Vector3(0, 0, -5), Vector3(0, 0, 1))["hit"]);
	// A distance limit given by the call is applied to the same answer.
	CHECK(panel->raycast(origin, direction, 100.0f)["hit"]);
	CHECK_FALSE(panel->raycast(origin, direction, 1.0f)["hit"]);
}

TEST_CASE("[HtmlUI][SmallCosts][World][SceneTree] a laser pointer that has not moved tests no ray") {
	Stack stack(8, true);
	HtmlPointer3D *laser = memnew(HtmlPointer3D);
	laser->set_show_ray(false);
	SceneTree::get_singleton()->get_root()->add_child(laser);
	const Vector3 target = stack.panels[2]->page_to_world(Vector2(200, 100));
	laser->set_position(target + Vector3(0, 0, 3));
	laser->look_at(target);
	laser->tick_for_test(0.016);
	CHECK(laser->get_target() == stack.panels[2]);
	CHECK(laser->has_target_hit());
	const uint64_t before = HtmlView3D::get_ray_tests_for_test();
	laser->tick_for_test(0.016);
	const uint64_t tests = HtmlView3D::get_ray_tests_for_test() - before;
	print_line(vformat("SMALLCOSTS727 laser: %d ray tests for a tick that changed nothing, 8 panels", (int64_t)tests));
	CHECK(laser->get_target() == stack.panels[2]);
	CHECK(laser->has_target_hit());
	CHECK(tests == 0);
	// Turned to another panel, it finds that one.
	laser->set_position(stack.panels[5]->page_to_world(Vector2(200, 100)) + Vector3(0, 0, 3));
	laser->look_at(stack.panels[5]->page_to_world(Vector2(200, 100)));
	laser->tick_for_test(0.016);
	CHECK(laser->get_target() == stack.panels[5]);
	// A panel that moved under a still laser: it loses the pointer.
	stack.panels[5]->set_position(stack.panels[5]->get_position() + Vector3(0, 20, 0));
	laser->tick_for_test(0.016);
	CHECK(laser->get_target() == nullptr);
	SceneTree::get_singleton()->get_root()->remove_child(laser);
	memdelete(laser);
}

#endif // _3D_DISABLED

// ---------------------------------------------------------------------------------------------------------------------
// Small costs outside bindings

static Ref<InputEventJoypadMotion> stick(int p_device, JoyAxis p_axis, float p_value) {
	Ref<InputEventJoypadMotion> e;
	e.instantiate();
	e->set_device(p_device);
	e->set_axis(p_axis);
	e->set_axis_value(p_value);
	return e;
}

TEST_CASE("[HtmlUI][SmallCosts][Input] a held stick does not read the project settings for each event") {
	using D = HtmlInputDevice;
	const D::Device device = D::get_device();
	D::set_device(D::DEVICE_KEYBOARD, D::get_family());
	D::reset_hysteresis();
	uint64_t t = 1000;
	const uint64_t before = D::get_setting_reads_for_test();
	for (int i = 0; i < 100; i++) {
		D::note_event(stick(0, JoyAxis::LEFT_X, 0.1f), t += 8);
	}
	const uint64_t reads = D::get_setting_reads_for_test() - before;
	print_line(vformat("SMALLCOSTS727 input: %d project setting reads for 100 stick events", (int64_t)reads));
	CHECK(reads <= 3);
	// A stick past the engage point switches the device, as it did.
	CHECK(D::get_device() == D::DEVICE_KEYBOARD);
	D::note_event(stick(0, JoyAxis::LEFT_X, 0.9f), t += 8);
	CHECK(D::get_device() == D::DEVICE_GAMEPAD);
	// A setting changed while running is the one that counts, from the next frame on.
	D::set_device(D::DEVICE_KEYBOARD, D::get_family());
	D::reset_hysteresis();
	ProjectSettings *ps = ProjectSettings::get_singleton();
	const Variant old_engage = ps->get_setting("html_ui/input/device_switch/axis_engage");
	ps->set_setting("html_ui/input/device_switch/axis_engage", 0.95);
	if (MessageQueue::get_singleton()) {
		MessageQueue::get_singleton()->flush();
	}
	D::note_event(stick(0, JoyAxis::LEFT_X, 0.9f), t += 8);
	CHECK(D::get_device() == D::DEVICE_KEYBOARD); // 0.9 is under the new 0.95
	D::note_event(stick(0, JoyAxis::LEFT_X, 0.0f), t += 8);
	D::note_event(stick(0, JoyAxis::LEFT_X, 0.99f), t += 8);
	CHECK(D::get_device() == D::DEVICE_GAMEPAD);
	ps->set_setting("html_ui/input/device_switch/axis_engage", old_engage);
	if (MessageQueue::get_singleton()) {
		MessageQueue::get_singleton()->flush();
	}
	D::set_device(device, D::get_family());
	D::reset_hysteresis();
}

static void write_png(const String &p_path, const Color &p_color) {
	TestHtmlUIUserDir::ensure();
	Ref<Image> img = Image::create_empty(8, 8, false, Image::FORMAT_RGBA8);
	img->fill(p_color);
	REQUIRE(img->save_png(p_path) == OK);
}

TEST_CASE("[HtmlUI][SmallCosts][Images] a picture that arrived is looked for once for each address, not once for each element") {
	const String path = "user://small_costs_727.png";
	write_png(path, Color(1, 0, 0));
	String html = "<style>body{margin:0}.t{width:8px;height:8px;background-image:url(" + path + ")}</style>";
	for (int i = 0; i < 400; i++) {
		html += "<div class='t'></div>";
	}
	html += "<div id='other' style='width:8px;height:8px;background-image:url(user://small_costs_727_b.png)'></div>";
	write_png("user://small_costs_727_b.png", Color(0, 1, 0));
	HtmlView *view = memnew(HtmlView);
	view->set_async_image_decode(false);
	view->set_size(Size2(400, 300));
	PackedStringArray roots;
	roots.push_back("user://");
	view->set_allowed_roots(roots);
	view->load_html_string(html, String());
	for (int i = 0; i < 3; i++) {
		view->process_frame_for_test(0.016);
	}
	const uint64_t before = HtmlView::get_image_key_builds_for_test();
	write_png(path, Color(0, 0, 1));
	view->reload_image(path);
	for (int i = 0; i < 3; i++) {
		view->process_frame_for_test(0.016);
	}
	const uint64_t builds = HtmlView::get_image_key_builds_for_test() - before;
	print_line(vformat("SMALLCOSTS727 images: %d cache keys built for one arrival, 401 elements, 2 addresses", (int64_t)builds));
	CHECK(builds <= 4);
	memdelete(view);
}

TEST_CASE("[HtmlUI][SmallCosts][Forms] the kind of an input is worked out from its type without making a string") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<input id='a' type=' Text '><input id='b' type='CHECKBOX'><input id='c' type='Range'><input id='d'><input id='e' type='bogus'><input id='f' type='datetime-local'>");
	view->update_now();
	const NodeId a = view->get_element_by_id("a")->get_node(), b = view->get_element_by_id("b")->get_node(), c = view->get_element_by_id("c")->get_node();
	const NodeId d = view->get_element_by_id("d")->get_node(), e = view->get_element_by_id("e")->get_node(), f = view->get_element_by_id("f")->get_node();
	const Dom &dom = view->get_dom();
	CHECK(FormControls::kind_of(dom, a) == FormControls::KIND_TEXT);
	CHECK(FormControls::kind_of(dom, b) == FormControls::KIND_CHECKBOX);
	CHECK(FormControls::kind_of(dom, c) == FormControls::KIND_RANGE);
	CHECK(FormControls::kind_of(dom, d) == FormControls::KIND_TEXT);
	CHECK(FormControls::kind_of(dom, e) == FormControls::KIND_NONE);
	CHECK(FormControls::kind_of(dom, f) == FormControls::KIND_DATETIME);
	const uint64_t a0 = Memory::get_thread_alloc_calls();
	for (int i = 0; i < 1000; i++) {
		FormControls::kind_of(dom, a);
		FormControls::kind_of(dom, b);
		FormControls::kind_of(dom, c);
	}
	const uint64_t allocs = Memory::get_thread_alloc_calls() - a0;
	print_line(vformat("SMALLCOSTS727 forms: %d heap blocks for 3000 kind_of calls", (int64_t)allocs));
	CHECK(allocs == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][SmallCosts][Fonts] a font face that is done is not kept, and its page goes on") {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path("user://small_costs_727"));
	{
		Ref<FileAccess> in = FileAccess::open("thirdparty/fonts/Inter_Regular.woff2", FileAccess::READ);
		REQUIRE(in.is_valid());
		const Vector<uint8_t> bytes = in->get_buffer(in->get_length());
		Ref<FileAccess> out = FileAccess::open("user://small_costs_727/f.woff2", FileAccess::WRITE);
		REQUIRE(out.is_valid());
		out->store_buffer(bytes.ptr(), bytes.size());
	}
	FontResolver::clear_font_faces(true);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_manual_clock(true);
	view->set_font_load_delay(0.2f);
	PackedStringArray roots;
	roots.push_back("user://");
	view->set_allowed_roots(roots);
	view->load_html_string("<style>@font-face { font-family: Kept; src: url('user://small_costs_727/f.woff2') } p { font-family: Kept, serif }</style><p id='a'>text</p>", "user://small_costs_727/p.html");
	view->process_frame_for_test(0.0);
	CHECK(view->get_font_faces_held_for_test() > 0); // on its way
	for (int i = 0; i < 20; i++) {
		view->process_frame_for_test(0.1);
	}
	print_line(vformat("SMALLCOSTS727 fonts: %d faces still kept after they all arrived", (int64_t)view->get_font_faces_held_for_test()));
	CHECK(view->get_font_faces_held_for_test() == 0);
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x > 0.0f);
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

TEST_CASE("[HtmlUI][SmallCosts][Tooltip] a tooltip that is showing costs a frame no heap block") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_manual_clock(true);
	view->load_html_string("<style>button{display:block;margin:100px 0 0 100px;width:80px;height:30px}</style><button id='a' title='Saves it'>Save</button><button id='b'>none</button>");
	view->update_now();
	const auto move_to = [&](const Vector2 &p_at) {
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();
		mm->set_position(p_at);
		mm->set_global_position(p_at);
		view->gui_input(mm);
	};
	const auto frame_cost = [&](int p_frames) {
		const uint64_t a0 = Memory::get_thread_alloc_calls();
		for (int i = 0; i < p_frames; i++) {
			view->process_frame_for_test(0.016);
		}
		return (Memory::get_thread_alloc_calls() - a0) / (double)p_frames;
	};
	move_to(view->get_element_by_id("b")->get_bounding_rect().get_center());
	view->process_frame_for_test(0.016);
	frame_cost(5);
	const double without = frame_cost(50);
	move_to(view->get_element_by_id("a")->get_bounding_rect().get_center());
	view->process_frame_for_test(0.6); // past the delay: it shows
	view->update_now();
	frame_cost(5);
	const double with = frame_cost(50);
	print_line(vformat("SMALLCOSTS727 tooltip: %.2f heap blocks a frame with a tooltip showing, %.2f without", with, without));
	CHECK(with <= without + 0.01);
	memdelete(view);
}

} // namespace TestHtmlUISmallCosts
