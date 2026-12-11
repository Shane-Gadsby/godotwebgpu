/**************************************************************************/
/*  css_counters.h                                                        */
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

#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "core/templates/local_vector.h"

// CSS counters (CSS Lists 3): the counters in scope while the box tree is built in document order, and the counter styles
// that turn a value into text. The scope follows the specification's rules:
// - counter-reset creates a counter that stays in scope for the element, its descendants, its following siblings and their
//   descendants; a counter of the same name that a sibling created is replaced, not nested;
// - counter-increment and counter-set change the innermost counter of that name, creating one first when there is none.

namespace HtmlUI {

// A counter style's text for a value. p_style is a list-style-type keyword value (ComputedStyle::list_style_type): 0 disc, 1 circle,
// 2 square, 3 decimal, 4 none, 5 lower-alpha, 6 upper-alpha, 7 lower-roman, 8 upper-roman, 9 lower-latin, 10 upper-latin,
// 11 decimal-leading-zero, 12 lower-greek, 13 disclosure-closed, 14 disclosure-open. A value an alphabetic or roman style cannot
// represent falls back to decimal.
String css_counter_style_text(int p_value, uint8_t p_style);

class CounterScope {
public:
	struct Instance {
		StringName name;
		int value = 0;
		NodeId creator_parent = INVALID_NODE; // The parent of the element that created it.
	};

	void clear() {
		stack.clear();
		marks.clear();
	}
	// An element's own scope: counters its children create end with it.
	void push_frame() { marks.push_back(stack.size()); }
	void pop_frame();

	void reset(const StringName &p_name, int p_value, NodeId p_creator_parent);
	void set(const StringName &p_name, int p_value, NodeId p_creator_parent);
	void increment(const StringName &p_name, int p_by, NodeId p_creator_parent);
	bool has(const StringName &p_name) const;
	// The innermost counter's value; a counter that does not exist yet is created with 0.
	int value(const StringName &p_name, NodeId p_creator_parent);
	// counters(): every counter of the name in scope, outermost first, joined.
	String counters_text(const StringName &p_name, const String &p_separator, uint8_t p_style, NodeId p_creator_parent);

private:
	LocalVector<Instance> stack;
	LocalVector<uint32_t> marks;
};

} // namespace HtmlUI
