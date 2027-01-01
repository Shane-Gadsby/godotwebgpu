/**************************************************************************/
/*  test_html_ui_glyph_quads.h                                            */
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

#include "../paint/glyph_quad_cache.h"

#include "scene/resources/font.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

namespace TestHtmlUIGlyphQuads {

using HtmlUI::GlyphQuadCache::Quad;

// A font of its own, so that a test can clear and free it.
inline Ref<FontFile> make_font() {
	Ref<FontFile> font;
	font.instantiate();
	REQUIRE(font->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2") == OK);
	font->set_allow_system_fallback(false);
	return font;
}

inline RID shape(const Ref<FontFile> &p_font, int p_size) {
	RID shaped = TS->create_shaped_text();
	TS->shaped_text_add_string(shaped, "Glyph quads 0123", p_font->get_rids(), p_size);
	TS->shaped_text_shape(shaped);
	return shaped;
}

inline bool same(const LocalVector<Quad> &p_a, const LocalVector<Quad> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_a.size(); i++) {
		if (p_a[i].texture != p_b[i].texture || p_a[i].rect != p_b[i].rect || p_a[i].uv != p_b[i].uv) {
			return false;
		}
	}
	return true;
}

// The quads of the line, which must all be resolved.
inline LocalVector<Quad> resolve(const RID &p_shaped) {
	LocalVector<Quad> quads;
	REQUIRE(HtmlUI::GlyphQuadCache::resolve(p_shaped, Vector2(3.3, 20), quads));
	REQUIRE(quads.size() > 8);
	return quads;
}

TEST_CASE("[HtmlUI][GlyphQuads] A kept glyph gives the quads the text server gave") {
	Ref<FontFile> font = make_font();
	const RID shaped = shape(font, 16);
	const LocalVector<Quad> first = resolve(shaped);
	const uint64_t misses = HtmlUI::GlyphQuadCache::get_miss_count();
	const LocalVector<Quad> second = resolve(shaped);
	CHECK(HtmlUI::GlyphQuadCache::get_miss_count() == misses); // All from the table.
	CHECK(same(first, second));
	TS->free_rid(shaped);
}

TEST_CASE("[HtmlUI][GlyphQuads] A cleared font cache, new font data or a freed font drops the table") {
	Ref<FontFile> font = make_font();
	const RID shaped = shape(font, 16);
	const LocalVector<Quad> before = resolve(shaped);

	TS->font_clear_size_cache(font->get_rids()[0]); // The atlas goes; the font stays.
	uint64_t misses = HtmlUI::GlyphQuadCache::get_miss_count();
	const LocalVector<Quad> cleared = resolve(shaped);
	CHECK(HtmlUI::GlyphQuadCache::get_miss_count() > misses);
	CHECK(cleared[0].texture != before[0].texture); // The atlas is a new one.

	const RID rid = font->get_rids()[0];
	misses = HtmlUI::GlyphQuadCache::get_miss_count();
	TS->font_set_data(rid, font->get_data()); // What a web font's arrival does to the server's font.
	const LocalVector<Quad> arrived = resolve(shaped);
	CHECK(HtmlUI::GlyphQuadCache::get_miss_count() > misses);
	CHECK(arrived[0].texture != cleared[0].texture);

	const uint64_t generation = TS->font_get_glyph_quads_generation();
	{
		Ref<FontFile> other = make_font();
		const RID other_shaped = shape(other, 16);
		resolve(other_shaped);
		TS->free_rid(other_shaped);
		CHECK(TS->font_get_glyph_quads_generation() != generation); // (loading a font sets it up)
	}
	const uint64_t loaded = TS->font_get_glyph_quads_generation();
	RID empty = TS->create_font();
	TS->free_rid(empty);
	CHECK(TS->font_get_glyph_quads_generation() != loaded); // A freed font.

	const uint64_t kept = TS->font_get_glyph_quads_generation();
	TS->free_rid(shaped);
	CHECK(TS->font_get_glyph_quads_generation() == kept); // Freed shaped texts, every frame, keep it.
}

TEST_CASE("[HtmlUI][GlyphQuads] Each size has its own glyphs") {
	Ref<FontFile> font = make_font();
	const RID small = shape(font, 16);
	const RID large = shape(font, 32);
	const LocalVector<Quad> at_small = resolve(small);
	const LocalVector<Quad> at_large = resolve(large);
	CHECK(at_large[0].rect.size.y > at_small[0].rect.size.y * 1.5);
	CHECK(same(at_small, resolve(small)));
	TS->free_rid(small);
	TS->free_rid(large);
}

} // namespace TestHtmlUIGlyphQuads
