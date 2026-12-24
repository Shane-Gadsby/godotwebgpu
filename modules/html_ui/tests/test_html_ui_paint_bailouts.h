/**************************************************************************/
/*  test_html_ui_paint_bailouts.h                                         */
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
#include "tests/test_utils.h"

#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

namespace TestHtmlUIPaintBailouts {

using namespace HtmlUI;

static HtmlView *make(const String &p_html, bool p_cache = true, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->get_paint_cache_mut().enabled = p_cache;
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

static String why(HtmlView *p_view) {
	return p_view->get_paint_stats()["last_rebuild_reason"];
}

static int64_t count(HtmlView *p_view, const char *p_reason) {
	const Dictionary d = p_view->get_paint_stats()["rebuild_reasons"];
	REQUIRE_MESSAGE(d.has(p_reason), "no such reason: ", p_reason);
	return d[p_reason];
}

static int64_t patched(HtmlView *p_view) {
	return p_view->get_paint_stats()["incremental_builds"];
}

// Every reason there is, and how many builds they were (those that started over).
static int64_t started_over(HtmlView *p_view) {
	int64_t n = 0;
	const Dictionary d = p_view->get_paint_stats()["rebuild_reasons"];
	for (const Variant &k : d.keys()) {
		n += (int64_t)d[k];
	}
	return n;
}

// A change that only paints: no layout runs, so what a test left in the layout tree or the list is still there for the build.
static void paint_edit(HtmlView *p_view, const String &p_id = "a") {
	static int turn = 0;
	p_view->get_element_by_id(p_id)->set_style("color", (turn++ % 2) ? "#f00" : "#0f0");
	p_view->update_now();
}

static DisplayList &list_of(HtmlView *p_view) {
	return const_cast<DisplayList &>(p_view->get_display_list());
}

static LayoutTree &tree_of(HtmlView *p_view) {
	return const_cast<LayoutTree &>(p_view->get_layout_tree());
}

static BoxId box_of(HtmlView *p_view, const String &p_id) {
	const BoxId *b = p_view->get_layout_tree().node_to_box.getptr(p_view->get_element_by_id(p_id)->get_node());
	REQUIRE(b != nullptr);
	return *b;
}

TEST_CASE("[HtmlUI][Paint][Bailout] the first build, a build with the cache off and one after the view dropped what it kept say why") {
	HtmlView *v = make("<div id=a>x</div><div>y</div>");
	CHECK(why(v) == "no_list");
	CHECK(count(v, "no_list") == 1);
	CHECK(patched(v) == 0);
	// A control: a plain edit patches the list, and no reason moves.
	paint_edit(v);
	CHECK(why(v) == "");
	CHECK(patched(v) == 1);
	CHECK(started_over(v) == 1);
	// A resize patches the list too.
	v->set_size(Size2(500, 300));
	v->update_now();
	CHECK(why(v) == "");
	CHECK(count(v, "epoch_changed") == 0);
	// The view drops what it kept (fonts, sheets, something its keys cannot see).
	v->get_paint_cache_mut().invalidate();
	paint_edit(v);
	CHECK(why(v) == "epoch_changed");
	CHECK(count(v, "epoch_changed") == 1);
	paint_edit(v);
	CHECK(why(v) == "");
	memdelete(v);

	HtmlView *off = make("<div id=a>x</div>", false);
	paint_edit(off);
	CHECK(why(off) == "cache_off");
	CHECK(count(off, "cache_off") == 1);
	CHECK(patched(off) == 0);
	memdelete(off);
}

TEST_CASE("[HtmlUI][Paint][Bailout] the counters add up to the lists that were built") {
	HtmlView *v = make("<div id=a>x</div><div id=b>y</div>");
	const uint64_t serial = v->get_display_list_serial_for_test();
	paint_edit(v);
	paint_edit(v);
	v->get_paint_cache_mut().invalidate();
	paint_edit(v);
	paint_edit(v);
	CHECK(v->get_display_list_serial_for_test() - serial == 4);
	CHECK(patched(v) + started_over(v) == (int64_t)v->get_display_list_serial_for_test());
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] a layout that ran in full: full_damage") {
	// (A modal dialog does this in a test run of its own, but a test that ran before it in the whole suite changes that: the damage is set by hand.)
	HtmlView *v = make("<div id=a>x</div><div id=b>y</div>");
	paint_edit(v);
	CHECK(count(v, "full_damage") == 0);
	tree_of(v).damage.mark_full();
	paint_edit(v);
	CHECK(why(v) == "full_damage");
	CHECK(count(v, "full_damage") == 1);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] a font-size that animates: font_size_animating") {
	HtmlView *v = make("<style>#a{font-size:16px;transition:font-size 1s linear}#a.big{font-size:48px}</style><div id=a>x</div><div id=b>y</div>");
	v->process_frame_for_test(0.0);
	paint_edit(v, "b");
	CHECK(count(v, "font_size_animating") == 0);
	v->get_element_by_id("a")->add_class("big");
	v->process_frame_for_test(0.1);
	v->process_frame_for_test(0.3);
	CHECK(count(v, "font_size_animating") >= 1);
	CHECK(why(v) == "font_size_animating");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] culling that switches on or off: cull_changed") {
	String h = "<div id=a>x</div><div id=ab style='position:absolute;left:0;top:0;height:5px;width:5px'></div>";
	for (int i = 0; i < 1600; i++) {
		h += "<div class=r>r</div>";
	}
	HtmlView *v = make("<style>.r{height:0}</style>" + h);
	paint_edit(v);
	CHECK(count(v, "cull_changed") == 0);
	v->get_element_by_id("ab")->set_style("height", "3000px"); // the page scrolls now: its far boxes are culled
	v->update_now();
	CHECK(why(v) == "cull_changed");
	CHECK(count(v, "cull_changed") == 1);
	paint_edit(v);
	CHECK(why(v) == "");
	v->get_element_by_id("ab")->set_style("height", "10px");
	v->update_now();
	CHECK(count(v, "cull_changed") == 2);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] an element that becomes a 3D context or stops being one: context_3d_changed") {
	HtmlView *v = make("<style>#p{width:120px;height:80px;perspective:300px}#p.st{transform-style:preserve-3d}#c{width:40px;height:40px;transform:rotateY(30deg);background:#0a0}</style><div id=p><div id=c>c</div></div><div id=a>x</div>");
	paint_edit(v);
	CHECK(count(v, "context_3d_changed") == 0);
	v->get_element_by_id("p")->add_class("st");
	v->update_now();
	CHECK(why(v) == "context_3d_changed");
	CHECK(count(v, "context_3d_changed") == 1);
	v->get_element_by_id("p")->remove_class("st");
	v->update_now();
	CHECK(count(v, "context_3d_changed") == 2);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] an element that becomes fixed or stops being fixed: fixed_appeared, fixed_changed") {
	HtmlView *v = make("<style>#f{width:50px;height:50px;background:red}#f.fx{position:fixed;left:5px;top:5px}</style><div id=a>x</div><div id=f>f</div>");
	paint_edit(v);
	CHECK(started_over(v) == 1); // (the first build)
	v->get_element_by_id("f")->add_class("fx");
	v->update_now();
	CHECK(why(v) == "fixed_appeared");
	CHECK(count(v, "fixed_appeared") == 1);
	v->get_element_by_id("f")->remove_class("fx");
	v->update_now();
	CHECK(why(v) == "fixed_changed");
	CHECK(count(v, "fixed_changed") == 1);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] shader pictures: shader_pictures and shader_picture_needed") {
	TestHtmlUIUserDir::ensure();
	const String shader = TestUtils::get_temp_path(itos(OS::get_singleton()->get_process_id()) + "_html_ui_bailouts.gdshader");
	{
		Ref<FileAccess> f = FileAccess::open(shader, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("shader_type canvas_item;\nvoid fragment() { COLOR = vec4(UV, 0.5, 1.0); }\n");
	}
	const Vector<String> roots = { "res://", OS::get_singleton()->get_temp_path(), TestUtils::get_temp_path("") };
	for (int with_mask = 0; with_mask < 2; with_mask++) {
		HtmlView *v = memnew(HtmlView);
		v->set_content_minimum_size(false);
		v->set_size(Size2(400, 300));
		v->set_allowed_roots(PackedStringArray(roots));
		v->load_html_string("<body style='margin:0'><style>#m.on{mask-image:shader(url(" + shader + "))}</style><div id=m style='width:100px;height:60px;background:#08f' class='" + String(with_mask ? "on" : "") + "'></div><div id=a>x</div></body>");
		v->update_now();
		paint_edit(v);
		if (with_mask) {
			// The list has a shader() picture: an incremental build would have to render it, so the whole list is built again.
			CHECK(why(v) == "shader_pictures");
			CHECK(count(v, "shader_pictures") == 1);
			CHECK(count(v, "shader_picture_needed") == 0);
		} else {
			// None yet: the edit patches the list, and the mask that is added needs a picture in the middle of the patch.
			CHECK(why(v) == "");
			v->get_element_by_id("m")->add_class("on");
			v->update_now();
			CHECK(why(v) == "shader_picture_needed");
			CHECK(count(v, "shader_picture_needed") == 1);
			CHECK(count(v, "shader_pictures") == 0);
		}
		memdelete(v);
	}
}

TEST_CASE("[HtmlUI][Paint][Bailout] changes that keep moving what they reach up the tree: follow_up_unsettled") {
	const String html = "<style>body{margin:0}#g{display:grid;grid-template-columns:repeat(3,60px);gap:4px}.s{width:60px;height:60px;background:#223;border:1px solid #556}"
						".i{width:10px;height:10px;background:#68a}</style>"
						"<div id='g'><div class='s' id='s0'><div class='i' id='i0'></div></div><div class='s' id='s1'><div class='i' id='i1'></div></div></div><div id=a>x</div>";
	html_ui_set_follow_up_rounds_for_test(0);
	HtmlView *v = make(html);
	v->get_element_by_id("i0")->set_style("outline", "6px solid #f00");
	v->update_now();
	html_ui_set_follow_up_rounds_for_test(3);
	CHECK(why(v) == "follow_up_unsettled");
	CHECK(count(v, "follow_up_unsettled") == 1);
	memdelete(v);
	// The control: with the rounds it has, the same change patches the list.
	v = make(html);
	v->get_element_by_id("i0")->set_style("outline", "6px solid #f00");
	v->update_now();
	CHECK(why(v) == "");
	CHECK(count(v, "follow_up_unsettled") == 0);
	memdelete(v);
}

// What the layout and the last list hold when they were made for something else than this build is set by hand: the reasons that need a
// top layer, another root or a layout of the root's whole subtree are reached by a build in no simple page (a layout that does any of it
// runs in full first, which is "full_damage").
TEST_CASE("[HtmlUI][Paint][Bailout] a list made for another root: root_changed") {
	HtmlView *v = make("<div id=a>x</div><div>y</div>");
	list_of(v).prev_root_box = 7;
	paint_edit(v);
	CHECK(why(v) == "root_changed");
	CHECK(count(v, "root_changed") == 1);
	paint_edit(v);
	CHECK(why(v) == "");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] a list made for another top layer: top_layer_changed") {
	HtmlView *v = make("<div id=a>x</div><div>y</div>");
	list_of(v).prev_top_layer.push_back(3);
	list_of(v).prev_top_layer.push_back(4);
	paint_edit(v);
	CHECK(why(v) == "top_layer_changed");
	CHECK(count(v, "top_layer_changed") == 1);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] a list made for a page clipped by a layer it no longer has: layer_active_changed") {
	HtmlView *v = make("<div id=a>x</div><div>y</div>");
	list_of(v).prev_layer_active = !v->get_layout_tree().layer_active;
	paint_edit(v);
	CHECK(why(v) == "layer_active_changed");
	CHECK(count(v, "layer_active_changed") == 1);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] layout that rebuilt the root's whole subtree: root_damaged") {
	HtmlView *v = make("<div id=a>x</div><div>y</div>");
	tree_of(v).damage.mark_subtree(0);
	paint_edit(v);
	CHECK(why(v) == "root_damaged");
	CHECK(count(v, "root_damaged") == 1);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] a laid out subtree of more than 2,048 boxes is not walked: damage_too_large") {
	String h;
	for (int i = 0; i < 2100; i++) {
		h += "<div>r</div>";
	}
	HtmlView *v = make("<div id=a>x</div><div id=big>" + h + "</div>");
	// A subtree of a few boxes is walked and its chunk painted again.
	tree_of(v).damage.mark_subtree(box_of(v, "a"));
	paint_edit(v);
	CHECK(count(v, "damage_too_large") == 0);
	CHECK(why(v) == "");
	tree_of(v).damage.mark_subtree(box_of(v, "big"));
	paint_edit(v);
	CHECK(why(v) == "damage_too_large");
	CHECK(count(v, "damage_too_large") == 1);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Paint][Bailout] a chunk to be painted again that holds a fixed element: fixed_descendant, and a 3D context with no chunk: context_3d_detached") {
	{
		HtmlView *v = make("<div id=c style='position:relative;width:100px;height:60px;background:#223'><span>t</span><div style='position:fixed;left:5px;top:5px;width:10px;height:10px;background:red'></div></div><div id=a>x</div>");
		tree_of(v).damage.mark_subtree(box_of(v, "c"));
		paint_edit(v);
		CHECK(why(v) == "fixed_descendant");
		CHECK(count(v, "fixed_descendant") == 1);
		memdelete(v);
	}
	{
		HtmlView *v = make("<style>#p{width:120px;height:80px;perspective:300px;transform-style:preserve-3d}#c{width:40px;height:40px;transform:rotateY(30deg);background:#0a0}</style><div id=p><div id=c>c</div></div><div id=a>x</div>");
		paint_edit(v, "c");
		CHECK(count(v, "context_3d_detached") == 0);
		const BoxId pb = box_of(v, "p");
		REQUIRE(pb < list_of(v).chunks.size());
		REQUIRE(list_of(v).chunks[pb] != nullptr);
		list_of(v).chunks[pb]->mounted = false;
		paint_edit(v, "c");
		CHECK(why(v) == "context_3d_detached");
		CHECK(count(v, "context_3d_detached") == 1);
		memdelete(v);
	}
}

TEST_CASE("[HtmlUI][Paint][Bailout] the painter says how it replayed the list") {
	HtmlView *v = make("<div id=a>x</div><div id=b>y</div>");
	const auto replays = [&](const char *p_name) -> int64_t {
		const Dictionary d = v->get_paint_stats()["replay_reasons"];
		REQUIRE_MESSAGE(d.has(p_name), "no such replay reason: ", p_name);
		return d[p_name];
	};
	const auto last = [&]() -> String { return v->get_paint_stats()["last_replay_reason"]; };
	// The first replay has nothing on the canvas to patch: the view asks for every item to be made.
	CHECK(last() == "full_requested");
	CHECK(replays("full_requested") == 1);
	const int64_t fast = replays("fast_path");
	paint_edit(v);
	CHECK(last() == "fast_path");
	CHECK(replays("fast_path") == fast + 1);
	// A box that comes with a chunk of its own changes the structure of the list: the specs are made again and matched with the canvas items.
	const int64_t structure = replays("structure_changed");
	v->get_element_by_id("b")->set_inner_html("<div style='position:relative;z-index:1;opacity:.5'>z</div><div style='position:relative;z-index:2;opacity:.5'>w</div>");
	v->update_now();
	CHECK(replays("structure_changed") == structure + 1);
	CHECK(last() == "structure_changed");
	// Every key is there from the start, and the counts add up to the replays that were made.
	const Dictionary all = v->get_paint_stats()["replay_reasons"];
	int64_t total = 0;
	for (const Variant &k : all.keys()) {
		total += (int64_t)all[k];
	}
	CHECK(all.size() == 15);
	CHECK(total == 3);
	memdelete(v);
}

} // namespace TestHtmlUIPaintBailouts
