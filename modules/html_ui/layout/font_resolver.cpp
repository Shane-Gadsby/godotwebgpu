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

#include "layout_tree.h"

#include "core/os/os.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"
#include "servers/text/text_server.h"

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
};

struct State {
	HashMap<String, Vector<FaceEntry>> faces; // lower-case family -> faces
	HashMap<String, Ref<Font>> cache;
	HashMap<String, bool> system_family_exists;
};

// Never destroyed: Ref<Font> members must not be released after the engine's own teardown. clear_font_faces() empties it.
State &state() {
	static State *s = memnew(State);
	return *s;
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

Ref<Font> make_system_font(const String &p_name, int p_weight, bool p_italic) {
	Ref<SystemFont> sf;
	sf.instantiate();
	PackedStringArray names;
	names.push_back(p_name);
	sf->set_font_names(names);
	sf->set_font_weight(p_weight);
	sf->set_font_italic(p_italic);
	sf->set_hinting(TextServer::HINTING_NONE);
	sf->set_subpixel_positioning(TextServer::SUBPIXEL_POSITIONING_ONE_QUARTER);
	sf->set_antialiasing(TextServer::FONT_ANTIALIASING_GRAY);
	return sf;
}

// A face that is a registered font, adjusted to the wanted weight and style.
Ref<Font> adapt_face(const FaceEntry &p_face, int p_weight, FontStyle p_style) {
	Ref<FontVariation> fv;
	fv.instantiate();
	fv->set_base_font(p_face.font);
	Vector3 range;
	if (is_variable_with_weight(p_face.font, &range)) {
		Dictionary coords;
		coords["weight"] = CLAMP((float)p_weight, range.x, range.y);
		fv->set_variation_opentype(coords);
	} else if (p_weight >= 600 && p_face.weight < 600) {
		fv->set_variation_embolden(0.4f); // Synthetic bold.
	}
	if (p_style != FONT_STYLE_NORMAL && p_face.style == FONT_STYLE_NORMAL) {
		fv->set_variation_transform(Transform2D(1.0f, 0.0f, 0.2f, 1.0f, 0.0f, 0.0f)); // Synthetic oblique.
	}
	return fv;
}

} // namespace

void FontResolver::register_font_face(const String &p_family, int p_weight, FontStyle p_style, const Ref<Font> &p_font) {
	ERR_FAIL_COND(p_font.is_null());
	State &s = state();
	FaceEntry e;
	e.weight = p_weight;
	e.style = p_style;
	e.font = p_font;
	Ref<FontFile> ff = p_font;
	if (ff.is_valid()) {
		ff->set_hinting(TextServer::HINTING_NONE);
		ff->set_subpixel_positioning(TextServer::SUBPIXEL_POSITIONING_ONE_QUARTER);
	}
	s.faces[p_family.strip_edges().to_lower()].push_back(e);
	s.cache.clear();
}

void FontResolver::clear_font_faces() {
	State &s = state();
	s.faces.clear();
	s.cache.clear();
	s.system_family_exists.clear();
}

Ref<Font> FontResolver::resolve(const ComputedStyle &p_style) {
	State &s = state();
	String key;
	for (int i = 0; i < p_style.font_family.size(); i++) {
		key += p_style.font_family[i].to_lower() + ",";
	}
	key += "|" + itos(p_style.font_weight) + "|" + itos(p_style.font_style);
	const Ref<Font> *cached = s.cache.getptr(key);
	if (cached) {
		return *cached;
	}

	bool italic = p_style.font_style != FONT_STYLE_NORMAL;
	LocalVector<Ref<Font>> chain;
	bool system_fonts = OS::get_singleton() && OS::get_singleton()->has_feature("system_fonts");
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
				chain.push_back(adapt_face((*faces)[idx], p_style.font_weight, p_style.font_style));
				continue;
			}
		}
		if (!system_fonts) {
			continue;
		}
		if (is_generic_family(lower)) {
			chain.push_back(make_system_font(generic_to_system_name(lower), p_style.font_weight, italic));
			continue;
		}
		const bool *exists = s.system_family_exists.getptr(lower);
		bool found;
		if (exists) {
			found = *exists;
		} else {
			found = !OS::get_singleton()->get_system_font_path(fam, 400, 100, false).is_empty();
			s.system_family_exists[lower] = found;
		}
		if (found) {
			chain.push_back(make_system_font(fam, p_style.font_weight, italic));
		}
	}

	Ref<Font> theme_default = ThemeDB::get_singleton() ? ThemeDB::get_singleton()->get_fallback_font() : Ref<Font>();
	Ref<Font> result;
	if (chain.is_empty()) {
		if (system_fonts) {
			chain.push_back(make_system_font("sans-serif", p_style.font_weight, italic));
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
	TypedArray<Font> fallbacks;
	for (uint32_t i = 1; i < chain.size(); i++) {
		fallbacks.push_back(chain[i]);
	}
	if (theme_default.is_valid()) {
		fallbacks.push_back(theme_default);
	}
	wrapper->set_fallbacks(fallbacks);
	result = wrapper;
	s.cache[key] = result;
	return result;
}

} // namespace HtmlUI
