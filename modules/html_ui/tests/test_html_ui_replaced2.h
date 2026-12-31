/**************************************************************************/
/*  test_html_ui_replaced2.h                                              */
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

#include "core/io/file_access.h"
#include "core/io/image.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/resources/font.h"
#include "scene/resources/image_texture.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/svg_raster.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 188: @font-face unicode-range, env(), image-set(), SVG (inline and as an image), <canvas> textures, <video> state and
// <iframe>. The sizes are what Chrome 159 gives for the same markup (the replaced2_* parity fixtures hold the rest of them).

namespace TestHtmlUIReplaced2 {

using namespace HtmlUI;

// A document and its style, without a view: what the style engine alone does.
struct Page {
	Dom dom;
	StyleEngine engine;
	StyleResult result;
	CssStyleSheetData sheet;

	Page(const String &p_html, const String &p_css = String(), bool p_ua = true) {
		html_parse_document(p_html, dom);
		css_parse_stylesheet(p_css, sheet);
		_apply();
		engine.set_user_agent_sheet_enabled(p_ua);
		engine.update(dom, result, true);
	}
	void _apply() {
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
	}
	void restyle(const String &p_css) {
		sheet = CssStyleSheetData();
		css_parse_stylesheet(p_css, sheet);
		_apply();
		engine.update(dom, result, true);
	}
	NodeId id(const String &p_id) { return dom.get_element_by_id(StringName(p_id)); }
	const ComputedStyle &style(const String &p_id) {
		const ComputedStyle *s = result.get(dom, id(p_id));
		REQUIRE(s != nullptr);
		return *s;
	}
	String computed(const String &p_id, const String &p_prop) {
		return engine.get_computed_value_text(dom, result, id(p_id), StringName(p_prop));
	}
	void update() { engine.update(dom, result); }
};

static Ref<Font> load_font(const char *p_name) {
	Ref<FontFile> f;
	f.instantiate();
	REQUIRE_MESSAGE(f->load_dynamic_font(String("thirdparty/fonts/") + p_name) == OK, "cannot load the test font");
	return f;
}

static Ref<Font> unwrap(Ref<Font> p_font) {
	for (int i = 0; i < 8; i++) {
		Ref<FontVariation> v = p_font;
		if (v.is_null() || v->get_base_font().is_null()) {
			break;
		}
		p_font = v->get_base_font();
	}
	return p_font;
}

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(800, 600), const String &p_base = String()) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->set_raster_scale(1.0f);
	view->load_html_string(p_html, p_base);
	view->update_now();
	return view;
}

static Rect2 border_rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return p_view->get_layout_tree().boxes[p_view->get_layout_tree().node_to_box[e->get_node()]].border_rect;
}

static void write_text(const String &p_path, const String &p_text) {
	TestHtmlUIUserDir::ensure();
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

static Color pixel_of(const Ref<Texture2D> &p_tex, int p_x, int p_y) {
	REQUIRE(p_tex.is_valid());
	Ref<Image> img = p_tex->get_image();
	REQUIRE(img.is_valid());
	return img->get_pixel(p_x, p_y);
}

// ---- @font-face unicode-range ----

TEST_CASE("[HtmlUI][Replaced2] unicode-range descriptor parsing") {
	Vector<Vector2i> r;
	CHECK(FontResolver::parse_unicode_range("U+26", r));
	REQUIRE(r.size() == 1);
	CHECK(r[0] == Vector2i(0x26, 0x26));
	r.clear();
	CHECK(FontResolver::parse_unicode_range("U+0-7F, u+4??, U+0025-00FF", r));
	REQUIRE(r.size() == 3);
	CHECK(r[0] == Vector2i(0, 0x7F));
	CHECK(r[1] == Vector2i(0x400, 0x4FF));
	CHECK(r[2] == Vector2i(0x25, 0xFF));
	r.clear();
	CHECK_FALSE(FontResolver::parse_unicode_range("0-7F", r));
	CHECK_FALSE(FontResolver::parse_unicode_range("U+ZZ", r));
	CHECK_FALSE(FontResolver::parse_unicode_range("U+1234567", r));
	// A range past U+10FFFF is dropped, the rest of the list counts (CSS Fonts 4).
	r.clear();
	CHECK(FontResolver::parse_unicode_range("U+110000-110010, U+41", r));
	REQUIRE(r.size() == 1);
	CHECK(r[0] == Vector2i(0x41, 0x41));
}

TEST_CASE("[HtmlUI][Replaced2] unicode-range is read from the source text of the descriptor") {
	CssStyleSheetData sheet;
	css_parse_stylesheet("@font-face { font-family: X; unicode-range: U+0025-00FF, U+4??, U+1E00-1EFF, U+26; font-display: swap }", sheet);
	REQUIRE(sheet.rules.size() == 1);
	String text;
	for (const CssDeclaration &d : sheet.rules[0].declarations) {
		if (d.name == StringName("unicode-range")) {
			text = sheet.source.substr(d.value_span.begin, d.value_span.end - d.value_span.begin).replace(" ", "");
		}
	}
	Vector<Vector2i> r;
	CHECK_MESSAGE(FontResolver::parse_unicode_range(text, r), text);
	REQUIRE(r.size() == 4);
	CHECK(r[0] == Vector2i(0x25, 0xFF));
	CHECK(r[1] == Vector2i(0x400, 0x4FF));
	CHECK(r[2] == Vector2i(0x1E00, 0x1EFF));
	CHECK(r[3] == Vector2i(0x26, 0x26));
}

TEST_CASE("[HtmlUI][Replaced2] a character comes from the face whose unicode-range covers it") {
	FontResolver::clear_font_faces();
	Ref<Font> latin = load_font("Inter_Regular.woff2");
	Ref<Font> cyrillic = load_font("Inter_Bold.woff2");
	Vector<Vector2i> latin_range, cyrillic_range;
	FontResolver::parse_unicode_range("U+0-7F", latin_range);
	FontResolver::parse_unicode_range("U+400-4FF", cyrillic_range);
	FontResolver::register_font_face("Split", 400, FONT_STYLE_NORMAL, latin, latin_range);
	FontResolver::register_font_face("Split", 400, FONT_STYLE_NORMAL, cyrillic, cyrillic_range);
	ComputedStyle s;
	s.font_family.push_back("Split");

	Vector<FontResolver::UnicodeRun> runs;
	REQUIRE(FontResolver::split_by_unicode_range(s, String::utf8("abабc"), runs));
	REQUIRE(runs.size() == 3);
	CHECK(runs[0].start == 0);
	CHECK(runs[0].end == 2);
	CHECK(runs[1].start == 2);
	CHECK(runs[1].end == 4);
	CHECK(runs[2].start == 4);
	CHECK(runs[2].end == 5);
	CHECK(unwrap(runs[0].font) == latin);
	CHECK(unwrap(runs[1].font) == cyrillic);
	CHECK(unwrap(runs[2].font) == latin);
	CHECK(runs[0].font == runs[2].font); // the same chain, built once

	// A character no face covers is not drawn from the family at all.
	CHECK(unwrap(FontResolver::resolve_for_char(s, 0x65E5)) != latin);
	CHECK(unwrap(FontResolver::resolve_for_char(s, 0x65E5)) != cyrillic);

	// A family without unicode-range is not split.
	ComputedStyle plain;
	plain.font_family.push_back("Other");
	FontResolver::register_font_face("Other", 400, FONT_STYLE_NORMAL, latin);
	Vector<FontResolver::UnicodeRun> none;
	CHECK_FALSE(FontResolver::split_by_unicode_range(plain, "abc", none));
	CHECK(none.is_empty());
	FontResolver::clear_font_faces();
}

TEST_CASE("[HtmlUI][Replaced2] overlapping unicode-ranges: the face declared last wins") {
	FontResolver::clear_font_faces();
	Ref<Font> first = load_font("Inter_Regular.woff2");
	Ref<Font> second = load_font("Inter_Bold.woff2");
	Vector<Vector2i> all, some;
	FontResolver::parse_unicode_range("U+0-FFFF", all);
	FontResolver::parse_unicode_range("U+61-7A", some);
	FontResolver::register_font_face("Over", 400, FONT_STYLE_NORMAL, first, all);
	FontResolver::register_font_face("Over", 400, FONT_STYLE_NORMAL, second, some);
	ComputedStyle s;
	s.font_family.push_back("Over");
	CHECK(unwrap(FontResolver::resolve_for_char(s, 'a')) == second);
	CHECK(unwrap(FontResolver::resolve_for_char(s, 'A')) == first);
	FontResolver::clear_font_faces();
}

static void copy_file(const String &p_from, const String &p_to) {
	TestHtmlUIUserDir::ensure();
	Ref<FileAccess> in = FileAccess::open(p_from, FileAccess::READ);
	REQUIRE(in.is_valid());
	Ref<FileAccess> out = FileAccess::open(p_to, FileAccess::WRITE);
	REQUIRE(out.is_valid());
	out->store_buffer(in->get_buffer(in->get_length()));
}

// The width of p_text in a <p> styled by p_css, after the page's @font-face rules.
static float text_width(const String &p_font_css, const String &p_text) {
	HtmlView *view = make_view("<style>" + p_font_css + " p { font-family: T; font-size: 24px; margin: 0; width: max-content }</style><p id=a>" + p_text + "</p>", Size2(800, 200));
	const float w = border_rect_of(view, "a").size.x;
	memdelete(view);
	return w;
}

TEST_CASE("[HtmlUI][Replaced2] a page with unicode-range faces shapes each run with its face") {
	// Both faces hold every glyph, so only the unicode-range can tell which one draws a character: the widths do.
	copy_file("thirdparty/fonts/Inter_Regular.woff2", "user://replaced2_regular.woff2");
	copy_file("thirdparty/fonts/Inter_Bold.woff2", "user://replaced2_bold.woff2");
	const String face_r = "@font-face { font-family: T; src: url(user://replaced2_regular.woff2); %s }";
	const String face_b = "@font-face { font-family: T; src: url(user://replaced2_bold.woff2); %s }";
	const String latin = "abcdefg", cyrillic = String::utf8("\u0430\u0431\u0432\u0433\u0434");
	const float regular_latin = text_width(vformat(face_r, ""), latin);
	const float bold_latin = text_width(vformat(face_b, ""), latin);
	const float regular_cyr = text_width(vformat(face_r, ""), cyrillic);
	const float bold_cyr = text_width(vformat(face_b, ""), cyrillic);
	REQUIRE(regular_latin != bold_latin); // the test needs the faces to differ
	REQUIRE(regular_cyr != bold_cyr);
	const String split = vformat(face_r, "unicode-range: U+0-7F") + vformat(face_b, "unicode-range: U+400-4FF");
	CHECK(text_width(split, latin) == regular_latin);
	CHECK(text_width(split, cyrillic) == bold_cyr);
	// Mixed text is the sum of its runs (a run boundary adds no kerning here: the scripts do not kern together).
	CHECK(Math::abs(text_width(split, latin + cyrillic) - (regular_latin + bold_cyr)) < 1.0f);
	// Swapped ranges swap the faces; no range at all, the last face declared covers everything.
	const String swapped = vformat(face_r, "unicode-range: U+400-4FF") + vformat(face_b, "unicode-range: U+0-7F");
	CHECK(text_width(swapped, latin) == bold_latin);
	CHECK(text_width(swapped, cyrillic) == regular_cyr);
	// An invalid unicode-range drops the face, like any bad descriptor.
	CHECK(text_width(vformat(face_r, "unicode-range: nonsense") + vformat(face_b, ""), latin) == bold_latin);
	// font-display is accepted.
	CHECK(text_width(vformat(face_r, "font-display: swap"), latin) == regular_latin);
	FontResolver::clear_font_faces();
}

// ---- env() ----

TEST_CASE("[HtmlUI][Replaced2] env() reads the environment and falls back") {
	Page p("<div id=a></div>", "#a { width: env(safe-area-inset-left, 7px); height: env(unknown-name, 9px); padding-top: calc(env(safe-area-inset-top, 2px) + 1px) }");
	CHECK(p.computed("a", "width") == "7px");
	CHECK(p.computed("a", "height") == "9px");
	CHECK(p.computed("a", "padding-top") == "3px");
	MediaEnvironment env = p.engine.get_environment();
	env.env_vars[StringName("safe-area-inset-left")] = "20px";
	env.env_vars[StringName("safe-area-inset-top")] = "12px";
	p.engine.set_environment(env);
	p.update();
	CHECK(p.computed("a", "width") == "20px");
	CHECK(p.computed("a", "height") == "9px");
	CHECK(p.computed("a", "padding-top") == "13px");
}

TEST_CASE("[HtmlUI][Replaced2] env() works wherever var() does") {
	Page p("<div id=a></div>", "#a { --inset: env(safe-area-inset-left, 4px); width: var(--inset); margin-left: var(--missing, env(safe-area-inset-top, 5px)); height: env(nothing) }");
	CHECK(p.computed("a", "width") == "4px");
	CHECK(p.computed("a", "margin-left") == "5px");
	CHECK(p.computed("a", "height") == "auto"); // no value and no fallback: invalid at computed-value time
	MediaEnvironment env = p.engine.get_environment();
	env.env_vars[StringName("safe-area-inset-left")] = "30px";
	p.engine.set_environment(env);
	p.update();
	CHECK(p.computed("a", "width") == "30px");
}

TEST_CASE("[HtmlUI][Replaced2] env() keeps its values when something else of the environment changes") {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(300, 200));
	view->set_color_scheme(HtmlView::COLOR_SCHEME_LIGHT);
	view->load_html_string("<style>body{margin:0}#a{height:10px;width:calc(env(keyboard-inset-width, 7px) / 3)}@media (prefers-color-scheme:dark){#a{height:20px}}</style><div id='a'></div>");
	view->update_now();
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size == Size2(100, 10));
	view->set_color_scheme(HtmlView::COLOR_SCHEME_DARK);
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size == Size2(100, 20));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Replaced2] HtmlView gives env() the safe area and its own variables") {
	HtmlView *view = make_view("<style>#a { padding-top: env(safe-area-inset-top); padding-left: env(game-margin, 3px); padding-right: env(keyboard-inset-bottom, 9px) }</style><div id=a>x</div>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	REQUIRE(a.is_valid());
	CHECK(a->get_computed_style("padding-top") == "0px"); // a desktop window: the whole screen is safe
	CHECK(a->get_computed_style("padding-left") == "3px");
	CHECK(a->get_computed_style("padding-right") == "0px"); // no keyboard: the variable exists and is 0
	view->set_env_variable("safe-area-inset-top", "24px");
	view->set_env_variable("game-margin", "11px");
	view->update_now();
	CHECK(a->get_computed_style("padding-top") == "24px");
	CHECK(a->get_computed_style("padding-left") == "11px");
	CHECK(view->get_env_variable("Game-Margin") == "11px");
	view->set_env_variable("game-margin", "");
	view->update_now();
	CHECK(a->get_computed_style("padding-left") == "3px");
	memdelete(view);
}

// ---- image-set() ----

static BackgroundLayer layer_for(const String &p_css, float p_dpr) {
	Page p("<div id=a></div>", p_css, true);
	MediaEnvironment env = p.engine.get_environment();
	env.device_pixel_ratio = p_dpr;
	p.engine.set_environment(env);
	p.restyle(p_css);
	const ComputedStyle &s = p.style("a");
	REQUIRE(s.background_layers.size() >= 1);
	return s.background_layers[0];
}

TEST_CASE("[HtmlUI][Replaced2] image-set() picks by device pixel ratio") {
	const String css = "#a { background-image: image-set(url(lo.png) 1x, url(hi.png) 2x, url(hh.png) 3x) }";
	CHECK(layer_for(css, 1.0f).url.ends_with("lo.png"));
	CHECK(layer_for(css, 1.0f).image_resolution == 1.0f);
	CHECK(layer_for(css, 1.5f).url.ends_with("hi.png")); // the smallest one that is at least the ratio
	CHECK(layer_for(css, 2.0f).url.ends_with("hi.png"));
	CHECK(layer_for(css, 2.0f).image_resolution == 2.0f);
	CHECK(layer_for(css, 2.5f).url.ends_with("hh.png"));
	CHECK(layer_for(css, 4.0f).url.ends_with("hh.png")); // none is big enough: the biggest
	// Strings, dpi, dppx, -webkit-, and the order of the options does not matter.
	CHECK(layer_for("#a { background-image: -webkit-image-set(\"b.png\" 2x, \"a.png\" 1x) }", 1.0f).url.ends_with("a.png"));
	CHECK(layer_for("#a { background-image: image-set(url(a.png) 96dpi, url(b.png) 2dppx) }", 2.0f).url.ends_with("b.png"));
	CHECK(layer_for("#a { background-image: image-set(url(a.png)) }", 3.0f).url.ends_with("a.png")); // no resolution is 1x
}

TEST_CASE("[HtmlUI][Replaced2] image-set() skips a type the engine cannot decode") {
	const String css = "#a { background-image: image-set(url(a.avif) type(\"image/avif\") 2x, url(b.png) type(\"image/png\") 1x) }";
	CHECK(layer_for(css, 2.0f).url.ends_with("b.png"));
	CHECK(layer_for("#a { background-image: image-set(url(a.svg) type(\"image/svg+xml\"), url(b.png) 2x) }", 1.0f).url.ends_with("a.svg"));
	// A bad option makes the whole value invalid, so the declaration is dropped.
	Page p("<div id=a></div>", "#a { background-image: image-set(url(a.png) fast) }");
	const bool dropped = p.style("a").background_layers.is_empty() || p.style("a").background_layers[0].image_kind == BackgroundLayer::IMAGE_NONE;
	CHECK(dropped);
}

// ---- SVG: reading, sizing, rasterising ----

static const char *RED_SQUARE = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"16\" height=\"16\" viewBox=\"0 0 16 16\"><rect width=\"16\" height=\"16\" fill=\"#ff0000\"/></svg>";

TEST_CASE("[HtmlUI][Replaced2] the root of an SVG document gives its size and ratio") {
	SvgInfo i = svg_read_info(RED_SQUARE);
	CHECK(i.valid);
	CHECK(i.width == 16.0f);
	CHECK(i.height == 16.0f);
	CHECK(i.has_view_box);
	CHECK(i.ratio == 1.0f);

	i = svg_read_info("<?xml version=\"1.0\"?>\n<!-- c -->\n<!DOCTYPE svg [ <!ENTITY a \"b\"> ]>\n<svg viewBox='0 0 30 10'><path d='M0 0'/></svg>");
	CHECK(i.valid);
	CHECK(i.width < 0.0f);
	CHECK(i.height < 0.0f);
	CHECK(i.ratio == 3.0f);

	i = svg_read_info("<svg width=\"1in\" height=\"50%\"/>");
	CHECK(i.width == 96.0f);
	CHECK(i.height < 0.0f); // a percentage is no size
	CHECK(i.ratio == 0.0f);

	CHECK_FALSE(svg_read_info("<html><svg width=3></svg></html>").valid);
	CHECK_FALSE(svg_read_info("not svg at all").valid);
	CHECK(svg_read_info("<svg width=\"0\" height=\"10\"/>").ratio == 0.0f);
}

TEST_CASE("[HtmlUI][Replaced2] a root rewritten to a box size keeps the drawing and the view box") {
	const String sized = svg_with_root_size("<svg width=\"24\" height=\"12\" preserveAspectRatio=\"xMinYMin\"><path d=\"M0 0\"/></svg>", 96, 48, Vector2(-1, -1));
	const SvgInfo i = svg_read_info(sized);
	CHECK(i.width == 96.0f);
	CHECK(i.height == 48.0f);
	CHECK(i.has_view_box); // an SVG image scales with its box: the old size became the view box
	CHECK(i.view_box.size == Vector2(24, 12));
	CHECK(sized.contains("preserveAspectRatio=\"xMinYMin\""));
	CHECK(sized.contains("<path d=\"M0 0\"/>"));
	// An inline <svg> without a view box gets one of its CSS size, so a 2x raster draws the same picture bigger.
	const SvgInfo inline_info = svg_read_info(svg_with_root_size("<svg><circle r=\"1\"/></svg>", 64, 64, Vector2(32, 32)));
	CHECK(inline_info.view_box.size == Vector2(32, 32));
	CHECK_FALSE(svg_read_info(svg_with_root_size("<svg/>", 8, 8, Vector2(0, 0))).has_view_box);
}

TEST_CASE("[HtmlUI][Replaced2] an SVG is rasterised at the size asked for, again when it changes, and cached") {
	svg_cache_clear();
	const int64_t before = svg_cache_stats().rasterisations;
	Ref<Texture2D> a = svg_raster_texture(RED_SQUARE, Vector2i(16, 16), Vector2(-1, -1), 8192, 1 << 24);
	REQUIRE(a.is_valid());
	CHECK(a->get_width() == 16);
	CHECK(a->get_height() == 16);
	CHECK(pixel_of(a, 8, 8).is_equal_approx(Color(1, 0, 0, 1)));
	Ref<Texture2D> b = svg_raster_texture(RED_SQUARE, Vector2i(16, 16), Vector2(-1, -1), 8192, 1 << 24);
	CHECK(b == a); // the same raster
	CHECK(svg_cache_stats().rasterisations == before + 1);
	Ref<Texture2D> big = svg_raster_texture(RED_SQUARE, Vector2i(48, 48), Vector2(-1, -1), 8192, 1 << 24);
	REQUIRE(big.is_valid());
	CHECK(big->get_width() == 48);
	CHECK(pixel_of(big, 47, 47).is_equal_approx(Color(1, 0, 0, 1))); // scaled, not a bigger canvas with a small drawing in a corner
	CHECK(svg_cache_stats().rasterisations == before + 2);
	// A source that does not parse is a null texture, and is not parsed on every call.
	CHECK(svg_raster_texture("garbage, not a document", Vector2i(8, 8), Vector2(0, 0), 8192, 1 << 24).is_null());
	const int64_t after_bad = svg_cache_stats().rasterisations;
	CHECK(svg_raster_texture("garbage, not a document", Vector2i(8, 8), Vector2(0, 0), 8192, 1 << 24).is_null());
	CHECK(svg_cache_stats().rasterisations == after_bad);
	svg_cache_clear();
}

TEST_CASE("[HtmlUI][Replaced2] the raster cache is bounded by memory") {
	svg_cache_clear();
	const int64_t budget = 40 * 40 * 4 * 2 + 100; // two 40x40 rasters
	for (int size = 40; size < 46; size++) {
		Ref<Texture2D> t = svg_raster_texture(RED_SQUARE, Vector2i(size - 4 + 4 - 4, size - 4), Vector2(-1, -1), 8192, budget);
		CHECK(t.is_valid());
	}
	const SvgCacheStats s = svg_cache_stats();
	CHECK(s.bytes <= budget + 40 * 40 * 4);
	CHECK(s.entries <= 3);
	// A raster the page still holds is not freed by the cache letting go of it.
	Ref<Texture2D> held = svg_raster_texture(RED_SQUARE, Vector2i(30, 30), Vector2(-1, -1), 8192, 1);
	REQUIRE(held.is_valid());
	CHECK(svg_cache_stats().entries == 1);
	CHECK(held->get_width() == 30);
	svg_cache_clear();
}

TEST_CASE("[HtmlUI][Replaced2] an SVG file is read through the gate") {
	write_text("user://replaced2_icon.svg", RED_SQUARE);
	ResourceGate gate;
	Limits limits;
	limits.allowed_roots.push_back("res://");
	gate.set_limits(&limits);
	ERR_PRINT_OFF;
	CHECK(svg_load_file("user://replaced2_icon.svg", String(), &gate) == nullptr); // outside the allowed roots
	ERR_PRINT_ON;
	limits.allowed_roots.push_back("user://");
	gate.reset();
	const SvgFile *file = svg_load_file("user://replaced2_icon.svg", String(), &gate);
	REQUIRE(file != nullptr);
	CHECK(file->info.width == 16.0f);
	CHECK(svg_load_file("user://replaced2_missing.svg", String(), &gate) == nullptr);
	CHECK(svg_load_file("user://replaced2_icon.png", String(), &gate) == nullptr); // not an .svg path
	svg_clear_files();
}

// ---- Inline <svg> with CSS ----

TEST_CASE("[HtmlUI][Replaced2] inline svg takes currentColor, fill and stroke from the cascade") {
	Page p("<svg id=s width=24 height=24 viewBox='0 0 24 24'><g id=g><rect id=r width=24 height=24 fill=currentColor /></g><circle id=c r=5 fill=none stroke=red stroke-width=2 /></svg>",
			"svg { color: #00ff00 } #g { color: #0000ff }");
	String text = svg_serialize_inline(p.dom, p.id("s"), p.result);
	CHECK_MESSAGE(text.contains("<rect"), text);
	CHECK_MESSAGE(text.contains("fill=\"#0000ff\""), text); // currentColor of the element, not of the svg
	CHECK_MESSAGE(text.contains("fill=\"none\""), text);
	CHECK_MESSAGE(text.contains("stroke=\"#ff0000\""), text);
	CHECK_MESSAGE(text.contains("stroke-width=\"2\""), text);
	CHECK_MESSAGE(text.contains("viewBox=\"0 0 24 24\""), text);
	CHECK(p.computed("s", "fill") == "rgb(0, 0, 0)");
	CHECK(p.computed("c", "fill") == "none");
	CHECK(p.computed("c", "stroke") == "rgb(255, 0, 0)");
	// A CSS rule beats the attribute (presentation attributes are author level zero), and so does the style attribute.
	p.restyle("svg { color: #00ff00 } #r { fill: #123456 } #c { stroke: blue }");
	text = svg_serialize_inline(p.dom, p.id("s"), p.result);
	CHECK_MESSAGE(text.contains("fill=\"#123456\""), text);
	CHECK_MESSAGE(text.contains("stroke=\"#0000ff\""), text);
	// fill and stroke inherit, so a group's value reaches its shapes.
	p.restyle("#g { fill: #abcdef; stroke: currentColor; stroke-width: 3 } #r { fill: inherit }");
	CHECK(p.computed("r", "fill") == "rgb(171, 205, 239)");
	CHECK(p.computed("r", "stroke-width") == "3px");
}

TEST_CASE("[HtmlUI][Replaced2] inline svg: a changed colour is a different picture") {
	Page p("<svg id=s width=16 height=16 viewBox='0 0 16 16'><rect width=16 height=16 fill=currentColor /></svg>", "svg { color: #00ff00 }");
	const String green = svg_serialize_inline(p.dom, p.id("s"), p.result);
	Ref<Texture2D> g = svg_raster_texture(green, Vector2i(16, 16), Vector2(16, 16), 8192, 1 << 24);
	REQUIRE(g.is_valid());
	CHECK(pixel_of(g, 8, 8).is_equal_approx(Color(0, 1, 0, 1)));
	p.restyle("svg { color: #0000ff }");
	const String blue = svg_serialize_inline(p.dom, p.id("s"), p.result);
	CHECK(blue != green);
	Ref<Texture2D> b = svg_raster_texture(blue, Vector2i(16, 16), Vector2(16, 16), 8192, 1 << 24);
	REQUIRE(b.is_valid());
	CHECK(b != g);
	CHECK(pixel_of(b, 8, 8).is_equal_approx(Color(0, 0, 1, 1)));
	svg_cache_clear();
}

// ---- Replaced element sizes ----

TEST_CASE("[HtmlUI][Replaced2] SVG images and inline svg are sized as replaced elements") {
	write_text("user://replaced2_a.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='40' height='20'><rect width='40' height='20'/></svg>");
	write_text("user://replaced2_b.svg", "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 10 5'><rect width='10' height='5'/></svg>");
	HtmlView *view = make_view(
			"<body style='margin:0'><img id=a src='user://replaced2_a.svg'><br>"
			"<img id=b src='user://replaced2_b.svg' style='width:100px'><br>"
			"<img id=c src='user://replaced2_b.svg' style='height:30px'><br>"
			"<svg id=d viewBox='0 0 10 5' style='width:100px'></svg><br>"
			"<svg id=e width=24 height=24></svg><br>"
			"<svg id=f width=50 viewBox='0 0 4 2'></svg></body>");
	CHECK(border_rect_of(view, "a").size == Size2(40, 20));
	CHECK(border_rect_of(view, "b").size == Size2(100, 50));
	CHECK(border_rect_of(view, "c").size == Size2(60, 30));
	CHECK(border_rect_of(view, "d").size == Size2(100, 50));
	CHECK(border_rect_of(view, "e").size == Size2(24, 24));
	CHECK(border_rect_of(view, "f").size == Size2(50, 25));
	memdelete(view);
	svg_clear_files();
}

static int count_image_ops(HtmlView *p_view, Vector2 *r_texture_size = nullptr) {
	int n = 0;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if (op.type == PAINT_IMAGE) {
			n++;
		}
	}
	if (r_texture_size && !p_view->get_display_list().textures.is_empty()) {
		const Ref<Texture2D> &t = p_view->get_display_list().textures[p_view->get_display_list().textures.size() - 1];
		*r_texture_size = Vector2(t->get_width(), t->get_height());
	}
	return n;
}

TEST_CASE("[HtmlUI][Replaced2] svg is drawn again at the new size when the box or the scale changes") {
	write_text("user://replaced2_icon2.svg", RED_SQUARE);
	svg_cache_clear();
	HtmlView *view = make_view("<body style='margin:0'><img id=a src='user://replaced2_icon2.svg' style='width:32px;height:32px'><div id=bg style='width:20px;height:20px;background:url(user://replaced2_icon2.svg) no-repeat 0 0/100% 100%'></div></body>");
	auto sizes = [&]() {
		HashSet<Vector2i> out;
		for (const Ref<Texture2D> &t : view->get_display_list().textures) {
			out.insert(Vector2i(t->get_width(), t->get_height()));
		}
		return out;
	};
	CHECK(count_image_ops(view) == 2);
	CHECK(sizes().has(Vector2i(20, 20))); // the background's tile at 1x
	CHECK(sizes().has(Vector2i(32, 32))); // the <img>
	const int64_t at_1x = svg_cache_stats().rasterisations;
	view->set_raster_scale(2.0f);
	view->update_now();
	CHECK(count_image_ops(view) == 2);
	CHECK(sizes().has(Vector2i(40, 40))); // 2x: twice the pixels for the same CSS size
	CHECK(sizes().has(Vector2i(64, 64)));
	CHECK(svg_cache_stats().rasterisations == at_1x + 2);
	// The box grows: the picture follows.
	view->get_element_by_id("a")->set_style("width", "64px");
	view->get_element_by_id("a")->set_style("height", "64px");
	view->update_now();
	bool saw_128 = false;
	for (const Ref<Texture2D> &t : view->get_display_list().textures) {
		saw_128 = saw_128 || (t->get_width() == 128 && t->get_height() == 128);
	}
	CHECK(saw_128);
	// Back at 2x with the same sizes: nothing is rasterised again.
	const int64_t now = svg_cache_stats().rasterisations;
	view->get_element_by_id("a")->set_style("width", "32px");
	view->get_element_by_id("a")->set_style("height", "32px");
	view->update_now();
	CHECK(svg_cache_stats().rasterisations == now);
	memdelete(view);
	svg_clear_files();
	svg_cache_clear();
}

TEST_CASE("[HtmlUI][Replaced2] inline svg is drawn with the colour the page gives it") {
	svg_cache_clear();
	HtmlView *view = make_view("<body style='margin:0'><svg id=i width=16 height=16 viewBox='0 0 16 16' style='color:#ff0000'><rect width=16 height=16 fill=currentColor /></svg></body>");
	REQUIRE(view->get_display_list().textures.size() == 1);
	CHECK(pixel_of(view->get_display_list().textures[0], 8, 8).is_equal_approx(Color(1, 0, 0, 1)));
	view->get_element_by_id("i")->set_style("color", "#0000ff");
	view->update_now();
	REQUIRE(view->get_display_list().textures.size() == 1);
	CHECK(pixel_of(view->get_display_list().textures[0], 8, 8).is_equal_approx(Color(0, 0, 1, 1)));
	memdelete(view);
	svg_cache_clear();
}

// ---- <canvas> ----

TEST_CASE("[HtmlUI][Replaced2] a canvas shows the texture it is given") {
	HtmlView *view = make_view("<body style='margin:0'><canvas id=a width=64 height=32></canvas><canvas id=b></canvas></body>");
	CHECK(border_rect_of(view, "a").size == Size2(64, 32));
	CHECK(border_rect_of(view, "b").size == Size2(300, 150));
	CHECK(count_image_ops(view) == 0);
	Ref<Image> img = Image::create_empty(16, 8, false, Image::FORMAT_RGBA8);
	img->fill(Color(0, 1, 0, 1));
	Ref<ImageTexture> tex = ImageTexture::create_from_image(img);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->set_canvas_texture(tex);
	view->update_now();
	CHECK(a->get_canvas_texture() == tex);
	CHECK(border_rect_of(view, "a").size == Size2(64, 32)); // its attributes still decide the size
	REQUIRE(count_image_ops(view) == 1);
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_IMAGE) {
			CHECK(op.texture == tex->get_rid());
			CHECK(op.shape.rect.size == Size2(64, 32)); // object-fit: fill
		}
	}
	// With no width and height the texture's size is the canvas's.
	Ref<HtmlElement> b = view->get_element_by_id("b");
	b->set_canvas_texture(tex);
	view->update_now();
	CHECK(border_rect_of(view, "b").size == Size2(16, 8));
	b->set_canvas_texture(Ref<Texture2D>());
	view->update_now();
	CHECK(border_rect_of(view, "b").size == Size2(300, 150));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Replaced2] a canvas follows object-fit like a replaced element") {
	HtmlView *view = make_view("<body style='margin:0'><canvas id=a width=40 height=20 style='width:80px;height:80px;object-fit:contain'></canvas></body>");
	Ref<Image> img = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	Ref<ImageTexture> tex = ImageTexture::create_from_image(img);
	view->get_element_by_id("a")->set_canvas_texture(tex);
	view->update_now();
	bool found = false;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_IMAGE && op.texture == tex->get_rid()) {
			found = true;
			CHECK(op.shape.rect.size == Size2(80, 40)); // the 40x20 canvas scaled to fit 80x80
			CHECK(op.shape.rect.position == Vector2(0, 20)); // centred
		}
	}
	CHECK(found);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Replaced2] a canvas can show a SubViewport and draw into its own image") {
	HtmlView *view = make_view("<body style='margin:0'><canvas id=a></canvas><canvas id=b width=8 height=8></canvas></body>");
	SubViewport *vp = memnew(SubViewport);
	vp->set_size(Size2i(80, 40));
	view->add_child(vp);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->set_canvas_viewport(vp);
	view->update_now();
	CHECK(border_rect_of(view, "a").size == Size2(80, 40));
	CHECK(a->get_canvas_texture() == vp->get_texture());
	bool found = false;
	for (const PaintOp &op : view->get_display_list().ops) {
		found = found || (op.type == PAINT_IMAGE && op.texture == vp->get_texture()->get_rid());
	}
	CHECK(found);
	// The canvas's own pixels.
	Ref<HtmlElement> b = view->get_element_by_id("b");
	Ref<Image> image = b->get_canvas_image();
	REQUIRE(image.is_valid());
	CHECK(image->get_size() == Size2i(8, 8));
	image->fill(Color(1, 0, 0, 1));
	b->update_canvas();
	view->update_now();
	CHECK(b->get_canvas_image() == image); // the same Image every time
	CHECK(b->get_canvas_texture()->get_size() == Size2(8, 8));
	CHECK(border_rect_of(view, "b").size == Size2(8, 8));
	Ref<HtmlElement> c = view->get_element_by_id("b");
	CHECK(count_image_ops(view) == 2);
	memdelete(view);
}

// ---- resize_to_box ----

static void run_frames(int p_count) {
	for (int i = 0; i < p_count; i++) {
		SceneTree::get_singleton()->process(0.016);
	}
}

static SubViewport *add_viewport(::Node *p_parent, const Size2i &p_size) {
	SubViewport *vp = memnew(SubViewport);
	vp->set_size(p_size);
	p_parent->add_child(vp);
	return vp;
}

TEST_CASE("[HtmlUI][Replaced2][SceneTree] a canvas resizes its SubViewport to the box in device pixels") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view("<body style='margin:0'><canvas id=a style='display:block;width:200px;height:100px;padding:5px;border:2px solid'></canvas></body>");
	root->add_child(view);
	SubViewport *vp = add_viewport(root, Size2i(1280, 720));
	vp->set_size_2d_override(Size2i(640, 360));
	Ref<HtmlElement> a = view->get_element_by_id("a");

	a->set_canvas_viewport(vp);
	view->update_now();
	run_frames(2);
	CHECK(vp->get_size() == Size2i(1280, 720)); // false leaves it alone

	a->set_canvas_viewport(vp, true);
	view->update_now();
	CHECK(vp->get_size() == Size2i(200, 100)); // the content box
	CHECK(vp->get_size_2d_override() == Size2i(640, 360));
	view->update_now();
	bool found = false;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_IMAGE && op.texture == vp->get_texture()->get_rid()) {
			found = true;
			CHECK(op.shape.rect.size == Size2(200, 100)); // the whole box, whatever the viewport's first shape
		}
	}
	CHECK(found);

	a->set_attribute("style", "display:block;width:300px;height:100px");
	view->update_now();
	CHECK(vp->get_size() == Size2i(300, 100)); // layout

	view->set_scale(Size2(2, 2));
	run_frames(1);
	CHECK(vp->get_size() == Size2i(600, 200)); // the view's transform
	view->set_scale(Size2(1, 1));
	CanvasLayer *layer = memnew(CanvasLayer);
	root->add_child(layer);
	view->reparent(layer, false);
	view->update_now();
	run_frames(2);
	layer->set_transform(Transform2D().scaled(Size2(1.5, 1.5))); // no notification reaches the view
	run_frames(1);
	CHECK(vp->get_size() == Size2i(450, 150));

	a->set_canvas_viewport(vp, true, Vector2i(150, 0));
	view->update_now();
	CHECK(vp->get_size() == Size2i(150, 50)); // capped, keeping the shape
	a->set_canvas_viewport(vp, true, Vector2i(400, 100));
	view->update_now();
	CHECK(vp->get_size() == Size2i(300, 100));

	// Nothing changed: no viewport resize and no frame of the view's own.
	run_frames(40);
	const uint64_t worked = view->get_frames_worked_for_test();
	SIGNAL_WATCH(vp, "size_changed");
	run_frames(20);
	CHECK(view->get_frames_worked_for_test() == worked);
	SIGNAL_CHECK_FALSE("size_changed");
	SIGNAL_UNWATCH(vp, "size_changed");

	// Hidden, without a box or zero-size: the last size stays.
	view->hide();
	layer->set_transform(Transform2D());
	run_frames(2);
	CHECK(vp->get_size() == Size2i(300, 100));
	view->show();
	run_frames(2);
	CHECK(vp->get_size() == Size2i(300, 100)); // still 300x100 px of box at scale 1
	a->set_attribute("style", "display:none");
	view->update_now();
	CHECK(vp->get_size() == Size2i(300, 100));
	a->set_attribute("style", "display:block;width:0;height:0");
	view->update_now();
	CHECK(vp->get_size() == Size2i(300, 100));

	memdelete(vp); // a freed viewport
	a->set_attribute("style", "display:block;width:80px;height:40px");
	view->update_now();
	run_frames(2);
	a->set_canvas_viewport(nullptr, true);
	view->update_now();
	memdelete(layer);
}

TEST_CASE("[HtmlUI][Replaced2][SceneTree] a resized canvas keeps its natural size, and the last canvas given a viewport sizes it") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view("<body style='margin:0'><canvas id=a style='display:block'></canvas><canvas id=b style='display:block;width:50px;height:30px'></canvas></body>");
	root->add_child(view);
	view->set_scale(Size2(2, 2));
	SubViewport *vp = add_viewport(root, Size2i(80, 40));
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");

	a->set_canvas_viewport(vp, true);
	view->update_now();
	view->update_now();
	run_frames(3);
	CHECK(border_rect_of(view, "a").size == Size2(80, 40)); // not growing with the viewport
	CHECK(vp->get_size() == Size2i(160, 80));
	a->set_canvas_viewport(vp, true); // given again
	view->update_now();
	run_frames(2);
	CHECK(border_rect_of(view, "a").size == Size2(80, 40));

	b->set_canvas_viewport(vp, true);
	view->update_now();
	run_frames(3);
	CHECK(vp->get_size() == Size2i(100, 60)); // b has it now
	b->set_canvas_texture(Ref<Texture2D>());
	view->update_now();
	run_frames(2);
	CHECK(vp->get_size() == Size2i(160, 80)); // and a again once b lets go

	memdelete(view);
	run_frames(2);
	memdelete(vp);
}

// ---- <video> ----

TEST_CASE("[HtmlUI][Replaced2][Audio] a video element has a player, a default size and the script API") {
	HtmlView *view = make_view("<body style='margin:0'><video id=v src='res://does_not_exist.ogv' autoplay loop muted></video><video id=w width=64 height=48></video></body>");
	CHECK(border_rect_of(view, "v").size == Size2(300, 150));
	CHECK(border_rect_of(view, "w").size == Size2(64, 48));
	Ref<HtmlElement> v = view->get_element_by_id("v");
	VideoStreamPlayer *player = v->get_video_player();
	REQUIRE(player != nullptr);
	CHECK(player->get_stream().is_null()); // there is no such file
	CHECK(v->is_paused());
	CHECK_FALSE(v->has_ended());
	CHECK(v->get_duration() == 0.0);
	CHECK(v->get_current_time() == 0.0);
	CHECK(v->is_muted());
	v->set_muted(false);
	CHECK_FALSE(v->is_muted());
	v->set_volume(0.5f);
	CHECK(v->get_volume() == 0.5f);
	v->play(); // nothing to play: stays paused, no crash
	CHECK(v->is_paused());
	CHECK(view->get_element_by_id("w")->get_video_player() != nullptr);
	// Taking the element out takes its player with it.
	v->remove();
	view->update_now();
	view->get_element_by_id("w")->set_attribute("src", "res://nope.ogv");
	view->update_now();
	int players = 0;
	for (int i = 0; i < view->get_child_count(true); i++) {
		players += Object::cast_to<VideoStreamPlayer>(view->get_child(i, true)) ? 1 : 0;
	}
	CHECK(players == 1);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][Replaced2][Audio] a video plays from a file through the gate and shows its poster first") {
	// The clip and the poster are in the pixel harness's art folder (a 2 s, 96x64 Theora clip); the test needs the state machine and
	// the gate, not the decoded frames.
	// The harness makes an AudioServer only for the [Audio] suites, which have no scene tree: this test makes its own.
	const bool own_server = !AudioServer::get_singleton();
	if (own_server) {
		AudioDriverManager::initialize(AudioDriverManager::get_driver_count() - 1); // the last one is the dummy driver
		memnew(AudioServer)->init();
	}
	const String dir = "res://modules/html_ui/tests/pixel/art";
	REQUIRE_MESSAGE(FileAccess::exists(dir + "/clip.ogv"), "the test clip is missing");
	HtmlView *view = memnew(HtmlView);
	SceneTree::get_singleton()->get_root()->add_child(view); // a player only plays inside a tree
	view->set_size(Size2(800, 600));
	view->load_html_string("<body style='margin:0'><video id=v src='" + dir + "/clip.ogv' poster='" + dir + "/poster.png'></video></body>");
	view->update_now();
	view->update_now(); // the first pass makes the player, the second lays the box out with the poster's size
	Ref<HtmlElement> v = view->get_element_by_id("v");
	VideoStreamPlayer *player = v->get_video_player();
	REQUIRE(player != nullptr);
	REQUIRE(player->get_stream().is_valid());
	CHECK(v->get_duration() > 1.5);
	CHECK(v->is_paused());
	CHECK(count_image_ops(view) == 1); // the poster: no frame yet
	CHECK(border_rect_of(view, "v").size == Size2(96, 64)); // the poster's size, the box a video has before it knows its frames
	v->play();
	CHECK_FALSE(v->is_paused());
	CHECK(player->is_playing());
	v->pause();
	CHECK(v->is_paused());
	v->play();
	CHECK_FALSE(v->is_paused());
	v->set_current_time(1.0);
	CHECK(v->get_current_time() >= 0.99);
	memdelete(view);

	// The gate comes first: the same page with the video outside the allowed roots plays nothing.
	view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	PackedStringArray roots;
	roots.push_back("user://");
	view->set_allowed_roots(roots);
	view->load_html_string("<video id=v src='" + dir + "/clip.ogv'></video>");
	ERR_PRINT_OFF;
	view->update_now();
	ERR_PRINT_ON;
	REQUIRE(view->get_element_by_id("v")->get_video_player() != nullptr);
	CHECK(view->get_element_by_id("v")->get_video_player()->get_stream().is_null());
	memdelete(view);
	if (own_server) {
		AudioServer::get_singleton()->finish();
		memdelete(AudioServer::get_singleton());
	}
}

// ---- <iframe> ----

TEST_CASE("[HtmlUI][Replaced2] an iframe is a nested view sized as a replaced element") {
	write_text("user://replaced2_frame.html", "<body style='margin:8px'><p id=in>inside</p></body>");
	HtmlView *view = make_view("<body style='margin:0'><iframe id=f src='user://replaced2_frame.html' width=200 height=100></iframe><iframe id=g style='border:0;width:50px;height:30px'></iframe></body>");
	CHECK(border_rect_of(view, "f").size == Size2(204, 104)); // the 2px inset border is outside the 200x100 content
	CHECK(border_rect_of(view, "g").size == Size2(50, 30));
	Ref<HtmlElement> f = view->get_element_by_id("f");
	HtmlView *inner = f->get_frame_view();
	REQUIRE(inner != nullptr);
	CHECK(inner->get_size() == Size2(200, 100));
	CHECK(inner->get_position() == Vector2(2, 2));
	inner->update_now();
	CHECK(inner->get_element_by_id("in").is_valid());
	CHECK(inner->get_element_by_id("in")->get_text_content() == "inside");
	CHECK(view->get_element_by_id("in").is_null()); // its document is its own
	memdelete(view);
}

TEST_CASE("[HtmlUI][Replaced2] an iframe loads only what the gate lets the page read") {
	write_text("user://replaced2_frame2.html", "<p id=in>inside</p>");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	PackedStringArray roots;
	roots.push_back("res://");
	view->set_allowed_roots(roots);
	view->load_html_string("<iframe id=f src='user://replaced2_frame2.html'></iframe>");
	ERR_PRINT_OFF;
	view->update_now();
	ERR_PRINT_ON;
	HtmlView *inner = view->get_element_by_id("f")->get_frame_view();
	REQUIRE(inner != nullptr);
	inner->update_now();
	CHECK(inner->get_element_by_id("in").is_null()); // refused
	roots.push_back("user://");
	view->set_allowed_roots(roots);
	view->get_element_by_id("f")->set_attribute("src", "user://replaced2_frame2.html?again");
	view->update_now();
	memdelete(view);
}

TEST_CASE("[HtmlUI][Replaced2] iframe sandbox and srcdoc map onto the nested view's limits") {
	HtmlView *view = make_view("<iframe id=a srcdoc='<p id=in>x</p>' sandbox></iframe><iframe id=b srcdoc='<p>x</p>' sandbox='allow-scripts allow-same-origin'></iframe><iframe id=c srcdoc='<p>x</p>'></iframe>");
	HtmlView *a = view->get_element_by_id("a")->get_frame_view();
	HtmlView *b = view->get_element_by_id("b")->get_frame_view();
	HtmlView *c = view->get_element_by_id("c")->get_frame_view();
	REQUIRE(a != nullptr);
	REQUIRE(b != nullptr);
	REQUIRE(c != nullptr);
	CHECK(a->get_sandbox());
	CHECK_FALSE(a->get_script_handlers_enabled());
	CHECK(b->get_sandbox());
	CHECK(b->get_script_handlers_enabled());
	CHECK(b->get_allowed_roots() == view->get_allowed_roots()); // same-origin keeps the parent's roots
	CHECK_FALSE(c->get_sandbox());
	a->update_now();
	CHECK(a->get_element_by_id("in").is_valid());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Replaced2] iframes nest only as deep as the limit") {
	write_text("user://replaced2_deep.html", "<iframe id=n src='user://replaced2_deep.html'></iframe>");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->set_max_iframe_depth(2);
	view->load_html_string("<iframe id=n src='user://replaced2_deep.html'></iframe>");
	view->update_now();
	HtmlView *one = view->get_element_by_id("n")->get_frame_view();
	REQUIRE(one != nullptr);
	one->update_now();
	HtmlView *two = one->get_element_by_id("n")->get_frame_view();
	REQUIRE(two != nullptr);
	two->update_now();
	ERR_PRINT_OFF;
	CHECK(two->get_element_by_id("n")->get_frame_view() == nullptr); // the third level stays empty
	ERR_PRINT_ON;
	memdelete(view);
}

} // namespace TestHtmlUIReplaced2
