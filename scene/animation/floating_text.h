/**************************************************************************/
/*  floating_text.h                                                       */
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

#include "core/object/object.h"
#include "scene/gui/control.h"
#include "scene/resources/text_line.h"

// FloatingText.pop("+$5", at): words that rise from a place, fade and are gone. One node a window draws them all, so a hundred a
// second make no nodes; where they are in the world is looked up every frame, so the camera can move meanwhile.
class FloatingText : public Object {
	GDCLASS(FloatingText, Object);

	static HashMap<StringName, Dictionary> styles;

protected:
	static void _bind_methods();

public:
	static void pop(const String &p_text, const Variant &p_at, const Dictionary &p_options = Dictionary());
	static void set_style(const StringName &p_name, const Dictionary &p_options);
	static void clear();
	static void process_all(double p_delta);
	static void finalize();
};

class FloatingTextLayer : public Control {
	GDCLASS(FloatingTextLayer, Control);

public:
	enum Motion {
		MOTION_RISE,
		MOTION_POP,
		MOTION_FALL,
		MOTION_STILL,
	};

	struct Word {
		Ref<TextLine> line;
		Vector2 size;
		Color color;
		Color outline_color;
		int outline_size = 0;
		Motion motion = MOTION_RISE;
		double elapsed = 0;
		double duration = 0.9;
		real_t distance = 48;
		Vector2 offset; // on the screen, with what keeps it clear of the others
		real_t side = 0; // -1 to 1: which way it falls

		// Where it is: in the canvas of a viewport, in a 3D world, or on the window.
		ObjectID viewport;
		ObjectID canvas_layer;
		bool in_3d = false;
		Vector2 at;
		Vector3 at_3d;
		Vector2 last; // on the window
		bool seen = true;
	};

private:
	static constexpr uint32_t MAX_WORDS = 400;
	LocalVector<Word> words;

	bool _place(Word &p_word) const;

protected:
	void _notification(int p_what);

public:
	static LocalVector<ObjectID> layers;
	static FloatingTextLayer *get_for(Window *p_window);

	void add(Word &p_word);
	void step(double p_delta);
	void clear_words();
	int get_word_count() const { return words.size(); }
	const Word &get_word(int p_index) const { return words[p_index]; }
	static Vector2 get_motion(const Word &p_word, real_t &r_scale, real_t &r_alpha);

	FloatingTextLayer();
	~FloatingTextLayer();
};
