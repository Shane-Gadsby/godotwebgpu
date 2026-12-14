/**************************************************************************/
/*  layout_model.h                                                        */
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

#include "visual_edit.h"

#include "core/math/rect2.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"

// What the Layout pane of the UI main screen draws and writes, between the page (computed values and boxes HtmlView reports) and the
// text patch: the grid and flex overlays' geometry and the box model's edits, as the browsers' dev tools do them. Plain numbers and
// strings, no scene types, so the unit tests drive it.

namespace HtmlUI {

// The tracks of one axis of a grid container, as HtmlView.get_computed_style() answers grid-template-columns / -rows for a laid out
// grid: "[full-start] 120px [main-start] 312px [main-end] 80px". sizes are the used track sizes, names[i] the names of line i
// (sizes.size() + 1 lines, most of them with none).
struct LayoutTracks {
	bool valid = false;
	bool subgrid = false;
	Vector<float> sizes;
	Vector<Vector<String>> names;
};

struct LayoutGridArea {
	String name;
	int row_start = 1; // Lines, 1-based; the end line is exclusive, as in grid-area.
	int column_start = 1;
	int row_end = 2;
	int column_end = 2;
};

// A line of the grid: the track before it ends at `before`, the one after starts at `after` (equal without a gap).
struct LayoutGridLine {
	int number = 1; // From 1.
	int negative = -1; // From the end, -1 is the last line.
	float before = 0;
	float after = 0;
	Vector<String> names; // The template's, then name-start / name-end of every area that starts or ends here.
};

struct LayoutGridTrack {
	float start = 0;
	float end = 0;
	String label; // "1fr·312px" when the template said something other than the size it came to, else "312px"; empty without a template.
};

struct LayoutGridAreaRect {
	String name;
	Rect2 rect;
};

struct LayoutGridGeometry {
	bool valid = false;
	Rect2 content; // The container's content box.
	Vector<LayoutGridLine> column_lines;
	Vector<LayoutGridLine> row_lines;
	Vector<LayoutGridTrack> columns;
	Vector<LayoutGridTrack> rows;
	Vector<Rect2> gaps; // The gutters, columns' then rows'.
	Vector<LayoutGridAreaRect> areas;
	Rect2 tracks; // The union of the tracks: smaller than content when justify-content or align-content moved them.
};

// One flex item as the page reports it.
struct LayoutFlexItem {
	Rect2 border;
	float margin[4] = {}; // top, right, bottom, left.
	int order = 0; // The `order` property: items are laid out by it.
	float base_main = -1; // The flex base size as a border-box size along the main axis, px; below 0 when it is the content's.
};

// The flexing of one item: from where its base size ended to where its used size does, along the main axis.
struct LayoutFlexArrow {
	Point2 from;
	Point2 to;
	bool grow = false; // The item grew (flex-grow); otherwise it shrank.
};

struct LayoutFlexGeometry {
	bool valid = false;
	Rect2 content;
	bool column = false;
	Vector<Rect2> items; // Border boxes.
	Vector<Rect2> lines; // One per flex line: a single line spans the container's cross size.
	Vector<Rect2> spaces; // Hatched: the gaps and the free space justify-content shares out, and the gaps between lines.
	Vector<Rect2> separators; // Zero-width (or -height) rects: the middle of the space between two lines.
	Vector<LayoutFlexArrow> arrows; // One per item whose used size is not its base size.
};

// A box model edit: the declarations to write, or an error to show.
struct LayoutBoxEdit {
	bool ok = false;
	String error;
	Vector<StyleProperty> properties;
};

// What a box model edit needs to know about the element.
struct LayoutBoxContext {
	bool border_box_sizing = false;
	float padding[4] = {}; // top, right, bottom, left, used px.
	float border[4] = {};
	String border_style[4] = { "none", "none", "none", "none" };
};

class LayoutModel {
public:
	// ---- Grid ----
	static LayoutTracks parse_tracks(const String &p_text);
	// grid-template-areas as computed: `"head head" "nav main"`, `.` for a cell with no area. "none" gives no areas.
	static Vector<LayoutGridArea> parse_areas(const String &p_text);
	// The tracks and lines of a grid whose content box is p_content. p_justify and p_align are justify-content and align-content
	// (centre, end and the space-* values move the tracks and widen the gutters; left and right are physical), the gaps are used px.
	// p_rtl: the columns run from the right, so track 1 (and line 1) is the rightmost one.
	static LayoutGridGeometry grid_geometry(const Rect2 &p_content, const String &p_columns, const String &p_rows, const String &p_areas, float p_column_gap, float p_row_gap, const String &p_justify = "normal", const String &p_align = "normal", bool p_rtl = false, const String &p_columns_specified = String(), const String &p_rows_specified = String());
	// The label of each track: its size as the page used it, preceded by what the template wrote for it (`1fr·312px`) when that is
	// not the same thing. p_specified is the declared grid-template-columns / -rows; one that cannot be matched with the used sizes
	// track by track (auto-fill, auto-fit, subgrid) gives plain sizes.
	static Vector<String> track_labels(const String &p_specified, const Vector<float> &p_used);
	// "120px" for a track, "1.5px" at most two decimals.
	static String format_size(float p_value);
	// The label of a line under the overlay's setting: 0 hide the labels, 1 numbers, 2 names (one per text line). A line with no name
	// shows its number in mode 2 too, so every line can be told apart.
	static String line_label(const LayoutGridLine &p_line, int p_mode, bool p_negative);

	// ---- Flex ----
	// p_direction, p_wrap, p_justify: the computed values; p_gaps are the main-axis and cross-axis gap in px. p_items in document
	// order (the flex items: not display none, not out of flow).
	static LayoutFlexGeometry flex_geometry(const Rect2 &p_content, const String &p_direction, const String &p_wrap, const String &p_justify, const Vector<LayoutFlexItem> &p_items, bool p_rtl = false);

	// ---- Box model ----
	// The text of a box model field as a declaration. p_property: margin-top, padding-left, border-bottom-width, width or height.
	// "" and "-" remove the declaration. A plain number is px; the width and height of a border-box element take the padding and
	// border in. A border width on an element whose border style is none writes style solid too.
	static LayoutBoxEdit box_edit(const String &p_property, const String &p_text, const LayoutBoxContext &p_context);
	// The text a field shows for a used value: at most two decimals, no trailing zeros.
	static String format_number(float p_value);
};

} // namespace HtmlUI
