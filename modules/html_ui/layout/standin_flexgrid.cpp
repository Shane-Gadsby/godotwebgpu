/**************************************************************************/
/*  standin_flexgrid.cpp                                                  */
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

// STAND-IN until the flexgrid work package lands: delete this file when layout/flex_layout.cpp and grid_layout.cpp exist.
// Lays flex and grid containers out as plain blocks. Every function is weak, so the real ones win at link time.

#include "layout_internal.h"

#define HU_WEAK __attribute__((weak))

namespace HtmlUI {

HU_WEAK void LayoutEngine::layout_flex_container(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	layout_block_container(p_box, p_space, p_cb_width, p_cb_height);
}

HU_WEAK void LayoutEngine::layout_grid_container(BoxId p_box, const AvailableSpace &p_space, float p_cb_width, float p_cb_height) {
	layout_block_container(p_box, p_space, p_cb_width, p_cb_height);
}

static float standin_intrinsic(LayoutEngine &p_engine, BoxId p_box, bool p_max) {
	FlowCtx ctx(p_engine);
	const ComputedStyle &s = ctx.st(p_box);
	float content = 0.0f;
	for (BoxId c = ctx.b(p_box).first_child; c != INVALID_BOX; c = ctx.b(c).next_sibling) {
		if (ctx.is_out_of_flow(c)) {
			continue;
		}
		content = MAX(content, ctx.intrinsic_contribution(c, p_max ? INTRINSIC_MAX : INTRINSIC_MIN, -1.0f));
	}
	float bp = 0.0f;
	for (int i = 1; i < 4; i += 2) {
		bp += MAX(0.0f, resolve_len(s.padding[i], -1.0f)) + s.border_width[i];
	}
	return content + bp;
}

HU_WEAK float LayoutEngine::flex_intrinsic_width(BoxId p_box, bool p_max) {
	return standin_intrinsic(*this, p_box, p_max);
}

HU_WEAK float LayoutEngine::grid_intrinsic_width(BoxId p_box, bool p_max) {
	return standin_intrinsic(*this, p_box, p_max);
}

} // namespace HtmlUI
