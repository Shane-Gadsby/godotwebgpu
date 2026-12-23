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
	rounds = 0;
	turned = false;
	direction = _initial_direction();
	tween = Tween();
	rendered_tween = false;
}

Error LottiePlayer::load(const uint8_t *p_data, size_t p_size, int p_max_dimension, const HashMap<String, Vector<uint8_t>> *p_fonts) {
	unload();

	// A file from before 4.1.9 keeps its colours as 0 to 255 (lottie-web converts them on load, ThorVG does not).
	Vector<uint8_t> legacy;
	if (LottieJson::normalise_legacy_colours(p_data, p_size, legacy)) {
		p_data = legacy.ptr();
		p_size = legacy.size();
	}
	LottieRenderer *r = memnew(LottieRenderer);
	const Error err = r->load(p_data, p_size, p_fonts);
	if (err != OK) {
		memdelete(r);
		return err;
	}
	if (r->get_size().x > p_max_dimension || r->get_size().y > p_max_dimension) {
		memdelete(r);
		return ERR_INVALID_PARAMETER;
	}
	r->set_background(background);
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

int LottiePlayer::_initial_direction() const {
	return (mode == MODE_REVERSE || mode == MODE_REVERSE_BOUNCE) ? -1 : 1;
}

// +1 when the clock is running towards the end of the segment, -1 towards its start.
double LottiePlayer::_sign() const {
	return (speed < 0.0f ? -1.0 : 1.0) * direction;
}

void LottiePlayer::set_mode(Mode p_mode) {
	if (mode == p_mode) {
		return;
	}
	mode = p_mode;
	direction = _initial_direction();
	turned = false;
}

bool LottiePlayer::parse_mode(const String &p_name, Mode &r_mode) {
	const String n = p_name.strip_edges().to_lower().replace("_", "-");
	if (n == "forward") {
		r_mode = MODE_FORWARD;
	} else if (n == "reverse") {
		r_mode = MODE_REVERSE;
	} else if (n == "bounce") {
		r_mode = MODE_BOUNCE;
	} else if (n == "reverse-bounce") {
		r_mode = MODE_REVERSE_BOUNCE;
	} else {
		return false;
	}
	return true;
}

// The cubic-bezier easing of a tween (the CSS timing function's maths: x(u) and y(u) cubic, solved for u by Newton, then bisection).
static float bezier_progress(float p_t, const float *p_e) {
	if (p_t <= 0.0f) {
		return 0.0f;
	}
	if (p_t >= 1.0f) {
		return 1.0f;
	}
	auto curve = [](double u, double a, double b) { return 3.0 * (1.0 - u) * (1.0 - u) * u * a + 3.0 * (1.0 - u) * u * u * b + u * u * u; };
	auto slope = [](double u, double a, double b) { return 3.0 * (1.0 - u) * (1.0 - u) * a + 6.0 * (1.0 - u) * u * (b - a) + 3.0 * u * u * (1.0 - b); };
	double u = p_t;
	bool solved = false;
	for (int i = 0; i < 8; i++) {
		const double x = curve(u, p_e[0], p_e[2]) - p_t;
		if (Math::abs(x) < 1e-7) {
			solved = true;
			break;
		}
		const double d = slope(u, p_e[0], p_e[2]);
		if (Math::abs(d) < 1e-6) {
			break;
		}
		u -= x / d;
	}
	if (!solved || u < 0.0 || u > 1.0) {
		double lo = 0.0, hi = 1.0;
		u = p_t;
		for (int i = 0; i < 40; i++) {
			if (curve(u, p_e[0], p_e[2]) < p_t) {
				lo = u;
			} else {
				hi = u;
			}
			u = (lo + hi) * 0.5;
		}
	}
	return (float)curve(u, p_e[1], p_e[3]);
}

bool LottiePlayer::start_tween(float p_to_frame, double p_duration, const float *p_easing) {
	if (!renderer || !Math::is_finite(p_to_frame) || !(p_duration > 0.0) || !Math::is_finite(p_duration) || !p_easing) {
		return false;
	}
	if (p_easing[0] < 0.0f || p_easing[0] > 1.0f || p_easing[2] < 0.0f || p_easing[2] > 1.0f || !Math::is_finite(p_easing[1]) || !Math::is_finite(p_easing[3])) {
		return false;
	}
	const float from = tween.active ? tween.from + (tween.to - tween.from) * tween.progress : _frame_at_time();
	tween.active = true;
	tween.from = from;
	tween.to = CLAMP(p_to_frame, 0.0f, MAX(0.0f, renderer->get_frame_count() - 1.0f));
	tween.duration = p_duration;
	tween.elapsed = 0.0;
	for (int i = 0; i < 4; i++) {
		tween.easing[i] = p_easing[i];
	}
	tween.progress = 0.0f;
	rendered_tween = false;
	rendered_frame = -1.0f;
	return true;
}

void LottiePlayer::cancel_tween() {
	if (!tween.active) {
		return;
	}
	tween.active = false;
	rendered_tween = false;
	rendered_frame = -1.0f;
	set_frame(tween.from);
}

void LottiePlayer::set_segment(float p_begin, float p_end, bool p_keep_frame) {
	if (!renderer) {
		return;
	}
	const float shown = _frame_at_time();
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
	if (p_keep_frame) {
		const bool inside = shown >= b && shown <= e;
		time = inside ? CLAMP((double)(shown - b) / renderer->get_frame_rate(), 0.0, _segment_duration()) : 0.0;
		exact = exact || inside;
		if (!inside) {
			ended = false;
			started = true;
		}
		return;
	}
	time = 0.0;
	started = false;
	ended = false;
	exact = false;
	rounds = 0;
	turned = false;
	direction = _initial_direction();
}

bool LottiePlayer::set_marker(const String &p_name, bool p_keep_frame) {
	if (!renderer) {
		return false;
	}
	LottieRenderer::Marker m;
	if (!renderer->find_marker(p_name, m)) {
		return false;
	}
	set_segment(m.begin, m.end, p_keep_frame);
	return true;
}

void LottiePlayer::clear_segment(bool p_keep_frame) {
	set_segment(0.0f, -1.0f, p_keep_frame);
}

bool LottiePlayer::play() {
	if (!renderer || playing) {
		return false;
	}
	if (ended || !started) {
		rounds = 0;
		turned = false;
		direction = _initial_direction();
		time = _sign() < 0.0 ? _segment_duration() : 0.0;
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
	if (!renderer || !(p_delta > 0.0)) {
		return t;
	}
	if (tween.active) {
		tween.elapsed += p_delta;
		const float x = (float)(tween.elapsed / tween.duration);
		if (x >= 1.0f) {
			tween.progress = 1.0f;
			tween.active = false;
			t.tween_done = true;
			set_frame(tween.to);
		} else {
			tween.progress = bezier_progress(x, tween.easing);
		}
		t.frame_changed = true;
		return t;
	}
	if (!playing || speed == 0.0f) {
		return t;
	}
	const float before = _frame_at_time();
	const double dur = _segment_duration();
	const bool bounce = mode == MODE_BOUNCE || mode == MODE_REVERSE_BOUNCE;
	exact = false;
	time += p_delta * Math::abs((double)speed) * _sign();
	for (int guard = 0; guard < 8; guard++) {
		const double sign = _sign();
		const bool at_end = sign > 0.0 && time >= dur;
		const bool at_start = sign < 0.0 && time <= 0.0;
		if (!at_end && !at_start) {
			break;
		}
		const double over = at_end ? time - dur : -time;
		// Where the clock lands after turning round at this end: as far in from it as it overshot.
		const double reflected = CLAMP(at_end ? dur - over : over, 0.0, dur);
		if (bounce && !turned) {
			turned = true;
			direction = -direction;
			time = reflected;
			continue;
		}
		// A play (a round, for a bounce) is over.
		rounds++;
		turned = false;
		if (loop) {
			t.looped = true;
		}
		if (!loop || (loop_count > 0 && rounds >= loop_count)) {
			time = at_end ? dur : 0.0;
			playing = false;
			ended = true;
			t.ended = true;
			break;
		}
		if (bounce) {
			direction = _initial_direction();
			time = reflected;
		} else {
			time = at_end ? Math::fmod(over, dur) : dur - Math::fmod(over, dur);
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
	if (_render_into(frame, p_size) != OK) {
		return Ref<Texture2D>();
	}
	render_count++;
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

void LottiePlayer::set_background(const Color &p_color) {
	if (p_color == background) {
		return;
	}
	background = p_color;
	if (renderer) {
		renderer->set_background(p_color);
		rendered_frame = -1.0f;
		rendered_tween = false;
	}
}

bool LottiePlayer::needs_render() const {
	if (!renderer || texture.is_null()) {
		return false;
	}
	return !(tween.active ? (rendered_tween && tween.progress == rendered_progress) : (!rendered_tween && _frame_at_time() == rendered_frame));
}

bool LottiePlayer::render_current() {
	if (!needs_render()) {
		return false;
	}
	const float frame = _frame_at_time();
	if (_render_into(frame, texture_size) != OK) {
		return false;
	}
	render_count++;
	texture->update(image);
	return true;
}

// Draws what the clock (or the tween) shows into the image, and remembers what that was.
Error LottiePlayer::_render_into(float p_frame, const Vector2i &p_size) {
	if (tween.active) {
		const Error err = renderer->render_tween(tween.from, tween.to, tween.progress, p_size, image);
		if (err == OK) {
			rendered_tween = true;
			rendered_progress = tween.progress;
		}
		return err;
	}
	const Error err = renderer->render(p_frame, p_size, image);
	if (err == OK) {
		rendered_tween = false;
		rendered_frame = p_frame;
	}
	return err;
}

bool LottiePlayer::layer_obb(const String &p_name, Vector2 *r_points) const {
	return renderer && texture.is_valid() && renderer->get_layer_obb(p_name, r_points);
}

bool LottiePlayer::hit_test_layer(const String &p_name, const Vector2 &p_position) const {
	Vector2 c[4];
	if (!layer_obb(p_name, c)) {
		return false;
	}
	// The box's own two edges from its first corner: the point is inside when its share of each edge is 0 to 1.
	const Vector2 e1 = c[1] - c[0];
	const Vector2 e2 = c[3] - c[0];
	const float l1 = e1.length_squared();
	const float l2 = e2.length_squared();
	if (l1 <= 0.0f || l2 <= 0.0f) {
		return false; // a layer with no area holds no point
	}
	const Vector2 o = p_position - c[0];
	const float u = o.dot(e1) / l1;
	const float v = o.dot(e2) / l2;
	return u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f;
}

#else // LOTTIE_ENABLED

void LottiePlayer::unload() {}
Error LottiePlayer::load(const uint8_t *, size_t, int, const HashMap<String, Vector<uint8_t>> *) {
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
void LottiePlayer::set_segment(float, float, bool) {}
bool LottiePlayer::set_marker(const String &, bool) {
	return false;
}
void LottiePlayer::clear_segment(bool) {}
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
void LottiePlayer::set_background(const Color &p_color) {
	background = p_color;
}
int LottiePlayer::_initial_direction() const {
	return 1;
}
double LottiePlayer::_sign() const {
	return 1.0;
}
void LottiePlayer::set_mode(Mode p_mode) {
	mode = p_mode;
}
bool LottiePlayer::parse_mode(const String &, Mode &) {
	return false;
}
bool LottiePlayer::start_tween(float, double, const float *) {
	return false;
}
void LottiePlayer::cancel_tween() {}
bool LottiePlayer::needs_render() const {
	return false;
}
bool LottiePlayer::layer_obb(const String &, Vector2 *) const {
	return false;
}
bool LottiePlayer::hit_test_layer(const String &, const Vector2 &) const {
	return false;
}

#endif // LOTTIE_ENABLED

} // namespace HtmlUI
