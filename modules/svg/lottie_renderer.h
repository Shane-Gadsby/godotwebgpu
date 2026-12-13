/**************************************************************************/
/*  lottie_renderer.h                                                     */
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

#ifdef LOTTIE_ENABLED

#include "core/error/error_list.h"
#include "core/io/image.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"

// A Lottie animation (the JSON of After Effects' Bodymovin) rendered by ThorVG's software engine, without the expression engine
// (a layer with an expression shows its static value) and without reading image files by path (embedded images only; see
// thirdparty/README.md). It only knows frames: playing, looping, speed and the texture are the caller's (modules/html_ui's
// LottiePlayer). Frame numbers are those of the file's composition, 0 at its in-point; the last frame is get_frame_count() - 1.
// Built with the `lottie` build option (LOTTIE_ENABLED); not thread safe, one thread at a time.

class LottieRenderer {
public:
	struct Marker {
		String name;
		float begin = 0.0f; // frames
		float end = 0.0f;
	};

private:
	struct Impl;
	Impl *impl = nullptr;

	Error _prepare(const Vector2i &p_size);
	void _draw(const Vector2i &p_size, Ref<Image> &r_image);

public:
	LottieRenderer();
	~LottieRenderer();

	// Parses the JSON. ERR_PARSE_ERROR for anything that is not a Lottie animation; the renderer stays empty then.
	Error load(const uint8_t *p_data, size_t p_size);
	bool is_loaded() const;

	// The composition's own size in px, its frames per second, how many frames it has and how long it runs in seconds.
	Vector2 get_size() const;
	float get_frame_rate() const;
	float get_frame_count() const;
	double get_duration() const;

	int get_marker_count() const;
	Marker get_marker(int p_index) const;
	// A marker by name; false when there is none.
	bool find_marker(const String &p_name, Marker &r_marker) const;

	// Draws the animation at p_frame, scaled (not letterboxed: pass the composition's ratio) to p_size px, into r_image
	// (FORMAT_RGBA8, straight alpha, created or resized when it is null or another size). The frame is clamped to the animation.
	Error render(float p_frame, const Vector2i &p_size, Ref<Image> &r_image);
	// The same, for a picture between two frames: p_progress 0 is p_from, 1 is p_to (ThorVG blends the two frames' values, as
	// dotLottie's tweened transitions do). A progress outside 0 to 1 overshoots.
	Error render_tween(float p_from, float p_to, float p_progress, const Vector2i &p_size, Ref<Image> &r_image);

	// The corners of the oriented bounding box of the layer named p_name, as drawn by the last render() (px of that image), in the
	// order top left, top right, bottom right, bottom left of the layer's own box. False when no layer has the name (a layer that is
	// not on screen at that frame has none either) or nothing was drawn yet. p_points holds four.
	bool get_layer_obb(const String &p_name, Vector2 *r_points) const;

	// Replaces the values of the file's slots (named properties a theme may override) with p_slots_json, the Lottie slot
	// format: {"slot_id": {"p": {"a": 0, "k": [1, 0, 0]}}, ...}. An empty string puts the file's own values back. False when
	// the file has no slot of those names (or nothing is loaded); the file's values stay then. The next render() shows it.
	bool set_slots(const String &p_slots_json);

	// Whether expressions are compiled in (never in this fork).
	static bool has_expressions();
};

#endif // LOTTIE_ENABLED
