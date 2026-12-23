/**************************************************************************/
/*  test_html_ui_small_batch.h                                            */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/os/os.h"
#include "scene/resources/style_box_flat.h"
#include "servers/rendering/rendering_server.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/html_ui/dom/html_dom.h"
#include "modules/html_ui/paint/canvas_painter.h"
#include "modules/html_ui/paint/clip_geometry.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/paint/shader_picture.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/theme/style_box_css.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The painter and builder small batch (task 720): each finding is a count the code gives, taken with the old way and the new in one process
// (or against the work the old way did anyway), and the picture or the recorded digest is the same either way.

namespace TestHtmlUISmallBatch {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, bool p_digest = false) {
	HtmlView *view = memnew(HtmlView);
	view->get_painter().set_record_digest(p_digest);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->set_allowed_roots(PackedStringArray({ "res://", OS::get_singleton()->get_temp_path(), TestUtils::get_temp_path("") }));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][SmallBatch] a path() is parsed and flattened once for each text, and shifted for each box (DL-21)") {
	const String path = "M0 0 C10 0 20 10 20 20 S40 30 40 40 Q50 50 60 40 T80 40 Z";
	html_ui_set_path_cache_for_test(true);
	LocalVector<Vector2> first, second;
	const uint64_t before = html_ui_path_flatten_count();
	CHECK(html_ui_flatten_svg_path(path, Vector2(5, 7), first));
	CHECK(html_ui_flatten_svg_path(path, Vector2(100, 40), second));
	CHECK_MESSAGE(html_ui_path_flatten_count() - before == 1, "the second box takes the polygon the first made");
	REQUIRE(first.size() == second.size());
	for (uint32_t i = 0; i < first.size(); i++) {
		if (first[i].x == ResolvedClip::BREAK) {
			CHECK(second[i].x == ResolvedClip::BREAK);
		} else {
			CHECK(second[i].is_equal_approx(first[i] + Vector2(95, 33)));
		}
	}
	// The same two boxes with the lookup off: each parses the text again (this is what the count measures).
	html_ui_set_path_cache_for_test(false);
	LocalVector<Vector2> plain;
	const uint64_t off_before = html_ui_path_flatten_count();
	CHECK(html_ui_flatten_svg_path(path, Vector2(5, 7), plain));
	CHECK(html_ui_flatten_svg_path(path, Vector2(100, 40), plain));
	CHECK(html_ui_path_flatten_count() - off_before == 2);
	html_ui_set_path_cache_for_test(true);
	LocalVector<Vector2> bad;
	CHECK_FALSE(html_ui_flatten_svg_path("M0 0 L10", Vector2(), bad));
	CHECK_FALSE(html_ui_flatten_svg_path("M0 0 L10", Vector2(), bad)); // a text that fails is remembered as failing
}

TEST_CASE("[HtmlUI][SmallBatch] a box with no radius resolves none, one with a radius resolves it as before (DL-22)") {
	HtmlView *view = make_view("<div id=a style='width:60px;height:30px;background:#357'></div>");
	const uint64_t after_square = html_ui_border_radius_resolves();
	view->get_element_by_id("a")->set_style("background", "#753");
	view->update_now();
	CHECK_MESSAGE(html_ui_border_radius_resolves() == after_square, "square boxes painted again: no radius length resolved");
	view->get_element_by_id("a")->set_style("border-radius", "50% 10px 4px 8px");
	view->update_now();
	CHECK_MESSAGE(html_ui_border_radius_resolves() > after_square, "a rounded box resolves its radii");
	// The shape: percentages against the box, and an overflowing sum scaled down together.
	ComputedStyle style;
	style.border_radius[0].horizontal = Length::make_percent(50.0f);
	style.border_radius[0].vertical = Length::make_px(100.0f);
	style.border_radius[1].horizontal = Length::make_px(40.0f);
	const RoundedRect shape = html_ui_make_border_shape(Rect2(0, 0, 80, 40), Vector2(80, 40), style);
	CHECK(shape.radii[0].x == doctest::Approx(16.0f)); // top: 40 + 40 = 80 fits; left: 100 + 0 over a 40 high box scales everything by 0.4
	CHECK(shape.radii[0].y == doctest::Approx(40.0f));
	ComputedStyle none;
	const RoundedRect plain = html_ui_make_border_shape(Rect2(3, 4, 80, 40), Vector2(80, 40), none);
	CHECK(plain.rect == Rect2(3, 4, 80, 40));
	for (int i = 0; i < 4; i++) {
		CHECK(plain.radii[i] == Vector2());
	}
	CHECK_FALSE(plain.is_rounded());
	memdelete(view);
}

TEST_CASE("[HtmlUI][SmallBatch] the cull test reads one bit of the node, set for the tags the list paints in their own way (DL-24)") {
	Dom dom;
	const char *special[] = { "input", "select", "textarea", "progress", "meter", "details", "summary", "video", "audio", "canvas", "iframe", "object", "embed", "svg", "img", "picture", "dialog", "marquee", "label" };
	for (const char *tag : special) {
		const NodeId id = dom.create_element(StringName(tag));
		CHECK_MESSAGE(dom.get(id).special_paint, (String("<") + tag + "> is special"));
		CHECK(html_ui_tag_paints_specially(StringName(tag)));
	}
	const char *plain[] = { "div", "span", "p", "button", "ul", "li", "a", "h1", "section", "godot-slot" };
	for (const char *tag : plain) {
		const NodeId id = dom.create_element(StringName(tag));
		CHECK_MESSAGE(!dom.get(id).special_paint, (String("<") + tag + "> is not"));
	}
	const NodeId upper = dom.create_element(StringName("INPUT"));
	CHECK_MESSAGE(dom.get(upper).special_paint, "the tag is lower-cased before the bit is set");
}

TEST_CASE("[HtmlUI][SmallBatch] a translucent text stroke fetches each glyph's outline once, not on every build (DL-26)") {
	const String html = "<div id=a style='font:40px sans-serif;-webkit-text-stroke:6px rgba(0,0,255,.5);color:#222'>Hello Stroke</div>";
	html_ui_set_glyph_outline_cache_for_test(true);
	HtmlView *view = make_view(html);
	const uint64_t first = html_ui_glyph_contour_fetches();
	CHECK_MESSAGE(first > 0, "the first build asks the text server");
	for (int i = 0; i < 3; i++) {
		view->get_element_by_id("a")->set_style("color", i % 2 ? "#333" : "#444");
		view->update_now();
	}
	CHECK_MESSAGE(html_ui_glyph_contour_fetches() == first, "three rebuilds of the same text ask for no glyph again");
	memdelete(view);
	html_ui_set_glyph_outline_cache_for_test(false);
	HtmlView *off = make_view(html);
	const uint64_t off_first = html_ui_glyph_contour_fetches();
	for (int i = 0; i < 3; i++) {
		off->get_element_by_id("a")->set_style("color", i % 2 ? "#333" : "#444");
		off->update_now();
	}
	CHECK_MESSAGE(html_ui_glyph_contour_fetches() >= off_first + 3 * 10, "without the lookup every rebuild asks for every glyph");
	memdelete(off);
	html_ui_set_glyph_outline_cache_for_test(true);
}

TEST_CASE("[HtmlUI][SmallBatch] a stylebox page is not walked for styleboxes after a build that did not touch one (DL-25)") {
	const String dir = TestUtils::get_temp_path("html_ui_small_batch");
	DirAccess::make_dir_recursive_absolute(dir);
	Ref<StyleBoxFlat> box;
	box.instantiate();
	box->set_bg_color(Color(0, 1, 0));
	const String file = dir.path_join("box.tres");
	REQUIRE(ResourceSaver::save(box, file) == OK);
	HtmlView *view = make_view("<div id=a style=\"width:80px;height:40px;-godot-stylebox:url('" + file + "')\"></div><div id=b style='width:80px;height:20px;background:#357'>text</div>");
	const DisplayList &list = view->get_display_list();
	REQUIRE_MESSAGE(list.chunks_with_styleboxes > 0, "the page holds a stylebox chunk");
	const uint64_t serial = list.watch_serial;
	const uint64_t walks = html_ui_collect_walks();
	for (int i = 0; i < 4; i++) {
		view->get_element_by_id("b")->set_style("background", i % 2 ? "#357" : "#753");
		view->update_now();
	}
	CHECK_MESSAGE(list.watch_serial == serial, "the chunks were rebuilt with the same styleboxes");
	CHECK_MESSAGE(html_ui_collect_walks() == walks, "so no build walked the chunks to collect styleboxes");
	view->get_element_by_id("a")->set_style("width", "90px");
	view->update_now();
	CHECK_MESSAGE(list.watch_serial == serial, "the box rebuilt with the same stylebox is still nothing new to watch");
	Ref<StyleBoxFlat> other;
	other.instantiate();
	other->set_bg_color(Color(1, 0, 0));
	const String file2 = dir.path_join("box2.tres");
	REQUIRE(ResourceSaver::save(other, file2) == OK);
	view->get_element_by_id("a")->set_style("-godot-stylebox", "url('" + file2 + "')");
	view->update_now();
	CHECK_MESSAGE(list.watch_serial != serial, "another stylebox is a change to look at");
	CHECK(html_ui_collect_walks() > walks);
	memdelete(view);
}

TEST_CASE("[HtmlUI][SmallBatch] StyleBoxCss builds the meshes of a size once and shifts them for another place (DOM-20)") {
	Ref<StyleBoxFlat> base;
	base.instantiate();
	base->set_bg_color(Color(1, 1, 1, 0.5f)); // not opaque: the shadow is cut out of the box
	base->set_corner_radius_all(8);
	Vector<StyleBoxCss::ShadowSpec> shadows;
	StyleBoxCss::ShadowSpec s;
	s.color = Color(0, 0, 0, 0.6f);
	s.offset = Vector2(2, 3);
	s.blur = 10.0f;
	s.spread = 1.0f;
	shadows.push_back(s);
	Ref<StyleBoxCss> box;
	box.instantiate();
	box->set_base(base);
	box->set_shadows(shadows);
	Vector<StyleBoxCss::Triangles> first, second, fresh;
	box->build_meshes(Rect2(10, 10, 100, 50), 0, first);
	CHECK(box->get_mesh_builds() == 1);
	box->build_meshes(Rect2(40, 90, 100, 50), 0, second);
	CHECK_MESSAGE(box->get_mesh_builds() == 1, "the same size elsewhere takes the meshes it has");
	REQUIRE(first.size() == second.size());
	REQUIRE(first.size() > 0);
	// Against a box that never saw another place.
	Ref<StyleBoxCss> other;
	other.instantiate();
	other->set_base(base);
	other->set_shadows(shadows);
	other->build_meshes(Rect2(40, 90, 100, 50), 0, fresh);
	REQUIRE(fresh.size() == second.size());
	for (int m = 0; m < fresh.size(); m++) {
		REQUIRE(fresh[m].points.size() == second[m].points.size());
		CHECK(fresh[m].indices == second[m].indices);
		for (int i = 0; i < fresh[m].points.size(); i++) {
			REQUIRE(fresh[m].points[i].is_equal_approx(second[m].points[i]));
		}
	}
	// What the meshes read from the box changes them: a new radius is a new build.
	base->set_corner_radius_all(14);
	Vector<StyleBoxCss::Triangles> rounder;
	box->build_meshes(Rect2(40, 90, 100, 50), 0, rounder);
	CHECK(box->get_mesh_builds() == 2);
	// And draw() itself: the parts it had not asked for are built once, and a redraw elsewhere builds nothing.
	RenderingServer *rs = RenderingServer::get_singleton();
	const RID item = rs->canvas_item_create();
	box->draw(item, Rect2(40, 90, 100, 50));
	const uint32_t builds = box->get_mesh_builds();
	box->draw(item, Rect2(41, 91, 100, 50));
	box->draw(item, Rect2(60, 20, 100, 50));
	CHECK(box->get_mesh_builds() == builds);
	rs->free_rid(item);
}

TEST_CASE("[HtmlUI][SmallBatch] the allocator of the data texture's rows skips what no run of its size can use (PNT-23)") {
	auto run = [](bool p_hints, int &r_scanned) {
		CanvasPainter painter;
		painter.test_set_fit_hints(p_hints);
		painter.test_reserve_rows(4096);
		LocalVector<Vector2i> held;
		for (int i = 0; i < 400; i++) { // small runs, then every other one let go: holes of 1 to 4 rows
			const int n = 1 + (i % 4);
			const int at = painter.test_alloc_rows(n);
			REQUIRE(at >= 0);
			held.push_back(Vector2i(at, n));
		}
		for (uint32_t i = 0; i < held.size(); i += 2) {
			painter.test_free_rows(held[i].x, held[i].y);
		}
		const int before = painter.get_stats().row_scans;
		LocalVector<bool> used;
		used.resize(4096);
		for (uint32_t i = 0; i < used.size(); i++) {
			used[i] = false;
		}
		for (uint32_t i = 1; i < held.size(); i += 2) {
			for (int r = 0; r < held[i].y; r++) {
				used[held[i].x + r] = true;
			}
		}
		for (int i = 0; i < 60; i++) { // runs of 6 to 9 rows do not fit a hole: each of them used to walk past every one
			const int n = 6 + (i % 4);
			const int at = painter.test_alloc_rows(n);
			REQUIRE(at >= 0);
			for (int r = 0; r < n; r++) {
				REQUIRE_MESSAGE(!used[at + r], "a placed run overlaps one that is held");
				used[at + r] = true;
			}
		}
		r_scanned = painter.get_stats().row_scans - before;
	};
	int with = 0, without = 0;
	run(true, with);
	run(false, without);
	MESSAGE(vformat("rows scanned for 60 runs of 6 to 9 rows in a texture with 200 holes: %d with the hints, %d without", with, without));
	CHECK(with * 4 < without);
}

TEST_CASE("[HtmlUI][SmallBatch] a list that fills its data texture grows it in place and records nothing again (PNT-14)") {
	auto grow = [](bool p_in_place, int &r_full, int &r_grown, uint64_t &r_digest) {
		HtmlView *view = memnew(HtmlView);
		view->get_painter().set_record_digest(true);
		view->get_painter().set_grow_in_place(p_in_place);
		view->set_content_minimum_size(false);
		view->set_size(Size2(400, 300));
		view->load_html_string("<body style='margin:0'><div id=list style='font:12px sans-serif'></div></body>");
		view->update_now();
		r_full = 0;
		r_grown = 0;
		for (int i = 0; i < 260; i++) {
			Ref<HtmlElement> row = view->create_element("div");
			row->set_style("background", i % 2 ? "#234" : "#345");
			row->set_style("border-bottom", "1px solid #567");
			row->set_style("color", "#eee");
			row->set_text_content("Row " + itos(i));
			view->get_element_by_id("list")->append_child(row);
			view->update_now();
			const CanvasPainter::Stats &st = view->get_painter().get_stats();
			if (i > 0) {
				r_full += st.full ? 1 : 0;
				r_grown += st.grown_in_place;
			}
		}
		r_digest = view->get_painter().get_recorded_digest();
		String error;
		CHECK_MESSAGE(view->get_painter().check_integrity(error), error);
		memdelete(view);
	};
	int full_in = 0, grown_in = 0, full_out = 0, grown_out = 0;
	uint64_t digest_in = 0, digest_out = 0;
	grow(true, full_in, grown_in, digest_in);
	grow(false, full_out, grown_out, digest_out);
	MESSAGE(vformat("full replays while the list grew: %d growing in place (%d growths), %d recording again", full_in, grown_in, full_out));
	CHECK_MESSAGE(grown_in > 0, "the list outgrew its first texture");
	CHECK(grown_out == 0);
	CHECK_MESSAGE(full_out > full_in, "recording everything again at each capacity is what the old way did");
	CHECK_MESSAGE(full_in == 0, "growing in place records nothing again");
	CHECK_MESSAGE(digest_in == digest_out, "the page is the same either way");
}

TEST_CASE("[HtmlUI][SmallBatch] a filter that changes one number sends that number, not all thirteen (PNT-19)") {
	HtmlView *view = make_view("<div style='position:relative;width:200px;height:100px;background:linear-gradient(90deg,#f00,#00f)'><div id=f style='position:absolute;left:20px;top:10px;width:100px;height:60px;backdrop-filter:blur(4px)'></div></div>");
	const int first = view->get_painter().get_stats().filter_params_set;
	CHECK_MESSAGE(first >= 13, "the first apply sends every group of numbers");
	view->get_element_by_id("f")->set_style("backdrop-filter", "blur(9px)");
	view->update_now();
	const int changed = view->get_painter().get_stats().filter_params_set;
	CHECK_MESSAGE(changed > 0, "the blur is sent");
	CHECK_MESSAGE(changed <= 3, "and nothing that did not change");
	memdelete(view);
}

TEST_CASE("[HtmlUI][SmallBatch] a shader() picture whose box changes size is resized, not made again (PNT-22)") {
	TestHtmlUIUserDir::ensure();
	const String shader = TestUtils::get_temp_path(itos(OS::get_singleton()->get_process_id()) + "_html_ui_small_batch.gdshader");
	{
		Ref<FileAccess> f = FileAccess::open(shader, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("shader_type canvas_item;\nvoid fragment() { COLOR = vec4(UV, 0.5, 1.0); }\n");
	}
	HtmlView *view = make_view("<div id=m style='width:100px;height:60px;background:#08f;mask-image:shader(url(" + shader + "))'></div>");
	const uint64_t made = html_ui_shader_picture_creates();
	for (int w = 101; w <= 112; w++) {
		view->get_element_by_id("m")->set_style("width", itos(w) + "px");
		view->update_now();
	}
	CHECK_MESSAGE(html_ui_shader_picture_creates() == made, "twelve widths: no picture made");
	int pictures = 0;
	for (const Ref<Texture2D> &t : view->get_display_list().textures) {
		if (HtmlShaderPicture *pic = Object::cast_to<HtmlShaderPicture>(t.ptr())) {
			pictures++;
			CHECK(pic->get_width() == 112);
			CHECK(pic->get_height() == 60);
		}
	}
	CHECK(pictures == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][SmallBatch] a blended layer that stands still is armed once, not every frame (PNT-7)") {
	const String html = "<div style='position:relative;width:200px;height:120px;background:#48c'>"
						"<div id=m style='position:absolute;left:10px;top:10px;width:90px;height:60px;background:#f80;mix-blend-mode:multiply'><span id=t>layer</span></div>"
						"<div id=o style='position:absolute;left:120px;top:10px;width:60px;height:30px;background:#0a0'>other</div></div>";
	for (int quiet = 1; quiet >= 0; quiet--) {
		HtmlView *view = memnew(HtmlView);
		view->get_painter().set_quiet_layers(quiet == 1);
		view->set_content_minimum_size(false);
		view->set_size(Size2(400, 300));
		view->load_html_string("<body style='margin:0'>" + html + "</body>");
		view->update_now();
		const int armed_first = view->get_painter().get_stats().viewport_renders_armed;
		view->get_element_by_id("o")->set_style("background", "#0b0");
		view->update_now();
		const int armed_outside = view->get_painter().get_stats().viewport_renders_armed;
		view->get_element_by_id("t")->set_text_content("changed");
		view->update_now();
		const int armed_inside = view->get_painter().get_stats().viewport_renders_armed;
		view->get_element_by_id("m")->set_style("width", "100px");
		view->update_now();
		const int armed_resized = view->get_painter().get_stats().viewport_renders_armed;
		if (quiet) {
			CHECK_MESSAGE(armed_first == 1, "a new layer renders once");
			CHECK_MESSAGE(armed_outside == 0, "a change beside it does not render it again");
			CHECK_MESSAGE(armed_inside >= 1, "a change inside it does");
			CHECK_MESSAGE(armed_resized >= 1, "so does a new size");
		} else {
			CHECK(armed_first == 0);
			CHECK(armed_outside == 0);
			CHECK(armed_inside == 0);
			CHECK(armed_resized == 0);
		}
		memdelete(view);
	}
}

} // namespace TestHtmlUISmallBatch
