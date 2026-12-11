/**************************************************************************/
/*  display_list.h                                                        */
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

#include "../layout/layout_tree.h"

// The retained display list: built from the LayoutTree in paint order (CSS 2 Appendix E stacking), replayed into the
// HtmlView's canvas items. Owned by the view work package (paint/*.cpp).
// Contract file: changing a declaration here needs the lead's agreement (modules/html_ui/DESIGN.md).

namespace HtmlUI {

struct RoundedRect {
	Rect2 rect;
	Vector2 radii[4]; // top-left, top-right, bottom-right, bottom-left (x = horizontal, y = vertical)
	bool is_rounded() const;
};

enum PaintOpType : uint8_t {
	PAINT_BOX, // background colour + borders (any style) + radii: the SDF box shader
	PAINT_SHADOW, // outset/inset box-shadow: the SDF shadow shader
	PAINT_GRADIENT, // a gradient layer clipped to a rounded rect: the gradient shader
	PAINT_IMAGE, // a texture (background-image url, <img>), with repeat/size handled by the builder
	PAINT_TEXT, // one TextFragment (shaped RID) with colour, decorations, shadows
	PAINT_PUSH_CLIP, // rounded clip (overflow, border-radius on overflow: hidden)
	PAINT_POP_CLIP,
	PAINT_PUSH_LAYER, // opacity < 1 / transform: a new canvas item (group) with the transform and modulate
	PAINT_POP_LAYER,
	PAINT_SLOT, // an embedded Godot Control (<godot-slot>): the view positions it, nothing is drawn here
	PAINT_OUTLINE,
	PAINT_FOCUS_RING,
};

struct PaintOp {
	PaintOpType type = PAINT_BOX;
	BoxId box = INVALID_BOX;
	RoundedRect shape;
	Color color = Color(0, 0, 0, 0); // background / text colour / shadow colour (transparent by default: outlines and focus rings fill nothing)
	float border_widths[4] = {};
	Color border_colors[4];
	BorderStyle border_styles[4] = {};
	Shadow shadow;
	int gradient_index = -1; // into DisplayList::gradients
	RID texture; // PAINT_IMAGE
	Rect2 src_rect; // PAINT_IMAGE: the texture region in px. PAINT_GRADIENT: the gradient box (one tile), view space.
	uint8_t repeat_flags = 0; // PAINT_GRADIENT: bit 0 repeats the tile in x, bit 1 in y. Added by the view package.
	int text_fragment = -1; // PAINT_TEXT: index into the box's text_fragments
	bool text_msdf = false; // PAINT_TEXT: draw the glyphs from the MSDF twin of their fonts (paint/text_rendering.h)
	float opacity = 1.0f; // PAINT_PUSH_LAYER
	Transform2D transform; // PAINT_PUSH_LAYER
};

struct DisplayList {
	Vector<PaintOp> ops;
	Vector<Gradient> gradients;
	void clear() {
		ops.clear();
		gradients.clear();
	}
};

void build_display_list(const LayoutTree &p_tree, DisplayList &r_list); // paint/display_list_builder.cpp

} // namespace HtmlUI
