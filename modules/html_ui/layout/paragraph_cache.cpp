/**************************************************************************/
/*  paragraph_cache.cpp                                                   */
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

#include "paragraph_cache.h"

#include "font_stats.h"
#include "text_stats.h"

#include "core/object/callable_mp.h"
#include "core/templates/hash_map.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"
#include "scene/resources/font.h"
#include "servers/text/text_server.h"

namespace HtmlUI {

namespace {

_FORCE_INLINE_ uint64_t mix(uint64_t p_hash, uint64_t p_value) {
	uint64_t h = (p_hash ^ p_value) * 0x9E3779B97F4A7C15ull;
	return h ^ (h >> 29);
}

TextServer *text_server() {
	TextServerManager *m = TextServerManager::get_singleton();
	return m ? m->get_primary_interface().ptr() : nullptr;
}

// ---- Font keys ----

struct FontKeyEntry {
	uint64_t key = 0;
	bool valid = false;
	bool watching = false; // connected to the font's `changed`, which clears `valid`
};

HashMap<uint64_t, FontKeyEntry> &font_keys() {
	static HashMap<uint64_t, FontKeyEntry> keys;
	return keys;
}

void font_changed(uint64_t p_font_id) {
	if (FontKeyEntry *e = font_keys().getptr(p_font_id)) {
		e->valid = false;
	}
}

// A font file's bytes, in one pass of two independent 64 bit chains (a font is up to megabytes, and the key is made again for every font
// of every chain the first time a page is laid out: two murmur3 passes over the same bytes cost more than the layout of a small page).
uint64_t hash_bytes(const PackedByteArray &p_data) {
	const uint8_t *p = p_data.ptr();
	const size_t n = (size_t)p_data.size();
	font_work_counters().file_hashes.increment();
	font_work_counters().bytes_hashed.add((int64_t)n);
	uint64_t h1 = 0x9E3779B97F4A7C15ull ^ n;
	uint64_t h2 = 0xC2B2AE3D27D4EB4Full + n;
	size_t i = 0;
	for (; i + 16 <= n; i += 16) {
		uint64_t a, b;
		memcpy(&a, p + i, 8);
		memcpy(&b, p + i + 8, 8);
		h1 = (h1 ^ a) * 0xFF51AFD7ED558CCDull;
		h1 ^= h1 >> 32;
		h2 = (h2 ^ b) * 0xC4CEB9FE1A85EC53ull;
		h2 ^= h2 >> 29;
	}
	for (; i < n; i++) {
		h1 = (h1 ^ p[i]) * 0x100000001B3ull;
		h2 = (h2 + p[i]) * 0x9E3779B97F4A7C15ull;
	}
	h1 ^= h1 >> 33;
	h1 *= 0xFF51AFD7ED558CCDull;
	h1 ^= h1 >> 33;
	h2 ^= h2 >> 31;
	h2 *= 0xC4CEB9FE1A85EC53ull;
	h2 ^= h2 >> 31;
	return h1 ^ ((h2 << 32) | (h2 >> 32));
}

uint64_t hash_variant(const Variant &p_v) {
	return (uint64_t)p_v.hash();
}

// What the TextServer holds for one face: everything that changes the glyphs or their advances.
uint64_t face_settings_key(TextServer *p_ts, const RID &p_rid) {
	uint64_t k = 0x66;
	// The text server answers the name, style and weight from the face, and opening a face of a font nothing has drawn with costs its
	// whole file read again (a WOFF2 is decompressed): the fallbacks of every chain would be opened by their key alone (task 514). A
	// font with no face open has had none of them set (setting one opens it), so they are what the data says, which the key has
	// already hashed: it leaves them out, and any font that was set or drawn with before its key is made has them in.
	if (!p_ts->font_get_size_cache_list(p_rid).is_empty()) {
		k = mix(k, p_ts->font_get_name(p_rid).hash64());
		k = mix(k, p_ts->font_get_style_name(p_rid).hash64());
		k = mix(k, (uint64_t)(int64_t)p_ts->font_get_style(p_rid));
		k = mix(k, (uint64_t)p_ts->font_get_weight(p_rid));
		k = mix(k, (uint64_t)p_ts->font_get_stretch(p_rid));
	}
	k = mix(k, (uint64_t)p_ts->font_get_face_index(p_rid));
	k = mix(k, (uint64_t)p_ts->font_get_antialiasing(p_rid));
	k = mix(k, (uint64_t)p_ts->font_get_hinting(p_rid));
	k = mix(k, (uint64_t)p_ts->font_get_subpixel_positioning(p_rid));
	k = mix(k, p_ts->font_get_keep_rounding_remainders(p_rid) ? 1 : 2);
	k = mix(k, p_ts->font_get_disable_embedded_bitmaps(p_rid) ? 1 : 2);
	k = mix(k, p_ts->font_get_bitmap_scale_by_ppem(p_rid) ? 1 : 2);
	k = mix(k, p_ts->font_get_generate_mipmaps(p_rid) ? 1 : 2);
	k = mix(k, p_ts->font_is_multichannel_signed_distance_field(p_rid) ? 1 : 2);
	k = mix(k, (uint64_t)p_ts->font_get_msdf_pixel_range(p_rid));
	k = mix(k, (uint64_t)p_ts->font_get_msdf_size(p_rid));
	k = mix(k, (uint64_t)p_ts->font_get_fixed_size(p_rid));
	k = mix(k, (uint64_t)p_ts->font_get_fixed_size_scale_mode(p_rid));
	k = mix(k, p_ts->font_is_allow_system_fallback(p_rid) ? 1 : 2);
	k = mix(k, p_ts->font_is_force_autohinter(p_rid) ? 1 : 2);
	k = mix(k, p_ts->font_is_modulate_color_glyphs(p_rid) ? 1 : 2);
	k = mix(k, (uint64_t)hash_murmur3_one_double(p_ts->font_get_embolden(p_rid)));
	k = mix(k, (uint64_t)hash_murmur3_one_double(p_ts->font_get_oversampling(p_rid)));
	k = mix(k, (uint64_t)hash_murmur3_one_double(p_ts->font_get_baseline_offset(p_rid)));
	for (int s = 0; s < TextServer::SPACING_MAX; s++) {
		k = mix(k, (uint64_t)p_ts->font_get_spacing(p_rid, (TextServer::SpacingType)s));
	}
	const Transform2D t = p_ts->font_get_transform(p_rid);
	for (int i = 0; i < 3; i++) {
		k = mix(k, ((uint64_t)hash_murmur3_one_float(t.columns[i].x) << 32) | hash_murmur3_one_float(t.columns[i].y));
	}
	k = mix(k, hash_variant(p_ts->font_get_variation_coordinates(p_rid)));
	k = mix(k, (uint64_t)p_ts->font_get_used_palette(p_rid));
	return k;
}

uint64_t memo_font_key(const Ref<Font> &p_font, int p_depth);

uint64_t compute_font_key(const Ref<Font> &p_font, int p_depth) {
	TextServer *ts = text_server();
	uint64_t k = 0x464F4E54ull;
	if (p_font.is_null() || !ts || p_depth > 8) {
		return mix(k, 0xDEAD);
	}
	bool identified = false; // something that tells this font from another one with the same settings
	if (Ref<FontFile> ff = p_font; ff.is_valid()) {
		const PackedByteArray data = ff->get_data();
		if (data.size() > 0) {
			k = mix(k, hash_bytes(data));
			k = mix(k, (uint64_t)data.size());
			identified = true;
		}
	} else if (Ref<FontVariation> fv = p_font; fv.is_valid()) {
		k = mix(k, 0x56 + memo_font_key(fv->get_base_font(), p_depth + 1));
		k = mix(k, hash_variant(fv->get_variation_opentype()));
		k = mix(k, (uint64_t)hash_murmur3_one_float(fv->get_variation_embolden()));
		k = mix(k, hash_variant(fv->get_variation_transform()));
		k = mix(k, (uint64_t)fv->get_variation_face_index());
		for (int s = 0; s < TextServer::SPACING_MAX; s++) {
			k = mix(k, (uint64_t)fv->get_spacing((TextServer::SpacingType)s));
		}
		k = mix(k, (uint64_t)hash_murmur3_one_float(fv->get_baseline_offset()));
		identified = true;
	} else if (Ref<SystemFont> sf = p_font; sf.is_valid()) {
		k = mix(k, hash_variant(sf->get_font_names()));
		k = mix(k, sf->get_font_italic() ? 1 : 2);
		k = mix(k, (uint64_t)sf->get_font_weight());
		k = mix(k, (uint64_t)sf->get_font_stretch());
		identified = true;
	}
	if (!identified) {
		// A bitmap font, a font of some other kind: nothing to compare but the instance, so it is only ever shared with itself.
		k = mix(k, (uint64_t)p_font->get_instance_id());
	}
	const TypedArray<Font> fallbacks = p_font->get_fallbacks();
	for (int i = 0; i < fallbacks.size(); i++) {
		k = mix(k, 0x46 + memo_font_key(fallbacks[i], p_depth + 1));
	}
	const TypedArray<RID> rids = p_font->get_rids();
	for (int i = 0; i < rids.size(); i++) {
		k = mix(k, face_settings_key(ts, rids[i]));
	}
	return k;
}

// ---- The cache ----

struct FontSnapshot {
	Ref<Font> font;
	uint64_t key = 0;
	uint64_t rids = 0;
};

uint64_t rids_hash(const Ref<Font> &p_font) {
	uint64_t h = 0x52;
	const TypedArray<RID> rids = p_font->get_rids();
	for (int i = 0; i < rids.size(); i++) {
		h = mix(h, ((RID)rids[i]).get_id());
	}
	return h;
}

struct Entry {
	RID rid;
	uint64_t signature = 0;
	int32_t holders = 0;
	int32_t cost = 0; // what it holds in the text server, estimated: see entry_cost()
	Vector<FontSnapshot> fonts;
	bool reused = false; // handed out by signature again after it was made: the same text is laid out more than once
	bool digit_copy = false; // made by paragraph_cache_with_digits(): its box may write other digits into it
	uint64_t twin_key = 0; // where a text that differs from it in digits alone finds it (Cache::by_twin), or 0
	bool is_line = false; // cut from another entry (paragraph_cache_line()): the entry it was cut from holds it
	// The lines cut from it, by (start, length): each is an entry of its own that this one holds once, and gives back when it is freed.
	HashMap<uint64_t, RID> lines;
	int32_t line_cost = 0; // what they are worth, which is part of `cost`
	// The entries with no holder, in the order they were let go of (a map's elements stay where they are in memory).
	Entry *older = nullptr;
	Entry *newer = nullptr;
};

struct Cache {
	HashMap<uint64_t, Entry> by_paragraph; // RID id -> entry: every paragraph the cache knows, held or not
	HashMap<uint64_t, uint64_t> by_signature; // signature -> RID id: the ones that may be handed out
	HashMap<uint64_t, uint64_t> by_twin; // the signature of a text with its digits all alike -> RID id: the newest paragraph shaped from such a text
	int64_t available = 0; // the cost of the entries with no holder
	Entry *oldest = nullptr; // of those
	Entry *newest = nullptr;
	int64_t held = 0; // the cost of the entries with a holder
	int64_t held_peak = 0; // the most of them, forgotten bit by bit once entries have to go: a layout that lets go of all its paragraphs and asks for them again must find them
	ParagraphCacheStats stats;
	bool enabled = true;
	static constexpr int64_t MAX_AVAILABLE = 2 * 1024 * 1024;
	static constexpr int64_t MAX_AVAILABLE_CEILING = 256 * 1024 * 1024;
	// How much may wait with no holder: 2 MiB of estimated cost (about 800 short texts, a few dozen long paragraphs), or twice what was held
	// at the most (a page of 8,000 paragraphs gives them all back at the start of each full layout, a resize for one, and takes them again;
	// emptying the cache over the limit made every one of those shape all its text afresh). Past that the ones let go of longest ago are
	// freed, a few at a time: a page that shows new numbers every frame never frees thousands of texts in one of them. It was a count of
	// 4,096 texts, which a counter that changes every frame filled with 12 MB of shaped digits nobody asked for again (task 526).
	static constexpr int32_t MAX_FREED_AT_ONCE = 2;
	void let_go(Entry &r_entry) {
		r_entry.older = newest;
		r_entry.newer = nullptr;
		(newest ? newest->newer : oldest) = &r_entry;
		newest = &r_entry;
		available += r_entry.cost;
	}
	void take(Entry &r_entry) {
		(r_entry.older ? r_entry.older->newer : oldest) = r_entry.newer;
		(r_entry.newer ? r_entry.newer->older : newest) = r_entry.older;
		r_entry.older = nullptr;
		r_entry.newer = nullptr;
		available -= r_entry.cost;
	}
	int64_t max_available() const { return CLAMP(held_peak * 2, MAX_AVAILABLE, MAX_AVAILABLE_CEILING); }
};

Cache &cache() {
	static Cache c;
	return c;
}

bool snapshot_current(const Entry &p_entry) {
	for (const FontSnapshot &f : p_entry.fonts) {
		if (paragraph_font_key(f.font) != f.key || rids_hash(f.font) != f.rids) {
			return false;
		}
	}
	return true;
}

// What a shaped paragraph holds in the text server, about: a fixed part (the HarfBuzz buffer it keeps, the bidi and break data, the glyph
// vectors: measured at 2.9 KB for a counter of a few digits) and a part per character (a buffer entry, a glyph, its break and bidi data).
// The cache keeps paragraphs nobody holds by the sum of this, not by their number: a page of long paragraphs would otherwise keep
// thousands of them at tens of KB each.
int32_t entry_cost(const RID &p_paragraph) {
	int32_t chars = 0;
	if (TextServer *ts = text_server()) {
		const Vector2i range = ts->shaped_text_get_range(p_paragraph);
		chars = MAX(range.y - range.x, 0);
	}
	return 1536 + (int32_t)MIN((int64_t)chars, (int64_t)1 << 20) * 128;
}

// Frees an entry nobody holds (and forgets it was ever handed out by signature, if it still was).
void free_entry(uint64_t p_rid_id) {
	Cache &c = cache();
	HashMap<uint64_t, Entry>::Iterator it = c.by_paragraph.find(p_rid_id);
	if (!it) {
		return;
	}
	HashMap<uint64_t, uint64_t>::Iterator sig = it->value.is_line ? c.by_signature.end() : c.by_signature.find(it->value.signature);
	if (sig && sig->value == p_rid_id) {
		c.by_signature.remove(sig);
	}
	if (it->value.twin_key != 0) {
		HashMap<uint64_t, uint64_t>::Iterator twin = c.by_twin.find(it->value.twin_key);
		if (twin && twin->value == p_rid_id) {
			c.by_twin.remove(twin);
		}
	}
	LocalVector<RID> lines; // given back below: a line that something still holds goes on until it lets go
	for (const KeyValue<uint64_t, RID> &kv : it->value.lines) {
		lines.push_back(kv.value);
	}
	if (TextServer *ts = text_server()) {
		ts->free_rid(it->value.rid);
	}
	c.by_paragraph.remove(it);
	for (const RID &line : lines) {
		paragraph_cache_release(line);
	}
}

} // namespace

namespace {

// A font's key, remembered by the font: the base font and the fallbacks of a chain are the same few files for every chain of a page, so a
// chain's key reads theirs from here and each font file's bytes are hashed once (the key of a chain once hashed every file of it again:
// task 708, TXT-5). A font that changes tells it (its `changed`, which a FontVariation passes on from its base and fallbacks).
uint64_t memo_font_key(const Ref<Font> &p_font, int p_depth) {
	if (p_font.is_null() || p_depth > 8) {
		return compute_font_key(p_font, p_depth); // (a chain this deep is cut short: its key is not the font's own)
	}
	const uint64_t id = p_font->get_instance_id();
	HashMap<uint64_t, FontKeyEntry> &keys = font_keys();
	static uint32_t sweep_at = 4096;
	if (keys.size() > sweep_at) {
		// Forget the fonts that are gone (an object id is never given out twice, so nothing can find an entry again). Marking every entry
		// invalid instead, as this once did, kept the table over its limit for good: each lookup then hashed the font's bytes again, which
		// made every layout of text after a few thousand fonts had been made (a long run of tests) a hundred times slower.
		LocalVector<uint64_t> gone;
		for (const KeyValue<uint64_t, FontKeyEntry> &kv : keys) {
			if (!ObjectDB::get_instance(ObjectID(kv.key))) {
				gone.push_back(kv.key);
			}
		}
		for (uint64_t g : gone) {
			keys.erase(g);
		}
		sweep_at = MAX(4096u, (uint32_t)keys.size() * 2);
	}
	if (const FontKeyEntry *known = keys.getptr(id)) {
		if (known->valid) {
			return known->key;
		}
	}
	// (the key of a font asks for the keys of its base and fallbacks, which add to the table: the entry is looked up again after)
	const uint64_t key = compute_font_key(p_font, p_depth);
	cache().stats.font_keys_computed++;
	FontKeyEntry &e = keys[id];
	e.key = key;
	e.valid = true;
	if (!e.watching) {
		e.watching = true;
		p_font->connect_changed(callable_mp_static(&font_changed).bind(id));
	}
	return e.key;
}

} // namespace

uint64_t paragraph_font_key(const Ref<Font> &p_font) {
	if (p_font.is_null()) {
		return 0;
	}
	return memo_font_key(p_font, 0);
}

RID paragraph_cache_acquire(uint64_t p_signature) {
	Cache &c = cache();
	HashMap<uint64_t, uint64_t>::Iterator sig = c.by_signature.find(p_signature);
	if (!c.enabled || !sig) {
		c.stats.misses++;
		return RID();
	}
	const uint64_t id = sig->value;
	Entry *e = c.by_paragraph.getptr(id);
	if (!e) {
		c.by_signature.remove(sig);
		c.stats.misses++;
		return RID();
	}
	if (!snapshot_current(*e)) {
		// A font it was shaped with changed or was rebuilt: its glyphs name faces that are not what they were. Nobody new gets it;
		// whoever holds it keeps it until they release it.
		c.by_signature.remove(sig);
		if (e->holders == 0) {
			c.take(*e);
			free_entry(id);
		}
		c.stats.misses++;
		return RID();
	}
	if (e->holders == 0) {
		c.take(*e);
		c.held += e->cost;
		c.held_peak = MAX(c.held_peak, c.held);
	} else {
		c.stats.shared_hits++;
	}
	e->holders++;
	e->reused = true;
	c.stats.hits++;
	return e->rid;
}

void paragraph_cache_register(RID p_paragraph, uint64_t p_signature, const Vector<Ref<Font>> &p_fonts, uint64_t p_twin_key) {
	Cache &c = cache();
	if (!c.enabled) {
		return; // not tracked: paragraph_cache_release() frees it
	}
	Entry e;
	e.rid = p_paragraph;
	e.signature = p_signature;
	e.holders = 1;
	e.cost = entry_cost(p_paragraph);
	for (const Ref<Font> &f : p_fonts) {
		if (f.is_null()) {
			continue;
		}
		bool known = false;
		for (const FontSnapshot &s : e.fonts) {
			known = known || s.font == f;
		}
		if (!known) {
			FontSnapshot snap;
			snap.font = f;
			snap.key = paragraph_font_key(f);
			snap.rids = rids_hash(f);
			e.fonts.push_back(snap);
		}
	}
	// Another paragraph under this signature (kept by its holders after a font change) stops being handed out: the newest wins.
	if (HashMap<uint64_t, uint64_t>::Iterator old = c.by_signature.find(p_signature)) {
		const uint64_t old_id = old->value;
		c.by_signature.remove(old);
		if (Entry *o = c.by_paragraph.getptr(old_id); o && o->holders == 0) {
			c.take(*o);
			free_entry(old_id);
		}
	}
	c.by_signature[p_signature] = p_paragraph.get_id();
	if (p_twin_key != 0) {
		e.twin_key = p_twin_key;
		c.by_twin[p_twin_key] = p_paragraph.get_id();
	}
	c.by_paragraph[p_paragraph.get_id()] = e;
	c.held += e.cost;
	c.held_peak = MAX(c.held_peak, c.held);
}

bool paragraph_cache_is_shared(RID p_paragraph) {
	return cache().by_paragraph.has(p_paragraph.get_id());
}

RID paragraph_cache_with_digits(RID p_paragraph, const String &p_text) {
	Cache &c = cache();
	const Entry *from = c.by_paragraph.getptr(p_paragraph.get_id());
	TextServer *ts = text_server();
	if (!c.enabled || !ts || !from || from->holders <= 0 || !snapshot_current(*from)) {
		return RID();
	}
	const RID made = ts->shaped_text_duplicate_with_digits(p_paragraph, p_text);
	if (!made.is_valid()) {
		return RID();
	}
	Entry e;
	e.rid = made;
	e.holders = 1;
	e.fonts = from->fonts;
	e.digit_copy = true;
	e.cost = entry_cost(made);
	c.by_paragraph[made.get_id()] = e; // (in no signature's name: it is freed when its last holder lets go)
	c.held += e.cost;
	c.held_peak = MAX(c.held_peak, c.held);
	c.stats.digit_copies++;
	text_work().digit_objects_made++;
	return made;
}

RID paragraph_cache_twin(uint64_t p_twin_key, const String &p_text, uint64_t p_signature) {
	Cache &c = cache();
	TextServer *ts = text_server();
	HashMap<uint64_t, uint64_t>::Iterator twin = c.by_twin.find(p_twin_key);
	if (!c.enabled || !ts || !twin) {
		return RID();
	}
	const Entry *from = c.by_paragraph.getptr(twin->value);
	if (!from || from->digit_copy || from->is_line || !snapshot_current(*from)) {
		return RID();
	}
	const RID made = ts->shaped_text_duplicate_with_digits(from->rid, p_text);
	if (!made.is_valid()) {
		return RID();
	}
	Entry e;
	e.rid = made;
	e.holders = 1;
	e.fonts = from->fonts;
	e.signature = p_signature;
	e.twin_key = p_twin_key;
	e.cost = entry_cost(made);
	// Another paragraph under this signature (kept by its holders) stops being handed out: the newest wins (as in paragraph_cache_register()).
	if (HashMap<uint64_t, uint64_t>::Iterator old = c.by_signature.find(p_signature)) {
		const uint64_t old_id = old->value;
		c.by_signature.remove(old);
		if (Entry *o = c.by_paragraph.getptr(old_id); o && o->holders == 0) {
			c.take(*o);
			free_entry(old_id);
		}
	}
	c.by_signature[p_signature] = made.get_id();
	c.by_twin[p_twin_key] = made.get_id();
	c.by_paragraph[made.get_id()] = e;
	c.held += e.cost;
	c.held_peak = MAX(c.held_peak, c.held);
	c.stats.digit_copies++;
	text_work().digit_objects_made++;
	return made;
}

bool paragraph_cache_set_digits(RID p_digit_copy, const String &p_text) {
	Cache &c = cache();
	Entry *e = c.by_paragraph.getptr(p_digit_copy.get_id());
	TextServer *ts = text_server();
	if (!c.enabled || !ts || !e || !e->digit_copy || e->holders != 2 || !e->lines.is_empty()) {
		return false;
	}
	if (!ts->shaped_text_set_digits(p_digit_copy, p_text)) {
		return false;
	}
	c.stats.digits_in_place++;
	text_work().digits_in_place++;
	return true;
}

RID paragraph_cache_line(RID p_paragraph, int p_start, int p_length) {
	Cache &c = cache();
	TextServer *ts = text_server();
	if (!ts) {
		return RID();
	}
	Entry *parent = c.enabled ? c.by_paragraph.getptr(p_paragraph.get_id()) : nullptr;
	// (Lines are kept for a paragraph that is laid out more than once: a text shaped to be shown once, a counter's, would only pay to register them.)
	const bool shared = parent && parent->holders > 0 && parent->reused && !parent->digit_copy && !parent->is_line;
	const uint64_t key = ((uint64_t)(uint32_t)p_start << 32) | (uint64_t)(uint32_t)p_length;
	if (shared) {
		if (const RID *known = parent->lines.getptr(key)) {
			if (Entry *line = c.by_paragraph.getptr(known->get_id())) {
				line->holders++;
				text_work().line_cache_hits++;
				return *known;
			}
		}
	}
	text_work().line_substrs++;
	const RID made = ts->shaped_text_substr(p_paragraph, p_start, p_length);
	if (!made.is_valid() || !shared) {
		return made;
	}
	// What the lines of one paragraph may be worth: a few times the paragraph (a width animation cuts new ones as the breaks move).
	const int32_t cost = entry_cost(made);
	if ((int64_t)parent->line_cost + cost > (int64_t)(parent->cost - parent->line_cost) * 3 + 128 * 1024) {
		return made; // the caller's alone
	}
	Entry line;
	line.rid = made;
	line.holders = 2; // the paragraph's, and the caller's
	line.is_line = true;
	c.by_paragraph[made.get_id()] = line;
	parent = c.by_paragraph.getptr(p_paragraph.get_id()); // (looked up again: the table grew)
	parent->lines[key] = made;
	parent->line_cost += cost;
	parent->cost += cost;
	c.held += cost;
	c.held_peak = MAX(c.held_peak, c.held);
	return made;
}

bool paragraph_cache_hold(RID p_paragraph) {
	Entry *e = cache().by_paragraph.getptr(p_paragraph.get_id());
	if (!e || e->holders <= 0) {
		return false;
	}
	e->holders++;
	return true;
}

void paragraph_cache_release(RID p_paragraph) {
	if (!p_paragraph.is_valid()) {
		return;
	}
	Cache &c = cache();
	HashMap<uint64_t, Entry>::Iterator it = c.by_paragraph.find(p_paragraph.get_id());
	if (!it) {
		if (TextServer *ts = text_server()) {
			ts->free_rid(p_paragraph);
		}
		return;
	}
	Entry &e = it->value;
	if (--e.holders > 0) {
		return;
	}
	c.held -= e.cost;
	const uint64_t id = p_paragraph.get_id();
	HashMap<uint64_t, uint64_t>::Iterator sig = e.is_line ? c.by_signature.end() : c.by_signature.find(e.signature);
	if (!sig || sig->value != id) {
		free_entry(id); // no longer handed out (a newer one replaced it, or a font changed)
		return;
	}
	c.let_go(e);
	for (int32_t i = 0; i < Cache::MAX_FREED_AT_ONCE && c.available > c.max_available(); i++) {
		Entry &old = *c.oldest;
		const int64_t cost = old.cost;
		c.take(old);
		free_entry(old.rid.get_id());
		c.held_peak = MAX(c.held, c.held_peak - cost);
	}
}

void paragraph_cache_clear() {
	Cache &c = cache();
	LocalVector<uint64_t> free_ids;
	for (const KeyValue<uint64_t, Entry> &kv : c.by_paragraph) {
		if (kv.value.holders == 0) {
			free_ids.push_back(kv.key);
		}
	}
	for (uint64_t id : free_ids) {
		free_entry(id);
	}
	c.available = 0;
	c.oldest = nullptr;
	c.newest = nullptr;
	c.held_peak = c.held;
}

ParagraphCacheStats paragraph_cache_stats() {
	Cache &c = cache();
	ParagraphCacheStats s = c.stats;
	s.entries = 0;
	s.held = 0;
	for (const KeyValue<uint64_t, Entry> &kv : c.by_paragraph) {
		if (!kv.value.is_line) { // (a line is part of the paragraph it was cut from)
			s.entries++;
			s.held += kv.value.holders > 0 ? 1 : 0;
		}
	}
	return s;
}

void paragraph_cache_set_enabled(bool p_enabled) {
	cache().enabled = p_enabled;
}

void paragraph_cache_reset_stats() {
	cache().stats = ParagraphCacheStats();
}

} // namespace HtmlUI
