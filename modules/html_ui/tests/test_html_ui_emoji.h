/**************************************************************************/
/*  test_html_ui_emoji.h                                                  */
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

#include "core/os/os.h"
#include "scene/resources/font.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Emoji and symbols (task 244): which face draws a code point or an emoji sequence, in the order Chrome's fallback has:
// the page's families, then for text presentation the other text faces and last the emoji face, for emoji presentation
// (emoji by default, VS16, keycap, flag, skin tone, ZWJ sequence) a colour face only. The tests that must not depend on the
// machine run with the platform's fonts off and a six KB colour font of their own (fonts/TestEmoji.ttf, made by
// fonts/make_test_emoji.py); the ones that ask the platform skip themselves where it has no suitable font.

namespace TestHtmlUIEmoji {

using namespace HtmlUI;

static String chr(int p_code) {
	return String::chr(p_code);
}

// A page of one paragraph per sample, set in Inter (which has U+2764 and the arrows but no emoji), with the test colour font as the
// emoji face and the platform's fonts off unless p_system is set.
struct Page {
	HtmlView *view = nullptr;
	Ref<FontFile> emoji;
	bool restore_system = true;

	Page(const Vector<String> &p_samples, bool p_system = false, bool p_emoji_font = true) {
		restore_system = HtmlView::is_system_fonts_enabled();
		HtmlView::set_system_fonts_enabled(p_system);
		HtmlView::clear_fallback_fonts();
		if (p_emoji_font) {
			emoji.instantiate();
			REQUIRE(emoji->load_dynamic_font("modules/html_ui/tests/fonts/TestEmoji.ttf") == OK);
			HtmlView::set_emoji_font(emoji);
		}
		String body = "<style>@font-face{font-family:TestLatin;src:url(res://modules/html_ui/tests/pixel/fonts/Inter_Regular.woff2)}body{margin:0;font:16px TestLatin} p{margin:0}</style>";
		for (int i = 0; i < p_samples.size(); i++) {
			body += "<p id='s" + itos(i) + "'>" + p_samples[i] + "</p>";
		}
		view = memnew(HtmlView);
		view->set_size(Size2(800, 600));
		view->load_html_string(body);
		view->update_now();
	}
	~Page() {
		memdelete(view);
		FontResolver::clear_font_faces();
		HtmlView::clear_fallback_fonts();
		HtmlView::set_system_fonts_enabled(restore_system);
	}

	// The glyphs of sample i, as the text server shaped them (a hex box has no font).
	Vector<Glyph> glyphs_of(int p_i) {
		const NodeId text = view->get_dom().get(view->get_element_by_id("s" + itos(p_i))->get_node()).first_child;
		const LayoutTree &t = view->get_layout_tree();
		REQUIRE(t.node_to_box.has(text));
		const Box &box = t.boxes[t.node_to_box[text]];
		REQUIRE(box.text_fragments.size() >= 1);
		Vector<Glyph> out;
		for (const TextFragment &frag : box.text_fragments) {
			const Glyph *g = TS->shaped_text_get_glyphs(frag.shaped);
			for (int k = 0; k < TS->shaped_text_get_glyph_count(frag.shaped); k++) {
				out.push_back(g[k]);
			}
		}
		return out;
	}

	// "text" (a font that is not the emoji face), "emoji" (the colour face) or "hex" (no font: a box with the code point).
	static String kind_of(const Glyph &p_g) {
		if (!p_g.font_rid.is_valid()) {
			return "hex";
		}
		return TS->font_get_name(p_g.font_rid) == "TestEmoji" ? "emoji" : "text";
	}

	// The kinds of every glyph that draws something (zero-width joiners and selectors have glyphs too, in the emoji face).
	String kinds(int p_i) {
		String out;
		for (const Glyph &g : glyphs_of(p_i)) {
			if (!out.is_empty()) {
				out += " ";
			}
			out += kind_of(g);
		}
		return out;
	}

	bool all_emoji(int p_i) {
		const Vector<Glyph> g = glyphs_of(p_i);
		for (const Glyph &x : g) {
			if (kind_of(x) != "emoji") {
				return false;
			}
		}
		return g.size() > 0;
	}
};

TEST_CASE("[HtmlUI][Emoji] emoji presentation takes the colour face, text presentation keeps the text face") {
	Vector<String> s;
	s.push_back("A"); // 0
	s.push_back(chr(0x2764)); // 1: text by default, Inter has it
	s.push_back(chr(0x2764) + chr(0xFE0F)); // 2: VS16
	s.push_back(chr(0x1F3F9)); // 3: emoji by default, no text face has it
	s.push_back(chr(0x1F6E1)); // 4: text by default, nothing but the emoji face has it
	s.push_back(chr(0x1F3F9) + chr(0xFE0E)); // 5: VS15, nothing but the emoji face has it
	s.push_back(chr(0x2764) + chr(0xFE0E)); // 6: VS15 on a symbol Inter has
	s.push_back(chr(0x1F600) + chr(0xFE0E)); // 7: VS15, no text face
	Page p(s);
	CHECK(p.kinds(0) == "text");
	CHECK(p.kinds(1) == "text"); // the page's font keeps a text-default symbol, as in Chrome
	CHECK(p.all_emoji(2)); // VS16 asks for emoji presentation: Inter's glyph is passed over
	CHECK(p.all_emoji(3));
	CHECK(p.all_emoji(4)); // the last resort when no text face has it: the emoji face, never a hex box
	CHECK(p.all_emoji(5)); // Chrome draws the emoji font too when no text font has the character
	CHECK(p.kinds(6).begins_with("text")); // the page's heart, the selector (an empty glyph) after it
	CHECK(p.all_emoji(7));
}

TEST_CASE("[HtmlUI][Emoji] sequences stay in one face: ZWJ, flags, skin tones, keycaps, tag flags") {
	Vector<String> s;
	s.push_back(chr(0x1F468) + chr(0x200D) + chr(0x1F469) + chr(0x200D) + chr(0x1F466)); // 0: family
	s.push_back(chr(0x1F1E6) + chr(0x1F1FA)); // 1: flag of Australia
	s.push_back(chr(0x1F44D) + chr(0x1F3FD)); // 2: thumbs up, medium skin tone
	s.push_back("1" + chr(0xFE0F) + chr(0x20E3)); // 3: keycap 1
	s.push_back("1"); // 4: a plain digit
	s.push_back(chr(0x1F3F4) + chr(0xE0067) + chr(0xE0062) + chr(0xE0065) + chr(0xE006E) + chr(0xE0067) + chr(0xE007F)); // 5: England
	s.push_back(chr(0x1F3F3) + chr(0xFE0F) + chr(0x200D) + chr(0x1F308)); // 6: rainbow flag
	s.push_back(chr(0x263A) + chr(0xFE0F) + " ok"); // 7: emoji, then text
	Page p(s);
	CHECK(p.all_emoji(0));
	CHECK(p.all_emoji(1));
	CHECK(p.all_emoji(2));
	CHECK(p.all_emoji(3)); // the digit of a keycap is part of the emoji
	CHECK(p.kinds(4) == "text"); // a digit alone is the page's
	CHECK(p.all_emoji(5));
	CHECK(p.all_emoji(6));
	const Vector<Glyph> g = p.glyphs_of(7);
	REQUIRE(g.size() >= 4);
	CHECK(Page::kind_of(g[0]) == "emoji");
	CHECK(Page::kind_of(g[g.size() - 1]) == "text"); // " ok" goes back to the page's font
}

TEST_CASE("[HtmlUI][Emoji] without an emoji face and without system fonts a web export shows the page's glyph or a hex box") {
	Vector<String> s;
	s.push_back("A");
	s.push_back(chr(0x2764) + chr(0xFE0F)); // Inter has the heart: monochrome
	s.push_back(chr(0x1F3F9)); // nobody has the bow: a box with its code point
	Page p(s, false, false);
	CHECK(p.kinds(1).begins_with("text"));
	CHECK(p.kinds(2) == "hex");
}

TEST_CASE("[HtmlUI][Emoji] project settings exist and the emoji face is forgotten by clear_fallback_fonts") {
	CHECK(ProjectSettings::get_singleton()->has_setting("html_ui/text/emoji_font"));
	CHECK(ProjectSettings::get_singleton()->has_setting("html_ui/text/system_fonts"));
	Vector<String> s;
	s.push_back(chr(0x1F3F9));
	Page p(s);
	CHECK(p.all_emoji(0));
	{
		HtmlView::clear_fallback_fonts();
		Page without(s, false, false);
		CHECK(without.kinds(0) == "hex");
	}
}

// The platform half: what the system supplies. Each test skips itself where fontconfig (or the platform) has no font that
// covers the character, which is asked of the platform with `fc-list` where there is one.
static bool system_has_font_for(int p_code) {
#ifdef LINUXBSD_ENABLED
	String out;
	int code = 1;
	List<String> args;
	args.push_back(vformat(":charset=%x", p_code));
	args.push_back("family");
	if (OS::get_singleton()->execute("fc-list", args, &out, &code) != OK || code != 0) {
		return false;
	}
	return !out.strip_edges().is_empty();
#else
	return false;
#endif
}

TEST_CASE("[HtmlUI][Emoji] the system fallback finds a font for a symbol with no font of its own (the NUL in the fontconfig charset)") {
	if (!OS::get_singleton()->has_feature("system_fonts") || !system_has_font_for(0x1F6E1)) {
		MESSAGE("no system font covers U+1F6E1 here: skipped");
		return;
	}
	for (const int code : { 0x1F6E1, 0x1F5A5, 0x1F3F9 }) {
		INFO(vformat("U+%X", code));
		const PackedStringArray paths = OS::get_singleton()->get_system_font_path_for_text("Inter", chr(code), "en", "Zyyy", 400, 100, false);
		bool covered = false;
		for (const String &path : paths) {
			Ref<FontFile> f;
			f.instantiate();
			if (f->load_dynamic_font(path) == OK && f->has_char(code)) {
				covered = true;
			}
		}
		CHECK(covered);
	}
}

TEST_CASE("[HtmlUI][Emoji] with system fonts, symbols and emoji sequences are never a hex box") {
	if (!OS::get_singleton()->has_feature("system_fonts") || !system_has_font_for(0x1F6E1) || !system_has_font_for(0x1F3F9)) {
		MESSAGE("the system has no symbol and emoji fonts: skipped");
		return;
	}
	Vector<String> s;
	s.push_back(chr(0x1F6E1)); // 0: text default
	s.push_back(chr(0x1F5A5)); // 1
	s.push_back(chr(0x1F3F9)); // 2: emoji
	s.push_back(chr(0x1F3F9) + chr(0xFE0E)); // 3: VS15
	s.push_back(chr(0x1F6E1) + chr(0xFE0E)); // 4: VS15
	s.push_back(chr(0x1F6E1) + chr(0xFE0F)); // 5: VS16
	s.push_back(chr(0x1F468) + chr(0x200D) + chr(0x1F469) + chr(0x200D) + chr(0x1F466)); // 6
	s.push_back(chr(0x1F1E6) + chr(0x1F1FA)); // 7
	Page p(s, true, false);
	for (int i = 0; i < s.size(); i++) {
		INFO(vformat("sample %d: %s", i, p.kinds(i)));
		for (const Glyph &g : p.glyphs_of(i)) {
			CHECK(g.font_rid.is_valid());
		}
	}
}

TEST_CASE("[HtmlUI][Emoji] the system emoji font draws one glyph for a sequence") {
	if (!OS::get_singleton()->has_feature("system_fonts") || !system_has_font_for(0x1F3F4)) {
		MESSAGE("no system emoji font: skipped");
		return;
	}
	Vector<String> s;
	s.push_back(chr(0x1F468) + chr(0x200D) + chr(0x1F469) + chr(0x200D) + chr(0x1F466)); // family
	s.push_back(chr(0x1F3F4) + chr(0xE0067) + chr(0xE0062) + chr(0xE0065) + chr(0xE006E) + chr(0xE0067) + chr(0xE007F)); // England
	s.push_back(chr(0x1F1E6) + chr(0x1F1FA)); // Australia
	Page p(s, true, false);
	for (int i = 0; i < 3; i++) {
		INFO(vformat("sample %d", i));
		const Vector<Glyph> g = p.glyphs_of(i);
		int drawn = 0;
		for (const Glyph &x : g) {
			if (x.index != 0 || !x.font_rid.is_valid()) {
				drawn++;
			}
		}
		CHECK(g.size() == 1); // a GSUB ligature of the whole sequence
		CHECK(drawn == 1);
		if (g.size() == 1) {
			CHECK(TS->font_get_name(g[0].font_rid).to_lower().contains("emoji"));
		}
	}
}

} // namespace TestHtmlUIEmoji
