/**************************************************************************/
/*  html_text_overflow.cpp                                                */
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

#include "../dom/html_message.h"
#include "html_view.h"

#include "servers/rendering/rendering_server.h"

using namespace HtmlUI;

// Text that does not fit its box, for finding the layouts that break when a translation is longer (turn on pseudolocalisation
// in the project settings, `internationalization/pseudolocalization`, with an expansion ratio, and look at the list).
//
// A box is the limit of its text when it clips (overflow other than visible) or has a width or a height of its own (a length,
// not auto). Text that reaches past the padding box of the nearest such ancestor overflows it, as does text cut by an ellipsis.

namespace {

// A scroll container keeps what is past its edge reachable: that text is not lost, so it is not an overflow.
bool _scrolls(Overflow p_overflow) {
	return p_overflow == OVERFLOW_AUTO || p_overflow == OVERFLOW_SCROLL;
}

bool _limits_text(const Box &p_box) {
	const ComputedStyle *s = p_box.style;
	if (!s || p_box.type == BOX_INLINE || p_box.type == BOX_TEXT) {
		return false;
	}
	if (s->overflow_x != OVERFLOW_VISIBLE || s->overflow_y != OVERFLOW_VISIBLE) {
		return true;
	}
	return s->width.kind == Length::FIXED || s->height.kind == Length::FIXED;
}

} // namespace

Array HtmlView::find_text_overflows() const {
	Array out;
	const LayoutTree &t = layout_tree;
	HashMap<BoxId, Vector2> worst; // how far the text reaches past the box's right and bottom edges
	HashMap<BoxId, bool> ellipsis;
	LocalVector<BoxId> order;
	for (uint32_t i = 1; i < t.boxes.size(); i++) {
		const Box &tb = t.boxes[i];
		if (tb.type != BOX_TEXT || tb.text_fragments.is_empty()) {
			continue;
		}
		if (tb.parent != INVALID_BOX && t.boxes[tb.parent].style && t.boxes[tb.parent].style->visibility != VISIBILITY_VISIBLE) {
			continue; // text nobody sees (the sizer inside a <select>, a visibility: hidden label) cannot be seen not to fit
		}
		BoxId limit = INVALID_BOX;
		for (BoxId a = tb.parent; a != INVALID_BOX; a = t.boxes[a].parent) {
			if (_limits_text(t.boxes[a])) {
				limit = a;
				break;
			}
		}
		if (limit == INVALID_BOX || t.boxes[limit].node == INVALID_NODE) {
			continue;
		}
		const Box &lb = t.boxes[limit];
		const Rect2 pad = lb.padding_rect();
		const bool fixed_w = !_scrolls(lb.style->overflow_x) && (lb.style->width.kind == Length::FIXED || lb.style->overflow_x != OVERFLOW_VISIBLE);
		const bool fixed_h = !_scrolls(lb.style->overflow_y) && (lb.style->height.kind == Length::FIXED || lb.style->overflow_y != OVERFLOW_VISIBLE);
		Vector2 over;
		bool cut = false;
		for (const TextFragment &f : tb.text_fragments) {
			const Rect2 r = f.rect;
			if (fixed_w) {
				over.x = MAX(over.x, r.get_end().x - pad.get_end().x);
				over.x = MAX(over.x, pad.position.x - r.position.x);
				if (f.ellipsis) {
					cut = true;
					over.x = MAX(over.x, f.unclipped_width() - r.size.x);
				}
			}
			if (fixed_h) {
				over.y = MAX(over.y, r.get_end().y - pad.get_end().y);
			}
		}
		if (over.x > 0.5f || over.y > 0.5f || cut) {
			Vector2 *w = worst.getptr(limit);
			if (!w) {
				order.push_back(limit);
				worst[limit] = over;
				ellipsis[limit] = cut;
			} else {
				*w = Vector2(MAX(w->x, over.x), MAX(w->y, over.y));
				ellipsis[limit] = ellipsis[limit] || cut;
			}
		}
	}
	for (BoxId id : order) {
		const Box &b = t.boxes[id];
		Ref<HtmlElement> e = const_cast<HtmlView *>(this)->get_element_handle(b.node, dom.get(b.node).generation);
		Dictionary d;
		d["element"] = e;
		d["rect"] = b.border_rect;
		d["overflow"] = worst[id];
		d["ellipsis"] = ellipsis[id];
		out.push_back(d);
	}
	return out;
}

void HtmlView::set_report_text_overflow(bool p_enabled) {
	if (report_text_overflow == p_enabled) {
		return;
	}
	report_text_overflow = p_enabled;
	overflow_version = UINT64_MAX;
	if (!p_enabled) {
		_clear_overflow_overlay();
	}
	queue_update();
}

void HtmlView::_clear_overflow_overlay() {
	if (overflow_item.is_valid()) {
		RenderingServer::get_singleton()->free_rid(overflow_item);
		overflow_item = RID();
	}
}

static String _describe(const Dom &p_dom, NodeId p_node) {
	String s = String(p_dom.get(p_node).tag);
	if (p_dom.get(p_node).id != StringName()) {
		s += "#" + String(p_dom.get(p_node).id);
	}
	for (const StringName &c : p_dom.get(p_node).classes) {
		s += "." + String(c);
	}
	return s;
}

// After a layout, with report_text_overflow on: the boxes whose text does not fit get a red outline, and a warning names them
// (once for each set of boxes, not each frame).
void HtmlView::_refresh_overflow_report() {
	if (!report_text_overflow || overflow_version == dom.get_version() + (uint64_t)get_size().x * 7919u + (uint64_t)get_size().y) {
		return;
	}
	overflow_version = dom.get_version() + (uint64_t)get_size().x * 7919u + (uint64_t)get_size().y;
	const Array list = find_text_overflows();
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!overflow_item.is_valid()) {
		overflow_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(overflow_item, get_canvas_item());
		rs->canvas_item_set_z_index(overflow_item, 4000);
	}
	rs->canvas_item_clear(overflow_item);
	String names;
	for (int i = 0; i < list.size(); i++) {
		const Dictionary d = list[i];
		const Rect2 r = d["rect"];
		const Rect2 shown(r.position - document_scroll, r.size);
		rs->canvas_item_add_rect(overflow_item, Rect2(shown.position, Vector2(shown.size.x, 2)), Color(1, 0, 0, 0.9f));
		rs->canvas_item_add_rect(overflow_item, Rect2(shown.position + Vector2(0, shown.size.y - 2), Vector2(shown.size.x, 2)), Color(1, 0, 0, 0.9f));
		rs->canvas_item_add_rect(overflow_item, Rect2(shown.position, Vector2(2, shown.size.y)), Color(1, 0, 0, 0.9f));
		rs->canvas_item_add_rect(overflow_item, Rect2(shown.position + Vector2(shown.size.x - 2, 0), Vector2(2, shown.size.y)), Color(1, 0, 0, 0.9f));
		const Ref<HtmlElement> e = d["element"];
		if (e.is_valid()) {
			const Vector2 o = d["overflow"];
			names += vformat("\n  %s: %s by %.0f x %.0f px", _describe(dom, e->get_node()), (bool)d["ellipsis"] ? "cut by an ellipsis" : "text overflows", o.x, o.y);
		}
	}
	if (names != overflow_names) {
		overflow_names = names;
		if (!names.is_empty()) {
			WARN_PRINT(html_author_message(base_path, 0, 0, String(), vformat("text does not fit its box in %d place(s):%s", list.size(), names), "Widen the box, allow wrapping (white-space: normal), or shorten the text; find_text_overflows() lists them."));
		}
	}
}
