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

#include "form_controls.h"
#include "html_view.h"

#include "core/os/keyboard.h"
#include "core/os/os.h"

namespace HtmlUI {

#ifdef HTML_UI_VIDEO_CONTROLS_DISABLED
// html_ui_video_controls=no (task 626): no control bar. A <video controls> plays and draws its picture, a page that has one is told once.

double VideoControls::speed_rate(int) {
	return 1.0;
}

bool VideoControls::is_part_tag(const StringName &) {
	return false;
}

String VideoControls::format_time(double, double) {
	return String();
}

bool VideoControls::has_controls(const Dom &, NodeId) const {
	return false;
}

void VideoControls::clear() {
	states.clear();
	parts_version = UINT64_MAX;
}

void VideoControls::sync_parts(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	if (dom.get_version() == parts_version || !dom.has_seen_media_or_slot()) {
		return;
	}
	parts_version = dom.get_version();
	LocalVector<NodeId> videos;
	dom.get_video_nodes(videos);
	for (NodeId i : videos) {
		if (dom.is_alive(i) && !dom.get(i).internal && dom.has_attribute(i, "controls")) {
			p_view.gate.warn_once("video_controls_unavailable", "HtmlView: this build has no video control bar (built with html_ui_video_controls=no), so <video controls> plays with no controls. Use script (HtmlElement.play() and pause()) or build with html_ui_video_controls=yes.");
			return;
		}
	}
}

bool VideoControls::fit_parts(HtmlView &) {
	return false;
}

void VideoControls::tick(HtmlView &, double) {}

void VideoControls::pointer_over(HtmlView &, NodeId) {}

bool VideoControls::mouse_press(HtmlView &, NodeId, const Ref<InputEventMouseButton> &) {
	return false;
}

bool VideoControls::mouse_motion(HtmlView &, const Ref<InputEventMouseMotion> &) {
	return false;
}

bool VideoControls::mouse_release(HtmlView &, const Ref<InputEventMouseButton> &) {
	return false;
}

bool VideoControls::key_down(HtmlView &, NodeId, const Ref<InputEventKey> &) {
	return false;
}

void VideoControls::set_fullscreen(HtmlView &, NodeId, bool) {}

bool VideoControls::is_fullscreen(const Dom &, NodeId) {
	return false;
}

#else // HTML_UI_VIDEO_CONTROLS_DISABLED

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
	{ "media-menu-fullscreen", VideoControls::P_MENU },
	{ "media-menu-download", VideoControls::P_MENU },
	{ "media-menu-mute", VideoControls::P_MENU },
	{ "media-menu-speed", VideoControls::P_MENU },
	{ "media-menu-pip", VideoControls::P_MENU },
	{ "media-speed-list", VideoControls::P_ROOT },
	{ "media-speed-header", VideoControls::P_SPEED_LIST },
	{ "media-speed-item", VideoControls::P_SPEED_LIST },
	{ "media-speed-item", VideoControls::P_SPEED_LIST },
	{ "media-speed-item", VideoControls::P_SPEED_LIST },
	{ "media-speed-item", VideoControls::P_SPEED_LIST },
	{ "media-speed-item", VideoControls::P_SPEED_LIST },
	{ "media-speed-item", VideoControls::P_SPEED_LIST },
	{ "media-speed-item", VideoControls::P_SPEED_LIST },
	{ "media-speed-item", VideoControls::P_SPEED_LIST },
};

static_assert(sizeof(SPECS) / sizeof(SPECS[0]) == VideoControls::P_COUNT, "a spec for every part");

StringName part_tag(int p_part) {
	return StringName(String("-godot-pe-") + SPECS[p_part].name);
}

const HashMap<StringName, int> &part_by_tag() {
	static HashMap<StringName, int> *table = nullptr;
	if (!table) {
		table = memnew((HashMap<StringName, int>));
		for (int i = VideoControls::P_COUNT - 1; i >= 0; i--) {
			(*table)[part_tag(i)] = i; // the speed items share a tag: the first of them is what the tag stands for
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
constexpr double VOLUME_OPEN_DELAY = 0.2; // Chrome 159: the volume slider opens 200 ms after the pointer is over the volume control (measured)
const double SPEED_RATES[VideoControls::SPEED_COUNT] = { 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0 };
const char *const SPEED_LABELS[VideoControls::SPEED_COUNT] = { "0.25", "0.5", "0.75", "Normal", "1.25", "1.5", "1.75", "2" };

bool is_menu_part(int p_part) {
	return p_part == VideoControls::P_MENU || (p_part >= VideoControls::P_MENU_PLAY && p_part <= VideoControls::P_SPEED_ITEM_LAST);
}

bool is_volume_part(int p_part) {
	return p_part >= VideoControls::P_VOLUME_BOX && p_part <= VideoControls::P_MUTE;
}
constexpr double SEEK_STEP = 5.0;
constexpr double VOLUME_STEP = 0.1;

} // namespace

double VideoControls::speed_rate(int p_index) {
	return p_index >= 0 && p_index < SPEED_COUNT ? SPEED_RATES[p_index] : 1.0;
}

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
	NodeId part_node = INVALID_NODE;
	for (NodeId n = p_node; n != INVALID_NODE && p_dom.is_alive(n) && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
		const Node &node = p_dom.get(n);
		if (node.internal) {
			if (const int *p = part_by_tag().getptr(node.tag)) {
				if (part == P_NONE) {
					part = *p;
					part_node = n;
				}
			}
			continue;
		}
		if (has_controls(p_dom, n)) {
			if (part == P_SPEED_ITEM) {
				// Which of the speed items: they share a tag.
				if (const State *s = states.getptr(n)) {
					for (int i = 0; i < SPEED_COUNT; i++) {
						if (s->parts[P_SPEED_ITEM + i] == part_node) {
							part = P_SPEED_ITEM + i;
						}
					}
				}
			}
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
	_set_text(dom, r_state.parts[P_MENU_DOWNLOAD], "Download");
	_set_text(dom, r_state.parts[P_MENU_SPEED], "Playback speed");
	_set_text(dom, r_state.parts[P_MENU_PIP], FormControls::is_us_english() ? "Picture in picture" : "Picture-in-picture");
	_set_text(dom, r_state.parts[P_SPEED_HEADER], "Options");
	for (int i = 0; i < SPEED_COUNT; i++) {
		_set_text(dom, r_state.parts[P_SPEED_ITEM + i], SPEED_LABELS[i]);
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
	if (dom.get_version() == parts_version || (!dom.has_seen_media_or_slot() && states.is_empty())) {
		return; // (no <video> was ever created: most pages, and this runs on every change)
	}
	LocalVector<NodeId> videos;
	LocalVector<NodeId> all_videos;
	dom.get_video_nodes(all_videos); // the <video> elements there are, by node index: no walk of the page
	for (NodeId i : all_videos) {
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
	NodeBoxMap::ConstIterator box = p_view.layout_tree.node_to_box.find(p_video);
	if (box) {
		width = p_view.layout_tree.boxes[box->value].border_rect.size.x;
	}
	const int tier = !box ? -2 : (width >= 281.0f ? 5 : (width >= 233.0f ? 4 : (width >= 197.0f ? 3 : (width >= 170.0f ? 2 : (width >= 122.0f ? 1 : 0)))));
	const bool fullscreen = is_fullscreen(dom, p_video);
	if (tier != r_state.shown_tier) {
		r_state.shown_tier = tier;
		// Classes of the parts themselves (a class on an ancestor part would make every class change on the page restyle subtrees).
		const bool hide_play = tier < 1, hide_fullscreen = tier < 3, hide_current = tier < 4, hide_remaining = tier < 5;
		_set_class(dom, r_state.parts[P_CURRENT], hide_current ? "hide" : "");
		_set_class(dom, r_state.parts[P_REMAINING], hide_remaining ? "hide" : "");
		r_state.shown_volume_open = -1; // (the volume box's "hide" is written with its open state, below)
		r_state.hide_play = hide_play;
		r_state.hide_fullscreen = hide_fullscreen;
	}
	// The overflow menu: what is in it, what its entries say, and which of them is checked. One signature of all of it, so a frame in
	// which nothing changed writes nothing.
	const bool download = _download_allowed(dom, p_video);
	const bool pip = p_view.is_picture_in_picture_enabled() && !dom.has_attribute(p_video, SNAME("disablepictureinpicture"));
	const double rate = p_view.media.video_get_rate(p_video);
	int checked = -1;
	for (int i = 0; i < SPEED_COUNT; i++) {
		if (Math::abs(rate - SPEED_RATES[i]) < 1e-6) {
			checked = i;
		}
	}
	const int menu = (r_state.menu_open ? 1 : 0) | (r_state.speed_open ? 2 : 0);
	const uint64_t menu_sig = (playing ? 1u : 0u) | (muted ? 2u : 0u) | (fullscreen ? 4u : 0u) | (r_state.hide_play ? 8u : 0u) | (tier < 2 ? 16u : 0u) | (r_state.hide_fullscreen ? 32u : 0u) | (volume <= 0.0 ? 1u << 24 : 0u) | (download ? 64u : 0u) | (pip ? 128u : 0u) | ((uint64_t)(checked + 1) << 8) | ((uint64_t)menu << 20) | ((uint64_t)(r_state.focus_part + 1) << 32);
	if (menu_sig != r_state.shown_menu_sig) {
		r_state.shown_menu_sig = menu_sig;
		_set_text(dom, r_state.parts[P_MENU_PLAY], playing ? "Pause" : "Play");
		_set_text(dom, r_state.parts[P_MENU_MUTE], muted ? "Unmute" : "Mute");
		_set_text(dom, r_state.parts[P_MENU_FULLSCREEN], FormControls::is_us_english() ? (fullscreen ? "Exit fullscreen" : "Fullscreen") : (fullscreen ? "Exit full screen" : "Full screen"));
		const auto focus = [&](int p_part) { return String(r_state.focus_part == p_part ? " focus" : ""); };
		// The entries come in one after another when the menu opens (Chrome's animated-N: N counts from the last entry shown, which
		// fades in alone; the others also rise 15 px, each 50 ms after the one below it). The `in` class is the open state they
		// transition to; the delay is inline style, since it differs per entry.
		const bool shown_items[6] = { r_state.hide_play, r_state.hide_fullscreen, download, tier < 2, true, pip };
		for (int i = 0; i < 6; i++) {
			int n = 0;
			for (int j = i + 1; j < 6; j++) {
				n += shown_items[j] ? 1 : 0;
			}
			_set_style(dom, r_state.parts[P_MENU_PLAY + i], !shown_items[i] ? String() : (n == 0 ? String("transform: none") : "transition-delay: " + itos(100 + 50 * n) + "ms"));
		}
		const auto open_class = [&](int p_i) {
			if (!shown_items[p_i]) {
				return String();
			}
			bool last = true;
			for (int j = p_i + 1; j < 6; j++) {
				last = last && !shown_items[j];
			}
			return String(r_state.menu_open ? " in" : "") + (last ? " a0" : "");
		};
		_set_class(dom, r_state.parts[P_MENU_PLAY], String(r_state.hide_play ? "show" : "") + open_class(0) + (playing ? " pause" : "") + focus(P_MENU_PLAY));
		_set_class(dom, r_state.parts[P_MENU_FULLSCREEN], String(r_state.hide_fullscreen ? "show" : "") + open_class(1) + (fullscreen ? " exit" : "") + focus(P_MENU_FULLSCREEN));
		_set_class(dom, r_state.parts[P_MENU_DOWNLOAD], String(download ? "show" : "") + open_class(2) + focus(P_MENU_DOWNLOAD));
		_set_class(dom, r_state.parts[P_MENU_MUTE], String(tier < 2 ? "show" : "") + open_class(3) + (muted || volume <= 0.0 ? " muted" : "") + focus(P_MENU_MUTE));
		_set_class(dom, r_state.parts[P_MENU_SPEED], String("show") + open_class(4) + focus(P_MENU_SPEED));
		_set_class(dom, r_state.parts[P_MENU_PIP], String(pip ? "show" : "") + open_class(5) + focus(P_MENU_PIP));
		_set_class(dom, r_state.parts[P_MENU], r_state.menu_open ? "open" : "");
		_set_class(dom, r_state.parts[P_SPEED_LIST], r_state.speed_open ? "open" : "");
		_set_class(dom, r_state.parts[P_SPEED_HEADER], r_state.focus_part == P_SPEED_HEADER ? "focus" : "");
		for (int i = 0; i < SPEED_COUNT; i++) {
			_set_class(dom, r_state.parts[P_SPEED_ITEM + i], String(i == checked ? "checked" : "") + focus(P_SPEED_ITEM + i));
		}
		r_state.show_download = download;
		r_state.show_pip = pip;
		r_state.shown_speed = checked;
	}
	// The volume pill (see State::volume_open).
	const bool volume_open = r_state.volume_focus || (r_state.volume_hover && clock - r_state.volume_hover_since >= VOLUME_OPEN_DELAY);
	const int volume_sig = (volume_open ? 1 : 0) | (tier < 2 ? 2 : 0);
	if (volume_sig != r_state.shown_volume_open) {
		r_state.shown_volume_open = volume_sig;
		r_state.volume_open = volume_open;
		const char *closed = volume_open ? "" : "closed";
		_set_class(dom, r_state.parts[P_VOLUME_BOX], String(tier < 2 ? "hide " : "") + closed);
		_set_class(dom, r_state.parts[P_VOLUME_BACKGROUND], closed);
		_set_class(dom, r_state.parts[P_VOLUME_SLIDER], closed);
		_set_class(dom, r_state.parts[P_VOLUME_THUMB], closed);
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
		const bool hide = playing && s.idle > HIDE_AFTER && s.drag == DRAG_NONE && !s.on_control && !s.menu_open && !s.speed_open;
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
			_place_menu(p_view, kv.key, kv.value);
		}
	}
	if (synced) {
		parts_version = dom.get_version();
	}
	return dom.get_version() != before;
}

void VideoControls::pointer_over(HtmlView &p_view, NodeId p_node) {
	if (states.is_empty()) {
		return;
	}
	int part = P_NONE;
	const NodeId v = p_node == INVALID_NODE ? INVALID_NODE : _video_of(p_view.dom, p_node, &part);
	for (KeyValue<NodeId, State> &kv : states) {
		kv.value.on_control = false;
		// The volume pill closes as the pointer leaves (and a press that held the slider keeps it: `volume_focus`).
		if (kv.value.volume_hover && !(kv.key == v && is_volume_part(part))) {
			kv.value.volume_hover = false;
		}
	}
	if (v != INVALID_NODE) {
		if (State *s = states.getptr(v)) {
			s->idle = 0.0;
			s->hidden = false;
			// The pointer on a button or a slider keeps the bar shown, on the empty panel it does not (Chrome's MediaControlsImpl).
			s->on_control = part != P_NONE && part != P_ROOT && part != P_ENCLOSURE && part != P_PANEL && part != P_BUTTONS && part != P_SPACER;
			if ((s->menu_open || s->speed_open) && part >= P_MENU_PLAY && part <= P_SPEED_ITEM_LAST && part != P_SPEED_LIST && s->focus_part != part) {
				s->focus_part = part; // the entry under the pointer takes the focus, and keeps it when the pointer goes
			}
			if (is_volume_part(part) && !s->volume_hover) {
				s->volume_hover = true;
				s->volume_hover_since = clock;
			}
		}
	}
}

bool VideoControls::_fraction_in(HtmlView &p_view, NodeId p_track, const Vector2 &p_position, double &r_fraction) const {
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(p_track);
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

// Opens or closes the overflow menu and the speed list (one at a time, as Chrome's popovers are). Both live in the top layer while
// they are open, so the video's bounds do not clip them.
void VideoControls::_set_menu(HtmlView &p_view, NodeId p_video, State &r_state, bool p_menu, bool p_speed) {
	Dom &dom = p_view.dom;
	if (p_menu && p_speed) {
		p_menu = false;
	}
	if (r_state.menu_open != p_menu && r_state.parts[P_MENU] != INVALID_NODE) {
		if (p_menu) {
			dom.top_layer_add(r_state.parts[P_MENU]);
		} else {
			dom.top_layer_remove(r_state.parts[P_MENU]);
		}
	}
	if (r_state.speed_open != p_speed && r_state.parts[P_SPEED_LIST] != INVALID_NODE) {
		if (p_speed) {
			dom.top_layer_add(r_state.parts[P_SPEED_LIST]);
			r_state.scroll_speed_list = true;
		} else {
			dom.top_layer_remove(r_state.parts[P_SPEED_LIST]);
		}
	}
	const bool opened = (p_menu && !r_state.menu_open) || (p_speed && !r_state.speed_open);
	r_state.menu_open = p_menu;
	r_state.speed_open = p_speed;
	if (!p_menu && !p_speed) {
		r_state.focus_part = P_NONE;
	} else if (opened) {
		// Chrome focuses an entry as the menu opens: the first, in the speed list the rate that is on.
		r_state.focus_part = P_NONE;
		if (p_speed) {
			r_state.focus_part = r_state.shown_speed >= 0 ? P_SPEED_ITEM + r_state.shown_speed : P_SPEED_HEADER;
		} else {
			_move_focus(p_view, p_video, r_state, 1);
			r_state.scroll_menu_end = true;
		}
	}
	_refresh(p_view, p_video, r_state);
	p_view.queue_update();
}

void VideoControls::_close_menu(HtmlView &p_view, NodeId p_video, State &r_state) {
	_set_menu(p_view, p_video, r_state, false, false);
}

// Chrome puts the menu where the overflow button is: its right edge 4 px in from the button's and its bottom 4 px above the
// button's bottom, as `right` and `bottom` of a fixed box in the viewport (measured on 159; the menu opens upwards and to the left
// and is not clipped by the video). The speed list takes the same place. Once the speed list has its box, the checked rate is
// scrolled to its middle, as Chrome does.
void VideoControls::_place_menu(HtmlView &p_view, NodeId p_video, State &r_state) {
	if (!r_state.menu_open && !r_state.speed_open) {
		if (!r_state.shown_place.is_empty()) {
			r_state.shown_place = String();
			_set_style(p_view.dom, r_state.parts[P_MENU], String());
			_set_style(p_view.dom, r_state.parts[P_SPEED_LIST], String());
		}
		return;
	}
	NodeBoxMap::ConstIterator box = p_view.layout_tree.node_to_box.find(r_state.parts[P_OVERFLOW]);
	if (!box || p_view.layout_tree.boxes.is_empty()) {
		return;
	}
	const Box &button = p_view.layout_tree.boxes[box->value];
	// `right` and `bottom` are measured from the containing block's far edges: the view, or the viewport layer's rectangle when the menu is
	// laid out there (task 632: the menu is an engine popup, so it leaves the view like a select list does).
	const Rect2 viewport = p_view.layout_tree.layer_available ? p_view.layout_tree.layer_rect : p_view.layout_tree.boxes[0].border_rect;
	const Vector2 scroll = p_view._scroll_of_ancestors(box->value);
	const Rect2 rect(button.border_rect.position - scroll, button.border_rect.size);
	const String place = vformat("right: %spx; bottom: %spx", String::num(viewport.position.x + viewport.size.x - (rect.position.x + rect.size.x - 4.0f), 2), String::num(viewport.position.y + viewport.size.y - (rect.position.y + rect.size.y - 4.0f), 2));
	if (place != r_state.shown_place) {
		r_state.shown_place = place;
		_set_style(p_view.dom, r_state.parts[P_MENU], place);
		_set_style(p_view.dom, r_state.parts[P_SPEED_LIST], place);
		return; // laid out again before the list can be scrolled
	}
	if (r_state.speed_open && r_state.scroll_speed_list) {
		NodeBoxMap::ConstIterator list = p_view.layout_tree.node_to_box.find(r_state.parts[P_SPEED_LIST]);
		const int checked = r_state.shown_speed;
		if (list && checked >= 0) {
			NodeBoxMap::ConstIterator item = p_view.layout_tree.node_to_box.find(r_state.parts[P_SPEED_ITEM + checked]);
			const Box &lb = p_view.layout_tree.boxes[list->value];
			if (item && lb.border_rect.size.y > 0.0f) {
				const Box &ib = p_view.layout_tree.boxes[item->value];
				const float centre = (ib.border_rect.position.y - lb.border_rect.position.y) + ib.border_rect.size.y * 0.5f + lb.scroll_position().y;
				r_state.scroll_speed_list = false;
				p_view.scroll_node_to(r_state.parts[P_SPEED_LIST], Vector2(0, MAX(0.0f, centre - lb.border_rect.size.y * 0.5f)), HtmlView::SCROLL_BEHAVIOR_INSTANT);
			}
		} else if (list) {
			r_state.scroll_speed_list = false;
		}
	}
	if (r_state.menu_open && r_state.scroll_menu_end) {
		NodeBoxMap::ConstIterator menu = p_view.layout_tree.node_to_box.find(r_state.parts[P_MENU]);
		if (menu && p_view.layout_tree.boxes[menu->value].border_rect.size.y > 0.0f) {
			r_state.scroll_menu_end = false;
			p_view.scroll_node_to(r_state.parts[P_MENU], Vector2(0, 100000.0f), HtmlView::SCROLL_BEHAVIOR_INSTANT);
		}
	}
}

// Chrome shows Download unless controlslist has nodownload. A game has nowhere to save to unless it says so, so here it is the other
// way round: the entry is there when controlslist names `download` (and not `nodownload`), and it only signals (`-godot-download`).
bool VideoControls::_download_allowed(const Dom &p_dom, NodeId p_video) const {
	const String *list = p_dom.get_attribute(p_video, SNAME("controlslist"));
	if (!list) {
		return false;
	}
	bool wants = false;
	for (const String &token : list->to_lower().split_spaces()) {
		if (token == "nodownload") {
			return false;
		}
		wants = wants || token == "download";
	}
	return wants;
}

// What a press and release on a part does (and what Enter does on the focused entry of a menu).
void VideoControls::_activate(HtmlView &p_view, NodeId p_video, State &r_state, int p_part) {
	State *s = &r_state;
	const NodeId video = p_video;
	switch (p_part) {
		case P_MUTE:
			_toggle_mute(p_view, video);
			break;
		case P_FULLSCREEN:
			_toggle_fullscreen(p_view, video);
			break;
		case P_OVERFLOW:
			_set_menu(p_view, video, *s, !s->menu_open && !s->speed_open, false);
			break;
		case P_MENU:
			break;
		case P_MENU_PLAY:
			_close_menu(p_view, video, *s);
			_toggle_play(p_view, video);
			break;
		case P_MENU_MUTE:
			_close_menu(p_view, video, *s);
			_toggle_mute(p_view, video);
			break;
		case P_MENU_FULLSCREEN:
			_close_menu(p_view, video, *s);
			_toggle_fullscreen(p_view, video);
			break;
		case P_MENU_DOWNLOAD:
			_close_menu(p_view, video, *s);
			p_view.dispatch_event(p_view._new_event("-godot-download", video, true, false), video);
			break;
		case P_MENU_PIP:
			_close_menu(p_view, video, *s);
			p_view.dispatch_event(p_view._new_event("enterpictureinpicture", video, true, false), video);
			break;
		case P_MENU_SPEED:
			_set_menu(p_view, video, *s, false, true);
			break;
		case P_SPEED_LIST:
			break;
		case P_SPEED_HEADER:
			_set_menu(p_view, video, *s, true, false);
			break;
		case P_VOLUME_BOX:
		case P_VOLUME_BACKGROUND:
			break;
		default:
			if (p_part >= P_SPEED_ITEM && p_part <= P_SPEED_ITEM_LAST) {
				_close_menu(p_view, video, *s);
				p_view.media.video_set_rate(video, SPEED_RATES[p_part - P_SPEED_ITEM]);
				break;
			}
			_toggle_play(p_view, video); // the play button, and the picture and the space around the controls
			break;
	}
}

// Whether an entry of the overflow menu is in it just now (what the bar has room for is not).
bool VideoControls::_entry_visible(const State &p_state, int p_part) const {
	switch (p_part) {
		case P_MENU_PLAY:
			return p_state.hide_play;
		case P_MENU_FULLSCREEN:
			return p_state.hide_fullscreen;
		case P_MENU_DOWNLOAD:
			return p_state.show_download;
		case P_MENU_MUTE:
			return p_state.shown_tier < 2;
		case P_MENU_SPEED:
			return true;
		case P_MENU_PIP:
			return p_state.show_pip;
	}
	return false;
}

// The arrow keys of an open menu: the focus goes to the next or previous entry, and wraps.
void VideoControls::_move_focus(HtmlView &p_view, NodeId p_video, State &r_state, int p_direction) {
	const int first = r_state.speed_open ? P_SPEED_HEADER : P_MENU_PLAY;
	const int last = r_state.speed_open ? P_SPEED_ITEM_LAST : P_MENU_PIP;
	int at = r_state.focus_part;
	for (int tries = 0; tries <= last - first + 1; tries++) {
		at = at < first || at > last ? (p_direction > 0 ? first : last) : at + p_direction;
		if (at > last) {
			at = first;
		} else if (at < first) {
			at = last;
		}
		if (r_state.speed_open || _entry_visible(r_state, at)) {
			r_state.focus_part = at;
			break;
		}
	}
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
		if (kv.key != video && (kv.value.menu_open || kv.value.speed_open) && dom.is_alive(kv.key, kv.value.generation)) {
			_close_menu(p_view, kv.key, kv.value); // a press anywhere else closes an open menu
		}
		if (kv.key != video || !is_volume_part(part)) {
			kv.value.volume_focus = false; // the slider lets go of the focus when something else is pressed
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
	if ((s->menu_open || s->speed_open) && part != P_OVERFLOW && !is_menu_part(part)) {
		_close_menu(p_view, video, *s); // a press outside the menu closes it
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
		s->volume_focus = true; // Chrome keeps the slider open after it was used, until the focus moves on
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
	_activate(p_view, video, *s, released_part);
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
	if (s && s->built && (s->menu_open || s->speed_open) && p_event->get_keycode() != Key::ESCAPE) {
		// An open menu has the keys: the arrows move the focus, Enter and Space choose, Left goes back from the speed list.
		switch (p_event->get_keycode()) {
			case Key::UP:
				_move_focus(p_view, p_focus, *s, -1);
				return true;
			case Key::DOWN:
				_move_focus(p_view, p_focus, *s, 1);
				return true;
			case Key::HOME:
			case Key::END:
				s->focus_part = P_NONE;
				_move_focus(p_view, p_focus, *s, p_event->get_keycode() == Key::HOME ? 1 : -1);
				return true;
			case Key::ENTER:
			case Key::KP_ENTER:
			case Key::SPACE:
				if (!p_event->is_echo() && s->focus_part != P_NONE) {
					_activate(p_view, p_focus, *s, s->focus_part);
					_refresh(p_view, p_focus, *s);
				}
				return true;
			case Key::LEFT:
				if (s->speed_open) {
					_set_menu(p_view, p_focus, *s, true, false);
				}
				return true;
			case Key::RIGHT:
			case Key::J:
			case Key::K:
			case Key::L:
				return true; // (the video's own keys do not seek behind an open menu)
			default:
				break;
		}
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
			if (s && (s->menu_open || s->speed_open)) {
				_close_menu(p_view, p_focus, *s);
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

#endif // HTML_UI_VIDEO_CONTROLS_DISABLED

} // namespace HtmlUI
