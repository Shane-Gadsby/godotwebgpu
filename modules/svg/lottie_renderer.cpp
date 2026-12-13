/**************************************************************************/
/*  lottie_renderer.cpp                                                   */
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

#ifdef LOTTIE_ENABLED

#include "lottie_renderer.h"

#include <thorvg.h>
#include <thorvg_lottie.h>

struct LottieRenderer::Impl {
	tvg::LottieAnimation *animation = nullptr;
	tvg::SwCanvas *canvas = nullptr;
	Vector<uint8_t> buffer;
	Vector2i target_size;
	Vector2 size;
	float frame_rate = 0.0f;
	float frame_count = 0.0f;
	double duration = 0.0;
	uint32_t slot_id = 0; // the slot set_slots() applied, 0 for the file's own values

	void release() {
		// The canvas holds a reference to the picture the animation owns, so it goes first.
		if (canvas) {
			delete canvas;
			canvas = nullptr;
		}
		if (animation) {
			delete animation;
			animation = nullptr;
		}
		buffer.clear();
		target_size = Vector2i();
		size = Vector2();
		frame_rate = 0.0f;
		frame_count = 0.0f;
		duration = 0.0;
		slot_id = 0;
	}
};

LottieRenderer::LottieRenderer() {
	impl = memnew(Impl);
}

LottieRenderer::~LottieRenderer() {
	impl->release();
	memdelete(impl);
}

Error LottieRenderer::load(const uint8_t *p_data, size_t p_size) {
	impl->release();
	ERR_FAIL_COND_V(p_data == nullptr || p_size == 0, ERR_INVALID_DATA);
	ERR_FAIL_COND_V(p_size > (size_t)UINT32_MAX - 1, ERR_INVALID_DATA);

	tvg::LottieAnimation *animation = tvg::LottieAnimation::gen();
	// The JSON is copied (ThorVG reads it as a C string and may keep it), and no folder is given, so nothing is looked up by path.
	if (animation->picture()->load((const char *)p_data, (uint32_t)p_size, "lottie+json", nullptr, true) != tvg::Result::Success) {
		delete animation;
		return ERR_PARSE_ERROR;
	}
	float w = 0.0f, h = 0.0f;
	animation->picture()->size(&w, &h);
	const float frames = animation->totalFrame();
	const float seconds = animation->duration();
	if (!(w > 0.0f && h > 0.0f && frames > 0.0f && seconds > 0.0f) || !Math::is_finite(w) || !Math::is_finite(h) || !Math::is_finite(frames) || !Math::is_finite(seconds)) {
		delete animation;
		return ERR_PARSE_ERROR;
	}
	impl->animation = animation;
	impl->size = Vector2(w, h);
	impl->frame_count = frames;
	impl->duration = seconds;
	impl->frame_rate = (float)(frames / seconds);
	return OK;
}

bool LottieRenderer::is_loaded() const {
	return impl->animation != nullptr;
}

Vector2 LottieRenderer::get_size() const {
	return impl->size;
}

float LottieRenderer::get_frame_rate() const {
	return impl->frame_rate;
}

float LottieRenderer::get_frame_count() const {
	return impl->frame_count;
}

double LottieRenderer::get_duration() const {
	return impl->duration;
}

int LottieRenderer::get_marker_count() const {
	return impl->animation ? (int)impl->animation->markersCnt() : 0;
}

LottieRenderer::Marker LottieRenderer::get_marker(int p_index) const {
	Marker m;
	ERR_FAIL_COND_V(!impl->animation || p_index < 0 || p_index >= get_marker_count(), m);
	const char *name = impl->animation->marker((uint32_t)p_index, &m.begin, &m.end);
	m.name = name ? String::utf8(name) : String();
	return m;
}

bool LottieRenderer::find_marker(const String &p_name, Marker &r_marker) const {
	const int count = get_marker_count();
	for (int i = 0; i < count; i++) {
		const Marker m = get_marker(i);
		if (m.name == p_name) {
			r_marker = m;
			return true;
		}
	}
	return false;
}

Error LottieRenderer::_prepare(const Vector2i &p_size) {
	ERR_FAIL_NULL_V(impl->animation, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(p_size.x <= 0 || p_size.y <= 0 || p_size.x > 16384 || p_size.y > 16384, ERR_PARAMETER_RANGE_ERROR);
	if (!impl->canvas || impl->target_size != p_size) {
		// A new size re-targets the canvas the picture is already on: ThorVG refuses a picture that was drawn by another renderer.
		const bool first = impl->canvas == nullptr;
		if (first) {
			impl->canvas = tvg::SwCanvas::gen();
		}
		impl->buffer.resize((int64_t)p_size.x * p_size.y * 4);
		if (impl->canvas->target((uint32_t *)impl->buffer.ptrw(), p_size.x, p_size.x, p_size.y, tvg::ColorSpace::ABGR8888S) != tvg::Result::Success) {
			delete impl->canvas;
			impl->canvas = nullptr;
			impl->target_size = Vector2i();
			ERR_FAIL_V_MSG(FAILED, "LottieRenderer: ThorVG would not take the target buffer.");
		}
		impl->animation->picture()->size(p_size.x, p_size.y);
		if (first) {
			const tvg::Result added = impl->canvas->add(impl->animation->picture());
			if (added != tvg::Result::Success) {
				delete impl->canvas;
				impl->canvas = nullptr;
				impl->target_size = Vector2i();
				ERR_FAIL_V_MSG(FAILED, vformat("LottieRenderer: ThorVG would not add the animation to its canvas (error %d).", (int)added));
			}
		}
		impl->target_size = p_size;
	}
	return OK;
}

void LottieRenderer::_draw(const Vector2i &p_size, Ref<Image> &r_image) {
	impl->canvas->update();
	impl->canvas->draw(true);
	impl->canvas->sync();

	if (r_image.is_null() || r_image->get_size() != p_size || r_image->get_format() != Image::FORMAT_RGBA8) {
		r_image.instantiate();
	}
	r_image->set_data(p_size.x, p_size.y, false, Image::FORMAT_RGBA8, impl->buffer);
}

Error LottieRenderer::render(float p_frame, const Vector2i &p_size, Ref<Image> &r_image) {
	const Error err = _prepare(p_size);
	if (err != OK) {
		return err;
	}
	// A frame past the last one shows the last: frame() refuses a number the animation does not have.
	p_frame = CLAMP(p_frame, 0.0f, MAX(0.0f, impl->frame_count - 1.0f));
	impl->animation->frame(p_frame); // InsufficientCondition when it is the frame already set: the canvas still redraws
	_draw(p_size, r_image);
	return OK;
}

Error LottieRenderer::render_tween(float p_from, float p_to, float p_progress, const Vector2i &p_size, Ref<Image> &r_image) {
	const Error err = _prepare(p_size);
	if (err != OK) {
		return err;
	}
	const float last = MAX(0.0f, impl->frame_count - 1.0f);
	p_from = CLAMP(p_from, 0.0f, last);
	p_to = CLAMP(p_to, 0.0f, last);
	if (impl->animation->tween(p_from, p_to, p_progress) != tvg::Result::Success) {
		impl->animation->frame(p_from);
	}
	_draw(p_size, r_image);
	return OK;
}

bool LottieRenderer::get_layer_obb(const String &p_name, Vector2 *r_points) const {
	if (!impl->animation || !impl->canvas || p_name.is_empty()) {
		return false;
	}
	// A layer's scene carries the id ThorVG makes of the layer's name (djb2), which Accessor::id() computes the same way.
	const CharString name = p_name.utf8();
	const tvg::Paint *layer = impl->animation->picture()->paint(tvg::Accessor::id(name.get_data()));
	if (!layer) {
		return false;
	}
	tvg::Point pts[4];
	if (const_cast<tvg::Paint *>(layer)->bounds(pts) != tvg::Result::Success) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		r_points[i] = Vector2(pts[i].x, pts[i].y);
	}
	return true;
}

bool LottieRenderer::set_slots(const String &p_slots_json) {
	if (!impl->animation) {
		return false;
	}
	if (impl->slot_id != 0) {
		impl->animation->del(impl->slot_id);
		impl->slot_id = 0;
	}
	impl->animation->apply(0); // the file's own values (a no-op without slots)
	if (p_slots_json.is_empty()) {
		return true;
	}
	const CharString json = p_slots_json.utf8();
	const uint32_t id = impl->animation->gen(json.get_data());
	if (id == 0 || impl->animation->apply(id) != tvg::Result::Success) {
		if (id != 0) {
			impl->animation->del(id);
		}
		return false;
	}
	impl->slot_id = id;
	return true;
}

bool LottieRenderer::has_expressions() {
	return tvg::LottieAnimation::expressions();
}

#endif // LOTTIE_ENABLED
