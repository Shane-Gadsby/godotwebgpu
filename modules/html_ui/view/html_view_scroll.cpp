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
const float FLING_MIN_SPEED = 60.0f; // px/s: slower than that is a drag that stopped, not a fling

int sign_of(float p_v) {
	return p_v > 0.0f ? 1 : (p_v < 0.0f ? -1 : 0);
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
	HashMap<NodeId, BoxId>::ConstIterator it = p_view.layout_tree.node_to_box.find(p_node);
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
	const NodeId n = p_node == INVALID_NODE ? p_view._root_element() : p_node;
	if (n == INVALID_NODE || !p_view.dom.is_alive(n)) {
		return false;
	}
	const StringName type(p_type);
	if (const Vector<HtmlView::Listener> *l = p_view.listeners.getptr(n)) {
		for (const HtmlView::Listener &li : *l) {
			if (li.type == type) {
				return true;
			}
		}
	}
	return p_view.dom.has_attribute(n, StringName(String("on:") + p_type));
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
		if (!st || st->scroll_snap_axis == 0) {
			st = p_view._style_of(p_view.dom.get_body()); // the root's overflow is visible: the body stands for the viewport
		}
	} else {
		const Box &b = p_view.layout_tree.boxes[p_box];
		if (b.anonymous || !b.style || !b.style->is_scroll_container()) {
			return nullptr;
		}
		st = b.style;
	}
	return st && st->scroll_snap_axis != 0 ? st : nullptr;
}

void ScrollController::_collect(HtmlView &p_view, BoxId p_box, LocalVector<Candidate> r_candidates[2], Vector2 &r_port, Vector2 &r_max) {
	const LayoutTree &tree = p_view.layout_tree;
	const ComputedStyle *st = snap_style(p_view, p_box);
	ERR_FAIL_NULL(st);
	r_port = p_view._scrollport_size(p_box);
	r_max = p_view._max_scroll(p_box);
	float pad[4]; // top, right, bottom, left
	for (int i = 0; i < 4; i++) {
		const Length &l = st->scroll_padding[i];
		pad[i] = l.kind == Length::AUTO ? 0.0f : l.resolve(i % 2 == 0 ? r_port.y : r_port.x);
	}
	const Vector2 origin = p_box == 0 ? Vector2() : tree.boxes[p_box].scrollport_rect().position;
	LocalVector<BoxId> stack;
	for (BoxId c = tree.boxes[p_box].first_child; c != INVALID_BOX; c = tree.boxes[c].next_sibling) {
		stack.push_back(c);
	}
	while (!stack.is_empty()) {
		const BoxId x = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &bx = tree.boxes[x];
		if (bx.type == BOX_TEXT) {
			continue;
		}
		if (bx.node != INVALID_NODE && !bx.anonymous && bx.style && bx.pseudo == PSEUDO_ELEMENT_NONE) {
			for (int axis = 0; axis < 2; axis++) {
				const int align = bx.style->scroll_snap_align[axis == 0 ? 1 : 0]; // [0] is the block axis (y), [1] the inline axis (x)
				if (align == 0) {
					continue;
				}
				const float lead = bx.style->scroll_margin[axis == 0 ? 3 : 0];
				const float trail = bx.style->scroll_margin[axis == 0 ? 1 : 2];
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
				c.position = CLAMP(pos, 0.0f, r_max[axis]);
				c.node = bx.node;
				c.stop_always = bx.style->scroll_snap_stop == 1;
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
		if (!(axis == 0 ? st->snaps_x() : st->snaps_y())) {
			continue;
		}
		const int pick = pick_candidate(cands[axis], p_start[axis], r_result.position[axis], sign_of(p_dir[axis]), st->scroll_snap_strict == 1, port[axis]);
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
		smooth = cs && cs->scroll_behavior == 1;
	}
	bool snapped = false;
	SnapResult sr;
	if (snap_style(p_view, p_box)) {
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

void ScrollController::moved(HtmlView &p_view, BoxId p_box) {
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
	if (p_view.touch.box == p_box && (p_view.touch.active || p_view.touch.inertia)) {
		return true;
	}
	return drag.active && drag.box == p_box;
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
		} else if (st->scroll_snap_strict == 1) {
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
	return ProjectSettings::get_singleton() && (int)GLOBAL_GET("html_ui/scrollbars/style") == 1;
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
	if (p_style.scrollbar_width == 2) {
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
		r_vertical = r_horizontal = p_style.scrollbar_width == 1 ? THICKNESS_THIN : THICKNESS_AUTO;
	}
}
