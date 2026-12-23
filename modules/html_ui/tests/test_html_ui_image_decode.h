/**************************************************************************/
/*  test_html_ui_image_decode.h                                           */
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
#include "core/io/file_access_memory.h"
#include "core/io/image.h"
#include "core/io/marshalls.h"
#include "core/os/os.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/compressed_texture.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/paint/image_atlas.h"
#include "modules/html_ui/paint/image_decode.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 393: pictures decode off the main thread. A frame's update does not wait for them: an <img> that has not arrived is neither
// broken nor sized, and what uses a picture is laid out and painted again when it arrives. update_now() is the synchronous update.

namespace TestHtmlUIImageDecode {

using namespace HtmlUI;

// Holds finished decodes back while a test looks at the pending state, and leaves nothing behind.
struct Fixture {
	Fixture() {
		html_ui_clear_image_cache();
		ImageDecode::set_hold(true);
	}
	~Fixture() {
		ImageDecode::set_hold(false);
		html_ui_clear_image_cache();
	}
};

static Vector<uint8_t> png_bytes(int p_w, int p_h, const Color &p_color) {
	Ref<Image> img = Image::create_empty(p_w, p_h, false, Image::FORMAT_RGBA8);
	img->fill(p_color);
	return img->save_png_to_buffer();
}

static String data_url(const Vector<uint8_t> &p_bytes) {
	return "data:image/png;base64," + CryptoCore::b64_encode_str(p_bytes.ptr(), p_bytes.size());
}

static String png_url(int p_w, int p_h, const Color &p_color = Color(0.2f, 0.6f, 0.9f)) {
	return data_url(png_bytes(p_w, p_h, p_color));
}

static HtmlView *make_view(const String &p_html, bool p_async = true) {
	HtmlView *view = memnew(HtmlView);
	view->set_async_image_decode(p_async);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0;font:16px/20px sans-serif}img{display:block}</style>" + p_html, String());
	view->process_frame_for_test(0.016); // a frame, not update_now()
	return view;
}

static Rect2 border_rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const LayoutTree &tree = p_view->get_layout_tree();
	NodeBoxMap::ConstIterator it = tree.node_to_box.find(e->get_node());
	REQUIRE(it);
	return tree.boxes[it->value].border_rect;
}

// Frames until every picture the view waits for has arrived (the decode runs on other threads: a bounded wait, not a fixed count).
static bool pump(HtmlView *p_view, int p_max_ms = 5000) {
	ImageDecode::set_hold(false);
	for (int i = 0; i < p_max_ms; i++) {
		p_view->process_frame_for_test(0.016);
		if (p_view->get_pending_image_count() == 0) {
			p_view->process_frame_for_test(0.016); // the update the arrival asked for
			return true;
		}
		OS::get_singleton()->delay_usec(1000);
	}
	return false;
}

static int image_ops(HtmlView *p_view) {
	int n = 0;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		n += op.type == PAINT_IMAGE ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][ImageDecode] an <img> that has not arrived has no size of its own, and is not broken") {
	Fixture fixture;
	HtmlView *view = make_view("<p id='before'>before</p><img id='a' src='" + png_url(40, 30) + "'><p id='after'>after</p>");
	CHECK(view->get_pending_image_count() == 1);
	CHECK(border_rect_of(view, "a").size == Size2(0, 0)); // 0x0, not the 16x16 of a broken image
	CHECK(image_ops(view) == 0);
	const float after_pending = border_rect_of(view, "after").position.y;
	// A frame again changes nothing while it is still on its way.
	view->process_frame_for_test(0.016);
	CHECK(view->get_pending_image_count() == 1);
	CHECK(border_rect_of(view, "after").position.y == after_pending);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] a pending <img> with width and height attributes takes that room, and keeps it when the picture arrives") {
	Fixture fixture;
	HtmlView *view = make_view("<img id='a' width='80' height='60' src='" + png_url(40, 30) + "'><p id='after'>after</p>");
	CHECK(border_rect_of(view, "a").size == Size2(80, 60));
	const float after_pending = border_rect_of(view, "after").position.y;
	CHECK(after_pending == doctest::Approx(60.0f + 16.0f)); // the room, and the 16 px margin of the paragraph
	REQUIRE(pump(view));
	CHECK(border_rect_of(view, "a").size == Size2(80, 60));
	CHECK(border_rect_of(view, "after").position.y == after_pending); // nothing moved
	CHECK(image_ops(view) == 1); // but it is drawn now
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] the arrival of a picture lays out what depends on it, and the page after it moves") {
	Fixture fixture;
	HtmlView *view = make_view("<p id='before'>before</p><img id='a' src='" + png_url(40, 30) + "'><p id='after'>after</p>");
	const float after_pending = border_rect_of(view, "after").position.y;
	const float before_y = border_rect_of(view, "before").position.y;
	CHECK(border_rect_of(view, "a").size == Size2(0, 0));
	REQUIRE(pump(view));
	CHECK(border_rect_of(view, "a").size == Size2(40, 30));
	CHECK(border_rect_of(view, "after").position.y == doctest::Approx(after_pending + 30.0f));
	CHECK(border_rect_of(view, "before").position.y == before_y);
	CHECK(image_ops(view) == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] a background picture paints when it arrives without a layout change") {
	Fixture fixture;
	HtmlView *view = make_view("<div id='d' style=\"width:50px;height:50px;background-image:url('" + png_url(8, 8) + "')\"></div><p id='after'>x</p>");
	CHECK(image_ops(view) == 0);
	const Rect2 before = border_rect_of(view, "after");
	REQUIRE(pump(view));
	CHECK(image_ops(view) >= 1);
	CHECK(border_rect_of(view, "after") == before);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] a picture that does not decode is broken when it arrives: the icon, or the alt text") {
	Fixture fixture;
	const String junk = "data:image/png;base64,AAAAAAAAAAAAAAAAAAAAAAAA";
	HtmlView *view = make_view("<img id='icon' src='" + junk + "'><img id='alt' alt='gone' src='" + junk + "'>");
	CHECK(border_rect_of(view, "icon").size == Size2(0, 0)); // pending: not broken yet
	CHECK(border_rect_of(view, "alt").size == Size2(0, 0));
	REQUIRE(pump(view));
	CHECK(border_rect_of(view, "icon").size == Size2(16, 16));
	CHECK(border_rect_of(view, "alt").size.x > 16.0f); // the icon and the text
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] a file that is not there is broken at once: nothing to wait for") {
	Fixture fixture;
	HtmlView *view = make_view("<img id='a' src='user://no_such_picture_393.png'>");
	CHECK(view->get_pending_image_count() == 0);
	CHECK(border_rect_of(view, "a").size == Size2(16, 16));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] a picture file decodes off the main thread and arrives") {
	Fixture fixture;
	TestHtmlUIUserDir::ensure();
	const String path = "user://image_decode_393.png";
	Ref<Image> img = Image::create_empty(20, 10, false, Image::FORMAT_RGBA8);
	img->fill(Color(1, 0, 0));
	REQUIRE(img->save_png(path) == OK);
	HtmlView *view = make_view("<img id='a' src='" + path + "'>");
	CHECK(view->get_pending_image_count() == 1);
	CHECK(border_rect_of(view, "a").size == Size2(0, 0));
	REQUIRE(pump(view));
	CHECK(border_rect_of(view, "a").size == Size2(20, 10));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] an image removed before its decode ends does no harm, and the picture is there for the next user") {
	Fixture fixture;
	const String url = png_url(12, 12);
	HtmlView *view = make_view("<div id='box'><img id='a' src='" + url + "'></div>");
	CHECK(view->get_pending_image_count() == 1);
	Ref<HtmlElement> box = view->get_element_by_id("box");
	REQUIRE(box.is_valid());
	box->set_inner_html("gone");
	view->process_frame_for_test(0.016);
	ImageDecode::set_hold(false);
	for (int i = 0; i < 2000 && ImageDecode::pending_count() > 0; i++) {
		view->process_frame_for_test(0.016);
		OS::get_singleton()->delay_usec(1000);
	}
	CHECK(ImageDecode::pending_count() == 0);
	view->update_now();
	// The picture was cached when it arrived: a page that asks for it now has it without a decode.
	ImageState state = IMAGE_FAILED;
	Ref<Texture2D> tex = html_ui_load_image(url, String(), nullptr, &state);
	CHECK(state == IMAGE_READY);
	REQUIRE(tex.is_valid());
	CHECK(tex->get_width() == 12);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] a view freed with its pictures still on their way leaves no job behind") {
	Fixture fixture;
	HtmlView *view = make_view("<img src='" + png_url(8, 8) + "'><img src='" + png_url(9, 9) + "'>");
	CHECK(ImageDecode::pending_count() == 2);
	memdelete(view);
	html_ui_clear_image_cache(); // waits for the tasks and frees the jobs
	CHECK(ImageDecode::pending_count() == 0);
}

TEST_CASE("[HtmlUI][ImageDecode] many pictures at once all arrive, each at its own size") {
	Fixture fixture;
	const int count = 120;
	String html;
	for (int i = 0; i < count; i++) {
		html += vformat("<img id='i%d' src='%s'>", i, png_url(4 + i % 17, 3 + i % 11, Color(i / 255.0f, 0.5f, 0.5f)));
	}
	HtmlView *view = make_view(html);
	CHECK(view->get_pending_image_count() == count);
	REQUIRE(pump(view, 20000));
	for (int i = 0; i < count; i++) {
		CHECK(border_rect_of(view, vformat("i%d", i)).size == Size2(4 + i % 17, 3 + i % 11));
	}
	CHECK(image_ops(view) == count);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] every request in an asynchronous scope is pending, and wait_all() takes them all") {
	Fixture fixture;
	ImageDecodeScope scope(true);
	for (int i = 0; i < 30; i++) {
		ImageState state = IMAGE_READY;
		html_ui_load_image(png_url(100 + i, 100), String(), nullptr, &state);
		CHECK(state == IMAGE_PENDING);
	}
	CHECK(ImageDecode::pending_count() == 30);
	CHECK(ImageDecode::tick(0) == 0); // held
	ImageDecode::set_hold(false);
	const int first = ImageDecode::tick(0); // a budget of nothing still takes one picture, if one is ready
	CHECK(first <= 1);
	ImageDecode::wait_all();
	CHECK(ImageDecode::pending_count() == 0);
	CHECK(ImageDecode::serial() >= 30);
}

TEST_CASE("[HtmlUI][ImageDecode] update_now() is synchronous: pictures are decoded in place, and a pending one is waited for") {
	Fixture fixture;
	const String url_a = png_url(30, 20, Color(1, 0, 0));
	const String url_b = png_url(31, 21, Color(0, 1, 0));
	HtmlView *view = make_view("<img id='a' src='" + url_a + "'>", true);
	CHECK(border_rect_of(view, "a").size == Size2(0, 0)); // the frame left it pending (held)
	view->update_now(); // takes what the page waits for, even with the hold set
	CHECK(border_rect_of(view, "a").size == Size2(30, 20));
	CHECK(view->get_pending_image_count() == 0);
	// A page set and updated at once never shows a pending picture.
	Ref<HtmlElement> body = view->get_element_by_id("a");
	view->load_html_string("<style>img{display:block}</style><img id='b' src='" + url_b + "'>", String());
	view->update_now();
	CHECK(border_rect_of(view, "b").size == Size2(31, 21));
	CHECK(view->get_pending_image_count() == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] with async decoding off a frame decodes in place") {
	Fixture fixture;
	HtmlView *view = make_view("<img id='a' src='" + png_url(30, 20) + "'>", false);
	CHECK(view->get_pending_image_count() == 0);
	CHECK(border_rect_of(view, "a").size == Size2(30, 20));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode] a second view that wants the same picture is told when it arrives") {
	Fixture fixture;
	const String url = png_url(16, 16);
	HtmlView *one = make_view("<img id='a' src='" + url + "'>");
	HtmlView *two = make_view("<img id='a' src='" + url + "'>");
	CHECK(ImageDecode::pending_count() == 1); // one job for the one picture
	CHECK(border_rect_of(two, "a").size == Size2(0, 0));
	ImageDecode::set_hold(false);
	for (int i = 0; i < 3000 && (one->get_pending_image_count() > 0 || two->get_pending_image_count() > 0); i++) {
		one->process_frame_for_test(0.016);
		two->process_frame_for_test(0.016);
		OS::get_singleton()->delay_usec(1000);
	}
	one->process_frame_for_test(0.016);
	two->process_frame_for_test(0.016);
	CHECK(border_rect_of(one, "a").size == Size2(16, 16));
	CHECK(border_rect_of(two, "a").size == Size2(16, 16));
	memdelete(one);
	memdelete(two);
}

// The atlas is on for the test: small pictures that arrive are copied into a shared page. (It is on by default since task 715.)
struct AtlasOn {
	AtlasOn() {
		ProjectSettings::get_singleton()->set_setting("html_ui/images/atlas", true);
	}
	~AtlasOn() {
		ProjectSettings::get_singleton()->set_setting("html_ui/images/atlas", true);
	}
};

// The atlas is off for the test.
struct AtlasOff {
	AtlasOff() {
		ProjectSettings::get_singleton()->set_setting("html_ui/images/atlas", false);
	}
	~AtlasOff() {
		ProjectSettings::get_singleton()->set_setting("html_ui/images/atlas", true);
	}
};

TEST_CASE("[HtmlUI][ImageDecode][Atlas] small pictures that arrive together share a page and are uploaded once") {
	Fixture fixture;
	AtlasOn atlas;
	Vector<String> urls;
	for (int i = 0; i < 40; i++) {
		urls.push_back(png_url(8 + i % 9, 6 + i % 7, Color::from_hsv(i / 40.0f, 0.7f, 0.9f)));
	}
	{
		ImageDecodeScope scope(true);
		for (const String &u : urls) {
			html_ui_load_image(u, String(), nullptr, nullptr, true);
		}
	}
	CHECK(ImageDecode::pending_count() == 40);
	ImageDecode::wait_all();
	CHECK(ImageAtlas::page_count() == 1);
	CHECK(ImageAtlas::upload_count() == 1); // one upload for all forty
	HashSet<String> regions;
	for (int i = 0; i < 40; i++) {
		ImageState state = IMAGE_FAILED;
		Ref<Texture2D> tex = html_ui_load_image(urls[i], String(), nullptr, &state, true);
		CHECK(state == IMAGE_READY);
		const AtlasTexture *at = Object::cast_to<AtlasTexture>(tex.ptr());
		REQUIRE(at);
		CHECK(at->get_width() == 8 + i % 9);
		CHECK(at->get_height() == 6 + i % 7);
		regions.insert(String(Variant(at->get_region())));
	}
	CHECK(regions.size() == 40); // each its own place
}

TEST_CASE("[HtmlUI][ImageDecode][Atlas] a picture has its edge pixels repeated around it, and nothing else touches the page beside it") {
	Fixture fixture;
	AtlasOn atlas;
	const String url = png_url(5, 4, Color(1, 0, 0));
	{
		ImageDecodeScope scope(true);
		html_ui_load_image(url, String(), nullptr, nullptr, true);
	}
	ImageDecode::wait_all();
	Ref<Texture2D> tex = html_ui_load_image(url, String(), nullptr, nullptr, true);
	const AtlasTexture *at = Object::cast_to<AtlasTexture>(tex.ptr());
	REQUIRE(at);
	Ref<Image> page = ImageAtlas::page_image(0);
	REQUIRE(page.is_valid());
	const Rect2i r(at->get_region().position, at->get_region().size);
	for (int y = r.position.y - 1; y <= r.position.y + r.size.y; y++) {
		for (int x = r.position.x - 1; x <= r.position.x + r.size.x; x++) {
			CHECK(page->get_pixel(x, y).is_equal_approx(Color(1, 0, 0))); // the picture and the ring around it
		}
	}
	CHECK(page->get_pixel(r.position.x + r.size.x + 1, r.position.y).a == 0.0f); // beyond the ring: empty
}

TEST_CASE("[HtmlUI][ImageDecode][Atlas] only a caller that draws a region gets one: the others get a texture of the picture alone") {
	Fixture fixture;
	AtlasOn atlas;
	const String small_png = png_url(10, 10, Color(0, 1, 0));
	const String big = png_url(100, 100, Color(0, 0, 1));
	{
		ImageDecodeScope scope(true);
		html_ui_load_image(small_png, String(), nullptr, nullptr, true);
		html_ui_load_image(big, String(), nullptr, nullptr, true);
	}
	ImageDecode::wait_all();
	CHECK(Object::cast_to<AtlasTexture>(html_ui_load_image(small_png, String(), nullptr, nullptr, true).ptr()));
	CHECK_FALSE(Object::cast_to<AtlasTexture>(html_ui_load_image(big, String(), nullptr, nullptr, true).ptr())); // too big: a texture of its own
	Ref<Texture2D> whole = html_ui_load_image(small_png, String(), nullptr, nullptr, false); // a shader sampler, a mask, a border image
	REQUIRE(whole.is_valid());
	CHECK_FALSE(Object::cast_to<AtlasTexture>(whole.ptr()));
	CHECK(whole->get_width() == 10);
	CHECK(whole->get_height() == 10);
}

TEST_CASE("[HtmlUI][ImageDecode][Atlas] an <img> drawn from the atlas has its size, and its paint op reads the region") {
	Fixture fixture;
	AtlasOn atlas;
	HtmlView *view = make_view("<img id='a' src='" + png_url(20, 12) + "'><img id='b' src='" + png_url(9, 9, Color(1, 0, 0)) + "'>");
	REQUIRE(pump(view));
	CHECK(border_rect_of(view, "a").size == Size2(20, 12));
	CHECK(border_rect_of(view, "b").size == Size2(9, 9));
	int ops = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_IMAGE) {
			ops++;
			CHECK(op.src_rect.size.x <= 20.0f); // a piece of the page, not the 512 px page itself
			CHECK(op.src_rect.size.y <= 12.0f);
		}
	}
	CHECK(ops == 2);
	CHECK(ImageAtlas::page_count() == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImageDecode][Atlas] off, a picture is a texture of its own") {
	Fixture fixture;
	AtlasOff off;
	const String url = png_url(10, 10);
	{
		ImageDecodeScope scope(true);
		html_ui_load_image(url, String(), nullptr, nullptr, true);
	}
	ImageDecode::wait_all();
	CHECK(ImageAtlas::page_count() == 0);
	CHECK_FALSE(Object::cast_to<AtlasTexture>(html_ui_load_image(url, String(), nullptr, nullptr, true).ptr()));
}

TEST_CASE("[HtmlUI][ImageDecode] with no threads the main thread decodes in slices: one picture a tick when the budget is spent") {
	Fixture fixture;
	ImageDecode::set_force_inline(true); // what a web export without thread support does
	String html;
	for (int i = 0; i < 6; i++) {
		html += vformat("<img id='i%d' src='%s'>", i, png_url(10 + i, 10));
	}
	HtmlView *view = make_view(html);
	CHECK(view->get_pending_image_count() == 6);
	CHECK(border_rect_of(view, "i0").size == Size2(0, 0));
	ImageDecode::set_hold(false);
	int frames = 0;
	while (view->get_pending_image_count() > 0 && frames < 50) {
		const int before = ImageDecode::pending_count();
		ImageDecode::tick(0); // no budget: one picture a call
		CHECK(before - ImageDecode::pending_count() == 1); // an inline job is always ready: exactly one a tick
		view->process_frame_for_test(0.016); // (the view's own tick has the usual budget)
		frames++;
	}
	view->process_frame_for_test(0.016);
	CHECK(view->get_pending_image_count() == 0);
	for (int i = 0; i < 6; i++) {
		CHECK(border_rect_of(view, vformat("i%d", i)).size == Size2(10 + i, 10));
	}
	memdelete(view);
}

// Task 740: a web export without threads hands png, jpeg and webp files to the browser, but only where the browser gives the pixels the
// engine's decoders give: the same file types as the extension says, no CMYK jpeg, no EXIF orientation (a browser turns the picture), no 16-bit png.
static Vector<uint8_t> insert_bytes(const Vector<uint8_t> &p_in, int64_t p_at, const Vector<uint8_t> &p_add) {
	Vector<uint8_t> out;
	out.append_array(p_in.slice(0, p_at));
	out.append_array(p_add);
	out.append_array(p_in.slice(p_at));
	return out;
}

static Vector<uint8_t> bytes_of(const std::initializer_list<uint8_t> &p_list) {
	Vector<uint8_t> v;
	for (uint8_t b : p_list) {
		v.push_back(b);
	}
	return v;
}

// A jpeg with an Exif segment (right after the start of image) whose first directory holds Orientation = p_orientation.
static Vector<uint8_t> jpeg_with_orientation(const Vector<uint8_t> &p_jpeg, int p_orientation, bool p_little_endian) {
	Vector<uint8_t> seg;
	if (p_little_endian) {
		seg = bytes_of({ 0xff, 0xe1, 0x00, 34, 'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 0x2a, 0, 8, 0, 0, 0, 1, 0, 0x12, 0x01, 3, 0, 1, 0, 0, 0, (uint8_t)p_orientation, 0, 0, 0, 0, 0, 0, 0 });
	} else {
		seg = bytes_of({ 0xff, 0xe1, 0x00, 34, 'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0, 0x2a, 0, 0, 0, 8, 0, 1, 0x01, 0x12, 0, 3, 0, 0, 0, 1, 0, (uint8_t)p_orientation, 0, 0, 0, 0, 0, 0 });
	}
	return insert_bytes(p_jpeg, 2, seg);
}

TEST_CASE("[HtmlUI][ImageDecode] the browser decodes a web picture only where it gives the engine's pixels") {
	Ref<Image> img = Image::create_empty(8, 8, false, Image::FORMAT_RGB8);
	img->fill(Color(0.3f, 0.5f, 0.7f));
	const Vector<uint8_t> png = img->save_png_to_buffer();
	const Vector<uint8_t> jpg = img->save_jpg_to_buffer(0.9f);
	const Vector<uint8_t> webp = img->save_webp_to_buffer(false, 0.9f);
	REQUIRE(png.size() > 33);
	REQUIRE(jpg.size() > 4);
	REQUIRE(webp.size() > 12);

	// Plain files of each type: the browser does them.
	CHECK(ImageDecode::browser_matches_engine(png, "image/png"));
	CHECK(ImageDecode::browser_matches_engine(jpg, "image/jpeg"));
	CHECK(ImageDecode::browser_matches_engine(webp, "image/webp"));

	// A file that is not what its type says (the engine's loader goes by the extension and refuses it), or a type nobody asked for.
	CHECK_FALSE(ImageDecode::browser_matches_engine(jpg, "image/png"));
	CHECK_FALSE(ImageDecode::browser_matches_engine(png, "image/jpeg"));
	CHECK_FALSE(ImageDecode::browser_matches_engine(png, "image/webp"));
	CHECK_FALSE(ImageDecode::browser_matches_engine(png, "image/gif"));
	CHECK_FALSE(ImageDecode::browser_matches_engine(Vector<uint8_t>(), "image/png"));
	CHECK_FALSE(ImageDecode::browser_matches_engine(bytes_of({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }), "image/webp"));

	// A 16-bit png: the engine and the browser round it to 8 bits differently.
	Vector<uint8_t> png16 = png;
	REQUIRE(png16[24] == 8); // (the bit depth is the 9th byte of the header chunk's data)
	png16.write[24] = 16;
	CHECK_FALSE(ImageDecode::browser_matches_engine(png16, "image/png"));

	// An EXIF orientation other than 1 (either byte order): the browser would turn the picture. Orientation 1 turns nothing.
	CHECK_FALSE(ImageDecode::browser_matches_engine(jpeg_with_orientation(jpg, 6, true), "image/jpeg"));
	CHECK_FALSE(ImageDecode::browser_matches_engine(jpeg_with_orientation(jpg, 3, false), "image/jpeg"));
	CHECK(ImageDecode::browser_matches_engine(jpeg_with_orientation(jpg, 1, true), "image/jpeg"));
	CHECK(ImageDecode::browser_matches_engine(jpeg_with_orientation(jpg, 1, false), "image/jpeg"));

	// An eXIf chunk in a png (after the 25 bytes of the signature and the header chunk) or an EXIF chunk in a webp.
	CHECK_FALSE(ImageDecode::browser_matches_engine(insert_bytes(png, 33, bytes_of({ 0, 0, 0, 4, 'e', 'X', 'I', 'f', 0, 0, 0, 0, 0, 0, 0, 0 })), "image/png"));
	CHECK_FALSE(ImageDecode::browser_matches_engine(insert_bytes(webp, webp.size(), bytes_of({ 'E', 'X', 'I', 'F', 4, 0, 0, 0, 0, 0, 0, 0 })), "image/webp"));

	// A jpeg with four components (CMYK): the engine refuses it. (The count of components is in the frame header, at the 5th byte of its body.)
	Vector<uint8_t> cmyk = jpg;
	bool found = false;
	for (int64_t i = 2; i + 10 < cmyk.size(); i++) {
		if (cmyk[i] == 0xff && (cmyk[i + 1] == 0xc0 || cmyk[i + 1] == 0xc2)) {
			cmyk.write[i + 9] = 4;
			found = true;
			break;
		}
	}
	REQUIRE(found);
	CHECK_FALSE(ImageDecode::browser_matches_engine(cmyk, "image/jpeg"));
}

// Task 741: an imported picture (.ctex) goes to the browser too. These build .ctex files as the importer writes them
// (ResourceImporterTexture::save_to_ctex_format) and check what goes to the browser and that putting its pixels together gives what
// CompressedTexture2D::load_image_from_file() gives.

enum CtexKind {
	CTEX_LOSSLESS_WEBP,
	CTEX_LOSSLESS_PNG,
	CTEX_LOSSY_WEBP,
};

static Ref<Image> ctex_test_picture(int p_w, int p_h, Image::Format p_format, bool p_mipmaps) {
	Ref<Image> img = Image::create_empty(p_w, p_h, false, Image::FORMAT_RGBA8);
	uint32_t seed = 12345;
	for (int y = 0; y < p_h; y++) {
		for (int x = 0; x < p_w; x++) {
			seed = seed * 1664525u + 1013904223u;
			const float a = (seed >> 24) % 5 == 0 ? 0.0f : ((seed >> 16) & 255) / 255.0f;
			img->set_pixel(x, y, Color(x / (float)p_w, y / (float)p_h, ((seed >> 8) & 255) / 255.0f, a));
		}
	}
	if (p_format != Image::FORMAT_RGBA8) {
		img->convert(p_format);
	}
	if (p_mipmaps) {
		img->generate_mipmaps();
	}
	return img;
}

static void put32(Vector<uint8_t> &r_out, uint32_t p_v) {
	for (int i = 0; i < 4; i++) {
		r_out.push_back((p_v >> (8 * i)) & 255);
	}
}

// The file the importer writes: the 36 byte file header, the 16 byte stream header, then a length and a stream for each mipmap level.
static Vector<uint8_t> make_ctex(const Ref<Image> &p_image, CtexKind p_kind) {
	Vector<uint8_t> out;
	for (const char c : { 'G', 'S', 'T', '2' }) {
		out.push_back(c);
	}
	put32(out, CompressedTexture2D::FORMAT_VERSION);
	put32(out, p_image->get_width());
	put32(out, p_image->get_height());
	put32(out, p_image->has_mipmaps() ? CompressedTexture2D::FORMAT_BIT_HAS_MIPMAPS : 0);
	put32(out, (uint32_t)-1);
	put32(out, 0);
	put32(out, 0);
	put32(out, 0);
	put32(out, p_kind == CTEX_LOSSLESS_PNG ? CompressedTexture2D::DATA_FORMAT_PNG : CompressedTexture2D::DATA_FORMAT_WEBP);
	out.push_back(p_image->get_width() & 255);
	out.push_back(p_image->get_width() >> 8);
	out.push_back(p_image->get_height() & 255);
	out.push_back(p_image->get_height() >> 8);
	put32(out, p_image->get_mipmap_count());
	put32(out, p_image->get_format());
	for (int i = 0; i < p_image->get_mipmap_count() + 1; i++) {
		const Ref<Image> level = i ? p_image->get_image_from_mipmap(i) : p_image;
		Vector<uint8_t> data;
		if (p_kind == CTEX_LOSSLESS_PNG) {
			data = Image::png_packer(level);
		} else if (p_kind == CTEX_LOSSLESS_WEBP) {
			data = Image::webp_lossless_packer(level);
		} else {
			data = Image::webp_lossy_packer(level, 0.7f);
		}
		put32(out, data.size());
		out.append_array(data);
	}
	return out;
}

// What the engine makes of the file: its own loader on the stream part.
static Ref<Image> ctex_by_engine(const Vector<uint8_t> &p_file) {
	Ref<FileAccessMemory> f;
	f.instantiate();
	REQUIRE(f->open_custom(p_file.ptr(), p_file.size()) == OK);
	f->seek(36);
	return CompressedTexture2D::load_image_from_file(f);
}

// What the browser's job gives for the streams: each as 8 bits RGBA, not premultiplied, the levels one after the other as an Image with
// mipmaps holds them. (The engine's decoder with the result turned to RGBA8, which is what the browser's pixels are: all 133 streams of
// a set of imported pictures were compared byte for byte in Chrome, the web check.)
static Ref<Image> ctex_as_browser(const Vector<uint8_t> &p_file, const ImageDecode::CtexPlan &p_plan) {
	Vector<uint8_t> data;
	for (int i = 0; i < p_plan.sizes.size(); i++) {
		const Vector<uint8_t> stream = p_file.slice(p_plan.offsets[i], p_plan.offsets[i] + p_plan.sizes[i]);
		Ref<Image> img;
		img.instantiate();
		REQUIRE((p_plan.mime == "image/png" ? img->load_png_from_buffer(stream) : img->load_webp_from_buffer(stream)) == OK);
		img->convert(Image::FORMAT_RGBA8);
		data.append_array(img->get_data());
	}
	return Image::create_from_data(p_plan.width, p_plan.height, p_plan.sizes.size() > 1, Image::FORMAT_RGBA8, data);
}

TEST_CASE("[HtmlUI][ImageDecode][Ctex] the pixels of the streams go together as the engine's loader makes them") {
	REQUIRE(Image::webp_lossless_packer != nullptr);
	REQUIRE(Image::png_packer != nullptr);
	for (const CtexKind kind : { CTEX_LOSSLESS_WEBP, CTEX_LOSSLESS_PNG, CTEX_LOSSY_WEBP }) {
		for (const Image::Format format : { Image::FORMAT_L8, Image::FORMAT_LA8, Image::FORMAT_RGB8, Image::FORMAT_RGBA8 }) {
			for (const bool mipmaps : { false, true }) {
				for (const Vector2i size : { Vector2i(37, 21), Vector2i(1, 1), Vector2i(64, 64) }) {
					CAPTURE((int)kind);
					CAPTURE((int)format);
					CAPTURE(mipmaps);
					CAPTURE(size);
					const Vector<uint8_t> file = make_ctex(ctex_test_picture(size.x, size.y, format, mipmaps), kind);
					ImageDecode::CtexPlan plan;
					REQUIRE(ImageDecode::ctex_browser_plan(file, plan));
					CHECK(plan.format == format);
					CHECK(plan.width == size.x);
					CHECK(plan.height == size.y);
					CHECK(plan.sizes.size() == (mipmaps ? Image::get_image_required_mipmaps(size.x, size.y, format) + 1 : 1));
					const Ref<Image> expected = ctex_by_engine(file);
					REQUIRE(expected.is_valid());
					const Ref<Image> got = ImageDecode::ctex_finish(plan, ctex_as_browser(file, plan));
					REQUIRE(got.is_valid());
					CHECK(got->get_format() == expected->get_format());
					CHECK(got->get_width() == expected->get_width());
					CHECK(got->get_height() == expected->get_height());
					CHECK(got->has_mipmaps() == expected->has_mipmaps());
					CHECK(got->get_mipmap_count() == expected->get_mipmap_count());
					CHECK(got->get_data() == expected->get_data());
				}
			}
		}
	}
}

TEST_CASE("[HtmlUI][ImageDecode][Ctex] only a .ctex of picture streams the browser can decode goes to it") {
	REQUIRE(Image::webp_lossless_packer != nullptr);
	ImageDecode::CtexPlan plan;
	const Vector<uint8_t> good = make_ctex(ctex_test_picture(16, 16, Image::FORMAT_RGBA8, true), CTEX_LOSSLESS_WEBP);
	REQUIRE(ImageDecode::ctex_browser_plan(good, plan));

	// Not picture streams: VRAM uncompressed or compressed (the data format is a raw image or one the GPU reads), Basis Universal.
	for (const uint32_t other : { (uint32_t)CompressedTexture2D::DATA_FORMAT_IMAGE, (uint32_t)CompressedTexture2D::DATA_FORMAT_BASIS_UNIVERSAL, 9u }) {
		Vector<uint8_t> f = good;
		f.write[36] = other;
		CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan));
	}
	// A file that is not one, is too new, or ends early.
	Vector<uint8_t> f = good;
	f.write[0] = 'X';
	CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan));
	f = good;
	f.write[4] = CompressedTexture2D::FORMAT_VERSION + 1;
	CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan));
	CHECK_FALSE(ImageDecode::ctex_browser_plan(Vector<uint8_t>(), plan));
	CHECK_FALSE(ImageDecode::ctex_browser_plan(good.slice(0, 51), plan));
	CHECK_FALSE(ImageDecode::ctex_browser_plan(good.slice(0, good.size() - 1), plan));
	CHECK_FALSE(ImageDecode::ctex_browser_plan(good.slice(0, 54), plan));
	// An empty stream.
	f = good;
	for (int i = 52; i < 56; i++) {
		f.write[i] = 0;
	}
	CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan));
	// A header that disagrees with itself: the size, the mipmap count, a texture size the streams may not have.
	f = good;
	f.write[8] = 15;
	CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan)); // (the original size, which the texture reports, is not the stream header's)
	f = good;
	f.write[44] = 2;
	CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan)); // (not the count of levels a picture of that size has)
	f = good;
	f.write[40] = 0;
	f.write[8] = 0;
	CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan));
	// An image format the browser's pixels do not give back by dropping channels: 16 bit, float, 4 bit, packed.
	for (const Image::Format other : { Image::FORMAT_R8, Image::FORMAT_RG8, Image::FORMAT_RGBA4444, Image::FORMAT_RGB565, Image::FORMAT_RF, Image::FORMAT_RGBAH, Image::FORMAT_DXT5 }) {
		f = good;
		f.write[48] = (uint8_t)other;
		CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan));
	}
	// A stream the browser would not decode as the engine does: a png with 16 bits a channel, a stream that is not what the data format says.
	Vector<uint8_t> png = make_ctex(ctex_test_picture(16, 16, Image::FORMAT_RGBA8, false), CTEX_LOSSLESS_PNG);
	REQUIRE(ImageDecode::ctex_browser_plan(png, plan));
	f = png;
	f.write[56 + 4 + 24] = 16;
	CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan));
	f = png;
	f.write[56] = 'X'; // (no "PNG " in front: the engine's unpacker refuses it)
	CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan));
	f = png;
	f.write[36] = CompressedTexture2D::DATA_FORMAT_WEBP;
	CHECK_FALSE(ImageDecode::ctex_browser_plan(f, plan));
}

TEST_CASE("[HtmlUI][ImageDecode][Ctex] pixels that are not the picture the header describes are left to the engine") {
	REQUIRE(Image::webp_lossless_packer != nullptr);
	const Vector<uint8_t> file = make_ctex(ctex_test_picture(16, 8, Image::FORMAT_LA8, true), CTEX_LOSSLESS_WEBP);
	ImageDecode::CtexPlan plan;
	REQUIRE(ImageDecode::ctex_browser_plan(file, plan));
	CHECK(ImageDecode::ctex_finish(plan, ctex_as_browser(file, plan)).is_valid());

	CHECK(ImageDecode::ctex_finish(plan, Ref<Image>()).is_null());
	CHECK(ImageDecode::ctex_finish(plan, Image::create_empty(16, 8, false, Image::FORMAT_RGBA8)).is_null()); // (the levels the header has are missing)
	CHECK(ImageDecode::ctex_finish(plan, Image::create_empty(16, 16, true, Image::FORMAT_RGBA8)).is_null()); // (a different size)
	CHECK(ImageDecode::ctex_finish(plan, Image::create_empty(8, 4, true, Image::FORMAT_RGBA8)).is_null());
	CHECK(ImageDecode::ctex_finish(plan, Image::create_empty(16, 8, true, Image::FORMAT_RGB8)).is_null()); // (not what the browser gives)
	CHECK(ImageDecode::ctex_finish(plan, Image::create_empty(16, 8, true, Image::FORMAT_RGBA8)).is_valid());

	// A picture with no levels where the header has none: one stream.
	const Vector<uint8_t> single = make_ctex(ctex_test_picture(16, 8, Image::FORMAT_RGB8, false), CTEX_LOSSY_WEBP);
	REQUIRE(ImageDecode::ctex_browser_plan(single, plan));
	CHECK(plan.sizes.size() == 1);
	CHECK(ImageDecode::ctex_finish(plan, Image::create_empty(16, 8, true, Image::FORMAT_RGBA8)).is_null()); // (levels it has not)
	CHECK(ImageDecode::ctex_finish(plan, Image::create_empty(16, 8, false, Image::FORMAT_RGBA8)).is_valid());
}

} // namespace TestHtmlUIImageDecode
