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

namespace {

String alphabetic_text(int p_value, const char32_t *p_symbols, int p_count) {
	// Bijective base N: 1 a, 26 z, 27 aa.
	String s;
	int n = p_value;
	while (n > 0) {
		n--;
		s = String::chr(p_symbols[n % p_count]) + s;
		n /= p_count;
	}
	return s;
}

String roman_text(int p_value, bool p_upper) {
	static const struct {
		int value;
		const char *upper;
		const char *lower;
	} numerals[] = {
		{ 1000, "M", "m" }, { 900, "CM", "cm" }, { 500, "D", "d" }, { 400, "CD", "cd" }, { 100, "C", "c" }, { 90, "XC", "xc" },
		{ 50, "L", "l" }, { 40, "XL", "xl" }, { 10, "X", "x" }, { 9, "IX", "ix" }, { 5, "V", "v" }, { 4, "IV", "iv" }, { 1, "I", "i" }
	};
	String s;
	int n = p_value;
	for (const auto &r : numerals) {
		while (n >= r.value) {
			s += p_upper ? r.upper : r.lower;
			n -= r.value;
		}
	}
	return s;
}

} // namespace

String css_counter_style_text(int p_value, uint8_t p_style) {
	static const char32_t lower_latin[] = { 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z' };
	static const char32_t upper_latin[] = { 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z' };
	static const char32_t lower_greek[] = { 0x3B1, 0x3B2, 0x3B3, 0x3B4, 0x3B5, 0x3B6, 0x3B7, 0x3B8, 0x3B9, 0x3BA, 0x3BB, 0x3BC, 0x3BD, 0x3BE, 0x3BF, 0x3C0, 0x3C1, 0x3C3, 0x3C4, 0x3C5, 0x3C6, 0x3C7, 0x3C8, 0x3C9 };
	switch (p_style) {
		case 0:
			return String::chr(0x2022);
		case 1:
			return String::chr(0x25E6);
		case 2:
			return String::chr(0x25AA);
		case 4:
			return String();
		case 5:
		case 9:
			return p_value >= 1 ? alphabetic_text(p_value, lower_latin, 26) : itos(p_value);
		case 6:
		case 10:
			return p_value >= 1 ? alphabetic_text(p_value, upper_latin, 26) : itos(p_value);
		case 7:
		case 8:
			return p_value >= 1 && p_value <= 3999 ? roman_text(p_value, p_style == 8) : itos(p_value);
		case 11: {
			const int a = p_value < 0 ? -p_value : p_value;
			return (p_value < 0 ? String("-") : String()) + (a < 10 ? String("0") : String()) + itos(a);
		}
		case 12:
			return p_value >= 1 ? alphabetic_text(p_value, lower_greek, 24) : itos(p_value);
		case 13:
			return String::chr(0x25B8);
		case 14:
			return String::chr(0x25BE);
		default:
			return itos(p_value);
	}
}

void CounterScope::pop_frame() {
	if (marks.is_empty()) {
		return;
	}
	if (stack.size() > marks[marks.size() - 1]) {
		stack.resize(marks[marks.size() - 1]);
	}
	marks.resize(marks.size() - 1);
}

void CounterScope::reset(const StringName &p_name, int p_value, NodeId p_creator_parent) {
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

String CounterScope::counters_text(const StringName &p_name, const String &p_separator, uint8_t p_style, NodeId p_creator_parent) {
	String s;
	bool any = false;
	for (uint32_t i = 0; i < stack.size(); i++) {
		if (stack[i].name == p_name) {
			if (any) {
				s += p_separator;
			}
			s += css_counter_style_text(stack[i].value, p_style);
			any = true;
		}
	}
	if (!any) {
		reset(p_name, 0, p_creator_parent);
		s = css_counter_style_text(0, p_style);
	}
	return s;
}

} // namespace HtmlUI
