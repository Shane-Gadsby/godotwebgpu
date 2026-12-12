/**************************************************************************/
/*  text_fx_paint.cpp                                                     */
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

#include "text_fx_frame.h"

#include "servers/text/text_server.h"

using namespace HtmlUI;

bool HtmlUI::text_fx_glyph_states(const TextFxFrame &p_frame, const Box &p_box, const TextFxBox &p_info, const TextFragment &p_fragment, Vector<GlyphFx> &r_states) {
	r_states.clear();
	if (!p_fragment.shaped.is_valid() || p_info.links.is_empty()) {
		return false;
	}
	TextServer *ts = TS.ptr();
	const int count = (int)ts->shaped_text_get_glyph_count(p_fragment.shaped);
	if (count <= 0) {
		return false;
	}
	const Glyph *glyphs = ts->shaped_text_get_glyphs(p_fragment.shaped);
	const Vector2i range = ts->shaped_text_get_range(p_fragment.shaped);
	r_states.resize(count);
	GlyphFx *out = r_states.ptrw();
	bool any = false;
	bool all_visible = true;
	int last_grapheme = -1;
	GlyphFx last;
	const int text_len = p_box.text.length();
	for (int i = 0; i < count; i++) {
		const Glyph &g = glyphs[i];
		if (g.flags & TextServer::GRAPHEME_IS_VIRTUAL) {
			out[i] = GlyphFx(); // settled below, once the fragment's other glyphs are known
			out[i].replace_rgb = false;
			continue;
		}
		const int ci = CLAMP(p_fragment.text_start + (g.start - range.x), 0, text_len);
		const int grapheme = p_info.grapheme_of_char.size() > ci ? p_info.grapheme_of_char[ci] : 0;
		if (grapheme == last_grapheme) {
			out[i] = last; // another glyph of the same cluster (a base and its marks, a ligature's parts)
			any = any || !last.is_identity();
			all_visible = all_visible && last.visible;
			continue;
		}
		GlyphFx fx;
		for (const TextFxBoxLink &link : p_info.links) {
			const TextFxRoot &root = p_frame.roots[link.root];
			const int index = link.base_char + grapheme;
			if (root.typewriter && index >= root.revealed && !root.in_run(index)) {
				fx.visible = false;
				break;
			}
			if (root.program.is_null()) {
				continue;
			}
			TextFxEnv env;
			env.char_index = (float)index;
			env.char_count = (float)root.char_count;
			env.word_index = (float)(link.base_word + (grapheme < p_info.word_of_grapheme.size() ? p_info.word_of_grapheme[grapheme] : 0));
			env.word_count = (float)root.word_count;
			env.elapsed = root.elapsed;
			env.age = root.elapsed - (index < root.revealed_at.size() ? root.revealed_at[index] : 0.0f);
			text_fx_eval(*root.program.ptr(), env, p_frame.reduced_motion, p_frame.host, fx);
		}
		last_grapheme = grapheme;
		last = fx;
		out[i] = fx;
		any = any || !fx.is_identity();
		all_visible = all_visible && fx.visible;
	}
	// The marks the text server adds (the hyphen of a broken word, the justification's spaces) show with the text they belong to:
	// when all of the fragment is shown.
	for (int i = 0; i < count; i++) {
		if (glyphs[i].flags & TextServer::GRAPHEME_IS_VIRTUAL) {
			out[i].visible = all_visible;
			any = any || !all_visible;
		}
	}
	if (!any) {
		r_states.clear();
	}
	return any;
}
