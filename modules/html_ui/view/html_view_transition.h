/**************************************************************************/
/*  html_view_transition.h                               */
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
	bool ready_emitted = false;
	bool finished = false;
	bool skipped = false;
	PackedStringArray names;

protected:
	static void _bind_methods();

public:
	// Ends the transition now: the page shows its new state at once. The update callback has run by then (or still runs, when it
	// was not started yet), the animations stop, `finished` is emitted.
	void skip_transition();
	bool is_finished() const { return finished; }
	bool is_skipped() const { return skipped; }
	// The names of the groups the transition has: "root" first, then the elements with a view-transition-name.
	PackedStringArray get_names() const { return names; }
};

namespace HtmlUI {

// View transitions of one HtmlView (view/html_view_transition.cpp): a snapshot of the page and of each element with a
// view-transition-name before a change, the change, and the animation from the old state to the new one. Both states are captured the way the
// drag image is (the part of the display list that belongs to the element, replayed into canvas items that outlive the layout
// they came from). While it runs the page is hidden and a tree of elements the view adds to the DOM, the pseudo-elements,
// styles and animates the snapshots through the ordinary cascade.
class ViewTransitions {
	struct Snapshot {
		Rect2 rect; // Where the element was, in the unscrolled document.
		CanvasPainter *painter = nullptr;
		RID item; // Moved, scaled and faded each frame.
		RID holder; // The recorded snapshot, its top left at the origin.
		DisplayList list; // What was recorded (the painter keeps pointing at it).
		// The fonts the text was drawn with: the glyph atlases the recorded items sample go with them, and the view frees its fonts when it
		// reloads its @font-face rules (as the transition's own stylesheet makes it do).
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
	};
	struct Named {
		String name;
		BoxId box = INVALID_BOX;
		NodeId node = INVALID_NODE;
		Rect2 rect;
	};

	Ref<HtmlViewTransition> current;
	LocalVector<Entry> entries;
	Ref<CssStyleSheet> sheet; // The user agent rules of the pseudo-elements, and the keyframes of the groups.
	NodeId overlay_root = INVALID_NODE;
	RID content_holder; // The page's own canvas items go here while a transition runs, hidden.
	RID overlay_item;
	bool active = false;
	bool update_running = false;
	int frames = 0;

	bool _collect_named(HtmlView &p_view, LocalVector<Named> &r_out) const;
	void _capture(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, const Rect2 &p_rect, Snapshot &r_snapshot);
	void _extract(HtmlView &p_view, const LocalVector<Named> &p_named, int p_only, DisplayList &r_out) const;
	void _free_snapshot(Snapshot &p_snapshot);
	void _build_tree(HtmlView &p_view);
	void _build_visuals(HtmlView &p_view);
	void _sync_visuals(HtmlView &p_view);
	String _make_sheet(HtmlView &p_view) const;
	void _end(HtmlView &p_view, bool p_skipped, bool p_repaint);

public:
	// Starts a transition: captures the old state, runs p_update, captures the new one and starts the animations.
	Ref<HtmlViewTransition> start(HtmlView &p_view, const Callable &p_update);
	// After each update: places the snapshots, ends the transition when its pseudo-elements stopped animating.
	void tick(HtmlView &p_view);
	void skip(HtmlView &p_view, HtmlViewTransition *p_transition);
	// The canvas item the page's own items are recorded under.
	RID paint_parent(RID p_default) const { return content_holder.is_valid() ? content_holder : p_default; }
	bool is_active() const { return active; }
	Ref<HtmlViewTransition> get_current() const { return active ? current : Ref<HtmlViewTransition>(); }
	CssStyleSheet *get_sheet() const { return active ? sheet.ptr() : nullptr; }
	// The document went away or the view is being freed: drops everything.
	void clear(HtmlView &p_view);
};

} // namespace HtmlUI
