/**************************************************************************/
/*  video_controls.cpp                                                    */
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

#include "video_controls.h"

#include "html_view.h"

#include "core/os/keyboard.h"
#include "core/os/os.h"

namespace HtmlUI {

namespace {

struct PartSpec {
	const char *name; // the tag is `-godot-pe-<name>`
	int parent; // a VideoControls::Part, or -1 for the video itself
};

const PartSpec SPECS[VideoControls::P_COUNT] = {
	{ "media-controls", -1 },
	{ "media-controls-enclosure", VideoControls::P_ROOT },
	{ "media-controls-panel", VideoControls::P_ENCLOSURE },
	{ "media-button-panel", VideoControls::P_PANEL },
	{ "media-controls-play-button", VideoControls::P_BUTTONS },
	{ "media-controls-current-time-display", VideoControls::P_BUTTONS },
	{ "media-controls-time-remaining-display", VideoControls::P_BUTTONS },
	{ "media-button-spacer", VideoControls::P_BUTTONS },
	{ "media-controls-volume-control-container", VideoControls::P_BUTTONS },
	{ "media-controls-volume-control-hover-background", VideoControls::P_VOLUME_BOX },
	{ "media-controls-volume-slider", VideoControls::P_VOLUME_BOX },
	{ "media-volume-track", VideoControls::P_VOLUME_SLIDER },
	{ "media-volume-before", VideoControls::P_VOLUME_TRACK },
	{ "media-volume-after", VideoControls::P_VOLUME_TRACK },
	{ "media-volume-thumb", VideoControls::P_VOLUME_TRACK },
	{ "media-controls-mute-button", VideoControls::P_VOLUME_BOX },
	{ "media-controls-fullscreen-button", VideoControls::P_BUTTONS },
	{ "media-overflow-button", VideoControls::P_BUTTONS },
	{ "media-controls-timeline", VideoControls::P_PANEL },
	{ "media-timeline-track", VideoControls::P_TIMELINE },
	{ "media-timeline-before", VideoControls::P_TIMELINE_TRACK },
	{ "media-timeline-after", VideoControls::P_TIMELINE_TRACK },
	{ "media-timeline-thumb", VideoControls::P_TIMELINE_TRACK },
	{ "media-overflow-menu", VideoControls::P_ROOT },
	{ "media-menu-play", VideoControls::P_MENU },
	{ "media-menu-mute", VideoControls::P_MENU },
	{ "media-menu-fullscreen", VideoControls::P_MENU },
};

StringName part_tag(int p_part) {
	return StringName(String("-godot-pe-") + SPECS[p_part].name);
}

const HashMap<StringName, int> &part_by_tag() {
	static HashMap<StringName, int> *table = nullptr;
	if (!table) {
		table = memnew((HashMap<StringName, int>));
		for (int i = 0; i < VideoControls::P_COUNT; i++) {
			(*table)[part_tag(i)] = i;
		}
	}
	return *table;
}

const StringName &attr_class() {
	static const StringName s("class");
	return s;
}
const StringName &attr_style() {
	static const StringName s("style");
	return s;
}

constexpr double HIDE_AFTER = 2.5; // seconds of a still pointer before the panel hides on a playing video
constexpr double SEEK_STEP = 5.0;
constexpr double VOLUME_STEP = 0.1;

} // namespace

bool VideoControls::is_part_tag(const StringName &p_tag) {
	return part_by_tag().has(p_tag);
}

String VideoControls::format_time(double p_seconds, double p_duration_for_width) {
	if (!(p_seconds > 0.0) || Math::is_inf(p_seconds)) {
		p_seconds = 0.0;
	}
	const int64_t total = (int64_t)Math::floor(p_seconds);
	const int64_t h = total / 3600, m = (total / 60) % 60, s = total % 60;
	if (p_duration_for_width >= 3600.0 || h > 0) {
		return vformat("%d:%02d:%02d", (int)h, (int)m, (int)s);
	}
	return vformat("%d:%02d", (int)(total / 60), (int)s);
}

bool VideoControls::has_controls(const Dom &p_dom, NodeId p_video) const {
	static const StringName video("video"), controls("controls");
	return p_dom.is_alive(p_video) && p_dom.get(p_video).type == NODE_ELEMENT && p_dom.get(p_video).tag == video && !p_dom.get(p_video).internal && p_dom.has_attribute(p_video, controls);
}

void VideoControls::clear() {
	states.clear();
	parts_version = UINT64_MAX;
}

// The video whose controls p_node is a part of (or p_node itself when it is one with controls), and which part.
NodeId VideoControls::_video_of(const Dom &p_dom, NodeId p_node, int *r_part) const {
	int part = P_NONE;
	for (NodeId n = p_node; n != INVALID_NODE && p_dom.is_alive(n) && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
		const Node &node = p_dom.get(n);
		if (node.internal) {
			if (const int *p = part_by_tag().getptr(node.tag)) {
				if (part == P_NONE) {
					part = *p;
				}
			}
			continue;
		}
		if (has_controls(p_dom, n)) {
			if (r_part) {
				*r_part = part;
			}
			return n;
		}
		return INVALID_NODE;
	}
	return INVALID_NODE;
}

void VideoControls::_set_class(Dom &p_dom, NodeId p_part, const String &p_class) {
	const String *cur = p_dom.get_attribute(p_part, attr_class());
	if ((cur ? *cur : String()) == p_class) {
		return;
	}
	if (p_class.is_empty()) {
		p_dom.remove_attribute(p_part, attr_class());
	} else {
		p_dom.set_attribute(p_part, attr_class(), p_class);
	}
}

void VideoControls::_set_style(Dom &p_dom, NodeId p_part, const String &p_style) {
	const String *cur = p_dom.get_attribute(p_part, attr_style());
	if ((cur ? *cur : String()) == p_style) {
		return;
	}
	if (p_style.is_empty()) {
		p_dom.remove_attribute(p_part, attr_style());
	} else {
		p_dom.set_attribute(p_part, attr_style(), p_style);
	}
}

void VideoControls::_set_text(Dom &p_dom, NodeId p_part, const String &p_text) {
	for (NodeId c = p_dom.get(p_part).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (p_dom.get(c).type == NODE_TEXT) {
			if (p_dom.get(c).text != p_text) {
				p_dom.set_text(c, p_text);
			}
			return;
		}
	}
	const NodeId t = p_dom.create_text(p_text);
	p_dom.get_mut(t).internal = true;
	p_dom.append_child(p_part, t);
}

void VideoControls::_build(HtmlView &p_view, NodeId p_video, State &r_state) {
	Dom &dom = p_view.dom;
	for (int i = 0; i < P_COUNT; i++) {
		const NodeId parent = SPECS[i].parent < 0 ? p_video : r_state.parts[SPECS[i].parent];
		r_state.parts[i] = dom.create_internal(parent, part_tag(i));
	}
	r_state.built = true;
	r_state.shown_current = String();
	r_state.shown_remaining = String();
	r_state.shown_timeline = r_state.shown_volume = r_state.shown_class = -1;
}

void VideoControls::_remove(HtmlView &p_view, NodeId p_video, State &r_state) {
	Dom &dom = p_view.dom;
	if (r_state.built && dom.is_alive(p_video) && r_state.parts[P_ROOT] != INVALID_NODE && dom.is_alive(r_state.parts[P_ROOT])) {
		p_view.notify_subtree_removed(r_state.parts[P_ROOT]);
		dom.destroy_subtree(r_state.parts[P_ROOT]);
	}
	r_state.built = false;
}

void VideoControls::sync_parts(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	if (dom.get_version() == parts_version) {
		return;
	}
	LocalVector<NodeId> videos;
	for (NodeId i = 1; i < dom.size(); i++) {
		if (dom.is_alive(i) && has_controls(dom, i)) {
			videos.push_back(i);
		}
	}
	// Videos that lost their controls (or the element) give up their parts.
	LocalVector<NodeId> gone;
	for (KeyValue<NodeId, State> &kv : states) {
		if (!dom.is_alive(kv.key, kv.value.generation) || !has_controls(dom, kv.key)) {
			gone.push_back(kv.key);
		}
	}
	for (NodeId g : gone) {
		State &s = states[g];
		if (dom.is_alive(g, s.generation)) {
			_remove(p_view, g, s);
		}
		states.erase(g);
	}
	for (NodeId v : videos) {
		State &s = states[v];
		const uint32_t gen = dom.get(v).generation;
		if (s.generation != gen || !s.built || !dom.is_alive(s.parts[P_ROOT])) {
			s = State();
			s.generation = gen;
			_build(p_view, v, s);
		}
		_refresh(p_view, v, s);
	}
	parts_version = dom.get_version();
}

// What the parts show, from the video's state.
void VideoControls::_refresh(HtmlView &p_view, NodeId p_video, State &r_state) {
	Dom &dom = p_view.dom;
	const double duration = p_view.media.video_get_duration(p_video);
	const double time = p_view.media.video_get_time(p_video);
	const bool playing = !p_view.media.video_is_paused(p_video);
	const bool muted = p_view.media.video_is_muted(p_video);
	const double volume = muted ? 0.0 : p_view.media.video_get_volume(p_video);

	const String current = format_time(time, duration);
	const String remaining = "/ " + format_time(duration, duration);
	if (current != r_state.shown_current) {
		r_state.shown_current = current;
		_set_text(dom, r_state.parts[P_CURRENT], current);
	}
	if (remaining != r_state.shown_remaining) {
		r_state.shown_remaining = remaining;
		_set_text(dom, r_state.parts[P_REMAINING], remaining);
	}
	// The timeline in thousandths: the bar and the thumb move when a pixel would.
	const double fraction = duration > 0.0 ? CLAMP(time / duration, 0.0, 1.0) : 0.0;
	const int timeline = (int)Math::round(fraction * 1000.0);
	const int vol = (int)Math::round(volume * 100.0);
	if (timeline != r_state.shown_timeline) {
		r_state.shown_timeline = timeline;
		const String f = String::num(timeline / 1000.0, 3);
		_set_style(dom, r_state.parts[P_TIMELINE_BEFORE], "width: " + String::num(timeline / 10.0, 1) + "%");
		_set_style(dom, r_state.parts[P_TIMELINE_THUMB], "left: calc(" + String::num(timeline / 10.0, 1) + "% - " + String::num(timeline * 12.0 / 1000.0, 3) + "px)");
		(void)f;
	}
	if (vol != r_state.shown_volume) {
		r_state.shown_volume = vol;
		_set_style(dom, r_state.parts[P_VOLUME_BEFORE], "width: " + itos(vol) + "%");
		_set_style(dom, r_state.parts[P_VOLUME_THUMB], "left: calc(" + itos(vol) + "% - " + String::num(vol * 12.0 / 100.0, 2) + "px)");
		_set_class(dom, r_state.parts[P_MUTE], vol == 0 ? "muted" : "");
	}
	// What fits (Chrome's thresholds, measured): each control shows from a width of the video on, the rest is in the overflow menu.
	float width = 0.0f;
	HashMap<NodeId, BoxId>::ConstIterator box = p_view.layout_tree.node_to_box.find(p_video);
	if (box) {
		width = p_view.layout_tree.boxes[box->value].border_rect.size.x;
	}
	const int tier = !box ? -2 : (width >= 281.0f ? 5 : (width >= 233.0f ? 4 : (width >= 197.0f ? 3 : (width >= 170.0f ? 2 : (width >= 122.0f ? 1 : 0)))));
	const bool fullscreen = is_fullscreen(dom, p_video);
	if (tier != r_state.shown_tier) {
		r_state.shown_tier = tier;
		// Classes of the parts themselves (a class on an ancestor part would make every class change on the page restyle subtrees).
		const bool hide_play = tier < 1, hide_volume = tier < 2, hide_fullscreen = tier < 3, hide_current = tier < 4, hide_remaining = tier < 5;
		_set_class(dom, r_state.parts[P_VOLUME_BOX], hide_volume ? "hide" : "");
		_set_class(dom, r_state.parts[P_CURRENT], hide_current ? "hide" : "");
		_set_class(dom, r_state.parts[P_REMAINING], hide_remaining ? "hide" : "");
		_set_class(dom, r_state.parts[P_MENU_PLAY], hide_play ? "show" : "");
		_set_class(dom, r_state.parts[P_MENU_MUTE], hide_volume ? "show" : "");
		_set_class(dom, r_state.parts[P_MENU_FULLSCREEN], hide_fullscreen ? "show" : "");
		r_state.hide_play = hide_play;
		r_state.hide_fullscreen = hide_fullscreen;
	}
	const String menu_play = playing ? "Pause" : "Play";
	const String menu_mute = muted ? "Unmute" : "Mute";
	const String menu_fullscreen = fullscreen ? "Exit fullscreen" : "Fullscreen";
	if (menu_play != r_state.shown_menu_play) {
		r_state.shown_menu_play = menu_play;
		_set_text(dom, r_state.parts[P_MENU_PLAY], menu_play);
	}
	if (menu_mute != r_state.shown_menu_mute) {
		r_state.shown_menu_mute = menu_mute;
		_set_text(dom, r_state.parts[P_MENU_MUTE], menu_mute);
	}
	if (menu_fullscreen != r_state.shown_menu_fullscreen) {
		r_state.shown_menu_fullscreen = menu_fullscreen;
		_set_text(dom, r_state.parts[P_MENU_FULLSCREEN], menu_fullscreen);
	}
	const int menu = r_state.menu_open ? 1 : 0;
	if (menu != r_state.shown_menu) {
		r_state.shown_menu = menu;
		_set_class(dom, r_state.parts[P_MENU], menu ? "open" : "");
	}
	const int cls = (playing ? 1 : 0) | (r_state.hidden ? 2 : 0) | (fullscreen ? 4 : 0) | (r_state.hide_play ? 8 : 0) | (r_state.hide_fullscreen ? 16 : 0);
	if (cls != r_state.shown_class) {
		r_state.shown_class = cls;
		_set_class(dom, r_state.parts[P_PLAY], String(playing ? "pause" : "") + (r_state.hide_play ? " hide" : ""));
		_set_class(dom, r_state.parts[P_PANEL], r_state.hidden ? "hidden" : "");
		_set_class(dom, r_state.parts[P_FULLSCREEN], String(fullscreen ? "exit" : "") + (r_state.hide_fullscreen ? " hide" : ""));
	}
}

void VideoControls::tick(HtmlView &p_view, double p_delta) {
	clock += p_delta;
	if (states.is_empty()) {
		return;
	}
	Dom &dom = p_view.dom;
	const bool synced = parts_version == dom.get_version();
	for (KeyValue<NodeId, State> &kv : states) {
		State &s = kv.value;
		if (!s.built || !dom.is_alive(kv.key, s.generation)) {
			continue;
		}
		const bool playing = !p_view.media.video_is_paused(kv.key);
		s.idle += p_delta;
		const bool hide = playing && s.idle > HIDE_AFTER && s.drag == DRAG_NONE && !s.on_control;
		if (hide != s.hidden) {
			s.hidden = hide;
		}
		_refresh(p_view, kv.key, s);
	}
	if (synced) {
		parts_version = dom.get_version(); // what this wrote is not a change for sync_parts() to look at
	}
}

bool VideoControls::fit_parts(HtmlView &p_view) {
	if (states.is_empty()) {
		return false;
	}
	Dom &dom = p_view.dom;
	const uint64_t before = dom.get_version();
	const bool synced = parts_version == before;
	for (KeyValue<NodeId, State> &kv : states) {
		if (kv.value.built && dom.is_alive(kv.key, kv.value.generation)) {
			_refresh(p_view, kv.key, kv.value);
		}
	}
	if (synced) {
		parts_version = dom.get_version();
	}
	return dom.get_version() != before;
}

void VideoControls::pointer_over(HtmlView &p_view, NodeId p_node) {
	if (states.is_empty() || p_node == INVALID_NODE) {
		return;
	}
	int part = P_NONE;
	const NodeId v = _video_of(p_view.dom, p_node, &part);
	for (KeyValue<NodeId, State> &kv : states) {
		kv.value.on_control = false;
	}
	if (v != INVALID_NODE) {
		if (State *s = states.getptr(v)) {
			s->idle = 0.0;
			s->hidden = false;
			// The pointer on a button or a slider keeps the bar shown, on the empty panel it does not (Chrome's MediaControlsImpl).
			s->on_control = part != P_NONE && part != P_ROOT && part != P_ENCLOSURE && part != P_PANEL && part != P_BUTTONS && part != P_SPACER;
		}
	}
}

bool VideoControls::_fraction_in(HtmlView &p_view, NodeId p_track, const Vector2 &p_position, double &r_fraction) const {
	HashMap<NodeId, BoxId>::ConstIterator it = p_view.layout_tree.node_to_box.find(p_track);
	if (!it) {
		return false;
	}
	const Box &b = p_view.layout_tree.boxes[it->value];
	if (b.border_rect.size.x <= 0.0f) {
		return false;
	}
	const Vector2 pos = p_position + p_view._scroll_of_ancestors(it->value);
	r_fraction = CLAMP((pos.x - b.border_rect.position.x) / b.border_rect.size.x, 0.0, 1.0);
	return true;
}

void VideoControls::_drag_to(HtmlView &p_view, NodeId p_video, State &p_state, const Vector2 &p_position) {
	double f = 0.0;
	if (p_state.drag == DRAG_TIMELINE) {
		const double duration = p_view.media.video_get_duration(p_video);
		if (duration > 0.0 && _fraction_in(p_view, p_state.parts[P_TIMELINE_TRACK], p_position, f)) {
			p_view.media.video_set_time(p_video, f * duration);
		}
	} else if (p_state.drag == DRAG_VOLUME) {
		if (_fraction_in(p_view, p_state.parts[P_VOLUME_TRACK], p_position, f)) {
			p_view.media.video_set_volume(p_video, (float)f);
			p_view.media.video_set_muted(p_video, f <= 0.0);
		}
	}
	_refresh(p_view, p_video, p_state);
}

void VideoControls::_toggle_play(HtmlView &p_view, NodeId p_video) {
	if (p_view.media.video_is_paused(p_video)) {
		if (p_view.media.video_has_ended(p_video)) {
			p_view.media.video_set_time(p_video, 0.0);
		}
		p_view.media.video_play(p_video);
	} else {
		p_view.media.video_pause(p_video);
	}
}

void VideoControls::_toggle_mute(HtmlView &p_view, NodeId p_video) {
	const bool muted = p_view.media.video_is_muted(p_video);
	if (muted && p_view.media.video_get_volume(p_video) <= 0.0f) {
		p_view.media.video_set_volume(p_video, 1.0f);
	}
	p_view.media.video_set_muted(p_video, !muted);
}

void VideoControls::_seek_by(HtmlView &p_view, NodeId p_video, double p_seconds) {
	const double duration = p_view.media.video_get_duration(p_video);
	if (duration <= 0.0) {
		return;
	}
	p_view.media.video_set_time(p_video, CLAMP(p_view.media.video_get_time(p_video) + p_seconds, 0.0, duration));
}

bool VideoControls::is_fullscreen(const Dom &p_dom, NodeId p_video) {
	return p_dom.is_alive(p_video) && p_dom.is_in_top_layer(p_video);
}

void VideoControls::set_fullscreen(HtmlView &p_view, NodeId p_video, bool p_fullscreen) {
	Dom &dom = p_view.dom;
	if (!dom.is_alive(p_video) || is_fullscreen(dom, p_video) == p_fullscreen) {
		return;
	}
	if (p_fullscreen) {
		dom.top_layer_add(p_video);
	} else {
		dom.top_layer_remove(p_video);
	}
	p_view.dispatch_event(p_view._new_event("fullscreenchange", p_video, true, false), p_video);
	p_view.queue_update();
}

void VideoControls::_toggle_fullscreen(HtmlView &p_view, NodeId p_video) {
	set_fullscreen(p_view, p_video, !is_fullscreen(p_view.dom, p_video));
}

void VideoControls::_close_menu(HtmlView &p_view, NodeId p_video, State &r_state) {
	r_state.menu_open = false;
	_refresh(p_view, p_video, r_state);
}

bool VideoControls::mouse_press(HtmlView &p_view, NodeId p_hit, const Ref<InputEventMouseButton> &p_event) {
	if (states.is_empty() || p_event->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	Dom &dom = p_view.dom;
	int part = P_NONE;
	const NodeId video = _video_of(dom, p_hit, &part);
	for (KeyValue<NodeId, State> &kv : states) {
		if (kv.key != video && kv.value.menu_open && dom.is_alive(kv.key, kv.value.generation)) {
			_close_menu(p_view, kv.key, kv.value); // a press anywhere else closes an open menu
		}
	}
	if (video == INVALID_NODE) {
		return false;
	}
	State *s = states.getptr(video);
	if (!s || !s->built) {
		return false;
	}
	s->idle = 0.0;
	s->hidden = false;
	s->pressed = part;
	if (s->menu_open && part != P_OVERFLOW && part != P_MENU && part != P_MENU_PLAY && part != P_MENU_MUTE && part != P_MENU_FULLSCREEN) {
		s->menu_open = false; // a press outside the menu closes it
		_refresh(p_view, video, *s);
		s->pressed = P_MENU; // and is not the press of whatever is under it
		return true;
	}
	if (part == P_TIMELINE || part == P_TIMELINE_TRACK || part == P_TIMELINE_BEFORE || part == P_TIMELINE_AFTER || part == P_TIMELINE_THUMB) {
		s->drag = DRAG_TIMELINE;
		s->resume_after_drag = !p_view.media.video_is_paused(video);
		if (s->resume_after_drag) {
			p_view.media.video_pause(video); // frames follow the pointer, and playback goes on from where it is let go
		}
		_drag_to(p_view, video, *s, p_event->get_position());
	} else if (part == P_VOLUME_SLIDER || part == P_VOLUME_TRACK || part == P_VOLUME_BEFORE || part == P_VOLUME_AFTER || part == P_VOLUME_THUMB) {
		s->drag = DRAG_VOLUME;
		_drag_to(p_view, video, *s, p_event->get_position());
	}
	return true;
}

bool VideoControls::mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event) {
	if (states.is_empty()) {
		return false;
	}
	for (KeyValue<NodeId, State> &kv : states) {
		State &s = kv.value;
		if (s.drag != DRAG_NONE && p_view.dom.is_alive(kv.key, s.generation)) {
			_drag_to(p_view, kv.key, s, p_event->get_position());
			return true;
		}
	}
	return false;
}

bool VideoControls::mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event) {
	if (states.is_empty() || p_event->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	Dom &dom = p_view.dom;
	for (KeyValue<NodeId, State> &kv : states) {
		State &s = kv.value;
		if (s.pressed == P_NONE && s.drag == DRAG_NONE) {
			// A press on the picture itself (no part under it) is remembered with P_NONE too: see below.
		}
		if (!dom.is_alive(kv.key, s.generation)) {
			continue;
		}
		if (s.drag != DRAG_NONE) {
			s.drag = DRAG_NONE;
			if (s.resume_after_drag) {
				p_view.media.video_play(kv.key);
			}
			s.resume_after_drag = false;
			s.pressed = P_NONE;
			return true;
		}
	}
	// A button acts when the primary button is let go over the one it went down on.
	int released_part = P_NONE;
	const NodeId over = p_view._node_at(p_event->get_position());
	const NodeId video = _video_of(dom, over, &released_part);
	if (video == INVALID_NODE) {
		for (KeyValue<NodeId, State> &kv : states) {
			kv.value.pressed = P_NONE;
		}
		return false;
	}
	State *s = states.getptr(video);
	if (!s || !s->built) {
		return false;
	}
	const int pressed = s->pressed;
	s->pressed = P_NONE;
	if (pressed != released_part) {
		return true;
	}
	switch (released_part) {
		case P_MUTE:
			_toggle_mute(p_view, video);
			break;
		case P_FULLSCREEN:
			_toggle_fullscreen(p_view, video);
			break;
		case P_OVERFLOW:
			s->menu_open = !s->menu_open;
			break;
		case P_MENU:
			break;
		case P_MENU_PLAY:
			s->menu_open = false;
			_toggle_play(p_view, video);
			break;
		case P_MENU_MUTE:
			s->menu_open = false;
			_toggle_mute(p_view, video);
			break;
		case P_MENU_FULLSCREEN:
			s->menu_open = false;
			_toggle_fullscreen(p_view, video);
			break;
		case P_VOLUME_BOX:
		case P_VOLUME_BACKGROUND:
			break;
		default:
			_toggle_play(p_view, video); // the play button, and the picture and the space around the controls
			break;
	}
	_refresh(p_view, video, *s);
	return true;
}

bool VideoControls::key_down(HtmlView &p_view, NodeId p_focus, const Ref<InputEventKey> &p_event) {
	if (!has_controls(p_view.dom, p_focus) || p_event->is_ctrl_pressed() || p_event->is_alt_pressed() || p_event->is_meta_pressed()) {
		return false;
	}
	State *s = states.getptr(p_focus);
	if (s) {
		s->idle = 0.0;
		s->hidden = false;
	}
	const double duration = p_view.media.video_get_duration(p_focus);
	switch (p_event->get_keycode()) {
		case Key::SPACE:
		case Key::K:
			if (!p_event->is_echo()) {
				_toggle_play(p_view, p_focus);
			}
			break;
		case Key::LEFT:
			_seek_by(p_view, p_focus, -SEEK_STEP);
			break;
		case Key::RIGHT:
			_seek_by(p_view, p_focus, SEEK_STEP);
			break;
		case Key::J:
			_seek_by(p_view, p_focus, -2 * SEEK_STEP);
			break;
		case Key::L:
			_seek_by(p_view, p_focus, 2 * SEEK_STEP);
			break;
		case Key::HOME:
			p_view.media.video_set_time(p_focus, 0.0);
			break;
		case Key::END:
			p_view.media.video_set_time(p_focus, duration);
			break;
		case Key::UP:
		case Key::DOWN: {
			const float v = CLAMP(p_view.media.video_get_volume(p_focus) + (p_event->get_keycode() == Key::UP ? 1 : -1) * (float)VOLUME_STEP, 0.0f, 1.0f);
			p_view.media.video_set_volume(p_focus, v);
			if (v > 0.0f) {
				p_view.media.video_set_muted(p_focus, false);
			}
		} break;
		case Key::M:
			_toggle_mute(p_view, p_focus);
			break;
		case Key::F:
			_toggle_fullscreen(p_view, p_focus);
			break;
		case Key::ESCAPE:
			if (s && s->menu_open) {
				s->menu_open = false;
			} else if (is_fullscreen(p_view.dom, p_focus)) {
				set_fullscreen(p_view, p_focus, false);
			} else {
				return false;
			}
			break;
		default:
			if (p_event->get_keycode() >= Key::KEY_0 && p_event->get_keycode() <= Key::KEY_9 && duration > 0.0) {
				p_view.media.video_set_time(p_focus, duration * (int)(p_event->get_keycode() - Key::KEY_0) / 10.0);
				break;
			}
			return false;
	}
	if (s) {
		_refresh(p_view, p_focus, *s);
	}
	return true;
}

} // namespace HtmlUI
