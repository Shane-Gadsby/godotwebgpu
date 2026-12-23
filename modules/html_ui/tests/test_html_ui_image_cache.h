/**************************************************************************/
/*  test_html_ui_image_cache.h                                            */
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

#include "core/crypto/crypto_core.h"
#include "core/io/dir_access.h"
#include "core/io/image.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/paint/image_decode.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 617: the image cache kept every picture for the life of the process and never read a file again. A file that changed on disk
// (a save thumbnail, an avatar) is loaded again, a picture that was missing is tried again, and the pictures no view draws are dropped
// once the cache is over its byte budget, least recently used first.

namespace TestHtmlUIImageCache {

using namespace HtmlUI;

struct Fixture {
	Fixture() {
		html_ui_clear_image_cache();
		TestHtmlUIUserDir::ensure();
	}
	~Fixture() {
		html_ui_clear_image_cache(); // (also puts the budget and the look at files back)
	}
};

static void write_png(const String &p_path, int p_w, int p_h, const Color &p_color) {
	Ref<Image> img = Image::create_empty(p_w, p_h, false, Image::FORMAT_RGBA8);
	img->fill(p_color);
	REQUIRE(img->save_png(p_path) == OK);
}

static String data_url(int p_w, int p_h, const Color &p_color) {
	Ref<Image> img = Image::create_empty(p_w, p_h, false, Image::FORMAT_RGBA8);
	img->fill(p_color);
	const Vector<uint8_t> bytes = img->save_png_to_buffer();
	return "data:image/png;base64," + CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
}

static Ref<Texture2D> load_now(const String &p_url) {
	ImageState state = IMAGE_FAILED;
	return html_ui_load_image(p_url, String(), nullptr, &state); // (no decode scope: synchronous)
}

static Color pixel_of(const Ref<Texture2D> &p_texture) {
	REQUIRE(p_texture.is_valid());
	Ref<Image> img = p_texture->get_image();
	REQUIRE(img.is_valid());
	return img->get_pixel(0, 0);
}

static Size2 box_size(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const LayoutTree &tree = p_view->get_layout_tree();
	HashMap<NodeId, BoxId>::ConstIterator it = tree.node_to_box.find(e->get_node());
	REQUIRE(it);
	return tree.boxes[it->value].border_rect.size;
}

static void frames(HtmlView *p_view, int p_count) {
	for (int i = 0; i < p_count; i++) {
		p_view->process_frame_for_test(0.016);
		OS::get_singleton()->delay_usec(2000);
	}
}

TEST_CASE("[HtmlUI][ImageCache] a picture file that was rewritten is loaded again") {
	Fixture fixture;
	html_ui_set_image_recheck_msec(0);
	const String path = "user://image_cache_617_a.png";
	write_png(path, 20, 10, Color(1, 0, 0));
	Ref<Texture2D> first = load_now(path);
	REQUIRE(first.is_valid());
	CHECK(first->get_size() == Size2(20, 10));
	write_png(path, 30, 12, Color(0, 0, 1)); // (another length: a rewrite in the same second is told apart)
	Ref<Texture2D> second = load_now(path);
	REQUIRE(second.is_valid());
	CHECK(second->get_size() == Size2(30, 12));
	CHECK(pixel_of(second).b > 0.9f);
}

TEST_CASE("[HtmlUI][ImageCache] control: with the look at files off the first picture stays") {
	Fixture fixture;
	html_ui_set_image_recheck_msec(-1);
	const String path = "user://image_cache_617_b.png";
	write_png(path, 20, 10, Color(1, 0, 0));
	REQUIRE(load_now(path).is_valid());
	write_png(path, 30, 12, Color(0, 0, 1));
	Ref<Texture2D> again = load_now(path);
	REQUIRE(again.is_valid());
	CHECK(again->get_size() == Size2(20, 10));
}

TEST_CASE("[HtmlUI][ImageCache] a picture that was missing is tried again when the file turns up") {
	Fixture fixture;
	html_ui_set_image_recheck_msec(0);
	const String path = "user://image_cache_617_c.png";
	DirAccess::remove_absolute(OS::get_singleton()->get_user_data_dir().path_join("image_cache_617_c.png"));
	CHECK(load_now(path).is_null());
	write_png(path, 16, 16, Color(0, 1, 0));
	Ref<Texture2D> found = load_now(path);
	REQUIRE(found.is_valid());
	CHECK(found->get_size() == Size2(16, 16));
}

TEST_CASE("[HtmlUI][ImageCache] a view shows a file that changed while it was open, and reload_image() forces it") {
	Fixture fixture;
	html_ui_set_image_recheck_msec(0);
	const String path = "user://image_cache_617_d.png";
	write_png(path, 20, 10, Color(1, 0, 0));
	HtmlView *view = memnew(HtmlView);
	view->set_async_image_decode(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0}img{display:block}</style><img id='a' src='" + path + "'>", String());
	frames(view, 2);
	CHECK(box_size(view, "a") == Size2(20, 10));
	write_png(path, 30, 12, Color(0, 0, 1));
	frames(view, 6); // the sweep sees it, and the page lays out again
	CHECK(box_size(view, "a") == Size2(30, 12));
	// Same size, other colour: the cache cannot tell, the script says so.
	write_png(path, 30, 12, Color(0, 1, 0));
	view->reload_image(path);
	frames(view, 4);
	Ref<Texture2D> now = load_now(path);
	REQUIRE(now.is_valid());
	CHECK(pixel_of(now).g > 0.9f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageCache] pictures nothing draws are dropped over the budget, oldest first") {
	Fixture fixture;
	const String a = data_url(40, 30, Color(1, 0, 0)), b = data_url(40, 30, Color(0, 1, 0)), c = data_url(40, 30, Color(0, 0, 1));
	html_ui_set_image_cache_budget(10000); // a 40 x 30 picture is 4800 bytes
	load_now(a);
	load_now(b);
	load_now(c);
	CHECK_FALSE(html_ui_image_is_cached(ImageDecode::key_for(a, String())));
	CHECK(html_ui_image_is_cached(ImageDecode::key_for(b, String())));
	CHECK(html_ui_image_is_cached(ImageDecode::key_for(c, String())));
	int pictures = 0;
	uint64_t bytes = 0;
	html_ui_image_cache_stats(pictures, bytes);
	CHECK(pictures == 2);
	CHECK(bytes == 9600);
}

TEST_CASE("[HtmlUI][ImageCache] a picture something holds stays, and asking for it again is not a second load") {
	Fixture fixture;
	const String a = data_url(40, 30, Color(1, 0, 0)), b = data_url(40, 30, Color(0, 1, 0)), c = data_url(40, 30, Color(0, 0, 1));
	html_ui_set_image_cache_budget(10000);
	Ref<Texture2D> held = load_now(a); // the oldest, but in use
	load_now(b);
	load_now(c);
	CHECK(html_ui_image_is_cached(ImageDecode::key_for(a, String())));
	CHECK_FALSE(html_ui_image_is_cached(ImageDecode::key_for(b, String())));
	Ref<Texture2D> again = load_now(a);
	CHECK(again == held);
}

TEST_CASE("[HtmlUI][ImageCache] a picture a view draws is kept whatever the budget, and goes once the view is gone") {
	Fixture fixture;
	const String drawn = data_url(40, 30, Color(1, 0, 0)), other = data_url(8, 8, Color(0, 1, 0));
	HtmlView *view = memnew(HtmlView);
	view->set_async_image_decode(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0}img{display:block}</style><img id='a' src='" + drawn + "'>", String());
	frames(view, 2);
	REQUIRE(box_size(view, "a") == Size2(40, 30));
	html_ui_set_image_cache_budget(0);
	load_now(other); // a new picture asks the cache to make room
	CHECK(html_ui_image_is_cached(ImageDecode::key_for(drawn, String())));
	memdelete(view);
	load_now(data_url(9, 9, Color(0, 0, 1)));
	CHECK_FALSE(html_ui_image_is_cached(ImageDecode::key_for(drawn, String())));
}

TEST_CASE("[HtmlUI][ImageCache] an asynchronous view loads a changed file afresh") {
	Fixture fixture;
	html_ui_set_image_recheck_msec(0);
	const String path = "user://image_cache_617_e.png";
	write_png(path, 20, 10, Color(1, 0, 0));
	HtmlView *view = memnew(HtmlView);
	view->set_async_image_decode(true);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0}img{display:block}</style><img id='a' src='" + path + "'>", String());
	frames(view, 1); // (the first layout)
	for (int i = 0; i < 3000 && box_size(view, "a") != Size2(20, 10); i++) {
		frames(view, 1);
	}
	CHECK(box_size(view, "a") == Size2(20, 10));
	write_png(path, 30, 12, Color(0, 0, 1));
	for (int i = 0; i < 3000 && box_size(view, "a") != Size2(30, 12); i++) {
		frames(view, 1);
	}
	CHECK(box_size(view, "a") == Size2(30, 12));
	memdelete(view);
}

} // namespace TestHtmlUIImageCache
