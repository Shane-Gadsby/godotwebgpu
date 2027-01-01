/**************************************************************************/
/*  computed_style.h                                                      */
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

#include "../css/css_types.h"
#include "text_effects.h"

#include "core/math/color.h"
#include "core/math/transform_2d.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

// Computed values (CSS Cascade 5 "computed value"): relative units (em, rem, vw, ...) are already absolute px;
// percentages and auto stay unresolved because they depend on layout. Layout and paint read only this struct.
// Contract file: changing a declaration here needs the lead's agreement (modules/html_ui/DESIGN.md). Adding a field is fine
// when the style work package also computes it.

namespace HtmlUI {

class CounterStyles; // style/css_counter_style.h

// The largest computed font-size, in px (the text server cannot take sizes in the millions).
static constexpr float CSS_MAX_FONT_SIZE = 16384.0f;
// The largest length, in px, a computed length keeps (2^25 less a few: what browsers' layout units hold). Past it a sum overflows to
// infinity and a difference of two of them is NaN, which then reaches the text server and the painter.
static constexpr float CSS_MAX_LENGTH = 33554428.0f;

// <length-percentage> with keywords. calc() of px and % reduces to px + percent; anything calc() cannot reduce
// that way (min()/max()/clamp() mixing % and px) keeps an expression in `calc`, evaluated by resolve().
class CalcNode;

struct Length {
	enum Kind : uint8_t {
		FIXED, // px + percent% (either may be zero)
		AUTO,
		NONE, // max-width/max-height: none
		MIN_CONTENT,
		MAX_CONTENT,
		FIT_CONTENT, // fit-content (and fit-content(<lp>) with px/percent as the argument)
		NORMAL, // gap: normal, etc.
	};
	Kind kind = FIXED;
	// A percentage was written (or one of the two mixed) even where it is zero: Chrome keeps "0%" and "calc(0% + 25px)" apart from "0px"
	// and "25px" in motion path values. Not part of ==, and only the offset-* serialisers read it (style/css_motion_path.cpp).
	bool percent_unit = false;
	float px = 0.0f;
	float percent = 0.0f; // 50% => 50.0
	Ref<RefCounted> calc; // Holds a CalcNode tree when not reducible; null otherwise.

	static Length make_px(float p_px) {
		Length l;
		l.px = p_px;
		return l;
	}
	static Length make_percent(float p_percent) {
		Length l;
		l.percent = p_percent;
		l.percent_unit = true;
		return l;
	}
	static Length make(Kind p_kind) {
		Length l;
		l.kind = p_kind;
		return l;
	}
	bool is_auto() const { return kind == AUTO; }
	bool is_fixed() const { return kind == FIXED; }
	bool has_percent() const { return kind == FIXED && (percent != 0.0f || calc.is_valid()); }
	// Resolves a FIXED length against a percentage basis. p_basis < 0 means indefinite: percentages then count as 0
	// (callers that must treat an indefinite percentage as auto check has_percent() first).
	float resolve(float p_basis) const;
	bool operator==(const Length &p_other) const;
};

enum Display : uint8_t {
	DISPLAY_NONE,
	DISPLAY_CONTENTS,
	DISPLAY_BLOCK,
	DISPLAY_INLINE,
	DISPLAY_INLINE_BLOCK,
	DISPLAY_FLEX,
	DISPLAY_INLINE_FLEX,
	DISPLAY_GRID,
	DISPLAY_INLINE_GRID,
	DISPLAY_FLOW_ROOT,
	DISPLAY_LIST_ITEM,
	DISPLAY_TABLE,
	DISPLAY_INLINE_TABLE,
	DISPLAY_TABLE_ROW_GROUP,
	DISPLAY_TABLE_HEADER_GROUP,
	DISPLAY_TABLE_FOOTER_GROUP,
	DISPLAY_TABLE_ROW,
	DISPLAY_TABLE_CELL,
	DISPLAY_TABLE_COLUMN_GROUP,
	DISPLAY_TABLE_COLUMN,
	DISPLAY_TABLE_CAPTION,
	// CSS Ruby 1. Appended after the table parts so the range tests above stay as they are.
	DISPLAY_RUBY,
	DISPLAY_RUBY_BASE,
	DISPLAY_RUBY_TEXT,
	DISPLAY_RUBY_BASE_CONTAINER,
	DISPLAY_RUBY_TEXT_CONTAINER,
};

enum Position : uint8_t {
	POSITION_STATIC,
	POSITION_RELATIVE,
	POSITION_ABSOLUTE,
	POSITION_FIXED,
	POSITION_STICKY, // Laid out as relative; the view applies the scroll-dependent offset.
};

enum BoxSizing : uint8_t {
	BOX_SIZING_CONTENT_BOX,
	BOX_SIZING_BORDER_BOX
};
enum Overflow : uint8_t {
	OVERFLOW_VISIBLE,
	OVERFLOW_HIDDEN,
	OVERFLOW_CLIP,
	OVERFLOW_SCROLL,
	OVERFLOW_AUTO
};
enum Visibility : uint8_t {
	VISIBILITY_VISIBLE,
	VISIBILITY_HIDDEN,
	VISIBILITY_COLLAPSE
};
enum BorderStyle : uint8_t {
	BORDER_NONE,
	BORDER_HIDDEN,
	BORDER_SOLID,
	BORDER_DASHED,
	BORDER_DOTTED,
	BORDER_DOUBLE,
	BORDER_GROOVE,
	BORDER_RIDGE,
	BORDER_INSET,
	BORDER_OUTSET,
};
// break-before, break-after and break-inside (CSS Break 3). Only the column ones act in a multi-column container (Chrome
// ignores the page ones outside pagination); every keyword is kept so that it reads back as written.
enum BreakValue : uint8_t {
	BREAK_AUTO,
	BREAK_AVOID,
	BREAK_ALWAYS,
	BREAK_ALL,
	BREAK_AVOID_PAGE,
	BREAK_PAGE,
	BREAK_LEFT,
	BREAK_RIGHT,
	BREAK_RECTO,
	BREAK_VERSO,
	BREAK_AVOID_COLUMN,
	BREAK_COLUMN,
	BREAK_AVOID_REGION,
	BREAK_REGION,
};
enum FontStyle : uint8_t {
	FONT_STYLE_NORMAL,
	FONT_STYLE_ITALIC,
	FONT_STYLE_OBLIQUE
};
enum TextAlign : uint8_t {
	TEXT_ALIGN_START,
	TEXT_ALIGN_END,
	TEXT_ALIGN_LEFT,
	TEXT_ALIGN_RIGHT,
	TEXT_ALIGN_CENTER,
	TEXT_ALIGN_JUSTIFY,
	// The legacy -webkit-left, -webkit-right and -webkit-center (what `align` on a div or <center> gives): lines align as
	// left, right and center, and a block child that has no auto margin and room to spare is moved the same way.
	TEXT_ALIGN_WEBKIT_LEFT,
	TEXT_ALIGN_WEBKIT_RIGHT,
	TEXT_ALIGN_WEBKIT_CENTER,
};
// text-transform: none | [capitalize | uppercase | lowercase] || full-width || full-size-kana. The case keyword is the low two bits, the
// other two are flags beside it.
enum TextTransform : uint8_t {
	TEXT_TRANSFORM_NONE,
	TEXT_TRANSFORM_UPPERCASE,
	TEXT_TRANSFORM_LOWERCASE,
	TEXT_TRANSFORM_CAPITALIZE,
	TEXT_TRANSFORM_CASE_MASK = 3,
	TEXT_TRANSFORM_FULL_WIDTH = 4,
	TEXT_TRANSFORM_FULL_SIZE_KANA = 8,
};
enum WhiteSpaceCollapse : uint8_t {
	WS_COLLAPSE,
	WS_PRESERVE,
	WS_PRESERVE_BREAKS,
	WS_BREAK_SPACES
};
enum TextWrapMode : uint8_t {
	TEXT_WRAP,
	TEXT_NOWRAP
};
// CSS Writing Modes 4. The frame a box is laid out in follows from it (layout/layout_frame.h): horizontal-tb is the physical frame,
// vertical-rl and sideways-rl turn the page a quarter clockwise, sideways-lr a quarter counter-clockwise, vertical-lr transposes it.
enum WritingMode : uint8_t {
	WRITING_MODE_HORIZONTAL_TB,
	WRITING_MODE_VERTICAL_RL,
	WRITING_MODE_VERTICAL_LR,
	WRITING_MODE_SIDEWAYS_RL,
	WRITING_MODE_SIDEWAYS_LR,
};
enum TextOrientation : uint8_t {
	TEXT_ORIENTATION_MIXED,
	TEXT_ORIENTATION_UPRIGHT,
	TEXT_ORIENTATION_SIDEWAYS,
};
enum RubyPosition : uint8_t {
	RUBY_POSITION_OVER,
	RUBY_POSITION_UNDER,
};
enum RubyAlign : uint8_t {
	RUBY_ALIGN_SPACE_AROUND,
	RUBY_ALIGN_START,
	RUBY_ALIGN_CENTER,
	RUBY_ALIGN_SPACE_BETWEEN,
};
enum TextUnderlinePosition : uint8_t {
	TEXT_UNDERLINE_UNDER = 1,
	TEXT_UNDERLINE_FROM_FONT = 2,
	TEXT_UNDERLINE_LEFT = 4,
	TEXT_UNDERLINE_RIGHT = 8,
};
enum RubyOverhang : uint8_t {
	RUBY_OVERHANG_AUTO,
	RUBY_OVERHANG_NONE,
};
enum UnicodeBidi : uint8_t {
	UNICODE_BIDI_NORMAL,
	UNICODE_BIDI_EMBED,
	UNICODE_BIDI_ISOLATE,
	UNICODE_BIDI_BIDI_OVERRIDE,
	UNICODE_BIDI_ISOLATE_OVERRIDE,
	UNICODE_BIDI_PLAINTEXT
};
enum WordBreak : uint8_t {
	WORD_BREAK_NORMAL,
	WORD_BREAK_BREAK_ALL,
	WORD_BREAK_KEEP_ALL
};
enum LineBreak : uint8_t {
	LINE_BREAK_AUTO,
	LINE_BREAK_LOOSE,
	LINE_BREAK_NORMAL,
	LINE_BREAK_STRICT,
	LINE_BREAK_ANYWHERE
};
enum OverflowWrap : uint8_t {
	OVERFLOW_WRAP_NORMAL,
	OVERFLOW_WRAP_BREAK_WORD,
	OVERFLOW_WRAP_ANYWHERE
};
enum TextOverflow : uint8_t {
	TEXT_OVERFLOW_CLIP,
	TEXT_OVERFLOW_ELLIPSIS
};
// content-visibility (CSS Containment 2). HIDDEN skips the element's contents: they are neither laid out nor painted, and the box is
// size contained (contain-intrinsic-size gives its size). AUTO skips them the same way while the element is not relevant to the user
// (off screen by more than a viewport and a half, with no focus, target or top layer content inside; HtmlView decides, see
// LayoutTree::cv_relevant) and lays out and paints them as usual when it is; both clip what they paint to the padding box.
enum ContentVisibility : uint8_t {
	CONTENT_VISIBILITY_VISIBLE,
	CONTENT_VISIBILITY_AUTO,
	CONTENT_VISIBILITY_HIDDEN
};
// contain-intrinsic-width and -height (CSS Sizing 4): the size a box with size containment has in an axis, in place of its contents'.
// `none` is 0; `auto <length>` is the size the box had when it was last laid out with its contents (the last remembered size), the
// length until there is one.
struct ContainIntrinsicSize {
	float px = 0.0f;
	bool none = true; // keyword none: px is 0 (this tells `none` from `0px` for getComputedStyle)
	bool is_auto = false;
	bool operator==(const ContainIntrinsicSize &p_other) const { return px == p_other.px && none == p_other.none && is_auto == p_other.is_auto; }
	bool operator!=(const ContainIntrinsicSize &p_other) const { return !(*this == p_other); }
};
// `contain` (CSS Containment 2): the keywords it lists, as bits. strict is SIZE | LAYOUT | PAINT | STYLE, content is LAYOUT | PAINT | STYLE.
enum ContainBits : uint8_t {
	CONTAIN_SIZE = 1,
	CONTAIN_INLINE_SIZE = 2,
	CONTAIN_LAYOUT = 4,
	CONTAIN_STYLE = 8,
	CONTAIN_PAINT = 16
};
// container-type (CSS Containment 3). SIZE contains both axes, INLINE_SIZE the inline one.
enum ContainerType : uint8_t {
	CONTAINER_NORMAL,
	CONTAINER_SIZE,
	CONTAINER_INLINE_SIZE
};
// The axes a query container (and its containment) covers. Horizontal writing modes only: inline is x, block is y.
enum ContainerAxis : uint8_t {
	CONTAINER_AXIS_INLINE = 1,
	CONTAINER_AXIS_BLOCK = 2,
	CONTAINER_AXIS_ANCHORED = 4 // container-type: anchored: not an axis, but the same bit set says what a container answers to
};
enum Direction : uint8_t {
	DIRECTION_LTR,
	DIRECTION_RTL
};
enum TextDecorationLine : uint8_t {
	TEXT_DECORATION_UNDERLINE = 1,
	TEXT_DECORATION_OVERLINE = 2,
	TEXT_DECORATION_LINE_THROUGH = 4,
};

struct VerticalAlign {
	enum Kind : uint8_t {
		BASELINE,
		SUB,
		SUPER,
		TEXT_TOP,
		TEXT_BOTTOM,
		MIDDLE,
		TOP,
		BOTTOM,
		BASELINE_MIDDLE, // -webkit-baseline-middle: the box's middle on the parent's baseline (what `<img align=middle>` is)
		LENGTH, // `length` (percent is of line-height)
	};
	Kind kind = BASELINE;
	Length length;
};

struct LineHeight {
	enum Kind : uint8_t {
		NORMAL,
		NUMBER,
		LENGTH
	};
	Kind kind = NORMAL;
	float value = 0.0f; // NUMBER: multiplier; LENGTH: px (percentages compute to px).
};

// Flexbox and Box Alignment.
enum FlexDirection : uint8_t {
	FLEX_ROW,
	FLEX_ROW_REVERSE,
	FLEX_COLUMN,
	FLEX_COLUMN_REVERSE
};
enum FlexWrap : uint8_t {
	FLEX_NOWRAP,
	FLEX_WRAP,
	FLEX_WRAP_REVERSE
};
enum Alignment : uint8_t {
	ALIGN_AUTO, // align-self / justify-self only
	ALIGN_NORMAL,
	ALIGN_STRETCH,
	ALIGN_START,
	ALIGN_END,
	ALIGN_FLEX_START,
	ALIGN_FLEX_END,
	ALIGN_CENTER,
	ALIGN_BASELINE,
	ALIGN_LAST_BASELINE,
	ALIGN_SPACE_BETWEEN,
	ALIGN_SPACE_AROUND,
	ALIGN_SPACE_EVENLY,
	ALIGN_LEFT,
	ALIGN_RIGHT,
	ALIGN_SELF_START,
	ALIGN_SELF_END,
	ALIGN_ANCHOR_CENTER, // align-self / justify-self: anchor-center (anchor positioning)
};
struct AlignValue {
	Alignment value = ALIGN_NORMAL;
	bool safe = false;
	bool unsafe = false;
	bool legacy = false; // justify-items: legacy
};

// Anchor positioning (CSS Anchor Positioning 1): position-area as the tracks it takes of the 3x3 grid the anchor and the
// containing block make (0 start, 1 centre, 2 end; low to high, inclusive, per axis). A logical keyword (start, inline-end...)
// is stored as it reads in a left-to-right box and flips on the x axis in a right-to-left one.
struct PositionArea {
	enum Kind : uint8_t {
		PHYSICAL, // x_* is the horizontal axis, y_* the vertical one
		BLOCK_INLINE, // x_* is the block axis and y_* the inline one, in the containing block's writing mode
		SELF_BLOCK_INLINE, // the same in the box's own writing mode (self-start, span-self-end ...)
	};
	bool is_set = false;
	Kind kind = PHYSICAL;
	// 0, 1, 2: the start cell, the one beside the anchor, the end cell (and so left to right, top to bottom, when `*_start_based` is false).
	// With `*_start_based` the cells count from the start of that axis in the writing mode (x-start, y-end, block-start, inline-end ...).
	bool x_start_based = false, y_start_based = false;
	uint8_t x_lo = 0, x_hi = 2, y_lo = 0, y_hi = 2;
	String text; // As written, lower-cased: what getComputedStyle() reports
	bool operator==(const PositionArea &p_o) const { return is_set == p_o.is_set && kind == p_o.kind && x_start_based == p_o.x_start_based && y_start_based == p_o.y_start_based && x_lo == p_o.x_lo && x_hi == p_o.x_hi && y_lo == p_o.y_lo && y_hi == p_o.y_hi; }
};
// One position-try-fallbacks option: a `@position-try` rule (by name), try tactics, a position-area, or a rule with tactics.
struct PositionTryOption {
	enum Tactic : uint8_t {
		FLIP_BLOCK = 1,
		FLIP_INLINE = 2,
		FLIP_START = 3,
	};
	StringName name; // The @position-try rule, empty for none
	uint8_t tactics[3] = { 0, 0, 0 };
	uint8_t tactic_count = 0;
	PositionArea area; // is_set: a position-area option
	bool operator==(const PositionTryOption &p_o) const { return name == p_o.name && tactic_count == p_o.tactic_count && tactics[0] == p_o.tactics[0] && tactics[1] == p_o.tactics[1] && tactics[2] == p_o.tactics[2] && area == p_o.area; }
};

// Which side of its anchor a positioned box ended up on, after the position-try fallbacks: what `@container anchored(-godot-side: ...)`
// answers. A box above the anchor is TOP, so the edge of the box that faces the anchor is its bottom one.
enum AnchorSide : uint8_t {
	ANCHOR_SIDE_NONE, // not positioned against an anchor (or the anchor was not found)
	ANCHOR_SIDE_TOP,
	ANCHOR_SIDE_RIGHT,
	ANCHOR_SIDE_BOTTOM,
	ANCHOR_SIDE_LEFT,
	ANCHOR_SIDE_OVERLAP // the box covers the anchor
};

// A box placed diagonally from its anchor (a corner position-area such as `top left`, or a fallback that ends there) is beside it on two
// sides at once. `-godot-side` then answers the nearer one (the edge of the box whose gap to the anchor is smaller; the vertical one when
// they are equal), which is where a tail goes, and `-godot-corner` names the pair. NONE for a box that is beside the anchor on one side.
enum AnchorCorner : uint8_t {
	ANCHOR_CORNER_NONE,
	ANCHOR_CORNER_TOP_LEFT,
	ANCHOR_CORNER_TOP_RIGHT,
	ANCHOR_CORNER_BOTTOM_LEFT,
	ANCHOR_CORNER_BOTTOM_RIGHT
};

// The writing mode of the positioned box, packed for the style engine, so `-godot-side: block-start | block-end | inline-start |
// inline-end` can be answered in the box's own flow (what WritingDir says in layout).
enum AnchorWriting : uint8_t {
	ANCHOR_WRITING_VERTICAL = 1, // the inline axis runs up and down
	ANCHOR_WRITING_BLOCK_START_HI = 2, // block-start is the right (vertical) or bottom (horizontal) side
	ANCHOR_WRITING_INLINE_START_HI = 4 // inline-start is the right (horizontal) or bottom (vertical) side
};

// Grid.
struct GridTrackSize {
	enum Kind : uint8_t {
		LENGTH, // Length incl. auto/min-content/max-content
		FLEX, // <flex> fr
		MINMAX,
		FIT_CONTENT, // fit-content(<lp>)
	};
	Kind kind = LENGTH;
	Length min; // LENGTH: the size. MINMAX: min. FIT_CONTENT: the limit.
	Length max; // MINMAX: max (or flex via max_fr).
	float fr = 0.0f; // FLEX, or MINMAX with an fr max.
	bool max_is_fr = false;
};
// grid-auto-columns and grid-auto-rows: the initial value, one `auto` track.
inline Vector<GridTrackSize> default_auto_tracks() {
	GridTrackSize track;
	track.min = Length::make(Length::AUTO);
	Vector<GridTrackSize> tracks;
	tracks.push_back(track);
	return tracks;
}
struct GridTrackEntry {
	Vector<StringName> line_names_before;
	GridTrackSize size;
};
struct GridRepeat {
	enum Kind : uint8_t {
		COUNT,
		AUTO_FILL,
		AUTO_FIT
	};
	Kind kind = COUNT;
	int count = 1;
	int insert_index = 0; // Index in GridTrackList::tracks before which the repeated tracks go.
	Vector<GridTrackEntry> tracks;
	Vector<StringName> trailing_line_names;
};
struct GridTrackList {
	bool none = true;
	// `subgrid [a b] [c]`: the container takes the tracks of its parent grid in this axis. `tracks` then holds only names: entry i is
	// the list of line names of the subgrid's line i, and `repeats` the `repeat(auto-fill, [names])` that fills the lines left.
	bool subgrid = false;
	// `masonry` (CSS Grid 3): the items of this axis are packed into the tracks of the other axis, one after another, each into the
	// track where it ends up highest.
	bool masonry = false;
	Vector<GridTrackEntry> tracks;
	Vector<GridRepeat> repeats; // Expanded by the grid layout (auto-fill/fit need the container size).
	Vector<StringName> trailing_line_names;
};
struct GridLine {
	enum Kind : uint8_t {
		AUTO,
		LINE, // integer (negative counts from the end), optionally with a name
		SPAN,
		NAMED, // a name with no integer: area or line name
	};
	Kind kind = AUTO;
	int value = 0;
	StringName name;
};
enum GridAutoFlow : uint8_t {
	GRID_AUTO_FLOW_ROW = 0,
	GRID_AUTO_FLOW_COLUMN = 1,
	GRID_AUTO_FLOW_DENSE = 2, // flag
};
struct GridTemplateAreas {
	int columns = 0;
	int rows = 0;
	Vector<StringName> cells; // rows * columns, row-major; empty StringName for '.'
};

// Backgrounds, borders, shadows.
struct ColorStop {
	Color color;
	Length position; // kind AUTO when omitted.
	bool is_hint = false;
};
struct Gradient {
	enum Kind : uint8_t {
		LINEAR,
		RADIAL,
		CONIC
	};
	Kind kind = LINEAR;
	bool repeating = false;
	float angle_deg = 180.0f; // linear (to bottom), conic `from`.
	uint8_t to_corner = 0; // linear `to top right` etc.: bit0 top, bit1 right, bit2 bottom, bit3 left; 0 = use angle.
	bool radial_circle = false;
	uint8_t radial_extent = 3; // 0 closest-side, 1 closest-corner, 2 farthest-side, 3 farthest-corner
	// Explicit size; kind AUTO when an extent keyword is used or nothing is written (a radial gradient with no configuration part, where
	// the parser never touches it, is a farthest-corner ellipse: a default of FIXED 0 made it a zero-sized one that painted its last stop).
	Length radial_size[2] = { Length::make(Length::AUTO), Length::make(Length::AUTO) };
	Length center[2] = { Length::make_percent(50), Length::make_percent(50) };
	Vector<ColorStop> stops;
};
// fill and stroke (inline <svg> and its shapes): a colour, none, currentcolor (kept as the keyword: it resolves against each
// element's own colour) or a reference to a paint server in the document (`url(#id)`).
struct SvgPaint {
	enum Kind : uint8_t {
		PAINT_NONE,
		PAINT_COLOR,
		PAINT_CURRENT_COLOR,
		PAINT_URL
	};
	Kind kind = PAINT_NONE;
	Color color = Color(0, 0, 0, 1);
	String url; // the fragment as written, `#id`
	bool operator==(const SvgPaint &p_other) const {
		return kind == p_other.kind && (kind != PAINT_COLOR || color == p_other.color) && (kind != PAINT_URL || url == p_other.url);
	}
	bool operator!=(const SvgPaint &p_other) const { return !(*this == p_other); }
};
// -godot-shader-params: one uniform of the element's -godot-material, set from CSS. Also an argument of shader().
struct ShaderParam {
	StringName name;
	Variant value; // float, Vector2/3/4, Color, bool or a String (the url of a texture)
	bool operator==(const ShaderParam &p_other) const {
		return name == p_other.name && value.get_type() == p_other.value.get_type() && value == p_other.value;
	}
	bool operator!=(const ShaderParam &p_other) const { return !(*this == p_other); }
};

struct BackgroundLayer {
	enum ImageKind : uint8_t {
		IMAGE_NONE,
		IMAGE_URL,
		IMAGE_GRADIENT,
		IMAGE_SHADER // shader(url(x.gdshader), name value, ...): a canvas_item shader draws the image (paint/css_shader.h); `url` is the shader
	};
	ImageKind image_kind = IMAGE_NONE;
	String url; // Resolved res:// or uid:// path.
	Vector<ShaderParam> shader_args; // IMAGE_SHADER: the arguments after the url, which win over the element's --shader-* properties
	float image_resolution = 1.0f; // image-set(): the picked option's resolution (dppx); the image's natural size is its pixels / this
	Gradient gradient;
	Length position[2] = { Length::make_percent(0.0f), Length::make_percent(0.0f) }; // background-position x, y (0% initial, which getComputedStyle keeps as 0%).
	Length size[2] = { Length::make(Length::AUTO), Length::make(Length::AUTO) };
	uint8_t size_keyword = 0; // 0 explicit, 1 cover, 2 contain
	uint8_t repeat_x = 0; // 0 repeat, 1 no-repeat, 2 space, 3 round
	uint8_t repeat_y = 0;
	uint8_t origin = 1; // 0 border-box, 1 padding-box, 2 content-box
	uint8_t clip = 0; // 0 border-box, 1 padding-box, 2 content-box, 3 text
	uint8_t attachment = 0; // 0 scroll, 1 fixed, 2 local
	uint8_t blend_mode = 0; // background-blend-mode: how the layer blends with the layers below it and the background colour (BlendMode)
};
// What each background longhand's list was written with, for getComputedStyle only. Chrome keeps a longhand's own list as its computed
// value (three positions for one image, one size for three images, nothing written reads as the initial value alone), where
// background_layers has one entry per image and cycles every list over them. `count` is the number of values written (0: not
// written, the initial value); `layers[i]` holds value i of the fields its longhand owns. IMAGE only counts, the images are the layers.
struct BackgroundWritten {
	enum Kind : uint8_t {
		IMAGE,
		POSITION_X,
		POSITION_Y,
		SIZE,
		REPEAT,
		ORIGIN,
		CLIP,
		ATTACHMENT,
		BLEND_MODE,
		KIND_COUNT
	};
	uint16_t count[KIND_COUNT] = {};
	Vector<BackgroundLayer> layers;
	// Value i of a longhand from a layer holding it.
	void set(Kind p_kind, int p_index, const BackgroundLayer &p_src) {
		if (layers.size() <= p_index) {
			layers.resize(p_index + 1);
		}
		BackgroundLayer &d = layers.write[p_index];
		switch (p_kind) {
			case POSITION_X:
				d.position[0] = p_src.position[0];
				break;
			case POSITION_Y:
				d.position[1] = p_src.position[1];
				break;
			case SIZE:
				d.size[0] = p_src.size[0];
				d.size[1] = p_src.size[1];
				d.size_keyword = p_src.size_keyword;
				break;
			case REPEAT:
				d.repeat_x = p_src.repeat_x;
				d.repeat_y = p_src.repeat_y;
				break;
			case ORIGIN:
				d.origin = p_src.origin;
				break;
			case CLIP:
				d.clip = p_src.clip;
				break;
			case ATTACHMENT:
				d.attachment = p_src.attachment;
				break;
			case BLEND_MODE:
				d.blend_mode = p_src.blend_mode;
				break;
			default:
				break;
		}
	}
	// A longhand's whole list from another style's (inherit, initial).
	void copy(Kind p_kind, const BackgroundWritten &p_from) {
		count[p_kind] = p_from.count[p_kind];
		for (int i = 0; i < p_from.count[p_kind] && i < p_from.layers.size(); i++) {
			set(p_kind, i, p_from.layers[i]);
		}
	}
};
struct Shadow {
	Color color;
	float offset_x = 0.0f;
	float offset_y = 0.0f;
	float blur = 0.0f;
	float spread = 0.0f;
	bool inset = false;
	bool current_color = false; // text-shadow: the colour was left out (or is `currentcolor`): a text effect's colour is the shadow's too
};
struct BorderRadius {
	Length horizontal;
	Length vertical;
};

// border-image-slice: four numbers (px of the image) or percentages (of the image), and the `fill` keyword.
struct BorderImageSlice {
	Length value[4] = { Length::make_percent(100), Length::make_percent(100), Length::make_percent(100), Length::make_percent(100) }; // top right bottom left: px holds a number, percent a percentage
	bool fill = false;
	bool operator==(const BorderImageSlice &p_other) const {
		for (int i = 0; i < 4; i++) {
			if (!(value[i] == p_other.value[i])) {
				return false;
			}
		}
		return fill == p_other.fill;
	}
};

// One side of border-image-width (number, length, percentage or auto) or border-image-outset (number or length).
struct BorderImageEdge {
	enum Kind : uint8_t {
		NUMBER, // a multiple of the border width (width, outset)
		LENGTH, // px, and for border-image-width a percentage of the border image area
		AUTO, // border-image-width only: the size of the slice
	};
	Kind kind = NUMBER;
	float number = 0.0f;
	Length length;
	bool operator==(const BorderImageEdge &p_other) const {
		return kind == p_other.kind && number == p_other.number && length == p_other.length;
	}
};
struct BorderImageEdges {
	BorderImageEdge side[4]; // top right bottom left
	bool operator==(const BorderImageEdges &p_other) const {
		for (int i = 0; i < 4; i++) {
			if (!(side[i] == p_other.side[i])) {
				return false;
			}
		}
		return true;
	}
};

// The slicing of a mask border image (mask-border-*, -webkit-mask-box-image-*, and the mask image of -webkit-box-reflect): as for
// border-image, but the initial slice is 0 fill (Chrome: the image is stretched over the whole box) and the initial width is auto.
struct BorderImageGeometry {
	BorderImageSlice slice;
	BorderImageEdges width;
	BorderImageEdges outset;
	uint8_t repeat_x = 0; // 0 stretch, 1 repeat, 2 round, 3 space
	uint8_t repeat_y = 0;
	BorderImageGeometry() {
		for (int i = 0; i < 4; i++) {
			slice.value[i] = Length::make_px(0.0f);
			width.side[i].kind = BorderImageEdge::AUTO;
		}
		slice.fill = true;
	}
	bool operator==(const BorderImageGeometry &p_other) const {
		return slice == p_other.slice && width == p_other.width && outset == p_other.outset && repeat_x == p_other.repeat_x && repeat_y == p_other.repeat_y;
	}
};

inline BorderImageEdges default_border_image_width() {
	BorderImageEdges e;
	for (int i = 0; i < 4; i++) {
		e.side[i].number = 1.0f; // border-image-width: 1
	}
	return e;
}

// font-variant-*: flag sets (see css_keyword_tables.h for the bits). Caps and position are an index into their keyword table.
struct FontVariant {
	uint8_t caps = 0; // normal, small-caps, all-small-caps, petite-caps, all-petite-caps, unicase, titling-caps
	uint8_t position = 0; // normal, sub, super
	uint16_t ligatures = 0;
	uint16_t numeric = 0;
	uint16_t east_asian = 0;
	bool operator==(const FontVariant &p_other) const {
		return caps == p_other.caps && position == p_other.position && ligatures == p_other.ligatures && numeric == p_other.numeric && east_asian == p_other.east_asian;
	}
	bool is_default() const { return caps == 0 && position == 0 && ligatures == 0 && numeric == 0 && east_asian == 0; }
};

// filter / backdrop-filter (Filter Effects 1): one function of the list, in the order written. The numbers are the computed ones
// (percentages already turned into numbers).
struct FilterFunction {
	enum Kind : uint8_t {
		BLUR, // amount: the standard deviation, px
		BRIGHTNESS, // amount: a number
		CONTRAST,
		DROP_SHADOW, // offset_x, offset_y, amount (the blur's standard deviation, px) and color
		GRAYSCALE,
		HUE_ROTATE, // amount: degrees
		INVERT,
		OPACITY,
		SATURATE,
		SEPIA,
		URL, // fork extension: a ShaderMaterial resource (or a .gdshader) whose shader reads the picture as screen_texture
		SHADER, // fork extension: shader(url(x.gdshader), name value, ...): the same with its arguments written in the function (`url`, `shader_args`)
	};
	Kind kind = BLUR;
	float amount = 0.0f;
	float offset_x = 0.0f;
	float offset_y = 0.0f;
	Color color;
	String url;
	Vector<ShaderParam> shader_args; // SHADER
	bool operator==(const FilterFunction &p_other) const {
		return kind == p_other.kind && amount == p_other.amount && offset_x == p_other.offset_x && offset_y == p_other.offset_y && color == p_other.color && url == p_other.url && shader_args == p_other.shader_args;
	}
	// The value that leaves the picture as it is (what a missing function interpolates to).
	static float identity_amount(Kind p_kind) {
		switch (p_kind) {
			case BRIGHTNESS:
			case CONTRAST:
			case OPACITY:
			case SATURATE:
				return 1.0f;
			default:
				return 0.0f;
		}
	}
};

// mix-blend-mode (and background-blend-mode): the order of kw_blend_mode in css_keyword_tables.h.
enum BlendMode : uint8_t {
	BLEND_NORMAL,
	BLEND_MULTIPLY,
	BLEND_SCREEN,
	BLEND_OVERLAY,
	BLEND_DARKEN,
	BLEND_LIGHTEN,
	BLEND_COLOR_DODGE,
	BLEND_COLOR_BURN,
	BLEND_HARD_LIGHT,
	BLEND_SOFT_LIGHT,
	BLEND_DIFFERENCE,
	BLEND_EXCLUSION,
	BLEND_HUE,
	BLEND_SATURATION,
	BLEND_COLOR,
	BLEND_LUMINOSITY,
	BLEND_PLUS_LIGHTER,
	BLEND_COUNT,
};

// clip-path (CSS Masking 1): none, a basic shape, a geometry box, or both. Lengths stay unresolved (percentages are of the reference box).
struct BasicShape {
	enum Kind : uint8_t {
		INSET, // edge: top, right, bottom, left; corner: top-left, top-right, bottom-right, bottom-left, each horizontal then vertical
		CIRCLE, // radius[0]
		ELLIPSE, // radius[0], radius[1]
		POLYGON, // points: x0, y0, x1, y1, ...
		PATH, // path: the SVG path data, in px of the reference box's top left corner
	};
	enum Radius : uint8_t {
		RADIUS_LENGTH,
		RADIUS_CLOSEST_SIDE,
		RADIUS_FARTHEST_SIDE,
	};
	Kind kind = INSET;
	Length edge[4];
	Length corner[4][2];
	Length radius[2];
	uint8_t radius_keyword[2] = {};
	Length center[2] = { Length::make_percent(50), Length::make_percent(50) };
	bool center_written = false; // `at <position>` was written: Chrome's computed value keeps it (even as 50% 50%) and drops it when it was not. Not part of ==.
	bool evenodd = false; // polygon(), path(): fill-rule
	Vector<Length> points;
	String path;
	bool operator==(const BasicShape &p_other) const;
};
// Motion along a path (CSS Motion Path 1): offset-path, offset-distance, offset-rotate, offset-anchor and offset-position, together
// (style/css_motion_path.cpp parses and mixes them, style/motion_path.cpp turns them into a matrix).
struct MotionStyle {
	enum PathKind : uint8_t {
		PATH_NONE,
		PATH_RAY, // ray(): angle, size, contain, at
		PATH_SHAPE, // a basic shape (circle, ellipse, inset, polygon) or path(), in `box` of the containing block
		PATH_BOX, // a geometry box alone: its outline
		PATH_URL, // url(): parsed, moves nothing
	};
	enum PositionKind : uint8_t {
		POSITION_NORMAL,
		POSITION_AUTO,
		POSITION_VALUE,
	};
	PathKind path = PATH_NONE;
	float ray_angle = 0.0f; // degrees, 0 is up and it turns clockwise
	uint8_t ray_size = 0; // closest-side, closest-corner, farthest-side, farthest-corner, sides
	bool ray_contain = false;
	bool ray_has_at = false;
	Length ray_at[2] = { Length::make_percent(50), Length::make_percent(50) };
	BasicShape shape;
	String url;
	uint8_t box = 0; // coord-box: 0 border-box, 1 padding-box, 2 content-box
	bool box_written = false;
	Length distance;
	bool rotate_auto = true; // `auto` (reverse is auto and 180deg)
	float rotate_angle = 0.0f;
	bool anchor_auto = true;
	Length anchor[2] = { Length::make_percent(50), Length::make_percent(50) };
	PositionKind position_kind = POSITION_NORMAL;
	Length position[2] = { Length::make_percent(50), Length::make_percent(50) };
	// Every longhand at its initial value (a style that is, keeps no MotionStyle at all: see ComputedStyle::motion_box).
	bool is_default() const {
		return path == PATH_NONE && distance.kind == Length::FIXED && distance.px == 0.0f && distance.percent == 0.0f && !distance.percent_unit && distance.calc.is_null() && rotate_auto && rotate_angle == 0.0f && anchor_auto && position_kind == POSITION_NORMAL;
	}
};

// A MotionStyle behind a reference (about 650 bytes, 14% of a ComputedStyle): nearly every element has the initial one, which is no
// allocation, and the rest share it between copies of the style until one writes (ComputedStyle::motion_mut()).
class MotionStyleBox : public RefCounted {
public:
	MotionStyle style;
};

struct ClipPath {
	enum Kind : uint8_t {
		NONE,
		SHAPE, // a basic shape, in `box`
		BOX, // a geometry box alone: the box's own (rounded) outline
		URL, // url(#id) of an SVG clipPath: parsed, and clips nothing
	};
	Kind kind = NONE;
	BasicShape shape;
	uint8_t box = 0; // 0 border-box, 1 padding-box, 2 content-box, 3 margin-box (fill-box is content-box; stroke-box and view-box are border-box)
	bool box_written = false; // the box keyword was written, so it serialises
	String url;
	bool operator==(const ClipPath &p_other) const;
};

// mask-position, mask-size, mask-repeat: one entry per layer, the list cycling over the layers of mask-image.
struct MaskPosition {
	Length v[2] = { Length::make_percent(0), Length::make_percent(0) };
	bool operator==(const MaskPosition &p_other) const { return v[0] == p_other.v[0] && v[1] == p_other.v[1]; }
};
struct MaskSize {
	Length v[2] = { Length::make(Length::AUTO), Length::make(Length::AUTO) };
	uint8_t keyword = 0; // 0 explicit, 1 cover, 2 contain
	bool operator==(const MaskSize &p_other) const { return v[0] == p_other.v[0] && v[1] == p_other.v[1] && keyword == p_other.keyword; }
};
struct MaskRepeat {
	uint8_t x = 0; // 0 repeat, 1 no-repeat, 2 space, 3 round
	uint8_t y = 0;
	bool operator==(const MaskRepeat &p_other) const { return x == p_other.x && y == p_other.y; }
};

// -webkit-box-reflect: a mirrored copy of the element drawn beside it, optionally faded by a mask image.
struct BoxReflect {
	enum Direction : uint8_t {
		BELOW,
		ABOVE,
		LEFT,
		RIGHT,
	};
	bool none = true;
	Direction direction = BELOW;
	Length offset;
	BackgroundLayer mask; // image_kind NONE: no mask
	BorderImageGeometry mask_geometry; // how the mask image is sliced over the border box (the initial value stretches it over the whole box)
	bool operator==(const BoxReflect &p_other) const;
};

// Transforms: kept as functions; layout/paint build the matrix once the border box is known.
struct TransformFunction {
	enum Kind : uint8_t {
		TRANSLATE,
		SCALE,
		ROTATE, // rotate(), rotateZ(): a rotation in the plane
		SKEW,
		MATRIX, // matrix(): the six numbers sit in the 4x4 `matrix` as a 2D matrix
		ROTATE3D, // rotate3d(), rotateX(), rotateY(): `axis` and the angle in args[0].px
		PERSPECTIVE, // perspective(): the distance in args[0].px (0 for none)
		MATRIX3D,
		BLEND, // two lists that cannot be paired function by function, interpolated as matrices (TransformBlend), at paint time
	};
	Kind kind = TRANSLATE;
	Length args[2]; // TRANSLATE: x, y (percent of border box). SCALE/SKEW/ROTATE/ROTATE3D: px holds the number/degrees.
	float z = 0.0f; // TRANSLATE: z in px. SCALE: the z factor (1 for none).
	float axis[3] = { 0, 0, 1 }; // ROTATE3D: the axis (not normalised, as written)
	// MATRIX and MATRIX3D: column-major 4x4 (m11 m12 m13 m14 m21 ...), as matrix3d() writes it.
	float matrix[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	Ref<RefCounted> blend; // BLEND: a TransformBlend
};

// A pair of transform lists and how far between them (0..1): what an animation sample holds when the lists cannot be paired
// (CSS Transforms 2, interpolation of transform lists falls back to matrices). Percentages need the border box, so the matrices
// are built, and decomposed and mixed, when painting.
class TransformBlend : public RefCounted {
public:
	Vector<TransformFunction> from;
	Vector<TransformFunction> to;
	double t = 0.0;
};

// translate, rotate and scale: the individual transform properties (CSS Transforms 2). Applied before `transform`.
struct TranslateProperty {
	bool set = false; // false: none
	Length x, y;
	float z = 0.0f;
};
struct RotateProperty {
	bool set = false;
	float axis[3] = { 0, 0, 1 };
	float angle = 0.0f; // degrees
};
struct ScaleProperty {
	bool set = false;
	float s[3] = { 1, 1, 1 };
};

// counter-reset / counter-increment / counter-set: one counter name and its integer.
struct CounterOp {
	StringName name;
	int value = 0;
	bool reversed = false; // counter-reset: reversed(name)
	bool has_value = true; // false: a reversed counter without a starting value (the layout counts its items)
};

// One piece of a `content` value that cannot be flattened to text at style time: a counter() or counters() (CSS Lists 3).
// The layout evaluates it against the counters in scope.
struct ContentItem {
	enum Kind : uint8_t {
		TEXT,
		COUNTER,
		COUNTERS,
		IMAGE, // text: the url; `resolution`: the density an image-set() chose; or a gradient: `gradient` has it and `text` is empty
		OPEN_QUOTE, // the quotation marks of `quotes` at the depth the layout reaches (layout/box_tree.cpp, quote_text())
		CLOSE_QUOTE,
		NO_OPEN_QUOTE, // no text, the depth changes as an open-quote's
		NO_CLOSE_QUOTE,
	};
	Kind kind = TEXT;
	String text; // TEXT: the string. COUNTERS: the separator.
	StringName name; // COUNTER, COUNTERS: the counter's name.
	uint8_t style = 3; // list-style-type keyword value (3: decimal), as ComputedStyle::list_style_type (15 or 17: style_ref names it).
	String style_ref;
	float resolution = 1.0f;
	BackgroundLayer gradient; // IMAGE: a gradient() in `content` (image_kind IMAGE_GRADIENT), else unused
	bool is_gradient() const { return kind == IMAGE && gradient.image_kind == BackgroundLayer::IMAGE_GRADIENT; }
};

// Transitions and animations.
struct EasingFunction {
	enum Kind : uint8_t {
		LINEAR,
		CUBIC_BEZIER,
		STEPS
	};
	Kind kind = CUBIC_BEZIER;
	float p[4] = { 0.25f, 0.1f, 0.25f, 1.0f }; // ease
	int steps = 1;
	uint8_t step_position = 1; // 0 jump-start, 1 jump-end, 2 jump-none, 3 jump-both
	Vector<Vector2> linear_points; // linear(...) stops
};
struct TransitionDef {
	StringName property; // "all" or a property name
	float duration = 0.0f; // seconds
	float delay = 0.0f;
	EasingFunction easing;
	bool allow_discrete = false;
};
// animation-timeline: what drives an animation's progress instead of the document's time (scroll-driven animations).
struct TimelineRef {
	enum Kind : uint8_t {
		AUTO, // the document timeline
		NONE, // no timeline: the animation never progresses
		SCROLL, // scroll([<scroller> || <axis>])
		VIEW, // view([<axis> || <inset>])
		NAMED, // a dashed ident from scroll-timeline-name or view-timeline-name
	};
	Kind kind = AUTO;
	StringName name;
	uint8_t scroller = 0; // SCROLL: 0 nearest, 1 root, 2 self
	uint8_t axis = 0; // SCROLL, VIEW: 0 block, 1 inline, 2 x, 3 y
	Length inset[2] = { Length::make(Length::AUTO), Length::make(Length::AUTO) }; // VIEW: start, end
	bool operator==(const TimelineRef &p_other) const {
		return kind == p_other.kind && name == p_other.name && scroller == p_other.scroller && axis == p_other.axis && inset[0] == p_other.inset[0] && inset[1] == p_other.inset[1];
	}
};
// animation-range-start / -end: a named range of a view timeline plus an offset, or just an offset into the whole timeline.
struct RangePoint {
	enum Name : uint8_t {
		NORMAL,
		COVER,
		CONTAIN,
		ENTRY,
		EXIT,
		ENTRY_CROSSING,
		EXIT_CROSSING,
	};
	Name name = NORMAL;
	Length offset = Length::make(Length::AUTO); // AUTO: the default of the name (0% for a start, 100% for an end)
	bool operator==(const RangePoint &p_other) const { return name == p_other.name && offset == p_other.offset; }
};
struct AnimationDef {
	TimelineRef timeline;
	RangePoint range_start, range_end;
	StringName name;
	float duration = 0.0f;
	float delay = 0.0f;
	float iteration_count = 1.0f; // INFINITY for infinite
	uint8_t direction = 0; // normal, reverse, alternate, alternate-reverse
	uint8_t fill_mode = 0; // none, forwards, backwards, both
	bool paused = false;
	EasingFunction easing;
};

// Custom properties: the token lists after var() substitution of their own values. Shared between elements that inherit
// them unchanged (copy-on-write through Ref).
//
// A map is a flat table, or a short chain (task 771): `values` holds the entries this map adds or changes over `parent`, and `hidden` the
// names of the parent's chain it unsets (a name with no value, a non-inheriting @property back to nothing). An element that declares one
// property under a page of a hundred theme variables holds that one entry and a reference, not a copy of the hundred. Read through get(),
// size(), for_each() and flatten(): `values` alone is the whole map only when `parent` is null. A map in a chain is never written once a
// style holds it (the cascade builds it, then set_canonical() trims it).
class CustomPropertyMap : public RefCounted {
	GDCLASS(CustomPropertyMap, RefCounted);

public:
	static constexpr int MAX_DEPTH = 6; // longer chains are copied flat, so a lookup stays a few hash reads

	HashMap<StringName, CssTokenList> values;
	HashSet<StringName> hidden;
	Ref<CustomPropertyMap> parent;
	uint8_t depth = 0;
	// What the map says in all, as hashes (set_canonical() makes them, a write undoes them): of every name and value, and of the `--shader-*` ones
	// alone. Two maps whose hashes differ differ, so comparing styles does not read a hundred entries to find it.
	uint64_t content_hash = 0;
	uint64_t shader_hash = 0;
	bool hashes_valid = false;

	// The value of a name through the chain: null when no map holds it or a nearer one hides it.
	const CssTokenList *get(const StringName &p_name) const {
		for (const CustomPropertyMap *m = this; m; m = m->parent.ptr()) {
			if (const CssTokenList *v = m->values.getptr(p_name)) {
				return v;
			}
			if (!m->hidden.is_empty() && m->hidden.has(p_name)) {
				return nullptr;
			}
		}
		return nullptr;
	}
	bool has(const StringName &p_name) const { return get(p_name) != nullptr; }
	void set(const StringName &p_name, const CssTokenList &p_value);
	void erase(const StringName &p_name);
	bool is_chained() const { return parent.is_valid(); }
	// Calls p_fn(name, tokens) once for every name that has a value.
	template <typename F>
	void for_each(F p_fn) const {
		for (const CustomPropertyMap *m = this; m; m = m->parent.ptr()) {
			for (const KeyValue<StringName, CssTokenList> &kv : m->values) {
				if (m == this || get(kv.key) == &kv.value) {
					p_fn(kv.key, kv.value);
				}
			}
		}
	}
	int size() const;
	bool is_empty() const { return size() == 0; }
	void flatten(HashMap<StringName, CssTokenList> &r_out) const;
	// A map that starts as p_parent's and holds nothing of its own; when p_chain is false (or the chain would be long) a flat copy of it.
	static Ref<CustomPropertyMap> make_over(const Ref<CustomPropertyMap> &p_parent, bool p_chain);
	// Drops what the map holds that the parent gives anyway, so equal maps have equal entries, and makes the hashes.
	void set_canonical();
	// Whether the map adds nothing to its parent (after set_canonical()).
	bool adds_nothing() const { return values.is_empty() && hidden.is_empty(); }
	// The same names with the same values (null is an empty map).
	static bool equal(const CustomPropertyMap *p_a, const CustomPropertyMap *p_b);
	// Entries held by this map alone (not the chain's): what the memory is spent on.
	int own_entries() const { return values.size() + hidden.size(); }
};

// `flow-tolerance: infinite`, as the fixed length that holds it: no lane is further than this from the best one.
constexpr float FLOW_TOLERANCE_INFINITE = 1.0e9f;

// A line an element's text-decoration draws, on its own text and on that of the elements inside it (CSS Text Decoration 3 section 2).
struct TextDecoration {
	uint8_t line = 0; // TextDecorationLine bits
	Color color;
	Length thickness;
	Length underline_offset;
	uint8_t underline_position = 0;
	float font_size = 16.0f; // of the decorating box, which places the line and gives it its thickness
	bool operator==(const TextDecoration &p_o) const {
		return line == p_o.line && color == p_o.color && thickness == p_o.thickness && underline_offset == p_o.underline_offset && underline_position == p_o.underline_position && font_size == p_o.font_size;
	}
};
class TextDecorationList : public RefCounted {
public:
	LocalVector<TextDecoration> items; // the outermost element's first; never changed once a style holds the list
	Ref<TextDecorationList> made_from; // the list of the style above, when this one is what css_decorations_for_children() made of it (and the line of the style last in items)
};

struct ScrollPaddingSides { // scroll-padding: top, right, bottom, left
	Length v[4] = { Length::make(Length::AUTO), Length::make(Length::AUTO), Length::make(Length::AUTO), Length::make(Length::AUTO) };
	bool operator==(const ScrollPaddingSides &p_other) const { return v[0] == p_other.v[0] && v[1] == p_other.v[1] && v[2] == p_other.v[2] && v[3] == p_other.v[3]; }
};
struct TimelineInset { // view-timeline-inset: start, end
	Length v[2] = { Length::make(Length::AUTO), Length::make(Length::AUTO) };
	bool operator==(const TimelineInset &p_other) const { return v[0] == p_other.v[0] && v[1] == p_other.v[1]; }
};
struct NavTargets { // nav-up, nav-down, nav-left, nav-right (index: HtmlView::Direction): the id a direction goes to; empty is auto
	StringName v[4];
	bool operator==(const NavTargets &p_other) const { return v[0] == p_other.v[0] && v[1] == p_other.v[1] && v[2] == p_other.v[2] && v[3] == p_other.v[3]; }
};

// -godot-outline (task 661): a ring of `width` px round the glyphs of the text and the raster pictures (<img>) of the element and what is
// inside it (inherited, as -webkit-text-stroke is). Width 0 is none.
struct GodotOutline {
	float width = 0.0f;
	Color color = Color(0, 0, 0, 1);
	bool current = true; // the colour is currentcolor (the default): the element's own `color`, whatever it is now
	bool operator==(const GodotOutline &p_other) const { return width == p_other.width && current == p_other.current && (current || color == p_other.color); }
	bool is_none() const { return !(width > 0.0f); }
	Color resolved(const Color &p_text_color) const { return current ? p_text_color : color; }
};

enum StretchSize : uint8_t {
	STRETCH_WIDTH = 1,
	STRETCH_HEIGHT = 2,
	STRETCH_MIN_WIDTH = 4,
	STRETCH_MIN_HEIGHT = 8,
	STRETCH_MAX_WIDTH = 16,
	STRETCH_MAX_HEIGHT = 32,
};

// clip: rect(top, right, bottom, left) of an absolutely positioned box (CSS 2.1 11.1.2), px from the border box's top left corner; an auto edge is the box's own edge.
// css_style_finalize() turns it into a clip-path (clip_path_synthetic) for the boxes it applies to.
struct ClipRect {
	bool set = false;
	bool auto_edge[4] = { true, true, true, true }; // top, right, bottom, left
	float px[4] = {};
	bool operator==(const ClipRect &p_other) const {
		if (set != p_other.set) {
			return false;
		}
		for (int i = 0; i < 4 && set; i++) {
			if (auto_edge[i] != p_other.auto_edge[i] || (!auto_edge[i] && px[i] != p_other.px[i])) {
				return false;
			}
		}
		return true;
	}
};

// will-change: what naming a property in it does here (CSS Will Change 1, "if any non-initial value of a property would create a stacking context ...,
// specifying that property in will-change must create a stacking context", and the same for the containing block of fixed and absolute descendants).
enum WillChangeFlags : uint8_t {
	WILL_CHANGE_STACKING = 1, // opacity, transform, filter, mask, clip-path, mix-blend-mode, isolation, ...: the element is a stacking context
	WILL_CHANGE_CONTAINING_BLOCK = 2, // transform (and translate, rotate, scale, offset-path), filter, backdrop-filter, perspective, contain, position, transform-style: it is the containing block of absolute and fixed descendants
};

// The types of ComputedStyle's members that its records need too.
struct ComputedStyleTypes {
	enum PositionVisibilityBits : uint8_t {
		POSITION_VISIBILITY_ALWAYS = 0,
		POSITION_VISIBILITY_ANCHORS_VALID = 1,
		POSITION_VISIBILITY_ANCHORS_VISIBLE = 2,
		POSITION_VISIBILITY_NO_OVERFLOW = 4,
	};
	struct TypewriterPause {
		String chars; // the characters that pause the reveal after them
		float seconds = 0.0f;
		bool operator==(const TypewriterPause &p_other) const { return chars == p_other.chars && seconds == p_other.seconds; }
		bool operator!=(const TypewriterPause &p_other) const { return !(*this == p_other); }
	};
	// UI sounds (-godot-sound-*, all inherited, view/html_view_sound.cpp). A name from the sound theme, or a url (res://, uid://, user://),
	// told apart by the "://"; empty is `none`.
	enum SoundEvent : uint8_t {
		SOUND_HOVER,
		SOUND_PRESS,
		SOUND_FOCUS,
		SOUND_OPEN,
		SOUND_CLOSE,
		SOUND_CHANGE,
		SOUND_DRAG,
		SOUND_DROP,
		SOUND_ERROR,
		SOUND_TYPE, // -godot-sound-type: one per revealed character of a typewriter
		SOUND_EVENT_COUNT,
	};
};

// Inherited, set by game pages and scroll containers: UI sounds, the typewriter speed, the outline, scrollbar and caret colours.
struct InheritedUiStyle {
	bool caret_auto = true;
	GodotOutline godot_outline; // inherited
	StringName sound[ComputedStyleTypes::SOUND_EVENT_COUNT];
	float sound_volume = 1.0f; // -godot-sound-volume: linear gain
	float sound_pitch_min = 1.0f; // -godot-sound-pitch: one value, or the ends of a range a random pitch is picked from
	float sound_pitch_max = 1.0f;
	// The typewriter reveal and per-glyph text effects (task 292, view/html_view_text_fx.cpp). Painted only: nothing here reaches layout.
	float typewriter_speed = 1.0f; // -godot-typewriter-speed (inherited): a factor on the time between units, inside the element
	bool scrollbar_color_auto = true; // scrollbar-color (inherited): auto, or a thumb and a track colour
	Color scrollbar_thumb_color;
	Color scrollbar_track_color;
	Color caret_color;
};

// Inherited text properties few pages set.
struct InheritedTextStyle {
	// text-emphasis (inherited): the shape of the mark (0 none, 1 dot, 2 circle, 3 double-circle, 4 triangle, 5 sesame, 6 a string), whether it is
	// filled, the string, the colour (auto: the text's) and the side (over or under a horizontal line, right or left of a vertical one).
	uint8_t text_emphasis_shape = 0;
	Length text_indent;
	// Inherited: where underlines go (text-underline-offset, text-underline-position: the TEXT_UNDERLINE_* bits).
	Length text_underline_offset = Length::make(Length::AUTO);
	Vector<Shadow> text_shadow;
	String text_emphasis_string;
	bool text_emphasis_filled = true;
	uint8_t tab_size = 8;
	Vector<String> quotes; // quotes: open, close, open, close ... (depth 0 first; the last pair serves every deeper level)
	uint8_t quotes_mode = 0; // quotes: 0 auto (the language's), 1 none, 2 the pairs in `quotes`
	String hyphenate_character; // empty: auto (U+2010 when the font has it, else a hyphen-minus)
	String font_variation_settings; // Raw: "wght" 650, "wdth" 80
	String font_feature_settings; // Raw OpenType feature string ("liga" 0, ...)
	int orphans = 2; // The fewest lines of a paragraph that may stay at the bottom of a column
	int widows = 2; // ... and the fewest that may go to the top of the next
	float word_spacing = 0.0f;
	BackgroundLayer list_style_image; // list-style-image: none, url() or image-set() (a gradient is kept, and draws as the marker's bullet); inherited
};

// Inline SVG shapes (all inherited).
struct SvgStyle {
	SvgPaint stroke; // stroke: none
	float stroke_width = 1.0f; // stroke-width, px (user units)
	float stroke_opacity = 1.0f;
	Vector<float> stroke_dasharray; // user units; empty: none
	float stroke_dashoffset = 0.0f;
	uint8_t stroke_linecap = 0; // 0 butt, 1 round, 2 square
	uint8_t stroke_linejoin = 0; // 0 miter, 1 round, 2 bevel, 3 miter-clip, 4 arcs
	float stroke_miterlimit = 4.0f;
	// The rest of the SVG presentation properties an inline <svg> is written out with (paint/svg_raster.cpp).
	float fill_opacity = 1.0f;
	uint8_t fill_rule = 0; // 0 nonzero, 1 evenodd
	uint8_t clip_rule = 0;
};

// Grid templates and multi-column layout.
struct GridStyle {
	// Grid.
	GridTrackList grid_template_columns;
	GridTrackList grid_template_rows;
	GridTemplateAreas grid_template_areas;
	Vector<GridTrackSize> grid_auto_columns = default_auto_tracks(); // one `auto`
	Vector<GridTrackSize> grid_auto_rows = default_auto_tracks();
	uint8_t grid_auto_flow = GRID_AUTO_FLOW_ROW;
	Length flow_tolerance = Length::make(Length::NORMAL); // normal: 1em; infinite is a fixed length of FLOW_TOLERANCE_INFINITE
	uint8_t grid_lanes_direction = 0; // 0 normal, 1 row, 2 column
	// Multi-column layout (CSS Multicol 1) and fragmentation (CSS Break 3); layout/multicol_layout.cpp.
	int column_count = 0; // 0 auto
	Length column_width = Length::make(Length::AUTO);
	Length column_height = Length::make(Length::AUTO); // CSS Multicol 2
	uint8_t column_fill = 0; // 0 balance, 1 auto
	uint8_t column_wrap = 0; // 0 auto, 1 nowrap, 2 wrap
	uint8_t column_rule_break = 1; // 0 none, 1 normal, 2 intersection (kept for the computed value: rules are drawn the same)
	uint8_t column_span = 0; // 0 none, 1 all
	uint8_t break_before = 0; // BreakValue
	uint8_t break_after = 0;
	uint8_t break_inside = 0;
};

// The individual transform properties, origins, perspective and object fitting.
struct Transform3DStyle {
	// 3D transforms (CSS Transforms 2): the individual properties, the perspective the children are seen through and whether they
	// keep their own planes. transform_origin_z is the third value of transform-origin.
	TranslateProperty translate_property;
	RotateProperty rotate_property;
	ScaleProperty scale_property;
	Length transform_origin[2] = { Length::make_percent(50), Length::make_percent(50) };
	Length perspective_origin[2] = { Length::make_percent(50), Length::make_percent(50) };
	float perspective = 0.0f; // px; 0 is none
	float transform_origin_z = 0.0f;
	bool transform_style_preserve_3d = false; // the computed value; used_preserve_3d() is what applies
	bool backface_hidden = false;
	uint8_t object_fit = 0; // fill, contain, cover, none, scale-down
	Length object_position[2] = { Length::make_percent(50), Length::make_percent(50) };
};

// Godot resources, hold-to-confirm and the typewriter and text effects.
struct GameStyle {
	String godot_material;
	Vector<ShaderParam> godot_shader_params;
	float godot_material_margin = 16.0f;
	// Godot resources in CSS: -godot-stylebox (a StyleBox drawn behind the content), -godot-material (a ShaderMaterial on the element
	// and everything inside it), its uniforms from CSS and the room the shader gets around the box.
	String godot_stylebox; // Resolved res:// path; empty for none.
	float hold_duration = 0.0f; // -godot-hold-duration in seconds (0: not a hold-to-confirm element)
	float typewriter_interval = 0.0f; // seconds between two units; 0: no typewriter on this element
	uint8_t typewriter_unit = 0; // 0 grapheme, 1 word, 2 line
	Vector<ComputedStyleTypes::TypewriterPause> typewriter_pauses;
	// Not inherited: -godot-text-effect, and the typewriter an element starts (-godot-typewriter, -godot-typewriter-pauses).
	Ref<TextFxProgram> text_effect;
};

// Scroll containers, scroll and view timelines, view transitions, anchor positioning and navigation targets.
struct ScrollAnchorStyle {
	float scroll_margin[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; // scroll-margin-top, right, bottom, left (px)
	uint8_t scroll_snap_align[2] = { 0, 0 }; // scroll-snap-align block, inline: 0 none, 1 start, 2 end, 3 center
	// Scroll snapping, overscroll, scrollbars and scroll timelines (view/html_view_scroll.cpp).
	uint8_t scroll_snap_axis = 0; // scroll-snap-type: 0 none, 1 x, 2 y, 3 block, 4 inline, 5 both
	uint8_t scroll_snap_strict = 0; // scroll-snap-type: 0 proximity, 1 mandatory
	uint8_t scroll_snap_stop = 0; // 0 normal, 1 always
	// scroll-padding (top, right, bottom, left) and view-timeline-inset are in scroll_anchor().
	uint8_t overscroll_behavior[2] = { 0, 0 }; // x, y: 0 auto, 1 contain, 2 none
	uint8_t overflow_anchor = 0; // overflow-anchor: 0 auto, 1 none (scroll anchoring: view/html_view_scroll_follow.cpp)
	uint8_t scroll_follow = 0; // -godot-scroll-follow: 0 none, 1 end (a scroll container that stays at its end as content grows)
	uint8_t scroll_behavior = 0; // scroll-behavior: 0 auto (instant), 1 smooth
	uint8_t scrollbar_width = 0; // 0 auto, 1 thin, 2 none
	uint8_t scrollbar_gutter = 0; // SCROLLBAR_GUTTER_* bits
	ScrollPaddingSides scroll_padding;
	TimelineInset view_timeline_inset;
	Vector<StringName> timeline_scope; // timeline-scope: the names, or the single name "all"
	StringName scroll_timeline_name; // scroll-timeline-name: empty for none
	uint8_t scroll_timeline_axis = 0; // 0 block, 1 inline, 2 x, 3 y
	StringName view_timeline_name;
	uint8_t view_timeline_axis = 0;
	StringName view_transition_name; // view-transition-name: empty is none; HtmlView.start_view_transition() gives the element its own snapshot
	StringName position_anchor; // empty: normal or auto
	bool position_anchor_auto = false; // `auto`: the implicit anchor serves anchor() too (normal: only position-area uses it)
	bool position_anchor_none = false;
	// Anchor positioning (layout/anchor_layout.cpp). position-anchor: `auto` is the implicit anchor (a popover's invoker).
	Vector<StringName> anchor_names; // anchor-name: the dashed idents this element is an anchor under
	bool anchor_scope_all = false; // anchor-scope: all
	Vector<StringName> anchor_scope_names; // anchor-scope: the names whose anchors only this element's subtree sees
	PositionArea position_area;
	Vector<PositionTryOption> position_try_fallbacks;
	uint8_t position_try_order = 0; // 0 normal, 1 most-width, 2 most-height, 3 most-block-size, 4 most-inline-size
	uint8_t position_visibility = ComputedStyleTypes::POSITION_VISIBILITY_ANCHORS_VISIBLE;
	NavTargets nav_target; // nav-up/down/left/right (task 640): rarely set, so it lives here and not in every style
};

// clip and clip-path, apart from the masks: clip-path is far commoner and much smaller.
struct ClipStyle {
	ClipPath clip_path;
	ClipRect clip_rect; // clip
	bool clip_path_synthetic = false; // clip_path was made from clip_rect (the box is absolutely positioned): getComputedStyle(clip-path) says none
};

// Masks, mask borders and reflections.
struct MaskStyle {
	// CSS Masking 1: the mask-* lists (the layer count is mask_image's; the others cycle over it). clip-path, the mask border and
	// -webkit-box-reflect are in mask().
	Vector<BackgroundLayer> mask_image; // image_kind NONE is a layer that masks nothing out
	Vector<MaskPosition> mask_position;
	Vector<MaskSize> mask_size;
	Vector<MaskRepeat> mask_repeat;
	Vector<uint8_t> mask_origin; // 0 border-box, 1 padding-box, 2 content-box, 3 margin-box
	Vector<uint8_t> mask_clip; // the same, and 4 no-clip
	Vector<uint8_t> mask_composite; // 0 add, 1 subtract, 2 intersect, 3 exclude
	Vector<uint8_t> mask_mode; // 0 match-source, 1 alpha, 2 luminance
	uint8_t mask_type = 0; // mask-type on an SVG <mask>: 0 luminance, 1 alpha (read when the element is written out as SVG)
	BackgroundLayer mask_border_source; // mask-border-source (-webkit-mask-box-image-source); image_kind NONE: no mask border
	BorderImageGeometry mask_border;
	uint8_t mask_border_mode = 0; // 0 alpha, 1 luminance
	BoxReflect box_reflect;
};

// Filters and border images.
struct EffectStyle {
	// Filter Effects 1 and Compositing 1: filter and backdrop-filter lists, mix-blend-mode, isolation: isolate.
	Vector<FilterFunction> filter;
	Vector<FilterFunction> backdrop_filter;
	// border-image (CSS Backgrounds 3): source (image_kind IMAGE_NONE: none), slice, width, outset, repeat (0 stretch, 1 repeat, 2 round, 3 space).
	BackgroundLayer border_image_source;
	BorderImageSlice border_image_slice;
	BorderImageEdges border_image_width = default_border_image_width();
	BorderImageEdges border_image_outset;
	uint8_t border_image_repeat_x = 0;
	uint8_t border_image_repeat_y = 0;
	uint8_t box_decoration_break = 0; // 0 slice, 1 clone: what a box cut over lines (or columns) does with its edges
};

// Counters, containers, will-change and other things with no family.
struct MiscStyle {
	// width, height, min-/max-width/height written `stretch` (or -webkit-fill-available): the bits of StretchSize. The Length itself keeps auto/none;
	// css_style_finalize() turns it into the size that fills the containing block (the box's margin, and an absolute box's insets, taken off).
	uint8_t stretch_sizes = 0;
	String will_change; // will-change as written, `auto` when empty (the computed value)
	uint8_t will_change_flags = 0; // WillChangeFlags of the properties it names
	Vector<StringName> container_names;
	ContainIntrinsicSize contain_intrinsic[2]; // [0] width, [1] height (the physical axes: the logical properties map onto them)
	Vector<CounterOp> counter_set;
	// CSS Lists 3 counters.
	Vector<CounterOp> counter_reset;
	Vector<CounterOp> counter_increment;
	Length text_decoration_thickness = Length::make(Length::AUTO);
	TextOverflow text_overflow = TEXT_OVERFLOW_CLIP;
	BackgroundLayer generated_gradient; // a box made for a gradient in a list marker: it paints this over its content box (image_kind IMAGE_GRADIENT), else none
};

// Every record, with the name of the accessor ComputedStyle reads it by.
#define HTML_STYLE_RECORDS(X) \
	X(InheritedUiStyle, inherited_ui) \
	X(InheritedTextStyle, inherited_text) \
	X(SvgStyle, svg) \
	X(GridStyle, grid) \
	X(Transform3DStyle, transform3d) \
	X(GameStyle, game) \
	X(ScrollAnchorStyle, scroll_anchor) \
	X(ClipStyle, clip) \
	X(MaskStyle, mask) \
	X(EffectStyle, effects) \
	X(MiscStyle, misc)

// <accessor>_record names each record's type, for the generated code (style/css_properties_gen.py).
#define HTML_STYLE_RECORD_ALIAS(m_type, m_name) using m_name##_record = m_type;
HTML_STYLE_RECORDS(HTML_STYLE_RECORD_ALIAS)
#undef HTML_STYLE_RECORD_ALIAS

template <typename R>
class StyleRecordBox : public RefCounted {
public:
	R record;
};

// The values a style with no record of R reads: the initial ones. An inline variable and not a function's static: a read is a pointer
// select, where a static costs a call and a guard check in every accessor (task 932). So a record's member initialisers must not need
// anything set up at run time (no StringName or String literal), and nothing may read a record during static initialisation.
template <typename R>
inline const R style_record_initial_value{};

template <typename R>
_FORCE_INLINE_ const R &style_record_initial() {
	return style_record_initial_value<R>;
}

// Whether a value is the one a style with no record reads: writing it into such a style makes no record. A layer or a shape with
// nothing in it is initial whatever else it holds (nothing reads the rest).
inline bool rare_value_initial(const BackgroundLayer &p_value, const BackgroundLayer &) {
	return p_value.image_kind == BackgroundLayer::IMAGE_NONE;
}
inline bool rare_value_initial(const ClipPath &p_value, const ClipPath &) {
	return p_value.kind == ClipPath::NONE;
}
inline bool rare_value_initial(const BoxReflect &p_value, const BoxReflect &) {
	return p_value.none;
}
inline bool rare_value_initial(const GodotOutline &p_value, const GodotOutline &) {
	return p_value.is_none();
}
// (Length's == does not look at percent_unit: "0%" and "0px" are two values.)
inline bool rare_value_initial(const Length &p_value, const Length &p_default) {
	return p_value == p_default && p_value.percent_unit == p_default.percent_unit;
}
template <typename T>
inline bool rare_value_initial(const Vector<T> &p_value, const Vector<T> &) {
	return p_value.is_empty(); // Every Vector member of a record starts empty.
}
inline bool rare_value_initial(const Vector<GridTrackSize> &p_value, const Vector<GridTrackSize> &) {
	if (p_value.size() != 1) {
		return false;
	}
	const GridTrackSize &t = p_value[0];
	return t.kind == GridTrackSize::LENGTH && t.min == Length::make(Length::AUTO) && !t.min.percent_unit && t.max == Length() && !t.max.percent_unit && t.fr == 0.0f && !t.max_is_fr;
}
inline bool rare_value_initial(const GridTemplateAreas &p_value, const GridTemplateAreas &) {
	return p_value.columns == 0 && p_value.rows == 0 && p_value.cells.is_empty();
}
inline bool rare_value_initial(const GridTrackList &p_value, const GridTrackList &) {
	return p_value.none && !p_value.subgrid && !p_value.masonry && p_value.tracks.is_empty() && p_value.repeats.is_empty() && p_value.trailing_line_names.is_empty();
}
inline bool rare_value_initial(const TranslateProperty &p_value, const TranslateProperty &) {
	return !p_value.set && p_value.x == Length() && p_value.y == Length() && p_value.z == 0.0f;
}
inline bool rare_value_initial(const RotateProperty &p_value, const RotateProperty &) {
	return !p_value.set && p_value.axis[0] == 0.0f && p_value.axis[1] == 0.0f && p_value.axis[2] == 1.0f && p_value.angle == 0.0f;
}
inline bool rare_value_initial(const ScaleProperty &p_value, const ScaleProperty &) {
	return !p_value.set && p_value.s[0] == 1.0f && p_value.s[1] == 1.0f && p_value.s[2] == 1.0f;
}
template <typename T>
inline bool rare_value_initial(const T &p_value, const T &p_default) {
	return p_value == p_default;
}

struct ComputedStyle : ComputedStyleTypes {
	// Box.
	Display display = DISPLAY_INLINE;
	bool display_was_inline = false; // display was an inline-level value before it was blockified (position: absolute or fixed, float, flex and grid items, the root): where a static position goes
	Position position = POSITION_STATIC;
	BoxSizing box_sizing = BOX_SIZING_CONTENT_BOX;
	Length inset[4] = { Length::make(Length::AUTO), Length::make(Length::AUTO), Length::make(Length::AUTO), Length::make(Length::AUTO) }; // top right bottom left
	Length width = Length::make(Length::AUTO);
	Length height = Length::make(Length::AUTO);
	Length min_width = Length::make(Length::AUTO);
	Length min_height = Length::make(Length::AUTO);
	Length max_width = Length::make(Length::NONE);
	Length max_height = Length::make(Length::NONE);
	float aspect_ratio = 0.0f; // 0 = auto
	bool aspect_ratio_auto = true; // `auto` (also set with a ratio for `auto 16/9`)
	Length margin[4]; // top right bottom left
	Length padding[4];
	float border_width[4] = {}; // Computed: 0 when the style is none/hidden.
	BorderStyle border_style[4] = { BORDER_NONE, BORDER_NONE, BORDER_NONE, BORDER_NONE };
	Color border_color[4];
	BorderRadius border_radius[4]; // top-left, top-right, bottom-right, bottom-left
	float outline_width = 0.0f;
	BorderStyle outline_style = BORDER_NONE;
	bool outline_auto = false; // `outline-style: auto` (the focus ring): painted as Chrome's ring, outline_style is SOLID
	// Whether the author sets the border (any width, style, colour or image) or the radius: they choose the shape of an outline round a
	// native control (paint/display_list_builder.cpp, emit_outline). Set only where there is an outline.
	bool outline_author_border = false;
	bool outline_author_radius = false;
	Color outline_color;
	float outline_offset = 0.0f;
	Overflow overflow_x = OVERFLOW_VISIBLE;
	Overflow overflow_y = OVERFLOW_VISIBLE;
	// The body when it passed its overflow to the viewport (CSS Overflow 3, "Overflow: propagation to the viewport": the root's own
	// is visible, so the body's counts): overflow_x/y above are then its used value, visible, and these are what it was given.
	bool overflow_propagated = false;
	Overflow propagated_overflow_x = OVERFLOW_VISIBLE;
	Overflow propagated_overflow_y = OVERFLOW_VISIBLE;
	int z_index = 0;
	bool z_index_auto = true;
	Visibility visibility = VISIBILITY_VISIBLE;
	float opacity = 1.0f;
	uint8_t float_side = 0; // Later: 0 none, 1 left, 2 right.
	// column-rule-width, -style and -color stay in the style: the colour is resolved from currentColor and the width from the
	// initial `medium`, so nearly every style would differ from a record's defaults.
	float column_rule_width = 0.0f; // Computed: the written width, snapped; it stays when the style is none/hidden (unlike a border), so readers check the style first.
	BorderStyle column_rule_style = BORDER_NONE;
	Color column_rule_color;
	uint8_t clear = 0;

	// Text and fonts (inherited).
	Color color = Color(0, 0, 0);
	Vector<String> font_family; // Family names in order; generic families as "serif", "sans-serif", "monospace", "system-ui".
	float font_size = 16.0f; // px
	int font_weight = 400;
	FontStyle font_style = FONT_STYLE_NORMAL;
	float font_stretch = 100.0f; // percent
	LineHeight line_height;
	float letter_spacing = 0.0f; // px (normal = 0)
	TextAlign text_align = TEXT_ALIGN_START;
	TextAlign text_align_last = TEXT_ALIGN_START;
	TextTransform text_transform = TEXT_TRANSFORM_NONE;
	WhiteSpaceCollapse white_space_collapse = WS_COLLAPSE;
	TextWrapMode text_wrap_mode = TEXT_WRAP;
	WordBreak word_break = WORD_BREAK_NORMAL;
	LineBreak line_break = LINE_BREAK_AUTO;
	OverflowWrap overflow_wrap = OVERFLOW_WRAP_NORMAL;
	Direction direction = DIRECTION_LTR;
	WritingMode writing_mode = WRITING_MODE_HORIZONTAL_TB; // inherited
	TextOrientation text_orientation = TEXT_ORIENTATION_MIXED; // inherited
	// text-combine-upright (inherited): 0 none, 1 all, 2..4 digits N (Chrome only knows none and all; digits is ours).
	uint8_t text_combine_upright = 0;
	RubyPosition ruby_position = RUBY_POSITION_OVER; // inherited
	RubyAlign ruby_align = RUBY_ALIGN_SPACE_AROUND; // inherited
	RubyOverhang ruby_overhang = RUBY_OVERHANG_AUTO; // inherited
	bool text_emphasis_color_auto = true;
	Color text_emphasis_color;
	bool text_emphasis_under = false;
	bool text_emphasis_left = false;
	UnicodeBidi unicode_bidi = UNICODE_BIDI_NORMAL;
	StringName lang; // Inherited: the `lang` attribute of the nearest element that has one (the language of the text, for font choice and shaping).
	bool font_kerning = true;
	uint8_t list_style_type = 0; // 0 disc, 1 circle, 2 square, 3 decimal, 4 none ...; 15 a counter style by name, 16 a string, 17 symbols() (list_style_ref)
	String list_style_ref; // The name, the string or the symbols() text list_style_type 15, 16 or 17 stands for; empty for a keyword.
	uint8_t list_style_position = 0; // 0 outside, 1 inside
	String generated_image_url; // a box made for an image in `content` or a list marker: the file it draws (empty: none)
	float generated_image_resolution = 1.0f; // its image-set() density
	// Tables (inherited): border-collapse: collapse, border-spacing (horizontal, vertical px), caption-side: bottom.
	bool border_collapse = false;
	float border_spacing_h = 0.0f;
	float border_spacing_v = 0.0f;
	bool caption_bottom = false;
	uint8_t cursor = 0; // index into a cursor keyword table; maps to DisplayServer cursor shapes
	bool pointer_events = true;
	uint8_t user_select = 0; // 0 auto, 1 none, 2 text, 3 all
	bool interpolate_size_keywords = false; // interpolate-size: allow-keywords (inherited): a size may animate to and from auto, min-content and max-content
	bool field_sizing_content = false; // field-sizing: content (not inherited): an input, a textarea or a select is as big as what it shows
	// touch-action (not inherited; the view intersects it up the ancestors): which touch gestures the page leaves to the view.
	enum TouchActionBits : uint8_t {
		TOUCH_PAN_X = 1,
		TOUCH_PAN_Y = 2,
		TOUCH_PINCH_ZOOM = 4,
		TOUCH_DOUBLE_TAP = 8,
		TOUCH_ACTION_AUTO = 15,
	};
	uint8_t touch_action = TOUCH_ACTION_AUTO;
	uint8_t text_rendering = 0; // -godot-text-rendering: 0 auto (the view decides), 1 bitmap, 2 msdf (HtmlView.TextRendering)
	uint8_t forced_color_adjust = 0; // forced-color-adjust: 0 auto, 1 none, 2 preserve-parent-color (style/forced_colors.cpp)
	SvgPaint fill = []() { SvgPaint p; p.kind = SvgPaint::PAINT_COLOR; return p; }(); // fill: black
	uint8_t image_rendering = 0; // image-rendering: 0 auto, 1 smooth, 2 high-quality, 3 crisp-edges, 4 pixelated (3 and 4 draw with nearest filtering)
	FontVariant font_variant; // font-variant-caps, -ligatures, -numeric, -east-asian, -position
	uint8_t text_wrap_style = 0; // text-wrap-style: 0 auto, 1 balance, 2 stable, 3 pretty
	uint8_t hyphens = 1; // 0 none, 1 manual, 2 auto
	uint8_t hyphenate_limit_word = 0; // hyphenate-limit-chars: the shortest word, then the most letters kept before and after the hyphen; 0 is auto
	uint8_t hyphenate_limit_before = 0;
	uint8_t hyphenate_limit_after = 0;

	uint8_t text_underline_position = 0;
	// Not inherited text bits.
	uint8_t text_decoration_line = 0; // TextDecorationLine bits
	Color text_decoration_color; // currentColor resolved
	BorderStyle text_decoration_style = BORDER_SOLID;
	Ref<TextDecorationList> decorations_above; // what the elements around this one draw on its text; null for none. Not a property: css_style_inherit_from() fills it.
	mutable Ref<TextDecorationList> decorations_for_children; // what a child gets of it (css_decorations_for_children()): made once, checked against the style when used. Not part of ==.
	VerticalAlign vertical_align;
	bool table_layout_fixed = false; // table-layout: fixed (not inherited)

	// Background and effects.
	Color background_color = Color(0, 0, 0, 0);
	Vector<BackgroundLayer> background_layers;
	// What the background-* longhands were set to when no layer has an image: the layers are then dropped from background_layers (nothing
	// paints, and the rest of the module reads a non-empty list as "has a background"), but getComputedStyle still answers them as Chrome does.
	Vector<BackgroundLayer> background_layers_unpainted;
	BackgroundWritten background_written;
	Vector<Shadow> box_shadow;
	Vector<TransformFunction> transform;
	uint8_t mix_blend_mode = BLEND_NORMAL;
	bool isolation_isolate = false;
	Ref<MotionStyleBox> motion_box; // null: offset-path none and the other four offset-* longhands initial
	const MotionStyle &motion() const;
	// For writing: a box of its own (copied when copies of this style still share it), the initial MotionStyle in it when there was none.
	MotionStyle &motion_mut();
	// The members few styles set, in records of the ones that are set together (task 683). Reading never makes a
	// record: a style without one reads the initial values. Writing goes through the _mut() accessor, which gives the style a record
	// of its own (copied when copies of this style still share it), or through set_rare().
#define HTML_STYLE_RECORD_MEMBER(m_type, m_name) \
	Ref<StyleRecordBox<m_type>> m_name##_box; \
	_FORCE_INLINE_ const m_type &m_name() const { \
		return m_name##_box.is_valid() ? m_name##_box->record : style_record_initial<m_type>(); \
	} \
	m_type &m_name##_mut() { \
		return _record_mut(m_name##_box); \
	} \
	Ref<StyleRecordBox<m_type>> &_slot(const m_type *) { \
		return m_name##_box; \
	}
	HTML_STYLE_RECORDS(HTML_STYLE_RECORD_MEMBER)
#undef HTML_STYLE_RECORD_MEMBER
	template <typename R>
	static R &_record_mut(Ref<StyleRecordBox<R>> &r_box) {
		if (r_box.is_null()) {
			r_box.instantiate();
		} else if (r_box->get_reference_count() > 1) {
			Ref<StyleRecordBox<R>> own;
			own.instantiate();
			own->record = r_box->record;
			r_box = own;
		}
		return r_box->record;
	}
	// Reads one member of a record through its member pointer.
	template <typename R, typename T>
	const T &get_rare(T R::*p_member) const {
		const Ref<StyleRecordBox<R>> &box = const_cast<ComputedStyle *>(this)->_slot(static_cast<const R *>(nullptr));
		return (box.is_valid() ? box->record : style_record_initial<R>()).*p_member;
	}
	// Writes one member of a record; a value that is the initial one, into a style that has no record, writes nothing (and makes none).
	template <typename R, typename T>
	void set_rare(T R::*p_member, const typename std::common_type<T>::type &p_value) {
		Ref<StyleRecordBox<R>> &box = _slot(static_cast<const R *>(nullptr));
		if (box.is_null() && rare_value_initial(p_value, style_record_initial<R>().*p_member)) {
			return;
		}
		_record_mut(box).*p_member = p_value;
	}
	// The same for one element of an array member.
	template <typename R, typename T, size_t N>
	void set_rare_at(T (R::*p_member)[N], int p_index, const typename std::common_type<T>::type &p_value) {
		Ref<StyleRecordBox<R>> &box = _slot(static_cast<const R *>(nullptr));
		if (box.is_null() && rare_value_initial(p_value, (style_record_initial<R>().*p_member)[p_index])) {
			return;
		}
		(_record_mut(box).*p_member)[p_index] = p_value;
	}
	bool has_motion_path() const { return motion_box.is_valid() && motion_box->style.path != MotionStyle::PATH_NONE; }
	// The predicates below are asked of every box in layout, hit testing and paint: each looks for the record before reading it, so a
	// style without one (nearly all) pays one pointer test a record (task 932).
	bool has_individual_transform() const { return transform3d_box.is_valid() && (transform3d_box->record.translate_property.set || transform3d_box->record.rotate_property.set || transform3d_box->record.scale_property.set); }
	bool has_transform() const { return !transform.is_empty() || has_individual_transform() || has_motion_path(); }
	bool has_perspective() const { return transform3d_box.is_valid() && transform3d_box->record.perspective > 0.0f; }
	bool has_preserve_3d() const { return transform3d_box.is_valid() && transform3d_box->record.transform_style_preserve_3d; }
	bool has_filters() const { return effects_box.is_valid() && (!effects_box->record.filter.is_empty() || !effects_box->record.backdrop_filter.is_empty()); }
	// The used value of transform-style: preserve-3d is flat for anything that has to be drawn as one picture (CSS Transforms 2,
	// "grouping property values"): opacity, a filter or backdrop filter, a blend mode, isolation, an overflow that clips, a material.
	bool used_preserve_3d() const {
		return has_preserve_3d() && opacity >= 1.0f && !has_filters() && mix_blend_mode == BLEND_NORMAL && !isolation_isolate && overflow_x != OVERFLOW_HIDDEN && overflow_x != OVERFLOW_SCROLL && overflow_x != OVERFLOW_AUTO && overflow_y != OVERFLOW_HIDDEN && overflow_y != OVERFLOW_SCROLL && overflow_y != OVERFLOW_AUTO && content_visibility == CONTENT_VISIBILITY_VISIBLE && (game_box.is_null() || game_box->record.godot_material.is_empty()) && (clip_box.is_null() || clip_box->record.clip_path.kind == ClipPath::NONE) && (mask_box.is_null() || (mask_box->record.box_reflect.none && !has_mask()));
	}
	// A transform (also translate, rotate and scale), a perspective, a filter, a backdrop-filter or preserve-3d makes the element the
	// containing block of its absolute and fixed descendants (and a stacking context).
	bool makes_containing_block() const { return has_transform() || has_perspective() || has_preserve_3d() || has_filters() || (used_contain() & (CONTAIN_LAYOUT | CONTAIN_PAINT)) != 0 || (misc_box.is_valid() && (misc_box->record.will_change_flags & WILL_CHANGE_CONTAINING_BLOCK)); }
	// will-change names a property that would make the element a stacking context.
	bool will_change_stacking() const { return misc_box.is_valid() && (misc_box->record.will_change_flags & (WILL_CHANGE_STACKING | WILL_CHANGE_CONTAINING_BLOCK)) != 0; }
	// The part of that which is the transform family: what makes the element's own matrix (or the one it gives its children).
	bool has_transform_family() const { return has_transform() || has_perspective() || has_preserve_3d(); }
	// What hit testing's pruning reads of a box (LayoutTree::hit_test): where it can be hit differs from where its ink is. The style engine moves
	// its hit stamp when a style gains or loses this (StyleEngine::get_hit_stamp()), so a change here must be one of the three it looks at.
	bool hit_special() const { return has_transform_family() || (transform3d_box.is_valid() && transform3d_box->record.backface_hidden) || position == POSITION_FIXED || position == POSITION_STICKY; }
	bool has_mask() const {
		if (mask_box.is_null()) {
			return false;
		}
		if (mask().mask_border_source.image_kind != BackgroundLayer::IMAGE_NONE) {
			return true;
		}
		for (const BackgroundLayer &l : mask().mask_image) {
			if (l.image_kind != BackgroundLayer::IMAGE_NONE) {
				return true;
			}
		}
		return false;
	}
	// -webkit-text-stroke and -webkit-text-fill-color (currentColor resolved), and paint-order: 0 normal (fill stroke markers), 1 fill
	// markers stroke, 2 stroke fill markers, 3 stroke markers fill, 4 markers fill stroke, 5 markers stroke fill.
	float text_stroke_width = 0.0f;
	Color text_stroke_color; // when not text_stroke_current
	Color text_fill_color; // when not text_fill_current
	bool text_stroke_current = true; // currentcolor, which an inheriting element resolves against its own color
	bool text_fill_current = true;
	Color stroke_color() const { return text_stroke_current ? color : text_stroke_color; }
	Color fill_color() const { return text_fill_current ? color : text_fill_color; }
	uint8_t paint_order = 0;
	bool paints_stroke_first() const { return paint_order == 2 || paint_order == 3 || paint_order == 5; }

	// -webkit-line-clamp with display: -webkit-box and -webkit-box-orient: vertical.
	int line_clamp = 0; // 0 none
	bool display_webkit_box = false;
	// `display: grid-lanes` and `inline-grid-lanes` (CSS Grid Lanes, behind a flag in Chrome 159): `display` is grid or inline-grid and this says the
	// container packs its items into the lanes of grid-template-columns (masonry).
	bool display_grid_lanes = false;
	uint8_t box_orient = 0; // 0 horizontal, 1 vertical

	// Flex.
	FlexDirection flex_direction = FLEX_ROW;
	FlexWrap flex_wrap = FLEX_NOWRAP;
	float flex_grow = 0.0f;
	float flex_shrink = 1.0f;
	Length flex_basis = Length::make(Length::AUTO); // `content` is MAX_CONTENT here
	int order = 0;
	AlignValue justify_content;
	AlignValue align_content;
	AlignValue align_items;
	AlignValue align_self = { ALIGN_AUTO };
	AlignValue justify_items = { ALIGN_NORMAL, false, false, true };
	AlignValue justify_self = { ALIGN_AUTO };
	Length row_gap = Length::make(Length::NORMAL);
	Length column_gap = Length::make(Length::NORMAL);

	// A box with a column width or count (and no other formatting context kind) lays its content out in columns.
	bool is_multicol() const { return grid().column_count > 0 || grid().column_width.kind != Length::AUTO; }

	GridLine grid_row_start, grid_row_end, grid_column_start, grid_column_end;

	// Animation.
	Vector<TransitionDef> transitions;
	Vector<AnimationDef> animations;

	// Generated content (::before/::after): `content` as a list of strings/attr()/counters, flattened to text here.
	bool content_none = true; // `none`/`normal`: no box.
	String content_text; // The strings and attr() values joined; counters add nothing here (see content_items).
	Vector<ContentItem> content_items; // Only when the value has a counter() or counters() or an image: every piece, in order.
	// `content` that is one image and nothing else: on an element it replaces what the element has inside (CSS Content 3), and the
	// element is a replaced box of the image's size.
	const ContentItem *single_content_image() const { return !content_none && content_items.size() == 1 && content_items[0].kind == ContentItem::IMAGE ? &content_items[0] : nullptr; }

	// Container queries (CSS Containment 3): container-type and container-name.
	ContainerType container_type = CONTAINER_NORMAL;
	bool container_anchored = false; // container-type: anchored (alone or with size / inline-size): @container anchored() asks about it
	ContentVisibility content_visibility = CONTENT_VISIBILITY_VISIBLE;
	uint8_t contain = 0; // ContainBits written by `contain`

	// Form controls: appearance (0 auto, 1 none, 2 base-select; the other keywords are auto; 3 is auto with the native look taken away by an
	// author border or background, which reads back as auto), accent-color and caret-color
	// (inherited; `auto` leaves the colour to the control), resize (0 none, 1 both, 2 horizontal, 3 vertical).
	uint8_t appearance = 0;
	bool accent_auto = true;
	Color accent_color;
	uint8_t resize = 0;
	// color-scheme (inherited): COLOR_SCHEME_LIGHT / _DARK bits of the keywords, _ONLY when `only` was given; scheme_dark is the scheme the
	// element is drawn with (dark only when the keywords say so, or name both and the user prefers dark): what the system colours, light-dark()
	// and the UA sheet's control colours follow.
	enum { COLOR_SCHEME_LIGHT = 1,
		COLOR_SCHEME_DARK = 2,
		COLOR_SCHEME_ONLY = 4 };
	uint8_t color_scheme = 0;
	bool scheme_dark = false;
	// -godot-edge-color: the 1px ring a native-looking control (appearance auto, see ua_stylesheet.css) draws on the edge of its border box,
	// inside the border (Chrome's native theme paints a 1px edge in the 2px border's place). Transparent draws nothing.
	Color edge_color = Color(0, 0, 0, 0);
	// Focus scopes, input and scrolling extensions for game UIs (view/html_view_scopes.cpp).
	uint8_t focus_wrap = 0; // -godot-focus-wrap: 0 none, 1 wrap
	uint8_t focus_group = 0; // -godot-focus-group: FOCUS_GROUP_* bits
	uint8_t godot_layer = 0; // -godot-layer: 0 auto, 1 view, 2 viewport (which rectangle a top layer element is laid out in and may be drawn over)
	uint8_t haptic = 0; // -godot-haptic (inherited): index of kw_haptic, 0 none
	bool scopes_anchor_name(const StringName &p_name) const { return scroll_anchor().anchor_scope_all || scroll_anchor().anchor_scope_names.has(p_name); }
	// The inset or size of this box is an anchor() / anchor-size() expression (set by the parse of those properties).
	bool uses_anchor_functions = false;
	// A length of this style was worked out from the font's own measures (ex, ch, cap, ic, lh): a face that arrives after it restyles the
	// element, and nothing else (a style that read none keeps what it has). Not inherited; no part of what styles compare equal by.
	bool reads_font_metrics = false;
	bool uses_anchor_positioning() const { return position == POSITION_ABSOLUTE || position == POSITION_FIXED ? (uses_anchor_functions || scroll_anchor().position_area.is_set || !scroll_anchor().position_try_fallbacks.is_empty() || scroll_anchor().position_anchor_none || !scroll_anchor().position_anchor.is_empty() || scroll_anchor().position_anchor_auto || justify_self.value == ALIGN_ANCHOR_CENTER || align_self.value == ALIGN_ANCHOR_CENTER) : false; }

	enum ScrollbarGutterBits : uint8_t {
		SCROLLBAR_GUTTER_STABLE = 1 << 0,
		SCROLLBAR_GUTTER_BOTH_EDGES = 1 << 1,
	};
	// The scrolling axes snapping is on for (block is y, inline is x in the horizontal writing modes this engine has).
	bool snaps_x() const { return scroll_anchor().scroll_snap_axis == 1 || scroll_anchor().scroll_snap_axis == 4 || scroll_anchor().scroll_snap_axis == 5; }
	bool snaps_y() const { return scroll_anchor().scroll_snap_axis == 2 || scroll_anchor().scroll_snap_axis == 3 || scroll_anchor().scroll_snap_axis == 5; }

	Ref<CustomPropertyMap> custom_properties;

	enum FocusGroupBits : uint8_t {
		FOCUS_GROUP = 1 << 0, // arrow navigation stays inside
		FOCUS_GROUP_EXIT_UP = 1 << 1,
		FOCUS_GROUP_EXIT_DOWN = 1 << 2,
		FOCUS_GROUP_EXIT_LEFT = 1 << 3,
		FOCUS_GROUP_EXIT_RIGHT = 1 << 4,
	};

	// Helpers used by layout.
	bool is_table_part() const { return display >= DISPLAY_TABLE_ROW_GROUP && display <= DISPLAY_TABLE_CAPTION; } // not table / inline-table themselves
	bool is_out_of_flow() const { return position == POSITION_ABSOLUTE || position == POSITION_FIXED || float_side != 0; }
	bool is_vertical() const { return writing_mode != WRITING_MODE_HORIZONTAL_TB; }
	bool is_inline_level() const { return display == DISPLAY_RUBY || display == DISPLAY_INLINE || display == DISPLAY_INLINE_BLOCK || display == DISPLAY_INLINE_FLEX || display == DISPLAY_INLINE_GRID; }
	bool establishes_flex() const { return display == DISPLAY_FLEX || display == DISPLAY_INLINE_FLEX; }
	bool establishes_grid() const { return display == DISPLAY_GRID || display == DISPLAY_INLINE_GRID; }
	// What the author wrote for the overflow, used value or not (getComputedStyle, and the viewport's own overflow).
	Overflow specified_overflow_x() const { return overflow_propagated ? propagated_overflow_x : overflow_x; }
	Overflow specified_overflow_y() const { return overflow_propagated ? propagated_overflow_y : overflow_y; }
	bool is_scroll_container() const { return overflow_x != OVERFLOW_VISIBLE && overflow_x != OVERFLOW_CLIP; }
	// Containment that container-type implies: size containment on the contained axes (the content does not count towards the
	// box's size) and, with it, an independent formatting context. Chrome gives container-type no more than that: no layout
	// containment, so absolutely positioned descendants still look for a positioned ancestor beyond the container, and no
	// stacking context. It does not apply to a box that is not a principal block-level or atomic inline-level box: a
	// non-atomic inline, display: contents and none, and the internal table boxes.
	uint8_t contained_axes() const {
		if (container_type == CONTAINER_NORMAL || display == DISPLAY_INLINE || display == DISPLAY_NONE || display == DISPLAY_CONTENTS || is_table_part()) {
			return 0;
		}
		return container_type == CONTAINER_SIZE ? (CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK) : CONTAINER_AXIS_INLINE;
	}
	// `contain` and content-visibility apply to boxes of a few kinds. Layout, paint and style containment: every box but a non-atomic
	// inline, an internal ruby box, and an internal table box other than a table cell (a caption is a block container in the table
	// wrapper, so it takes them); display: none and contents have no box.
	bool contain_box_applies() const {
		return display != DISPLAY_INLINE && display != DISPLAY_NONE && display != DISPLAY_CONTENTS && display != DISPLAY_RUBY && display != DISPLAY_RUBY_BASE && display != DISPLAY_RUBY_TEXT && (!is_table_part() || display == DISPLAY_TABLE_CELL || display == DISPLAY_TABLE_CAPTION);
	}
	// Size containment from `contain`: the same boxes, but not a table (Chrome 159 lays a display: table box out by its content whatever
	// `contain: size` says), nor a table cell.
	bool contain_size_applies() const {
		return contain_box_applies() && display != DISPLAY_TABLE && display != DISPLAY_INLINE_TABLE && display != DISPLAY_TABLE_CELL;
	}
	// content-visibility applies to the boxes that can have size containment (and to cells and captions: Chrome skips their contents, and
	// ignores it on a display: table box and on the other table parts), and skipping their contents needs a box that lays children out
	// itself: not an inline, a table (or its other parts), nor a display: none or contents element.
	bool can_skip_contents() const {
		return display != DISPLAY_INLINE && display != DISPLAY_NONE && display != DISPLAY_CONTENTS && display != DISPLAY_TABLE && display != DISPLAY_INLINE_TABLE && display != DISPLAY_RUBY && display != DISPLAY_RUBY_BASE && display != DISPLAY_RUBY_TEXT && (!is_table_part() || display == DISPLAY_TABLE_CELL || display == DISPLAY_TABLE_CAPTION);
	}
	// content-visibility as it takes effect: visible on a box it does not apply to.
	ContentVisibility used_content_visibility() const { return content_visibility == CONTENT_VISIBILITY_VISIBLE || !can_skip_contents() ? CONTENT_VISIBILITY_VISIBLE : content_visibility; }
	// The containment this box has, of every origin: `contain` where it applies, and content-visibility: auto or hidden, which apply
	// layout, style and paint containment (size too, while the contents are skipped: size_contained_axes()).
	uint8_t used_contain() const {
		if (contain == 0 && content_visibility == CONTENT_VISIBILITY_VISIBLE) {
			return 0;
		}
		uint8_t c = 0;
		if (contain_box_applies()) {
			c = contain & (CONTAIN_LAYOUT | CONTAIN_STYLE | CONTAIN_PAINT);
		}
		if (contain_size_applies()) {
			c |= contain & (CONTAIN_SIZE | CONTAIN_INLINE_SIZE);
		}
		if (content_visibility != CONTENT_VISIBILITY_VISIBLE && contain_box_applies()) {
			c |= CONTAIN_LAYOUT | CONTAIN_STYLE | CONTAIN_PAINT; // (a table has them, though its contents are not skipped: used_content_visibility())
		}
		return c;
	}
	// Layout containment: an independent formatting context, a containing block for absolute and fixed boxes, a stacking context, and
	// the baseline of an inline-block is the bottom margin edge. Paint containment: the same three, and the contents are clipped to the
	// padding box.
	bool contains_layout() const { return (used_contain() & CONTAIN_LAYOUT) != 0; }
	bool contains_paint() const { return (used_contain() & CONTAIN_PAINT) != 0; }
	// Whether painting clips the contents: a non-visible overflow on either axis, or paint containment (overflow: clip is the same clip).
	bool clips_contents() const { return overflow_x != OVERFLOW_VISIBLE || overflow_y != OVERFLOW_VISIBLE || (contains_paint() && display != DISPLAY_TABLE && display != DISPLAY_INLINE_TABLE); } // (not a table: its caption is outside the padding box)
	// Size containment of any origin, which layout reads: container-type's (above), content-visibility: hidden's, which skips the
	// contents (Chrome: size, layout, style and paint containment), and `contain: size` and `inline-size`. The box has no size of its
	// contents on those axes. container-type applies to the same boxes as `contain: size` does.
	uint8_t size_contained_axes() const {
		uint8_t axes = contained_axes();
		if (used_content_visibility() == CONTENT_VISIBILITY_HIDDEN) {
			return CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK;
		}
		if (contain & (CONTAIN_SIZE | CONTAIN_INLINE_SIZE) && contain_size_applies()) {
			axes |= (contain & CONTAIN_SIZE) ? (CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK) : CONTAINER_AXIS_INLINE;
		}
		return axes;
	}
	// What @container conditions can ask of this box: contained_axes() plus CONTAINER_AXIS_ANCHORED. An anchored container needs no
	// size containment, only a box (it is positioned against an anchor, which layout reports).
	uint8_t query_axes() const {
		uint8_t axes = contained_axes();
		if (container_anchored && display != DISPLAY_INLINE && display != DISPLAY_NONE && display != DISPLAY_CONTENTS && !is_table_part()) {
			axes |= CONTAINER_AXIS_ANCHORED;
		}
		return axes;
	}
	float computed_line_height() const; // NORMAL uses the primary font's ascent + descent + line gap.
};

class StyleEngine;

// The computed styles of one document, in slots (task 400 part B, DESIGN.md "Pooled styles"). A slot is a separately allocated
// ComputedStyle with a fixed address for as long as it lives, and any number of elements may point at one (Node::style_index) when
// their styles are equal: `refs` counts the elements. A slot with one element is that element's alone, and is written in place (the
// layout boxes hold its address and see the change); a shared one is copied before it is written (StyleResult::writable()).
// Pseudo-element styles are slots nobody shares. A slot the style sharing table hands out (a donor) is never written: an element that
// has to change it takes a copy, so the table's entry stays true. A slot nobody uses any more is parked, not freed (a donor stays,
// with no element on it, for as long as the table keeps it): boxes that have not been re-pointed yet still hold its address (until
// StyleResult::end_frame()). Per slot the engine keeps what it needs to share and to inherit: the class (equal class, equal style),
// the font-size keyword and whether the cascade read custom properties.
class StylePool {
public:
	struct Entry {
		ComputedStyle *style = nullptr;
		uint32_t refs = 0; // elements that point at it
		uint32_t klass = 0;
		uint8_t keyword = 3;
		bool reads_viewport = false; // computing the style read the viewport's size (a vw or vh unit, env()): a resize computes it again (task 687)
		bool donor = false; // the style sharing table hands it out under share_key: it is not written, and it lives while the table keeps it
		uint16_t uses_customs = 0; // the custom properties the cascade read: a bit for each of 15 groups of names, and 0x8000 for any (declares one, or an unnamed one)
		uint64_t share_key = 0;
		bool parked = false; // released, freed when the frame ends
	};

private:
	LocalVector<Entry> entries;
	LocalVector<int32_t> free_ids;
	LocalVector<int32_t> parked_ids;
	uint64_t epoch_value = 1;

	int32_t _take_id();

public:
	StylePool() {}
	StylePool(const StylePool &) = delete;
	StylePool &operator=(const StylePool &) = delete;
	~StylePool() { clear(); }

	// The number of slot ids (live, parked and free ones): what a slot index must be below.
	int32_t size() const { return entries.size(); }
	// Slots in use: live and parked.
	int32_t used_count() const { return entries.size() - free_ids.size(); }
	// Styles alive now: what the memory is made of (a parked one is about to go).
	int32_t live_count() const { return entries.size() - free_ids.size() - parked_ids.size(); }
	// Of those, the donors no element is on.
	int32_t orphan_count() const;
	bool has_slot(int32_t p_slot) const { return p_slot >= 0 && p_slot < (int32_t)entries.size() && entries[p_slot].style != nullptr; }
	const ComputedStyle &operator[](int32_t p_slot) const { return *entries[p_slot].style; }
	const ComputedStyle *get_or_null(int32_t p_slot) const { return has_slot(p_slot) ? entries[p_slot].style : nullptr; }
	const Entry &entry(int32_t p_slot) const { return entries[p_slot]; }
	uint32_t refs(int32_t p_slot) const { return entries[p_slot].refs; }
	// Whether the slot is the donor the sharing table hands out under p_key.
	bool is_donor_for(int32_t p_slot, uint64_t p_key) const {
		return has_slot(p_slot) && !entries[p_slot].parked && entries[p_slot].donor && entries[p_slot].share_key == p_key;
	}
	bool is_donor(int32_t p_slot) const { return has_slot(p_slot) && entries[p_slot].donor; }
	// Per-slot facts the engine keeps (valid until the next add).
	uint32_t &klass(int32_t p_slot) { return entries[p_slot].klass; }
	uint8_t &keyword(int32_t p_slot) { return entries[p_slot].keyword; }
	uint16_t &uses_customs(int32_t p_slot) { return entries[p_slot].uses_customs; }
	bool &reads_viewport(int32_t p_slot) { return entries[p_slot].reads_viewport; }

	// A new slot holding p_style, with one element on it (the caller points one at it). Returns the slot.
	int32_t add(const ComputedStyle &p_style);
	int32_t add(ComputedStyle &&p_style);
	int32_t push_back(const ComputedStyle &p_style) { return add(p_style); }
	// A donor with no element on it: the sharing table keeps it to hand out under p_key.
	int32_t add_donor(const ComputedStyle &p_style, uint64_t p_key);
	// Makes the slot (which an element is on) the donor for p_key.
	void make_donor(int32_t p_slot, uint64_t p_key);
	// The table lets go of the slot: it is freed when no element is on it (at the frame's end).
	void drop_donor(int32_t p_slot);
	// One more element on the slot.
	void retain(int32_t p_slot);
	// One element less. At none the slot is parked (a donor stays).
	void release(int32_t p_slot);
	// For writing: only a slot with at most one element that is not a donor (StyleResult::writable() makes sure).
	ComputedStyle &write(int32_t p_slot);
	// Frees the parked slots.
	void end_frame();
	// Frees everything at once (nothing may hold a slot's address any more: the layout tree is cleared first, or goes full).
	void clear();
	// Hands every slot to r_other (which lets go of its own first) and leaves this pool empty, as clear() does (a new epoch). The styles
	// keep their addresses: a full restyle reads the styles of before from r_other while it fills this pool again.
	void move_all_to(StylePool &r_other);
	// Changes only in clear(): what retained pointers into the pool were made against.
	uint64_t epoch() const { return epoch_value; }
};

struct StyleMove {
	NodeId node = INVALID_NODE;
	const ComputedStyle *from = nullptr; // the slot the node had (an address to compare with, never read)
};

// The style engine's result for one document: one ComputedStyle per element (Node::style_index), plus pseudo-element
// styles. Text nodes use their parent's style.
struct StyleResult {
	// Non-owning link to the engine that produced this result: readers that need a style inside a display: none subtree
	// (which update() does not store) ask engine->compute_on_demand() through it.
	const StyleEngine *engine = nullptr;
	StylePool styles;
	struct PseudoStyle {
		NodeId element = INVALID_NODE;
		PseudoElement which = PSEUDO_ELEMENT_NONE;
		int32_t style_index = -1;
		LocalVector<uint16_t> declared; // ::first-line and ::first-letter: the longhands the rules declared (the rest is inherited or initial).
	};
	Vector<PseudoStyle> pseudo_styles;
	// (element << 8 | PseudoElement) -> index in pseudo_styles. Maintained by the style engine. (Contract addition.)
	HashMap<uint64_t, int32_t> pseudo_index;
	HashSet<NodeId> pseudo_owners; // the elements that have an entry in pseudo_index
	// The @position-try rules of the document's style sheets (the style engine's, valid while they are loaded). Layout reads the
	// declarations of the ones position-try-fallbacks names.
	const HashMap<StringName, const CssRule *> *position_try_rules = nullptr;
	// The counter styles (the author's @counter-style rules and the predefined ones) markers and counter() are written in; null reads
	// as the predefined ones alone.
	const CounterStyles *counter_styles = nullptr;
	// Some style of this result has content-visibility other than visible, or an auto contain-intrinsic-size (a box that remembers its
	// size): LayoutEngine::collect_content_visibility() has boxes to find. Set by the style engine as it stores a style, cleared by its
	// full restyle, so a page without any skips the walk over every box after each layout. True until the engine says otherwise.
	bool may_have_content_visibility = true;
	// Some style of this result is not horizontal-tb, or is a ruby: FlowCtx::assign_frames() has frames to give. Same rules as above.
	bool may_have_flows = true;
	// Some style of this result has `resize` (FormControls::place_resizers() looks at the boxes of such a host) or a text effect or a typewriter
	// (TextFx::sync() looks at the boxes with one). Same rules as above.
	bool may_have_resize = true;
	bool may_have_text_fx = true;
	bool may_have_blend = true; // Some style of this result has mix-blend-mode other than normal (Builder::find_isolated_contexts()).
	bool may_have_backdrop = true; // Some style of this result has a backdrop-filter (Builder::subtree_has_backdrop(): a page without one skips its walks).
	bool may_have_abspos = true; // Some style of this result has position: absolute or fixed (Builder::_collect_rec(): a page without one does not look into clips for them).
	// Some style of this result has counter-reset, counter-increment or counter-set, or a counter() or counters() in its content: FlowCtx
	// keeps the counters at every element while it builds the boxes (LayoutTree::counter_states), so that an edit can be laid out in part.
	bool may_have_counters = true;
	// Some style of this result is a list item that shows a number (an <ol>'s): FlowCtx keeps the counters at the lists and their items, so that an item
	// that comes, goes or changes can be laid out in part (task 789).
	bool may_have_numbered_lists = true;
	void note_style(const ComputedStyle &p_style) {
		if (p_style.content_visibility != CONTENT_VISIBILITY_VISIBLE || p_style.misc().contain_intrinsic[0].is_auto || p_style.misc().contain_intrinsic[1].is_auto) {
			may_have_content_visibility = true;
		}
		if (p_style.writing_mode != WRITING_MODE_HORIZONTAL_TB || p_style.display == DISPLAY_RUBY) {
			may_have_flows = true;
		}
		if (p_style.resize != 0) {
			may_have_resize = true;
		}
		if (p_style.game().text_effect.is_valid() || p_style.game().typewriter_interval > 0.0f) {
			may_have_text_fx = true;
		}
		if (p_style.mix_blend_mode != BLEND_NORMAL) {
			may_have_blend = true;
		}
		if (!p_style.effects().backdrop_filter.is_empty()) {
			may_have_backdrop = true;
		}
		if (p_style.position == POSITION_ABSOLUTE || p_style.position == POSITION_FIXED) {
			may_have_abspos = true;
		}
		if (!may_have_numbered_lists && p_style.display == DISPLAY_LIST_ITEM && (p_style.list_style_type == 3 || (p_style.list_style_type >= 5 && p_style.list_style_type <= 12) || p_style.list_style_type >= 15)) {
			may_have_numbered_lists = true;
		}
		if (!may_have_counters && (!p_style.misc().counter_reset.is_empty() || !p_style.misc().counter_increment.is_empty() || !p_style.misc().counter_set.is_empty() || !p_style.content_items.is_empty())) {
			for (const ContentItem &item : p_style.content_items) {
				if (item.kind == ContentItem::COUNTER || item.kind == ContentItem::COUNTERS) {
					may_have_counters = true;
					break;
				}
			}
			if (!p_style.misc().counter_reset.is_empty() || !p_style.misc().counter_increment.is_empty() || !p_style.misc().counter_set.is_empty()) {
				may_have_counters = true;
			}
		}
	}
	// The elements whose slot changed since end_frame(), oldest first: a layout tree re-points the boxes it holds (LayoutTree::sync_styles()).
	// Absolute numbers: entry i of the list is number moves_base + i.
	LocalVector<StyleMove> moves;
	uint64_t moves_base = 0;
	uint64_t move_end() const { return moves_base + moves.size(); }
	// For writing the style of an element in place: its own slot (a style shared with other elements is copied first, the element
	// moves to the copy and the move is logged). Null when it has no style. Every in-place write goes through here.
	ComputedStyle *writable(Dom &p_dom, NodeId p_node);
	// Points the element at another slot (a move is logged when it had one). The slot's elements count is the caller's to do for the
	// new one (retain() or add()); the old one is released here.
	void move_to_slot(Dom &p_dom, NodeId p_node, int32_t p_slot);
	// Takes the style away from the element (display: none subtrees): the slot is released.
	void drop_style(Dom &p_dom, NodeId p_node);
	// The frame is over: layout and paint have used the log and the parked slots.
	void end_frame();
	// Every style goes at once (a full restyle, a new document): nothing may hold a slot's address any more, or it goes through a full layout.
	// p_keep_old takes the styles that went (StylePool::move_all_to()), for a restyle that compares with them.
	void clear_styles(StylePool *r_keep_old = nullptr);
	const ComputedStyle *get(const Dom &p_dom, NodeId p_node) const; // Text nodes: parent's style.
	const ComputedStyle *get_pseudo(NodeId p_element, PseudoElement p_which) const;
	// The style whose overflow (and scrollbar properties) the viewport uses: the root's, or the body's when it passed its own up
	// because the root's is visible. Null before the first style. The viewport's overflow is its specified_overflow_x()/y(), with
	// visible meaning auto and clip meaning hidden.
	const ComputedStyle *viewport_style(const Dom &p_dom) const;
};

// The OpenType features (tag -> value) the font-variant-* properties ask for. font-feature-settings applies over them.
void css_font_variant_features(const FontVariant &p_variant, Dictionary &r_features);

} // namespace HtmlUI
