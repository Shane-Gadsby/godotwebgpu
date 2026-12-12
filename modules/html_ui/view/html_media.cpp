/**************************************************************************/
/*  html_media.cpp                                                        */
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

#include "html_media.h"

#include "../layout/image_source.h"
#include "dotlottie.h"
#include "html_view.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/os/os.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/viewport.h"
#include "scene/resources/video_stream.h"
#include "servers/audio/audio_server.h"

namespace HtmlUI {

static const StringName &tag_video() {
	static const StringName s("video");
	return s;
}
static const StringName &tag_lottie() {
	static const StringName s("lottie");
	return s;
}
static const StringName &tag_img() {
	static const StringName s("img");
	return s;
}
static const StringName &tag_iframe() {
	static const StringName s("iframe");
	return s;
}

MediaHost::~MediaHost() {
	// The players and nested views are the view's children and go with it.
	for (const KeyValue<NodeId, Lottie *> &kv : lotties) {
		memdelete(kv.value);
	}
}

String MediaHost::_resolve(const String &p_src) const {
	const String src = p_src.strip_edges();
	if (src.is_empty() || src.begins_with("data:") || src.begins_with("http:") || src.begins_with("https:") || src.begins_with("blob:")) {
		return String();
	}
	String path = src;
	const String base = view->_document_path();
	if (!src.contains("://") && !src.begins_with("/") && !base.is_empty()) {
		path = base.get_base_dir().path_join(src).simplify_path();
	}
	// The gate runs before anything is loaded: a page may not make a video or a frame out of a file it may not read.
	if (!view->gate.allows_path(path)) {
		view->gate.warn_once("path:" + path, vformat("HtmlView: '%s' is outside the folders this page may read (html_ui/security/allowed_roots).", path));
		return String();
	}
	return path;
}

void MediaHost::_request_layout() {
	view->layout_forced = true;
	view->paint_forced = true;
	view->queue_update();
}

void MediaHost::clear() {
	for (const KeyValue<NodeId, Video> &kv : videos) {
		if (::Node *p = ObjectDB::get_instance<::Node>(kv.value.player)) {
			view->remove_child(p);
			memdelete(p);
		}
	}
	for (const KeyValue<NodeId, Frame> &kv : frames) {
		if (::Node *c = ObjectDB::get_instance<::Node>(kv.value.child)) {
			view->remove_child(c);
			memdelete(c);
		}
	}
	videos.clear();
	frames.clear();
	canvases.clear();
	for (const KeyValue<NodeId, Lottie *> &kv : lotties) {
		memdelete(kv.value);
	}
	lotties.clear();
	pending_events.clear();
}

void MediaHost::begin_sync() {
	for (KeyValue<NodeId, Video> &kv : videos) {
		kv.value.seen = false;
	}
	for (KeyValue<NodeId, Frame> &kv : frames) {
		kv.value.seen = false;
	}
	for (KeyValue<NodeId, Lottie *> &kv : lotties) {
		kv.value->seen = false;
	}
}

void MediaHost::end_sync() {
	Vector<NodeId> gone;
	for (const KeyValue<NodeId, Video> &kv : videos) {
		if (!kv.value.seen) {
			gone.push_back(kv.key);
		}
	}
	for (NodeId n : gone) {
		if (::Node *p = ObjectDB::get_instance<::Node>(videos[n].player)) {
			view->remove_child(p);
			memdelete(p);
		}
		videos.erase(n);
	}
	gone.clear();
	for (const KeyValue<NodeId, Frame> &kv : frames) {
		if (!kv.value.seen) {
			gone.push_back(kv.key);
		}
	}
	for (NodeId n : gone) {
		if (::Node *c = ObjectDB::get_instance<::Node>(frames[n].child)) {
			view->remove_child(c);
			memdelete(c);
		}
		frames.erase(n);
	}
	gone.clear();
	for (const KeyValue<NodeId, Lottie *> &kv : lotties) {
		if (!kv.value->seen) {
			gone.push_back(kv.key);
		}
	}
	for (NodeId n : gone) {
		_free_lottie(n);
	}
	if (!gone.is_empty()) {
		_request_layout(); // an <img> that stopped naming a .json file is laid out as an image again
	}
	// A canvas keeps what the script gave it only while its element lives.
	gone.clear();
	for (const KeyValue<NodeId, Canvas> &kv : canvases) {
		if (!view->dom.is_alive(kv.key) || view->dom.get(kv.key).generation != kv.value.generation) {
			gone.push_back(kv.key);
		}
	}
	for (NodeId n : gone) {
		canvases.erase(n);
	}
}

void MediaHost::sync_node(NodeId p_node) {
	const StringName &tag = view->dom.get(p_node).tag;
	if (tag == tag_video()) {
		_sync_video(p_node);
	} else if (tag == tag_iframe()) {
		_sync_frame(p_node);
	} else if (tag == tag_lottie() || tag == tag_img()) {
		_sync_lottie(p_node);
	}
}

bool MediaHost::wants_sync(NodeId p_node) const {
	const HtmlUI::Node &node = view->dom.get(p_node);
	if (node.tag == tag_video() || node.tag == tag_iframe() || node.tag == tag_lottie()) {
		return true;
	}
	if (node.tag == tag_img()) {
		const String *src = view->dom.get_attribute(p_node, StringName("src"));
		return (src && LottiePlayer::is_lottie_path(*src)) || lotties.has(p_node);
	}
	return false;
}

void MediaHost::node_changed(NodeId p_node) {
	if (!view->dom.is_alive(p_node)) {
		return;
	}
	const StringName &tag = view->dom.get(p_node).tag;
	if (tag == tag_video() || tag == tag_iframe() || tag == tag_lottie() || (tag == tag_img() && (lotties.has(p_node) || LottiePlayer::is_lottie_path(view->dom.get_attribute(p_node, StringName("src")) ? *view->dom.get_attribute(p_node, StringName("src")) : String())))) {
		view->slots_dirty = true; // the next update syncs the element again
	} else if (tag == StringName("canvas")) {
		_request_layout(); // width and height are the box's natural size
	}
}

// ---- <canvas> ----

void MediaHost::set_canvas_texture(NodeId p_node, const Ref<Texture2D> &p_texture) {
	Canvas &c = canvases[p_node];
	c.generation = view->dom.get(p_node).generation;
	c.texture = p_texture;
	c.viewport = ObjectID();
	c.image.unref();
	c.image_texture.unref();
	_request_layout();
}

Ref<Texture2D> MediaHost::get_canvas_texture(NodeId p_node) const {
	const Canvas *c = canvases.getptr(p_node);
	return c ? get_media_texture(p_node) : Ref<Texture2D>();
}

void MediaHost::set_canvas_viewport(NodeId p_node, SubViewport *p_viewport, bool p_resize_to_box) {
	Canvas &c = canvases[p_node];
	c.generation = view->dom.get(p_node).generation;
	c.texture.unref();
	c.image.unref();
	c.image_texture.unref();
	c.viewport = p_viewport ? p_viewport->get_instance_id() : ObjectID();
	c.resize_viewport = p_resize_to_box;
	_request_layout();
}

Ref<Image> MediaHost::get_canvas_image(NodeId p_node) {
	Canvas &c = canvases[p_node];
	c.generation = view->dom.get(p_node).generation;
	if (c.image.is_null()) {
		float w = 300.0f, h = 150.0f;
		const String *aw = view->dom.get_attribute(p_node, StringName("width"));
		const String *ah = view->dom.get_attribute(p_node, StringName("height"));
		if (aw && aw->to_int() > 0) {
			w = aw->to_int();
		}
		if (ah && ah->to_int() > 0) {
			h = ah->to_int();
		}
		const int max_dim = view->limits.max_image_dimension > 0 ? view->limits.max_image_dimension : 8192;
		c.image = Image::create_empty(CLAMP((int)w, 1, max_dim), CLAMP((int)h, 1, max_dim), false, Image::FORMAT_RGBA8);
		c.texture.unref();
		c.viewport = ObjectID();
		c.image_texture = ImageTexture::create_from_image(c.image);
		c.texture = c.image_texture;
		_request_layout();
	}
	return c.image;
}

void MediaHost::update_canvas(NodeId p_node) {
	Canvas *c = canvases.getptr(p_node);
	if (!c || c->image.is_null() || c->image_texture.is_null()) {
		return;
	}
	if (c->image_texture->get_size() != Vector2(c->image->get_size())) {
		c->image_texture->set_image(c->image);
	} else {
		c->image_texture->update(c->image);
	}
	view->paint_forced = true;
	view->queue_update();
}

Ref<Texture2D> MediaHost::get_media_texture(NodeId p_node) const {
	if (lotties.has(p_node)) {
		return Ref<Texture2D>(); // a Lottie is drawn at the size its box needs: get_lottie_texture()
	}
	if (const Canvas *c = canvases.getptr(p_node)) {
		if (c->viewport.is_valid()) {
			if (SubViewport *vp = ObjectDB::get_instance<SubViewport>(c->viewport)) {
				return vp->get_texture();
			}
			return Ref<Texture2D>();
		}
		return c->texture;
	}
	if (const Video *v = videos.getptr(p_node)) {
		if (const VideoStreamPlayer *p = _player(p_node)) {
			return p->get_video_texture();
		}
		(void)v;
	}
	return Ref<Texture2D>();
}

bool MediaHost::get_media_size(NodeId p_node, Vector2 &r_size) const {
	if (Lottie *const *l = lotties.getptr(p_node)) {
		if (!(*l)->player.is_loaded()) {
			return false;
		}
		r_size = (*l)->player.get_size();
		return r_size.x > 0.0f && r_size.y > 0.0f;
	}
	Ref<Texture2D> t = get_media_texture(p_node);
	if (t.is_null() || t->get_width() <= 0 || t->get_height() <= 0) {
		return false;
	}
	r_size = Vector2(t->get_width(), t->get_height());
	return true;
}

bool MediaHost::media_shows_poster(NodeId p_node) const {
	const Video *v = videos.getptr(p_node);
	if (!v) {
		return false;
	}
	if (!v->started) {
		// The poster, unless there is none and the first frame is there.
		if (view->dom.has_attribute(p_node, StringName("poster"))) {
			return true;
		}
		Ref<Texture2D> first = get_media_texture(p_node);
		return first.is_null() || first->get_width() <= 0;
	}
	Ref<Texture2D> t = get_media_texture(p_node);
	return t.is_null() || t->get_width() <= 0; // no frame decoded yet
}

// ---- <video> ----

VideoStreamPlayer *MediaHost::_player(NodeId p_node) const {
	const Video *v = videos.getptr(p_node);
	return v ? ObjectDB::get_instance<VideoStreamPlayer>(v->player) : nullptr;
}

Ref<VideoStream> MediaHost::_load_video_stream(const String &p_src, bool p_warn) {
	Ref<VideoStream> stream;
	const String path = _resolve(p_src);
	if (!path.is_empty() && ResourceLoader::exists(path)) {
		stream = ResourceLoader::load(path, "VideoStream");
		if (stream.is_null() && p_warn) {
			WARN_PRINT(vformat("HtmlView: <video src='%s' is not a video the engine can play (Godot plays Ogg Theora, .ogv).", p_src));
		}
	}
	return stream;
}

String MediaHost::video_get_current_src(NodeId p_node) const {
	const Video *v = videos.getptr(p_node);
	return v ? v->current_src : String();
}

void MediaHost::_sync_video(NodeId p_node) {
	const Dom &dom = view->dom;
	Video &v = videos[p_node];
	const uint32_t gen = dom.get(p_node).generation;
	if (v.generation != gen) {
		if (::Node *old = ObjectDB::get_instance<::Node>(v.player)) {
			view->remove_child(old);
			memdelete(old);
		}
		v = Video();
		v.generation = gen;
	}
	v.seen = true;
	VideoStreamPlayer *p = ObjectDB::get_instance<VideoStreamPlayer>(v.player);
	if (!p && !AudioServer::get_singleton()) {
		view->gate.warn_once("video_no_audio", "HtmlView: <video> needs the audio server (a player is made once there is one).");
		return;
	}
	if (!p) {
		p = memnew(VideoStreamPlayer);
		p->set_visible(false); // its frames are painted by the page, like an image
		p->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		p->set_preserve_pitch(v.preserves_pitch); // as Chrome's preservesPitch default
		view->add_child(p, false, ::Node::INTERNAL_MODE_BACK);
		v.player = p->get_instance_id();
	}
	p->set_bus(view->get_ui_sound_bus());
	p->set_loop(dom.has_attribute(p_node, StringName("loop")));
	const String *src = dom.get_attribute(p_node, StringName("src"));
	String want = src ? *src : String();
	Ref<VideoStream> stream;
	bool loaded = false;
	if (src) {
		v.from_source = false;
		v.source_sig = String();
	} else {
		// No src: the <source> children are tried in order (HTML's resource selection), once. What was chosen stays chosen, as in Chrome,
		// until nothing was playable and the sources change.
		Vector<String> urls;
		select_video_sources(dom, p_node, &view->last_env, urls);
		const String sig = String("\n").join(urls);
		if (v.from_source && !v.src.is_empty()) {
			want = v.src;
		} else if (sig != v.source_sig) {
			v.source_sig = sig;
			for (const String &url : urls) {
				stream = _load_video_stream(url, false);
				if (stream.is_valid()) {
					want = url;
					loaded = true;
					break;
				}
			}
			v.from_source = loaded;
			if (!loaded && !urls.is_empty()) {
				WARN_PRINT(vformat("HtmlView: none of the <source> files of a <video> could be played (%s).", String(", ").join(urls)));
			}
		} else {
			want = v.src;
		}
	}
	if (want != v.src) {
		v.src = want;
		v.started = false;
		v.ended = false;
		p->stop();
		if (!loaded) {
			stream = _load_video_stream(want, true);
		}
		v.current_src = stream.is_valid() ? want : String();
		p->set_stream(stream);
		v.muted = dom.has_attribute(p_node, StringName("muted"));
		p->set_volume(v.muted ? 0.0f : v.volume);
		if (stream.is_valid() && dom.has_attribute(p_node, StringName("autoplay"))) {
			video_play(p_node);
		} else if (stream.is_valid()) {
			// The first frame is what a video with no poster shows before it plays: the player decodes only while it plays, so it plays,
			// paused, at 0. `started` stays false (a poster still comes first).
			p->play();
			p->set_paused(true);
			p->set_stream_position(0.0);
		}
		_request_layout();
	}
}

void MediaHost::video_play(NodeId p_node) {
	if (Lottie **l = lotties.getptr(p_node)) {
		if (!(*l)->player.is_loaded()) {
			(*l)->play_requested = !(*l)->failed;
		} else if ((*l)->player.play()) {
			lottie_dispatch(p_node, StringName("play"));
		}
		return;
	}
	VideoStreamPlayer *p = _player(p_node);
	if (!p || p->get_stream().is_null()) {
		return;
	}
	Video &v = videos[p_node];
	if (p->is_playing() && p->is_paused()) {
		p->set_paused(false);
	} else if (!p->is_playing()) {
		p->play();
	}
	v.started = true;
	v.ended = false;
	v.last_playing = true;
	_request_layout();
	view->dispatch_event(view->_new_event("play", p_node, false, false), p_node);
}

void MediaHost::video_pause(NodeId p_node) {
	if (Lottie **l = lotties.getptr(p_node)) {
		(*l)->play_requested = false;
		if ((*l)->player.pause()) {
			lottie_dispatch(p_node, StringName("pause"));
		}
		return;
	}
	VideoStreamPlayer *p = _player(p_node);
	if (!p || !p->is_playing() || p->is_paused()) {
		return;
	}
	p->set_paused(true);
	view->dispatch_event(view->_new_event("pause", p_node, false, false), p_node);
}

bool MediaHost::video_is_paused(NodeId p_node) const {
	if (Lottie *const *l = lotties.getptr(p_node)) {
		return !(*l)->player.is_playing();
	}
	const VideoStreamPlayer *p = _player(p_node);
	return !p || !p->is_playing() || p->is_paused();
}

bool MediaHost::video_has_ended(NodeId p_node) const {
	if (Lottie *const *l = lotties.getptr(p_node)) {
		return (*l)->player.has_ended();
	}
	const Video *v = videos.getptr(p_node);
	return v && v->ended;
}

double MediaHost::video_get_time(NodeId p_node) const {
	if (Lottie *const *l = lotties.getptr(p_node)) {
		return (*l)->player.get_time();
	}
	const VideoStreamPlayer *p = _player(p_node);
	return p ? p->get_stream_position() : 0.0;
}

void MediaHost::video_set_time(NodeId p_node, double p_seconds) {
	if (Lottie **l = lotties.getptr(p_node)) {
		(*l)->player.set_time(p_seconds);
		lottie_refresh(p_node);
		return;
	}
	VideoStreamPlayer *p = _player(p_node);
	if (p && p->get_stream().is_valid()) {
		Video &v = videos[p_node];
		if (!p->is_playing()) {
			// A seek before the first play shows the frame it lands on instead of the poster: the player decodes only while it plays,
			// so it plays, paused.
			p->play();
			p->set_paused(true);
			v.started = true;
			_request_layout();
		}
		p->set_stream_position(MAX(0.0, p_seconds));
		v.ended = false;
		v.last_timeupdate = p->get_stream_position();
		view->dispatch_event(view->_new_event("seeked", p_node, false, false), p_node);
		view->dispatch_event(view->_new_event("timeupdate", p_node, false, false), p_node);
	}
}

double MediaHost::video_get_duration(NodeId p_node) const {
	if (Lottie *const *l = lotties.getptr(p_node)) {
		return (*l)->player.get_duration();
	}
	const VideoStreamPlayer *p = _player(p_node);
	return p && p->get_stream().is_valid() ? p->get_stream_length() : 0.0;
}

void MediaHost::video_set_muted(NodeId p_node, bool p_muted) {
	VideoStreamPlayer *p = _player(p_node);
	Video *v = videos.getptr(p_node);
	if (!p || !v || v->muted == p_muted) {
		return;
	}
	v->muted = p_muted;
	p->set_volume(p_muted ? 0.0f : v->volume);
	view->dispatch_event(view->_new_event("volumechange", p_node, false, false), p_node);
}

bool MediaHost::video_is_muted(NodeId p_node) const {
	const Video *v = videos.getptr(p_node);
	return !v || v->muted;
}

void MediaHost::video_set_volume(NodeId p_node, float p_volume) {
	VideoStreamPlayer *p = _player(p_node);
	Video *v = videos.getptr(p_node);
	if (!p || !v) {
		return;
	}
	const float volume = CLAMP(p_volume, 0.0f, 1.0f);
	if (volume == v->volume) {
		return;
	}
	v->volume = volume;
	p->set_volume(v->muted ? 0.0f : volume);
	view->dispatch_event(view->_new_event("volumechange", p_node, false, false), p_node);
}

float MediaHost::video_get_volume(NodeId p_node) const {
	const Video *v = videos.getptr(p_node);
	return v ? v->volume : 0.0f;
}

void MediaHost::video_set_rate(NodeId p_node, double p_rate) {
	VideoStreamPlayer *p = _player(p_node);
	Video *v = videos.getptr(p_node);
	if (!p || !v || !(p_rate >= 0.0) || p_rate > 16.0 || v->rate == p_rate) {
		return;
	}
	v->rate = p_rate;
	p->set_speed_scale((float)p_rate);
	view->dispatch_event(view->_new_event("ratechange", p_node, false, false), p_node);
}

void MediaHost::video_set_preserves_pitch(NodeId p_node, bool p_preserves) {
	Video *v = videos.getptr(p_node);
	if (!v) {
		return;
	}
	v->preserves_pitch = p_preserves;
	if (VideoStreamPlayer *p = _player(p_node)) {
		p->set_preserve_pitch(p_preserves);
	}
}

bool MediaHost::video_get_preserves_pitch(NodeId p_node) const {
	const Video *v = videos.getptr(p_node);
	return v ? v->preserves_pitch : true;
}

double MediaHost::video_get_rate(NodeId p_node) const {
	const Video *v = videos.getptr(p_node);
	return v ? v->rate : 1.0;
}

void MediaHost::poll() {
	Vector<NodeId> ended, updated;
	const double now = OS::get_singleton()->get_ticks_msec() / 1000.0;
	for (KeyValue<NodeId, Video> &kv : videos) {
		VideoStreamPlayer *p = ObjectDB::get_instance<VideoStreamPlayer>(kv.value.player);
		if (!p) {
			continue;
		}
		Vector2 size;
		get_media_size(kv.key, size);
		const bool playing = p->is_playing();
		if (size != kv.value.last_size) {
			kv.value.last_size = size;
			_request_layout(); // the box is as big as the frame, and the poster gives way to it
		}
		if (kv.value.last_playing && !playing && kv.value.started && !kv.value.ended && !p->is_paused()) {
			kv.value.ended = true;
			ended.push_back(kv.key);
		}
		kv.value.last_playing = playing;
		// `timeupdate` four times a second while the position moves (HTML Standard: at least every 250 ms).
		if (playing && !p->is_paused() && now - kv.value.timeupdate_clock >= 0.25) {
			const double position = p->get_stream_position();
			if (position != kv.value.last_timeupdate) {
				kv.value.timeupdate_clock = now;
				kv.value.last_timeupdate = position;
				updated.push_back(kv.key);
			}
		}
	}
	for (NodeId n : updated) {
		if (view->dom.is_alive(n)) {
			view->dispatch_event(view->_new_event("timeupdate", n, false, false), n);
		}
	}
	for (NodeId n : ended) {
		if (view->dom.is_alive(n)) {
			view->dispatch_event(view->_new_event("ended", n, false, false), n);
		}
	}
}

// ---- <lottie> and <img src=x.json> ----

bool MediaHost::is_lottie(NodeId p_node) const {
	return lotties.has(p_node);
}

LottiePlayer *MediaHost::get_lottie(NodeId p_node) const {
	Lottie *const *l = lotties.getptr(p_node);
	return l ? &(*l)->player : nullptr;
}

Ref<Texture2D> MediaHost::get_lottie_texture(NodeId p_node, const Vector2i &p_px_size) const {
	Lottie *const *l = lotties.getptr(p_node);
	return l ? (*l)->player.get_texture(p_px_size) : Ref<Texture2D>();
}

void MediaHost::_free_lottie(NodeId p_node) {
	if (Lottie **l = lotties.getptr(p_node)) {
		memdelete(*l);
		lotties.erase(p_node);
	}
}

void MediaHost::_queue_event(NodeId p_node, const StringName &p_name) {
	PendingEvent e;
	e.node = p_node;
	e.generation = view->dom.get(p_node).generation;
	e.name = p_name;
	pending_events.push_back(e);
}

void MediaHost::lottie_dispatch(NodeId p_node, const StringName &p_event) {
	if (view->dom.is_alive(p_node)) {
		view->dispatch_event(view->_new_event(p_event, p_node, false, false), p_node);
	}
}

void MediaHost::lottie_refresh(NodeId p_node) {
	Lottie **l = lotties.getptr(p_node);
	if (l && (*l)->player.render_current()) {
		view->emit_signal(SNAME("painted"));
	}
}

void MediaHost::_sync_lottie(NodeId p_node) {
	const Dom &dom = view->dom;
	const uint32_t gen = dom.get(p_node).generation;
	Lottie *&slot = lotties[p_node];
	if (slot && slot->generation != gen) {
		memdelete(slot);
		slot = nullptr;
	}
	if (!slot) {
		slot = memnew(Lottie);
		slot->generation = gen;
	}
	Lottie &l = *slot;
	l.seen = true;
	// An <img> of a Lottie file plays and loops by itself, like an animated GIF; <lottie> waits for autoplay or play().
	const bool image = dom.get(p_node).tag == tag_img();

	const String *src_attr = dom.get_attribute(p_node, StringName("src"));
	const String want = src_attr ? src_attr->strip_edges() : String();
	if (!l.requested || want != l.src) {
		l.requested = true;
		l.src = want;
		l.failed = false;
		l.attrs_applied = false;
		l.segment_key = String();
		l.info = DotLottie::Info();
		l.theme_key = String();
		const bool was_playing = l.player.is_playing();
		l.player.unload();
		Error err = ERR_FILE_NOT_FOUND;
		if (!want.is_empty()) {
			const String path = _resolve(want);
			if (!path.is_empty() && view->gate.count_image(path)) {
				if (FileAccess::exists(path)) {
					Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
					const int64_t size = file.is_valid() ? (int64_t)file->get_length() : 0;
					if (file.is_null()) {
						err = ERR_FILE_CANT_OPEN;
					} else if (size > MAX_FILE_BYTES) {
						view->gate.warn_once("lottie_size:" + path, vformat("HtmlView: '%s' is over %d MB, too big to be a Lottie animation the page may play.", path, MAX_FILE_BYTES / (1024 * 1024)));
						err = ERR_INVALID_DATA;
					} else {
						Vector<uint8_t> bytes = file->get_buffer(size);
						if (DotLottie::is_zip(bytes.ptr(), bytes.size())) {
							Vector<uint8_t> json;
							const Error zip_err = DotLottie::read(path, json, &l.info);
							if (zip_err == ERR_UNAVAILABLE) {
								view->gate.warn_once("lottie_zip", "HtmlView: this build has no zip module, so a dotLottie (.lottie) file cannot be read.");
							}
							bytes = json; // empty when it could not be read: ThorVG then refuses it
						}
						const int max_dim = view->limits.max_image_dimension > 0 ? view->limits.max_image_dimension : 8192;
						err = l.player.load(bytes.ptr(), bytes.size(), max_dim);
						if (err == ERR_UNAVAILABLE) {
							view->gate.warn_once("lottie_unavailable", "HtmlView: this build has no Lottie support (built with lottie=no), <lottie> stays empty.");
						} else if (err == ERR_PARSE_ERROR) {
							view->gate.warn_once("lottie_parse:" + path, vformat("HtmlView: '%s' is not a Lottie animation ThorVG can read.", path));
						} else if (err == ERR_INVALID_PARAMETER) {
							view->gate.warn_once("lottie_dim:" + path, vformat("HtmlView: Lottie animation '%s' is over max_image_dimension (%d); it is not drawn.", path, max_dim));
						}
					}
				}
			}
		}
		if (err == OK) {
			if (image || dom.has_attribute(p_node, StringName("autoplay")) || was_playing || (l.info.has_autoplay && l.info.autoplay)) {
				l.play_requested = true;
			}
			_queue_event(p_node, StringName("load"));
		} else {
			l.failed = true;
			l.play_requested = false;
			if (!want.is_empty()) {
				_queue_event(p_node, StringName("error"));
			}
		}
		_request_layout();
	}
	if (!l.player.is_loaded()) {
		return;
	}

	// The attributes that steer the clock; each is applied when it changes (or after a load), so a script that set the speed,
	// the segment or the time in between is not overridden by every sync.
	const String *speed_attr = dom.get_attribute(p_node, StringName("speed"));
	const String speed_text = speed_attr ? speed_attr->strip_edges() : String();
	if (!l.attrs_applied || speed_text != l.speed_attr) {
		l.speed_attr = speed_text;
		// A dotLottie's manifest gives the speed an element that names none; the attribute wins.
		const float manifest_speed = l.info.has_speed ? l.info.speed : 1.0f;
		l.player.set_speed(speed_text.is_empty() || !speed_text.is_valid_float() ? manifest_speed : speed_text.to_float());
	}
	l.player.set_loop(image || dom.has_attribute(p_node, StringName("loop")) || (l.info.has_loop && l.info.loop));
	// The theme of a dotLottie: the attribute's id, else the manifest's initial one, else the file's own values ("none" asks for those).
	const String *theme_attr = dom.get_attribute(p_node, StringName("theme"));
	String theme = theme_attr ? theme_attr->strip_edges() : String();
	if (theme.is_empty()) {
		theme = l.info.initial_theme;
	}
	if (!l.attrs_applied || theme != l.theme_key) {
		l.theme_key = theme;
		const String *slots = (theme.is_empty() || theme == "none") ? nullptr : l.info.themes.getptr(theme);
		if (!theme.is_empty() && theme != "none" && !slots) {
			view->gate.warn_once("lottie_theme:" + theme, vformat("HtmlView: the Lottie animation has no theme '%s'.", theme));
		}
		if ((slots || l.attrs_applied) && !l.player.set_slots(slots ? *slots : String()) && slots && !slots->is_empty()) {
			view->gate.warn_once("lottie_slots:" + theme, vformat("HtmlView: theme '%s' names no slot this Lottie animation has.", theme));
		}
	}
	const String *marker_attr = dom.get_attribute(p_node, StringName("marker"));
	const String *segment_attr = dom.get_attribute(p_node, StringName("segment"));
	const String marker = marker_attr ? marker_attr->strip_edges() : String();
	const String segment = segment_attr ? segment_attr->strip_edges() : String();
	const String key = marker + "|" + segment;
	if (!l.attrs_applied || key != l.segment_key) {
		const bool had = !l.segment_key.is_empty() && l.segment_key != "|";
		l.segment_key = key;
		if (!marker.is_empty()) {
			if (!l.player.set_marker(marker)) {
				view->gate.warn_once("lottie_marker:" + marker, vformat("HtmlView: the Lottie animation has no marker '%s'.", marker));
			}
		} else if (!segment.is_empty()) {
			const Vector<String> parts = segment.replace(",", " ").split(" ", false);
			if (parts.size() == 2 && parts[0].is_valid_float() && parts[1].is_valid_float()) {
				l.player.set_segment(parts[0].to_float(), parts[1].to_float());
			} else {
				view->gate.warn_once("lottie_segment:" + segment, vformat("HtmlView: segment=\"%s\" is not two frame numbers (\"begin end\").", segment));
			}
		} else if (had) {
			l.player.clear_segment();
		}
	}
	l.attrs_applied = true;
	if (l.play_requested) {
		l.play_requested = false;
		if (l.player.play()) {
			_queue_event(p_node, StringName("play"));
		}
	}
}

// Whether the animation's box is on the screen or within half a view of it (so a scroll does not show a stale picture for a frame).
bool MediaHost::_lottie_on_screen(NodeId p_node) const {
	const BoxId *box = view->layout_tree.node_to_box.getptr(p_node);
	if (!box) {
		return false; // no box (display: none, or not laid out yet): nothing shows it
	}
	return view->_cv_on_screen(*box, view->get_size() * 0.5f);
}

void MediaHost::tick(double p_delta) {
	if (!pending_events.is_empty()) {
		const Vector<PendingEvent> events = pending_events;
		pending_events.clear();
		for (const PendingEvent &e : events) {
			if (view->dom.is_alive(e.node) && view->dom.get(e.node).generation == e.generation) {
				lottie_dispatch(e.node, e.name);
			}
		}
	}
	if (lotties.is_empty() || (view->is_inside_tree() && !view->is_visible_in_tree())) {
		return;
	}
	bool drawn = false;
	Vector<PendingEvent> now;
	for (KeyValue<NodeId, Lottie *> &kv : lotties) {
		LottiePlayer &p = kv.value->player;
		if (!p.is_loaded()) {
			continue;
		}
		const LottiePlayer::Tick t = p.advance(p_delta);
		// The clock runs whatever is shown, but a frame is rasterised only while the box is (nearly) on screen: scrolled away, behind
		// a scroll container's clip or display: none it costs nothing, and the frame it should be on is drawn the first tick it is back.
		if (_lottie_on_screen(kv.key)) {
			drawn = p.render_current() || drawn;
		}
		PendingEvent e;
		e.node = kv.key;
		if (t.looped) {
			e.name = StringName("loop");
			now.push_back(e);
		}
		if (t.ended) {
			e.name = StringName("ended");
			now.push_back(e);
		}
	}
	if (drawn) {
		view->emit_signal(SNAME("painted")); // a world-space page draws again for a texture that changed under it
	}
	for (const PendingEvent &e : now) {
		lottie_dispatch(e.node, e.name);
	}
}

// ---- <iframe> ----

HtmlView *MediaHost::get_frame_view(NodeId p_node) const {
	const Frame *f = frames.getptr(p_node);
	return f ? ObjectDB::get_instance<HtmlView>(f->child) : nullptr;
}

void MediaHost::_sync_frame(NodeId p_node) {
	const Dom &dom = view->dom;
	Frame &f = frames[p_node];
	const uint32_t gen = dom.get(p_node).generation;
	if (f.generation != gen) {
		if (::Node *old = ObjectDB::get_instance<::Node>(f.child)) {
			view->remove_child(old);
			memdelete(old);
		}
		f = Frame();
		f.generation = gen;
	}
	f.seen = true;
	if (view->iframe_depth >= view->limits.max_iframe_depth) {
		view->gate.warn_once("iframe_depth", "HtmlView: <iframe> nested deeper than html_ui/limits/max_iframe_depth stays empty.");
		return;
	}
	const String *src_attr = dom.get_attribute(p_node, StringName("src"));
	const String *doc_attr = dom.get_attribute(p_node, StringName("srcdoc"));
	const String *sandbox_attr = dom.get_attribute(p_node, StringName("sandbox"));
	const String src = src_attr ? *src_attr : String();
	const String srcdoc = doc_attr ? *doc_attr : String();
	const String sandbox = sandbox_attr ? "1" + *sandbox_attr : String();
	HtmlView *child = ObjectDB::get_instance<HtmlView>(f.child);
	const bool changed = src != f.src || srcdoc != f.srcdoc || sandbox != f.sandbox || !child;
	if (changed) {
		if (!child) {
			child = memnew(HtmlView);
			child->iframe_depth = view->iframe_depth + 1;
			child->set_content_minimum_size(false); // the frame is exactly the box the page gives it, whatever its document wants
			view->add_child(child, false, ::Node::INTERNAL_MODE_BACK);
			f.child = child->get_instance_id();
		}
		f.src = src;
		f.srcdoc = srcdoc;
		f.sandbox = sandbox;
		// The frame reads what its parent may, and `sandbox` takes away what the attribute's tokens do not give back: without
		// allow-same-origin it may read only the folder of its own document, without allow-scripts its handlers stay off.
		child->limits = view->limits;
		String path;
		if (!src.is_empty() && srcdoc.is_empty()) {
			path = _resolve(src);
		}
		if (sandbox_attr) {
			const Vector<String> tokens = sandbox_attr->to_lower().split(" ", false);
			child->limits.sandbox = true;
			if (!tokens.has("allow-same-origin")) {
				child->limits.allowed_roots.clear();
				if (!path.is_empty()) {
					child->limits.allowed_roots.push_back(ResourceGate::normalise_root(path.get_base_dir()));
				}
			}
			child->set_script_handlers_enabled(tokens.has("allow-scripts"));
		} else {
			child->set_script_handlers_enabled(view->get_script_handlers_enabled());
		}
		child->_limits_changed();
		if (!srcdoc.is_empty()) {
			child->load_html_string(srcdoc, view->_document_path());
		} else if (!path.is_empty()) {
			Ref<HtmlDocument> doc = ResourceLoader::exists(path) ? Ref<HtmlDocument>(ResourceLoader::load(path, "HtmlDocument")) : Ref<HtmlDocument>();
			if (doc.is_valid()) {
				child->set_document(doc);
			} else if (FileAccess::exists(path)) {
				child->load_html_string(FileAccess::get_file_as_string(path), path);
			} else {
				WARN_PRINT(vformat("HtmlView: <iframe src='%s': no such document.", src));
			}
		} else {
			child->load_html_string("", String());
		}
	}
	// Where the box is.
	HashMap<NodeId, BoxId>::Iterator it = view->layout_tree.node_to_box.find(p_node);
	if (!it) {
		child->hide();
		return;
	}
	const Box &b = view->layout_tree.boxes[it->value];
	const Rect2 content = b.content_rect();
	child->set_position(content.position - view->_scroll_of_ancestors(it->value));
	child->set_size(content.size);
	child->set_visible(content.size.x > 0.0f && content.size.y > 0.0f);
}

} // namespace HtmlUI
