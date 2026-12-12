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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/crypto/crypto_core.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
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
						"<svg id=s width=10 height=10><path id=p class=d d='M0 0'/><path id=q d='M1 1'/></svg>", dom);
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
						   "<img id=b src=\"data:image/svg+xml;base64," + b64(String("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 8 4'><path d='M0 0H8V4H0z'/></svg>").to_utf8_buffer()) + "\" style='width:16px'>"
						   "<img id=c src=\"" + png_url + "\"><div id=d style=\"width:20px;height:20px;background:url(" + png_url + ")\"></div></body>");
	view->update_now();
	CHECK(border_rect_of(view, "a").size == Size2(30, 20));
	CHECK(border_rect_of(view, "b").size == Size2(16, 8)); // the view box's ratio
	CHECK(border_rect_of(view, "c").size == Size2(7, 5));
	CHECK(widest_raster(view) >= 16); // the SVGs were rasterised
	memdelete(view);
}

} // namespace TestHtmlUIMedia233
