/**************************************************************************/
/*  lang_names.cpp                                                        */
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

#include "lang_problems.h"

#include "core/templates/hash_set.h"
#include "core/templates/pair.h"

// The spelling helpers behind "did you mean" in the page script API's messages. They live apart from the problem finder because the
// script API (view/) calls them in every build, while the language service is compiled into editor builds only.

namespace HtmlUI {

namespace {

int edit_distance(const String &p_a, const String &p_b) {
	// Optimal string alignment: an insert, a delete, a substitution or two neighbours swapped, one each.
	const int n = p_a.length();
	const int m = p_b.length();
	Vector<int> rows;
	rows.resize((n + 1) * (m + 1));
	int *d = rows.ptrw();
	const auto at = [&](int i, int j) -> int & { return d[i * (m + 1) + j]; };
	for (int i = 0; i <= n; i++) {
		at(i, 0) = i;
	}
	for (int j = 0; j <= m; j++) {
		at(0, j) = j;
	}
	for (int i = 1; i <= n; i++) {
		for (int j = 1; j <= m; j++) {
			const int cost = p_a[i - 1] == p_b[j - 1] ? 0 : 1;
			int v = MIN(MIN(at(i - 1, j) + 1, at(i, j - 1) + 1), at(i - 1, j - 1) + cost);
			if (i > 1 && j > 1 && p_a[i - 1] == p_b[j - 2] && p_a[i - 2] == p_b[j - 1]) {
				v = MIN(v, at(i - 2, j - 2) + 1);
			}
			at(i, j) = v;
		}
	}
	return at(n, m);
}

} // namespace

int lang_edit_distance(const String &p_a, const String &p_b) {
	return edit_distance(p_a, p_b);
}

Vector<String> lang_nearest_names(const String &p_name, const Vector<String> &p_candidates, int p_max) {
	const int limit = CLAMP(p_name.length() / 3, 1, 3);
	Vector<Pair<int, String>> found;
	for (const String &c : p_candidates) {
		if (c == p_name || Math::abs(c.length() - p_name.length()) > limit) {
			continue;
		}
		const int d = edit_distance(p_name, c);
		if (d <= limit) {
			found.push_back(Pair<int, String>(d, c));
		}
	}
	struct Less {
		bool operator()(const Pair<int, String> &a, const Pair<int, String> &b) const {
			return a.first != b.first ? a.first < b.first : a.second < b.second;
		}
	};
	found.sort_custom<Less>();
	Vector<String> out;
	HashSet<String> seen;
	for (const Pair<int, String> &f : found) {
		if (out.size() >= p_max) {
			break;
		}
		if (!seen.has(f.second)) {
			seen.insert(f.second);
			out.push_back(f.second);
		}
	}
	return out;
}

} // namespace HtmlUI
