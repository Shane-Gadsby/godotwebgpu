/**************************************************************************/
/*  test_html_ui_timing.h                                                 */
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

#include "core/os/os.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "tests/test_macros.h"

// Timing tests that survive a loaded machine (webgpu_notes/TASKS.md §3 trap 143). Several lanes build at once here, so a millisecond
// budget written on a quiet machine fails for no reason: a test measures what it means against a baseline taken in the same process at
// the same moment (a ratio, so the load cancels out), and keeps an absolute budget only where the budget is the point (a frame), and
// then only when calibration() says the machine is not starved.

namespace TestHtmlUITiming {

inline double median(Vector<double> p_values) {
	if (p_values.is_empty()) {
		return 0.0;
	}
	p_values.sort();
	return p_values[p_values.size() / 2];
}

inline double smallest(const Vector<double> &p_values) {
	double best = p_values.is_empty() ? 0.0 : p_values[0];
	for (const double v : p_values) {
		best = MIN(best, v);
	}
	return best;
}

inline double largest(const Vector<double> &p_values) {
	double worst = p_values.is_empty() ? 0.0 : p_values[0];
	for (const double v : p_values) {
		worst = MAX(worst, v);
	}
	return worst;
}

// One fixed slice of the kind of work the editor does (strings, hash map, small allocations), in microseconds.
static double work_slice_us() {
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	HashMap<String, int> map;
	int sink = 0;
	for (int i = 0; i < 1500; i++) {
		const String key = vformat("item-%d-%d", i % 97, i % 13);
		map[key] += i;
		sink += map[key] & 7;
	}
	Vector<String> parts;
	for (int i = 0; i < 400; i++) {
		parts.push_back(vformat("p%d", sink + i));
	}
	sink += String(",").join(parts).length();
	const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
	return (sink == -1 ? 1.0 : 0.0) + double(t1 - t0);
}

// What the slice costs on an idle core of the machine this was written on (the smallest of many runs there).
static constexpr double QUIET_SLICE_US = 520.0;

// How many times slower than a quiet machine this one is right now: the smallest of several slices, because a slice that was not
// preempted shows what the core can do, and a machine that is starved shows it in every slice. 1.0 or more.
static double slowdown() {
	Vector<double> slices;
	for (int i = 0; i < 25; i++) {
		slices.push_back(work_slice_us());
	}
	return MAX(1.0, smallest(slices) / QUIET_SLICE_US);
}

// For an absolute budget that is the point of its test (a frame is 16 ms however loaded the machine is): the budget, scaled by how
// slow the machine is now, or false, with a message, when it is so slow (past MAX_SLOWDOWN) that the number says nothing.
static constexpr double MAX_SLOWDOWN = 3.0;

static bool absolute_budget_applies(const char *p_what, double *r_slowdown = nullptr) {
	const double s = slowdown();
	if (r_slowdown) {
		*r_slowdown = s;
	}
	if (s > MAX_SLOWDOWN) {
		MESSAGE(p_what, ": the machine is ", s, " times slower than a quiet one, so its absolute budget is not checked (the relative checks are)");
		return false;
	}
	return true;
}

} // namespace TestHtmlUITiming
