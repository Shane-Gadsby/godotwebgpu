/**************************************************************************/
/*  test_html_ui_line_gap.h                                               */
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
#include "scene/resources/font.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/font_line_gap.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// The font tables that give `line-height: normal` its leading (task 263): hhea's ascender, descender and line gap, read from TrueType,
// WOFF and WOFF2 data, and the line box that adds the gap as Chrome's does (round(ascent) + round(descent) + round(line gap)).

namespace TestHtmlUILineGap {

using namespace HtmlUI;

static void put16(Vector<uint8_t> &r_v, int p_at, int p_value) {
	r_v.write[p_at] = (p_value >> 8) & 0xff;
	r_v.write[p_at + 1] = p_value & 0xff;
}

static void put32(Vector<uint8_t> &r_v, int p_at, uint32_t p_value) {
	put16(r_v, p_at, p_value >> 16);
	put16(r_v, p_at + 2, p_value & 0xffff);
}

// A font of two tables, head and hhea, in a TrueType wrapper (p_woff false) or a WOFF one with the tables stored (p_woff true).
static PackedByteArray make_font(int p_upem, int p_asc, int p_desc, int p_gap, bool p_woff) {
	Vector<uint8_t> head;
	head.resize(54);
	head.fill(0);
	put16(head, 18, p_upem);
	Vector<uint8_t> hhea;
	hhea.resize(36);
	hhea.fill(0);
	put16(hhea, 4, p_asc);
	put16(hhea, 6, p_desc);
	put16(hhea, 8, p_gap);
	Vector<uint8_t> f;
	const int dir = p_woff ? 44 : 12;
	const int rec = p_woff ? 20 : 16;
	const int head_at = dir + 2 * rec, hhea_at = head_at + 56;
	f.resize(hhea_at + 36);
	f.fill(0);
	if (p_woff) {
		put32(f, 0, 0x774F4646); // wOFF
		put32(f, 4, 0x00010000);
		put16(f, 12, 2);
	} else {
		put32(f, 0, 0x00010000);
		put16(f, 4, 2);
	}
	const uint32_t tags[2] = { 0x68656164, 0x68686561 }; // head, hhea
	const int offs[2] = { head_at, hhea_at };
	const int lens[2] = { 54, 36 };
	for (int i = 0; i < 2; i++) {
		const int r = dir + i * rec;
		put32(f, r, tags[i]);
		if (p_woff) {
			put32(f, r + 4, offs[i]);
			put32(f, r + 8, lens[i]);
			put32(f, r + 12, lens[i]); // stored: the compressed length is the original
		} else {
			put32(f, r + 8, offs[i]);
			put32(f, r + 12, lens[i]);
		}
	}
	for (int i = 0; i < 54; i++) {
		f.write[head_at + i] = head[i];
	}
	for (int i = 0; i < 36; i++) {
		f.write[hhea_at + i] = hhea[i];
	}
	PackedByteArray out;
	out.resize(f.size());
	memcpy(out.ptrw(), f.ptr(), f.size());
	return out;
}

TEST_CASE("[HtmlUI][LineGap] hhea's ascender, descender and line gap are read from TrueType and WOFF data") {
	FontVerticalMetrics m;
	REQUIRE(read_font_vertical_metrics(make_font(2048, 1854, -434, 67, false), 0, m));
	CHECK(m.units_per_em == 2048);
	CHECK(m.ascender == 1854);
	CHECK(m.descender == -434);
	CHECK(m.line_gap == 67);
	m = FontVerticalMetrics();
	REQUIRE(read_font_vertical_metrics(make_font(1000, 900, -200, 90, true), 0, m));
	CHECK(m.line_gap == 90);
	CHECK(m.descender == -200);
	CHECK_FALSE(read_font_vertical_metrics(PackedByteArray(), 0, m));
	PackedByteArray junk;
	junk.resize(64);
	junk.fill(7);
	CHECK_FALSE(read_font_vertical_metrics(junk, 0, m));
}

TEST_CASE("[HtmlUI][LineGap] WOFF2 data is read through brotli") {
	const PackedByteArray data = FileAccess::get_file_as_bytes("modules/html_ui/tests/pixel/fonts/Inter_Regular.woff2");
	REQUIRE(data.size() > 1000);
	FontVerticalMetrics m;
	REQUIRE(read_font_vertical_metrics(data, 0, m));
	CHECK(m.units_per_em == 2048);
	CHECK(m.ascender == 1984);
	CHECK(m.descender == -494);
	CHECK(m.line_gap == 0);
}

static float normal_line_height(const String &p_font_path) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 200));
	view->load_html_string("<style>@font-face{font-family:T;src:url(res://" + p_font_path + ")} body{margin:0} div{font:16px T;line-height:normal}</style><div id=a>1</div>");
	view->update_now();
	const float h = view->get_element_by_id("a")->get_bounding_rect().size.y;
	memdelete(view);
	return h;
}

TEST_CASE("[HtmlUI][LineGap] line-height: normal adds the font's line gap, rounded, to the rounded ascent and descent") {
	// ascender 950, descender -250 (units of 1000): 16 px is 15.2 and 4.0, the gap 4.0.
	CHECK(normal_line_height("modules/html_ui/tests/fonts/TestEmoji.ttf") == doctest::Approx(19.0f));
	CHECK(normal_line_height("modules/html_ui/tests/fonts/TestLineGap.ttf") == doctest::Approx(23.0f));
}

} // namespace TestHtmlUILineGap
