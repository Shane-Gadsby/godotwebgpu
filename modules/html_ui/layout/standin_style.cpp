/**************************************************************************/
/*  standin_style_dom.cpp                                                 */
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

// STAND-IN until the style work package lands (StyleResult, Length, ComputedStyle): delete this file then.
// Minimal, weak definitions of just what the flow package's code and tests call, so the module links on its own.

#include "layout_internal.h"

#define HU_WEAK __attribute__((weak))

namespace HtmlUI {

// ---- Length / ComputedStyle / StyleResult ----

HU_WEAK bool Length::operator==(const Length &p_other) const {
	return kind == p_other.kind && px == p_other.px && percent == p_other.percent;
}

HU_WEAK float Length::resolve(float p_basis) const {
	if (kind != FIXED) {
		return 0.0f;
	}
	return px + (p_basis > 0.0f ? p_basis * percent / 100.0f : 0.0f);
}

HU_WEAK float ComputedStyle::computed_line_height() const {
	switch (line_height.kind) {
		case LineHeight::NUMBER:
			return line_height.value * font_size;
		case LineHeight::LENGTH:
			return line_height.value;
		default:
			return font_size * 1.15f;
	}
}

HU_WEAK const ComputedStyle *StyleResult::get(const Dom &p_dom, NodeId p_node) const {
	if (!p_dom.is_alive(p_node)) {
		return nullptr;
	}
	const Node &n = p_dom.get(p_node);
	if (n.type == NODE_TEXT || n.type == NODE_COMMENT) {
		return n.parent == INVALID_NODE ? nullptr : get(p_dom, n.parent);
	}
	if (n.style_index < 0 || n.style_index >= styles.size()) {
		return nullptr;
	}
	return &styles[n.style_index];
}

HU_WEAK const ComputedStyle *StyleResult::get_pseudo(NodeId p_element, PseudoElement p_which) const {
	for (int i = 0; i < pseudo_styles.size(); i++) {
		if (pseudo_styles[i].element == p_element && pseudo_styles[i].which == p_which && pseudo_styles[i].style_index >= 0) {
			return &styles[pseudo_styles[i].style_index];
		}
	}
	return nullptr;
}

} // namespace HtmlUI
