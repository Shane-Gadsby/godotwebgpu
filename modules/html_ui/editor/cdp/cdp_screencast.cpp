/**************************************************************************/
/*  cdp_screencast.cpp                                                    */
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

#include "cdp_screencast.h"

#include "../../view/html_view.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/config/engine.h"
#include "core/crypto/crypto_core.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "main/main.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"

namespace HtmlUI {

// How the picture is paced (DESIGN.md, "The picture pane"). The page is looked at at most 30 times a second; while it is quiet a look is taken
// only when the view says it did work, or four times a second as a check on what the view cannot know about (a node moved above it, a video
// under it); a look that found a change keeps the pace up for a second more.
static constexpr uint64_t MIN_INTERVAL_USEC = 33000;
static constexpr uint64_t HEARTBEAT_USEC = 250000;
static constexpr uint64_t BUSY_USEC = 1000000;
// A readback that has not come back in this long is given up on.
static constexpr uint64_t READBACK_TIMEOUT_USEC = 5000000;
// A page whose own poll has not run for this long is not drawing frames: stopped at a breakpoint, or stuck.
static constexpr uint64_t STALL_USEC = 500000;
// The most characters of base64 one frame or screenshot may be: the relay carries a message in pieces of a million characters, and a client that
// has 32 MiB of output unread is dropped (CdpServer::MAX_OUTPUT_BYTES). A frame past this is made smaller until it fits.
static constexpr int64_t MAX_FRAME_CHARS = 8 << 20;
static constexpr int MAX_SIDE = 8192;
// The most pixels of a view that lies partly outside its viewport that are made up for the part that is not there.
static constexpr int64_t MAX_PADDED_PIXELS = 24 << 20;

// ---- The picture: cut, hash and encode, on a worker thread ----

static bool _same_encoding(const CdpScreencastJob::Made &p_made, const CdpScreencastJob::Want &p_want) {
	return p_made.png == p_want.png && p_made.quality == p_want.quality && p_made.max_width == p_want.max_width && p_made.max_height == p_want.max_height;
}

// The picture as the client asked for it: no bigger than max_width x max_height, and smaller until the base64 of it fits one frame.
static bool _encode(const Ref<Image> &p_picture, bool p_png, int p_quality, int p_max_width, int p_max_height, String &r_data, int &r_width, int &r_height) {
	double shrink = 1.0;
	for (int attempt = 0; attempt < 5; attempt++) {
		const int width = p_picture->get_width();
		const int height = p_picture->get_height();
		double scale = shrink;
		if (p_max_width > 0 && width * scale > p_max_width) {
			scale = (double)p_max_width / width;
		}
		if (p_max_height > 0 && height * scale > p_max_height) {
			scale = MIN(scale, (double)p_max_height / height);
		}
		Ref<Image> image = p_picture;
		if (scale < 1.0) {
			const int w = MAX(1, (int)Math::round(width * scale));
			const int h = MAX(1, (int)Math::round(height * scale));
			image.instantiate();
			image->copy_from(p_picture);
			image->resize(w, h, Image::INTERPOLATE_BILINEAR);
		}
		const Vector<uint8_t> bytes = p_png ? image->save_png_to_buffer() : image->save_jpg_to_buffer(p_quality / 100.0f);
		if (bytes.is_empty()) {
			return false;
		}
		if ((int64_t)bytes.size() / 3 * 4 + 4 > MAX_FRAME_CHARS) {
			shrink *= 0.5;
			continue;
		}
		r_data = CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
		r_width = image->get_width();
		r_height = image->get_height();
		return true;
	}
	return false;
}

// The area of the picture the view covers. What of it lies outside the picture is filled in dark: the pane's coordinates are the view's, so the
// picture must be the view's whole size (a view half outside its window would otherwise be shown stretched).
static Ref<Image> _cut(const Ref<Image> &p_image, const Rect2i &p_region) {
	const Rect2i visible = p_region.intersection(Rect2i(Point2i(), p_image->get_size()));
	if (visible.size.x < 1 || visible.size.y < 1) {
		return Ref<Image>();
	}
	if (visible == p_region) {
		return p_image->get_region(visible);
	}
	if ((int64_t)p_region.size.x * p_region.size.y > MAX_PADDED_PIXELS) {
		return p_image->get_region(visible); // Too much to make up: the part that is there.
	}
	Ref<Image> whole = Image::create_empty(p_region.size.x, p_region.size.y, false, p_image->get_format());
	whole->fill(Color(0.12, 0.12, 0.12));
	whole->blit_rect(p_image, visible, visible.position - p_region.position);
	return whole;
}

static void _encode_job(void *p_userdata) {
	CdpScreencastJob *job = static_cast<CdpScreencastJob *>(p_userdata);
	if (job->image.is_null() || job->image->is_empty()) {
		job->error = "the renderer returned no picture";
		return;
	}
	Ref<Image> picture = _cut(job->image, job->region);
	job->image.unref();
	if (picture.is_null() || picture->is_empty()) {
		job->error = "the view is outside the picture its viewport drew";
		return;
	}
	if (picture->get_format() != Image::FORMAT_RGB8) {
		picture->convert(Image::FORMAT_RGB8);
	}
	const Vector<uint8_t> &pixels = picture->get_data();
	const uint32_t low = hash_murmur3_buffer(pixels.ptr(), pixels.size(), 0x9e3779b1u);
	const uint32_t high = hash_murmur3_buffer(pixels.ptr(), pixels.size(), 0x85ebca6bu) ^ (uint32_t)(picture->get_width() * 65599 + picture->get_height());
	job->hash = ((uint64_t)high << 32) | low;
	for (const CdpScreencastJob::Want &want : job->wants) {
		if (want.has_hash && want.last_hash == job->hash) {
			continue; // The client has this picture.
		}
		bool have = false;
		for (const CdpScreencastJob::Made &made : job->made) {
			have = have || _same_encoding(made, want);
		}
		if (have) {
			continue;
		}
		CdpScreencastJob::Made made;
		made.png = want.png;
		made.quality = want.quality;
		made.max_width = want.max_width;
		made.max_height = want.max_height;
		if (_encode(picture, want.png, want.quality, want.max_width, want.max_height, made.data, made.width, made.height)) {
			job->made.push_back(made);
		}
	}
}

void CdpScreencaster::_arrived(const Ref<Image> &p_image, Ref<RefCounted> p_job) {
	CdpScreencastJob *job = static_cast<CdpScreencastJob *>(p_job.ptr());
	job->image = p_image;
	job->arrived = true;
}

// ---- What there is a picture of ----

Rect2i CdpScreencaster::get_view_region(HtmlView *p_view) {
	Viewport *viewport = p_view ? p_view->get_viewport() : nullptr;
	if (!viewport) {
		return Rect2i();
	}
	// The viewport's final transform takes the canvas to the pixels of its texture (stretch and the global canvas transform), and the view's
	// transform with its canvas the view to the canvas: a CanvasLayer, a scale or a SubViewport is the same product.
	const Transform2D transform = viewport->get_final_transform() * p_view->get_global_transform_with_canvas();
	const Rect2 box = transform.xform(Rect2(Point2(), p_view->get_size()));
	const Point2i from((int)Math::floor(box.position.x), (int)Math::floor(box.position.y));
	const Point2i to((int)Math::ceil(box.get_end().x), (int)Math::ceil(box.get_end().y));
	return Rect2i(from, to - from);
}

Dictionary CdpScreencaster::make_metadata(double p_device_width, double p_device_height) {
	// The picture's coordinates are the view's own, which is what DOM.getNodeForLocation takes: no page scale, no scroll to add, no browser bar.
	Dictionary metadata;
	metadata["offsetTop"] = 0;
	metadata["pageScaleFactor"] = 1;
	metadata["deviceWidth"] = p_device_width;
	metadata["deviceHeight"] = p_device_height;
	metadata["scrollOffsetX"] = 0;
	metadata["scrollOffsetY"] = 0;
	metadata["timestamp"] = OS::get_singleton()->get_unix_time();
	return metadata;
}

String CdpScreencaster::get_hard_reason(HtmlView *p_view) const {
	if (!p_view || !p_view->is_inside_tree()) {
		return "The page has no view in the scene tree, so there is nothing to take a picture of.";
	}
	DisplayServer *display = DisplayServer::get_singleton();
	if (!display || display->get_name() == "headless") {
		return "This process has no display (it runs headless), so nothing is drawn to take a picture of.";
	}
	if (OS::get_singleton()->get_current_rendering_driver_name() == "dummy") {
		return "This process uses the dummy rendering driver, which draws nothing to take a picture of.";
	}
	return String();
}

static bool _window_minimised(HtmlView *p_view) {
	Window *window = p_view->get_window();
	return window && window->get_mode() == Window::MODE_MINIMIZED;
}

String CdpScreencaster::get_reason(HtmlView *p_view) const {
	String reason = get_hard_reason(p_view);
	if (!reason.is_empty()) {
		return reason;
	}
	if (!p_view->is_visible_in_tree() || p_view->get_size().x < 1 || p_view->get_size().y < 1) {
		return "The view is not visible, so there is no picture of it.";
	}
	if (_window_minimised(p_view)) {
		return "The window is minimised, so it draws no picture.";
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (last_tick_usec != 0 && now - last_tick_usec > STALL_USEC) {
		return vformat("The page has drawn no frame for %d ms (the game is stopped at a breakpoint, or stuck), so the last picture is out of date and no new one can be taken.", (int)((now - last_tick_usec) / 1000));
	}
	return String();
}

// ---- Frames ----

void CdpScreencaster::_start_sample(CdpServer &p_server, HtmlView *p_view, const Vector<CdpScreencastJob::Want> &p_wants) {
	Viewport *viewport = p_view->get_viewport();
	Ref<ViewportTexture> texture = viewport ? viewport->get_texture() : Ref<ViewportTexture>();
	if (texture.is_null()) {
		return;
	}
	Ref<CdpScreencastJob> fresh;
	fresh.instantiate();
	fresh->wants = p_wants;
	fresh->region = get_view_region(p_view);
	fresh->device_width = p_view->get_size().x;
	fresh->device_height = p_view->get_size().y;
	fresh->frames_drawn = Engine::get_singleton()->get_frames_drawn();
	job = fresh;
	samples++;
	last_sample_usec = OS::get_singleton()->get_ticks_usec();
	force = false;
	texture->get_image_async(callable_mp_static(&CdpScreencaster::_arrived).bind(Ref<RefCounted>(fresh)));
	// A readback is answered when the frame is drawn, and the editor draws only what changed: this frame is drawn though nothing did.
	Main::force_redraw();
}

void CdpScreencaster::_finish(CdpServer &p_server, CdpPage &p_page) {
	if (!job->error.is_empty()) {
		print_verbose(vformat("DevTools screencast: %s.", job->error));
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (!has_previous || previous_hash != job->hash) {
		busy_until_usec = now + BUSY_USEC;
	}
	has_previous = true;
	previous_hash = job->hash;
	Ref<CdpScreencastJob> done = job;
	p_server.for_each_session([&](CdpSession *p_session) {
		CdpScreencastState &state = p_session->get_screencast_state();
		if (!state.active || state.waiting) {
			return;
		}
		for (const CdpScreencastJob::Want &want : done->wants) {
			if (want.connection != p_session->get_connection_id()) {
				continue;
			}
			if (want.has_hash && want.last_hash == done->hash) {
				return; // Nothing changed for this client.
			}
			for (const CdpScreencastJob::Made &made : done->made) {
				if (!_same_encoding(made, want)) {
					continue;
				}
				Dictionary params;
				params["data"] = made.data;
				params["metadata"] = make_metadata(done->device_width, done->device_height);
				params["sessionId"] = ++state.frame_id;
				state.waiting = true;
				state.has_hash = true;
				state.last_hash = done->hash;
				state.last_frame_drawn = done->frames_drawn;
				state.sent_any = true;
				frames_sent++;
				bytes_sent += made.data.length();
				p_session->send_event_always("Page.screencastFrame", params);
				return;
			}
		}
	});
}

void CdpScreencaster::deliver(CdpServer &p_server, CdpPage &p_page) {
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	last_tick_usec = now; // The page's own poll ran: it is drawing (a screenshot checks).
	bool any = false;
	p_server.for_each_session([&any](CdpSession *p_session) { any = any || p_session->get_screencast_state().active; });
	if (!any) {
		release_job();
		return;
	}
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	HtmlView *view = p_page.get_view();
	const bool visible = view && view->is_inside_tree() && view->is_visible_in_tree() && !_window_minimised(view);
	p_server.for_each_session([visible](CdpSession *p_session) {
		CdpScreencastState &state = p_session->get_screencast_state();
		if (state.active && state.visible != (visible ? 1 : 0)) {
			state.visible = visible ? 1 : 0;
			Dictionary params;
			params["visible"] = visible;
			p_session->send_event_always("Page.screencastVisibilityChanged", params);
		}
	});

	if (job.is_valid()) {
		if (!job->arrived) {
			if (now - last_sample_usec > READBACK_TIMEOUT_USEC) {
				job.unref(); // The readback holds the job; it finds nobody to start it.
			}
			return;
		}
		if (!job->started) {
			job->started = true;
			job->task = pool->add_native_task(&_encode_job, job.ptr(), false, "DevTools screencast");
			return;
		}
		if (!pool->is_task_completed(job->task)) {
			return;
		}
		pool->wait_for_task_completion(job->task);
		_finish(p_server, p_page);
		job.unref();
	}

	if (!visible || get_hard_reason(view) != String() || now - last_sample_usec < MIN_INTERVAL_USEC) {
		return;
	}
	// The clients that can be sent a frame.
	const uint64_t frames_drawn = Engine::get_singleton()->get_frames_drawn();
	Vector<CdpScreencastJob::Want> wants;
	p_server.for_each_session([&](CdpSession *p_session) {
		const CdpScreencastState &state = p_session->get_screencast_state();
		if (!state.active || state.waiting || (state.sent_any && frames_drawn - state.last_frame_drawn < (uint64_t)state.every_nth)) {
			return;
		}
		CdpScreencastJob::Want want;
		want.connection = p_session->get_connection_id();
		want.png = state.png;
		want.quality = state.quality;
		want.max_width = state.max_width;
		want.max_height = state.max_height;
		want.has_hash = state.has_hash;
		want.last_hash = state.last_hash;
		wants.push_back(want);
	});
	if (wants.is_empty()) {
		return;
	}
	const Rect2i region = get_view_region(view);
	const uint64_t signature = ((uint64_t)view->get_instance_id() * 1000003u) ^ ((uint64_t)(uint32_t)region.position.x << 40) ^ ((uint64_t)(uint32_t)region.position.y << 20) ^ ((uint64_t)(uint32_t)region.size.x << 10) ^ (uint64_t)(uint32_t)region.size.y;
	const uint64_t serial = view->get_update_sample().serial;
	const bool changed = force || now < busy_until_usec || serial != last_serial || signature != last_signature || view->is_animating() || now - last_sample_usec >= HEARTBEAT_USEC;
	if (!changed) {
		return;
	}
	last_serial = serial;
	last_signature = signature;
	_start_sample(p_server, view, wants);
}

void CdpScreencaster::clients_gone() {
	last_tick_usec = 0; // The next client begins with a page that has not been polled since.
	release_job();
}

void CdpScreencaster::release_job() {
	has_previous = false;
	force = false;
	if (job.is_null()) {
		return;
	}
	if (job->started && job->task != WorkerThreadPool::INVALID_TASK_ID) {
		if (!WorkerThreadPool::get_singleton()->is_task_completed(job->task)) {
			return; // Let go of it when the worker is through with it.
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
	}
	job.unref();
}

CdpScreencaster::~CdpScreencaster() {
	if (job.is_valid() && job->started && job->task != WorkerThreadPool::INVALID_TASK_ID && WorkerThreadPool::get_singleton()) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
	}
}

// ---- The commands ----

static bool _read_int(const Dictionary &p_params, const char *p_key, int64_t p_min, int64_t p_max, int64_t &r_value, CdpResponse &r_response) {
	const Variant *v = p_params.getptr(p_key);
	if (!v) {
		return true;
	}
	int64_t value = 0;
	if (!cdp_get_int(p_params, p_key, value) || value < p_min || value > p_max) {
		r_response.fail_params(vformat("%s must be a whole number from %d to %d", p_key, p_min, p_max));
		return false;
	}
	r_value = value;
	return true;
}

static void _start_screencast(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	CdpScreencaster *screencaster = page->get_screencaster();
	if (!screencaster) {
		r_response.fail(CDP_ERROR_SERVER, "This page has no picture to cast.");
		return;
	}
	CdpScreencastState state;
	state.active = true;
	const Variant *format = p_params.getptr("format");
	if (format) {
		if (format->get_type() != Variant::STRING || (String(*format) != "jpeg" && String(*format) != "png")) {
			r_response.fail_params("format must be \"jpeg\" or \"png\"");
			return;
		}
		state.png = String(*format) == "png";
	}
	int64_t quality = 80, max_width = 0, max_height = 0, every = 1;
	if (!_read_int(p_params, "quality", 0, 100, quality, r_response) || !_read_int(p_params, "maxWidth", 0, MAX_SIDE, max_width, r_response) || !_read_int(p_params, "maxHeight", 0, MAX_SIDE, max_height, r_response) || !_read_int(p_params, "everyNthFrame", 1, 1000000, every, r_response)) {
		return;
	}
	state.quality = (int)quality;
	state.max_width = (int)max_width;
	state.max_height = (int)max_height;
	state.every_nth = (int)every;
	const String reason = screencaster->get_hard_reason(page->get_view());
	if (!reason.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, reason);
		return;
	}
	// Starting again replaces what the client asked for before, and the first frame is sent at once.
	p_session.get_screencast_state() = state;
	screencaster->request_sample();
}

static void _stop_screencast(CdpSession &p_session, const Dictionary &, CdpResponse &) {
	CdpScreencastState &state = p_session.get_screencast_state();
	state = CdpScreencastState();
	if (CdpScreencaster *screencaster = p_session.get_page()->get_screencaster()) {
		screencaster->session_closed(p_session.get_connection_id(), p_session.get_page()->get_view());
	}
}

static void _frame_ack(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	int64_t id = 0;
	if (!cdp_get_int(p_params, "sessionId", id)) {
		r_response.fail_params("sessionId must be a number");
		return;
	}
	CdpScreencastState &state = p_session.get_screencast_state();
	// Only the frame that is out releases the next: an acknowledgement of another (or when none is out) is not one.
	if (state.active && state.waiting && id == state.frame_id) {
		state.waiting = false;
		if (CdpScreencaster *screencaster = p_session.get_page()->get_screencaster()) {
			screencaster->request_sample();
		}
	}
}

static void _capture_screenshot(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	CdpScreencaster *screencaster = page->get_screencaster();
	if (!screencaster) {
		r_response.fail(CDP_ERROR_SERVER, "This page has no picture to take.");
		return;
	}
	String format = "png";
	if (p_params.has("format")) {
		const Variant *v = p_params.getptr("format");
		if (v->get_type() != Variant::STRING || (String(*v) != "png" && String(*v) != "jpeg" && String(*v) != "webp")) {
			r_response.fail_params("format must be \"jpeg\", \"png\" or \"webp\"");
			return;
		}
		format = *v;
	}
	int64_t quality = 80;
	if (!_read_int(p_params, "quality", 0, 100, quality, r_response)) {
		return;
	}
	bool has_clip = false;
	Rect2 clip;
	double clip_scale = 1.0;
	if (p_params.has("clip")) {
		const Variant *v = p_params.getptr("clip");
		double x = 0, y = 0, w = 0, h = 0, s = 0;
		if (v->get_type() != Variant::DICTIONARY) {
			r_response.fail_params("clip must be an object");
			return;
		}
		const Dictionary c = *v;
		if (!cdp_get_number(c, "x", x) || !cdp_get_number(c, "y", y) || !cdp_get_number(c, "width", w) || !cdp_get_number(c, "height", h) || !cdp_get_number(c, "scale", s) || !Math::is_finite(x) || !Math::is_finite(y) || !Math::is_finite(w) || !Math::is_finite(h) || !Math::is_finite(s)) {
			r_response.fail_params("clip needs the numbers x, y, width, height and scale");
			return;
		}
		if (w <= 0 || h <= 0 || s <= 0 || s > 16 || w > 1e5 || h > 1e5 || Math::abs(x) > 1e7 || Math::abs(y) > 1e7) {
			r_response.fail_params("clip's width, height and scale must be above zero (the scale at most 16, the size at most 100,000)");
			return;
		}
		has_clip = true;
		clip = Rect2(x, y, w, h);
		clip_scale = s;
	}
	HtmlView *view = page->get_view();
	const String reason = screencaster->get_reason(view);
	if (!reason.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, reason);
		return;
	}
	Viewport *viewport = view->get_viewport();
	Ref<ViewportTexture> texture = viewport ? viewport->get_texture() : Ref<ViewportTexture>();
	Ref<Image> image = texture.is_valid() ? texture->get_image() : Ref<Image>();
	if (image.is_null() || image->is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, "The renderer returned no picture.");
		return;
	}
	// The area of the picture: the view's, or the clip's part of it (the clip is in the view's own units, like every coordinate of the protocol).
	const Rect2i view_region = CdpScreencaster::get_view_region(view);
	const Size2 size = view->get_size();
	Rect2i region = view_region;
	if (has_clip) {
		const double sx = view_region.size.x / size.x;
		const double sy = view_region.size.y / size.y;
		const Point2i from((int)Math::floor(view_region.position.x + clip.position.x * sx), (int)Math::floor(view_region.position.y + clip.position.y * sy));
		const Point2i to((int)Math::ceil(view_region.position.x + clip.get_end().x * sx), (int)Math::ceil(view_region.position.y + clip.get_end().y * sy));
		region = Rect2i(from, to - from);
	}
	Ref<Image> picture = _cut(image, region);
	image.unref();
	if (picture.is_null() || picture->is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, "The area asked for is outside the view's picture.");
		return;
	}
	if (picture->get_format() != Image::FORMAT_RGB8) {
		picture->convert(Image::FORMAT_RGB8);
	}
	if (has_clip) {
		const int w = (int)Math::round(clip.size.x * clip_scale);
		const int h = (int)Math::round(clip.size.y * clip_scale);
		if (w < 1 || h < 1 || w > MAX_SIDE || h > MAX_SIDE) {
			r_response.fail_params(vformat("The picture would be %d x %d pixels: it can be from 1 to %d on a side.", w, h, MAX_SIDE));
			return;
		}
		if (w != picture->get_width() || h != picture->get_height()) {
			picture->resize(w, h, Image::INTERPOLATE_BILINEAR);
		}
	}
	Vector<uint8_t> bytes;
	if (format == "png") {
		bytes = picture->save_png_to_buffer();
	} else if (format == "jpeg") {
		bytes = picture->save_jpg_to_buffer(quality / 100.0f);
	} else {
		bytes = picture->save_webp_to_buffer(true, quality / 100.0f);
	}
	if (bytes.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, vformat("This build cannot encode %s.", format));
		return;
	}
	if ((int64_t)bytes.size() / 3 * 4 + 4 > MAX_FRAME_CHARS) {
		r_response.fail(CDP_ERROR_SERVER, "The picture is too big to send: ask for a clip, a smaller scale or jpeg.");
		return;
	}
	r_response.result["data"] = CryptoCore::b64_encode_str(bytes.ptr(), bytes.size());
}

void CdpScreencaster::session_closed(uint32_t p_connection, HtmlView *p_view) {
	HashMap<uint32_t, Pointer>::Iterator it = pointers.find(p_connection);
	if (!it) {
		return;
	}
	// What the client held down is let go of, and the pointer leaves the page, as the pane's mouse does when it leaves the picture.
	const bool inside = it->value.has_last;
	pointers.remove(it);
	if (inside && p_view && p_view->is_inside_tree()) {
		p_view->notification(Control::NOTIFICATION_MOUSE_EXIT);
	}
}

void cdp_register_screencast(CdpMethodTable &r_methods) {
	r_methods["Page.startScreencast"] = _start_screencast;
	r_methods["Page.stopScreencast"] = _stop_screencast;
	r_methods["Page.screencastFrameAck"] = _frame_ack;
	r_methods["Page.captureScreenshot"] = _capture_screenshot;
}

} // namespace HtmlUI
