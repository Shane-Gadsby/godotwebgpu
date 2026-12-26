/**************************************************************************/
/*  html_view_touch_selection.cpp                                         */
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

#include "html_view_touch_selection.h"

#include "../layout/text_range_rects.h"
#include "form_controls.h"
#include "html_view.h"

#include "core/input/input_event.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"
#include "servers/text/text_server.h"

using namespace HtmlUI;

// Selecting page text by touch. See the header and DESIGN.md "Selecting page text by touch".

namespace {

const Color HANDLE_COLOR = Color(0.2f, 0.4f, 0.82f, 1.0f);
const Color HANDLE_RING = Color(1, 1, 1, 0.95f);
const Color BAR_COLOR = Color(0.11f, 0.12f, 0.15f, 0.97f);
const Color BAR_PRESSED = Color(1, 1, 1, 0.16f);

bool is_block_display(const ComputedStyle *p_style) {
	return !p_style || (p_style->display != DISPLAY_INLINE && p_style->display != DISPLAY_CONTENTS && p_style->display != DISPLAY_RUBY && p_style->display != DISPLAY_RUBY_BASE && p_style->display != DISPLAY_RUBY_TEXT);
}

// The caret offset (in the box's text) a point p_local_x into a fragment is at.
int32_t offset_in_fragment(const TextFragment &p_fragment, const Rect2 &p_view_rect, const Vector2 &p_point) {
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (ts && p_fragment.shaped.is_valid() && p_fragment.flow == 0 && !p_fragment.combined && p_fragment.inset() == 0.0f) {
		const Vector2i range = ts->shaped_text_get_range(p_fragment.shaped);
		const int64_t base = range.x - p_fragment.text_start;
		const float x = CLAMP(p_point.x - p_view_rect.position.x, 0.0f, p_view_rect.size.x);
		const int64_t at = ts->shaped_text_hit_test_position(p_fragment.shaped, x);
		return (int32_t)CLAMP(at - base, (int64_t)p_fragment.text_start, (int64_t)p_fragment.text_end);
	}
	// Vertical, combined and ruby text: the nearer end of the piece.
	const float along = p_fragment.flow != 0 ? (p_point.y - p_view_rect.position.y) / MAX(p_view_rect.size.y, 1.0f) : (p_point.x - p_view_rect.position.x) / MAX(p_view_rect.size.x, 1.0f);
	return along < 0.5f ? p_fragment.text_start : p_fragment.text_end;
}

bool is_skipped_tag(const StringName &p_tag) {
	static const StringName names[] = { SNAME("script"), SNAME("style"), SNAME("template"), SNAME("noscript"), SNAME("head"), SNAME("title"), SNAME("textarea"), SNAME("select"), SNAME("option"), SNAME("input"), SNAME("button"), SNAME("svg"), SNAME("canvas"), SNAME("video"), SNAME("audio"), SNAME("iframe"), SNAME("meter"), SNAME("progress") };
	for (const StringName &n : names) {
		if (n == p_tag) {
			return true;
		}
	}
	return false;
}

// The font the bar is set in: the theme's, or the fallback of a view that is not in a tree (it has no theme to ask).
void bar_font(const HtmlView &p_view, Ref<Font> &r_font, int &r_size) {
	if (p_view.is_inside_tree()) {
		r_font = p_view.get_theme_default_font();
		r_size = p_view.get_theme_default_font_size();
	} else if (ThemeDB::get_singleton()) {
		r_font = ThemeDB::get_singleton()->get_fallback_font();
		r_size = ThemeDB::get_singleton()->get_fallback_font_size();
	}
	r_size = MAX(15, r_size);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// The page's text

const TouchSelection::Runs &TouchSelection::_runs(HtmlView &p_view) {
	const uint32_t layouts = p_view.layout_tree.full_layouts + p_view.layout_tree.incremental_layouts;
	const uint32_t stamp = p_view.style_engine.get_computed_stamp();
	const uint64_t content = p_view.dom.get_content_version();
	if (cache_valid && cache_content == content && cache_layouts == layouts && cache_stamp == stamp) {
		return cache;
	}
	cache = Runs();
	cache_valid = true;
	cache_content = content;
	cache_layouts = layouts;
	cache_stamp = stamp;
	Dom &dom = p_view.dom;
	if (dom.get_document_element() == INVALID_NODE) {
		return cache;
	}
	const NodeId doc = dom.get_document();
	HashMap<NodeId, NodeId> block_cache;
	auto block_of = [&](NodeId p_element) {
		HashMap<NodeId, NodeId>::ConstIterator hit = block_cache.find(p_element);
		if (hit) {
			return hit->value;
		}
		NodeId e = p_element;
		while (e != INVALID_NODE && dom.get(e).type == NODE_ELEMENT && !is_block_display(p_view._style_of(e))) {
			e = dom.get(e).parent;
		}
		block_cache[p_element] = e;
		return e;
	};
	NodeId n = dom.get(doc).first_child;
	int guard = 0;
	bool pending_space = false;
	while (n != INVALID_NODE && guard++ < 10000000) {
		const HtmlUI::Node &node = dom.get(n);
		bool descend = false;
		if (node.type == NODE_ELEMENT) {
			if (!node.internal && !is_skipped_tag(node.tag)) {
				const ComputedStyle *st = p_view._style_of(n);
				descend = st && st->display != DISPLAY_NONE && st->used_content_visibility() != CONTENT_VISIBILITY_HIDDEN; // (a `user-select: none` element's text is skipped below: a child can turn it back on with `text`)
			}
		} else if (node.type == NODE_TEXT && node.parent != INVALID_NODE) {
			const ComputedStyle *ps = p_view._style_of(node.parent);
			NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(n);
			if (ps && ps->visibility == VISIBILITY_VISIBLE && ps->user_select != 1 && it && it->value < p_view.layout_tree.boxes.size()) {
				const Box &box = p_view.layout_tree.boxes[it->value];
				if (box.type == BOX_TEXT && !box.text_fragments.is_empty() && box.text.length() > 0) {
					Run run;
					run.node = n;
					run.box = it->value;
					run.block = block_of(node.parent);
					run.length = box.text.length();
					run.space_before = pending_space && !cache.runs.is_empty() && cache.runs[cache.runs.size() - 1].block == run.block;
					pending_space = false;
					cache.index[n] = (int)cache.runs.size();
					cache.runs.push_back(run);
				}
			}
			// White space between two inline elements that the layout dropped (at the end of a line) is still a space to copy.
			if (ps && !(cache.index.has(n)) && dom.get_display_text(n).length() > 0 && dom.get_display_text(n).strip_edges().is_empty()) {
				pending_space = true;
			}
		}
		if (descend && node.first_child != INVALID_NODE) {
			n = node.first_child;
			continue;
		}
		while (n != INVALID_NODE) {
			if (dom.get(n).next_sibling != INVALID_NODE) {
				n = dom.get(n).next_sibling;
				break;
			}
			n = dom.get(n).parent;
			if (n == doc) {
				n = INVALID_NODE;
			}
		}
	}
	return cache;
}

bool TouchSelection::_resolve(HtmlView &p_view, const Runs &p_runs, const Endpoint &p_end, Pos &r_pos) const {
	if (p_end.node == INVALID_NODE || !p_view.dom.is_alive(p_end.node, p_end.generation)) {
		return false;
	}
	HashMap<NodeId, int>::ConstIterator it = p_runs.index.find(p_end.node);
	if (!it) {
		return false;
	}
	if (p_end.offset > p_runs.runs[it->value].length) {
		return false; // the text was changed to something shorter than the selection was in: the selection is over
	}
	r_pos.run = it->value;
	r_pos.offset = MAX(p_end.offset, 0);
	return true;
}

TouchSelection::Endpoint TouchSelection::_endpoint(HtmlView &p_view, const Runs &p_runs, const Pos &p_pos) const {
	Endpoint e;
	if (p_pos.run >= 0 && p_pos.run < (int)p_runs.runs.size()) {
		e.node = p_runs.runs[p_pos.run].node;
		e.generation = p_view.dom.get(e.node).generation;
		e.offset = p_pos.offset;
	}
	return e;
}

bool TouchSelection::_ordered(HtmlView &p_view, const Runs &p_runs, Pos &r_a, Pos &r_b) const {
	Pos a, b;
	if (!_resolve(p_view, p_runs, anchor, a) || !_resolve(p_view, p_runs, focus, b)) {
		return false;
	}
	if (b < a) {
		SWAP(a, b);
	}
	r_a = a;
	r_b = b;
	return true;
}

// Where a run's text is drawn: the offset of its element's box from the layout, with the scrolling above it applied. True when that is
// all there is to it (no transform above the text); text in transformed content is placed by the same offset and is not hit.
bool TouchSelection::_run_offset(HtmlView &p_view, NodeId p_text, Vector2 &r_offset) {
	const NodeId element = p_view._element_of(p_text);
	Vector2 q[4];
	if (element == INVALID_NODE || !p_view._visual_quad_of(element, true, q)) {
		r_offset = Vector2();
		return false;
	}
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(element);
	const Rect2 border = p_view.layout_tree.boxes[it->value].border_rect;
	r_offset = q[0] - border.position;
	const Vector2 expected[4] = { border.position, border.position + Vector2(border.size.x, 0), border.position + border.size, border.position + Vector2(0, border.size.y) };
	for (int i = 1; i < 4; i++) {
		if ((q[i] - expected[i] - r_offset).length() > 0.01f) {
			return false;
		}
	}
	return true;
}

bool TouchSelection::_hit(HtmlView &p_view, const Runs &p_runs, const Vector2 &p_point, bool p_nearest, Pos &r_pos) const {
	const float slop = interaction_setting("html_ui/gestures/touch_slop", 8.0f) * 0.5f;
	const NodeId top = p_nearest ? INVALID_NODE : p_view._node_at(p_point);
	if (!p_nearest && top == INVALID_NODE) {
		return false;
	}
	float best_dy = 1e30f, best_dx = 1e30f;
	bool found = false;
	for (int i = 0; i < (int)p_runs.runs.size(); i++) {
		const Run &run = p_runs.runs[i];
		const Box &box = p_view.layout_tree.boxes[run.box];
		Vector2 d;
		const bool plain = _run_offset(p_view, run.node, d);
		if (!p_nearest && !plain) {
			continue;
		}
		if (!p_nearest) {
			// What is drawn over the text is what the finger is on: the element under it must be the text's own or inside it.
			const NodeId parent = p_view._element_of(run.node);
			bool inside = false;
			for (NodeId e = top; e != INVALID_NODE && p_view.dom.is_alive(e); e = p_view.dom.get(e).parent) {
				if (e == parent) {
					inside = true;
					break;
				}
			}
			if (!inside) {
				continue;
			}
		}
		for (const TextFragment &f : box.text_fragments) {
			if (f.clamped || f.ellipsis) {
				continue;
			}
			const Rect2 rect(f.rect.position + d, f.rect.size);
			if (!p_nearest) {
				if (rect.grow(slop).has_point(p_point)) {
					r_pos.run = i;
					r_pos.offset = offset_in_fragment(f, rect, p_point);
					return true;
				}
				continue;
			}
			const float dy = p_point.y < rect.position.y ? rect.position.y - p_point.y : (p_point.y > rect.get_end().y ? p_point.y - rect.get_end().y : 0.0f);
			const float dx = p_point.x < rect.position.x ? rect.position.x - p_point.x : (p_point.x > rect.get_end().x ? p_point.x - rect.get_end().x : 0.0f);
			if (dy < best_dy - 0.5f || (Math::abs(dy - best_dy) <= 0.5f && dx < best_dx)) {
				best_dy = dy;
				best_dx = dx;
				r_pos.run = i;
				r_pos.offset = offset_in_fragment(f, rect, p_point);
				found = true;
			}
		}
	}
	return found;
}

bool TouchSelection::_word_at(HtmlView &p_view, const Runs &p_runs, const Pos &p_pos, Pos &r_lo, Pos &r_hi) const {
	if (p_pos.run < 0 || p_pos.run >= (int)p_runs.runs.size()) {
		return false;
	}
	const Run &run = p_runs.runs[p_pos.run];
	const String &text = p_view.layout_tree.boxes[run.box].text;
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	int32_t lo = 0, hi = run.length;
	if (ts) {
		const PackedInt32Array breaks = ts->string_get_word_breaks(text, "");
		int best = -1;
		int32_t best_distance = INT32_MAX;
		for (int i = 0; i + 1 < breaks.size(); i += 2) {
			const int32_t s = breaks[i], e = breaks[i + 1];
			const int32_t distance = p_pos.offset < s ? s - p_pos.offset : (p_pos.offset > e ? p_pos.offset - e : 0);
			if (distance < best_distance) {
				best_distance = distance;
				best = i;
				if (distance == 0) {
					break;
				}
			}
		}
		if (best >= 0) {
			lo = breaks[best];
			hi = breaks[best + 1];
		}
	}
	r_lo.run = r_hi.run = p_pos.run;
	r_lo.offset = CLAMP(lo, 0, run.length);
	r_hi.offset = CLAMP(hi, 0, run.length);
	return r_lo.offset < r_hi.offset;
}

void TouchSelection::_selection_rects(HtmlView &p_view, const Runs &p_runs, const Pos &p_a, const Pos &p_b, Vector<Rect2> &r_rects) const {
	for (int i = p_a.run; i <= p_b.run && i < (int)p_runs.runs.size(); i++) {
		const Run &run = p_runs.runs[i];
		const int32_t lo = i == p_a.run ? p_a.offset : 0;
		const int32_t hi = i == p_b.run ? p_b.offset : run.length;
		if (lo >= hi) {
			continue;
		}
		Vector<Rect2> rects;
		html_ui_text_range_rects(p_view.layout_tree.boxes[run.box], lo, hi, rects);
		Vector2 d;
		_run_offset(p_view, run.node, d);
		for (Rect2 r : rects) {
			r.position += d;
			r_rects.push_back(r);
		}
	}
}

String TouchSelection::_text(HtmlView &p_view, const Runs &p_runs, const Pos &p_a, const Pos &p_b) const {
	String out;
	NodeId block = INVALID_NODE;
	bool first = true;
	for (int i = p_a.run; i <= p_b.run && i < (int)p_runs.runs.size(); i++) {
		const Run &run = p_runs.runs[i];
		const int32_t lo = i == p_a.run ? p_a.offset : 0;
		const int32_t hi = i == p_b.run ? p_b.offset : run.length;
		if (lo >= hi) {
			continue;
		}
		if (!first && run.block != block) {
			out += "\n";
		} else if (!first && run.space_before && !out.is_empty() && out[out.length() - 1] != ' ' && out[out.length() - 1] != '\n' && p_view.layout_tree.boxes[run.box].text[lo] != ' ') {
			out += " ";
		}
		first = false;
		block = run.block;
		out += p_view.layout_tree.boxes[run.box].text.substr(lo, hi - lo);
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// The selection

void TouchSelection::_changed(HtmlView &p_view) {
	geometry_valid = false;
	draw_dirty = true;
	p_view.paint_soft = true;
	p_view.queue_update();
}

void TouchSelection::clear(HtmlView &p_view) {
	const bool was = active;
	active = false;
	has_word = false;
	by_mouse = false;
	granularity = BY_CHAR;
	drag = DRAG_NONE;
	drag_touch = -1;
	pending_clear = -1;
	bar_touch = -1;
	bar_press = 0;
	highlights.boxes.clear();
	geometry_valid = false;
	draw_dirty = true;
	if (was) {
		p_view.paint_soft = true;
		p_view.queue_update();
	}
	_draw(p_view);
}

void TouchSelection::select_all(HtmlView &p_view) {
	p_view.update_now();
	const Runs &runs = _runs(p_view);
	if (runs.runs.is_empty()) {
		return;
	}
	Pos a, b;
	a.run = 0;
	a.offset = 0;
	b.run = (int)runs.runs.size() - 1;
	b.offset = runs.runs[b.run].length;
	anchor = _endpoint(p_view, runs, a);
	focus = _endpoint(p_view, runs, b);
	has_word = false;
	by_mouse = p_view.mouse_text_selection && !p_view.touch_text_selection; // (a script's select all on a desktop view has no handles to show)
	granularity = BY_CHAR;
	active = true;
	_changed(p_view);
}

String TouchSelection::get_text(HtmlView &p_view) {
	if (!active) {
		return String();
	}
	const Runs &runs = _runs(p_view);
	Pos a, b;
	if (!_ordered(p_view, runs, a, b)) {
		return String();
	}
	return _text(p_view, runs, a, b);
}

void TouchSelection::copy(HtmlView &p_view) {
	const String text = get_text(p_view);
	if (!text.is_empty()) {
		clipboard_write(text);
	}
}

const FindHighlights *TouchSelection::get_highlights(HtmlView &p_view) {
	if (!active) {
		return nullptr;
	}
	const Runs &runs = _runs(p_view);
	Pos a, b;
	if (!_ordered(p_view, runs, a, b)) {
		active = false; // the text it was in is gone
		drag = DRAG_NONE;
		draw_dirty = true;
		return nullptr;
	}
	highlights.boxes.clear();
	for (int i = a.run; i <= b.run; i++) {
		const Run &run = runs.runs[i];
		FindRange r;
		r.start = i == a.run ? a.offset : 0;
		r.end = i == b.run ? b.offset : run.length;
		if (r.start < r.end) {
			highlights.boxes[run.box].push_back(r);
		}
	}
	return highlights.boxes.is_empty() ? nullptr : &highlights;
}

bool TouchSelection::begin_from_long_press(HtmlView &p_view, const Vector2 &p_pos, int p_touch_index) {
	if (!p_view.touch_text_selection) {
		return false;
	}
	p_view._update_if_pending();
	const Runs &runs = _runs(p_view);
	Pos at;
	if (!_hit(p_view, runs, p_pos, false, at)) {
		return false;
	}
	// A link, a summary or something that can be dragged has its own long press.
	const NodeId element = p_view._element_of(runs.runs[at.run].node);
	for (NodeId e = element; e != INVALID_NODE && p_view.dom.is_alive(e) && p_view.dom.get(e).type == NODE_ELEMENT; e = p_view.dom.get(e).parent) {
		const StringName &tag = p_view.dom.get(e).tag;
		if ((tag == SNAME("a") && p_view.dom.has_attribute(e, SNAME("href"))) || tag == SNAME("summary") || p_view.dom.has_attribute(e, SNAME("draggable"))) {
			return false;
		}
	}
	Pos lo, hi;
	if (!_word_at(p_view, runs, at, lo, hi)) {
		return false;
	}
	anchor = _endpoint(p_view, runs, lo);
	focus = _endpoint(p_view, runs, hi);
	word_lo = anchor;
	word_hi = focus;
	has_word = true;
	by_mouse = false;
	active = true;
	drag = DRAG_CONTINUE;
	drag_touch = p_touch_index;
	grab_offset = Vector2();
	finger = p_pos;
	drag_moved = false;
	pending_clear = -1;
	// The press that began as a click goes no further: the page gets pointercancel, and the mouse a press it will not click on.
	p_view.pointers.cancel_pointer(p_view, 2 + p_touch_index);
	p_view.pressed_target[0] = HtmlView::NodeRef();
	_changed(p_view);
	return true;
}

int TouchSelection::_handle_at(HtmlView &p_view, const Vector2 &p_pos) {
	geometry_valid = false;
	_geometry(p_view);
	int best = -1;
	float best_distance = 1e30f;
	for (int i = 0; i < 2; i++) {
		if (!handle_shown[i]) {
			continue;
		}
		const Rect2 target(handle_center[i] - Vector2(TOUCH_TARGET, TOUCH_TARGET) * 0.5f, Vector2(TOUCH_TARGET, TOUCH_TARGET));
		if (target.has_point(p_pos)) {
			const float distance = handle_center[i].distance_to(p_pos);
			if (distance < best_distance) {
				best_distance = distance;
				best = i;
			}
		}
	}
	return best;
}

void TouchSelection::_apply_target(HtmlView &p_view, const Runs &p_runs, const Pos &p_target) {
	Pos fixed;
	if (!_resolve(p_view, p_runs, anchor, fixed)) {
		return;
	}
	Pos lo, hi, wl, wh;
	const bool origin = has_word && _resolve(p_view, p_runs, word_lo, lo) && _resolve(p_view, p_runs, word_hi, hi);
	const bool word = _word_at(p_view, p_runs, p_target, wl, wh);
	Pos moving = p_target;
	if (origin && (fixed == lo || fixed == hi) && !(p_target < lo) && !(hi < p_target)) {
		// Inside the word the press began on: by character.
	} else if (word) {
		moving = p_target < fixed ? wl : wh;
	}
	const Endpoint e = _endpoint(p_view, p_runs, moving);
	if (e == focus) {
		return;
	}
	focus = e;
	_changed(p_view);
}

void TouchSelection::_drag_to(HtmlView &p_view, const Vector2 &p_finger) {
	finger = p_finger;
	drag_moved = true;
	const Runs &runs = _runs(p_view);
	Pos at;
	if (_hit(p_view, runs, p_finger - grab_offset, true, at)) {
		if (by_mouse) {
			_apply_mouse_target(p_view, runs, at);
		} else {
			_apply_target(p_view, runs, at);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Touches

bool TouchSelection::_tap_to_clear_ok(HtmlView &p_view, const Vector2 &p_pos, double p_time) const {
	return p_pos.distance_to(pending_pos) <= interaction_setting("html_ui/gestures/touch_slop", 8.0f) && p_time - pending_time < interaction_setting("html_ui/gestures/long_press_time", 500.0f) / 1000.0;
}

void TouchSelection::_perform_bar(HtmlView &p_view, int p_button) {
	if (p_button == 1) {
		copy(p_view);
		clear(p_view);
	} else if (p_button == 2) {
		select_all(p_view);
	}
}

bool TouchSelection::touch_input(HtmlView &p_view, const Ref<InputEvent> &p_event) {
	if (!active || !p_view.touch_text_selection) {
		return false;
	}
	Ref<InputEventScreenTouch> t = p_event;
	Ref<InputEventScreenDrag> d = p_event;
	if (t.is_valid() && t->is_pressed()) {
		const int index = t->get_index();
		const Vector2 pos = t->get_position();
		if (drag == DRAG_HANDLE) {
			return true; // a drag of a handle owns the fingers
		}
		if (drag == DRAG_CONTINUE && index != drag_touch) {
			drag = DRAG_NONE; // a second finger: the first one is done extending (a pinch or a scroll begins)
			drag_touch = -1;
			_changed(p_view);
		}
		const int handle = _handle_at(p_view, pos);
		if (handle >= 0) {
			p_view._update_if_pending();
			const Runs &runs = _runs(p_view);
			Pos a, b;
			if (!_ordered(p_view, runs, a, b)) {
				return false;
			}
			anchor = _endpoint(p_view, runs, handle == 0 ? b : a);
			focus = _endpoint(p_view, runs, handle == 0 ? a : b);
			drag = DRAG_HANDLE;
			drag_touch = index;
			drag_moved = false;
			const Rect2 line = handle == 0 ? first_rect : last_rect;
			grab_offset = pos - (handle_point[handle] - Vector2(0, line.size.y * 0.5f));
			finger = pos;
			mouse_swallow = true;
			_changed(p_view);
			return true;
		}
		if (bar_shown && bar_rect.has_point(pos)) {
			bar_touch = index;
			bar_press = copy_rect.has_point(pos) ? 1 : (all_rect.has_point(pos) ? 2 : 0);
			mouse_swallow = true;
			draw_dirty = true;
			return true;
		}
		pending_clear = index;
		pending_pos = pos;
		pending_time = p_view.pointers.now();
		return false;
	}
	if (t.is_valid()) {
		const int index = t->get_index();
		if (drag != DRAG_NONE && index == drag_touch) {
			const bool handle = drag == DRAG_HANDLE;
			drag = DRAG_NONE;
			drag_touch = -1;
			mouse_swallow = false;
			_changed(p_view);
			return handle; // the finger that made the selection lifts through the gesture code as any long press does
		}
		if (bar_touch == index) {
			const int pressed = bar_press;
			const Rect2 button = pressed == 1 ? copy_rect : all_rect;
			bar_touch = -1;
			bar_press = 0;
			mouse_swallow = false;
			draw_dirty = true;
			if (!t->is_canceled() && pressed != 0 && button.has_point(t->get_position())) {
				_perform_bar(p_view, pressed);
			}
			return true;
		}
		if (pending_clear == index) {
			pending_clear = -1;
			if (!t->is_canceled() && _tap_to_clear_ok(p_view, t->get_position(), p_view.pointers.now())) {
				clear(p_view); // a tap elsewhere; the tap itself goes on to the page
			}
		}
		return false;
	}
	if (d.is_valid()) {
		const int index = d->get_index();
		if (drag != DRAG_NONE && index == drag_touch) {
			_drag_to(p_view, d->get_position());
			return true;
		}
		if (bar_touch == index) {
			return true;
		}
		if (pending_clear == index && d->get_position().distance_to(pending_pos) > interaction_setting("html_ui/gestures/touch_slop", 8.0f)) {
			pending_clear = -1; // a scroll or a swipe, not a tap
		}
	}
	return false;
}

bool TouchSelection::swallows_mouse(HtmlView &p_view, const Ref<InputEvent> &p_event) {
	Ref<InputEventMouse> m = p_event;
	if (m.is_null() || !Pointers::is_emulated(m) || !p_view.touch_text_selection) {
		return false;
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed()) {
		// (Godot's mouse press comes before the touch that made it, so the place decides.)
		if (!active || mb->get_button_index() != MouseButton::LEFT) {
			return false;
		}
		if (_handle_at(p_view, mb->get_position()) >= 0 || (bar_shown && bar_rect.has_point(mb->get_position()))) {
			mouse_swallow = true;
			return true;
		}
		return false;
	}
	if (mb.is_valid()) {
		if (mouse_swallow || drag != DRAG_NONE) {
			// The release of a press the selection took. (A finger that was extending the selection lets its release through: the page's
			// mouse press was cancelled when the selection began.)
			const bool swallow = mouse_swallow;
			mouse_swallow = false;
			return swallow;
		}
		return false;
	}
	return mouse_swallow || drag != DRAG_NONE;
}

// ---------------------------------------------------------------------------------------------------------------------
// Geometry, scrolling, drawing

void TouchSelection::_geometry(HtmlView &p_view) {
	if (geometry_valid) {
		return;
	}
	geometry_valid = true;
	handle_shown[0] = handle_shown[1] = false;
	bar_shown = false;
	if (!active) {
		return;
	}
	const Runs &runs = _runs(p_view);
	Pos a, b;
	if (!_ordered(p_view, runs, a, b)) {
		return;
	}
	Vector<Rect2> rects;
	_selection_rects(p_view, runs, a, b, rects);
	if (rects.is_empty()) {
		return;
	}
	first_rect = rects[0];
	last_rect = rects[rects.size() - 1];
	if (by_mouse) {
		return; // a mouse has no handles to hold and no bar to tap: the highlight is all there is
	}
	const Rect2 view_rect(Vector2(), p_view.get_size());
	handle_point[0] = Vector2(first_rect.position.x, first_rect.get_end().y);
	handle_point[1] = Vector2(last_rect.get_end().x, last_rect.get_end().y);
	handle_center[0] = handle_point[0] + Vector2(-8.0f, HANDLE_RADIUS);
	handle_center[1] = handle_point[1] + Vector2(8.0f, HANDLE_RADIUS);
	handle_shown[0] = view_rect.grow(HANDLE_RADIUS).has_point(handle_point[0]) && view_rect.grow(2.0f).intersects(first_rect);
	handle_shown[1] = view_rect.grow(HANDLE_RADIUS).has_point(handle_point[1]) && view_rect.grow(2.0f).intersects(last_rect);
	bool visible = false;
	for (const Rect2 &r : rects) {
		if (view_rect.intersects(r)) {
			visible = true;
			break;
		}
	}
	Ref<Font> font;
	int size = 0;
	bar_font(p_view, font, size);
	if (!visible || drag != DRAG_NONE) {
		return;
	}
	const String copy_text = p_view.atr(ETR("Copy"));
	const String all_text = p_view.atr(ETR("Select All"));
	const float pad = 18.0f;
	// (A view with no font to ask, as in a headless test, still has a bar: its words are measured at half an em a letter.)
	const float w1 = (font.is_valid() ? font->get_string_size(copy_text, HORIZONTAL_ALIGNMENT_LEFT, -1, size).x : copy_text.length() * size * 0.5f) + 2.0f * pad;
	const float w2 = (font.is_valid() ? font->get_string_size(all_text, HORIZONTAL_ALIGNMENT_LEFT, -1, size).x : all_text.length() * size * 0.5f) + 2.0f * pad;
	const float left = MIN(first_rect.position.x, last_rect.position.x);
	const float right = MAX(first_rect.get_end().x, last_rect.get_end().x);
	float x = (left + right) * 0.5f - (w1 + w2) * 0.5f;
	float y = first_rect.position.y - BAR_HEIGHT - 10.0f;
	if (y < 4.0f) {
		y = last_rect.get_end().y + 2.0f * HANDLE_RADIUS + 14.0f;
	}
	x = CLAMP(x, 4.0f, MAX(4.0f, view_rect.size.x - (w1 + w2) - 4.0f));
	y = CLAMP(y, 4.0f, MAX(4.0f, view_rect.size.y - BAR_HEIGHT - 4.0f));
	copy_rect = Rect2(x, y, w1, BAR_HEIGHT);
	all_rect = Rect2(x + w1, y, w2, BAR_HEIGHT);
	bar_rect = Rect2(x, y, w1 + w2, BAR_HEIGHT);
	bar_shown = true;
}

void TouchSelection::_draw(HtmlView &p_view) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	if (!active) {
		if (overlay.is_valid() && draw_dirty) {
			rs->canvas_item_clear(overlay);
		}
		draw_dirty = false;
		return;
	}
	_geometry(p_view);
	const String key = vformat("%s %s %s %s %d %d", handle_center[0], handle_center[1], bar_rect, String::num_int64(bar_shown) + String::num_int64(handle_shown[0]) + String::num_int64(handle_shown[1]), bar_press, (int)drag);
	if (!draw_dirty && key == drawn_key) {
		return;
	}
	draw_dirty = false;
	drawn_key = key;
	if (!overlay.is_valid()) {
		overlay = rs->canvas_item_create();
		rs->canvas_item_set_parent(overlay, p_view.get_canvas_item());
		rs->canvas_item_set_z_index(overlay, RSE::CANVAS_ITEM_Z_MAX);
	}
	rs->canvas_item_clear(overlay);
	for (int i = 0; i < 2; i++) {
		if (!handle_shown[i]) {
			continue;
		}
		const Rect2 line = i == 0 ? first_rect : last_rect;
		rs->canvas_item_add_rect(overlay, Rect2(handle_point[i].x - 1.5f, line.position.y - 0.5f, 3.0f, line.size.y + HANDLE_RADIUS + 1.0f), HANDLE_RING);
		rs->canvas_item_add_rect(overlay, Rect2(handle_point[i].x - 1.0f, line.position.y, 2.0f, line.size.y + HANDLE_RADIUS), HANDLE_COLOR);
		rs->canvas_item_add_circle(overlay, handle_center[i], HANDLE_RADIUS + 1.5f, HANDLE_RING);
		rs->canvas_item_add_circle(overlay, handle_center[i], HANDLE_RADIUS, HANDLE_COLOR);
	}
	if (bar_shown) {
		Ref<Font> font;
		int size = 0;
		bar_font(p_view, font, size);
		if (bar_style.is_null()) {
			bar_style.instantiate();
			bar_style->set_bg_color(BAR_COLOR);
			bar_style->set_corner_radius_all((int)(BAR_HEIGHT * 0.5f));
			bar_style->set_shadow_color(Color(0, 0, 0, 0.35f));
			bar_style->set_shadow_size(6);
		}
		bar_style->draw(overlay, bar_rect);
		if (bar_press != 0) {
			rs->canvas_item_add_rect(overlay, (bar_press == 1 ? copy_rect : all_rect).grow(-3.0f), BAR_PRESSED);
		}
		rs->canvas_item_add_rect(overlay, Rect2(all_rect.position.x - 0.5f, bar_rect.position.y + 10.0f, 1.0f, BAR_HEIGHT - 20.0f), Color(1, 1, 1, 0.25f));
		if (font.is_valid()) {
			const float height = font->get_height(size);
			const float baseline = bar_rect.position.y + (BAR_HEIGHT - height) * 0.5f + font->get_ascent(size);
			font->draw_string(overlay, Vector2(copy_rect.position.x, baseline), p_view.atr(ETR("Copy")), HORIZONTAL_ALIGNMENT_CENTER, copy_rect.size.x, size, Color(1, 1, 1));
			font->draw_string(overlay, Vector2(all_rect.position.x, baseline), p_view.atr(ETR("Select All")), HORIZONTAL_ALIGNMENT_CENTER, all_rect.size.x, size, Color(1, 1, 1));
		}
	}
}

// While a finger drags an end of the selection near an edge of the container the selection is in, the container scrolls.
void TouchSelection::_autoscroll(HtmlView &p_view, double p_delta) {
	if (drag == DRAG_NONE || !drag_moved) {
		return;
	}
	const Runs &runs = _runs(p_view);
	Pos at;
	if (!_resolve(p_view, runs, focus, at)) {
		return;
	}
	const float edge = interaction_setting("html_ui/drag/autoscroll_edge", 48.0f);
	const float speed = interaction_setting("html_ui/drag/autoscroll_speed", 700.0f);
	if (edge <= 0.0f || speed <= 0.0f) {
		return;
	}
	const NodeId start = p_view._element_of(runs.runs[at.run].node);
	bool scrolled = false;
	for (int axis = 0; axis < 2; axis++) {
		for (int sign = -1; sign <= 1; sign += 2) {
			Vector2 dir;
			dir[axis] = (float)sign;
			const BoxId box = p_view._find_scroll_box(start, dir);
			if (box == INVALID_BOX) {
				continue;
			}
			Rect2 port(Vector2(), p_view.get_size());
			if (box != 0 && p_view.layout_tree.boxes[box].node != INVALID_NODE) {
				port = port.intersection(p_view._visual_rect_of(p_view.layout_tree.boxes[box].node, true));
			}
			const float gap = sign < 0 ? finger[axis] - port.position[axis] : port.get_end()[axis] - finger[axis];
			if (gap >= edge) {
				continue;
			}
			const float factor = CLAMP(1.0f - gap / edge, 0.1f, 2.0f);
			Vector2 delta;
			delta[axis] = (float)sign * speed * (float)p_delta * factor;
			if (p_view._scroll_box_by(box, delta)) {
				scrolled = true;
			}
		}
	}
	if (scrolled) {
		geometry_valid = false;
		draw_dirty = true;
		p_view.update_now(); // the finger is over other text now
		_drag_to(p_view, finger);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The mouse (task 638)

// The block the run is in: the runs on either side that have the same block container, which is what a triple click selects.
bool TouchSelection::_block_at(const Runs &p_runs, const Pos &p_pos, Pos &r_lo, Pos &r_hi) const {
	if (p_pos.run < 0 || p_pos.run >= (int)p_runs.runs.size()) {
		return false;
	}
	const NodeId block = p_runs.runs[p_pos.run].block;
	int first = p_pos.run, last = p_pos.run;
	while (first > 0 && p_runs.runs[first - 1].block == block) {
		first--;
	}
	while (last + 1 < (int)p_runs.runs.size() && p_runs.runs[last + 1].block == block) {
		last++;
	}
	r_lo.run = first;
	r_lo.offset = 0;
	r_hi.run = last;
	r_hi.offset = p_runs.runs[last].length;
	return true;
}

// `user-select: all`: the whole text of the outermost element that has it, around the position. False when none does.
bool TouchSelection::_all_extent(HtmlView &p_view, const Runs &p_runs, const Pos &p_pos, Pos &r_lo, Pos &r_hi) const {
	if (p_pos.run < 0 || p_pos.run >= (int)p_runs.runs.size()) {
		return false;
	}
	NodeId top = INVALID_NODE;
	for (NodeId e = p_view._element_of(p_runs.runs[p_pos.run].node); e != INVALID_NODE && p_view.dom.is_alive(e) && p_view.dom.get(e).type == NODE_ELEMENT; e = p_view.dom.get(e).parent) {
		const ComputedStyle *st = p_view._style_of(e);
		if (st && st->user_select == 3) {
			top = e;
		}
	}
	if (top == INVALID_NODE) {
		return false;
	}
	int first = p_pos.run, last = p_pos.run;
	while (first > 0 && p_view.dom.is_inclusive_ancestor(top, p_runs.runs[first - 1].node)) {
		first--;
	}
	while (last + 1 < (int)p_runs.runs.size() && p_view.dom.is_inclusive_ancestor(top, p_runs.runs[last + 1].node)) {
		last++;
	}
	r_lo.run = first;
	r_lo.offset = 0;
	r_hi.run = last;
	r_hi.offset = p_runs.runs[last].length;
	return true;
}

// What the press or the drag point at selects as one unit: a character position, a word or a block, grown to the whole of an element
// that has `user-select: all`.
void TouchSelection::_range_at(HtmlView &p_view, const Runs &p_runs, const Pos &p_pos, Granularity p_by, Pos &r_lo, Pos &r_hi) const {
	r_lo = r_hi = p_pos;
	if (p_by == BY_WORD) {
		_word_at(p_view, p_runs, p_pos, r_lo, r_hi);
	} else if (p_by == BY_BLOCK) {
		_block_at(p_runs, p_pos, r_lo, r_hi);
	}
	Pos all_lo, all_hi;
	if (_all_extent(p_view, p_runs, p_pos, all_lo, all_hi)) {
		if (all_lo < r_lo) {
			r_lo = all_lo;
		}
		if (r_hi < all_hi) {
			r_hi = all_hi;
		}
	}
}

// Moves the end that follows the pointer to p_target, by the unit the press began with: the unit under the pointer is selected whole
// and the one the press began on stays whole at the other end.
void TouchSelection::_apply_mouse_target(HtmlView &p_view, const Runs &p_runs, const Pos &p_target) {
	Pos origin_lo, origin_hi;
	if (!_resolve(p_view, p_runs, word_lo, origin_lo) || !_resolve(p_view, p_runs, word_hi, origin_hi)) {
		return;
	}
	Pos lo, hi;
	_range_at(p_view, p_runs, p_target, granularity, lo, hi);
	Pos fixed, moving;
	if (p_target < origin_lo) {
		fixed = origin_hi;
		moving = lo;
	} else if (origin_hi < p_target) {
		fixed = origin_lo;
		moving = hi;
	} else {
		fixed = origin_lo;
		moving = origin_hi;
	}
	const Endpoint a = _endpoint(p_view, p_runs, fixed);
	const Endpoint f = _endpoint(p_view, p_runs, moving);
	if (a == anchor && f == focus) {
		return;
	}
	anchor = a;
	focus = f;
	_changed(p_view);
}

bool TouchSelection::mouse_press(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event) {
	if (!p_view.mouse_text_selection || p_event->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	const Vector2 pos = p_event->get_position();
	const double now = p_view.pointers.now();
	if (click_time >= 0.0 && now - click_time <= MULTI_CLICK_TIME && pos.distance_to(click_pos) <= MULTI_CLICK_DISTANCE) {
		click_count = MIN(click_count + 1, 3);
	} else {
		click_count = 1;
	}
	click_time = now;
	click_pos = pos;
	const bool extend = p_event->is_shift_pressed() && active;
	drag = DRAG_NONE;
	p_view._update_if_pending();
	const Runs &runs = _runs(p_view);
	Pos at;
	bool selectable = _hit(p_view, runs, pos, false, at);
	if (selectable) {
		// A link, a summary or something that can be dragged has its own press.
		for (NodeId e = p_view._element_of(runs.runs[at.run].node); e != INVALID_NODE && p_view.dom.is_alive(e) && p_view.dom.get(e).type == NODE_ELEMENT; e = p_view.dom.get(e).parent) {
			const StringName &tag = p_view.dom.get(e).tag;
			if ((tag == SNAME("a") && p_view.dom.has_attribute(e, SNAME("href"))) || tag == SNAME("summary") || p_view.dom.has_attribute(e, SNAME("draggable"))) {
				selectable = false;
				break;
			}
		}
	}
	if (!selectable) {
		if (active && !extend) {
			clear(p_view); // a press on something else ends the selection
		}
		return false;
	}
	if (extend) {
		// Shift+click: the end that stays is where it was, and the other follows the pointer by character until the button is up.
		Pos fixed;
		if (_resolve(p_view, runs, anchor, fixed)) {
			word_lo = word_hi = anchor;
			granularity = BY_CHAR;
			by_mouse = true;
			has_word = false;
			drag = DRAG_MOUSE;
			drag_moved = true;
			finger = pos;
			grab_offset = Vector2();
			_apply_mouse_target(p_view, runs, at);
			return true;
		}
	}
	if (active) {
		clear(p_view);
	}
	by_mouse = true;
	has_word = false;
	granularity = click_count == 1 ? BY_CHAR : (click_count == 2 ? BY_WORD : BY_BLOCK);
	finger = pos;
	grab_offset = Vector2();
	drag_moved = false;
	pending_clear = -1;
	Pos lo, hi;
	_range_at(p_view, runs, at, granularity, lo, hi);
	if (granularity == BY_CHAR && lo == hi) {
		// A plain press: nothing is selected until the pointer has moved.
		press_endpoint = _endpoint(p_view, runs, at);
		press_pos = pos;
		drag = DRAG_MOUSE_PENDING;
		return true;
	}
	if (lo == hi) {
		// A double click on white space or a text with no word: it goes on as a plain press.
		granularity = BY_CHAR;
		press_endpoint = _endpoint(p_view, runs, at);
		press_pos = pos;
		drag = DRAG_MOUSE_PENDING;
		return true;
	}
	anchor = _endpoint(p_view, runs, lo);
	focus = _endpoint(p_view, runs, hi);
	word_lo = anchor;
	word_hi = focus;
	active = true;
	drag = DRAG_MOUSE;
	drag_moved = true;
	_changed(p_view);
	return true;
}

void TouchSelection::mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event) {
	if (drag != DRAG_MOUSE_PENDING && drag != DRAG_MOUSE) {
		return;
	}
	if (!p_view.mouse_text_selection || !p_event->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
		drag = DRAG_NONE; // the release did not reach the view
		return;
	}
	const Vector2 pos = p_event->get_position();
	if (drag == DRAG_MOUSE_PENDING) {
		if (pos.distance_to(press_pos) < MOUSE_DRAG_SLOP) {
			return;
		}
		anchor = focus = word_lo = word_hi = press_endpoint;
		active = true;
		drag = DRAG_MOUSE;
	}
	_drag_to(p_view, pos);
}

void TouchSelection::mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event) {
	if (p_event->get_button_index() != MouseButton::LEFT || (drag != DRAG_MOUSE_PENDING && drag != DRAG_MOUSE)) {
		return;
	}
	drag = DRAG_NONE;
	if (active && anchor == focus) {
		clear(p_view); // dragged back to where it began: nothing is selected
	}
}

bool TouchSelection::copy_key(HtmlView &p_view, const Ref<InputEventKey> &p_event) {
	if (!active || p_event->get_keycode() != Key::C || !(p_event->is_ctrl_pressed() || p_event->is_meta_pressed()) || p_event->is_alt_pressed() || p_event->is_shift_pressed()) {
		return false;
	}
	const String text = get_text(p_view);
	if (text.is_empty()) {
		return false;
	}
	clipboard_write(text);
	return true;
}

void TouchSelection::mouse_option_off(HtmlView &p_view) {
	drag = (drag == DRAG_MOUSE || drag == DRAG_MOUSE_PENDING) ? DRAG_NONE : drag;
	if (active && by_mouse) {
		clear(p_view);
	}
}

void TouchSelection::tick(HtmlView &p_view, double p_delta) {
	if (!active) {
		if (draw_dirty) {
			_draw(p_view);
		}
		return;
	}
	if (by_mouse ? !p_view.mouse_text_selection : !p_view.touch_text_selection) {
		clear(p_view);
		return;
	}
	const Runs &runs = _runs(p_view);
	Pos a, b;
	if (!_ordered(p_view, runs, a, b)) {
		clear(p_view); // the text it was in is gone
		return;
	}
	_autoscroll(p_view, p_delta);
	geometry_valid = false; // (scrolling and layout move the text)
	_draw(p_view);
}

void TouchSelection::exit_tree(HtmlView &p_view) {
	if (active) {
		clear(p_view);
	}
}

void TouchSelection::free_overlay() {
	if (overlay.is_valid() && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(overlay);
	}
	overlay = RID();
}

// What a hand or a test needs to know.
Vector2 TouchSelection::get_handle_center(HtmlView &p_view, bool p_end) {
	p_view.update_now();
	geometry_valid = false;
	_geometry(p_view);
	return handle_center[p_end ? 1 : 0];
}

bool TouchSelection::is_handle_shown(HtmlView &p_view, bool p_end) {
	geometry_valid = false;
	_geometry(p_view);
	return handle_shown[p_end ? 1 : 0];
}

Rect2 TouchSelection::get_bar_rect(HtmlView &p_view) {
	geometry_valid = false;
	_geometry(p_view);
	return bar_rect;
}

Rect2 TouchSelection::get_copy_rect(HtmlView &p_view) {
	geometry_valid = false;
	_geometry(p_view);
	return copy_rect;
}

Rect2 TouchSelection::get_select_all_rect(HtmlView &p_view) {
	geometry_valid = false;
	_geometry(p_view);
	return all_rect;
}

bool TouchSelection::is_bar_shown(HtmlView &p_view) {
	geometry_valid = false;
	_geometry(p_view);
	return bar_shown;
}
