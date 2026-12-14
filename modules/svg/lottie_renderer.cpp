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

#include "lottie_fallback_font.h"

#include <thorvg.h>
#include <thorvg_lottie.h>

#include <algorithm>

GODOT_GCC_WARNING_PUSH_AND_IGNORE("-Walloc-zero")
#include <thirdparty/clipper2/include/clipper2/clipper.h>
GODOT_GCC_WARNING_POP

// ---- Merge paths ----

// Lottie's merge paths (mm), which ThorVG leaves to the application: a group's paths come as sub paths, the one nearest the merge path
// first, and the operation follows lottie-android's (a mode 3 takes the nearest path away from the union of the others, 4 and 5 meet or
// exclude it with that union). Curves are flattened (the result is made of lines), every path is made to run the same way first so two that
// overlap do not cancel under the non-zero rule.
static bool lottie_merge_paths(uint32_t p_mode, const tvg::PathCommand *p_cmds, uint32_t p_cmd_count, const tvg::Point *p_pts, uint32_t p_pt_count, std::vector<tvg::PathCommand> &r_cmds, std::vector<tvg::Point> &r_pts) {
	using namespace Clipper2Lib;
	if (p_mode < 2 || p_mode > 5) {
		return false;
	}
	PathsD subs;
	PathD cur;
	uint32_t pi = 0;
	const auto flush = [&]() {
		if (cur.size() >= 3) {
			subs.push_back(cur);
		}
		cur.clear();
	};
	for (uint32_t ci = 0; ci < p_cmd_count; ci++) {
		switch (p_cmds[ci]) {
			case tvg::PathCommand::MoveTo:
				flush();
				if (pi >= p_pt_count) {
					return false;
				}
				cur.push_back(PointD(p_pts[pi].x, p_pts[pi].y));
				pi++;
				break;
			case tvg::PathCommand::LineTo:
				if (pi >= p_pt_count || cur.empty()) {
					return false;
				}
				cur.push_back(PointD(p_pts[pi].x, p_pts[pi].y));
				pi++;
				break;
			case tvg::PathCommand::CubicTo: {
				if (pi + 2 >= p_pt_count || cur.empty()) {
					return false;
				}
				const PointD a = cur.back();
				const PointD b(p_pts[pi].x, p_pts[pi].y), c(p_pts[pi + 1].x, p_pts[pi + 1].y), d(p_pts[pi + 2].x, p_pts[pi + 2].y);
				const double length = Math::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y)) + Math::sqrt((c.x - b.x) * (c.x - b.x) + (c.y - b.y) * (c.y - b.y)) + Math::sqrt((d.x - c.x) * (d.x - c.x) + (d.y - c.y) * (d.y - c.y));
				const int steps = CLAMP((int)Math::ceil(Math::sqrt(length) * 1.5), 4, 48);
				for (int i = 1; i <= steps; i++) {
					const double t = (double)i / steps, u = 1.0 - t;
					cur.push_back(PointD(u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x, u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y));
				}
				pi += 3;
			} break;
			case tvg::PathCommand::Close:
				break;
		}
	}
	flush();
	if (subs.size() < 2) {
		return false;
	}
	for (PathD &path : subs) {
		if (Area(path) < 0.0) {
			std::reverse(path.begin(), path.end());
		}
	}
	const PathsD first = { subs[0] };
	const PathsD rest(subs.begin() + 1, subs.end());
	PathsD result;
	switch (p_mode) {
		case 2:
			result = Union(subs, FillRule::NonZero, 4);
			break;
		case 3:
			result = Difference(Union(rest, FillRule::NonZero, 4), first, FillRule::NonZero, 4);
			break;
		case 4:
			result = Intersect(first, Union(rest, FillRule::NonZero, 4), FillRule::NonZero, 4);
			break;
		default:
			result = Xor(first, Union(rest, FillRule::NonZero, 4), FillRule::NonZero, 4);
			break;
	}
	for (const PathD &path : result) {
		if (path.size() < 3) {
			continue;
		}
		r_cmds.push_back(tvg::PathCommand::MoveTo);
		r_pts.push_back({ (float)path[0].x, (float)path[0].y });
		for (size_t i = 1; i < path.size(); i++) {
			r_cmds.push_back(tvg::PathCommand::LineTo);
			r_pts.push_back({ (float)path[i].x, (float)path[i].y });
		}
		r_cmds.push_back(tvg::PathCommand::Close);
	}
	return true; // an operation with nothing left draws nothing
}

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
	Color background; // behind the picture, over all of it; alpha 0 for none
	tvg::Shape *background_shape = nullptr; // on the canvas (which owns it) once a background has been wanted
	Vector2i background_size;
	HashMap<String, Vector<uint8_t>> fonts; // font files by archive path and by file name
	HashSet<String> loaded_fonts; // the names (src) loaded into ThorVG under this renderer's key
	HashSet<String> failed_fonts;
	String font_prefix; // makes the names of the fonts this renderer loads its own

	String font_key(const String &p_src) const {
		return font_prefix + p_src;
	}

	// The font file a text layer asks for: src is the file's path as the JSON gives it ("f/boxes.ttf", "boxes.ttf"), or "name:<font name>".
	const Vector<uint8_t> *find_font(const String &p_src) const {
		if (const Vector<uint8_t> *exact = fonts.getptr(p_src)) {
			return exact;
		}
		String name = p_src;
		if (name.begins_with("name:")) {
			name = name.substr(5);
		} else {
			if (const Vector<uint8_t> *under = fonts.getptr("f/" + p_src)) {
				return under;
			}
			if (const Vector<uint8_t> *base = fonts.getptr(p_src.get_file())) {
				return base;
			}
		}
		const String wanted = name.get_basename().to_lower();
		for (const KeyValue<String, Vector<uint8_t>> &kv : fonts) {
			if (kv.key.get_file().get_basename().to_lower() == wanted) {
				return &kv.value;
			}
		}
		return nullptr;
	}

	void release() {
		// The canvas holds a reference to the picture the animation owns, so it goes first.
		if (canvas) {
			delete canvas;
			canvas = nullptr;
		}
		background_shape = nullptr;
		background_size = Vector2i();
		if (animation) {
			delete animation;
			animation = nullptr;
		}
		for (const String &src : loaded_fonts) {
			tvg::Text::load(font_key(src).utf8().get_data(), nullptr, 0); // the paints that used them went with the animation
		}
		loaded_fonts.clear();
		failed_fonts.clear();
		fonts.clear();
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
	impl->font_prefix = vformat("lottie%d:", (int64_t)(uintptr_t)impl);
}

LottieRenderer::~LottieRenderer() {
	impl->release();
	memdelete(impl);
}

Error LottieRenderer::load(const uint8_t *p_data, size_t p_size, const HashMap<String, Vector<uint8_t>> *p_fonts) {
	impl->release();
	ERR_FAIL_COND_V(p_data == nullptr || p_size == 0, ERR_INVALID_DATA);
	ERR_FAIL_COND_V(p_size > (size_t)UINT32_MAX - 1, ERR_INVALID_DATA);

	tvg::LottieAnimation::mergePaths(lottie_merge_paths);
	static bool fallback_font_loaded = false;
	if (!fallback_font_loaded) {
		// ThorVG draws a text layer whose font it cannot find with the first font it has: this one (the font dotLottie falls back to).
		fallback_font_loaded = tvg::Text::load("default", (const char *)LOTTIE_FALLBACK_FONT, sizeof(LOTTIE_FALLBACK_FONT), "ttf", true) == tvg::Result::Success;
	}
	if (p_fonts) {
		impl->fonts = *p_fonts;
	}
	tvg::LottieAnimation *animation = tvg::LottieAnimation::gen();
	// ThorVG asks for the font of a text layer whose font it does not have (it asks again every frame, so a font found is loaded once).
	const auto resolve_font = [](tvg::Paint *p_paint, const char *p_src, void *p_user_data) -> bool {
		Impl *state = static_cast<Impl *>(p_user_data);
		if (!p_paint || !p_src || !state || p_paint->type() != tvg::Type::Text) {
			return false;
		}
		tvg::Text *text = static_cast<tvg::Text *>(p_paint);
		const String src = String::utf8(p_src);
		const CharString key = state->font_key(src).utf8();
		if (state->loaded_fonts.has(src)) {
			return text->font(key.get_data()) == tvg::Result::Success;
		}
		if (state->failed_fonts.has(src)) {
			return false;
		}
		const Vector<uint8_t> *bytes = state->find_font(src);
		if (bytes && !bytes->is_empty() && tvg::Text::load(key.get_data(), (const char *)bytes->ptr(), (uint32_t)bytes->size(), "ttf", true) == tvg::Result::Success && text->font(key.get_data()) == tvg::Result::Success) {
			state->loaded_fonts.insert(src);
			return true;
		}
		state->failed_fonts.insert(src);
		return false;
	};
	animation->picture()->resolver(resolve_font, impl);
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

void LottieRenderer::set_background(const Color &p_color) {
	impl->background = p_color;
	if (impl->background_shape) {
		// Recolour now; _prepare() makes it if it is needed and not there yet.
		impl->background_shape->fill(CLAMP(int(p_color.r * 255.0f + 0.5f), 0, 255), CLAMP(int(p_color.g * 255.0f + 0.5f), 0, 255), CLAMP(int(p_color.b * 255.0f + 0.5f), 0, 255), CLAMP(int(p_color.a * 255.0f + 0.5f), 0, 255));
	}
}

Color LottieRenderer::get_background() const {
	return impl->background;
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
			impl->background_shape = nullptr;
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
	if (impl->background.a > 0.0f || impl->background_shape) {
		// A rectangle under the picture, over the whole of it, as dotLottie's player draws a state's background.
		if (!impl->background_shape) {
			impl->background_shape = tvg::Shape::gen();
			if (impl->canvas->add(impl->background_shape, impl->animation->picture()) != tvg::Result::Success) {
				impl->background_shape = nullptr;
				return OK; // the picture is drawn without it
			}
			impl->background_size = Vector2i();
		}
		if (impl->background_size != p_size) {
			impl->background_shape->reset();
			impl->background_shape->appendRect(0, 0, p_size.x, p_size.y, 0, 0);
			impl->background_size = p_size;
		}
		set_background(impl->background);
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
