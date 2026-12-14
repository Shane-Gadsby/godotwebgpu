/**************************************************************************/
/*  html_accessibility_audit.cpp                                          */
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

#include "html_accessibility.h"
#include "html_view.h"

#include "core/math/math_funcs.h"

// HtmlView.audit_accessibility(): the problems a tool can find without a person: targets that are too small to hit, text
// that is too faint, images and controls without a name, and elements a gamepad cannot reach.

using namespace HtmlUI;

namespace {

double channel_luminance(float p_c) {
	return p_c <= 0.04045f ? p_c / 12.92 : Math::pow((p_c + 0.055) / 1.055, 2.4);
}

// WCAG 2.2 relative luminance.
double relative_luminance(const Color &p_c) {
	return 0.2126 * channel_luminance(p_c.r) + 0.7152 * channel_luminance(p_c.g) + 0.0722 * channel_luminance(p_c.b);
}

double contrast_ratio(const Color &p_a, const Color &p_b) {
	const double la = relative_luminance(p_a), lb = relative_luminance(p_b);
	return (MAX(la, lb) + 0.05) / (MIN(la, lb) + 0.05);
}

Color over(const Color &p_top, const Color &p_bottom) {
	const float a = p_top.a + p_bottom.a * (1.0f - p_top.a);
	if (a <= 0.0f) {
		return Color(0, 0, 0, 0);
	}
	Color r;
	r.r = (p_top.r * p_top.a + p_bottom.r * p_bottom.a * (1.0f - p_top.a)) / a;
	r.g = (p_top.g * p_top.a + p_bottom.g * p_bottom.a * (1.0f - p_top.a)) / a;
	r.b = (p_top.b * p_top.a + p_bottom.b * p_bottom.a * (1.0f - p_top.a)) / a;
	r.a = a;
	return r;
}

bool is_widget_role(const StringName &p_role) {
	static const char *const widgets[] = { "button", "link", "checkbox", "radio", "switch", "slider", "spinbutton", "textbox", "searchbox", "combobox", "listbox", "menuitem", "menuitemcheckbox", "menuitemradio", "tab", "option", "treeitem", "scrollbar", nullptr };
	const String r = p_role;
	for (int i = 0; widgets[i]; i++) {
		if (r == widgets[i]) {
			return true;
		}
	}
	return false;
}

// The pick of HtmlView::navigate_spatial() (view/html_view_input.cpp) for rectangles instead of a focused element: the
// candidate it moves to, or -1. Keep in step with it.
int spatial_pick(const Rect2 &p_from, int p_direction, const Vector<Rect2> &p_rects, int p_skip) {
	auto to_dir = [&](const Rect2 &r) {
		switch (p_direction) {
			case HtmlView::DIR_RIGHT:
				return r;
			case HtmlView::DIR_LEFT:
				return Rect2(Vector2(-(r.position.x + r.size.x), r.position.y), r.size);
			case HtmlView::DIR_DOWN:
				return Rect2(Vector2(r.position.y, r.position.x), Vector2(r.size.y, r.size.x));
			default:
				return Rect2(Vector2(-(r.position.y + r.size.y), r.position.x), Vector2(r.size.y, r.size.x));
		}
	};
	const Rect2 cur = to_dir(p_from);
	int best = -1;
	float best_score = 0.0f;
	for (int i = 0; i < p_rects.size(); i++) {
		if (i == p_skip) {
			continue;
		}
		const Rect2 c = to_dir(p_rects[i]);
		if (c.size.x <= 0.0f || c.size.y <= 0.0f) {
			continue;
		}
		const float cur_end = cur.position.x + cur.size.x;
		const float c_end = c.position.x + c.size.x;
		if (!(c.position.x + c.size.x * 0.5f > cur.position.x + cur.size.x * 0.5f + 0.5f) || c_end <= cur_end - 0.5f) {
			continue;
		}
		const float along = MAX(0.0f, c.position.x - cur_end);
		const float gap = MAX(0.0f, MAX(c.position.y - (cur.position.y + cur.size.y), cur.position.y - (c.position.y + c.size.y)));
		const float overlap = MAX(0.0f, MIN(c.position.y + c.size.y, cur.position.y + cur.size.y) - MAX(c.position.y, cur.position.y));
		const float center_dy = Math::abs((c.position.y + c.size.y * 0.5f) - (cur.position.y + cur.size.y * 0.5f));
		const float score = along + gap * 3.0f + center_dy * 0.5f - overlap * 0.25f;
		if (best < 0 || score < best_score) {
			best = i;
			best_score = score;
		}
	}
	return best;
}

} // namespace

Array Accessibility::audit() {
	view->update_now();
	const A11yTree &t = get_tree(true);
	Dom &dom = view->dom;
	Array issues;

	auto describe = [&](NodeId p_node) {
		String s = String(dom.get(p_node).tag);
		if (!dom.get(p_node).id.is_empty()) {
			s += "#" + String(dom.get(p_node).id);
		}
		for (const StringName &c : dom.get(p_node).classes) {
			s += "." + String(c);
		}
		return s;
	};
	auto report = [&](const char *p_type, const char *p_severity, NodeId p_node, const String &p_message, const Variant &p_measured = Variant(), const Variant &p_required = Variant()) {
		Dictionary d;
		d["type"] = String(p_type);
		d["severity"] = String(p_severity);
		d["message"] = p_message;
		d["selector"] = describe(p_node);
		d["element"] = view->get_element_handle(p_node);
		d["rect"] = view->get_node_rect(p_node, true);
		if (p_measured.get_type() != Variant::NIL) {
			d["measured"] = p_measured;
		}
		if (p_required.get_type() != Variant::NIL) {
			d["required"] = p_required;
		}
		issues.push_back(d);
	};
	auto has_attr = [&](NodeId n, const char *a) { return dom.has_attribute(n, StringName(a)); };
	auto is_element = [&](NodeId n) { return n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; };

	// ---- Images and names ----
	for (int i = 1; i < t.nodes.size(); i++) {
		const A11yNode &n = t.nodes[i];
		if (n.is_text || n.is_pseudo || !is_element(n.node)) {
			continue;
		}
		const String tag = String(dom.get(n.node).tag);
		const String role = String(n.aria_role);
		if (tag == "img" && !has_attr(n.node, "alt") && n.name.is_empty()) {
			report("image-alt", "error", n.node, "Image has no alt attribute. Use alt=\"\" for a decorative image and a description otherwise.");
			continue;
		}
		if ((role == "img" || (tag == "input" && role == "button" && n.aria_role == StringName("button") && dom.get_attribute(n.node, StringName("type")) && dom.get_attribute(n.node, StringName("type"))->to_lower() == "image")) && n.name.is_empty()) {
			report("image-alt", "error", n.node, "Image has no accessible name.");
			continue;
		}
		if (n.name.is_empty() && is_widget_role(n.aria_role) && role != "option" && role != "scrollbar") {
			if (role == "button" || role == "link" || role == "menuitem" || role == "tab" || role == "menuitemcheckbox" || role == "menuitemradio") {
				report("button-name", "error", n.node, "A " + role + " has no accessible name, so a screen reader can only say \"" + role + "\".");
			} else {
				report("control-name", "error", n.node, "A " + role + " has no accessible name. Give it a <label>, aria-label or aria-labelledby.");
			}
		}
	}

	// ---- Target size ----
	// What a pointer hits and takes as the element: its own box, the boxes of its ::before and ::after, and the boxes of the content
	// inside it that is not a target of its own, wherever they reach (an ::after that grows past the padding, a child that overflows).
	// A hit on any of them is a click on the element, so they are part of its target (WCAG 2.5.8: the area the user agent responds to),
	// as Chrome hit-tests them. Content that something clips (overflow other than visible on the way up), that ignores the pointer or
	// that is invisible does not count.
	HashMap<NodeId, Rect2> hit_extent;
	{
		HashSet<NodeId> targets;
		for (int i = 1; i < t.nodes.size(); i++) {
			const A11yNode &n = t.nodes[i];
			if (!n.is_text && !n.is_pseudo && is_element(n.node) && is_widget_role(n.aria_role)) {
				targets.insert(n.node);
			}
		}
		const LayoutTree &lt = view->layout_tree;
		for (BoxId b = 1; b < lt.boxes.size(); b++) {
			const Box &box = lt.boxes[b];
			if (box.node == INVALID_NODE || !is_element(box.node) || box.position_hidden || box.border_rect.size.x <= 0.0f || box.border_rect.size.y <= 0.0f) {
				continue;
			}
			// The target this box belongs to: the nearest element above (or the element itself) that is a target.
			NodeId owner = INVALID_NODE;
			bool counts = !box.style || (box.style->pointer_events && box.style->visibility == VISIBILITY_VISIBLE);
			for (NodeId a = box.node; counts && is_element(a); a = dom.get(a).parent) {
				const ComputedStyle *as = view->get_style_result().get(dom, a);
				if (as && (!as->pointer_events || as->visibility != VISIBILITY_VISIBLE)) {
					counts = false;
					break;
				}
				if (targets.has(a)) {
					owner = a; // the box of a target is its own; the first target above anything else owns it
					break;
				}
				if (as && as->overflow_x != OVERFLOW_VISIBLE) {
					counts = false; // clipped before it reaches a target
					break;
				}
			}
			if (!counts || owner == INVALID_NODE) {
				continue;
			}
			// A clipping target holds what is inside it to its own box.
			const ComputedStyle *os = view->get_style_result().get(dom, owner);
			if (os && (os->overflow_x != OVERFLOW_VISIBLE || os->overflow_y != OVERFLOW_VISIBLE) && (box.node != owner || box.pseudo != PSEUDO_ELEMENT_NONE)) {
				continue;
			}
			Rect2 r = box.border_rect;
			r.position -= view->_scroll_of_ancestors(b);
			HashMap<NodeId, Rect2>::Iterator it = hit_extent.find(owner);
			if (it) {
				it->value = it->value.merge(r);
			} else {
				hit_extent.insert(owner, r);
			}
		}
	}
	// The targets, measured: every enabled interactive element and the area that answers for it. An undersized one is checked
	// against the others in the second loop (WCAG 2.5.8 "Spacing").
	struct TargetEntry {
		NodeId node = INVALID_NODE;
		Rect2 rect;
		bool exempt = false; // an inline link in a sentence: not measured, and not an obstacle either (its box may span lines)
	};
	Vector<TargetEntry> entries;
	for (int i = 1; i < t.nodes.size(); i++) {
		const A11yNode &n = t.nodes[i];
		if (n.is_text || n.is_pseudo || !is_element(n.node) || n.disabled || String(n.aria_role) == "option") {
			continue; // an <option> is sized by its <select>
		}
		const bool interactive = (n.focusable && is_widget_role(n.aria_role)) || (n.actions & (1u << AccessibilityServerEnums::ACTION_CLICK) && is_widget_role(n.aria_role));
		if (!interactive || n.bounds.size.x <= 0 || n.bounds.size.y <= 0) {
			continue;
		}
		const ComputedStyle *st = view->get_style_result().get(dom, n.node);
		TargetEntry entry;
		entry.node = n.node;
		// Links inside a sentence are exempt (WCAG 2.5.8 "inline").
		if (String(n.aria_role) == "link" && st && st->display == DISPLAY_INLINE) {
			bool prose = false;
			const NodeId parent = dom.get(n.node).parent;
			if (is_element(parent)) {
				for (NodeId c = dom.get(parent).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
					if (dom.get(c).type == NODE_TEXT && !dom.get(c).text.strip_edges().is_empty()) {
						prose = true;
						break;
					}
				}
			}
			entry.exempt = prose;
		}
		// A control that its <label> also activates is as big as the two together.
		Rect2 target = n.bounds;
		HashMap<NodeId, Rect2>::ConstIterator extent = hit_extent.find(n.node);
		if (extent) {
			target = target.merge(extent->value);
		}
		for (NodeId l : n.labelled_by) {
			if (is_element(l) && String(dom.get(l).tag) == "label") {
				target = target.merge(view->get_node_rect(l, true));
			}
		}
		entry.rect = target;
		entries.push_back(entry);
	}
	// WCAG 2.5.8 "Spacing": an undersized target passes when a 24 px circle centred on its box meets no other target and no other
	// undersized target's circle. Targets of any size are obstacles; the circles of two undersized ones meet when their centres are
	// closer than a diameter.
	constexpr float TARGET_MIN = 24.0f;
	auto undersized = [&](const Rect2 &r) { return r.size.x < TARGET_MIN - 0.01f || r.size.y < TARGET_MIN - 0.01f; };
	auto spaced_out = [&](int p_index) {
		const Rect2 &r = entries[p_index].rect;
		const Vector2 centre = r.get_center();
		const float radius = TARGET_MIN * 0.5f;
		for (int j = 0; j < entries.size(); j++) {
			if (j == p_index || entries[j].exempt) {
				continue;
			}
			const Rect2 &o = entries[j].rect;
			const float dx = MAX(MAX(o.position.x - centre.x, centre.x - (o.position.x + o.size.x)), 0.0f);
			const float dy = MAX(MAX(o.position.y - centre.y, centre.y - (o.position.y + o.size.y)), 0.0f);
			if (dx * dx + dy * dy < radius * radius - 0.01f) {
				return false;
			}
			if (undersized(o) && centre.distance_to(o.get_center()) < TARGET_MIN - 0.01f) {
				return false;
			}
		}
		return true;
	};
	for (int i = 0; i < entries.size(); i++) {
		if (entries[i].exempt) {
			continue;
		}
		const NodeId node = entries[i].node;
		const float w = entries[i].rect.size.x, h = entries[i].rect.size.y;
		const Vector2 size(Math::round(w * 10.0f) / 10.0f, Math::round(h * 10.0f) / 10.0f);
		if (undersized(entries[i].rect) && !spaced_out(i)) {
			report("target-size", "error", node, vformat("Interactive target is %s x %s px; WCAG 2.2 asks for at least 24 x 24, or space around it so a 24 px circle on it meets no other target, and game consoles for 44 x 44.", String::num(size.x, 1), String::num(size.y, 1)), size, Vector2(24, 24));
		} else if (w < 44.0f - 0.01f || h < 44.0f - 0.01f) {
			report("target-size-comfortable", "warning", node, vformat("Interactive target is %s x %s px; 44 x 44 is comfortable for touch and gamepad cursors.", String::num(size.x, 1), String::num(size.y, 1)), size, Vector2(44, 44));
		}
	}

	// ---- Contrast ----
	HashSet<NodeId> checked;
	for (int i = 1; i < t.nodes.size(); i++) {
		const A11yNode &n = t.nodes[i];
		if (!n.is_text) {
			continue;
		}
		const NodeId e = dom.get(n.node).parent;
		if (!is_element(e) || checked.has(e)) {
			continue;
		}
		checked.insert(e);
		const ComputedStyle *st = view->get_style_result().get(dom, e);
		if (!st) {
			continue;
		}
		// Inactive controls are exempt (WCAG 1.4.3).
		bool inactive = false;
		float opacity = 1.0f;
		for (NodeId a = e; is_element(a); a = dom.get(a).parent) {
			if (dom.get(a).state & STATE_DISABLED || has_attr(a, "disabled") || (dom.get_attribute(a, StringName("aria-disabled")) && dom.get_attribute(a, StringName("aria-disabled"))->to_lower() == "true")) {
				inactive = true;
			}
			const ComputedStyle *as = view->get_style_result().get(dom, a);
			if (as) {
				opacity *= as->opacity;
			}
		}
		if (inactive) {
			continue;
		}
		// The background: the layers behind the text, nearest first, down to the first opaque one (the page is white when
		// none is). Anything with a background image has no single colour to measure against, so it is skipped.
		bool unknown = false;
		for (NodeId a = e; is_element(a) && !unknown; a = dom.get(a).parent) {
			const ComputedStyle *as = view->get_style_result().get(dom, a);
			if (!as) {
				continue;
			}
			for (const BackgroundLayer &l : as->background_layers) {
				if (l.image_kind != BackgroundLayer::IMAGE_NONE) {
					unknown = true;
				}
			}
			if (as->background_color.a >= 0.999f) {
				break;
			}
		}
		if (unknown) {
			continue;
		}
		Vector<Color> layers;
		for (NodeId a = e; is_element(a); a = dom.get(a).parent) {
			const ComputedStyle *as = view->get_style_result().get(dom, a);
			if (as && as->background_color.a > 0.0f) {
				layers.push_back(as->background_color);
				if (as->background_color.a >= 0.999f) {
					break;
				}
			}
		}
		Color bg(1, 1, 1, 1);
		for (int k = layers.size() - 1; k >= 0; k--) {
			bg = over(layers[k], bg);
		}
		Color fg = st->color;
		fg.a *= opacity;
		fg = over(fg, bg);
		const double ratio = contrast_ratio(fg, bg);
		const bool large = st->font_size >= 24.0f || (st->font_size >= 18.66f && st->font_weight >= 700);
		const double need = large ? 3.0 : 4.5;
		if (ratio + 0.005 < need) {
			report("contrast", "error", e, vformat("Text contrast is %s:1 against its background; WCAG AA needs %s:1 for %s text.", String::num(ratio, 2), String::num(need, 1), large ? "large" : "normal"), Math::round(ratio * 100.0) / 100.0, need);
		}
	}

	// ---- Gamepad and keyboard reach ----
	Vector<NodeId> focusable;
	Vector<Rect2> rects;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (view->_is_focusable(n)) {
			focusable.push_back(n);
			rects.push_back(view->_focus_rect(n));
		}
	}
	for (int i = 1; i < t.nodes.size(); i++) {
		const A11yNode &n = t.nodes[i];
		if (n.is_text || n.is_pseudo || !is_element(n.node) || n.disabled) {
			continue;
		}
		const bool clickable = n.actions & (1u << AccessibilityServerEnums::ACTION_CLICK);
		if (clickable && !n.focusable && (n.bounds.size.x > 0 && n.bounds.size.y > 0)) {
			// A native <summary> or <label> is activated through its control; only a handler or ARIA role counts here.
			const String tag = String(dom.get(n.node).tag);
			if (tag != "label" && tag != "option") {
				report("gamepad-unreachable", "error", n.node, "Clickable element cannot take focus, so neither a keyboard nor a gamepad can reach it. Use a <button> or <a href>, or add tabindex=\"0\".");
			}
		}
	}
	if (focusable.size() > 1 && focusable.size() <= 400) {
		for (int i = 0; i < focusable.size(); i++) {
			if (rects[i].size.x <= 0.0f || rects[i].size.y <= 0.0f) {
				report("gamepad-unreachable", "error", focusable[i], "Focusable element has no size, so spatial (gamepad) navigation never lands on it.");
				continue;
			}
			bool reached = false;
			for (int from = 0; from < focusable.size() && !reached; from++) {
				if (from == i || dom.is_inclusive_ancestor(focusable[from], focusable[i]) || dom.is_inclusive_ancestor(focusable[i], focusable[from])) {
					continue;
				}
				for (int dir = 0; dir < 4; dir++) {
					Vector<Rect2> candidates;
					Vector<int> ids;
					for (int k = 0; k < focusable.size(); k++) {
						if (focusable[k] == focusable[from] || dom.is_inclusive_ancestor(focusable[k], focusable[from]) || dom.is_inclusive_ancestor(focusable[from], focusable[k])) {
							continue;
						}
						candidates.push_back(rects[k]);
						ids.push_back(k);
					}
					const int pick = spatial_pick(rects[from], dir, candidates, -1);
					if (pick >= 0 && ids[pick] == i) {
						reached = true;
						break;
					}
				}
			}
			if (!reached) {
				report("gamepad-unreachable", "error", focusable[i], "No other focusable element reaches this one with a direction press: it overlaps or hides behind its neighbours.");
			}
		}
	}
	return issues;
}
