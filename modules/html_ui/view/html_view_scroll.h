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
#include "../paint/display_list_builder.h"
#include "../style/style_engine.h"

#include "core/input/input_event.h"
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

	// Which part of which scrollbar the pointer is on, and what a press on one started (view/html_view_scroll.cpp).
	enum BarPart {
		PART_NONE,
		PART_THUMB,
		PART_TRACK_BEFORE, // the track between the start and the thumb
		PART_TRACK_AFTER,
		PART_BUTTON_START,
		PART_BUTTON_END,
		PART_BAR, // the rest of a styled bar
	};
	struct BarHit {
		BoxId box = INVALID_BOX;
		bool vertical = true;
		BarPart part = PART_NONE;
	};

private:
	friend class ::HtmlView;
	friend class ViewScrollbars;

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

	struct BarDrag {
		bool active = false; // the thumb is being dragged
		BoxId box = INVALID_BOX;
		bool vertical = true;
		float press = 0.0f; // the pointer's coordinate along the bar when it went down
		float start_scroll = 0.0f;
		float ratio = 0.0f; // scroll px per px of thumb travel
		// A held track click or button repeats.
		bool repeating = false;
		BarPart part = PART_NONE;
		double press_time = 0.0;
		double last_repeat = 0.0;
		Vector2 press_point;
	} drag;
	// A trackpad's pan gesture drives the scroll directly; when it stops the content coasts on (the system's own momentum events, where there are
	// any, make this unnecessary: project setting html_ui/scrolling/trackpad_momentum).
	struct Pan {
		bool active = false; // pan events are arriving
		bool coasting = false;
		BoxId box = INVALID_BOX;
		Vector2 accum; // moved since the last tick
		Vector2 velocity; // px per second
		double idle = 0.0;
	} pan;
	BarHit hover;
	static constexpr float OVERLAY_THUMB_SLOP = 3.0f; // px a pointer may miss a slim overlay thumb by
	static constexpr float TOUCH_THUMB_SLOP = 12.0f; // and a finger
	int touch_index = -1; // the finger that has a bar (its part is in `drag`), or -1
	bool _bar_hit(HtmlView &p_view, const Vector2 &p_point, BarHit &r_hit, float p_slop = OVERLAY_THUMB_SLOP);
	bool _bar_press(HtmlView &p_view, const Vector2 &p_position, float p_slop);
	bool _bar_release(HtmlView &p_view);
	void _bar_drag_to(HtmlView &p_view, const Vector2 &p_position);
	void _set_hover(HtmlView &p_view, const BarHit &p_hit);
	void _repeat_step(HtmlView &p_view);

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
	// One pan gesture step of the trackpad over p_box.
	void pan_step(HtmlView &p_view, BoxId p_box, const Vector2 &p_step);
	// Where p_box is going: the end of its animation, else where it is.
	Vector2 destination(HtmlView &p_view, BoxId p_box);
	void cancel(HtmlView &p_view, BoxId p_box);
	bool animating(NodeId p_node) const;

	// Hooks.
	void moved(HtmlView &p_view, BoxId p_box); // the offset changed (HtmlView::_scroll_box_by)
	bool needs_tick() const { return pan.active || pan.coasting || drag.repeating || !anims.is_empty() || !activities.is_empty(); }
	void idle(double p_delta) { clock += p_delta; } // a frame the view skipped: tick() would only have moved the clock
	void tick(HtmlView &p_view, double p_delta);
	void after_layout(HtmlView &p_view);
	void node_removed(NodeId p_node);
	void clear();
	double now() const { return clock; }

	// Scrollbar interaction: a press on a thumb drags it, on a track pages towards it, on a button steps; the pointer over a part puts it
	// in its :hover state. Each returns true when it took the event.
	bool bar_button(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event);
	bool bar_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event);
	// The same for a finger: one that goes down on a bar's thumb drags it (a finger's width of room round a slim overlay thumb), on a track or
	// a button it pages or steps and repeats while held. True while the finger belongs to a bar; the touch handler then leaves it alone.
	bool bar_touch_press(HtmlView &p_view, int p_index, const Vector2 &p_position);
	bool bar_touch_drag(HtmlView &p_view, int p_index, const Vector2 &p_position);
	bool bar_touch_release(HtmlView &p_view, int p_index);
	bool bar_touch_active(int p_index) const { return touch_index == p_index; }
	bool bar_dragging() const { return drag.active; }
	const BarHit &bar_hover() const { return hover; }
	const BarDrag &bar_drag() const { return drag; }
};

// The scrollbars' look and room: whether they are overlays or take room (the view's style, the project setting), the styles of the
// ::-webkit-scrollbar parts in the state a bar is in, and the thickness the layout reserves. One per view.
class ViewScrollbars : public ScrollbarProvider, public ScrollbarSource {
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
	static bool uses_custom(const ComputedStyle &p_style) { return p_style.scroll_anchor().scrollbar_width == 0 && p_style.inherited_ui().scrollbar_color_auto; }
	void thickness(NodeId p_node, const ComputedStyle &p_style, float &r_vertical, float &r_horizontal) override;
	bool describe(BoxId p_box, ScrollbarVisual &r_visual) override;
	// The geometry of the bars of a scroll container without the looks: what is drawn and what the pointer can hit.
	struct BarGeometry {
		bool present = false;
		bool vertical = true;
		bool overlay = false;
		Rect2 bar, track, thumb, button_start, button_end;
		Rect2 thumb_visual; // what is drawn of the thumb; the same as `thumb` except on Chrome's own bar, where the thumb is inset in the bar it is hit across
		bool thin = false; // scrollbar-width: thin on the plain bar
		bool start_disabled = false, end_disabled = false; // scrolled all the way to that end: its button does nothing
		float track_length = 0.0f; // along the bar
		float thumb_length = 0.0f;
		float range = 0.0f; // scrollable distance
	};
	struct Geometry {
		BarGeometry bars[2];
		Rect2 corner;
		const ComputedStyle *style = nullptr; // the container's, the document's being the root's
		NodeId styled = INVALID_NODE; // whose ::-webkit-scrollbar rules apply
		bool custom = false;
	};
	bool geometry(BoxId p_box, Geometry &r_geometry);
	// The colours of Chrome's own bar (and of the ones scrollbar-color sets) in the scheme of p_style.
	struct ScrollbarPalette {
		Color track, thumb, hover;
	};
	ScrollbarPalette palette(const ComputedStyle &p_style) const;
	static Rect2 _arrow_rect(const BarGeometry &p_bar, bool p_start, int *r_tip = nullptr, int *r_sizes = nullptr, int *r_size_count = nullptr);
	uint32_t part_state(BoxId p_box, bool p_vertical, int p_part) const;
	void clear_cache() { cache.clear(); }
};

// Where animations on scroll and view timelines are: reads the scroll positions and the layout (view/html_view_scroll.cpp).
// What looking up the source of scroll-driven animations cost since the last reset (tests count it, task 686): the sources looked up, the
// ancestors those lookups walked, and the lookups a kept source answered.
struct TimelineCounts {
	uint64_t resolves = 0;
	uint64_t ancestor_steps = 0;
	uint64_t cache_hits = 0;
};
TimelineCounts html_ui_timeline_counts();
void html_ui_reset_timeline_counts();

class ViewTimelines : public TimelineProvider {
	::HtmlView *view = nullptr;

	struct Source {
		BoxId scroller = INVALID_BOX; // 0: the document
		int axis = 1; // 0 x, 1 y
		bool view = false; // a view timeline: the subject's visibility in the scroller
		NodeId subject = INVALID_NODE;
		Length inset[2] = { Length::make(Length::AUTO), Length::make(Length::AUTO) };
	};
	BoxId nearest_scroller(NodeId p_node) const;
	bool find_named(NodeId p_from, const StringName &p_name, Source &r_source) const;
	bool resolve(NodeId p_subject, const TimelineRef &p_ref, Source &r_source) const;
	bool resolve_uncached(NodeId p_subject, const TimelineRef &p_ref, Source &r_source) const;
	// The sources found, by the element whose animation asked (task 686, VIEW-21): what a lookup answers changes only with the tree, the
	// styles of the ancestors or the boxes, and those move the style serial or the layout stamp, which empty this.
	struct KeptSource {
		TimelineRef ref;
		Source source;
	};
	mutable HashMap<NodeId, LocalVector<KeptSource>> kept_sources;
	mutable uint32_t kept_layout_stamp = 0;
	mutable uint32_t kept_style_serial = 0;

public:
	void init(::HtmlView *p_view) { view = p_view; }
	bool timeline_progress(NodeId p_subject, const AnimationDef &p_def, double &r_progress) override;
};

} // namespace HtmlUI
