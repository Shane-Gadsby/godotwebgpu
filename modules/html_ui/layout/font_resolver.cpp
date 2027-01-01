/**************************************************************************/
/*  font_resolver.cpp                                                     */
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

#include "../style/css_values.h"
#include "font_line_gap.h"
#include "font_stats.h"
#include "glyph_cache.h"
#include "layout_internal.h"
#include "layout_tree.h"
#include "paragraph_cache.h"

#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/os/os.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"
#include "servers/text/text_server.h"

#ifdef TOOLS_ENABLED
#include "editor/themes/builtin_fonts.gen.h"
#endif

#ifdef HTML_UI_EMOJI_FONT_ENABLED
#include "emoji_font_data.gen.h" // the html_ui_emoji_font build option (layout/emoji_font_gen.py)
#endif

namespace HtmlUI {

// FontResolver: maps a ComputedStyle's font-family / font-weight / font-style to a Godot Font.
// - Registered @font-face fonts (register_font_face) win over system fonts of the same family name, matched per
//   CSS Fonts 4 section 5.2 (font-style first, then font-weight).
// - Generic families (sans-serif, serif, monospace, system-ui, ...) and installed family names become SystemFonts.
// - The result is always a FontVariation that lists the remaining families and the theme's default font as fallbacks,
//   with the weight applied as a "wght" variation when the matched face is a variable font.
// Hinting is off and sub-pixel positioning on (that is what Chrome does on Linux), so advances are fractional.

namespace {

struct FaceEntry {
	int weight = 400;
	FontStyle style = FONT_STYLE_NORMAL;
	Ref<Font> font;
	Vector<Vector2i> ranges; // unicode-range; empty is every character
	bool covers(char32_t p_char) const {
		if (ranges.is_empty()) {
			return true;
		}
		for (const Vector2i &r : ranges) {
			if ((int64_t)p_char >= r.x && (int64_t)p_char <= r.y) {
				return true;
			}
		}
		return false;
	}
};

struct State {
	HashMap<String, Vector<FaceEntry>> faces; // lower-case family -> faces
	HashSet<String> ranged_families; // the families with a unicode-range face
	HashMap<String, int> blocked_families; // font-display: families in their block period (lower case -> views waiting)
	HashMap<String, uint32_t> released_families; // family -> release_serial when its last block period ended
	uint32_t release_serial = 0;
	HashMap<String, Ref<Font>> cache;
	HashMap<uint64_t, Ref<Font>> fast_cache; // The same fonts by the family names' hashes, without building the key string (perf).
	// What each style (by address, as a layout pass asks for the same few thousand again and again) resolved to, so that the look-up costs
	// no hashing of the family names (task 708, TXT-6). An entry holds the style's family list (a copy of the list shares its buffer, and
	// a change of the style's list makes a buffer of its own), so the buffer's address tells that the list is the same one. Dropped
	// with fast_cache: whatever empties that, empties this.
	struct StyleMemo {
		const ComputedStyle *style = nullptr;
		Vector<String> family;
		String variation;
		StringName lang;
		int weight = 0;
		FontStyle font_style = FONT_STYLE_NORMAL;
		float stretch = 100.0f;
		Ref<Font> font;
	};
	static constexpr int STYLE_MEMO_SIZE = 256;
	StyleMemo style_memo[STYLE_MEMO_SIZE];
	void drop_fast() {
		fast_cache.clear();
		for (int i = 0; i < STYLE_MEMO_SIZE; i++) {
			style_memo[i] = StyleMemo();
		}
	}
	HashMap<String, bool> system_family_exists;
	int system_fonts_mode = -1; // -1: read html_ui/text/system_fonts when first needed, 0 off, 1 on
	HashMap<uint64_t, Ref<Font>> private_copies; // a font (by instance id) -> its copy without the system fallback, see without_system_fallback()
	// MSDF: the bitmap font object (by instance id) -> its twin with MSDF glyphs, made once however many styles use the face.
	HashMap<uint64_t, Ref<Font>> twins;
	// A font the engine shares with Controls (the theme's default, a project fallback font) by instance id -> its copy with the colour
	// bitmap strikes sized as Chrome does, see emoji_sized().
	HashMap<uint64_t, Ref<Font>> emoji_copies;
	// The bitmap fonts' RIDs, as a shaped glyph names them, -> the RID of the same glyphs in the MSDF font chain of the style that
	// resolved them. The chain is kept in `owner` so the RID stays valid.
	struct TwinRid {
		RID rid;
		Ref<Font> owner;
	};
	HashMap<uint64_t, TwinRid> twin_rids;
	// Task 505: the faces a view registers one by one after clear_font_faces(), in the order it registered them, so the next
	// clear_font_faces() can tell that the same view (or another page with the same @font-face rules) registers the same list again.
	struct Registration {
		String family; // lower case
		int weight = 400;
		FontStyle style = FONT_STYLE_NORMAL;
		ObjectID font; // by id, so a list that is set aside does not keep a face alive that nothing else holds
		Vector<Vector2i> ranges;
		bool operator==(const Registration &p_other) const {
			return family == p_other.family && weight == p_other.weight && style == p_other.style && font == p_other.font && ranges == p_other.ranges;
		}
	};
	Vector<Registration> registered;
	// The list the last clear_font_faces() set aside instead of throwing away what was resolved from it. While `holding`, each
	// register_font_face() call that repeats the next entry of it costs nothing; the first that differs, or the first read of the
	// resolver with entries left over, makes the clear that was put off (end_holding()).
	Vector<Registration> held;
	int held_pos = 0;
	bool holding = false;
	HashMap<String, Vector<FaceEntry>> held_faces; // what the list held was made of (kept for stash_resolved(), if it turns out to be set aside for good)
	HashSet<String> held_ranged;

	// Task 708 (TXT-13): what was resolved against each face list is kept by the list, not thrown away when another view registers a different
	// one. A list is named by the hash of its registrations (list_key()). The chains of the list in force are in `cache` and `fast_cache`
	// (and `resolved_for` names the list); those of the lists set aside are here, with the faces they were made from, so that a view whose
	// faces are not the ones in force puts them back (FontResolver::activate_face_list()) and finds its chains, its font metrics and its
	// text as they were.
	struct StashedList {
		HashMap<String, Vector<FaceEntry>> faces;
		HashSet<String> ranged_families;
		Vector<Registration> registered;
		HashMap<String, Ref<Font>> cache;
		HashMap<uint64_t, Ref<Font>> fast_cache;
		uint64_t used = 0;
	};
	static constexpr int MAX_STASHED_LISTS = 16;
	HashMap<uint64_t, StashedList> stash;
	HashMap<uint64_t, int> list_holders; // the views that noted a list (FontResolver::retain_face_list()): only those are kept when set aside
	uint32_t system_fonts_serial = 0;
	uint64_t stash_serial = 0;
	uint64_t resolved_for = 0; // the key of the list `cache` was resolved against; 0 until settle() has named the list in force
	bool key_stale = true; // `registered` changed since resolved_for was set
};

// Never destroyed: Ref<Font> members must not be released after the engine's own teardown. clear_font_faces(true) empties it.
State &state_raw() {
	static State *s = memnew(State);
	return *s;
}

// What the fallback fonts, the system fonts and the emoji font changing makes of everything resolved, in every list.
void drop_all_resolved(State &s) {
	s.cache.clear();
	s.drop_fast();
	for (KeyValue<uint64_t, State::StashedList> &kv : s.stash) {
		kv.value.cache.clear();
		kv.value.fast_cache.clear();
	}
	clear_font_metrics_cache();
}

uint64_t list_key(const Vector<State::Registration> &p_list) {
	uint64_t h = 0x4C495354ull;
	for (const State::Registration &r : p_list) {
		h = (h ^ (uint64_t)r.family.hash()) * 0x9E3779B97F4A7C15ull;
		h = (h ^ ((uint64_t)(uint32_t)r.weight << 8 | (uint64_t)r.style)) * 0x9E3779B97F4A7C15ull;
		h = (h ^ (uint64_t)r.font) * 0x9E3779B97F4A7C15ull;
		for (const Vector2i &range : r.ranges) {
			h = (h ^ ((uint64_t)(uint32_t)range.x << 32 | (uint32_t)range.y)) * 0x9E3779B97F4A7C15ull;
		}
		h ^= h >> 29;
	}
	return h | 1; // never 0
}

// Puts what was resolved against the list in force aside, under that list's key, with the list (p_faces and the rest are its content:
// the caller says, because a put-off clear has already emptied the live ones). Only a list some view holds is kept (the view puts it
// back when it lays out or draws): the faces of a list nobody holds go with it, as they always did.
void stash_resolved(State &s, const HashMap<String, Vector<FaceEntry>> &p_faces, const HashSet<String> &p_ranged, const Vector<State::Registration> &p_registered) {
	if (s.resolved_for == 0 || !s.list_holders.has(s.resolved_for)) {
		s.cache.clear();
		s.drop_fast();
		s.resolved_for = 0;
		clear_font_metrics_cache();
		return;
	}
	{
		State::StashedList &e = s.stash[s.resolved_for];
		e.faces = p_faces;
		e.ranged_families = p_ranged;
		e.registered = p_registered;
		e.cache = s.cache;
		e.fast_cache = s.fast_cache;
		e.used = ++s.stash_serial;
		// Too many lists: the one used longest ago goes, with its chains, and so does everything that was measured with them (the
		// measurements are by the address of a font).
		bool evicted = false;
		while (s.stash.size() > State::MAX_STASHED_LISTS) {
			uint64_t oldest = 0;
			uint64_t oldest_used = UINT64_MAX;
			for (const KeyValue<uint64_t, State::StashedList> &kv : s.stash) {
				if (kv.value.used < oldest_used) {
					oldest_used = kv.value.used;
					oldest = kv.key;
				}
			}
			s.stash.erase(oldest);
			evicted = true;
		}
		if (evicted) {
			s.twin_rids.clear();
			clear_font_metrics_cache();
		}
	}
	s.cache.clear();
	s.drop_fast();
	s.resolved_for = 0;
}

// Ends a put-off clear_font_faces(): faces that were not registered again are gone from the list in force. What was resolved with the
// list that was set aside is kept for it, to come back with it if a view registers it again.
void end_holding(State &s) {
	if (!s.holding) {
		return;
	}
	const bool all_again = s.held_pos >= s.held.size();
	s.holding = false;
	if (!all_again) {
		const bool kept = s.resolved_for != 0 && s.list_holders.has(s.resolved_for);
		stash_resolved(s, s.held_faces, s.held_ranged, s.held);
		if (!kept) {
			s.twin_rids.clear(); // (the pairs of RIDs name the chains of the list that is gone)
		}
		s.key_stale = true;
	}
	s.held.clear();
	s.held_faces.clear();
	s.held_ranged.clear();
	s.held_pos = 0;
}

// Names the list in force, and takes what was resolved against it before, if anything was.
void settle(State &s) {
	s.key_stale = false;
	const uint64_t key = list_key(s.registered);
	if (key == s.resolved_for) {
		return;
	}
	s.cache.clear();
	s.drop_fast();
	HashMap<uint64_t, State::StashedList>::Iterator it = s.stash.find(key);
	if (it) {
		s.cache = it->value.cache;
		s.fast_cache = it->value.fast_cache;
		s.stash.remove(it);
	}
	s.resolved_for = key;
}

// What every reader of the resolver goes through: the faces are settled first.
State &state() {
	State &s = state_raw();
	if (s.holding) {
		end_holding(s);
	}
	if (s.key_stale) {
		settle(s);
	}
	return s;
}

bool is_generic_family(const String &p_lower) {
	return p_lower == "serif" || p_lower == "sans-serif" || p_lower == "monospace" || p_lower == "cursive" || p_lower == "fantasy" || p_lower == "system-ui" || p_lower == "ui-sans-serif" || p_lower == "ui-serif" || p_lower == "ui-monospace" || p_lower == "ui-rounded" || p_lower == "emoji" || p_lower == "math" || p_lower == "fangsong";
}

String generic_to_system_name(const String &p_lower) {
	if (p_lower == "serif" || p_lower == "ui-serif") {
		return "serif";
	}
	if (p_lower == "monospace" || p_lower == "ui-monospace") {
		return "monospace";
	}
	if (p_lower == "cursive") {
		return "cursive";
	}
	if (p_lower == "fantasy") {
		return "fantasy";
	}
	return "sans-serif";
}

bool is_variable_with_weight(const Ref<Font> &p_font, Vector3 *r_range = nullptr) {
	Ref<FontFile> ff = p_font;
	if (ff.is_null()) {
		return false;
	}
	Dictionary axes = ff->get_supported_variation_list();
	int64_t tag = OT_TAG('w', 'g', 'h', 't');
	if (axes.has(tag)) {
		if (r_range) {
			*r_range = axes[tag];
		}
		return true;
	}
	return false;
}

// CSS Fonts 4 section 5.2 steps 3-4: pick the face of a family for the wanted weight and style.
int match_face(const Vector<FaceEntry> &p_faces, int p_weight, FontStyle p_style) {
	if (p_faces.is_empty()) {
		return -1;
	}
	// Style: wanted style, then the closest alternatives.
	FontStyle order[3];
	if (p_style == FONT_STYLE_ITALIC) {
		order[0] = FONT_STYLE_ITALIC;
		order[1] = FONT_STYLE_OBLIQUE;
		order[2] = FONT_STYLE_NORMAL;
	} else if (p_style == FONT_STYLE_OBLIQUE) {
		order[0] = FONT_STYLE_OBLIQUE;
		order[1] = FONT_STYLE_ITALIC;
		order[2] = FONT_STYLE_NORMAL;
	} else {
		order[0] = FONT_STYLE_NORMAL;
		order[1] = FONT_STYLE_OBLIQUE;
		order[2] = FONT_STYLE_ITALIC;
	}
	LocalVector<int> candidates;
	for (int o = 0; o < 3 && candidates.is_empty(); o++) {
		for (int i = 0; i < p_faces.size(); i++) {
			if (p_faces[i].style == order[o]) {
				candidates.push_back(i);
			}
		}
	}
	if (candidates.is_empty()) {
		return 0;
	}
	// A variable face covers every weight.
	for (int c : candidates) {
		if (is_variable_with_weight(p_faces[c].font)) {
			return c;
		}
	}
	// Weight.
	int best = -1;
	auto weight_of = [&](int p_c) { return p_faces[p_c].weight; };
	// Exact.
	for (int c : candidates) {
		if (weight_of(c) == p_weight) {
			return c;
		}
	}
	auto pick_below = [&](int p_limit) { // Closest weight <= p_limit, searching downwards.
		int found = -1;
		for (int c : candidates) {
			if (weight_of(c) <= p_limit && (found < 0 || weight_of(c) > weight_of(found))) {
				found = c;
			}
		}
		return found;
	};
	auto pick_above = [&](int p_limit) { // Closest weight >= p_limit, searching upwards.
		int found = -1;
		for (int c : candidates) {
			if (weight_of(c) >= p_limit && (found < 0 || weight_of(c) < weight_of(found))) {
				found = c;
			}
		}
		return found;
	};
	if (p_weight >= 400 && p_weight <= 500) {
		// Weights between the wanted one and 500 ascending, then below wanted descending, then above 500 ascending.
		int c = -1;
		for (int cand : candidates) {
			int w = weight_of(cand);
			if (w >= p_weight && w <= 500 && (c < 0 || w < weight_of(c))) {
				c = cand;
			}
		}
		if (c < 0) {
			c = pick_below(p_weight);
		}
		if (c < 0) {
			c = pick_above(500);
		}
		best = c;
	} else if (p_weight < 400) {
		best = pick_below(p_weight);
		if (best < 0) {
			best = pick_above(p_weight);
		}
	} else {
		best = pick_above(p_weight);
		if (best < 0) {
			best = pick_below(p_weight);
		}
	}
	return best < 0 ? candidates[0] : best;
}

// font-variation-settings: the "tag" value pairs as a dictionary of tags (int) to values.
Dictionary parse_variation_settings(const String &p_settings) {
	Dictionary coords;
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (!ts || p_settings.is_empty()) {
		return coords;
	}
	const Vector<String> parts = p_settings.split(",", false);
	for (const String &part : parts) {
		const String t = part.strip_edges();
		const int q1 = t.find_char('"');
		if (q1 < 0 || q1 + 5 > t.length()) {
			continue;
		}
		coords[ts->name_to_tag(t.substr(q1 + 1, 4))] = t.substr(q1 + 6).strip_edges().to_float();
	}
	return coords;
}

Ref<Font> make_system_font(const String &p_name, int p_weight, bool p_italic, float p_stretch = 100.0f) {
	Ref<SystemFont> sf;
	sf.instantiate();
	sf->set_font_weight(p_weight);
	sf->set_font_stretch((int)Math::round(p_stretch));
	sf->set_font_italic(p_italic);
	sf->set_hinting(TextServer::HINTING_NONE);
	sf->set_subpixel_positioning(TextServer::SUBPIXEL_POSITIONING_ONE_QUARTER);
	sf->set_antialiasing(TextServer::FONT_ANTIALIASING_GRAY);
	sf->set_bitmap_scale_by_ppem(true); // Chrome's emoji size, see emoji_sized()
	// Last: with a name, each of the setters above looks the font up and loads it again.
	PackedStringArray names;
	names.push_back(p_name);
	sf->set_font_names(names);
	return sf;
}

// A face that is a registered font, adjusted to the wanted weight and style.
Ref<Font> adapt_face(const FaceEntry &p_face, int p_weight, FontStyle p_style, float p_stretch, const Dictionary &p_variation) {
	Ref<FontVariation> fv;
	fv.instantiate();
	fv->set_base_font(p_face.font);
	Vector3 range;
	Dictionary coords;
	const Ref<FontFile> ff = p_face.font;
	const Dictionary axes = ff.is_valid() ? ff->get_supported_variation_list() : Dictionary();
	if (is_variable_with_weight(p_face.font, &range)) {
		coords[(int64_t)OT_TAG('w', 'g', 'h', 't')] = CLAMP((float)p_weight, range.x, range.y);
	} else if (p_weight >= 600 && p_face.weight < 600) {
		fv->set_variation_embolden(0.4f); // Synthetic bold.
	}
	// font-stretch on a variable font with a width axis.
	const int64_t wdth = OT_TAG('w', 'd', 't', 'h');
	if (p_stretch != 100.0f && axes.has(wdth)) {
		const Vector3 r = axes[wdth];
		coords[wdth] = CLAMP(p_stretch, r.x, r.y);
	}
	// font-variation-settings override both, each axis kept inside the range the font declares.
	for (const Variant &k : p_variation.keys()) {
		float v = p_variation[k];
		if (axes.has(k)) {
			const Vector3 r = axes[k];
			v = CLAMP(v, r.x, r.y);
		}
		coords[k] = v;
	}
	if (!coords.is_empty()) {
		fv->set_variation_opentype(coords);
	}
	if (p_style != FONT_STYLE_NORMAL && p_face.style == FONT_STYLE_NORMAL) {
		fv->set_variation_transform(Transform2D(1.0f, 0.2f, 0.0f, 1.0f, 0.0f, 0.0f)); // Synthetic oblique: x grows with y, as in the default theme.
	}
	return fv;
}

} // namespace

void FontResolver::register_font_face(const String &p_family, int p_weight, FontStyle p_style, const Ref<Font> &p_font, const Vector<Vector2i> &p_ranges) {
	ERR_FAIL_COND(p_font.is_null());
	State &s = state_raw();
	FaceEntry e;
	e.weight = p_weight;
	e.style = p_style;
	e.font = p_font;
	e.ranges = p_ranges;
	const String lower = p_family.strip_edges().to_lower();
	// The same face again, in the place it had before the clear_font_faces() that put its clear off: nothing a view resolved with it
	// changes, so the font tables and everything resolved from them stay (a view with the page's @font-face rules does this each time
	// it is made: task 505).
	State::Registration reg;
	reg.family = lower;
	reg.weight = p_weight;
	reg.style = p_style;
	reg.font = p_font->get_instance_id();
	reg.ranges = p_ranges;
	bool again = false;
	if (s.holding) {
		again = s.held_pos < s.held.size() && s.held[s.held_pos] == reg;
		if (again) {
			s.held_pos++;
		} else {
			end_holding(s); // a different list: what was set aside is gone from the list in force (what was resolved with it is kept for it)
		}
	}
	if (!again) {
		// The list in force changes: what was resolved against it waits under its key, for a view whose faces they are.
		stash_resolved(s, s.faces, s.ranged_families, s.registered);
		s.key_stale = true;
	}
	if (!p_ranges.is_empty()) {
		s.ranged_families.insert(lower);
	}
	Ref<FontFile> ff = p_font;
	if (ff.is_valid() && !again) {
		ff->set_hinting(TextServer::HINTING_NONE);
		ff->set_subpixel_positioning(TextServer::SUBPIXEL_POSITIONING_ONE_QUARTER);
		ff->set_bitmap_scale_by_ppem(true); // the page's own face, so like the hinting above it is set in place: see emoji_sized()
	}
	s.faces[lower].push_back(e);
	s.registered.push_back(reg);
}

uint64_t FontResolver::get_face_list() {
	return state().resolved_for;
}

void FontResolver::retain_face_list(uint64_t p_list) {
	if (p_list != 0) {
		state_raw().list_holders[p_list]++;
	}
}

void FontResolver::release_face_list(uint64_t p_list) {
	State &s = state_raw();
	HashMap<uint64_t, int>::Iterator it = s.list_holders.find(p_list);
	if (!it || --it->value > 0) {
		return;
	}
	s.list_holders.remove(it);
	// Nobody holds it any more: what was kept for it goes, and with it the faces nothing else holds.
	if (s.stash.erase(p_list)) {
		s.twin_rids.clear();
		clear_font_metrics_cache();
	}
}

uint32_t FontResolver::get_system_fonts_serial() {
	return state_raw().system_fonts_serial;
}

bool FontResolver::activate_face_list(uint64_t p_list) {
	State &s = state();
	if (p_list == 0) {
		return false;
	}
	if (p_list == s.resolved_for) {
		return true;
	}
	HashMap<uint64_t, State::StashedList>::Iterator it = s.stash.find(p_list);
	if (!it) {
		return false; // it was let go (more lists than the table keeps): the view registers its faces again
	}
	State::StashedList list = it->value;
	s.stash.remove(it);
	stash_resolved(s, s.faces, s.ranged_families, s.registered); // the list in force waits, if it has anything resolved
	s.faces = list.faces;
	s.ranged_families = list.ranged_families;
	s.registered = list.registered;
	s.cache = list.cache;
	s.fast_cache = list.fast_cache;
	s.resolved_for = p_list;
	s.key_stale = false;
	return true;
}

void FontResolver::block_family(const String &p_family, bool p_blocked) {
	State &s = state_raw();
	const String key = p_family.strip_edges().to_lower();
	int &count = s.blocked_families[key];
	count = MAX(0, count + (p_blocked ? 1 : -1));
	if (count == 0) {
		s.blocked_families.erase(key);
		if (!p_blocked) {
			s.released_families[key] = ++s.release_serial;
		}
	}
}

uint32_t FontResolver::get_release_serial() {
	return state_raw().release_serial;
}

void FontResolver::get_families_released_since(uint32_t p_serial, Vector<String> &r_families) {
	for (const KeyValue<String, uint32_t> &kv : state_raw().released_families) {
		if (kv.value > p_serial) {
			r_families.push_back(kv.key);
		}
	}
}

bool FontResolver::is_first_family_blocked(const ComputedStyle &p_style) {
	State &s = state_raw();
	return !s.blocked_families.is_empty() && !p_style.font_family.is_empty() && s.blocked_families.has(String(p_style.font_family[0]).strip_edges().to_lower());
}

void FontResolver::clear_font_faces(bool p_release_twins) {
	State &s = state_raw();
	end_holding(s); // a clear the one before put off is settled first
	// With no face registered there is nothing the resolved chains, the font metrics and the system font lookups could have been made
	// from: every view's first update comes here, and starting those over for each (the fontconfig lookups and measuring a glyph of each
	// font) was most of the first layout of a page that loads no @font-face. register_font_face() clears them when a face is added.
	// A table that has grown large is started over all the same.
	const bool had_faces = !s.faces.is_empty() || !s.ranged_families.is_empty();
	const bool small = !p_release_twins && s.cache.size() <= 1024 && s.system_family_exists.size() <= 1024;
	// With faces registered, the views that make their page's @font-face rules register them again (a new view of the same page, the
	// same rules in each of Tuckr's pages): the clear is put off until a read or a registration that differs shows that the list
	// changed, and a list that came back the same costs nothing (task 505, measured at 10-15 ms a new view before).
	const bool hold = had_faces && small && !s.registered.is_empty();
	const bool keep_resolved = (!had_faces && small) || hold;
	if (hold) {
		s.held = s.registered;
		s.held_faces = s.faces;
		s.held_ranged = s.ranged_families;
		s.held_pos = 0;
		s.holding = true;
	}
	s.registered.clear();
	s.faces.clear();
	s.ranged_families.clear();
	if (p_release_twins) {
		s.stash.clear();
	}
	if (!keep_resolved) {
		s.cache.clear();
		s.drop_fast();
		s.resolved_for = 0;
		s.key_stale = true;
	}
	if (p_release_twins) {
		GlyphCache::release_all(); // (writes the glyphs the twins made that the cache files do not have yet, while they are alive)
		s.twins.clear();
	} else {
		// A twin owns the glyph pages (textures) that canvas items already drawn from it name by RID, and the views that drew them do not
		// redraw until something about their text changes. Every view that registers its @font-face rules clears the faces first, so
		// freeing the twins here would leave the title of the screen below pointing at freed textures (drawn as a solid block of the
		// text colour for the frames until it is painted again). A twin therefore lives as long as the face it copies; the face is kept
		// alive by the views that loaded it (HtmlFontDisplay::loaded), so a face nobody has any more takes its twin with it.
		LocalVector<uint64_t> gone;
		for (const KeyValue<uint64_t, Ref<Font>> &kv : s.twins) {
			if (!ObjectDB::get_instance(ObjectID(kv.key))) {
				gone.push_back(kv.key);
			}
		}
		for (const uint64_t &id : gone) {
			s.twins.erase(id);
		}
	}
	// The private copy of an engine font does not depend on any face the page loaded: it stays for the next view (making it again is
	// the single largest cost of a new view's first layout: the emoji font is opened and its tables decoded, about 25 ms). Only the
	// copies of fonts that no longer exist go, so the table does not grow.
	if (p_release_twins) {
		s.emoji_copies.clear();
	} else {
		LocalVector<uint64_t> gone;
		for (const KeyValue<uint64_t, Ref<Font>> &kv : s.emoji_copies) {
			if (!ObjectDB::get_instance(ObjectID(kv.key))) {
				gone.push_back(kv.key);
			}
		}
		for (const uint64_t &id : gone) {
			s.emoji_copies.erase(id);
		}
	}
	if (!keep_resolved) {
		s.twin_rids.clear();
		s.system_family_exists.clear();
		clear_font_metrics_cache();
	}
}

// A copy of a FontFile for html_ui's own use (the emoji-sized, MSDF and no-system-fallback twins). Resource::duplicate() reads every stored
// property, and the text server answers a font's name, style, weight and stretch only after opening a face of it, and sets them and the
// OpenType feature overrides the same way: on a font nothing has drawn with yet that is two face openings (one on the source, one on the
// copy) at an unused size, and the theme's default font is a WOFF2 that each opening decompresses again, some 30 ms of a page's first
// layout on the web (task 514). A font with no size cache has never had a face opened, so none of those was ever set on it, and the copy
// reads them from its own face just as the source would: they are left out. A font that has been drawn with copies as before.
static Ref<FontFile> duplicate_font_file(const Ref<FontFile> &p_font) {
	for (int i = 0; i < p_font->get_cache_count(); i++) {
		if (!p_font->get_size_cache_list(i).is_empty()) {
			return p_font->duplicate();
		}
	}
	static const char *const face_properties[] = { "font_name", "style_name", "font_style", "font_weight", "font_stretch", "opentype_feature_overrides" };
	Ref<FontFile> copy;
	copy.instantiate();
	List<PropertyInfo> properties;
	p_font->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (!(property.usage & PROPERTY_USAGE_STORAGE) || property.name == "script") {
			continue;
		}
		bool is_face_property = false;
		for (const char *name : face_properties) {
			is_face_property = is_face_property || property.name == name;
		}
		if (!is_face_property) {
			copy->set(property.name, p_font->get(property.name));
		}
	}
	return copy;
}

// Colour bitmap emoji (CBDT, sbix) at Chrome's size. Godot scales a strike by its bitmap's width (136 px for Noto Color Emoji, so the
// emoji is 1 em wide and about 0.79 of Chrome's height) where Chrome scales it by the strike's ppem (109: 1.25 em wide). The text
// server's per-font `bitmap_scale_by_ppem` does the latter, and its system fallback font takes the setting of the font it falls back
// from. A font the engine shares with Controls must not change for them, so it is flagged as a private copy (made once, and the
// copy is the font HtmlView lays out and paints with); fonts html_ui makes or is given as a page's own (make_system_font(),
// register_font_face()) are flagged in place. Fonts that are neither a FontFile nor a SystemFont come back as they are.
static Ref<Font> emoji_sized(const Ref<Font> &p_font) {
	State &s = state();
	if (p_font.is_null()) {
		return p_font;
	}
	if (const Ref<Font> *known = s.emoji_copies.getptr(p_font->get_instance_id())) {
		return *known;
	}
	Ref<Font> copy;
	if (Ref<FontFile> ff = p_font; ff.is_valid()) {
		if (ff->get_bitmap_scale_by_ppem()) {
			return p_font;
		}
		Ref<FontFile> c = duplicate_font_file(ff);
		if (c.is_valid()) {
			c->set_bitmap_scale_by_ppem(true);
			copy = c;
		}
	} else if (Ref<SystemFont> sf = p_font; sf.is_valid()) {
		if (sf->get_bitmap_scale_by_ppem()) {
			return p_font;
		}
		Ref<SystemFont> c = sf->duplicate();
		if (c.is_valid()) {
			c->set_bitmap_scale_by_ppem(true);
			copy = c;
		}
	}
	if (copy.is_null()) {
		copy = p_font;
	}
	s.emoji_copies[p_font->get_instance_id()] = copy;
	return copy;
}

// The same face with MSDF glyphs: a copy of the FontFile (or SystemFont) with the multichannel signed distance field on, made
// once per face. The copy shares the font data (a PackedByteArray is copy-on-write) but is a font of its own to the text
// server, so the bitmap font that layout measures with is left alone. Other kinds of font have no twin and come back as they are.
static Ref<Font> msdf_twin(const Ref<Font> &p_font) {
	State &s = state();
	if (p_font.is_null()) {
		return p_font;
	}
	if (const Ref<Font> *known = s.twins.getptr(p_font->get_instance_id())) {
		return *known;
	}
	Ref<Font> twin;
	if (Ref<FontFile> ff = p_font; ff.is_valid()) {
		Ref<FontFile> copy = duplicate_font_file(ff);
		if (copy.is_valid()) {
			copy->set_multichannel_signed_distance_field(true);
			copy->set_msdf_pixel_range(FontResolver::MSDF_PIXEL_RANGE);
			copy->set_msdf_size(FontResolver::MSDF_SOURCE_SIZE);
			twin = copy;
		}
	} else if (Ref<SystemFont> sf = p_font; sf.is_valid()) {
		Ref<SystemFont> copy = sf->duplicate();
		if (copy.is_valid()) {
			copy->set_multichannel_signed_distance_field(true);
			copy->set_msdf_pixel_range(FontResolver::MSDF_PIXEL_RANGE);
			copy->set_msdf_size(FontResolver::MSDF_SOURCE_SIZE);
			twin = copy;
		}
	}
	if (twin.is_null()) {
		return p_font; // No twin: not stored, or the map would keep the face alive for ever.
	}
	s.twins[p_font->get_instance_id()] = twin;
	return twin;
}

// ---- Fallback fonts by script and language (localisation) ----
//
// After the page's own families and the theme's default font, a glyph the chain lacks is looked for in the fallback fonts: the
// ones for the text's language first (lang="ja" puts the Japanese face before the Chinese one, so Han characters take the
// Japanese forms), then the project's general list. Both come from the project settings `html_ui/text/fallback_fonts` (an
// array of font paths) and `html_ui/text/fallback_fonts_by_language` (language -> array of font paths), or from
// FontResolver::set_fallback_fonts(). In an editor build the engine's own Noto faces for Arabic, Hebrew, Thai, the Indic
// scripts and the CJK faces come last, so a page previews in every script; an export has only what the project lists (the
// platform's fonts as well, where it has any: a SystemFont falls back to the system's, which a web export has none of).
namespace {

struct FallbackFonts {
	Vector<Ref<Font>> general;
	Ref<Font> builtin_emoji; // the face built in with html_ui_emoji_font (made once, on first use)
	Ref<Font> emoji; // html_ui/text/emoji_font or set_emoji_font(): the colour emoji face, tried after every other fallback
	HashMap<String, Vector<Ref<Font>>> by_language; // lower-case language tag, `-` separated, as `ja` or `zh-hans`
	bool settings_read = false;
	bool builtin_made = false;
	Vector<Ref<Font>> builtin_general;
	Vector<Ref<Font>> builtin_ja;
};

FallbackFonts &fallback_state() {
	static FallbackFonts *f = memnew(FallbackFonts);
	return *f;
}

String normalise_language(const String &p_lang) {
	return p_lang.strip_edges().to_lower().replace("_", "-");
}

#if defined(TOOLS_ENABLED) || defined(HTML_UI_EMOJI_FONT_ENABLED)
Ref<Font> builtin_face(const uint8_t *p_data, int p_size);
#endif

// The emoji face the html_ui_emoji_font build option carries: null in a build without it.
Ref<Font> builtin_emoji_face(FallbackFonts &p_f) {
#ifdef HTML_UI_EMOJI_FONT_ENABLED
	if (p_f.builtin_emoji.is_null()) {
		p_f.builtin_emoji = builtin_face(_html_ui_emoji_font, _html_ui_emoji_font_size);
	}
#endif
	return p_f.builtin_emoji;
}

void read_fallback_settings(FallbackFonts &p_f) {
	if (p_f.settings_read) {
		return;
	}
	p_f.settings_read = true;
	if (!ProjectSettings::get_singleton()) {
		return;
	}
	auto load_list = [](const Variant &p_paths, Vector<Ref<Font>> &r_out) {
		const PackedStringArray paths = p_paths;
		for (const String &path : paths) {
			Ref<Font> f = ResourceLoader::load(path);
			if (f.is_valid()) {
				r_out.push_back(f);
			} else {
				WARN_PRINT(vformat("HtmlView: the fallback font \"%s\" could not be loaded.", path));
			}
		}
	};
	if (ProjectSettings::get_singleton()->has_setting("html_ui/text/fallback_fonts")) {
		load_list(GLOBAL_GET("html_ui/text/fallback_fonts"), p_f.general);
	}
	if (ProjectSettings::get_singleton()->has_setting("html_ui/text/emoji_font")) {
		const String path = GLOBAL_GET("html_ui/text/emoji_font");
		if (!path.is_empty()) {
			Ref<Font> f = ResourceLoader::load(path);
			if (f.is_valid()) {
				p_f.emoji = f;
			} else {
				WARN_PRINT(vformat("HtmlView: the emoji font \"%s\" could not be loaded.", path));
			}
		}
	}
	if (p_f.emoji.is_null()) {
		p_f.emoji = builtin_emoji_face(p_f); // the face built in with html_ui_emoji_font, when the project names none
	}
	if (ProjectSettings::get_singleton()->has_setting("html_ui/text/fallback_fonts_by_language")) {
		const Dictionary d = GLOBAL_GET("html_ui/text/fallback_fonts_by_language");
		for (const Variant &k : d.get_key_list()) {
			load_list(d[k], p_f.by_language[normalise_language(k)]);
		}
	}
}

#if defined(TOOLS_ENABLED) || defined(HTML_UI_EMOJI_FONT_ENABLED)
Ref<Font> builtin_face(const uint8_t *p_data, int p_size) {
	Ref<FontFile> f;
	f.instantiate();
	f->set_data_ptr(p_data, p_size);
	f->set_hinting(TextServer::HINTING_NONE);
	f->set_subpixel_positioning(TextServer::SUBPIXEL_POSITIONING_ONE_QUARTER);
	f->set_allow_system_fallback(false);
	f->set_bitmap_scale_by_ppem(true); // html_ui's own face, so it is flagged in place and emoji_sized() makes no second copy of it (task 708, TXT-17)
	return f;
}
#endif

void make_builtin_fallbacks(FallbackFonts &p_f) {
	if (p_f.builtin_made) {
		return;
	}
	p_f.builtin_made = true;
#ifdef TOOLS_ENABLED
	Ref<Font> cjk = builtin_face(_font_DroidSansFallback, _font_DroidSansFallback_size);
	Ref<Font> ja = builtin_face(_font_DroidSansJapanese, _font_DroidSansJapanese_size);
	p_f.builtin_general.push_back(builtin_face(_font_Vazirmatn_Regular, _font_Vazirmatn_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansHebrew_Regular, _font_NotoSansHebrew_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansThai_Regular, _font_NotoSansThai_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansDevanagari_Regular, _font_NotoSansDevanagari_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansBengali_Regular, _font_NotoSansBengali_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansGeorgian_Regular, _font_NotoSansGeorgian_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansMalayalamUI_Regular, _font_NotoSansMalayalamUI_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansOriya_Regular, _font_NotoSansOriya_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansSinhala_Regular, _font_NotoSansSinhala_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansTamilUI_Regular, _font_NotoSansTamilUI_Regular_size));
	p_f.builtin_general.push_back(builtin_face(_font_NotoSansTeluguUI_Regular, _font_NotoSansTeluguUI_Regular_size));
	p_f.builtin_general.push_back(cjk);
	p_f.builtin_ja.push_back(ja);
	p_f.builtin_ja.push_back(cjk);
#endif
}

// The tags to look a language up under, most specific first: `zh-TW` is `zh-tw`, `zh-hant`, `zh`.
void language_candidates(const String &p_lang, Vector<String> &r_out) {
	const String l = normalise_language(p_lang);
	if (l.is_empty()) {
		return;
	}
	r_out.push_back(l);
	const Vector<String> parts = l.split("-");
	if (parts[0] == "zh") {
		static const char *traditional[] = { "hant", "tw", "hk", "mo" };
		static const char *simplified[] = { "hans", "cn", "sg" };
		for (int i = 1; i < parts.size(); i++) {
			for (const char *t : traditional) {
				if (parts[i] == t) {
					r_out.push_back("zh-hant");
				}
			}
			for (const char *t : simplified) {
				if (parts[i] == t) {
					r_out.push_back("zh-hans");
				}
			}
		}
	}
	if (parts.size() > 1) {
		r_out.push_back(parts[0]);
	}
}

// The fallback faces for text in p_lang, in order, without repeats.
void collect_fallbacks(const StringName &p_lang, LocalVector<Ref<Font>> &r_out) {
	FallbackFonts &f = fallback_state();
	read_fallback_settings(f);
	make_builtin_fallbacks(f);
	auto add = [&](const Vector<Ref<Font>> &p_list) {
		for (const Ref<Font> &font : p_list) {
			bool have = false;
			for (const Ref<Font> &x : r_out) {
				have = have || x == font;
			}
			if (!have) {
				r_out.push_back(font);
			}
		}
	};
	Vector<String> candidates;
	language_candidates(String(p_lang), candidates);
	for (const String &c : candidates) {
		if (const Vector<Ref<Font>> *list = f.by_language.getptr(c)) {
			add(*list);
		}
	}
	add(f.general);
	if (!candidates.is_empty() && candidates[candidates.size() - 1] == "ja") {
		add(f.builtin_ja);
	}
	add(f.builtin_general);
	if (f.emoji.is_valid()) {
		Vector<Ref<Font>> one;
		one.push_back(f.emoji);
		add(one);
	}
}

} // namespace

void FontResolver::set_fallback_fonts(const Vector<Ref<Font>> &p_fonts, const String &p_language) {
	FallbackFonts &f = fallback_state();
	read_fallback_settings(f);
	Vector<Ref<Font>> list;
	for (const Ref<Font> &font : p_fonts) {
		if (font.is_valid()) {
			list.push_back(font);
		}
	}
	if (normalise_language(p_language).is_empty()) {
		f.general = list;
	} else {
		f.by_language[normalise_language(p_language)] = list;
	}
	State &s = state();
	drop_all_resolved(s);
}

void FontResolver::clear_fallback_fonts() {
	FallbackFonts &f = fallback_state();
	f.settings_read = true;
	f.general.clear();
	f.by_language.clear();
	f.emoji = builtin_emoji_face(f); // (nothing in a build without html_ui_emoji_font)
	State &s = state();
	drop_all_resolved(s);
}

void FontResolver::release_all() {
	clear_font_faces(true);
	State &s = state();
	s.private_copies.clear();
	s.blocked_families.clear();
	s.released_families.clear();
	FallbackFonts &f = fallback_state();
	f.general.clear();
	f.by_language.clear();
	f.emoji = Ref<Font>();
	f.builtin_emoji = Ref<Font>();
	f.builtin_general.clear();
	f.builtin_ja.clear();
	// Read again (and the built-in faces made again) if the module is initialised again in this process.
	f.settings_read = false;
	f.builtin_made = false;
}

bool FontResolver::has_builtin_emoji_font() {
#ifdef HTML_UI_EMOJI_FONT_ENABLED
	return true;
#else
	return false;
#endif
}

void FontResolver::set_emoji_font(const Ref<Font> &p_font) {
	FallbackFonts &f = fallback_state();
	read_fallback_settings(f);
	f.emoji = p_font;
	State &s = state();
	drop_all_resolved(s);
}

void FontResolver::set_system_fonts_enabled(bool p_enabled) {
	State &s = state();
	s.system_fonts_serial++;
	s.system_fonts_mode = p_enabled ? 1 : 0;
	drop_all_resolved(s);
}

bool FontResolver::is_system_fonts_enabled() {
	State &s = state();
	if (s.system_fonts_mode < 0) {
		s.system_fonts_mode = 1;
		if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/text/system_fonts")) {
			s.system_fonts_mode = GLOBAL_GET("html_ui/text/system_fonts") ? 1 : 0;
		}
	}
	return s.system_fonts_mode == 1 && OS::get_singleton() && OS::get_singleton()->has_feature("system_fonts");
}

namespace {

// The font with the TextServer's system fallback off: with the platform's fonts not in use, no glyph may come from them,
// so a page looks the same on every platform and in a web export. A FontFile the page or the project gave (an @font-face
// face, a fallback font) is switched off itself; p_copy is for one the engine shares with Controls (the theme's default),
// which gets a private copy instead.
Ref<Font> without_system_fallback(const Ref<Font> &p_font, bool p_copy) {
	if (p_font.is_null()) {
		return p_font;
	}
	if (Ref<FontFile> ff = p_font; ff.is_valid()) {
		if (!ff->is_allow_system_fallback()) {
			return p_font;
		}
		if (!p_copy) {
			ff->set_allow_system_fallback(false);
			return p_font;
		}
		State &s = state();
		if (const Ref<Font> *known = s.private_copies.getptr(ff->get_instance_id())) {
			return *known;
		}
		Ref<FontFile> copy = duplicate_font_file(ff);
		copy->set_allow_system_fallback(false);
		s.private_copies[ff->get_instance_id()] = copy;
		return copy;
	}
	if (Ref<FontVariation> fv = p_font; fv.is_valid()) {
		without_system_fallback(fv->get_base_font(), p_copy);
	}
	return p_font;
}

} // namespace

// A system font with the variation settings the CSS asks for (a SystemFont has no axes of its own to set).
static Ref<Font> vary_system_font(const Ref<Font> &p_font, const Dictionary &p_variation) {
	if (p_variation.is_empty()) {
		return p_font;
	}
	Ref<FontVariation> fv;
	fv.instantiate();
	fv->set_base_font(p_font);
	fv->set_variation_opentype(p_variation);
	return fv;
}

// p_probe: -1 for the chain every face of a composite face is in; a code point for the chain that draws it (faces whose
// unicode-range lacks it are left out).
namespace {
void note_font_chain(const Ref<Font> &p_font); // remembers the face behind each of its RIDs (font_em_split())
}

static Ref<Font> resolve_chain(const ComputedStyle &p_style, bool p_msdf, int64_t p_probe = -1) {
	State &s = state();
	font_work_counters().chain_lookups.increment();
	uint64_t fast_key = ((uint64_t)(uint32_t)p_style.font_weight << 8 | (uint64_t)p_style.font_style) * 0x9E3779B97F4A7C15ull;
	if (p_style.font_stretch != 100.0f) {
		fast_key = (fast_key ^ (uint64_t)(uint32_t)(p_style.font_stretch * 16.0f)) * 0x9E3779B97F4A7C15ull;
	}
	if (!p_style.inherited_text().font_variation_settings.is_empty()) {
		fast_key = (fast_key ^ (uint64_t)p_style.inherited_text().font_variation_settings.hash()) * 0x9E3779B97F4A7C15ull;
	}
	if (p_msdf) {
		fast_key ^= 0x6D5DF00DCAFEBABEull;
	}
	// A probe only matters to the faces with a unicode-range; its cover mask (below) stands in for the code point.
	String probe_sig;
	if (p_probe >= 0 && !s.ranged_families.is_empty()) {
		for (int i = 0; i < p_style.font_family.size(); i++) {
			const String lower = p_style.font_family[i].strip_edges().to_lower();
			const Vector<FaceEntry> *faces = s.ranged_families.has(lower) ? s.faces.getptr(lower) : nullptr;
			if (!faces) {
				continue;
			}
			probe_sig += ":";
			for (int f = 0; f < faces->size(); f++) {
				probe_sig += (*faces)[f].covers((char32_t)p_probe) ? "1" : "0";
			}
		}
		if (!probe_sig.is_empty()) {
			fast_key = (fast_key ^ (uint64_t)probe_sig.hash()) * 0x9E3779B97F4A7C15ull;
		}
	} else {
		p_probe = -1;
	}
	font_work_counters().family_name_hashes.add(p_style.font_family.size());
	for (int i = 0; i < p_style.font_family.size(); i++) {
		fast_key = ((fast_key ^ (uint64_t)p_style.font_family[i].hash()) * 0x9E3779B97F4A7C15ull) ^ (fast_key >> 29);
	}
	if (p_style.lang != StringName()) {
		fast_key = ((fast_key ^ (uint64_t)p_style.lang.hash()) * 0x9E3779B97F4A7C15ull) ^ (fast_key >> 31); // the language picks the fallback faces (another spelling of it finds the same font below)
	}
	if (const Ref<Font> *fast = s.fast_cache.getptr(fast_key)) {
		return *fast;
	}
	String key;
	for (int i = 0; i < p_style.font_family.size(); i++) {
		key += p_style.font_family[i].to_lower() + ",";
	}
	key += "|" + itos(p_style.font_weight) + "|" + itos(p_style.font_style) + "|" + rtos(p_style.font_stretch) + "|" + p_style.inherited_text().font_variation_settings + "|" + normalise_language(p_style.lang);
	if (p_msdf) {
		key += "|msdf";
	}
	key += "|" + probe_sig;
	const Ref<Font> *cached = s.cache.getptr(key);
	if (cached) {
		s.fast_cache[fast_key] = *cached;
		return *cached;
	}

	font_work_counters().chains_built.increment();
	bool italic = p_style.font_style != FONT_STYLE_NORMAL;
	const Dictionary variation = parse_variation_settings(p_style.inherited_text().font_variation_settings);
	LocalVector<Ref<Font>> chain;
	const bool platform_fonts = OS::get_singleton() && OS::get_singleton()->has_feature("system_fonts");
	const bool system_fonts = FontResolver::is_system_fonts_enabled();
	for (int i = 0; i < p_style.font_family.size(); i++) {
		String fam = p_style.font_family[i].strip_edges();
		String lower = fam.to_lower();
		if (lower.is_empty()) {
			continue;
		}
		const Vector<FaceEntry> *faces = s.faces.getptr(lower);
		if (faces) {
			int idx = match_face(*faces, p_style.font_weight, p_style.font_style);
			if (idx >= 0) {
				// The faces that share this one's weight and style are its unicode-range subsets: the last declared first.
				LocalVector<int> members;
				if (s.ranged_families.has(lower)) {
					for (int f = faces->size() - 1; f >= 0; f--) {
						if ((*faces)[f].weight == (*faces)[idx].weight && (*faces)[f].style == (*faces)[idx].style && (p_probe < 0 || (*faces)[f].covers((char32_t)p_probe))) {
							members.push_back(f);
						}
					}
				} else {
					members.push_back(idx);
				}
				for (int m : members) {
					FaceEntry face = (*faces)[m];
					if (p_msdf) {
						face.font = msdf_twin(face.font);
					}
					chain.push_back(adapt_face(face, p_style.font_weight, p_style.font_style, p_style.font_stretch, variation));
				}
				continue;
			}
		}
		if (!system_fonts) {
			continue;
		}
		if (is_generic_family(lower)) {
			Ref<Font> sys = make_system_font(generic_to_system_name(lower), p_style.font_weight, italic, p_style.font_stretch);
			chain.push_back(vary_system_font(p_msdf ? msdf_twin(sys) : sys, variation));
			continue;
		}
		const bool *exists = s.system_family_exists.getptr(lower);
		bool found = false;
		if (exists) {
			found = *exists;
		} else {
			found = !OS::get_singleton()->get_system_font_path(fam, 400, 100, false).is_empty();
			s.system_family_exists[lower] = found;
		}
		if (found) {
			Ref<Font> sys = make_system_font(fam, p_style.font_weight, italic, p_style.font_stretch);
			chain.push_back(vary_system_font(p_msdf ? msdf_twin(sys) : sys, variation));
		}
	}

	Ref<Font> theme_default = ThemeDB::get_singleton() ? ThemeDB::get_singleton()->get_fallback_font() : Ref<Font>();
	if (platform_fonts && !system_fonts) {
		theme_default = without_system_fallback(theme_default, true);
	}
	theme_default = emoji_sized(theme_default);
	if (p_msdf) {
		theme_default = msdf_twin(theme_default);
	}
	Ref<Font> result;
	if (platform_fonts && !system_fonts) {
		for (uint32_t i = 0; i < chain.size(); i++) {
			chain[i] = without_system_fallback(chain[i], false);
		}
	}
	if (chain.is_empty()) {
		if (system_fonts) {
			Ref<Font> sys = make_system_font("sans-serif", p_style.font_weight, italic, p_style.font_stretch);
			chain.push_back(vary_system_font(p_msdf ? msdf_twin(sys) : sys, variation));
		} else if (theme_default.is_valid()) {
			chain.push_back(theme_default);
		}
	}
	if (chain.is_empty()) {
		return Ref<Font>();
	}
	Ref<FontVariation> wrapper;
	wrapper.instantiate();
	wrapper->set_base_font(chain[0]);
	// The glyphs are asked for with the outermost variation's values: a FontVariation passes them straight to the font file, past what the face
	// inside was given (synthetic bold and oblique, a variable font's axes, the face of a collection). So the wrapper has them too.
	if (const Ref<FontVariation> face = chain[0]; face.is_valid()) {
		wrapper->set_variation_opentype(face->get_variation_opentype());
		wrapper->set_variation_face_index(face->get_variation_face_index());
		wrapper->set_variation_embolden(face->get_variation_embolden());
		wrapper->set_variation_transform(face->get_variation_transform());
	}
	TypedArray<Font> fallbacks;
	for (uint32_t i = 1; i < chain.size(); i++) {
		fallbacks.push_back(chain[i]);
	}
	if (theme_default.is_valid()) {
		fallbacks.push_back(theme_default);
	}
	{
		LocalVector<Ref<Font>> script_fonts;
		collect_fallbacks(p_style.lang, script_fonts);
		for (const Ref<Font> &sf : script_fonts) {
			if (platform_fonts && !system_fonts) {
				without_system_fallback(sf, false);
			}
			// A colour face has no MSDF twin: its bitmaps are what is drawn, in either mode.
			const Ref<Font> sized = emoji_sized(sf);
			fallbacks.push_back(p_msdf && sf != fallback_state().emoji ? msdf_twin(sized) : sized);
		}
	}
	wrapper->set_fallbacks(fallbacks);
	result = wrapper;
	s.cache[key] = result;
	note_font_chain(result);
	s.fast_cache[fast_key] = result;
	return result;
}

Ref<Font> FontResolver::resolve(const ComputedStyle &p_style) {
	State &s = state(); // (settles the faces first: a put-off clear that turns out to matter empties the memo)
	State::StyleMemo &memo = s.style_memo[(((uintptr_t)&p_style) >> 4) & (State::STYLE_MEMO_SIZE - 1)];
	if (memo.style == &p_style && memo.font.is_valid() && memo.weight == p_style.font_weight && memo.font_style == p_style.font_style && memo.stretch == p_style.font_stretch && memo.family.size() == p_style.font_family.size() && memo.family.ptr() == p_style.font_family.ptr() && memo.lang == p_style.lang && memo.variation == p_style.inherited_text().font_variation_settings) {
		font_work_counters().chain_lookups.increment();
		return memo.font;
	}
	Ref<Font> font = resolve_chain(p_style, false);
	memo.style = &p_style;
	memo.family = p_style.font_family;
	memo.variation = p_style.inherited_text().font_variation_settings;
	memo.lang = p_style.lang;
	memo.weight = p_style.font_weight;
	memo.font_style = p_style.font_style;
	memo.stretch = p_style.font_stretch;
	memo.font = font;
	return font;
}

// Pairs the RIDs of a bitmap chain with those of its MSDF chain. Both are built the same way, so their RID lists line up;
// registered each time, a cheap lookup, because the same bitmap chain can be rebuilt (a cache clear) under the same style.
static void pair_twin_rids(const Ref<Font> &p_bitmap, const Ref<Font> &p_msdf) {
	State &s = state();
	TypedArray<RID> a = p_bitmap->get_rids();
	TypedArray<RID> b = p_msdf->get_rids();
	// The MSDF glyphs an earlier run made are put back before the chain draws (task 799); a count compare when nothing is new.
	if (GlyphCache::is_enabled()) {
		for (const KeyValue<uint64_t, Ref<Font>> &kv : s.twins) {
			if (Ref<FontFile> ff = kv.value; ff.is_valid()) {
				GlyphCache::attach(ff);
			}
		}
	}
	if (a.size() != b.size()) {
		return;
	}
	for (int i = 0; i < a.size(); i++) {
		const RID from = a[i];
		const RID to = b[i];
		if (from == to) {
			continue;
		}
		State::TwinRid *known = s.twin_rids.getptr(from.get_id());
		if (!known || known->rid != to) {
			State::TwinRid t;
			t.rid = to;
			t.owner = p_msdf;
			s.twin_rids[from.get_id()] = t;
		}
	}
}

Ref<Font> FontResolver::resolve_msdf(const ComputedStyle &p_style) {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (!ts || !ts->has_feature(TextServer::FEATURE_FONT_MSDF)) {
		return Ref<Font>();
	}
	Ref<Font> bitmap = resolve_chain(p_style, false);
	Ref<Font> msdf = resolve_chain(p_style, true);
	if (bitmap.is_null() || msdf.is_null()) {
		return Ref<Font>();
	}
	pair_twin_rids(bitmap, msdf);
	return msdf;
}

Ref<Font> FontResolver::resolve_for_char(const ComputedStyle &p_style, char32_t p_char) {
	Ref<Font> bitmap = resolve_chain(p_style, false, (int64_t)p_char);
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (bitmap.is_valid() && ts && ts->has_feature(TextServer::FEATURE_FONT_MSDF)) {
		// Painting looks the twin of whatever chain shaped a glyph up: make this chain's now.
		Ref<Font> msdf = resolve_chain(p_style, true, (int64_t)p_char);
		if (msdf.is_valid()) {
			pair_twin_rids(bitmap, msdf);
		}
	}
	return bitmap;
}

bool FontResolver::is_face_font(RID p_font_rid) {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (!ts || !p_font_rid.is_valid()) {
		return false;
	}
	const String name = ts->font_get_name(p_font_rid);
	const String style_name = ts->font_get_style_name(p_font_rid);
	for (const KeyValue<String, Vector<FaceEntry>> &kv : state().faces) {
		for (const FaceEntry &f : kv.value) {
			if (f.font.is_null()) {
				continue;
			}
			const TypedArray<RID> rids = f.font->get_rids();
			for (int i = 0; i < rids.size(); i++) {
				const RID rid = rids[i];
				if (rid == p_font_rid || (ts->font_get_name(rid) == name && ts->font_get_style_name(rid) == style_name)) {
					return true;
				}
			}
		}
	}
	return false;
}

uint64_t FontResolver::unicode_range_key(const ComputedStyle &p_style) {
	State &s = state();
	if (s.ranged_families.is_empty()) {
		return 0;
	}
	uint64_t key = 0;
	for (int i = 0; i < p_style.font_family.size(); i++) {
		const String lower = p_style.font_family[i].strip_edges().to_lower();
		if (!s.ranged_families.has(lower)) {
			continue;
		}
		key = mix64(key, lower.hash64());
		if (const Vector<FaceEntry> *faces = s.faces.getptr(lower)) {
			for (const FaceEntry &f : *faces) {
				key = mix64(key, (uint64_t)f.weight | ((uint64_t)f.style << 16));
				key = mix64(key, paragraph_font_key(f.font));
				for (const Vector2i &r : f.ranges) {
					key = mix64(key, ((uint64_t)(uint32_t)r.x << 32) | (uint32_t)r.y);
				}
			}
		}
	}
	return key;
}

bool FontResolver::split_by_unicode_range(const ComputedStyle &p_style, const String &p_text, Vector<UnicodeRun> &r_runs) {
	State &s = state();
	if (s.ranged_families.is_empty()) {
		return false;
	}
	bool any = false;
	for (int i = 0; i < p_style.font_family.size() && !any; i++) {
		any = s.ranged_families.has(p_style.font_family[i].strip_edges().to_lower());
	}
	if (!any) {
		return false;
	}
	// The cover mask of a character over every ranged family of the style: equal masks draw from the same chain.
	auto mask_of = [&](char32_t p_char) {
		uint64_t mask = 1469598103934665603ull;
		for (int i = 0; i < p_style.font_family.size(); i++) {
			const String lower = p_style.font_family[i].strip_edges().to_lower();
			if (!s.ranged_families.has(lower)) {
				continue;
			}
			if (const Vector<FaceEntry> *faces = s.faces.getptr(lower)) {
				for (int f = 0; f < faces->size(); f++) {
					mask = (mask ^ ((*faces)[f].covers(p_char) ? 1u : 2u)) * 1099511628211ull;
				}
			}
		}
		return mask;
	};
	int start = 0;
	uint64_t current = 0;
	for (int i = 0; i < p_text.length(); i++) {
		const uint64_t m = mask_of(p_text[i]);
		if (i == 0) {
			current = m;
		} else if (m != current) {
			UnicodeRun run;
			run.start = start;
			run.end = i;
			run.font = resolve_for_char(p_style, p_text[start]);
			r_runs.push_back(run);
			start = i;
			current = m;
		}
	}
	if (p_text.length() > start) {
		UnicodeRun run;
		run.start = start;
		run.end = p_text.length();
		run.font = resolve_for_char(p_style, p_text[start]);
		r_runs.push_back(run);
	}
	return true;
}

bool FontResolver::parse_unicode_range(const String &p_text, Vector<Vector2i> &r_ranges) {
	const Vector<String> parts = p_text.split(",", false);
	if (parts.is_empty()) {
		return false;
	}
	for (const String &raw : parts) {
		String t = raw.strip_edges().to_upper();
		if (!t.begins_with("U+")) {
			return false;
		}
		t = t.substr(2);
		if (t.is_empty() || t.length() > 13) {
			return false;
		}
		int64_t lo = 0, hi = 0;
		const int dash = t.find_char('-');
		auto hexval = [](const String &p_h, int64_t &r_v) {
			if (p_h.is_empty() || p_h.length() > 6) {
				return false;
			}
			r_v = 0;
			for (int i = 0; i < p_h.length(); i++) {
				const char32_t c = p_h[i];
				const int d = c >= '0' && c <= '9' ? c - '0' : (c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1);
				if (d < 0) {
					return false;
				}
				r_v = r_v * 16 + d;
			}
			return true;
		};
		if (dash >= 0) {
			if (!hexval(t.substr(0, dash), lo) || !hexval(t.substr(dash + 1), hi)) {
				return false;
			}
		} else if (t.contains_char('?')) {
			if (!hexval(t.replace("?", "0"), lo) || !hexval(t.replace("?", "F"), hi)) {
				return false;
			}
		} else {
			if (!hexval(t, lo)) {
				return false;
			}
			hi = lo;
		}
		if (lo > hi || hi > 0x10FFFF) {
			continue; // CSS: an invalid range is ignored, the rest of the list still counts
		}
		r_ranges.push_back(Vector2i((int)lo, (int)hi));
	}
	return !r_ranges.is_empty();
}

RID FontResolver::msdf_twin_rid(RID p_font_rid) {
	const State::TwinRid *t = state().twin_rids.getptr(p_font_rid.get_id());
	return t ? t->rid : RID();
}

Ref<Font> FontResolver::get_msdf_twin(const Ref<Font> &p_font) {
	return msdf_twin(p_font);
}

int FontResolver::get_msdf_twin_count() {
	return state().twins.size();
}

// ---------------------------------------------------------------------------------------------------------------------
// Font metrics: what Chrome (Skia on Linux) reads from a font. Ascent and descent come from hhea (or typo metrics with
// USE_TYPO_METRICS) at the fractional font size and are rounded to whole pixels; x-height, cap height and the advance of "0"
// stay fractional.

namespace {

HashMap<uint64_t, FontMetricsPx> &metrics_cache() {
	static HashMap<uint64_t, FontMetricsPx> *c = memnew((HashMap<uint64_t, FontMetricsPx>));
	return *c;
}

// The font file's hhea ascender, descender and line gap in em, cached per file: reading them means parsing the font's tables.
struct VerticalEm {
	bool valid = false;
	float ascent = 0.0f;
	float descent = 0.0f; // positive below the baseline
	float line_gap = 0.0f;
};

HashMap<ObjectID, VerticalEm> &line_gap_cache() {
	static HashMap<ObjectID, VerticalEm> *c = memnew((HashMap<ObjectID, VerticalEm>));
	return *c;
}

// What measure_font_metrics() reads from the text server at the measuring size, once per font: the same at every font size.
struct MeasuredAtS {
	Ref<Font> font; // (held: the cache key is its address)
	bool has_rids = false;
	double ts_ascent = 0.0, ts_descent = 0.0; // the primary face's, as the text server reports them (has_rids)
	float font_ascent = 0.0f, font_descent = 0.0f; // Font::get_ascent() and the rest of the height (no RID)
	VerticalEm vertical;
	// The glyph measurements load outlines or rasterise a glyph at the measuring size, which is most of a font's first measuring: they are
	// taken when a style asks (ex, cap, ch, vertical-align: middle), not with the first line of text.
	mutable bool have_x_top = false, have_cap_top = false, have_zero_width = false;
	mutable float x_top = 0.0f, cap_top = 0.0f, zero_width = 0.0f;
};

HashMap<uint64_t, MeasuredAtS> &measured_cache() {
	static HashMap<uint64_t, MeasuredAtS> *c = memnew((HashMap<uint64_t, MeasuredAtS>));
	return *c;
}

// The face a style's primary font draws from: through a FontVariation or a SystemFont to its FontFile.
Ref<FontFile> primary_font_file(const Ref<Font> &p_font) {
	Ref<Font> f = p_font;
	for (int depth = 0; depth < 8 && f.is_valid(); depth++) {
		if (Ref<FontFile> ff = f; ff.is_valid()) {
			return ff;
		}
		if (Ref<FontVariation> fv = f; fv.is_valid()) {
			f = fv->get_base_font();
		} else if (Ref<SystemFont> sf = f; sf.is_valid()) {
			f = sf->get_base_font();
		} else {
			break;
		}
	}
	return Ref<FontFile>();
}

VerticalEm font_vertical_em(const Ref<Font> &p_font, int p_face_index) {
	const Ref<FontFile> ff = primary_font_file(p_font);
	if (ff.is_null()) {
		return VerticalEm();
	}
	if (const VerticalEm *known = line_gap_cache().getptr(ff->get_instance_id())) {
		return *known;
	}
	VerticalEm out;
	FontVerticalMetrics vm;
	if (font_file_vertical_metrics(ff.ptr(), p_face_index, vm)) {
		out.valid = true;
		out.ascent = (float)vm.ascender / (float)vm.units_per_em;
		out.descent = (float)-vm.descender / (float)vm.units_per_em;
		out.line_gap = (float)vm.line_gap / (float)vm.units_per_em;
	}
	line_gap_cache()[ff->get_instance_id()] = out;
	return out;
}

// The face behind every text server font RID of a font chain, and the chains already read. A glyph run names the face it was shaped
// with, and the chain it came from may not be the one the style resolves to now (shaped text is shared between views), so the faces are
// remembered by RID as chains are seen. An id is validated against the object database when read: the text server hands a freed RID out again,
// and the chain that took it registers it anew.
HashMap<uint64_t, ObjectID> &rid_file_map() {
	static HashMap<uint64_t, ObjectID> *c = memnew((HashMap<uint64_t, ObjectID>));
	return *c;
}

HashSet<ObjectID> &seen_chains() {
	static HashSet<ObjectID> *c = memnew((HashSet<ObjectID>));
	return *c;
}

void register_font_chain(const Ref<Font> &p_font, int p_depth) {
	if (p_font.is_null() || p_depth > 8) {
		return;
	}
	const RID rid = p_font->_get_rid();
	const Ref<FontFile> ff = primary_font_file(p_font);
	if (rid.is_valid() && ff.is_valid()) {
		rid_file_map()[rid.get_id()] = ff->get_instance_id();
	}
	TypedArray<Font> fallbacks = p_font->get_fallbacks();
	for (int i = 0; i < fallbacks.size(); i++) {
		register_font_chain(fallbacks[i], p_depth + 1);
	}
	Ref<Font> base;
	if (Ref<FontVariation> fv = p_font; fv.is_valid()) {
		base = fv->get_base_font();
	} else if (Ref<SystemFont> sf = p_font; sf.is_valid()) {
		base = sf->get_base_font();
	}
	register_font_chain(base, p_depth + 1);
}

HashMap<ObjectID, float> &em_split_cache();

// Drops what belongs to freed fonts. Views come and go with their own font chains, so without this the three maps grow for as long as the
// process runs (a font's RIDs are freed with it, and the text server hands them out again to the chain that registers them next).
void prune_freed_font_ids() {
	LocalVector<uint64_t> dead_rids;
	for (const KeyValue<uint64_t, ObjectID> &kv : rid_file_map()) {
		if (!ObjectDB::get_instance(kv.value)) {
			dead_rids.push_back(kv.key);
		}
	}
	for (uint64_t rid : dead_rids) {
		rid_file_map().erase(rid);
	}
	LocalVector<ObjectID> dead;
	for (const KeyValue<ObjectID, VerticalEm> &kv : line_gap_cache()) {
		if (!ObjectDB::get_instance(kv.key)) {
			dead.push_back(kv.key);
		}
	}
	for (const ObjectID &id : dead) {
		line_gap_cache().erase(id);
	}
	dead.clear();
	for (const ObjectID &id : seen_chains()) {
		if (!ObjectDB::get_instance(id)) {
			dead.push_back(id);
		}
	}
	for (const ObjectID &id : dead) {
		seen_chains().erase(id);
	}
	dead.clear();
	for (const KeyValue<ObjectID, float> &kv : em_split_cache()) {
		if (!ObjectDB::get_instance(kv.key)) {
			dead.push_back(kv.key);
		}
	}
	for (const ObjectID &id : dead) {
		em_split_cache().erase(id);
	}
}

void note_font_chain(const Ref<Font> &p_font) {
	// Amortised: prune each time the chains seen have doubled since the last pruning.
	static uint32_t prune_at = 256;
	if (seen_chains().size() >= prune_at) {
		prune_freed_font_ids();
		prune_at = MAX(256u, seen_chains().size() * 2);
	}
	if (p_font.is_valid() && !seen_chains().has(p_font->get_instance_id())) {
		seen_chains().insert(p_font->get_instance_id());
		register_font_chain(p_font, 0);
	}
}

Ref<FontFile> font_file_for_rid(const Ref<Font> &p_font, RID p_rid) {
	note_font_chain(p_font);
	if (const ObjectID *id = rid_file_map().getptr(p_rid.get_id())) {
		return Ref<FontFile>(Object::cast_to<FontFile>(ObjectDB::get_instance(*id)));
	}
	return Ref<FontFile>();
}

HashMap<ObjectID, float> &em_split_cache() {
	static HashMap<ObjectID, float> *c = memnew((HashMap<ObjectID, float>));
	return *c;
}

// Highest y of a glyph's outline (px above the baseline at p_size), 0 when the font has no outline for it.
float glyph_top(const Ref<Font> &p_font, char32_t p_char, int p_size) {
	TypedArray<RID> rids = p_font->get_rids();
	if (rids.is_empty()) {
		return 0.0f;
	}
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	RID rid = rids[0];
	int64_t gi = ts->font_get_glyph_index(rid, p_size, p_char, 0);
	if (gi == 0) {
		return 0.0f;
	}
	Dictionary c = ts->font_get_glyph_contours(rid, p_size, gi);
	PackedVector3Array pts = c.has("points") ? PackedVector3Array(c["points"]) : PackedVector3Array();
	float top = 0.0f;
	for (int i = 0; i < pts.size(); i++) {
		top = MAX(top, -pts[i].y);
	}
	return top;
}

// Fills measured_cache() for a font.
const MeasuredAtS &measured_at_s(const Ref<Font> &p_font, int p_size) {
	const uint64_t key = (uint64_t)(uintptr_t)p_font.ptr();
	if (const MeasuredAtS *known = measured_cache().getptr(key)) {
		return *known;
	}
	MeasuredAtS at;
	at.font = p_font;
	TypedArray<RID> rids = p_font->get_rids();
	if (!rids.is_empty()) {
		at.has_rids = true;
		TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
		at.ts_ascent = ts->font_get_ascent(rids[0], p_size);
		at.ts_descent = ts->font_get_descent(rids[0], p_size);
		at.vertical = font_vertical_em(p_font, (int)ts->font_get_face_index(rids[0]));
	} else {
		at.font_ascent = p_font->get_ascent(p_size);
		at.font_descent = p_font->get_height(p_size) - p_font->get_ascent(p_size);
	}
	return measured_cache().insert(key, at)->value;
}

float measured_x_top(const MeasuredAtS &p_at, int p_size) {
	if (!p_at.have_x_top) {
		p_at.x_top = glyph_top(p_at.font, 'x', p_size);
		p_at.have_x_top = true;
	}
	return p_at.x_top;
}

float measured_cap_top(const MeasuredAtS &p_at, int p_size) {
	if (!p_at.have_cap_top) {
		p_at.cap_top = glyph_top(p_at.font, 'H', p_size);
		p_at.have_cap_top = true;
	}
	return p_at.cap_top;
}

// The advance of "0" at p_size. Asking the font for a glyph's advance (Font::get_char_size()) draws the glyph into a texture of the glyph
// atlas of that size first (shaping does too), which at the measuring size of 1000 px is 2 to 4 MiB of heap per font for one number.
// An unhinted face with sub-pixel positioning (the faces html_ui loads and makes itself) has an advance that is linear in the size, so it
// is read at a size that is the em of the font divided by a power of two (2048 units: 128 px), where it is a whole number of 26.6 units, so
// exact, and the glyph is a few KiB (task 708, TXT-10). Any other font, whose advances the text server rounds to whole pixels at some sizes,
// is read at p_size as it was.
static float zero_advance_of(const Ref<Font> &p_font, int p_size) {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	const TypedArray<RID> rids = p_font->get_rids();
	if (ts) {
		for (int i = 0; i < rids.size(); i++) {
			const RID rid = rids[i];
			if (!ts->font_has_char(rid, '0')) {
				continue;
			}
			if (ts->font_get_hinting(rid) == TextServer::HINTING_NONE && ts->font_get_subpixel_positioning(rid) != TextServer::SUBPIXEL_POSITIONING_DISABLED && ts->font_get_subpixel_positioning(rid) != TextServer::SUBPIXEL_POSITIONING_AUTO) {
				const Ref<FontFile> file = font_file_for_rid(p_font, rid);
				FontVerticalMetrics vm;
				if (file.is_valid() && font_file_vertical_metrics(file.ptr(), (int)ts->font_get_face_index(rid), vm) && vm.units_per_em >= 16) {
					int divisor = 1;
					for (int d : { 16, 8, 4, 2 }) {
						if (vm.units_per_em % d == 0) {
							divisor = d;
							break;
						}
					}
					const int size = vm.units_per_em / divisor;
					const int32_t glyph = ts->font_get_glyph_index(rid, size, '0', 0);
					return (float)((double)ts->font_get_glyph_advance(rid, size, glyph).x * (double)p_size / (double)size);
				}
			}
			break; // the face that draws the "0" is this one: Font::get_char_size() takes the same
		}
	}
	return p_font->get_char_size('0', p_size).x;
}

float measured_zero_width(const MeasuredAtS &p_at, int p_size) {
	if (!p_at.have_zero_width) {
		font_work_counters().zero_measures.increment();
		p_at.zero_width = zero_advance_of(p_at.font, p_size);
		p_at.have_zero_width = true;
	}
	return p_at.zero_width;
}

} // namespace

void clear_font_metrics_cache() {
	clear_font_control_metrics_cache();
	metrics_cache().clear();
	measured_cache().clear();
	// (the metrics read from a font file, line_gap_cache() and font_file_vertical_metrics(), stay: they are facts of the file's bytes, and
	// reading them again is a whole-file Brotli pass for a WOFF2 file; task 708, TXT-13 and 14)
	// The faces by RID stay for live fonts: shaped text kept across the clear still names them.
	prune_freed_font_ids();
}

bool font_em_split(const Ref<Font> &p_font, RID p_font_rid, float &r_ascent_fraction) {
	// (cached per font file, not per RID: the text server hands a freed RID out again)
	const Ref<FontFile> ff = font_file_for_rid(p_font, p_font_rid);
	if (ff.is_null()) {
		return false;
	}
	if (const float *known = em_split_cache().getptr(ff->get_instance_id())) {
		r_ascent_fraction = *known;
		return *known > 0.0f;
	}
	float fraction = 0.0f;
	FontVerticalMetrics vm;
	if (font_file_vertical_metrics(ff.ptr(), 0, vm)) {
		// Blink: the OS/2 typographic metrics when they hold an ascender, scaled so that they sum to the em; the hhea ones otherwise.
		int asc = vm.typo_ascender, desc = -vm.typo_descender;
		if (!(asc > 0 && desc >= 0)) {
			asc = vm.ascender;
			desc = -vm.descender;
		}
		if (asc >= 0 && asc + desc > 0) {
			fraction = (float)asc / (float)(asc + desc);
		}
	}
	em_split_cache()[ff->get_instance_id()] = fraction;
	r_ascent_fraction = fraction;
	return fraction > 0.0f;
}

FontMetricsPx measure_font_metrics(const ComputedStyle &p_style) {
	FontMetricsPx m;
	const float fs = p_style.font_size;
	m.size = MAX(1, (int)Math::round(fs));
	m.font = FontResolver::resolve(p_style);
	if (m.font.is_null()) {
		m.ascent = Math::round(fs * 0.9f);
		m.ascent_exact = fs * 0.9f;
		m.descent = Math::round(fs * 0.2f);
		return m;
	}
	uint64_t key = (uint64_t)(uintptr_t)m.font.ptr() * 1000003ull + (uint64_t)(int64_t)Math::round(fs * 64.0f);
	const FontMetricsPx *cached = metrics_cache().getptr(key);
	if (cached) {
		return *cached;
	}
	const int S = 1000; // Unhinted metrics are linear in the size: measure big, scale to the fractional size.
	const float k = fs / (float)S;
	// What the text server says at S is the same for every size of this font, and asking costs a glyph outline load per letter, so it
	// is asked once per font (task 514); only the scaling below depends on the size.
	const MeasuredAtS &at = measured_at_s(m.font, S);
	// The primary face only: Font::get_ascent() takes the maximum over the fallback faces too, which Chrome does not
	// (a fallback only lengthens a line when one of its glyphs is used).
	float a = 0.0f, d = 0.0f;
	if (at.has_rids) {
		a = at.ts_ascent * k;
		d = at.ts_descent * k;
	} else {
		a = at.font_ascent * k;
		d = at.font_descent * k;
	}
	// The text server's ascent and descent are whole units at the 1000 px measuring size, which puts a descent of 3.4976 px at 3.509 and
	// rounds it up (Inter at 14.5 px: Chrome's line is 17 px, not 18). The font's own hhea numbers give the exact values, as Skia reads
	// them, when they agree with the text server's to a unit (they do not for a font the server reads other numbers from). Not at font-size 0:
	// k is 0 there and a / k was a division by zero that UBSan reported (the test came out false for it anyway).
	const VerticalEm &vertical = at.vertical;
	if (vertical.valid && k > 0.0f && vertical.ascent + vertical.descent > 0.0f && Math::abs(vertical.ascent * S - a / k) < 1.0f && Math::abs(vertical.descent * S - d / k) < 1.0f) {
		a = vertical.ascent * fs;
		d = vertical.descent * fs;
	}
	float ra = Math::round(a);
	float rd = Math::round(d);
	// Chrome (Linux, headless) does not borrow a pixel from the ascent when the descent rounds down: that needs sub-pixel
	// text positioning in the font render style, which the parity references show it is not using.
	m.ascent = ra;
	m.ascent_exact = a;
	m.descent = rd;
	// Skia's leading is the font's line gap at this size; Blink rounds it too, and `line-height: normal` is the three rounded sums.
	m.line_gap = vertical.valid ? Math::round(vertical.line_gap * fs) : 0.0f;
	metrics_cache()[key] = m;
	return m;
}

// The measurements that need a glyph: of the font the style resolves to, scaled from the measuring size like the rest.
float measure_x_height(const ComputedStyle &p_style) {
	const float fs = p_style.font_size;
	const Ref<Font> font = FontResolver::resolve(p_style);
	if (font.is_null()) {
		return fs * 0.5f;
	}
	const int S = 1000;
	const float x_height = measured_x_top(measured_at_s(font, S), S) * (fs / (float)S);
	return x_height <= 0.0f ? fs * 0.5f : x_height;
}

float measure_cap_height(const ComputedStyle &p_style) {
	const float fs = p_style.font_size;
	const Ref<Font> font = FontResolver::resolve(p_style);
	if (font.is_null()) {
		return fs * 0.7f;
	}
	const int S = 1000;
	return measured_cap_top(measured_at_s(font, S), S) * (fs / (float)S);
}

float measure_zero_advance(const ComputedStyle &p_style) {
	const float fs = p_style.font_size;
	const Ref<Font> font = FontResolver::resolve(p_style);
	if (font.is_null()) {
		return fs * 0.5f;
	}
	const int S = 1000;
	const float k = fs / (float)S;
	return measured_zero_width(measured_at_s(font, S), S) * k * (fs > 0.0f ? Math::floor(fs * 64.0f) / 64.0f / fs : 1.0f); // Skia sizes in 26.6 fixed point: 13.333 px is 13.328 px, so `34ch` of a 0.6 em font is 271.9, not 272.04
}

namespace {

bool style_font_metrics_provider(const ComputedStyle &p_style, FontMetrics &r_metrics, uint32_t p_fields) {
	FontMetricsPx m = measure_font_metrics(p_style);
	if (m.font.is_null()) {
		return false;
	}
	r_metrics.ascent = m.ascent;
	r_metrics.descent = m.descent;
	r_metrics.line_gap = m.line_gap; // Chrome's normal line height is the rounded ascent + descent + lineGap.
	if (p_fields & FONT_METRIC_X_HEIGHT) {
		r_metrics.x_height = measure_x_height(p_style);
	}
	if (p_fields & FONT_METRIC_CAP_HEIGHT) {
		r_metrics.cap_height = measure_cap_height(p_style);
	}
	if (p_fields & FONT_METRIC_ZERO_ADVANCE) {
		r_metrics.zero_advance = measure_zero_advance(p_style);
	}
	r_metrics.ideograph_advance = p_style.font_size;
	return true;
}

// Registered when the module's layout code is loaded: the provider is a plain function pointer, so this needs no
// ordering with the style engine's statics.
struct ProviderInstaller {
	ProviderInstaller() { css_set_font_metrics_provider(style_font_metrics_provider); }
};
ProviderInstaller provider_installer;

} // namespace

} // namespace HtmlUI
