/**************************************************************************/
/*  text_stats.h                                                          */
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

#include "core/typedefs.h"

namespace HtmlUI {

// What the text code of html_ui did, counted (task 706, 707, 710). The counts say how much work the paragraph code saved: tests assert them
// (`[HtmlUI][TextWork]`), and a number that grows with the lines, rows or frames of a page and not with its distinct texts is the thing to
// look for. The main thread only, as the layout and the localiser are.
struct TextWorkStats {
	int64_t ifc_builds = 0; // InlineBuilder::build(): a paragraph made ready from its boxes (to measure it, to lay it out, to patch it)
	int64_t paragraphs_shaped = 0; // paragraphs made by the TextServer (the cache had none for the signature)
	int64_t line_substrs = 0; // TextServer objects made for the lines and pieces of a laid-out paragraph (shaped_text_substr)
	int64_t line_cache_hits = 0; // lines handed out again from the paragraph that was cut (no TextServer call)
	int64_t fallback_metric_calls = 0; // font_get_ascent() and font_get_descent() asked for a glyph drawn by a fallback font
	int64_t digit_objects_made = 0; // TextServer objects made to show other digits (a score, a timer)
	int64_t digits_in_place = 0; // digit changes made in the object the box already owned
	int64_t first_line_style_copies = 0; // ComputedStyle copies made for ::first-line
	int64_t run_search_steps = 0; // items looked at to find the run a glyph belongs to
	int64_t locale_resolves = 0; // number formatting: the current locale read, lower-cased and normalised
	int64_t locale_row_scans = 0; // rows of the number table looked at to find a locale's
	int64_t paragraphs_broken = 0; // layout_inline(): a paragraph whose lines were broken and emitted (a width change, an edit)
	int64_t paragraphs_kept = 0; // layout_inline(): a paragraph whose lines still fit the new width, kept and moved (task 707, TXT-7)
	int64_t run_styles_made = 0; // language tags and feature dictionaries made for the runs of a paragraph being shaped (once for each style of it, not for each run)
	int64_t paragraph_recomputes = 0; // translated paragraphs made again (the markup serialised, the message looked up, the texts of its nodes mapped)
};

inline TextWorkStats &text_work() {
	static TextWorkStats s;
	return s;
}

} // namespace HtmlUI
