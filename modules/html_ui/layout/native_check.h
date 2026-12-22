/**************************************************************************/
/*  native_check.h                                                        */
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

#include "../dom/html_dom.h"
#include "../style/computed_style.h"

namespace HtmlUI {

// A checkbox or radio with the native look (appearance auto, none of its look taken by the author) paints a square of its shorter side,
// centred in its border box, whatever size the box is given (Blink's ThemePainter). Layout puts the mark in that square, and paint draws the
// frame there.
inline bool is_native_check_box(const Dom &p_dom, NodeId p_node, const ComputedStyle &p_style) {
	if (p_node == INVALID_NODE || p_style.appearance != 0 || !p_dom.is_alive(p_node)) {
		return false;
	}
	const Node &n = p_dom.get(p_node);
	if (n.type != NODE_ELEMENT || n.internal || n.tag != SNAME("input")) {
		return false;
	}
	const String *type = p_dom.get_attribute(p_node, SNAME("type"));
	return type && ((*type == "checkbox" && !p_dom.has_attribute(p_node, SNAME("switch"))) || *type == "radio");
}

} // namespace HtmlUI
