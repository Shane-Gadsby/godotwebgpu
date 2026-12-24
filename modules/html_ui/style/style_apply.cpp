/**************************************************************************/
/*  style_apply.cpp                                                       */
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

#include "css_counter_style.h"
#include "css_keyword_tables.h"
#include "css_values.h"

#include "core/math/math_funcs.h"

// Property metadata, initial/inherited values, copying a longhand between styles, and parsing a longhand's value into a
// ComputedStyle (the "computed value" step: relative units become px).

namespace HtmlUI {

// ---- Metadata ----

const CssPropertyInfo &css_property_info(CssProp p_prop) {
	return css_property_table[p_prop];
}

bool css_is_inherited(CssProp p_prop) {
	return p_prop < CSS_PROP_COUNT && css_property_table[p_prop].inherited;
}

bool css_property_name_is_inherited(const String &p_name) {
	if (p_name.begins_with("--")) {
		return true;
	}
	const CssProp prop = css_property_from_name(StringName(p_name.to_lower()));
	if (prop == CSS_PROP_INVALID || prop >= CSS_PROP_COUNT) {
		return false;
	}
	if (css_is_shorthand(prop)) {
		const CssPropertyInfo &info = css_property_table[prop];
		for (int i = 0; i < info.longhand_count; i++) {
			if (css_is_inherited((CssProp)css_shorthand_longhands[info.longhand_start + i])) {
				return true;
			}
		}
		return false;
	}
	return css_is_inherited(prop);
}

bool css_declaration_sets_property(const String &p_declared, const String &p_property) {
	if (p_declared.begins_with("--") || p_property.begins_with("--")) {
		return p_declared == p_property;
	}
	const CssProp declared = css_property_from_name(StringName(p_declared.to_lower()));
	const CssProp target = css_property_from_name(StringName(p_property.to_lower()));
	if (declared == CSS_PROP_INVALID || target == CSS_PROP_INVALID || declared >= CSS_PROP_COUNT || target >= CSS_PROP_COUNT) {
		return false;
	}
	if (declared == target) {
		return true;
	}
	if (css_is_shorthand(declared)) {
		const CssPropertyInfo &info = css_property_table[declared];
		for (int i = 0; i < info.longhand_count; i++) {
			if ((CssProp)css_shorthand_longhands[info.longhand_start + i] == target) {
				return true;
			}
		}
	}
	return false;
}

CssProp css_property_from_name(const StringName &p_name) {
	// Built once, by the first caller on any thread (the language service looks properties up from worker threads while the page is
	// being styled on the main one): a function-local static is initialised under the compiler's lock, a flag would race.
	static const HashMap<StringName, CssProp> map = [] {
		HashMap<StringName, CssProp> built;
		for (int i = 0; i < css_property_names_count; i++) {
			built[StringName(css_property_names[i].name)] = (CssProp)css_property_names[i].prop;
		}
		return built;
	}();
	const CssProp *p = map.getptr(p_name);
	return p ? *p : CSS_PROP_INVALID;
}

bool css_is_supported_property(const StringName &p_name) {
	return css_property_from_name(p_name) != CSS_PROP_INVALID;
}

bool css_is_ignored_hint_property(const StringName &p_name) {
	static const char *const hints[] = {
		"-webkit-font-smoothing",
		"-moz-osx-font-smoothing",
		"-webkit-text-size-adjust",
		"-moz-text-size-adjust",
		"-ms-text-size-adjust",
		"text-size-adjust",
		"-webkit-tap-highlight-color",
		"-webkit-touch-callout",
		"-webkit-overflow-scrolling",
		"print-color-adjust",
		"-webkit-print-color-adjust",
		"color-adjust",
		"text-rendering",
	};
	const String name = String(p_name).to_lower();
	for (const char *hint : hints) {
		if (name == hint) {
			return true;
		}
	}
	return false;
}

Vector<StringName> css_get_supported_properties() {
	Vector<StringName> out;
	for (int i = 0; i < css_property_names_count; i++) {
		out.push_back(StringName(css_property_names[i].name));
	}
	return out;
}

const ComputedStyle &css_initial_style() {
	// Thread safe for the reason css_property_from_name() says.
	static const ComputedStyle initial = [] {
		ComputedStyle s;
		s.grid_auto_columns.push_back(GridTrackSize());
		s.grid_auto_rows.push_back(GridTrackSize());
		s.grid_auto_columns.write[0].min = Length::make(Length::AUTO);
		s.grid_auto_rows.write[0].min = Length::make(Length::AUTO);
		s.border_color[0] = s.border_color[1] = s.border_color[2] = s.border_color[3] = s.color;
		s.outline_color = s.color;
		s.column_rule_color = s.color;
		s.text_decoration_color = s.color;
		for (int i = 0; i < 4; i++) {
			s.border_width[i] = 3.0f;
		}
		s.outline_width = 3.0f;
		s.column_rule_width = 3.0f;
		return s;
	}();
	return initial;
}

CssProp css_logical_to_physical(CssProp p, bool p_rtl, uint8_t p_wm) {
	if (!css_is_logical(p)) {
		return p;
	}
	// The physical sides (0 top, 1 right, 2 bottom, 3 left) the four flow-relative sides are, for a writing mode and a direction
	// (CSS Writing Modes 4 section 6.1). Horizontal text starts on the left (right in rtl) and its blocks stack downwards; vertical
	// text starts at the top (bottom in rtl), and its blocks stack towards the left in vertical-lr and sideways-lr and towards the
	// right edge first in vertical-rl and sideways-rl. Sideways-lr is the one whose lines run bottom to top.
	int block_start, block_end, inline_start, inline_end;
	switch (p_wm) {
		case WRITING_MODE_VERTICAL_RL:
		case WRITING_MODE_SIDEWAYS_RL:
			block_start = 1;
			block_end = 3;
			inline_start = p_rtl ? 2 : 0;
			break;
		case WRITING_MODE_VERTICAL_LR:
			block_start = 3;
			block_end = 1;
			inline_start = p_rtl ? 2 : 0;
			break;
		case WRITING_MODE_SIDEWAYS_LR:
			block_start = 3;
			block_end = 1;
			inline_start = p_rtl ? 0 : 2;
			break;
		default:
			block_start = 0;
			block_end = 2;
			inline_start = p_rtl ? 1 : 3;
			break;
	}
	inline_end = (inline_start + 2) & 3;
	const bool vertical = p_wm != WRITING_MODE_HORIZONTAL_TB;
	static const CssProp margin[4] = { CSS_PROP_MARGIN_TOP, CSS_PROP_MARGIN_RIGHT, CSS_PROP_MARGIN_BOTTOM, CSS_PROP_MARGIN_LEFT };
	static const CssProp padding[4] = { CSS_PROP_PADDING_TOP, CSS_PROP_PADDING_RIGHT, CSS_PROP_PADDING_BOTTOM, CSS_PROP_PADDING_LEFT };
	static const CssProp inset[4] = { CSS_PROP_TOP, CSS_PROP_RIGHT, CSS_PROP_BOTTOM, CSS_PROP_LEFT };
	static const CssProp scroll_margin[4] = { CSS_PROP_SCROLL_MARGIN_TOP, CSS_PROP_SCROLL_MARGIN_RIGHT, CSS_PROP_SCROLL_MARGIN_BOTTOM, CSS_PROP_SCROLL_MARGIN_LEFT };
	static const CssProp scroll_padding[4] = { CSS_PROP_SCROLL_PADDING_TOP, CSS_PROP_SCROLL_PADDING_RIGHT, CSS_PROP_SCROLL_PADDING_BOTTOM, CSS_PROP_SCROLL_PADDING_LEFT };
	static const CssProp border_width[4] = { CSS_PROP_BORDER_TOP_WIDTH, CSS_PROP_BORDER_RIGHT_WIDTH, CSS_PROP_BORDER_BOTTOM_WIDTH, CSS_PROP_BORDER_LEFT_WIDTH };
	static const CssProp border_style[4] = { CSS_PROP_BORDER_TOP_STYLE, CSS_PROP_BORDER_RIGHT_STYLE, CSS_PROP_BORDER_BOTTOM_STYLE, CSS_PROP_BORDER_LEFT_STYLE };
	static const CssProp border_color[4] = { CSS_PROP_BORDER_TOP_COLOR, CSS_PROP_BORDER_RIGHT_COLOR, CSS_PROP_BORDER_BOTTOM_COLOR, CSS_PROP_BORDER_LEFT_COLOR };
	// A corner is named by the side on each axis it sits on: the vertical one (top, bottom) and the horizontal one (left, right).
	auto corner = [](int p_side_a, int p_side_b) -> CssProp {
		const int vertical_side = (p_side_a & 1) == 0 ? p_side_a : p_side_b;
		const int horizontal_side = (p_side_a & 1) == 0 ? p_side_b : p_side_a;
		if (vertical_side == 0) {
			return horizontal_side == 3 ? CSS_PROP_BORDER_TOP_LEFT_RADIUS : CSS_PROP_BORDER_TOP_RIGHT_RADIUS;
		}
		return horizontal_side == 3 ? CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS : CSS_PROP_BORDER_BOTTOM_RIGHT_RADIUS;
	};
	switch (p) {
		case CSS_PROP_MARGIN_INLINE_START:
			return margin[inline_start];
		case CSS_PROP_MARGIN_INLINE_END:
			return margin[inline_end];
		case CSS_PROP_MARGIN_BLOCK_START:
			return margin[block_start];
		case CSS_PROP_MARGIN_BLOCK_END:
			return margin[block_end];
		case CSS_PROP_PADDING_INLINE_START:
			return padding[inline_start];
		case CSS_PROP_PADDING_INLINE_END:
			return padding[inline_end];
		case CSS_PROP_PADDING_BLOCK_START:
			return padding[block_start];
		case CSS_PROP_PADDING_BLOCK_END:
			return padding[block_end];
		case CSS_PROP_INSET_INLINE_START:
			return inset[inline_start];
		case CSS_PROP_INSET_INLINE_END:
			return inset[inline_end];
		case CSS_PROP_INSET_BLOCK_START:
			return inset[block_start];
		case CSS_PROP_INSET_BLOCK_END:
			return inset[block_end];
		case CSS_PROP_SCROLL_MARGIN_INLINE_START:
			return scroll_margin[inline_start];
		case CSS_PROP_SCROLL_MARGIN_INLINE_END:
			return scroll_margin[inline_end];
		case CSS_PROP_SCROLL_MARGIN_BLOCK_START:
			return scroll_margin[block_start];
		case CSS_PROP_SCROLL_MARGIN_BLOCK_END:
			return scroll_margin[block_end];
		case CSS_PROP_SCROLL_PADDING_INLINE_START:
			return scroll_padding[inline_start];
		case CSS_PROP_SCROLL_PADDING_INLINE_END:
			return scroll_padding[inline_end];
		case CSS_PROP_SCROLL_PADDING_BLOCK_START:
			return scroll_padding[block_start];
		case CSS_PROP_SCROLL_PADDING_BLOCK_END:
			return scroll_padding[block_end];
		case CSS_PROP_BORDER_INLINE_START_WIDTH:
			return border_width[inline_start];
		case CSS_PROP_BORDER_INLINE_END_WIDTH:
			return border_width[inline_end];
		case CSS_PROP_BORDER_BLOCK_START_WIDTH:
			return border_width[block_start];
		case CSS_PROP_BORDER_BLOCK_END_WIDTH:
			return border_width[block_end];
		case CSS_PROP_BORDER_INLINE_START_STYLE:
			return border_style[inline_start];
		case CSS_PROP_BORDER_INLINE_END_STYLE:
			return border_style[inline_end];
		case CSS_PROP_BORDER_BLOCK_START_STYLE:
			return border_style[block_start];
		case CSS_PROP_BORDER_BLOCK_END_STYLE:
			return border_style[block_end];
		case CSS_PROP_BORDER_INLINE_START_COLOR:
			return border_color[inline_start];
		case CSS_PROP_BORDER_INLINE_END_COLOR:
			return border_color[inline_end];
		case CSS_PROP_BORDER_BLOCK_START_COLOR:
			return border_color[block_start];
		case CSS_PROP_BORDER_BLOCK_END_COLOR:
			return border_color[block_end];
		case CSS_PROP_BORDER_START_START_RADIUS:
			return corner(block_start, inline_start);
		case CSS_PROP_BORDER_START_END_RADIUS:
			return corner(block_start, inline_end);
		case CSS_PROP_BORDER_END_START_RADIUS:
			return corner(block_end, inline_start);
		case CSS_PROP_BORDER_END_END_RADIUS:
			return corner(block_end, inline_end);
		case CSS_PROP_INLINE_SIZE:
			return vertical ? CSS_PROP_HEIGHT : CSS_PROP_WIDTH;
		case CSS_PROP_BLOCK_SIZE:
			return vertical ? CSS_PROP_WIDTH : CSS_PROP_HEIGHT;
		case CSS_PROP_CONTAIN_INTRINSIC_INLINE_SIZE:
			return vertical ? CSS_PROP_CONTAIN_INTRINSIC_HEIGHT : CSS_PROP_CONTAIN_INTRINSIC_WIDTH;
		case CSS_PROP_CONTAIN_INTRINSIC_BLOCK_SIZE:
			return vertical ? CSS_PROP_CONTAIN_INTRINSIC_WIDTH : CSS_PROP_CONTAIN_INTRINSIC_HEIGHT;
		case CSS_PROP_MIN_INLINE_SIZE:
			return vertical ? CSS_PROP_MIN_HEIGHT : CSS_PROP_MIN_WIDTH;
		case CSS_PROP_MIN_BLOCK_SIZE:
			return vertical ? CSS_PROP_MIN_WIDTH : CSS_PROP_MIN_HEIGHT;
		case CSS_PROP_MAX_INLINE_SIZE:
			return vertical ? CSS_PROP_MAX_HEIGHT : CSS_PROP_MAX_WIDTH;
		case CSS_PROP_MAX_BLOCK_SIZE:
			return vertical ? CSS_PROP_MAX_WIDTH : CSS_PROP_MAX_HEIGHT;
		case CSS_PROP_OVERFLOW_BLOCK:
			return vertical ? CSS_PROP_OVERFLOW_X : CSS_PROP_OVERFLOW_Y;
		case CSS_PROP_OVERFLOW_INLINE:
			return vertical ? CSS_PROP_OVERFLOW_Y : CSS_PROP_OVERFLOW_X;
		default:
			return p;
	}
}

const uint16_t *css_property_apply_order(int &r_count) {
	struct Order {
		uint16_t order[CSS_PROP_LONGHAND_COUNT];
		int count = 0;
	};
	// Thread safe for the reason css_property_from_name() says.
	static const Order table = [] {
		Order o;
		static const uint16_t first[] = {
			CSS_PROP_DIRECTION, CSS_PROP_WRITING_MODE, CSS_PROP_FONT_FAMILY, CSS_PROP_FONT_WEIGHT, CSS_PROP_FONT_STYLE, CSS_PROP_FONT_STRETCH, CSS_PROP_FONT_SIZE, CSS_PROP_COLOR_SCHEME, CSS_PROP_COLOR, CSS_PROP_ACCENT_COLOR,
			CSS_PROP_LINE_HEIGHT, CSS_PROP_BACKGROUND_IMAGE, CSS_PROP_TRANSITION_PROPERTY, CSS_PROP_ANIMATION_NAME
		};
		bool used[CSS_PROP_LONGHAND_COUNT] = {};
		for (uint16_t p : first) {
			o.order[o.count++] = p;
			used[p] = true;
		}
		for (int p = 0; p < CSS_PROP_LONGHAND_COUNT; p++) {
			if (!used[p]) {
				o.order[o.count++] = (uint16_t)p;
			}
		}
		return o;
	}();
	r_count = table.count;
	return table.order;
}

const uint16_t *css_property_apply_ranks() {
	struct Ranks {
		uint16_t rank[CSS_PROP_LONGHAND_COUNT];
	};
	static const Ranks table = [] {
		Ranks r;
		int count = 0;
		const uint16_t *order = css_property_apply_order(count);
		for (int i = 0; i < CSS_PROP_LONGHAND_COUNT; i++) {
			r.rank[i] = 0;
		}
		for (int i = 0; i < count; i++) {
			r.rank[order[i]] = (uint16_t)i;
		}
		return r;
	}();
	return table.rank;
}

TextDecoration css_own_decoration(const ComputedStyle &p_style) {
	TextDecoration d;
	d.line = p_style.text_decoration_line;
	d.color = p_style.text_decoration_color;
	d.thickness = p_style.text_decoration_thickness;
	d.underline_offset = p_style.text_underline_offset;
	d.underline_position = p_style.text_underline_position;
	d.font_size = p_style.font_size;
	return d;
}

void css_settle_decorations(ComputedStyle &s, bool p_marker) {
	if (s.decorations_above.is_null()) {
		return;
	}
	switch (s.display) {
		case DISPLAY_INLINE_BLOCK:
		case DISPLAY_INLINE_FLEX:
		case DISPLAY_INLINE_GRID:
		case DISPLAY_INLINE_TABLE:
			p_marker = true;
			break;
		default:
			break;
	}
	if (p_marker || s.float_side != 0 || s.position == POSITION_ABSOLUTE || s.position == POSITION_FIXED) {
		s.decorations_above.unref(); // list markers, atomic inlines and what is out of flow are not decorated
		return;
	}
	if (s.display == DISPLAY_INLINE || s.display == DISPLAY_CONTENTS || s.display == DISPLAY_RUBY || s.display == DISPLAY_RUBY_BASE) {
		return; // on the line of the box that decorates it
	}
	// A block draws the line at its own size.
	bool same = true;
	for (const TextDecoration &d : s.decorations_above->items) {
		same = same && d.font_size == s.font_size;
	}
	if (!same) {
		Ref<TextDecorationList> own;
		own.instantiate();
		own->items = s.decorations_above->items;
		for (TextDecoration &d : own->items) {
			d.font_size = s.font_size;
		}
		s.decorations_above = own;
	}
}

Ref<TextDecorationList> css_decorations_for_children(const ComputedStyle &p_style) {
	const TextDecoration own = css_own_decoration(p_style);
	// The lists are never changed once a style holds them, so the list made from the same list above and the same own line is the same.
	const Ref<TextDecorationList> &kept = p_style.decorations_for_children;
	if (kept.is_valid() && kept->made_from == p_style.decorations_above && kept->items.size() > 0 && kept->items[kept->items.size() - 1] == own) {
		return kept;
	}
	Ref<TextDecorationList> all;
	all.instantiate();
	if (p_style.decorations_above.is_valid()) {
		all->items = p_style.decorations_above->items;
	}
	all->items.push_back(own);
	all->made_from = p_style.decorations_above;
	p_style.decorations_for_children = all;
	return all;
}

void css_style_inherit_from(const ComputedStyle &p, ComputedStyle &s) {
	s.decorations_above = p.text_decoration_line != 0 ? css_decorations_for_children(p) : p.decorations_above;
	s.color = p.color;
	s.font_family = p.font_family;
	s.font_size = p.font_size;
	s.font_weight = p.font_weight;
	s.font_style = p.font_style;
	s.font_stretch = p.font_stretch;
	s.line_height = p.line_height;
	s.letter_spacing = p.letter_spacing;
	s.word_spacing = p.word_spacing;
	s.text_indent = p.text_indent;
	s.text_align = p.text_align;
	s.text_align_last = p.text_align_last;
	s.text_transform = p.text_transform;
	s.white_space_collapse = p.white_space_collapse;
	s.text_wrap_mode = p.text_wrap_mode;
	s.word_break = p.word_break;
	s.line_break = p.line_break;
	s.overflow_wrap = p.overflow_wrap;
	s.direction = p.direction;
	s.writing_mode = p.writing_mode;
	s.text_orientation = p.text_orientation;
	s.text_combine_upright = p.text_combine_upright;
	s.ruby_position = p.ruby_position;
	s.ruby_align = p.ruby_align;
	s.ruby_overhang = p.ruby_overhang;
	s.text_underline_offset = p.text_underline_offset;
	s.text_underline_position = p.text_underline_position;
	s.text_emphasis_shape = p.text_emphasis_shape;
	s.text_emphasis_filled = p.text_emphasis_filled;
	s.text_emphasis_string = p.text_emphasis_string;
	s.text_emphasis_color_auto = p.text_emphasis_color_auto;
	s.text_emphasis_color = p.text_emphasis_color;
	s.text_emphasis_under = p.text_emphasis_under;
	s.text_emphasis_left = p.text_emphasis_left;
	s.lang = p.lang;
	s.tab_size = p.tab_size;
	s.font_feature_settings = p.font_feature_settings;
	s.font_kerning = p.font_kerning;
	s.list_style_type = p.list_style_type;
	s.list_style_ref = p.list_style_ref;
	s.list_style_position = p.list_style_position;
	// Inherited, and rare: a parent that has none gives none (the child's own is left as it was only when it already has a record).
	if (p.rare_box.is_valid() || s.rare_box.is_valid()) {
		s.set_rare(&RareStyle::list_style_image, p.rare().list_style_image);
	}
	s.border_collapse = p.border_collapse;
	s.border_spacing_h = p.border_spacing_h;
	s.border_spacing_v = p.border_spacing_v;
	s.caption_bottom = p.caption_bottom;
	s.cursor = p.cursor;
	s.pointer_events = p.pointer_events;
	s.user_select = p.user_select;
	s.interpolate_size_keywords = p.interpolate_size_keywords;
	s.color_scheme = p.color_scheme;
	s.scheme_dark = p.scheme_dark;
	s.accent_auto = p.accent_auto;
	s.accent_color = p.accent_color;
	s.caret_auto = p.caret_auto;
	s.caret_color = p.caret_color;
	s.text_rendering = p.text_rendering;
	s.haptic = p.haptic;
	s.scrollbar_color_auto = p.scrollbar_color_auto;
	s.scrollbar_thumb_color = p.scrollbar_thumb_color;
	s.scrollbar_track_color = p.scrollbar_track_color;
	for (int i = 0; i < ComputedStyle::SOUND_EVENT_COUNT; i++) {
		s.sound[i] = p.sound[i];
	}
	s.sound_volume = p.sound_volume;
	s.typewriter_speed = p.typewriter_speed;
	s.sound_pitch_min = p.sound_pitch_min;
	s.sound_pitch_max = p.sound_pitch_max;
	s.image_rendering = p.image_rendering;
	s.fill = p.fill;
	s.stroke = p.stroke;
	s.stroke_width = p.stroke_width;
	s.fill_opacity = p.fill_opacity;
	s.stroke_opacity = p.stroke_opacity;
	s.stroke_linecap = p.stroke_linecap;
	s.stroke_linejoin = p.stroke_linejoin;
	s.stroke_miterlimit = p.stroke_miterlimit;
	s.stroke_dasharray = p.stroke_dasharray;
	s.stroke_dashoffset = p.stroke_dashoffset;
	s.fill_rule = p.fill_rule;
	s.clip_rule = p.clip_rule;
	s.forced_color_adjust = p.forced_color_adjust;
	s.font_variant = p.font_variant;
	s.font_variation_settings = p.font_variation_settings;
	s.text_wrap_style = p.text_wrap_style;
	s.hyphens = p.hyphens;
	s.hyphenate_character = p.hyphenate_character;
	s.quotes_mode = p.quotes_mode;
	s.quotes = p.quotes;
	s.hyphenate_limit_word = p.hyphenate_limit_word;
	s.hyphenate_limit_before = p.hyphenate_limit_before;
	s.hyphenate_limit_after = p.hyphenate_limit_after;
	s.orphans = p.orphans;
	s.widows = p.widows;
	s.text_shadow = p.text_shadow;
	s.text_stroke_width = p.text_stroke_width;
	s.text_stroke_color = p.text_stroke_color;
	s.text_stroke_current = p.text_stroke_current;
	s.text_fill_color = p.text_fill_color;
	s.text_fill_current = p.text_fill_current;
	s.paint_order = p.paint_order;
	s.visibility = p.visibility;
	s.custom_properties = p.custom_properties;
}

// ---- Field access ----

Length *css_length_field(CssProp p, ComputedStyle &s) {
	if (p >= CSS_PROP_TOP && p <= CSS_PROP_LEFT) {
		return &s.inset[p - CSS_PROP_TOP];
	}
	if (p >= CSS_PROP_MARGIN_TOP && p <= CSS_PROP_MARGIN_LEFT) {
		return &s.margin[p - CSS_PROP_MARGIN_TOP];
	}
	if (p >= CSS_PROP_PADDING_TOP && p <= CSS_PROP_PADDING_LEFT) {
		return &s.padding[p - CSS_PROP_PADDING_TOP];
	}
	switch (p) {
		case CSS_PROP_WIDTH:
			return &s.width;
		case CSS_PROP_HEIGHT:
			return &s.height;
		case CSS_PROP_MIN_WIDTH:
			return &s.min_width;
		case CSS_PROP_MIN_HEIGHT:
			return &s.min_height;
		case CSS_PROP_MAX_WIDTH:
			return &s.max_width;
		case CSS_PROP_MAX_HEIGHT:
			return &s.max_height;
		case CSS_PROP_TEXT_INDENT:
			return &s.text_indent;
		case CSS_PROP_TEXT_DECORATION_THICKNESS:
			return &s.text_decoration_thickness;
		case CSS_PROP_TEXT_UNDERLINE_OFFSET:
			return &s.text_underline_offset;
		case CSS_PROP_FLEX_BASIS:
			return &s.flex_basis;
		case CSS_PROP_ROW_GAP:
			return &s.row_gap;
		case CSS_PROP_COLUMN_GAP:
			return &s.column_gap;
		case CSS_PROP_COLUMN_WIDTH:
			return &s.column_width;
		case CSS_PROP_COLUMN_HEIGHT:
			return &s.column_height;
		case CSS_PROP_FLOW_TOLERANCE:
			return &s.flow_tolerance;
		default:
			return nullptr;
	}
}

float *css_float_field(CssProp p, ComputedStyle &s) {
	if (p >= CSS_PROP_BORDER_TOP_WIDTH && p <= CSS_PROP_BORDER_LEFT_WIDTH) {
		return &s.border_width[p - CSS_PROP_BORDER_TOP_WIDTH];
	}
	if (p >= CSS_PROP_SCROLL_MARGIN_TOP && p <= CSS_PROP_SCROLL_MARGIN_LEFT) {
		return &s.scroll_margin[p - CSS_PROP_SCROLL_MARGIN_TOP];
	}
	switch (p) {
		case CSS_PROP_OUTLINE_WIDTH:
			return &s.outline_width;
		case CSS_PROP_COLUMN_RULE_WIDTH:
			return &s.column_rule_width;
		case CSS_PROP_OUTLINE_OFFSET:
			return &s.outline_offset;
		case CSS_PROP__GODOT_MATERIAL_MARGIN:
			return &s.godot_material_margin;
		case CSS_PROP__WEBKIT_TEXT_STROKE_WIDTH:
			return &s.text_stroke_width;
		case CSS_PROP_OPACITY:
			return &s.opacity;
		case CSS_PROP_FONT_SIZE:
			return &s.font_size;
		case CSS_PROP_FONT_STRETCH:
			return &s.font_stretch;
		case CSS_PROP_LETTER_SPACING:
			return &s.letter_spacing;
		case CSS_PROP_WORD_SPACING:
			return &s.word_spacing;
		case CSS_PROP_FLEX_GROW:
			return &s.flex_grow;
		case CSS_PROP_FLEX_SHRINK:
			return &s.flex_shrink;
		case CSS_PROP_ASPECT_RATIO:
			return &s.aspect_ratio;
		default:
			return nullptr;
	}
}

Color *css_color_field(CssProp p, ComputedStyle &s) {
	if (p >= CSS_PROP_BORDER_TOP_COLOR && p <= CSS_PROP_BORDER_LEFT_COLOR) {
		return &s.border_color[p - CSS_PROP_BORDER_TOP_COLOR];
	}
	switch (p) {
		case CSS_PROP_COLOR:
			return &s.color;
		case CSS_PROP_OUTLINE_COLOR:
			return &s.outline_color;
		case CSS_PROP_COLUMN_RULE_COLOR:
			return &s.column_rule_color;
		case CSS_PROP_TEXT_DECORATION_COLOR:
			return &s.text_decoration_color;
		case CSS_PROP_BACKGROUND_COLOR:
			return &s.background_color;
		default:
			return nullptr;
	}
}

// ---- Copying one longhand (inherit, initial, unset, animation) ----

void css_copy_property(CssProp p, const ComputedStyle &from, ComputedStyle &to) {
	const bool from_initial = &from == &css_initial_style();
	if (p >= CSS_PROP_TOP && p <= CSS_PROP_LEFT) {
		to.inset[p - CSS_PROP_TOP] = from.inset[p - CSS_PROP_TOP];
		return;
	}
	if (p >= CSS_PROP_MARGIN_TOP && p <= CSS_PROP_MARGIN_LEFT) {
		to.margin[p - CSS_PROP_MARGIN_TOP] = from.margin[p - CSS_PROP_MARGIN_TOP];
		return;
	}
	if (p >= CSS_PROP_PADDING_TOP && p <= CSS_PROP_PADDING_LEFT) {
		to.padding[p - CSS_PROP_PADDING_TOP] = from.padding[p - CSS_PROP_PADDING_TOP];
		return;
	}
	if (p >= CSS_PROP_BORDER_TOP_WIDTH && p <= CSS_PROP_BORDER_LEFT_WIDTH) {
		to.border_width[p - CSS_PROP_BORDER_TOP_WIDTH] = from.border_width[p - CSS_PROP_BORDER_TOP_WIDTH];
		return;
	}
	if (p >= CSS_PROP_BORDER_TOP_STYLE && p <= CSS_PROP_BORDER_LEFT_STYLE) {
		to.border_style[p - CSS_PROP_BORDER_TOP_STYLE] = from.border_style[p - CSS_PROP_BORDER_TOP_STYLE];
		return;
	}
	if (p >= CSS_PROP_BORDER_TOP_COLOR && p <= CSS_PROP_BORDER_LEFT_COLOR) {
		to.border_color[p - CSS_PROP_BORDER_TOP_COLOR] = from_initial ? to.color : from.border_color[p - CSS_PROP_BORDER_TOP_COLOR];
		return;
	}
	if (p >= CSS_PROP_BORDER_TOP_LEFT_RADIUS && p <= CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS) {
		to.border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS] = from.border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS];
		return;
	}
	if (p >= CSS_PROP_SCROLL_MARGIN_TOP && p <= CSS_PROP_SCROLL_MARGIN_LEFT) {
		to.scroll_margin[p - CSS_PROP_SCROLL_MARGIN_TOP] = from.scroll_margin[p - CSS_PROP_SCROLL_MARGIN_TOP];
		return;
	}
	if (p >= CSS_PROP_SCROLL_PADDING_TOP && p <= CSS_PROP_SCROLL_PADDING_LEFT) {
		ScrollPaddingSides sides = to.rare().scroll_padding;
		sides.v[p - CSS_PROP_SCROLL_PADDING_TOP] = from.rare().scroll_padding.v[p - CSS_PROP_SCROLL_PADDING_TOP];
		to.set_rare(&RareStyle::scroll_padding, sides);
		return;
	}
	if (p == CSS_PROP_SCROLL_SNAP_TYPE) {
		to.scroll_snap_axis = from.scroll_snap_axis;
		to.scroll_snap_strict = from.scroll_snap_strict;
		return;
	}
	if (p == CSS_PROP_OVERFLOW_ANCHOR) {
		to.overflow_anchor = from.overflow_anchor;
		return;
	}
	if (p == CSS_PROP__GODOT_SCROLL_FOLLOW) {
		to.scroll_follow = from.scroll_follow;
		return;
	}
	if (p == CSS_PROP_OVERSCROLL_BEHAVIOR_X || p == CSS_PROP_OVERSCROLL_BEHAVIOR_Y) {
		const int axis = p == CSS_PROP_OVERSCROLL_BEHAVIOR_X ? 0 : 1;
		to.overscroll_behavior[axis] = from.overscroll_behavior[axis];
		return;
	}
	if (p == CSS_PROP_SCROLLBAR_COLOR) {
		to.scrollbar_color_auto = from.scrollbar_color_auto;
		to.scrollbar_thumb_color = from.scrollbar_thumb_color;
		to.scrollbar_track_color = from.scrollbar_track_color;
		return;
	}
	if (p == CSS_PROP_SCROLL_SNAP_ALIGN) {
		to.scroll_snap_align[0] = from.scroll_snap_align[0];
		to.scroll_snap_align[1] = from.scroll_snap_align[1];
		return;
	}
	if (p == CSS_PROP_VIEW_TIMELINE_INSET) {
		to.set_rare(&RareStyle::view_timeline_inset, from.rare().view_timeline_inset);
		return;
	}
	switch (p) {
#define CP(prop, field) \
	case prop: \
		to.field = from.field; \
		return;
// A size that may be `stretch`: the Length and the bit that says it was written so (RareStyle::stretch_sizes).
#define CPS(prop, field, bit) \
	case prop: \
		to.field = from.field; \
		to.set_rare(&RareStyle::stretch_sizes, (uint8_t)((to.rare().stretch_sizes & ~(bit)) | (from.rare().stretch_sizes & (bit)))); \
		return;
// The members that are in RareStyle: a style with no record that is given the initial value stays without one.
#define RP(prop, field) \
	case prop: \
		to.set_rare(&RareStyle::field, from.rare().field); \
		return;
		case CSS_PROP_DISPLAY:
			to.display = from.display;
			to.display_webkit_box = from.display_webkit_box;
			to.display_grid_lanes = from.display_grid_lanes;
			return;
			CP(CSS_PROP_GRID_LANES_DIRECTION, grid_lanes_direction)
			CP(CSS_PROP_FLOW_TOLERANCE, flow_tolerance)
			CP(CSS_PROP_POSITION, position)
			CP(CSS_PROP_BOX_SIZING, box_sizing)
			CPS(CSS_PROP_WIDTH, width, STRETCH_WIDTH)
			CPS(CSS_PROP_HEIGHT, height, STRETCH_HEIGHT)
			CPS(CSS_PROP_MIN_WIDTH, min_width, STRETCH_MIN_WIDTH)
			CPS(CSS_PROP_MIN_HEIGHT, min_height, STRETCH_MIN_HEIGHT)
			CPS(CSS_PROP_MAX_WIDTH, max_width, STRETCH_MAX_WIDTH)
			CPS(CSS_PROP_MAX_HEIGHT, max_height, STRETCH_MAX_HEIGHT)
		case CSS_PROP_ASPECT_RATIO:
			to.aspect_ratio = from.aspect_ratio;
			to.aspect_ratio_auto = from.aspect_ratio_auto;
			return;
			CP(CSS_PROP_OUTLINE_WIDTH, outline_width)
			CP(CSS_PROP_OUTLINE_STYLE, outline_style)
		case CSS_PROP_OUTLINE_COLOR:
			to.outline_color = from_initial ? to.color : from.outline_color;
			return;
			CP(CSS_PROP_OUTLINE_OFFSET, outline_offset)
			CP(CSS_PROP_OVERFLOW_X, overflow_x)
			CP(CSS_PROP_OVERFLOW_Y, overflow_y)
		case CSS_PROP_Z_INDEX:
			to.z_index = from.z_index;
			to.z_index_auto = from.z_index_auto;
			return;
			CP(CSS_PROP_VISIBILITY, visibility)
			CP(CSS_PROP_OPACITY, opacity)
			CP(CSS_PROP_FLOAT, float_side)
			CP(CSS_PROP_CLEAR, clear)
			CP(CSS_PROP_COLOR, color)
			CP(CSS_PROP_FONT_FAMILY, font_family)
			CP(CSS_PROP_FONT_SIZE, font_size)
			CP(CSS_PROP_FONT_WEIGHT, font_weight)
			CP(CSS_PROP_FONT_STYLE, font_style)
			CP(CSS_PROP_FONT_STRETCH, font_stretch)
			CP(CSS_PROP_LINE_HEIGHT, line_height)
			CP(CSS_PROP_LETTER_SPACING, letter_spacing)
			CP(CSS_PROP_WORD_SPACING, word_spacing)
			CP(CSS_PROP_TEXT_INDENT, text_indent)
			CP(CSS_PROP_TEXT_ALIGN, text_align)
			CP(CSS_PROP_TEXT_ALIGN_LAST, text_align_last)
			CP(CSS_PROP_TEXT_TRANSFORM, text_transform)
			CP(CSS_PROP_WHITE_SPACE_COLLAPSE, white_space_collapse)
			CP(CSS_PROP_TEXT_WRAP_MODE, text_wrap_mode)
			CP(CSS_PROP_WORD_BREAK, word_break)
			CP(CSS_PROP_LINE_BREAK, line_break)
			CP(CSS_PROP_OVERFLOW_WRAP, overflow_wrap)
			CP(CSS_PROP_DIRECTION, direction)
			CP(CSS_PROP_WRITING_MODE, writing_mode)
			CP(CSS_PROP_TEXT_ORIENTATION, text_orientation)
			CP(CSS_PROP_TEXT_COMBINE_UPRIGHT, text_combine_upright)
			CP(CSS_PROP_RUBY_POSITION, ruby_position)
			CP(CSS_PROP_RUBY_ALIGN, ruby_align)
			CP(CSS_PROP_RUBY_OVERHANG, ruby_overhang)
			CP(CSS_PROP_TEXT_UNDERLINE_OFFSET, text_underline_offset)
			CP(CSS_PROP_TEXT_UNDERLINE_POSITION, text_underline_position)
		case CSS_PROP_TEXT_EMPHASIS_STYLE:
			to.text_emphasis_shape = from.text_emphasis_shape;
			to.text_emphasis_filled = from.text_emphasis_filled;
			to.text_emphasis_string = from.text_emphasis_string;
			return;
		case CSS_PROP_TEXT_EMPHASIS_COLOR:
			to.text_emphasis_color_auto = from_initial ? true : from.text_emphasis_color_auto;
			to.text_emphasis_color = from.text_emphasis_color;
			return;
		case CSS_PROP_TEXT_EMPHASIS_POSITION:
			to.text_emphasis_under = from.text_emphasis_under;
			to.text_emphasis_left = from.text_emphasis_left;
			return;
			CP(CSS_PROP_UNICODE_BIDI, unicode_bidi)
			CP(CSS_PROP_TAB_SIZE, tab_size)
			CP(CSS_PROP_FONT_FEATURE_SETTINGS, font_feature_settings)
			CP(CSS_PROP_FONT_KERNING, font_kerning)
		case CSS_PROP_LIST_STYLE_TYPE:
			to.list_style_type = from.list_style_type;
			to.list_style_ref = from.list_style_ref;
			return;
			CP(CSS_PROP_LIST_STYLE_POSITION, list_style_position)
			RP(CSS_PROP_LIST_STYLE_IMAGE, list_style_image)
			CP(CSS_PROP_BORDER_COLLAPSE, border_collapse)
			CP(CSS_PROP_CAPTION_SIDE, caption_bottom)
			CP(CSS_PROP_TABLE_LAYOUT, table_layout_fixed)
		case CSS_PROP_BORDER_SPACING:
			to.border_spacing_h = from.border_spacing_h;
			to.border_spacing_v = from.border_spacing_v;
			return;
			CP(CSS_PROP_CURSOR, cursor)
			CP(CSS_PROP_POINTER_EVENTS, pointer_events)
			CP(CSS_PROP_USER_SELECT, user_select)
			CP(CSS_PROP_INTERPOLATE_SIZE, interpolate_size_keywords)
			CP(CSS_PROP_FIELD_SIZING, field_sizing_content)
			CP(CSS_PROP_TOUCH_ACTION, touch_action)
			CP(CSS_PROP__GODOT_TEXT_RENDERING, text_rendering)
			CP(CSS_PROP_IMAGE_RENDERING, image_rendering)
			CP(CSS_PROP_FILL, fill)
			CP(CSS_PROP_STROKE, stroke)
			CP(CSS_PROP_STROKE_WIDTH, stroke_width)
			CP(CSS_PROP_FILL_OPACITY, fill_opacity)
			CP(CSS_PROP_STROKE_OPACITY, stroke_opacity)
			CP(CSS_PROP_STROKE_LINECAP, stroke_linecap)
			CP(CSS_PROP_STROKE_LINEJOIN, stroke_linejoin)
			CP(CSS_PROP_STROKE_MITERLIMIT, stroke_miterlimit)
			CP(CSS_PROP_STROKE_DASHARRAY, stroke_dasharray)
			CP(CSS_PROP_STROKE_DASHOFFSET, stroke_dashoffset)
			CP(CSS_PROP_FILL_RULE, fill_rule)
			CP(CSS_PROP_CLIP_RULE, clip_rule)
			CP(CSS_PROP_FORCED_COLOR_ADJUST, forced_color_adjust)
			CP(CSS_PROP_FONT_VARIATION_SETTINGS, font_variation_settings)
			CP(CSS_PROP_TEXT_WRAP_STYLE, text_wrap_style)
			CP(CSS_PROP_HYPHENS, hyphens)
			CP(CSS_PROP_HYPHENATE_CHARACTER, hyphenate_character)
		case CSS_PROP_QUOTES:
			to.quotes_mode = from.quotes_mode;
			to.quotes = from.quotes;
			return;
		case CSS_PROP_HYPHENATE_LIMIT_CHARS:
			to.hyphenate_limit_word = from.hyphenate_limit_word;
			to.hyphenate_limit_before = from.hyphenate_limit_before;
			to.hyphenate_limit_after = from.hyphenate_limit_after;
			return;
		case CSS_PROP_FONT_VARIANT_CAPS:
			to.font_variant.caps = from.font_variant.caps;
			return;
		case CSS_PROP_FONT_VARIANT_POSITION:
			to.font_variant.position = from.font_variant.position;
			return;
		case CSS_PROP_FONT_VARIANT_LIGATURES:
			to.font_variant.ligatures = from.font_variant.ligatures;
			return;
		case CSS_PROP_FONT_VARIANT_NUMERIC:
			to.font_variant.numeric = from.font_variant.numeric;
			return;
		case CSS_PROP_FONT_VARIANT_EAST_ASIAN:
			to.font_variant.east_asian = from.font_variant.east_asian;
			return;
			CP(CSS_PROP_TEXT_SHADOW, text_shadow)
			CP(CSS_PROP_TEXT_DECORATION_LINE, text_decoration_line)
		case CSS_PROP_TEXT_DECORATION_COLOR:
			to.text_decoration_color = from_initial ? to.color : from.text_decoration_color;
			return;
			CP(CSS_PROP_TEXT_DECORATION_STYLE, text_decoration_style)
			CP(CSS_PROP_TEXT_DECORATION_THICKNESS, text_decoration_thickness)
			CP(CSS_PROP_TEXT_OVERFLOW, text_overflow)
			CP(CSS_PROP_VERTICAL_ALIGN, vertical_align)
			CP(CSS_PROP_BACKGROUND_COLOR, background_color)
			CP(CSS_PROP_BOX_SHADOW, box_shadow)
			CP(CSS_PROP_TRANSFORM, transform)
			CP(CSS_PROP_FILTER, filter)
			CP(CSS_PROP_BACKDROP_FILTER, backdrop_filter)
			CP(CSS_PROP_MIX_BLEND_MODE, mix_blend_mode)
			CP(CSS_PROP_ISOLATION, isolation_isolate)
		case CSS_PROP_TRANSFORM_ORIGIN:
			to.transform_origin[0] = from.transform_origin[0];
			to.transform_origin[1] = from.transform_origin[1];
			to.transform_origin_z = from.transform_origin_z;
			return;
			CP(CSS_PROP_TRANSLATE, translate_property)
			CP(CSS_PROP_ROTATE, rotate_property)
			CP(CSS_PROP_SCALE, scale_property)
			CP(CSS_PROP_PERSPECTIVE, perspective)
		case CSS_PROP_PERSPECTIVE_ORIGIN:
			to.perspective_origin[0] = from.perspective_origin[0];
			to.perspective_origin[1] = from.perspective_origin[1];
			return;
			CP(CSS_PROP_TRANSFORM_STYLE, transform_style_preserve_3d)
			CP(CSS_PROP_BACKFACE_VISIBILITY, backface_hidden)
			CP(CSS_PROP_OBJECT_FIT, object_fit)
			RP(CSS_PROP_BORDER_IMAGE_SOURCE, border_image_source)
			RP(CSS_PROP_BORDER_IMAGE_SLICE, border_image_slice)
			RP(CSS_PROP_BORDER_IMAGE_WIDTH, border_image_width)
			RP(CSS_PROP_BORDER_IMAGE_OUTSET, border_image_outset)
		case CSS_PROP_BORDER_IMAGE_REPEAT:
			to.set_rare(&RareStyle::border_image_repeat_x, from.rare().border_image_repeat_x);
			to.set_rare(&RareStyle::border_image_repeat_y, from.rare().border_image_repeat_y);
			return;
			CP(CSS_PROP__GODOT_STYLEBOX, godot_stylebox)
			CP(CSS_PROP_BOX_DECORATION_BREAK, box_decoration_break)
			CP(CSS_PROP__GODOT_MATERIAL, godot_material)
			CP(CSS_PROP__GODOT_SHADER_PARAMS, godot_shader_params)
			CP(CSS_PROP__GODOT_MATERIAL_MARGIN, godot_material_margin)
			CP(CSS_PROP__WEBKIT_LINE_CLAMP, line_clamp)
			CP(CSS_PROP__WEBKIT_BOX_ORIENT, box_orient)
		case CSS_PROP_OBJECT_POSITION:
			to.object_position[0] = from.object_position[0];
			to.object_position[1] = from.object_position[1];
			return;
			CP(CSS_PROP_FLEX_DIRECTION, flex_direction)
			CP(CSS_PROP_FLEX_WRAP, flex_wrap)
			CP(CSS_PROP_FLEX_GROW, flex_grow)
			CP(CSS_PROP_FLEX_SHRINK, flex_shrink)
			CP(CSS_PROP_FLEX_BASIS, flex_basis)
			CP(CSS_PROP_ORDER, order)
			CP(CSS_PROP_JUSTIFY_CONTENT, justify_content)
			CP(CSS_PROP_ALIGN_CONTENT, align_content)
			CP(CSS_PROP_ALIGN_ITEMS, align_items)
			CP(CSS_PROP_ALIGN_SELF, align_self)
			CP(CSS_PROP_JUSTIFY_ITEMS, justify_items)
			CP(CSS_PROP_JUSTIFY_SELF, justify_self)
			CP(CSS_PROP_ROW_GAP, row_gap)
			CP(CSS_PROP_COLUMN_GAP, column_gap)
			CP(CSS_PROP_COLUMN_COUNT, column_count)
			CP(CSS_PROP_COLUMN_WIDTH, column_width)
			CP(CSS_PROP_COLUMN_FILL, column_fill)
			CP(CSS_PROP_COLUMN_HEIGHT, column_height)
			CP(CSS_PROP_COLUMN_WRAP, column_wrap)
			CP(CSS_PROP_COLUMN_RULE_BREAK, column_rule_break)
			CP(CSS_PROP_COLUMN_SPAN, column_span)
			CP(CSS_PROP_COLUMN_RULE_WIDTH, column_rule_width)
			CP(CSS_PROP_COLUMN_RULE_STYLE, column_rule_style)
		case CSS_PROP_COLUMN_RULE_COLOR:
			to.column_rule_color = from_initial ? to.color : from.column_rule_color;
			return;
			CP(CSS_PROP_BREAK_BEFORE, break_before)
			CP(CSS_PROP_BREAK_AFTER, break_after)
			CP(CSS_PROP_BREAK_INSIDE, break_inside)
			CP(CSS_PROP_ORPHANS, orphans)
			CP(CSS_PROP_WIDOWS, widows)
			CP(CSS_PROP_GRID_TEMPLATE_COLUMNS, grid_template_columns)
			CP(CSS_PROP_GRID_TEMPLATE_ROWS, grid_template_rows)
			CP(CSS_PROP_GRID_TEMPLATE_AREAS, grid_template_areas)
			CP(CSS_PROP_GRID_AUTO_COLUMNS, grid_auto_columns)
			CP(CSS_PROP_GRID_AUTO_ROWS, grid_auto_rows)
			CP(CSS_PROP_GRID_AUTO_FLOW, grid_auto_flow)
			CP(CSS_PROP_GRID_ROW_START, grid_row_start)
			CP(CSS_PROP_GRID_ROW_END, grid_row_end)
			CP(CSS_PROP_GRID_COLUMN_START, grid_column_start)
			CP(CSS_PROP_GRID_COLUMN_END, grid_column_end)
		case CSS_PROP_CONTENT:
			to.content_none = from.content_none;
			to.content_text = from.content_text;
			to.content_items = from.content_items;
			return;
			CP(CSS_PROP_COUNTER_RESET, counter_reset)
			CP(CSS_PROP_COUNTER_INCREMENT, counter_increment)
			CP(CSS_PROP_COUNTER_SET, counter_set)
		case CSS_PROP_CONTAINER_TYPE:
			to.container_type = from.container_type;
			to.container_anchored = from.container_anchored;
			return;
			CP(CSS_PROP_CONTAINER_NAME, container_names)
			CP(CSS_PROP_ANCHOR_NAME, anchor_names)
		case CSS_PROP_ANCHOR_SCOPE:
			to.anchor_scope_all = from.anchor_scope_all;
			to.anchor_scope_names = from.anchor_scope_names;
			return;
			CP(CSS_PROP_POSITION_AREA, position_area)
			CP(CSS_PROP_POSITION_TRY_FALLBACKS, position_try_fallbacks)
			CP(CSS_PROP_POSITION_TRY_ORDER, position_try_order)
			CP(CSS_PROP_POSITION_VISIBILITY, position_visibility)
		case CSS_PROP_POSITION_ANCHOR:
			to.position_anchor = from.position_anchor;
			to.position_anchor_none = from.position_anchor_none;
			to.position_anchor_auto = from.position_anchor_auto;
			return;
			CP(CSS_PROP_VIEW_TRANSITION_NAME, view_transition_name)
			CP(CSS_PROP_APPEARANCE, appearance)
			CP(CSS_PROP_RESIZE, resize)
		case CSS_PROP_ACCENT_COLOR:
			to.accent_auto = from.accent_auto;
			to.accent_color = from.accent_color;
			return;
		case CSS_PROP__GODOT_TYPEWRITER:
			to.typewriter_interval = from.typewriter_interval;
			to.typewriter_unit = from.typewriter_unit;
			return;
		case CSS_PROP__GODOT_SOUND_PITCH:
			to.sound_pitch_min = from.sound_pitch_min;
			to.sound_pitch_max = from.sound_pitch_max;
			return;
		case CSS_PROP_CARET_COLOR:
			to.caret_auto = from.caret_auto;
			to.caret_color = from.caret_color;
			return;
			CP(CSS_PROP_CONTENT_VISIBILITY, content_visibility)
			CP(CSS_PROP_CONTAIN, contain)
			CP(CSS_PROP_CONTAIN_INTRINSIC_WIDTH, contain_intrinsic[0])
			CP(CSS_PROP_CONTAIN_INTRINSIC_HEIGHT, contain_intrinsic[1])
			CP(CSS_PROP__GODOT_EDGE_COLOR, edge_color)
		case CSS_PROP_COLOR_SCHEME:
			to.color_scheme = from.color_scheme;
			to.scheme_dark = from.scheme_dark;
			return;
			CP(CSS_PROP__GODOT_FOCUS_WRAP, focus_wrap)
			CP(CSS_PROP__GODOT_LAYER, godot_layer)
			CP(CSS_PROP__GODOT_FOCUS_GROUP, focus_group)
		case CSS_PROP_WILL_CHANGE:
			to.set_rare(&RareStyle::will_change, from.rare().will_change);
			to.set_rare(&RareStyle::will_change_flags, from.rare().will_change_flags);
			return;
		case CSS_PROP_NAV_UP:
		case CSS_PROP_NAV_DOWN:
		case CSS_PROP_NAV_LEFT:
		case CSS_PROP_NAV_RIGHT: {
			NavTargets targets = to.rare().nav_target;
			targets.v[p - CSS_PROP_NAV_UP] = from.rare().nav_target.v[p - CSS_PROP_NAV_UP];
			to.set_rare(&RareStyle::nav_target, targets);
			return;
		}
			CP(CSS_PROP__GODOT_HOLD_DURATION, hold_duration)
			CP(CSS_PROP__GODOT_HAPTIC, haptic)
			CP(CSS_PROP__GODOT_SOUND_HOVER, sound[ComputedStyle::SOUND_HOVER])
			CP(CSS_PROP__GODOT_SOUND_PRESS, sound[ComputedStyle::SOUND_PRESS])
			CP(CSS_PROP__GODOT_SOUND_FOCUS, sound[ComputedStyle::SOUND_FOCUS])
			CP(CSS_PROP__GODOT_SOUND_OPEN, sound[ComputedStyle::SOUND_OPEN])
			CP(CSS_PROP__GODOT_SOUND_CLOSE, sound[ComputedStyle::SOUND_CLOSE])
			CP(CSS_PROP__GODOT_SOUND_CHANGE, sound[ComputedStyle::SOUND_CHANGE])
			CP(CSS_PROP__GODOT_SOUND_DRAG, sound[ComputedStyle::SOUND_DRAG])
			CP(CSS_PROP__GODOT_SOUND_DROP, sound[ComputedStyle::SOUND_DROP])
			CP(CSS_PROP__GODOT_SOUND_ERROR, sound[ComputedStyle::SOUND_ERROR])
			CP(CSS_PROP__GODOT_SOUND_TYPE, sound[ComputedStyle::SOUND_TYPE])
			CP(CSS_PROP__GODOT_TEXT_EFFECT, text_effect)
			CP(CSS_PROP__GODOT_TYPEWRITER_PAUSES, typewriter_pauses)
			CP(CSS_PROP__GODOT_TYPEWRITER_SPEED, typewriter_speed)
			CP(CSS_PROP__GODOT_SOUND_VOLUME, sound_volume)
			CP(CSS_PROP_SCROLL_BEHAVIOR, scroll_behavior)
			CP(CSS_PROP_SCROLL_SNAP_STOP, scroll_snap_stop)
			CP(CSS_PROP_SCROLLBAR_WIDTH, scrollbar_width)
			CP(CSS_PROP_SCROLLBAR_GUTTER, scrollbar_gutter)
			CP(CSS_PROP_SCROLL_TIMELINE_NAME, scroll_timeline_name)
			CP(CSS_PROP_SCROLL_TIMELINE_AXIS, scroll_timeline_axis)
			CP(CSS_PROP_VIEW_TIMELINE_NAME, view_timeline_name)
			CP(CSS_PROP_VIEW_TIMELINE_AXIS, view_timeline_axis)
			CP(CSS_PROP_TIMELINE_SCOPE, timeline_scope)
#undef CP
#undef RP
		default:
			break;
	}
	if (css_copy_masking_property(p, from, to) || css_copy_motion_property(p, from, to)) {
		return;
	}
	// List-valued properties: cycle the source list over the destination's layer count.
	auto layers = [&](auto setter) {
		if (to.background_layers.is_empty()) {
			to.background_layers.resize(1);
		}
		BackgroundLayer def;
		// An element with no image still carries what its background-* longhands say (background_layers_unpainted).
		const Vector<BackgroundLayer> &from_layers = from.background_layers.is_empty() ? from.background_layers_unpainted : from.background_layers;
		for (int i = 0; i < to.background_layers.size(); i++) {
			const BackgroundLayer &src = from_layers.is_empty() ? def : from_layers[i % from_layers.size()];
			setter(to.background_layers.write[i], src);
		}
	};
	switch (p) {
		case CSS_PROP_BACKGROUND_IMAGE:
			to.background_layers.clear();
			if (from.background_layers.is_empty()) {
				to.background_layers.resize(1);
			}
			for (const BackgroundLayer &l : from.background_layers) {
				BackgroundLayer n;
				n.image_kind = l.image_kind;
				n.url = l.url;
				n.gradient = l.gradient;
				to.background_layers.push_back(n);
			}
			to.background_written.copy(BackgroundWritten::IMAGE, from.background_written);
			return;
		case CSS_PROP_BACKGROUND_POSITION_X:
			layers([](BackgroundLayer &d, const BackgroundLayer &s) { d.position[0] = s.position[0]; });
			to.background_written.copy(BackgroundWritten::POSITION_X, from.background_written);
			return;
		case CSS_PROP_BACKGROUND_POSITION_Y:
			layers([](BackgroundLayer &d, const BackgroundLayer &s) { d.position[1] = s.position[1]; });
			to.background_written.copy(BackgroundWritten::POSITION_Y, from.background_written);
			return;
		case CSS_PROP_BACKGROUND_SIZE:
			layers([](BackgroundLayer &d, const BackgroundLayer &s) { d.size[0] = s.size[0]; d.size[1] = s.size[1]; d.size_keyword = s.size_keyword; });
			to.background_written.copy(BackgroundWritten::SIZE, from.background_written);
			return;
		case CSS_PROP_BACKGROUND_REPEAT:
			layers([](BackgroundLayer &d, const BackgroundLayer &s) { d.repeat_x = s.repeat_x; d.repeat_y = s.repeat_y; });
			to.background_written.copy(BackgroundWritten::REPEAT, from.background_written);
			return;
		case CSS_PROP_BACKGROUND_ORIGIN:
			layers([](BackgroundLayer &d, const BackgroundLayer &s) { d.origin = s.origin; });
			to.background_written.copy(BackgroundWritten::ORIGIN, from.background_written);
			return;
		case CSS_PROP_BACKGROUND_CLIP:
			layers([](BackgroundLayer &d, const BackgroundLayer &s) { d.clip = s.clip; });
			to.background_written.copy(BackgroundWritten::CLIP, from.background_written);
			return;
		case CSS_PROP_BACKGROUND_ATTACHMENT:
			layers([](BackgroundLayer &d, const BackgroundLayer &s) { d.attachment = s.attachment; });
			to.background_written.copy(BackgroundWritten::ATTACHMENT, from.background_written);
			return;
		case CSS_PROP_BACKGROUND_BLEND_MODE:
			layers([](BackgroundLayer &d, const BackgroundLayer &s) { d.blend_mode = s.blend_mode; });
			to.background_written.copy(BackgroundWritten::BLEND_MODE, from.background_written);
			return;
		default:
			break;
	}
	auto trans = [&](auto setter) {
		if (to.transitions.is_empty()) {
			to.transitions.resize(1);
			to.transitions.write[0].property = SNAME("all");
		}
		TransitionDef def;
		for (int i = 0; i < to.transitions.size(); i++) {
			const TransitionDef &src = from.transitions.is_empty() ? def : from.transitions[i % from.transitions.size()];
			setter(to.transitions.write[i], src);
		}
	};
	auto anims = [&](auto setter) {
		if (to.animations.is_empty()) {
			to.animations.resize(1);
		}
		AnimationDef def;
		for (int i = 0; i < to.animations.size(); i++) {
			const AnimationDef &src = from.animations.is_empty() ? def : from.animations[i % from.animations.size()];
			setter(to.animations.write[i], src);
		}
	};
	switch (p) {
		case CSS_PROP_TRANSITION_PROPERTY:
			to.transitions = from.transitions;
			if (to.transitions.is_empty() && from_initial) {
				// Initial is `all`; kept as an empty list until a duration makes it matter.
			}
			return;
		case CSS_PROP_TRANSITION_DURATION:
			trans([](TransitionDef &d, const TransitionDef &s) { d.duration = s.duration; });
			return;
		case CSS_PROP_TRANSITION_DELAY:
			trans([](TransitionDef &d, const TransitionDef &s) { d.delay = s.delay; });
			return;
		case CSS_PROP_TRANSITION_TIMING_FUNCTION:
			trans([](TransitionDef &d, const TransitionDef &s) { d.easing = s.easing; });
			return;
		case CSS_PROP_TRANSITION_BEHAVIOR:
			trans([](TransitionDef &d, const TransitionDef &s) { d.allow_discrete = s.allow_discrete; });
			return;
		case CSS_PROP_ANIMATION_NAME:
			to.animations = from.animations;
			return;
		case CSS_PROP_ANIMATION_DURATION:
			anims([](AnimationDef &d, const AnimationDef &s) { d.duration = s.duration; });
			return;
		case CSS_PROP_ANIMATION_DELAY:
			anims([](AnimationDef &d, const AnimationDef &s) { d.delay = s.delay; });
			return;
		case CSS_PROP_ANIMATION_ITERATION_COUNT:
			anims([](AnimationDef &d, const AnimationDef &s) { d.iteration_count = s.iteration_count; });
			return;
		case CSS_PROP_ANIMATION_DIRECTION:
			anims([](AnimationDef &d, const AnimationDef &s) { d.direction = s.direction; });
			return;
		case CSS_PROP_ANIMATION_FILL_MODE:
			anims([](AnimationDef &d, const AnimationDef &s) { d.fill_mode = s.fill_mode; });
			return;
		case CSS_PROP_ANIMATION_PLAY_STATE:
			anims([](AnimationDef &d, const AnimationDef &s) { d.paused = s.paused; });
			return;
		case CSS_PROP_ANIMATION_TIMING_FUNCTION:
			anims([](AnimationDef &d, const AnimationDef &s) { d.easing = s.easing; });
			return;
		case CSS_PROP_ANIMATION_TIMELINE:
			anims([](AnimationDef &d, const AnimationDef &s) { d.timeline = s.timeline; });
			return;
		case CSS_PROP_ANIMATION_RANGE_START:
			anims([](AnimationDef &d, const AnimationDef &s) { d.range_start = s.range_start; });
			return;
		case CSS_PROP_ANIMATION_RANGE_END:
			anims([](AnimationDef &d, const AnimationDef &s) { d.range_end = s.range_end; });
			return;
		default:
			break;
	}
}

// ---- Value parsing ----

namespace {

template <int N>
bool read_kw(TokenReader &r, const CssKeyword (&p_table)[N], int &r_out) {
	const CssToken *k = r.peek();
	if (!k || k->type != CSS_TOKEN_IDENT) {
		return false;
	}
	int i = css_find_keyword(k->value, p_table, N);
	if (i < 0) {
		return false;
	}
	r.next();
	r_out = p_table[i].value;
	return true;
}

template <int N>
bool kw_only(TokenReader &r, const CssKeyword (&p_table)[N], int &r_out) {
	return read_kw(r, p_table, r_out) && r.at_end();
}

// contain-intrinsic-width / -height: auto? [ none | <length [0,inf]> ]
bool parse_contain_intrinsic(TokenReader &r, const StyleContext &ctx, ContainIntrinsicSize &r_out) {
	ContainIntrinsicSize out;
	const CssToken *k = r.peek();
	if (k && k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "auto")) {
		r.next();
		out.is_auto = true;
		k = r.peek();
	}
	if (k && k->type == CSS_TOKEN_IDENT && css_ascii_eq(k->value, "none")) {
		r.next();
	} else {
		float px = 0.0f;
		if (!css_parse_length(r, ctx, px, true)) {
			return false;
		}
		out.px = px;
		out.none = false;
	}
	if (!r.at_end()) {
		return false;
	}
	r_out = out;
	return true;
}

bool parse_display(TokenReader &r, ComputedStyle &s) {
	s.display_webkit_box = false;
	s.display_grid_lanes = false;
	Vector<String> words;
	while (!r.at_end()) {
		const CssToken *k = r.next();
		if (k->type != CSS_TOKEN_IDENT || words.size() >= 3) {
			return false;
		}
		words.push_back(k->value.to_lower());
	}
	if (words.is_empty()) {
		return false;
	}
	if (words.size() == 1) {
		const String &w = words[0];
		int v = css_find_keyword(w, kw_display, sizeof(kw_display) / sizeof(kw_display[0]));
		if (v >= 0) {
			s.display = (Display)kw_display[v].value;
			return true;
		}
		if (w == "grid-lanes" || w == "inline-grid-lanes") {
			s.display = w == "grid-lanes" ? DISPLAY_GRID : DISPLAY_INLINE_GRID;
			s.display_grid_lanes = true;
			return true;
		}
		if (w == "-webkit-box") {
			s.display = DISPLAY_BLOCK;
			s.display_webkit_box = true;
			return true;
		}
		if (w == "-webkit-inline-box") {
			s.display = DISPLAY_INLINE_BLOCK;
			s.display_webkit_box = true;
			return true;
		}
		if (w == "block" || w == "inline") {
			return false; // Handled above.
		}
		return false;
	}
	bool outer_block = true, have_outer = false, list_item = false;
	String inner = "flow";
	bool have_inner = false;
	for (const String &w : words) {
		if (w == "block" || w == "inline" || w == "run-in") {
			if (have_outer) {
				return false;
			}
			outer_block = w != "inline";
			have_outer = true;
		} else if (w == "flow" || w == "flow-root" || w == "flex" || w == "grid" || w == "table") {
			if (have_inner) {
				return false;
			}
			inner = w;
			have_inner = true;
		} else if (w == "list-item") {
			list_item = true;
		} else {
			return false;
		}
	}
	if (list_item) {
		if (inner != "flow" && inner != "flow-root") {
			return false;
		}
		s.display = DISPLAY_LIST_ITEM;
	} else if (inner == "flow") {
		s.display = outer_block ? DISPLAY_BLOCK : DISPLAY_INLINE;
	} else if (inner == "flow-root") {
		s.display = outer_block ? DISPLAY_FLOW_ROOT : DISPLAY_INLINE_BLOCK;
	} else if (inner == "flex") {
		s.display = outer_block ? DISPLAY_FLEX : DISPLAY_INLINE_FLEX;
	} else if (inner == "grid") {
		s.display = outer_block ? DISPLAY_GRID : DISPLAY_INLINE_GRID;
	} else {
		s.display = outer_block ? DISPLAY_TABLE : DISPLAY_INLINE_TABLE;
	}
	return true;
}

bool parse_border_width(TokenReader &r, const StyleContext &ctx, float &r_out) {
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_IDENT) {
		if (css_ascii_eq(k->value, "thin")) {
			r_out = 1.0f;
		} else if (css_ascii_eq(k->value, "medium")) {
			r_out = 3.0f;
		} else if (css_ascii_eq(k->value, "thick")) {
			r_out = 5.0f;
		} else {
			return false;
		}
		r.next();
		return true;
	}
	return css_parse_length(r, ctx, r_out, true);
}

bool parse_font_family(TokenReader &r, Vector<String> &r_out) {
	r_out.clear();
	TokenReader part;
	while (r.split_comma(part)) {
		const CssToken *first = part.peek();
		if (!first) {
			return false;
		}
		if (first->type == CSS_TOKEN_STRING) {
			part.next();
			if (!part.at_end()) {
				return false;
			}
			r_out.push_back(first->value);
			continue;
		}
		String name;
		int count = 0;
		while (!part.at_end()) {
			const CssToken *k = part.next();
			if (k->type != CSS_TOKEN_IDENT) {
				return false;
			}
			name += (count > 0 ? " " : "") + k->value;
			count++;
		}
		if (count == 1 && css_find_keyword(name, kw_generic_families, sizeof(kw_generic_families) / sizeof(kw_generic_families[0])) >= 0) {
			name = name.to_lower();
		}
		r_out.push_back(name);
	}
	return !r_out.is_empty();
}

// counter(<name> [, <style>]) and counters(<name>, <string> [, <style>]); the reader is at the function.
bool parse_counter_function(TokenReader &r, ContentItem &r_item) {
	const CssToken *fn = r.peek();
	const bool plural = css_ascii_eq(fn->value, "counters");
	TokenReader inner;
	if (!r.enter_block(inner)) {
		return false;
	}
	const CssToken *name = inner.next();
	if (!name || name->type != CSS_TOKEN_IDENT || css_ascii_eq(name->value, "none")) {
		return false;
	}
	r_item.kind = plural ? ContentItem::COUNTERS : ContentItem::COUNTER;
	r_item.name = StringName(name->value);
	if (plural) {
		const CssToken *comma = inner.next();
		const CssToken *sep = inner.next();
		if (!comma || comma->type != CSS_TOKEN_COMMA || !sep || sep->type != CSS_TOKEN_STRING) {
			return false;
		}
		r_item.text = sep->value;
	}
	if (!inner.at_end()) {
		const CssToken *comma = inner.next();
		uint8_t kind = 0;
		String ref;
		if (!comma || comma->type != CSS_TOKEN_COMMA || !css_parse_counter_style_ref(inner, false, kind, ref)) {
			return false;
		}
		r_item.style = kind;
		r_item.style_ref = ref;
	}
	return inner.at_end();
}

bool is_css_wide_keyword(const String &p_lower) {
	return p_lower == "inherit" || p_lower == "initial" || p_lower == "unset" || p_lower == "revert" || p_lower == "revert-layer";
}

bool parse_content(TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	if (r.accept_ident("none") || r.accept_ident("normal")) {
		s.content_none = true;
		s.content_text = String();
		s.content_items.clear();
		return r.at_end();
	}
	String text;
	Vector<ContentItem> items;
	bool counters = false;
	bool any = false;
	auto add_text = [&](const String &p_text) {
		text += p_text;
		if (!items.is_empty() && items[items.size() - 1].kind == ContentItem::TEXT) {
			items.write[items.size() - 1].text += p_text;
		} else {
			ContentItem it;
			it.text = p_text;
			items.push_back(it);
		}
	};
	while (!r.at_end()) {
		const CssToken *k = r.peek();
		if (k->type == CSS_TOKEN_STRING) {
			add_text(k->value);
			r.next();
		} else if (k->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k->value, "attr")) {
			TokenReader inner;
			r.enter_block(inner);
			const CssToken *n = inner.next();
			if (!n || n->type != CSS_TOKEN_IDENT) {
				return false;
			}
			if (ctx.dom && ctx.node != INVALID_NODE) {
				const String *v = ctx.dom->get_attribute(ctx.node, StringName(n->value.to_lower()));
				if (v) {
					add_text(*v);
				}
			}
		} else if (k->type == CSS_TOKEN_FUNCTION && (css_ascii_eq(k->value, "counter") || css_ascii_eq(k->value, "counters"))) {
			ContentItem it;
			if (!parse_counter_function(r, it)) {
				return false;
			}
			items.push_back(it);
			counters = true;
		} else if (k->type == CSS_TOKEN_IDENT) {
			// The marks depend on the depth of nesting in the document and on `quotes`: kept as pieces, worked out when the boxes are built.
			ContentItem it;
			if (css_ascii_eq(k->value, "open-quote")) {
				it.kind = ContentItem::OPEN_QUOTE;
			} else if (css_ascii_eq(k->value, "close-quote")) {
				it.kind = ContentItem::CLOSE_QUOTE;
			} else if (css_ascii_eq(k->value, "no-open-quote")) {
				it.kind = ContentItem::NO_OPEN_QUOTE;
			} else if (css_ascii_eq(k->value, "no-close-quote")) {
				it.kind = ContentItem::NO_CLOSE_QUOTE;
			} else {
				return false;
			}
			items.push_back(it);
			counters = true;
			r.next();
		} else if (k->type == CSS_TOKEN_URL || (k->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k->value, "url"))) {
			String u;
			if (!css_parse_url(r, ctx, u)) {
				return false;
			}
			ContentItem it;
			it.kind = ContentItem::IMAGE;
			it.text = u;
			items.push_back(it);
			counters = true; // the pieces are kept: an image is not text
		} else if (k->type == CSS_TOKEN_FUNCTION && (css_ascii_eq(k->value, "image-set") || css_ascii_eq(k->value, "-webkit-image-set"))) {
			ContentItem it;
			it.kind = ContentItem::IMAGE;
			if (!css_parse_image_set(r, ctx, it.text, it.resolution)) {
				return false;
			}
			items.push_back(it);
			counters = true;
		} else if (k->type == CSS_TOKEN_FUNCTION && k->value.to_lower().ends_with("gradient")) {
			ContentItem it;
			it.kind = ContentItem::IMAGE;
			if (!css_parse_image(r, ctx, it.gradient) || it.gradient.image_kind != BackgroundLayer::IMAGE_GRADIENT) {
				return false;
			}
			items.push_back(it);
			counters = true;
		} else if (k->type == CSS_TOKEN_DELIM && k->value == "/") {
			// Alt text: "content: url(x) / 'alt'"; drop the rest.
			break;
		} else {
			return false;
		}
		any = true;
	}
	if (!any) {
		return false;
	}
	s.content_none = false;
	s.content_text = text;
	s.content_items = counters ? items : Vector<ContentItem>();
	return true;
}

// counter-reset, counter-increment and counter-set: `none` or one or more <counter-name> <integer>? pairs.
bool parse_counter_ops(TokenReader &r, const StyleContext &ctx, int p_default, Vector<CounterOp> &r_out, bool p_allow_reversed = false) {
	r_out.clear();
	if (r.accept_ident("none")) {
		return r.at_end();
	}
	Vector<CounterOp> ops;
	while (!r.at_end()) {
		const CssToken *name = r.peek();
		bool reversed = false;
		TokenReader inner;
		if (p_allow_reversed && name->type == CSS_TOKEN_FUNCTION && css_ascii_eq(name->value, "reversed")) {
			// reversed(<counter-name>): a counter that counts down.
			if (!r.enter_block(inner)) {
				return false;
			}
			name = inner.next();
			if (!name || !inner.at_end()) {
				return false;
			}
			reversed = true;
		}
		if (name->type != CSS_TOKEN_IDENT || css_ascii_eq(name->value, "none") || css_ascii_eq(name->value, "inherit") || css_ascii_eq(name->value, "initial") || css_ascii_eq(name->value, "unset") || css_ascii_eq(name->value, "default")) {
			return false;
		}
		if (!reversed) {
			r.next();
		}
		CounterOp op;
		op.name = StringName(name->value);
		op.value = p_default;
		op.reversed = reversed;
		const CssToken *next = r.peek();
		if (next && (next->type == CSS_TOKEN_NUMBER || (next->type == CSS_TOKEN_FUNCTION && !(p_allow_reversed && css_ascii_eq(next->value, "reversed"))))) {
			int v = 0;
			if (!css_parse_integer(r, ctx, v)) {
				return false;
			}
			op.value = v;
		} else if (reversed) {
			op.has_value = false;
		}
		ops.push_back(op);
	}
	if (ops.is_empty()) {
		return false;
	}
	r_out = ops;
	return true;
}

// <bg-position> component for background-position-x/y.
bool parse_bg_position_axis(TokenReader &r, const StyleContext &ctx, bool p_x, Length &r_out) {
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_IDENT) {
		const char *near_side = p_x ? "left" : "top";
		const char *far_ = p_x ? "right" : "bottom";
		float base = 0.0f;
		bool is_far = false;
		if (css_ascii_eq(k->value, near_side)) {
			base = 0;
		} else if (css_ascii_eq(k->value, far_)) {
			base = 100;
			is_far = true;
		} else if (css_ascii_eq(k->value, "center")) {
			base = 50;
		} else {
			return false;
		}
		r.next();
		r_out = Length::make_percent(base);
		Length off;
		TokenReader save = r;
		if (base != 50 && css_parse_length_percentage(r, ctx, off)) {
			if (off.calc.is_valid()) {
				return false;
			}
			if (is_far) {
				r_out.px = -off.px;
				r_out.percent = 100.0f - off.percent;
			} else {
				r_out = off;
			}
		} else {
			r = save;
		}
		return true;
	}
	return css_parse_length_percentage(r, ctx, r_out);
}

void ensure_layers(ComputedStyle &s) {
	if (s.background_layers.is_empty()) {
		s.background_layers.resize(1);
	}
}
void ensure_transitions(ComputedStyle &s) {
	if (s.transitions.is_empty()) {
		s.transitions.resize(1);
		s.transitions.write[0].property = SNAME("all");
	}
}
void ensure_animations(ComputedStyle &s) {
	if (s.animations.is_empty()) {
		s.animations.resize(1);
	}
}

// Parses a comma-separated list with one lambda per item; stores the items in r_items. Fails on an empty item.
template <typename T, typename F>
bool parse_list(TokenReader &r, Vector<T> &r_items, F p_item) {
	r_items.clear();
	TokenReader part;
	while (r.split_comma(part)) {
		T item;
		if (!p_item(part, item) || !part.at_end()) {
			return false;
		}
		r_items.push_back(item);
	}
	return !r_items.is_empty();
}

// font-variant-ligatures, -numeric and -east-asian: `normal` or a set of keywords, at most one of each group.
bool parse_flag_set(TokenReader &r, const CssFlagKeyword *p_table, int p_count, bool p_ligatures, uint16_t &r_out) {
	r_out = 0;
	if (r.accept_ident("normal")) {
		return r.at_end();
	}
	if (r.at_end()) {
		return false;
	}
	while (!r.at_end()) {
		const CssToken *k = r.next();
		if (k->type != CSS_TOKEN_IDENT) {
			return false;
		}
		int found = -1;
		for (int i = 0; i < p_count; i++) {
			if (css_ascii_eq(k->value, p_table[i].name)) {
				found = i;
				break;
			}
		}
		if (found < 0) {
			return false;
		}
		const CssFlagKeyword &f = p_table[found];
		if ((r_out & f.group) || (p_ligatures && ((f.bit == LIG_NONE && r_out != 0) || (r_out & LIG_NONE)))) {
			return false;
		}
		r_out |= f.bit;
	}
	return true;
}

// font-variation-settings: `normal` or a list of "tag" number pairs; kept as the canonical text.
bool parse_variation_settings(TokenReader &r, const StyleContext &ctx, String &r_out) {
	r_out = String();
	if (r.accept_ident("normal")) {
		return r.at_end();
	}
	TokenReader part;
	bool any = false;
	while (r.split_comma(part)) {
		const CssToken *tag = part.next();
		if (!tag || tag->type != CSS_TOKEN_STRING || tag->value.length() != 4) {
			return false;
		}
		double d = 0.0;
		if (!css_parse_number(part, ctx, d) || !part.at_end()) {
			return false;
		}
		r_out += String(any ? ", " : "") + "\"" + tag->value + "\" " + css_format_number(d);
		any = true;
	}
	return any;
}

// <number [0,inf]> | <percentage [0,inf]> for border-image-slice: a number is px of the image, kept in Length::px.
bool parse_bi_slice(TokenReader &r, BorderImageSlice &r_out) {
	r_out = BorderImageSlice();
	Length v[4];
	int count = 0;
	bool fill = false;
	while (!r.at_end()) {
		if (r.accept_ident("fill")) {
			if (fill) {
				return false;
			}
			fill = true;
			continue;
		}
		const CssToken *k = r.next();
		if (count >= 4 || k->number < 0.0) {
			return false;
		}
		if (k->type == CSS_TOKEN_NUMBER) {
			v[count++] = Length::make_px((float)k->number);
		} else if (k->type == CSS_TOKEN_PERCENTAGE) {
			v[count++] = Length::make_percent((float)k->number);
		} else {
			return false;
		}
	}
	if (count == 0) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		// 1 value: all; 2: top/bottom, left/right; 3: top, left/right, bottom; 4: as given.
		static const int map[4][4] = { { 0, 0, 0, 0 }, { 0, 1, 0, 1 }, { 0, 1, 2, 1 }, { 0, 1, 2, 3 } };
		r_out.value[i] = v[map[count - 1][i]];
	}
	r_out.fill = fill;
	return true;
}

// border-image-width (auto allowed, percentages allowed) and border-image-outset (numbers and lengths).
bool parse_bi_edges(TokenReader &r, const StyleContext &ctx, bool p_width, BorderImageEdges &r_out) {
	BorderImageEdge v[4];
	int count = 0;
	while (!r.at_end()) {
		if (count >= 4) {
			return false;
		}
		BorderImageEdge e;
		const CssToken *k = r.peek();
		if (p_width && r.accept_ident("auto")) {
			e.kind = BorderImageEdge::AUTO;
		} else if (k->type == CSS_TOKEN_NUMBER) {
			if (k->number < 0.0) {
				return false;
			}
			e.kind = BorderImageEdge::NUMBER;
			e.number = (float)k->number;
			r.next();
		} else {
			e.kind = BorderImageEdge::LENGTH;
			if (!css_parse_length_percentage(r, ctx, e.length, LP_NON_NEGATIVE | (p_width ? 0u : (uint32_t)LP_NO_PERCENT))) {
				return false;
			}
		}
		v[count++] = e;
	}
	if (count == 0) {
		return false;
	}
	static const int map[4][4] = { { 0, 0, 0, 0 }, { 0, 1, 0, 1 }, { 0, 1, 2, 1 }, { 0, 1, 2, 3 } };
	for (int i = 0; i < 4; i++) {
		r_out.side[i] = v[map[count - 1][i]];
	}
	return true;
}

// -godot-sound-*: none, a url() (res://, uid://, user://), or a name from the sound theme (an identifier or a string).
bool parse_sound_ref(TokenReader &r, const StyleContext &ctx, StringName &r_out) {
	r_out = StringName();
	if (r.accept_ident("none")) {
		return r.at_end();
	}
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	if (k->type == CSS_TOKEN_IDENT || k->type == CSS_TOKEN_STRING) {
		const String name = k->value;
		r.next();
		if (!r.at_end() || name.is_empty()) {
			return false;
		}
		r_out = StringName(name);
		return true;
	}
	String url;
	if (!css_parse_url(r, ctx, url) || !r.at_end() || url.is_empty()) {
		return false;
	}
	r_out = StringName(url);
	return true;
}

// -godot-stylebox / -godot-material: none or url().
bool parse_url_or_none(TokenReader &r, const StyleContext &ctx, String &r_out) {
	r_out = String();
	if (r.accept_ident("none")) {
		return r.at_end();
	}
	return css_parse_url(r, ctx, r_out) && r.at_end();
}

// -godot-shader-params: none, or `name value` pairs separated by commas (css_parse_shader_param has the grammar of a value).
bool parse_shader_params(TokenReader &r, const StyleContext &ctx, Vector<ShaderParam> &r_out) {
	r_out.clear();
	if (r.accept_ident("none")) {
		return r.at_end();
	}
	TokenReader part;
	while (r.split_comma(part)) {
		ShaderParam sp;
		if (!css_parse_shader_param(part, ctx, sp)) {
			return false;
		}
		// A later declaration of the same uniform wins.
		bool replaced = false;
		for (int i = 0; i < r_out.size(); i++) {
			if (r_out[i].name == sp.name) {
				r_out.write[i] = sp;
				replaced = true;
			}
		}
		if (!replaced) {
			r_out.push_back(sp);
		}
	}
	return !r_out.is_empty();
}

// animation-timeline: auto | none | <dashed-ident> | scroll([<scroller> || <axis>]) | view([<axis> || <inset>]).
bool parse_timeline_ref(TokenReader &r, const StyleContext &ctx, TimelineRef &r_out) {
	const CssToken *k = r.peek();
	if (!k) {
		return false;
	}
	r_out = TimelineRef();
	if (k->type == CSS_TOKEN_IDENT) {
		if (css_ascii_eq(k->value, "auto")) {
			r.next();
			r_out.kind = TimelineRef::AUTO;
			return true;
		}
		if (css_ascii_eq(k->value, "none")) {
			r.next();
			r_out.kind = TimelineRef::NONE;
			return true;
		}
		if (k->value.begins_with("--")) {
			r.next();
			r_out.kind = TimelineRef::NAMED;
			r_out.name = StringName(k->value);
			return true;
		}
		return false;
	}
	if (k->type != CSS_TOKEN_FUNCTION) {
		return false;
	}
	const bool is_scroll = css_ascii_eq(k->value, "scroll");
	if (!is_scroll && !css_ascii_eq(k->value, "view")) {
		return false;
	}
	TokenReader inner;
	if (!r.enter_block(inner)) {
		return false;
	}
	r_out.kind = is_scroll ? TimelineRef::SCROLL : TimelineRef::VIEW;
	bool have_scroller = false, have_axis = false, have_inset = false;
	while (!inner.at_end()) {
		int val = 0;
		if (is_scroll && !have_scroller && read_kw(inner, kw_timeline_scroller, val)) {
			r_out.scroller = (uint8_t)val;
			have_scroller = true;
		} else if (!have_axis && read_kw(inner, kw_timeline_axis, val)) {
			r_out.axis = (uint8_t)val;
			have_axis = true;
		} else if (!is_scroll && !have_inset) {
			for (int i = 0; i < 2; i++) {
				if (inner.at_end()) {
					break;
				}
				if (inner.accept_ident("auto")) {
					r_out.inset[i] = Length::make(Length::AUTO);
				} else if (!css_parse_length_percentage(inner, ctx, r_out.inset[i])) {
					return false;
				}
				if (i == 0) {
					r_out.inset[1] = r_out.inset[0];
				}
			}
			have_inset = true;
		} else {
			return false;
		}
	}
	return true;
}

// animation-range-start / -end: normal | <length-percentage> | <range-name> <length-percentage>?
bool parse_range_point(TokenReader &r, const StyleContext &ctx, RangePoint &r_out) {
	r_out = RangePoint();
	int val = 0;
	if (read_kw(r, kw_range_name, val)) {
		r_out.name = (RangePoint::Name)val;
		if (r_out.name == RangePoint::NORMAL) {
			return r.at_end();
		}
		if (r.at_end()) {
			return true;
		}
	}
	return css_parse_length_percentage(r, ctx, r_out.offset) && r.at_end();
}

const float FONT_SIZE_TABLE[8] = { 9, 10, 13, 16, 18, 24, 32, 48 };

} // namespace

namespace {

// The longhands that take a unitless length in quirks mode (what Chrome 159 accepts; the logical forms and the others do not).
bool quirks_takes_unitless_length(CssProp p) {
	switch (p) {
		case CSS_PROP_WIDTH:
		case CSS_PROP_HEIGHT:
		case CSS_PROP_MIN_WIDTH:
		case CSS_PROP_MIN_HEIGHT:
		case CSS_PROP_MAX_WIDTH:
		case CSS_PROP_MAX_HEIGHT:
		case CSS_PROP_FONT_SIZE:
		case CSS_PROP_TEXT_INDENT:
		case CSS_PROP_LETTER_SPACING:
		case CSS_PROP_WORD_SPACING:
		case CSS_PROP_BORDER_SPACING:
		case CSS_PROP_VERTICAL_ALIGN:
			return true;
		default:
			return (p >= CSS_PROP_TOP && p <= CSS_PROP_LEFT) || (p >= CSS_PROP_MARGIN_TOP && p <= CSS_PROP_MARGIN_LEFT) || (p >= CSS_PROP_PADDING_TOP && p <= CSS_PROP_PADDING_LEFT) || (p >= CSS_PROP_BORDER_TOP_WIDTH && p <= CSS_PROP_BORDER_LEFT_WIDTH);
	}
}

bool quirks_takes_hashless_color(CssProp p) {
	return p == CSS_PROP_COLOR || p == CSS_PROP_BACKGROUND_COLOR || (p >= CSS_PROP_BORDER_TOP_COLOR && p <= CSS_PROP_BORDER_LEFT_COLOR);
}

// A hex colour written without its `#`, as Blink reads one in quirks mode: an identifier of 3 or 6 hex digits, or a number or
// dimension whose integer part and unit spell up to 6 (zero padded on the left: `123` is #000123). False when the value is
// anything else.
bool quirks_hashless_color(const CssToken *p_tokens, int p_count, CssToken &r_hash) {
	int first = 0;
	int last = p_count;
	while (first < last && p_tokens[first].type == CSS_TOKEN_WHITESPACE) {
		first++;
	}
	while (last > first && (p_tokens[last - 1].type == CSS_TOKEN_WHITESPACE || p_tokens[last - 1].type == CSS_TOKEN_EOF)) {
		last--;
	}
	if (last - first != 1) {
		return false;
	}
	const CssToken &t = p_tokens[first];
	String digits;
	switch (t.type) {
		case CSS_TOKEN_IDENT:
			digits = t.value;
			if (digits.length() != 3 && digits.length() != 6) {
				return false;
			}
			break;
		case CSS_TOKEN_NUMBER:
		case CSS_TOKEN_DIMENSION:
			if (!t.number_is_integer || t.number < 0.0 || t.number >= 1000000.0) {
				return false;
			}
			digits = itos((int64_t)t.number) + (t.type == CSS_TOKEN_DIMENSION ? t.value : String());
			if (digits.length() > 6) {
				return false;
			}
			while (digits.length() < 6) {
				digits = "0" + digits;
			}
			break;
		default:
			return false;
	}
	for (int i = 0; i < digits.length(); i++) {
		if (!is_hex_digit(digits[i])) {
			return false;
		}
	}
	r_hash = CssToken();
	r_hash.type = CSS_TOKEN_HASH;
	r_hash.value = digits;
	return true;
}

bool css_apply_longhand_impl(CssProp p, const CssToken *p_tokens, int p_count, const StyleContext &ctx);

} // namespace

static SafeNumeric<uint64_t> longhand_parses;

uint64_t css_longhand_parse_count() {
	return longhand_parses.get();
}

bool css_apply_longhand(CssProp p, const CssToken *p_tokens, int p_count, const StyleContext &ctx) {
	longhand_parses.increment();
	if (ctx.quirks && !css_is_logical(p)) {
		if (quirks_takes_unitless_length(p)) {
			bool any = false;
			int depth = 0;
			for (int i = 0; i < p_count && !any; i++) {
				const CssTokenType ty = p_tokens[i].type;
				if (ty == CSS_TOKEN_FUNCTION || ty == CSS_TOKEN_OPEN_PAREN) {
					depth++;
				} else if (ty == CSS_TOKEN_CLOSE_PAREN) {
					depth--;
				} else if (ty == CSS_TOKEN_NUMBER && depth == 0 && p_tokens[i].number != 0.0) {
					any = true;
				}
			}
			if (any) {
				// Each bare number outside a function is a length in px.
				LocalVector<CssToken> fixed;
				depth = 0;
				for (int i = 0; i < p_count; i++) {
					CssToken t = p_tokens[i];
					if (t.type == CSS_TOKEN_FUNCTION || t.type == CSS_TOKEN_OPEN_PAREN) {
						depth++;
					} else if (t.type == CSS_TOKEN_CLOSE_PAREN) {
						depth--;
					} else if (t.type == CSS_TOKEN_NUMBER && depth == 0 && t.number != 0.0) {
						t.type = CSS_TOKEN_DIMENSION;
						t.value = "px";
					}
					fixed.push_back(t);
				}
				return css_apply_longhand_impl(p, fixed.ptr(), (int)fixed.size(), ctx);
			}
		} else if (quirks_takes_hashless_color(p)) {
			if (css_apply_longhand_impl(p, p_tokens, p_count, ctx)) {
				return true;
			}
			CssToken hash;
			return quirks_hashless_color(p_tokens, p_count, hash) && css_apply_longhand_impl(p, &hash, 1, ctx);
		}
	}
	return css_apply_longhand_impl(p, p_tokens, p_count, ctx);
}

namespace {

// ---- Values that mean the same for every element (css_value_is_context_free()) ----

// Properties whose value is read against the parent, the direction or what else the element's style says: never typed ahead of time.
bool property_reads_context(CssProp p) {
	switch (p) {
		case CSS_PROP_FONT_SIZE: // em, %, larger, smaller, the keyword sizes and the text scale
		case CSS_PROP_FONT_WEIGHT: // bolder, lighter
		case CSS_PROP_TEXT_ALIGN: // match-parent, start and end against the parent's direction
		case CSS_PROP_FLOAT: // inline-start and inline-end against the parent's direction
		case CSS_PROP_CLEAR:
		case CSS_PROP_DIRECTION: // the cascade reads it back to resolve the logical properties
		case CSS_PROP_WRITING_MODE:
		case CSS_PROP_COLOR_SCHEME: // against the user's preference
		case CSS_PROP_CONTENT: // attr(), counters, quotes
		case CSS_PROP_COUNTER_RESET:
		case CSS_PROP_COUNTER_INCREMENT:
		case CSS_PROP_COUNTER_SET:
		case CSS_PROP_QUOTES:
		case CSS_PROP_ACCENT_COLOR: // a control's own colour
		case CSS_PROP_WORD_BREAK: // break-word sets overflow-wrap too
			return true;
		default:
			return false;
	}
}

bool ident_reads_context(const String &p_ident) {
	static const char *names[] = {
		"currentcolor", "from", "inherit", "initial", "unset", "revert", "revert-layer",
		"-godot-accent", "-godot-accent-text", "accentcolor", "accentcolortext", "-webkit-link", "-webkit-activelink"
	};
	for (const char *n : names) {
		if (css_ascii_eq(p_ident, n)) {
			return true;
		}
	}
	Color ignore;
	return css_dark_system_color(p_ident, ignore); // canvas, canvastext, buttonface ... : another colour under a dark scheme
}

bool unit_is_absolute(const String &p_unit) {
	static const char *units[] = { "px", "cm", "mm", "q", "in", "pt", "pc", "deg", "grad", "rad", "turn", "s", "ms", "hz", "khz", "fr", "dpi", "dpcm", "dppx", "x" };
	for (const char *u : units) {
		if (css_ascii_eq(p_unit, u)) {
			return true;
		}
	}
	return false;
}

bool function_is_context_free(const String &p_name) {
	static const char *names[] = {
		"rgb", "rgba", "hsl", "hsla", "hwb", "lab", "lch", "oklab", "oklch", "color-mix",
		"calc", "min", "max", "clamp",
		"linear-gradient", "radial-gradient", "conic-gradient", "repeating-linear-gradient", "repeating-radial-gradient", "repeating-conic-gradient",
		"translate", "translatex", "translatey", "translatez", "translate3d", "scale", "scalex", "scaley", "scalez", "scale3d", "rotate", "rotatex", "rotatey", "rotatez", "rotate3d",
		"skew", "skewx", "skewy", "matrix", "matrix3d", "perspective",
		"blur", "brightness", "contrast", "grayscale", "hue-rotate", "invert", "opacity", "saturate", "sepia",
		"cubic-bezier", "steps", "linear",
		"repeat", "minmax", "fit-content",
		"inset", "circle", "ellipse", "polygon", "rect", "xywh"
	};
	for (const char *n : names) {
		if (css_ascii_eq(p_name, n)) {
			return true;
		}
	}
	return false;
}

bool function_is_colour(const String &p_name) {
	static const char *names[] = { "rgb", "rgba", "hsl", "hsla", "hwb", "lab", "lch", "oklab", "oklch", "color-mix" };
	for (const char *n : names) {
		if (css_ascii_eq(p_name, n)) {
			return true;
		}
	}
	return false;
}

} // namespace

bool css_value_is_context_free(CssProp p_prop, const CssToken *p_tokens, int p_count) {
	if (p_prop >= CSS_PROP_LONGHAND_COUNT || css_is_logical(p_prop) || property_reads_context(p_prop) || p_count <= 0) {
		return false;
	}
	{
		// The lists of transitions and animations are one list each, filled in by several properties that each write one field of the same
		// entries (and the first of them makes the list): they are applied in an order and copying one longhand would drop what another wrote.
		// The layers of backgrounds and masks are the same kind of list, made by the image and filled in by the others, with the layers of
		// the image and the ones written without an image kept apart.
		const String name = css_property_table[p_prop].name;
		if (name.begins_with("transition-") || name.begins_with("animation-") || (name.begins_with("background-") && p_prop != CSS_PROP_BACKGROUND_COLOR) || name.begins_with("mask-") || name.begins_with("-webkit-mask")) {
			return false;
		}
	}
	// A shadow with no colour is drawn in the element's own `color`: every item of the list says its colour.
	const bool shadow = p_prop == CSS_PROP_BOX_SHADOW || p_prop == CSS_PROP_TEXT_SHADOW;
	bool item_has_colour = false;
	int depth = 0;
	for (int i = 0; i < p_count; i++) {
		const CssToken &t = p_tokens[i];
		switch (t.type) {
			case CSS_TOKEN_PERCENTAGE:
				if (p_prop == CSS_PROP_LINE_HEIGHT || p_prop == CSS_PROP_WORD_SPACING || p_prop == CSS_PROP_LETTER_SPACING || p_prop == CSS_PROP_VERTICAL_ALIGN) {
					return false; // a share of the element's own font size or line height
				}
				break;
			case CSS_TOKEN_WHITESPACE:
			case CSS_TOKEN_NUMBER:
			case CSS_TOKEN_STRING:
			case CSS_TOKEN_DELIM:
			case CSS_TOKEN_OPEN_PAREN:
			case CSS_TOKEN_OPEN_SQUARE:
			case CSS_TOKEN_CLOSE_SQUARE:
				if (t.type == CSS_TOKEN_OPEN_PAREN) {
					depth++;
				}
				break;
			case CSS_TOKEN_CLOSE_PAREN:
				depth--;
				break;
			case CSS_TOKEN_COMMA:
				if (shadow && depth == 0) {
					if (!item_has_colour) {
						return false;
					}
					item_has_colour = false;
				}
				break;
			case CSS_TOKEN_HASH:
				item_has_colour = true;
				break;
			case CSS_TOKEN_DIMENSION:
				if (!unit_is_absolute(t.value)) {
					return false;
				}
				break;
			case CSS_TOKEN_IDENT: {
				if (ident_reads_context(t.value)) {
					return false;
				}
				Color ignore;
				if (css_ascii_eq(t.value, "transparent") || css_named_color(t.value, ignore)) {
					item_has_colour = true;
				}
				break;
			}
			case CSS_TOKEN_FUNCTION:
				if (!function_is_context_free(t.value)) {
					return false;
				}
				if (function_is_colour(t.value)) {
					item_has_colour = true;
				}
				depth++;
				break;
			default:
				return false; // url(), a bad token, a block, a semicolon: not typed ahead of time
		}
		if (depth < 0) {
			return false;
		}
	}
	if (depth != 0) {
		return false;
	}
	return !shadow || item_has_colour;
}

namespace {

// The property switch is cut into runs of properties, one function each, because V8 compiles a WebAssembly function on its first call: as one
// 93 KB function it cost 3.5 ms at the first style update of a page, as groups only the ones whose properties the page sets are compiled (task 521).
// A group returns 1 (applied), 0 (the value is not valid for it) or -1 (not one of its properties). The dispatcher below names each group's
// properties; a property it leaves out is still found by css_apply_longhand_search(), only slower and with every group compiled, so a new
// `case` goes into any group function and its label into the dispatcher in the impl.

// width, height, min-* and max-*: a length, or `stretch` (also -webkit-fill-available and -moz-available), which fills the containing block. It is kept as a bit
// and the Length stays at auto (none for max-*): css_style_finalize() works the size out once the margins and insets are known (style_stretch_sizes()).
static bool parse_size_or_stretch(TokenReader &r, const StyleContext &ctx, ComputedStyle &s, Length &r_out, int p_flags, uint8_t p_bit) {
	const CssToken *k = r.peek();
	if (k && k->type == CSS_TOKEN_IDENT && (css_ascii_eq(k->value, "stretch") || css_ascii_eq(k->value, "-webkit-fill-available") || css_ascii_eq(k->value, "-moz-available"))) {
		r.next();
		if (!r.at_end()) {
			return false;
		}
		r_out = Length::make((p_flags & LP_NONE) ? Length::NONE : Length::AUTO);
		s.set_rare(&RareStyle::stretch_sizes, (uint8_t)(s.rare().stretch_sizes | p_bit));
		return true;
	}
	if (!css_parse_length_percentage(r, ctx, r_out, p_flags) || !r.at_end()) {
		return false;
	}
	if (s.rare().stretch_sizes & p_bit) {
		s.set_rare(&RareStyle::stretch_sizes, (uint8_t)(s.rare().stretch_sizes & ~p_bit));
	}
	return true;
}

_NO_INLINE_ int css_apply_longhand_group0(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_DISPLAY:
			return parse_display(r, s);
		case CSS_PROP_POSITION:
			if (!kw_only(r, kw_position, v)) {
				return false;
			}
			s.position = (Position)v;
			return true;
		case CSS_PROP_BOX_SIZING:
			if (!kw_only(r, kw_box_sizing, v)) {
				return false;
			}
			s.box_sizing = (BoxSizing)v;
			return true;
		case CSS_PROP_WIDTH:
			return parse_size_or_stretch(r, ctx, s, s.width, LP_AUTO | LP_CONTENT_KEYWORDS | LP_FIT_CONTENT_FUNCTION | LP_NON_NEGATIVE, STRETCH_WIDTH);
		case CSS_PROP_HEIGHT:
			return parse_size_or_stretch(r, ctx, s, s.height, LP_AUTO | LP_CONTENT_KEYWORDS | LP_FIT_CONTENT_FUNCTION | LP_NON_NEGATIVE, STRETCH_HEIGHT);
		case CSS_PROP_MIN_WIDTH:
			return parse_size_or_stretch(r, ctx, s, s.min_width, LP_AUTO | LP_CONTENT_KEYWORDS | LP_FIT_CONTENT_FUNCTION | LP_NON_NEGATIVE, STRETCH_MIN_WIDTH);
		case CSS_PROP_MIN_HEIGHT:
			return parse_size_or_stretch(r, ctx, s, s.min_height, LP_AUTO | LP_CONTENT_KEYWORDS | LP_FIT_CONTENT_FUNCTION | LP_NON_NEGATIVE, STRETCH_MIN_HEIGHT);
		case CSS_PROP_MAX_WIDTH:
			return parse_size_or_stretch(r, ctx, s, s.max_width, LP_NONE | LP_CONTENT_KEYWORDS | LP_FIT_CONTENT_FUNCTION | LP_NON_NEGATIVE, STRETCH_MAX_WIDTH);
		case CSS_PROP_MAX_HEIGHT:
			return parse_size_or_stretch(r, ctx, s, s.max_height, LP_NONE | LP_CONTENT_KEYWORDS | LP_FIT_CONTENT_FUNCTION | LP_NON_NEGATIVE, STRETCH_MAX_HEIGHT);
		case CSS_PROP_ASPECT_RATIO: {
			bool has_auto = r.accept_ident("auto");
			if (r.at_end()) {
				if (!has_auto) {
					return false;
				}
				s.aspect_ratio = 0.0f;
				s.aspect_ratio_auto = true;
				return true;
			}
			double a, b = 1.0;
			if (!css_parse_number(r, ctx, a) || a < 0) {
				return false;
			}
			if (r.accept_delim('/')) {
				if (!css_parse_number(r, ctx, b) || b < 0) {
					return false;
				}
			}
			if (!has_auto && r.accept_ident("auto")) {
				has_auto = true;
			}
			if (!r.at_end()) {
				return false;
			}
			s.aspect_ratio = (a == 0.0 || b == 0.0) ? 0.0f : (float)(a / b);
			s.aspect_ratio_auto = has_auto || s.aspect_ratio == 0.0f;
			return true;
		}
		case CSS_PROP_OUTLINE_WIDTH:
			return parse_border_width(r, ctx, s.outline_width) && r.at_end();
		case CSS_PROP_OUTLINE_STYLE:
			if (r.accept_ident("auto")) {
				s.outline_style = BORDER_SOLID;
				return r.at_end();
			}
			if (!kw_only(r, kw_border_style, v) || v == BORDER_HIDDEN) {
				return false;
			}
			s.outline_style = (BorderStyle)v;
			return true;
		case CSS_PROP_OUTLINE_COLOR:
			return css_parse_color(r, ctx, s.outline_color) && r.at_end();
		case CSS_PROP_OUTLINE_OFFSET:
			return css_parse_length(r, ctx, s.outline_offset) && r.at_end();
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group1(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_COLUMN_COUNT: {
			if (r.accept_ident("auto")) {
				s.column_count = 0;
				return r.at_end();
			}
			int n = 0;
			if (!css_parse_integer(r, ctx, n) || n < 1 || !r.at_end()) {
				return false;
			}
			s.column_count = n;
			return true;
		}
		case CSS_PROP_COLUMN_WIDTH:
			return css_parse_length_percentage(r, ctx, s.column_width, LP_AUTO | LP_NON_NEGATIVE | LP_NO_PERCENT) && r.at_end();
		case CSS_PROP_GRID_LANES_DIRECTION:
			if (!kw_only(r, kw_grid_lanes_direction, v)) {
				return false;
			}
			s.grid_lanes_direction = (uint8_t)v;
			return true;
		case CSS_PROP_FLOW_TOLERANCE:
			if (r.accept_ident("infinite")) {
				s.flow_tolerance = Length::make_px(FLOW_TOLERANCE_INFINITE);
				return r.at_end();
			}
			return css_parse_length_percentage(r, ctx, s.flow_tolerance, LP_NORMAL | LP_NON_NEGATIVE) && r.at_end();
		case CSS_PROP_COLUMN_HEIGHT:
			return css_parse_length_percentage(r, ctx, s.column_height, LP_AUTO | LP_NON_NEGATIVE | LP_NO_PERCENT) && r.at_end();
		case CSS_PROP_COLUMN_WRAP:
			if (!kw_only(r, kw_column_wrap, v)) {
				return false;
			}
			s.column_wrap = (uint8_t)v;
			return true;
		case CSS_PROP_COLUMN_RULE_BREAK:
			if (!kw_only(r, kw_column_rule_break, v)) {
				return false;
			}
			s.column_rule_break = (uint8_t)v;
			return true;
		case CSS_PROP_COLUMN_FILL:
			if (!kw_only(r, kw_column_fill, v)) {
				return false;
			}
			s.column_fill = (uint8_t)v;
			return true;
		case CSS_PROP_COLUMN_SPAN:
			if (!kw_only(r, kw_column_span, v)) {
				return false;
			}
			s.column_span = (uint8_t)v;
			return true;
		case CSS_PROP_COLUMN_RULE_WIDTH:
			return parse_border_width(r, ctx, s.column_rule_width) && r.at_end();
		case CSS_PROP_COLUMN_RULE_STYLE:
			if (!kw_only(r, kw_border_style, v)) {
				return false;
			}
			s.column_rule_style = (BorderStyle)v;
			return true;
		case CSS_PROP_COLUMN_RULE_COLOR:
			return css_parse_color(r, ctx, s.column_rule_color) && r.at_end();
		case CSS_PROP_BREAK_BEFORE:
			if (!kw_only(r, kw_break_between, v)) {
				return false;
			}
			s.break_before = (uint8_t)v;
			return true;
		case CSS_PROP_BREAK_AFTER:
			if (!kw_only(r, kw_break_between, v)) {
				return false;
			}
			s.break_after = (uint8_t)v;
			return true;
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group2(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s, const CssToken *p_tokens, int p_count) {
	int v = 0;
	switch (p) {
		case CSS_PROP_BREAK_INSIDE:
			if (!kw_only(r, kw_break_inside, v)) {
				return false;
			}
			s.break_inside = (uint8_t)v;
			return true;
		case CSS_PROP_ORPHANS:
		case CSS_PROP_WIDOWS: {
			int n = 0;
			if (!css_parse_integer(r, ctx, n) || n < 1 || !r.at_end()) {
				return false;
			}
			(p == CSS_PROP_ORPHANS ? s.orphans : s.widows) = n;
			return true;
		}
		case CSS_PROP_OVERFLOW_X:
		case CSS_PROP_OVERFLOW_Y:
			if (!kw_only(r, kw_overflow, v)) {
				return false;
			}
			(p == CSS_PROP_OVERFLOW_X ? s.overflow_x : s.overflow_y) = (Overflow)v;
			return true;
		case CSS_PROP_Z_INDEX: {
			if (r.accept_ident("auto")) {
				s.z_index_auto = true;
				s.z_index = 0;
				return r.at_end();
			}
			int i = 0;
			if (!css_parse_integer(r, ctx, i) || !r.at_end()) {
				return false;
			}
			s.z_index = i;
			s.z_index_auto = false;
			return true;
		}
		case CSS_PROP_VISIBILITY:
			if (!kw_only(r, kw_visibility, v)) {
				return false;
			}
			s.visibility = (Visibility)v;
			return true;
		case CSS_PROP_OPACITY: {
			double d = 0.0;
			if (!css_parse_percentage_or_number(r, ctx, d) || !r.at_end()) {
				return false;
			}
			s.opacity = (float)CLAMP(d, 0.0, 1.0);
			return true;
		}
		case CSS_PROP_FLOAT:
		case CSS_PROP_CLEAR: {
			if (p == CSS_PROP_FLOAT ? !kw_only(r, kw_float, v) : !kw_only(r, kw_clear, v)) {
				return false;
			}
			// inline-start and inline-end are the sides of the containing block's direction (its parent's, in the flow).
			if (p_count == 1 && p_tokens[0].type == CSS_TOKEN_IDENT) {
				const bool start = css_ascii_eq(p_tokens[0].value, "inline-start");
				if (start || css_ascii_eq(p_tokens[0].value, "inline-end")) {
					const bool parent_rtl = ctx.parent && ctx.parent->direction == DIRECTION_RTL;
					v = (start != parent_rtl) ? 1 : 2;
				}
			}
			if (p == CSS_PROP_FLOAT) {
				s.float_side = (uint8_t)v;
			} else {
				s.clear = (uint8_t)v;
			}
			return true;
		}

		// ---- Text and fonts ----
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group3(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_COLOR:
			return css_parse_color(r, ctx, s.color) && r.at_end();
		case CSS_PROP_FONT_FAMILY:
			return parse_font_family(r, s.font_family);
		case CSS_PROP_FONT_SIZE: {
			StyleContext fctx = ctx;
			const ComputedStyle &parent = ctx.parent ? *ctx.parent : css_initial_style();
			fctx.font_basis = &parent;
			fctx.absolute_scale = ctx.text_scale;
			static const CssKeyword sizes[] = { { "xx-small", 0 }, { "x-small", 1 }, { "small", 2 }, { "medium", 3 }, { "large", 4 }, { "x-large", 5 }, { "xx-large", 6 }, { "xxx-large", 7 } };
			if (read_kw(r, sizes, v)) {
				if (!r.at_end()) {
					return false;
				}
				s.font_size = FONT_SIZE_TABLE[v] * ctx.text_scale;
				ctx.font_size_keyword = v;
				return true;
			}
			if (r.accept_ident("larger")) {
				s.font_size = parent.font_size * 1.2f;
				ctx.font_size_keyword = 8;
				return r.at_end();
			}
			if (r.accept_ident("smaller")) {
				s.font_size = parent.font_size / 1.2f;
				ctx.font_size_keyword = 8;
				return r.at_end();
			}
			Length l;
			if (!css_parse_length_percentage(r, fctx, l, LP_NON_NEGATIVE) || !r.at_end()) {
				return false;
			}
			s.font_size = l.resolve(parent.font_size);
			ctx.font_size_keyword = 8;
			return true;
		}
		case CSS_PROP_FONT_WEIGHT: {
			const CssToken *k = r.peek();
			if (!k) {
				return false;
			}
			int parent_weight = ctx.parent ? ctx.parent->font_weight : 400;
			if (k->type == CSS_TOKEN_IDENT) {
				if (css_ascii_eq(k->value, "normal")) {
					s.font_weight = 400;
				} else if (css_ascii_eq(k->value, "bold")) {
					s.font_weight = 700;
				} else if (css_ascii_eq(k->value, "bolder")) {
					s.font_weight = parent_weight < 400 ? 400 : (parent_weight < 600 ? 700 : 900);
				} else if (css_ascii_eq(k->value, "lighter")) {
					s.font_weight = parent_weight < 600 ? 100 : (parent_weight < 800 ? 400 : 700);
				} else {
					return false;
				}
				r.next();
				return r.at_end();
			}
			double d = 0.0;
			if (!css_parse_number(r, ctx, d) || !r.at_end() || d < 1 || d > 1000) {
				return false;
			}
			s.font_weight = (int)Math::round(d);
			return true;
		}
		case CSS_PROP_FONT_STYLE: {
			if (!read_kw(r, kw_font_style, v)) {
				return false;
			}
			if (v == FONT_STYLE_OBLIQUE && !r.at_end()) {
				double deg = 0.0;
				if (!css_parse_angle(r, ctx, deg, true)) {
					return false;
				}
			}
			s.font_style = (FontStyle)v;
			return r.at_end();
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group4(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_FONT_STRETCH: {
			static const CssKeyword kws[] = { { "ultra-condensed", 50 }, { "extra-condensed", 62 }, { "condensed", 75 }, { "semi-condensed", 87 }, { "normal", 100 }, { "semi-expanded", 112 }, { "expanded", 125 }, { "extra-expanded", 150 }, { "ultra-expanded", 200 } };
			if (read_kw(r, kws, v)) {
				s.font_stretch = v == 62 ? 62.5f : (v == 87 ? 87.5f : (v == 112 ? 112.5f : (float)v));
				return r.at_end();
			}
			const CssToken *k = r.peek();
			if (!k || k->type != CSS_TOKEN_PERCENTAGE || k->number < 0) {
				return false;
			}
			s.font_stretch = (float)k->number;
			r.next();
			return r.at_end();
		}
		case CSS_PROP_LINE_HEIGHT: {
			if (r.accept_ident("normal")) {
				s.line_height = LineHeight();
				return r.at_end();
			}
			const CssToken *k = r.peek();
			if (!k) {
				return false;
			}
			if (k->type == CSS_TOKEN_NUMBER) {
				if (k->number < 0) {
					return false;
				}
				s.line_height.kind = LineHeight::NUMBER;
				s.line_height.value = (float)k->number;
				r.next();
				return r.at_end();
			}
			if (k->type == CSS_TOKEN_FUNCTION) {
				TokenReader save = r;
				double d = 0.0;
				if (css_parse_number(r, ctx, d) && r.at_end() && d >= 0) {
					s.line_height.kind = LineHeight::NUMBER;
					s.line_height.value = (float)d;
					return true;
				}
				r = save;
			}
			Length l;
			if (!css_parse_length_percentage(r, ctx, l, LP_NON_NEGATIVE) || !r.at_end()) {
				return false;
			}
			s.line_height.kind = LineHeight::LENGTH;
			s.line_height.value = l.resolve(s.font_size);
			return true;
		}
		case CSS_PROP_LETTER_SPACING:
		case CSS_PROP_WORD_SPACING: {
			float &dst = p == CSS_PROP_LETTER_SPACING ? s.letter_spacing : s.word_spacing;
			if (r.accept_ident("normal")) {
				dst = 0.0f;
				return r.at_end();
			}
			Length l;
			if (!css_parse_length_percentage(r, ctx, l, p == CSS_PROP_LETTER_SPACING ? (int)LP_NO_PERCENT : 0) || !r.at_end()) {
				return false;
			}
			dst = l.resolve(s.font_size);
			return true;
		}
		case CSS_PROP_TEXT_INDENT: {
			if (!css_parse_length_percentage(r, ctx, s.text_indent)) {
				return false;
			}
			while (r.accept_ident("hanging") || r.accept_ident("each-line")) {
			}
			return r.at_end();
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group5(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s, const CssToken *p_tokens, int p_count) {
	int v = 0;
	switch (p) {
		case CSS_PROP_TEXT_ALIGN:
			if (r.accept_ident("-internal-center")) {
				// What Chrome gives <th>: centred, unless the parent says how to align (a row with `align`), which is kept.
				s.text_align = ctx.parent && ctx.parent->text_align != TEXT_ALIGN_START ? ctx.parent->text_align : TEXT_ALIGN_CENTER;
				return r.at_end();
			}
			if (!kw_only(r, kw_text_align, v)) {
				return false;
			}
			s.text_align = (TextAlign)v;
			if (p_count == 1 && p_tokens[0].type == CSS_TOKEN_IDENT && css_ascii_eq(p_tokens[0].value, "match-parent")) {
				// Like inherit, but start and end are the parent's own, as the left or right they are for its direction.
				s.text_align = ctx.parent ? ctx.parent->text_align : TEXT_ALIGN_START;
				if (ctx.parent && (s.text_align == TEXT_ALIGN_START || s.text_align == TEXT_ALIGN_END)) {
					const bool parent_rtl = ctx.parent->direction == DIRECTION_RTL;
					s.text_align = ((s.text_align == TEXT_ALIGN_START) != parent_rtl) ? TEXT_ALIGN_LEFT : TEXT_ALIGN_RIGHT;
				}
			}
			return true;
		case CSS_PROP_TEXT_ALIGN_LAST:
			if (r.accept_ident("auto")) {
				s.text_align_last = TEXT_ALIGN_START;
				return r.at_end();
			}
			if (!kw_only(r, kw_text_align, v)) {
				return false;
			}
			s.text_align_last = (TextAlign)v;
			return true;
		case CSS_PROP_TEXT_TRANSFORM: {
			// none | [capitalize | uppercase | lowercase] || full-width || full-size-kana
			int bits = 0;
			bool any = false, none = false;
			while (!r.at_end()) {
				if (!read_kw(r, kw_text_transform, v)) {
					return false;
				}
				if (v == TEXT_TRANSFORM_NONE) {
					none = true;
				} else if (v & TEXT_TRANSFORM_CASE_MASK) {
					if (bits & TEXT_TRANSFORM_CASE_MASK) {
						return false;
					}
					bits |= v;
				} else {
					if (bits & v) {
						return false;
					}
					bits |= v;
				}
				any = true;
			}
			if (!any || (none && bits)) {
				return false;
			}
			s.text_transform = (TextTransform)bits;
			return true;
		}
		case CSS_PROP_WHITE_SPACE_COLLAPSE:
			if (!kw_only(r, kw_ws_collapse, v)) {
				return false;
			}
			s.white_space_collapse = (WhiteSpaceCollapse)v;
			return true;
		case CSS_PROP_TEXT_WRAP_MODE:
			if (!kw_only(r, kw_text_wrap_mode, v)) {
				return false;
			}
			s.text_wrap_mode = (TextWrapMode)v;
			return true;
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group6(CssProp p, TokenReader &r, [[maybe_unused]] const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_UNICODE_BIDI:
			if (!kw_only(r, kw_unicode_bidi, v)) {
				return false;
			}
			s.unicode_bidi = (UnicodeBidi)v;
			return true;
		case CSS_PROP_WORD_BREAK:
			if (r.accept_ident("break-word")) {
				s.word_break = WORD_BREAK_NORMAL;
				s.overflow_wrap = OVERFLOW_WRAP_ANYWHERE;
				return r.at_end();
			}
			if (!kw_only(r, kw_word_break, v)) {
				return false;
			}
			s.word_break = (WordBreak)v;
			return true;
		case CSS_PROP_LINE_BREAK:
			if (!kw_only(r, kw_line_break, v)) {
				return false;
			}
			s.line_break = (LineBreak)v;
			return true;
		case CSS_PROP_OVERFLOW_WRAP:
			if (!kw_only(r, kw_overflow_wrap, v)) {
				return false;
			}
			s.overflow_wrap = (OverflowWrap)v;
			return true;
		case CSS_PROP_DIRECTION:
			if (!kw_only(r, kw_direction, v)) {
				return false;
			}
			s.direction = (Direction)v;
			return true;
		case CSS_PROP_WRITING_MODE:
			if (!kw_only(r, kw_writing_mode, v)) {
				return false;
			}
			s.writing_mode = (WritingMode)v;
			return true;
		case CSS_PROP_TEXT_ORIENTATION:
			if (!kw_only(r, kw_text_orientation, v)) {
				return false;
			}
			s.text_orientation = (TextOrientation)v;
			return true;
		case CSS_PROP_RUBY_POSITION:
			if (!kw_only(r, kw_ruby_position, v)) {
				return false;
			}
			s.ruby_position = (RubyPosition)v;
			return true;
		case CSS_PROP_TEXT_EMPHASIS_STYLE: {
			// none | [ filled | open ] || [ dot | circle | double-circle | triangle | sesame ] | <string>
			if (r.accept_ident("none")) {
				s.text_emphasis_shape = 0;
				return r.at_end();
			}
			if (!r.at_end() && r.peek()->type == CSS_TOKEN_STRING) {
				const String str = r.next()->value;
				if (str.is_empty() || !r.at_end()) {
					return false;
				}
				s.text_emphasis_shape = 6;
				s.text_emphasis_string = str.substr(0, 1);
				s.text_emphasis_filled = true;
				return true;
			}
			int fill = -1, shape = -1;
			while (!r.at_end()) {
				const CssToken *k = r.next();
				if (k->type != CSS_TOKEN_IDENT) {
					return false;
				}
				const String w = k->value.to_lower();
				if (fill < 0 && (w == "filled" || w == "open")) {
					fill = w == "filled" ? 1 : 0;
				} else if (shape < 0 && css_find_keyword(w, kw_emphasis_shape, sizeof(kw_emphasis_shape) / sizeof(kw_emphasis_shape[0])) >= 0) {
					shape = kw_emphasis_shape[css_find_keyword(w, kw_emphasis_shape, sizeof(kw_emphasis_shape) / sizeof(kw_emphasis_shape[0]))].value;
				} else {
					return false;
				}
			}
			if (fill < 0 && shape < 0) {
				return false;
			}
			s.text_emphasis_filled = fill != 0;
			// a fill alone is a dot in horizontal text and a sesame in vertical text (CSS Text Decoration 4 section 4.2)
			s.text_emphasis_shape = shape >= 0 ? (uint8_t)shape : (s.writing_mode == WRITING_MODE_HORIZONTAL_TB ? 1 : 5);
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group7(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_TEXT_EMPHASIS_COLOR:
			if (r.accept_ident("currentcolor")) {
				s.text_emphasis_color_auto = true;
				return r.at_end();
			}
			s.text_emphasis_color_auto = false;
			return css_parse_color(r, ctx, s.text_emphasis_color) && r.at_end();
		case CSS_PROP_TEXT_EMPHASIS_POSITION: {
			// [ over | under ] && [ right | left ]
			bool over = false, under = false, right = false, left = false;
			while (!r.at_end()) {
				const CssToken *k = r.next();
				if (k->type != CSS_TOKEN_IDENT) {
					return false;
				}
				const String w = k->value.to_lower();
				if (w == "over" && !over && !under) {
					over = true;
				} else if (w == "under" && !over && !under) {
					under = true;
				} else if (w == "right" && !right && !left) {
					right = true;
				} else if (w == "left" && !right && !left) {
					left = true;
				} else {
					return false;
				}
			}
			if (!over && !under && !right && !left) {
				return false;
			}
			s.text_emphasis_under = under;
			s.text_emphasis_left = left;
			return true;
		}
		case CSS_PROP_RUBY_ALIGN:
			if (!kw_only(r, kw_ruby_align, v)) {
				return false;
			}
			s.ruby_align = (RubyAlign)v;
			return true;
		case CSS_PROP_RUBY_OVERHANG:
			if (!kw_only(r, kw_ruby_overhang, v)) {
				return false;
			}
			s.ruby_overhang = (RubyOverhang)v;
			return true;
		case CSS_PROP_TEXT_COMBINE_UPRIGHT: {
			// none | all | digits <integer 2..4>? (Chrome knows only none and all; digits is ours)
			if (r.accept_ident("none")) {
				s.text_combine_upright = 0;
				return r.at_end();
			}
			if (r.accept_ident("all")) {
				s.text_combine_upright = 1;
				return r.at_end();
			}
			if (r.accept_ident("digits")) {
				int n = 2;
				if (!r.at_end()) {
					const CssToken *t = r.next();
					if (t->type != CSS_TOKEN_NUMBER || !t->number_is_integer || t->number < 2 || t->number > 4) {
						return false;
					}
					n = (int)t->number;
				}
				s.text_combine_upright = (uint8_t)n;
				return r.at_end();
			}
			return false;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group8(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s, const CssToken *p_tokens, int p_count) {
	int v = 0;
	switch (p) {
		case CSS_PROP_TAB_SIZE: {
			double d = 0.0;
			if (!css_parse_number(r, ctx, d) || !r.at_end() || d < 0) {
				return false;
			}
			s.tab_size = (uint8_t)CLAMP(Math::round(d), 0.0, 255.0);
			return true;
		}
		case CSS_PROP_FONT_FEATURE_SETTINGS:
			if (r.accept_ident("normal")) {
				s.font_feature_settings = String();
				return r.at_end();
			}
			s.font_feature_settings = css_serialize_tokens(p_tokens, p_count);
			return !s.font_feature_settings.is_empty();
		case CSS_PROP_FONT_KERNING: {
			static const CssKeyword kws[] = { { "auto", 1 }, { "normal", 1 }, { "none", 0 } };
			if (!kw_only(r, kws, v)) {
				return false;
			}
			s.font_kerning = v != 0;
			return true;
		}
		case CSS_PROP_LIST_STYLE_TYPE: {
			uint8_t kind = 0;
			String ref;
			if (!css_parse_counter_style_ref(r, true, kind, ref) || !r.at_end()) {
				return false;
			}
			s.list_style_type = kind;
			s.list_style_ref = ref;
			return true;
		}
		case CSS_PROP_LIST_STYLE_POSITION:
			if (!kw_only(r, kw_list_style_position, v)) {
				return false;
			}
			s.list_style_position = (uint8_t)v;
			return true;
		case CSS_PROP_LIST_STYLE_IMAGE: {
			BackgroundLayer l;
			if (!css_parse_image(r, ctx, l, true) || !r.at_end()) {
				return false;
			}
			s.set_rare(&RareStyle::list_style_image, l);
			return true;
		}
		case CSS_PROP_BORDER_COLLAPSE: {
			static const CssKeyword kw[] = { { "separate", 0 }, { "collapse", 1 } };
			if (!kw_only(r, kw, v)) {
				return false;
			}
			s.border_collapse = v == 1;
			return true;
		}
		case CSS_PROP_CAPTION_SIDE: {
			static const CssKeyword kw[] = { { "top", 0 }, { "bottom", 1 } };
			if (!kw_only(r, kw, v)) {
				return false;
			}
			s.caption_bottom = v == 1;
			return true;
		}
		case CSS_PROP_TABLE_LAYOUT: {
			static const CssKeyword kw[] = { { "auto", 0 }, { "fixed", 1 } };
			if (!kw_only(r, kw, v)) {
				return false;
			}
			s.table_layout_fixed = v == 1;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group9(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_BORDER_SPACING: {
			Length h, vv;
			if (!css_parse_length_percentage(r, ctx, h, LP_NON_NEGATIVE) || h.kind != Length::FIXED || h.has_percent()) {
				return false;
			}
			vv = h;
			if (!r.at_end() && (!css_parse_length_percentage(r, ctx, vv, LP_NON_NEGATIVE) || vv.kind != Length::FIXED || vv.has_percent())) {
				return false;
			}
			if (!r.at_end()) {
				return false;
			}
			s.border_spacing_h = h.px;
			s.border_spacing_v = vv.px;
			return true;
		}
		case CSS_PROP_CURSOR: {
			TokenReader part;
			Vector<TokenReader> parts;
			while (r.split_comma(part)) {
				parts.push_back(part);
			}
			if (parts.is_empty()) {
				return false;
			}
			for (int i = 0; i < parts.size() - 1; i++) {
				String u;
				if (!css_parse_url(parts.write[i], ctx, u)) {
					return false;
				}
			}
			if (!kw_only(parts.write[parts.size() - 1], kw_cursor, v)) {
				return false;
			}
			s.cursor = (uint8_t)v;
			return true;
		}
		case CSS_PROP_POINTER_EVENTS: {
			const CssToken *k = r.next();
			if (!k || k->type != CSS_TOKEN_IDENT || !r.at_end()) {
				return false;
			}
			static const char *ok[] = { "auto", "none", "visiblepainted", "visiblefill", "visiblestroke", "visible", "painted", "fill", "stroke", "all", "bounding-box" };
			for (const char *w : ok) {
				if (css_ascii_eq(k->value, w)) {
					s.pointer_events = !css_ascii_eq(k->value, "none");
					return true;
				}
			}
			return false;
		}
		case CSS_PROP_TOUCH_ACTION: {
			// auto | none | manipulation | [ pan-x | pan-left | pan-right ] || [ pan-y | pan-up | pan-down ] || pinch-zoom
			if (r.at_end()) {
				return false;
			}
			int bits = 0;
			bool single = false;
			int words = 0;
			while (!r.at_end()) {
				const CssToken *k = r.next();
				if (k->type != CSS_TOKEN_IDENT) {
					return false;
				}
				words++;
				if (css_ascii_eq(k->value, "auto")) {
					bits = ComputedStyle::TOUCH_ACTION_AUTO;
					single = true;
				} else if (css_ascii_eq(k->value, "none")) {
					bits = 0;
					single = true;
				} else if (css_ascii_eq(k->value, "manipulation")) {
					bits = ComputedStyle::TOUCH_PAN_X | ComputedStyle::TOUCH_PAN_Y | ComputedStyle::TOUCH_PINCH_ZOOM;
					single = true;
				} else if (css_ascii_eq(k->value, "pan-x") || css_ascii_eq(k->value, "pan-left") || css_ascii_eq(k->value, "pan-right")) {
					bits |= ComputedStyle::TOUCH_PAN_X;
				} else if (css_ascii_eq(k->value, "pan-y") || css_ascii_eq(k->value, "pan-up") || css_ascii_eq(k->value, "pan-down")) {
					bits |= ComputedStyle::TOUCH_PAN_Y;
				} else if (css_ascii_eq(k->value, "pinch-zoom")) {
					bits |= ComputedStyle::TOUCH_PINCH_ZOOM;
				} else {
					return false;
				}
			}
			if ((single && words > 1) || (bits == 0 && !single)) {
				return false;
			}
			s.touch_action = (uint8_t)bits;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group10(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_USER_SELECT:
			if (!kw_only(r, kw_user_select, v)) {
				return false;
			}
			s.user_select = (uint8_t)v;
			return true;
		case CSS_PROP_INTERPOLATE_SIZE:
			if (!kw_only(r, kw_interpolate_size, v)) {
				return false;
			}
			s.interpolate_size_keywords = v != 0;
			return true;
		case CSS_PROP_FIELD_SIZING:
			if (!kw_only(r, kw_field_sizing, v)) {
				return false;
			}
			s.field_sizing_content = v != 0;
			return true;
		case CSS_PROP__GODOT_TEXT_RENDERING:
			if (!kw_only(r, kw_text_rendering, v)) {
				return false;
			}
			s.text_rendering = (uint8_t)v;
			return true;
		case CSS_PROP_TEXT_SHADOW:
			return css_parse_shadow_list(r, ctx, false, s.text_shadow) && r.at_end();
		case CSS_PROP_TEXT_DECORATION_LINE: {
			if (r.accept_ident("none")) {
				s.text_decoration_line = 0;
				return r.at_end();
			}
			uint8_t bits = 0;
			while (!r.at_end()) {
				if (r.accept_ident("underline")) {
					bits |= TEXT_DECORATION_UNDERLINE;
				} else if (r.accept_ident("overline")) {
					bits |= TEXT_DECORATION_OVERLINE;
				} else if (r.accept_ident("line-through")) {
					bits |= TEXT_DECORATION_LINE_THROUGH;
				} else if (r.accept_ident("blink")) {
				} else {
					return false;
				}
			}
			s.text_decoration_line = bits;
			return bits != 0;
		}
		case CSS_PROP_TEXT_DECORATION_COLOR:
			return css_parse_color(r, ctx, s.text_decoration_color) && r.at_end();
		case CSS_PROP_TEXT_DECORATION_STYLE:
			if (!kw_only(r, kw_td_style, v)) {
				return false;
			}
			s.text_decoration_style = (BorderStyle)v;
			return true;
		case CSS_PROP_TEXT_DECORATION_THICKNESS:
			if (r.accept_ident("from-font")) {
				s.text_decoration_thickness = Length::make(Length::AUTO);
				return r.at_end();
			}
			return css_parse_length_percentage(r, ctx, s.text_decoration_thickness, LP_AUTO | LP_NON_NEGATIVE) && r.at_end();
		case CSS_PROP_TEXT_UNDERLINE_OFFSET:
			return css_parse_length_percentage(r, ctx, s.text_underline_offset, LP_AUTO) && r.at_end();
		case CSS_PROP_TEXT_UNDERLINE_POSITION: {
			// auto | [ from-font | under ] || [ left | right ]
			uint8_t bits = 0;
			bool auto_kw = false, vertical_side = false, base = false;
			int count = 0;
			while (!r.at_end()) {
				const CssToken *k = r.next();
				if (k->type != CSS_TOKEN_IDENT) {
					return false;
				}
				const String w = k->value.to_lower();
				count++;
				if (w == "auto" && count == 1) {
					auto_kw = true;
				} else if (w == "under" && !base) {
					bits |= TEXT_UNDERLINE_UNDER;
					base = true;
				} else if (w == "from-font" && !base) {
					bits |= TEXT_UNDERLINE_FROM_FONT;
					base = true;
				} else if ((w == "left" || w == "right") && !vertical_side) {
					bits |= w == "left" ? TEXT_UNDERLINE_LEFT : TEXT_UNDERLINE_RIGHT;
					vertical_side = true;
				} else {
					return false;
				}
			}
			if (count == 0 || (auto_kw && count > 1)) {
				return false;
			}
			s.text_underline_position = bits;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group11(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_TEXT_OVERFLOW:
			if (!kw_only(r, kw_text_overflow, v)) {
				return false;
			}
			s.text_overflow = (TextOverflow)v;
			return true;
		case CSS_PROP_VERTICAL_ALIGN: {
			if (read_kw(r, kw_vertical_align, v)) {
				s.vertical_align.kind = (VerticalAlign::Kind)v;
				s.vertical_align.length = Length(); // (a keyword leaves no length behind: the copy of a typed value and a parse of it are the same style)
				return r.at_end();
			}
			Length l;
			if (!css_parse_length_percentage(r, ctx, l) || !r.at_end()) {
				return false;
			}
			s.vertical_align.kind = VerticalAlign::LENGTH;
			s.vertical_align.length = l;
			return true;
		}

		// ---- Background and effects ----
		case CSS_PROP_BACKGROUND_COLOR:
			return css_parse_color(r, ctx, s.background_color) && r.at_end();
		case CSS_PROP_BACKGROUND_IMAGE: {
			Vector<BackgroundLayer> items;
			if (!parse_list(r, items, [&](TokenReader &part, BackgroundLayer &l) { return css_parse_image(part, ctx, l, true); })) {
				return false;
			}
			s.background_layers = items;
			s.background_written.count[BackgroundWritten::IMAGE] = (uint16_t)items.size();
			return true;
		}
		case CSS_PROP_BACKGROUND_POSITION_X:
		case CSS_PROP_BACKGROUND_POSITION_Y: {
			bool x = p == CSS_PROP_BACKGROUND_POSITION_X;
			Vector<Length> items;
			if (!parse_list(r, items, [&](TokenReader &part, Length &l) { return parse_bg_position_axis(part, ctx, x, l); })) {
				return false;
			}
			ensure_layers(s);
			for (int i = 0; i < s.background_layers.size(); i++) {
				s.background_layers.write[i].position[x ? 0 : 1] = items[i % items.size()];
			}
			// Chrome keeps the list as written, longer or shorter than the images.
			s.background_written.count[x ? BackgroundWritten::POSITION_X : BackgroundWritten::POSITION_Y] = (uint16_t)items.size();
			for (int i = 0; i < items.size(); i++) {
				BackgroundLayer one;
				one.position[x ? 0 : 1] = items[i];
				s.background_written.set(x ? BackgroundWritten::POSITION_X : BackgroundWritten::POSITION_Y, i, one);
			}
			return true;
		}
		case CSS_PROP_BACKGROUND_SIZE: {
			struct Sz {
				Length v[2];
				uint8_t kw = 0;
			};
			Vector<Sz> items;
			if (!parse_list(r, items, [&](TokenReader &part, Sz &z) {
					z.v[0] = z.v[1] = Length::make(Length::AUTO);
					if (part.accept_ident("cover")) {
						z.kw = 1;
						return true;
					}
					if (part.accept_ident("contain")) {
						z.kw = 2;
						return true;
					}
					if (!css_parse_length_percentage(part, ctx, z.v[0], LP_AUTO | LP_NON_NEGATIVE)) {
						return false;
					}
					if (!part.at_end()) {
						return css_parse_length_percentage(part, ctx, z.v[1], LP_AUTO | LP_NON_NEGATIVE);
					}
					return true;
				})) {
				return false;
			}
			ensure_layers(s);
			for (int i = 0; i < s.background_layers.size(); i++) {
				const Sz &z = items[i % items.size()];
				BackgroundLayer &l = s.background_layers.write[i];
				l.size[0] = z.v[0];
				l.size[1] = z.v[1];
				l.size_keyword = z.kw;
			}
			s.background_written.count[BackgroundWritten::SIZE] = (uint16_t)items.size();
			for (int i = 0; i < items.size(); i++) {
				BackgroundLayer one;
				one.size[0] = items[i].v[0];
				one.size[1] = items[i].v[1];
				one.size_keyword = items[i].kw;
				s.background_written.set(BackgroundWritten::SIZE, i, one);
			}
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group12(CssProp p, TokenReader &r, [[maybe_unused]] const StyleContext &ctx, ComputedStyle &s) {
	switch (p) {
		case CSS_PROP_BACKGROUND_REPEAT: {
			struct Rp {
				uint8_t x = 0, y = 0;
			};
			Vector<Rp> items;
			if (!parse_list(r, items, [&](TokenReader &part, Rp &z) {
					if (part.accept_ident("repeat-x")) {
						z.x = 0;
						z.y = 1;
						return true;
					}
					if (part.accept_ident("repeat-y")) {
						z.x = 1;
						z.y = 0;
						return true;
					}
					int a, b;
					if (!read_kw(part, kw_bg_repeat1, a)) {
						return false;
					}
					b = a;
					if (!part.at_end() && !read_kw(part, kw_bg_repeat1, b)) {
						return false;
					}
					z.x = (uint8_t)a;
					z.y = (uint8_t)b;
					return true;
				})) {
				return false;
			}
			ensure_layers(s);
			for (int i = 0; i < s.background_layers.size(); i++) {
				s.background_layers.write[i].repeat_x = items[i % items.size()].x;
				s.background_layers.write[i].repeat_y = items[i % items.size()].y;
			}
			s.background_written.count[BackgroundWritten::REPEAT] = (uint16_t)items.size();
			for (int i = 0; i < items.size(); i++) {
				BackgroundLayer one;
				one.repeat_x = items[i].x;
				one.repeat_y = items[i].y;
				s.background_written.set(BackgroundWritten::REPEAT, i, one);
			}
			return true;
		}
		case CSS_PROP_BACKGROUND_ORIGIN:
		case CSS_PROP_BACKGROUND_CLIP:
		case CSS_PROP_BACKGROUND_ATTACHMENT: {
			Vector<int> items;
			bool origin = p == CSS_PROP_BACKGROUND_ORIGIN;
			if (!parse_list(r, items, [&](TokenReader &part, int &out) {
					if (p == CSS_PROP_BACKGROUND_ATTACHMENT) {
						return read_kw(part, kw_bg_attachment, out);
					}
					if (!read_kw(part, kw_bg_box, out)) {
						return false;
					}
					return !(origin && out == 3);
				})) {
				return false;
			}
			ensure_layers(s);
			for (int i = 0; i < s.background_layers.size(); i++) {
				uint8_t val = (uint8_t)items[i % items.size()];
				BackgroundLayer &l = s.background_layers.write[i];
				if (p == CSS_PROP_BACKGROUND_ORIGIN) {
					l.origin = val;
				} else if (p == CSS_PROP_BACKGROUND_CLIP) {
					l.clip = val;
				} else {
					l.attachment = val;
				}
			}
			const BackgroundWritten::Kind kind = p == CSS_PROP_BACKGROUND_ORIGIN ? BackgroundWritten::ORIGIN : (p == CSS_PROP_BACKGROUND_CLIP ? BackgroundWritten::CLIP : BackgroundWritten::ATTACHMENT);
			s.background_written.count[kind] = (uint16_t)items.size();
			for (int i = 0; i < items.size(); i++) {
				BackgroundLayer one;
				(kind == BackgroundWritten::ORIGIN ? one.origin : (kind == BackgroundWritten::CLIP ? one.clip : one.attachment)) = (uint8_t)items[i];
				s.background_written.set(kind, i, one);
			}
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group13(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_BACKGROUND_BLEND_MODE: {
			Vector<int> items;
			if (!parse_list(r, items, [&](TokenReader &part, int &out) { return read_kw(part, kw_blend_mode, out); })) {
				return false;
			}
			ensure_layers(s);
			for (int i = 0; i < s.background_layers.size(); i++) {
				s.background_layers.write[i].blend_mode = (uint8_t)items[i % items.size()];
			}
			s.background_written.count[BackgroundWritten::BLEND_MODE] = (uint16_t)items.size();
			for (int i = 0; i < items.size(); i++) {
				BackgroundLayer one;
				one.blend_mode = (uint8_t)items[i];
				s.background_written.set(BackgroundWritten::BLEND_MODE, i, one);
			}
			return true;
		}
		case CSS_PROP_BOX_SHADOW:
			return css_parse_shadow_list(r, ctx, true, s.box_shadow) && r.at_end();
		case CSS_PROP_TRANSFORM:
			return css_parse_transform_list(r, ctx, s.transform) && r.at_end();
		case CSS_PROP_FILTER:
			return css_parse_filter_list(r, ctx, s.filter, true) && r.at_end();
		case CSS_PROP_BACKDROP_FILTER:
			return css_parse_filter_list(r, ctx, s.backdrop_filter) && r.at_end();
		case CSS_PROP_MIX_BLEND_MODE:
			if (!kw_only(r, kw_blend_mode, v)) {
				return false;
			}
			s.mix_blend_mode = (uint8_t)v;
			return true;
		case CSS_PROP_ISOLATION:
			if (!kw_only(r, kw_isolation, v)) {
				return false;
			}
			s.isolation_isolate = v == 1;
			return true;
		case CSS_PROP_TRANSFORM_ORIGIN: {
			Length pos[2];
			if (!css_parse_position(r, ctx, pos, 2)) {
				return false;
			}
			float z = 0.0f;
			if (!r.at_end()) {
				if (!css_parse_length(r, ctx, z) || !r.at_end()) {
					return false;
				}
			}
			s.transform_origin[0] = pos[0];
			s.transform_origin[1] = pos[1];
			s.transform_origin_z = z;
			return true;
		}
		case CSS_PROP_TRANSLATE: {
			s.translate_property = TranslateProperty();
			if (r.accept_ident("none")) {
				return r.at_end();
			}
			TranslateProperty t;
			t.set = true;
			if (!css_parse_length_percentage(r, ctx, t.x)) {
				return false;
			}
			if (!r.at_end()) {
				if (!css_parse_length_percentage(r, ctx, t.y)) {
					return false;
				}
				if (!r.at_end() && (!css_parse_length(r, ctx, t.z) || !r.at_end())) {
					return false;
				}
			}
			s.translate_property = t;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group14(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	switch (p) {
		case CSS_PROP_ROTATE: {
			s.rotate_property = RotateProperty();
			if (r.accept_ident("none")) {
				return r.at_end();
			}
			RotateProperty ro;
			ro.set = true;
			bool have_axis = false, have_angle = false;
			for (int guard = 0; guard < 4 && !r.at_end(); guard++) {
				if (!have_axis && (r.peek_ident("x") || r.peek_ident("y") || r.peek_ident("z"))) {
					const CssToken *k = r.next();
					ro.axis[0] = css_ascii_eq(k->value, "x") ? 1.0f : 0.0f;
					ro.axis[1] = css_ascii_eq(k->value, "y") ? 1.0f : 0.0f;
					ro.axis[2] = css_ascii_eq(k->value, "z") ? 1.0f : 0.0f;
					have_axis = true;
					continue;
				}
				if (!have_axis && !have_angle && r.peek_type(CSS_TOKEN_NUMBER)) {
					double ax[3] = {};
					for (int i = 0; i < 3; i++) {
						if (!css_parse_number(r, ctx, ax[i])) {
							return false;
						}
						ro.axis[i] = (float)ax[i];
					}
					have_axis = true;
					continue;
				}
				if (!have_angle) {
					double deg = 0.0;
					if (!css_parse_angle(r, ctx, deg, true)) {
						return false;
					}
					ro.angle = (float)deg;
					have_angle = true;
					continue;
				}
				return false;
			}
			if (!have_angle || !r.at_end()) {
				return false;
			}
			s.rotate_property = ro;
			return true;
		}
		case CSS_PROP_SCALE: {
			s.scale_property = ScaleProperty();
			if (r.accept_ident("none")) {
				return r.at_end();
			}
			ScaleProperty sc;
			sc.set = true;
			int count = 0;
			double v3[3] = { 1, 1, 1 };
			while (!r.at_end() && count < 3) {
				const CssToken *k = r.peek();
				if (k->type == CSS_TOKEN_PERCENTAGE) {
					v3[count++] = k->number / 100.0;
					r.next();
				} else if (!css_parse_number(r, ctx, v3[count])) {
					return false;
				} else {
					count++;
				}
			}
			if (count == 0 || !r.at_end()) {
				return false;
			}
			sc.s[0] = (float)v3[0];
			sc.s[1] = count >= 2 ? (float)v3[1] : (float)v3[0];
			sc.s[2] = count >= 3 ? (float)v3[2] : 1.0f;
			s.scale_property = sc;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group15(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_PERSPECTIVE: {
			if (r.accept_ident("none")) {
				s.perspective = 0.0f;
				return r.at_end();
			}
			float d = 0.0f;
			if (!css_parse_length(r, ctx, d) || !r.at_end() || d < 0.0f) {
				return false;
			}
			s.perspective = MAX(d, 1.0f); // under 1px is 1px, and perspective: 0 is not none (CSS Transforms 2)
			return true;
		}
		case CSS_PROP_PERSPECTIVE_ORIGIN: {
			Length pos[2];
			if (!css_parse_position(r, ctx, pos) || !r.at_end()) {
				return false;
			}
			s.perspective_origin[0] = pos[0];
			s.perspective_origin[1] = pos[1];
			return true;
		}
		case CSS_PROP_TRANSFORM_STYLE:
			if (!kw_only(r, kw_transform_style, v)) {
				return false;
			}
			s.transform_style_preserve_3d = v == 1;
			return true;
		case CSS_PROP_BACKFACE_VISIBILITY:
			if (!kw_only(r, kw_backface_visibility, v)) {
				return false;
			}
			s.backface_hidden = v == 1;
			return true;
		case CSS_PROP_OBJECT_FIT:
			if (!kw_only(r, kw_object_fit, v)) {
				return false;
			}
			s.object_fit = (uint8_t)v;
			return true;
		case CSS_PROP_OBJECT_POSITION: {
			Length pos[2];
			if (!css_parse_position(r, ctx, pos) || !r.at_end()) {
				return false;
			}
			s.object_position[0] = pos[0];
			s.object_position[1] = pos[1];
			return true;
		}

		// ---- border-image, Godot resources, text additions ----
		case CSS_PROP_BORDER_IMAGE_SOURCE: {
			BackgroundLayer l;
			if (!css_parse_image(r, ctx, l, true) || !r.at_end()) {
				return false;
			}
			s.set_rare(&RareStyle::border_image_source, l);
			return true;
		}
		case CSS_PROP_BORDER_IMAGE_SLICE: {
			BorderImageSlice bv = s.rare().border_image_slice;
			if (!parse_bi_slice(r, bv)) {
				return false;
			}
			s.set_rare(&RareStyle::border_image_slice, bv);
			return true;
		}
		case CSS_PROP_BORDER_IMAGE_WIDTH: {
			BorderImageEdges bv = s.rare().border_image_width;
			if (!parse_bi_edges(r, ctx, true, bv)) {
				return false;
			}
			s.set_rare(&RareStyle::border_image_width, bv);
			return true;
		}
		case CSS_PROP_BORDER_IMAGE_OUTSET: {
			BorderImageEdges bv = s.rare().border_image_outset;
			if (!parse_bi_edges(r, ctx, false, bv)) {
				return false;
			}
			s.set_rare(&RareStyle::border_image_outset, bv);
			return true;
		}
		case CSS_PROP_BORDER_IMAGE_REPEAT: {
			int a = 0, b = 0;
			if (!read_kw(r, kw_border_image_repeat, a)) {
				return false;
			}
			b = a;
			if (!r.at_end() && !read_kw(r, kw_border_image_repeat, b)) {
				return false;
			}
			if (!r.at_end()) {
				return false;
			}
			s.set_rare(&RareStyle::border_image_repeat_x, (uint8_t)a);
			s.set_rare(&RareStyle::border_image_repeat_y, (uint8_t)b);
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group16(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_FORCED_COLOR_ADJUST:
			if (!kw_only(r, kw_forced_color_adjust, v)) {
				return false;
			}
			s.forced_color_adjust = (uint8_t)v;
			return true;
		case CSS_PROP_FILL:
		case CSS_PROP_STROKE: {
			SvgPaint &paint = p == CSS_PROP_FILL ? s.fill : s.stroke;
			SvgPaint parsed;
			if (r.accept_ident("none")) {
				parsed.kind = SvgPaint::PAINT_NONE;
			} else if (r.accept_ident("currentcolor")) {
				parsed.kind = SvgPaint::PAINT_CURRENT_COLOR;
			} else if (const CssToken *k = r.peek(); k && (k->type == CSS_TOKEN_URL || (k->type == CSS_TOKEN_FUNCTION && css_ascii_eq(k->value, "url")))) {
				// A reference into the document (`url(#grad)`), not a file: kept as written.
				parsed.kind = SvgPaint::PAINT_URL;
				if (k->type == CSS_TOKEN_URL) {
					parsed.url = k->value;
					r.next();
				} else {
					TokenReader inner;
					r.enter_block(inner);
					const CssToken *str = inner.next();
					if (!str || str->type != CSS_TOKEN_STRING) {
						return false;
					}
					parsed.url = str->value;
				}
				if (!parsed.url.begins_with("#")) {
					return false;
				}
				// A fallback colour after it is not used: a missing server draws nothing here.
				if (!r.at_end()) {
					Color ignored;
					if (!css_parse_color(r, ctx, ignored) && !r.accept_ident("none")) {
						return false;
					}
				}
			} else if (css_parse_color(r, ctx, parsed.color)) {
				parsed.kind = SvgPaint::PAINT_COLOR;
			} else {
				return false;
			}
			if (!r.at_end()) {
				return false;
			}
			paint = parsed;
			return true;
		}
		case CSS_PROP_STROKE_WIDTH: {
			float w = 0.0f;
			if (const CssToken *k = r.peek(); k && k->type == CSS_TOKEN_NUMBER) {
				w = (float)k->number;
				r.next();
			} else {
				if (!css_parse_length(r, ctx, w, true)) {
					return false;
				}
			}
			if (!r.at_end() || w < 0.0f) {
				return false;
			}
			s.stroke_width = w;
			return true;
		}
		case CSS_PROP_FILL_OPACITY:
		case CSS_PROP_STROKE_OPACITY: {
			// <number> | <percentage>, clamped to 0..1 (SVG 2 / CSS Color 4 alpha-value).
			double a = 0.0;
			if (const CssToken *k = r.peek(); k && k->type == CSS_TOKEN_PERCENTAGE) {
				a = k->number / 100.0;
				r.next();
			} else if (!css_parse_number(r, ctx, a)) {
				return false;
			}
			if (!r.at_end()) {
				return false;
			}
			(p == CSS_PROP_FILL_OPACITY ? s.fill_opacity : s.stroke_opacity) = (float)CLAMP(a, 0.0, 1.0);
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group17(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_STROKE_LINECAP:
			if (!kw_only(r, kw_stroke_linecap, v)) {
				return false;
			}
			s.stroke_linecap = (uint8_t)v;
			return true;
		case CSS_PROP_STROKE_LINEJOIN:
			if (!kw_only(r, kw_stroke_linejoin, v)) {
				return false;
			}
			s.stroke_linejoin = (uint8_t)v;
			return true;
		case CSS_PROP_FILL_RULE:
		case CSS_PROP_CLIP_RULE:
			if (!kw_only(r, kw_fill_rule, v)) {
				return false;
			}
			(p == CSS_PROP_FILL_RULE ? s.fill_rule : s.clip_rule) = (uint8_t)v;
			return true;
		case CSS_PROP_STROKE_MITERLIMIT: {
			double m = 0.0;
			if (!css_parse_number(r, ctx, m) || !r.at_end() || m < 1.0) {
				return false;
			}
			s.stroke_miterlimit = (float)m;
			return true;
		}
		case CSS_PROP_STROKE_DASHOFFSET: {
			float o = 0.0f;
			if (const CssToken *k = r.peek(); k && k->type == CSS_TOKEN_NUMBER) {
				o = (float)k->number;
				r.next();
			} else if (!css_parse_length(r, ctx, o)) {
				return false;
			}
			if (!r.at_end()) {
				return false;
			}
			s.stroke_dashoffset = o;
			return true;
		}
		case CSS_PROP_STROKE_DASHARRAY: {
			// none | [ <length> | <number> ]+ with commas or spaces; a negative one is invalid. (Percentages need the viewport
			// diagonal, which the cascade does not know.)
			if (r.accept_ident("none")) {
				if (!r.at_end()) {
					return false;
				}
				s.stroke_dasharray.clear();
				return true;
			}
			Vector<float> dashes;
			while (!r.at_end()) {
				if (r.peek_type(CSS_TOKEN_COMMA)) {
					r.next();
					continue;
				}
				float d = 0.0f;
				if (const CssToken *k = r.peek(); k && k->type == CSS_TOKEN_NUMBER) {
					d = (float)k->number;
					r.next();
				} else if (!css_parse_length(r, ctx, d)) {
					return false;
				}
				if (d < 0.0f) {
					return false;
				}
				dashes.push_back(d);
			}
			if (dashes.is_empty()) {
				return false;
			}
			s.stroke_dasharray = dashes;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group18(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_IMAGE_RENDERING:
			if (!kw_only(r, kw_image_rendering, v)) {
				return false;
			}
			s.image_rendering = (uint8_t)v;
			return true;
		case CSS_PROP__GODOT_STYLEBOX:
			return parse_url_or_none(r, ctx, s.godot_stylebox);
		case CSS_PROP__GODOT_MATERIAL:
			return parse_url_or_none(r, ctx, s.godot_material);
		case CSS_PROP__GODOT_SHADER_PARAMS:
			return parse_shader_params(r, ctx, s.godot_shader_params);
		case CSS_PROP__GODOT_MATERIAL_MARGIN:
			return css_parse_length(r, ctx, s.godot_material_margin, true) && r.at_end();
		case CSS_PROP_FONT_VARIATION_SETTINGS:
			return parse_variation_settings(r, ctx, s.font_variation_settings);
		case CSS_PROP_FONT_VARIANT_CAPS:
			if (!kw_only(r, kw_font_variant_caps, v)) {
				return false;
			}
			s.font_variant.caps = (uint8_t)v;
			return true;
		case CSS_PROP_FONT_VARIANT_POSITION:
			if (!kw_only(r, kw_font_variant_position, v)) {
				return false;
			}
			s.font_variant.position = (uint8_t)v;
			return true;
		case CSS_PROP_FONT_VARIANT_LIGATURES:
			return parse_flag_set(r, kw_font_variant_ligatures, sizeof(kw_font_variant_ligatures) / sizeof(CssFlagKeyword), true, s.font_variant.ligatures);
		case CSS_PROP_FONT_VARIANT_NUMERIC:
			return parse_flag_set(r, kw_font_variant_numeric, sizeof(kw_font_variant_numeric) / sizeof(CssFlagKeyword), false, s.font_variant.numeric);
		case CSS_PROP_FONT_VARIANT_EAST_ASIAN:
			return parse_flag_set(r, kw_font_variant_east_asian, sizeof(kw_font_variant_east_asian) / sizeof(CssFlagKeyword), false, s.font_variant.east_asian);
		case CSS_PROP_TEXT_WRAP_STYLE:
			if (!kw_only(r, kw_text_wrap_style, v)) {
				return false;
			}
			s.text_wrap_style = (uint8_t)v;
			return true;
		case CSS_PROP_BOX_DECORATION_BREAK:
			if (!kw_only(r, kw_box_decoration_break, v)) {
				return false;
			}
			s.box_decoration_break = (uint8_t)v;
			return true;
		case CSS_PROP_HYPHENS:
			if (!kw_only(r, kw_hyphens, v)) {
				return false;
			}
			s.hyphens = (uint8_t)v;
			return true;
		case CSS_PROP_HYPHENATE_CHARACTER: {
			// auto | <string>
			if (r.accept_ident("auto")) {
				s.hyphenate_character = String();
				return r.at_end();
			}
			const CssToken *k = r.next();
			if (!k || k->type != CSS_TOKEN_STRING || !r.at_end()) {
				return false;
			}
			s.hyphenate_character = k->value;
			return true;
		}
		case CSS_PROP_QUOTES: {
			// auto | none | [<string> <string>]+
			s.quotes.clear();
			if (r.accept_ident("auto")) {
				s.quotes_mode = 0;
				return r.at_end();
			}
			if (r.accept_ident("none")) {
				s.quotes_mode = 1;
				return r.at_end();
			}
			Vector<String> pairs;
			while (!r.at_end()) {
				const CssToken *k = r.next();
				if (!k || k->type != CSS_TOKEN_STRING) {
					return false;
				}
				pairs.push_back(k->value);
			}
			if (pairs.is_empty() || (pairs.size() & 1) != 0) {
				return false;
			}
			s.quotes_mode = 2;
			s.quotes = pairs;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group19(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_HYPHENATE_LIMIT_CHARS: {
			// [ auto | <integer> ]{1,3}: the shortest word, the letters kept before the hyphen, after it
			int values[3] = { 0, 0, 0 };
			int count = 0;
			while (!r.at_end()) {
				if (count == 3) {
					return false;
				}
				if (r.accept_ident("auto")) {
					values[count++] = 0;
					continue;
				}
				double d = 0.0;
				if (!css_parse_number(r, ctx, d) || d < 1 || d != Math::floor(d)) {
					return false;
				}
				values[count++] = (int)MIN(d, 255.0);
			}
			if (count == 0) {
				return false;
			}
			s.hyphenate_limit_word = (uint8_t)values[0];
			s.hyphenate_limit_before = (uint8_t)values[1];
			s.hyphenate_limit_after = (uint8_t)values[2];
			return true;
		}
		case CSS_PROP__WEBKIT_LINE_CLAMP: {
			if (r.accept_ident("none")) {
				s.line_clamp = 0;
				return r.at_end();
			}
			int n = 0;
			if (!css_parse_integer(r, ctx, n) || n < 1 || !r.at_end()) {
				return false;
			}
			s.line_clamp = n;
			return true;
		}
		case CSS_PROP__WEBKIT_BOX_ORIENT:
			if (!kw_only(r, kw_box_orient, v)) {
				return false;
			}
			s.box_orient = (uint8_t)v;
			return true;

		// ---- Flex and alignment ----
		case CSS_PROP_FLEX_DIRECTION:
			if (!kw_only(r, kw_flex_direction, v)) {
				return false;
			}
			s.flex_direction = (FlexDirection)v;
			return true;
		case CSS_PROP_FLEX_WRAP:
			if (!kw_only(r, kw_flex_wrap, v)) {
				return false;
			}
			s.flex_wrap = (FlexWrap)v;
			return true;
		case CSS_PROP_FLEX_GROW:
		case CSS_PROP_FLEX_SHRINK: {
			double d = 0.0;
			if (!css_parse_number(r, ctx, d) || !r.at_end() || d < 0) {
				return false;
			}
			(p == CSS_PROP_FLEX_GROW ? s.flex_grow : s.flex_shrink) = (float)d;
			return true;
		}
		case CSS_PROP_FLEX_BASIS:
			if (r.accept_ident("content")) {
				s.flex_basis = Length::make(Length::MAX_CONTENT);
				return r.at_end();
			}
			return css_parse_length_percentage(r, ctx, s.flex_basis, LP_AUTO | LP_CONTENT_KEYWORDS | LP_FIT_CONTENT_FUNCTION | LP_NON_NEGATIVE) && r.at_end();
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group20(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	switch (p) {
		case CSS_PROP_ORDER: {
			int i = 0;
			if (!css_parse_integer(r, ctx, i) || !r.at_end()) {
				return false;
			}
			s.order = i;
			return true;
		}
		case CSS_PROP_JUSTIFY_CONTENT:
			return css_parse_align_value(r, s.justify_content, 0) && r.at_end();
		case CSS_PROP_ALIGN_CONTENT:
			return css_parse_align_value(r, s.align_content, 0) && r.at_end();
		case CSS_PROP_ALIGN_ITEMS:
			return css_parse_align_value(r, s.align_items, 1) && r.at_end();
		case CSS_PROP_ALIGN_SELF:
			return css_parse_align_value(r, s.align_self, 2) && r.at_end();
		case CSS_PROP_JUSTIFY_ITEMS:
			return css_parse_align_value(r, s.justify_items, 1) && r.at_end();
		case CSS_PROP_JUSTIFY_SELF:
			return css_parse_align_value(r, s.justify_self, 2) && r.at_end();
		case CSS_PROP_ROW_GAP:
			return css_parse_length_percentage(r, ctx, s.row_gap, LP_NORMAL | LP_NON_NEGATIVE) && r.at_end();
		case CSS_PROP_COLUMN_GAP:
			return css_parse_length_percentage(r, ctx, s.column_gap, LP_NORMAL | LP_NON_NEGATIVE) && r.at_end();

		// ---- Grid ----
		case CSS_PROP_GRID_TEMPLATE_COLUMNS:
			return css_parse_grid_track_list(r, ctx, s.grid_template_columns) && r.at_end();
		case CSS_PROP_GRID_TEMPLATE_ROWS:
			return css_parse_grid_track_list(r, ctx, s.grid_template_rows) && r.at_end();
		case CSS_PROP_GRID_TEMPLATE_AREAS: {
			GridTemplateAreas areas;
			if (r.accept_ident("none")) {
				s.grid_template_areas = areas;
				return r.at_end();
			}
			int cols = -1;
			while (!r.at_end()) {
				const CssToken *k = r.next();
				if (k->type != CSS_TOKEN_STRING) {
					return false;
				}
				Vector<String> cells = k->value.split_spaces();
				if (cells.is_empty() || (cols >= 0 && cells.size() != cols)) {
					return false;
				}
				cols = cells.size();
				for (const String &c : cells) {
					bool dots = !c.is_empty() && c.replace(".", "").is_empty();
					areas.cells.push_back(dots ? StringName() : StringName(c));
				}
				areas.rows++;
			}
			if (areas.rows == 0) {
				return false;
			}
			areas.columns = cols;
			s.grid_template_areas = areas;
			return true;
		}
		case CSS_PROP_GRID_AUTO_COLUMNS:
			return css_parse_grid_auto_tracks(r, ctx, s.grid_auto_columns) && r.at_end();
		case CSS_PROP_GRID_AUTO_ROWS:
			return css_parse_grid_auto_tracks(r, ctx, s.grid_auto_rows) && r.at_end();
		case CSS_PROP_GRID_AUTO_FLOW: {
			bool column = false, dense = false, got = false;
			while (!r.at_end()) {
				if (r.accept_ident("row")) {
					column = false;
				} else if (r.accept_ident("column")) {
					column = true;
				} else if (r.accept_ident("dense")) {
					dense = true;
				} else {
					return false;
				}
				got = true;
			}
			s.grid_auto_flow = (column ? GRID_AUTO_FLOW_COLUMN : GRID_AUTO_FLOW_ROW) | (dense ? GRID_AUTO_FLOW_DENSE : 0);
			return got;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group21(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	switch (p) {
		case CSS_PROP_GRID_ROW_START:
			return css_parse_grid_line(r, ctx, s.grid_row_start) && r.at_end();
		case CSS_PROP_GRID_ROW_END:
			return css_parse_grid_line(r, ctx, s.grid_row_end) && r.at_end();
		case CSS_PROP_GRID_COLUMN_START:
			return css_parse_grid_line(r, ctx, s.grid_column_start) && r.at_end();
		case CSS_PROP_GRID_COLUMN_END:
			return css_parse_grid_line(r, ctx, s.grid_column_end) && r.at_end();

		// ---- Transitions and animations ----
		case CSS_PROP_TRANSITION_PROPERTY: {
			Vector<StringName> names;
			if (r.accept_ident("none")) {
				if (!r.at_end()) {
					return false;
				}
				s.transitions.clear();
				ensure_transitions(s);
				s.transitions.write[0].property = SNAME("none");
				return true;
			}
			if (!parse_list(r, names, [&](TokenReader &part, StringName &n) {
					const CssToken *k = part.next();
					if (!k || k->type != CSS_TOKEN_IDENT || css_ascii_eq(k->value, "none")) {
						return false;
					}
					n = StringName(k->value.begins_with("--") ? k->value : k->value.to_lower());
					return true;
				})) {
				return false;
			}
			Vector<TransitionDef> old = s.transitions;
			s.transitions.clear();
			for (int i = 0; i < names.size(); i++) {
				TransitionDef d = old.is_empty() ? TransitionDef() : old[i % old.size()];
				d.property = names[i];
				s.transitions.push_back(d);
			}
			return true;
		}
		case CSS_PROP_TRANSITION_DURATION:
		case CSS_PROP_TRANSITION_DELAY:
		case CSS_PROP_ANIMATION_DURATION:
		case CSS_PROP_ANIMATION_DELAY: {
			Vector<double> times;
			bool is_duration = p == CSS_PROP_TRANSITION_DURATION || p == CSS_PROP_ANIMATION_DURATION;
			if (!parse_list(r, times, [&](TokenReader &part, double &t) {
					if (!css_parse_time(part, ctx, t)) {
						return false;
					}
					return !is_duration || t >= 0;
				})) {
				return false;
			}
			if (p == CSS_PROP_TRANSITION_DURATION || p == CSS_PROP_TRANSITION_DELAY) {
				ensure_transitions(s);
				for (int i = 0; i < s.transitions.size(); i++) {
					(is_duration ? s.transitions.write[i].duration : s.transitions.write[i].delay) = (float)times[i % times.size()];
				}
			} else {
				ensure_animations(s);
				for (int i = 0; i < s.animations.size(); i++) {
					(is_duration ? s.animations.write[i].duration : s.animations.write[i].delay) = (float)times[i % times.size()];
				}
			}
			return true;
		}
		case CSS_PROP_TRANSITION_TIMING_FUNCTION:
		case CSS_PROP_ANIMATION_TIMING_FUNCTION: {
			Vector<EasingFunction> items;
			if (!parse_list(r, items, [&](TokenReader &part, EasingFunction &e) { return css_parse_easing(part, ctx, e); })) {
				return false;
			}
			if (p == CSS_PROP_TRANSITION_TIMING_FUNCTION) {
				ensure_transitions(s);
				for (int i = 0; i < s.transitions.size(); i++) {
					s.transitions.write[i].easing = items[i % items.size()];
				}
			} else {
				ensure_animations(s);
				for (int i = 0; i < s.animations.size(); i++) {
					s.animations.write[i].easing = items[i % items.size()];
				}
			}
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group22(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	switch (p) {
		case CSS_PROP_TRANSITION_BEHAVIOR: {
			Vector<bool> items;
			if (!parse_list(r, items, [&](TokenReader &part, bool &b) {
					if (part.accept_ident("normal")) {
						b = false;
						return true;
					}
					if (part.accept_ident("allow-discrete")) {
						b = true;
						return true;
					}
					return false;
				})) {
				return false;
			}
			ensure_transitions(s);
			for (int i = 0; i < s.transitions.size(); i++) {
				s.transitions.write[i].allow_discrete = items[i % items.size()];
			}
			return true;
		}
		case CSS_PROP_ANIMATION_NAME: {
			Vector<StringName> names;
			if (!parse_list(r, names, [&](TokenReader &part, StringName &n) {
					const CssToken *k = part.next();
					if (!k || (k->type != CSS_TOKEN_IDENT && k->type != CSS_TOKEN_STRING)) {
						return false;
					}
					n = css_ascii_eq(k->value, "none") && k->type == CSS_TOKEN_IDENT ? StringName() : StringName(k->value);
					return true;
				})) {
				return false;
			}
			Vector<AnimationDef> old = s.animations;
			s.animations.clear();
			for (int i = 0; i < names.size(); i++) {
				AnimationDef d = old.is_empty() ? AnimationDef() : old[i % old.size()];
				d.name = names[i];
				s.animations.push_back(d);
			}
			return true;
		}
		case CSS_PROP_ANIMATION_ITERATION_COUNT: {
			Vector<float> items;
			if (!parse_list(r, items, [&](TokenReader &part, float &f) {
					if (part.accept_ident("infinite")) {
						f = INFINITY;
						return true;
					}
					double d = 0.0;
					if (!css_parse_number(part, ctx, d) || d < 0) {
						return false;
					}
					f = (float)d;
					return true;
				})) {
				return false;
			}
			ensure_animations(s);
			for (int i = 0; i < s.animations.size(); i++) {
				s.animations.write[i].iteration_count = items[i % items.size()];
			}
			return true;
		}
		case CSS_PROP_ANIMATION_DIRECTION:
		case CSS_PROP_ANIMATION_FILL_MODE:
		case CSS_PROP_ANIMATION_PLAY_STATE: {
			Vector<int> items;
			if (!parse_list(r, items, [&](TokenReader &part, int &out) {
					if (p == CSS_PROP_ANIMATION_DIRECTION) {
						return read_kw(part, kw_anim_direction, out);
					}
					if (p == CSS_PROP_ANIMATION_FILL_MODE) {
						return read_kw(part, kw_anim_fill, out);
					}
					static const CssKeyword ps[] = { { "running", 0 }, { "paused", 1 } };
					return read_kw(part, ps, out);
				})) {
				return false;
			}
			ensure_animations(s);
			for (int i = 0; i < s.animations.size(); i++) {
				int val = items[i % items.size()];
				if (p == CSS_PROP_ANIMATION_DIRECTION) {
					s.animations.write[i].direction = (uint8_t)val;
				} else if (p == CSS_PROP_ANIMATION_FILL_MODE) {
					s.animations.write[i].fill_mode = (uint8_t)val;
				} else {
					s.animations.write[i].paused = val != 0;
				}
			}
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group23(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_CONTENT:
			return parse_content(r, ctx, s);
		case CSS_PROP_COUNTER_RESET:
			return parse_counter_ops(r, ctx, 0, s.counter_reset, true);
		case CSS_PROP_COUNTER_INCREMENT:
			return parse_counter_ops(r, ctx, 1, s.counter_increment);
		case CSS_PROP_COUNTER_SET:
			return parse_counter_ops(r, ctx, 0, s.counter_set);
		case CSS_PROP_CONTENT_VISIBILITY:
			if (!kw_only(r, kw_content_visibility, v)) {
				return false;
			}
			s.content_visibility = (ContentVisibility)v;
			return true;
		case CSS_PROP_CONTAIN: {
			// none | strict | content | [ [ size | inline-size ] || layout || style || paint ]
			uint8_t bits = 0;
			bool have_keyword = false;
			while (!r.at_end()) {
				if (!read_kw(r, kw_contain, v)) {
					return false;
				}
				if (v == CONTAIN_KEYWORD_NONE || v == CONTAIN_KEYWORD_STRICT || v == CONTAIN_KEYWORD_CONTENT) {
					if (have_keyword || !r.at_end()) {
						return false; // these stand alone
					}
					s.contain = v == CONTAIN_KEYWORD_NONE ? 0 : v == CONTAIN_KEYWORD_STRICT ? (CONTAIN_SIZE | CONTAIN_LAYOUT | CONTAIN_STYLE | CONTAIN_PAINT)
																							: (CONTAIN_LAYOUT | CONTAIN_STYLE | CONTAIN_PAINT);
					return true;
				}
				// each keyword once, and size and inline-size are alternatives
				if ((bits & v) || ((v & (CONTAIN_SIZE | CONTAIN_INLINE_SIZE)) && (bits & (CONTAIN_SIZE | CONTAIN_INLINE_SIZE)))) {
					return false;
				}
				bits |= v;
				have_keyword = true;
			}
			if (!have_keyword) {
				return false;
			}
			s.contain = bits;
			return true;
		}
		case CSS_PROP_CONTAIN_INTRINSIC_WIDTH:
			return parse_contain_intrinsic(r, ctx, s.contain_intrinsic[0]);
		case CSS_PROP_CONTAIN_INTRINSIC_HEIGHT:
			return parse_contain_intrinsic(r, ctx, s.contain_intrinsic[1]);
		case CSS_PROP_CONTAINER_TYPE: {
			// normal | [ size | inline-size ] || anchored (Chrome 143 shipped anchored; it combines with a size type)
			bool anchored = false, have_size = false, have_normal = false;
			ContainerType type = CONTAINER_NORMAL;
			while (!r.at_end()) {
				const CssToken *k = r.peek();
				if (!k || k->type != CSS_TOKEN_IDENT) {
					return false;
				}
				if (css_ascii_eq(k->value, "anchored")) {
					if (anchored) {
						return false;
					}
					anchored = true;
					r.next();
				} else {
					if (have_size || have_normal || !read_kw(r, kw_container_type, v)) {
						return false;
					}
					type = (ContainerType)v;
					have_size = type != CONTAINER_NORMAL;
					have_normal = type == CONTAINER_NORMAL;
				}
			}
			if ((have_normal && anchored) || (!have_size && !have_normal && !anchored)) {
				return false;
			}
			s.container_type = type;
			s.container_anchored = anchored;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group24(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP__GODOT_EDGE_COLOR:
			return css_parse_color(r, ctx, s.edge_color) && r.at_end();
		case CSS_PROP_COLOR_SCHEME: {
			// normal | [ light | dark | <custom-ident> ]+ && only?
			uint8_t bits = 0;
			if (r.accept_ident("normal")) {
				if (!r.at_end()) {
					return false;
				}
			} else {
				bool any = false;
				while (!r.at_end()) {
					const CssToken *k = r.next();
					if (!k || k->type != CSS_TOKEN_IDENT) {
						return false;
					}
					const String w = k->value.to_lower();
					if (w == "light") {
						bits |= ComputedStyle::COLOR_SCHEME_LIGHT;
					} else if (w == "dark") {
						bits |= ComputedStyle::COLOR_SCHEME_DARK;
					} else if (w == "only") {
						bits |= ComputedStyle::COLOR_SCHEME_ONLY;
					} else if (is_css_wide_keyword(w) || w == "normal" || w == "default") {
						return false;
					}
					any = true;
				}
				if (!any) {
					return false;
				}
			}
			s.color_scheme = bits;
			s.scheme_dark = css_resolve_scheme_dark(bits, ctx.prefers_dark);
			return true;
		}
		case CSS_PROP__GODOT_FOCUS_WRAP:
			if (!kw_only(r, kw_focus_wrap, v)) {
				return false;
			}
			s.focus_wrap = (uint8_t)v;
			return true;
		case CSS_PROP__GODOT_LAYER:
			if (!kw_only(r, kw_godot_layer, v)) {
				return false;
			}
			s.godot_layer = (uint8_t)v;
			return true;
		case CSS_PROP__GODOT_HAPTIC:
			if (!kw_only(r, kw_haptic, v)) {
				return false;
			}
			s.haptic = (uint8_t)v;
			return true;
		case CSS_PROP__GODOT_SOUND_HOVER:
		case CSS_PROP__GODOT_SOUND_PRESS:
		case CSS_PROP__GODOT_SOUND_FOCUS:
		case CSS_PROP__GODOT_SOUND_OPEN:
		case CSS_PROP__GODOT_SOUND_CLOSE:
		case CSS_PROP__GODOT_SOUND_CHANGE:
		case CSS_PROP__GODOT_SOUND_DRAG:
		case CSS_PROP__GODOT_SOUND_DROP:
		case CSS_PROP__GODOT_SOUND_ERROR:
		case CSS_PROP__GODOT_SOUND_TYPE:
			return parse_sound_ref(r, ctx, s.sound[p - CSS_PROP__GODOT_SOUND_HOVER]);
		case CSS_PROP__GODOT_TEXT_EFFECT:
			return css_parse_text_effects(r, ctx, s.text_effect);
		case CSS_PROP__GODOT_TYPEWRITER: {
			// none | [ <time> | <number>cps ] [ grapheme | character | word | line ]?: how long a unit of text takes to appear.
			s.typewriter_interval = 0.0f;
			s.typewriter_unit = 0;
			if (r.accept_ident("none")) {
				return r.at_end();
			}
			static const CssKeyword units[] = { { "grapheme", 0 }, { "character", 0 }, { "word", 1 }, { "line", 2 } };
			bool have_time = false, have_unit = false;
			while (!r.at_end()) {
				const CssToken *k = r.peek();
				if (k->type == CSS_TOKEN_IDENT) {
					const int u = css_find_keyword(k->value, units);
					if (u < 0 || have_unit) {
						return false;
					}
					s.typewriter_unit = (uint8_t)u;
					have_unit = true;
					r.next();
				} else if (k->type == CSS_TOKEN_DIMENSION && css_ascii_eq(k->value, "cps")) {
					if (have_time || k->number <= 0.0) {
						return false;
					}
					s.typewriter_interval = (float)(1.0 / k->number);
					have_time = true;
					r.next();
				} else {
					double t = 0.0;
					if (have_time || !css_parse_time(r, ctx, t) || t < 0.0) {
						return false;
					}
					s.typewriter_interval = (float)t;
					have_time = true;
				}
			}
			return have_time;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group25(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	switch (p) {
		case CSS_PROP__GODOT_TYPEWRITER_PAUSES: {
			// none | [ <string> <time> ]#: after any of the characters of the string, the reveal waits that long.
			s.typewriter_pauses.clear();
			if (r.accept_ident("none")) {
				return r.at_end();
			}
			while (!r.at_end()) {
				const CssToken *k = r.peek();
				if (k->type != CSS_TOKEN_STRING || k->value.is_empty()) {
					return false;
				}
				ComputedStyle::TypewriterPause pause;
				pause.chars = k->value;
				r.next();
				double t = 0.0;
				if (!css_parse_time(r, ctx, t) || t < 0.0) {
					return false;
				}
				pause.seconds = (float)t;
				s.typewriter_pauses.push_back(pause);
				r.accept(CSS_TOKEN_COMMA);
				if (s.typewriter_pauses.size() > 16) {
					return false;
				}
			}
			return !s.typewriter_pauses.is_empty();
		}
		case CSS_PROP__GODOT_TYPEWRITER_SPEED: {
			// <number>: a factor on how fast the typewriter goes inside the element (2 twice as fast, 0.5 half).
			double d = 0.0;
			if (!css_parse_number(r, ctx, d) || !r.at_end() || d <= 0.0) {
				return false;
			}
			s.typewriter_speed = (float)CLAMP(d, 0.01, 100.0);
			return true;
		}
		case CSS_PROP__GODOT_SOUND_VOLUME: {
			// <number> | <number>db | <percentage>: a gain.
			const CssToken *k = r.peek();
			if (!k) {
				return false;
			}
			if (k->type == CSS_TOKEN_DIMENSION && css_ascii_eq(k->value, "db")) {
				s.sound_volume = (float)Math::db_to_linear(k->number);
				r.next();
				return r.at_end();
			}
			if (k->type == CSS_TOKEN_PERCENTAGE) {
				if (k->number < 0) {
					return false;
				}
				s.sound_volume = (float)(k->number / 100.0);
				r.next();
				return r.at_end();
			}
			double d = 0.0;
			if (!css_parse_number(r, ctx, d) || !r.at_end() || d < 0.0) {
				return false;
			}
			s.sound_volume = (float)d;
			return true;
		}
		case CSS_PROP__GODOT_SOUND_PITCH: {
			// <number> [<number>]: a pitch scale, or the two ends of a range the pitch is picked from at random.
			double a = 0.0, b = 0.0;
			if (!css_parse_number(r, ctx, a) || a <= 0.0) {
				return false;
			}
			b = a;
			if (!r.at_end() && (!css_parse_number(r, ctx, b) || b <= 0.0)) {
				return false;
			}
			if (!r.at_end()) {
				return false;
			}
			s.sound_pitch_min = (float)MIN(a, b);
			s.sound_pitch_max = (float)MAX(a, b);
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group26(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_SCROLL_BEHAVIOR:
			if (!kw_only(r, kw_scroll_behavior, v)) {
				return false;
			}
			s.scroll_behavior = (uint8_t)v;
			return true;
		case CSS_PROP_SCROLL_SNAP_TYPE: {
			int strict = 0;
			if (r.accept_ident("none")) {
				v = 0;
			} else if (!read_kw(r, kw_snap_axis, v) || (!r.at_end() && !read_kw(r, kw_snap_strict, strict))) {
				return false;
			}
			if (!r.at_end()) {
				return false;
			}
			s.scroll_snap_axis = (uint8_t)v;
			s.scroll_snap_strict = v ? (uint8_t)strict : 0;
			return true;
		}
		case CSS_PROP_SCROLL_SNAP_ALIGN: {
			int a = 0, b = 0;
			if (!read_kw(r, kw_snap_align, a)) {
				return false;
			}
			b = a;
			if (!r.at_end() && !read_kw(r, kw_snap_align, b)) {
				return false;
			}
			if (!r.at_end()) {
				return false;
			}
			s.scroll_snap_align[0] = (uint8_t)a;
			s.scroll_snap_align[1] = (uint8_t)b;
			return true;
		}
		case CSS_PROP_SCROLL_SNAP_STOP:
			if (!kw_only(r, kw_snap_stop, v)) {
				return false;
			}
			s.scroll_snap_stop = (uint8_t)v;
			return true;
		case CSS_PROP_OVERFLOW_ANCHOR:
			if (!kw_only(r, kw_overflow_anchor, v)) {
				return false;
			}
			s.overflow_anchor = (uint8_t)v;
			return true;
		case CSS_PROP__GODOT_SCROLL_FOLLOW:
			if (!kw_only(r, kw_scroll_follow, v)) {
				return false;
			}
			s.scroll_follow = (uint8_t)v;
			return true;
		case CSS_PROP_OVERSCROLL_BEHAVIOR_X:
		case CSS_PROP_OVERSCROLL_BEHAVIOR_Y:
			if (!kw_only(r, kw_overscroll, v)) {
				return false;
			}
			s.overscroll_behavior[p == CSS_PROP_OVERSCROLL_BEHAVIOR_X ? 0 : 1] = (uint8_t)v;
			return true;
		case CSS_PROP_SCROLLBAR_WIDTH:
			if (!kw_only(r, kw_scrollbar_width, v)) {
				return false;
			}
			s.scrollbar_width = (uint8_t)v;
			return true;
		case CSS_PROP_SCROLLBAR_COLOR: {
			if (r.accept_ident("auto")) {
				if (!r.at_end()) {
					return false;
				}
				s.scrollbar_color_auto = true;
				return true;
			}
			Color thumb, track;
			if (!css_parse_color(r, ctx, thumb) || !css_parse_color(r, ctx, track) || !r.at_end()) {
				return false;
			}
			s.scrollbar_color_auto = false;
			s.scrollbar_thumb_color = thumb;
			s.scrollbar_track_color = track;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group27(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_SCROLLBAR_GUTTER: {
			if (r.accept_ident("auto")) {
				if (!r.at_end()) {
					return false;
				}
				s.scrollbar_gutter = 0;
				return true;
			}
			uint8_t bits = 0;
			while (!r.at_end()) {
				if (r.accept_ident("stable")) {
					bits |= ComputedStyle::SCROLLBAR_GUTTER_STABLE;
				} else if (r.accept_ident("both-edges")) {
					bits |= ComputedStyle::SCROLLBAR_GUTTER_BOTH_EDGES;
				} else {
					return false;
				}
			}
			if (!(bits & ComputedStyle::SCROLLBAR_GUTTER_STABLE)) {
				return false; // both-edges alone is not valid
			}
			s.scrollbar_gutter = bits;
			return true;
		}
		case CSS_PROP_SCROLL_TIMELINE_NAME:
		case CSS_PROP_VIEW_TIMELINE_NAME: {
			const CssToken *k = r.next();
			if (!k || k->type != CSS_TOKEN_IDENT || !r.at_end()) {
				return false;
			}
			StringName name;
			if (k->value.begins_with("--")) {
				name = StringName(k->value);
			} else if (!css_ascii_eq(k->value, "none")) {
				return false;
			}
			(p == CSS_PROP_SCROLL_TIMELINE_NAME ? s.scroll_timeline_name : s.view_timeline_name) = name;
			return true;
		}
		case CSS_PROP_SCROLL_TIMELINE_AXIS:
		case CSS_PROP_VIEW_TIMELINE_AXIS:
			if (!kw_only(r, kw_timeline_axis, v)) {
				return false;
			}
			(p == CSS_PROP_SCROLL_TIMELINE_AXIS ? s.scroll_timeline_axis : s.view_timeline_axis) = (uint8_t)v;
			return true;
		case CSS_PROP_VIEW_TIMELINE_INSET: {
			Length a = Length::make(Length::AUTO), b;
			if (!r.accept_ident("auto") && !css_parse_length_percentage(r, ctx, a)) {
				return false;
			}
			b = a;
			if (!r.at_end()) {
				if (r.accept_ident("auto")) {
					b = Length::make(Length::AUTO);
				} else if (!css_parse_length_percentage(r, ctx, b)) {
					return false;
				}
			}
			if (!r.at_end()) {
				return false;
			}
			TimelineInset inset;
			inset.v[0] = a;
			inset.v[1] = b;
			s.set_rare(&RareStyle::view_timeline_inset, inset);
			return true;
		}
		case CSS_PROP_TIMELINE_SCOPE: {
			Vector<StringName> names;
			if (r.accept_ident("none")) {
				if (!r.at_end()) {
					return false;
				}
				s.timeline_scope = names;
				return true;
			}
			if (r.accept_ident("all")) {
				if (!r.at_end()) {
					return false;
				}
				names.push_back(SNAME("all"));
				s.timeline_scope = names;
				return true;
			}
			while (!r.at_end()) {
				const CssToken *k = r.next();
				if (k->type != CSS_TOKEN_IDENT || !k->value.begins_with("--")) {
					return false;
				}
				names.push_back(StringName(k->value));
				r.accept(CSS_TOKEN_COMMA);
			}
			if (names.is_empty()) {
				return false;
			}
			s.timeline_scope = names;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group28(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	switch (p) {
		case CSS_PROP_ANIMATION_TIMELINE: {
			Vector<TimelineRef> items;
			if (!parse_list(r, items, [&](TokenReader &part, TimelineRef &t) { return parse_timeline_ref(part, ctx, t); })) {
				return false;
			}
			ensure_animations(s);
			for (int i = 0; i < s.animations.size(); i++) {
				s.animations.write[i].timeline = items[i % items.size()];
			}
			return true;
		}
		case CSS_PROP_ANIMATION_RANGE_START:
		case CSS_PROP_ANIMATION_RANGE_END: {
			Vector<RangePoint> items;
			if (!parse_list(r, items, [&](TokenReader &part, RangePoint &t) { return parse_range_point(part, ctx, t); })) {
				return false;
			}
			ensure_animations(s);
			for (int i = 0; i < s.animations.size(); i++) {
				(p == CSS_PROP_ANIMATION_RANGE_START ? s.animations.write[i].range_start : s.animations.write[i].range_end) = items[i % items.size()];
			}
			return true;
		}
		case CSS_PROP__GODOT_HOLD_DURATION: {
			double seconds = 0.0;
			if (!css_parse_time(r, ctx, seconds) || !r.at_end() || seconds < 0.0) {
				return false;
			}
			s.hold_duration = (float)seconds;
			return true;
		}
		case CSS_PROP__GODOT_FOCUS_GROUP: {
			// none | group [up | down | left | right]*: the directions are the exits.
			uint8_t bits = 0;
			if (r.accept_ident("none")) {
				s.focus_group = 0;
				return r.at_end();
			}
			if (!r.accept_ident("group")) {
				return false;
			}
			bits = ComputedStyle::FOCUS_GROUP;
			while (!r.at_end()) {
				if (r.accept_ident("up")) {
					bits |= ComputedStyle::FOCUS_GROUP_EXIT_UP;
				} else if (r.accept_ident("down")) {
					bits |= ComputedStyle::FOCUS_GROUP_EXIT_DOWN;
				} else if (r.accept_ident("left")) {
					bits |= ComputedStyle::FOCUS_GROUP_EXIT_LEFT;
				} else if (r.accept_ident("right")) {
					bits |= ComputedStyle::FOCUS_GROUP_EXIT_RIGHT;
				} else {
					return false;
				}
			}
			s.focus_group = bits;
			return true;
		}
		case CSS_PROP_NAV_UP:
		case CSS_PROP_NAV_DOWN:
		case CSS_PROP_NAV_LEFT:
		case CSS_PROP_NAV_RIGHT: {
			// auto | #<id>: the element a direction goes to from this one (CSS UI 4 draft; the draft's target-name is not read).
			NavTargets targets = s.rare().nav_target;
			StringName &target = targets.v[p - CSS_PROP_NAV_UP];
			if (r.accept_ident("auto")) {
				target = StringName();
				s.set_rare(&RareStyle::nav_target, targets);
				return r.at_end();
			}
			const CssToken *k = r.next();
			if (!k || k->type != CSS_TOKEN_HASH || k->value.is_empty() || !r.at_end()) {
				return false;
			}
			target = StringName(k->value);
			s.set_rare(&RareStyle::nav_target, targets);
			return true;
		}
		case CSS_PROP_CONTAINER_NAME: {
			// none | <custom-ident>+
			Vector<StringName> names;
			if (r.accept_ident("none")) {
				s.container_names = names;
				return r.at_end();
			}
			while (!r.at_end()) {
				const CssToken *k = r.next();
				const String lower = k->type == CSS_TOKEN_IDENT ? k->value.to_lower() : String();
				if (k->type != CSS_TOKEN_IDENT || lower == "none" || lower == "and" || lower == "or" || lower == "not" || lower == "default" || is_css_wide_keyword(lower)) {
					return false;
				}
				names.push_back(StringName(k->value));
			}
			if (names.is_empty()) {
				return false;
			}
			s.container_names = names;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group29(CssProp p, TokenReader &r, [[maybe_unused]] const StyleContext &ctx, ComputedStyle &s) {
	switch (p) {
		case CSS_PROP_ANCHOR_NAME: {
			// none | <dashed-ident>#
			Vector<StringName> names;
			if (r.accept_ident("none")) {
				s.anchor_names = names;
				return r.at_end();
			}
			TokenReader part;
			while (r.split_comma(part)) {
				const CssToken *k = part.next();
				if (!k || k->type != CSS_TOKEN_IDENT || !k->value.begins_with("--") || !part.at_end()) {
					return false;
				}
				names.push_back(StringName(k->value));
			}
			if (names.is_empty()) {
				return false;
			}
			s.anchor_names = names;
			return true;
		}
		case CSS_PROP_ANCHOR_SCOPE: {
			// none | all | <dashed-ident>#
			Vector<StringName> names;
			if (r.accept_ident("none")) {
				s.anchor_scope_all = false;
				s.anchor_scope_names = names;
				return r.at_end();
			}
			if (r.accept_ident("all")) {
				if (!r.at_end()) {
					return false;
				}
				s.anchor_scope_all = true;
				s.anchor_scope_names = names;
				return true;
			}
			TokenReader part;
			while (r.split_comma(part)) {
				const CssToken *k = part.next();
				if (!k || k->type != CSS_TOKEN_IDENT || !k->value.begins_with("--") || !part.at_end()) {
					return false;
				}
				names.push_back(StringName(k->value));
			}
			if (names.is_empty()) {
				return false;
			}
			s.anchor_scope_all = false;
			s.anchor_scope_names = names;
			return true;
		}
		case CSS_PROP_POSITION_ANCHOR: {
			// normal | auto | none | <dashed-ident>
			if (r.accept_ident("normal")) {
				s.position_anchor = StringName();
				s.position_anchor_none = false;
				s.position_anchor_auto = false;
				return r.at_end();
			}
			if (r.accept_ident("auto")) {
				s.position_anchor = StringName();
				s.position_anchor_none = false;
				s.position_anchor_auto = true;
				return r.at_end();
			}
			if (r.accept_ident("none")) {
				s.position_anchor = StringName();
				s.position_anchor_none = true;
				s.position_anchor_auto = false;
				return r.at_end();
			}
			const CssToken *k = r.next();
			if (!k || k->type != CSS_TOKEN_IDENT || !k->value.begins_with("--") || !r.at_end()) {
				return false;
			}
			s.position_anchor = StringName(k->value);
			s.position_anchor_none = false;
			s.position_anchor_auto = false;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_group30(CssProp p, TokenReader &r, [[maybe_unused]] const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_POSITION_AREA: {
			if (r.accept_ident("none")) {
				s.position_area = PositionArea();
				return r.at_end();
			}
			PositionArea area;
			if (!css_parse_position_area(r, area) || !r.at_end()) {
				return false;
			}
			s.position_area = area;
			return true;
		}
		case CSS_PROP_POSITION_TRY_FALLBACKS: {
			Vector<PositionTryOption> list;
			if (!css_parse_position_try_fallbacks(r, list)) {
				return false;
			}
			s.position_try_fallbacks = list;
			return true;
		}
		case CSS_PROP_POSITION_TRY_ORDER: {
			static const CssKeyword kw_try_order[] = { { "normal", 0 }, { "most-width", 1 }, { "most-height", 2 }, { "most-block-size", 3 }, { "most-inline-size", 4 } };
			if (!kw_only(r, kw_try_order, v)) {
				return false;
			}
			s.position_try_order = (uint8_t)v;
			return true;
		}
		case CSS_PROP_POSITION_VISIBILITY: {
			// always | [ anchors-valid || anchors-visible || no-overflow ]
			if (r.accept_ident("always")) {
				s.position_visibility = ComputedStyle::POSITION_VISIBILITY_ALWAYS;
				return r.at_end();
			}
			uint8_t bits = 0;
			while (!r.at_end()) {
				if (r.accept_ident("anchors-valid")) {
					bits |= ComputedStyle::POSITION_VISIBILITY_ANCHORS_VALID;
				} else if (r.accept_ident("anchors-visible")) {
					bits |= ComputedStyle::POSITION_VISIBILITY_ANCHORS_VISIBLE;
				} else if (r.accept_ident("no-overflow")) {
					bits |= ComputedStyle::POSITION_VISIBILITY_NO_OVERFLOW;
				} else {
					return false;
				}
			}
			if (bits == 0) {
				return false;
			}
			s.position_visibility = bits;
			return true;
		}
		case CSS_PROP_VIEW_TRANSITION_NAME: {
			// none | <custom-ident>
			if (r.accept_ident("none")) {
				s.view_transition_name = StringName();
				return r.at_end();
			}
			const CssToken *k = r.next();
			const String lower = k && k->type == CSS_TOKEN_IDENT ? k->value.to_lower() : String();
			if (!k || k->type != CSS_TOKEN_IDENT || lower == "auto" || lower == "match-element" || is_css_wide_keyword(lower) || !r.at_end()) {
				return false;
			}
			s.view_transition_name = StringName(k->value);
			return true;
		}
		case CSS_PROP_APPEARANCE:
			if (!kw_only(r, kw_appearance, v)) {
				return false;
			}
			s.appearance = (uint8_t)v;
			return true;
		default:
			return -1;
	}
}

// The WillChangeFlags of one property named in will-change (lower case): the ones that make a stacking context in Chrome 159 (measured: the
// element's descendants with a negative z-index paint above its background), and those of them that make it the containing block of absolute descendants.
static uint8_t will_change_flags_of(const String &p_name) {
	static const char *const containing[] = { "transform", "-webkit-transform", "translate", "rotate", "scale", "offset-path", "filter", "-webkit-filter", "backdrop-filter", "perspective", "-webkit-perspective", "contain", "position", "transform-style", "-webkit-transform-style" };
	static const char *const stacking[] = { "opacity", "clip-path", "mask", "-webkit-mask", "mask-image", "-webkit-mask-image", "-webkit-mask-box-image", "mix-blend-mode", "isolation", "view-transition-name" };
	for (const char *n : containing) {
		if (p_name == n) {
			return WILL_CHANGE_STACKING | WILL_CHANGE_CONTAINING_BLOCK;
		}
	}
	for (const char *n : stacking) {
		if (p_name == n) {
			return WILL_CHANGE_STACKING;
		}
	}
	return 0;
}

_NO_INLINE_ int css_apply_longhand_group31(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s) {
	int v = 0;
	switch (p) {
		case CSS_PROP_RESIZE:
			if (!kw_only(r, kw_resize, v)) {
				return false;
			}
			s.resize = (uint8_t)v;
			return true;
		case CSS_PROP_WILL_CHANGE: {
			// auto | <animateable-feature>#, where a feature is scroll-position, contents or a custom ident that is not one of the reserved words (Chrome refuses `none` and `all`).
			if (r.accept_ident("auto")) {
				if (!r.at_end()) {
					return false;
				}
				s.set_rare(&RareStyle::will_change, String());
				s.set_rare(&RareStyle::will_change_flags, (uint8_t)0);
				return true;
			}
			String text;
			uint8_t flags = 0;
			while (true) {
				const CssToken *k = r.next();
				if (!k || k->type != CSS_TOKEN_IDENT) {
					return false;
				}
				const String name = k->value.to_lower();
				if (name == "auto" || name == "none" || name == "all" || name == "default" || name == "initial" || name == "inherit" || name == "unset" || name == "revert" || name == "revert-layer" || name == "will-change") {
					return false;
				}
				flags |= will_change_flags_of(name);
				text += (text.is_empty() ? "" : ", ") + k->value;
				if (r.at_end()) {
					break;
				}
				if (!r.accept(CSS_TOKEN_COMMA)) {
					return false;
				}
			}
			s.set_rare(&RareStyle::will_change, text);
			s.set_rare(&RareStyle::will_change_flags, flags);
			return true;
		}
		case CSS_PROP_ACCENT_COLOR:
		case CSS_PROP_CARET_COLOR: {
			const bool accent = p == CSS_PROP_ACCENT_COLOR;
			if (r.accept_ident("auto")) {
				(accent ? s.accent_auto : s.caret_auto) = true;
				return r.at_end();
			}
			if (!css_parse_color(r, ctx, accent ? s.accent_color : s.caret_color) || !r.at_end()) {
				return false;
			}
			(accent ? s.accent_auto : s.caret_auto) = false;
			return true;
		}
		default:
			return -1;
	}
}

_NO_INLINE_ int css_apply_longhand_search(CssProp p, TokenReader &r, const StyleContext &ctx, ComputedStyle &s, const CssToken *p_tokens, int p_count) {
	int handled = -1;
	if (handled < 0) {
		handled = css_apply_longhand_group0(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group1(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group2(p, r, ctx, s, p_tokens, p_count);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group3(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group4(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group5(p, r, ctx, s, p_tokens, p_count);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group6(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group7(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group8(p, r, ctx, s, p_tokens, p_count);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group9(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group10(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group11(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group12(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group13(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group14(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group15(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group16(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group17(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group18(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group19(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group20(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group21(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group22(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group23(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group24(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group25(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group26(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group27(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group28(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group29(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group30(p, r, ctx, s);
	}
	if (handled < 0) {
		handled = css_apply_longhand_group31(p, r, ctx, s);
	}
	return handled;
}

bool css_apply_longhand_impl(CssProp p, const CssToken *p_tokens, int p_count, const StyleContext &ctx) {
	p = css_logical_to_physical(p, ctx.rtl, ctx.wm);
	ComputedStyle &s = *ctx.style;
	TokenReader r(p_tokens, p_count);
	int v = 0;

	if (p >= CSS_PROP_CLIP_PATH && p <= CSS_PROP_PAINT_ORDER) {
		const int handled = css_apply_masking_longhand(p, r, ctx, s);
		if (handled >= 0) {
			return handled == 1;
		}
	}
	if (p >= CSS_PROP_OFFSET_PATH && p <= CSS_PROP_OFFSET_POSITION) {
		const int handled = css_apply_motion_longhand(p, r, ctx, s);
		if (handled >= 0) {
			return handled == 1;
		}
	}
	if (p >= CSS_PROP_TOP && p <= CSS_PROP_LEFT) {
		return css_parse_length_percentage(r, ctx, s.inset[p - CSS_PROP_TOP], LP_AUTO) && r.at_end();
	}
	if (p >= CSS_PROP_MARGIN_TOP && p <= CSS_PROP_MARGIN_LEFT) {
		return css_parse_length_percentage(r, ctx, s.margin[p - CSS_PROP_MARGIN_TOP], LP_AUTO) && r.at_end();
	}
	if (p >= CSS_PROP_PADDING_TOP && p <= CSS_PROP_PADDING_LEFT) {
		return css_parse_length_percentage(r, ctx, s.padding[p - CSS_PROP_PADDING_TOP], LP_NON_NEGATIVE) && r.at_end();
	}
	if (p >= CSS_PROP_BORDER_TOP_WIDTH && p <= CSS_PROP_BORDER_LEFT_WIDTH) {
		return parse_border_width(r, ctx, s.border_width[p - CSS_PROP_BORDER_TOP_WIDTH]) && r.at_end();
	}
	if (p >= CSS_PROP_SCROLL_MARGIN_TOP && p <= CSS_PROP_SCROLL_MARGIN_LEFT) {
		return css_parse_length(r, ctx, s.scroll_margin[p - CSS_PROP_SCROLL_MARGIN_TOP]) && r.at_end();
	}
	if (p >= CSS_PROP_SCROLL_PADDING_TOP && p <= CSS_PROP_SCROLL_PADDING_LEFT) {
		ScrollPaddingSides sides = s.rare().scroll_padding;
		if (!(css_parse_length_percentage(r, ctx, sides.v[p - CSS_PROP_SCROLL_PADDING_TOP], LP_AUTO | LP_NON_NEGATIVE) && r.at_end())) {
			return false;
		}
		s.set_rare(&RareStyle::scroll_padding, sides);
		return true;
	}
	if (p >= CSS_PROP_BORDER_TOP_STYLE && p <= CSS_PROP_BORDER_LEFT_STYLE) {
		if (!kw_only(r, kw_border_style, v)) {
			return false;
		}
		s.border_style[p - CSS_PROP_BORDER_TOP_STYLE] = (BorderStyle)v;
		return true;
	}
	if (p >= CSS_PROP_BORDER_TOP_COLOR && p <= CSS_PROP_BORDER_LEFT_COLOR) {
		return css_parse_color(r, ctx, s.border_color[p - CSS_PROP_BORDER_TOP_COLOR]) && r.at_end();
	}
	if (p >= CSS_PROP_BORDER_TOP_LEFT_RADIUS && p <= CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS) {
		BorderRadius &br = s.border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS];
		if (!css_parse_length_percentage(r, ctx, br.horizontal, LP_NON_NEGATIVE)) {
			return false;
		}
		br.vertical = br.horizontal;
		if (!r.at_end() && !css_parse_length_percentage(r, ctx, br.vertical, LP_NON_NEGATIVE)) {
			return false;
		}
		return r.at_end();
	}

	int handled;
	switch (p) {
		case CSS_PROP_DISPLAY:
		case CSS_PROP_POSITION:
		case CSS_PROP_BOX_SIZING:
		case CSS_PROP_WIDTH:
		case CSS_PROP_HEIGHT:
		case CSS_PROP_MIN_WIDTH:
		case CSS_PROP_MIN_HEIGHT:
		case CSS_PROP_MAX_WIDTH:
		case CSS_PROP_MAX_HEIGHT:
		case CSS_PROP_ASPECT_RATIO:
		case CSS_PROP_OUTLINE_WIDTH:
		case CSS_PROP_OUTLINE_STYLE:
		case CSS_PROP_OUTLINE_COLOR:
		case CSS_PROP_OUTLINE_OFFSET:
			handled = css_apply_longhand_group0(p, r, ctx, s);
			break;
		case CSS_PROP_COLUMN_COUNT:
		case CSS_PROP_COLUMN_WIDTH:
		case CSS_PROP_GRID_LANES_DIRECTION:
		case CSS_PROP_FLOW_TOLERANCE:
		case CSS_PROP_COLUMN_HEIGHT:
		case CSS_PROP_COLUMN_WRAP:
		case CSS_PROP_COLUMN_RULE_BREAK:
		case CSS_PROP_COLUMN_FILL:
		case CSS_PROP_COLUMN_SPAN:
		case CSS_PROP_COLUMN_RULE_WIDTH:
		case CSS_PROP_COLUMN_RULE_STYLE:
		case CSS_PROP_COLUMN_RULE_COLOR:
		case CSS_PROP_BREAK_BEFORE:
		case CSS_PROP_BREAK_AFTER:
			handled = css_apply_longhand_group1(p, r, ctx, s);
			break;
		case CSS_PROP_BREAK_INSIDE:
		case CSS_PROP_ORPHANS:
		case CSS_PROP_WIDOWS:
		case CSS_PROP_OVERFLOW_X:
		case CSS_PROP_OVERFLOW_Y:
		case CSS_PROP_Z_INDEX:
		case CSS_PROP_VISIBILITY:
		case CSS_PROP_OPACITY:
		case CSS_PROP_FLOAT:
		case CSS_PROP_CLEAR:
			handled = css_apply_longhand_group2(p, r, ctx, s, p_tokens, p_count);
			break;
		case CSS_PROP_COLOR:
		case CSS_PROP_FONT_FAMILY:
		case CSS_PROP_FONT_SIZE:
		case CSS_PROP_FONT_WEIGHT:
		case CSS_PROP_FONT_STYLE:
			handled = css_apply_longhand_group3(p, r, ctx, s);
			break;
		case CSS_PROP_FONT_STRETCH:
		case CSS_PROP_LINE_HEIGHT:
		case CSS_PROP_LETTER_SPACING:
		case CSS_PROP_WORD_SPACING:
		case CSS_PROP_TEXT_INDENT:
			handled = css_apply_longhand_group4(p, r, ctx, s);
			break;
		case CSS_PROP_TEXT_ALIGN:
		case CSS_PROP_TEXT_ALIGN_LAST:
		case CSS_PROP_TEXT_TRANSFORM:
		case CSS_PROP_WHITE_SPACE_COLLAPSE:
		case CSS_PROP_TEXT_WRAP_MODE:
			handled = css_apply_longhand_group5(p, r, ctx, s, p_tokens, p_count);
			break;
		case CSS_PROP_UNICODE_BIDI:
		case CSS_PROP_WORD_BREAK:
		case CSS_PROP_LINE_BREAK:
		case CSS_PROP_OVERFLOW_WRAP:
		case CSS_PROP_DIRECTION:
		case CSS_PROP_WRITING_MODE:
		case CSS_PROP_TEXT_ORIENTATION:
		case CSS_PROP_RUBY_POSITION:
		case CSS_PROP_TEXT_EMPHASIS_STYLE:
			handled = css_apply_longhand_group6(p, r, ctx, s);
			break;
		case CSS_PROP_TEXT_EMPHASIS_COLOR:
		case CSS_PROP_TEXT_EMPHASIS_POSITION:
		case CSS_PROP_RUBY_ALIGN:
		case CSS_PROP_RUBY_OVERHANG:
		case CSS_PROP_TEXT_COMBINE_UPRIGHT:
			handled = css_apply_longhand_group7(p, r, ctx, s);
			break;
		case CSS_PROP_TAB_SIZE:
		case CSS_PROP_FONT_FEATURE_SETTINGS:
		case CSS_PROP_FONT_KERNING:
		case CSS_PROP_LIST_STYLE_TYPE:
		case CSS_PROP_LIST_STYLE_POSITION:
		case CSS_PROP_LIST_STYLE_IMAGE:
		case CSS_PROP_BORDER_COLLAPSE:
		case CSS_PROP_CAPTION_SIDE:
		case CSS_PROP_TABLE_LAYOUT:
			handled = css_apply_longhand_group8(p, r, ctx, s, p_tokens, p_count);
			break;
		case CSS_PROP_BORDER_SPACING:
		case CSS_PROP_CURSOR:
		case CSS_PROP_POINTER_EVENTS:
		case CSS_PROP_TOUCH_ACTION:
			handled = css_apply_longhand_group9(p, r, ctx, s);
			break;
		case CSS_PROP_USER_SELECT:
		case CSS_PROP_INTERPOLATE_SIZE:
		case CSS_PROP_FIELD_SIZING:
		case CSS_PROP__GODOT_TEXT_RENDERING:
		case CSS_PROP_TEXT_SHADOW:
		case CSS_PROP_TEXT_DECORATION_LINE:
		case CSS_PROP_TEXT_DECORATION_COLOR:
		case CSS_PROP_TEXT_DECORATION_STYLE:
		case CSS_PROP_TEXT_DECORATION_THICKNESS:
		case CSS_PROP_TEXT_UNDERLINE_OFFSET:
		case CSS_PROP_TEXT_UNDERLINE_POSITION:
			handled = css_apply_longhand_group10(p, r, ctx, s);
			break;
		case CSS_PROP_TEXT_OVERFLOW:
		case CSS_PROP_VERTICAL_ALIGN:
		case CSS_PROP_BACKGROUND_COLOR:
		case CSS_PROP_BACKGROUND_IMAGE:
		case CSS_PROP_BACKGROUND_POSITION_X:
		case CSS_PROP_BACKGROUND_POSITION_Y:
		case CSS_PROP_BACKGROUND_SIZE:
			handled = css_apply_longhand_group11(p, r, ctx, s);
			break;
		case CSS_PROP_BACKGROUND_REPEAT:
		case CSS_PROP_BACKGROUND_ORIGIN:
		case CSS_PROP_BACKGROUND_CLIP:
		case CSS_PROP_BACKGROUND_ATTACHMENT:
			handled = css_apply_longhand_group12(p, r, ctx, s);
			break;
		case CSS_PROP_BACKGROUND_BLEND_MODE:
		case CSS_PROP_BOX_SHADOW:
		case CSS_PROP_TRANSFORM:
		case CSS_PROP_FILTER:
		case CSS_PROP_BACKDROP_FILTER:
		case CSS_PROP_MIX_BLEND_MODE:
		case CSS_PROP_ISOLATION:
		case CSS_PROP_TRANSFORM_ORIGIN:
		case CSS_PROP_TRANSLATE:
			handled = css_apply_longhand_group13(p, r, ctx, s);
			break;
		case CSS_PROP_ROTATE:
		case CSS_PROP_SCALE:
			handled = css_apply_longhand_group14(p, r, ctx, s);
			break;
		case CSS_PROP_PERSPECTIVE:
		case CSS_PROP_PERSPECTIVE_ORIGIN:
		case CSS_PROP_TRANSFORM_STYLE:
		case CSS_PROP_BACKFACE_VISIBILITY:
		case CSS_PROP_OBJECT_FIT:
		case CSS_PROP_OBJECT_POSITION:
		case CSS_PROP_BORDER_IMAGE_SOURCE:
		case CSS_PROP_BORDER_IMAGE_SLICE:
		case CSS_PROP_BORDER_IMAGE_WIDTH:
		case CSS_PROP_BORDER_IMAGE_OUTSET:
		case CSS_PROP_BORDER_IMAGE_REPEAT:
			handled = css_apply_longhand_group15(p, r, ctx, s);
			break;
		case CSS_PROP_FORCED_COLOR_ADJUST:
		case CSS_PROP_FILL:
		case CSS_PROP_STROKE:
		case CSS_PROP_STROKE_WIDTH:
		case CSS_PROP_FILL_OPACITY:
		case CSS_PROP_STROKE_OPACITY:
			handled = css_apply_longhand_group16(p, r, ctx, s);
			break;
		case CSS_PROP_STROKE_LINECAP:
		case CSS_PROP_STROKE_LINEJOIN:
		case CSS_PROP_FILL_RULE:
		case CSS_PROP_CLIP_RULE:
		case CSS_PROP_STROKE_MITERLIMIT:
		case CSS_PROP_STROKE_DASHOFFSET:
		case CSS_PROP_STROKE_DASHARRAY:
			handled = css_apply_longhand_group17(p, r, ctx, s);
			break;
		case CSS_PROP_IMAGE_RENDERING:
		case CSS_PROP__GODOT_STYLEBOX:
		case CSS_PROP__GODOT_MATERIAL:
		case CSS_PROP__GODOT_SHADER_PARAMS:
		case CSS_PROP__GODOT_MATERIAL_MARGIN:
		case CSS_PROP_FONT_VARIATION_SETTINGS:
		case CSS_PROP_FONT_VARIANT_CAPS:
		case CSS_PROP_FONT_VARIANT_POSITION:
		case CSS_PROP_FONT_VARIANT_LIGATURES:
		case CSS_PROP_FONT_VARIANT_NUMERIC:
		case CSS_PROP_FONT_VARIANT_EAST_ASIAN:
		case CSS_PROP_TEXT_WRAP_STYLE:
		case CSS_PROP_BOX_DECORATION_BREAK:
		case CSS_PROP_HYPHENS:
		case CSS_PROP_HYPHENATE_CHARACTER:
		case CSS_PROP_QUOTES:
			handled = css_apply_longhand_group18(p, r, ctx, s);
			break;
		case CSS_PROP_HYPHENATE_LIMIT_CHARS:
		case CSS_PROP__WEBKIT_LINE_CLAMP:
		case CSS_PROP__WEBKIT_BOX_ORIENT:
		case CSS_PROP_FLEX_DIRECTION:
		case CSS_PROP_FLEX_WRAP:
		case CSS_PROP_FLEX_GROW:
		case CSS_PROP_FLEX_SHRINK:
		case CSS_PROP_FLEX_BASIS:
			handled = css_apply_longhand_group19(p, r, ctx, s);
			break;
		case CSS_PROP_ORDER:
		case CSS_PROP_JUSTIFY_CONTENT:
		case CSS_PROP_ALIGN_CONTENT:
		case CSS_PROP_ALIGN_ITEMS:
		case CSS_PROP_ALIGN_SELF:
		case CSS_PROP_JUSTIFY_ITEMS:
		case CSS_PROP_JUSTIFY_SELF:
		case CSS_PROP_ROW_GAP:
		case CSS_PROP_COLUMN_GAP:
		case CSS_PROP_GRID_TEMPLATE_COLUMNS:
		case CSS_PROP_GRID_TEMPLATE_ROWS:
		case CSS_PROP_GRID_TEMPLATE_AREAS:
		case CSS_PROP_GRID_AUTO_COLUMNS:
		case CSS_PROP_GRID_AUTO_ROWS:
		case CSS_PROP_GRID_AUTO_FLOW:
			handled = css_apply_longhand_group20(p, r, ctx, s);
			break;
		case CSS_PROP_GRID_ROW_START:
		case CSS_PROP_GRID_ROW_END:
		case CSS_PROP_GRID_COLUMN_START:
		case CSS_PROP_GRID_COLUMN_END:
		case CSS_PROP_TRANSITION_PROPERTY:
		case CSS_PROP_TRANSITION_DURATION:
		case CSS_PROP_TRANSITION_DELAY:
		case CSS_PROP_ANIMATION_DURATION:
		case CSS_PROP_ANIMATION_DELAY:
		case CSS_PROP_TRANSITION_TIMING_FUNCTION:
		case CSS_PROP_ANIMATION_TIMING_FUNCTION:
			handled = css_apply_longhand_group21(p, r, ctx, s);
			break;
		case CSS_PROP_TRANSITION_BEHAVIOR:
		case CSS_PROP_ANIMATION_NAME:
		case CSS_PROP_ANIMATION_ITERATION_COUNT:
		case CSS_PROP_ANIMATION_DIRECTION:
		case CSS_PROP_ANIMATION_FILL_MODE:
		case CSS_PROP_ANIMATION_PLAY_STATE:
			handled = css_apply_longhand_group22(p, r, ctx, s);
			break;
		case CSS_PROP_CONTENT:
		case CSS_PROP_COUNTER_RESET:
		case CSS_PROP_COUNTER_INCREMENT:
		case CSS_PROP_COUNTER_SET:
		case CSS_PROP_CONTENT_VISIBILITY:
		case CSS_PROP_CONTAIN:
		case CSS_PROP_CONTAIN_INTRINSIC_WIDTH:
		case CSS_PROP_CONTAIN_INTRINSIC_HEIGHT:
		case CSS_PROP_CONTAINER_TYPE:
			handled = css_apply_longhand_group23(p, r, ctx, s);
			break;
		case CSS_PROP__GODOT_EDGE_COLOR:
		case CSS_PROP_COLOR_SCHEME:
		case CSS_PROP__GODOT_FOCUS_WRAP:
		case CSS_PROP__GODOT_LAYER:
		case CSS_PROP__GODOT_HAPTIC:
		case CSS_PROP__GODOT_SOUND_HOVER:
		case CSS_PROP__GODOT_SOUND_PRESS:
		case CSS_PROP__GODOT_SOUND_FOCUS:
		case CSS_PROP__GODOT_SOUND_OPEN:
		case CSS_PROP__GODOT_SOUND_CLOSE:
		case CSS_PROP__GODOT_SOUND_CHANGE:
		case CSS_PROP__GODOT_SOUND_DRAG:
		case CSS_PROP__GODOT_SOUND_DROP:
		case CSS_PROP__GODOT_SOUND_ERROR:
		case CSS_PROP__GODOT_SOUND_TYPE:
		case CSS_PROP__GODOT_TEXT_EFFECT:
		case CSS_PROP__GODOT_TYPEWRITER:
			handled = css_apply_longhand_group24(p, r, ctx, s);
			break;
		case CSS_PROP__GODOT_TYPEWRITER_PAUSES:
		case CSS_PROP__GODOT_TYPEWRITER_SPEED:
		case CSS_PROP__GODOT_SOUND_VOLUME:
		case CSS_PROP__GODOT_SOUND_PITCH:
			handled = css_apply_longhand_group25(p, r, ctx, s);
			break;
		case CSS_PROP_SCROLL_BEHAVIOR:
		case CSS_PROP_SCROLL_SNAP_TYPE:
		case CSS_PROP_SCROLL_SNAP_ALIGN:
		case CSS_PROP_SCROLL_SNAP_STOP:
		case CSS_PROP_OVERSCROLL_BEHAVIOR_X:
		case CSS_PROP_OVERSCROLL_BEHAVIOR_Y:
		case CSS_PROP_OVERFLOW_ANCHOR:
		case CSS_PROP__GODOT_SCROLL_FOLLOW:
		case CSS_PROP_SCROLLBAR_WIDTH:
		case CSS_PROP_SCROLLBAR_COLOR:
			handled = css_apply_longhand_group26(p, r, ctx, s);
			break;
		case CSS_PROP_SCROLLBAR_GUTTER:
		case CSS_PROP_SCROLL_TIMELINE_NAME:
		case CSS_PROP_VIEW_TIMELINE_NAME:
		case CSS_PROP_SCROLL_TIMELINE_AXIS:
		case CSS_PROP_VIEW_TIMELINE_AXIS:
		case CSS_PROP_VIEW_TIMELINE_INSET:
		case CSS_PROP_TIMELINE_SCOPE:
			handled = css_apply_longhand_group27(p, r, ctx, s);
			break;
		case CSS_PROP_ANIMATION_TIMELINE:
		case CSS_PROP_ANIMATION_RANGE_START:
		case CSS_PROP_ANIMATION_RANGE_END:
		case CSS_PROP__GODOT_HOLD_DURATION:
		case CSS_PROP__GODOT_FOCUS_GROUP:
		case CSS_PROP_NAV_UP:
		case CSS_PROP_NAV_DOWN:
		case CSS_PROP_NAV_LEFT:
		case CSS_PROP_NAV_RIGHT:
		case CSS_PROP_CONTAINER_NAME:
			handled = css_apply_longhand_group28(p, r, ctx, s);
			break;
		case CSS_PROP_ANCHOR_NAME:
		case CSS_PROP_ANCHOR_SCOPE:
		case CSS_PROP_POSITION_ANCHOR:
			handled = css_apply_longhand_group29(p, r, ctx, s);
			break;
		case CSS_PROP_POSITION_AREA:
		case CSS_PROP_POSITION_TRY_FALLBACKS:
		case CSS_PROP_POSITION_TRY_ORDER:
		case CSS_PROP_POSITION_VISIBILITY:
		case CSS_PROP_VIEW_TRANSITION_NAME:
		case CSS_PROP_APPEARANCE:
			handled = css_apply_longhand_group30(p, r, ctx, s);
			break;
		case CSS_PROP_RESIZE:
		case CSS_PROP_WILL_CHANGE:
		case CSS_PROP_ACCENT_COLOR:
		case CSS_PROP_CARET_COLOR:
			handled = css_apply_longhand_group31(p, r, ctx, s);
			break;
		default:
			handled = css_apply_longhand_search(p, r, ctx, s, p_tokens, p_count);
			break;
	}
	return handled == 1;
}

} // namespace

// ---- Post-cascade fix-ups ----

static Display _blockify(Display d) {
	switch (d) {
		case DISPLAY_INLINE:
		case DISPLAY_INLINE_BLOCK:
			return DISPLAY_BLOCK;
		case DISPLAY_INLINE_FLEX:
			return DISPLAY_FLEX;
		case DISPLAY_INLINE_GRID:
			return DISPLAY_GRID;
		case DISPLAY_INLINE_TABLE:
			return DISPLAY_TABLE;
		case DISPLAY_RUBY:
		case DISPLAY_RUBY_BASE:
			return DISPLAY_BLOCK;
		case DISPLAY_TABLE_ROW_GROUP:
		case DISPLAY_TABLE_HEADER_GROUP:
		case DISPLAY_TABLE_FOOTER_GROUP:
		case DISPLAY_TABLE_ROW:
		case DISPLAY_TABLE_CELL:
		case DISPLAY_TABLE_COLUMN_GROUP:
		case DISPLAY_TABLE_COLUMN:
		case DISPLAY_TABLE_CAPTION:
			return DISPLAY_BLOCK;
		default:
			return d;
	}
}

static float _snap_border_width(float w) {
	// Blink: widths between 0 and 1px become 1px, others floor to whole (device) pixels.
	if (w <= 0.0f) {
		return 0.0f;
	}
	return w < 1.0f ? 1.0f : Math::floor(w);
}

void css_apply_font_size_keyword(ComputedStyle &s, int p_keyword, float p_scale) {
	if (p_keyword < 0 || p_keyword > 7) {
		return;
	}
	// Blink: keyword sizes use the fixed-width default (13px for medium) for a lone `monospace` family.
	static const float mono[8] = { 9, 10, 12, 13, 16, 20, 26, 39 };
	bool is_mono = s.font_family.size() == 1 && s.font_family[0] == "monospace";
	s.font_size = (is_mono ? mono[p_keyword] : FONT_SIZE_TABLE[p_keyword]) * p_scale;
}

// The sizes written `stretch`: what Chrome 159 measures is that the margin box fills the containing block, less the insets of an absolutely positioned box, and that a
// block-level box in normal flow counts a vertical margin only where it cannot collapse with its parent's (the parent makes a formatting context, or has a padding or border on
// that side; the bottom margin of the last child never collapses into a parent that has a height, yet Chrome still leaves it out then). That is a percentage and an offset, so it becomes one: the
// size the box would have written as calc(100% - margins - insets), less its padding and border for box-sizing: content-box. A percentage margin or padding counts on the
// width axis only (on the height axis it would be a percentage of the width).
static void style_stretch_sizes(ComputedStyle &s, const ComputedStyle *p_parent) {
	const uint8_t bits = s.rare().stretch_sizes;
	const bool out_of_flow = s.position == POSITION_ABSOLUTE || s.position == POSITION_FIXED;
	const bool item = p_parent && (p_parent->display == DISPLAY_FLEX || p_parent->display == DISPLAY_INLINE_FLEX || p_parent->display == DISPLAY_GRID || p_parent->display == DISPLAY_INLINE_GRID);
	const bool in_flow_block = !out_of_flow && !item && s.float_side == 0 && (s.display == DISPLAY_BLOCK || s.display == DISPLAY_LIST_ITEM || s.display == DISPLAY_FLOW_ROOT || s.display == DISPLAY_TABLE);
	const bool content_box = s.box_sizing == BOX_SIZING_CONTENT_BOX;
	for (int axis = 0; axis < 2; axis++) {
		// axis 0: width (margin and inset 3 left, 1 right), axis 1: height (0 top, 2 bottom)
		const int a = axis == 0 ? 3 : 0;
		const int b = axis == 0 ? 1 : 2;
		float px = 0.0f;
		float percent = 100.0f;
		auto take = [&](const Length &l) {
			if (l.kind != Length::FIXED) {
				return; // auto counts as 0
			}
			px -= l.calc.is_valid() ? l.resolve(0.0f) : l.px;
			if (axis == 0 && l.calc.is_null()) {
				percent -= l.percent;
			}
		};
		if (axis == 0 || !in_flow_block) {
			take(s.margin[a]);
			take(s.margin[b]);
		} else if (p_parent) {
			// a block in normal flow: top is `a` (0), bottom is `b` (2)
			const ComputedStyle &pp = *p_parent;
			const bool parent_root = pp.position == POSITION_ABSOLUTE || pp.position == POSITION_FIXED || pp.float_side != 0 || pp.display == DISPLAY_INLINE_BLOCK || pp.display == DISPLAY_FLOW_ROOT || pp.display == DISPLAY_TABLE_CELL || pp.display == DISPLAY_TABLE_CAPTION ||
					(pp.overflow_x != OVERFLOW_VISIBLE && pp.overflow_x != OVERFLOW_CLIP) || (pp.overflow_y != OVERFLOW_VISIBLE && pp.overflow_y != OVERFLOW_CLIP) || (pp.used_contain() & (CONTAIN_LAYOUT | CONTAIN_PAINT)) != 0;
			const bool top_blocked = parent_root || pp.border_width[0] > 0.0f || (pp.padding[0].kind == Length::FIXED && (pp.padding[0].px > 0.0f || pp.padding[0].percent > 0.0f));
			const bool bottom_blocked = parent_root || pp.border_width[2] > 0.0f || (pp.padding[2].kind == Length::FIXED && (pp.padding[2].px > 0.0f || pp.padding[2].percent > 0.0f));
			if (top_blocked) {
				take(s.margin[a]);
			}
			if (bottom_blocked) {
				take(s.margin[b]);
			}
		}
		if (out_of_flow) {
			take(s.inset[a]);
			take(s.inset[b]);
		}
		if (content_box) {
			take(s.padding[a]);
			take(s.padding[b]);
			px -= s.border_width[a] + s.border_width[b];
		}
		Length size;
		size.px = px;
		size.percent = percent;
		const uint8_t kinds[3] = { axis == 0 ? (uint8_t)STRETCH_WIDTH : (uint8_t)STRETCH_HEIGHT, axis == 0 ? (uint8_t)STRETCH_MIN_WIDTH : (uint8_t)STRETCH_MIN_HEIGHT, axis == 0 ? (uint8_t)STRETCH_MAX_WIDTH : (uint8_t)STRETCH_MAX_HEIGHT };
		Length *fields[3] = { axis == 0 ? &s.width : &s.height, axis == 0 ? &s.min_width : &s.min_height, axis == 0 ? &s.max_width : &s.max_height };
		for (int i = 0; i < 3; i++) {
			if (bits & kinds[i]) {
				*fields[i] = size;
			}
		}
	}
}

void css_style_finalize(ComputedStyle &s, const ComputedStyle *p_parent, bool p_is_root) {
	if (s.rare_box.is_valid() && s.rare().stretch_sizes) {
		style_stretch_sizes(s, p_parent);
	}
	if (s.rare_box.is_valid() && s.rare().clip_rect.set && (s.position == POSITION_ABSOLUTE || s.position == POSITION_FIXED) && (s.rare().clip_path.kind == ClipPath::NONE || s.rare().clip_path_synthetic)) {
		// `clip: rect()` clips an absolutely positioned box and what is in it, at offsets from its border box: the same as the clip-path inset() with the right and bottom
		// offsets taken from the far edges. (An author's own clip-path wins: both apply in Chrome, and the pair is rare.)
		const ClipRect &c = s.rare().clip_rect;
		ClipPath cp;
		cp.kind = ClipPath::SHAPE;
		cp.shape.kind = BasicShape::INSET;
		cp.shape.edge[0] = c.auto_edge[0] ? Length::make_px(0) : Length::make_px(c.px[0]);
		cp.shape.edge[3] = c.auto_edge[3] ? Length::make_px(0) : Length::make_px(c.px[3]);
		for (int i = 1; i <= 2; i++) {
			Length far_edge = Length::make_percent(0);
			if (!c.auto_edge[i]) {
				far_edge.px = -c.px[i];
				far_edge.percent = 100.0f;
			}
			cp.shape.edge[i] = far_edge;
		}
		s.set_rare(&RareStyle::clip_path, cp);
		s.set_rare(&RareStyle::clip_path_synthetic, true);
	}
	for (int i = 0; i < 4; i++) {
		if (s.border_style[i] == BORDER_NONE || s.border_style[i] == BORDER_HIDDEN) {
			s.border_width[i] = 0.0f;
		} else {
			s.border_width[i] = _snap_border_width(s.border_width[i]);
		}
	}
	// Chrome keeps the width of an outline or a column rule whose style is none (or hidden): getComputedStyle answers what was written,
	// snapped; only borders compute to 0. Painting and layout look at the style before they read the width.
	s.outline_width = _snap_border_width(s.outline_width);
	s.column_rule_width = _snap_border_width(s.column_rule_width);
	if (s.overflow_x != OVERFLOW_VISIBLE && s.overflow_x != OVERFLOW_CLIP && s.overflow_y == OVERFLOW_VISIBLE) {
		s.overflow_y = OVERFLOW_AUTO;
	} else if (s.overflow_y != OVERFLOW_VISIBLE && s.overflow_y != OVERFLOW_CLIP && s.overflow_x == OVERFLOW_VISIBLE) {
		s.overflow_x = OVERFLOW_AUTO;
	}
	if (s.overflow_x == OVERFLOW_CLIP && s.overflow_y != OVERFLOW_VISIBLE && s.overflow_y != OVERFLOW_CLIP) {
		s.overflow_x = OVERFLOW_HIDDEN;
	} else if (s.overflow_y == OVERFLOW_CLIP && s.overflow_x != OVERFLOW_VISIBLE && s.overflow_x != OVERFLOW_CLIP) {
		s.overflow_y = OVERFLOW_HIDDEN;
	}
	bool parent_container = p_parent && (p_parent->display == DISPLAY_FLEX || p_parent->display == DISPLAY_INLINE_FLEX || p_parent->display == DISPLAY_GRID || p_parent->display == DISPLAY_INLINE_GRID);
	if (p_is_root || parent_container || s.position == POSITION_ABSOLUTE || s.position == POSITION_FIXED || s.float_side != 0) {
		s.display_was_inline = s.display == DISPLAY_INLINE || s.display == DISPLAY_INLINE_BLOCK || s.display == DISPLAY_INLINE_FLEX || s.display == DISPLAY_INLINE_GRID || s.display == DISPLAY_INLINE_TABLE;
		s.display = _blockify(s.display);
	}
	// An inline box whose writing mode differs from its parent's is an atomic inline (CSS Writing Modes 4 section 2.1; Chrome computes it
	// as inline-block).
	if (!p_is_root && p_parent && s.display == DISPLAY_INLINE && s.writing_mode != p_parent->writing_mode) {
		s.display = DISPLAY_INLINE_BLOCK;
	}
	{
		auto uses = [](const Length &l) { return l.calc.is_valid() && Object::cast_to<CalcNode>(l.calc.ptr())->uses_anchor(); };
		bool any = uses(s.width) || uses(s.height) || uses(s.min_width) || uses(s.min_height) || uses(s.max_width) || uses(s.max_height);
		for (int i = 0; i < 4 && !any; i++) {
			any = uses(s.inset[i]) || uses(s.margin[i]);
		}
		s.uses_anchor_functions = any;
	}
	// `transition-property: none` and `animation-name: none` entries do not exist computed.
	for (int i = s.transitions.size() - 1; i >= 0; i--) {
		if (s.transitions[i].property == SNAME("none")) {
			s.transitions.remove_at(i);
		}
	}
	for (int i = s.animations.size() - 1; i >= 0; i--) {
		if (s.animations[i].name == StringName()) {
			s.animations.remove_at(i);
		}
	}
	bool any_image = false;
	for (const BackgroundLayer &l : s.background_layers) {
		any_image = any_image || l.image_kind != BackgroundLayer::IMAGE_NONE;
	}
	if (!any_image) {
		// Kept for getComputedStyle only when a layer says something other than the initial values.
		const BackgroundLayer initial_layer;
		bool differs = false;
		for (const BackgroundLayer &l : s.background_layers) {
			differs = differs || l.position[0].percent_unit != initial_layer.position[0].percent_unit || l.position[1].percent_unit != initial_layer.position[1].percent_unit || !(l.position[0] == initial_layer.position[0]) || !(l.position[1] == initial_layer.position[1]) || !(l.size[0] == initial_layer.size[0]) || !(l.size[1] == initial_layer.size[1]) || l.size_keyword != initial_layer.size_keyword || l.repeat_x != initial_layer.repeat_x || l.repeat_y != initial_layer.repeat_y || l.origin != initial_layer.origin || l.clip != initial_layer.clip || l.attachment != initial_layer.attachment;
		}
		s.background_layers_unpainted = differs ? s.background_layers : Vector<BackgroundLayer>();
		s.background_layers.clear();
	} else {
		s.background_layers_unpainted.clear();
	}
}

// ---- Style comparison ----

namespace {

template <typename T>
bool eq(const T &a, const T &b) {
	return a == b;
}
template <typename T>
bool eq(const Vector<T> &a, const Vector<T> &b);
bool eq(const Ref<TextFxProgram> &a, const Ref<TextFxProgram> &b) {
	return a.is_valid() == b.is_valid() && (a.is_null() || a->source == b->source);
}
bool eq(const Ref<TextDecorationList> &a, const Ref<TextDecorationList> &b) {
	if (a == b) {
		return true;
	}
	if (a.is_null() || b.is_null() || a->items.size() != b->items.size()) {
		return false;
	}
	for (uint32_t i = 0; i < a->items.size(); i++) {
		if (!(a->items[i] == b->items[i])) {
			return false;
		}
	}
	return true;
}
bool eq(const Shadow &a, const Shadow &b) {
	return a.color == b.color && a.offset_x == b.offset_x && a.offset_y == b.offset_y && a.blur == b.blur && a.spread == b.spread && a.inset == b.inset && a.current_color == b.current_color;
}
bool eq(const ShaderParam &a, const ShaderParam &b) {
	return a == b;
}
bool eq(const BorderRadius &a, const BorderRadius &b) {
	return a.horizontal == b.horizontal && a.vertical == b.vertical;
}
bool eq(const ColorStop &a, const ColorStop &b) {
	return a.color == b.color && a.position == b.position && a.is_hint == b.is_hint;
}
bool eq(const EasingFunction &a, const EasingFunction &b) {
	if (a.kind != b.kind || a.steps != b.steps || a.step_position != b.step_position || a.linear_points.size() != b.linear_points.size()) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		if (a.p[i] != b.p[i]) {
			return false;
		}
	}
	for (int i = 0; i < a.linear_points.size(); i++) {
		if (a.linear_points[i] != b.linear_points[i]) {
			return false;
		}
	}
	return true;
}
bool eq(const Gradient &a, const Gradient &b) {
	if (a.kind != b.kind || a.repeating != b.repeating || a.angle_deg != b.angle_deg || a.to_corner != b.to_corner || a.radial_circle != b.radial_circle || a.radial_extent != b.radial_extent) {
		return false;
	}
	for (int i = 0; i < 2; i++) {
		if (!(a.radial_size[i] == b.radial_size[i]) || !(a.center[i] == b.center[i])) {
			return false;
		}
	}
	return eq(a.stops, b.stops);
}
bool eq(const BackgroundLayer &a, const BackgroundLayer &b) {
	if (a.image_kind != b.image_kind || a.url != b.url || a.image_resolution != b.image_resolution || a.size_keyword != b.size_keyword || a.repeat_x != b.repeat_x || a.repeat_y != b.repeat_y || a.origin != b.origin || a.clip != b.clip || a.attachment != b.attachment || a.blend_mode != b.blend_mode) {
		return false;
	}
	for (int i = 0; i < 2; i++) {
		if (!(a.position[i] == b.position[i]) || !(a.size[i] == b.size[i])) {
			return false;
		}
	}
	if (a.image_kind == BackgroundLayer::IMAGE_SHADER && !(a.shader_args == b.shader_args)) {
		return false;
	}
	return a.image_kind != BackgroundLayer::IMAGE_GRADIENT || eq(a.gradient, b.gradient);
}
bool eq(const BackgroundWritten &a, const BackgroundWritten &b) {
	for (int k = 0; k < BackgroundWritten::KIND_COUNT; k++) {
		if (a.count[k] != b.count[k]) {
			return false;
		}
	}
	return eq(a.layers, b.layers);
}
bool eq(const TranslateProperty &a, const TranslateProperty &b) {
	return a.set == b.set && a.x == b.x && a.y == b.y && a.z == b.z;
}
bool eq(const RotateProperty &a, const RotateProperty &b) {
	return a.set == b.set && a.angle == b.angle && a.axis[0] == b.axis[0] && a.axis[1] == b.axis[1] && a.axis[2] == b.axis[2];
}
bool eq(const ScaleProperty &a, const ScaleProperty &b) {
	return a.set == b.set && a.s[0] == b.s[0] && a.s[1] == b.s[1] && a.s[2] == b.s[2];
}
bool eq(const TransformFunction &a, const TransformFunction &b);
bool eq(const TransformFunction &a, const TransformFunction &b) {
	if (a.kind != b.kind || a.z != b.z) {
		return false;
	}
	for (int i = 0; i < 2; i++) {
		if (!(a.args[i] == b.args[i])) {
			return false;
		}
	}
	for (int i = 0; i < 3; i++) {
		if (a.axis[i] != b.axis[i]) {
			return false;
		}
	}
	for (int i = 0; i < 16; i++) {
		if (a.matrix[i] != b.matrix[i]) {
			return false;
		}
	}
	if (a.blend.ptr() != b.blend.ptr()) {
		const TransformBlend *x = static_cast<const TransformBlend *>(a.blend.ptr());
		const TransformBlend *y = static_cast<const TransformBlend *>(b.blend.ptr());
		if (!x || !y || x->t != y->t || x->from.size() != y->from.size() || x->to.size() != y->to.size()) {
			return false;
		}
		for (int i = 0; i < x->from.size(); i++) {
			if (!eq(x->from[i], y->from[i])) {
				return false;
			}
		}
		for (int i = 0; i < x->to.size(); i++) {
			if (!eq(x->to[i], y->to[i])) {
				return false;
			}
		}
	}
	return true;
}
bool eq(const TransitionDef &a, const TransitionDef &b) {
	return a.property == b.property && a.duration == b.duration && a.delay == b.delay && a.allow_discrete == b.allow_discrete && eq(a.easing, b.easing);
}
bool eq(const CounterOp &a, const CounterOp &b) {
	return a.name == b.name && a.value == b.value && a.reversed == b.reversed && a.has_value == b.has_value;
}
bool eq(const ContentItem &a, const ContentItem &b) {
	return a.kind == b.kind && a.text == b.text && a.name == b.name && a.style == b.style && a.style_ref == b.style_ref && a.resolution == b.resolution;
}
bool eq(const AnimationDef &a, const AnimationDef &b) {
	return a.name == b.name && a.duration == b.duration && a.delay == b.delay && a.iteration_count == b.iteration_count && a.direction == b.direction && a.fill_mode == b.fill_mode && a.paused == b.paused && eq(a.easing, b.easing) && a.timeline == b.timeline && a.range_start == b.range_start && a.range_end == b.range_end;
}
bool eq(const GridTrackSize &a, const GridTrackSize &b) {
	return a.kind == b.kind && a.min == b.min && a.max == b.max && a.fr == b.fr && a.max_is_fr == b.max_is_fr;
}
bool eq(const GridTrackEntry &a, const GridTrackEntry &b) {
	return a.line_names_before == b.line_names_before && eq(a.size, b.size);
}
bool eq(const GridRepeat &a, const GridRepeat &b) {
	return a.kind == b.kind && a.count == b.count && a.insert_index == b.insert_index && eq(a.tracks, b.tracks) && a.trailing_line_names == b.trailing_line_names;
}
bool eq(const GridTrackList &a, const GridTrackList &b) {
	return a.none == b.none && a.subgrid == b.subgrid && a.masonry == b.masonry && eq(a.tracks, b.tracks) && eq(a.repeats, b.repeats) && a.trailing_line_names == b.trailing_line_names;
}
bool eq(const GridLine &a, const GridLine &b) {
	return a.kind == b.kind && a.value == b.value && a.name == b.name;
}
bool eq(const GridTemplateAreas &a, const GridTemplateAreas &b) {
	return a.columns == b.columns && a.rows == b.rows && a.cells == b.cells;
}
bool eq(const FilterFunction &a, const FilterFunction &b) {
	return a == b;
}
bool eq(const VerticalAlign &a, const VerticalAlign &b) {
	return a.kind == b.kind && a.length == b.length;
}
bool eq(const LineHeight &a, const LineHeight &b) {
	return a.kind == b.kind && a.value == b.value;
}
bool eq(const AlignValue &a, const AlignValue &b) {
	return a.value == b.value && a.safe == b.safe && a.unsafe == b.unsafe && a.legacy == b.legacy;
}
bool eq(const Ref<CustomPropertyMap> &a, const Ref<CustomPropertyMap> &b) {
	if (a == b) {
		return true;
	}
	return CustomPropertyMap::equal(a.ptr(), b.ptr());
}

template <typename T>
bool eq(const Vector<T> &a, const Vector<T> &b) {
	if (a.size() != b.size()) {
		return false;
	}
	for (int i = 0; i < a.size(); i++) {
		if (!eq(a[i], b[i])) {
			return false;
		}
	}
	return true;
}
} // namespace

// Whether the --shader-* custom properties differ: they are the uniforms of a shader() or -godot-material on the element or what
// inherits from it (task 291), so a change repaints. The other custom properties alone repaint nothing.
static bool shader_custom_properties_differ(const Ref<CustomPropertyMap> &a, const Ref<CustomPropertyMap> &b) {
	if (a == b) {
		return false;
	}
	if (a.is_valid() && b.is_valid() && a->hashes_valid && b->hashes_valid) {
		return a->shader_hash != b->shader_hash; // (the hash of the --shader-* names and values alone)
	}
	int in_a = 0, in_b = 0;
	bool differ = false;
	if (a.is_valid()) {
		a->for_each([&](const StringName &p_name, const CssTokenList &p_value) {
			if (differ || !String(p_name).begins_with("--shader-")) {
				return;
			}
			in_a++;
			const CssTokenList *other = b.is_valid() ? b->get(p_name) : nullptr;
			if (!other || css_serialize_tokens(p_value) != css_serialize_tokens(*other)) {
				differ = true;
			}
		});
	}
	if (differ) {
		return true;
	}
	if (b.is_valid()) {
		b->for_each([&](const StringName &p_name, const CssTokenList &) {
			in_b += String(p_name).begins_with("--shader-") ? 1 : 0;
		});
	}
	return in_a != in_b;
}

uint8_t css_diff_styles(const ComputedStyle &a, const ComputedStyle &b, bool *r_paint_other) {
	uint8_t d = 0;
	bool other = false; // a paint change that is not the transform's
	const bool same_rare = a.rare_box == b.rare_box; // the same record (or neither has one): nothing in it differs
	if (shader_custom_properties_differ(a.custom_properties, b.custom_properties)) {
		d |= STYLE_DIFF_PAINT;
		other = true;
	}
#define LAYOUT(f) \
	if (!eq(a.f, b.f)) { \
		d |= STYLE_DIFF_LAYOUT | STYLE_DIFF_LAYOUT_SHAPE; \
	}
// A layout change that moves a size and nothing the boxes are made from (task 696): the list is css_property_is_geometry()'s.
#define GEOMETRY(f) \
	if (!eq(a.f, b.f)) { \
		d |= STYLE_DIFF_LAYOUT; \
	}
#define PAINT(f) \
	if (!eq(a.f, b.f)) { \
		d |= STYLE_DIFF_PAINT; \
		other = true; \
	}
#define MOVED(f) \
	if (!eq(a.f, b.f)) { \
		d |= STYLE_DIFF_PAINT | STYLE_DIFF_MOVED; \
	}
#define OTHER(f) \
	if (!eq(a.f, b.f)) { \
		d |= STYLE_DIFF_OTHER; \
	}
	LAYOUT(display)
	LAYOUT(position)
	LAYOUT(box_sizing)
	for (int i = 0; i < 4; i++) {
		LAYOUT(inset[i])
		GEOMETRY(margin[i])
		GEOMETRY(padding[i])
		GEOMETRY(border_width[i])
		PAINT(border_style[i])
		PAINT(border_color[i])
		PAINT(border_radius[i])
	}
	GEOMETRY(width)
	GEOMETRY(height)
	GEOMETRY(min_width)
	GEOMETRY(min_height)
	GEOMETRY(max_width)
	GEOMETRY(max_height)
	LAYOUT(aspect_ratio)
	LAYOUT(aspect_ratio_auto)
	PAINT(outline_width)
	PAINT(outline_style)
	PAINT(outline_color)
	PAINT(outline_offset)
	LAYOUT(overflow_x)
	LAYOUT(overflow_y)
	LAYOUT(overflow_propagated)
	LAYOUT(propagated_overflow_x)
	LAYOUT(propagated_overflow_y)
	PAINT(z_index)
	PAINT(z_index_auto)
	PAINT(visibility)
	PAINT(opacity)
	LAYOUT(float_side)
	LAYOUT(display_was_inline) // where the flow would have put an out-of-flow box
	LAYOUT(clear)
	PAINT(color)
	LAYOUT(font_family)
	LAYOUT(font_size)
	LAYOUT(font_weight)
	LAYOUT(font_style)
	LAYOUT(font_stretch)
	LAYOUT(line_height)
	LAYOUT(letter_spacing)
	LAYOUT(word_spacing)
	LAYOUT(text_indent)
	LAYOUT(text_align)
	LAYOUT(text_align_last)
	LAYOUT(text_transform)
	LAYOUT(white_space_collapse)
	LAYOUT(text_wrap_mode)
	LAYOUT(word_break)
	LAYOUT(line_break)
	LAYOUT(overflow_wrap)
	LAYOUT(direction)
	LAYOUT(writing_mode)
	LAYOUT(text_orientation)
	LAYOUT(text_combine_upright)
	LAYOUT(ruby_position)
	LAYOUT(ruby_align)
	LAYOUT(ruby_overhang)
	PAINT(text_emphasis_shape)
	PAINT(text_emphasis_filled)
	PAINT(text_emphasis_string)
	PAINT(text_emphasis_color_auto)
	PAINT(text_emphasis_color)
	PAINT(text_emphasis_under)
	PAINT(text_emphasis_left)
	LAYOUT(unicode_bidi)
	LAYOUT(lang)
	LAYOUT(tab_size)
	LAYOUT(font_feature_settings)
	LAYOUT(font_kerning)
	LAYOUT(list_style_type)
	LAYOUT(list_style_ref)
	LAYOUT(list_style_position)
	if (!same_rare && !eq(a.rare().list_style_image, b.rare().list_style_image)) {
		d |= STYLE_DIFF_LAYOUT | STYLE_DIFF_LAYOUT_SHAPE;
	}
	LAYOUT(border_collapse)
	LAYOUT(border_spacing_h)
	LAYOUT(border_spacing_v)
	LAYOUT(caption_bottom)
	LAYOUT(table_layout_fixed)
	OTHER(cursor)
	OTHER(pointer_events)
	OTHER(user_select)
	OTHER(interpolate_size_keywords)
	LAYOUT(field_sizing_content)
	OTHER(touch_action)
	PAINT(text_rendering)
	PAINT(image_rendering)
	PAINT(fill)
	PAINT(stroke)
	PAINT(stroke_width)
	PAINT(fill_opacity)
	PAINT(stroke_opacity)
	PAINT(stroke_linecap)
	PAINT(stroke_linejoin)
	PAINT(stroke_miterlimit)
	PAINT(stroke_dasharray)
	PAINT(stroke_dashoffset)
	PAINT(fill_rule)
	PAINT(clip_rule)
	PAINT(forced_color_adjust)
	LAYOUT(font_variant)
	LAYOUT(font_variation_settings)
	LAYOUT(text_wrap_style)
	LAYOUT(hyphens)
	LAYOUT(box_decoration_break)
	LAYOUT(hyphenate_character)
	LAYOUT(quotes_mode)
	LAYOUT(quotes)
	LAYOUT(hyphenate_limit_word)
	LAYOUT(hyphenate_limit_before)
	LAYOUT(hyphenate_limit_after)
	PAINT(text_shadow)
	PAINT(text_effect)
	PAINT(typewriter_interval)
	PAINT(typewriter_unit)
	PAINT(typewriter_pauses)
	PAINT(typewriter_speed)
	PAINT(text_decoration_line)
	PAINT(decorations_above)
	PAINT(text_decoration_color)
	PAINT(text_decoration_style)
	PAINT(text_decoration_thickness)
	PAINT(text_underline_offset)
	PAINT(text_underline_position)
	LAYOUT(text_overflow)
	LAYOUT(vertical_align)
	PAINT(background_color)
	PAINT(background_layers)
	OTHER(background_layers_unpainted)
	OTHER(background_written)
	PAINT(box_shadow)
	// A transform, a filter or a backdrop-filter makes its element the containing block of absolute and fixed descendants, so
	// turning one on or off (the element going from having none of the three to having one, or back) moves them: layout. A
	// change between two transforms moves only the picture (the containing block keeps its layout box, the transform is applied
	// at paint time and by hit testing), so it stays paint-only. perspective, will-change and contain do the same job in browsers
	// but are not properties here.
	if (a.makes_containing_block() != b.makes_containing_block()) {
		d |= STYLE_DIFF_CONTAINING;
	}
	MOVED(transform)
	PAINT(filter)
	PAINT(backdrop_filter)
	PAINT(mix_blend_mode)
	PAINT(isolation_isolate)
	if (css_masking_styles_differ(a, b)) {
		d |= STYLE_DIFF_PAINT;
		other = true;
	}
	if (css_motion_styles_differ(a, b)) {
		d |= STYLE_DIFF_PAINT | STYLE_DIFF_MOVED;
	}
	MOVED(transform_origin[0])
	MOVED(transform_origin[1])
	MOVED(transform_origin_z)
	MOVED(translate_property)
	MOVED(rotate_property)
	MOVED(scale_property)
	MOVED(perspective)
	MOVED(perspective_origin[0])
	MOVED(perspective_origin[1])
	MOVED(transform_style_preserve_3d)
	PAINT(backface_hidden)
	PAINT(object_fit)
	LAYOUT(content_visibility)
	LAYOUT(contain)
	LAYOUT(contain_intrinsic[0])
	LAYOUT(contain_intrinsic[1])
	PAINT(object_position[0])
	PAINT(object_position[1])
	if (!same_rare && (!eq(a.rare().border_image_source, b.rare().border_image_source) || !eq(a.rare().border_image_slice, b.rare().border_image_slice) || !eq(a.rare().border_image_width, b.rare().border_image_width) || !eq(a.rare().border_image_outset, b.rare().border_image_outset) || !eq(a.rare().border_image_repeat_x, b.rare().border_image_repeat_x) || !eq(a.rare().border_image_repeat_y, b.rare().border_image_repeat_y))) {
		d |= STYLE_DIFF_PAINT;
		other = true;
	}
	PAINT(godot_stylebox)
	PAINT(godot_material)
	PAINT(godot_shader_params)
	PAINT(godot_material_margin)
	LAYOUT(line_clamp)
	LAYOUT(display_webkit_box)
	LAYOUT(display_grid_lanes)
	LAYOUT(grid_lanes_direction)
	LAYOUT(flow_tolerance)
	LAYOUT(box_orient)
	LAYOUT(flex_direction)
	LAYOUT(flex_wrap)
	GEOMETRY(flex_grow)
	GEOMETRY(flex_shrink)
	GEOMETRY(flex_basis)
	LAYOUT(order)
	LAYOUT(justify_content)
	LAYOUT(align_content)
	LAYOUT(align_items)
	LAYOUT(align_self)
	LAYOUT(justify_items)
	LAYOUT(justify_self)
	GEOMETRY(row_gap)
	GEOMETRY(column_gap)
	LAYOUT(column_count)
	LAYOUT(column_width)
	LAYOUT(column_fill)
	LAYOUT(column_height)
	LAYOUT(column_wrap)
	LAYOUT(column_rule_break)
	LAYOUT(column_span)
	PAINT(column_rule_width)
	PAINT(column_rule_style)
	PAINT(column_rule_color)
	LAYOUT(break_before)
	LAYOUT(break_after)
	LAYOUT(break_inside)
	LAYOUT(orphans)
	LAYOUT(widows)
	LAYOUT(grid_template_columns)
	LAYOUT(grid_template_rows)
	LAYOUT(grid_template_areas)
	LAYOUT(grid_auto_columns)
	LAYOUT(grid_auto_rows)
	LAYOUT(grid_auto_flow)
	LAYOUT(grid_row_start)
	LAYOUT(grid_row_end)
	LAYOUT(grid_column_start)
	LAYOUT(grid_column_end)
	OTHER(transitions)
	OTHER(animations)
	LAYOUT(content_none)
	LAYOUT(content_text)
	LAYOUT(content_items)
	LAYOUT(counter_reset)
	LAYOUT(counter_increment)
	LAYOUT(counter_set)
	LAYOUT(container_type)
	LAYOUT(container_anchored)
	LAYOUT(container_names)
	LAYOUT(anchor_names)
	LAYOUT(anchor_scope_all)
	LAYOUT(anchor_scope_names)
	LAYOUT(position_anchor)
	LAYOUT(position_anchor_none)
	LAYOUT(position_anchor_auto)
	LAYOUT(position_area)
	LAYOUT(position_try_fallbacks)
	LAYOUT(position_try_order)
	LAYOUT(position_visibility)
	PAINT(view_transition_name)
	LAYOUT(appearance)
	PAINT(accent_auto)
	PAINT(accent_color)
	PAINT(caret_auto)
	PAINT(caret_color)
	LAYOUT(resize)
	PAINT(edge_color)
	PAINT(color_scheme)
	PAINT(scheme_dark)
	OTHER(focus_wrap)
	LAYOUT(godot_layer)
	OTHER(focus_group)
	if (!same_rare && !eq(a.rare().nav_target, b.rare().nav_target)) {
		d |= STYLE_DIFF_OTHER;
	}
	if (!same_rare && a.rare().will_change_flags != b.rare().will_change_flags) {
		// A stacking context changes the paint order (and a containing block the layout, which makes_containing_block() above reports).
		d |= STYLE_DIFF_PAINT;
		other = true;
	}
	if (!same_rare && a.rare().will_change != b.rare().will_change) {
		d |= STYLE_DIFF_OTHER;
	}
	OTHER(hold_duration)
	OTHER(haptic)
	for (int i = 0; i < ComputedStyle::SOUND_EVENT_COUNT; i++) {
		OTHER(sound[i])
	}
	OTHER(sound_volume)
	OTHER(sound_pitch_min)
	OTHER(sound_pitch_max)
	OTHER(scroll_behavior)
	for (int i = 0; i < 4; i++) {
		OTHER(scroll_margin[i])
		if (!same_rare && !eq(a.rare().scroll_padding.v[i], b.rare().scroll_padding.v[i])) {
			d |= STYLE_DIFF_OTHER;
		}
	}
	OTHER(scroll_snap_axis)
	OTHER(scroll_snap_strict)
	OTHER(scroll_snap_align[0])
	OTHER(scroll_snap_align[1])
	OTHER(scroll_snap_stop)
	OTHER(overflow_anchor)
	LAYOUT(scroll_follow) // (a container that now follows its end is pinned by the layout pass it makes)
	OTHER(overscroll_behavior[0])
	OTHER(overscroll_behavior[1])
	LAYOUT(scrollbar_width)
	LAYOUT(scrollbar_gutter)
	PAINT(scrollbar_color_auto)
	PAINT(scrollbar_thumb_color)
	PAINT(scrollbar_track_color)
	OTHER(scroll_timeline_name)
	OTHER(scroll_timeline_axis)
	OTHER(view_timeline_name)
	OTHER(view_timeline_axis)
	if (!same_rare && !eq(a.rare().view_timeline_inset, b.rare().view_timeline_inset)) {
		d |= STYLE_DIFF_OTHER;
	}
	OTHER(timeline_scope)
	OTHER(custom_properties)
#undef LAYOUT
#undef GEOMETRY
#undef MOVED
#undef PAINT
#undef OTHER
	if (r_paint_other && other) {
		*r_paint_other = true;
	}
	return d;
}

// ---- Animating in place ----

namespace {

enum InPlaceKind : uint8_t {
	IN_PLACE_NO,
	IN_PLACE_COLOR,
	IN_PLACE_LENGTH,
	IN_PLACE_FLOAT,
	IN_PLACE_RADIUS,
	IN_PLACE_TRANSFORM,
	IN_PLACE_TRANSLATE,
	IN_PLACE_ROTATE,
	IN_PLACE_SCALE,
	IN_PLACE_FILTER,
	IN_PLACE_BACKDROP_FILTER,
	IN_PLACE_BOX_SHADOW,
	IN_PLACE_TEXT_SHADOW,
};

struct InPlaceEntry {
	uint8_t kind = IN_PLACE_NO;
	uint8_t diff = 0; // What css_diff_styles() says of a change to the field.
};

// One entry per longhand, built once by asking css_diff_styles() itself what a change of each field is, so that the two cannot
// drift apart. A field the diff does not look at (diff 0) is left out: its change is not "no change" for the animation code to guess.
const InPlaceEntry *in_place_table() {
	static InPlaceEntry table[CSS_PROP_LONGHAND_COUNT];
	static bool built = false;
	if (built) {
		return table;
	}
	ComputedStyle *a = memnew(ComputedStyle);
	ComputedStyle *b = memnew(ComputedStyle);
	for (int i = 0; i < CSS_PROP_LONGHAND_COUNT; i++) {
		const CssProp p = (CssProp)i;
		InPlaceEntry &e = table[i];
		const uint8_t anim = css_property_table[p].anim;
		uint8_t kind = IN_PLACE_NO;
		// The longhands css_interpolate_property() gives a branch of its own before its plain field (they write more than one field, or
		// change a second value with it), and the font size, which other styles are computed from, stay on the whole-style path.
		const bool special = p == CSS_PROP_LINE_HEIGHT || p == CSS_PROP_VERTICAL_ALIGN || p == CSS_PROP_TRANSFORM_ORIGIN || p == CSS_PROP_PERSPECTIVE_ORIGIN || p == CSS_PROP_PERSPECTIVE || p == CSS_PROP_OBJECT_POSITION || p == CSS_PROP_TAB_SIZE || p == CSS_PROP_ASPECT_RATIO || p == CSS_PROP_FONT_SIZE;
		if (p == CSS_PROP_TRANSFORM) {
			kind = IN_PLACE_TRANSFORM;
		} else if (p == CSS_PROP_TRANSLATE) {
			kind = IN_PLACE_TRANSLATE;
		} else if (p == CSS_PROP_ROTATE) {
			kind = IN_PLACE_ROTATE;
		} else if (p == CSS_PROP_SCALE) {
			kind = IN_PLACE_SCALE;
		} else if (p == CSS_PROP_FILTER) {
			kind = IN_PLACE_FILTER;
		} else if (p == CSS_PROP_BACKDROP_FILTER) {
			kind = IN_PLACE_BACKDROP_FILTER;
		} else if (p == CSS_PROP_BOX_SHADOW) {
			kind = IN_PLACE_BOX_SHADOW;
		} else if (p == CSS_PROP_TEXT_SHADOW) {
			kind = IN_PLACE_TEXT_SHADOW;
		} else if (anim == CSS_ANIM_RADIUS) {
			kind = IN_PLACE_RADIUS;
		} else if (!special && anim == CSS_ANIM_COLOR && css_color_field(p, *a)) {
			kind = IN_PLACE_COLOR;
		} else if (!special && (anim == CSS_ANIM_LENGTH || anim == CSS_ANIM_NUMBER) && css_length_field(p, *a)) {
			kind = IN_PLACE_LENGTH;
		} else if (!special && (anim == CSS_ANIM_LENGTH || anim == CSS_ANIM_NUMBER) && css_float_field(p, *a)) {
			kind = IN_PLACE_FLOAT;
		}
		if (kind == IN_PLACE_NO) {
			continue;
		}
		*a = ComputedStyle();
		*b = ComputedStyle();
		switch (kind) {
			case IN_PLACE_COLOR:
				*css_color_field(p, *a) = Color(0, 0, 0, 1);
				*css_color_field(p, *b) = Color(1, 1, 1, 1);
				break;
			case IN_PLACE_LENGTH:
				*css_length_field(p, *a) = Length::make_px(1);
				*css_length_field(p, *b) = Length::make_px(2);
				break;
			case IN_PLACE_FLOAT:
				*css_float_field(p, *a) = 1.0f;
				*css_float_field(p, *b) = 2.0f;
				break;
			case IN_PLACE_RADIUS:
				a->border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS].horizontal = Length::make_px(1);
				b->border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS].horizontal = Length::make_px(2);
				break;
			default:
				// The explicit ones are all paint-only (the containing block half is the caller's): checked against the diff by the tests.
				break;
		}
		if (kind >= IN_PLACE_TRANSFORM) {
			e.diff = STYLE_DIFF_PAINT | (kind >= IN_PLACE_TRANSFORM && kind <= IN_PLACE_SCALE ? STYLE_DIFF_MOVED : 0);
		} else {
			e.diff = css_diff_styles(*a, *b);
		}
		if (e.diff != 0) {
			e.kind = kind;
		}
	}
	memdelete(a);
	memdelete(b);
	built = true;
	return table;
}

} // namespace

bool css_property_animates_in_place(CssProp p) {
	return p < CSS_PROP_LONGHAND_COUNT && in_place_table()[p].kind != IN_PLACE_NO;
}

bool css_property_may_make_containing_block(CssProp p) {
	return p == CSS_PROP_TRANSFORM || p == CSS_PROP_TRANSLATE || p == CSS_PROP_ROTATE || p == CSS_PROP_SCALE || p == CSS_PROP_FILTER || p == CSS_PROP_BACKDROP_FILTER || p == CSS_PROP_WILL_CHANGE;
}

bool css_property_is_geometry(CssProp p) {
	switch (p) {
		case CSS_PROP_WIDTH:
		case CSS_PROP_HEIGHT:
		case CSS_PROP_MIN_WIDTH:
		case CSS_PROP_MIN_HEIGHT:
		case CSS_PROP_MAX_WIDTH:
		case CSS_PROP_MAX_HEIGHT:
		case CSS_PROP_MARGIN_TOP:
		case CSS_PROP_MARGIN_RIGHT:
		case CSS_PROP_MARGIN_BOTTOM:
		case CSS_PROP_MARGIN_LEFT:
		case CSS_PROP_PADDING_TOP:
		case CSS_PROP_PADDING_RIGHT:
		case CSS_PROP_PADDING_BOTTOM:
		case CSS_PROP_PADDING_LEFT:
		case CSS_PROP_BORDER_TOP_WIDTH:
		case CSS_PROP_BORDER_RIGHT_WIDTH:
		case CSS_PROP_BORDER_BOTTOM_WIDTH:
		case CSS_PROP_BORDER_LEFT_WIDTH:
		case CSS_PROP_ROW_GAP:
		case CSS_PROP_COLUMN_GAP:
		case CSS_PROP_FLEX_GROW:
		case CSS_PROP_FLEX_SHRINK:
		case CSS_PROP_FLEX_BASIS:
			return true;
		default:
			return false;
	}
}

uint8_t css_diff_animated_property(CssProp p, const ComputedStyle &a, const ComputedStyle &b) {
	const InPlaceEntry &e = in_place_table()[p];
	bool same = true;
	switch (e.kind) {
		case IN_PLACE_COLOR: {
			ComputedStyle &ma = const_cast<ComputedStyle &>(a);
			ComputedStyle &mb = const_cast<ComputedStyle &>(b);
			same = eq(*css_color_field(p, ma), *css_color_field(p, mb));
		} break;
		case IN_PLACE_LENGTH: {
			ComputedStyle &ma = const_cast<ComputedStyle &>(a);
			ComputedStyle &mb = const_cast<ComputedStyle &>(b);
			same = eq(*css_length_field(p, ma), *css_length_field(p, mb));
		} break;
		case IN_PLACE_FLOAT: {
			ComputedStyle &ma = const_cast<ComputedStyle &>(a);
			ComputedStyle &mb = const_cast<ComputedStyle &>(b);
			same = eq(*css_float_field(p, ma), *css_float_field(p, mb));
		} break;
		case IN_PLACE_RADIUS:
			same = eq(a.border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS], b.border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS]);
			break;
		case IN_PLACE_TRANSFORM:
			same = eq(a.transform, b.transform);
			break;
		case IN_PLACE_TRANSLATE:
			same = eq(a.translate_property, b.translate_property);
			break;
		case IN_PLACE_ROTATE:
			same = eq(a.rotate_property, b.rotate_property);
			break;
		case IN_PLACE_SCALE:
			same = eq(a.scale_property, b.scale_property);
			break;
		case IN_PLACE_FILTER:
			same = eq(a.filter, b.filter);
			break;
		case IN_PLACE_BACKDROP_FILTER:
			same = eq(a.backdrop_filter, b.backdrop_filter);
			break;
		case IN_PLACE_BOX_SHADOW:
			same = eq(a.box_shadow, b.box_shadow);
			break;
		case IN_PLACE_TEXT_SHADOW:
			same = eq(a.text_shadow, b.text_shadow);
			break;
		default:
			ERR_FAIL_V_MSG(STYLE_DIFF_LAYOUT_BOXES | STYLE_DIFF_PAINT, "css_diff_animated_property() on a longhand that does not animate in place.");
	}
	return same ? 0 : e.diff;
}

bool css_styles_equal_property(CssProp p_prop, const ComputedStyle &a, const ComputedStyle &b) {
	return css_serialize_property(p_prop, a) == css_serialize_property(p_prop, b);
}

// ---- One property written into a style ----

bool css_is_patchable(CssProp p_prop, const CssToken *p_tokens, int p_count) {
	if (p_count == 0) {
		return false;
	}
	const bool transform = p_prop == CSS_PROP_TRANSFORM;
	switch (p_prop) {
		case CSS_PROP_WIDTH:
		case CSS_PROP_HEIGHT:
		case CSS_PROP_MIN_WIDTH:
		case CSS_PROP_MIN_HEIGHT:
		case CSS_PROP_MAX_WIDTH:
		case CSS_PROP_MAX_HEIGHT:
		case CSS_PROP_TOP:
		case CSS_PROP_RIGHT:
		case CSS_PROP_BOTTOM:
		case CSS_PROP_LEFT:
		case CSS_PROP_MARGIN_TOP:
		case CSS_PROP_MARGIN_RIGHT:
		case CSS_PROP_MARGIN_BOTTOM:
		case CSS_PROP_MARGIN_LEFT:
		case CSS_PROP_PADDING_TOP:
		case CSS_PROP_PADDING_RIGHT:
		case CSS_PROP_PADDING_BOTTOM:
		case CSS_PROP_PADDING_LEFT:
		case CSS_PROP_FLEX_GROW:
		case CSS_PROP_OPACITY:
			if (p_count != 1) {
				return false;
			}
			break;
		case CSS_PROP_TRANSFORM:
			break;
		default:
			return false;
	}
	for (int i = 0; i < p_count; i++) {
		const CssToken &t = p_tokens[i];
		switch (t.type) {
			case CSS_TOKEN_NUMBER:
			case CSS_TOKEN_PERCENTAGE:
				break;
			case CSS_TOKEN_DIMENSION:
				if (t.value != "px" && !(transform && t.value == "deg")) {
					return false; // (every other unit reads the font, the view or a container)
				}
				break;
			case CSS_TOKEN_FUNCTION:
				if (!transform || !(t.value.begins_with("translate") || t.value.begins_with("scale") || t.value.begins_with("rotate") || t.value.begins_with("skew") || t.value.begins_with("matrix"))) {
					return false;
				}
				break;
			case CSS_TOKEN_WHITESPACE:
			case CSS_TOKEN_COMMA:
			case CSS_TOKEN_CLOSE_PAREN:
				if (!transform) {
					return false;
				}
				break;
			default:
				return false;
		}
	}
	return true;
}

bool css_patch_property(CssProp p_prop, const CssToken *p_tokens, int p_count, StyleContext &p_ctx, uint8_t &r_diff) {
	ComputedStyle &s = *p_ctx.style;
	if (p_prop == CSS_PROP_TRANSFORM) {
		if (s.transform.is_empty()) {
			return false; // a transform that comes or goes makes or unmakes a containing block
		}
		const Vector<TransformFunction> old = s.transform;
		if (!css_apply_longhand(p_prop, p_tokens, p_count, p_ctx) || s.transform.is_empty()) {
			s.transform = old;
			return false;
		}
		r_diff |= eq(old, s.transform) ? 0 : (STYLE_DIFF_PAINT | STYLE_DIFF_MOVED);
		return true;
	}
	if (Length *length = css_length_field(p_prop, s)) {
		const Length old = *length;
		if (!css_apply_longhand(p_prop, p_tokens, p_count, p_ctx)) {
			*length = old;
			return false;
		}
		r_diff |= eq(old, *length) ? (uint8_t)0 : (css_property_is_geometry(p_prop) ? (uint8_t)STYLE_DIFF_LAYOUT : STYLE_DIFF_LAYOUT_BOXES);
		return true;
	}
	if (float *number = css_float_field(p_prop, s)) {
		const float old = *number;
		if (!css_apply_longhand(p_prop, p_tokens, p_count, p_ctx)) {
			*number = old;
			return false;
		}
		r_diff |= eq(old, *number) ? (uint8_t)0 : (p_prop == CSS_PROP_OPACITY ? (uint8_t)STYLE_DIFF_PAINT : (css_property_is_geometry(p_prop) ? (uint8_t)STYLE_DIFF_LAYOUT : STYLE_DIFF_LAYOUT_BOXES));
		return true;
	}
	return false;
}

} // namespace HtmlUI
