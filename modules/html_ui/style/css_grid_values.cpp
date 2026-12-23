/**************************************************************************/
/*  css_grid_values.cpp                                                   */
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

#include "css_values.h"

// Grid track lists, grid lines and box alignment values.

namespace HtmlUI {

static constexpr int MAX_GRID_TRACKS = 10000; // Tracks one grid-template-columns or -rows value keeps; the rest are left out.

// <track-breadth> without fr (for minmax()'s min and fit-content).
static bool _parse_breadth(TokenReader &r, const StyleContext &p_ctx, Length &r_out, bool p_allow_fr, float &r_fr, bool &r_is_fr) {
	r_is_fr = false;
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	if (p_allow_fr && k->type == CSS_TOKEN_DIMENSION && css_ascii_eq(k->value, "fr")) {
		if (k->number < 0) {
			return false;
		}
		r_fr = (float)k->number;
		r_is_fr = true;
		r.next();
		return true;
	}
	return css_parse_length_percentage(r, p_ctx, r_out, LP_AUTO | LP_CONTENT_KEYWORDS | LP_NON_NEGATIVE) && r_out.kind != Length::FIT_CONTENT;
}

static bool _parse_track_size(TokenReader &r, const StyleContext &p_ctx, GridTrackSize &r_out) {
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	r_out = GridTrackSize();
	if (k->type == CSS_TOKEN_FUNCTION) {
		String name = k->value.to_lower();
		if (name == "minmax") {
			TokenReader inner;
			r.enter_block(inner);
			TokenReader a, b;
			if (!inner.split_comma(a) || !inner.split_comma(b) || !inner.at_end()) {
				return false;
			}
			float fr = 0.0f;
			bool is_fr = false;
			Length min, max;
			if (!_parse_breadth(a, p_ctx, min, false, fr, is_fr) || !a.at_end()) {
				return false;
			}
			if (!_parse_breadth(b, p_ctx, max, true, fr, is_fr) || !b.at_end()) {
				return false;
			}
			r_out.kind = GridTrackSize::MINMAX;
			r_out.min = min;
			r_out.max = max;
			r_out.max_is_fr = is_fr;
			r_out.fr = is_fr ? fr : 0.0f;
			return true;
		}
		if (name == "fit-content") {
			TokenReader inner;
			r.enter_block(inner);
			Length l;
			if (!css_parse_length_percentage(inner, p_ctx, l, LP_NON_NEGATIVE) || !inner.at_end()) {
				return false;
			}
			r_out.kind = GridTrackSize::FIT_CONTENT;
			r_out.min = l;
			return true;
		}
	}
	float fr = 0.0f;
	bool is_fr = false;
	Length l;
	if (!_parse_breadth(r, p_ctx, l, true, fr, is_fr)) {
		return false;
	}
	if (is_fr) {
		r_out.kind = GridTrackSize::FLEX;
		r_out.fr = fr;
	} else {
		r_out.kind = GridTrackSize::LENGTH;
		r_out.min = l;
	}
	return true;
}

static bool _parse_line_names(TokenReader &r, Vector<StringName> &r_names) {
	if (!r.peek_type(CSS_TOKEN_OPEN_SQUARE)) {
		return false;
	}
	TokenReader inner;
	r.enter_block(inner);
	while (!inner.at_end()) {
		const CssToken *k = inner.next();
		if (k->type != CSS_TOKEN_IDENT) {
			return false;
		}
		r_names.push_back(StringName(k->value));
	}
	return true;
}

// A sequence of [names] and track sizes, no repeat() (the inside of repeat()).
static bool _parse_track_sequence(TokenReader &r, const StyleContext &p_ctx, Vector<GridTrackEntry> &r_tracks, Vector<StringName> &r_trailing) {
	Vector<StringName> pending;
	bool after_names = false;
	while (!r.at_end()) {
		if (r.peek_type(CSS_TOKEN_OPEN_SQUARE)) {
			// Two name lists with no track between them are one too many for Chrome (a subgrid's `<line-name-list>` takes them).
			if (after_names || !_parse_line_names(r, pending)) {
				return false;
			}
			after_names = true;
			continue;
		}
		after_names = false;
		GridTrackEntry e;
		if (!_parse_track_size(r, p_ctx, e.size)) {
			return false;
		}
		e.line_names_before = pending;
		pending.clear();
		r_tracks.push_back(e);
	}
	r_trailing = pending;
	return !r_tracks.is_empty();
}

bool css_parse_grid_track_list(TokenReader &r_reader, const StyleContext &p_ctx, GridTrackList &r_out, bool p_allow_line_names) {
	r_out = GridTrackList();
	if (r_reader.accept_ident("none")) {
		return true;
	}
	if (r_reader.accept_ident("masonry")) {
		r_out.none = false;
		r_out.masonry = true;
		return r_reader.at_end();
	}
	if (r_reader.accept_ident("subgrid")) {
		// <line-name-list>: [names] groups, and repeat(<integer> | auto-fill, [names]+). One entry per line, in order.
		r_out.none = false;
		r_out.subgrid = true;
		if (!p_allow_line_names) {
			return false;
		}
		while (!r_reader.at_end()) {
			const CssToken *k = r_reader.peek();
			if (k->type == CSS_TOKEN_OPEN_SQUARE) {
				GridTrackEntry entry;
				if (!_parse_line_names(r_reader, entry.line_names_before)) {
					return false;
				}
				r_out.tracks.push_back(entry);
				continue;
			}
			if (k->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k->value, "repeat")) {
				TokenReader inner;
				r_reader.enter_block(inner);
				TokenReader count_part;
				if (!inner.split_comma(count_part)) {
					return false;
				}
				const CssToken *c = count_part.next();
				if (!c || !count_part.at_end()) {
					return false;
				}
				Vector<GridTrackEntry> lines;
				while (!inner.at_end()) {
					GridTrackEntry entry;
					if (!_parse_line_names(inner, entry.line_names_before)) {
						return false;
					}
					lines.push_back(entry);
				}
				if (lines.is_empty()) {
					return false;
				}
				if (c->type == CSS_TOKEN_IDENT && css_ascii_eq(c->value, "auto-fill")) {
					GridRepeat rep;
					rep.kind = GridRepeat::AUTO_FILL;
					rep.tracks = lines;
					rep.insert_index = r_out.tracks.size();
					r_out.repeats.push_back(rep);
				} else if (c->type == CSS_TOKEN_NUMBER && c->number_is_integer && c->number >= 1) {
					for (int n = 0; n < (int)MIN(c->number, 1000.0) && r_out.tracks.size() < MAX_GRID_TRACKS; n++) {
						for (const GridTrackEntry &entry : lines) {
							r_out.tracks.push_back(entry);
						}
					}
				} else {
					return false;
				}
				continue;
			}
			return false;
		}
		return true;
	}
	r_out.none = false;
	Vector<StringName> pending;
	bool after_names = false;
	while (!r_reader.at_end()) {
		const CssToken *k = r_reader.peek();
		if (k->type == CSS_TOKEN_OPEN_SQUARE) {
			if (after_names || !p_allow_line_names || !_parse_line_names(r_reader, pending)) {
				return false;
			}
			after_names = true;
			continue;
		}
		after_names = false;
		if (k->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k->value, "repeat")) {
			TokenReader inner;
			r_reader.enter_block(inner);
			TokenReader count_part;
			if (!inner.split_comma(count_part)) {
				return false;
			}
			GridRepeat rep;
			const CssToken *c = count_part.next();
			if (!c || !count_part.at_end()) {
				return false;
			}
			if (c->type == CSS_TOKEN_IDENT && css_ascii_eq(c->value, "auto-fill")) {
				rep.kind = GridRepeat::AUTO_FILL;
			} else if (c->type == CSS_TOKEN_IDENT && css_ascii_eq(c->value, "auto-fit")) {
				rep.kind = GridRepeat::AUTO_FIT;
			} else if (c->type == CSS_TOKEN_NUMBER && c->number_is_integer && c->number >= 1) {
				rep.kind = GridRepeat::COUNT;
				rep.count = (int)MIN(c->number, 10000.0);
			} else {
				return false;
			}
			if (!_parse_track_sequence(inner, p_ctx, rep.tracks, rep.trailing_line_names)) {
				return false;
			}
			if (rep.kind == GridRepeat::COUNT) {
				// The grid has at most MAX_GRID_TRACKS tracks (Chrome's kGridMaxTracks); repeat(10000, ...) written a hundred times
				// would otherwise be a million.
				for (int n = 0; n < rep.count && r_out.tracks.size() < MAX_GRID_TRACKS; n++) {
					for (int t = 0; t < rep.tracks.size(); t++) {
						GridTrackEntry e = rep.tracks[t];
						if (t == 0 && !pending.is_empty()) {
							Vector<StringName> names = pending;
							names.append_array(e.line_names_before);
							e.line_names_before = names;
							pending.clear();
						}
						r_out.tracks.push_back(e);
					}
					if (n < rep.count - 1 && !rep.trailing_line_names.is_empty()) {
						// Names after the last track meet the next iteration's leading names.
						pending = rep.trailing_line_names;
					}
				}
				pending = rep.trailing_line_names;
			} else {
				if (!pending.is_empty()) {
					Vector<StringName> names = pending;
					names.append_array(rep.tracks[0].line_names_before);
					rep.tracks.write[0].line_names_before = names;
					pending.clear();
				}
				rep.insert_index = r_out.tracks.size();
				r_out.repeats.push_back(rep);
			}
			continue;
		}
		GridTrackEntry e;
		if (!_parse_track_size(r_reader, p_ctx, e.size)) {
			return false;
		}
		e.line_names_before = pending;
		pending.clear();
		if (r_out.tracks.size() < MAX_GRID_TRACKS) {
			r_out.tracks.push_back(e);
		}
	}
	r_out.trailing_line_names = pending;
	return !r_out.tracks.is_empty() || !r_out.repeats.is_empty();
}

bool css_parse_grid_auto_tracks(TokenReader &r_reader, const StyleContext &p_ctx, Vector<GridTrackSize> &r_out) {
	r_out.clear();
	while (!r_reader.at_end()) {
		GridTrackSize s;
		if (!_parse_track_size(r_reader, p_ctx, s)) {
			return false;
		}
		r_out.push_back(s);
	}
	return !r_out.is_empty();
}

bool css_parse_grid_line(TokenReader &r_reader, const StyleContext &p_ctx, GridLine &r_out) {
	r_out = GridLine();
	if (r_reader.accept_ident("auto")) {
		return true;
	}
	bool span = false;
	int integer = 0;
	bool have_int = false;
	StringName ident;
	bool have_ident = false;
	int consumed = 0;
	while (consumed < 3) {
		const CssToken *k = r_reader.peek();
		if (!k) {
			break;
		}
		if (k->type == CSS_TOKEN_IDENT) {
			if (css_ascii_eq(k->value, "span") && !span && !have_ident && consumed == (have_int ? 1 : 0)) {
				span = true;
			} else if (css_ascii_eq(k->value, "span") || css_ascii_eq(k->value, "auto") || have_ident) {
				break;
			} else {
				ident = StringName(k->value);
				have_ident = true;
			}
			r_reader.next();
		} else if (k->type == CSS_TOKEN_NUMBER && k->number_is_integer && !have_int) {
			// Clamped to +-10000, the most tracks a grid has (Chrome's kGridMaxTracks): a line number or a span beyond it reaches
			// no further, and an int cast of a huge number is undefined (grid-row: 65536 made the cell count wrap to 0).
			integer = (int)CLAMP(k->number, -10000.0, 10000.0);
			have_int = true;
			r_reader.next();
		} else {
			break;
		}
		consumed++;
	}
	if (consumed == 0) {
		return false;
	}
	if (span) {
		if (have_int && integer <= 0) {
			return false;
		}
		if (!have_int && !have_ident) {
			return false;
		}
		r_out.kind = GridLine::SPAN;
		r_out.value = have_int ? integer : 1;
		r_out.name = ident;
		return true;
	}
	if (have_int) {
		if (integer == 0) {
			return false;
		}
		r_out.kind = GridLine::LINE;
		r_out.value = integer;
		r_out.name = ident;
		return true;
	}
	r_out.kind = GridLine::NAMED;
	r_out.name = ident;
	return true;
}

bool css_parse_align_value(TokenReader &r_reader, AlignValue &r_out, int p_kind) {
	r_out = AlignValue();
	static const CssKeyword words[] = {
		{ "normal", ALIGN_NORMAL }, { "stretch", ALIGN_STRETCH }, { "start", ALIGN_START }, { "end", ALIGN_END },
		{ "flex-start", ALIGN_FLEX_START }, { "flex-end", ALIGN_FLEX_END }, { "center", ALIGN_CENTER }, { "baseline", ALIGN_BASELINE },
		{ "space-between", ALIGN_SPACE_BETWEEN }, { "space-around", ALIGN_SPACE_AROUND }, { "space-evenly", ALIGN_SPACE_EVENLY },
		{ "left", ALIGN_LEFT }, { "right", ALIGN_RIGHT }, { "self-start", ALIGN_SELF_START }, { "self-end", ALIGN_SELF_END },
		{ "auto", ALIGN_AUTO }, { "anchor-center", ALIGN_ANCHOR_CENTER }
	};
	if (r_reader.accept_ident("legacy")) {
		if (p_kind != 1) {
			return false;
		}
		r_out.legacy = true;
		r_out.value = ALIGN_NORMAL;
		const CssToken *k = r_reader.peek();
		if (k && k->type == CSS_TOKEN_IDENT) {
			if (css_ascii_eq(k->value, "left")) {
				r_out.value = ALIGN_LEFT;
			} else if (css_ascii_eq(k->value, "right")) {
				r_out.value = ALIGN_RIGHT;
			} else if (css_ascii_eq(k->value, "center")) {
				r_out.value = ALIGN_CENTER;
			} else {
				return true;
			}
			r_reader.next();
		}
		return true;
	}
	if (r_reader.accept_ident("last")) {
		if (!r_reader.accept_ident("baseline")) {
			return false;
		}
		r_out.value = ALIGN_LAST_BASELINE;
		return true;
	}
	if (r_reader.accept_ident("first")) {
		if (!r_reader.accept_ident("baseline")) {
			return false;
		}
		r_out.value = ALIGN_BASELINE;
		return true;
	}
	bool safe = r_reader.accept_ident("safe");
	bool unsafe = !safe && r_reader.accept_ident("unsafe");
	const CssToken *k = r_reader.next();
	if (!k || k->type != CSS_TOKEN_IDENT) {
		return false;
	}
	int v = css_find_keyword(k->value, words);
	if (v < 0) {
		return false;
	}
	if (v == ALIGN_AUTO && p_kind == 0) {
		return false;
	}
	if (v == ALIGN_ANCHOR_CENTER && p_kind != 2) {
		return false;
	}
	if ((v == ALIGN_SPACE_BETWEEN || v == ALIGN_SPACE_AROUND || v == ALIGN_SPACE_EVENLY) && p_kind != 0) {
		return false;
	}
	if ((safe || unsafe) && (v == ALIGN_NORMAL || v == ALIGN_STRETCH || v == ALIGN_AUTO || v == ALIGN_BASELINE || v == ALIGN_SPACE_BETWEEN || v == ALIGN_SPACE_AROUND || v == ALIGN_SPACE_EVENLY)) {
		return false;
	}
	r_out.value = (Alignment)v;
	r_out.safe = safe;
	r_out.unsafe = unsafe;
	return true;
}

} // namespace HtmlUI
