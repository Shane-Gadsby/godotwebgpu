/**************************************************************************/
/*  test_html_ui_font_work.h                                              */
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
#include "core/os/os.h"
#include "scene/resources/font.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/font_stats.h"
#include "modules/html_ui/layout/layout_internal.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/view/html_view.h"

// Task 708 (item 31 of the first-principles review, TXT-5, 6, 10, 12, 13, 14): fonts are remembered per style, hashed once per file,
// and shared between views. Each case counts what the font code did (layout/font_stats.h) and asserts the count that follows from the
// work being once per file and once per style; the count before the change is in the message of the case (see the pending note).

namespace TestHtmlUIFontWork {

using namespace HtmlUI;

static const char *INTER = "res://modules/html_ui/tests/pixel/fonts/Inter_Regular.woff2";
static const char *INTER_BOLD = "res://modules/html_ui/tests/pixel/fonts/Inter_Bold.woff2";
static const char *HEBREW = "res://modules/html_ui/tests/pixel/fonts/NotoSansHebrew_Regular.woff2";

// A new FontFile of a file's bytes (never in the resource cache: its own instance, as a sandboxed page's face is).
static Ref<FontFile> face_of(const char *p_path) {
	Ref<FontFile> f;
	f.instantiate();
	REQUIRE_MESSAGE(f->load_dynamic_font(p_path) == OK, "cannot load the test font");
	return f;
}

static ComputedStyle style_of(const String &p_family, int p_weight = 400, FontStyle p_style = FONT_STYLE_NORMAL) {
	ComputedStyle s;
	s.font_family.push_back(p_family);
	s.font_family.push_back("sans-serif");
	s.font_weight = p_weight;
	s.font_style = p_style;
	return s;
}

// The FontFile instances behind a font chain, base fonts and fallbacks, each once.
static void collect_files(const Ref<Font> &p_font, HashSet<ObjectID> &r_files, int p_depth = 0) {
	if (p_font.is_null() || p_depth > 8) {
		return;
	}
	if (Ref<FontFile> ff = p_font; ff.is_valid()) {
		if (ff->get_data().size() > 0) {
			r_files.insert(ff->get_instance_id());
		}
	}
	if (Ref<FontVariation> fv = p_font; fv.is_valid()) {
		collect_files(fv->get_base_font(), r_files, p_depth + 1);
	}
	const TypedArray<Font> fallbacks = p_font->get_fallbacks();
	for (int i = 0; i < fallbacks.size(); i++) {
		collect_files(fallbacks[i], r_files, p_depth + 1);
	}
}

// TXT-5. Before: every chain hashed the bytes of its base font and of each fallback again (the key of a chain recursed past the memo).
TEST_CASE("[HtmlUI][FontWork] the font key hashes each font file once, not once per chain that uses it") {
	FontResolver::clear_font_faces(true);
	Ref<FontFile> a = face_of(INTER);
	Ref<FontFile> b = face_of(INTER_BOLD);
	Ref<FontFile> c = face_of(HEBREW);
	FontResolver::register_font_face("Wa", 400, FONT_STYLE_NORMAL, a);
	FontResolver::register_font_face("Wb", 400, FONT_STYLE_NORMAL, b);
	FontResolver::register_font_face("Wc", 400, FONT_STYLE_NORMAL, c);
	Vector<ComputedStyle> styles;
	for (const String &fam : Vector<String>{ "Wa", "Wb", "Wc" }) {
		styles.push_back(style_of(fam, 400));
		styles.push_back(style_of(fam, 700));
		styles.push_back(style_of(fam, 400, FONT_STYLE_ITALIC));
	}
	HashSet<ObjectID> files;
	Vector<Ref<Font>> chains;
	for (const ComputedStyle &s : styles) {
		const Ref<Font> f = FontResolver::resolve(s);
		REQUIRE(f.is_valid());
		chains.push_back(f);
		collect_files(f, files);
	}
	const FontWorkStats before = font_work_stats();
	for (const Ref<Font> &f : chains) {
		paragraph_font_key(f);
	}
	const FontWorkStats after = font_work_stats();
	const int64_t hashed = after.file_hashes - before.file_hashes;
	MESSAGE("TXT-5: ", chains.size(), " chains over ", files.size(), " distinct font files: ", hashed, " file hashes, ", after.bytes_hashed - before.bytes_hashed, " bytes");
	CHECK_MESSAGE(hashed <= (int64_t)files.size(), "a file was hashed more than once: ", hashed, " hashes of ", files.size(), " files");
	// The same chains again hash nothing.
	for (const Ref<Font> &f : chains) {
		paragraph_font_key(f);
	}
	CHECK(font_work_stats().file_hashes == after.file_hashes);
	FontResolver::clear_font_faces(true);
}

// TXT-6. Before: each call hashed the family names again (and looked two tables up).
TEST_CASE("[HtmlUI][FontWork] a style remembers its font: the family names are hashed once, not at every look-up") {
	FontResolver::clear_font_faces(true);
	Ref<FontFile> a = face_of(INTER);
	FontResolver::register_font_face("Wd", 400, FONT_STYLE_NORMAL, a);
	ComputedStyle s = style_of("Wd");
	s.font_size = 16.0f;
	measure_font_metrics(s); // the first look-up makes the chain
	const FontWorkStats before = font_work_stats();
	for (int i = 0; i < 200; i++) {
		measure_font_metrics(s);
		FontResolver::resolve(s);
	}
	const FontWorkStats after = font_work_stats();
	MESSAGE("TXT-6: 400 look-ups of one style: ", after.family_name_hashes - before.family_name_hashes, " family names hashed, ", after.chain_lookups - before.chain_lookups, " lookups");
	CHECK(after.family_name_hashes - before.family_name_hashes <= 2);

	// A style that is changed is looked up afresh, and finds what its new family is.
	const Ref<Font> first = FontResolver::resolve(s);
	s.font_family.clear();
	s.font_family.push_back("sans-serif");
	const Ref<Font> second = FontResolver::resolve(s);
	CHECK(first != second);
	s.font_family.clear();
	s.font_family.push_back("Wd");
	s.font_family.push_back("sans-serif");
	CHECK(FontResolver::resolve(s) == first);
	s.font_weight = 700;
	CHECK(FontResolver::resolve(s) != first);

	// Fonts that change under a style are not remembered by it.
	FontResolver::clear_font_faces(true);
	FontResolver::register_font_face("Wd", 400, FONT_STYLE_NORMAL, face_of(INTER_BOLD));
	s.font_weight = 400;
	CHECK(FontResolver::resolve(s) != first);
	FontResolver::clear_font_faces(true);
}

// TXT-10. Before: the first `ch` length rendered a "0" at 1000 px into a new glyph atlas of that font.
TEST_CASE("[HtmlUI][FontWork] a ch length measures the advance of 0 without rasterising it") {
	FontResolver::clear_font_faces(true);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 200));
	view->load_html_string(String("<style>@font-face{font-family:Wch;src:url(") + INTER + ")}</style><body style='margin:0;font-family:Wch;font-size:20px'><div id='b' style='width:20ch;height:10px'></div>");
	view->update_now();
	Ref<HtmlElement> box = view->get_element_by_id("b");
	REQUIRE(box.is_valid());
	const Rect2 r = box->get_bounding_rect();
	CHECK(r.size.x > 100.0f);
	// The advance of "0" the way a ch length asks for it, for a style of this font, and the glyph atlases the font has at 1000 px after it.
	ComputedStyle s;
	s.font_family.push_back("Wch");
	s.font_size = 20.0f;
	const float zero_advance = measure_zero_advance(s);
	const Ref<Font> font = FontResolver::resolve(s);
	REQUIRE(font.is_valid());
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	const auto textures_at_1000 = [&](const Ref<Font> &p_font) {
		int64_t textures = 0;
		const TypedArray<RID> rids = p_font->get_rids();
		for (int i = 0; i < rids.size(); i++) {
			textures += ts->font_get_texture_count(rids[i], Vector2i(1000, 0));
		}
		return textures;
	};
	const int64_t textures = textures_at_1000(font);
	// What asking the font for the glyph does (the way the measurement was made): a control, a font of its own.
	Ref<FontFile> same = face_of(INTER);
	same->set_hinting(TextServer::HINTING_NONE);
	same->set_subpixel_positioning(TextServer::SUBPIXEL_POSITIONING_ONE_QUARTER);
	const float glyph_advance = same->get_char_size('0', 1000).x * 20.0f / 1000.0f;
	MESSAGE("TXT-10: width of 20ch = ", r.size.x, " px; 20 x zero advance of the glyph = ", 20.0f * glyph_advance, "; textures at 1000 px: ", textures, " (a font asked for the glyph's advance: ", textures_at_1000(same), "); zero measures: ", font_work_stats().zero_measures);
	CHECK_MESSAGE(textures == 0, "the font has glyph atlases at 1000 px: ", textures);
	// The width is the advance the glyph has, whichever way it is read (Chrome: the advance of the "0" glyph).
	CHECK_MESSAGE(Math::abs(zero_advance - glyph_advance) < 0.01f, "advance of 0 at 20 px: ", zero_advance, ", of the glyph: ", glyph_advance);
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

// TXT-12. Before: each sandboxed view read the font file into a new FontFile.
TEST_CASE("[HtmlUI][FontWork] sandboxed views of one page share the font file they read") {
	FontResolver::clear_font_faces(true);
	const String html = String("<style>@font-face{font-family:Sbx;src:url(") + INTER + ")}body{font-family:Sbx}</style><p id='t'>Hello</p>";
	const FontWorkStats before = font_work_stats();
	Vector<HtmlView *> views;
	for (int i = 0; i < 10; i++) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(300, 100));
		view->set_sandbox(true);
		PackedStringArray roots;
		roots.push_back("res://modules/html_ui/tests/pixel/fonts");
		view->set_allowed_roots(roots);
		view->load_html_string(html);
		view->update_now();
		views.push_back(view);
	}
	const FontWorkStats after = font_work_stats();
	MESSAGE("TXT-12: 10 sandboxed views: ", after.font_files_read - before.font_files_read, " font files read, ", after.font_file_bytes_read - before.font_file_bytes_read, " bytes");
	CHECK_MESSAGE(after.font_files_read - before.font_files_read == 1, "font files read: ", after.font_files_read - before.font_files_read);
	// The one font is the one every view resolves: the text is drawn in it.
	ComputedStyle s = style_of("Sbx");
	CHECK(FontResolver::resolve(s).is_valid());
	for (HtmlView *v : views) {
		memdelete(v);
	}
	FontResolver::clear_font_faces(true);
}

static String faces_css(const char *p_a, const char *p_b) {
	return String("@font-face{font-family:Pg;src:url(") + p_a + ")}@font-face{font-family:Pg;font-weight:700;src:url(" + p_b + ")}body{margin:0;font-family:Pg}";
}

static String two_face_page(const char *p_a, const char *p_b) {
	return "<style id='s'>" + faces_css(p_a, p_b) + "</style><p id='t'>Hello <b>bold</b></p><input id='i' value='abc'>";
}

static HtmlView *page_view(const char *p_a, const char *p_b) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 100));
	view->load_html_string(two_face_page(p_a, p_b));
	view->update_now();
	return view;
}

// A style sheet edit: the view registers its @font-face rules again (the faces are the same), then lays out.
static void edit_sheet(HtmlView *p_view, const char *p_a, const char *p_b, int p_i) {
	p_view->get_element_by_id("s")->set_text_content(faces_css(p_a, p_b) + "p{padding-left:" + itos(p_i % 7) + "px}");
	p_view->update_now();
}

// TXT-14. Before: each reader inflated the whole WOFF2 file, again after every clear of the metrics.
TEST_CASE("[HtmlUI][FontWork] a WOFF2 file is inflated once to read its tables, however often the metrics are cleared") {
	FontResolver::clear_font_faces(true);
	const FontWorkStats start = font_work_stats();
	HtmlView *view = page_view(INTER, INTER_BOLD);
	const FontWorkStats first = font_work_stats();
	MESSAGE("TXT-14: first layout: ", first.brotli_inflates - start.brotli_inflates, " inflates, ", first.brotli_bytes - start.brotli_bytes, " bytes, ", first.table_reads - start.table_reads, " table reads");
	// A text field and the line gap of the faces read the same file: one inflate each, 2 faces here (the theme's own font is not WOFF2 in a test run).
	CHECK_MESSAGE(first.brotli_inflates - start.brotli_inflates <= 2, "inflates for the first layout: ", first.brotli_inflates - start.brotli_inflates);
	// Another page with other faces comes, and each page edits its sheet in turn: its faces are registered again each time.
	HtmlView *other = page_view(HEBREW, INTER);
	for (int i = 0; i < 3; i++) {
		edit_sheet(view, INTER, INTER_BOLD, i);
		edit_sheet(other, HEBREW, INTER, i);
	}
	const FontWorkStats mid = font_work_stats();
	for (int i = 3; i < 9; i++) {
		edit_sheet(view, INTER, INTER_BOLD, i);
		edit_sheet(other, HEBREW, INTER, i);
	}
	const FontWorkStats end = font_work_stats();
	MESSAGE("TXT-14: 12 edits of two pages: ", end.brotli_inflates - mid.brotli_inflates, " inflates and ", end.table_reads - mid.table_reads, " table reads in the last 12");
	CHECK_MESSAGE(end.brotli_inflates - mid.brotli_inflates == 0, "WOFF2 files inflated again: ", end.brotli_inflates - mid.brotli_inflates);
	CHECK(end.table_reads - mid.table_reads == 0);
	memdelete(other);
	memdelete(view);
	FontResolver::clear_font_faces(true);
}

// TXT-13. Before: a view that registered other faces made the first one resolve its chains again, and the pages drew with each other's
// fonts (the table was the last one registered).
TEST_CASE("[HtmlUI][FontWork] two pages with different @font-face lists do not make each other resolve again") {
	FontResolver::clear_font_faces(true);
	HtmlView *a = page_view(INTER, INTER_BOLD);
	const float a_width = a->get_element_by_id("t")->get_bounding_rect().size.x;
	HtmlView *b = page_view(HEBREW, INTER);
	const float b_width = b->get_element_by_id("t")->get_bounding_rect().size.x;
	CHECK_MESSAGE(a_width > 0.0f, "widths ", a_width, " and ", b_width);
	CHECK(b_width > 0.0f);
	for (int i = 0; i < 2; i++) {
		edit_sheet(a, INTER, INTER_BOLD, i);
		edit_sheet(b, HEBREW, INTER, i);
	}
	const FontWorkStats before = font_work_stats();
	for (int i = 2; i < 8; i++) {
		edit_sheet(a, INTER, INTER_BOLD, i);
		edit_sheet(b, HEBREW, INTER, i);
	}
	const FontWorkStats after = font_work_stats();
	MESSAGE("TXT-13: 12 edits of two pages: ", after.chains_built - before.chains_built, " chains built, ", after.table_reads - before.table_reads, " table reads, ", after.brotli_inflates - before.brotli_inflates, " inflates");
	CHECK_MESSAGE(after.chains_built - before.chains_built == 0, "chains built again: ", after.chains_built - before.chains_built);
	CHECK(after.table_reads - before.table_reads == 0);
	CHECK(after.brotli_inflates - before.brotli_inflates == 0);
	// Each page keeps its own fonts: the text is as wide as when the page was alone.
	edit_sheet(b, HEBREW, INTER, 0);
	a->get_element_by_id("t")->set_text_content("Hello bold");
	a->update_now();
	b->get_element_by_id("t")->set_text_content("Hello bold");
	b->update_now();
	const float a_again = a->get_element_by_id("t")->get_bounding_rect().size.x;
	CHECK_MESSAGE(Math::abs(a_again - a_width) < 0.01f, "page A was ", a_width, " wide, now ", a_again, " (page B's fonts are ", b->get_element_by_id("t")->get_bounding_rect().size.x, " wide)");
	memdelete(a);
	memdelete(b);
	FontResolver::clear_font_faces(true);
}

} // namespace TestHtmlUIFontWork
