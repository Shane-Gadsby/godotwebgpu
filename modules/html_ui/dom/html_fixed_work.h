/**************************************************************************/
/*  html_fixed_work.h                                                     */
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

#include <cstdint>

namespace HtmlUI {

// Counts of the work an update of a view can do whatever changed, which a page that has no use for it must skip (task 998): with
// hundreds of views each updating every frame, every such walk is paid hundreds of times a frame. Only the path that does the
// work counts, so a page that skips it writes nothing. The [HtmlUI][Scale][Guard] tests read them.
struct FixedWork {
	static inline uint64_t sheet_checks = 0; // the engine looked at its sheets for one that was edited
	static inline uint64_t scan_drop_walks = 0; // the painter walked up from a changed box, dropping subtree scans
	static inline uint64_t scroll_keep_arms = 0; // a layout noted what scrolled containers keep still
	static inline uint64_t sibling_read_selectors = 0; // selectors walked for what they read of siblings
	static inline uint64_t timeline_checks = 0; // an idle view looked through its animations for a scroll-driven one
};

} // namespace HtmlUI
