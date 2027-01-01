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

class FontFile;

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

// The same, and the widths text fields are sized with (font_control_metrics()), of a font file: its head, hhea and OS/2 tables are read
// from the file's bytes once for the life of the file, whoever asks and however often the face table changes (a WOFF2 file is a
// single Brotli stream: reading three small tables inflated all of it, per reader, after every clear; task 708, TXT-14). Nothing is kept
// of the bytes but the three tables, a couple of hundred bytes.
bool font_file_vertical_metrics(FontFile *p_file, int p_face_index, FontVerticalMetrics &r_metrics);
bool font_file_control_widths(FontFile *p_file, float &r_avg_em, float &r_max_em);

} // namespace HtmlUI
