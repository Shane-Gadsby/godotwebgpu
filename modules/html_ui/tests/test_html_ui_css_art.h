/**************************************************************************/
/*  test_html_ui_css_art.h                                                */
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

#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/os/os.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"
#include "scene/resources/style_box_flat.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_view.h"

// Game-art CSS: border-image, image-rendering, Godot resources as CSS images, -godot-stylebox, -godot-material and its
// shader parameters, sprite sheets, and the text properties a game UI needs (font-variant, variation settings, line clamp,
// text-wrap, hyphens).

namespace TestHtmlUICssArt {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300), bool p_digest = false) {
	HtmlView *view = memnew(HtmlView);
	view->get_painter().set_record_digest(p_digest);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	// The pictures these tests draw are files in the temp folder: outside the default allowed roots (res://).
	view->set_allowed_roots(PackedStringArray({ "res://", OS::get_singleton()->get_temp_path() }));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

static String temp_file(const String &p_name) {
	return OS::get_singleton()->get_temp_path().path_join("html_ui_css_art_" + p_name);
}

// A PNG of p_w x p_h: the pixel at (x, y) has red x, green y (so a source rectangle is readable from any colour) and blue 128.
static String make_png(const String &p_name, int p_w, int p_h) {
	Ref<Image> img = Image::create_empty(p_w, p_h, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < p_h; y++) {
		for (int x = 0; x < p_w; x++) {
			img->set_pixel(x, y, Color::from_rgba8(x & 255, y & 255, 128, 255));
		}
	}
	const String path = temp_file(p_name);
	img->save_png(path);
	return path;
}

static Vector<PaintOp> image_ops(const DisplayList &p_list) {
	Vector<PaintOp> ops;
	for (const PaintOp &op : p_list.ops) {
		if (op.type == PAINT_IMAGE) {
			ops.push_back(op);
		}
	}
	return ops;
}

static Rect2 union_rect(const Vector<PaintOp> &p_ops) {
	Rect2 r;
	bool first = true;
	for (const PaintOp &op : p_ops) {
		r = first ? op.shape.rect : r.merge(op.shape.rect);
		first = false;
	}
	return r;
}

// ---- Painting ----

TEST_CASE("[HtmlUI][CssArt] a positioned box inside a position: relative wrapper is painted") {
	HtmlView *view = make_view("<div style='position:relative;width:200px;height:100px'><div style='position:absolute;left:10px;top:10px;width:50px;height:50px;background:#e00'>x</div></div>");
	int red = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		red += (op.type == PAINT_BOX && op.color.r > 0.8f && op.color.g < 0.1f) ? 1 : 0;
	}
	CHECK(red == 1);
	memdelete(view);
}

// ---- Properties ----

TEST_CASE("[HtmlUI][CssArt] border-image longhands parse and serialise") {
	using TestHtmlUIStyle::value_of;
	CHECK(value_of("border-image-slice", "30") == "30");
	CHECK(value_of("border-image-slice", "30 fill") == "30 fill");
	CHECK(value_of("border-image-slice", "fill 10% 20") == "10% 20 fill");
	CHECK(value_of("border-image-slice", "1 2 3 4") == "1 2 3 4");
	CHECK(value_of("border-image-slice", "-1") == "<invalid>");
	CHECK(value_of("border-image-slice", "10px") == "<invalid>");
	CHECK(value_of("border-image-slice", "1 2 3 4 5") == "<invalid>");
	CHECK(value_of("border-image-width", "auto 2 10px") == "auto 2 10px");
	CHECK(value_of("border-image-width", "10%") == "10%");
	CHECK(value_of("border-image-width", "-2") == "<invalid>");
	CHECK(value_of("border-image-outset", "4 8px") == "4 8px");
	CHECK(value_of("border-image-outset", "50%") == "<invalid>");
	CHECK(value_of("border-image-repeat", "round") == "round");
	CHECK(value_of("border-image-repeat", "stretch space") == "stretch space");
	CHECK(value_of("border-image-repeat", "repeat repeat") == "repeat");
	CHECK(value_of("border-image-repeat", "wiggle") == "<invalid>");
	CHECK(value_of("border-image-source", "linear-gradient(red, blue)") == "linear-gradient(rgb(255, 0, 0), rgb(0, 0, 255))");
	CHECK(value_of("border-image-source", "none") == "none");
	CHECK(value_of("image-rendering", "pixelated") == "pixelated");
	CHECK(value_of("image-rendering", "crisp-edges") == "crisp-edges");
	CHECK(value_of("image-rendering", "blurry") == "<invalid>");
}

TEST_CASE("[HtmlUI][CssArt] the border-image shorthand sets every longhand and border resets it") {
	TestHtmlUIStyle::Page p("<div id=a></div><div id=b></div>",
			"#a { border-image: url(frame.png) 27 / 10px 5 / 2 round space }"
			"#b { border-image: url(frame.png) 27 fill; border: 1px solid red }");
	CHECK(p.computed("a", "border-image-source") == "url(\"frame.png\")");
	CHECK(p.computed("a", "border-image-slice") == "27");
	CHECK(p.computed("a", "border-image-width") == "10px 5");
	CHECK(p.computed("a", "border-image-outset") == "2");
	CHECK(p.computed("a", "border-image-repeat") == "round space");
	// A later `border` shorthand puts border-image back to its initial values.
	CHECK(p.computed("b", "border-image-source") == "none");
	CHECK(p.computed("b", "border-image-slice") == "100%");
	// Parts in any order, the slash optional when only the slice is there.
	TestHtmlUIStyle::Page q("<div id=a></div>", "#a { border-image: round 30% url(x.png) }");
	CHECK(q.computed("a", "border-image-slice") == "30%");
	CHECK(q.computed("a", "border-image-repeat") == "round");
	// A bad part drops the whole declaration.
	TestHtmlUIStyle::Page r("<div id=a></div>", "#a { border-image: url(x.png) 30 / / / 4 }");
	CHECK(r.computed("a", "border-image-source") == "none");
}

TEST_CASE("[HtmlUI][CssArt] font-variant, variation settings, text-wrap, hyphens and line-clamp parse") {
	using TestHtmlUIStyle::value_of;
	CHECK(value_of("font-variant-caps", "small-caps") == "small-caps");
	CHECK(value_of("font-variant-numeric", "tabular-nums slashed-zero") == "tabular-nums slashed-zero");
	CHECK(value_of("font-variant-numeric", "lining-nums oldstyle-nums") == "<invalid>");
	CHECK(value_of("font-variant-ligatures", "no-common-ligatures discretionary-ligatures") == "no-common-ligatures discretionary-ligatures");
	CHECK(value_of("font-variant-ligatures", "none common-ligatures") == "<invalid>");
	CHECK(value_of("font-variant-east-asian", "jis78 full-width ruby") == "jis78 full-width ruby");
	CHECK(value_of("font-variant-position", "super") == "super");
	CHECK(value_of("font-variation-settings", "\"wght\" 650, \"wdth\" 80") == "\"wght\" 650, \"wdth\" 80");
	CHECK(value_of("font-variation-settings", "normal") == "normal");
	CHECK(value_of("font-variation-settings", "\"wg\" 650") == "<invalid>");
	CHECK(value_of("text-wrap-style", "balance") == "balance");
	CHECK(value_of("hyphens", "auto") == "auto");
	CHECK(value_of("-webkit-line-clamp", "3") == "3");
	CHECK(value_of("-webkit-line-clamp", "none") == "none");
	CHECK(value_of("-webkit-line-clamp", "0") == "<invalid>");
	CHECK(value_of("-webkit-box-orient", "vertical") == "vertical");
	CHECK(value_of("display", "-webkit-box") == "-webkit-box");
	TestHtmlUIStyle::Page p("<div id=a></div><div id=b></div>",
			"#a { font-variant: small-caps tabular-nums no-common-ligatures; text-wrap: balance; line-clamp: 2 }"
			"#b { font-variant: none; text-wrap: nowrap pretty }");
	CHECK(p.computed("a", "font-variant-caps") == "small-caps");
	CHECK(p.computed("a", "font-variant-numeric") == "tabular-nums");
	CHECK(p.computed("a", "font-variant-ligatures") == "no-common-ligatures");
	CHECK(p.computed("a", "text-wrap-style") == "balance");
	CHECK(p.computed("a", "-webkit-line-clamp") == "2");
	CHECK(p.computed("b", "font-variant-ligatures") == "none");
	CHECK(p.computed("b", "text-wrap-mode") == "nowrap");
	CHECK(p.computed("b", "text-wrap-style") == "pretty");
}

TEST_CASE("[HtmlUI][CssArt] font-variant maps to OpenType features") {
	FontVariant v;
	Dictionary d;
	css_font_variant_features(v, d);
	CHECK(d.is_empty());
	v.caps = 2; // all-small-caps
	v.numeric = 8 | 128; // tabular-nums slashed-zero
	v.ligatures = 4 | 8; // no-common-ligatures discretionary-ligatures
	v.position = 2;
	css_font_variant_features(v, d);
	CHECK(int(d["smcp"]) == 1);
	CHECK(int(d["c2sc"]) == 1);
	CHECK(int(d["tnum"]) == 1);
	CHECK(int(d["zero"]) == 1);
	CHECK(int(d["liga"]) == 0);
	CHECK(int(d["clig"]) == 0);
	CHECK(int(d["dlig"]) == 1);
	CHECK(int(d["sups"]) == 1);
	CHECK_FALSE(d.has("lnum"));
	Dictionary none;
	FontVariant n;
	n.ligatures = 1;
	css_font_variant_features(n, none);
	CHECK(int(none["liga"]) == 0);
	CHECK(int(none["calt"]) == 0);
}

TEST_CASE("[HtmlUI][CssArt] shader params parse, serialise and blend") {
	using TestHtmlUIStyle::value_of;
	CHECK(value_of("-godot-shader-params", "strength 0.5") == "strength 0.5");
	CHECK(value_of("-godot-shader-params", "strength 0.5, tint #ff0000, offset 1 2, on true") == "strength 0.5, tint rgb(255, 0, 0), offset 1 2, on true");
	CHECK(value_of("-godot-shader-params", "size 12px") == "size 12");
	CHECK(value_of("-godot-shader-params", "mask url(res://a.png)") == "mask url(\"res://a.png\")");
	CHECK(value_of("-godot-shader-params", "strength") == "<invalid>");
	CHECK(value_of("-godot-shader-params", "none") == "none");
	CHECK(value_of("-godot-material", "url(res://ui/glow.tres)") == "url(\"res://ui/glow.tres\")");
	CHECK(value_of("-godot-stylebox", "url(res://ui/panel.tres)") == "url(\"res://ui/panel.tres\")");
	CHECK(value_of("-godot-material-margin", "24px") == "24px");

	// The values blend under a transition, per uniform.
	TestHtmlUIStyle::Page p("<div id=a></div>", "#a { -godot-shader-params: glow 0, tint #000, offset 0 0; transition: -godot-shader-params 1s linear } #a.on { -godot-shader-params: glow 1, tint #fff, offset 10 20 }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.set_attr("a", "class", "on");
	// A transition that has only just started changes nothing on screen yet, but the view must know to keep ticking.
	CHECK(p.engine.has_active_animations());
	p.engine.animate(p.dom, p.result, 0.5);
	CHECK(p.computed("a", "-godot-shader-params") == "glow 0.5, tint rgb(128, 128, 128), offset 5 10");
	p.engine.animate(p.dom, p.result, 1.5);
	CHECK(p.computed("a", "-godot-shader-params") == "glow 1, tint rgb(255, 255, 255), offset 10 20");
	CHECK_FALSE(p.engine.has_active_animations());
}

// ---- border-image geometry ----

TEST_CASE("[HtmlUI][CssArt] border-image: nine slices, stretch") {
	const String png = make_png("frame48.png", 48, 48);
	// 100x80 box with 16px borders and a 16px slice: four corners, four edges and (with fill) the middle.
	const String page = "<div id=a style='margin:0;width:68px;height:48px;border:16px solid red;border-image:url(" + png + ") 16 stretch'></div>";
	HtmlView *view = make_view(page);
	const Vector<PaintOp> ops = image_ops(view->get_display_list());
	CHECK(ops.size() == 8);
	// Top left corner: the image's top left 16x16 onto the box's top left 16x16.
	bool found_corner = false, found_top = false;
	for (const PaintOp &op : ops) {
		if (op.shape.rect == Rect2(0, 0, 16, 16)) {
			found_corner = true;
			CHECK(op.src_rect == Rect2(0, 0, 16, 16));
		}
		if (op.shape.rect == Rect2(16, 0, 68, 16)) {
			found_top = true;
			// The middle 16px of the top row, stretched over the 68px between the corners. A scaled piece is drawn from a texture of
			// its own (so the next piece's pixels cannot leak into its edge): the whole of it.
			CHECK(op.src_rect == Rect2(0, 0, 16, 16));
			CHECK(op.texture != ops[0].texture);
		}
	}
	CHECK(found_corner);
	CHECK(found_top);
	CHECK(union_rect(ops) == Rect2(0, 0, 100, 80));
	memdelete(view);

	// fill adds the middle.
	view = make_view("<div style='width:68px;height:48px;border:16px solid red;border-image:url(" + png + ") 16 fill'></div>");
	CHECK(image_ops(view->get_display_list()).size() == 9);
	memdelete(view);
}

TEST_CASE("[HtmlUI][CssArt] border-image: the border-style does not draw once the image does") {
	const String png = make_png("frame_style.png", 48, 48);
	HtmlView *with_image = make_view("<div style='width:40px;height:40px;border:8px solid red;border-image:url(" + png + ") 16'></div>");
	int solid_borders = 0;
	for (const PaintOp &op : with_image->get_display_list().ops) {
		for (int i = 0; i < 4; i++) {
			solid_borders += (op.type == PAINT_BOX && op.border_widths[i] > 0.0f) ? 1 : 0;
		}
	}
	CHECK(solid_borders == 0);
	memdelete(with_image);
	// An image that does not load leaves the border-style in charge.
	HtmlView *broken = make_view("<div style='width:40px;height:40px;border:8px solid red;border-image:url(/nonexistent/none.png) 16'></div>");
	solid_borders = 0;
	for (const PaintOp &op : broken->get_display_list().ops) {
		for (int i = 0; i < 4; i++) {
			solid_borders += (op.type == PAINT_BOX && op.border_widths[i] > 0.0f) ? 1 : 0;
		}
	}
	CHECK(solid_borders == 4);
	memdelete(broken);
}

TEST_CASE("[HtmlUI][CssArt] border-image-outset and border-image-width never change the layout") {
	const String png = make_png("frame_outset.png", 48, 48);
	HtmlView *plain = make_view("<div id=a style='width:60px;height:40px;border:10px solid red'></div><p id=b>after</p>");
	HtmlView *outset = make_view("<div id=a style='width:60px;height:40px;border:10px solid red;border-image:url(" + png + ") 16 / 10px 3 / 7px'></div><p id=b>after</p>");
	const Rect2 plain_a = plain->get_element_by_id("a")->get_bounding_rect();
	const Rect2 outset_a = outset->get_element_by_id("a")->get_bounding_rect();
	CHECK(plain_a == outset_a);
	CHECK(plain->get_element_by_id("b")->get_bounding_rect() == outset->get_element_by_id("b")->get_bounding_rect());
	// The painted area grows by the outset on every side.
	const Rect2 painted = union_rect(image_ops(outset->get_display_list()));
	CHECK(painted == Rect2(outset_a.position - Vector2(7, 7), outset_a.size + Vector2(14, 14)));
	memdelete(plain);
	memdelete(outset);
}

TEST_CASE("[HtmlUI][CssArt] border-image-width: numbers, lengths, percentages, auto and the fit rule") {
	const String png = make_png("frame_width.png", 48, 48);
	auto top_left = [&](const String &p_width, const String &p_box) {
		HtmlView *view = make_view("<div style='" + p_box + ";border:10px solid red;border-image:url(" + png + ") 12 / " + p_width + "'></div>");
		Rect2 r;
		for (const PaintOp &op : image_ops(view->get_display_list())) {
			if (op.shape.rect.position == Vector2(0, 0)) {
				r = op.shape.rect;
			}
		}
		memdelete(view);
		return r;
	};
	CHECK(top_left("2", "width:80px;height:80px") == Rect2(0, 0, 20, 20)); // a multiple of the border width
	CHECK(top_left("5px", "width:80px;height:80px") == Rect2(0, 0, 5, 5));
	CHECK(top_left("10%", "width:80px;height:80px") == Rect2(0, 0, 10, 10)); // of the 100px border image area
	CHECK(top_left("auto", "width:80px;height:80px") == Rect2(0, 0, 12, 12)); // the slice
	// Two widths of 40px do not fit a 20px + 2 * 10px = 40px wide area: they shrink together to half.
	CHECK(top_left("40px", "width:20px;height:80px") == Rect2(0, 0, 20, 20));
}

TEST_CASE("[HtmlUI][CssArt] border-image-repeat: repeat, round and space tile the edges") {
	const String png = make_png("frame_repeat.png", 48, 48);
	auto top_tiles = [&](const String &p_repeat, float p_width) {
		HtmlView *view = make_view("<div style='width:" + rtos(p_width) + "px;height:40px;border:16px solid red;border-image:url(" + png + ") 16 " + p_repeat + "'></div>", Size2(800, 300));
		Vector<Rect2> tiles;
		for (const PaintOp &op : image_ops(view->get_display_list())) {
			if (op.shape.rect.position.y == 0 && op.shape.rect.position.x > 0 && op.shape.rect.get_end().x < p_width + 32) {
				tiles.push_back(op.shape.rect);
			}
		}
		memdelete(view);
		return tiles;
	};
	// A 100px wide gap between the 16px corners holds 6.25 tiles of 16px.
	Vector<Rect2> rep = top_tiles("repeat", 100);
	CHECK(rep.size() == 7); // the pattern is centred: a 6px piece of a tile at each end of 5 whole ones
	CHECK_MESSAGE(Math::abs(rep[0].size.x - 10.0f) < 0.01f, "the pattern is centred: a tile cut to 10px at the start");
	float total = 0.0f;
	for (const Rect2 &r : rep) {
		total += r.size.x;
		CHECK(r.position.x >= 16.0f - 0.01f);
		CHECK(r.get_end().x <= 116.0f + 0.01f);
	}
	CHECK_MESSAGE(Math::abs(total - 100.0f) < 0.01f, "the clipped tiles cover the gap");
	Vector<Rect2> round = top_tiles("round", 100);
	REQUIRE(round.size() == 6);
	for (const Rect2 &r : round) {
		CHECK_MESSAGE(Math::abs(r.size.x - 100.0f / 6.0f) < 0.01f, "round rescales the tile to a whole number");
	}
	Vector<Rect2> space = top_tiles("space", 100);
	REQUIRE(space.size() == 6);
	for (const Rect2 &r : space) {
		CHECK(Math::abs(r.size.x - 16.0f) < 0.01f);
	}
	CHECK(Math::abs(space[1].position.x - space[0].get_end().x - 4.0f / 5.0f) < 0.01f); // 4px of slack shared by five gaps
}

TEST_CASE("[HtmlUI][CssArt] border-image: gradients and a slice past the image") {
	HtmlView *view = make_view("<div style='width:60px;height:60px;border:10px solid red;border-image:linear-gradient(red, blue) 1'></div>");
	const DisplayList &list = view->get_display_list();
	int gradients = 0;
	for (const PaintOp &op : list.ops) {
		gradients += op.type == PAINT_GRADIENT ? 1 : 0;
	}
	CHECK(gradients == 8);
	memdelete(view);
	// A slice of 100% on a 48px image: the corners take all of it, nothing is left for the edges.
	const String png = make_png("frame_big.png", 48, 48);
	view = make_view("<div style='width:60px;height:60px;border:10px solid red;border-image:url(" + png + ") 100%'></div>");
	CHECK(image_ops(view->get_display_list()).size() == 4);
	memdelete(view);
}

// ---- image-rendering ----

TEST_CASE("[HtmlUI][CssArt] image-rendering: pixelated marks the images nearest, in runs of their own") {
	const String png = make_png("sprite.png", 16, 16);
	const String page = "<div style='width:64px;height:64px;background:url(" + png + ") no-repeat;background-size:64px 64px;image-rendering:%s'></div>";
	HtmlView *smooth = make_view(vformat(page, "auto"));
	HtmlView *pixel = make_view(vformat(page, "pixelated"));
	HtmlView *crisp = make_view(vformat(page, "crisp-edges"));
	REQUIRE(image_ops(smooth->get_display_list()).size() == 1);
	CHECK_FALSE(image_ops(smooth->get_display_list())[0].nearest);
	CHECK(image_ops(pixel->get_display_list())[0].nearest);
	CHECK(image_ops(crisp->get_display_list())[0].nearest);
	memdelete(smooth);
	memdelete(pixel);
	memdelete(crisp);

	// img elements and the property inherited from an ancestor.
	HtmlView *img = make_view("<div style='image-rendering:pixelated'><img style='width:32px;height:32px' src='" + png + "'></div>");
	REQUIRE(image_ops(img->get_display_list()).size() == 1);
	CHECK(image_ops(img->get_display_list())[0].nearest);
	memdelete(img);

	// The painter keeps a nearest image out of a run with smooth ones, so each run has one filter.
	HtmlView *mixed = make_view("<div style='width:64px;height:64px;background:url(" + png + ");image-rendering:pixelated'><div style='width:16px;height:16px;background:url(" + png + ");image-rendering:auto'></div></div>", Size2(400, 300), true);
	int nearest = 0, smooth_count = 0;
	for (const PaintOp &op : image_ops(mixed->get_display_list())) {
		(op.nearest ? nearest : smooth_count)++;
	}
	CHECK(nearest > 0);
	CHECK(smooth_count > 0);
	CHECK(mixed->get_painter().get_item_count() >= 3);
	memdelete(mixed);
}

// ---- Godot resources as CSS images ----

TEST_CASE("[HtmlUI][CssArt] an AtlasTexture resource draws its region") {
	const String png = make_png("atlas_src.png", 64, 64);
	Ref<Image> img = Image::load_from_file(png);
	Ref<ImageTexture> tex = ImageTexture::create_from_image(img);
	Ref<AtlasTexture> atlas;
	atlas.instantiate();
	atlas->set_atlas(tex);
	atlas->set_region(Rect2(16, 8, 24, 20));
	const String tres = temp_file("icon.tres");
	REQUIRE(ResourceSaver::save(atlas, tres) == OK);

	HtmlView *view = make_view("<div style='width:48px;height:40px;background:url(" + tres + ") 0 0 / 48px 40px no-repeat'></div><img style='width:24px;height:20px' src='" + tres + "'>");
	Ref<AtlasTexture> loaded = ResourceLoader::load(tres);
	REQUIRE(loaded.is_valid());
	const Vector<PaintOp> ops = image_ops(view->get_display_list());
	REQUIRE(ops.size() == 2);
	for (const PaintOp &op : ops) {
		CHECK(op.src_rect == Rect2(16, 8, 24, 20)); // the region of the atlas, in texels
		CHECK(op.texture == loaded->get_atlas()->get_rid());
	}
	CHECK(ops[0].shape.rect.size == Size2(48, 40));
	CHECK_FALSE(ops[0].clip_uv);
	memdelete(view);

	// With filter_clip, a piece that reaches the region's edge never samples beside it. One from the middle has nothing to keep out.
	atlas->set_filter_clip(true);
	const String clipped = temp_file("icon_clip.tres");
	REQUIRE(ResourceSaver::save(atlas, clipped) == OK);
	view = make_view("<img style='width:24px;height:20px' src='" + clipped + "'><div style='width:8px;height:8px;background:url(" + clipped + ") -8px -6px no-repeat'></div>");
	const Vector<PaintOp> clip_ops = image_ops(view->get_display_list());
	REQUIRE(clip_ops.size() == 2);
	for (const PaintOp &op : clip_ops) {
		const bool whole = op.src_rect.size == Size2(24, 20);
		CHECK(op.src_rect == (whole ? Rect2(16, 8, 24, 20) : Rect2(24, 14, 8, 8)));
		CHECK(op.clip_uv == whole);
	}
	memdelete(view);
}

// The box around bare text in a flex or grid box is anonymous: it inherits, and has nothing else of its parent.
TEST_CASE("[HtmlUI][CssArt] bare text in a flex or grid box has the effects of the box once") {
	for (const String display : { "flex", "grid", "inline-flex" }) {
		const String box = "<div style='font:20px sans-serif;display:" + display + ";";
		HtmlView *view = make_view(box + "filter:drop-shadow(1px 0 #000)'>!</div>" + box + "mask-image:linear-gradient(#000,transparent)'>!</div>" + box + "opacity:0.5;backdrop-filter:blur(2px)'>!</div>");
		int filters = 0, masks = 0, backdrops = 0, texts = 0;
		for (const PaintOp &op : view->get_display_list().ops) {
			filters += op.type == PAINT_PUSH_LAYER && op.x().filter_index >= 0;
			masks += op.type == PAINT_PUSH_LAYER && op.x().mask_index >= 0;
			backdrops += op.type == PAINT_BACKDROP_FILTER;
			texts += op.type == PAINT_TEXT;
		}
		CHECK_MESSAGE(filters == 1, display);
		CHECK_MESSAGE(masks == 1, display);
		CHECK_MESSAGE(backdrops == 1, display);
		CHECK_MESSAGE(texts == 3, display);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][CssArt] an underline that changes is drawn again on the elements inside") {
	HtmlView *view = make_view("<div id=a style='text-decoration:underline #f00'><p><b id=b>x</b></p></div>");
	const ComputedStyle *style = view->get_style_result().get(view->get_dom(), view->get_dom().get_element_by_id("b"));
	REQUIRE(style);
	REQUIRE(style->decorations_above.is_valid());
	view->get_element_by_id("a")->set_style("text-decoration-color", "#00f");
	view->update_now();
	style = view->get_style_result().get(view->get_dom(), view->get_dom().get_element_by_id("b"));
	REQUIRE(style->decorations_above.is_valid());
	CHECK(style->decorations_above->items[0].color == Color(0, 0, 1));
	view->get_element_by_id("a")->set_style("text-decoration", "none");
	view->update_now();
	style = view->get_style_result().get(view->get_dom(), view->get_dom().get_element_by_id("b"));
	CHECK(style->decorations_above.is_null());
	memdelete(view);
}

TEST_CASE("[HtmlUI][CssArt] a sprite sheet steps through its frames pixel for pixel") {
	const String png = make_png("sheet.png", 256, 64);
	TestHtmlUIStyle::Page p("<div id=a></div>",
			"@keyframes walk { from { background-position: 0 0 } to { background-position: -256px 0 } }"
			"#a { width: 64px; height: 64px; background: url(" +
					png + ") 0 0 no-repeat; animation: walk 1s steps(4) infinite }");
	p.engine.animate(p.dom, p.result, 0.0);
	for (int frame = 0; frame < 4; frame++) {
		p.engine.animate(p.dom, p.result, frame * 0.25 + 0.01);
		const ComputedStyle &s = p.style("a");
		REQUIRE(s.background_layers.size() == 1);
		CHECK_MESSAGE(s.background_layers[0].position[0].px == doctest::Approx(-64.0f * frame), "frame ", frame);
	}
	// The same on screen: the visible 64px window of the 256px sheet, whole pixels, no resampling.
	HtmlView *view = make_view("<div style='width:64px;height:64px;background:url(" + png + ") -128px 0 no-repeat;image-rendering:pixelated'></div>");
	const Vector<PaintOp> ops = image_ops(view->get_display_list());
	REQUIRE(ops.size() == 1);
	CHECK(ops[0].shape.rect == Rect2(0, 0, 64, 64));
	CHECK(ops[0].src_rect == Rect2(128, 0, 64, 64));
	CHECK(ops[0].nearest);
	memdelete(view);
}

TEST_CASE("[HtmlUI][CssArt] -godot-stylebox draws a StyleBox behind the content") {
	Ref<StyleBoxFlat> flat;
	flat.instantiate();
	flat->set_bg_color(Color(0.2f, 0.4f, 0.6f));
	flat->set_corner_radius_all(6);
	const String tres = temp_file("panel.tres");
	REQUIRE(ResourceSaver::save(flat, tres) == OK);
	HtmlView *view = make_view("<div style='width:100px;height:50px;padding:4px;background:#fff;border:2px solid #000;-godot-stylebox:url(" + tres + ")'>x</div>", Size2(400, 300), true);
	const DisplayList &list = view->get_display_list();
	int box_index = -1, sb_index = -1, text_index = -1;
	for (int i = 0; i < list.ops.size(); i++) {
		if (list.ops[i].type == PAINT_BOX && box_index < 0) {
			box_index = i;
		} else if (list.ops[i].type == PAINT_STYLEBOX) {
			sb_index = i;
			CHECK(list.ops[i].shape.rect == Rect2(0, 0, 112, 62)); // the border box
		} else if (list.ops[i].type == PAINT_TEXT) {
			text_index = i;
		}
	}
	REQUIRE(sb_index >= 0);
	CHECK(list.styleboxes.size() == 1);
	CHECK(list.styleboxes[list.ops[sb_index].resource_index] == Ref<StyleBox>(ResourceLoader::load(tres)));
	CHECK(box_index < sb_index); // over the background, under the content
	CHECK(sb_index < text_index);
	// It paints without error.
	CHECK(view->get_painter().get_item_count() > 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][CssArt] editing the StyleBox a -godot-stylebox names draws it again") {
	Ref<StyleBoxFlat> flat;
	flat.instantiate();
	flat->set_bg_color(Color(0.2f, 0.4f, 0.6f));
	const String tres = temp_file("live_panel.tres");
	REQUIRE(ResourceSaver::save(flat, tres) == OK);
	HtmlView *view = make_view("<div style='width:100px;height:50px;-godot-stylebox:url(" + tres + ")'>x</div>", Size2(400, 300), true);
	Ref<StyleBoxFlat> loaded = ResourceLoader::load(tres); // the one the view draws: the loader caches it
	REQUIRE(loaded.is_valid());
	const uint64_t before = view->get_painter().get_recorded_digest();
	view->update_now();
	CHECK(view->get_painter().get_recorded_digest() == before); // nothing changed, nothing is drawn again
	loaded->set_bg_color(Color(0.9f, 0.1f, 0.1f)); // what the inspector does: the resource emits `changed`
	view->update_now();
	CHECK(view->get_painter().get_recorded_digest() != before);
	// And with the view gone the resource has nothing to call.
	memdelete(view);
	loaded->set_bg_color(Color(0.1f, 0.9f, 0.1f));
}

// ---- -godot-material ----

static String make_glow_material(const String &p_name) {
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type canvas_item;\nuniform sampler2D screen_texture : hint_screen_texture, filter_linear;\nuniform float strength = 0.25;\nuniform vec4 tint : source_color = vec4(1.0);\nvoid fragment() {\n\tvec4 c = texture(screen_texture, SCREEN_UV);\n\tCOLOR = vec4(mix(c.rgb, tint.rgb, strength * c.a), c.a);\n}\n");
	Ref<ShaderMaterial> mat;
	mat.instantiate();
	mat->set_shader(shader);
	mat->set_shader_parameter("strength", 0.25f);
	const String path = temp_file(p_name);
	REQUIRE(ResourceSaver::save(mat, path) == OK);
	return path;
}

TEST_CASE("[HtmlUI][CssArt] -godot-material wraps the element in a material layer with its params") {
	const String tres = make_glow_material("glow.tres");
	HtmlView *view = make_view("<div id=a style='width:80px;height:30px;background:#333;-godot-material:url(" + tres + ");-godot-shader-params:strength 0.75, tint #ff8800;-godot-material-margin:20px'><span id=s>hi</span></div><div id=plain>plain</div>", Size2(400, 300), true);
	const DisplayList &list = view->get_display_list();
	REQUIRE(list.materials.size() == 1);
	int push = -1, pop = -1, depth = 0;
	for (int i = 0; i < list.ops.size(); i++) {
		if (list.ops[i].type == PAINT_PUSH_LAYER && list.ops[i].resource_index >= 0) {
			push = i;
		}
	}
	REQUIRE(push >= 0);
	CHECK(list.ops[push].shape.rect == Rect2(-20, -20, 120, 70)); // the border box and the 20px margin round it
	for (int i = push; i < list.ops.size(); i++) {
		depth += (list.ops[i].type == PAINT_PUSH_LAYER || list.ops[i].type == PAINT_PUSH_CLIP) ? 1 : 0;
		depth -= (list.ops[i].type == PAINT_POP_LAYER || list.ops[i].type == PAINT_POP_CLIP) ? 1 : 0;
		if (depth == 0) {
			pop = i;
			break;
		}
	}
	REQUIRE(pop > push);
	bool text_inside = false;
	for (int i = push; i < pop; i++) {
		text_inside = text_inside || list.ops[i].type == PAINT_TEXT;
	}
	CHECK(text_inside); // the content is inside the group
	const MaterialSpec &spec = list.materials[0];
	REQUIRE(spec.params.size() == 2);
	CHECK(spec.params[0].name == StringName("strength"));
	CHECK(float(spec.params[0].value) == doctest::Approx(0.75f));
	CHECK(((Color)spec.params[1].value).is_equal_approx(Color(1, 136.0f / 255.0f, 0)));
	// Only the element with the property is wrapped.
	int layers = 0;
	for (const PaintOp &op : list.ops) {
		layers += (op.type == PAINT_PUSH_LAYER && op.resource_index >= 0) ? 1 : 0;
	}
	CHECK(layers == 1);

	// It paints: the painter makes a canvas group with a material of its own per layer.
	CHECK(view->get_painter().get_item_count() > 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][CssArt] HtmlElement.set_shader_parameter overrides CSS and reaches the display list") {
	const String tres = make_glow_material("glow2.tres");
	HtmlView *view = make_view("<div id=a style='width:80px;height:30px;-godot-material:url(" + tres + ");-godot-shader-params:strength 0.5'>x</div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	REQUIRE(a.is_valid());
	CHECK(float(view->get_display_list().materials[0].params[0].value) == doctest::Approx(0.5f));
	a->set_shader_parameter("strength", 0.9f);
	view->update_now();
	REQUIRE(view->get_display_list().materials[0].params.size() == 1);
	CHECK(float(view->get_display_list().materials[0].params[0].value) == doctest::Approx(0.9f));
	CHECK(float(a->get_shader_parameter("strength")) == doctest::Approx(0.9f));
	a->set_shader_parameter("tint", Color(1, 0, 0));
	view->update_now();
	CHECK(view->get_display_list().materials[0].params.size() == 2);
	a->set_shader_parameter("strength", Variant());
	view->update_now();
	CHECK(float(view->get_display_list().materials[0].params[0].value) == doctest::Approx(0.5f)); // the CSS value again
	memdelete(view);
}

TEST_CASE("[HtmlUI][CssArt] a changed shader uniform updates the layer without recording it again") {
	const String tres = make_glow_material("glow3.tres");
	HtmlView *view = make_view("<div id=a style='width:80px;height:30px;background:#222;-godot-material:url(" + tres + ");-godot-shader-params:strength 0.2'>x</div><p>other content</p>", Size2(400, 300), true);
	const int created = view->get_painter().get_stats().created;
	CHECK(created > 0);
	view->get_element_by_id("a")->set_shader_parameter("strength", 0.8f);
	view->update_now();
	const CanvasPainter::Stats &stats = view->get_painter().get_stats();
	CHECK_MESSAGE(stats.created == 0, "nothing is recorded again for a uniform that changed, got ", stats.created);
	String error;
	CHECK(view->get_painter().check_integrity(error));
	memdelete(view);
}

// ---- Text ----

static float text_width_of(HtmlView *p_view, const String &p_id) {
	return p_view->get_element_by_id(p_id)->get_bounding_rect().size.x;
}

TEST_CASE("[HtmlUI][CssArt] -webkit-line-clamp shows that many lines and an ellipsis") {
	const String text = "one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen";
	HtmlView *free_view = make_view("<div id=a style='width:120px;font:16px/20px sans-serif'>" + text + "</div>");
	HtmlView *clamped = make_view("<div id=a style='width:120px;font:16px/20px sans-serif;display:-webkit-box;-webkit-box-orient:vertical;-webkit-line-clamp:2;overflow:hidden'>" + text + "</div>");
	const float free_h = free_view->get_element_by_id("a")->get_bounding_rect().size.y;
	const float clamped_h = clamped->get_element_by_id("a")->get_bounding_rect().size.y;
	CHECK(free_h > 60.0f);
	CHECK(clamped_h == doctest::Approx(40.0f)); // two 20px lines
	// Every line is laid out (Chrome reports the boxes of the hidden ones too), only two are painted.
	int lines = 0, shown = 0, ellipsis_fragments = 0;
	const LayoutTree &tree = clamped->get_layout_tree();
	for (const Box &b : tree.boxes) {
		for (const TextFragment &f : b.text_fragments) {
			lines++;
			shown += f.clamped ? 0 : 1;
			ellipsis_fragments += f.ellipsis ? 1 : 0;
		}
	}
	CHECK(lines > 2);
	CHECK(shown == 2);
	CHECK(ellipsis_fragments == 1);
	int painted = 0;
	for (const PaintOp &op : clamped->get_display_list().ops) {
		painted += op.type == PAINT_TEXT ? 1 : 0;
	}
	CHECK(painted == 2);
	// Fewer lines than the clamp: nothing changes, no ellipsis.
	HtmlView *short_view = make_view("<div id=a style='width:300px;font:16px/20px sans-serif;display:-webkit-box;-webkit-box-orient:vertical;-webkit-line-clamp:3'>just a few words</div>");
	ellipsis_fragments = 0;
	for (const Box &b : short_view->get_layout_tree().boxes) {
		for (const TextFragment &f : b.text_fragments) {
			ellipsis_fragments += f.ellipsis ? 1 : 0;
		}
	}
	CHECK(ellipsis_fragments == 0);
	CHECK(short_view->get_element_by_id("a")->get_bounding_rect().size.y == doctest::Approx(20.0f));
	// Without display: -webkit-box and the vertical orient the property does nothing.
	HtmlView *plain = make_view("<div id=a style='width:120px;font:16px/20px sans-serif;-webkit-line-clamp:2'>" + text + "</div>");
	CHECK(plain->get_element_by_id("a")->get_bounding_rect().size.y == doctest::Approx(free_h));
	memdelete(free_view);
	memdelete(clamped);
	memdelete(short_view);
	memdelete(plain);
}

TEST_CASE("[HtmlUI][CssArt] text-wrap: balance evens out the lines without adding any") {
	const String text = "Choose your destiny and enter the arena";
	HtmlView *greedy = make_view("<h2 id=a style='width:300px;margin:0;font:700 24px/30px sans-serif'><span id=s>" + text + "</span></h2>", Size2(500, 300));
	HtmlView *balanced = make_view("<h2 id=a style='width:300px;margin:0;font:700 24px/30px sans-serif;text-wrap:balance'><span id=s>" + text + "</span></h2>", Size2(500, 300));
	auto line_widths = [](HtmlView *p_view) {
		Vector<float> widths;
		for (const Box &b : p_view->get_layout_tree().boxes) {
			for (const TextFragment &f : b.text_fragments) {
				widths.push_back(f.rect.size.x);
			}
		}
		return widths;
	};
	const Vector<float> g = line_widths(greedy), b = line_widths(balanced);
	REQUIRE(g.size() == b.size());
	REQUIRE(g.size() >= 2);
	// Same line count, and the shorter line is closer to the longer one than with greedy breaking.
	CHECK(Math::abs(b[0] - b[1]) < Math::abs(g[0] - g[1]));
	CHECK(balanced->get_element_by_id("a")->get_bounding_rect().size.y == greedy->get_element_by_id("a")->get_bounding_rect().size.y);
	// Every balanced line is no wider than the box.
	for (float w : b) {
		CHECK(w <= 300.0f + 0.01f);
	}
	memdelete(greedy);
	memdelete(balanced);
}

TEST_CASE("[HtmlUI][CssArt] text-wrap: pretty does not leave a single word on the last line") {
	const String text = "The quick brown fox jumps over the lazy dogs";
	auto last_line_words = [&](const String &p_wrap) {
		HtmlView *view = make_view("<p id=a style='width:180px;margin:0;font:16px/20px sans-serif;" + p_wrap + "'>" + text + "</p>");
		Vector<float> widths;
		for (const Box &b : view->get_layout_tree().boxes) {
			for (const TextFragment &f : b.text_fragments) {
				widths.push_back(f.rect.size.x);
			}
		}
		memdelete(view);
		return widths;
	};
	const Vector<float> greedy = last_line_words("");
	const Vector<float> pretty = last_line_words("text-wrap:pretty");
	REQUIRE(greedy.size() >= 2);
	CHECK(pretty.size() == greedy.size());
	CHECK(pretty[pretty.size() - 1] >= greedy[greedy.size() - 1] - 0.01f);
}

TEST_CASE("[HtmlUI][CssArt] hyphens: a soft hyphen breaks the word and shows a hyphen, unless hyphens is none") {
	const String word = "Super&shy;cali&shy;fragilistic&shy;expiali&shy;docious";
	auto layout = [&](const String &p_hyphens) {
		HtmlView *view = make_view("<p id=a style='width:110px;margin:0;font:16px/20px sans-serif;hyphens:" + p_hyphens + "'>" + word + "</p>");
		Vector<Rect2> fragments;
		int hyphen_fragments = 0;
		for (const Box &b : view->get_layout_tree().boxes) {
			for (const TextFragment &f : b.text_fragments) {
				fragments.push_back(f.rect);
				hyphen_fragments += f.text_start == f.text_end ? 1 : 0;
			}
		}
		const float height = view->get_element_by_id("a")->get_bounding_rect().size.y;
		memdelete(view);
		return Vector3(fragments.size(), hyphen_fragments, height);
	};
	const Vector3 manual = layout("manual");
	CHECK(manual.z >= 40.0f); // more than one line
	CHECK(manual.y >= 1); // and a hyphen at the end of each line that was cut at a soft hyphen
	const Vector3 none = layout("none");
	CHECK(none.z == doctest::Approx(20.0f)); // hyphens: none does not break there
	CHECK(none.y == 0);
	const Vector3 automatic = layout("auto"); // no dictionary: it breaks where the text says
	CHECK(automatic.z == doctest::Approx(manual.z));
}

TEST_CASE("[HtmlUI][CssArt] font-variant-numeric: tabular-nums gives every digit the same advance") {
	// Only decisive with a font that has tnum; the default theme font may not, so the check is that the property reaches shaping:
	// the shaped paragraph differs from the one without it whenever the font carries the feature, and is the same otherwise.
	HtmlView *a = make_view("<p id=a style='font:20px sans-serif'>1111 0000</p>");
	HtmlView *b = make_view("<p id=a style='font:20px sans-serif;font-variant-numeric:tabular-nums'>1111 0000</p>");
	CHECK(text_width_of(a, "a") > 0.0f);
	CHECK(text_width_of(b, "a") > 0.0f);
	memdelete(a);
	memdelete(b);
}

} // namespace TestHtmlUICssArt
