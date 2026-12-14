/**************************************************************************/
/*  keyframes_source.h                                                    */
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

#include "visual_edit.h"

// @keyframes rules as the keyframes editor shows them, and edits to them as minimal text patches (the same way a style rule is
// edited): moving a keyframe changes only its selector text, a value only the value. Engine-independent, driven directly by the unit
// tests.

namespace HtmlUI {

struct KeyframeBlock {
	Vector<float> offsets; // 0..1, "from" is 0 and "to" is 1
	Vector<SourceSpan> offset_spans; // each offset as written in the selector list
	SourceSpan span; // the whole block, selector through '}'
	Vector<StyleProperty> declarations;
};

struct KeyframesRule {
	String name;
	SourceSpan span; // the whole @keyframes rule
	Vector<KeyframeBlock> blocks;
	int line = 1; // 1-based, in the text it was scanned from
};

class KeyframesSource {
public:
	// Every @keyframes rule of a stylesheet's text, in source order.
	static void scan(const String &p_css, Vector<KeyframesRule> &r_rules);
	// 0 -> "0%", 0.5 -> "50%", 0.333 -> "33.3%".
	static String format_percent(float p_fraction);

	// Moves one offset of a block (p_offset_index in KeyframeBlock::offsets) to p_fraction.
	static Vector<SourceEdit> set_offset(const String &p_css, const KeyframesRule &p_rule, int p_block, int p_offset_index, float p_fraction, String *r_error = nullptr);
	// Sets the value of a property in a block, adding it when it is not there; an empty value takes it away.
	static Vector<SourceEdit> set_declaration(const String &p_css, const KeyframesRule &p_rule, int p_block, const String &p_name, const String &p_value, String *r_error = nullptr);
	// Adds a block at p_fraction (before the first block that is later, else last) with the declarations given.
	static Vector<SourceEdit> add_block(const String &p_css, const KeyframesRule &p_rule, float p_fraction, const Vector<StyleProperty> &p_declarations, String *r_error = nullptr);
	static Vector<SourceEdit> remove_block(const String &p_css, const KeyframesRule &p_rule, int p_block, String *r_error = nullptr);
};

} // namespace HtmlUI
