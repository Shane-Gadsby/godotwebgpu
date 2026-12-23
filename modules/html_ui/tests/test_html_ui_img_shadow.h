/**************************************************************************/
/*  test_html_ui_img_shadow.h                                             */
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
#include "core/io/image.h"
#include "tests/test_macros.h"

#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/view/html_view.h"

// A filtered <img> whose filter is a chain of blur-free drop-shadows is drawn as silhouettes of its picture moved by the offsets, under
// the picture, with no canvas group (task 548). The pixels are tests/img_shadow_run's; this is what the display list holds.

namespace TestHtmlUIImgShadow {

using namespace HtmlUI;

static String png_url() {
	Ref<Image> img = Image::create_empty(8, 8, false, Image::FORMAT_RGBA8);
	img->fill(Color(0.8f, 0.3f, 0.2f));
	const Vector<uint8_t> bytes = img->save_png_to_buffer();
	return "data:image/png;base64," + CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
}

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_async_image_decode(false);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

static const char *STROKE = "drop-shadow(1px 0 #123456) drop-shadow(-1px 0 #123456) drop-shadow(0 1px #123456) drop-shadow(0 -1px #123456)";

static HtmlView *make_icon(const String &p_style, const String &p_wrap_style = String()) {
	return make_view(vformat("<div style='%s'><img id='i' style='position:absolute;left:20px;top:30px;width:16px;height:16px;%s' src='%s'></div>", p_wrap_style, p_style, png_url()));
}

struct Counts {
	int images = 0;
	int silhouettes = 0;
	int filter_layers = 0;
	int groups = 0;
};

static Counts count(HtmlView *p_view) {
	Counts c;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		c.images += op.type == PAINT_IMAGE ? 1 : 0;
		c.silhouettes += (op.type == PAINT_IMAGE && op.silhouette) ? 1 : 0;
		c.filter_layers += (op.type == PAINT_PUSH_LAYER && op.x().filter_index >= 0) ? 1 : 0;
		c.groups += (op.type == PAINT_PUSH_LAYER && (op.x().filter_index >= 0 || op.group_opacity)) ? 1 : 0;
	}
	return c;
}

TEST_CASE("[HtmlUI][ImgShadow] Tuckr's four shadow outline on an <img> is fifteen silhouettes under it and no group") {
	HtmlView *view = make_icon(String("filter:") + STROKE);
	const Counts c = count(view);
	CHECK(c.filter_layers == 0);
	CHECK(c.images == 16);
	CHECK(c.silhouettes == 15);
	// The picture is the last draw; every silhouette comes before it, in the shadow's colour, opaque, and within a pixel of it.
	Vector<PaintOp> images;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_IMAGE) {
			images.push_back(op);
		}
	}
	REQUIRE(images.size() == 16);
	const PaintOp &picture = images[15];
	CHECK_FALSE(picture.silhouette);
	CHECK(picture.color == Color(1, 1, 1, 1));
	HashSet<Vector2i> shifts;
	for (int i = 0; i < 15; i++) {
		CHECK(images[i].silhouette);
		CHECK(images[i].color.is_equal_approx(Color::hex(0x123456ff)));
		const Vector2 d = images[i].shape.rect.position - picture.shape.rect.position;
		CHECK(images[i].shape.rect.size == picture.shape.rect.size);
		CHECK(MAX(Math::abs(d.x), Math::abs(d.y)) <= 1.0f);
		shifts.insert(Vector2i(d));
	}
	CHECK(shifts.size() == 9); // the picture's eight neighbours and itself, the outline of a whole pixel
	memdelete(view);
}

TEST_CASE("[HtmlUI][ImgShadow] one shadow, and a translucent first shadow, are one silhouette each") {
	HtmlView *one = make_icon("filter:drop-shadow(3px 2px #000)");
	CHECK(count(one).filter_layers == 0);
	CHECK(count(one).silhouettes == 1);
	memdelete(one);
	// The first shadow can be translucent (its alpha is the layer's), a later one casts the picture and that shadow in its own colour.
	HtmlView *two = make_icon("filter:drop-shadow(1px 0 rgba(0,0,0,.5)) drop-shadow(-1px 0 #f00)");
	const Counts c = count(two);
	CHECK(c.filter_layers == 0);
	CHECK(c.silhouettes == 3);
	Vector<PaintOp> sil;
	for (const PaintOp &op : two->get_display_list().ops) {
		if (op.type == PAINT_IMAGE && op.silhouette) {
			sil.push_back(op);
		}
	}
	REQUIRE(sil.size() == 3);
	// bottom first: the red shadow of the picture (alpha 1) and of the grey one (alpha .5), then the grey one
	CHECK(sil[0].color.is_equal_approx(Color(1, 0, 0, 1)));
	CHECK(sil[1].color.is_equal_approx(Color(1, 0, 0, 0.5f)));
	CHECK(sil[2].color.is_equal_approx(Color(0, 0, 0, 0.5f)));
	memdelete(two);
}

TEST_CASE("[HtmlUI][ImgShadow] what the shortcut would change keeps the filter group") {
	const char *keep[] = {
		"filter:drop-shadow(2px 2px 2px #000)", // a blur
		"opacity:.6;filter:drop-shadow(2px 2px #000)", // a fade
		"filter:drop-shadow(1px 0 #000) drop-shadow(-1px 0 rgba(0,0,0,.5))", // a translucent later shadow
		"filter:brightness(.5) drop-shadow(2px 2px #000)", // another filter
		"filter:brightness(.01) drop-shadow(2px 2px #000)", // a brightness that is not exactly 0
		"filter:drop-shadow(2px 2px #000) brightness(0)", // a brightness(0) after the shadows (it blackens them too)
		"filter:brightness(0) contrast(2) drop-shadow(2px 2px #000)", // another colour function with it
		"filter:brightness(0) blur(1px) drop-shadow(2px 2px #000)", // a blur
		"filter:brightness(0) drop-shadow(1px 0 #000) drop-shadow(-1px 0 rgba(0,0,0,.5))", // a translucent later shadow
		"filter:brightness(0) drop-shadow(2px 2px #000) drop-shadow(1px 1px #000) drop-shadow(1px 0 #000) drop-shadow(0 1px #000) drop-shadow(0 2px #000)", // more than four shadows
		"filter:drop-shadow(2px 2px #000);border-radius:6px", // a rounded box
		"filter:drop-shadow(2px 2px #000);background:#fc0", // a background
		"filter:drop-shadow(2px 2px #000);border:2px solid #000", // a border
		"filter:drop-shadow(2px 2px #000);box-shadow:0 0 4px #000", // a box shadow
		"filter:drop-shadow(2px 2px #000);transform:scale(1.5)", // a scale
		"filter:drop-shadow(2px 2px #000) drop-shadow(1px 1px #000) drop-shadow(1px 0 #000) drop-shadow(0 1px #000) drop-shadow(0 2px #000)", // more than four
	};
	for (const char *style : keep) {
		HtmlView *view = make_icon(style);
		const Counts c = count(view);
		CHECK_MESSAGE(c.silhouettes == 0, style);
		CHECK_MESSAGE(c.filter_layers == 1, style);
		memdelete(view);
	}
	// Under a scaled parent too
	HtmlView *scaled = make_icon("filter:drop-shadow(2px 2px #000)", "transform:scale(1.5)");
	CHECK(count(scaled).silhouettes == 0);
	CHECK(count(scaled).filter_layers == 1);
	memdelete(scaled);
}

TEST_CASE("[HtmlUI][ImgShadow] a leading brightness(0) draws the picture as a black silhouette under the shadows, with no group (task 567)") {
	HtmlView *view = make_icon(String("filter:brightness(0) ") + STROKE);
	const Counts c = count(view);
	CHECK(c.filter_layers == 0);
	CHECK(c.images == 16);
	CHECK(c.silhouettes == 16); // the picture too
	Vector<PaintOp> images;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_IMAGE) {
			images.push_back(op);
		}
	}
	REQUIRE(images.size() == 16);
	const PaintOp &picture = images[15]; // the last draw, the picture, opaque black
	CHECK(picture.silhouette);
	CHECK(picture.color == Color(0, 0, 0, 1));
	for (int i = 0; i < 15; i++) {
		CHECK(images[i].silhouette);
		CHECK(images[i].color.is_equal_approx(Color::hex(0x123456ff)));
	}
	memdelete(view);
	// Alone it is one black silhouette, and a shadow of one moves it
	HtmlView *alone = make_icon("filter:brightness(0)");
	CHECK(count(alone).filter_layers == 0);
	CHECK(count(alone).silhouettes == 1);
	memdelete(alone);
	HtmlView *shifted = make_icon("filter:brightness(0) drop-shadow(3px 2px #f00)");
	CHECK(count(shifted).filter_layers == 0);
	CHECK(count(shifted).silhouettes == 2);
	memdelete(shifted);
}

TEST_CASE("[HtmlUI][ImgShadow] a faded parent of such an <img> is one group, since the shadows overlap the picture") {
	HtmlView *view = make_icon(String("filter:") + STROKE, "opacity:.5");
	const Counts c = count(view);
	CHECK(c.filter_layers == 0);
	CHECK(c.silhouettes == 15);
	int groups = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		groups += (op.type == PAINT_PUSH_LAYER && op.group_opacity) ? 1 : 0;
	}
	CHECK(groups == 1);
	memdelete(view);
}

} // namespace TestHtmlUIImgShadow
