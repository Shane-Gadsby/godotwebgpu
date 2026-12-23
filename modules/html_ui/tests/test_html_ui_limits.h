/**************************************************************************/
/*  test_html_ui_limits.h                                                 */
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

#include "core/core_bind.h"
#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_image_header.h"
#include "modules/html_ui/dom/html_limits.h"
#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Limits and sandbox for user and mod content (dom/html_limits.h): every cap does what the DESIGN.md table says and warns once, the
// time budget keeps the last frame, and the resource gate keeps paths inside their roots.

namespace TestHtmlUILimits {

using namespace HtmlUI;

struct MessageCounter {
	int warnings = 0;
	int errors = 0;
	String last;
	Vector<String> all;
	bool any(const String &p_part) const {
		for (const String &m : all) {
			if (m.contains(p_part)) {
				return true;
			}
		}
		return false;
	}
	ErrorHandlerList handler;
	MessageCounter() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~MessageCounter() { remove_error_handler(&handler); }
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		MessageCounter *self = (MessageCounter *)p_self;
		if (p_type == ERR_HANDLER_WARNING) {
			self->warnings++;
		} else {
			self->errors++;
		}
		self->last = String::utf8(p_errorexp && p_errorexp[0] ? p_errorexp : p_error);
		self->all.push_back(self->last);
	}
};

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 400)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->set_content_minimum_size(false);
	view->set_manual_clock(true);
	view->load_html_string(p_html);
	view->update_now();
	view->process_frame_for_test(0.0);
	return view;
}

static String repeat_html(const String &p_piece, int p_times) {
	String s;
	for (int i = 0; i < p_times; i++) {
		s += p_piece;
	}
	return s;
}

static const String TEST_DIR = "user://html_ui_limits_test";

static void write_text(const String &p_name, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(TEST_DIR));
	Ref<FileAccess> f = FileAccess::open(TEST_DIR.path_join(p_name), FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

static void write_png(const String &p_name, int p_w, int p_h) {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(TEST_DIR));
	Ref<Image> img = Image::create_empty(p_w, p_h, false, Image::FORMAT_RGBA8);
	img->fill(Color(1, 0, 0));
	REQUIRE(img->save_png(ProjectSettings::get_singleton()->globalize_path(TEST_DIR.path_join(p_name))) == OK);
}

// ---- Document ----

TEST_CASE("[HtmlUI][Limits] max_dom_nodes: the parser stops at the cap, warns once, and script cannot go past it") {
	MessageCounter messages;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_max_dom_nodes(80);
	view->load_html_string("<body>" + repeat_html("<div class='n'>x</div>", 300) + "</body>");
	view->update_now();
	CHECK(view->get_dom().get_live_node_count() <= 80);
	CHECK(view->get_dom().get_live_node_count() >= 70); // it filled up to the cap, it did not stop early
	CHECK(messages.warnings == 1); // one warning, not one per node left out
	CHECK(messages.any("max_dom_nodes"));
	// Script: create_element is refused at the cap.
	messages.errors = 0;
	while (!view->get_dom().is_full()) {
		view->create_element("div");
	}
	CHECK(view->create_element("div").is_null());
	CHECK(messages.errors >= 1);
	// Raising the cap lets the next load through.
	view->set_max_dom_nodes(2000);
	view->load_html_string("<body>" + repeat_html("<div class='n'>x</div>", 300) + "</body>");
	view->update_now();
	CHECK(view->query_selector_all(".n").size() == 300);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] max_dom_nodes: a bound list does not grow the page past it") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_max_dom_nodes(120);
	Array items;
	for (int i = 0; i < 1000; i++) {
		items.push_back(i);
	}
	Dictionary model;
	model["items"] = items;
	view->set_model(model);
	{
		MessageCounter messages;
		view->load_html_string("<body><template bind:for='n in items'><p class='row' bind:text='str(n)'></p></template></body>");
		view->update_now();
		CHECK(messages.warnings >= 1);
	}
	CHECK(view->get_dom().get_live_node_count() <= 125);
	CHECK(view->query_selector_all(".row").size() < 120);
	CHECK(view->query_selector_all(".row").size() > 90);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] max_dom_depth: deep nesting is cut at the cap, and layout of what is left is fine") {
	MessageCounter messages;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_max_dom_depth(50);
	// Five thousand levels: past it a recursive layout would run out of stack.
	view->load_html_string("<body>" + repeat_html("<div>", 5000) + "deep" + repeat_html("</div>", 5000) + "</body>");
	view->update_now();
	int deepest = 0;
	for (NodeId n = view->get_dom().next_in_tree_order(0, 0); n != INVALID_NODE; n = view->get_dom().next_in_tree_order(n, 0)) {
		deepest = MAX(deepest, view->get_dom().get_depth(n));
	}
	CHECK(deepest <= 50);
	CHECK(messages.warnings == 1);
	CHECK(messages.any("max_dom_depth"));
	// Script: appending a subtree that would pass the cap is refused.
	messages.errors = 0;
	Ref<HtmlElement> body = view->get_body();
	Ref<HtmlElement> top = view->create_element("div");
	Ref<HtmlElement> chain = top;
	for (int i = 0; i < 60; i++) {
		Ref<HtmlElement> child = view->create_element("div");
		chain->append_child(child);
		if (messages.errors > 0) {
			break; // the chain itself reached the cap
		}
		chain = child;
	}
	CHECK(messages.errors >= 1);
	memdelete(view);
}

// ---- Style sheets ----

TEST_CASE("[HtmlUI][Limits] css: stylesheet bytes, rule count and selector complexity") {
	Limits limits;
	limits.max_stylesheet_bytes = 400;
	limits.max_style_rules = 5;
	limits.max_selector_complexity = 6;
	{
		CssStyleSheetData big;
		css_parse_stylesheet(repeat_html("a{color:red}", 100), big, &limits); // 1200 bytes
		CHECK(big.rules.is_empty());
		REQUIRE(big.errors.size() == 1);
		CHECK(big.errors[0].contains("max_stylesheet_bytes"));
	}
	{
		CssStyleSheetData many;
		css_parse_stylesheet(repeat_html("a{color:red}", 30), many, &limits);
		CHECK(many.rules.size() == 5);
		CHECK(many.errors.size() == 1);
		CHECK(many.errors[0].contains("max_style_rules"));
		// Nested rules and at-rule bodies count too.
		CssStyleSheetData nested;
		css_parse_stylesheet("@media screen{a{color:red} b{color:red} c{color:red}} d{e{color:red} f{color:red} g{color:red}}", nested, &limits);
		CHECK(nested.rules.size() == 5);
	}
	{
		CssStyleSheetData sel;
		css_parse_stylesheet("a b c d e f g h i j{color:red} a b{color:blue} :is(a,b,c,:not(d)) e f g h{color:green}", sel, &limits);
		// The first has ten simple selectors (limit 6) and the third eight with the arguments: both dropped, the short one kept.
		CHECK(sel.rules.size() == 1);
		CHECK(sel.rules[0].selectors.selectors[0].compounds.size() == 2);
		CHECK(sel.errors.size() == 2);
	}
	{
		// :is() inside :is() forty deep: no stack, no hang, just a rule that does not parse.
		String deep = "a";
		for (int i = 0; i < 40; i++) {
			deep = ":is(" + deep + ")";
		}
		CssStyleSheetData d;
		Limits none;
		none.max_selector_complexity = 0;
		css_parse_stylesheet(deep + "{color:red} b{color:blue}", d, &none);
		REQUIRE(d.rules.size() >= 1);
		CHECK(d.rules[d.rules.size() - 1].selectors.selectors[0].compounds[0].simple[0].name == StringName("b")); // the stylesheet went on after it
		// Blocks nested a hundred deep: skipped past 32, not recursed into.
		String blocks;
		for (int i = 0; i < 100; i++) {
			blocks += "a{";
		}
		blocks += "color:red;" + repeat_html("}", 100) + " z{color:blue}";
		CssStyleSheetData b;
		css_parse_stylesheet(blocks, b, &none);
		CHECK(b.rules.size() <= 34);
		bool found_z = false;
		for (const CssRule &r : b.rules) {
			if (r.type == CSS_RULE_STYLE && r.selectors.selectors.size() == 1 && r.selectors.selectors[0].compounds.size() == 1 && r.selectors.selectors[0].compounds[0].simple.size() == 1 && r.selectors.selectors[0].compounds[0].simple[0].name == StringName("z")) {
				found_z = true;
			}
		}
		CHECK(found_z); // the parser carried on after the deep block
	}
}

TEST_CASE("[HtmlUI][Limits] css: the view's caps rule the sheets it makes and the sheets it is given") {
	MessageCounter messages;
	HtmlView *view = make_view("<style>" + repeat_html("a{color:red}", 100) + "</style><p id='p'>x</p>");
	view->set_max_stylesheet_bytes(300);
	view->set_max_style_rules(1000);
	view->add_stylesheet_string("#p{width:77px}");
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "width") == "77px"); // small enough
	view->add_stylesheet_string(repeat_html("#p{width:5px}", 100)); // 1300 bytes: not parsed
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "width") == "77px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] selector matching is bounded: a long descendant chain against a deep tree answers in time") {
	// `section div div div div div i` against 100 nested divs and no <section> tries every choice of five ancestors out of a hundred
	// (75 million) before it can say no, unless matching gives up after a fixed number of steps.
	CssStyleSheetData sheet;
	css_parse_stylesheet("section div div div div div div i{color:red}", sheet);
	REQUIRE(sheet.rules.size() == 1);
	Dom dom;
	html_parse_document("<body>" + repeat_html("<div>", 100) + "<i>leaf</i>" + repeat_html("</div>", 100) + "</body>", dom);
	NodeId leaf = INVALID_NODE;
	for (NodeId n = dom.next_in_tree_order(0, 0); n != INVALID_NODE; n = dom.next_in_tree_order(n, 0)) {
		if (dom.get(n).tag == StringName("i")) {
			leaf = n;
		}
	}
	REQUIRE(leaf != INVALID_NODE);
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	CHECK_FALSE(css_selector_matches(sheet.rules[0].selectors.selectors[0], dom, leaf));
	CHECK(OS::get_singleton()->get_ticks_msec() - start < 300);
}

// ---- @import and files ----

TEST_CASE("[HtmlUI][Limits] @import: loaded in order, depth-limited, cycle-safe, and held to the allowed roots") {
	write_text("a.css", "@import url('b.css'); #p{width:10px;height:10px}");
	write_text("b.css", "@import 'c.css'; #p{width:20px;color:rgb(1,2,3)}");
	write_text("c.css", "@import 'd.css'; #p{width:30px;margin-left:5px}");
	write_text("d.css", "#p{width:40px;padding-top:7px}");
	write_text("loop1.css", "@import 'loop2.css'; #p{width:11px}");
	write_text("loop2.css", "@import 'loop1.css'; #p{height:22px}");
	const String doc = TEST_DIR.path_join("page.html");
	PackedStringArray roots;
	roots.push_back("user://");
	MessageCounter messages;
	{
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		view->set_allowed_roots(roots);
		view->load_html_string("<link rel='stylesheet' href='a.css'><p id='p'>x</p>", doc);
		view->update_now();
		Ref<HtmlElement> p = view->get_element_by_id("p");
		// The importing sheet is last in the cascade, so a.css wins ties; d, c and b come first.
		CHECK(view->get_computed_style(p, "width") == "10px");
		CHECK(view->get_computed_style(p, "color") == "rgb(1, 2, 3)"); // from b.css
		CHECK(view->get_computed_style(p, "margin-left") == "5px"); // from c.css
		CHECK(view->get_computed_style(p, "padding-top") == "7px"); // from d.css, three imports deep
		memdelete(view);
	}
	{
		// A depth of 2 reaches c.css and not d.css.
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		view->set_allowed_roots(roots);
		view->set_max_import_depth(2);
		view->load_html_string("<link rel='stylesheet' href='a.css'><p id='p'>x</p>", doc);
		view->update_now();
		Ref<HtmlElement> p = view->get_element_by_id("p");
		CHECK(view->get_computed_style(p, "margin-left") == "5px");
		CHECK(view->get_computed_style(p, "padding-top") == "0px");
		CHECK(messages.any("max_import_depth"));
		view->set_max_import_depth(0); // none at all
		view->update_now();
		CHECK(view->get_computed_style(p, "margin-left") == "0px");
		memdelete(view);
	}
	{
		// Two sheets that import each other load once each and stop.
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		view->set_allowed_roots(roots);
		view->load_html_string("<link rel='stylesheet' href='loop1.css'><p id='p'>x</p>", doc);
		view->update_now();
		Ref<HtmlElement> p = view->get_element_by_id("p");
		CHECK(view->get_computed_style(p, "width") == "11px");
		CHECK(view->get_computed_style(p, "height") == "22px");
		memdelete(view);
	}
	{
		// Roots of res:// only: user:// is not read, by <link> or by the @import in a sheet that did load.
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		PackedStringArray res_only;
		res_only.push_back("res://");
		view->set_allowed_roots(res_only);
		view->load_html_string("<link rel='stylesheet' href='a.css'><p id='p'>x</p>", doc);
		view->update_now();
		CHECK(view->get_computed_style(view->get_element_by_id("p"), "width") != "10px");
		memdelete(view);
	}
}

// ---- Images ----

TEST_CASE("[HtmlUI][Limits] images: size and count") {
	write_png("wide.png", 100, 20);
	write_png("small.png", 20, 20);
	write_png("small2.png", 21, 21);
	write_png("small3.png", 22, 22);
	html_ui_clear_image_cache();
	PackedStringArray roots;
	roots.push_back("user://");
	const String doc = TEST_DIR.path_join("img.html");
	MessageCounter messages;
	{
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		view->set_allowed_roots(roots);
		view->load_html_string("<body style='margin:0'><img id='w' src='wide.png'><img id='s' src='small.png'></body>", doc);
		view->update_now();
		CHECK(view->get_element_by_id("w")->get_bounding_rect().size.x == 100.0f);
		view->set_max_image_dimension(50); // wide.png is over it
		view->update_now();
		CHECK(view->get_element_by_id("w")->get_bounding_rect().size.x != 100.0f);
		CHECK(view->get_element_by_id("s")->get_bounding_rect().size.x == 20.0f);
		CHECK(messages.any("max_image_dimension"));
		memdelete(view);
	}
	{
		html_ui_clear_image_cache();
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		view->set_allowed_roots(roots);
		view->set_max_images(2);
		view->load_html_string("<body style='margin:0'><img id='a' src='small.png'><img id='b' src='small2.png'><img id='c' src='small3.png'><img id='a2' src='small.png'></body>", doc);
		view->update_now();
		CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x == 20.0f);
		CHECK(view->get_element_by_id("b")->get_bounding_rect().size.x == 21.0f);
		CHECK(view->get_element_by_id("c")->get_bounding_rect().size.x != 22.0f); // the third different image
		CHECK(view->get_element_by_id("a2")->get_bounding_rect().size.x == 20.0f); // the same image again costs nothing
		CHECK(messages.any("max_images"));
		memdelete(view);
	}
	html_ui_clear_image_cache();
}

// ---- Image headers: a decompression bomb is refused before it is decoded ----

// Crafted headers: only the bytes the size is read from, then nothing that a decoder could finish (a real decode of any of
// them would fail, or allocate gigabytes).
static Vector<uint8_t> bytes_of(std::initializer_list<int> p_bytes) {
	Vector<uint8_t> out;
	for (int b : p_bytes) {
		out.push_back((uint8_t)b);
	}
	return out;
}

static void put_be32(Vector<uint8_t> &r_out, uint32_t p_v) {
	r_out.push_back(p_v >> 24);
	r_out.push_back(p_v >> 16);
	r_out.push_back(p_v >> 8);
	r_out.push_back(p_v);
}

static void put_le32(Vector<uint8_t> &r_out, uint32_t p_v) {
	r_out.push_back(p_v);
	r_out.push_back(p_v >> 8);
	r_out.push_back(p_v >> 16);
	r_out.push_back(p_v >> 24);
}

static Vector<uint8_t> crafted_png(uint32_t p_w, uint32_t p_h) {
	Vector<uint8_t> b = bytes_of({ 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A });
	put_be32(b, 13);
	b.append_array(bytes_of({ 'I', 'H', 'D', 'R' }));
	put_be32(b, p_w);
	put_be32(b, p_h);
	b.append_array(bytes_of({ 8, 6, 0, 0, 0, 0, 0, 0, 0 })); // depth, colour type, ..., a CRC that is wrong
	return b;
}

static Vector<uint8_t> crafted_jpeg(int p_w, int p_h) {
	Vector<uint8_t> b = bytes_of({ 0xFF, 0xD8, 0xFF, 0xE1, 0x01, 0x02 }); // an APP1 (EXIF) segment of 258 bytes comes first
	for (int i = 0; i < 256; i++) {
		b.push_back(0);
	}
	b.append_array(bytes_of({ 0xFF, 0xC4, 0x00, 0x04, 0, 0 })); // a DHT: not a frame header
	b.append_array(bytes_of({ 0xFF, 0xC2, 0x00, 0x11, 8, p_h >> 8, p_h & 255, p_w >> 8, p_w & 255, 3 })); // progressive SOF2
	return b;
}

static Vector<uint8_t> crafted_webp(const char *p_chunk, int p_w, int p_h) {
	Vector<uint8_t> b = bytes_of({ 'R', 'I', 'F', 'F', 100, 0, 0, 0, 'W', 'E', 'B', 'P' });
	for (int i = 0; i < 4; i++) {
		b.push_back(p_chunk[i]);
	}
	put_le32(b, 50);
	const String chunk = p_chunk;
	if (chunk == "VP8X") {
		put_le32(b, 0);
		const uint32_t w = p_w - 1, h = p_h - 1;
		b.append_array(bytes_of({ (int)(w & 255), (int)((w >> 8) & 255), (int)(w >> 16), (int)(h & 255), (int)((h >> 8) & 255), (int)(h >> 16) }));
	} else if (chunk == "VP8L") {
		b.push_back(0x2F);
		put_le32(b, (uint32_t)(p_w - 1) | ((uint32_t)(p_h - 1) << 14));
	} else {
		b.append_array(bytes_of({ 0, 0, 0, 0x9D, 0x01, 0x2A, p_w & 255, p_w >> 8, p_h & 255, p_h >> 8 }));
	}
	for (int i = 0; i < 8; i++) {
		b.push_back(0);
	}
	return b;
}

static Vector<uint8_t> crafted_bmp(int p_w, int p_h) {
	Vector<uint8_t> b = bytes_of({ 'B', 'M', 0, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0 });
	put_le32(b, 40);
	put_le32(b, (uint32_t)p_w);
	put_le32(b, (uint32_t)(-p_h)); // a top-down bitmap has a negative height
	put_le32(b, 0x00180001);
	return b;
}

static Vector<uint8_t> crafted_dds(int p_w, int p_h) {
	Vector<uint8_t> b = bytes_of({ 'D', 'D', 'S', ' ' });
	put_le32(b, 124);
	put_le32(b, 0x1007);
	put_le32(b, (uint32_t)p_h);
	put_le32(b, (uint32_t)p_w);
	return b;
}

static Vector<uint8_t> crafted_tga(int p_w, int p_h) {
	return bytes_of({ 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, p_w & 255, p_w >> 8, p_h & 255, p_h >> 8, 32, 0 });
}

static void put_text(Vector<uint8_t> &r_out, const char *p_text, bool p_nul = false) {
	for (const char *c = p_text; *c; c++) {
		r_out.push_back((uint8_t)*c);
	}
	if (p_nul) {
		r_out.push_back(0);
	}
}

static Vector<uint8_t> crafted_hdr(int p_w, int p_h) {
	Vector<uint8_t> b;
	put_text(b, "#?RADIANCE\n# a comment\nFORMAT=32-bit_rle_rgbe\nEXPOSURE=1.0\n\n");
	put_text(b, vformat("-Y %d +X %d\n", p_h, p_w).utf8().get_data());
	return b;
}

// An OpenEXR header: a few attributes before the data window (as a real file has), and the window as inclusive coordinates.
static Vector<uint8_t> crafted_exr(int p_w, int p_h, int p_x0 = 0, int p_y0 = 0) {
	Vector<uint8_t> b = bytes_of({ 0x76, 0x2F, 0x31, 0x01, 2, 0, 0, 0 });
	put_text(b, "channels", true);
	put_text(b, "chlist", true);
	put_le32(b, 5);
	b.append_array(bytes_of({ 0, 0, 0, 0, 0 }));
	put_text(b, "compression", true);
	put_text(b, "compression", true);
	put_le32(b, 1);
	b.push_back(3);
	put_text(b, "dataWindow", true);
	put_text(b, "box2i", true);
	put_le32(b, 16);
	put_le32(b, (uint32_t)p_x0);
	put_le32(b, (uint32_t)p_y0);
	put_le32(b, (uint32_t)(p_x0 + p_w - 1));
	put_le32(b, (uint32_t)(p_y0 + p_h - 1));
	b.push_back(0);
	return b;
}

static Vector<uint8_t> crafted_ktx(int p_version, int p_w, int p_h, bool p_big_endian = false) {
	Vector<uint8_t> b = bytes_of({ 0xAB, 'K', 'T', 'X', ' ', '0' + p_version, p_version == 1 ? '1' : '0', 0xBB, 0x0D, 0x0A, 0x1A, 0x0A });
	if (p_version == 1) {
		if (p_big_endian) {
			put_be32(b, 0x04030201);
			for (int i = 0; i < 5; i++) {
				put_be32(b, 0);
			}
			put_be32(b, (uint32_t)p_w);
			put_be32(b, (uint32_t)p_h);
		} else {
			put_le32(b, 0x04030201);
			for (int i = 0; i < 5; i++) {
				put_le32(b, 0);
			}
			put_le32(b, (uint32_t)p_w);
			put_le32(b, (uint32_t)p_h);
		}
		put_le32(b, 0);
	} else {
		put_le32(b, 37); // vkFormat
		put_le32(b, 1); // typeSize
		put_le32(b, (uint32_t)p_w);
		put_le32(b, (uint32_t)p_h);
		put_le32(b, 0);
	}
	return b;
}

static Vector2i header_size(const Vector<uint8_t> &p_bytes, const String &p_name = String()) {
	Vector2i size(-1, -1);
	if (!html_ui_image_header_size(p_bytes.ptr(), p_bytes.size(), size, p_name)) {
		return Vector2i(-1, -1);
	}
	return size;
}

TEST_CASE("[HtmlUI][Limits] image headers: the size is read without decoding, per format") {
	CHECK(header_size(crafted_png(100000, 90000)) == Vector2i(100000, 90000));
	CHECK(header_size(crafted_png(7, 3)) == Vector2i(7, 3));
	CHECK(header_size(crafted_jpeg(50000, 40000)) == Vector2i(50000, 40000)); // past the EXIF segment and the DHT
	CHECK(header_size(crafted_webp("VP8X", 20000, 12345)) == Vector2i(20000, 12345));
	CHECK(header_size(crafted_webp("VP8L", 16000, 9000)) == Vector2i(16000, 9000));
	CHECK(header_size(crafted_webp("VP8 ", 16000, 9000)) == Vector2i(16000, 9000));
	CHECK(header_size(crafted_bmp(30000, 20000)) == Vector2i(30000, 20000));
	CHECK(header_size(crafted_dds(30000, 20000)) == Vector2i(30000, 20000));
	CHECK(header_size(crafted_tga(40000, 10000), "x.tga") == Vector2i(40000, 10000));
	CHECK(header_size(crafted_tga(40000, 10000)) == Vector2i(-1, -1)); // no signature: only by its extension
	// HDR, EXR and KTX (task 312).
	CHECK(header_size(crafted_hdr(30000, 20000)) == Vector2i(30000, 20000));
	CHECK(header_size(crafted_hdr(7, 3)) == Vector2i(7, 3));
	CHECK(header_size(crafted_exr(30000, 20000)) == Vector2i(30000, 20000)); // past the channels and compression attributes
	CHECK(header_size(crafted_exr(100, 50, -20, -10)) == Vector2i(100, 50)); // the window's corner is not at the origin
	CHECK(header_size(crafted_ktx(1, 30000, 20000)) == Vector2i(30000, 20000));
	CHECK(header_size(crafted_ktx(1, 30000, 20000, true)) == Vector2i(30000, 20000)); // the file's own byte order
	CHECK(header_size(crafted_ktx(2, 30000, 20000)) == Vector2i(30000, 20000));
	// Cut off before the size: unknown, never a crash or a wrong size.
	Vector<uint8_t> cut_hdr = crafted_hdr(5, 5);
	cut_hdr.resize(cut_hdr.size() - 6);
	CHECK(header_size(cut_hdr) == Vector2i(-1, -1));
	Vector<uint8_t> cut_exr = crafted_exr(5, 5);
	cut_exr.resize(cut_exr.size() - 10);
	CHECK(header_size(cut_exr) == Vector2i(-1, -1));
	Vector<uint8_t> cut_ktx = crafted_ktx(1, 5, 5);
	cut_ktx.resize(30);
	CHECK(header_size(cut_ktx) == Vector2i(-1, -1));
	Vector<uint8_t> no_window = bytes_of({ 0x76, 0x2F, 0x31, 0x01, 2, 0, 0, 0 }); // no attributes: the header ends at once
	no_window.push_back(0);
	CHECK(header_size(no_window) == Vector2i(-1, -1));
	// Cut off, empty or not an image: unknown, never a crash.
	Vector<uint8_t> cut = crafted_png(5, 5);
	cut.resize(20);
	CHECK(header_size(cut) == Vector2i(-1, -1));
	Vector<uint8_t> cut_jpeg = crafted_jpeg(5, 5);
	cut_jpeg.resize(cut_jpeg.size() - 5);
	CHECK(header_size(cut_jpeg) == Vector2i(-1, -1));
	CHECK(header_size(Vector<uint8_t>()) == Vector2i(-1, -1));
	CHECK(header_size(bytes_of({ 'h', 'e', 'l', 'l', 'o' })) == Vector2i(-1, -1));
	// A JPEG whose segments never end in a frame header does not loop.
	Vector<uint8_t> endless = bytes_of({ 0xFF, 0xD8 });
	for (int i = 0; i < 10000; i++) {
		endless.append_array(bytes_of({ 0xFF, 0xE0, 0x00, 0x02 }));
	}
	CHECK(header_size(endless) == Vector2i(-1, -1));
}

TEST_CASE("[HtmlUI][Limits] image headers: the gate refuses an oversized declaration before any decoding") {
	Limits limits;
	limits.max_image_dimension = 8192;
	limits.max_image_pixels = 0; // the pixel count has its own test
	ResourceGate gate;
	gate.set_limits(&limits);
	MessageCounter messages;
	const Vector<uint8_t> big = crafted_png(100000, 100000);
	Vector2i declared;
	CHECK_FALSE(gate.image_data_header_ok("big.png", big.ptr(), big.size(), &declared));
	CHECK(declared == Vector2i(100000, 100000));
	CHECK(messages.any("max_image_dimension"));
	const Vector<uint8_t> edge = crafted_png(8192, 8192);
	CHECK(gate.image_data_header_ok("edge.png", edge.ptr(), edge.size())); // exactly the limit is fine
	const Vector<uint8_t> over = crafted_png(8193, 10);
	CHECK_FALSE(gate.image_data_header_ok("over.png", over.ptr(), over.size()));
	const Vector<uint8_t> text = bytes_of({ 'n', 'o', 't', 'a', 'n', 'i', 'm', 'a', 'g', 'e' });
	CHECK(gate.image_data_header_ok("text", text.ptr(), text.size())); // unknown: left to the decoder and the check after it
	limits.max_image_dimension = 0; // no limit
	CHECK(gate.image_data_header_ok("big2.png", big.ptr(), big.size()));
}

TEST_CASE("[HtmlUI][Limits] image headers: a data: URL, a file and an SVG that declare a bomb are refused, and nothing is decoded") {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(TEST_DIR));
	const Vector<uint8_t> bomb = crafted_png(100000, 100000);
	{
		Ref<FileAccess> f = FileAccess::open(TEST_DIR.path_join("bomb.png"), FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_buffer(bomb.ptr(), bomb.size());
	}
	{
		const Vector<uint8_t> jpg = crafted_jpeg(60000, 60000);
		Ref<FileAccess> f = FileAccess::open(TEST_DIR.path_join("bomb.jpg"), FileAccess::WRITE);
		f->store_buffer(jpg.ptr(), jpg.size());
	}
	write_text("bomb.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='100000' height='100000'><rect width='5' height='5'/></svg>");
	write_png("fine.png", 20, 20);
	PackedByteArray raw;
	raw.resize(bomb.size());
	memcpy(raw.ptrw(), bomb.ptr(), bomb.size());
	const String url = "data:image/png;base64," + CoreBind::Marshalls::get_singleton()->raw_to_base64(raw);
	PackedStringArray roots;
	roots.push_back("user://");
	html_ui_clear_image_cache();
	const String doc = TEST_DIR.path_join("bomb.html");
	{
		MessageCounter messages;
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 400));
		view->set_allowed_roots(roots);
		view->load_html_string("<body style='margin:0'><img id='d' src='" + url + "'><img id='f' src='bomb.png'><img id='j' src='bomb.jpg'><img id='s' src='bomb.svg'><img id='ok' src='fine.png'></body>", doc);
		view->update_now();
		// Each is told apart by name in the warning, which only a header check can give: a decode of these fails without one.
		CHECK(messages.any("data:image"));
		CHECK(messages.any("bomb.png"));
		CHECK(messages.any("bomb.jpg"));
		CHECK(messages.any("bomb.svg"));
		CHECK(messages.any("100000x100000"));
		CHECK(messages.any("60000x60000"));
		CHECK(view->get_element_by_id("ok")->get_bounding_rect().size.x == 20.0f);
		for (const char *id : { "d", "f", "j", "s" }) {
			CHECK(view->get_element_by_id(id)->get_bounding_rect().size.x < 400.0f);
		}
		// The limit is the page's own: raised, the same files are tried (and fail to decode, quietly: they are cut off).
		MessageCounter after;
		view->set_max_image_dimension(200000);
		view->update_now();
		CHECK_FALSE(after.any("max_image_dimension"));
		memdelete(view);
	}
	html_ui_clear_image_cache();
}

TEST_CASE("[HtmlUI][Limits] image headers: the pixel count is limited as well as the longest side (task 312)") {
	Limits limits; // the defaults: 8192 a side, 32 Mpx
	CHECK(limits.max_image_pixels == 8192 * 4096);
	ResourceGate gate;
	gate.set_limits(&limits);
	MessageCounter messages;
	// 8192 x 8192 passed the dimension limit and is 256 MB as RGBA8: the pixel count refuses it.
	const Vector<uint8_t> square = crafted_png(8192, 8192);
	CHECK_FALSE(gate.image_data_header_ok("square.png", square.ptr(), square.size()));
	CHECK(messages.any("max_image_pixels"));
	CHECK(messages.any("8192x8192"));
	const Vector<uint8_t> wide = crafted_png(8192, 4096); // exactly the limit
	CHECK(gate.image_data_header_ok("wide.png", wide.ptr(), wide.size()));
	const Vector<uint8_t> over = crafted_png(8192, 4097);
	CHECK_FALSE(gate.image_data_header_ok("over.png", over.ptr(), over.size()));
	const Vector<uint8_t> uhd = crafted_png(3840, 2160); // a 4K background is fine
	CHECK(gate.image_data_header_ok("uhd.png", uhd.ptr(), uhd.size()));
	// The new formats are refused from their headers too.
	const Vector<uint8_t> hdr = crafted_hdr(8000, 8000);
	CHECK_FALSE(gate.image_data_header_ok("sky.hdr", hdr.ptr(), hdr.size()));
	const Vector<uint8_t> exr = crafted_exr(8000, 8000);
	CHECK_FALSE(gate.image_data_header_ok("sky.exr", exr.ptr(), exr.size()));
	const Vector<uint8_t> ktx = crafted_ktx(2, 8000, 8000);
	CHECK_FALSE(gate.image_data_header_ok("sky.ktx2", ktx.ptr(), ktx.size()));
	const Vector<uint8_t> ktx_ok = crafted_ktx(1, 4000, 4000);
	CHECK(gate.image_data_header_ok("sky.ktx", ktx_ok.ptr(), ktx_ok.size()));
	// A vector image is not held at its declared size: only the side limit applies to it.
	CHECK(gate.image_size_ok("v.svg", 8000, 8000, false));
	CHECK_FALSE(gate.image_size_ok("v.svg", 8000, 8000));
	CHECK_FALSE(gate.image_size_ok("v.svg", 100000, 10, false));
	// A decoded image the header did not describe is checked as well.
	CHECK_FALSE(gate.image_size_ok("decoded.png", 6000, 6000));
	limits.max_image_pixels = 0;
	CHECK(gate.image_size_ok("decoded.png", 6000, 6000)); // 0 is no limit
	CHECK(gate.image_data_header_ok("square.png", square.ptr(), square.size()));
}

// ---- Animations ----

TEST_CASE("[HtmlUI][Limits] max_animations: elements past the cap jump to the end state") {
	MessageCounter messages;
	HtmlView *view = make_view("<style>body{margin:0} .a{width:10px;height:10px;opacity:0;transition:opacity 1s linear} .a.on{opacity:1}</style>" + repeat_html("<div class='a'></div>", 10), Size2(200, 200));
	view->set_max_animations(3);
	view->update_now();
	TypedArray<HtmlElement> all = view->query_selector_all(".a");
	for (int i = 0; i < all.size(); i++) {
		Ref<HtmlElement>(all[i])->add_class("on");
	}
	view->update_now();
	view->process_frame_for_test(0.5);
	int mid = 0, done = 0;
	for (int i = 0; i < all.size(); i++) {
		const float o = view->get_computed_style(all[i], "opacity").to_float();
		if (o > 0.05f && o < 0.95f) {
			mid++;
		} else if (o >= 0.95f) {
			done++;
		}
	}
	CHECK(mid == 3);
	CHECK(done == 7);
	CHECK(messages.warnings == 1);
	memdelete(view);
}

// ---- The time budget ----

TEST_CASE("[HtmlUI][Limits] update_budget_ms: a spent budget stops the update, keeps the last frame, warns once and waits for a change") {
	MessageCounter messages;
	HtmlView *view = make_view("<p id='p'>first</p>");
	const int ops_before = view->get_display_list().ops.size();
	CHECK(ops_before > 0);
	view->get_element_by_id("p")->set_text_content("changed");
	view->get_element_by_id("p")->set_inner_html(repeat_html("<div>row</div>", 400));
	UpdateBudget::set_test_call_limit(40);
	view->update_now();
	CHECK(view->is_update_suspended());
	CHECK(messages.warnings == 1);
	CHECK(messages.any("update_budget_ms"));
	CHECK(view->get_display_list().ops.size() == ops_before); // the list of the last good frame is still the one drawn from
	CHECK(view->get_layout_tree().boxes.size() < 2); // nothing half laid out to hit-test against
	// Nothing changed: nothing runs again, and no second warning.
	view->update_now();
	view->process_frame_for_test(0.1);
	CHECK(messages.warnings == 1);
	CHECK(view->get_display_list().ops.size() == ops_before);
	// A change to the page, with time to spare, brings it back.
	UpdateBudget::set_test_call_limit(-1);
	view->get_element_by_id("p")->set_attribute("class", "again");
	view->update_now();
	CHECK_FALSE(view->is_update_suspended());
	CHECK(view->get_display_list().ops.size() > ops_before);
	CHECK(view->get_layout_tree().boxes.size() > 400);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] update_budget_ms: the clock, on a page too big to lay out in a millisecond") {
	MessageCounter messages;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_update_budget_ms(1);
	view->load_html_string("<body>" + repeat_html("<div style='display:flex'><span>a</span><b>b</b><i>c</i></div>", 6000) + "</body>");
	view->update_now();
	CHECK(view->is_update_suspended());
	CHECK(messages.warnings >= 1);
	view->set_update_budget_ms(0); // unlimited
	view->update_now();
	CHECK_FALSE(view->is_update_suspended());
	CHECK(view->get_layout_tree().boxes.size() > 6000);
	memdelete(view);
}

// ---- The sandbox ----

TEST_CASE("[HtmlUI][Limits] the default roots are res:// and user://") {
	const Limits limits = Limits::from_project_settings();
	CHECK(limits.allowed_roots.has("res://"));
	CHECK(limits.allowed_roots.has("user://"));
	ResourceGate gate;
	gate.set_limits(&limits);
	CHECK(gate.allows_path("user://saves/slot1.png"));
	CHECK_FALSE(gate.allows_path("/etc/passwd"));
}

TEST_CASE("[HtmlUI][Limits] ResourceGate: which paths a page may read") {
	Limits limits;
	limits.allowed_roots.push_back("res://");
	ResourceGate gate;
	gate.set_limits(&limits);
	CHECK(gate.allows_path("res://art/x.png"));
	CHECK(gate.allows_path("res://"));
	CHECK_FALSE(gate.allows_path("user://save.png"));
	CHECK_FALSE(gate.allows_path("/etc/passwd"));
	CHECK_FALSE(gate.allows_path("C:/Windows/x.png"));
	CHECK_FALSE(gate.allows_path("res://../secret.png"));
	CHECK_FALSE(gate.allows_path("res://a/../../secret.png"));
	CHECK(gate.allows_path("res://a/../b.png")); // stays inside
	CHECK(gate.allows_path("art/x.png")); // a relative path with no base: the process's own folder, allowed unless sandboxed
	CHECK_FALSE(gate.allows_path("../x.png"));
	CHECK_FALSE(gate.allows_path(""));

	// A mod's folder, and the folders next to it that merely start with the same letters.
	limits.sandbox = true;
	limits.allowed_roots.clear();
	limits.allowed_roots.push_back("res://mods/frogs");
	CHECK(gate.allows_path("res://mods/frogs/ui/a.png"));
	CHECK_FALSE(gate.allows_path("res://mods/frogs2/a.png"));
	CHECK_FALSE(gate.allows_path("res://mods/toads/a.png"));
	CHECK_FALSE(gate.allows_path("res://mods/frogs/../toads/a.png"));
	CHECK_FALSE(gate.allows_path("res://other.png"));
	CHECK_FALSE(gate.allows_path("a.png")); // sandboxed: no relative path without a base
	CHECK_FALSE(gate.allows_godot_resources());
	limits.allowed_roots.push_back("user://mods/");
	CHECK(gate.allows_path("user://mods/frogs/a.png"));
	CHECK_FALSE(gate.allows_path("user://saves/a.png"));
	// Sandboxed with no roots at all: nothing.
	limits.allowed_roots.clear();
	CHECK_FALSE(gate.allows_path("res://anything.png"));
}

TEST_CASE("[HtmlUI][Limits] sandbox: a view reads only inside its roots, whatever the page names") {
	write_png("ok.png", 30, 30);
	write_png("no.png", 40, 40);
	write_text("ok.css", "#p{width:66px}");
	write_text("no.css", "#p{width:77px}");
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(TEST_DIR.path_join("mod")));
	write_png("mod/ok.png", 30, 30);
	write_text("mod/ok.css", "#p{width:66px}");
	html_ui_clear_image_cache();
	MessageCounter messages;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_sandbox(true);
	PackedStringArray roots;
	roots.push_back(TEST_DIR.path_join("mod"));
	view->set_allowed_roots(roots);
	const String doc = TEST_DIR.path_join("mod/page.html");
	view->load_html_string("<link rel='stylesheet' href='ok.css'><link rel='stylesheet' href='../no.css'><body style='margin:0'><p id='p'>x</p>"
						   "<img id='ok' src='ok.png'><img id='no' src='../no.png'><img id='abs' src='/etc/hostname'></body>",
			doc);
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "width") == "66px"); // ok.css, not no.css
	CHECK(view->get_element_by_id("ok")->get_bounding_rect().size.x == 30.0f);
	CHECK(view->get_element_by_id("no")->get_bounding_rect().size.x != 40.0f);
	CHECK(messages.warnings >= 1);
	// -godot-material and -godot-stylebox load arbitrary resources (shader code): off in a sandbox.
	view->get_element_by_id("p")->set_style("-godot-stylebox", "url(../no.tres)");
	view->update_now();
	memdelete(view);
	html_ui_clear_image_cache();
}

TEST_CASE("[HtmlUI][Limits] the limits start from the project settings and a view can differ") {
	const Limits defaults = Limits::from_project_settings();
	HtmlView *a = memnew(HtmlView);
	HtmlView *b = memnew(HtmlView);
	CHECK(a->get_max_dom_nodes() == defaults.max_dom_nodes);
	CHECK(a->get_max_dom_depth() == defaults.max_dom_depth);
	CHECK(a->get_update_budget_ms() == defaults.update_budget_ms);
	CHECK(a->get_allowed_roots() == PackedStringArray({ "res://", "user://" }));
	CHECK_FALSE(a->get_sandbox());
	a->set_max_dom_nodes(77);
	CHECK(a->get_max_dom_nodes() == 77);
	CHECK(b->get_max_dom_nodes() == defaults.max_dom_nodes); // another view is not touched
	CHECK(a->get("max_dom_nodes") == Variant(77)); // and the same names are properties
	memdelete(a);
	memdelete(b);
}

// ---- One line of CSS that took the game down (task 613) ----

TEST_CASE("[HtmlUI][Limits] An+B with numbers at the edge of an int: no division trap, no overflow") {
	// li:nth-child(-n-2147483647): position - b overflowed, and INT_MIN % -1 traps (SIGFPE).
	HtmlView *view = make_view("<style>li{color:blue} #a li:nth-child(-n-2147483647){color:red} #b li:nth-child(-n+2147483647){color:red} #c li:nth-child(n+2147483647){color:red}"
							   " #d li:nth-last-child(-n-2147483647){color:red} #e li:nth-child(99999999999n+1){color:red} #f li:nth-child(-99999999999n+2){color:red}</style>"
							   "<div id='a'><ul><li id='a1'>a</li><li id='a2'>b</li></ul></div><div id='b'><ul><li id='b1'>a</li><li id='b2'>b</li></ul></div>"
							   "<div id='c'><ul><li id='c1'>a</li></ul></div><div id='d'><ul><li id='d1'>a</li></ul></div>"
							   "<div id='e'><ul><li id='e1'>a</li><li id='e2'>b</li></ul></div><div id='f'><ul><li id='f1'>a</li><li id='f2'>b</li></ul></div>");
	auto color = [&](const char *p_id) { return view->get_computed_style(view->get_element_by_id(p_id), "color"); };
	CHECK(color("a1") == "rgb(0, 0, 255)"); // -n-2147483647 is never positive
	CHECK(color("a2") == "rgb(0, 0, 255)");
	CHECK(color("b1") == "rgb(255, 0, 0)"); // -n+2147483647 is every position
	CHECK(color("b2") == "rgb(255, 0, 0)");
	CHECK(color("c1") == "rgb(0, 0, 255)");
	CHECK(color("d1") == "rgb(0, 0, 255)");
	CHECK(color("e1") == "rgb(255, 0, 0)"); // an+b with a past the int range is read as the largest: n = 0 gives position 1 only
	CHECK(color("e2") == "rgb(0, 0, 255)");
	CHECK(color("f1") == "rgb(0, 0, 255)"); // -a n + 2: position 2 only
	CHECK(color("f2") == "rgb(255, 0, 0)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] grid-row and grid-column past 10000 are clamped to 10000 lines, not wrapped to a cell count of 0") {
	MessageCounter messages;
	HtmlView *view = make_view("<!DOCTYPE html><div style='display:grid'><i id='i' style='grid-row:65536;grid-column:65536'>x</i><b id='b' style='grid-row:-99999999999 / span 99999999999'>y</b></div>");
	Ref<HtmlElement> i = view->get_element_by_id("i");
	CHECK(view->get_computed_style(i, "grid-row-start") == "10000");
	CHECK(view->get_computed_style(i, "grid-column-start") == "10000");
	CHECK(i->get_bounding_rect().size.is_finite());
	memdelete(view);
	// Two items 10000 lines apart in both axes: the occupancy table that would track them (100 MB) is not made.
	view = make_view("<!DOCTYPE html><div style='display:grid;grid-auto-flow:dense'><i id='i' style='grid-row:10000;grid-column:10000'>x</i><b>y</b><u>z</u></div>");
	CHECK(view->get_element_by_id("i")->get_bounding_rect().size.is_finite());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] a grid keeps at most 10000 tracks of a track list, repeat() included") {
	// repeat(10000, 1px) three times: 30000 columns before, and a grid 30000px wide.
	HtmlView *view = make_view("<!DOCTYPE html><div id='g' style='display:inline-grid;grid-template-columns:repeat(10000,1px) repeat(10000,1px) repeat(10000,1px)'><i>x</i></div>", Size2(400, 400));
	CHECK(view->get_element_by_id("g")->get_bounding_rect().size.x == doctest::Approx(10000.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] a table has at most 1000 columns, however many cells span 1000") {
	// Four cells with colspan=1000 in one row: 4000 columns before.
	String cells = repeat_html("<td colspan='1000'>x</td>", 4);
	HtmlView *view = make_view("<!DOCTYPE html><table id='t' style='border-spacing:2px'><tr>" + cells + "</tr><tr><td>y</td></tr></table>", Size2(400, 400));
	const Rect2 r = view->get_element_by_id("t")->get_bounding_rect();
	CHECK(r.size.x < 4000.0f); // 1000 columns of 2px spacing is 2002px and a few; 4000 columns is over 8000
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] a media or supports condition nested 200000 parentheses deep is unknown, not a stack overflow") {
	const int n = 200000;
	String open = repeat_html("(", n);
	String close = repeat_html(")", n);
	HtmlView *view = make_view("<!DOCTYPE html><style>p{color:blue} @media " + open + "min-width: 1px" + close + " { p { color:red } } @supports " + open + "display:block" + close + " { p { width:7px } }</style><p id='p'>x</p>");
	Ref<HtmlElement> p = view->get_element_by_id("p");
	CHECK(view->get_computed_style(p, "color") == "rgb(0, 0, 255)");
	memdelete(view);
	// A condition of reasonable depth still works.
	view = make_view("<!DOCTYPE html><style>p{color:blue} @media (((min-width: 1px))) { p { color:red } }</style><p id='p'>x</p>");
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "color") == "rgb(255, 0, 0)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] custom properties that refer to each other 60000 deep are invalid, not a stack overflow") {
	const int n = 60000;
	String css = ":root{";
	for (int i = 0; i < n; i++) {
		css += vformat("--a%d:var(--a%d);", i, i + 1);
	}
	css += vformat("--a%d:4px;} p{width:var(--a0)}", n);
	HtmlView *view = make_view("<!DOCTYPE html><style>" + css + "</style><p id='p'>x</p>");
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "width") != "4px");
	memdelete(view);
	// A chain of 100 is fine.
	css = ":root{";
	for (int i = 0; i < 100; i++) {
		css += vformat("--a%d:var(--a%d);", i, i + 1);
	}
	css += "--a100:4px;} p{width:var(--a0)}";
	view = make_view("<!DOCTYPE html><style>" + css + "</style><p id='p'>x</p>");
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "width") == "4px");
	memdelete(view);
}

namespace {
struct FixedLookup : VarLookup {
	CssTokenList value;
	const CssTokenList *lookup(const StringName &p_name) override { return &value; }
};
} // namespace

TEST_CASE("[HtmlUI][Limits] var() substitution stops at 65536 tokens: nested var() cannot grow a value ten times per level") {
	FixedLookup lookup;
	for (int i = 0; i < 20000; i++) {
		CssToken t;
		t.type = CSS_TOKEN_NUMBER;
		t.number = 1;
		lookup.value.push_back(t);
	}
	CssTokenList src;
	css_tokenize("var(--x) var(--x) var(--x)", src);
	CssTokenList out;
	CHECK(css_substitute_var(src.ptr(), src.size(), lookup, out)); // 60000 tokens: fits
	CssTokenList src4;
	css_tokenize("var(--x) var(--x) var(--x) var(--x)", src4);
	CssTokenList out4;
	CHECK_FALSE(css_substitute_var(src4.ptr(), src4.size(), lookup, out4)); // 80000 tokens: invalid, and the work stopped at the third
	CHECK(out4.size() <= CSS_MAX_SUBSTITUTED_TOKENS);

	// The page of the report: 609 bytes, five levels of ten references, a million tokens (0.76 s and 178 MB before).
	String css = ":root{--l0:1px 1px 1px 1px 1px 1px 1px 1px 1px 1px;";
	for (int i = 1; i < 6; i++) {
		PackedStringArray refs;
		for (int k = 0; k < 10; k++) {
			refs.push_back(vformat("var(--l%d)", i - 1));
		}
		css += vformat("--l%d:%s;", i, String(" ").join(refs));
	}
	css += "} p{margin:var(--l5)}";
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	HtmlView *view = make_view("<!DOCTYPE html><style>" + css + "</style><p id='p'>x</p>");
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "margin-top") == "0px"); // invalid at computed-value time: the initial value
	CHECK(OS::get_singleton()->get_ticks_msec() - start < 500);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] bind:for over a count of two billion reads no more items than the page has nodes") {
	MessageCounter messages;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_max_dom_nodes(1000);
	view->load_html_string("<!DOCTYPE html><ul><li bind:for=\"i in 2000000000\">x</li></ul>");
	view->update_now();
	CHECK(view->get_layout_tree().boxes.size() < 3000);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Limits] @import fan-out is bounded in sheets loaded, not only in depth") {
	// f0 imports f1 ten times, f1 imports f2 ten times ... f6 imports f7 ten times: 10^7 loads at the default depth of 8.
	PackedStringArray roots;
	roots.push_back("user://");
	for (int level = 0; level < 7; level++) {
		String imports;
		for (int k = 0; k < 10; k++) {
			imports += vformat("@import 'fan%d.css'; ", level + 1);
		}
		write_text(vformat("fan%d.css", level), imports + vformat("#p{width:%dpx}", 10 + level));
	}
	write_text("fan7.css", "#p{height:33px}");
	MessageCounter messages;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->set_allowed_roots(roots);
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	view->load_html_string("<link rel='stylesheet' href='fan0.css'><p id='p'>x</p>", TEST_DIR.path_join("page.html"));
	view->update_now();
	CHECK(OS::get_singleton()->get_ticks_msec() - start < 10000);
	CHECK(messages.any("@import more than"));
	memdelete(view);
}

} // namespace TestHtmlUILimits
