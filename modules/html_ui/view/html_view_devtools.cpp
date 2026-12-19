/**************************************************************************/
/*  html_view_devtools.cpp                                                */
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

#include "html_view.h"

#include "core/object/script_language.h"

using namespace HtmlUI;

// What a developer tool asks of a view, see html_view_devtools.h. Nothing here runs unless asked.

static bool _is_element(const Dom &p_dom, NodeId p_node) {
	return p_node != INVALID_NODE && p_dom.is_alive(p_node) && p_dom.get(p_node).type == NODE_ELEMENT;
}

Vector<ListenerInfo> HtmlView::get_listener_infos(NodeId p_node) {
	Vector<ListenerInfo> out;
	if (!_is_element(dom, p_node) && !(p_node != INVALID_NODE && dom.is_alive(p_node) && dom.get(p_node).type == NODE_DOCUMENT)) {
		return out;
	}
	// The attributes first, as the dispatch runs them before the listeners an element added.
	for (const Attribute &a : dom.get(p_node).attributes) {
		const String name = a.name;
		if (!name.begins_with("on:") || a.value.strip_edges().is_empty()) {
			continue;
		}
		ListenerInfo info;
		info.attribute = name;
		info.text = a.value;
		info.enabled = script_handlers_enabled;
		const String rest = name.substr(3);
		const int dot = rest.find_char('.');
		info.type = dot < 0 ? rest : rest.substr(0, dot);
		info.kind = dot < 0 ? ListenerInfo::KIND_ATTRIBUTE : ListenerInfo::KIND_ACTION;
		Vector<Variant> args;
		Vector<String> expressions;
		html_ui_parse_on_value(a.value, info.method, info.receiver, args, expressions);
		info.page_line = _console_attribute_line(p_node, a.name);
		if (info.receiver.is_empty()) {
			Object *target = nullptr;
			// What the first event resolved, else where it would look: a handler that never ran has no cache entry.
			HashMap<NodeId, HashMap<StringName, OnHandler>>::Iterator per_node = on_handlers.find(p_node);
			HashMap<StringName, OnHandler>::Iterator cached = per_node ? per_node->value.find(a.name) : HashMap<StringName, OnHandler>::Iterator();
			if (cached && cached->value.method == a.value && cached->value.object.is_valid()) {
				target = ObjectDB::get_instance(cached->value.object);
			}
			if (!target) {
				bool via_model = false;
				target = _find_on_target(p_node, StringName(info.method), via_model);
			}
			if (target) {
				info.found = true;
				info.target_class = target->get_class();
				html_ui_script_method_location(target, StringName(info.method), info.file, info.line);
			}
		} else {
			info.found = true; // read when the event fires: `gm` may be an autoload that is not there yet
		}
		out.push_back(info);
	}
	HashMap<NodeId, Vector<Listener>>::Iterator it = listeners.find(p_node);
	if (it) {
		for (const Listener &l : it->value) {
			ListenerInfo info;
			info.kind = ListenerInfo::KIND_CALLABLE;
			info.type = l.type;
			info.capture = l.capture;
			info.enabled = true;
			Object *object = l.callable.get_object();
			info.freed = l.callable.is_null() || !object;
			info.method = l.callable.is_custom() ? String("<anonymous lambda>") : String(l.callable.get_method());
			if (object) {
				info.found = true;
				info.target_class = object->get_class();
				html_ui_script_method_location(object, l.callable.get_method(), info.file, info.line);
				if (info.file.is_empty()) {
					if (ScriptInstance *si = object->get_script_instance()) {
						if (Ref<Script> s = si->get_script(); s.is_valid()) {
							info.file = s->get_path();
						}
					}
				}
			}
			out.push_back(info);
		}
	}
	return out;
}

Vector<BindingInfo> HtmlView::get_binding_infos(NodeId p_node) {
	Vector<BindingInfo> out;
	if (!_is_element(dom, p_node)) {
		return out;
	}
	for (const Attribute &a : dom.get(p_node).attributes) {
		const String name = a.name;
		if (!name.begins_with("bind:")) {
			continue;
		}
		BindingInfo info;
		info.attribute = name;
		info.expression = a.value.strip_edges();
		if (name == "bind:for") {
			const int in = info.expression.find(" in ");
			if (in >= 0) {
				info.expression = info.expression.substr(in + 4).strip_edges();
			}
		}
		if (!info.expression.is_empty()) {
			Variant value;
			if (bindings.evaluate_at(*this, p_node, info.expression, value, info.error, info.unavailable)) {
				info.value = value;
			}
		}
		out.push_back(info);
	}
	return out;
}

PointerReport HtmlView::explain_pointer(NodeId p_node, const Vector2 *p_point) {
	PointerReport r;
	if (!_is_element(dom, p_node)) {
		r.reasons.push_back("There is no such element.");
		return r;
	}
	update_now();
	if (get_mouse_filter() == MOUSE_FILTER_IGNORE) {
		r.reasons.push_back("The HtmlView's mouse_filter is Ignore: it takes no mouse events at all.");
	}
	if (!is_visible_in_tree()) {
		r.reasons.push_back("The HtmlView is not visible in the tree: it takes no mouse events.");
	}
	HashMap<NodeId, BoxId>::ConstIterator bi = layout_tree.node_to_box.find(p_node);
	if (!bi) {
		r.reasons.push_back("The element has no box (display: none, a bind:if that is false, or a parent that is not rendered): nothing can be clicked.");
		return r;
	}
	r.rendered = true;
	const Box &box = layout_tree.boxes[bi->value];
	const ComputedStyle *style = box.style;
	r.rect = get_node_rect(p_node, true);
	r.point = p_point ? *p_point : r.rect.get_center();
	if (r.rect.size.x <= 0.0f || r.rect.size.y <= 0.0f) {
		r.reasons.push_back("The box has no area (its width or height is 0): there is no point to click.");
	}
	if (style && !style->pointer_events) {
		r.pointer_events_none = true;
		r.reasons.push_back("pointer-events: none: the element is skipped by the pointer, and the click goes to whatever is under it.");
	}
	if (style && style->visibility != VISIBILITY_VISIBLE) {
		r.visibility_hidden = true;
		r.reasons.push_back("visibility is hidden or collapse: a hidden element is not hit, and the click goes to whatever is under it.");
	}
	for (NodeId a = dom.get(p_node).parent; a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; a = dom.get(a).parent) {
		HashMap<NodeId, BoxId>::ConstIterator ai = layout_tree.node_to_box.find(a);
		if (ai && layout_tree.boxes[ai->value].style && layout_tree.boxes[ai->value].style->used_content_visibility() == CONTENT_VISIBILITY_HIDDEN) {
			r.reasons.push_back(vformat("%s has content-visibility: hidden: what is inside it is skipped, so it cannot be hit.", _console_element_label(a, dom.get(a).generation)));
			break;
		}
	}
	r.disabled = dom.has_attribute(p_node, SNAME("disabled")) || (dom.get(p_node).state & STATE_DISABLED);
	if (r.disabled) {
		r.reasons.push_back("The element is disabled: its click listeners still run, but a form control's own action (a button's submit, a checkbox's toggle) does not.");
	}

	r.hit = _node_at(r.point);
	const NodeId effective = r.hit != INVALID_NODE ? r.hit : _root_element();
	if (effective != INVALID_NODE && _is_inert(effective)) {
		r.inert = true;
		String why = "an `inert` attribute on it or an ancestor, or a modal dialog or a screen above it";
		if (view_inert) {
			why = "HtmlView.inert is on (the screen stack makes the screens below the top one inert)";
		}
		r.reasons.push_back(vformat("%s is inert (%s): the pointer events on it are dropped and nothing under it gets them.", _console_element_label(effective, dom.get(effective).generation), why));
	} else if (_is_inert(p_node)) {
		r.inert = true;
		r.reasons.push_back("The element is inert (an `inert` attribute, a modal dialog or a screen above it): a click on it is dropped.");
	}

	if (r.hit == p_node) {
		r.verdict = r.inert ? PointerReport::VERDICT_BLOCKED : PointerReport::VERDICT_LANDS;
		if (r.verdict == PointerReport::VERDICT_LANDS) {
			r.reasons.push_back(vformat("A click at (%d, %d) lands on this element.", (int)r.point.x, (int)r.point.y));
		}
	} else {
		bool inside = false;
		for (NodeId n = r.hit; n != INVALID_NODE && dom.is_alive(n); n = dom.get(n).parent) {
			if (n == p_node) {
				inside = true;
				break;
			}
		}
		if (inside) {
			r.verdict = r.inert ? PointerReport::VERDICT_BLOCKED : PointerReport::VERDICT_BUBBLES;
			r.reasons.push_back(vformat("A click at (%d, %d) lands on %s inside it and reaches the element by bubbling, as the event's currentTarget.", (int)r.point.x, (int)r.point.y, _console_element_label(r.hit, dom.get(r.hit).generation)));
		} else {
			r.verdict = PointerReport::VERDICT_BLOCKED;
			// An ancestor that clips its contents and does not contain the point: the element is scrolled or cut out of view there.
			for (NodeId a = dom.get(p_node).parent; a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; a = dom.get(a).parent) {
				HashMap<NodeId, BoxId>::ConstIterator ai = layout_tree.node_to_box.find(a);
				if (!ai) {
					continue;
				}
				const Box &ab = layout_tree.boxes[ai->value];
				if (ab.style && ab.style->clips_contents() && ab.type != BOX_INLINE && !get_node_rect(a, true).has_point(r.point)) {
					r.clipped_by = a;
					r.reasons.push_back(vformat("%s clips what is inside it (overflow) and the point is outside it: the element is scrolled or cut out of view there.", _console_element_label(a, dom.get(a).generation)));
					break;
				}
			}
			if (r.hit != INVALID_NODE && r.clipped_by == INVALID_NODE && !r.pointer_events_none && !r.visibility_hidden) {
				r.covered_by = r.hit;
				String how;
				if (HashMap<NodeId, BoxId>::ConstIterator hi = layout_tree.node_to_box.find(r.hit); hi && layout_tree.boxes[hi->value].style) {
					const ComputedStyle &hs = *layout_tree.boxes[hi->value].style;
					if (!hs.z_index_auto) {
						how = vformat(" (z-index %d)", hs.z_index);
					} else if (hs.position != POSITION_STATIC) {
						how = " (positioned)";
					}
				}
				r.reasons.push_back(vformat("%s is on top of the element at this point%s: the click lands there, and reaches this element only if it is an ancestor of that one.", _console_element_label(r.hit, dom.get(r.hit).generation), how));
			} else if (r.hit != INVALID_NODE && (r.pointer_events_none || r.visibility_hidden)) {
				r.reasons.push_back(vformat("The click lands on %s under it instead.", _console_element_label(r.hit, dom.get(r.hit).generation)));
			} else if (r.hit == INVALID_NODE && r.clipped_by == INVALID_NODE) {
				r.reasons.push_back("Nothing is hit at this point.");
			}
		}
	}

	// Who gets the click: the elements from the hit up that have a click handler (an on:click, or a listener).
	for (NodeId n = r.hit; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		bool has = dom.has_attribute(n, SNAME("on:click"));
		if (!has) {
			HashMap<NodeId, Vector<Listener>>::ConstIterator li = listeners.find(n);
			if (li) {
				for (const Listener &l : li->value) {
					has = has || l.type == SNAME("click");
				}
			}
		}
		if (has) {
			r.handlers.push_back(n);
		}
	}
	return r;
}
