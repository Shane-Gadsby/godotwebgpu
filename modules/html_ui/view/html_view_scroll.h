/**************************************************************************/
/*  html_view_scroll.h                                                    */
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
#include "../layout/layout_tree.h"

#include "core/math/vector2.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

class HtmlView;

// HtmlView, part four: scrolling beyond a plain offset change. One ScrollController per view, a friend of HtmlView, called from the
// input handlers (view/html_view_input.cpp) and from _frame(). It owns smooth scrolling (scroll-behavior and the animations
// that snapping and the scripts' scroll_to start), scroll snapping (scroll-snap-type and friends), the `scrollend`,
// `scrollsnapchange` and `scrollsnapchanging` events, and the scrollbars' dragging. See modules/html_ui/DESIGN.md "Scrolling".

namespace HtmlUI {

class ScrollController {
public:
	// What a scroll is for decides how snapping picks its target (CSS Scroll Snap 1, "Choosing Snap Positions").
	enum Source {
		SOURCE_WHEEL, // a direction: the next snap position that way
		SOURCE_KEY,
		SOURCE_STICK,
		SOURCE_PAGE, // a gamepad's page buttons, Page Up and Page Down
		SOURCE_PROGRAMMATIC, // an end position: the nearest snap position
		SOURCE_FOCUS,
		SOURCE_TOUCH, // an end position and a direction
		SOURCE_BAR,
	};
	enum Behavior {
		BEHAVIOR_AUTO, // scroll-behavior of the container
		BEHAVIOR_INSTANT,
		BEHAVIOR_SMOOTH,
	};
	// A scroll offset a snap area asks for on one axis.
	struct Candidate {
		float position = 0.0f;
		NodeId node = INVALID_NODE;
		bool stop_always = false;
	};
	struct SnapResult {
		Vector2 position;
		NodeId target[2] = { INVALID_NODE, INVALID_NODE }; // x (inline), y (block)
		bool snapped[2] = { false, false };
	};

private:
	friend class ::HtmlView;

	struct Anim {
		NodeId node = INVALID_NODE; // the scroll container's element; INVALID_NODE is the document
		Vector2 target;
		bool snap = false;
	};
	// A container that has scrolled lately: what is owed when it stops (a snap, then the events).
	struct Activity {
		NodeId node = INVALID_NODE;
		double last_moved = 0.0;
		bool snap_due = false;
		bool flush = false; // an animation just ended: finish without waiting
		bool moved_since_end = false;
		NodeId changing[2] = { INVALID_NODE, INVALID_NODE }; // the snap targets scrollsnapchanging last announced
		bool changing_valid = false;
	};
	struct Memory {
		NodeId target[2] = { INVALID_NODE, INVALID_NODE }; // what the container was last snapped to (x, y)
		bool known = false;
	};

	LocalVector<Anim> anims;
	LocalVector<Activity> activities;
	HashMap<NodeId, Memory> memory;
	double clock = 0.0;
	bool in_anim_tick = false;
	bool in_after_layout = false;

	// The drag of a scrollbar thumb (or the repeat of a track click or button), view/html_view_scroll.cpp.
	struct BarDrag {
		bool active = false;
		BoxId box = INVALID_BOX;
		bool vertical = true;
		float grab = 0.0f; // where in the thumb it was taken
		Vector2 start_scroll;
	} drag;

	Activity *_activity(NodeId p_node);
	Anim *_anim(NodeId p_node);
	void _remove_anim(NodeId p_node);
	void _start_anim(HtmlView &p_view, BoxId p_box, const Vector2 &p_target, bool p_snap, const SnapResult *p_result);
	bool _busy(HtmlView &p_view, NodeId p_node, BoxId p_box) const;
	void _finish(HtmlView &p_view, Activity &p_activity, bool &r_restarted);
	void _fire_snap_event(HtmlView &p_view, const char *p_type, NodeId p_node, const NodeId p_targets[2]);
	bool _listens(HtmlView &p_view, NodeId p_node, const char *p_type) const;
	static NodeId _node_of(HtmlView &p_view, BoxId p_box);
	static BoxId _box_of(HtmlView &p_view, NodeId p_node);
	static Vector2 _current(HtmlView &p_view, BoxId p_box);
	void _collect(HtmlView &p_view, BoxId p_box, LocalVector<Candidate> r_candidates[2], Vector2 &r_port, Vector2 &r_max);

public:
	// The style that says how p_box snaps (the root's or its body's for the document), or null when it does not.
	static const ComputedStyle *snap_style(HtmlView &p_view, BoxId p_box);
	bool snaps(HtmlView &p_view, BoxId p_box) const { return snap_style(p_view, p_box) != nullptr; }
	// Chooses where a scroll that starts at p_start and would end at p_end (moving in direction p_dir per axis: -1, 0 or 1) comes to
	// rest. False when the container snaps on neither axis.
	bool compute_snap(HtmlView &p_view, BoxId p_box, const Vector2 &p_start, const Vector2 &p_end, const Vector2 &p_dir, SnapResult &r_result);
	// The offset that puts p_node's snap area at its snap alignment on one axis (0 x, 1 y), or false when it is not a snap area there.
	bool snap_position_of(HtmlView &p_view, BoxId p_box, NodeId p_node, int p_axis, float &r_position);

	// Scrolls the container by p_delta the way input does: smoothly when asked, to a snap position when it snaps. False when it did not move.
	bool scroll_by(HtmlView &p_view, BoxId p_box, const Vector2 &p_delta, Source p_source, Behavior p_behavior = BEHAVIOR_AUTO);
	bool scroll_to(HtmlView &p_view, BoxId p_box, const Vector2 &p_position, Source p_source, Behavior p_behavior = BEHAVIOR_AUTO);
	// A touch released at p_velocity (px/s, the finger's): the snap position it lands on, or false when the container does not snap.
	bool fling(HtmlView &p_view, BoxId p_box, const Vector2 &p_velocity);
	// Where p_box is going: the end of its animation, else where it is.
	Vector2 destination(HtmlView &p_view, BoxId p_box);
	void cancel(HtmlView &p_view, BoxId p_box);
	bool animating(NodeId p_node) const;

	// Hooks.
	void moved(HtmlView &p_view, BoxId p_box); // the offset changed (HtmlView::_scroll_box_by)
	void tick(HtmlView &p_view, double p_delta);
	void after_layout(HtmlView &p_view);
	void node_removed(NodeId p_node);
	void clear();
	double now() const { return clock; }
};

// The scrollbars' look and room: whether they are overlays or take room (the view's style, the project setting), the styles of the
// ::-webkit-scrollbar parts in the state a bar is in, and the thickness the layout reserves. One per view.
class ViewScrollbars : public ScrollbarProvider {
public:
	// Chrome's classic scrollbar thicknesses on Linux and Windows, in px.
	static constexpr float THICKNESS_AUTO = 15.0f;
	static constexpr float THICKNESS_THIN = 10.0f;

private:
	::HtmlView *view = nullptr;
	struct CacheEntry {
		bool valid = false;
		bool styled = false;
		ComputedStyle style;
	};
	HashMap<uint64_t, CacheEntry> cache;
	uint32_t cache_serial = 0;

public:
	void init(::HtmlView *p_view) { view = p_view; }
	bool classic() const;
	// Whether any style rule has a part of the scrollbar to style.
	bool has_custom_rules() const;
	// The style of a part of the bar of p_node in the given state (SB_STATE_*), or null when no rule styles it.
	const ComputedStyle *part_style(NodeId p_node, PseudoElement p_part, uint32_t p_state);
	// Whether p_style (of a scroll container) gets the bars its ::-webkit-scrollbar rules style, not standard ones.
	static bool uses_custom(const ComputedStyle &p_style) { return p_style.scrollbar_width == 0 && p_style.scrollbar_color_auto; }
	void thickness(NodeId p_node, const ComputedStyle &p_style, float &r_vertical, float &r_horizontal) override;
	void clear_cache() { cache.clear(); }
};

} // namespace HtmlUI
