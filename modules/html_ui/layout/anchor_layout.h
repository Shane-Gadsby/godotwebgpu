/**************************************************************************/
/*  anchor_layout.h                                                       */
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

#include "../style/css_values.h"
#include "layout_internal.h"

// Anchor positioning (CSS Anchor Positioning Level 1) for absolutely positioned boxes: anchor-name, position-anchor, anchor() and
// anchor-size() in the insets, sizes and margins, position-area, position-try-fallbacks (with @position-try rules and the flip
// tactics), position-try-order and position-visibility. Implemented by anchor_layout.cpp; positioned_layout.cpp calls into it.

namespace HtmlUI {

// One absolutely positioned box being laid out against its anchors. While it lives it is the CalcNode anchor resolver, so
// every anchor() and anchor-size() the box's lengths evaluate (insets, sizes, margins) reads the anchor's final box.
class AnchorSession : public CalcNode::AnchorResolver {
public:
	enum Align : uint8_t {
		ALIGN_MODE_NORMAL, // the abspos default
		ALIGN_MODE_STRETCH,
		ALIGN_MODE_START,
		ALIGN_MODE_END,
		ALIGN_MODE_CENTER,
		ALIGN_MODE_ANCHOR_CENTER,
	};

private:
	FlowCtx &ctx;
	BoxId box;
	const ComputedStyle *style;
	Rect2 cb; // the containing block's padding box (what the insets are measured from), in layout space
	Rect2 imcb; // cb narrowed to the position-area cell
	bool area_active = false;
	BoxId anchor_box = INVALID_BOX; // the default anchor
	bool anchor_valid = false; // there is a default anchor (position-area and its default alignment use it)
	bool fn_anchor_valid = false; // and anchor(), anchor-size() and anchor-center may use it: it is named, or `position-anchor: auto`
	int cur_inset = -1; // 0 top, 1 right, 2 bottom, 3 left: the inset being resolved; -1 anything else
	CalcNode::AnchorResolver *saved_resolver = nullptr;
	bool installed = false;
	bool rtl = false;

	BoxId find_anchor(const StringName &p_name) const;
	BoxId default_anchor_box() const;
	bool anchor_rect(const StringName &p_name, bool p_has_name, Rect2 &r_rect);
	Rect2 visual_rect(BoxId p_anchor) const; // where the anchor is drawn: its box, less the scroll of the containers it is in

public:
	bool active = false; // false: the box has no anchor positioning, nothing here applies
	bool any_failed = false; // an anchor() or anchor-size() found no anchor (and had no fallback)
	bool failed_any() const { return any_failed || failed; }

	AnchorSession(FlowCtx &p_ctx, BoxId p_box, const Rect2 &p_cb, bool p_active);
	~AnchorSession();

	// The containing block the insets are measured from: the position-area cell, or the containing block.
	const Rect2 &inset_modified_cb() const { return imcb; }
	bool area_set() const { return area_active; }
	// The inset p_index (0 top .. 3 left) of the box's style, with anchor() resolved; NAN for auto or an invalid anchor.
	float inset(int p_index, const Length &p_length, float p_basis);
	// The alignment of the box in the x (justify-self) or y (align-self) axis, with position-area's defaults applied.
	Align alignment(bool p_x) const;
	// The place along an axis of a box p_size long (border box) with the given margins, for a non-normal alignment: the offset
	// of its border box from the start of the (inset modified) containing block.
	float place(bool p_x, Align p_align, float p_size, float p_margin_lo, float p_margin_hi, float p_inset_lo, float p_inset_hi, bool p_lo_auto, bool p_hi_auto) const;

	bool anchor(const StringName &p_name, bool p_has_name, uint8_t p_side, float p_percent, float &r_value) override;
	bool anchor_size(const StringName &p_name, bool p_has_name, uint8_t p_size, float &r_value) override;

	bool has_default_anchor() const { return anchor_valid; }
	// Which side of the default anchor a box with this border rect (in layout space) is on, as AnchorSide.
	uint8_t side_of(const Rect2 &p_box) const;
};

} // namespace HtmlUI
