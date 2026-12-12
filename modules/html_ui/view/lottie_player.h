/**************************************************************************/
/*  lottie_player.h                                                       */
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

#include "../layout/media_provider.h"

#include "core/error/error_list.h"
#include "core/io/image.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/object/ref_counted.h"
#include "core/string/ustring.h"
#include "scene/resources/image_texture.h"

class LottieRenderer;

// One Lottie animation as <lottie> and <img src="*.json"> play it (view/html_media.cpp holds one per element): the clock (play,
// pause, speed, loop, segments and markers, seeking) over modules/svg's LottieRenderer, and the texture it draws into.
//
// - Time is in seconds into the segment (the whole animation unless a segment or a marker is set), and a frame is drawn only when
//   the integer frame it falls on changes, or the size asked for does. A frame is the animation's own: a 30 fps file shows 30
//   different pictures a second whatever the display's rate, which is what it was made to look like; seeking to a fractional
//   frame draws that frame exactly.
// - The texture is one ImageTexture updated in place while the size stays the same, so the page does not repaint for a new frame;
//   a new size makes a new texture (set_keep_texture() keeps the object and its RID instead).
// - Frame numbers are the composition's (0 is its in-point); with a negative speed it plays backwards and starts at the end.
// - Without the `lottie` build option nothing loads (is_supported() is false) and every method is a harmless no-op.
//
// The class layout does not depend on the build option, so test code compiled without LOTTIE_ENABLED can use it.

namespace HtmlUI {

class LottiePlayer {
public:
	struct Tick {
		bool looped = false; // wrapped round to the other end
		bool ended = false; // reached the end and stopped
		bool frame_changed = false; // a new frame is due (render_current() draws it)
	};
	struct Marker {
		String name;
		float begin = 0.0f;
		float end = 0.0f;
	};

private:
	LottieRenderer *renderer = nullptr;
	Ref<Image> image;
	Ref<ImageTexture> texture;
	Vector2i texture_size;
	float rendered_frame = -1.0f;
	int64_t render_count = 0;

	float seg_begin = 0.0f; // frames, in the composition
	float seg_end = 0.0f; // exclusive
	double time = 0.0;
	float speed = 1.0f;
	bool loop = false;
	bool playing = false;
	bool ended = false;
	bool exact = false; // seeked to a frame: show that one, not the integer part of the time
	bool started = false; // the clock has moved or been set: a backwards animation that has not starts at its end
	bool keep_texture = false;

	double _segment_duration() const;
	float _frame_at_time() const;

public:
	LottiePlayer() {}
	~LottiePlayer();
	LottiePlayer(const LottiePlayer &) = delete;
	LottiePlayer &operator=(const LottiePlayer &) = delete;

	// Whether this build can play Lottie at all (the `lottie` build option).
	static bool is_supported();
	// True for a source the element treats as Lottie: a `.json` file.
	static bool is_lottie_path(const String &p_src);

	// Parses the JSON. ERR_PARSE_ERROR for a file that is not a Lottie animation, ERR_UNAVAILABLE without the build option,
	// ERR_INVALID_PARAMETER when the animation is bigger than p_max_dimension on a side. The player is empty after a failure.
	Error load(const uint8_t *p_data, size_t p_size, int p_max_dimension = 8192);
	bool is_loaded() const { return renderer != nullptr; }
	// Back to empty (keeps the speed and loop).
	void unload();

	Vector2 get_size() const;
	float get_frame_rate() const;
	float get_frame_count() const;
	int get_marker_count() const;
	Marker get_marker(int p_index) const;

	// Whether a new size redraws into the same ImageTexture (same object, same RID) instead of making another. A LottieTexture asks
	// for it, so a material that took its RID keeps a valid one; a page's display list holds the texture object, and is fine either way.
	void set_keep_texture(bool p_keep) { keep_texture = p_keep; }

	// A theme: Lottie slot JSON (see LottieRenderer::set_slots) replacing named values of the file, "" for the file's own. False when
	// the file has no slot of those names. The picture is redrawn at the next render_current().
	bool set_slots(const String &p_slots_json);

	// A segment in frames of the composition; an end at or before the begin (or a negative one) is the rest of the animation.
	// The clock goes back to the start of the segment (the end, backwards). Markers: false when there is none of that name.
	void set_segment(float p_begin, float p_end);
	bool set_marker(const String &p_name);
	void clear_segment();
	float get_segment_begin() const { return seg_begin; }
	float get_segment_end() const { return seg_end; }
	double get_duration() const { return _segment_duration(); }

	void set_speed(float p_speed) { speed = Math::is_finite(p_speed) ? CLAMP(p_speed, -64.0f, 64.0f) : 1.0f; }
	float get_speed() const { return speed; }
	void set_loop(bool p_loop) { loop = p_loop; }
	bool get_loop() const { return loop; }

	// play() from the end of a finished animation starts again. Both return whether the state changed.
	bool play();
	bool pause();
	bool is_playing() const { return playing; }
	bool has_ended() const { return ended; }

	void set_time(double p_seconds);
	double get_time() const { return time; }
	// The frame being shown, as a composition frame: the integer one in playback, the exact one after a seek.
	float get_frame() const { return _frame_at_time(); }
	void set_frame(float p_frame); // a composition frame, clamped to the segment
	void set_progress(float p_progress); // 0 to 1 through the segment
	float get_progress() const;

	// Moves the clock by p_delta seconds of the page (the speed is applied here).
	Tick advance(double p_delta);

	// The texture drawn at p_size px, made (a new one when the size changed) and drawn when needed. Null when nothing is loaded or
	// the draw failed. r_recreated says the texture object is a new one (the page must repaint to use it).
	Ref<Texture2D> get_texture(const Vector2i &p_size, bool *r_recreated = nullptr);
	// Draws the current frame into the existing texture; false when it is up to date or there is no texture yet.
	bool render_current();
	Ref<Image> get_image() const { return image; }
	Vector2i get_texture_size() const { return texture_size; }
	int64_t get_render_count() const { return render_count; }
};

} // namespace HtmlUI
