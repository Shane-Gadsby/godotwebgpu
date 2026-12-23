/**************************************************************************/
/*  font_line_gap.cpp                                                     */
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

#include "font_line_gap.h"

#include "font_stats.h"

#include "core/io/compression.h"
#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/font.h"

namespace HtmlUI {

namespace {

uint32_t be32(const uint8_t *p_p) {
	return ((uint32_t)p_p[0] << 24) | ((uint32_t)p_p[1] << 16) | ((uint32_t)p_p[2] << 8) | (uint32_t)p_p[3];
}

uint16_t be16(const uint8_t *p_p) {
	return (uint16_t)(((uint32_t)p_p[0] << 8) | (uint32_t)p_p[1]);
}

constexpr uint32_t tag(char p_a, char p_b, char p_c, char p_d) {
	return ((uint32_t)(uint8_t)p_a << 24) | ((uint32_t)(uint8_t)p_b << 16) | ((uint32_t)(uint8_t)p_c << 8) | (uint32_t)(uint8_t)p_d;
}

struct Tables {
	const uint8_t *head = nullptr;
	const uint8_t *hhea = nullptr;
	const uint8_t *os2 = nullptr;
	size_t head_size = 0, hhea_size = 0, os2_size = 0;
};

void offer(Tables &r_t, uint32_t p_tag, const uint8_t *p_data, size_t p_size) {
	if (p_tag == tag('h', 'e', 'a', 'd')) {
		r_t.head = p_data;
		r_t.head_size = p_size;
	} else if (p_tag == tag('h', 'h', 'e', 'a')) {
		r_t.hhea = p_data;
		r_t.hhea_size = p_size;
	} else if (p_tag == tag('O', 'S', '/', '2')) {
		r_t.os2 = p_data;
		r_t.os2_size = p_size;
	}
}

bool sfnt_tables(const uint8_t *p_d, size_t p_n, size_t p_offset, Tables &r_t) {
	if (p_offset + 12 > p_n) {
		return false;
	}
	const int count = be16(p_d + p_offset + 4);
	for (int i = 0; i < count; i++) {
		const size_t rec = p_offset + 12 + 16 * (size_t)i;
		if (rec + 16 > p_n) {
			return false;
		}
		const size_t off = be32(p_d + rec + 8), len = be32(p_d + rec + 12);
		if (off > p_n || len > p_n - off) {
			continue;
		}
		offer(r_t, be32(p_d + rec), p_d + off, len);
	}
	return true;
}

// WOFF: each table zlib-compressed on its own (or stored, when that did not shrink it).
bool woff_tables(const uint8_t *p_d, size_t p_n, Tables &r_t, Vector<Vector<uint8_t>> &r_keep) {
	if (p_n < 44) {
		return false;
	}
	const int count = be16(p_d + 12);
	r_keep.resize(count);
	for (int i = 0; i < count; i++) {
		const size_t rec = 44 + 20 * (size_t)i;
		if (rec + 20 > p_n) {
			return false;
		}
		const uint32_t t = be32(p_d + rec);
		if (t != tag('h', 'e', 'a', 'd') && t != tag('h', 'h', 'e', 'a') && t != tag('O', 'S', '/', '2')) {
			continue;
		}
		const size_t off = be32(p_d + rec + 4), comp = be32(p_d + rec + 8), orig = be32(p_d + rec + 12);
		if (off > p_n || comp > p_n - off || orig > 1024) {
			continue;
		}
		if (comp == orig) {
			offer(r_t, t, p_d + off, orig);
		} else {
			r_keep.write[i].resize(orig);
			if (Compression::decompress(r_keep.write[i].ptrw(), orig, p_d + off, comp, Compression::MODE_DEFLATE) == (int64_t)orig) {
				offer(r_t, t, r_keep[i].ptr(), orig);
			}
		}
	}
	return true;
}

bool base128(const uint8_t *p_d, size_t p_n, size_t &r_pos, uint32_t &r_value) {
	r_value = 0;
	for (int i = 0; i < 5; i++) {
		if (r_pos >= p_n) {
			return false;
		}
		const uint8_t b = p_d[r_pos++];
		r_value = (r_value << 7) | (b & 0x7f);
		if (!(b & 0x80)) {
			return true;
		}
	}
	return false;
}

// WOFF2: one brotli stream holding every table, in the order of the directory (glyf, loca and hmtx stored transformed).
bool woff2_tables(const uint8_t *p_d, size_t p_n, Tables &r_t, Vector<uint8_t> &r_keep) {
	if (p_n < 48) {
		return false;
	}
	const int count = be16(p_d + 12);
	const size_t compressed = be32(p_d + 20);
	size_t pos = 48;
	struct Entry {
		uint32_t tag;
		size_t offset;
		size_t length;
	};
	Vector<Entry> entries;
	size_t total = 0;
	for (int i = 0; i < count; i++) {
		if (pos >= p_n) {
			return false;
		}
		const uint8_t flags = p_d[pos++];
		const int index = flags & 0x3f;
		const int version = flags >> 6;
		uint32_t t = 0;
		if (index == 63) {
			if (pos + 4 > p_n) {
				return false;
			}
			t = be32(p_d + pos);
			pos += 4;
		} else {
			static const char *known[] = { "cmap", "head", "hhea", "hmtx", "maxp", "name", "OS/2", "post", "cvt ", "fpgm", "glyf", "loca", "prep" };
			t = index < 13 ? tag(known[index][0], known[index][1], known[index][2], known[index][3]) : 0;
		}
		uint32_t orig = 0, length = 0;
		if (!base128(p_d, p_n, pos, orig)) {
			return false;
		}
		const bool glyf_or_loca = index == 10 || index == 11;
		const bool transformed = glyf_or_loca ? version == 0 : version != 0;
		length = orig;
		if (transformed && !base128(p_d, p_n, pos, length)) {
			return false;
		}
		entries.push_back({ t, total, transformed ? (size_t)length : (size_t)orig });
		total += length;
		if (total > 64 * 1024 * 1024) {
			return false;
		}
	}
	if (pos > p_n || compressed > p_n - pos) {
		return false;
	}
	r_keep.resize(total);
	font_work_counters().brotli_inflates.increment();
	font_work_counters().brotli_bytes.add((int64_t)total);
	if (Compression::decompress(r_keep.ptrw(), total, p_d + pos, compressed, Compression::MODE_BROTLI) != (int64_t)total) {
		return false;
	}
	for (const Entry &e : entries) {
		if (e.offset + e.length <= total) {
			offer(r_t, e.tag, r_keep.ptr() + e.offset, e.length);
		}
	}
	return true;
}

// The three tables, copied out of the file (the bytes they were found in may be a temporary inflated stream). The sizes are the tables' own
// (the readers check them); only the first MAX_* bytes of each are kept: every field read lies within.
struct SmallTables {
	static constexpr size_t MAX_HEAD = 56, MAX_HHEA = 40, MAX_OS2 = 96;
	enum Format : uint8_t { NONE,
		SFNT,
		WOFF,
		WOFF2,
		WOFF2_COLLECTION };
	Format format = NONE;
	uint8_t head[MAX_HEAD] = {};
	uint8_t hhea[MAX_HHEA] = {};
	uint8_t os2[MAX_OS2] = {};
	size_t head_size = 0, hhea_size = 0, os2_size = 0;
	bool has_head = false, has_hhea = false, has_os2 = false;
};

bool extract_tables(const PackedByteArray &p_data, int p_face_index, SmallTables &r_out) {
	font_work_counters().table_reads.increment();
	const uint8_t *d = p_data.ptr();
	const size_t n = p_data.size();
	if (n < 12) {
		return false;
	}
	Tables t;
	Vector<Vector<uint8_t>> keep_woff;
	Vector<uint8_t> keep_woff2;
	const uint32_t sig = be32(d);
	bool ok = false;
	if (sig == tag('w', 'O', 'F', '2')) {
		ok = woff2_tables(d, n, t, keep_woff2);
		r_out.format = n >= 8 && be32(d + 4) == tag('t', 't', 'c', 'f') ? SmallTables::WOFF2_COLLECTION : SmallTables::WOFF2;
	} else if (sig == tag('w', 'O', 'F', 'F')) {
		ok = woff_tables(d, n, t, keep_woff);
		r_out.format = SmallTables::WOFF;
	} else if (sig == tag('t', 't', 'c', 'f')) {
		const uint32_t faces = n >= 12 ? be32(d + 8) : 0;
		const uint32_t face = (uint32_t)p_face_index < faces ? (uint32_t)p_face_index : 0;
		ok = 12 + 4 * (size_t)face + 4 <= n && sfnt_tables(d, n, be32(d + 12 + 4 * (size_t)face), t);
		r_out.format = SmallTables::SFNT;
	} else if (sig == 0x00010000 || sig == tag('O', 'T', 'T', 'O') || sig == tag('t', 'r', 'u', 'e')) {
		ok = sfnt_tables(d, n, 0, t);
		r_out.format = SmallTables::SFNT;
	}
	if (!ok) {
		r_out.format = SmallTables::NONE;
		return false;
	}
	if (t.head) {
		r_out.has_head = true;
		r_out.head_size = t.head_size;
		memcpy(r_out.head, t.head, MIN(t.head_size, SmallTables::MAX_HEAD));
	}
	if (t.hhea) {
		r_out.has_hhea = true;
		r_out.hhea_size = t.hhea_size;
		memcpy(r_out.hhea, t.hhea, MIN(t.hhea_size, SmallTables::MAX_HHEA));
	}
	if (t.os2) {
		r_out.has_os2 = true;
		r_out.os2_size = t.os2_size;
		memcpy(r_out.os2, t.os2, MIN(t.os2_size, SmallTables::MAX_OS2));
	}
	return true;
}

bool vertical_from_tables(const SmallTables &t, FontVerticalMetrics &r_metrics) {
	if (t.format == SmallTables::NONE || !t.has_head || t.head_size < 20 || !t.has_hhea || t.hhea_size < 10) {
		return false;
	}
	r_metrics.units_per_em = be16(t.head + 18);
	r_metrics.ascender = (int16_t)be16(t.hhea + 4);
	r_metrics.descender = (int16_t)be16(t.hhea + 6);
	r_metrics.line_gap = (int16_t)be16(t.hhea + 8);
	if (t.has_os2 && t.os2_size >= 72) {
		r_metrics.typo_ascender = (int16_t)be16(t.os2 + 68);
		r_metrics.typo_descender = (int16_t)be16(t.os2 + 70);
	}
	if (r_metrics.ascender == 0 && r_metrics.descender == 0 && t.has_os2 && t.os2_size >= 74) {
		// FreeType: a font with no horizontal ascent and descent takes the typographic ones.
		r_metrics.ascender = (int16_t)be16(t.os2 + 68);
		r_metrics.descender = (int16_t)be16(t.os2 + 70);
		r_metrics.line_gap = (int16_t)be16(t.os2 + 72);
	}
	return r_metrics.units_per_em > 0;
}

// Blink's text controls (LayoutTextControl::GetAvgCharWidth and LayoutTextControlSingleLine::PreferredContentLogicalWidth): the OS/2
// table's xAvgCharWidth and the head table's bounding box width, in em. A WOFF (1) and a WOFF2 collection are not read (the caller
// estimates).
bool control_from_tables(const SmallTables &t, float &r_avg_em, float &r_max_em) {
	if ((t.format != SmallTables::SFNT && t.format != SmallTables::WOFF2) || !t.has_head || !t.has_os2 || t.head_size < 44 || t.os2_size < 4) {
		return false;
	}
	const uint16_t upm = be16(t.head + 18);
	if (upm == 0) {
		return false;
	}
	const int16_t x_min = (int16_t)be16(t.head + 36);
	const int16_t x_max = (int16_t)be16(t.head + 40);
	const int16_t avg = (int16_t)be16(t.os2 + 2);
	r_avg_em = (float)avg / (float)upm;
	r_max_em = (float)(x_max - x_min) / (float)upm;
	return avg != 0 && x_max > x_min;
}

struct FileTables {
	int face = 0;
	SmallTables tables;
};

// By the file's instance id, which is never given out twice: what is kept is a fact of the file's bytes.
HashMap<ObjectID, LocalVector<FileTables>> &file_tables() {
	static HashMap<ObjectID, LocalVector<FileTables>> *c = memnew((HashMap<ObjectID, LocalVector<FileTables>>));
	return *c;
}

const SmallTables &tables_of(FontFile *p_file, int p_face_index) {
	static uint32_t prune_at = 256;
	HashMap<ObjectID, LocalVector<FileTables>> &all = file_tables();
	if (all.size() >= prune_at) {
		LocalVector<ObjectID> gone;
		for (const KeyValue<ObjectID, LocalVector<FileTables>> &kv : all) {
			if (!ObjectDB::get_instance(kv.key)) {
				gone.push_back(kv.key);
			}
		}
		for (const ObjectID &id : gone) {
			all.erase(id);
		}
		prune_at = MAX(256u, (uint32_t)all.size() * 2);
	}
	LocalVector<FileTables> &faces = all[p_file->get_instance_id()];
	for (const FileTables &f : faces) {
		if (f.face == p_face_index) {
			return f.tables;
		}
	}
	FileTables entry;
	entry.face = p_face_index;
	extract_tables(p_file->get_data(), p_face_index, entry.tables);
	faces.push_back(entry);
	return faces[faces.size() - 1].tables;
}

} // namespace

bool read_font_vertical_metrics(const PackedByteArray &p_data, int p_face_index, FontVerticalMetrics &r_metrics) {
	SmallTables t;
	return extract_tables(p_data, p_face_index, t) && vertical_from_tables(t, r_metrics);
}

bool font_file_vertical_metrics(FontFile *p_file, int p_face_index, FontVerticalMetrics &r_metrics) {
	ERR_FAIL_NULL_V(p_file, false);
	return vertical_from_tables(tables_of(p_file, p_face_index), r_metrics);
}

bool font_file_control_widths(FontFile *p_file, float &r_avg_em, float &r_max_em) {
	ERR_FAIL_NULL_V(p_file, false);
	return control_from_tables(tables_of(p_file, 0), r_avg_em, r_max_em);
}

} // namespace HtmlUI
