/**************************************************************************/
/*  text_range_rects.cpp                                                  */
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

#include "text_range_rects.h"

#include "servers/text/text_server.h"

namespace HtmlUI {

void html_ui_text_range_rects(const Box &p_box, int32_t p_start, int32_t p_end, Vector<Rect2> &r_rects) {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	for (int i = 0; i < p_box.text_fragments.size(); i++) {
		const TextFragment &f = p_box.text_fragments[i];
		if (f.clamped || f.ellipsis) {
			continue;
		}
		const int32_t lo = MAX(p_start, f.text_start);
		const int32_t hi = MIN(p_end, f.text_end);
		if (lo >= hi) {
			continue;
		}
		if (lo == f.text_start && hi == f.text_end) {
			r_rects.push_back(f.rect); // the whole piece (and what a vertical, combined or ruby piece is cut to)
			continue;
		}
		if (!ts || !f.shaped.is_valid() || f.flow != 0 || f.combined || f.inset() != 0.0f) {
			r_rects.push_back(f.rect);
			continue;
		}
		// The shaped piece's range is in its paragraph's offsets: the piece's text_start is the same character.
		const Vector2i range = ts->shaped_text_get_range(f.shaped);
		const int64_t base = range.x - f.text_start;
		const Vector<Vector2> spans = ts->shaped_text_get_selection(f.shaped, base + lo, base + hi);
		if (spans.is_empty()) {
			r_rects.push_back(f.rect);
			continue;
		}
		for (const Vector2 &s : spans) {
			r_rects.push_back(Rect2(f.rect.position.x + s.x, f.rect.position.y, MAX(s.y - s.x, 0.0f), f.rect.size.y));
		}
	}
}

} // namespace HtmlUI
