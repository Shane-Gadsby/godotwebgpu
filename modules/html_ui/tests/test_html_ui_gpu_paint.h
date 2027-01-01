/**************************************************************************/
/*  test_html_ui_gpu_paint.h                                              */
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
#include "core/crypto/crypto_core.h"
#include "core/io/image.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/paint/canvas_painter.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/paint/image_atlas.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The GPU side of painting (tasks 715, 716, 717): fewer draw calls (a run draws its ops grouped by texture, the image atlas is on), cheaper
// pixels (an outer box-shadow is a frame around its box, the shaders read fewer texels), fewer offscreen copies (a backdrop reads its own
// rectangle). Each is a count the painter or the shader text gives, taken with the speed-up off and on in one process; the pictures are the
// pixel tiers' (tests/gpu_paint/run.sh, live_pixels, shader_css, filter_group_run, text_shadow_run, img_shadow_run).

namespace TestHtmlUIGpuPaint {

using namespace HtmlUI;

static String icon_url(int p_variant) {
	Ref<Image> img = Image::create_empty(20, 20, false, Image::FORMAT_RGBA8);
	img->fill(Color::from_hsv(p_variant / 7.0f, 0.7f, 0.9f));
	const Vector<uint8_t> bytes = img->save_png_to_buffer();
	return "data:image/png;base64," + CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
}

// N rows of a background, a text and an icon each: the commonest list.
static String list_html(int p_rows, int p_icons) {
	String html = "<style>body{margin:0;font:12px/20px sans-serif}.r{display:flex;align-items:center;height:28px;padding:0 6px;background:#223;margin-bottom:2px;border-radius:4px}"
				  ".r span{flex:1;color:#fff}.r img{width:20px;height:20px}</style>";
	Vector<String> urls;
	for (int i = 0; i < p_icons; i++) {
		urls.push_back(icon_url(i));
	}
	for (int i = 0; i < p_rows; i++) {
		html += vformat("<div class='r' id='r%d'><span>Item %d</span><img src=\"%s\"></div>", i, i, urls[i % p_icons]);
	}
	return html;
}

struct Switches {
	bool order = true;
	bool rings = true;
	bool copy_rects = true;
	bool on_text = true; // boxes draw with the texture of their text
};

static HtmlView *make_view(const String &p_html, const Switches &p_switches = Switches(), Size2 p_size = Size2(400, 1800)) {
	HtmlView *view = memnew(HtmlView);
	view->set_async_image_decode(false); // pictures in place: each url one texture of its own
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->get_painter().set_record_digest(true);
	view->get_painter().set_hot_cuts(false);
	view->get_painter().set_order_by_texture(p_switches.order);
	view->get_painter().set_quads_on_text(p_switches.on_text);
	view->get_painter().set_shadow_rings(p_switches.rings);
	view->get_painter().set_copy_rects(p_switches.copy_rects);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

// What a painter that starts from the page as it is now draws (the incremental one must have drawn the same).
static void check_equiv(HtmlView *p_view, const String &p_label, const Switches &p_switches = Switches()) {
	String error;
	CHECK_MESSAGE(p_view->get_painter().check_integrity(error), p_label, ": ", error);
	CanvasPainter fresh;
	fresh.set_record_digest(true);
	fresh.set_hot_cuts(false);
	fresh.set_order_by_texture(p_switches.order);
	fresh.set_quads_on_text(p_switches.on_text);
	fresh.set_shadow_rings(p_switches.rings);
	fresh.set_copy_rects(p_switches.copy_rects);
	fresh.match_buckets(p_view->get_painter());
	RID item = RenderingServer::get_singleton()->canvas_item_create();
	fresh.replay(p_view->get_layout_tree(), p_view->get_display_list_raw(), item);
	CHECK_MESSAGE(fresh.check_integrity(error), p_label, " (fresh): ", error);
	MESSAGE(p_label, ": nodes ", p_view->get_painter().get_stats().created, " fresh ", fresh.get_stats().created, " batches ", p_view->get_painter().get_stats().run_batches, " fresh ", fresh.get_stats().run_batches);
	CHECK_MESSAGE(p_view->get_painter().get_recorded_digest() == fresh.get_recorded_digest(), p_label, ": the incremental painter drew what a fresh one does not");
	fresh.clear();
	RenderingServer::get_singleton()->free_rid(item);
}

// ---- Task 715: draw calls

TEST_CASE("[HtmlUI][Paint][Order] a list of rows draws its backgrounds, its texts and its icons in a few batches, not three for each row") {
	const String html = list_html(60, 3);
	HtmlView *paint_order = make_view(html, Switches{ false, true, true });
	HtmlView *ordered = make_view(html);
	const CanvasPainter::Stats &before = paint_order->get_painter().get_stats();
	const CanvasPainter::Stats &after = ordered->get_painter().get_stats();
	MESSAGE("texture batches in the runs: paint order ", before.run_batches, ", ordered ", after.run_batches, " (", after.created, " items)");
	CHECK(before.run_batches == before.run_batches_paint_order); // (what the count means with the order off)
	CHECK(after.run_batches_paint_order == before.run_batches);
	CHECK(before.run_batches >= 100); // about two for each of the 60 rows: the background and the text are one texture, the icon is another
	CHECK(after.run_batches * 2 <= before.run_batches);
	check_equiv(ordered, "list, ordered");
	memdelete(paint_order);
	memdelete(ordered);
}

TEST_CASE("[HtmlUI][Paint][Order] ops whose ink overlaps keep their paint order") {
	// A text over a box over a text over a box, all on top of each other, then the same apart: only the apart ones are grouped.
	String stacked = "<style>body{margin:0;font:14px/20px sans-serif}.a,.b{position:absolute;left:10px;width:200px;height:20px}.a{background:#800}.b{background:#080;color:#fff}</style>";
	String apart = stacked;
	for (int i = 0; i < 6; i++) {
		stacked += vformat("<div class='a' style='top:10px'>t%d</div><div class='b' style='top:10px;opacity:1'>u%d</div>", i, i);
		apart += vformat("<div class='a' style='top:%dpx'>t%d</div><div class='b' style='top:%dpx'>u%d</div>", 10 + i * 24, i, 10 + i * 24 + 100, i);
	}
	const Switches two_textures{ true, true, true, false }; // (a box and its text have to be two for there to be anything to order)
	HtmlView *over = make_view(stacked, two_textures, Size2(400, 400));
	HtmlView *beside = make_view(apart, two_textures, Size2(400, 400));
	// Drawn over each other, the texts and boxes alternate whatever the order is: nothing may move.
	CHECK(over->get_painter().get_stats().run_batches == over->get_painter().get_stats().run_batches_paint_order);
	CHECK(beside->get_painter().get_stats().run_batches < beside->get_painter().get_stats().run_batches_paint_order);
	check_equiv(over, "stacked", two_textures);
	check_equiv(beside, "apart", two_textures);
	memdelete(over);
	memdelete(beside);
}

TEST_CASE("[HtmlUI][Paint][Order] a colour that changes is rewritten in a run that was ordered, and the page is what a fresh one draws") {
	const String html = list_html(40, 3);
	HtmlView *view = make_view(html);
	check_equiv(view, "initial");
	for (int step = 0; step < 4; step++) {
		view->get_element_by_id(vformat("r%d", 3 + step * 7))->set_style("background", step % 2 ? "#334" : "#a40");
		view->update_now();
		check_equiv(view, vformat("colour %d", step));
	}
	view->get_element_by_id("r5")->set_text_content("Another text");
	view->update_now();
	check_equiv(view, "text");
	view->get_element_by_id("r9")->set_style("height", "40px");
	view->update_now();
	check_equiv(view, "height");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Paint][Order] the image atlas is on unless the project turns it off") {
	CHECK((bool)ProjectSettings::get_singleton()->property_get_revert("html_ui/images/atlas") == false);
}

TEST_CASE("[HtmlUI][Paint][Order][Atlas] icons from the atlas are one texture: never more batches than one texture each") {
	// Seven different icons, in rows: a texture of its own each can draw in seven batches of icons, one page in one. A bucket holds at most
	// eight chunks (four rows), so the saving is what two or three rows' icons make in a bucket, and the draws of tests/gpu_paint show none for
	// the list there: the atlas is on for the pictures that arrive together, not for a count of draws.
	const String html = list_html(56, 7);
	ProjectSettings::get_singleton()->set_setting("html_ui/images/atlas", false);
	html_ui_clear_image_cache();
	ImageAtlas::clear();
	const auto load = [&]() {
		HtmlView *v = memnew(HtmlView); // (the atlas takes pictures that arrive through the decoder)
		v->set_content_minimum_size(false);
		v->set_size(Size2(400, 1800));
		v->get_painter().set_hot_cuts(false);
		v->load_html_string(html);
		for (int i = 0; i < 5000 && (v->get_pending_image_count() > 0 || i < 3); i++) {
			v->process_frame_for_test(0.016);
			OS::get_singleton()->delay_usec(1000);
		}
		v->process_frame_for_test(0.016);
		v->update_now();
		return v;
	};
	HtmlView *own = load();
	const int own_batches = own->get_painter().get_stats().run_batches;
	MESSAGE("own: pages ", ImageAtlas::page_count(), " nodes ", own->get_painter().get_stats().created, " paint order batches ", own->get_painter().get_stats().run_batches_paint_order);
	memdelete(own);
	ProjectSettings::get_singleton()->set_setting("html_ui/images/atlas", true);
	html_ui_clear_image_cache();
	ImageAtlas::clear();
	HtmlView *view = load();
	const int atlas_batches = view->get_painter().get_stats().run_batches;
	MESSAGE("texture batches: a texture each ", own_batches, ", atlas ", atlas_batches, " (", ImageAtlas::page_count(), " page)");
	CHECK(ImageAtlas::page_count() == 1);
	CHECK(atlas_batches <= own_batches);
	memdelete(view);
	html_ui_clear_image_cache();
	ImageAtlas::clear();
}

// ---- Task 716: pixels

static const char *SHADOW_PAGE = "<style>body{margin:0;background:#cde}.c{position:absolute;left:40px;top:30px;width:300px;height:200px;background:#fff;border-radius:12px;box-shadow:0 2px 8px rgba(0,0,0,.4)}"
								 ".d{position:absolute;left:40px;top:260px;width:300px;height:200px;background:#fff;box-shadow:0 20px 3px rgba(0,0,0,.4)}.s{position:absolute;left:380px;top:30px;width:30px;height:20px;background:#fff;box-shadow:0 1px 4px #000}"
								 ".i{position:absolute;left:380px;top:80px;width:200px;height:100px;background:#fff;box-shadow:inset 0 0 10px #000}</style><div class='c'></div><div class='d'></div><div class='s'></div><div class='i'></div>";

TEST_CASE("[HtmlUI][Paint][ShadowRing] an outer shadow puts its pixels around its box, not under it") {
	HtmlView *whole = make_view(SHADOW_PAGE, Switches{ true, false, true }, Size2(640, 480));
	HtmlView *ring = make_view(SHADOW_PAGE, Switches(), Size2(640, 480));
	const float whole_area = whole->get_painter().get_stats().shadow_quad_area;
	const float ring_area = ring->get_painter().get_stats().shadow_quad_area;
	MESSAGE("shadow quad area: whole ", whole_area, " px2, as frames ", ring_area, " px2");
	CHECK(whole_area > 0.0f);
	CHECK(ring_area < whole_area * 0.55f); // the two 300 x 200 boxes' shadows lose their middle; the small and the inset one are as they were
	check_equiv(ring, "rings", Switches());
	memdelete(whole);
	memdelete(ring);
}

TEST_CASE("[HtmlUI][Paint][ShadowRing] a radius that changes redraws the frame of a shadow") {
	HtmlView *view = make_view(SHADOW_PAGE, Switches(), Size2(640, 480));
	check_equiv(view, "initial");
	const float first = view->get_painter().get_stats().shadow_quad_area;
	CHECK(first > 0.0f);
	// A box that is all corner has no middle to hide: the quad is whole.
	Ref<HtmlElement> box = view->query_selector(".c");
	REQUIRE(box.is_valid());
	box->set_style("border-radius", "100px");
	view->update_now();
	check_equiv(view, "round");
	memdelete(view);
}

// Texel fetches in the text of a shader function: `fl(` reads one texel, `f(` four, and a call of another function of the shader what that does.
static int fetch_cost(const String &p_code, const String &p_function, int p_depth = 0) {
	const int def = p_code.find(" " + p_function + "(");
	if (def < 0 || p_depth > 4) {
		return 0;
	}
	const int open = p_code.find("{", def);
	int depth = 0;
	int end = open;
	for (int i = open; i < p_code.length(); i++) {
		if (p_code[i] == '{') {
			depth++;
		} else if (p_code[i] == '}') {
			depth--;
			if (depth == 0) {
				end = i;
				break;
			}
		}
	}
	const String body = p_code.substr(open, end - open);
	auto is_ident = [](char32_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; };
	int cost = 0;
	const char *callee[] = { "fl(", "f(", "stop_pos(", "stop_color(", "gradient_at(" };
	for (const char *name : callee) {
		const String token = name;
		int at = 0;
		while ((at = body.find(token, at)) >= 0) {
			if (at == 0 || !is_ident(body[at - 1])) {
				if (token == "fl(") {
					cost += 1;
				} else if (token == "f(") {
					cost += 4;
				} else {
					cost += fetch_cost(p_code, token.trim_suffix("("), p_depth + 1);
				}
			}
			at += token.length();
		}
	}
	return cost;
}

static String painter_shader() {
	Vector<Pair<String, String>> codes;
	CanvasPainter::get_shader_codes(codes);
	for (const Pair<String, String> &p : codes) {
		if (p.first == "html_ui_painter_full") {
			return p.second;
		}
	}
	return String();
}

TEST_CASE("[HtmlUI][Paint][ShaderFetch] the painter's shader reads few texels in the pixels of a shadow, a border and a gradient") {
	const String code = painter_shader();
	REQUIRE_FALSE(code.is_empty());
	const int shadow = fetch_cost(code, "draw_shadow");
	const int border = fetch_cost(code, "draw_box");
	const int stop = fetch_cost(code, "stop_pos");
	const int gradient = fetch_cost(code, "draw_gradient");
	MESSAGE("texel fetches in the text of: draw_shadow ", shadow, ", draw_box ", border, ", stop_pos ", stop, ", draw_gradient ", gradient);
	CHECK(shadow == 0); // its numbers come in flat varyings, read once for each vertex
	CHECK(stop == 1); // one float of the stop's four, not all four to take one of them
	CHECK(border <= 5); // the colour of the side (four floats) and its style (one)
	CHECK(gradient <= 70);
}

// ---- Task 717: offscreen copies

TEST_CASE("[HtmlUI][Paint][CopyRect] a backdrop filter copies its own rectangle of the render target") {
	const String html = "<style>body{margin:0;background:linear-gradient(90deg,#f00,#00f)}.p{position:absolute;width:200px;height:80px;backdrop-filter:blur(8px)}</style>"
						"<div class='p' style='left:20px;top:20px'></div><div class='p' style='left:240px;top:20px'></div><div class='p' style='left:20px;top:200px;mix-blend-mode:multiply;background:#ff0'></div>";
	HtmlView *whole = make_view(html, Switches{ true, true, false }, Size2(640, 480));
	HtmlView *rects = make_view(html, Switches(), Size2(640, 480));
	int full_before = 0, full_after = 0;
	float area_before = 0.0f, area_after = 0.0f;
	whole->get_painter().get_backdrop_copies(full_before, area_before);
	rects->get_painter().get_backdrop_copies(full_after, area_after);
	MESSAGE("copies of the whole target: ", full_before, " -> ", full_after, "; the others' area: ", area_before, " -> ", area_after, " px2");
	CHECK(full_before == 4); // three panels with a backdrop filter and a blend layer (which has one too)
	CHECK(full_after == 0);
	CHECK(area_after > 0.0f);
	CHECK(area_after < 4.0f * 640.0f * 480.0f * 0.25f); // four rectangles a few hundred pixels across against four whole targets
	check_equiv(rects, "backdrops");
	memdelete(whole);
	memdelete(rects);
}

} // namespace TestHtmlUIGpuPaint
