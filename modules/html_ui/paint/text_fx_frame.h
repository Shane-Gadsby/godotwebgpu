/**************************************************************************/
/*  text_fx_frame.h                                                       */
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

#include "../dom/html_dom.h"
#include "../layout/layout_tree.h"
#include "../style/text_effects.h"

#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

// What the view tells the display list builder about the texts that have a typewriter or a `-godot-text-effect` (task 292): for
// each such element (a root), how many graphemes it has, how many are revealed, how long it has run, and for each text box in it
// where its graphemes sit in the root's. The builder turns that into one GlyphFx per glyph of each fragment (paint/text_fx_paint.cpp)
// and the painter draws the glyphs with them. Layout never sees any of it.

namespace HtmlUI {

struct TextFxRoot {
	NodeId node = INVALID_NODE;
	Ref<TextFxProgram> program; // null: a typewriter without effects
	int char_count = 0;
	int word_count = 0;
	bool typewriter = false;
	int revealed = 0; // typewriter: the graphemes with a char_index below this are shown
	float elapsed = 0.0f; // seconds since the text appeared
	bool settled = false; // its effects are past their last change: elapsed no longer makes a difference to what is drawn
	Vector<float> revealed_at; // per grapheme: the elapsed time it appeared at (empty: all at 0)
	// Runs of graphemes [x, y) that belong to a nested typewriter: this root's reveal does not hide them (the nested one does, until it
	// is their turn).
	Vector<Vector2i> runs;

	bool in_run(int p_index) const {
		for (const Vector2i &r : runs) {
			if (p_index >= r.x && p_index < r.y) {
				return true;
			}
		}
		return false;
	}
};

// A text box inside a root: its graphemes are the root's from `base_char` on, its words the root's from `base_word` on.
struct TextFxBoxLink {
	int root = 0; // index into TextFxFrame::roots
	int base_char = 0;
	int base_word = 0;
};

struct TextFxBox {
	Vector<int32_t> grapheme_of_char; // per code point of the box's text, plus one: the grapheme it is in (box-local, from 0)
	Vector<int32_t> grapheme_start; // per grapheme: the offset of its first code point in the box's text
	Vector<int32_t> word_of_grapheme; // per grapheme: the word it is in (box-local, from 0)
	Vector<TextFxBoxLink> links; // the roots this text is in, outermost first
};

struct TextFxFrame {
	Vector<TextFxRoot> roots;
	HashMap<BoxId, TextFxBox> boxes;
	bool reduced_motion = false;
	TextFxScriptHost *host = nullptr;
};

// The state of every glyph of a fragment, in the order of its shaped text's glyphs. Returns false (and r_states empty) when every
// glyph is as it would be without any of this, which is what most text is.
bool text_fx_glyph_states(const TextFxFrame &p_frame, const Box &p_box, const TextFxBox &p_info, const TextFragment &p_fragment, Vector<GlyphFx> &r_states);

} // namespace HtmlUI
