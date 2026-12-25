/**************************************************************************/
/*  html_view_transition.h                                                */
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
#include "../paint/canvas_painter.h"
#include "../paint/display_list.h"
#include "css_style_sheet.h"

#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "core/variant/callable.h"

class HtmlView;
class HtmlViewTransition;

namespace HtmlUI {
class ViewTransitions;
}

// The object HtmlView.start_view_transition() returns (CSS View Transitions 1, the ViewTransition interface): the transition's
// signals, and a way to skip it. See modules/html_ui/DESIGN.md "View transitions".
class HtmlViewTransition : public RefCounted {
	GDCLASS(HtmlViewTransition, RefCounted);

	friend class HtmlView;
	friend class HtmlUI::ViewTransitions;

	ObjectID view_id;
	bool update_done = false;
	bool ready_emitted = false;
	bool finished = false;
	bool skipped = false;
	PackedStringArray names;
	Vector<String> types; // the transition's active types (:active-view-transition-type()), in the order they were added
	// What an update callback returned that the transition waits for (a coroutine's state, a Signal's object), kept alive until it is done.
	Variant pending_result;
	// The objects the wait_*() Signals belong to: each emits "done" once when its event has happened (now, if it already had).
	enum Promise { PROMISE_UPDATE_DONE,
		PROMISE_READY,
		PROMISE_FINISHED,
		PROMISE_COUNT };
	LocalVector<Ref<RefCounted>> waiting[PROMISE_COUNT];
	LocalVector<Ref<RefCounted>> retired; // emitted, and alive until the deferred emission ran

	Variant _update_awaited(const Variant **p_args, int p_argcount, Callable::CallError &r_error);
	Signal _wait(Promise p_which);
	bool _is_settled(Promise p_which) const;
	void _settle(Promise p_which);
	void _mark_update_done(); // the update callback is done (it returned, or what it returned completed)
	void _mark_ready();
	void _mark_finished(bool p_skipped);
	void _types_changed();

protected:
	static void _bind_methods();

public:
	// Ends the transition now: the page shows its new state at once. The update callback has run by then (or still runs, when it
	// was not started yet), the animations stop, `finished` is emitted.
	void skip_transition();
	bool is_finished() const { return finished; }
	bool is_skipped() const { return skipped; }
	bool is_ready() const { return ready_emitted; }
	bool is_update_callback_done() const { return update_done; }
	// Signals to `await` that work however late they are asked for: each emits once when the event has happened, at once (next idle frame) if it
	// already had. `ready` is never emitted by a transition that was skipped before its animations started; wait_ready() then fires as well, and
	// is_skipped() says why.
	Signal wait_update_callback_done() { return _wait(PROMISE_UPDATE_DONE); }
	Signal wait_ready() { return _wait(PROMISE_READY); }
	Signal wait_finished() { return _wait(PROMISE_FINISHED); }
	// The names of the groups the transition has: "root" first, then the elements with a view-transition-name.
	PackedStringArray get_names() const { return names; }
	// The types of the transition (View Transitions 2): `html:active-view-transition-type(slide)` matches the document element while it has
	// one of them, so one set of rules can animate a forwards and a backwards page change differently. They can change until the transition ends.
	PackedStringArray get_types() const;
	void set_types(const PackedStringArray &p_types);
	void add_type(const String &p_type);
	void remove_type(const String &p_type);
	bool has_type(const String &p_type) const;
	void clear_types();
};

namespace HtmlUI {

// View transitions of one HtmlView (view/html_view_transition.cpp): a snapshot of the page and of each element with a
// view-transition-name before a change, the change, and the animation from the old state to the new one. Both states are captured the way the
// drag image is (the part of the display list that belongs to the element, replayed into canvas items that outlive the layout
// they came from). While it runs the page is hidden and a tree of elements the view adds to the DOM, the pseudo-elements,
// styles and animates the snapshots through the ordinary cascade.
class ViewTransitions {
public:
	// The name and code of the two shaders the images composite with, for the export baker (task 203).
	static void get_shader_codes(Vector<Pair<String, String>> &r_codes);

	// What transitions did, counted for tests (HtmlView::get_view_transition_stats_for_test()).
	struct Stats {
		uint32_t snapshots_made = 0; // a snapshot's viewport, canvas and painter made
		uint32_t snapshots_updated = 0; // a live snapshot kept and brought up to date in place
		uint32_t snapshots_redrawn = 0; // of those, the ones whose picture changed (the viewport rendered again)
		uint32_t sheets_made = 0; // times the user agent sheet was written and handed to the style engine
	};

private:
	struct Snapshot {
		Rect2 rect; // Where the element was, in the unscrolled document.
		CanvasPainter *painter = nullptr;
		// The recorded snapshot is drawn once into a texture (a transparent viewport of its own, `scale` device pixels per CSS pixel), and the
		// image is that texture on a quad: the image fades as the one picture it is (its parts do not blend with each other), and scales the way
		// a browser's snapshot does.
		RID viewport;
		RID canvas;
		RID holder; // The recorded items, in the viewport's canvas, the snapshot's top left at the origin.
		RID item; // The quad: moved, scaled and faded each frame.
		RID material; // Its shader: how the image composites (see ViewTransitions::_sync_visuals()).
		float scale = 1.0f;
		Vector2i pixels; // the viewport's size, in device pixels
		DisplayList list; // What was recorded (the painter keeps pointing at it).
		// The fonts the text was drawn with: the glyph atlases the recorded items sample go with them, and the view frees its fonts when it
		// reloads its @font-face rules.
		LocalVector<Ref<RefCounted>> fonts;
	};
	struct Entry {
		String name;
		bool is_root = false;
		bool has_old = false;
		bool has_new = false;
		Snapshot old_snapshot;
		Snapshot new_snapshot;
		Rect2 old_viewport_rect; // Where it is in the view (document scroll applied).
		Rect2 new_viewport_rect;
		NodeId group = INVALID_NODE;
		NodeId pair = INVALID_NODE;
		NodeId old_element = INVALID_NODE;
		NodeId new_element = INVALID_NODE;
		RID group_item;
		// old and new add (plus-lighter, in the pair's own isolated group): one quad draws both, a shader sums them.
		RID pair_item;
		RID pair_material;
	};
	struct Named {
		String name;
		BoxId box = INVALID_BOX;
		NodeId node = INVALID_NODE;
		Rect2 rect;
	};

	Ref<HtmlViewTransition> current;
	LocalVector<Entry> entries;
	Ref<CssStyleSheet> sheet; // The user agent rules of the pseudo-elements, and the keyframes of the groups: written again by each transition.
	bool sheet_registered = false; // the view's sheet entries hold it (they keep it after the transition: its rules match nothing then)
	NodeId overlay_root = INVALID_NODE;
	RID content_holder; // The page's own canvas items go here while a transition runs, hidden.
	RID overlay_item;
	RID backdrop_item; // The page's canvas background colour, behind the images (what shows through an image that is not opaque)
	RID over_shader; // premultiplied image over what is below, with an opacity
	RID pair_shader; // the sum of the old and the new image, each placed by its own transform (mix-blend-mode: plus-lighter)
	bool active = false;
	bool update_running = false;
	bool queued = false; // start() was called: the old state is captured, and the update callback runs, at the next frame
	Callable queued_update;
	bool swapping = false; // the old page's `pageswap` event is being dispatched (see before_load())
	bool reveal_due = false; // a page was loaded: `pagereveal` is dispatched after its first update
	// A transition that was skipped before it began still runs its update callback, at the next frame (as a browser does), then finishes.
	struct Orphan {
		Ref<HtmlViewTransition> transition;
		Callable update;
	};
	LocalVector<Orphan> orphans;
	bool pending_update = false; // the update callback returned something to wait for: the page is frozen on the old state meanwhile
	bool before_ok = false;
	bool navigating = false; // pending_update, because the page is being replaced by another (see before_load())
	uint64_t pending_since = 0;
	int frames = 0;
	uint64_t live_serial = 0; // the display list the new images were last recorded from
	Stats stats;

	bool _collect_named(HtmlView &p_view, LocalVector<Named> &r_out) const;
	void _capture(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, const Rect2 &p_rect, Snapshot &r_snapshot);
	void _extract(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, DisplayList &r_out) const;
	void _free_snapshot(Snapshot &p_snapshot);
	void _update_snapshot(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, const Rect2 &p_rect, Snapshot &r_snapshot, RID p_parent);
	String _make_sheet(HtmlView &p_view) const;
	void _install_sheet(HtmlView &p_view);
	void _record(HtmlView &p_view, Snapshot &r_snapshot, RID p_parent);
	void _ensure_shaders();
	void _refresh_new(HtmlView &p_view);
	void _set_geometry(HtmlView &p_view, Entry &r_entry);
	void _build_tree(HtmlView &p_view);
	void _build_visuals(HtmlView &p_view);
	void _sync_visuals(HtmlView &p_view);
	void _end(HtmlView &p_view, bool p_skipped, bool p_repaint);
	void _freeze(HtmlView &p_view);
	bool _capture_old(HtmlView &p_view);
	void _begin_animation(HtmlView &p_view, const Ref<HtmlViewTransition> &p_transition);
	void _begin_queued(HtmlView &p_view);
	void _drop_queued(HtmlView &p_view, bool p_run_update);
	void _run_orphans(HtmlView &p_view);
	void _sync_state(HtmlView &p_view);
	void _dispatch_page_event(HtmlView &p_view, const char *p_type, const Ref<HtmlViewTransition> &p_transition);

public:
	// Tests: the snapshots' painters keep a digest of what they recorded (CanvasPainter::set_record_digest()), set before a transition starts.
	static inline bool record_digests_for_test = false;
	// Tests: what the painter of one entry's snapshot (p_new: the new one) recorded, kept up to date in place, and what a painter made from
	// the same list in one go records. False when the entry has no such snapshot.
	bool snapshot_digests_for_test(HtmlView &p_view, int p_entry, bool p_new, uint64_t &r_kept, uint64_t &r_fresh);
	// Starts a transition. At the next frame the old state is captured, p_update runs, the new state is captured and the animations start; until
	// then nothing has been captured, so changes made right after this call are in the old state, as with document.startViewTransition().
	Ref<HtmlViewTransition> start(HtmlView &p_view, const Callable &p_update, const PackedStringArray &p_types = PackedStringArray());
	// A transition's types changed: the selectors that read them restyle.
	void types_changed(HtmlView &p_view, HtmlViewTransition *p_transition);
	// After each update: places the snapshots, ends the transition when its pseudo-elements stopped animating.
	bool needs_tick() const { return active || queued || reveal_due || !orphans.is_empty(); }
	void tick(HtmlView &p_view);
	// A page is about to replace the one the view shows (HtmlView.load_html_string()). When both opt in with `@view-transition { navigation: auto }`
	// the old page is captured now and held on screen; navigation_commit(), after the new page's first update, captures it and animates.
	void before_load(HtmlView &p_view, const String &p_html);
	void navigation_commit(HtmlView &p_view);
	bool is_navigating() const { return navigating; }
	// What the update callback returned has completed: the new state is captured and the animations start.
	void update_finished(HtmlView &p_view, HtmlViewTransition *p_transition);
	void skip(HtmlView &p_view, HtmlViewTransition *p_transition);
	// The canvas item the page's own items are recorded under.
	RID paint_parent(RID p_default) const { return content_holder.is_valid() ? content_holder : p_default; }
	bool is_active() const { return active; }
	Ref<HtmlViewTransition> get_current() const { return active || queued || swapping ? current : Ref<HtmlViewTransition>(); }
	CssStyleSheet *get_sheet() const { return sheet_registered ? sheet.ptr() : nullptr; }
	const Stats &get_stats() const { return stats; }
	// The document went away or the view is being freed: drops everything.
	void clear(HtmlView &p_view);
};

} // namespace HtmlUI
