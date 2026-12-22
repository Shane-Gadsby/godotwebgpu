/**************************************************************************/
/*  test_html_ui_media233.h                                               */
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
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#ifdef TOOLS_ENABLED
#include "modules/html_ui/editor/html_ui_export_plugin.h"
#endif
#include "modules/html_ui/layout/image_source.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/svg_raster.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 233: what is left of task 188 (media, SVG and environment): the image source an <img> shows (srcset, sizes, <picture>),
// image-set() in the places that take an image, SVG presentation properties, and the video controls. Sizes are Chrome 159's.

namespace TestHtmlUIMedia233 {

using namespace HtmlUI;

static MediaEnvironment env_of(float p_width, float p_dpr) {
	MediaEnvironment env;
	env.viewport_size = Vector2(p_width, 600);
	env.device_pixel_ratio = p_dpr;
	return env;
}

static ImageSource pick(const String &p_html, float p_width, float p_dpr) {
	Dom dom;
	html_parse_document(p_html, dom);
	const MediaEnvironment env = env_of(p_width, p_dpr);
	return select_image_source(dom, dom.get_element_by_id(StringName("t")), &env);
}

TEST_CASE("[HtmlUI][Media233] srcset: x descriptors pick the smallest density at or over the ratio, else the largest") {
	const String set = "<img id=t srcset='a.png 1x, b.png 2x, c.png 4x'>";
	CHECK(pick(set, 800, 1.0f).url == "a.png");
	CHECK(pick(set, 800, 1.5f).url == "b.png");
	CHECK(pick(set, 800, 2.0f).url == "b.png");
	CHECK(pick(set, 800, 3.0f).url == "c.png");
	CHECK(pick(set, 800, 8.0f).url == "c.png");
	CHECK(pick(set, 800, 2.0f).density == 2.0f);
	// No descriptor is 1x; src joins as 1x when the srcset has none.
	CHECK(pick("<img id=t srcset='a.png, b.png 2x'>", 800, 1.0f).url == "a.png");
	CHECK(pick("<img id=t src=s.png srcset='b.png 2x'>", 800, 1.0f).url == "s.png");
	CHECK(pick("<img id=t src=s.png srcset='b.png 2x'>", 800, 2.0f).url == "b.png");
	// An invalid candidate is dropped, and with nothing left src is what shows.
	CHECK(pick("<img id=t src=s.png srcset='a.png 1x 100w'>", 800, 1.0f).url == "s.png");
	CHECK(pick("<img id=t src=s.png srcset=''>", 800, 1.0f).url == "s.png");
	CHECK(pick("<img id=t src=s.png>", 800, 3.0f).density == 1.0f);
}

TEST_CASE("[HtmlUI][Media233] srcset: w descriptors take their density from sizes") {
	const String set = "<img id=t srcset='a.png 100w, b.png 200w' sizes='100px'>";
	CHECK(pick(set, 800, 1.0f).url == "a.png");
	CHECK(pick(set, 800, 1.0f).density == 1.0f);
	CHECK(pick(set, 800, 1.5f).url == "b.png");
	CHECK(pick(set, 800, 2.0f).density == 2.0f);
	// No sizes is 100vw: 800 px wide, every candidate under 1x, the largest wins and its density is 200/800.
	const ImageSource wide = pick("<img id=t srcset='a.png 100w, b.png 200w'>", 800, 1.0f);
	CHECK(wide.url == "b.png");
	CHECK(wide.density == doctest::Approx(0.25f));
	// The first matching media condition gives the size; calc() and em work.
	const String cond = "<img id=t srcset='a.png 100w, b.png 200w' sizes='(min-width: 500px) 300px, 50vw'>";
	CHECK(pick(cond, 800, 1.0f).density == doctest::Approx(200.0f / 300.0f));
	CHECK(pick(cond, 400, 1.0f).density == doctest::Approx(1.0f));
	CHECK(pick("<img id=t srcset='a.png 100w, b.png 200w' sizes='calc(50vw - 10px)'>", 400, 1.0f).density == doctest::Approx(200.0f / 190.0f));
	CHECK(pick("<img id=t srcset='a.png 100w, b.png 200w' sizes='(max-width: 600px) 40em, 20px'>", 400, 1.0f).density == doctest::Approx(200.0f / 640.0f));
	// A mixed list keeps the density candidates.
	CHECK(pick("<img id=t src=s.png srcset='a.png 100w, b.png 2x'>", 800, 1.0f).url == "b.png");
}

TEST_CASE("[HtmlUI][Media233] <picture>: the first source whose media and type match, else the img") {
	const String pic = "<picture><source media='(min-width: 500px)' srcset='wide.png'><source srcset='narrow.png 2x'><img id=t src=s.png></picture>";
	CHECK(pick(pic, 800, 1.0f).url == "wide.png");
	CHECK(pick(pic, 400, 1.0f).url == "narrow.png");
	CHECK(pick(pic, 400, 1.0f).density == 2.0f);
	CHECK(pick("<picture><source type='image/nonsense' srcset='x.png'><img id=t src=s.png></picture>", 800, 1.0f).url == "s.png");
	CHECK(pick("<picture><source type='image/png' srcset='x.png'><img id=t src=s.png></picture>", 800, 1.0f).url == "x.png");
	CHECK(pick("<picture><source srcset=''><img id=t src=s.png></picture>", 800, 1.0f).url == "s.png");
}

static String b64(const Vector<uint8_t> &p_bytes) {
	return CryptoCore::b64_encode_str(p_bytes.ptr(), p_bytes.size());
}

static void write_png(const String &p_path, int p_size) {
	TestHtmlUIUserDir::ensure();
	Ref<Image> img = Image::create_empty(p_size, p_size, false, Image::FORMAT_RGBA8);
	img->fill(Color(0.2f, 0.6f, 0.9f));
	REQUIRE(img->save_png(p_path) == OK);
}

static Rect2 border_rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return p_view->get_layout_tree().boxes[p_view->get_layout_tree().node_to_box[e->get_node()]].border_rect;
}

TEST_CASE("[HtmlUI][Media233] an img with srcset is as big as its file over the density, and follows the device ratio and the width") {
	write_png("user://m233_24.png", 24);
	write_png("user://m233_48.png", 48);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	view->set_raster_scale(1.0f);
	view->load_html_string("<body style='margin:0'><img id=x srcset='user://m233_24.png 1x, user://m233_48.png 2x'>"
						   "<img id=w srcset='user://m233_24.png 100w, user://m233_48.png 200w' sizes='(min-width: 500px) 300px, 50vw'></body>");
	view->update_now();
	CHECK(border_rect_of(view, "x").size == Size2(24, 24));
	CHECK(border_rect_of(view, "w").size.x == doctest::Approx(72.0f)); // 48 px at 200/300
	view->set_raster_scale(2.0f);
	view->update_now();
	CHECK(border_rect_of(view, "x").size == Size2(24, 24)); // the 48 px file at 2x
	view->set_raster_scale(1.0f);
	view->set_size(Size2(400, 600));
	view->update_now();
	CHECK(border_rect_of(view, "w").size.x == doctest::Approx(48.0f)); // 50vw is 200: 48 px at 200/200
	memdelete(view);
}

// The boxes of a view that are replaced images made for content or a list marker, in tree order, as their border rectangles.
static Vector<Rect2> generated_images(HtmlView *p_view) {
	Vector<Rect2> out;
	for (const Box &b : p_view->get_layout_tree().boxes) {
		if (b.type == BOX_REPLACED && b.style && !b.style->generated_image_url.is_empty()) {
			out.push_back(b.border_rect);
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][Media233] content: url() and image-set() make an inline image of the file's size over its density") {
	write_png("user://m233_24.png", 24);
	write_png("user://m233_48.png", 48);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(2.0f);
	view->load_html_string("<style>.a::before{content:url(user://m233_24.png)} .b::before{content:image-set(url(user://m233_24.png) 1x, url(user://m233_48.png) 2x) 'x' url(user://m233_24.png)} .c::before{content:url(user://m233_missing.png)}</style>"
						   "<p class=a>one</p><p class=b>two</p><p class=c>three</p>");
	view->update_now();
	const Vector<Rect2> images = generated_images(view);
	REQUIRE(images.size() == 3); // the missing file makes nothing
	CHECK(images[0].size == Size2(24, 24));
	CHECK(images[1].size == Size2(24, 24)); // 48 px at 2x
	CHECK(images[2].size == Size2(24, 24));
	CHECK(images[2].position.x > images[1].position.x + 24.0f); // after the text between them
	view->set_raster_scale(1.0f);
	view->update_now();
	const Vector<Rect2> at_one = generated_images(view);
	REQUIRE(at_one.size() == 3);
	CHECK(at_one[1].size == Size2(24, 24)); // the 1x file
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media233] a list-style-image is the marker, 7 px from the text, and a missing one leaves the bullet") {
	write_png("user://m233_24.png", 24);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(1.0f);
	view->load_html_string("<body style='margin:0'><ul style='margin:0;padding:0 0 0 40px'><li id=a style='list-style-image:url(user://m233_24.png)'>one</li><li id=b style='list-style-image:url(user://m233_missing.png)'>two</li>"
						   "<li id=c style='list-style: url(user://m233_24.png) inside'>three</li></ul></body>");
	view->update_now();
	const Vector<Rect2> images = generated_images(view);
	REQUIRE(images.size() == 2);
	CHECK(images[0].size == Size2(24, 24));
	CHECK(images[0].position.x + 24.0f + 7.0f == doctest::Approx(40.0f)); // outside: the marker ends 7 px before the item
	CHECK(images[1].position.x == doctest::Approx(40.0f)); // inside: the first thing in the item
	// The first line holds the image above its baseline: the item is as tall as the image.
	CHECK(border_rect_of(view, "a").size.y >= 24.0f);
	// The one that did not load has the bullet's marker box.
	bool bullet = false;
	for (const Box &b : view->get_layout_tree().boxes) {
		bullet = bullet || (b.pseudo == PSEUDO_ELEMENT_MARKER && b.type == BOX_TEXT && b.text.length() > 0);
	}
	CHECK(bullet);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media233] list-style-image parses, inherits and follows the device ratio") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(2.0f);
	view->load_html_string("<ul style='list-style-image: image-set(url(a.png) 1x, url(b.png) 2x)'><li id=x>one</li></ul><ul style='list-style: url(c.png) inside'><li id=y>two</li></ul><ul style='list-style: none'><li id=z>three</li></ul>");
	view->update_now();
	CHECK(view->get_element_by_id("x")->get_computed_style("list-style-image").contains("b.png"));
	CHECK(view->get_element_by_id("y")->get_computed_style("list-style-image").contains("c.png"));
	CHECK(view->get_element_by_id("y")->get_computed_style("list-style-position") == "inside");
	CHECK(view->get_element_by_id("z")->get_computed_style("list-style-image") == "none");
	CHECK(view->get_element_by_id("z")->get_computed_style("list-style-type") == "none");
	view->set_raster_scale(1.0f);
	view->update_now();
	CHECK(view->get_element_by_id("x")->get_computed_style("list-style-image").contains("a.png"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media233] SVG presentation properties parse, inherit and come from the attribute too") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>svg{stroke-linecap:round;stroke-dasharray:4 2,6;fill-opacity:50%} .o{stroke-linejoin:bevel;stroke-dashoffset:3px;fill-rule:evenodd;stroke-miterlimit:2;stroke-opacity:.25}"
						   ".bad{stroke-linecap:triangle;stroke-miterlimit:0.5;stroke-dasharray:-1;fill-opacity:x}</style>"
						   "<svg id=s><path id=p class=o d='M0 0'/><path id=a stroke-linejoin='round' fill-rule='evenodd' d='M0 0'/><path id=b class=bad d='M0 0'/></svg>");
	view->update_now();
	auto cs = [&](const char *id, const char *prop) { return view->get_element_by_id(id)->get_computed_style(prop); };
	CHECK(cs("p", "stroke-linecap") == "round"); // inherited
	CHECK(cs("p", "stroke-dasharray") == "4, 2, 6");
	CHECK(cs("p", "fill-opacity") == "0.5");
	CHECK(cs("p", "stroke-linejoin") == "bevel");
	CHECK(cs("p", "stroke-dashoffset") == "3px");
	CHECK(cs("p", "fill-rule") == "evenodd");
	CHECK(cs("p", "stroke-miterlimit") == "2");
	CHECK(cs("p", "stroke-opacity") == "0.25");
	CHECK(cs("a", "stroke-linejoin") == "round"); // the attribute is a presentation hint
	CHECK(cs("a", "fill-rule") == "evenodd");
	CHECK(cs("b", "stroke-linecap") == "round"); // invalid values are dropped, the inherited one stays
	CHECK(cs("b", "stroke-miterlimit") == "4");
	CHECK(cs("b", "stroke-dasharray") == "4, 2, 6");
	CHECK(cs("b", "fill-opacity") == "0.5");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media233] an inline svg is written out with the cascade's SVG properties") {
	Dom dom;
	html_parse_document("<style>svg{stroke:red;stroke-linecap:round} .d{stroke-dasharray:3 1;stroke-linejoin:bevel;fill-opacity:.5;fill-rule:evenodd}</style>"
						"<svg id=s width=10 height=10><path id=p class=d d='M0 0'/><path id=q d='M1 1'/></svg>",
			dom);
	StyleEngine engine;
	CssStyleSheetData sheet;
	css_parse_stylesheet("svg{stroke:red;stroke-linecap:round} .d{stroke-dasharray:3 1;stroke-linejoin:bevel;fill-opacity:.5;fill-rule:evenodd}", sheet);
	Vector<StyleSheetEntry> sheets;
	StyleSheetEntry e;
	e.sheet = &sheet;
	sheets.push_back(e);
	engine.set_sheets(sheets);
	StyleResult result;
	engine.update(dom, result, true);
	const String text = svg_serialize_inline(dom, dom.get_element_by_id(StringName("s")), result);
	CHECK(text.contains("stroke-linecap=\"round\""));
	CHECK(text.contains("stroke-dasharray=\"3,1\""));
	CHECK(text.contains("stroke-linejoin=\"bevel\""));
	CHECK(text.contains("fill-opacity=\"0.5\""));
	CHECK(text.contains("fill-rule=\"evenodd\""));
	// The second path inherits all of it from the root and writes none of its own.
	CHECK(text.rfind("<path id=\"q\"") >= 0);
	CHECK(text.substr(text.rfind("<path id=\"q\"")).count("stroke-dasharray") == 0);
}

TEST_CASE("[HtmlUI][Media233] an inline svg carries what it refers to in other parts of the document") {
	Dom dom;
	html_parse_document("<svg id=a><defs><symbol id=sym viewBox='0 0 4 4'><path d='M0 0' fill='currentColor'/></symbol><linearGradient id=g><stop offset='0' stop-color='red'/></linearGradient><g id=grp><use href='#sym'/></g></defs></svg>"
						"<svg id=b color=blue><use href='#sym' width=4 height=4 /><rect fill='url(#g)'/><use href='#grp'/><use href='#nothing'/></svg>",
			dom);
	StyleEngine engine;
	StyleResult result;
	engine.update(dom, result, true);
	const String text = svg_serialize_inline(dom, dom.get_element_by_id(StringName("b")), result);
	const int defs = text.find("<defs>");
	REQUIRE(defs >= 0);
	CHECK(defs < text.find("<use")); // the definitions come first
	CHECK(text.count("id=\"sym\"") == 1); // once, however often it is used
	CHECK(text.contains("id=\"g\""));
	CHECK(text.contains("id=\"grp\""));
	CHECK(text.contains("fill=\"currentColor\"")); // resolved against the use that refers to it
	CHECK(text.contains("color=\"#0000ff\""));
	// What is inside the svg itself is not copied.
	CHECK(svg_serialize_inline(dom, dom.get_element_by_id(StringName("a")), result).count("id=\"sym\"") == 1);
}

static int widest_raster(HtmlView *p_view) {
	int widest = 0;
	for (const Ref<Texture2D> &t : p_view->get_display_list().textures) {
		widest = MAX(widest, t->get_width());
	}
	return widest;
}

TEST_CASE("[HtmlUI][Media233] an svg is rasterised at the size it is drawn at under an ancestor's scale") {
	const String svg = "<svg viewBox='0 0 40 30' style='display:block;width:40px;height:30px'><circle cx='14' cy='15' r='10' fill='red'/></svg>";
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(1.0f);
	view->load_html_string("<body style='margin:0'><div style='transform:scale(3);transform-origin:0 0'>" + svg + "</div></body>");
	view->update_now();
	CHECK(widest_raster(view) >= 120); // 40 px at 3x
	view->load_html_string("<body style='margin:0'>" + svg + "</body>");
	view->update_now();
	CHECK(widest_raster(view) == 40); // untouched without a transform
	view->load_html_string("<body style='margin:0'><div style='transform:scale(0.5);transform-origin:0 0'>" + svg + "</div></body>");
	view->update_now();
	CHECK(widest_raster(view) <= 20);
	view->set_raster_scale(2.0f);
	view->load_html_string("<body style='margin:0'><div style='transform:scale(2);transform-origin:0 0'>" + svg + "</div></body>");
	view->update_now();
	CHECK(widest_raster(view) >= 160); // the device scale and the transform multiply
	memdelete(view);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[HtmlUI][Media233] the export plugin finds the .svg files a document or style sheet names") {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path("user://m233_ui/icons"));
	for (const char *name : { "user://m233_ui/a.svg", "user://m233_ui/icons/b.svg", "user://m233_ui/c.svg" }) {
		Ref<FileAccess> f = FileAccess::open(name, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("<svg xmlns='http://www.w3.org/2000/svg'/>");
	}
	Vector<String> found;
	HtmlUIExportPlugin::find_svg_references("<img src=\"a.svg\"><img src='icons/b.svg#frag'> <div style=\"background:url(c.svg?v=2)\"></div> <img src=\"missing.svg\"> <img src=\"data:image/svg+xml;utf8,<svg/>\"> <img src=\"a.svg\"> <a href=\"d.svgz\">", "user://m233_ui", found);
	CHECK(found.size() == 3);
	CHECK(found.has("user://m233_ui/a.svg"));
	CHECK(found.has("user://m233_ui/icons/b.svg"));
	CHECK(found.has("user://m233_ui/c.svg"));
	found.clear();
	HtmlUIExportPlugin::find_svg_references(".x{background:url(\"../icons/b.svg\")} .y{background:url(user://m233_ui/a.svg)}", "user://m233_ui/sub", found);
	CHECK(found.size() == 2);
}
#endif

TEST_CASE("[HtmlUI][Media233] data: URLs carry SVG and raster images") {
	String mime;
	Vector<uint8_t> bytes;
	CHECK(html_ui_decode_data_url("data:image/svg+xml;utf8,%3Csvg xmlns='http://www.w3.org/2000/svg' width='10' height='6'/%3E", mime, bytes));
	CHECK(mime == "image/svg+xml");
	CHECK(String::utf8((const char *)bytes.ptr(), bytes.size()).begins_with("<svg"));
	CHECK(html_ui_decode_data_url("data:text/plain;base64,aGk=", mime, bytes));
	CHECK(bytes.size() == 2);
	CHECK_FALSE(html_ui_decode_data_url("data:nonsense", mime, bytes));
	CHECK_FALSE(html_ui_decode_data_url("https://example.org/x", mime, bytes));
	Ref<Image> png;
	png = Image::create_empty(7, 5, false, Image::FORMAT_RGBA8);
	png->fill(Color(1, 0, 0));
	const String png_url = "data:image/png;base64," + b64(png->save_png_to_buffer());
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_raster_scale(1.0f);
	view->load_html_string("<body style='margin:0'><img id=a src=\"data:image/svg+xml;utf8,%3Csvg xmlns='http://www.w3.org/2000/svg' width='30' height='20'%3E%3Crect width='30' height='20' fill='red'/%3E%3C/svg%3E\">"
						   "<img id=b src=\"data:image/svg+xml;base64," +
			b64(String("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 8 4'><path d='M0 0H8V4H0z'/></svg>").to_utf8_buffer()) + "\" style='width:16px'>"
																																	  "<img id=c src=\"" +
			png_url + "\"><div id=d style=\"width:20px;height:20px;background:url(" + png_url + ")\"></div></body>");
	view->update_now();
	CHECK(border_rect_of(view, "a").size == Size2(30, 20));
	CHECK(border_rect_of(view, "b").size == Size2(16, 8)); // the view box's ratio
	CHECK(border_rect_of(view, "c").size == Size2(7, 5));
	CHECK(widest_raster(view) >= 16); // the SVGs were rasterised
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media233] the parts of a video's controls are styled by Chrome's names, with classes and :hover after them") {
	Dom dom;
	html_parse_document("<video id=v controls></video>", dom);
	const NodeId v = dom.get_element_by_id(StringName("v"));
	const NodeId play = dom.create_internal(v, StringName("-godot-pe-media-controls-play-button"));
	const NodeId time = dom.create_internal(v, StringName("-godot-pe-media-controls-current-time-display"));
	StyleEngine engine;
	CssStyleSheetData sheet;
	css_parse_stylesheet("video::-webkit-media-controls-play-button { color: rgb(1, 2, 3) } video::-webkit-media-controls-play-button.pause { color: rgb(4, 5, 6) } video::-webkit-media-controls-current-time-display:hover { color: rgb(7, 8, 9) } video::-godot-media-nothing { color: red }", sheet);
	Vector<StyleSheetEntry> sheets;
	StyleSheetEntry e;
	e.sheet = &sheet;
	sheets.push_back(e);
	engine.set_sheets(sheets);
	StyleResult result;
	engine.update(dom, result, true);
	CHECK(result.get(dom, play)->color == Color::from_rgba8(1, 2, 3));
	CHECK(result.get(dom, time)->color != Color::from_rgba8(7, 8, 9));
	dom.set_attribute(play, StringName("class"), "pause");
	{
		Dom d2;
		html_parse_document("<video id=v controls></video>", d2);
		const NodeId p2 = d2.create_internal(d2.get_element_by_id(StringName("v")), StringName("-godot-pe-media-controls-play-button"));
		d2.set_attribute(p2, StringName("class"), "pause");
		for (const char *rule : { "video::-webkit-media-controls-play-button.pause { color: rgb(4, 5, 6) }", "video -godot-pe-media-controls-play-button.pause { color: rgb(4, 5, 6) }", "video::-webkit-media-controls-play-button[class] { color: rgb(4, 5, 6) }" }) {
			StyleEngine e2;
			CssStyleSheetData sh;
			css_parse_stylesheet(rule, sh);
			Vector<StyleSheetEntry> ss;
			StyleSheetEntry en;
			en.sheet = &sh;
			ss.push_back(en);
			e2.set_sheets(ss);
			StyleResult r2;
			e2.update(d2, r2, true);
			CHECK_MESSAGE(r2.get(d2, p2)->color == Color::from_rgba8(4, 5, 6), rule);
		}
	}
	dom.set_state(time, STATE_HOVER, true);
	engine.update(dom, result, true);
	CHECK(result.get(dom, play)->color == Color::from_rgba8(4, 5, 6)); // a full update: the selector matches
	dom.set_attribute(play, StringName("class"), "");
	engine.update(dom, result);
	dom.set_attribute(play, StringName("class"), "pause");
	engine.update(dom, result);
	CHECK(result.get(dom, play)->color == Color::from_rgba8(4, 5, 6)); // and an incremental one: the class change is seen
	CHECK(result.get(dom, time)->color == Color::from_rgba8(7, 8, 9));
	dom.set_attribute(play, StringName("class"), "");
	engine.update(dom, result);
	CHECK(result.get(dom, play)->color == Color::from_rgba8(1, 2, 3));
}

// ---- <video controls> ----

static Ref<InputEventKey> make_key_for_video(Key p_key) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(true);
	return k;
}

static Rect2 part_rect(HtmlView *p_view, const char *p_part) {
	const StringName tag = StringName(String("-godot-pe-") + p_part);
	Dom &dom = p_view->get_dom();
	for (NodeId n = 1; n < dom.size(); n++) {
		if (dom.is_alive(n) && dom.get(n).internal && dom.get(n).tag == tag) {
			HashMap<NodeId, BoxId>::ConstIterator it = p_view->get_layout_tree().node_to_box.find(n);
			if (it) {
				return p_view->get_layout_tree().boxes[it->value].border_rect;
			}
		}
	}
	return Rect2(-1, -1, -1, -1);
}

static Ref<InputEventMouseButton> video_button(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	if (p_pressed) {
		mb->set_button_mask(MouseButtonMask::LEFT);
	}
	return mb;
}

static Ref<InputEventMouseMotion> video_motion(const Vector2 &p_pos, bool p_held) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	if (p_held) {
		mm->set_button_mask(MouseButtonMask::LEFT);
	}
	return mm;
}

static void video_click(HtmlView *p_view, const Vector2 &p_pos) {
	p_view->gui_input(video_motion(p_pos, false));
	p_view->gui_input(video_button(p_pos, true));
	p_view->gui_input(video_button(p_pos, false));
}

TEST_CASE("[SceneTree][HtmlUI][Media233][Audio] a video with controls has Chrome's control bar and it works") {
	const bool own_server = !AudioServer::get_singleton();
	if (own_server) {
		AudioDriverManager::initialize(AudioDriverManager::get_driver_count() - 1);
		memnew(AudioServer)->init();
	}
	const String dir = "res://modules/html_ui/tests/pixel/art";
	REQUIRE_MESSAGE(FileAccess::exists(dir + "/controls.ogv"), "the test clip is missing");
	HtmlView *view = memnew(HtmlView);
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'><video id=v controls src='" + dir + "/controls.ogv' style='position:absolute;left:10px;top:10px;width:320px;height:180px'></video>"
																					   "<video id=n src='" +
			dir + "/controls.ogv' style='position:absolute;left:10px;top:200px;width:100px;height:60px'></video></body>");
	view->update_now();
	view->update_now();
	Ref<HtmlElement> v = view->get_element_by_id("v");
	REQUIRE(v->get_video_player() != nullptr);
	REQUIRE(v->get_video_player()->get_stream().is_valid());

	// Chrome 159's geometry for a 320x180 video (read off the real parts): the bar is 48 px of buttons and the timeline under it.
	CHECK(part_rect(view, "media-button-panel") == Rect2(10, 118, 320, 48));
	CHECK(part_rect(view, "media-controls-play-button") == Rect2(10, 118, 48, 48));
	CHECK(part_rect(view, "media-controls-volume-control-container") == Rect2(186, 118, 48, 48));
	CHECK(part_rect(view, "media-controls-mute-button") == Rect2(186, 118, 48, 48));
	CHECK(part_rect(view, "media-controls-fullscreen-button") == Rect2(234, 118, 48, 48));
	CHECK(part_rect(view, "media-overflow-button") == Rect2(282, 118, 48, 48));
	CHECK(part_rect(view, "media-controls-timeline") == Rect2(10, 166, 320, 24));
	CHECK(part_rect(view, "media-timeline-track") == Rect2(26, 166, 288, 4));
	CHECK(part_rect(view, "media-controls-panel") == Rect2(10, 10, 320, 180));
	// A video without the attribute has none of it.
	CHECK(part_rect(view, "media-controls").size.x == 320.0f); // (only the first video's)
	{
		// What the parts' classes say: a 320 px video has every control.
		Dom &dom = view->get_dom();
		for (NodeId n = 1; n < dom.size(); n++) {
			if (dom.is_alive(n) && dom.get(n).internal && dom.get(n).tag == StringName("-godot-pe-media-controls")) {
				const String *c = dom.get_attribute(n, StringName("class"));
				const bool nothing_missing = c == nullptr || c->is_empty();
				CHECK(nothing_missing); // nothing is missing from a 320 px bar
			}
		}
	}
	// The page cannot see the parts.
	CHECK(v->get_children().size() == 0);

	// Play and pause with the button, and with a click on the picture.
	CHECK(v->is_paused());
	video_click(view, Vector2(34, 142));
	CHECK_FALSE(v->is_paused());
	video_click(view, Vector2(34, 142));
	CHECK(v->is_paused());
	video_click(view, Vector2(150, 60));
	CHECK_FALSE(v->is_paused());
	video_click(view, Vector2(150, 60));
	CHECK(v->is_paused());

	// The timeline seeks where it is pressed and follows a drag, and playback resumes only if it was playing.
	const double duration = v->get_duration();
	REQUIRE(duration > 9.0);
	view->gui_input(video_button(Vector2(26 + 144, 168), true));
	CHECK(v->get_current_time() == doctest::Approx(duration * 0.5).epsilon(0.05));
	view->gui_input(video_motion(Vector2(26 + 288 * 0.9, 168), true));
	CHECK(v->get_current_time() == doctest::Approx(duration * 0.9).epsilon(0.05));
	view->gui_input(video_button(Vector2(26 + 288 * 0.9, 168), false));
	CHECK(v->is_paused());
	CHECK(part_rect(view, "media-timeline-before").size.x == doctest::Approx(288 * 0.9).epsilon(0.03)); // the bar shows it
	view->update_now();
	CHECK(part_rect(view, "media-timeline-before").size.x == doctest::Approx(288 * 0.9).epsilon(0.03));
	v->play();
	view->gui_input(video_button(Vector2(26 + 144, 168), true));
	CHECK(v->is_paused()); // paused while the pointer holds the thumb
	view->gui_input(video_button(Vector2(26 + 144, 168), false));
	CHECK_FALSE(v->is_paused());
	v->pause();

	// The mute button, the volume with the keys, and the seek keys of a focused video.
	CHECK_FALSE(v->is_muted());
	video_click(view, Vector2(210, 142));
	CHECK(v->is_muted());
	video_click(view, Vector2(210, 142));
	CHECK_FALSE(v->is_muted());
	view->focus_node(v->get_node());
	v->set_current_time(1.0);
	view->gui_input(make_key_for_video(Key::RIGHT));
	CHECK(v->get_current_time() == doctest::Approx(6.0).epsilon(0.05));
	view->gui_input(make_key_for_video(Key::LEFT));
	CHECK(v->get_current_time() == doctest::Approx(1.0).epsilon(0.1));
	view->gui_input(make_key_for_video(Key::SPACE));
	CHECK_FALSE(v->is_paused());
	view->gui_input(make_key_for_video(Key::SPACE));
	CHECK(v->is_paused());
	view->gui_input(make_key_for_video(Key::DOWN));
	CHECK(v->get_volume() == doctest::Approx(0.9).epsilon(0.01));
	view->gui_input(make_key_for_video(Key::M));
	CHECK(v->is_muted());
	view->gui_input(make_key_for_video(Key::M));

	// What fits: Chrome shows each control from a width on (measured: play 122, volume 170, fullscreen 197, time 233, remaining 281).
	const float widths[] = { 100, 130, 180, 210, 240, 290 };
	const bool play[] = { false, true, true, true, true, true };
	const bool volume[] = { false, false, true, true, true, true };
	const bool fullscreen[] = { false, false, false, true, true, true };
	const bool current[] = { false, false, false, false, true, true };
	const bool remaining[] = { false, false, false, false, false, true };
	for (int i = 0; i < 6; i++) {
		view->load_html_string("<body style='margin:0'><video id=v controls src='" + dir + "/controls.ogv' style='position:absolute;left:10px;top:10px;width:" + String::num(widths[i]) + "px;height:100px'></video></body>");
		view->update_now();
		view->update_now();
		CHECK_MESSAGE((part_rect(view, "media-controls-play-button").size.x > 0.0f) == play[i], vformat("play at %d", (int)widths[i]));
		CHECK_MESSAGE((part_rect(view, "media-controls-mute-button").size.x > 0.0f) == volume[i], vformat("volume at %d", (int)widths[i]));
		CHECK_MESSAGE((part_rect(view, "media-controls-fullscreen-button").size.x > 0.0f) == fullscreen[i], vformat("fullscreen at %d", (int)widths[i]));
		CHECK_MESSAGE((part_rect(view, "media-controls-current-time-display").size.x > 0.0f) == current[i], vformat("current at %d", (int)widths[i]));
		CHECK_MESSAGE((part_rect(view, "media-controls-time-remaining-display").size.x > 0.0f) == remaining[i], vformat("remaining at %d", (int)widths[i]));
		CHECK(part_rect(view, "media-overflow-button").size.x == 48.0f); // always there
	}
	// The controls that do not fit are in the overflow menu, which opens from its button and closes on a press elsewhere.
	view->load_html_string("<body style='margin:0'><video id=v controls src='" + dir + "/controls.ogv' style='position:absolute;left:10px;top:10px;width:100px;height:230px'></video></body>");
	view->update_now();
	view->update_now();
	v = view->get_element_by_id("v");
	CHECK(part_rect(view, "media-overflow-menu").size.x < 1.0f); // closed: no box
	const Rect2 overflow = part_rect(view, "media-overflow-button");
	video_click(view, overflow.get_center());
	view->update_now();
	CHECK(part_rect(view, "media-overflow-menu").size.x >= 160.0f);
	// The menu scales in over 0.3 s and its entries follow (task 311): a press needs it to be there.
	view->set_manual_clock(true);
	for (int i = 0; i < 60; i++) {
		view->process_frame_for_test(1.0 / 60.0);
	}
	view->update_now();
	CHECK(part_rect(view, "media-menu-play").size.y == 46.0f); // Chrome 159: 46 an entry
	CHECK(part_rect(view, "media-menu-mute").size.y == 46.0f); // Chrome 159: 46 an entry
	CHECK(part_rect(view, "media-menu-fullscreen").size.y == 46.0f); // Chrome 159: 46 an entry
	CHECK(v->is_paused());
	video_click(view, Vector2(60, part_rect(view, "media-menu-play").get_center().y)); // (the menu is wider than this video: the part of it that shows)
	CHECK_FALSE(v->is_paused());
	view->update_now();
	CHECK(part_rect(view, "media-overflow-menu").size.x < 1.0f); // an item closes it
	video_click(view, overflow.get_center());
	view->update_now();
	CHECK(part_rect(view, "media-overflow-menu").size.x >= 160.0f);
	video_click(view, Vector2(300, 250)); // outside the video
	view->update_now();
	CHECK(part_rect(view, "media-overflow-menu").size.x < 1.0f);
	v->pause();

	// Fullscreen: the top layer, full size, and back.
	CHECK_FALSE(v->is_fullscreen());
	v->set_fullscreen(true);
	view->update_now();
	CHECK(v->is_fullscreen());
	CHECK(border_rect_of(view, "v") == Rect2(0, 0, 400, 300));
	view->focus_node(v->get_node());
	CHECK(view->get_focused_node() == v->get_node());
	view->gui_input(make_key_for_video(Key::ESCAPE));
	view->update_now();
	CHECK_FALSE(v->is_fullscreen());
	CHECK(border_rect_of(view, "v").size == Size2(100, 230));
	view->gui_input(make_key_for_video(Key::F));
	CHECK(v->is_fullscreen());
	v->set_fullscreen(false);

	// Rules reach the parts: hiding the fullscreen button makes room.
	view->load_html_string("<style>video::-webkit-media-controls-fullscreen-button { display: none }</style><body style='margin:0'><video id=v controls src='" + dir + "/controls.ogv' style='position:absolute;left:10px;top:10px;width:320px;height:180px'></video></body>");
	view->update_now();
	view->update_now();
	CHECK(part_rect(view, "media-controls-fullscreen-button").size.x < 1.0f);
	CHECK(part_rect(view, "media-overflow-button") == Rect2(282, 118, 48, 48));
	CHECK(part_rect(view, "media-controls-mute-button") == Rect2(234, 118, 48, 48));
	memdelete(view);
	if (own_server) {
		AudioServer::get_singleton()->finish();
		memdelete(AudioServer::get_singleton());
	}
}

// ---- font-display ----

static int text_ops(HtmlView *p_view) {
	int n = 0;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		n += op.type == PAINT_TEXT ? 1 : 0;
	}
	return n;
}

// A page with one face (family Late) set at p_display and p_delay seconds to arrive; returns the view with the clock stopped.
static HtmlView *font_page(const String &p_display, float p_delay) {
	Ref<FileAccess> in = FileAccess::open("thirdparty/fonts/Inter_Bold.woff2", FileAccess::READ);
	REQUIRE(in.is_valid());
	TestHtmlUIUserDir::ensure();
	Ref<FileAccess> out = FileAccess::open("user://m233_late.woff2", FileAccess::WRITE);
	REQUIRE(out.is_valid());
	out->store_buffer(in->get_buffer(in->get_length()));
	out.unref();
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 200));
	view->set_manual_clock(true);
	view->set_font_load_delay(p_delay);
	view->load_html_string("<style>@font-face { font-family: Late; src: url(user://m233_late.woff2); font-display: " + p_display + " } body { margin: 0; font-family: Late, monospace; font-size: 24px } #t { display: inline-block }</style><span id=t>Waiting for the font</span>");
	view->update_now();
	return view;
}

static void run_clock(HtmlView *p_view, double p_seconds) {
	for (int i = 0; i < 10; i++) {
		p_view->process_frame_for_test(p_seconds / 10.0);
	}
	p_view->update_now();
}

TEST_CASE("[HtmlUI][Media233] font-display: block hides the text until the font is there, swap shows the fallback at once") {
	for (const char *display : { "auto", "block", "swap" }) {
		HtmlView *view = font_page(display, 1.0f);
		const float fallback = border_rect_of(view, "t").size.x;
		const bool hidden_first = String(display) != "swap";
		CHECK_MESSAGE((text_ops(view) == 0) == hidden_first, display);
		run_clock(view, 0.5);
		CHECK_MESSAGE((text_ops(view) == 0) == hidden_first, display); // inside the 3 s block period
		CHECK(border_rect_of(view, "t").size.x == doctest::Approx(fallback)); // laid out in the fallback font all along
		run_clock(view, 0.6);
		CHECK_MESSAGE(text_ops(view) > 0, display); // the font arrived
		CHECK_MESSAGE(border_rect_of(view, "t").size.x != doctest::Approx(fallback), display);
		memdelete(view);
	}
	// A font that takes longer than the block period: text shows in the fallback font, and the font swaps in later.
	HtmlView *view = font_page("block", 4.0f);
	const float fallback = border_rect_of(view, "t").size.x;
	run_clock(view, 3.2);
	CHECK(text_ops(view) > 0);
	CHECK(border_rect_of(view, "t").size.x == doctest::Approx(fallback));
	run_clock(view, 1.0);
	CHECK(border_rect_of(view, "t").size.x != doctest::Approx(fallback));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media233] font-display: text another view's block period hid is drawn when that ends") {
	HtmlView *view = font_page("block", 0.0f);
	REQUIRE(text_ops(view) > 0); // its own font is there
	HtmlView *second = font_page("block", 1.0f);
	REQUIRE(text_ops(second) == 0);
	view->get_element_by_id("t")->set_text_content("Another text");
	view->process_frame_for_test(0.1);
	CHECK(text_ops(view) == 0); // the family is every view's
	run_clock(second, 1.1);
	REQUIRE(text_ops(second) > 0);
	view->process_frame_for_test(0.1);
	CHECK(text_ops(view) > 0);
	memdelete(second);

	// And when the view that waited goes before its font came.
	second = font_page("block", 1.0f);
	view->get_element_by_id("t")->set_text_content("A third text");
	view->process_frame_for_test(0.1);
	CHECK(text_ops(view) == 0);
	memdelete(second);
	view->process_frame_for_test(0.1);
	CHECK(text_ops(view) > 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media233] font-display: a font that is in memory is there for the first frame") {
	memdelete(font_page("block", 0.0f)); // writes the file
	Ref<FontFile> held;
	held.instantiate();
	REQUIRE(held->load_dynamic_font("user://m233_late.woff2") == OK);
	held->set_path("user://m233_late.woff2", true);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 200));
	view->load_html_string("<style>@font-face { font-family: Held; src: url(user://m233_late.woff2) } body { margin: 0; font-family: Held, monospace; font-size: 24px }</style><span id=t>No wait</span>");
	view->process_frame_for_test(0.0);
	CHECK(text_ops(view) > 0);
	memdelete(view);
	held->set_path("");
}

TEST_CASE("[HtmlUI][Media233] font-display: fallback swaps in within three seconds, optional only inside the first 100 ms") {
	HtmlView *view = font_page("fallback", 1.0f);
	float fallback = border_rect_of(view, "t").size.x;
	CHECK(text_ops(view) == 0); // 100 ms of block period
	run_clock(view, 0.2);
	CHECK(text_ops(view) > 0); // then the fallback
	CHECK(border_rect_of(view, "t").size.x == doctest::Approx(fallback));
	run_clock(view, 1.0);
	CHECK(border_rect_of(view, "t").size.x != doctest::Approx(fallback)); // it arrived inside the swap period
	memdelete(view);

	view = font_page("fallback", 5.0f);
	fallback = border_rect_of(view, "t").size.x;
	run_clock(view, 6.0);
	CHECK(border_rect_of(view, "t").size.x == doctest::Approx(fallback)); // too late: never
	memdelete(view);

	view = font_page("optional", 1.0f);
	fallback = border_rect_of(view, "t").size.x;
	run_clock(view, 0.2);
	CHECK(text_ops(view) > 0);
	run_clock(view, 5.0);
	CHECK(border_rect_of(view, "t").size.x == doctest::Approx(fallback)); // for the next page
	memdelete(view);

	view = font_page("optional", 0.05f);
	fallback = border_rect_of(view, "t").size.x;
	run_clock(view, 0.2);
	CHECK(border_rect_of(view, "t").size.x != doctest::Approx(fallback)); // there before the period ended: used
	memdelete(view);

	// Without a delay the face is there at once, whatever the display says.
	view = font_page("optional", 0.0f);
	CHECK(text_ops(view) > 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Media233] hidden hides HTML elements only: not an svg, not what it draws, but the HTML inside a foreignObject") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0} svg{display:block}</style>"
						   "<svg id='s1' width='30' height='20' hidden></svg><div id='after1'>a</div>"
						   "<svg id='s2' width='60' height='40'><g id='g2' hidden><rect id='r2' width='30' height='20'/></g><rect id='r3' width='5' height='5' hidden/>"
						   "<foreignObject id='fobj' width='60' height='20' hidden><div id='fd' hidden>hid</div><div id='fv'>vis</div></foreignObject></svg>"
						   "<div id='h1' hidden>x</div><embed id='em' hidden>");
	view->update_now();
	auto display = [&](const char *p_id) { return view->get_element_by_id(p_id)->get_computed_style("display"); };
	CHECK(display("s1") == "block"); // Chrome 159: an svg element is not hidden
	CHECK(view->get_element_by_id("s1")->get_bounding_rect().size == Size2(30, 20));
	CHECK(display("g2") != "none");
	CHECK(display("r3") != "none");
	CHECK(display("fobj") != "none");
	CHECK(display("fd") == "none"); // HTML again inside a foreignObject
	CHECK(display("fv") != "none");
	CHECK(display("h1") == "none");
	CHECK(display("em") != "none"); // an embed ignores it
	// And the layout agrees: the div after the first svg sits under its 20 px.
	CHECK(view->get_element_by_id("after1")->get_bounding_rect().position.y == 20.0f);
	memdelete(view);
}

} // namespace TestHtmlUIMedia233
