/**************************************************************************/
/*  css_counters.cpp                                                      */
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

#include "css_counters.h"

namespace HtmlUI {

void CounterScope::push_isolated_frame() {
	Isolated frame;
	frame.mark = marks.size();
	frame.saved = stack;
	isolated.push_back(frame);
	stack.clear();
	marks.push_back(0);
}

void CounterScope::pop_frame() {
	if (marks.is_empty()) {
		return;
	}
	if (!isolated.is_empty() && isolated[isolated.size() - 1].mark == marks.size() - 1) {
		stack = isolated[isolated.size() - 1].saved;
		isolated.resize(isolated.size() - 1);
		marks.resize(marks.size() - 1);
		return;
	}
	if (stack.size() > marks[marks.size() - 1]) {
		stack.resize(marks[marks.size() - 1]);
	}
	marks.resize(marks.size() - 1);
}

void CounterScope::reset(const StringName &p_name, int p_value, NodeId p_creator_parent, bool p_reversed) {
	for (int i = (int)stack.size() - 1; i >= 0; i--) {
		if (stack[i].name == p_name) {
			if (stack[i].creator_parent == p_creator_parent) {
				stack.remove_at(i); // A sibling's counter of the same name: replaced, not nested.
			}
			break;
		}
	}
	Instance inst;
	inst.name = p_name;
	inst.value = p_value;
	inst.creator_parent = p_creator_parent;
	inst.reversed = p_reversed;
	stack.push_back(inst);
}

void CounterScope::set(const StringName &p_name, int p_value, NodeId p_creator_parent) {
	for (int i = (int)stack.size() - 1; i >= 0; i--) {
		if (stack[i].name == p_name) {
			stack[i].value = p_value;
			return;
		}
	}
	reset(p_name, p_value, p_creator_parent);
}

void CounterScope::increment(const StringName &p_name, int p_by, NodeId p_creator_parent) {
	for (int i = (int)stack.size() - 1; i >= 0; i--) {
		if (stack[i].name == p_name) {
			stack[i].value += p_by;
			return;
		}
	}
	reset(p_name, p_by, p_creator_parent);
}

bool CounterScope::is_reversed(const StringName &p_name) const {
	for (int i = (int)stack.size() - 1; i >= 0; i--) {
		if (stack[i].name == p_name) {
			return stack[i].reversed;
		}
	}
	return false;
}

bool CounterScope::has(const StringName &p_name) const {
	for (uint32_t i = 0; i < stack.size(); i++) {
		if (stack[i].name == p_name) {
			return true;
		}
	}
	return false;
}

int CounterScope::value(const StringName &p_name, NodeId p_creator_parent) {
	for (int i = (int)stack.size() - 1; i >= 0; i--) {
		if (stack[i].name == p_name) {
			return stack[i].value;
		}
	}
	reset(p_name, 0, p_creator_parent);
	return 0;
}

String CounterScope::counters_text(const StringName &p_name, const String &p_separator, const CounterStyles &p_styles, const String &p_style, NodeId p_creator_parent) {
	String s;
	bool any = false;
	for (uint32_t i = 0; i < stack.size(); i++) {
		if (stack[i].name == p_name) {
			if (any) {
				s += p_separator;
			}
			s += p_style.is_empty() ? String() : p_styles.representation(p_style, stack[i].value);
			any = true;
		}
	}
	if (!any) {
		reset(p_name, 0, p_creator_parent);
		s = p_style.is_empty() ? String() : p_styles.representation(p_style, 0);
	}
	return s;
}

} // namespace HtmlUI
