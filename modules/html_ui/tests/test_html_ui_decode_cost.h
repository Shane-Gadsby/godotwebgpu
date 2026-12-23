/**************************************************************************/
/*  test_html_ui_decode_cost.h                                            */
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
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "scene/resources/image_texture.h"
#include "tests/test_macros.h"

#include "modules/html_ui/paint/svg_raster.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_media.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/lottie_player.h"

// Task 719: what an inline <svg> that did not change and a Lottie that did not change cost, by counters.
//  - Inline SVG: svg_cache_stats().serialisations and source_hashes while the page repaints around icons that did not change, and that the
//    text kept for an icon is the text it would be written as now, whatever changed (colour, rule, markup, hover).
//  - Lottie: how many times the tick asked "is it on screen" per frame while the frame did not change, and how many times the file was read
//    for 20 copies of it, and that a file that changed is read again.

namespace TestHtmlUIDecodeCost {

using namespace HtmlUI;

static Ref<InputEventMouseMotion> motion(const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	return mm;
}

// What Godot does for a mouse move: asks has_point() to find the Control under the pointer, then delivers the event to it.
static void godot_mouse_move(HtmlView *p_view, const Vector2 &p_pos) {
	p_view->has_point_for_test(p_pos);
	p_view->gui_input(motion(p_pos));
}

// ---- Inline SVG ----

static String icons_page(int p_icons) {
	String html = "<style>body{margin:0;color:#00f} #bar{width:400px} svg{width:16px;height:16px} #x:hover{background:#ccc} #bar:hover{background:#eee}</style><div id=bar>";
	for (int i = 0; i < p_icons; i++) {
		html += "<svg id=i" + itos(i) + " viewBox='0 0 16 16'><path d='M2 2h12v12H2z' fill='currentColor'/></svg>";
	}
	html += "<span id=x>unrelated</span></div><div id=other>other</div>";
	return html;
}

static HtmlView *make_icons_view(int p_icons) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(420, 300));
	view->set_raster_scale(1.0f);
	view->load_html_string(icons_page(p_icons));
	view->update_now();
	return view;
}

static int count_texture_colour(HtmlView *p_view, const Color &p_colour) {
	int n = 0;
	for (const Ref<Texture2D> &t : p_view->get_display_list().textures) {
		if (t.is_valid() && t->get_width() == 16 && t->get_image().is_valid() && t->get_image()->get_pixel(8, 8).is_equal_approx(p_colour)) {
			n++;
		}
	}
	return n;
}

TEST_CASE("[HtmlUI][Svg][SvgCost] icons that did not change are neither written out nor hashed again when the page repaints around them") {
	svg_cache_clear();
	HtmlView *view = make_icons_view(20);
	CHECK(count_texture_colour(view, Color(0, 0, 1, 1)) == 20);
	const SvgCacheStats before = svg_cache_stats();
	// What changes is around the icons, not in them: the page is wider (the display list is recorded again from the top), and the pointer
	// goes over a neighbour of the icons, over their parent and off the page (hover styles, no change to the DOM's content).
	const Rect2 x_rect = view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[view->get_element_by_id("x")->get_node()]].border_rect;
	for (int i = 0; i < 5; i++) {
		view->set_size(Size2(430 + i, 300));
		godot_mouse_move(view, i % 3 == 0 ? x_rect.get_center() : (i % 3 == 1 ? Vector2(300, 30) : Vector2(300, 250)));
		view->update_now();
	}
	const SvgCacheStats after = svg_cache_stats();
	CHECK_MESSAGE((after.serialisations - before.serialisations) == 0, (after.serialisations - before.serialisations), " serialisations of icons that did not change");
	CHECK_MESSAGE((after.source_hashes - before.source_hashes) == 0, (after.source_hashes - before.source_hashes), " hashes of their sources");
	CHECK(after.rasterisations == before.rasterisations);
	CHECK(count_texture_colour(view, Color(0, 0, 1, 1)) == 20);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Svg][SvgCost] an icon follows what it draws with: colour from an ancestor, a rule, its markup") {
	svg_cache_clear();
	HtmlView *view = make_icons_view(4);
	REQUIRE(count_texture_colour(view, Color(0, 0, 1, 1)) == 4);
	// currentColor from an ancestor
	view->get_element_by_id("bar")->set_style("color", "red");
	view->update_now();
	CHECK(count_texture_colour(view, Color(1, 0, 0, 1)) == 4);
	// a CSS rule reaching into one icon
	view->add_stylesheet_string("#i1 path{fill:#ff00ff}");
	view->update_now();
	CHECK(count_texture_colour(view, Color(1, 0, 1, 1)) == 1);
	CHECK(count_texture_colour(view, Color(1, 0, 0, 1)) == 3);
	// the icon's markup changes
	view->get_element_by_id("i0")->set_inner_html("<path d='M0 0h16v16H0z' fill='#ffff00'/>");
	view->update_now();
	CHECK(count_texture_colour(view, Color(1, 1, 0, 1)) == 1);
	// and back
	view->get_element_by_id("bar")->set_style("color", "#0000ff");
	view->update_now();
	CHECK(count_texture_colour(view, Color(0, 0, 1, 1)) == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Svg][SvgCost] the text kept for an icon is the text it would be written as now, after every kind of change") {
	svg_cache_clear();
	HtmlView *view = make_icons_view(6);
	view->add_stylesheet_string(".big path{stroke:#f00;stroke-width:3} .hv:hover path{fill:#0f0} svg.dim{opacity:.5}");
	view->update_now();
	int checked_total = 0;
	auto check = [&](const String &p_what) {
		view->update_now();
		const PaintCache &pc = view->get_paint_cache();
		int checked = 0;
		for (int i = 0; i < 6; i++) {
			const NodeId n = view->get_element_by_id("i" + itos(i))->get_node();
			const PaintCache::SvgText *kept = pc.svg_texts.getptr(n);
			if (!kept || kept->content_version != view->get_dom().get_content_version()) {
				continue; // (not kept, or kept for a DOM that has changed since: the builder would not use it)
			}
			checked++;
			const String fresh = svg_serialize_inline(view->get_dom(), n, view->get_style_result());
			CHECK_MESSAGE(kept->text == fresh, p_what, ": icon ", i, " kept ", kept->text, " but is now ", fresh);
		}
		checked_total += checked;
	};
	check("first");
	view->get_element_by_id("i1")->set_attribute("class", "big");
	check("a class on the svg that a rule reaches into");
	view->get_element_by_id("i2")->set_style("color", "#f0f");
	check("the colour of one icon");
	view->get_element_by_id("bar")->set_style("color", "#0a0");
	check("the colour of the parent");
	view->add_stylesheet_string("#i3 path{fill:#123456}");
	check("a rule added");
	view->get_element_by_id("i4")->set_inner_html("<g><path d='M0 0h8v8H0z' fill='#abcdef'/></g>");
	check("the markup of one icon");
	view->get_element_by_id("i5")->set_attribute("viewBox", "0 0 32 32");
	check("an attribute of the svg");
	view->get_element_by_id("i0")->set_attribute("class", "dim");
	check("opacity on one icon");
	view->get_element_by_id("i5")->set_attribute("class", "hv");
	check("a hover rule");
	// the pointer over the icon that has the hover rule
	const Rect2 r = view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[view->get_element_by_id("i5")->get_node()]].border_rect;
	godot_mouse_move(view, r.get_center());
	check("hover");
	CHECK(view->get_paint_cache().svg_texts.getptr(view->get_element_by_id("i5")->get_node()) != nullptr);
	godot_mouse_move(view, Vector2(300, 250));
	check("hover gone");
	view->get_element_by_id("bar")->set_attribute("style", "color:#00f;width:200px");
	check("the parent's width");
	CHECK(checked_total >= 12); // the comparison had texts to compare
	memdelete(view);
}

// ---- Lottie ----

#define SKIP_WITHOUT_LOTTIE_COST() \
	if (!LottiePlayer::is_supported()) { \
		MESSAGE("this build has no Lottie support"); \
		return; \
	}

static String lottie_page(int p_copies, bool p_autoplay) {
	const String src = "res://modules/html_ui/tests/lottie/samples/circle.json";
	String html = "<body style='margin:0'>";
	for (int i = 0; i < p_copies; i++) {
		html += "<lottie id=l" + itos(i) + " src='" + src + "'" + (p_autoplay ? " autoplay" : "") + " style='width:20px;height:20px'></lottie>";
	}
	return html + "</body>";
}

TEST_CASE("[HtmlUI][Lottie][LottieCost] a Lottie whose frame did not change is not even asked whether it is on screen") {
	SKIP_WITHOUT_LOTTIE_COST();
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->set_raster_scale(1.0f);
	view->set_manual_clock(true);
	view->load_html_string(lottie_page(20, false)); // paused
	view->update_now();
	for (int i = 0; i < 3; i++) {
		view->process_frame_for_test(0.016); // (the first frames draw the first picture)
	}
	const uint64_t before = view->get_lottie_visibility_tests_for_test();
	for (int i = 0; i < 60; i++) {
		view->process_frame_for_test(0.016);
	}
	const uint64_t asked = view->get_lottie_visibility_tests_for_test() - before;
	CHECK_MESSAGE(asked == 0, asked, " on-screen tests over 60 frames of 20 paused Lotties");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie][LottieCost] a playing Lottie is asked only for the frames that changed, and still draws them all") {
	SKIP_WITHOUT_LOTTIE_COST();
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->set_raster_scale(1.0f);
	view->set_manual_clock(true);
	view->load_html_string(lottie_page(1, true)); // circle.json is 30 pictures a second
	view->update_now();
	view->process_frame_for_test(0.0);
	const uint64_t before = view->get_lottie_visibility_tests_for_test();
	const double frame_before = view->get_element_by_id("l0")->get_current_frame();
	for (int i = 0; i < 60; i++) {
		view->process_frame_for_test(1.0 / 60.0);
	}
	const uint64_t asked = view->get_lottie_visibility_tests_for_test() - before;
	CHECK(view->get_element_by_id("l0")->get_current_frame() > frame_before + 20.0);
	CHECK_MESSAGE(asked <= 31, asked, " on-screen tests over 60 display frames of a 30 fps file");
	CHECK(asked >= 25); // it is still asked when the picture changes
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie][LottieCost] twenty copies of one file read it once") {
	SKIP_WITHOUT_LOTTIE_COST();
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->set_raster_scale(1.0f);
	const uint64_t before = MediaHost::get_lottie_file_reads();
	view->load_html_string(lottie_page(20, false));
	view->update_now();
	const uint64_t reads = MediaHost::get_lottie_file_reads() - before;
	CHECK_MESSAGE(reads <= 1, reads, " file reads for 20 elements of one file");
	for (int i = 0; i < 20; i++) {
		CHECK(view->get_element_by_id("l" + itos(i))->get_frame_count() == 60.0); // every copy loaded
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lottie][LottieCost] a file that changed is read again, one that did not is not") {
	SKIP_WITHOUT_LOTTIE_COST();
	TestHtmlUIUserDir::ensure();
	const String path = "user://lottie_cost_changing.json";
	const Vector<uint8_t> circle = FileAccess::get_file_as_bytes("res://modules/html_ui/tests/lottie/samples/circle.json");
	const Vector<uint8_t> other = FileAccess::get_file_as_bytes("res://modules/html_ui/tests/lottie/samples/tiles.json");
	REQUIRE(!circle.is_empty());
	REQUIRE(!other.is_empty());
	REQUIRE(circle.size() != other.size());
	auto write = [&](const Vector<uint8_t> &p_bytes) {
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_buffer(p_bytes);
	};
	auto frames_of = [&](const String &p_path) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(200, 100));
		view->load_html_string("<body style='margin:0'><lottie id=a src='" + p_path + "'></lottie><lottie id=b src='" + p_path + "'></lottie></body>");
		view->update_now();
		const double a = view->get_element_by_id("a")->get_frame_count();
		const double b = view->get_element_by_id("b")->get_frame_count();
		memdelete(view);
		CHECK(a == b);
		return a;
	};
	auto frames = [&]() { return frames_of(path); };
	write(circle);
	const uint64_t before = MediaHost::get_lottie_file_reads();
	const double first = frames();
	CHECK(first == 60.0);
	CHECK(MediaHost::get_lottie_file_reads() - before == 1); // two elements, one read
	CHECK(frames() == first);
	CHECK(MediaHost::get_lottie_file_reads() - before == 1); // another view, the same file: none
	const double direct = frames_of("res://modules/html_ui/tests/lottie/samples/tiles.json");
	CHECK(direct != first);
	write(other);
	const uint64_t before_change = MediaHost::get_lottie_file_reads();
	CHECK(frames() == direct); // the file is another file now
	CHECK(MediaHost::get_lottie_file_reads() - before_change == 1); // read again, once for the two elements
	DirAccess::remove_absolute(path);
}

TEST_CASE("[HtmlUI][Lottie][LottieCost] forty copies of one file look at the disk once, and a file that changed between two syncs is read again (task 739)") {
	SKIP_WITHOUT_LOTTIE_COST();
	TestHtmlUIUserDir::ensure();
	const String path = "user://lottie_cost_checks.json";
	const Vector<uint8_t> circle = FileAccess::get_file_as_bytes("res://modules/html_ui/tests/lottie/samples/circle.json");
	const Vector<uint8_t> other = FileAccess::get_file_as_bytes("res://modules/html_ui/tests/lottie/samples/tiles.json");
	REQUIRE(circle.size() != other.size());
	auto write = [&](const Vector<uint8_t> &p_bytes) {
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_buffer(p_bytes);
	};
	write(circle);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->set_raster_scale(1.0f);
	String html = "<body style='margin:0'>";
	for (int i = 0; i < 40; i++) {
		html += "<lottie id=l" + itos(i) + " src='" + path + "' style='width:20px;height:20px'></lottie>";
	}
	const uint64_t checks_before = MediaHost::get_lottie_file_checks();
	const uint64_t reads_before = MediaHost::get_lottie_file_reads();
	view->load_html_string(html + "</body>");
	view->update_now();
	const uint64_t checks = MediaHost::get_lottie_file_checks() - checks_before;
	CHECK_MESSAGE(checks == 1, checks, " disk look-ups for 40 elements of one file (old 40)");
	CHECK(MediaHost::get_lottie_file_reads() - reads_before == 1);
	for (int i = 0; i < 40; i++) {
		CHECK(view->get_element_by_id("l" + itos(i))->get_frame_count() == 60.0);
	}
	// The file is rewritten, and the elements are asked again in a later pass: it is looked at again, and read.
	write(other);
	for (int i = 0; i < 40; i++) {
		view->get_element_by_id("l" + itos(i))->set_attribute("src", "");
	}
	view->update_now();
	for (int i = 0; i < 40; i++) {
		view->get_element_by_id("l" + itos(i))->set_attribute("src", path);
	}
	view->update_now();
	CHECK(MediaHost::get_lottie_file_reads() - reads_before == 2);
	CHECK(view->get_element_by_id("l39")->get_frame_count() != 60.0);
	memdelete(view);
	DirAccess::remove_absolute(path);
}

// The timing job of task 719 (bq, machine media). Set HTMLUI_BENCH=1 to run it for real: it prints `BENCH719 {...}`, microseconds, the median of the
// rounds. svg_list: the display list stage of a full record (the page is a pixel wider each round) of a page of 60 inline icons. lottie_frame: one
// frame of 40 paused Lotties of one file. lottie_load: loading a page of those 40. Without HTMLUI_BENCH a few rounds run as a test.
static double median_of(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

TEST_CASE("[HtmlUI][Svg][DecodeBench] benchmark: icons and Lotties that did not change (task 719)") {
	const bool real = OS::get_singleton()->has_environment("HTMLUI_BENCH");
	const int rounds = real ? 300 : 4;
	const auto elapsed = [](uint64_t p_from) { return double(OS::get_singleton()->get_ticks_usec() - p_from); };
	double svg_list = 0;
	int64_t svg_serialised = 0;
	{
		svg_cache_clear();
		HtmlView *view = make_icons_view(60);
		const SvgCacheStats before = svg_cache_stats();
		Vector<double> times;
		for (int i = 0; i < rounds / 3 + 4; i++) {
			view->set_size(Size2(430 + i, 300));
			view->update_now();
			if (i >= 3) {
				times.push_back((double)(int64_t)view->get_update_timings()["display_list"]);
			}
		}
		svg_list = median_of(times);
		svg_serialised = svg_cache_stats().serialisations - before.serialisations;
		memdelete(view);
	}
	double lottie_frame = 0, lottie_load = 0;
	uint64_t lottie_visibility = 0;
	if (LottiePlayer::is_supported()) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(800, 600));
		view->set_raster_scale(1.0f);
		view->set_manual_clock(true);
		view->load_html_string(lottie_page(40, false));
		view->update_now();
		for (int i = 0; i < 3; i++) {
			view->process_frame_for_test(0.016);
		}
		const uint64_t before = view->get_lottie_visibility_tests_for_test();
		Vector<double> times;
		for (int i = 0; i < rounds; i++) {
			const uint64_t t = OS::get_singleton()->get_ticks_usec();
			view->process_frame_for_test(0.016);
			times.push_back(elapsed(t));
		}
		lottie_frame = median_of(times);
		lottie_visibility = view->get_lottie_visibility_tests_for_test() - before;
		memdelete(view);
		Vector<double> loads;
		for (int i = 0; i < rounds / 10 + 3; i++) {
			HtmlView *loaded = memnew(HtmlView);
			loaded->set_size(Size2(800, 600));
			loaded->set_raster_scale(1.0f);
			const uint64_t t = OS::get_singleton()->get_ticks_usec();
			loaded->load_html_string(lottie_page(40, false));
			loaded->update_now();
			loads.push_back(elapsed(t));
			memdelete(loaded);
		}
		lottie_load = median_of(loads);
	}
	if (real) {
		print_line(vformat("BENCH719 {\"svg_list\":{\"p50\":%d},\"lottie_frame\":{\"p50\":%d},\"lottie_load\":{\"p50\":%d},\"svg_serialised\":%d,\"lottie_visibility\":%d}",
				(int64_t)svg_list, (int64_t)lottie_frame, (int64_t)lottie_load, svg_serialised, (int64_t)lottie_visibility));
	}
	CHECK(svg_list >= 0);
}

} // namespace TestHtmlUIDecodeCost
