/**************************************************************************/
/*  font_line_gap.h                                                       */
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

#include "core/variant/variant.h"

namespace HtmlUI {

// What Skia (so Chrome) reads from a font's hhea table, in font units: FreeType's face ascender, descender and height give
// the ascent, the descent and the leading of a font, and the leading is what `line-height: normal` adds to both.
struct FontVerticalMetrics {
	int units_per_em = 0;
	int ascender = 0;
	int descender = 0; // negative below the baseline
	int line_gap = 0;
	// The OS/2 typographic ascender and descender (descender negative), 0 when the table does not hold them: Blink's "em height" of a
	// font (ruby annotations sit against it).
	int typo_ascender = 0;
	int typo_descender = 0;
};

// Reads them from the font file's bytes: a TrueType or OpenType font (or a collection, face p_face_index), or the same as WOFF or
// WOFF2. False when the data holds none (a bitmap font, a format not read, damaged data).
bool read_font_vertical_metrics(const PackedByteArray &p_data, int p_face_index, FontVerticalMetrics &r_metrics);

} // namespace HtmlUI
