/**************************************************************************/
/*  visual_edit.h                                                         */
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

#include "css_source_patcher.h"
#include "html_source_patcher.h"

#include "core/math/rect2.h"
#include "core/object/ref_counted.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"

// Drag to move and resize in the UI main screen: what a drag means as CSS, and writing it into the source. Engine-independent (no
// scene or editor types) so the unit tests drive it directly; editor/html_ui_tools.cpp reads the numbers off the preview and draws.

class HtmlElement;
class HtmlView;

namespace HtmlUI {

struct VisualEdges {
	float top = 0, right = 0, bottom = 0, left = 0;
};

// Everything a drag needs to know about the element, read from the preview (computed styles and boxes, view space).
struct VisualTarget {
	Rect2 border_rect;
	Rect2 containing_box; // absolute: the padding box of the containing block; fixed: the view. Unused otherwise.
	String position = "static";
	bool border_box_sizing = false;
	VisualEdges margin, border, padding;
	String left = "auto", top = "auto", right = "auto", bottom = "auto";
	String width = "auto", height = "auto";
	String transform = "none";
};

// Lines a drag snaps to (view space), and how far the guides drawn for them reach.
struct VisualSnap {
	Vector<float> x;
	Vector<float> y;
};

enum VisualHandle {
	VH_NONE,
	VH_MOVE,
	VH_N,
	VH_NE,
	VH_E,
	VH_SE,
	VH_S,
	VH_SW,
	VH_W,
	VH_NW,
};

struct StyleProperty {
	String name;
	String value; // "" takes the declaration away
};

struct VisualEditResult {
	bool ok = false;
	String error;
	Vector<StyleProperty> properties; // in the order to write them
	Rect2 rect; // the border box after the drag, view space
	Vector<float> guides_x; // the snapped lines that were hit
	Vector<float> guides_y;

	String describe() const;
};

class VisualEdit {
public:
	// The CSS that moves (VH_MOVE) or resizes the element by p_delta (view px) from the state in p_target. p_snap may be null;
	// p_threshold is how close a line must be to snap (px).
	static VisualEditResult drag(const VisualTarget &p_target, VisualHandle p_handle, const Vector2 &p_delta, const VisualSnap *p_snap, float p_threshold);

	// Snap lines for an element: the left, centre and right edges of its siblings and of the parent's padding box, and the top,
	// middle and bottom. p_siblings are border boxes; p_parent the parent's padding box.
	static VisualSnap snap_lines(const Vector<Rect2> &p_siblings, const Rect2 &p_parent);

	// Reads the element's state off a preview view: boxes, computed position, insets, size, box-sizing and transform, and the box of
	// its containing block for an absolutely positioned element. False when it has no box.
	static bool read_target(HtmlView *p_view, const Ref<HtmlElement> &p_element, VisualTarget &r_target);
	// The snap lines of an element in a preview: its siblings' edges and the parent's padding box.
	static VisualSnap read_snap(HtmlView *p_view, const Ref<HtmlElement> &p_element);

	static bool parse_px(const String &p_text, float &r_value); // "12px", "-3.5px", "0"; false for "auto", "50%", "2em"
	static String format_px(float p_value); // 12 -> "12px", 12.5 -> "12.5px", 0 -> "0"
	// The translation of a computed `transform` that is none or a pure translation (translate() or the matrix() it computes to).
	static bool parse_translate(const String &p_transform, Vector2 &r_translate);
};

// Writes declarations into the source as minimal text patches.
class StyleWriter {
public:
	// The edits that set (or, with an empty value, remove) the properties in the style attribute of an element, as one edit.
	static Vector<SourceEdit> inline_edits(const String &p_html, const HtmlSourceTree &p_tree, int p_node, const Vector<StyleProperty> &p_properties, String *r_error = nullptr);
	// The CSS text after setting the properties in the rule whose selector text is p_selector (p_rule_hint: its index when known,
	// -1 otherwise). A property the rule does not have is added to it. False with r_error when the rule is not there.
	static bool rule_text(const String &p_css, const String &p_selector, int p_rule_hint, const Vector<StyleProperty> &p_properties, String &r_new_css, String *r_error = nullptr);
};

} // namespace HtmlUI
