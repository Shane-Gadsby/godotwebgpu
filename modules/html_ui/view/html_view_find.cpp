/**************************************************************************/
/*  html_view_find.cpp                                                    */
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

#include "../layout/text_range_rects.h"
#include "find_fold_table.inc"
#include "html_view.h"

#include "servers/text/text_server.h"

using namespace HtmlUI;

// Find in page. The text of the page is gathered a stream at a time (an inline formatting context's text, joined across its inline
// elements; a block, a <br>, an inline-block or a flex or grid item starts another), each text node contributing what it shows: the
// processed text of its box when it has been laid out, so a match maps onto the line pieces it is drawn in exactly, else the text of the
// node with its white space collapsed (content-visibility: auto skipped it, hidden=until-found, a closed <details>). Not looked at:
// display: none, visibility: hidden, content-visibility: hidden (but hidden=until-found), scripts and styles, and the values of password
// fields and the options of a select (a text field's or textarea's own value, or its placeholder while it shows, is found, in a stream of its own). A match in text with no layout is revealed when it becomes the current one, as a fragment target is, and looked for again
// once it is laid out.

namespace {

struct FindSegment {
	NodeId node = INVALID_NODE;
	BoxId box = INVALID_BOX;
	int32_t from = 0; // where the node's text starts in the stream
	int32_t length = 0;
};

struct FindStream {
	String text;
	Vector<FindSegment> segments;
};

String collapse_white_space(const String &p_text) {
	String out;
	bool space = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') {
			space = true;
			continue;
		}
		if (space && !out.is_empty()) {
			out += ' ';
		}
		space = false;
		out += c;
	}
	if (space && !out.is_empty()) {
		out += ' ';
	}
	return out;
}

bool is_all_space(const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\f') {
			return false;
		}
	}
	return true;
}

} // namespace

void HtmlView::_find_rebuild(bool p_keep_current) {
	const int old_current = find.current;
	find.matches.clear();
	find.highlights.boxes.clear();
	find.current = -1;
	if (!find.active || find.query.is_empty() || dom.get_document_element() == INVALID_NODE) {
		return;
	}
	const NodeId doc = dom.get_document();
	LocalVector<FindStream> streams;
	FindStream cur;
	auto flush = [&]() {
		if (!cur.segments.is_empty()) {
			streams.push_back(cur);
		}
		cur = FindStream();
	};
	static const StringName until_found_attr("hidden");
	auto until_found = [&](NodeId p_node) {
		const String *h = dom.get_attribute(p_node, until_found_attr);
		return h && h->to_lower() == "until-found";
	};
	auto is_block = [&](NodeId p_node) {
		const ComputedStyle *st = _style_of(p_node);
		return !st || (st->display != DISPLAY_INLINE && st->display != DISPLAY_CONTENTS && st->display != DISPLAY_RUBY && st->display != DISPLAY_RUBY_BASE && st->display != DISPLAY_RUBY_TEXT);
	};
	auto findable = [&](NodeId p_node, const HtmlUI::Node &p_n) {
		if (p_n.internal) {
			return false;
		}
		const String tag = String(p_n.tag);
		if (tag == "script" || tag == "style" || tag == "template" || tag == "noscript" || tag == "head" || tag == "title" || tag == "textarea" || tag == "select" || tag == "input" || tag == "svg" || tag == "canvas") {
			return false;
		}
		const ComputedStyle *st = _style_of(p_node);
		if (!st || st->display == DISPLAY_NONE) {
			return false;
		}
		return st->used_content_visibility() != CONTENT_VISIBILITY_HIDDEN || until_found(p_node);
	};
	NodeId n = dom.get(doc).first_child;
	int guard = 0;
	while (n != INVALID_NODE && guard++ < 10000000) {
		const HtmlUI::Node &node = dom.get(n);
		bool descend = false;
		if (node.type == NODE_ELEMENT) {
			if (is_block(n) || node.tag == SNAME("br")) {
				flush();
			}
			descend = findable(n, node);
			// A text field's or a textarea's value is text of its own, found as Chrome finds it and painted inside the control.
			String value;
			if (!node.internal && (node.tag == SNAME("input") || node.tag == SNAME("textarea")) && forms.find_text(dom, n, value) && !value.is_empty()) {
				const ComputedStyle *cs = _style_of(n);
				HashMap<NodeId, BoxId>::ConstIterator cit = layout_tree.node_to_box.find(n);
				if (cs && cs->display != DISPLAY_NONE && cs->visibility == VISIBILITY_VISIBLE && cs->used_content_visibility() != CONTENT_VISIBILITY_HIDDEN && cit && cit->value < layout_tree.boxes.size()) {
					flush();
					FindSegment seg;
					seg.node = n;
					seg.box = cit->value;
					seg.from = 0;
					seg.length = value.length();
					cur.text = value;
					cur.segments.push_back(seg);
					flush();
				}
			}
		} else if (node.type == NODE_TEXT) {
			const ComputedStyle *ps = node.parent != INVALID_NODE ? _style_of(node.parent) : nullptr;
			if (ps && ps->visibility == VISIBILITY_VISIBLE) {
				String text;
				BoxId box = INVALID_BOX;
				HashMap<NodeId, BoxId>::ConstIterator it = layout_tree.node_to_box.find(n);
				if (it && it->value < layout_tree.boxes.size() && layout_tree.boxes[it->value].type == BOX_TEXT && !layout_tree.boxes[it->value].text_fragments.is_empty()) {
					box = it->value;
					text = layout_tree.boxes[box].text;
				} else {
					const String &raw = dom.get_display_text(n);
					if (!(it && is_all_space(raw))) { // (a box with no pieces and only white space is white space between blocks)
						text = collapse_white_space(raw);
					}
				}
				if (!text.is_empty()) {
					FindSegment seg;
					seg.node = n;
					seg.box = box;
					seg.from = cur.text.length();
					seg.length = text.length();
					cur.text += text;
					cur.segments.push_back(seg);
				}
			}
		}
		if (descend && node.first_child != INVALID_NODE) {
			n = node.first_child;
			continue;
		}
		while (n != INVALID_NODE) {
			if (dom.get(n).type == NODE_ELEMENT && is_block(n)) {
				flush();
			}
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
	flush();
	// Case-insensitive find is accent-insensitive too, as Chrome's: "cafe" finds "Café" and "café" finds "cafe", a ligature or ß matches its
	// letters (NFKD without the marks, ß as ss). Each folded character remembers the characters of the text it came from.
	TextServer *ts = TextServerManager::get_singleton()->get_primary_interface().ptr();
	HashMap<char32_t, String> fold_cache;
	auto fold = [&](const String &p_text, Vector<int> *r_from, Vector<int> *r_to) {
		String out;
		for (int i = 0; i < p_text.length(); i++) {
			const char32_t c = p_text[i];
			String f;
			if (c < 0x80) {
				f = String::chr(c).to_lower();
			} else if (const String *known = fold_cache.getptr(c)) {
				f = *known;
			} else {
				bool tabled = false;
				if (c == 0xDF) { // ß
					f = "ss";
					tabled = true;
				}
				for (const FoldEntry &e : FIND_FOLD_TABLE) {
					if (!tabled && e.code == c) {
						f = e.text;
						tabled = true;
						break;
					}
				}
				if (!tabled) {
					f = ts ? ts->strip_diacritics(String::chr(c)) : String::chr(c);
				}
				f = f.to_lower();
				fold_cache[c] = f;
			}
			for (int k = 0; k < f.length(); k++) {
				out += f[k];
				if (r_from) {
					r_from->push_back(i);
					r_to->push_back(i + 1);
				}
			}
		}
		return out;
	};
	const String needle = find.case_sensitive ? find.query : fold(find.query, nullptr, nullptr);
	if (needle.is_empty()) {
		_find_set_highlights();
		return;
	}
	for (const FindStream &s : streams) {
		Vector<int> from_map, to_map;
		const String hay = find.case_sensitive ? s.text : fold(s.text, &from_map, &to_map);
		int pos = 0;
		while (pos <= hay.length() - needle.length()) {
			const int found = hay.find(needle, pos);
			if (found < 0) {
				break;
			}
			const int folded_end = found + needle.length();
			const int at = find.case_sensitive ? found : from_map[found];
			const int end = find.case_sensitive ? folded_end : to_map[folded_end - 1];
			FindMatch m;
			for (const FindSegment &seg : s.segments) {
				const int lo = MAX(at, seg.from), hi = MIN(end, seg.from + seg.length);
				if (lo < hi) {
					FindPiece p;
					p.node = seg.node;
					p.box = seg.box;
					p.start = lo - seg.from;
					p.end = hi - seg.from;
					m.pieces.push_back(p);
				}
			}
			find.matches.push_back(m);
			pos = folded_end;
		}
	}
	if (p_keep_current && !find.matches.is_empty()) {
		find.current = CLAMP(old_current, 0, find.matches.size() - 1);
	}
	_find_set_highlights();
}

void HtmlView::_find_set_highlights() {
	find.highlights.boxes.clear();
	for (int i = 0; i < find.matches.size(); i++) {
		for (const FindPiece &p : find.matches[i].pieces) {
			if (p.box == INVALID_BOX) {
				continue;
			}
			FindRange r;
			r.start = p.start;
			r.end = p.end;
			r.current = i == find.current;
			find.highlights.boxes[p.box].push_back(r);
		}
	}
}

Vector<Rect2> HtmlView::get_find_match_rects(int p_index) const {
	Vector<Rect2> out;
	if (p_index < 0 || p_index >= find.matches.size()) {
		return out;
	}
	for (const FindPiece &p : find.matches[p_index].pieces) {
		if (p.box == INVALID_BOX || p.box >= layout_tree.boxes.size()) {
			continue;
		}
		Vector<Rect2> rects;
		html_ui_text_range_rects(layout_tree.boxes[p.box], p.start, p.end, rects);
		const Vector2 scroll = _scroll_of_ancestors(p.box);
		for (Rect2 r : rects) {
			r.position -= scroll;
			out.push_back(r);
		}
	}
	return out;
}

bool HtmlView::_find_reveal(int p_index) {
	if (p_index < 0 || p_index >= find.matches.size()) {
		return false;
	}
	const uint64_t version = dom.get_version();
	for (const FindPiece &p : find.matches[p_index].pieces) {
		if (p.box != INVALID_BOX || !dom.is_alive(p.node)) {
			continue; // what is on screen needs no revealing (a visible <summary> is in a closed <details>)
		}
		const NodeId parent = dom.get(p.node).parent;
		if (parent != INVALID_NODE && dom.is_alive(parent)) {
			_reveal_ancestors(parent);
		}
	}
	return dom.get_version() != version;
}

int HtmlView::_find_go(int p_index) {
	if (find.matches.is_empty()) {
		find.current = -1;
		_find_set_highlights();
		return -1;
	}
	const int count = find.matches.size();
	find.current = ((p_index % count) + count) % count;
	bool unlaid = !find.matches[find.current].laid_out();
	if (_find_reveal(find.current)) {
		update_now();
		_find_rebuild(true);
		unlaid = true;
	}
	if (find.current >= 0 && find.current < find.matches.size()) {
		const FindMatch &m = find.matches[find.current];
		const NodeId text_node = m.pieces.is_empty() ? INVALID_NODE : m.pieces[0].node;
		const NodeId element = text_node != INVALID_NODE && dom.is_alive(text_node) ? dom.get(text_node).parent : INVALID_NODE;
		const Vector2 vs = get_size();
		// A match that is in view stays where it is; one that is not is scrolled to the middle of the view (Chrome).
		auto merged = [&](Rect2 &r_rect) {
			const Vector<Rect2> rects = get_find_match_rects(find.current);
			if (rects.is_empty()) {
				return false;
			}
			r_rect = rects[0];
			for (const Rect2 &o : rects) {
				r_rect = r_rect.merge(o);
			}
			return true;
		};
		Rect2 r;
		const bool in_view = !unlaid && merged(r) && r.position.y >= 0.0f && r.position.y + r.size.y <= vs.y && r.position.x >= 0.0f && r.position.x + r.size.x <= vs.x;
		if (!in_view && element != INVALID_NODE && dom.is_alive(element)) {
			scroll_node_into_view(element, false); // the containers it is in, and what content-visibility: auto skips is laid out
			if (unlaid) {
				update_now();
				_find_rebuild(true); // the text has its layout now
			}
			if (merged(r)) {
				scroll_by(Vector2(r.get_center().x < 0.0f || r.get_center().x > vs.x ? r.get_center().x - vs.x * 0.5f : 0.0f, r.get_center().y - vs.y * 0.5f), SCROLL_BEHAVIOR_INSTANT);
			}
		}
	}
	_find_set_highlights();
	paint_soft = true; // the display list sees which boxes' matches changed (task 622)
	queue_update();
	if (find.reported_current != find.current || find.reported_count != find.matches.size()) {
		find.reported_current = find.current;
		find.reported_count = find.matches.size();
		emit_signal(SNAME("find_changed"), find.current, find.matches.size());
	}
	return find.current;
}

int HtmlView::find_text(const String &p_text, bool p_case_sensitive) {
	update_now();
	find.active = !p_text.is_empty();
	find.query = p_text;
	find.case_sensitive = p_case_sensitive;
	_find_rebuild(false);
	if (!find.active) {
		clear_find();
		return 0;
	}
	if (find.matches.is_empty()) {
		_find_go(0);
		return 0;
	}
	_find_go(0);
	return find.matches.size();
}

int HtmlView::find_next() {
	if (!find.active) {
		return -1;
	}
	update_now();
	_find_rebuild(true);
	return _find_go(find.current + 1);
}

int HtmlView::find_previous() {
	if (!find.active) {
		return -1;
	}
	update_now();
	_find_rebuild(true);
	return _find_go(find.current < 0 ? -1 : find.current - 1);
}

void HtmlView::clear_find() {
	const bool was_active = find.active || !find.matches.is_empty();
	find.active = false;
	find.query = String();
	find.matches.clear();
	find.highlights.boxes.clear();
	find.current = -1;
	paint_soft = true;
	queue_update();
	if (was_active || find.reported_count != 0 || find.reported_current != -1) {
		find.reported_current = -1;
		find.reported_count = 0;
		emit_signal(SNAME("find_changed"), -1, 0);
	}
}

TypedArray<Rect2> HtmlView::_get_find_match_rects(int p_index) const {
	TypedArray<Rect2> out;
	for (const Rect2 &r : get_find_match_rects(p_index)) {
		out.push_back(r);
	}
	return out;
}
