/**************************************************************************/
/*  designer_geometry.h                                                   */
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

// The arithmetic of the visual page designer (DESIGN.md, "The visual page designer"): what a drag of a size handle, a padding or margin
// band or a gap bar means as CSS, the guides snapping draws, the marquee, where a dragged element lands in the page, and the align and
// distribute commands. Plain numbers, no scene or editor types, so the unit tests drive it; editor/html_ui_designer.cpp reads the
// numbers off the preview and draws.

namespace HtmlUI {

enum DesignerSide {
	BAND_TOP,
	BAND_RIGHT,
	BAND_BOTTOM,
	BAND_LEFT,
};

// A line a snap hit, drawn from one end of the boxes that share it to the other (view space).
struct SnapGuide {
	bool vertical = true; // A vertical line at x = position, running from `from` to `to` in y; else a horizontal one at y = position.
	float position = 0;
	float from = 0;
	float to = 0;
};

// The layout presets of the Design tab (task 649): the 16 places Control's anchor presets have, v * 4 + h with each axis one of
// start, centre, end or stretch.
enum LayoutAxis {
	LA_START,
	LA_CENTER,
	LA_END,
	LA_STRETCH,
};
enum { LP_COUNT = 16,
	LP_FILL = 15 };

struct LayoutPresetContext {
	enum Kind {
		POSITIONED, // Pinned with position and insets inside the parent.
		FLEX_ITEM,
		GRID_ITEM,
	};
	Kind kind = POSITIONED;
	bool column = false; // A flex item: the parent's main axis runs down.
	String position = "static"; // The element's computed position.
	bool inset_declared = false; // A rule of the element already declares the inset shorthand: write it instead of the four sides.
	String width = "auto"; // What the cascade declares for width and height ("auto" for none): centring keeps a size the author set and gives an auto one fit-content.
	String height = "auto";
	bool margin_auto[4] = { false, false, false, false }; // top, right, bottom, left: a margin the cascade declares auto, which a pin that is not centring on that axis takes away.
};

struct LayoutPresetResult {
	Vector<StyleProperty> properties;
	bool needs_positioned_parent = false; // POSITIONED from the flow: the parent must be position: relative to be what it pins to.
};

enum ContainerPreset {
	CP_ROW,
	CP_COLUMN,
	CP_CENTRED,
	CP_GRID,
};

// One element of the page as the designer sees it: its border box and the few computed values the arithmetic needs.
struct DesignerItem {
	int node = -1; // The source tree's node index.
	int parent = -1; // The node of its nearest ancestor that is an item, -1 for the root.
	String tag;
	Rect2 rect; // Border box, view space.
	String display = "block";
	String position = "static";
	String direction = "row"; // flex-direction, for a flex container.
	bool wrap = false; // flex-wrap is not nowrap.
	bool visible = true;
	bool can_contain = false; // Something may be dropped into it.

	bool out_of_flow() const { return position == "absolute" || position == "fixed"; }
	bool is_flex() const { return display == "flex" || display == "inline-flex"; }
	bool is_grid() const { return display == "grid" || display == "inline-grid"; }
	bool is_column_flow() const { return direction.begins_with("column"); }
	bool is_reverse() const { return direction.ends_with("-reverse"); }
};

struct DesignerBandResult {
	bool ok = false;
	String error;
	Vector<StyleProperty> properties;
	float value = 0; // The side's new size, px, for the label.
	Vector<DesignerSide> sides; // Which sides the properties changed.
};

struct DesignerDrop {
	bool valid = false;
	int parent = -1; // The node that takes the element.
	int before = -1; // The sibling it goes before, -1 to append.
	bool line = false; // The indicator is a line (between children); else the outline of an empty container.
	Rect2 indicator; // The line as a thin rect, or the container's box.
	Rect2 container; // The container, to outline.
	String error;
};

enum DesignerAlign {
	DESIGN_ALIGN_LEFT,
	DESIGN_ALIGN_HCENTER,
	DESIGN_ALIGN_RIGHT,
	DESIGN_ALIGN_TOP,
	DESIGN_ALIGN_VMIDDLE,
	DESIGN_ALIGN_BOTTOM,
};

enum DesignerDistribute {
	DESIGN_DISTRIBUTE_HORIZONTAL,
	DESIGN_DISTRIBUTE_VERTICAL,
};

// One element an align or distribute command is about: how it is placed (VisualTarget, the numbers a drag needs) and in what.
struct DesignerAlignItem {
	int node = -1;
	VisualTarget target;
	String parent_display = "block"; // The parent's display.
	String parent_direction = "row"; // ... and flex-direction.
	int parent_node = -1;
	Rect2 parent_rect; // The parent's content box.
	float margin_left = 0, margin_right = 0; // Used, px.
};

struct DesignerAlignResult {
	bool ok = false;
	String error;
	struct PerItem {
		int node = -1;
		Vector<StyleProperty> properties;
	};
	Vector<PerItem> items; // In the order given; an item with nothing to change has none.
	// Properties for the container of the items (distribute on flex or grid children writes its gap): applies to p_container_node.
	int container_node = -1;
	Vector<StyleProperty> container_properties;
};

// What dragging a size handle of a multi-selection does: the group's new bounds and, for each element, the properties that put it
// where the scale says (Figma's group resize).
struct DesignerGroupResult {
	bool ok = false;
	String error;
	Rect2 rect; // The group's bounds after the drag, view space.
	struct PerItem {
		int node = -1;
		Vector<StyleProperty> properties;
		Rect2 rect; // The element's border box after the drag.
	};
	Vector<PerItem> items; // Only the elements that change.
	Vector<float> guides_x;
	Vector<float> guides_y;
};

struct DesignerSnapResult {
	Vector2 delta; // The movement after snapping (whole px unless a line was hit).
	Vector<float> hit_x; // The lines hit.
	Vector<float> hit_y;
};

struct DesignerGapBar {
	Rect2 rect; // The space between two neighbours; at least as thick as a handle can grab.
	bool column = true; // Between columns (the boxes sit side by side), else between rows.
	float gap = 0; // The space itself, px.
};

class DesignerGeometry {
public:
	// ---- Snapping ----
	// Every edge and centre of the boxes, as lines a drag snaps to.
	static VisualSnap snap_lines(const Vector<Rect2> &p_boxes);
	// The guides for the lines a drag hit (view space): each runs over the moved box and every target that has an edge or a centre on it.
	static Vector<SnapGuide> guides_for(const Rect2 &p_moved, const Vector<float> &p_hit_x, const Vector<float> &p_hit_y, const Vector<Rect2> &p_targets);

	// A box moved by p_delta, snapped so its left, centre or right edge, and its top, middle or bottom edge, lands on a line when one is
	// within p_threshold. p_snap may be null.
	static DesignerSnapResult snap_move(const Rect2 &p_rect, const Vector2 &p_delta, const VisualSnap *p_snap, float p_threshold);

	// ---- Size and position handles ----
	// VisualEdit::drag() plus the modifiers: p_keep_ratio (Shift on a corner) keeps the width to height ratio, p_from_centre (Alt) grows
	// or shrinks the box on both sides of its centre (an element placed by offsets only). p_snap may be null.
	static VisualEditResult drag(const VisualTarget &p_target, VisualHandle p_handle, const Vector2 &p_delta, const VisualSnap *p_snap, float p_threshold, bool p_keep_ratio, bool p_from_centre);
	// ---- Group resize ----
	// The bounds of the elements' border boxes.
	static Rect2 group_bounds(const Vector<DesignerAlignItem> &p_items);
	// The group as one target the handles act on: the bounds, positioned (all eight handles) when any element is placed by offsets
	// (absolute, fixed or relative), else in the flow (only the far edges resize, as for one element in the flow).
	static VisualTarget group_target(const Vector<DesignerAlignItem> &p_items);
	// Drags a size handle of the group (the modifiers as drag()): the bounds change, and every element's size and position scale by
	// the same factors about the bounds' origin. An element placed by offsets gets width, height and left, top (or right, bottom);
	// an element in the flow gets only its size. Whole pixels. p_snap may be null.
	static DesignerGroupResult group_resize(const Vector<DesignerAlignItem> &p_items, VisualHandle p_handle, const Vector2 &p_delta, const VisualSnap *p_snap, float p_threshold, bool p_keep_ratio, bool p_from_centre);
	// A move limited to one axis (Shift): the larger of the two deltas wins.
	static Vector2 constrain_axis(const Vector2 &p_delta);

	// ---- Padding and margin bands ----
	// p_kind "padding" or "margin"; p_start the four used values (top, right, bottom, left) at the start of the drag; p_delta the
	// pointer's movement in view px. The pointer moves a band's handle: toward the inside grows a padding, toward the outside a margin.
	// p_mirror (Alt) changes the opposite side as well, p_all (Shift) all four, written as the shorthand with the longhands taken away.
	static DesignerBandResult band_drag(const String &p_kind, DesignerSide p_side, const float p_start[4], const Vector2 &p_delta, bool p_mirror, bool p_all, bool p_snap);

	// ---- Gaps ----
	// p_column: the gap between columns (a flex row's items, a grid's columns) rather than between rows. p_start the gap now (px), p_delta
	// the movement along the axis the bar's neighbours are spread over. p_both (Shift) writes `gap`, the longhands taken away.
	static Vector<StyleProperty> gap_drag(bool p_column, float p_start, float p_delta, bool p_both, float *r_value = nullptr);

	// The spaces between the children of a flex or grid container that its gaps make, where the boxes are as far apart as the gap says
	// (free space that justify-content shares out is not a gap): between side by side boxes (column gaps) and between rows of them
	// (row gaps). p_children are border boxes in document order.
	static Vector<DesignerGapBar> gap_bars(const Vector<Rect2> &p_children, float p_column_gap, float p_row_gap, float p_grab);

	// ---- Marquee ----
	// The elements a marquee selects: the visible ones inside it entirely that no other selected one contains (a container wins over
	// its children), in document order. The html and body elements are never picked.
	static Vector<int> marquee(const Vector<DesignerItem> &p_items, const Rect2 &p_rect);

	// ---- Dropping ----
	// Where an element dropped at p_point goes: into the deepest container under the point, between its in-flow children by the way the
	// container lays them out. p_dragged are the nodes being moved (their boxes and everything inside them are ignored); empty for a new
	// element.
	static DesignerDrop drop_target(const Vector<DesignerItem> &p_items, const Vector<int> &p_dragged, const Point2 &p_point);

	// ---- Align and distribute ----
	static DesignerAlignResult align(const Vector<DesignerAlignItem> &p_items, DesignerAlign p_mode);
	static DesignerAlignResult distribute(const Vector<DesignerAlignItem> &p_items, DesignerDistribute p_mode);
	// What the 3 x 3 alignment grid writes on a flex or grid container: cell (column, row) from 0 to 2.
	static Vector<StyleProperty> container_alignment(bool p_grid, bool p_column_flow, int p_cell_x, int p_cell_y);
	// The cell a flex or grid container's computed justify-content / align-items (justify-items for a grid) say, (-1, -1) when they
	// are not one of the nine places.
	static Vector2i container_cell(bool p_grid, bool p_column_flow, const String &p_justify, const String &p_align);

	// ---- Layout presets (task 649) ----
	// What a preset (index v * 4 + h, like Control's anchor presets: a corner, an edge, the centre, a band or the whole parent) writes
	// on an element, as the CSS a person would write. LP_COUNT presets; the name is "Top Left", "Fill Parent" and so on.
	static String layout_preset_name(int p_preset);
	// The properties (value "" takes the declaration away) that pin the element. A positioned element gets position, the insets (the
	// `inset` shorthand when the element already uses it or the preset fills the parent) and a translate to centre; a flex item gets
	// align-self and auto margins (flex-grow to stretch along the row or column); a grid item gets justify-self and align-self.
	static LayoutPresetResult layout_preset(int p_preset, const LayoutPresetContext &p_context);
	// The container presets: row, column, centred, grid of p_columns. The properties of the container itself.
	static Vector<StyleProperty> container_preset(ContainerPreset p_preset, int p_columns, bool p_was_grid, bool p_was_column);
};

} // namespace HtmlUI
