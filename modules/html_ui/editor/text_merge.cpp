/**************************************************************************/
/*  text_merge.cpp                                                        */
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

#include "text_merge.h"

#include "core/templates/vector.h"

namespace HtmlUI {

namespace TextMerge {

namespace {

// Lines of the base [begin, end) replaced by `lines`.
struct Hunk {
	int begin = 0;
	int end = 0;
	Vector<String> lines;
};

// Above this many cells the line diff is one hunk (the common start and end are still left out), not a table.
const int64_t MAX_DIFF_CELLS = 4000000;

bool same_lines(const Vector<String> &p_a, const Vector<String> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		if (p_a[i] != p_b[i]) {
			return false;
		}
	}
	return true;
}

bool same_hunk(const Hunk &p_a, const Hunk &p_b) {
	return p_a.begin == p_b.begin && p_a.end == p_b.end && same_lines(p_a.lines, p_b.lines);
}

// The places where `p_to` differs from `p_from`, in order, as replacements of ranges of `p_from`.
Vector<Hunk> diff_lines(const Vector<String> &p_from, const Vector<String> &p_to) {
	Vector<Hunk> out;
	const int from_size = p_from.size();
	const int to_size = p_to.size();
	int head = 0;
	while (head < from_size && head < to_size && p_from[head] == p_to[head]) {
		head++;
	}
	int tail = 0;
	while (tail < from_size - head && tail < to_size - head && p_from[from_size - 1 - tail] == p_to[to_size - 1 - tail]) {
		tail++;
	}
	const int n = from_size - head - tail;
	const int m = to_size - head - tail;
	if (n == 0 && m == 0) {
		return out;
	}
	if (n == 0 || m == 0 || int64_t(n + 1) * int64_t(m + 1) > MAX_DIFF_CELLS) {
		Hunk h;
		h.begin = head;
		h.end = head + n;
		for (int i = 0; i < m; i++) {
			h.lines.push_back(p_to[head + i]);
		}
		out.push_back(h);
		return out;
	}
	// Longest common subsequence of the middle: lcs[i * (m + 1) + j] is the length for the tails from i and j.
	Vector<int> lcs;
	lcs.resize((n + 1) * (m + 1));
	int *t = lcs.ptrw();
	for (int i = n; i >= 0; i--) {
		for (int j = m; j >= 0; j--) {
			if (i == n || j == m) {
				t[i * (m + 1) + j] = 0;
			} else if (p_from[head + i] == p_to[head + j]) {
				t[i * (m + 1) + j] = t[(i + 1) * (m + 1) + j + 1] + 1;
			} else {
				t[i * (m + 1) + j] = MAX(t[(i + 1) * (m + 1) + j], t[i * (m + 1) + j + 1]);
			}
		}
	}
	int i = 0;
	int j = 0;
	while (i < n || j < m) {
		if (i < n && j < m && p_from[head + i] == p_to[head + j]) {
			i++;
			j++;
			continue;
		}
		Hunk h;
		h.begin = head + i;
		while ((i < n || j < m) && !(i < n && j < m && p_from[head + i] == p_to[head + j])) {
			if (j < m && (i == n || t[i * (m + 1) + j + 1] >= t[(i + 1) * (m + 1) + j])) {
				h.lines.push_back(p_to[head + j]);
				j++;
			} else {
				i++;
			}
		}
		h.end = head + i;
		out.push_back(h);
	}
	return out;
}

// Two different changes that cannot both be made: they replace lines in common, or both insert at one place, or one inserts inside the
// lines the other replaces.
bool conflicts(const Hunk &p_a, const Hunk &p_b) {
	const bool a_insert = p_a.begin == p_a.end;
	const bool b_insert = p_b.begin == p_b.end;
	if (a_insert && b_insert) {
		return p_a.begin == p_b.begin;
	}
	if (a_insert) {
		return p_a.begin > p_b.begin && p_a.begin < p_b.end;
	}
	if (b_insert) {
		return p_b.begin > p_a.begin && p_b.begin < p_a.end;
	}
	return p_a.begin < p_b.end && p_b.begin < p_a.end;
}

} // namespace

bool merge3(const String &p_base, const String &p_ours, const String &p_theirs, String &r_result) {
	if (p_ours == p_theirs || p_base == p_theirs) {
		r_result = p_ours;
		return true;
	}
	if (p_base == p_ours) {
		r_result = p_theirs;
		return true;
	}
	const Vector<String> base = p_base.split("\n", true);
	const Vector<Hunk> ours = diff_lines(base, p_ours.split("\n", true));
	const Vector<Hunk> theirs = diff_lines(base, p_theirs.split("\n", true));
	Vector<Hunk> all;
	for (const Hunk &a : ours) {
		all.push_back(a);
	}
	for (const Hunk &b : theirs) {
		bool same = false;
		for (const Hunk &a : ours) {
			if (same_hunk(a, b)) {
				same = true; // Both sides made it.
				break;
			}
		}
		if (same) {
			continue;
		}
		for (const Hunk &a : ours) {
			if (conflicts(a, b)) {
				return false;
			}
		}
		all.push_back(b);
	}
	// In order of place; at one place an insert goes before a replacement, and ours before theirs.
	Vector<Hunk> sorted;
	for (const Hunk &h : all) {
		int at = sorted.size();
		while (at > 0) {
			const Hunk &p = sorted[at - 1];
			if (p.begin < h.begin || (p.begin == h.begin && (p.end == p.begin || h.end != h.begin))) {
				break;
			}
			at--;
		}
		sorted.insert(at, h);
	}
	Vector<String> out;
	int pos = 0;
	for (const Hunk &h : sorted) {
		for (int i = pos; i < h.begin; i++) {
			out.push_back(base[i]);
		}
		for (const String &l : h.lines) {
			out.push_back(l);
		}
		pos = MAX(pos, h.end);
	}
	for (int i = pos; i < base.size(); i++) {
		out.push_back(base[i]);
	}
	r_result = String("\n").join(out);
	return true;
}

Vector<DiffRow> diff_rows(const String &p_left, const String &p_right) {
	const Vector<String> left = p_left.split("\n", true);
	const Vector<String> right = p_right.split("\n", true);
	const Vector<Hunk> hunks = diff_lines(left, right);
	Vector<DiffRow> rows;
	int pos = 0; // In the left lines.
	int right_pos = 0;
	for (const Hunk &h : hunks) {
		for (; pos < h.begin; pos++, right_pos++) {
			DiffRow row;
			row.left = left[pos];
			row.right = right[right_pos];
			rows.push_back(row);
		}
		const int removed = h.end - h.begin;
		const int added = h.lines.size();
		for (int i = 0; i < MAX(removed, added); i++) {
			DiffRow row;
			if (i < removed) {
				row.left = left[h.begin + i];
			}
			if (i < added) {
				row.right = h.lines[i];
			}
			row.kind = i >= removed ? DiffRow::RIGHT_ONLY : (i >= added ? DiffRow::LEFT_ONLY : DiffRow::CHANGED);
			rows.push_back(row);
		}
		pos = h.end;
		right_pos += added;
	}
	for (; pos < left.size(); pos++, right_pos++) {
		DiffRow row;
		row.left = left[pos];
		row.right = right[right_pos];
		rows.push_back(row);
	}
	return rows;
}

} // namespace TextMerge

} // namespace HtmlUI
