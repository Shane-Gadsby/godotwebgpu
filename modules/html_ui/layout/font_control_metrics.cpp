/**************************************************************************/
/*  font_control_metrics.cpp                                              */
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

#include "font_line_gap.h"
#include "layout_internal.h"

#include "scene/resources/font.h"

namespace HtmlUI {

// What Blink's text controls read from a font to size themselves (LayoutTextControl::GetAvgCharWidth and
// LayoutTextControlSingleLine::PreferredContentLogicalWidth): the OS/2 table's xAvgCharWidth and the head table's bounding box
// width (xMax - xMin), both in em units (font_control_char_width() turns the first into the width Chrome sizes a field with). The TextServer
// does not expose raw tables, so they are read from the font file's bytes with the other small tables html_ui reads (layout/font_line_gap.h:
// once per file, kept for the life of the file). TrueType/OpenType (and a collection's first face) and WOFF2 are read; WOFF (1) and fonts
// whose data this cannot reach (bitmap fonts, a data-less system face) report nothing, and the caller estimates.

namespace {

// The FontFile behind a resolved font: through FontVariation and SystemFont wrappers to the primary face.
Ref<FontFile> primary_font_file(const Ref<Font> &p_font) {
	Ref<Font> f = p_font;
	for (int depth = 0; depth < 6 && f.is_valid(); depth++) {
		Ref<FontFile> ff = f;
		if (ff.is_valid()) {
			return ff;
		}
		Ref<FontVariation> fv = f;
		Ref<SystemFont> sf = f;
		if (fv.is_valid()) {
			f = fv->get_base_font();
		} else if (sf.is_valid()) {
			f = sf->get_base_font();
		} else {
			break;
		}
	}
	return Ref<FontFile>();
}

} // namespace

bool font_control_metrics(const Ref<Font> &p_font, float &r_avg_em, float &r_max_em) {
	if (p_font.is_null()) {
		return false;
	}
	// A SystemFont makes its FontFile when a face is first asked for.
	p_font->get_rids();
	Ref<FontFile> ff = primary_font_file(p_font);
	if (ff.is_null()) {
		return false;
	}
	float avg = 0.0f, max = 0.0f;
	const bool valid = font_file_control_widths(ff.ptr(), avg, max);
	r_avg_em = valid ? avg : 0.0f;
	r_max_em = valid ? max : 0.0f;
	return valid;
}

float font_control_char_width(float p_avg_em, float p_font_size) {
	// Blink's LayoutTextControl::GetAvgCharWidth: the average character width at the size, rounded only when its fraction is half a
	// pixel or more (10.24 px at 16 px stays 10.24, 8.54 px at 13.33 px is 9). The average is not quantised first: Chrome 159 gives
	// Inter 12.5, 13, 19 and 19.5 px a pixel more than the 1/64 px floor this used to apply (65 sizes from 8 to 40 px, steps of half
	// a pixel, all agree without it).
	// The size itself is Skia's 26.6 fixed-point one (13.333 px is 13.328 px), which is why monospace's 160.03 px (20 columns of Cousine at
	// 13.333 px) is 160 in Chrome and not 161 after the ceiling below.
	const float avg = p_avg_em * (Math::floor(p_font_size * 64.0f) / 64.0f);
	return avg - Math::floor(avg) >= 0.5f ? Math::ceil(avg) : avg;
}

void clear_font_control_metrics_cache() {
	// (nothing: what is read from a font file does not depend on the face table, so it is kept for the life of the file)
}

} // namespace HtmlUI
