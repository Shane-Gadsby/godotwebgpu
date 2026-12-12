/**************************************************************************/
/*  video_controls.h                                                      */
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

#include "../dom/html_dom.h"

#include "core/input/input_event.h"
#include "core/templates/hash_map.h"

class HtmlView;

namespace HtmlUI {

// The controls of <video controls> (task 233): Chrome 159's media control bar, drawn from parts like the form controls are.
//
// Every <video controls> gets a tree of internal elements (Node::internal, tagged `-godot-pe-<name>`), children of the video that
// the page cannot see and that selectors reach only through `::-webkit-media-controls-*` (Chrome's names for the parts it exposes:
// `video::-webkit-media-controls-panel`, `-play-button`, `-current-time-display`, `-time-remaining-display`, `-timeline`,
// `-mute-button`, `-volume-slider`, `-fullscreen-button`, ...) and `::-godot-media-*` (the rest: the track and thumb of the sliders,
// the spacer). The look is the user agent rules at the end of style/ua_media.css, so an author restyles or hides a part
// (`video::-webkit-media-controls-fullscreen-button { display: none }`) with a rule, as in Chrome. The parts are laid out as
// absolutely positioned children of the video's replaced box and painted above its picture.
//
// What the parts show (time text, how far the timeline is, the volume, the play or pause icon) is written here each frame as text,
// classes (`pause`, `muted`) and inline style; what they do is here too: a press on a button acts on release, the timeline and the
// volume slider are dragged, a click on the picture plays or pauses, the keys of a focused video seek and change the volume, and the
// panel hides after 2.5 s without the pointer while the video plays.
class VideoControls {
public:
	enum Part {
		P_ROOT,
		P_ENCLOSURE,
		P_PANEL,
		P_BUTTONS,
		P_PLAY,
		P_CURRENT,
		P_REMAINING,
		P_SPACER,
		P_VOLUME_BOX,
		P_VOLUME_BACKGROUND,
		P_VOLUME_SLIDER,
		P_VOLUME_TRACK,
		P_VOLUME_BEFORE,
		P_VOLUME_AFTER,
		P_VOLUME_THUMB,
		P_MUTE,
		P_FULLSCREEN,
		P_OVERFLOW,
		P_TIMELINE,
		P_TIMELINE_TRACK,
		P_TIMELINE_BEFORE,
		P_TIMELINE_AFTER,
		P_TIMELINE_THUMB,
		P_MENU,
		P_MENU_PLAY,
		P_MENU_MUTE,
		P_MENU_FULLSCREEN,
		P_COUNT,
		P_NONE = -1,
	};

private:
	enum Drag : uint8_t {
		DRAG_NONE,
		DRAG_TIMELINE,
		DRAG_VOLUME,
	};
	struct State {
		uint32_t generation = 0;
		NodeId parts[P_COUNT];
		bool built = false;
		Drag drag = DRAG_NONE;
		bool resume_after_drag = false;
		int pressed = P_NONE; // the button the primary button went down on
		double idle = 0.0; // seconds since the pointer was last over the video
		bool hidden = false;
		bool menu_open = false; // the overflow menu
		int shown_menu = -1;
		int shown_tier = -1;
		bool hide_play = false, hide_fullscreen = false;
		String shown_menu_play, shown_menu_mute, shown_menu_fullscreen;
		bool on_control = false; // the pointer is on a button or slider of the bar
		// What the parts show, to write only what changed.
		String shown_current, shown_remaining;
		int shown_timeline = -1, shown_volume = -1;
		int shown_class = -1;
		double last_click_time = -1000.0;
		State() {
			for (int i = 0; i < P_COUNT; i++) {
				parts[i] = INVALID_NODE;
			}
		}
	};
	HashMap<NodeId, State> states;
	uint64_t parts_version = UINT64_MAX;
	double clock = 0.0;
	bool focus_ring_hidden = false;

	void _build(HtmlView &p_view, NodeId p_video, State &r_state);
	void _remove(HtmlView &p_view, NodeId p_video, State &r_state);
	void _refresh(HtmlView &p_view, NodeId p_video, State &r_state);
	void _set_class(Dom &p_dom, NodeId p_part, const String &p_class);
	void _set_style(Dom &p_dom, NodeId p_part, const String &p_style);
	void _set_text(Dom &p_dom, NodeId p_part, const String &p_text);
	NodeId _video_of(const Dom &p_dom, NodeId p_node, int *r_part = nullptr) const;
	bool _fraction_in(HtmlView &p_view, NodeId p_track, const Vector2 &p_position, double &r_fraction) const;
	void _drag_to(HtmlView &p_view, NodeId p_video, State &p_state, const Vector2 &p_position);
	void _toggle_play(HtmlView &p_view, NodeId p_video);
	void _toggle_mute(HtmlView &p_view, NodeId p_video);
	void _seek_by(HtmlView &p_view, NodeId p_video, double p_seconds);
	void _toggle_fullscreen(HtmlView &p_view, NodeId p_video);
	void _close_menu(HtmlView &p_view, NodeId p_video, State &r_state);

public:
	static String format_time(double p_seconds, double p_duration_for_width);

	// Makes, updates and drops the parts of the view's videos once the DOM changed.
	void sync_parts(HtmlView &p_view);
	// After a layout: which controls fit the width the video got. True when that changed a part (the caller lays out again).
	bool fit_parts(HtmlView &p_view);
	// Every frame: the time and the timeline follow playback, the panel hides after a while.
	void tick(HtmlView &p_view, double p_delta);
	// A part of a video's controls (or the video with controls itself) under the pointer.
	bool mouse_press(HtmlView &p_view, NodeId p_hit, const Ref<InputEventMouseButton> &p_event);
	bool mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event);
	bool mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event);
	bool key_down(HtmlView &p_view, NodeId p_focus, const Ref<InputEventKey> &p_event);
	// The pointer is over p_node: the controls of its video show.
	void pointer_over(HtmlView &p_view, NodeId p_node);
	bool has_controls(const Dom &p_dom, NodeId p_video) const;
	void clear();

	static bool is_part_tag(const StringName &p_tag);
	// The video fills the view (the top layer, `video:-godot-top-layer` in style/ua_media.css) or goes back.
	void set_fullscreen(HtmlView &p_view, NodeId p_video, bool p_fullscreen);
	static bool is_fullscreen(const Dom &p_dom, NodeId p_video);
};

} // namespace HtmlUI
