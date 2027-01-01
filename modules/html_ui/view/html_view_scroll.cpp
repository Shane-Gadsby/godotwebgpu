/**************************************************************************/
/*  html_view_scroll.cpp                                                  */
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

#include "html_view_scroll.h"

#include "../dom/html_limits.h"
#include "../layout/layout_frame.h"
#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/math/math_funcs.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// Helpers

namespace {

const float SNAP_EPSILON = 0.5f;
const float PROXIMITY_RATIO = 0.33f; // a proximity snap happens when the scroll would end this close to a snap position (of the snapport)
const float SCROLL_END_DELAY = 0.1f; // seconds without movement before `scrollend`
const float SMOOTH_RATE = 14.0f; // 1/s: how fast an animation closes the distance
const float FLING_DECAY = 4.0f; // 1/s: the touch inertia's, which a snapping fling predicts the end of
const double BAR_REPEAT_DELAY = 0.25; // s: a held scrollbar button or track click waits this long, then repeats (Chrome's autoscroll timer)
const double BAR_REPEAT_INTERVAL = 0.05; // s
const float BAR_BUTTON_STEP = 40.0f; // px per click of a scrollbar button (Chrome's line step)
const float FLING_MIN_SPEED = 60.0f; // px/s: slower than that is a drag that stopped, not a fling

int sign_of(float p_v) {
	return p_v > 0.0f ? 1 : (p_v < 0.0f ? -1 : 0);
}

// How a snap container's logical axes lie on the page (Writing Modes 4, 6.1): which physical axis the inline axis is on, and for each
// physical axis whether the start of the logical axis on it is at the far side (the right, the bottom). scroll-snap-type's block and inline,
// and scroll-snap-align's start and end, mean these.
struct SnapFlow {
	bool inline_on_x = true;
	bool start_far[2] = { false, false }; // x, y
};

SnapFlow snap_flow(uint8_t p_frame, bool p_rtl) {
	// The physical sides (0 top, 1 right, 2 bottom, 3 left) the block start and the inline start are on.
	int block_start, inline_start;
	switch (p_frame) {
		case FRAME_RL:
			block_start = 1;
			inline_start = p_rtl ? 2 : 0;
			break;
		case FRAME_LR:
			block_start = 3;
			inline_start = p_rtl ? 2 : 0;
			break;
		case FRAME_SLR:
			block_start = 3;
			inline_start = p_rtl ? 0 : 2;
			break;
		default:
			block_start = 0;
			inline_start = p_rtl ? 1 : 3;
			break;
	}
	SnapFlow f;
	f.inline_on_x = p_frame == FRAME_H;
	const int x_side = f.inline_on_x ? inline_start : block_start;
	const int y_side = f.inline_on_x ? block_start : inline_start;
	f.start_far[0] = x_side == 1;
	f.start_far[1] = y_side == 2;
	return f;
}

// Whether scroll-snap-type snaps the physical axis (0 x, 1 y) of a container laid out in p_flow.
bool snaps_axis(const ComputedStyle &p_style, const SnapFlow &p_flow, int p_axis) {
	switch (p_style.scroll_anchor().scroll_snap_axis) {
		case 1:
			return p_axis == 0;
		case 2:
			return p_axis == 1;
		case 3: // block
			return p_flow.inline_on_x ? p_axis == 1 : p_axis == 0;
		case 4: // inline
			return p_flow.inline_on_x ? p_axis == 0 : p_axis == 1;
		case 5:
			return true;
		default:
			return false;
	}
}

} // namespace

NodeId ScrollController::_node_of(HtmlView &p_view, BoxId p_box) {
	if (p_box == 0 || p_box >= p_view.layout_tree.boxes.size()) {
		return INVALID_NODE;
	}
	return p_view.layout_tree.boxes[p_box].node;
}

BoxId ScrollController::_box_of(HtmlView &p_view, NodeId p_node) {
	if (p_node == INVALID_NODE) {
		return p_view.layout_tree.boxes.is_empty() ? INVALID_BOX : 0;
	}
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(p_node);
	return it ? it->value : INVALID_BOX;
}

Vector2 ScrollController::_current(HtmlView &p_view, BoxId p_box) {
	return p_box == 0 ? p_view.document_scroll : p_view.layout_tree.boxes[p_box].scroll_offset;
}

ScrollController::Activity *ScrollController::_activity(NodeId p_node) {
	for (Activity &a : activities) {
		if (a.node == p_node) {
			return &a;
		}
	}
	Activity a;
	a.node = p_node;
	a.last_moved = clock;
	activities.push_back(a);
	return &activities[activities.size() - 1];
}

ScrollController::Anim *ScrollController::_anim(NodeId p_node) {
	for (Anim &a : anims) {
		if (a.node == p_node) {
			return &a;
		}
	}
	return nullptr;
}

bool ScrollController::animating(NodeId p_node) const {
	for (const Anim &a : anims) {
		if (a.node == p_node) {
			return true;
		}
	}
	return false;
}

void ScrollController::_remove_anim(NodeId p_node) {
	for (uint32_t i = 0; i < anims.size(); i++) {
		if (anims[i].node == p_node) {
			anims.remove_at(i);
			return;
		}
	}
}

Vector2 ScrollController::destination(HtmlView &p_view, BoxId p_box) {
	if (const Anim *a = _anim(_node_of(p_view, p_box))) {
		return a->target;
	}
	return _current(p_view, p_box);
}

void ScrollController::cancel(HtmlView &p_view, BoxId p_box) {
	_remove_anim(_node_of(p_view, p_box));
}

bool ScrollController::_listens(HtmlView &p_view, NodeId p_node, const char *p_type) const {
	// (only `scrollsnapchanging` is asked about: its names are made once, not from text on each call)
	static const StringName snap_type("scrollsnapchanging"), snap_attribute("on:scrollsnapchanging");
	const bool snap = strcmp(p_type, "scrollsnapchanging") == 0;
	const NodeId n = p_node == INVALID_NODE ? p_view._root_element() : p_node;
	if (n == INVALID_NODE || !p_view.dom.is_alive(n)) {
		return false;
	}
	const StringName type = snap ? snap_type : StringName(p_type);
	if (const Vector<HtmlView::Listener> *l = p_view.listeners.getptr(n)) {
		for (const HtmlView::Listener &li : *l) {
			if (li.type == type) {
				return true;
			}
		}
	}
	return p_view.dom.has_attribute(n, snap ? snap_attribute : StringName(String("on:") + p_type));
}

// ---------------------------------------------------------------------------------------------------------------------
// Snapping

const ComputedStyle *ScrollController::snap_style(HtmlView &p_view, BoxId p_box) {
	if (p_box == INVALID_BOX || p_box >= p_view.layout_tree.boxes.size()) {
		return nullptr;
	}
	const ComputedStyle *st = nullptr;
	if (p_box == 0) {
		st = p_view._style_of(p_view._root_element());
		if (!st || st->scroll_anchor().scroll_snap_axis == 0) {
			st = p_view._style_of(p_view.dom.get_body()); // the root's overflow is visible: the body stands for the viewport
		}
	} else {
		const Box &b = p_view.layout_tree.boxes[p_box];
		if (b.anonymous || !b.style || !b.style->is_scroll_container()) {
			return nullptr;
		}
		st = b.style;
	}
	return st && st->scroll_anchor().scroll_snap_axis != 0 ? st : nullptr;
}

void ScrollController::_collect(HtmlView &p_view, BoxId p_box, LocalVector<Candidate> r_candidates[2], Vector2 &r_port, Vector2 &r_max) {
	const LayoutTree &tree = p_view.layout_tree;
	const ComputedStyle *st = snap_style(p_view, p_box);
	ERR_FAIL_NULL(st);
	r_port = p_view._scrollport_size(p_box);
	r_max = p_view._max_scroll(p_box);
	float pad[4]; // top, right, bottom, left
	for (int i = 0; i < 4; i++) {
		const Length &l = st->scroll_anchor().scroll_padding.v[i];
		pad[i] = l.kind == Length::AUTO ? 0.0f : l.resolve(i % 2 == 0 ? r_port.y : r_port.x);
	}
	const Vector2 origin = p_box == 0 ? Vector2() : tree.boxes[p_box].scrollport_rect().position;
	const SnapFlow flow = snap_flow(tree.boxes[p_box].frame, st->direction == DIRECTION_RTL);
	const Vector2 window_origin = tree.boxes[p_box].scroll_min; // a container whose content reaches before its origin (vertical-rl) scrolls from there
	LocalVector<BoxId> stack;
	for (BoxId c = tree.boxes[p_box].first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
		stack.push_back(c);
	}
	while (!stack.is_empty()) {
		if (UpdateBudget::exceeded()) {
			break; // the update ran out of time (task 201): snap with the areas found so far
		}
		const BoxId x = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = tree.boxes[x];
		if (bx.type == BOX_TEXT) {
			continue;
		}
		if (bx.node != INVALID_NODE && !bx.anonymous && bx.style && bx.pseudo == PSEUDO_ELEMENT_NONE) {
			for (int axis = 0; axis < 2; axis++) {
				// [0] is the block axis, [1] the inline axis; start and end are the container's: where its start is at the far side (an
				// inline axis in right-to-left text, a block axis in vertical-rl), an area's start edge is the one at its right or bottom.
				int align = bx.style->scroll_anchor().scroll_snap_align[(axis == 0) == flow.inline_on_x ? 1 : 0];
				if (align == 0) {
					continue;
				}
				if (flow.start_far[axis] && align != 3) {
					align = 3 - align;
				}
				const float lead = bx.style->scroll_anchor().scroll_margin[axis == 0 ? 3 : 0];
				const float trail = bx.style->scroll_anchor().scroll_margin[axis == 0 ? 1 : 2];
				const float a0 = bx.border_rect.position[axis] - origin[axis] - lead;
				const float a1 = bx.border_rect.position[axis] + bx.border_rect.size[axis] - origin[axis] + trail;
				const float pad_start = axis == 0 ? pad[3] : pad[0];
				const float pad_end = axis == 0 ? pad[1] : pad[2];
				float pos = 0.0f;
				switch (align) {
					case 1:
						pos = a0 - pad_start;
						break;
					case 2:
						pos = a1 - (r_port[axis] - pad_end);
						break;
					default:
						pos = (a0 + a1) * 0.5f - (pad_start + (r_port[axis] - pad_start - pad_end) * 0.5f);
						break;
				}
				Candidate c;
				c.position = CLAMP(pos - window_origin[axis], 0.0f, r_max[axis]);
				c.node = bx.node;
				c.stop_always = bx.style->scroll_anchor().scroll_snap_stop == 1;
				r_candidates[axis].push_back(c);
			}
		}
		// A nested scroll container owns the snap areas inside it.
		if (bx.style && bx.type != BOX_INLINE && bx.style->is_scroll_container()) {
			continue;
		}
		for (BoxId c = bx.first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
			stack.push_back(c);
		}
	}
}

// Picks among the candidates of one axis; -1 for none.
static int pick_candidate(const LocalVector<ScrollController::Candidate> &p_candidates, float p_start, float p_end, int p_dir, bool p_mandatory, float p_port) {
	int best = -1;
	float best_distance = INFINITY;
	for (int pass = 0; pass < 2 && best < 0; pass++) {
		for (uint32_t i = 0; i < p_candidates.size(); i++) {
			const float pos = p_candidates[i].position;
			if (pass == 0 && p_dir != 0 && (p_dir > 0 ? pos <= p_start + SNAP_EPSILON : pos >= p_start - SNAP_EPSILON)) {
				continue; // not in the direction of the scroll
			}
			const float d = Math::abs(pos - p_end);
			if (d < best_distance) {
				best_distance = d;
				best = (int)i;
			}
		}
		if (p_dir == 0) {
			break;
		}
	}
	if (best < 0) {
		return -1;
	}
	// A scroll cannot pass a snap area that asks to stop (scroll-snap-stop: always).
	const float chosen = p_candidates[best].position;
	if (p_dir != 0 && Math::abs(chosen - p_start) > SNAP_EPSILON) { // only a scroll with a direction can be stopped
		const int travel = sign_of(chosen - p_start);
		float nearest = INFINITY;
		for (uint32_t i = 0; i < p_candidates.size(); i++) {
			const ScrollController::Candidate &c = p_candidates[i];
			const float pos = c.position;
			if (!c.stop_always || (int)i == best) {
				continue;
			}
			const bool between = travel > 0 ? (pos > p_start + SNAP_EPSILON && pos < chosen - SNAP_EPSILON) : (pos < p_start - SNAP_EPSILON && pos > chosen + SNAP_EPSILON);
			if (between && Math::abs(pos - p_start) < nearest) {
				nearest = Math::abs(pos - p_start);
				best = (int)i;
			}
		}
	}
	if (!p_mandatory && Math::abs(p_candidates[best].position - p_end) > p_port * PROXIMITY_RATIO) {
		return -1;
	}
	return best;
}

bool ScrollController::compute_snap(HtmlView &p_view, BoxId p_box, const Vector2 &p_start, const Vector2 &p_end, const Vector2 &p_dir, SnapResult &r_result) {
	const ComputedStyle *st = snap_style(p_view, p_box);
	if (!st) {
		return false;
	}
	LocalVector<Candidate> cands[2];
	Vector2 port, max;
	_collect(p_view, p_box, cands, port, max);
	r_result = SnapResult();
	r_result.position = p_end.clamp(Vector2(), max);
	for (int axis = 0; axis < 2; axis++) {
		if (!snaps_axis(*st, snap_flow(p_view.layout_tree.boxes[p_box].frame, st->direction == DIRECTION_RTL), axis)) {
			continue;
		}
		const int pick = pick_candidate(cands[axis], p_start[axis], r_result.position[axis], sign_of(p_dir[axis]), st->scroll_anchor().scroll_snap_strict == 1, port[axis]);
		if (pick >= 0) {
			r_result.position[axis] = cands[axis][pick].position;
			r_result.target[axis] = cands[axis][pick].node;
			r_result.snapped[axis] = true;
		}
	}
	return true;
}

bool ScrollController::snap_position_of(HtmlView &p_view, BoxId p_box, NodeId p_node, int p_axis, float &r_position) {
	if (!snap_style(p_view, p_box)) {
		return false;
	}
	LocalVector<Candidate> cands[2];
	Vector2 port, max;
	_collect(p_view, p_box, cands, port, max);
	for (const Candidate &c : cands[p_axis]) {
		if (c.node == p_node) {
			r_position = c.position;
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Moving

void ScrollController::_start_anim(HtmlView &p_view, BoxId p_box, const Vector2 &p_target, bool p_snap, const SnapResult *p_result) {
	const NodeId node = _node_of(p_view, p_box);
	Anim *a = _anim(node);
	if (!a) {
		Anim n;
		n.node = node;
		anims.push_back(n);
		a = &anims[anims.size() - 1];
	}
	a->target = p_target;
	a->snap = p_snap;
	p_view._rouse();
	Activity *act = _activity(node);
	act->last_moved = clock;
	if (p_snap && p_result && _listens(p_view, node, "scrollsnapchanging")) {
		if (!act->changing_valid || act->changing[0] != p_result->target[0] || act->changing[1] != p_result->target[1]) {
			act->changing[0] = p_result->target[0];
			act->changing[1] = p_result->target[1];
			act->changing_valid = true;
			_fire_snap_event(p_view, "scrollsnapchanging", node, p_result->target);
		}
	}
	p_view.queue_update();
}

bool ScrollController::scroll_by(HtmlView &p_view, BoxId p_box, const Vector2 &p_delta, Source p_source, Behavior p_behavior) {
	if (p_box == INVALID_BOX || p_box >= p_view.layout_tree.boxes.size()) {
		return false;
	}
	const Vector2 base = destination(p_view, p_box);
	return scroll_to(p_view, p_box, base + p_delta, p_source, p_behavior);
}

bool ScrollController::scroll_to(HtmlView &p_view, BoxId p_box, const Vector2 &p_position, Source p_source, Behavior p_behavior) {
	if (p_box == INVALID_BOX || p_box >= p_view.layout_tree.boxes.size()) {
		return false;
	}
	const Vector2 max = p_view._max_scroll(p_box);
	const Vector2 cur = _current(p_view, p_box);
	const Vector2 base = destination(p_view, p_box);
	Vector2 target = p_position.clamp(Vector2(), max);
	bool smooth = p_behavior == BEHAVIOR_SMOOTH;
	if (p_behavior == BEHAVIOR_AUTO && p_source != SOURCE_WHEEL && p_source != SOURCE_STICK && p_source != SOURCE_TOUCH && p_source != SOURCE_BAR) {
		const ComputedStyle *cs = p_box == 0 ? p_view._style_of(p_view._root_element()) : p_view.layout_tree.boxes[p_box].style;
		smooth = cs && cs->scroll_anchor().scroll_behavior == 1;
	}
	bool snapped = false;
	SnapResult sr;
	if (snap_style(p_view, p_box) && p_source != SOURCE_BAR) { // a dragged thumb moves freely; the snap comes when it is let go
		Vector2 dir;
		const Vector2 delta = target - base;
		if (p_source == SOURCE_WHEEL || p_source == SOURCE_KEY || p_source == SOURCE_STICK || p_source == SOURCE_PAGE || p_source == SOURCE_TOUCH) {
			dir = Vector2((float)sign_of(delta.x), (float)sign_of(delta.y));
		}
		if (compute_snap(p_view, p_box, base, target, dir, sr)) {
			target = sr.position;
			snapped = sr.snapped[0] || sr.snapped[1];
			if (snapped && p_behavior != BEHAVIOR_INSTANT) {
				smooth = true; // snapping eases, as it does in browsers
			}
		}
	}
	if (!smooth) {
		_remove_anim(_node_of(p_view, p_box));
		return p_view._scroll_box_by(p_box, target - cur);
	}
	if ((target - cur).length() < 0.01f && !animating(_node_of(p_view, p_box))) {
		return false;
	}
	_start_anim(p_view, p_box, target, snapped, snapped ? &sr : nullptr);
	return true;
}

bool ScrollController::fling(HtmlView &p_view, BoxId p_box, const Vector2 &p_velocity) {
	if (!snap_style(p_view, p_box)) {
		return false;
	}
	const Vector2 cur = _current(p_view, p_box);
	Vector2 end = cur;
	Vector2 dir;
	for (int axis = 0; axis < 2; axis++) {
		if (Math::abs(p_velocity[axis]) >= FLING_MIN_SPEED) {
			end[axis] = cur[axis] - p_velocity[axis] / FLING_DECAY; // the finger moves the content: the scroll goes the other way
			dir[axis] = (float)-sign_of(p_velocity[axis]);
		}
	}
	SnapResult sr;
	if (!compute_snap(p_view, p_box, cur, end, dir, sr)) {
		return false;
	}
	if ((sr.position - cur).length() > 0.01f) {
		_start_anim(p_view, p_box, sr.position, true, &sr);
	}
	return true;
}

void ScrollController::pan_step(HtmlView &p_view, BoxId p_box, const Vector2 &p_step) {
	if (pan.box != p_box) {
		pan = Pan();
	}
	pan.box = p_box;
	pan.active = true;
	pan.coasting = false;
	pan.idle = 0.0;
	pan.accum += p_step;
	scroll_by(p_view, p_box, p_step, SOURCE_WHEEL, BEHAVIOR_INSTANT);
}

void ScrollController::moved(HtmlView &p_view, BoxId p_box) {
	p_view._rouse();
	const NodeId node = _node_of(p_view, p_box);
	Activity *a = _activity(node);
	a->last_moved = clock;
	a->moved_since_end = true;
	if (!in_anim_tick) {
		a->snap_due = true;
	}
	if (snap_style(p_view, p_box) && _listens(p_view, node, "scrollsnapchanging") && !animating(node)) {
		SnapResult sr;
		const Vector2 cur = _current(p_view, p_box);
		if (compute_snap(p_view, p_box, cur, cur, Vector2(), sr)) {
			a = _activity(node);
			if (!a->changing_valid || a->changing[0] != sr.target[0] || a->changing[1] != sr.target[1]) {
				a->changing[0] = sr.target[0];
				a->changing[1] = sr.target[1];
				a->changing_valid = true;
				_fire_snap_event(p_view, "scrollsnapchanging", node, sr.target);
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Time

bool ScrollController::_busy(HtmlView &p_view, NodeId p_node, BoxId p_box) const {
	if (animating(p_node)) {
		return true;
	}
	if (p_view.rare.is_made() && p_view.rare->touch.box == p_box && (p_view.rare->touch.active || p_view.rare->touch.inertia)) {
		return true;
	}
	return (drag.active || drag.repeating) && drag.box == p_box;
}

void ScrollController::_fire_snap_event(HtmlView &p_view, const char *p_type, NodeId p_node, const NodeId p_targets[2]) {
	const NodeId target = p_node == INVALID_NODE ? p_view._root_element() : p_node;
	if (target == INVALID_NODE || !p_view.dom.is_alive(target)) {
		return;
	}
	Ref<HtmlEvent> ev = p_view._new_event(p_type, target, p_node == INVALID_NODE, false);
	if (p_targets[0] != INVALID_NODE && p_view.dom.is_alive(p_targets[0])) {
		ev->snap_inline = p_targets[0];
		ev->snap_inline_generation = p_view.dom.get(p_targets[0]).generation;
	}
	if (p_targets[1] != INVALID_NODE && p_view.dom.is_alive(p_targets[1])) {
		ev->snap_block = p_targets[1];
		ev->snap_block_generation = p_view.dom.get(p_targets[1]).generation;
	}
	p_view.dispatch_event(ev, target);
}

void ScrollController::_finish(HtmlView &p_view, Activity &p_activity, bool &r_restarted) {
	r_restarted = false;
	const BoxId box = _box_of(p_view, p_activity.node);
	if (box == INVALID_BOX) {
		return;
	}
	const bool snaps_here = snap_style(p_view, box) != nullptr;
	SnapResult sr;
	const Vector2 cur = _current(p_view, box);
	bool have = snaps_here && compute_snap(p_view, box, cur, cur, Vector2(), sr);
	if (have && p_activity.snap_due && (sr.position - cur).length() > SNAP_EPSILON) {
		// What the scroll left behind is not at rest on a snap position: ease there, then finish.
		Activity *a = _activity(p_activity.node);
		a->snap_due = false;
		a->changing_valid = p_activity.changing_valid;
		a->changing[0] = p_activity.changing[0];
		a->changing[1] = p_activity.changing[1];
		_start_anim(p_view, box, sr.position, true, &sr);
		r_restarted = true;
		return;
	}
	if (have) {
		Memory &m = memory[p_activity.node];
		if (!m.known || m.target[0] != sr.target[0] || m.target[1] != sr.target[1]) {
			const bool announce = m.known;
			m.known = true;
			m.target[0] = sr.target[0];
			m.target[1] = sr.target[1];
			if (announce) {
				_fire_snap_event(p_view, "scrollsnapchange", p_activity.node, sr.target);
			}
		}
	}
	if (p_activity.moved_since_end) {
		const NodeId target = p_activity.node == INVALID_NODE ? p_view._root_element() : p_activity.node;
		p_view._fire("scrollend", target, p_activity.node == INVALID_NODE, false);
	}
}

void ScrollController::tick(HtmlView &p_view, double p_delta) {
	clock += p_delta;
	if (pan.active && p_delta > 0.0) {
		if (pan.accum != Vector2()) {
			pan.velocity = pan.velocity.lerp(pan.accum / (float)p_delta, 0.5f);
			pan.accum = Vector2();
			pan.idle = 0.0;
		} else {
			pan.idle += p_delta;
			if (pan.idle >= 0.06) {
				pan.active = false;
				const bool momentum = ProjectSettings::get_singleton() && (interaction_setting_int("html_ui/scrolling/trackpad_momentum", 0) != 0);
				if (momentum && pan.velocity.length() > FLING_MIN_SPEED && pan.box < p_view.layout_tree.boxes.size()) {
					if (!fling(p_view, pan.box, -pan.velocity)) { // a snapping container picks where to land; the rest coasts
						pan.coasting = true;
					}
				}
			}
		}
	}
	if (pan.coasting) {
		const bool moved_on = p_view._scroll_box_by(pan.box, pan.velocity * (float)p_delta);
		pan.velocity *= Math::exp(-FLING_DECAY * (float)p_delta);
		if (!moved_on || pan.velocity.length() < 12.0f) {
			pan = Pan();
		}
	}
	if (drag.repeating && clock - drag.press_time >= BAR_REPEAT_DELAY && clock - drag.last_repeat >= BAR_REPEAT_INTERVAL) {
		drag.last_repeat = clock; // a held track click or button keeps going
		_repeat_step(p_view);
	}
	if (!anims.is_empty()) {
		const float k = 1.0f - Math::exp(-SMOOTH_RATE * (float)p_delta);
		in_anim_tick = true;
		for (int i = (int)anims.size() - 1; i >= 0; i--) {
			if (i >= (int)anims.size()) {
				continue; // a handler of `scroll` started or stopped another animation
			}
			const Anim s = anims[i];
			const BoxId box = _box_of(p_view, s.node);
			bool done = false;
			if (box == INVALID_BOX || box >= p_view.layout_tree.boxes.size()) {
				done = true;
			} else {
				const Vector2 diff = s.target - _current(p_view, box);
				if (diff.length() < 0.5f) {
					p_view._scroll_box_by(box, diff);
					done = true;
				} else if (!p_view._scroll_box_by(box, diff * k)) {
					done = true;
				}
			}
			if (done) {
				_remove_anim(s.node);
				if (Activity *a = _activity(s.node)) {
					a->flush = true;
					a->snap_due = false;
				}
			}
		}
		in_anim_tick = false;
		p_view.queue_update();
	}
	if (activities.is_empty()) {
		return;
	}
	LocalVector<Activity> due;
	for (int i = (int)activities.size() - 1; i >= 0; i--) {
		Activity &a = activities[i];
		const BoxId box = _box_of(p_view, a.node);
		if (box == INVALID_BOX) {
			activities.remove_at(i);
			continue;
		}
		if (_busy(p_view, a.node, box)) {
			a.last_moved = clock;
			a.flush = false;
			continue;
		}
		if (a.flush || clock - a.last_moved >= SCROLL_END_DELAY - 1e-6) {
			due.push_back(a);
			activities.remove_at(i);
		}
	}
	for (int i = (int)due.size() - 1; i >= 0; i--) {
		bool restarted = false;
		_finish(p_view, due[i], restarted);
	}
}

void ScrollController::after_layout(HtmlView &p_view) {
	// A layout change keeps a snap container on the element it was snapped to (CSS Scroll Snap 1, "Re-snapping After Layout
	// Changes"), and puts a mandatory one that has no memory on its nearest snap position. Done quietly: no scroll event.
	LocalVector<NodeId> gone;
	for (const KeyValue<NodeId, Memory> &kv : memory) {
		const BoxId box = _box_of(p_view, kv.key);
		if (box == INVALID_BOX || !snap_style(p_view, box)) {
			gone.push_back(kv.key);
		}
	}
	for (NodeId n : gone) {
		memory.erase(n);
	}
	for (BoxId box : p_view.layout_tree.scroll_containers) {
		if (box >= p_view.layout_tree.boxes.size() || !snap_style(p_view, box)) {
			continue;
		}
		const NodeId node = _node_of(p_view, box);
		if (animating(node) || _busy(p_view, node, box)) {
			continue;
		}
		const ComputedStyle *st = snap_style(p_view, box);
		Memory &m = memory[node];
		Vector2 cur = _current(p_view, box);
		Vector2 goal = cur;
		bool have_goal = false;
		if (m.known) {
			for (int axis = 0; axis < 2; axis++) {
				float pos = 0.0f;
				if (m.target[axis] != INVALID_NODE && p_view.dom.is_alive(m.target[axis]) && snap_position_of(p_view, box, m.target[axis], axis, pos)) {
					goal[axis] = pos;
					have_goal = true;
				}
			}
		} else if (st->scroll_anchor().scroll_snap_strict == 1) {
			SnapResult sr;
			if (compute_snap(p_view, box, cur, cur, Vector2(), sr)) {
				goal = sr.position;
				have_goal = true;
				m.known = true;
				m.target[0] = sr.target[0];
				m.target[1] = sr.target[1];
			}
		} else {
			SnapResult sr;
			if (compute_snap(p_view, box, cur, cur, Vector2(), sr)) {
				m.known = true;
				m.target[0] = sr.target[0];
				m.target[1] = sr.target[1];
			}
		}
		if (have_goal && (goal - cur).length() > 0.01f) {
			goal = goal.clamp(Vector2(), p_view._max_scroll(box));
			p_view._set_scroll_quiet(box, goal);
		}
	}
}

void ScrollController::node_removed(NodeId p_node) {
	_remove_anim(p_node);
	for (uint32_t i = 0; i < activities.size(); i++) {
		if (activities[i].node == p_node) {
			activities.remove_at(i);
			break;
		}
	}
	memory.erase(p_node);
}

void ScrollController::clear() {
	anims.clear();
	activities.clear();
	memory.clear();
	drag = BarDrag();
}

// ---------------------------------------------------------------------------------------------------------------------
// Scrollbars: room and styles

bool ViewScrollbars::classic() const {
	if (view->scrollbar_style != HtmlView::SCROLLBAR_STYLE_AUTO) {
		return view->scrollbar_style == HtmlView::SCROLLBAR_STYLE_CLASSIC;
	}
	return interaction_setting_int("html_ui/scrollbars/style", 0) == 1;
}

bool ViewScrollbars::has_custom_rules() const {
	return view->style_engine.has_pseudo_rules_for(PSEUDO_ELEMENT_SCROLLBAR);
}

const ComputedStyle *ViewScrollbars::part_style(NodeId p_node, PseudoElement p_part, uint32_t p_state) {
	if (p_node == INVALID_NODE || !view->dom.is_alive(p_node) || !view->style_engine.has_pseudo_rules_for(p_part)) {
		return nullptr;
	}
	const uint32_t serial = view->style_engine.get_style_serial();
	if (serial != cache_serial) {
		cache.clear();
		cache_serial = serial;
	}
	const uint64_t key = (uint64_t(p_node) << 24) | (uint64_t(p_part) << 16) | (p_state & 0xffff);
	CacheEntry &e = cache[key];
	if (!e.valid) {
		e.valid = true;
		ComputedStyle st;
		if (view->style_engine.compute_part_style(view->dom, view->style_result, p_node, p_part, p_state, st)) {
			e.style = st;
			e.style.display = e.style.display == DISPLAY_INLINE ? DISPLAY_BLOCK : e.style.display; // a part is a box of its own: block by default
			e.styled = true;
		}
	}
	return e.styled ? &e.style : nullptr;
}

void ViewScrollbars::thickness(NodeId p_node, const ComputedStyle &p_style, float &r_vertical, float &r_horizontal) {
	r_vertical = r_horizontal = 0.0f;
	if (p_style.scroll_anchor().scrollbar_width == 2) {
		return; // scrollbar-width: none
	}
	if (uses_custom(p_style) && has_custom_rules()) {
		const NodeId styled = p_node == INVALID_NODE ? view->_root_element() : p_node;
		if (const ComputedStyle *v = part_style(styled, PSEUDO_ELEMENT_SCROLLBAR, SB_STATE_VERTICAL)) {
			const ComputedStyle *h = part_style(styled, PSEUDO_ELEMENT_SCROLLBAR, SB_STATE_HORIZONTAL);
			r_vertical = v->display == DISPLAY_NONE ? 0.0f : (v->width.kind == Length::FIXED && !v->width.has_percent() ? v->width.px : THICKNESS_AUTO);
			r_horizontal = (h ? h->display == DISPLAY_NONE : v->display == DISPLAY_NONE) ? 0.0f : ((h ? h->height : v->height).kind == Length::FIXED && !(h ? h->height : v->height).has_percent() ? (h ? h->height : v->height).px : THICKNESS_AUTO);
			return;
		}
	}
	if (classic()) {
		r_vertical = r_horizontal = p_style.scroll_anchor().scrollbar_width == 1 ? THICKNESS_THIN : THICKNESS_AUTO;
	}
}

uint32_t ViewScrollbars::part_state(BoxId p_box, bool p_vertical, int p_part) const {
	uint32_t state = p_vertical ? SB_STATE_VERTICAL : SB_STATE_HORIZONTAL;
	const ScrollController &sc = view->scroller;
	const bool on_bar = sc.hover.box == p_box && sc.hover.vertical == p_vertical && sc.hover.part != ScrollController::PART_NONE;
	const bool dragged = sc.drag.box == p_box && sc.drag.vertical == p_vertical;
	if (p_part == ScrollController::PART_BUTTON_START) {
		state |= SB_STATE_START;
	} else if (p_part == ScrollController::PART_BUTTON_END) {
		state |= SB_STATE_END;
	}
	if (on_bar && (p_part == ScrollController::PART_BAR || sc.hover.part == p_part || (p_part == ScrollController::PART_TRACK_BEFORE && sc.hover.part == ScrollController::PART_TRACK_AFTER))) {
		state |= SB_STATE_HOVER;
	}
	if (dragged && ((sc.drag.active && p_part == ScrollController::PART_THUMB) || (sc.drag.repeating && sc.drag.part == p_part))) {
		state |= SB_STATE_ACTIVE | SB_STATE_HOVER;
	}
	return state;
}

bool ViewScrollbars::geometry(BoxId p_box, Geometry &r_geometry) {
	const LayoutTree &t = view->layout_tree;
	if (p_box >= t.boxes.size()) {
		return false;
	}
	const Box &b = t.boxes[p_box];
	const bool doc = p_box == 0;
	const ComputedStyle *st = nullptr;
	const ComputedStyle *root_style = view->_style_of(view->_root_element());
	NodeId styled = INVALID_NODE;
	Rect2 pr;
	Vector2 size, offset;
	if (doc) {
		if (!root_style) {
			return false;
		}
		st = view->style_result.viewport_style(view->dom); // the root's, or the body's it was passed up from
		styled = view->_root_element();
		pr = Rect2(0, 0, t.viewport_width, t.viewport_height);
		size = t.document_scroll_size;
		offset = view->document_scroll;
	} else {
		if (!b.style || b.anonymous || b.node == INVALID_NODE || b.node == view->_root_element() || !b.style->is_scroll_container()) {
			return false;
		}
		st = b.style;
		styled = b.node;
		pr = b.padding_rect();
		size = b.scroll_size;
		offset = b.scroll_offset;
	}
	if (st->scroll_anchor().scrollbar_width == 2) {
		return false;
	}
	const bool ys = st->specified_overflow_y() == OVERFLOW_SCROLL, ya = st->specified_overflow_y() == OVERFLOW_AUTO;
	const bool xs = st->specified_overflow_x() == OVERFLOW_SCROLL, xa = st->specified_overflow_x() == OVERFLOW_AUTO;
	if (!ys && !ya && !xs && !xa) {
		return false;
	}
	const bool rtl = root_style && (doc ? root_style->direction == DIRECTION_RTL : st->direction == DIRECTION_RTL);
	const EdgeSizes &room = b.scrollbar;
	const float tv = rtl ? room.left : room.right;
	const float th = room.bottom;
	const bool room_v = tv > 0.0f, room_h = th > 0.0f;
	const Vector2 port = pr.size - Vector2(room.left + room.right, room.top + room.bottom);
	const Vector2 max = view->_max_scroll(p_box);
	const bool over_y = size.y > port.y + 0.5f, over_x = size.x > port.x + 0.5f;
	const bool classic_bars = room_v || room_h;
	r_geometry = Geometry();
	r_geometry.style = st;
	r_geometry.styled = styled;
	r_geometry.custom = classic_bars && uses_custom(*st) && has_custom_rules() && part_style(styled, PSEUDO_ELEMENT_SCROLLBAR, SB_STATE_VERTICAL) != nullptr;
	BarGeometry &v = r_geometry.bars[0];
	BarGeometry &h = r_geometry.bars[1];
	v.vertical = true;
	h.vertical = false;
	v.range = max.y;
	h.range = max.x;
	const float min_thumb_default = 20.0f;
	if (classic_bars) {
		v.present = room_v && (ys || (ya && over_y));
		h.present = room_h && (xs || (xa && over_x));
		const float vx = rtl ? pr.position.x : pr.position.x + pr.size.x - tv;
		v.bar = Rect2(vx, pr.position.y, tv, MAX(0.0f, pr.size.y - (room_h ? th : 0.0f)));
		h.bar = Rect2(pr.position.x + (room_v && rtl ? tv : 0.0f), pr.position.y + pr.size.y - th, MAX(0.0f, pr.size.x - (room_v ? tv : 0.0f)), th);
		if (room_v && room_h) {
			r_geometry.corner = Rect2(vx, pr.position.y + pr.size.y - th, tv, th);
		}
		for (int i = 0; i < 2; i++) {
			BarGeometry &g = r_geometry.bars[i];
			if (!g.present) {
				continue;
			}
			const bool vertical = g.vertical;
			g.start_disabled = (vertical ? offset.y : offset.x) <= 0.5f;
			g.end_disabled = (vertical ? offset.y : offset.x) >= g.range - 0.5f;
			float start_len = 0.0f, end_len = 0.0f;
			const ComputedStyle *thumb_style = nullptr;
			if (r_geometry.custom) {
				for (int k = 0; k < 2; k++) {
					const ComputedStyle *bs = part_style(styled, PSEUDO_ELEMENT_SCROLLBAR_BUTTON, part_state(p_box, vertical, k == 0 ? ScrollController::PART_BUTTON_START : ScrollController::PART_BUTTON_END));
					float len = 0.0f;
					if (bs && bs->display != DISPLAY_NONE) {
						const Length &l = vertical ? bs->height : bs->width;
						len = l.kind == Length::FIXED && !l.has_percent() ? l.px : (vertical ? g.bar.size.x : g.bar.size.y);
					}
					(k == 0 ? start_len : end_len) = len;
				}
				thumb_style = part_style(styled, PSEUDO_ELEMENT_SCROLLBAR_THUMB, part_state(p_box, vertical, ScrollController::PART_THUMB));
			}
			const float bar_len = vertical ? g.bar.size.y : g.bar.size.x;
			if (!r_geometry.custom) {
				start_len = end_len = vertical ? tv : th; // Chrome's own bar: a square button at each end
			}
			// Chrome halves a bar too short for two buttons between them, in whole pixels.
			const float half = r_geometry.custom ? bar_len * 0.5f : Math::floor(bar_len * 0.5f);
			start_len = MIN(start_len, half);
			end_len = MIN(end_len, half);
			if (vertical) {
				g.button_start = Rect2(g.bar.position.x, g.bar.position.y, g.bar.size.x, start_len);
				g.button_end = Rect2(g.bar.position.x, g.bar.position.y + g.bar.size.y - end_len, g.bar.size.x, end_len);
				g.track = Rect2(g.bar.position.x, g.bar.position.y + start_len, g.bar.size.x, MAX(0.0f, g.bar.size.y - start_len - end_len));
				g.track_length = g.track.size.y;
			} else {
				g.button_start = Rect2(g.bar.position.x, g.bar.position.y, start_len, g.bar.size.y);
				g.button_end = Rect2(g.bar.position.x + g.bar.size.x - end_len, g.bar.position.y, end_len, g.bar.size.y);
				g.track = Rect2(g.bar.position.x + start_len, g.bar.position.y, MAX(0.0f, g.bar.size.x - start_len - end_len), g.bar.size.y);
				g.track_length = g.track.size.x;
			}
			if (!r_geometry.custom) {
				// Chrome's thumb sits inset in the track (3 px, 2 px thin), is that much shorter at each end, rounds its length and floors
				// its position; what the pointer hits is the thumb's length across the whole bar.
				const bool thin = st->scroll_anchor().scrollbar_width == 1;
				const float thickness = vertical ? tv : th;
				const float inset = thin ? 2.0f : 3.0f;
				const float inner = g.track_length - 2.0f * inset;
				g.thin = thin;
				if ((vertical ? over_y : over_x) && inner > 0.0f) {
					const float port_len = vertical ? port.y : port.x;
					const float extent = vertical ? size.y : size.x;
					const float min_len = thin ? 11.0f : 17.0f;
					g.thumb_length = CLAMP(Math::round(inner * port_len / MAX(extent, 1.0f)), MIN(min_len, inner), inner);
					const float travel = inner - g.thumb_length;
					const float scrolled = vertical ? offset.y : offset.x;
					const float along = g.range > 0.0f ? Math::floor(CLAMP(scrolled / g.range, 0.0f, 1.0f) * travel) : 0.0f;
					g.track_length = inner; // what a drag's ratio is measured over
					if (vertical) {
						const float y = g.track.position.y + inset + along;
						g.thumb = Rect2(g.bar.position.x, y, g.bar.size.x, g.thumb_length);
						g.thumb_visual = Rect2(g.bar.position.x + inset, y, thickness - 2.0f * inset, g.thumb_length);
					} else {
						const float x = g.track.position.x + inset + along;
						g.thumb = Rect2(x, g.bar.position.y, g.thumb_length, g.bar.size.y);
						g.thumb_visual = Rect2(x, g.bar.position.y + inset, g.thumb_length, thickness - 2.0f * inset);
					}
				} else if ((vertical ? over_y : over_x) && inner <= 0.0f && g.track_length >= 1.0f && Math::fmod(g.track_length, 2.0f) == 1.0f) {
					// A track too short to hold the thumb inset on both ends: Chrome still draws a one pixel line of it in the middle when the track is an odd
					// number of pixels (and nothing when it is even). The thumb the pointer hits is the whole track.
					const float mid = Math::floor(g.track_length * 0.5f);
					g.thumb_length = g.track_length;
					if (vertical) {
						g.thumb = Rect2(g.bar.position.x, g.track.position.y, g.bar.size.x, g.track_length);
						g.thumb_visual = Rect2(g.bar.position.x + inset, g.track.position.y + mid, thickness - 2.0f * inset, 1.0f);
					} else {
						g.thumb = Rect2(g.track.position.x, g.bar.position.y, g.track_length, g.bar.size.y);
						g.thumb_visual = Rect2(g.track.position.x + mid, g.bar.position.y + inset, 1.0f, thickness - 2.0f * inset);
					}
				} else {
					g.track_length = MAX(inner, 0.0f);
				}
				continue;
			}
			if ((vertical ? over_y : over_x) && g.track_length > 0.0f) {
				float min_len = min_thumb_default;
				float margin_before = 0.0f, margin_after = 0.0f;
				if (thumb_style) {
					const Length &ml = vertical ? thumb_style->min_height : thumb_style->min_width;
					if (ml.kind == Length::FIXED && !ml.has_percent() && ml.px > 0.0f) {
						min_len = ml.px;
					}
					margin_before = vertical ? thumb_style->margin[3].resolve(0.0f) : thumb_style->margin[0].resolve(0.0f);
					margin_after = vertical ? thumb_style->margin[1].resolve(0.0f) : thumb_style->margin[2].resolve(0.0f);
				}
				const float port_len = vertical ? port.y : port.x;
				const float extent = vertical ? size.y : size.x;
				g.thumb_length = CLAMP(g.track_length * port_len / MAX(extent, 1.0f), MIN(min_len, g.track_length), g.track_length);
				const float travel = g.track_length - g.thumb_length;
				const float f = g.range > 0.0f ? CLAMP((vertical ? offset.y : offset.x) / g.range, 0.0f, 1.0f) : 0.0f;
				if (vertical) {
					g.thumb = Rect2(g.track.position.x + margin_before, g.track.position.y + travel * f, MAX(0.0f, g.track.size.x - margin_before - margin_after), g.thumb_length);
				} else {
					g.thumb = Rect2(g.track.position.x + travel * f, g.track.position.y + margin_before, g.thumb_length, MAX(0.0f, g.track.size.y - margin_before - margin_after));
				}
				g.thumb_visual = g.thumb;
			}
		}
		return v.present || h.present || r_geometry.corner.size.x > 0.0f;
	}
	// Overlay: a thin thumb beside the edge, over the content, no track.
	const float w = st->scroll_anchor().scrollbar_width == 1 ? 4.0f : 6.0f;
	v.overlay = h.overlay = true;
	v.present = (ys || ya) && over_y && pr.size.y > 0.0f;
	h.present = (xs || xa) && over_x && pr.size.x > 0.0f;
	if (v.present) {
		const float len = MAX(24.0f, pr.size.y * pr.size.y / size.y);
		const float f = max.y > 0.0f ? CLAMP(offset.y / max.y, 0.0f, 1.0f) : 0.0f;
		v.bar = v.track = Rect2(rtl ? pr.position.x + 2.0f : pr.position.x + pr.size.x - 2.0f - w, pr.position.y, w, pr.size.y);
		v.thumb = v.thumb_visual = Rect2(v.bar.position.x, pr.position.y + 2.0f + (pr.size.y - 4.0f - len) * f, w, len);
		v.track_length = pr.size.y;
		v.thumb_length = len;
	}
	if (h.present) {
		const float len = MAX(24.0f, pr.size.x * pr.size.x / size.x);
		const float f = max.x > 0.0f ? CLAMP(offset.x / max.x, 0.0f, 1.0f) : 0.0f;
		h.bar = h.track = Rect2(pr.position.x, pr.position.y + pr.size.y - 2.0f - w, pr.size.x, w);
		h.thumb = h.thumb_visual = Rect2(pr.position.x + 2.0f + (pr.size.x - 4.0f - len) * f, h.bar.position.y, len, w);
		h.track_length = pr.size.x;
		h.thumb_length = len;
	}
	return v.present || h.present;
}

namespace {

// Chrome's colour of a scrollbar part under the pointer or pressed when scrollbar-color sets it (ui/native_theme/native_theme_base.cc
// GetContrastingColorForScrollbarPart with the Fluent contrast ratio, ui/gfx/color_utils.cc BlendForMinContrast): the colour is
// blended toward the colour of most contrast against itself until it has 1.8 : 1 against its own colour, then toward the one of most
// contrast against the track until it has 3 : 1 with the track. Checked against Chrome 159 to the last channel value.
struct Rgb8 {
	int c[3];
};

float scrollbar_linearize(float p_component) {
	return p_component <= 0.04045f ? p_component / 12.92f : Math::pow((p_component + 0.055f) / 1.055f, 2.4f);
}

float scrollbar_luminance(const Rgb8 &p_color) {
	return 0.2126f * scrollbar_linearize(p_color.c[0] / 255.0f) + 0.7152f * scrollbar_linearize(p_color.c[1] / 255.0f) + 0.0722f * scrollbar_linearize(p_color.c[2] / 255.0f);
}

float scrollbar_contrast(float p_a, float p_b) {
	p_a += 0.05f;
	p_b += 0.05f;
	return p_a > p_b ? p_a / p_b : p_b / p_a;
}

Rgb8 scrollbar_alpha_blend(const Rgb8 &p_foreground, const Rgb8 &p_background, int p_alpha) {
	if (p_alpha <= 0) {
		return p_background;
	}
	if (p_alpha >= 255) {
		return p_foreground;
	}
	const float a = p_alpha / 255.0f;
	Rgb8 r;
	for (int i = 0; i < 3; i++) {
		r.c[i] = CLAMP((int)Math::floor(p_foreground.c[i] * a + p_background.c[i] * (1.0f - a) + 0.5f), 0, 255);
	}
	return r;
}

Rgb8 scrollbar_blend_for_min_contrast(const Rgb8 &p_foreground, const Rgb8 &p_background, float p_ratio) {
	// Chrome's darkest colour is Google Grey 900; a colour is dark when it is nearer that than white (luminance 0.2117).
	static const Rgb8 darkest = { { 32, 33, 36 } };
	static const Rgb8 white = { { 255, 255, 255 } };
	const float bg_lum = scrollbar_luminance(p_background);
	if (scrollbar_contrast(scrollbar_luminance(p_foreground), bg_lum) >= p_ratio) {
		return p_foreground;
	}
	const Rgb8 target = bg_lum < 0.211692036f ? white : darkest;
	Rgb8 best = target;
	for (int low = 0, high = 256; low < high;) {
		const int alpha = (low + high) / 2;
		const Rgb8 c = scrollbar_alpha_blend(target, p_foreground, alpha);
		if (scrollbar_contrast(scrollbar_luminance(c), bg_lum) >= p_ratio) {
			best = c;
			high = alpha;
		} else {
			low = alpha + 1;
		}
	}
	return best;
}

Color scrollbar_hover_color(const Color &p_thumb, const Color &p_track) {
	if (p_thumb.a <= 0.0f) {
		return p_thumb;
	}
	const Rgb8 thumb = { { (int)Math::round(p_thumb.r * 255.0f), (int)Math::round(p_thumb.g * 255.0f), (int)Math::round(p_thumb.b * 255.0f) } };
	const Rgb8 track = { { (int)Math::round(p_track.r * 255.0f), (int)Math::round(p_track.g * 255.0f), (int)Math::round(p_track.b * 255.0f) } };
	const Rgb8 own = scrollbar_blend_for_min_contrast(thumb, thumb, 1.8f);
	const Rgb8 r = scrollbar_blend_for_min_contrast(own, track, 3.0f);
	return Color::from_rgba8(r.c[0], r.c[1], r.c[2]);
}

} // namespace

ViewScrollbars::ScrollbarPalette ViewScrollbars::palette(const ComputedStyle &p_style) const {
	ScrollbarPalette p;
	if (!p_style.inherited_ui().scrollbar_color_auto) {
		p.track = p_style.inherited_ui().scrollbar_track_color;
		p.thumb = p_style.inherited_ui().scrollbar_thumb_color;
		p.hover = scrollbar_hover_color(p.thumb, p.track);
	} else if (p_style.scheme_dark) {
		p.track = Color::from_rgba8(44, 44, 44);
		p.thumb = Color::from_rgba8(159, 159, 159);
		p.hover = Color::from_rgba8(209, 209, 209);
	} else {
		p.track = Color::from_rgba8(252, 252, 252);
		p.thumb = Color::from_rgba8(139, 139, 139);
		p.hover = Color::from_rgba8(99, 99, 99);
	}
	return p;
}

namespace {

// Where the triangle of a button is on Chrome's own bar and what it looks like: the first row of the start arrow and the empty rows after the end
// arrow, counted along a vertical bar of this length (a horizontal one is a row nearer each end), the width of the row at the tip and the number of
// rows. A bar too short for two whole buttons has half a button each, and the triangle is drawn in the half. Read off Chrome 159's pixels bar by bar
// (tests/pixel sb_short_bars, sb_short_bars_thin): it is the same for every length past the table.
struct ArrowShape {
	int first, tail, tip, rows;
};

ArrowShape scrollbar_arrow_shape(bool p_thin, int p_length) {
	// By half the length (the button's), from 4: a bar of 8 or 9 px, of 10 or 11...
	static const ArrowShape normal[] = { { 0, 0, 2, 3 }, { 1, 1, 1, 3 }, { 0, 0, 1, 4 }, { 1, 1, 1, 4 }, { 2, 2, 2, 4 }, { 2, 2, 1, 5 }, { 3, 3, 2, 4 }, { 3, 3, 1, 5 }, { 4, 4, 2, 4 }, { 4, 4, 1, 5 }, { 5, 5, 2, 4 } };
	static const ArrowShape thin[] = { { 1, 1, 2, 2 }, { 1, 1, 1, 3 }, { 1, 1, 2, 3 }, { 2, 2, 1, 3 }, { 2, 2, 2, 3 }, { 3, 3, 1, 3 }, { 3, 3, 2, 3 } };
	if (p_length < 8) {
		return { 0, 0, 0, 0 };
	}
	if (!p_thin) {
		if (p_length < 30) {
			return normal[p_length / 2 - 4];
		}
		return { p_length < 34 ? 5 : 6, p_length < 32 ? 5 : (p_length < 36 ? 6 : 7), 1, 5 };
	}
	if (p_length < 22) {
		return thin[MIN(p_length / 2, 10) - 4];
	}
	return { 3 + (p_length >= 24 ? 1 : 0), 4, 2, 3 };
}

// What Chrome draws in the buttons of a bar too short for the table above (a vertical one under 8 px, a horizontal one under 14, where it
// does not shift the triangle by a pixel and clips it): rows of arrows of no one shape, so the width of each row (the height of each
// column, on a horizontal bar) is listed from the bar's end inward. Read off Chrome 159's pixels (tests/pixel sb_tiny_bars,
// sb_tiny_bars_thin, 15 px thick bars). The two ends are not always alike (a horizontal bar of 12 or 13 px).
struct TinyArrow {
	int n;
	int sizes[3];
	int shift = 0; // pixels across the bar from the centre it would have (Chrome rounds a 3 px row on a thin bar of 4 or 5 px the other way)
};

bool scrollbar_tiny_arrow(bool p_vertical, bool p_thin, int p_length, bool p_start, TinyArrow &r_arrow) {
	static const TinyArrow vertical[2][5] = {
		{ { 1, { 3 } }, { 1, { 6 } }, { 1, { 6 } }, { 2, { 1, 5 } }, { 2, { 1, 5 } } },
		{ { 1, { 3 } }, { 1, { 3 }, 1 }, { 1, { 3 }, 1 }, { 2, { 1, 3 } }, { 2, { 1, 3 } } },
	};
	// By length from 6: the start button's arrow, then the end button's.
	static const TinyArrow horizontal[2][8][2] = {
		{ { { 1, { 5 } }, { 1, { 5 } } }, { { 1, { 5 } }, { 1, { 5 } } }, { { 2, { 4, 6 } }, { 2, { 4, 6 } } }, { { 2, { 4, 6 } }, { 2, { 4, 6 } } },
				{ { 3, { 1, 3, 5 } }, { 3, { 1, 3, 5 } } }, { { 3, { 1, 3, 5 } }, { 3, { 1, 3, 5 } } }, { { 3, { 2, 4, 6 } }, { 3, { 4, 6, 8 } } }, { { 3, { 2, 4, 6 } }, { 3, { 4, 6, 8 } } } },
		{ { { 1, { 3 } }, { 1, { 3 } } }, { { 1, { 3 } }, { 1, { 3 } } }, { { 2, { 2, 4 } }, { 2, { 2, 4 } } }, { { 2, { 2, 4 } }, { 2, { 2, 4 } } },
				{ { 3, { 1, 3, 5 } }, { 3, { 1, 3, 5 } } }, { { 3, { 1, 3, 5 } }, { 3, { 1, 3, 5 } } }, { { 3, { 2, 4, 6 } }, { 3, { 2, 4, 6 } } }, { { 3, { 2, 4, 6 } }, { 3, { 2, 4, 6 } } } },
	};
	const int thin = p_thin ? 1 : 0;
	if (p_vertical) {
		if (p_length < 3 || p_length >= 8) {
			return false;
		}
		r_arrow = vertical[thin][p_length - 3];
		return true;
	}
	if (p_length < 6 || p_length >= 14) {
		return false;
	}
	r_arrow = horizontal[thin][p_length - 6][p_start ? 0 : 1];
	return true;
}

} // namespace

// The bounding box of the triangle in the start or end button of Chrome's own bar, as whole pixels, and the width of its tip row. A bar
// too short for the table has arrows of explicit row sizes instead (r_sizes, r_size_count; r_tip is then 0), in the order of the bar.
Rect2 ViewScrollbars::_arrow_rect(const BarGeometry &p_bar, bool p_start, int *r_tip, int *r_sizes, int *r_size_count) {
	const bool vertical = p_bar.vertical;
	const Rect2 &button = p_start ? p_bar.button_start : p_bar.button_end;
	const float button_len = vertical ? button.size.y : button.size.x;
	const float thickness = vertical ? p_bar.bar.size.x : p_bar.bar.size.y;
	const int bar_len = (int)(vertical ? p_bar.bar.size.y : p_bar.bar.size.x);
	if (button_len <= 0.0f) {
		return Rect2();
	}
	TinyArrow tiny;
	if (scrollbar_tiny_arrow(vertical, p_bar.thin, bar_len, p_start, tiny) && r_sizes && r_size_count) {
		int widest = 0;
		for (int i = 0; i < tiny.n; i++) {
			widest = MAX(widest, tiny.sizes[i]);
			r_sizes[p_start ? i : tiny.n - 1 - i] = tiny.sizes[i];
		}
		*r_size_count = tiny.n;
		if (r_tip) {
			*r_tip = 0;
		}
		const float origin = vertical ? p_bar.bar.position.y : p_bar.bar.position.x;
		const float start = origin + (p_start ? 0.0f : (float)(bar_len - tiny.n));
		const float cross = Math::round((vertical ? p_bar.bar.position.x : p_bar.bar.position.y) + Math::floor((thickness - (float)widest) * 0.5f)) + (float)tiny.shift;
		return vertical ? Rect2(cross, Math::round(start), (float)widest, (float)tiny.n) : Rect2(Math::round(start), cross, (float)tiny.n, (float)widest);
	}
	if (r_size_count) {
		*r_size_count = 0;
	}
	ArrowShape shape = scrollbar_arrow_shape(p_bar.thin, bar_len);
	if (shape.rows == 0) {
		return Rect2();
	}
	if (!vertical && bar_len >= 14) {
		shape.first = MAX(0, shape.first - 1);
		shape.tail = MAX(0, shape.tail - 1);
	}
	if (r_tip) {
		*r_tip = shape.tip;
	}
	const float along = (float)shape.rows;
	const float across = (float)(shape.tip + 2 * (shape.rows - 1));
	const float origin = vertical ? p_bar.bar.position.y : p_bar.bar.position.x;
	const float start = origin + (p_start ? (float)shape.first : (float)(bar_len - shape.tail - shape.rows));
	const float cross = Math::round((vertical ? p_bar.bar.position.x : p_bar.bar.position.y) + Math::floor((thickness - across) * 0.5f));
	return vertical ? Rect2(cross, Math::round(start), across, along) : Rect2(Math::round(start), cross, along, across);
}

bool ViewScrollbars::describe(BoxId p_box, ScrollbarVisual &r_visual) {
	Geometry g;
	if (!geometry(p_box, g)) {
		return false;
	}
	const ComputedStyle &st = *g.style;
	r_visual = ScrollbarVisual();
	for (int i = 0; i < 2; i++) {
		const BarGeometry &bg = g.bars[i];
		ScrollbarBarVisual &out = r_visual.bars[i];
		if (!bg.present) {
			continue;
		}
		out.present = true;
		out.vertical = bg.vertical;
		out.overlay = bg.overlay;
		out.bar = bg.bar;
		out.track = bg.track;
		out.thumb = bg.thumb_visual.size.x * bg.thumb_visual.size.y > 0.0f ? bg.thumb_visual : bg.thumb;
		out.button_start = bg.button_start;
		out.button_end = bg.button_end;
		const uint32_t thumb_state = part_state(p_box, bg.vertical, ScrollController::PART_THUMB);
		const bool hot = (thumb_state & SB_STATE_HOVER) != 0, active = (thumb_state & SB_STATE_ACTIVE) != 0;
		if (g.custom) {
			out.thumb_color = Color(0, 0, 0, 0); // a styled bar draws only the parts it has a style for
			out.bar_style = part_style(g.styled, PSEUDO_ELEMENT_SCROLLBAR, part_state(p_box, bg.vertical, ScrollController::PART_BAR));
			out.track_style = part_style(g.styled, PSEUDO_ELEMENT_SCROLLBAR_TRACK, part_state(p_box, bg.vertical, ScrollController::PART_TRACK_BEFORE));
			out.thumb_style = part_style(g.styled, PSEUDO_ELEMENT_SCROLLBAR_THUMB, thumb_state);
			out.button_start_style = bg.button_start.size.x * bg.button_start.size.y > 0.0f ? part_style(g.styled, PSEUDO_ELEMENT_SCROLLBAR_BUTTON, part_state(p_box, bg.vertical, ScrollController::PART_BUTTON_START)) : nullptr;
			out.button_end_style = bg.button_end.size.x * bg.button_end.size.y > 0.0f ? part_style(g.styled, PSEUDO_ELEMENT_SCROLLBAR_BUTTON, part_state(p_box, bg.vertical, ScrollController::PART_BUTTON_END)) : nullptr;
			continue;
		}
		if (bg.overlay) {
			if (!st.inherited_ui().scrollbar_color_auto) {
				// With a scrollbar-color pair the thumb takes the same hover colour as Chrome's own bar (the contrast blend of the pair).
				out.thumb_color = (hot || active) ? palette(st).hover : st.inherited_ui().scrollbar_thumb_color;
				out.track_color = st.inherited_ui().scrollbar_track_color;
			} else {
				out.thumb_color = Color(0, 0, 0, active ? 0.6f : (hot ? 0.5f : 0.38f));
			}
			out.thumb_radius = 3.0f;
			continue;
		}
		// Chrome's own bar: a pill thumb, a button with a triangle at each end.
		const ScrollbarPalette pal = palette(st);
		out.track_color = pal.track;
		out.thumb_color = (hot || active) ? pal.hover : pal.thumb;
		out.thumb_radius = MIN(out.thumb.size.x, out.thumb.size.y) * 0.5f;
		for (int k = 0; k < 2; k++) {
			const int part = k == 0 ? ScrollController::PART_BUTTON_START : ScrollController::PART_BUTTON_END;
			const bool vertical = bg.vertical;
			ScrollbarArrow &a = out.arrows[k];
			a.thin = bg.thin;
			a.direction = vertical ? k : 2 + k;
			a.rect = _arrow_rect(bg, k == 0, &a.tip, a.sizes, &a.size_count);
			const ScrollController &sc = view->scroller;
			const bool disabled = k == 0 ? bg.start_disabled : bg.end_disabled;
			const bool on = sc.hover.box == p_box && sc.hover.vertical == vertical && sc.hover.part == part;
			const bool pressed = sc.drag.box == p_box && sc.drag.vertical == vertical && sc.drag.repeating && sc.drag.part == part;
			a.pressed = pressed && !disabled;
			a.color = ((on || pressed) && !disabled) ? pal.hover : pal.thumb;
		}
	}
	r_visual.corner = g.corner;
	if (g.custom) {
		r_visual.corner_style = part_style(g.styled, PSEUDO_ELEMENT_SCROLLBAR_CORNER, SB_STATE_CORNER_PRESENT);
	} else {
		r_visual.corner_color = palette(st).track;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Scrollbars: hit testing and dragging

bool ScrollController::_bar_hit(HtmlView &p_view, const Vector2 &p_point, BarHit &r_hit, float p_slop) {
	r_hit = BarHit();
	const LayoutTree &t = p_view.layout_tree;
	if (t.boxes.size() < 2) {
		return false;
	}
	const auto test = [&](BoxId id) {
		ViewScrollbars::Geometry g;
		if (!p_view.scrollbar_support.geometry(id, g)) {
			return false;
		}
		const Vector2 local = id == 0 ? p_point : p_point + p_view._scroll_of_ancestors(id);
		for (int i = 0; i < 2; i++) {
			const ViewScrollbars::BarGeometry &bg = g.bars[i];
			if (!bg.present) {
				continue;
			}
			// An overlay thumb is a slim target: give it a few px (a finger's worth for a touch).
			const Rect2 thumb = bg.overlay ? bg.thumb.grow(p_slop) : bg.thumb;
			BarPart part = PART_NONE;
			if (bg.thumb.size.x > 0.0f && thumb.has_point(local)) {
				part = PART_THUMB;
			} else if (bg.overlay) {
				continue;
			} else if (bg.button_start.size.x * bg.button_start.size.y > 0.0f && bg.button_start.has_point(local)) {
				part = PART_BUTTON_START;
			} else if (bg.button_end.size.x * bg.button_end.size.y > 0.0f && bg.button_end.has_point(local)) {
				part = PART_BUTTON_END;
			} else if (bg.track.has_point(local)) {
				if (bg.thumb.size.x * bg.thumb.size.y <= 0.0f) {
					part = PART_BAR;
				} else {
					const float c = bg.vertical ? local.y : local.x;
					const float thumb_start = bg.vertical ? bg.thumb.position.y : bg.thumb.position.x;
					part = c < thumb_start ? PART_TRACK_BEFORE : PART_TRACK_AFTER;
				}
			} else if (bg.bar.has_point(local)) {
				part = PART_BAR;
			}
			if (part != PART_NONE) {
				r_hit.box = id;
				r_hit.vertical = bg.vertical;
				r_hit.part = part;
				return true;
			}
		}
		if (g.corner.size.x > 0.0f && g.corner.has_point(local)) {
			r_hit.box = id;
			r_hit.part = PART_BAR;
			return true;
		}
		return false;
	};
	// The scroll containers around the point, the innermost first, then the document.
	for (BoxId b = p_view._hit_box(p_point); b != INVALID_BOX && b < t.boxes.size() && b != 0; b = t.boxes[b].parent) {
		if (t.boxes[b].style && t.boxes[b].style->is_scroll_container() && test(b)) {
			return true;
		}
	}
	return test(0);
}

void ScrollController::_set_hover(HtmlView &p_view, const BarHit &p_hit) {
	if (hover.box == p_hit.box && hover.vertical == p_hit.vertical && hover.part == p_hit.part) {
		return;
	}
	const BoxId prev_box = hover.box;
	hover = p_hit;
	p_view._mark_scrolled_box(prev_box);
	p_view._mark_scrolled_box(hover.box);
	p_view.queue_update();
}

void ScrollController::_repeat_step(HtmlView &p_view) {
	const BoxId box = drag.box;
	if (box == INVALID_BOX || box >= p_view.layout_tree.boxes.size()) {
		drag.repeating = false;
		return;
	}
	const bool vertical = drag.vertical;
	const Vector2 port = p_view._scrollport_size(box);
	float step = 0.0f;
	if (drag.part == PART_BUTTON_START || drag.part == PART_BUTTON_END) {
		step = BAR_BUTTON_STEP;
		// A button at the end it scrolls towards does nothing (Chrome draws it the same and gives it no hover).
		ViewScrollbars::Geometry g;
		if (p_view.scrollbar_support.geometry(box, g) && (drag.part == PART_BUTTON_START ? g.bars[vertical ? 0 : 1].start_disabled : g.bars[vertical ? 0 : 1].end_disabled)) {
			return;
		}
	} else {
		step = (vertical ? port.y : port.x) * 0.875f;
		// A held track click stops where the thumb reaches the pointer.
		ViewScrollbars::Geometry g;
		if (p_view.scrollbar_support.geometry(box, g)) {
			const ViewScrollbars::BarGeometry &bg = g.bars[vertical ? 0 : 1];
			const Vector2 local = box == 0 ? drag.press_point : drag.press_point + p_view._scroll_of_ancestors(box);
			if (bg.thumb.has_point(local) || (drag.part == PART_TRACK_BEFORE && (vertical ? bg.thumb.position.y < local.y : bg.thumb.position.x < local.x)) || (drag.part == PART_TRACK_AFTER && (vertical ? bg.thumb.position.y + bg.thumb.size.y > local.y : bg.thumb.position.x + bg.thumb.size.x > local.x))) {
				return;
			}
		}
	}
	const float sign = (drag.part == PART_BUTTON_START || drag.part == PART_TRACK_BEFORE) ? -1.0f : 1.0f;
	scroll_by(p_view, box, vertical ? Vector2(0, sign * step) : Vector2(sign * step, 0), SOURCE_PAGE, BEHAVIOR_SMOOTH);
}

bool ScrollController::bar_button(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event) {
	if (p_event->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	if (!p_event->is_pressed()) {
		return _bar_release(p_view);
	}
	return _bar_press(p_view, p_event->get_position(), OVERLAY_THUMB_SLOP);
}

bool ScrollController::_bar_release(HtmlView &p_view) {
	if (drag.active || drag.repeating) {
		const BoxId prev_box = drag.box;
		drag = BarDrag();
		touch_index = -1;
		p_view._mark_scrolled_box(prev_box);
		p_view.queue_update();
		return true;
	}
	return false;
}

bool ScrollController::bar_touch_press(HtmlView &p_view, int p_index, const Vector2 &p_position) {
	if (touch_index >= 0 || drag.active || drag.repeating) {
		return false; // one finger works a bar at a time
	}
	// touch-action: none on the scroll container hands a tap on its track or buttons to the page, as in Chrome (a thumb is still dragged: a
	// bar drag does not wait for the page's say-so, and the page sees none of it). Only the container's own value counts, not its ancestors'.
	BarHit hit;
	if (_bar_hit(p_view, p_position, hit, TOUCH_THUMB_SLOP) && hit.part != PART_THUMB) {
		const ComputedStyle *st = hit.box == 0 ? p_view._style_of(p_view._root_element()) : p_view.layout_tree.boxes[hit.box].style;
		if (st && st->touch_action == 0) {
			return false;
		}
	}
	if (!_bar_press(p_view, p_position, TOUCH_THUMB_SLOP)) {
		return false;
	}
	touch_index = p_index;
	return true;
}

bool ScrollController::bar_touch_drag(HtmlView &p_view, int p_index, const Vector2 &p_position) {
	if (touch_index != p_index) {
		return false;
	}
	if (drag.active) {
		_bar_drag_to(p_view, p_position);
	}
	return true;
}

bool ScrollController::bar_touch_release(HtmlView &p_view, int p_index) {
	if (touch_index != p_index) {
		return false;
	}
	touch_index = -1;
	_bar_release(p_view);
	return true;
}

bool ScrollController::_bar_press(HtmlView &p_view, const Vector2 &p_position, float p_slop) {
	BarHit hit;
	if (!_bar_hit(p_view, p_position, hit, p_slop)) {
		return false;
	}
	cancel(p_view, hit.box);
	drag = BarDrag();
	drag.box = hit.box;
	drag.vertical = hit.vertical;
	drag.part = hit.part;
	drag.press_point = p_position;
	drag.press_time = clock;
	drag.last_repeat = clock;
	ViewScrollbars::Geometry g;
	if (!p_view.scrollbar_support.geometry(hit.box, g)) {
		drag = BarDrag();
		return false;
	}
	const ViewScrollbars::BarGeometry &bg = g.bars[hit.vertical ? 0 : 1];
	switch (hit.part) {
		case PART_THUMB: {
			drag.active = true;
			drag.press = hit.vertical ? p_position.y : p_position.x;
			const Vector2 cur = _current(p_view, hit.box);
			drag.start_scroll = hit.vertical ? cur.y : cur.x;
			const float travel = bg.track_length - bg.thumb_length;
			drag.ratio = travel > 0.0f ? bg.range / travel : 0.0f;
		} break;
		case PART_TRACK_BEFORE:
		case PART_TRACK_AFTER:
		case PART_BUTTON_START:
		case PART_BUTTON_END:
			drag.repeating = true;
			_repeat_step(p_view);
			break;
		default:
			break;
	}
	p_view._mark_scrolled_box(hit.box);
	p_view.queue_update();
	return true;
}

void ScrollController::_bar_drag_to(HtmlView &p_view, const Vector2 &p_position) {
	const float c = drag.vertical ? p_position.y : p_position.x;
	const float target = drag.start_scroll + (c - drag.press) * drag.ratio;
	Vector2 cur = _current(p_view, drag.box);
	(drag.vertical ? cur.y : cur.x) = target;
	scroll_to(p_view, drag.box, cur, SOURCE_BAR, BEHAVIOR_INSTANT);
}

bool ScrollController::bar_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event) {
	if (drag.active) {
		_bar_drag_to(p_view, p_event->get_position());
		return true;
	}
	if (drag.repeating) {
		return true;
	}
	BarHit hit;
	_bar_hit(p_view, p_event->get_position(), hit, OVERLAY_THUMB_SLOP);
	_set_hover(p_view, hit);
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Scroll-driven animations

namespace HtmlUI {
static TimelineCounts timeline_counts;

TimelineCounts html_ui_timeline_counts() {
	return timeline_counts;
}

void html_ui_reset_timeline_counts() {
	timeline_counts = TimelineCounts();
}
} // namespace HtmlUI

// The scroll container whose scrolling moves p_node: the nearest ancestor that scrolls, else the document.
BoxId ViewTimelines::nearest_scroller(NodeId p_node) const {
	const Dom &dom = view->dom;
	for (NodeId n = p_node == INVALID_NODE ? INVALID_NODE : dom.get(p_node).parent; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		timeline_counts.ancestor_steps++;
		const ComputedStyle *st = view->_style_of(n);
		if (st && st->is_scroll_container() && n != view->_root_element()) {
			NodeBoxMap::ConstIterator it = view->layout_tree.node_to_box.find(n);
			if (it) {
				return it->value;
			}
		}
	}
	return view->layout_tree.boxes.is_empty() ? INVALID_BOX : 0;
}

// A timeline named by scroll-timeline-name or view-timeline-name on the element or an ancestor, or, through timeline-scope, on a descendant
// of an ancestor.
bool ViewTimelines::find_named(NodeId p_from, const StringName &p_name, Source &r_source) const {
	const Dom &dom = view->dom;
	auto define = [&](NodeId n, const ComputedStyle &st) -> bool {
		if (st.scroll_anchor().scroll_timeline_name == p_name) {
			NodeBoxMap::ConstIterator it = view->layout_tree.node_to_box.find(n);
			if (n == view->_root_element()) {
				r_source.scroller = 0;
			} else if (it) {
				r_source.scroller = it->value;
			} else {
				return false;
			}
			const int a = st.scroll_anchor().scroll_timeline_axis;
			r_source.axis = a == 1 || a == 2 ? 0 : 1;
			return true;
		}
		if (st.scroll_anchor().view_timeline_name == p_name) {
			r_source.view = true;
			r_source.subject = n;
			r_source.scroller = nearest_scroller(n);
			const int a = st.scroll_anchor().view_timeline_axis;
			r_source.axis = a == 1 || a == 2 ? 0 : 1;
			r_source.inset[0] = st.scroll_anchor().view_timeline_inset.v[0];
			r_source.inset[1] = st.scroll_anchor().view_timeline_inset.v[1];
			return r_source.scroller != INVALID_BOX;
		}
		return false;
	};
	for (NodeId n = p_from; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		timeline_counts.ancestor_steps++;
		if (const ComputedStyle *st = view->_style_of(n)) {
			if (define(n, *st)) {
				return true;
			}
		}
	}
	for (NodeId scope = p_from; scope != INVALID_NODE && dom.is_alive(scope) && dom.get(scope).type == NODE_ELEMENT; scope = dom.get(scope).parent) {
		timeline_counts.ancestor_steps++;
		const ComputedStyle *ss = view->_style_of(scope);
		if (!ss || ss->scroll_anchor().timeline_scope.is_empty() || !(ss->scroll_anchor().timeline_scope.has(p_name) || ss->scroll_anchor().timeline_scope.has(SNAME("all")))) {
			continue;
		}
		for (NodeId d = dom.next_in_tree_order(scope, scope); d != INVALID_NODE && !UpdateBudget::exceeded(); d = dom.next_in_tree_order(d, scope)) {
			if (dom.get(d).type != NODE_ELEMENT) {
				continue;
			}
			if (const ComputedStyle *st = view->_style_of(d)) {
				if (define(d, *st)) {
					return true;
				}
			}
		}
	}
	return false;
}

bool ViewTimelines::resolve(NodeId p_subject, const TimelineRef &p_ref, Source &r_source) const {
	timeline_counts.resolves++;
	if (html_ui_animation_legacy_for_test()) {
		return resolve_uncached(p_subject, p_ref, r_source);
	}
	const uint32_t layout_stamp = view->layout_tree.layout_stamp;
	const uint32_t style_serial = view->style_engine.get_style_serial();
	if (layout_stamp != kept_layout_stamp || style_serial != kept_style_serial) {
		kept_sources.clear();
		kept_layout_stamp = layout_stamp;
		kept_style_serial = style_serial;
	}
	LocalVector<KeptSource> &mine = kept_sources[p_subject];
	for (const KeptSource &k : mine) {
		if (k.ref == p_ref) {
			r_source = k.source;
			timeline_counts.cache_hits++;
			return true;
		}
	}
	if (!resolve_uncached(p_subject, p_ref, r_source)) {
		return false; // (a timeline that is not there yet is looked up again: it may come with the next frame's boxes)
	}
	mine.push_back({ p_ref, r_source });
	return true;
}

bool ViewTimelines::resolve_uncached(NodeId p_subject, const TimelineRef &p_ref, Source &r_source) const {
	r_source = Source();
	switch (p_ref.kind) {
		case TimelineRef::SCROLL: {
			if (p_ref.scroller == 1) {
				r_source.scroller = 0;
			} else if (p_ref.scroller == 2) {
				NodeBoxMap::ConstIterator it = view->layout_tree.node_to_box.find(p_subject);
				const ComputedStyle *st = view->_style_of(p_subject);
				if (!it || !st || !st->is_scroll_container()) {
					return false;
				}
				r_source.scroller = p_subject == view->_root_element() ? 0 : it->value;
			} else {
				r_source.scroller = nearest_scroller(p_subject);
			}
			r_source.axis = p_ref.axis == 1 || p_ref.axis == 2 ? 0 : 1;
			return r_source.scroller != INVALID_BOX;
		}
		case TimelineRef::VIEW:
			r_source.view = true;
			r_source.subject = p_subject;
			r_source.scroller = nearest_scroller(p_subject);
			r_source.axis = p_ref.axis == 1 || p_ref.axis == 2 ? 0 : 1;
			r_source.inset[0] = p_ref.inset[0];
			r_source.inset[1] = p_ref.inset[1];
			return r_source.scroller != INVALID_BOX;
		case TimelineRef::NAMED:
			return find_named(p_subject, p_ref.name, r_source);
		default:
			return false;
	}
}

bool ViewTimelines::timeline_progress(NodeId p_subject, const AnimationDef &p_def, double &r_progress) {
	const LayoutTree &t = view->layout_tree;
	Source src;
	if (t.boxes.size() < 2 || !resolve(p_subject, p_def.timeline, src) || src.scroller >= t.boxes.size()) {
		return false;
	}
	const int axis = src.axis;
	const float offset = (src.scroller == 0 ? view->document_scroll : t.boxes[src.scroller].scroll_offset)[axis];
	const float max = view->_max_scroll(src.scroller)[axis];
	// The named ranges of the timeline, as scroll offsets: {start, end}.
	float whole[2] = { 0.0f, max };
	float cover[2], contain[2], entry[2], exit_range[2], entry_crossing[2], exit_crossing[2];
	if (src.view) {
		NodeBoxMap::ConstIterator it = t.node_to_box.find(src.subject);
		if (!it) {
			return false;
		}
		const Box &sb = t.boxes[it->value];
		const float port = view->_scrollport_size(src.scroller)[axis];
		const Vector2 origin = src.scroller == 0 ? Vector2() : t.boxes[src.scroller].scrollport_rect().position;
		const float s0 = sb.border_rect.position[axis] - origin[axis];
		const float s1 = s0 + sb.border_rect.size[axis];
		const float a = src.inset[0].kind == Length::AUTO ? 0.0f : src.inset[0].resolve(port);
		const float b = src.inset[1].kind == Length::AUTO ? 0.0f : src.inset[1].resolve(port);
		cover[0] = s0 - port + b;
		cover[1] = s1 - a;
		const float o1 = s1 - (port - b), o2 = s0 - a;
		contain[0] = MIN(o1, o2);
		contain[1] = MAX(o1, o2);
		// entry runs from the start of the cover range to the start of the contain range, exit from the end of contain to the end of cover;
		// the crossings are the box's edges passing the view's edges, which for a box taller than the view is longer than entry and exit.
		entry[0] = cover[0];
		entry[1] = contain[0];
		exit_range[0] = contain[1];
		exit_range[1] = cover[1];
		entry_crossing[0] = s0 - port + b;
		entry_crossing[1] = s1 - (port - b);
		exit_crossing[0] = s0 - a;
		exit_crossing[1] = s1 - a;
		whole[0] = cover[0];
		whole[1] = cover[1];
	} else if (max <= 0.0f) {
		return false; // nothing to scroll: the timeline is inactive
	}
	auto point = [&](const RangePoint &p_point, bool p_end) -> float {
		const float *range = whole;
		if (src.view) {
			switch (p_point.name) {
				case RangePoint::COVER:
					range = cover;
					break;
				case RangePoint::CONTAIN:
					range = contain;
					break;
				case RangePoint::ENTRY:
					range = entry;
					break;
				case RangePoint::ENTRY_CROSSING:
					range = entry_crossing;
					break;
				case RangePoint::EXIT:
					range = exit_range;
					break;
				case RangePoint::EXIT_CROSSING:
					range = exit_crossing;
					break;
				default:
					break;
			}
		}
		float percent = p_end ? 100.0f : 0.0f, px = 0.0f;
		if (p_point.offset.kind != Length::AUTO) {
			percent = p_point.offset.percent;
			px = p_point.offset.px;
		}
		return range[0] + (range[1] - range[0]) * percent / 100.0f + px;
	};
	const float a0 = point(p_def.range_start, false);
	const float a1 = point(p_def.range_end, true);
	if (a1 - a0 <= 0.0001f) {
		return false;
	}
	r_progress = (offset - a0) / (a1 - a0);
	return true;
}
