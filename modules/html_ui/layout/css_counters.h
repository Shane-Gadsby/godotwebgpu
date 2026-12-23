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
#include "../style/css_counter_style.h"

#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "core/templates/local_vector.h"

// CSS counters (CSS Lists 3): the counters in scope while the box tree is built in document order. (The counter styles that turn a
// value into text are style/css_counter_style.h.) The scope follows the specification's rules:
// - counter-reset creates a counter that stays in scope for the element, its descendants, its following siblings and their
//   descendants; a counter of the same name that a sibling created is replaced, not nested;
// - counter-increment and counter-set change the innermost counter of that name, creating one first when there is none;
// - an element with style containment starts a scope of its own (push_isolated_frame()), as Chrome 159 does.

namespace HtmlUI {

class CounterScope {
public:
	struct Instance {
		StringName name;
		int value = 0;
		NodeId creator_parent = INVALID_NODE; // The parent of the element that created it.
		bool reversed = false; // counter-reset: reversed(name)
	};

	void clear() {
		stack.clear();
		marks.clear();
		isolated.clear();
	}
	// The counters in scope now, and a scope made from such a list (task 745: an incremental layout starts a rebuilt subtree where the
	// document stood at it). The frames are not part of it: only what is made after set_instances() can be popped.
	const LocalVector<Instance> &get_instances() const { return stack; }
	void set_instances(const LocalVector<Instance> &p_instances) {
		stack = p_instances;
		marks.clear();
		isolated.clear();
	}
	// An element's own scope: counters its children create end with it.
	void push_frame() { marks.push_back(stack.size()); }
	void pop_frame();
	// The scope of an element with style containment (contain: style): its subtree sees none of the counters outside and what it makes
	// ends with it. pop_frame() restores the counters that were in scope.
	void push_isolated_frame();

	void reset(const StringName &p_name, int p_value, NodeId p_creator_parent, bool p_reversed = false);
	void set(const StringName &p_name, int p_value, NodeId p_creator_parent);
	void increment(const StringName &p_name, int p_by, NodeId p_creator_parent);
	bool has(const StringName &p_name) const;
	// Whether the innermost counter of the name is a reversed one.
	bool is_reversed(const StringName &p_name) const;
	// The innermost counter's value; a counter that does not exist yet is created with 0.
	int value(const StringName &p_name, NodeId p_creator_parent);
	// counters(): every counter of the name in scope, outermost first, joined.
	String counters_text(const StringName &p_name, const String &p_separator, const CounterStyles &p_styles, const String &p_style, NodeId p_creator_parent);

private:
	LocalVector<Instance> stack;
	LocalVector<uint32_t> marks;
	struct Isolated {
		uint32_t mark = 0; // the index of the frame's mark
		LocalVector<Instance> saved;
	};
	LocalVector<Isolated> isolated;
};

} // namespace HtmlUI
