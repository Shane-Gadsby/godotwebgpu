/**************************************************************************/
/*  text_rendering.h                                                      */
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

#include "core/math/transform_2d.h"

// Which glyph source draws a piece of text: the text server's bitmap atlas at the rendered size (hinted, sharp at 1x, the
// choice for small UI text), or multichannel signed distance field glyphs (MSDF), which stay sharp at any scale from one
// small atlas entry per glyph. Layout never looks at this: it always measures with the bitmap fonts, so the geometry is the
// same in every mode (the parity harness runs in all of them). Only paint chooses, per text fragment, in the display list
// builder (paint/display_list_builder.cpp), and PaintOp::text_msdf carries the answer to the painter.

namespace HtmlUI {

// The values match the `-godot-text-rendering` keywords (style/css_keyword_tables.h) and HtmlView.TextRendering.
enum TextRenderingMode : uint8_t {
	TEXT_RENDERING_AUTO = 0, // MSDF where it pays (see text_uses_msdf()), bitmap elsewhere
	TEXT_RENDERING_BITMAP = 1,
	TEXT_RENDERING_MSDF = 2,
};

// What the view decided for the whole document.
struct TextRenderingSettings {
	TextRenderingMode mode = TEXT_RENDERING_AUTO;
	// AUTO draws text from MSDF glyphs when its size on screen (font-size times the scale of the transforms above it) is at
	// least this many pixels. A bitmap atlas entry costs a texture per size, and big glyphs are where it costs most.
	float msdf_min_size = 64.0f;
};

// What the display list builder knows about one piece of text.
struct TextRenderingFacts {
	uint8_t element_mode = TEXT_RENDERING_AUTO; // the element's `-godot-text-rendering`
	float font_size = 16.0f; // computed font-size in px
	Transform2D layer_transform; // the product of the transforms of the layers (transform: ...) the text is drawn inside
	bool font_size_animating = false; // a transition or animation on font-size runs on the element or an ancestor
	bool glyph_transforms = false; // a text effect turns or scales the glyphs (-godot-text-effect): bitmap glyphs would be resampled blurry
};

// Largest factor the transform stretches a unit vector by (1 for a rotation or a translation).
inline float text_transform_scale(const Transform2D &p_transform) {
	return MAX(p_transform.columns[0].length(), p_transform.columns[1].length());
}

// True when the transform is only a translation, within a thousandth: the text then lands on the pixel grid and the hinted
// bitmap glyphs draw as they were made.
inline bool text_transform_is_translation(const Transform2D &p_transform) {
	const float e = 0.001f;
	return Math::abs(p_transform.columns[0].x - 1.0f) < e && Math::abs(p_transform.columns[0].y) < e && Math::abs(p_transform.columns[1].x) < e && Math::abs(p_transform.columns[1].y - 1.0f) < e;
}

// The decision. An element's own keyword wins over the view's mode, and `bitmap` / `msdf` there are final. AUTO picks MSDF for
// text under a transform that scales, rotates or skews (bitmap glyphs would be resampled blurry), for text whose font-size is
// being animated (every frame would rasterise a new atlas size), and for big text; everything else stays bitmap.
inline bool text_uses_msdf(const TextRenderingSettings &p_settings, const TextRenderingFacts &p_facts) {
	TextRenderingMode mode = p_settings.mode;
	if (p_facts.element_mode == TEXT_RENDERING_BITMAP || p_facts.element_mode == TEXT_RENDERING_MSDF) {
		mode = (TextRenderingMode)p_facts.element_mode;
	}
	switch (mode) {
		case TEXT_RENDERING_BITMAP:
			return false;
		case TEXT_RENDERING_MSDF:
			return true;
		default:
			break;
	}
	if (!text_transform_is_translation(p_facts.layer_transform)) {
		return true;
	}
	if (p_facts.font_size_animating || p_facts.glyph_transforms) {
		return true;
	}
	return p_facts.font_size * text_transform_scale(p_facts.layer_transform) >= p_settings.msdf_min_size;
}

} // namespace HtmlUI
