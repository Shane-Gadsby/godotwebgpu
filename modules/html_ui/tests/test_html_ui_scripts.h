/**************************************************************************/
/*  test_html_ui_scripts.h                                                */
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

#include "scene/resources/font.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Per-script font fallback, language-dependent glyph forms, and line breaking of text without spaces. The fonts are the engine's
// own (the editor's fallback faces), so the faces a glyph comes from can be named.

namespace TestHtmlUIScripts {

using namespace HtmlUI;

struct Page {
	HtmlView *view = nullptr;

	Page(const String &p_html, int p_width = 800) {
		Ref<FontFile> latin;
		latin.instantiate();
		REQUIRE(latin->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2") == OK);
		FontResolver::clear_font_faces();
		FontResolver::register_font_face("ScriptsLatin", 400, FONT_STYLE_NORMAL, latin);
		view = memnew(HtmlView);
		view->set_size(Size2(p_width, 600));
		view->load_html_string("<style>body{margin:0;font:16px ScriptsLatin} p{margin:0}</style>" + p_html);
		view->update_now();
	}
	~Page() {
		memdelete(view);
		FontResolver::clear_font_faces();
		HtmlView::clear_fallback_fonts();
	}

	const Box &text_box_of(const String &p_id) {
		const NodeId text = view->get_dom().get(view->get_element_by_id(p_id)->get_node()).first_child;
		const LayoutTree &t = view->get_layout_tree();
		REQUIRE(t.node_to_box.has(text));
		return t.boxes[t.node_to_box[text]];
	}

	// The font a character was drawn with: the first glyph of the element's text.
	RID font_of(const String &p_id) {
		const Box &box = text_box_of(p_id);
		REQUIRE(box.text_fragments.size() >= 1);
		const Glyph *g = TS->shaped_text_get_glyphs(box.text_fragments[0].shaped);
		REQUIRE(TS->shaped_text_get_glyph_count(box.text_fragments[0].shaped) >= 1);
		return g[0].font_rid;
	}
};

static String chr(int p_code) {
	return String::chr(p_code);
}

// The expected widths and faces are those of the Linux test fonts (Noto CJK and the other Noto faces CI installs, as
// Chrome's Linux layout tests use); other systems fall back to faces with other metrics.
#ifdef LINUXBSD_ENABLED
TEST_CASE("[HtmlUI][Scripts] every script falls back to a face that has its letters, and a different one each") {
	Page p(
			"<p id='lat'>" + chr(0x41) + "</p><p id='he'>" + chr(0x5D0) + "</p><p id='ar'>" + chr(0x627) + "</p><p id='th'>" + chr(0xE01) + "</p>"
																																			"<p id='hi'>" +
			chr(0x915) + "</p><p id='bn'>" + chr(0x995) + "</p><p id='ka'>" + chr(0x10D0) + "</p><p id='ta'>" + chr(0xB95) + "</p>"
																															 "<p id='han'>" +
			chr(0x6F22) + "</p><p id='kana'>" + chr(0x30AB) + "</p><p id='hangul'>" + chr(0xD55C) + "</p>");
	struct Probe {
		const char *id;
		int code;
	};
	const Probe probes[] = { { "he", 0x5D0 }, { "ar", 0x627 }, { "th", 0xE01 }, { "hi", 0x915 }, { "bn", 0x995 }, { "ka", 0x10D0 }, { "ta", 0xB95 }, { "han", 0x6F22 }, { "kana", 0x30AB }, { "hangul", 0xD55C } };
	const RID latin = p.font_of("lat");
	HashSet<RID> seen;
	for (const Probe &pr : probes) {
		INFO(String(pr.id));
		const RID f = p.font_of(pr.id);
		if (String(pr.id) != "he") { // Inter has its own Hebrew
			CHECK(f != latin);
		}
		CHECK(TS->font_has_char(f, pr.code));
		seen.insert(f);
	}
	// Arabic, Thai, Devanagari, Bengali, Georgian, Tamil and the CJK fallback are the faces the page's own font hands over to.
	CHECK(seen.size() >= 7);
}
#endif // LINUXBSD_ENABLED

// The built-in Japanese and CJK faces are the editor's fonts (font_resolver.cpp, make_builtin_fallbacks()): not in an export template.
#ifdef TOOLS_ENABLED
TEST_CASE("[HtmlUI][Scripts] lang picks the face for a Han character: Japanese and Chinese forms differ") {
	const String han = chr(0x76F4);
	Page p("<p id='ja' lang='ja'>" + han + "</p><p id='hans' lang='zh-Hans'>" + han + "</p><p id='hant' lang='zh_TW'>" + han + "</p><div lang='ja-JP'><p><span id='inh'>" + han + "</span></p></div><p id='none'>" + han + "</p>");
	const RID ja = p.font_of("ja");
	const RID hans = p.font_of("hans");
	CHECK(TS->font_has_char(ja, 0x76F4));
	CHECK(TS->font_has_char(hans, 0x76F4));
	CHECK(ja != hans);
	CHECK(p.font_of("inh") == ja); // lang is inherited, and ja-JP is ja
	CHECK(p.font_of("hant") == hans); // no Traditional face of its own: the general CJK one
	CHECK(p.font_of("none") == hans);
}
#endif // TOOLS_ENABLED

TEST_CASE("[HtmlUI][Scripts] a project fallback list for a language comes before the built-in faces") {
	const String han = chr(0x76F4);
	Ref<FontFile> custom;
	custom.instantiate();
	REQUIRE(custom->load_dynamic_font("thirdparty/fonts/DroidSansJapanese.woff2") == OK);
	TypedArray<Font> list;
	list.push_back(custom);
	HtmlView::set_fallback_fonts(list, "ko");
	Page p("<p id='ko' lang='ko'>" + han + "</p><p id='zh' lang='zh'>" + han + "</p>");
	// For Korean text the project's face is the one that draws it; for Chinese the list is not consulted.
	CHECK(p.font_of("ko") != p.font_of("zh"));
	CHECK(TS->font_has_char(p.font_of("ko"), 0x76F4));
}

TEST_CASE("[HtmlUI][Scripts] text with no spaces breaks where the text server's dictionary says (Thai, CJK)") {
	String thai;
	// "somewhere in a long sentence": a run of Thai words with no spaces.
	const int words[] = { 0xE2A, 0xE27, 0xE31, 0xE2A, 0xE14, 0xE35, 0xE04, 0xE23, 0xE31, 0xE1A, 0xE1C, 0xE21, 0xE0A, 0xE37, 0xE48, 0xE2D, 0xE1C, 0xE21 };
	for (int i = 0; i < 6; i++) {
		for (int c : words) {
			thai += chr(c);
		}
	}
	String cjk;
	for (int i = 0; i < 40; i++) {
		cjk += chr(0x6F22 + i);
	}
	Page p("<p id='thai' lang='th' style='width:120px'>" + thai + "</p><p id='cjk' lang='zh' style='width:120px'>" + cjk + "</p>"
																														   "<p id='keep' lang='zh' style='width:120px;word-break:keep-all'>" +
			cjk + "</p>");
	auto lines = [&](const String &p_id) {
		const Box &b = p.view->get_layout_tree().boxes[p.view->get_layout_tree().node_to_box[p.view->get_element_by_id(p_id)->get_node()]];
		return (int)b.lines.size();
	};
	CHECK(lines("thai") > 1);
	CHECK(lines("cjk") > 1);
	CHECK(lines("keep") == 1); // keep-all: no break between ideographs
}

} // namespace TestHtmlUIScripts
