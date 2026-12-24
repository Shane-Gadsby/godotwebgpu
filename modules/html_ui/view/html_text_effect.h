/**************************************************************************/
/*  html_text_effect.h                                                    */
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

#include "core/math/color.h"
#include "core/object/gdvirtual.gen.h"
#include "core/object/ref_counted.h"
#include "core/variant/typed_array.h"

// The script hook of `-godot-text-effect` (task 292), in the manner of RichTextEffect and CharFXTransform: an effect written in a
// script is registered on the view under a name (HtmlView.register_text_effect()), and `-godot-text-effect: name(1, 2)` runs it on
// every glyph of the element's text every frame. HtmlGlyphFx is what it is given and changes.

// One glyph, as an effect sees it. Offsets are px, the rotation radians (about the middle of the glyph's cell), the scale a factor,
// and the color multiplies the color of the text; `visible` false hides the glyph. The object is reused from glyph to glyph:
// keep nothing of it.
class HtmlGlyphFx : public RefCounted {
	GDCLASS(HtmlGlyphFx, RefCounted);

protected:
	static void _bind_methods();

public:
	int index = 0; // the glyph's grapheme cluster in the element's text, from 0
	int count = 1;
	int word_index = 0;
	int word_count = 1;
	float elapsed = 0.0f;
	float age = 0.0f;
	bool reduced_motion = false;
	Array args; // the numbers after the name in the style
	Vector2 offset;
	float rotation = 0.0f;
	Vector2 scale = Vector2(1, 1);
	Color color = Color(1, 1, 1, 1);
	bool visible = true;
	bool replace_color = false; // the color's rgb replaces the text's instead of multiplying it

	int get_index() const { return index; }
	int get_count() const { return count; }
	int get_word_index() const { return word_index; }
	int get_word_count() const { return word_count; }
	float get_elapsed() const { return elapsed; }
	float get_age() const { return age; }
	// Script times are milliseconds.
	double get_elapsed_msec() const { return (double)elapsed * 1000.0; }
	double get_age_msec() const { return (double)age * 1000.0; }
	bool is_reduced_motion() const { return reduced_motion; }
	Array get_args() const { return args; }
	void set_offset(const Vector2 &p_offset) { offset = p_offset; }
	Vector2 get_offset() const { return offset; }
	void set_rotation(float p_rotation) { rotation = p_rotation; }
	float get_rotation() const { return rotation; }
	void set_scale(const Vector2 &p_scale) { scale = p_scale; }
	Vector2 get_scale() const { return scale; }
	void set_color(const Color &p_color) { color = p_color; }
	Color get_color() const { return color; }
	void set_visible(bool p_visible) { visible = p_visible; }
	bool is_visible() const { return visible; }
	void set_replace_color(bool p_replace) { replace_color = p_replace; }
	bool is_replace_color() const { return replace_color; }
};

class HtmlTextEffect : public RefCounted {
	GDCLASS(HtmlTextEffect, RefCounted);

	bool motion = true;

protected:
	static void _bind_methods();

	GDVIRTUAL1R(bool, _process_glyph, Ref<HtmlGlyphFx>)

public:
	// Whether the effect moves things: under reduced motion it is then not run at all. An effect that only changes colour or opacity
	// sets this false and is run with HtmlGlyphFx.reduced_motion true, at rest.
	void set_motion(bool p_motion) { motion = p_motion; }
	bool is_motion() const { return motion; }
	virtual bool process_glyph(const Ref<HtmlGlyphFx> &p_fx);
};
