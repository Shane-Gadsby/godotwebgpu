/**************************************************************************/
/*  source_edit.cpp                                                       */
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

#include "source_edit.h"

#include "core/error/error_macros.h"

namespace HtmlUI {
namespace SourceText {

static Vector<int> _sorted_order(const Vector<SourceEdit> &p_edits) {
	// Stable insertion sort by (begin, end): edit counts are tiny.
	Vector<int> order;
	for (int i = 0; i < p_edits.size(); i++) {
		order.push_back(i);
	}
	for (int i = 1; i < order.size(); i++) {
		int cur = order[i];
		int j = i - 1;
		while (j >= 0) {
			const SourceEdit &a = p_edits[order[j]];
			const SourceEdit &b = p_edits[cur];
			bool after = a.begin > b.begin || (a.begin == b.begin && a.end > b.end);
			if (!after) {
				break;
			}
			order.write[j + 1] = order[j];
			j--;
		}
		order.write[j + 1] = cur;
	}
	return order;
}

String apply_edits(const String &p_source, const Vector<SourceEdit> &p_edits) {
	if (p_edits.is_empty()) {
		return p_source;
	}
	Vector<int> order = _sorted_order(p_edits);
	int len = p_source.length();
	int cursor = 0;
	String out;
	for (int i = 0; i < order.size(); i++) {
		const SourceEdit &e = p_edits[order[i]];
		ERR_FAIL_COND_V_MSG(e.begin < cursor || e.end < e.begin || e.end > len, p_source, "html_ui: overlapping or out-of-range source edits.");
		out += p_source.substr(cursor, e.begin - cursor);
		out += e.replacement;
		cursor = e.end;
	}
	out += p_source.substr(cursor, len - cursor);
	return out;
}

Vector<SourceEdit> invert_edits(const String &p_source, const Vector<SourceEdit> &p_edits) {
	Vector<SourceEdit> inverse;
	Vector<int> order = _sorted_order(p_edits);
	int delta = 0;
	for (int i = 0; i < order.size(); i++) {
		const SourceEdit &e = p_edits[order[i]];
		int begin = e.begin + delta;
		inverse.push_back(SourceEdit(begin, begin + e.replacement.length(), p_source.substr(e.begin, e.end - e.begin)));
		delta += e.replacement.length() - (e.end - e.begin);
	}
	return inverse;
}

Vector<SourceEdit> offset_edits(const Vector<SourceEdit> &p_edits, int p_delta) {
	Vector<SourceEdit> out = p_edits;
	for (int i = 0; i < out.size(); i++) {
		out.write[i].begin += p_delta;
		out.write[i].end += p_delta;
	}
	return out;
}

void append_edits(Vector<SourceEdit> &r_to, const Vector<SourceEdit> &p_from) {
	for (int i = 0; i < p_from.size(); i++) {
		r_to.push_back(p_from[i]);
	}
}

String detect_eol(const String &p_source) {
	int n = p_source.find_char('\n');
	if (n > 0 && p_source[n - 1] == '\r') {
		return "\r\n";
	}
	return "\n";
}

String detect_indent_unit(const String &p_source) {
	int len = p_source.length();
	int pos = 0;
	while (pos < len) {
		int i = pos;
		while (i < len && (p_source[i] == ' ' || p_source[i] == '\t')) {
			i++;
		}
		bool blank = i >= len || p_source[i] == '\n' || p_source[i] == '\r';
		if (!blank && i > pos) {
			if (p_source[pos] == '\t') {
				return "\t";
			}
			return p_source.substr(pos, MIN(i - pos, 8));
		}
		pos = next_line_start(p_source, pos);
		if (pos >= len) {
			break;
		}
	}
	return "\t";
}

bool is_space(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r' || p_c == '\f';
}

int line_start(const String &p_source, int p_pos) {
	int i = CLAMP(p_pos, 0, p_source.length());
	while (i > 0 && p_source[i - 1] != '\n') {
		i--;
	}
	return i;
}

int line_content_end(const String &p_source, int p_pos) {
	int len = p_source.length();
	int pos = CLAMP(p_pos, 0, len);
	int i = pos;
	while (i < len && p_source[i] != '\n') {
		i++;
	}
	if (i > pos && p_source[i - 1] == '\r') {
		i--;
	}
	return i;
}

int next_line_start(const String &p_source, int p_pos) {
	int len = p_source.length();
	int i = CLAMP(p_pos, 0, len);
	while (i < len && p_source[i] != '\n') {
		i++;
	}
	return i < len ? i + 1 : len;
}

String line_indent(const String &p_source, int p_pos) {
	int start = line_start(p_source, p_pos);
	int i = start;
	int len = p_source.length();
	while (i < len && (p_source[i] == ' ' || p_source[i] == '\t')) {
		i++;
	}
	return p_source.substr(start, i - start);
}

bool only_space_before_on_line(const String &p_source, int p_pos) {
	int start = line_start(p_source, p_pos);
	for (int i = start; i < p_pos; i++) {
		if (!is_space(p_source[i])) {
			return false;
		}
	}
	return true;
}

bool only_space_after_on_line(const String &p_source, int p_pos) {
	int len = p_source.length();
	for (int i = p_pos; i < len; i++) {
		char32_t c = p_source[i];
		if (c == '\n') {
			return true;
		}
		if (!is_space(c)) {
			return false;
		}
	}
	return true;
}

void trim_range(const String &p_source, int &r_begin, int &r_end) {
	while (r_begin < r_end && is_space(p_source[r_begin])) {
		r_begin++;
	}
	while (r_end > r_begin && is_space(p_source[r_end - 1])) {
		r_end--;
	}
}

String reindent_following_lines(const String &p_text, const String &p_old_indent, const String &p_new_indent) {
	if (p_text.find_char('\n') < 0) {
		return p_text;
	}
	Vector<String> lines = p_text.split("\n", true);
	String out;
	for (int i = 0; i < lines.size(); i++) {
		String line = lines[i];
		if (i > 0) {
			out += "\n";
			bool blank = line.strip_edges().is_empty();
			if (!blank) {
				if (!p_old_indent.is_empty() && line.begins_with(p_old_indent)) {
					line = line.substr(p_old_indent.length());
				}
				line = p_new_indent + line;
			}
		}
		out += line;
	}
	return out;
}

} // namespace SourceText
} // namespace HtmlUI
