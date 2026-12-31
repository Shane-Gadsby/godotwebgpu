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
#include "html_event.h"
#include "html_view.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/gui/subviewport_container.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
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
	if (src.is_empty() || src.begins_with("data:") || HtmlUI::is_web_address(src) || src.begins_with("blob:")) {
		return String();
	}
	String path = src;
	const String base = view->_document_path();
	if (!src.contains("://") && !src.begins_with("/") && !base.is_empty()) {
		path = base.get_base_dir().path_join(src).simplify_path();
	}
	// The gate runs before anything is loaded: a page may not make a video or a frame out of a file it may not read.
	if (!view->gate.allows_path(path)) {
		view->gate.warn_once("path:" + path, vformat("HtmlView: '%s' is outside the folders this page may read (html_ui/security/allowed_roots). Move the file into an allowed folder, or add its folder to that setting.", path));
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

// Each sync pass of a view starts a batch: a Lottie file looked at on disk in a batch is not looked at again in it (task 739).
static uint64_t lottie_sync_batch = 1;

void MediaHost::begin_sync() {
	lottie_sync_batch++;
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
		const String *src = view->dom.get_attribute(p_node, SNAME("src"));
		return (src && LottiePlayer::is_lottie_path(*src)) || lotties.has(p_node);
	}
	return false;
}

void MediaHost::node_changed(NodeId p_node) {
	if (!view->dom.is_alive(p_node)) {
		return;
	}
	static const StringName src_name("src"), canvas_tag("canvas");
	const StringName &tag = view->dom.get(p_node).tag;
	bool media = tag == tag_video() || tag == tag_iframe() || tag == tag_lottie();
	if (!media && tag == tag_img()) {
		const String *src = view->dom.get_attribute(p_node, src_name);
		media = lotties.has(p_node) || (src && LottiePlayer::is_lottie_path(*src));
	}
	if (media) {
		view->slots_dirty = true; // the next update syncs the element again
	} else if (tag == canvas_tag) {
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

void MediaHost::set_canvas_viewport(NodeId p_node, SubViewport *p_viewport, bool p_resize_to_box, const Vector2i &p_max_size) {
	Canvas &c = canvases[p_node];
	c.generation = view->dom.get(p_node).generation;
	c.texture.unref();
	c.image.unref();
	c.image_texture.unref();
	c.viewport = p_viewport ? p_viewport->get_instance_id() : ObjectID();
	c.resize_viewport = p_resize_to_box;
	c.viewport_max = p_max_size;
	if (p_viewport && !listed) {
		listed = true;
		viewport_views.push_back(view->get_instance_id());
	}
	if (p_viewport && p_resize_to_box) {
		c.claim = ++claim_serial;
		// A viewport still at the size a canvas gave it keeps the natural size it had before: the box of a canvas with no width and
		// height must not grow each time the viewport is given again.
		const Vector2i size = p_viewport->get_size();
		const Vector4i meta = p_viewport->get_meta(SNAME("_html_canvas_size"), Vector4i());
		c.viewport_natural = Vector2i(meta.z, meta.w) == size ? Vector2i(meta.x, meta.y) : size;
		p_viewport->set_meta(SNAME("_html_canvas_size"), Vector4i(c.viewport_natural.x, c.viewport_natural.y, size.x, size.y));
		SceneTree *tree = SceneTree::get_singleton();
		if (tree && !tree->is_connected(SNAME("process_frame"), callable_mp_static(&MediaHost::_poll_canvas_viewports))) {
			tree->connect(SNAME("process_frame"), callable_mp_static(&MediaHost::_poll_canvas_viewports));
		}
	}
	_request_layout();
}

LocalVector<ObjectID> MediaHost::viewport_views;
uint64_t MediaHost::claim_serial = 0;

bool MediaHost::media_fills_box(NodeId p_node) const {
	const Canvas *c = canvases.getptr(p_node);
	return c && c->resize_viewport && c->viewport.is_valid();
}

bool MediaHost::_claims(uint64_t p_claim, ObjectID p_viewport) const {
	for (const KeyValue<NodeId, Canvas> &kv : canvases) {
		if (kv.value.resize_viewport && kv.value.viewport == p_viewport && kv.value.claim > p_claim && view->dom.is_alive(kv.key) && view->dom.get(kv.key).generation == kv.value.generation) {
			return true;
		}
	}
	return false;
}

void MediaHost::_poll_canvas_viewports() {
	LocalVector<ObjectID> views; // a copy: a size_changed handler may change the list
	for (const ObjectID &id : viewport_views) {
		views.push_back(id);
	}
	for (const ObjectID &id : views) {
		if (HtmlView *v = ObjectDB::get_instance<HtmlView>(id)) {
			v->media.sync_canvas_viewports();
		}
	}
	// Forget the views that are gone or have no viewport left, and stop polling when none is resized.
	bool resizing = false;
	for (int i = (int)viewport_views.size() - 1; i >= 0; i--) {
		HtmlView *v = ObjectDB::get_instance<HtmlView>(viewport_views[i]);
		bool shows = false;
		if (v) {
			for (const KeyValue<NodeId, Canvas> &kv : v->media.canvases) {
				if (ObjectDB::get_instance(kv.value.viewport)) {
					shows = true;
					resizing = resizing || kv.value.resize_viewport;
				}
			}
			v->media.listed = shows;
		}
		if (!shows) {
			viewport_views.remove_at_unordered(i);
		}
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (!resizing && tree && tree->is_connected(SNAME("process_frame"), callable_mp_static(&MediaHost::_poll_canvas_viewports))) {
		tree->disconnect(SNAME("process_frame"), callable_mp_static(&MediaHost::_poll_canvas_viewports));
	}
}

void MediaHost::sync_canvas_viewports() {
	if (!view->is_inside_tree() || !view->is_visible_in_tree()) {
		return; // a hidden page keeps the last size
	}
	LocalVector<NodeId> resized;
	for (const KeyValue<NodeId, Canvas> &kv : canvases) {
		if (kv.value.resize_viewport && kv.value.viewport.is_valid()) {
			resized.push_back(kv.key);
		}
	}
	const ObjectID self = view->get_instance_id();
	for (NodeId n : resized) {
		if (!ObjectDB::get_instance(self)) {
			return; // a size_changed handler freed the view
		}
		_sync_canvas_viewport(n);
	}
}

void MediaHost::_sync_canvas_viewport(NodeId p_node) {
	const Canvas *c = canvases.getptr(p_node);
	if (!c || !c->resize_viewport || !view->dom.is_alive(p_node) || view->dom.get(p_node).generation != c->generation) {
		return;
	}
	const ObjectID id = c->viewport;
	SubViewport *vp = ObjectDB::get_instance<SubViewport>(id);
	// (A viewport the view is drawn in would grow with it for ever.)
	if (!vp || vp == view->get_viewport() || vp->is_ancestor_of(view)) {
		return;
	}
	const SubViewportContainer *container = Object::cast_to<SubViewportContainer>(vp->get_parent());
	if (container && container->is_stretch_enabled()) {
		return; // the container sizes it
	}
	for (const ObjectID &other : viewport_views) {
		const HtmlView *v = ObjectDB::get_instance<HtmlView>(other);
		if (v && v->media._claims(c->claim, id)) {
			return; // a canvas given the viewport later resizes it
		}
	}
	NodeBoxMap::ConstIterator it = view->layout_tree.node_to_box.find(p_node);
	if (!it || it->value >= view->layout_tree.boxes.size() || view->layout_tree.boxes[it->value].node != p_node) {
		return; // no box: keep the last size
	}
	const Size2 scale = (view->get_viewport()->get_final_transform() * view->get_global_transform_with_canvas()).get_scale().abs();
	Size2 px = view->layout_tree.boxes[it->value].content_rect().size * scale;
	if (px.x <= 0.0f || px.y <= 0.0f) {
		return;
	}
	real_t fit = 1.0f;
	if (c->viewport_max.x > 0) {
		fit = MIN(fit, c->viewport_max.x / px.x);
	}
	if (c->viewport_max.y > 0) {
		fit = MIN(fit, c->viewport_max.y / px.y);
	}
	px *= fit;
	const Vector2i size(MAX(1, (int)Math::round(px.x)), MAX(1, (int)Math::round(px.y)));
	const Vector2i before = vp->get_size();
	if (before == size) {
		return;
	}
	const Vector2i natural = c->viewport_natural;
	vp->set_size(size); // (`c` is not used past this: size_changed runs the game's code)
	vp = ObjectDB::get_instance<SubViewport>(id);
	if (!vp || vp->get_size() == before) {
		return;
	}
	vp->set_meta(SNAME("_html_canvas_size"), Vector4i(natural.x, natural.y, vp->get_size().x, vp->get_size().y));
	// The display list holds the texture's size: every page showing this viewport paints again.
	for (const ObjectID &other : viewport_views) {
		HtmlView *v = ObjectDB::get_instance<HtmlView>(other);
		if (!v) {
			continue;
		}
		for (const KeyValue<NodeId, Canvas> &kv : v->media.canvases) {
			if (kv.value.viewport == id) {
				v->paint_forced = true;
				if (!kv.value.resize_viewport) {
					v->media._request_layout(); // its natural size is the viewport's
				}
				v->queue_update();
			}
		}
	}
}

Ref<Image> MediaHost::get_canvas_image(NodeId p_node) {
	Canvas &c = canvases[p_node];
	c.generation = view->dom.get(p_node).generation;
	if (c.image.is_null()) {
		float w = 300.0f, h = 150.0f;
		const String *aw = view->dom.get_attribute(p_node, SNAME("width"));
		const String *ah = view->dom.get_attribute(p_node, SNAME("height"));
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
		view->paint_forced = true; // a new size: the box may take it, and the item draws another texture
		view->queue_update();
		return;
	}
	// The same size: the pixels of the texture the item already draws change in place. No display list work is needed (the builder marks the
	// item as one that is drawn "without a repaint", so what holds it is never a picture rendered once); the renderer draws the new pixels
	// on its next frame (task 711).
	c->image_texture->update(c->image);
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
	if (media_fills_box(p_node) && ObjectDB::get_instance(canvases[p_node].viewport)) {
		r_size = canvases[p_node].viewport_natural; // not the viewport's size, which follows the box
		return r_size.x > 0.0f && r_size.y > 0.0f;
	}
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
		if (view->dom.has_attribute(p_node, SNAME("poster"))) {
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

Ref<VideoStream> MediaHost::_load_video_stream(const String &p_src, bool p_warn, NodeId p_node) {
	Ref<VideoStream> stream;
	const String path = _resolve(p_src);
	if (!path.is_empty() && view->gate.is_sandboxed()) {
		// A sandboxed page gets an Ogg Theora file played as it is: ResourceLoader would load a .tres named as a video, scripts and all.
		if (view->gate.allows_file_kind(ResourceGate::FILE_VIDEO, path) && FileAccess::exists(path)) {
			Ref<VideoStream> theora = Ref<VideoStream>(Object::cast_to<VideoStream>(ClassDB::instantiate("VideoStreamTheora")));
			if (theora.is_valid()) {
				theora->set_file(path);
				stream = theora;
			}
		}
	} else if (!path.is_empty() && ResourceLoader::exists(path)) {
		stream = ResourceLoader::load(path, "VideoStream");
	}
	if (stream.is_null() && !path.is_empty() && p_warn && view->gate.allows_path(path)) {
		int line = 0, column = 0;
		view->source_place(p_node, SNAME("src"), line, column);
		if (!FileAccess::exists(path) && !ResourceLoader::exists(path)) {
			view->report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_node, vformat("<video src=\"%s\">", p_src), vformat("the file '%s' does not exist, so nothing plays.", path), "Check the path: it is relative to this page's folder.");
		} else if (!view->gate.is_sandboxed()) {
			view->report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_node, vformat("<video src=\"%s\">", p_src), "the engine cannot play this file (Godot plays Ogg Theora, .ogv), so nothing plays.", "Convert the video to Ogg Theora (.ogv).");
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
	p->set_loop(dom.has_attribute(p_node, SNAME("loop")));
	const String *src = dom.get_attribute(p_node, SNAME("src"));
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
				int line = 0, column = 0;
				view->source_place(p_node, StringName(), line, column);
				view->report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_node, "<video>", vformat("none of its <source> files could be played (%s).", String(", ").join(urls)), "Check that one of them exists and is Ogg Theora (.ogv).");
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
			stream = _load_video_stream(want, true, p_node);
		}
		v.current_src = stream.is_valid() ? want : String();
		p->set_stream(stream);
		v.muted = dom.has_attribute(p_node, SNAME("muted"));
		p->set_volume(v.muted ? 0.0f : v.volume);
		if (stream.is_valid() && dom.has_attribute(p_node, SNAME("autoplay"))) {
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
			lottie_dispatch(p_node, SNAME("play"));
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
			lottie_dispatch(p_node, SNAME("pause"));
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
	if (videos.is_empty()) {
		return;
	}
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
		if (view->dom.is_alive(n) && view->_event_wanted(SNAME("timeupdate"))) {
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

Ref<Texture2D> MediaHost::get_lottie_texture(NodeId p_node, const Vector2i &p_px_size, const Rect2 &p_draw_rect) const {
	Lottie *const *l = lotties.getptr(p_node);
	if (!l) {
		return Ref<Texture2D>();
	}
	(*l)->draw_rect = p_draw_rect;
	return (*l)->player.get_texture(p_px_size);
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

// A flag attribute that may carry a value: absent is the default (a dotLottie manifest's), present is on, and "false" (or 0, off, no) is off,
// so autoplay="false" and loop="false" turn off what the manifest turned on.
static bool _flag_attribute(const Dom &p_dom, NodeId p_node, const char *p_name, bool p_default) {
	const String *value = p_dom.get_attribute(p_node, StringName(p_name));
	if (!value) {
		return p_default;
	}
	const String v = value->strip_edges().to_lower();
	return !(v == "false" || v == "0" || v == "off" || v == "no");
}

namespace {
uint64_t lottie_file_reads = 0; // Lottie files read from disk since startup (task 719)
uint64_t lottie_file_checks = 0; // Lottie files looked at on disk, to read or to see they had not changed (task 739)

// What was read out of a Lottie file, kept for the next element that names the same path (a spinner in each of a list's rows reads and
// unzips its file once). Good while the file's modified time and length are the ones it was read at; a packed file has none and does not change.
struct LottieFile {
	uint64_t modified = 0;
	int64_t length = 0; // of the file (the modified time has a resolution of a second)
	Vector<uint8_t> bytes; // what ThorVG is given: the JSON (out of the zip, for a dotLottie)
	bool zipped = false;
	Error zip_err = OK;
	DotLottie::Info info; // of a dotLottie
	uint64_t checked = 0; // the sync batch it was last looked at (or read) in: the file is not asked about again within one
};
constexpr int64_t LOTTIE_FILES_BUDGET = 64 * 1024 * 1024;
HashMap<String, LottieFile> &lottie_files(int64_t **r_bytes) {
	static HashMap<String, LottieFile> *files = memnew((HashMap<String, LottieFile>));
	static int64_t bytes = 0;
	*r_bytes = &bytes;
	return *files;
}
} // namespace

uint64_t MediaHost::get_lottie_file_reads() {
	return lottie_file_reads;
}

uint64_t MediaHost::get_lottie_file_checks() {
	return lottie_file_checks;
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

	const String *src_attr = dom.get_attribute(p_node, SNAME("src"));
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
		if (l.machine) {
			l.machine->stop();
			memdelete(l.machine);
			l.machine = nullptr;
			l.machine_id = String();
		}
		l.machine_attr = String();
		l.player.unload();
		Error err = ERR_FILE_NOT_FOUND;
		if (!want.is_empty()) {
			const String path = _resolve(want);
			if (!path.is_empty() && view->gate.count_image(path)) {
				int64_t *kept_bytes = nullptr;
				HashMap<String, LottieFile> &files = lottie_files(&kept_bytes);
				// A file looked at in this batch (an earlier element of the page named it) is what it was a moment ago: no look at the disk
				// (exists, open, length, modified time), which costs about what reading a small file does.
				HashMap<String, LottieFile>::Iterator in_batch = files.find(path);
				const bool seen_in_batch = in_batch && in_batch->value.checked == lottie_sync_batch;
				if (seen_in_batch || FileAccess::exists(path)) {
					Vector<uint8_t> bytes;
					bool zipped = false;
					Error zip_err = OK;
					bool have_bytes = false;
					Ref<FileAccess> file;
					int64_t size = 0;
					uint64_t modified = 0;
					if (!seen_in_batch) {
						lottie_file_checks++;
						file = FileAccess::open(path, FileAccess::READ);
						size = file.is_valid() ? (int64_t)file->get_length() : 0;
						modified = FileAccess::get_modified_time(path);
					}
					if (!seen_in_batch && file.is_null()) {
						err = ERR_FILE_CANT_OPEN;
					} else if (size > MAX_FILE_BYTES) {
						view->gate.warn_once("lottie_size:" + path, vformat("HtmlView: '%s' is over %d MB, too big to be a Lottie animation the page may play.", path, MAX_FILE_BYTES / (1024 * 1024)));
						err = ERR_INVALID_DATA;
					} else {
						HashMap<String, LottieFile>::Iterator known = files.find(path);
						if (known && (seen_in_batch || (known->value.modified == modified && known->value.length == size))) {
							// Read already, by this view or another: what the file gave then is what it gives now.
							known->value.checked = lottie_sync_batch;
							bytes = known->value.bytes;
							zipped = known->value.zipped;
							zip_err = known->value.zip_err;
							if (zipped) {
								l.info = known->value.info;
							}
						} else {
							lottie_file_reads++;
							bytes = file->get_buffer(size);
							if (DotLottie::is_zip(bytes.ptr(), bytes.size())) {
								Vector<uint8_t> json;
								zip_err = DotLottie::read(path, json, &l.info);
								zipped = true;
								bytes = json; // empty when it could not be read: ThorVG then refuses it
							}
							if (known) { // (the file changed since it was kept)
								*kept_bytes -= (int64_t)known->value.bytes.size();
								files.remove(known);
							}
							if (*kept_bytes + (int64_t)bytes.size() > LOTTIE_FILES_BUDGET) {
								files.clear();
								*kept_bytes = 0;
							}
							LottieFile entry;
							entry.modified = modified;
							entry.length = size;
							entry.checked = lottie_sync_batch;
							entry.bytes = bytes;
							entry.zipped = zipped;
							entry.zip_err = zip_err;
							if (zipped) {
								entry.info = l.info;
							}
							*kept_bytes += (int64_t)bytes.size();
							files[path] = entry;
						}
						have_bytes = true;
					}
					if (have_bytes) {
						if (zip_err == ERR_UNAVAILABLE) {
							view->gate.warn_once("lottie_zip", "HtmlView: this build has no zip module, so a dotLottie (.lottie) file cannot be read.");
						}
						const HashMap<String, Vector<uint8_t>> *fonts = zipped ? &l.info.fonts : nullptr;
						const int max_dim = view->limits.max_image_dimension > 0 ? view->limits.max_image_dimension : 8192;
						err = l.player.load(bytes.ptr(), bytes.size(), max_dim, fonts);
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
		l.path = want.is_empty() ? String() : _resolve(want);
		if (err == OK) {
			if (image || _flag_attribute(dom, p_node, "autoplay", l.info.has_autoplay && l.info.autoplay) || was_playing) {
				l.play_requested = true;
			}
			_queue_event(p_node, SNAME("load"));
		} else {
			l.failed = true;
			l.play_requested = false;
			if (!want.is_empty()) {
				_queue_event(p_node, SNAME("error"));
			}
		}
		_request_layout();
	}
	if (!l.player.is_loaded()) {
		return;
	}

	// The attributes that steer the clock; each is applied when it changes (or after a load), so a script that set the speed,
	// the segment or the time in between is not overridden by every sync.
	const String *speed_attr = dom.get_attribute(p_node, SNAME("speed"));
	const String speed_text = speed_attr ? speed_attr->strip_edges() : String();
	if ((!l.attrs_applied || speed_text != l.speed_attr) && !(l.machine && l.machine->is_running())) {
		l.speed_attr = speed_text;
		// A dotLottie's manifest gives the speed an element that names none; the attribute wins.
		const float manifest_speed = l.info.has_speed ? l.info.speed : 1.0f;
		l.player.set_speed(speed_text.is_empty() || !speed_text.is_valid_float() ? manifest_speed : speed_text.to_float());
	}
	const bool machine_runs = l.machine && l.machine->is_running();
	if (!machine_runs) {
		l.player.set_loop(image || _flag_attribute(dom, p_node, "loop", l.info.has_loop && l.info.loop));
		// How a play runs: the manifest's playMode (bounce), else the attribute's; a loop count of N stops a loop after N plays.
		LottiePlayer::Mode mode = l.info.bounce ? LottiePlayer::MODE_BOUNCE : LottiePlayer::MODE_FORWARD;
		const String *mode_attr = dom.get_attribute(p_node, SNAME("mode"));
		if (mode_attr && !LottiePlayer::parse_mode(*mode_attr, mode)) {
			view->gate.warn_once("lottie_mode:" + *mode_attr, vformat("HtmlView: mode=\"%s\" is not forward, reverse, bounce or reverse-bounce.", *mode_attr));
		}
		l.player.set_mode(mode);
		const String *count_attr = dom.get_attribute(p_node, SNAME("loop-count"));
		l.player.set_loop_count(count_attr && count_attr->strip_edges().is_valid_int() ? count_attr->strip_edges().to_int() : l.info.loop_count);
	}
	// The theme of a dotLottie: the attribute's id, else the manifest's initial one, else the file's own values ("none" asks for those).
	// A state machine's SetTheme stands until the attribute (or the manifest) names another one.
	const String *theme_attr = dom.get_attribute(p_node, SNAME("theme"));
	String theme = theme_attr ? theme_attr->strip_edges() : String();
	if (theme.is_empty()) {
		theme = l.info.initial_theme;
	}
	if (theme != l.theme_attr_seen) {
		l.theme_attr_seen = theme;
		l.machine_theme_set = false;
	}
	if (l.machine_theme_set) {
		theme = l.machine_theme;
	}
	if (!l.attrs_applied || theme != l.theme_key) {
		l.theme_key = theme;
		_apply_lottie_theme(l, theme, true, false);
	}
	const String *marker_attr = dom.get_attribute(p_node, SNAME("marker"));
	const String *segment_attr = dom.get_attribute(p_node, SNAME("segment"));
	const String marker = marker_attr ? marker_attr->strip_edges() : String();
	const String segment = segment_attr ? segment_attr->strip_edges() : String();
	const String key = marker + "|" + segment;
	if ((!l.attrs_applied || key != l.segment_key) && !machine_runs) {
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

	// The state machine the `state-machine` attribute names (a dotLottie's s/<id>.json): loaded and started when the attribute
	// or the file changes, stopped when the attribute goes. One a script loaded stays until the attribute changes.
	const String *machine_attr = dom.get_attribute(p_node, SNAME("state-machine"));
	const String want_machine = machine_attr ? machine_attr->strip_edges() : String();
	if (want_machine != l.machine_attr) {
		l.machine_attr = want_machine;
		if (want_machine.is_empty()) {
			if (l.machine) {
				l.machine->stop();
				_collect_machine_events(p_node, l);
				memdelete(l.machine);
				l.machine = nullptr;
				l.machine_id = String();
			}
		} else if (!machine_load(p_node, want_machine)) {
			view->gate.warn_once("lottie_machine:" + want_machine, vformat("HtmlView: the Lottie file has no state machine '%s' it can read.", want_machine));
		} else {
			l.play_requested = false;
			machine_start(p_node);
		}
	}
	if (l.play_requested && !(l.machine && l.machine->is_running())) {
		l.play_requested = false;
		if (l.player.play()) {
			_queue_event(p_node, SNAME("play"));
		}
	}
	l.play_requested = l.play_requested && !(l.machine && l.machine->is_running());
}

// ---- A <lottie>'s state machine ----

DotLottieStateMachine *MediaHost::get_machine(NodeId p_node) const {
	Lottie *const *l = lotties.getptr(p_node);
	return l ? (*l)->machine : nullptr;
}

bool MediaHost::has_machines() const {
	for (const KeyValue<NodeId, Lottie *> &kv : lotties) {
		if (kv.value->machine && kv.value->machine->is_running()) {
			return true;
		}
	}
	return false;
}

Vector<String> MediaHost::machine_get_ids(NodeId p_node) const {
	Lottie *const *l = lotties.getptr(p_node);
	return l ? (*l)->info.state_machine_ids : Vector<String>();
}

// Another animation of the dotLottie file, for a state that names one: the player takes it, the page lays out again for its size.
bool MediaHost::_apply_lottie_theme(Lottie &p_lottie, const String &p_theme, bool p_warn, bool p_reset, bool p_over) {
	const String &theme = p_theme;
	const String *slots = (theme.is_empty() || theme == "none") ? nullptr : p_lottie.info.themes.getptr(theme);
	if (!theme.is_empty() && theme != "none" && !slots && p_warn) {
		view->gate.warn_once("lottie_theme:" + theme, vformat("HtmlView: the Lottie animation has no theme '%s'.", theme));
	}
	if (slots || p_lottie.attrs_applied || p_reset) {
		const String json = (slots && p_over) ? DotLottie::merge_slots(p_lottie.slots_json, *slots) : (slots ? *slots : String());
		if (!p_lottie.player.set_slots(json) && slots && !slots->is_empty() && p_warn) {
			view->gate.warn_once("lottie_slots:" + theme, vformat("HtmlView: theme '%s' names no slot this Lottie animation has.", theme));
		}
		p_lottie.slots_json = json;
	}
	return theme.is_empty() || theme == "none" || slots;
}

bool MediaHost::_load_animation(NodeId p_node, Lottie &p_lottie, const String &p_id) {
	if (p_lottie.path.is_empty() || !DotLottie::is_supported()) {
		return false;
	}
	Vector<uint8_t> json;
	DotLottie::Info info;
	if (DotLottie::read(p_lottie.path, json, &info, p_id) != OK) {
		return false;
	}
	const int max_dim = view->limits.max_image_dimension > 0 ? view->limits.max_image_dimension : 8192;
	if (p_lottie.player.load(json.ptr(), json.size(), max_dim, &info.fonts) != OK) {
		return false;
	}
	p_lottie.attrs_applied = false; // the theme goes on the new picture too
	p_lottie.theme_key = String();
	_request_layout();
	return true;
}

static bool install_machine(DotLottieStateMachine *&r_machine, const String &p_json, String &r_message) {
	if (r_machine) {
		r_machine->stop();
		memdelete(r_machine);
		r_machine = nullptr;
	}
	DotLottieStateMachine *m = memnew(DotLottieStateMachine);
	if (m->parse(p_json, r_message) != OK) {
		memdelete(m);
		return false;
	}
	r_machine = m;
	return true;
}

void MediaHost::_wire_machine(NodeId p_node, Lottie &p_lottie) {
	p_lottie.machine->set_player(&p_lottie.player);
	p_lottie.machine->set_animation_loader([this, p_node](const String &p_animation) {
		Lottie **again = lotties.getptr(p_node);
		return again && _load_animation(p_node, **again, p_animation);
	},
			p_lottie.info.animation_id);
	// SetTheme: the file's theme by id ("" or "none": its own values). It stands until the `theme` attribute names another.
	p_lottie.machine->set_theme_setter([this, p_node](const String &p_theme) {
		Lottie **again = lotties.getptr(p_node);
		if (!again) {
			return false;
		}
		Lottie &l = **again;
		if (!_apply_lottie_theme(l, p_theme, true, true, true)) {
			return false;
		}
		l.machine_theme_set = true;
		l.machine_theme = p_theme;
		l.theme_key = p_theme;
		return true;
	});
}

bool MediaHost::machine_load(NodeId p_node, const String &p_id) {
	Lottie **l = lotties.getptr(p_node);
	if (!l || !(*l)->player.is_loaded()) {
		return false;
	}
	const String *text = (*l)->info.state_machines.getptr(p_id);
	if (!text) {
		return false;
	}
	Lottie &lottie = **l;
	String message;
	if (!install_machine(lottie.machine, *text, message)) {
		view->gate.warn_once("lottie_machine_parse:" + p_id, vformat("HtmlView: the state machine '%s' is not one dotLottie can run: %s", p_id, message));
		return false;
	}
	lottie.machine_id = p_id;
	_wire_machine(p_node, lottie);
	return true;
}

bool MediaHost::machine_load_data(NodeId p_node, const String &p_json) {
	Lottie **l = lotties.getptr(p_node);
	if (!l || !(*l)->player.is_loaded()) {
		return false;
	}
	Lottie &lottie = **l;
	String message;
	if (!install_machine(lottie.machine, p_json, message)) {
		view->gate.warn_once("lottie_machine_data:" + message, vformat("HtmlView: that state machine is not one dotLottie can run: %s", message));
		return false;
	}
	lottie.machine_id = String();
	_wire_machine(p_node, lottie);
	return true;
}

bool MediaHost::machine_start(NodeId p_node) {
	Lottie **l = lotties.getptr(p_node);
	if (!l || !(*l)->machine) {
		return false;
	}
	const bool ok = (*l)->machine->start();
	_collect_machine_events(p_node, **l);
	lottie_refresh(p_node);
	flush_machine_events();
	return ok;
}

void MediaHost::machine_stop(NodeId p_node) {
	Lottie **l = lotties.getptr(p_node);
	if (!l || !(*l)->machine) {
		return;
	}
	(*l)->machine->stop();
	_collect_machine_events(p_node, **l);
	lottie_refresh(p_node);
	flush_machine_events();
}

void MediaHost::machine_changed(NodeId p_node) {
	Lottie **l = lotties.getptr(p_node);
	if (!l || !(*l)->machine) {
		return;
	}
	_collect_machine_events(p_node, **l);
	lottie_refresh(p_node);
	flush_machine_events();
}

void MediaHost::_collect_machine_events(NodeId p_node, Lottie &p_lottie) {
	if (!p_lottie.machine || !view->dom.is_alive(p_node)) {
		return;
	}
	const Vector<DotLottieStateMachine::Event> events = p_lottie.machine->take_events();
	for (const DotLottieStateMachine::Event &e : events) {
		PendingMachineEvent pe;
		pe.node = p_node;
		pe.generation = view->dom.get(p_node).generation;
		pe.event = e;
		machine_events.push_back(pe);
	}
}

void MediaHost::flush_machine_events() {
	for (int round = 0; round < 64 && !machine_events.is_empty(); round++) { // a handler may make more
		const Vector<PendingMachineEvent> batch = machine_events;
		machine_events.clear();
		for (const PendingMachineEvent &pe : batch) {
			if (!view->dom.is_alive(pe.node) || view->dom.get(pe.node).generation != pe.generation) {
				continue;
			}
			const DotLottieStateMachine::Event &e = pe.event;
			if (e.type == DotLottieStateMachine::Event::INTERNAL && DotLottieStateMachine::open_url_message(e.name)) {
				continue; // an allowed OpenUrl: opened, and not reported (dotlottie-web in a browser does the same)
			}
			const char *name = "statemachinestart";
			switch (e.type) {
				case DotLottieStateMachine::Event::STARTED:
					name = "statemachinestart";
					break;
				case DotLottieStateMachine::Event::STOPPED:
					name = "statemachinestop";
					break;
				case DotLottieStateMachine::Event::TRANSITION:
					name = "statemachinetransition";
					break;
				case DotLottieStateMachine::Event::STATE_ENTERED:
					name = "statemachinestateenter";
					break;
				case DotLottieStateMachine::Event::STATE_EXIT:
					name = "statemachinestateexit";
					break;
				case DotLottieStateMachine::Event::CUSTOM:
					name = "statemachinecustom";
					break;
				case DotLottieStateMachine::Event::ERROR:
					name = "statemachineerror";
					break;
				case DotLottieStateMachine::Event::INTERNAL:
					name = "statemachineinternal";
					break;
				case DotLottieStateMachine::Event::INPUT_CHANGED:
					name = "statemachineinput";
					break;
				case DotLottieStateMachine::Event::INPUT_FIRED:
					name = "statemachinefired";
					break;
			}
			Ref<HtmlEvent> ev = view->_new_event(name, pe.node, false, false);
			switch (e.type) {
				case DotLottieStateMachine::Event::TRANSITION:
					ev->old_state = e.from;
					ev->new_state = e.to;
					break;
				case DotLottieStateMachine::Event::STATE_ENTERED:
					ev->new_state = e.name;
					break;
				case DotLottieStateMachine::Event::STATE_EXIT:
					ev->old_state = e.name;
					break;
				case DotLottieStateMachine::Event::CUSTOM:
				case DotLottieStateMachine::Event::ERROR:
				case DotLottieStateMachine::Event::INTERNAL:
					ev->message = e.name;
					break;
				case DotLottieStateMachine::Event::INPUT_CHANGED:
					ev->input_name = e.name;
					ev->old_value = e.old_value;
					ev->new_value = e.new_value;
					break;
				case DotLottieStateMachine::Event::INPUT_FIRED:
					ev->input_name = e.name;
					break;
				default:
					break;
			}
			view->dispatch_event(ev, pe.node);
		}
	}
	machine_events.clear();
}

// The pointer, as the picture's own pixels: the point of the element's box it is over (undoing the scrolling that moved the box and the
// CSS transforms of the element and of everything above it), taken from where the page drew the picture inside the box.
bool MediaHost::_view_to_picture(NodeId p_node, const Lottie &p_lottie, const Vector2 &p_view_position, Vector2 &r_pixel) const {
	const BoxId *box = view->layout_tree.node_to_box.getptr(p_node);
	const Vector2i size = p_lottie.player.get_texture_size();
	if (!box || p_lottie.draw_rect.size.x <= 0.0f || p_lottie.draw_rect.size.y <= 0.0f || size.x <= 0 || size.y <= 0) {
		return false;
	}
	Vector2 page;
	if (!view->_view_point_to_box(p_node, p_view_position, page)) {
		page = p_view_position + view->_scroll_of_ancestors(*box);
	}
	r_pixel = (page - p_lottie.draw_rect.position) / p_lottie.draw_rect.size * Vector2(size);
	return true;
}

void MediaHost::machine_post_pointer(NodeId p_node, DotLottieStateMachine::PointerKind p_kind, const Vector2 &p_view_position) {
	Lottie **l = lotties.getptr(p_node);
	if (!l || !(*l)->machine || !(*l)->machine->is_running()) {
		return;
	}
	Vector2 px;
	if (!_view_to_picture(p_node, **l, p_view_position, px)) {
		return;
	}
	(*l)->machine->post_pointer(p_kind, px);
	machine_changed(p_node);
}

void MediaHost::lottie_pointer(const String &p_type, NodeId p_node, const Vector2 &p_position) {
	DotLottieStateMachine::PointerKind kind;
	if (p_type == "mousedown") {
		kind = DotLottieStateMachine::POINTER_DOWN;
	} else if (p_type == "mouseup") {
		kind = DotLottieStateMachine::POINTER_UP;
	} else if (p_type == "mousemove") {
		kind = DotLottieStateMachine::POINTER_MOVE;
	} else if (p_type == "click") {
		kind = DotLottieStateMachine::POINTER_CLICK;
	} else if (p_type == "mouseenter") {
		kind = DotLottieStateMachine::POINTER_ENTER;
	} else if (p_type == "mouseleave") {
		kind = DotLottieStateMachine::POINTER_EXIT;
	} else {
		return;
	}
	machine_post_pointer(p_node, kind, p_position);
}

// Whether the animation's box is on the screen or within half a view of it (so a scroll does not show a stale picture for a frame).
bool MediaHost::_lottie_on_screen(NodeId p_node) const {
	lottie_visibility_tests++;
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
		const LottiePlayer::Tick t = kv.value->machine && kv.value->machine->is_running() ? kv.value->machine->tick(p_delta) : p.advance(p_delta);
		if (kv.value->machine) {
			_collect_machine_events(kv.key, *kv.value);
		}
		// The clock runs whatever is shown, but a frame is rasterised only while the box is (nearly) on screen: scrolled away, behind
		// a scroll container's clip or display: none it costs nothing, and the frame it should be on is drawn the first tick it is back.
		// (what changed is asked first: a paused one, or one between two pictures of a 30 fps file, is not even looked for on the screen)
		if (p.needs_render() && _lottie_on_screen(kv.key)) {
			drawn = p.render_current() || drawn;
		}
		PendingEvent e;
		e.node = kv.key;
		if (t.looped) {
			e.name = SNAME("loop");
			now.push_back(e);
		}
		if (t.ended) {
			e.name = SNAME("ended");
			now.push_back(e);
		}
	}
	if (drawn) {
		view->emit_signal(SNAME("painted")); // a world-space page draws again for a texture that changed under it
	}
	for (const PendingEvent &e : now) {
		lottie_dispatch(e.node, e.name);
	}
	flush_machine_events();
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
	const String *src_attr = dom.get_attribute(p_node, SNAME("src"));
	const String *doc_attr = dom.get_attribute(p_node, SNAME("srcdoc"));
	const String *sandbox_attr = dom.get_attribute(p_node, SNAME("sandbox"));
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
			if (!view->limits.sandbox) {
				child->limits.sandbox_allowed_calls.clear(); // the game's list is for the mod pages it sandboxed, not for a frame's own content
			}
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
			const bool plain = child->limits.sandbox; // a sandboxed frame reads the file's text: never ResourceLoader (scripts in a .tres)
			Ref<HtmlDocument> doc = !plain && ResourceLoader::exists(path) ? Ref<HtmlDocument>(ResourceLoader::load(path, "HtmlDocument")) : Ref<HtmlDocument>();
			if (plain && !ResourceGate::file_type_listed(child->limits.sandbox_file_types, path)) {
				view->gate.blocked_once("kind:" + path, vformat("HtmlView: <iframe src='%s'> is not loaded: a sandboxed frame may only load plain files of the types in sandbox_file_types (%s), because other files are loaded as Godot resources, which can run scripts.", src, String(", ").join(child->limits.sandbox_file_types)));
				child->load_html_string("", String());
			} else if (doc.is_valid()) {
				child->set_document(doc);
			} else if (FileAccess::exists(path)) {
				child->load_html_string(FileAccess::get_file_as_string(path), path);
			} else {
				int line = 0, column = 0;
				view->source_place(p_node, SNAME("src"), line, column);
				view->report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_node, vformat("<iframe src=\"%s\">", src), vformat("there is no document '%s', so the frame stays empty.", path), "Check the path: it is relative to this page's folder.");
			}
		} else {
			child->load_html_string("", String());
		}
	}
	// Where the box is.
	NodeBoxMap::ConstIterator it = view->layout_tree.node_to_box.find(p_node);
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
