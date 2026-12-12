/**************************************************************************/
/*  lottie_player.cpp                                                     */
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

#include "lottie_player.h"

#include "lottie_json.h"

#ifdef LOTTIE_ENABLED
#include "modules/svg/lottie_renderer.h"
#endif

namespace HtmlUI {

LottiePlayer::~LottiePlayer() {
#ifdef LOTTIE_ENABLED
	if (renderer) {
		memdelete(renderer);
	}
#endif
}

bool LottiePlayer::is_supported() {
#ifdef LOTTIE_ENABLED
	return true;
#else
	return false;
#endif
}

bool LottiePlayer::is_lottie_path(const String &p_src) {
	return media_is_lottie_path(p_src);
}

#ifdef LOTTIE_ENABLED

void LottiePlayer::unload() {
	if (renderer) {
		memdelete(renderer);
		renderer = nullptr;
	}
	image.unref();
	texture.unref();
	texture_size = Vector2i();
	rendered_frame = -1.0f;
	seg_begin = seg_end = 0.0f;
	time = 0.0;
	playing = ended = exact = started = false;
}

Error LottiePlayer::load(const uint8_t *p_data, size_t p_size, int p_max_dimension) {
	unload();

	// A file from before 4.1.9 keeps its colours as 0 to 255 (lottie-web converts them on load, ThorVG does not).
	Vector<uint8_t> legacy;
	if (LottieJson::normalise_legacy_colours(p_data, p_size, legacy)) {
		p_data = legacy.ptr();
		p_size = legacy.size();
	}
	LottieRenderer *r = memnew(LottieRenderer);
	const Error err = r->load(p_data, p_size);
	if (err != OK) {
		memdelete(r);
		return err;
	}
	if (r->get_size().x > p_max_dimension || r->get_size().y > p_max_dimension) {
		memdelete(r);
		return ERR_INVALID_PARAMETER;
	}
	renderer = r;
	seg_begin = 0.0f;
	seg_end = r->get_frame_count();
	time = 0.0;
	started = false;
	return OK;
}

Vector2 LottiePlayer::get_size() const {
	return renderer ? renderer->get_size() : Vector2();
}

float LottiePlayer::get_frame_rate() const {
	return renderer ? renderer->get_frame_rate() : 0.0f;
}

float LottiePlayer::get_frame_count() const {
	return renderer ? renderer->get_frame_count() : 0.0f;
}

int LottiePlayer::get_marker_count() const {
	return renderer ? renderer->get_marker_count() : 0;
}

LottiePlayer::Marker LottiePlayer::get_marker(int p_index) const {
	Marker m;
	if (renderer && p_index >= 0 && p_index < renderer->get_marker_count()) {
		const LottieRenderer::Marker rm = renderer->get_marker(p_index);
		m.name = rm.name;
		m.begin = rm.begin;
		m.end = rm.end;
	}
	return m;
}

double LottiePlayer::_segment_duration() const {
	return renderer && renderer->get_frame_rate() > 0.0f ? (double)(seg_end - seg_begin) / renderer->get_frame_rate() : 0.0;
}

float LottiePlayer::_frame_at_time() const {
	if (!renderer) {
		return 0.0f;
	}
	const double f = time * renderer->get_frame_rate();
	const float last = MAX(seg_begin, seg_end - 1.0f);
	return CLAMP(seg_begin + (float)(exact ? f : Math::floor(f + 1e-4)), seg_begin, last);
}

void LottiePlayer::set_segment(float p_begin, float p_end) {
	if (!renderer) {
		return;
	}
	const float count = renderer->get_frame_count();
	if (!Math::is_finite(p_begin) || !Math::is_finite(p_end)) {
		return;
	}
	float b = CLAMP(p_begin, 0.0f, count);
	float e = (p_end <= b || p_end > count) ? count : p_end;
	if (e - b < 1.0f) {
		e = MIN(count, b + 1.0f);
		b = MAX(0.0f, e - 1.0f);
	}
	seg_begin = b;
	seg_end = e;
	time = 0.0;
	started = false;
	ended = false;
	exact = false;
}

bool LottiePlayer::set_marker(const String &p_name) {
	if (!renderer) {
		return false;
	}
	LottieRenderer::Marker m;
	if (!renderer->find_marker(p_name, m)) {
		return false;
	}
	set_segment(m.begin, m.end);
	return true;
}

void LottiePlayer::clear_segment() {
	set_segment(0.0f, -1.0f);
}

bool LottiePlayer::play() {
	if (!renderer || playing) {
		return false;
	}
	if (ended || !started) {
		time = speed < 0.0f ? _segment_duration() : 0.0;
		ended = false;
		exact = false;
	}
	started = true;
	playing = true;
	return true;
}

bool LottiePlayer::pause() {
	if (!playing) {
		return false;
	}
	playing = false;
	return true;
}

void LottiePlayer::set_time(double p_seconds) {
	if (!renderer) {
		return;
	}
	time = Math::is_finite(p_seconds) ? CLAMP(p_seconds, 0.0, _segment_duration()) : 0.0;
	ended = false;
	exact = true;
	started = true;
}

void LottiePlayer::set_frame(float p_frame) {
	if (!renderer || !Math::is_finite(p_frame)) {
		return;
	}
	set_time((double)(p_frame - seg_begin) / renderer->get_frame_rate());
}

void LottiePlayer::set_progress(float p_progress) {
	if (!renderer || !Math::is_finite(p_progress)) {
		return;
	}
	set_time(CLAMP((double)p_progress, 0.0, 1.0) * _segment_duration());
}

float LottiePlayer::get_progress() const {
	const double d = _segment_duration();
	return d > 0.0 ? (float)CLAMP(time / d, 0.0, 1.0) : 0.0f;
}

LottiePlayer::Tick LottiePlayer::advance(double p_delta) {
	Tick t;
	if (!renderer || !playing || !(p_delta > 0.0) || speed == 0.0f) {
		return t;
	}
	const float before = _frame_at_time();
	const double dur = _segment_duration();
	exact = false;
	time += p_delta * speed;
	if (speed > 0.0f && time >= dur) {
		if (loop) {
			time = Math::fmod(time, dur);
			t.looped = true;
		} else {
			time = dur;
			playing = false;
			ended = true;
			t.ended = true;
		}
	} else if (speed < 0.0f && time <= 0.0) {
		if (loop) {
			time = dur + Math::fmod(time, dur);
			t.looped = true;
		} else {
			time = 0.0;
			playing = false;
			ended = true;
			t.ended = true;
		}
	}
	t.frame_changed = _frame_at_time() != before;
	return t;
}

Ref<Texture2D> LottiePlayer::get_texture(const Vector2i &p_size, bool *r_recreated) {
	if (r_recreated) {
		*r_recreated = false;
	}
	if (!renderer || p_size.x <= 0 || p_size.y <= 0) {
		return Ref<Texture2D>();
	}
	if (texture.is_valid() && texture_size == p_size) {
		render_current();
		return texture;
	}
	const float frame = _frame_at_time();
	if (renderer->render(frame, p_size, image) != OK) {
		return Ref<Texture2D>();
	}
	render_count++;
	rendered_frame = frame;
	if (texture.is_valid() && keep_texture) {
		texture->set_image(image); // the same object and RID: whoever holds the texture (a LottieTexture on a material) keeps a valid one
	} else {
		texture = ImageTexture::create_from_image(image);
	}
	texture_size = p_size;
	if (r_recreated) {
		*r_recreated = true;
	}
	return texture;
}

bool LottiePlayer::set_slots(const String &p_slots_json) {
	if (!renderer) {
		return false;
	}
	const bool ok = renderer->set_slots(p_slots_json);
	rendered_frame = -1.0f; // draw again, with the new values
	return ok;
}

bool LottiePlayer::render_current() {
	if (!renderer || texture.is_null()) {
		return false;
	}
	const float frame = _frame_at_time();
	if (frame == rendered_frame) {
		return false;
	}
	if (renderer->render(frame, texture_size, image) != OK) {
		return false;
	}
	render_count++;
	rendered_frame = frame;
	texture->update(image);
	return true;
}

#else // LOTTIE_ENABLED

void LottiePlayer::unload() {}
Error LottiePlayer::load(const uint8_t *, size_t, int) {
	return ERR_UNAVAILABLE;
}
Vector2 LottiePlayer::get_size() const {
	return Vector2();
}
float LottiePlayer::get_frame_rate() const {
	return 0.0f;
}
float LottiePlayer::get_frame_count() const {
	return 0.0f;
}
int LottiePlayer::get_marker_count() const {
	return 0;
}
LottiePlayer::Marker LottiePlayer::get_marker(int) const {
	return Marker();
}
double LottiePlayer::_segment_duration() const {
	return 0.0;
}
float LottiePlayer::_frame_at_time() const {
	return 0.0f;
}
void LottiePlayer::set_segment(float, float) {}
bool LottiePlayer::set_marker(const String &) {
	return false;
}
void LottiePlayer::clear_segment() {}
bool LottiePlayer::play() {
	return false;
}
bool LottiePlayer::pause() {
	return false;
}
void LottiePlayer::set_time(double) {}
void LottiePlayer::set_frame(float) {}
void LottiePlayer::set_progress(float) {}
float LottiePlayer::get_progress() const {
	return 0.0f;
}
LottiePlayer::Tick LottiePlayer::advance(double) {
	return Tick();
}
Ref<Texture2D> LottiePlayer::get_texture(const Vector2i &, bool *r_recreated) {
	if (r_recreated) {
		*r_recreated = false;
	}
	return Ref<Texture2D>();
}
bool LottiePlayer::render_current() {
	return false;
}
bool LottiePlayer::set_slots(const String &) {
	return false;
}

#endif // LOTTIE_ENABLED

} // namespace HtmlUI
