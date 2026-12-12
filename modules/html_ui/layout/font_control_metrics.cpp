/**************************************************************************/
/*  font_control_metrics.cpp                                              */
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

#include "layout_internal.h"

#include "core/io/compression.h"
#include "core/templates/hash_map.h"
#include "scene/resources/font.h"

namespace HtmlUI {

// What Blink's text controls read from a font to size themselves (LayoutTextControl::GetAvgCharWidth and
// LayoutTextControlSingleLine::PreferredContentLogicalWidth): the OS/2 table's xAvgCharWidth and the head table's bounding box
// width (xMax - xMin), both in em units (font_control_char_width() turns the first into the width Chrome sizes a field with). The TextServer does not expose raw tables, so they are read from the font file's own
// bytes: TrueType/OpenType (and a collection's first face) directly, WOFF2 through its Brotli stream. WOFF (1) and fonts
// whose data this cannot reach (bitmap fonts, a data-less system face) report nothing, and the caller estimates.

namespace {

struct MetricsEntry {
	bool valid = false;
	float avg_em = 0.0f;
	float max_em = 0.0f;
};

uint16_t be16(const uint8_t *p) {
	return (uint16_t)((p[0] << 8) | p[1]);
}

uint32_t be32(const uint8_t *p) {
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

// A table found in an sfnt (plain or WOFF2-decompressed): a pointer and its length.
struct Table {
	const uint8_t *data = nullptr;
	uint32_t length = 0;
};

bool read_head_os2(const Table &p_head, const Table &p_os2, MetricsEntry &r_out) {
	if (!p_head.data || !p_os2.data || p_head.length < 44 || p_os2.length < 4) {
		return false;
	}
	const uint16_t upm = be16(p_head.data + 18);
	if (upm == 0) {
		return false;
	}
	const int16_t x_min = (int16_t)be16(p_head.data + 36);
	const int16_t x_max = (int16_t)be16(p_head.data + 40);
	const int16_t avg = (int16_t)be16(p_os2.data + 2);
	r_out.avg_em = (float)avg / (float)upm;
	r_out.max_em = (float)(x_max - x_min) / (float)upm;
	r_out.valid = avg != 0 && x_max > x_min;
	return r_out.valid;
}

bool parse_sfnt(const uint8_t *p_data, size_t p_size, MetricsEntry &r_out) {
	if (p_size < 12) {
		return false;
	}
	size_t base = 0;
	if (be32(p_data) == 0x74746366) { // 'ttcf'
		if (p_size < 16) {
			return false;
		}
		base = be32(p_data + 12);
		if (base + 12 > p_size) {
			return false;
		}
	}
	const uint32_t tag = be32(p_data + base);
	if (tag != 0x00010000 && tag != 0x4F54544F && tag != 0x74727565) { // 1.0, 'OTTO', 'true'
		return false;
	}
	const int num = be16(p_data + base + 4);
	Table head, os2;
	for (int i = 0; i < num; i++) {
		const size_t rec = base + 12 + (size_t)i * 16;
		if (rec + 16 > p_size) {
			return false;
		}
		const uint32_t t = be32(p_data + rec);
		const uint32_t off = be32(p_data + rec + 8);
		const uint32_t len = be32(p_data + rec + 12);
		if ((size_t)off + len > p_size) {
			continue;
		}
		if (t == 0x68656164) { // 'head'
			head = { p_data + off, len };
		} else if (t == 0x4F532F32) { // 'OS/2'
			os2 = { p_data + off, len };
		}
	}
	return read_head_os2(head, os2, r_out);
}

// UIntBase128 of the WOFF2 table directory.
bool read_base128(const uint8_t *p_data, size_t p_size, size_t &r_pos, uint32_t &r_value) {
	uint32_t v = 0;
	for (int i = 0; i < 5; i++) {
		if (r_pos >= p_size) {
			return false;
		}
		const uint8_t b = p_data[r_pos++];
		if (i == 0 && b == 0x80) {
			return false;
		}
		if (v & 0xFE000000u) {
			return false;
		}
		v = (v << 7) | (b & 0x7F);
		if (!(b & 0x80)) {
			r_value = v;
			return true;
		}
	}
	return false;
}

bool parse_woff2(const uint8_t *p_data, size_t p_size, MetricsEntry &r_out) {
	static const uint32_t KNOWN[63] = {
		0x636d6170, 0x68656164, 0x68686561, 0x686d7478, 0x6d617870, 0x6e616d65, 0x4f532f32, 0x706f7374, 0x63767420, 0x6670676d,
		0x676c7966, 0x6c6f6361, 0x70726570, 0x43464620, 0x564f5247, 0x45424454, 0x45424c43, 0x67617370, 0x68646d78, 0x6b65726e,
		0x4c545348, 0x50434c54, 0x56444d58, 0x76686561, 0x766d7478, 0x42415345, 0x47444546, 0x47504f53, 0x47535542, 0x45425343,
		0x4a535446, 0x4d415448, 0x43424454, 0x43424c43, 0x434f4c52, 0x4350414c, 0x53564720, 0x73626978, 0x61636e74, 0x61766172,
		0x62646174, 0x626c6f63, 0x62736c6e, 0x63766172, 0x66647363, 0x66656174, 0x666d7478, 0x66766172, 0x67766172, 0x68737479,
		0x6a757374, 0x6c636172, 0x6d6f7274, 0x6d6f7278, 0x6f706264, 0x70726f70, 0x7472616b, 0x5a617066, 0x53696c66, 0x476c6174,
		0x476c6f63, 0x46656174, 0x53696c6c
	};
	if (p_size < 48 || be32(p_data) != 0x774F4632) { // 'wOF2'
		return false;
	}
	if (be32(p_data + 4) == 0x74746366) { // a collection: not read
		return false;
	}
	const int num = be16(p_data + 12);
	const uint32_t compressed = be32(p_data + 20);
	size_t pos = 48;
	struct Entry {
		uint32_t tag;
		uint32_t stored; // the bytes this table takes in the decompressed stream
	};
	Vector<Entry> entries;
	uint64_t total = 0;
	for (int i = 0; i < num; i++) {
		if (pos >= p_size) {
			return false;
		}
		const uint8_t flags = p_data[pos++];
		uint32_t tag = 0;
		if ((flags & 0x3F) == 63) {
			if (pos + 4 > p_size) {
				return false;
			}
			tag = be32(p_data + pos);
			pos += 4;
		} else {
			tag = KNOWN[flags & 0x3F];
		}
		const int version = (flags >> 6) & 3;
		uint32_t orig = 0;
		if (!read_base128(p_data, p_size, pos, orig)) {
			return false;
		}
		uint32_t stored = orig;
		const bool glyf_or_loca = tag == 0x676c7966 || tag == 0x6c6f6361;
		const bool transformed = glyf_or_loca ? version == 0 : version != 0;
		if (transformed) {
			if (!read_base128(p_data, p_size, pos, stored)) {
				return false;
			}
		}
		entries.push_back({ tag, stored });
		total += stored;
	}
	if (total == 0 || total > (256u << 20) || pos + compressed > p_size) {
		return false;
	}
	Vector<uint8_t> stream;
	stream.resize((int)total);
	const int64_t got = Compression::decompress(stream.ptrw(), (int64_t)total, p_data + pos, (int64_t)compressed, Compression::MODE_BROTLI);
	if (got != (int64_t)total) {
		return false;
	}
	Table head, os2;
	uint64_t off = 0;
	for (const Entry &e : entries) {
		if (e.tag == 0x68656164) {
			head = { stream.ptr() + off, e.stored };
		} else if (e.tag == 0x4F532F32) {
			os2 = { stream.ptr() + off, e.stored };
		}
		off += e.stored;
	}
	return read_head_os2(head, os2, r_out);
}

HashMap<uint64_t, MetricsEntry> &metrics_cache() {
	static HashMap<uint64_t, MetricsEntry> *c = memnew((HashMap<uint64_t, MetricsEntry>));
	return *c;
}

// The FontFile behind a resolved font: through FontVariation and SystemFont wrappers to the primary face.
Ref<FontFile> primary_font_file(const Ref<Font> &p_font) {
	Ref<Font> f = p_font;
	for (int depth = 0; depth < 6 && f.is_valid(); depth++) {
		Ref<FontFile> ff = f;
		if (ff.is_valid()) {
			return ff;
		}
		Ref<FontVariation> fv = f;
		Ref<SystemFont> sf = f;
		if (fv.is_valid()) {
			f = fv->get_base_font();
		} else if (sf.is_valid()) {
			f = sf->get_base_font();
		} else {
			break;
		}
	}
	return Ref<FontFile>();
}

} // namespace

bool font_control_metrics(const Ref<Font> &p_font, float &r_avg_em, float &r_max_em) {
	if (p_font.is_null()) {
		return false;
	}
	// A SystemFont makes its FontFile when a face is first asked for.
	p_font->get_rids();
	Ref<FontFile> ff = primary_font_file(p_font);
	if (ff.is_null()) {
		return false;
	}
	const uint64_t key = (uint64_t)ff->get_instance_id();
	if (const MetricsEntry *e = metrics_cache().getptr(key)) {
		r_avg_em = e->avg_em;
		r_max_em = e->max_em;
		return e->valid;
	}
	MetricsEntry entry;
	const PackedByteArray data = ff->get_data();
	if (data.size() > 0) {
		if (!parse_sfnt(data.ptr(), data.size(), entry)) {
			parse_woff2(data.ptr(), data.size(), entry);
		}
	}
	metrics_cache()[key] = entry;
	r_avg_em = entry.avg_em;
	r_max_em = entry.max_em;
	return entry.valid;
}

float font_control_char_width(float p_avg_em, float p_font_size) {
	// Blink's LayoutTextControl::GetAvgCharWidth: the average character width at the size, rounded only when its fraction is half a
	// pixel or more (10.24 px at 16 px stays 10.24, 8.54 px at 13.33 px is 9). The average is not quantised first: Chrome 159 gives
	// Inter 12.5, 13, 19 and 19.5 px a pixel more than the 1/64 px floor this used to apply (65 sizes from 8 to 40 px, steps of half
	// a pixel, all agree without it).
	// The size itself is Skia's 26.6 fixed-point one (13.333 px is 13.328 px), which is why monospace's 160.03 px (20 columns of Cousine at
	// 13.333 px) is 160 in Chrome and not 161 after the ceiling below.
	const float avg = p_avg_em * (Math::floor(p_font_size * 64.0f) / 64.0f);
	return avg - Math::floor(avg) >= 0.5f ? Math::ceil(avg) : avg;
}

void clear_font_control_metrics_cache() {
	metrics_cache().clear();
}

} // namespace HtmlUI
