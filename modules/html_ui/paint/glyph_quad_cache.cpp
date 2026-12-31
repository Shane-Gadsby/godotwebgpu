/**************************************************************************/
/*  glyph_quad_cache.cpp                                                  */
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

#include "glyph_quad_cache.h"

#ifndef HTML_UI_GDEXTENSION
#include "../layout/layout_tree.h"

#include "core/os/thread.h"
#include "core/templates/hashfuncs.h"
#include "servers/text/text_server.h"
#endif

namespace HtmlUI {
namespace GlyphQuadCache {

#ifdef HTML_UI_GDEXTENSION // (stock Godot's text server has no way to say that a kept glyph has gone stale)

bool resolve(const RID &p_shaped, const Vector2 &p_pos, LocalVector<Quad> &r_quads) {
	return false;
}

uint64_t get_miss_count() {
	return 0;
}

#else

namespace {

struct Glyphs {
	uint64_t font = 0; // 0: empty.
	int32_t size = 0;
	int32_t glyph = 0; // With the subpixel shift.
	bool plain = false;
	TextServer::GlyphQuad quad;
};

struct Font {
	uint64_t font = 0;
	int32_t size = 0;
	int shifts = 0;
};

constexpr uint32_t GLYPH_SLOTS = 4096; // Direct mapped: a collision is only a lookup done again.
constexpr uint32_t FONT_SLOTS = 64;

Glyphs glyph_slots[GLYPH_SLOTS];
Font font_slots[FONT_SLOTS];
const TextServer *seen_server = nullptr;
uint64_t seen_generation = 0;
uint32_t seen_release_serial = 0;
uint64_t misses = 0;

void _drop_if_stale(const TextServer *p_server, uint64_t p_generation) {
	const uint32_t release_serial = FontResolver::get_release_serial();
	if (p_server == seen_server && p_generation == seen_generation && release_serial == seen_release_serial) {
		return;
	}
	seen_server = p_server;
	seen_generation = p_generation;
	seen_release_serial = release_serial;
	for (Glyphs &g : glyph_slots) {
		g.font = 0;
	}
	for (Font &f : font_slots) {
		f.font = 0;
	}
}

} // namespace

bool resolve(const RID &p_shaped, const Vector2 &p_pos, LocalVector<Quad> &r_quads) {
	r_quads.clear();
	const double oversampling = TextServer::get_current_drawn_item_oversampling();
	if (!Thread::is_main_thread() || (oversampling > 0.0 && oversampling != 1.0)) {
		return false;
	}
	const TextServer *server = TS.ptr();
	const uint64_t generation = server->font_get_glyph_quads_generation();
	if (generation == 0 || TS->shaped_text_get_orientation(p_shaped) != TextServer::ORIENTATION_HORIZONTAL || TS->shaped_text_get_ellipsis_pos(p_shaped) >= 0 || TS->shaped_text_get_trim_pos(p_shaped) >= 0) {
		return false;
	}
	_drop_if_stale(server, generation);

	const int count = TS->shaped_text_get_glyph_count(p_shaped);
	const Glyph *glyphs = TS->shaped_text_get_glyphs(p_shaped);
	float advance = 0.0f;
	for (int i = 0; i < count; i++) {
		const Glyph &g = glyphs[i];
		if (!g.font_rid.is_valid()) {
			if (g.index != 0) {
				return false; // A letter no font has: the box with its code.
			}
			for (int j = 0; j < g.repeat; j++) {
				advance += g.advance;
			}
			continue;
		}
		const uint64_t font = g.font_rid.get_id();
		Font &f = font_slots[hash_murmur3_one_32(g.font_size, hash_murmur3_one_64(font)) % FONT_SLOTS];
		if (f.font != font || f.size != g.font_size) {
			f.font = font;
			f.size = g.font_size;
			f.shifts = server->font_get_glyph_quad_shifts(g.font_rid, g.font_size);
		}
		if (f.shifts == 0) {
			return false;
		}
		for (int j = 0; j < g.repeat; j++) {
			Vector2 pos = Vector2(advance, 0) + p_pos + Vector2(g.x_off, g.y_off);
			advance += g.advance;
			if (g.index == 0) {
				continue;
			}
			int32_t index = g.index & 0xffffff;
			if (f.shifts == 4) {
				index |= (int)(Math::floor(4 * (pos.x + 0.125)) - 4 * Math::floor(pos.x + 0.125)) << 27;
				pos.x = pos.x + 0.125;
			} else if (f.shifts == 2) {
				index |= (int)(Math::floor(2 * (pos.x + 0.25)) - 2 * Math::floor(pos.x + 0.25)) << 27;
				pos.x = pos.x + 0.25;
			}
			Glyphs &slot = glyph_slots[hash_murmur3_one_32(index, hash_murmur3_one_32(g.font_size, hash_murmur3_one_64(font))) % GLYPH_SLOTS];
			if (slot.font != font || slot.size != g.font_size || slot.glyph != index) {
				misses++;
				slot.plain = server->font_get_glyph_quad(g.font_rid, g.font_size, index, slot.quad);
				slot.font = font;
				slot.size = g.font_size;
				slot.glyph = index;
			}
			if (!slot.plain) {
				return false;
			}
			if (slot.quad.texture.is_valid()) {
				r_quads.push_back({ slot.quad.texture, Rect2(pos.floor() + slot.quad.offset, slot.quad.size), slot.quad.uv });
			}
		}
	}
	return true;
}

uint64_t get_miss_count() {
	return misses;
}

#endif

} // namespace GlyphQuadCache
} // namespace HtmlUI
