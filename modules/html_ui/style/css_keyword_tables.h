/**************************************************************************/
/*  css_keyword_tables.h                                                  */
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

#include "css_values.h"

// Keyword tables shared by value parsing (style_apply.cpp) and serialisation (style_serialize.cpp).

namespace HtmlUI {

static const CssKeyword kw_display[] = {
	{ "none", DISPLAY_NONE }, { "contents", DISPLAY_CONTENTS }, { "block", DISPLAY_BLOCK }, { "inline", DISPLAY_INLINE },
	{ "inline-block", DISPLAY_INLINE_BLOCK }, { "flex", DISPLAY_FLEX }, { "inline-flex", DISPLAY_INLINE_FLEX },
	{ "grid", DISPLAY_GRID }, { "inline-grid", DISPLAY_INLINE_GRID }, { "flow-root", DISPLAY_FLOW_ROOT },
	{ "list-item", DISPLAY_LIST_ITEM }, { "table", DISPLAY_TABLE },
	{ "inline-table", DISPLAY_INLINE_TABLE }, { "table-row-group", DISPLAY_TABLE_ROW_GROUP }, { "table-header-group", DISPLAY_TABLE_HEADER_GROUP },
	{ "table-footer-group", DISPLAY_TABLE_FOOTER_GROUP }, { "table-row", DISPLAY_TABLE_ROW }, { "table-cell", DISPLAY_TABLE_CELL },
	{ "table-column-group", DISPLAY_TABLE_COLUMN_GROUP }, { "table-column", DISPLAY_TABLE_COLUMN }, { "table-caption", DISPLAY_TABLE_CAPTION },
	{ "ruby", DISPLAY_RUBY }, { "ruby-base", DISPLAY_RUBY_BASE }, { "ruby-text", DISPLAY_RUBY_TEXT },
	{ "ruby-base-container", DISPLAY_RUBY_BASE_CONTAINER }, { "ruby-text-container", DISPLAY_RUBY_TEXT_CONTAINER }
};
static const CssKeyword kw_position[] = { { "static", POSITION_STATIC }, { "relative", POSITION_RELATIVE }, { "absolute", POSITION_ABSOLUTE }, { "fixed", POSITION_FIXED }, { "sticky", POSITION_STICKY } };
static const CssKeyword kw_box_sizing[] = { { "content-box", BOX_SIZING_CONTENT_BOX }, { "border-box", BOX_SIZING_BORDER_BOX } };
static const CssKeyword kw_overflow[] = { { "visible", OVERFLOW_VISIBLE }, { "hidden", OVERFLOW_HIDDEN }, { "clip", OVERFLOW_CLIP }, { "scroll", OVERFLOW_SCROLL }, { "auto", OVERFLOW_AUTO }, { "overlay", OVERFLOW_AUTO } };
static const CssKeyword kw_visibility[] = { { "visible", VISIBILITY_VISIBLE }, { "hidden", VISIBILITY_HIDDEN }, { "collapse", VISIBILITY_COLLAPSE } };
static const CssKeyword kw_border_style[] = {
	{ "none", BORDER_NONE }, { "hidden", BORDER_HIDDEN }, { "solid", BORDER_SOLID }, { "dashed", BORDER_DASHED }, { "dotted", BORDER_DOTTED },
	{ "double", BORDER_DOUBLE }, { "groove", BORDER_GROOVE }, { "ridge", BORDER_RIDGE }, { "inset", BORDER_INSET }, { "outset", BORDER_OUTSET }
};
static const CssKeyword kw_font_style[] = { { "normal", FONT_STYLE_NORMAL }, { "italic", FONT_STYLE_ITALIC }, { "oblique", FONT_STYLE_OBLIQUE } };
static const CssKeyword kw_text_align[] = {
	{ "start", TEXT_ALIGN_START }, { "end", TEXT_ALIGN_END }, { "left", TEXT_ALIGN_LEFT }, { "right", TEXT_ALIGN_RIGHT }, { "center", TEXT_ALIGN_CENTER },
	{ "justify", TEXT_ALIGN_JUSTIFY }, { "-webkit-center", TEXT_ALIGN_WEBKIT_CENTER }, { "-webkit-left", TEXT_ALIGN_WEBKIT_LEFT }, { "-webkit-right", TEXT_ALIGN_WEBKIT_RIGHT },
	{ "match-parent", TEXT_ALIGN_START }
};
static const CssKeyword kw_text_transform[] = { { "none", TEXT_TRANSFORM_NONE }, { "uppercase", TEXT_TRANSFORM_UPPERCASE }, { "lowercase", TEXT_TRANSFORM_LOWERCASE }, { "capitalize", TEXT_TRANSFORM_CAPITALIZE }, { "full-width", TEXT_TRANSFORM_FULL_WIDTH }, { "full-size-kana", TEXT_TRANSFORM_FULL_SIZE_KANA } };
static const CssKeyword kw_ws_collapse[] = { { "collapse", WS_COLLAPSE }, { "preserve", WS_PRESERVE }, { "preserve-breaks", WS_PRESERVE_BREAKS }, { "break-spaces", WS_BREAK_SPACES } };
static const CssKeyword kw_text_wrap_mode[] = { { "wrap", TEXT_WRAP }, { "nowrap", TEXT_NOWRAP } };
static const CssKeyword kw_unicode_bidi[] = {
	{ "normal", UNICODE_BIDI_NORMAL }, { "embed", UNICODE_BIDI_EMBED }, { "isolate", UNICODE_BIDI_ISOLATE }, { "bidi-override", UNICODE_BIDI_BIDI_OVERRIDE },
	{ "isolate-override", UNICODE_BIDI_ISOLATE_OVERRIDE }, { "plaintext", UNICODE_BIDI_PLAINTEXT }
};
static const CssKeyword kw_line_break[] = { { "auto", LINE_BREAK_AUTO }, { "loose", LINE_BREAK_LOOSE }, { "normal", LINE_BREAK_NORMAL }, { "strict", LINE_BREAK_STRICT }, { "anywhere", LINE_BREAK_ANYWHERE } };
static const CssKeyword kw_word_break[] = { { "normal", WORD_BREAK_NORMAL }, { "break-all", WORD_BREAK_BREAK_ALL }, { "keep-all", WORD_BREAK_KEEP_ALL } };
static const CssKeyword kw_overflow_wrap[] = { { "normal", OVERFLOW_WRAP_NORMAL }, { "break-word", OVERFLOW_WRAP_BREAK_WORD }, { "anywhere", OVERFLOW_WRAP_ANYWHERE } };
static const CssKeyword kw_direction[] = { { "ltr", DIRECTION_LTR }, { "rtl", DIRECTION_RTL } };
// The legacy SVG 1.1 values compute to what Chrome maps them to: lr, rl, lr-tb and rl-tb to horizontal-tb, tb, tb-rl and tb-lr to vertical-rl.
static const CssKeyword kw_writing_mode[] = {
	{ "horizontal-tb", WRITING_MODE_HORIZONTAL_TB }, { "vertical-rl", WRITING_MODE_VERTICAL_RL }, { "vertical-lr", WRITING_MODE_VERTICAL_LR },
	{ "sideways-rl", WRITING_MODE_SIDEWAYS_RL }, { "sideways-lr", WRITING_MODE_SIDEWAYS_LR }, { "lr", WRITING_MODE_HORIZONTAL_TB },
	{ "rl", WRITING_MODE_HORIZONTAL_TB }, { "lr-tb", WRITING_MODE_HORIZONTAL_TB }, { "rl-tb", WRITING_MODE_HORIZONTAL_TB },
	{ "tb", WRITING_MODE_VERTICAL_RL }, { "tb-rl", WRITING_MODE_VERTICAL_RL }, { "tb-lr", WRITING_MODE_VERTICAL_RL }
};
static const CssKeyword kw_text_orientation[] = {
	{ "mixed", TEXT_ORIENTATION_MIXED }, { "upright", TEXT_ORIENTATION_UPRIGHT }, { "sideways", TEXT_ORIENTATION_SIDEWAYS }, { "sideways-right", TEXT_ORIENTATION_SIDEWAYS }
};
static const CssKeyword kw_emphasis_shape[] = {
	{ "dot", 1 }, { "circle", 2 }, { "double-circle", 3 }, { "triangle", 4 }, { "sesame", 5 }
};
static const CssKeyword kw_ruby_position[] = {
	{ "over", RUBY_POSITION_OVER }, { "under", RUBY_POSITION_UNDER } // (alternate and inter-character are in the spec; Chrome 159 rejects both, so the declaration is ignored here too)
};
static const CssKeyword kw_ruby_overhang[] = {
	{ "auto", RUBY_OVERHANG_AUTO }, { "none", RUBY_OVERHANG_NONE }
};
static const CssKeyword kw_ruby_align[] = {
	{ "space-around", RUBY_ALIGN_SPACE_AROUND }, { "start", RUBY_ALIGN_START }, { "center", RUBY_ALIGN_CENTER }, { "space-between", RUBY_ALIGN_SPACE_BETWEEN }
};
static const CssKeyword kw_content_visibility[] = { { "visible", CONTENT_VISIBILITY_VISIBLE }, { "auto", CONTENT_VISIBILITY_AUTO }, { "hidden", CONTENT_VISIBILITY_HIDDEN } };
// `contain`: the longhand keywords are the ContainBits; none, strict and content are standalone (their values are above the bits).
enum { CONTAIN_KEYWORD_NONE = 0x100,
	CONTAIN_KEYWORD_STRICT,
	CONTAIN_KEYWORD_CONTENT };
static const CssKeyword kw_contain[] = { { "none", CONTAIN_KEYWORD_NONE }, { "strict", CONTAIN_KEYWORD_STRICT }, { "content", CONTAIN_KEYWORD_CONTENT }, { "size", CONTAIN_SIZE }, { "inline-size", CONTAIN_INLINE_SIZE }, { "layout", CONTAIN_LAYOUT }, { "style", CONTAIN_STYLE }, { "paint", CONTAIN_PAINT } };
static const CssKeyword kw_container_type[] = { { "normal", CONTAINER_NORMAL }, { "size", CONTAINER_SIZE }, { "inline-size", CONTAINER_INLINE_SIZE } };
static const CssKeyword kw_text_overflow[] = { { "clip", TEXT_OVERFLOW_CLIP }, { "ellipsis", TEXT_OVERFLOW_ELLIPSIS } };
static const CssKeyword kw_float[] = { { "none", 0 }, { "left", 1 }, { "right", 2 }, { "inline-start", 1 }, { "inline-end", 2 } };
static const CssKeyword kw_clear[] = { { "none", 0 }, { "left", 1 }, { "right", 2 }, { "both", 3 }, { "inline-start", 1 }, { "inline-end", 2 } };
static const CssKeyword kw_vertical_align[] = {
	{ "baseline", VerticalAlign::BASELINE }, { "sub", VerticalAlign::SUB }, { "super", VerticalAlign::SUPER }, { "text-top", VerticalAlign::TEXT_TOP },
	{ "text-bottom", VerticalAlign::TEXT_BOTTOM }, { "middle", VerticalAlign::MIDDLE }, { "top", VerticalAlign::TOP }, { "bottom", VerticalAlign::BOTTOM }, { "-webkit-baseline-middle", VerticalAlign::BASELINE_MIDDLE }
};
static const CssKeyword kw_list_style_type[] = {
	{ "disc", 0 }, { "circle", 1 }, { "square", 2 }, { "decimal", 3 }, { "none", 4 }, { "lower-alpha", 5 }, { "upper-alpha", 6 },
	{ "lower-roman", 7 }, { "upper-roman", 8 }, { "lower-latin", 9 }, { "upper-latin", 10 }, { "decimal-leading-zero", 11 }, { "lower-greek", 12 }, { "disclosure-closed", 13 }, { "disclosure-open", 14 }
};
static const CssKeyword kw_list_style_position[] = { { "outside", 0 }, { "inside", 1 } };
static const CssKeyword kw_cursor[] = {
	{ "auto", 0 }, { "default", 1 }, { "none", 2 }, { "context-menu", 3 }, { "help", 4 }, { "pointer", 5 }, { "progress", 6 }, { "wait", 7 },
	{ "cell", 8 }, { "crosshair", 9 }, { "text", 10 }, { "vertical-text", 11 }, { "alias", 12 }, { "copy", 13 }, { "move", 14 }, { "no-drop", 15 },
	{ "not-allowed", 16 }, { "grab", 17 }, { "grabbing", 18 }, { "e-resize", 19 }, { "n-resize", 20 }, { "ne-resize", 21 }, { "nw-resize", 22 },
	{ "s-resize", 23 }, { "se-resize", 24 }, { "sw-resize", 25 }, { "w-resize", 26 }, { "ew-resize", 27 }, { "ns-resize", 28 }, { "nesw-resize", 29 },
	{ "nwse-resize", 30 }, { "col-resize", 31 }, { "row-resize", 32 }, { "all-scroll", 33 }, { "zoom-in", 34 }, { "zoom-out", 35 }
};
static const CssKeyword kw_interpolate_size[] = { { "numeric-only", 0 }, { "allow-keywords", 1 } };
static const CssKeyword kw_field_sizing[] = { { "fixed", 0 }, { "content", 1 } };
static const CssKeyword kw_user_select[] = { { "auto", 0 }, { "none", 1 }, { "text", 2 }, { "all", 3 }, { "contain", 2 } };
// -godot-text-rendering: which glyph source draws text (0 auto, 1 bitmap, 2 msdf); the values are HtmlView.TextRendering.
static const CssKeyword kw_appearance[] = { { "auto", 0 }, { "none", 1 }, { "base-select", 2 }, { "base", 2 }, { "button", 0 }, { "textfield", 0 }, { "menulist", 0 }, { "menulist-button", 0 }, { "checkbox", 0 }, { "radio", 0 }, { "searchfield", 0 }, { "textarea", 0 }, { "listbox", 0 }, { "push-button", 0 }, { "slider-horizontal", 0 }, { "square-button", 0 }, { "meter", 0 }, { "progress-bar", 0 }, { "inner-spin-button", 0 }, { "slider-vertical", 0 }, { "sliderthumb-horizontal", 0 }, { "sliderthumb-vertical", 0 }, { "media-slider", 0 }, { "caret", 0 }, { "menulist-text", 0 }, { "menulist-textfield", 0 }, { "scrollbarbutton-down", 0 } };
static const CssKeyword kw_resize[] = { { "none", 0 }, { "both", 1 }, { "horizontal", 2 }, { "vertical", 3 }, { "block", 3 }, { "inline", 2 } };
static const CssKeyword kw_text_rendering[] = { { "auto", 0 }, { "bitmap", 1 }, { "msdf", 2 } };
static const CssKeyword kw_focus_wrap[] = { { "none", 0 }, { "wrap", 1 } };
static const CssKeyword kw_godot_layer[] = { { "auto", 0 }, { "view", 1 }, { "viewport", 2 } };
static const CssKeyword kw_haptic[] = { { "none", 0 }, { "tick", 1 }, { "light", 2 }, { "medium", 3 }, { "heavy", 4 }, { "rumble", 5 } };
static const CssKeyword kw_scroll_behavior[] = { { "auto", 0 }, { "smooth", 1 } };
// Scroll snapping, overscroll, scrollbars and scroll timelines.
static const CssKeyword kw_snap_axis[] = { { "x", 1 }, { "y", 2 }, { "block", 3 }, { "inline", 4 }, { "both", 5 } };
static const CssKeyword kw_snap_strict[] = { { "proximity", 0 }, { "mandatory", 1 } };
static const CssKeyword kw_snap_align[] = { { "none", 0 }, { "start", 1 }, { "end", 2 }, { "center", 3 } };
static const CssKeyword kw_snap_stop[] = { { "normal", 0 }, { "always", 1 } };
static const CssKeyword kw_overflow_anchor[] = { { "auto", 0 }, { "none", 1 } };
static const CssKeyword kw_scroll_follow[] = { { "none", 0 }, { "end", 1 } };
static const CssKeyword kw_overscroll[] = { { "auto", 0 }, { "contain", 1 }, { "none", 2 } };
static const CssKeyword kw_scrollbar_width[] = { { "auto", 0 }, { "thin", 1 }, { "none", 2 } };
static const CssKeyword kw_timeline_axis[] = { { "block", 0 }, { "inline", 1 }, { "x", 2 }, { "y", 3 } };
static const CssKeyword kw_timeline_scroller[] = { { "nearest", 0 }, { "root", 1 }, { "self", 2 } };
static const CssKeyword kw_range_name[] = { { "normal", 0 }, { "cover", 1 }, { "contain", 2 }, { "entry", 3 }, { "exit", 4 }, { "entry-crossing", 5 }, { "exit-crossing", 6 } };
// image-rendering: crisp-edges and pixelated draw with nearest filtering; every other value is the smooth default.
static const CssKeyword kw_forced_color_adjust[] = { { "auto", 0 }, { "none", 1 }, { "preserve-parent-color", 2 } };
static const CssKeyword kw_image_rendering[] = { { "auto", 0 }, { "smooth", 1 }, { "high-quality", 2 }, { "crisp-edges", 3 }, { "pixelated", 4 }, { "-webkit-optimize-contrast", 3 } };
static const CssKeyword kw_blend_mode[] = { { "normal", 0 }, { "multiply", 1 }, { "screen", 2 }, { "overlay", 3 }, { "darken", 4 }, { "lighten", 5 }, { "color-dodge", 6 }, { "color-burn", 7 }, { "hard-light", 8 }, { "soft-light", 9 }, { "difference", 10 }, { "exclusion", 11 }, { "hue", 12 }, { "saturation", 13 }, { "color", 14 }, { "luminosity", 15 }, { "plus-lighter", 16 } };
static const CssKeyword kw_isolation[] = { { "auto", 0 }, { "isolate", 1 } };
static const CssKeyword kw_transform_style[] = { { "flat", 0 }, { "preserve-3d", 1 } };
static const CssKeyword kw_backface_visibility[] = { { "visible", 0 }, { "hidden", 1 } };
static const CssKeyword kw_text_wrap_style[] = { { "auto", 0 }, { "balance", 1 }, { "stable", 2 }, { "pretty", 3 } };
static const CssKeyword kw_column_fill[] = { { "balance", 0 }, { "auto", 1 }, { "balance-all", 0 } };
static const CssKeyword kw_column_wrap[] = { { "auto", 0 }, { "nowrap", 1 }, { "wrap", 2 } };
static const CssKeyword kw_column_rule_break[] = { { "none", 0 }, { "normal", 1 }, { "intersection", 2 } };
static const CssKeyword kw_grid_lanes_direction[] = { { "normal", 0 }, { "row", 1 }, { "column", 2 } };
static const CssKeyword kw_column_span[] = { { "none", 0 }, { "all", 1 } };
static const CssKeyword kw_break_between[] = {
	{ "auto", BREAK_AUTO }, { "avoid", BREAK_AVOID }, { "always", BREAK_ALWAYS }, { "all", BREAK_ALL }, { "avoid-page", BREAK_AVOID_PAGE },
	{ "page", BREAK_PAGE }, { "left", BREAK_LEFT }, { "right", BREAK_RIGHT }, { "recto", BREAK_RECTO }, { "verso", BREAK_VERSO },
	{ "avoid-column", BREAK_AVOID_COLUMN }, { "column", BREAK_COLUMN }, { "avoid-region", BREAK_AVOID_REGION }, { "region", BREAK_REGION }
};
static const CssKeyword kw_break_inside[] = { { "auto", BREAK_AUTO }, { "avoid", BREAK_AVOID }, { "avoid-page", BREAK_AVOID_PAGE }, { "avoid-column", BREAK_AVOID_COLUMN }, { "avoid-region", BREAK_AVOID_REGION } };
static const CssKeyword kw_box_decoration_break[] = { { "slice", 0 }, { "clone", 1 } };
static const CssKeyword kw_hyphens[] = { { "none", 0 }, { "manual", 1 }, { "auto", 2 } };
static const CssKeyword kw_border_image_repeat[] = { { "stretch", 0 }, { "repeat", 1 }, { "round", 2 }, { "space", 3 } };
static const CssKeyword kw_box_orient[] = { { "horizontal", 0 }, { "vertical", 1 }, { "inline-axis", 0 }, { "block-axis", 1 } };
static const CssKeyword kw_font_variant_caps[] = { { "normal", 0 }, { "small-caps", 1 }, { "all-small-caps", 2 }, { "petite-caps", 3 }, { "all-petite-caps", 4 }, { "unicase", 5 }, { "titling-caps", 6 } };
static const CssKeyword kw_font_variant_position[] = { { "normal", 0 }, { "sub", 1 }, { "super", 2 } };
// font-variant-ligatures / -numeric / -east-asian: a keyword sets a bit; `group` is the bits that exclude each other.
struct CssFlagKeyword {
	const char *name;
	uint16_t bit;
	uint16_t group;
};
enum : uint16_t {
	LIG_NONE = 1,
	LIG_COMMON = 2,
	LIG_NO_COMMON = 4,
	LIG_DISCRETIONARY = 8,
	LIG_NO_DISCRETIONARY = 16,
	LIG_HISTORICAL = 32,
	LIG_NO_HISTORICAL = 64,
	LIG_CONTEXTUAL = 128,
	LIG_NO_CONTEXTUAL = 256,
	NUM_LINING = 1,
	NUM_OLDSTYLE = 2,
	NUM_PROPORTIONAL = 4,
	NUM_TABULAR = 8,
	NUM_DIAGONAL = 16,
	NUM_STACKED = 32,
	NUM_ORDINAL = 64,
	NUM_SLASHED_ZERO = 128,
	EA_JIS78 = 1,
	EA_JIS83 = 2,
	EA_JIS90 = 4,
	EA_JIS04 = 8,
	EA_SIMPLIFIED = 16,
	EA_TRADITIONAL = 32,
	EA_FULL_WIDTH = 64,
	EA_PROPORTIONAL_WIDTH = 128,
	EA_RUBY = 256,
};
static const CssFlagKeyword kw_font_variant_ligatures[] = {
	{ "none", LIG_NONE, 0x1FF }, { "common-ligatures", LIG_COMMON, LIG_COMMON | LIG_NO_COMMON }, { "no-common-ligatures", LIG_NO_COMMON, LIG_COMMON | LIG_NO_COMMON },
	{ "discretionary-ligatures", LIG_DISCRETIONARY, LIG_DISCRETIONARY | LIG_NO_DISCRETIONARY }, { "no-discretionary-ligatures", LIG_NO_DISCRETIONARY, LIG_DISCRETIONARY | LIG_NO_DISCRETIONARY },
	{ "historical-ligatures", LIG_HISTORICAL, LIG_HISTORICAL | LIG_NO_HISTORICAL }, { "no-historical-ligatures", LIG_NO_HISTORICAL, LIG_HISTORICAL | LIG_NO_HISTORICAL },
	{ "contextual", LIG_CONTEXTUAL, LIG_CONTEXTUAL | LIG_NO_CONTEXTUAL }, { "no-contextual", LIG_NO_CONTEXTUAL, LIG_CONTEXTUAL | LIG_NO_CONTEXTUAL }
};
static const CssFlagKeyword kw_font_variant_numeric[] = {
	{ "lining-nums", NUM_LINING, NUM_LINING | NUM_OLDSTYLE }, { "oldstyle-nums", NUM_OLDSTYLE, NUM_LINING | NUM_OLDSTYLE },
	{ "proportional-nums", NUM_PROPORTIONAL, NUM_PROPORTIONAL | NUM_TABULAR }, { "tabular-nums", NUM_TABULAR, NUM_PROPORTIONAL | NUM_TABULAR },
	{ "diagonal-fractions", NUM_DIAGONAL, NUM_DIAGONAL | NUM_STACKED }, { "stacked-fractions", NUM_STACKED, NUM_DIAGONAL | NUM_STACKED },
	{ "ordinal", NUM_ORDINAL, NUM_ORDINAL }, { "slashed-zero", NUM_SLASHED_ZERO, NUM_SLASHED_ZERO }
};
static const CssFlagKeyword kw_font_variant_east_asian[] = {
	{ "jis78", EA_JIS78, 0x3F }, { "jis83", EA_JIS83, 0x3F }, { "jis90", EA_JIS90, 0x3F }, { "jis04", EA_JIS04, 0x3F },
	{ "simplified", EA_SIMPLIFIED, 0x3F }, { "traditional", EA_TRADITIONAL, 0x3F },
	{ "full-width", EA_FULL_WIDTH, EA_FULL_WIDTH | EA_PROPORTIONAL_WIDTH }, { "proportional-width", EA_PROPORTIONAL_WIDTH, EA_FULL_WIDTH | EA_PROPORTIONAL_WIDTH },
	{ "ruby", EA_RUBY, EA_RUBY }
};
static const CssKeyword kw_stroke_linecap[] = { { "butt", 0 }, { "round", 1 }, { "square", 2 } };
static const CssKeyword kw_stroke_linejoin[] = { { "miter", 0 }, { "round", 1 }, { "bevel", 2 }, { "miter-clip", 3 }, { "arcs", 4 } };
static const CssKeyword kw_fill_rule[] = { { "nonzero", 0 }, { "evenodd", 1 } };
static const CssKeyword kw_object_fit[] = { { "fill", 0 }, { "contain", 1 }, { "cover", 2 }, { "none", 3 }, { "scale-down", 4 } };
static const CssKeyword kw_flex_direction[] = { { "row", FLEX_ROW }, { "row-reverse", FLEX_ROW_REVERSE }, { "column", FLEX_COLUMN }, { "column-reverse", FLEX_COLUMN_REVERSE } };
static const CssKeyword kw_flex_wrap[] = { { "nowrap", FLEX_NOWRAP }, { "wrap", FLEX_WRAP }, { "wrap-reverse", FLEX_WRAP_REVERSE } };
static const CssKeyword kw_bg_box[] = { { "border-box", 0 }, { "padding-box", 1 }, { "content-box", 2 }, { "text", 3 } };
static const CssKeyword kw_bg_attachment[] = { { "scroll", 0 }, { "fixed", 1 }, { "local", 2 } };
static const CssKeyword kw_bg_repeat1[] = { { "repeat", 0 }, { "no-repeat", 1 }, { "space", 2 }, { "round", 3 } };
static const CssKeyword kw_td_style[] = { { "solid", BORDER_SOLID }, { "double", BORDER_DOUBLE }, { "dotted", BORDER_DOTTED }, { "dashed", BORDER_DASHED }, { "wavy", BORDER_GROOVE } }; // wavy is stored as BORDER_GROOVE.
static const CssKeyword kw_anim_direction[] = { { "normal", 0 }, { "reverse", 1 }, { "alternate", 2 }, { "alternate-reverse", 3 } };
static const CssKeyword kw_anim_fill[] = { { "none", 0 }, { "forwards", 1 }, { "backwards", 2 }, { "both", 3 } };
static const CssKeyword kw_generic_families[] = {
	{ "serif", 0 }, { "sans-serif", 0 }, { "monospace", 0 }, { "cursive", 0 }, { "fantasy", 0 }, { "system-ui", 0 }, { "ui-serif", 0 },
	{ "ui-sans-serif", 0 }, { "ui-monospace", 0 }, { "ui-rounded", 0 }, { "math", 0 }, { "emoji", 0 }, { "fangsong", 0 }
};
static const CssKeyword kw_align[] = {
	{ "auto", ALIGN_AUTO }, { "normal", ALIGN_NORMAL }, { "stretch", ALIGN_STRETCH }, { "start", ALIGN_START }, { "end", ALIGN_END },
	{ "flex-start", ALIGN_FLEX_START }, { "flex-end", ALIGN_FLEX_END }, { "center", ALIGN_CENTER }, { "baseline", ALIGN_BASELINE },
	{ "last baseline", ALIGN_LAST_BASELINE }, { "space-between", ALIGN_SPACE_BETWEEN }, { "space-around", ALIGN_SPACE_AROUND },
	{ "space-evenly", ALIGN_SPACE_EVENLY }, { "left", ALIGN_LEFT }, { "right", ALIGN_RIGHT }, { "self-start", ALIGN_SELF_START }, { "self-end", ALIGN_SELF_END }, { "anchor-center", ALIGN_ANCHOR_CENTER }
};

} // namespace HtmlUI
