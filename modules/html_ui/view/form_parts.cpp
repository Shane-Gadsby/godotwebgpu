/**************************************************************************/
/*  form_parts.cpp                                                        */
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

// The parts of the form controls: the user agent's own elements (Node::internal) that every control is drawn from, so that
// the cascade reaches each of them (`select::picker(select)`, `input::-webkit-slider-thumb`, `progress::-webkit-progress-value`
// ...). This file makes them, keeps what they show up to date, and runs the select's picker (a part that is laid out and
// painted like any other box, in the top layer). See view/form_controls.h and style/ua_stylesheet.css.

#include "../dom/html_parser.h"
#include "form_controls.h"
#include "html_view.h"

#include "core/os/keyboard.h"
#include "core/os/os.h"

#include <cstdio>

namespace HtmlUI {

namespace {

const StringName &tag_select() {
	static const StringName s("select");
	return s;
}
const StringName &tag_option() {
	static const StringName s("option");
	return s;
}
const StringName &attr_selected() {
	static const StringName s("selected");
	return s;
}
const StringName &attr_disabled() {
	static const StringName s("disabled");
	return s;
}
const StringName &attr_style() {
	static const StringName s("style");
	return s;
}

bool is_disabled_node(const Dom &p_dom, NodeId p_node) {
	return (p_dom.get(p_node).state & STATE_DISABLED) || p_dom.has_attribute(p_node, attr_disabled());
}

String attr_text(const Dom &p_dom, NodeId p_node, const StringName &p_name) {
	const String *v = p_dom.get_attribute(p_node, p_name);
	return v ? *v : String();
}

double attr_number(const Dom &p_dom, NodeId p_node, const StringName &p_name, double p_default) {
	const String *v = p_dom.get_attribute(p_node, p_name);
	if (!v) {
		return p_default;
	}
	const String s = v->strip_edges();
	return s.is_valid_float() ? s.to_float() : p_default;
}

// The parts a control makes while it shows them (the validation bubble, the context menu of a text field): not among the parts the
// control is made of, so syncing those leaves them alone.
static bool is_overlay_part(const StringName &p_tag) {
	static const StringName bubble("-godot-pe-validation-bubble"), menu("-godot-pe-context-menu");
	return p_tag == bubble || p_tag == menu;
}

StringName part_tag(const char *p_name) {
	return StringName(String("-godot-pe-") + p_name);
}

// Whether a tag is part_tag(p_name), with no string made.
static bool is_part_tag(const StringName &p_tag, const char *p_name) {
	static const char PREFIX[] = "-godot-pe-";
	const String tag = p_tag;
	const int prefix = (int)sizeof(PREFIX) - 1;
	const int name = (int)strlen(p_name);
	if (tag.length() != prefix + name) {
		return false;
	}
	const char32_t *c = tag.ptr();
	for (int i = 0; i < prefix; i++) {
		if (c[i] != (char32_t)PREFIX[i]) {
			return false;
		}
	}
	for (int i = 0; i < name; i++) {
		if (c[prefix + i] != (char32_t)p_name[i]) {
			return false;
		}
	}
	return true;
}

bool is_list_box(const Dom &p_dom, NodeId p_select) {
	if (p_dom.get(p_select).tag != tag_select()) {
		return false; // a text field's `size` is its width in characters
	}
	if (p_dom.has_attribute(p_select, SNAME("multiple"))) {
		return true;
	}
	const String *s = p_dom.get_attribute(p_select, SNAME("size"));
	return s && s->strip_edges().is_valid_int() && s->strip_edges().to_int() > 1;
}

// The internal text node of a part, made when it is missing.
NodeId part_text_node(Dom &p_dom, NodeId p_part) {
	for (NodeId c = p_dom.get(p_part).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (p_dom.get(c).type == NODE_TEXT) {
			return c;
		}
	}
	const NodeId t = p_dom.create_text(String());
	p_dom.get_mut(t).internal = true;
	// Before the part's own children (the sizer of a select), so the first line, and with it the baseline, is the text.
	NodeId before = INVALID_NODE;
	for (NodeId c = p_dom.get(p_part).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (p_dom.get(c).type == NODE_ELEMENT) {
			before = c;
			break;
		}
	}
	p_dom.insert_before(p_part, t, before);
	return t;
}

void set_part_text(Dom &p_dom, NodeId p_part, const String &p_text) {
	const NodeId t = part_text_node(p_dom, p_part);
	if (p_dom.get(t).text != p_text) {
		p_dom.set_text(t, p_text);
	}
}

String percent_text(double p_fraction) {
	return String::num(CLAMP(p_fraction, 0.0, 1.0) * 100.0, 3) + "%";
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Parts

NodeId FormControls::_find_part(const Dom &p_dom, NodeId p_host, const StringName &p_tag) {
	const StringName &tag = p_tag;
	LocalVector<NodeId> queue;
	queue.push_back(p_host);
	for (uint32_t i = 0; i < queue.size(); i++) {
		for (NodeId c = p_dom.get(queue[i]).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
			const Node &cn = p_dom.get(c);
			if (cn.internal && cn.type == NODE_ELEMENT) {
				if (cn.tag == tag) {
					return c;
				}
				queue.push_back(c);
			}
		}
	}
	return INVALID_NODE;
}

void FormControls::_ensure_parts(HtmlView &p_view, NodeId p_host, const PartSpec *p_specs, int p_count, LocalVector<NodeId> &r_ids) {
	Dom &dom = p_view.dom;
	r_ids.clear();
	// The parts are nearly always there, in order: walked without keeping a list of them.
	{
		auto next_part = [&](NodeId p_from) {
			while (p_from != INVALID_NODE && (!dom.get(p_from).internal || dom.get(p_from).type != NODE_ELEMENT || is_overlay_part(dom.get(p_from).tag))) {
				p_from = dom.get(p_from).next_sibling;
			}
			return p_from;
		};
		bool all = true;
		NodeId n = next_part(dom.get(p_host).first_child);
		while (n != INVALID_NODE && all) {
			const int i = (int)r_ids.size();
			all = i < p_count && is_part_tag(dom.get(n).tag, p_specs[i].name) && dom.get(n).parent == (p_specs[i].parent < 0 ? p_host : r_ids[p_specs[i].parent]);
			r_ids.push_back(n);
			NodeId next = dom.get(n).tag == SNAME("-godot-pe-picker") ? INVALID_NODE : next_part(dom.get(n).first_child);
			for (NodeId up = n; next == INVALID_NODE && up != p_host; up = dom.get(up).parent) {
				next = next_part(dom.get(up).next_sibling);
			}
			n = next;
		}
		if (all && (int)r_ids.size() == p_count) {
			return;
		}
		r_ids.clear();
	}
	// What is there, depth first.
	LocalVector<NodeId> have;
	LocalVector<NodeId> have_parent;
	LocalVector<NodeId> stack;
	// Children of the host come in order; push in reverse for a stack.
	auto push_children = [&](NodeId p_parent) {
		LocalVector<NodeId> kids;
		for (NodeId c = dom.get(p_parent).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).internal && dom.get(c).type == NODE_ELEMENT && !is_overlay_part(dom.get(c).tag)) {
				kids.push_back(c);
			}
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
	};
	push_children(p_host);
	while (!stack.is_empty()) {
		const NodeId n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		have.push_back(n);
		have_parent.push_back(dom.get(n).parent);
		if (dom.get(n).tag != SNAME("-godot-pe-picker")) {
			push_children(n); // What is inside a picker is the picker's own business (a calendar made when it opens).
		}
	}
	bool same = (int)have.size() == p_count;
	for (int i = 0; same && i < p_count; i++) {
		const NodeId want_parent = p_specs[i].parent < 0 ? p_host : have[p_specs[i].parent];
		same = is_part_tag(dom.get(have[i]).tag, p_specs[i].name) && have_parent[i] == want_parent;
	}
	if (same) {
		r_ids = have;
		return;
	}
	// Remove every part of the host and make them again.
	LocalVector<NodeId> doomed;
	for (NodeId c = dom.get(p_host).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).internal && !is_overlay_part(dom.get(c).tag)) {
			doomed.push_back(c);
		}
	}
	for (NodeId c : doomed) {
		p_view.notify_subtree_removed(c);
		dom.destroy_subtree(c);
	}
	for (int i = 0; i < p_count; i++) {
		const NodeId parent = p_specs[i].parent < 0 ? p_host : r_ids[p_specs[i].parent];
		r_ids.push_back(dom.create_internal(parent, part_tag(p_specs[i].name)));
	}
}

void FormControls::_set_part_style(HtmlView &p_view, NodeId p_part, const String &p_style) {
	Dom &dom = p_view.dom;
	const String *cur = dom.get_attribute(p_part, attr_style());
	if (p_style.is_empty() && !cur) {
		return;
	}
	if (cur && *cur == p_style) {
		return;
	}
	dom.set_attribute(p_part, attr_style(), p_style);
}

// A number that is not negative with up to 6 decimals, without the zeros at its end: what String::num() writes, several times as fast.
static String short_number(double p_value) {
	uint64_t v = (uint64_t)Math::round(p_value * 1e6);
	char text[32];
	int at = sizeof(text) - 1;
	text[at] = 0;
	uint64_t fraction = v % 1000000;
	if (fraction) {
		int digits = 6;
		for (; fraction % 10 == 0; digits--) {
			fraction /= 10;
		}
		for (; digits > 0; digits--) {
			text[--at] = '0' + fraction % 10;
			fraction /= 10;
		}
		text[--at] = '.';
	}
	v /= 1000000;
	do {
		text[--at] = '0' + v % 10;
		v /= 10;
	} while (v);
	return String(text + at);
}

// A part's style written as "<property>:<number>" from a number: the text is built only when the number is not the one the part
// already has, to the 6 decimals it is written with (the slider's two spacers every frame a script moves a thumb).
void FormControls::_set_part_number(HtmlView &p_view, NodeId p_part, const char *p_property, double p_value) {
	Dom &dom = p_view.dom;
	const String *cur = dom.get_attribute(p_part, attr_style());
	if (cur) {
		const int plen = (int)strlen(p_property);
		const char32_t *c = cur->ptr();
		int i = 0;
		for (; i < plen && c[i] == (char32_t)p_property[i]; i++) {
		}
		if (i == plen && c[i] == ':') {
			i++;
			// Digits, an optional point and fraction: what String::num() writes. Anything else is not the number, and is written over.
			bool ok = c[i] != 0;
			double whole = 0.0, frac = 0.0, scale = 1.0;
			bool point = false;
			for (; c[i] != 0 && ok; i++) {
				if (c[i] >= '0' && c[i] <= '9') {
					if (point) {
						scale *= 0.1;
						frac += (c[i] - '0') * scale;
					} else {
						whole = whole * 10.0 + (c[i] - '0');
					}
				} else if (c[i] == '.' && !point) {
					point = true;
				} else {
					ok = false;
				}
			}
			if (ok && Math::round((whole + frac) * 1e6) == Math::round(p_value * 1e6) && p_value >= 0.0) {
				return;
			}
		}
	}
	p_view.style_engine.set_inline_number(dom, p_part, StringName(p_property), p_value >= 0.0 && p_value < 1e9 ? short_number(p_value) : String::num(p_value, 6));
}

// Does the change the DOM logged for p_touch stay inside the controls it sits in? Marks those controls (and a select around an option)
// in r_dirty and says yes, or says no when it can reach other controls: a form, fieldset or datalist, a radio (its group), or the
// attributes that decide group, owner, list and kind.
bool FormControls::_touch_is_local(const Dom &p_dom, const Touch &p_touch, HashSet<NodeId> &r_dirty) {
	static const StringName t_progress("progress"), t_meter("meter"), t_input("input"), t_textarea("textarea"), t_form("form"), t_fieldset("fieldset"),
			t_datalist("datalist"), t_legend("legend"), n_name("name"), n_form("form"), n_list("list"), n_type("type"), n_style("style");
	if (!p_dom.is_alive(p_touch.node)) {
		return false;
	}
	const Node &n = p_dom.get(p_touch.node);
	if (n.internal && n.type == NODE_ELEMENT && p_touch.name == n_style) {
		return true; // a part's size or flex-grow, written by sync_parts() and fit_parts(): nothing a control is made from
	}
	if (n.type == NODE_ELEMENT) {
		if (n.tag == t_form || n.tag == t_fieldset || n.tag == t_datalist || n.tag == t_legend) {
			return false;
		}
		if (p_touch.name == n_name || p_touch.name == n_form || p_touch.name == n_list || p_touch.name == n_type) {
			return false;
		}
		if (n.tag == t_input && kind_of(p_dom, p_touch.node) == KIND_RADIO) {
			return false;
		}
	}
	for (NodeId a = p_touch.node; a != INVALID_NODE; a = p_dom.get(a).parent) {
		const StringName &tag = p_dom.get(a).tag;
		if (tag == t_datalist) {
			return false;
		}
		if (tag == tag_select() || tag == t_input || tag == t_textarea || tag == t_progress || tag == t_meter) {
			if (!p_dom.get(a).internal) {
				r_dirty.insert(a);
			}
		}
	}
	return true;
}

void FormControls::_sync_host(HtmlView &p_view, NodeId p_host) {
	Dom &dom = p_view.dom;
	const StringName tag = dom.get(p_host).tag;
	if (tag == tag_select()) {
		_sync_select(p_view, p_host);
	} else if (tag == SNAME("input")) {
		_sync_input(p_view, p_host);
	} else if (tag == SNAME("progress")) {
		_sync_progress(p_view, p_host);
	} else {
		_sync_meter(p_view, p_host);
	}
}

void FormControls::_rescan_controls(const Dom &p_dom) {
	cost_stats.rescans++;
	hosts_cache.clear();
	controls_cache.clear();
	forms_cache.clear();
	for (NodeId i = 1; i < p_dom.size(); i++) {
		if (!p_dom.is_alive(i)) {
			continue;
		}
		const Node &n = p_dom.get(i);
		if (n.type != NODE_ELEMENT || n.internal) {
			continue;
		}
		static const StringName t_progress("progress"), t_meter("meter"), t_input("input"), t_textarea("textarea"), t_form("form");
		if (n.tag == t_form) {
			forms_cache.push_back(i);
		} else if (n.tag == t_input || n.tag == t_textarea || n.tag == tag_select()) {
			controls_cache.push_back(i);
			_remember_defaults(p_dom, i);
		}
		if (n.tag == tag_select() || n.tag == t_progress || n.tag == t_meter || n.tag == t_input) {
			hosts_cache.push_back(i);
		}
	}
}

void FormControls::sync_parts(HtmlView &p_view, bool p_full) {
	Dom &dom = p_view.dom;
	if (dom.get_version() == parts_version && !parts_wanted) {
		return;
	}
	parts_wanted = false;
	// What changed since the last time: the logged attribute, text and state changes, when every one of them stays inside the controls
	// it sits in (see _touch_is_local()), else the whole tree is scanned, as it is after any insertion, removal or new node (a long list
	// of changes counts as one too). A page with forty controls and one slider moving costs one control, not forty.
	HashSet<NodeId> dirty;
	bool full = p_full || !parts_cache_valid || dom.touched_overflow();
	for (uint32_t i = 0; !full && i < dom.get_touched().size(); i++) {
		full = !_touch_is_local(dom, dom.get_touched()[i], dirty);
	}
	if (!full && popup_node != popup_synced) {
		// The picker of one select opened or closed: the select shows it.
		if (popup_node != INVALID_NODE) {
			dirty.insert(popup_node);
		}
		if (popup_synced != INVALID_NODE) {
			dirty.insert(popup_synced);
		}
	}
	sync_stats_hosts = 0;
	if (full && !dom.has_seen_form_part()) {
		// A page that never made a control or a form has none to find: nothing to scan, however the tree changes.
		hosts_cache.clear();
		controls_cache.clear();
		forms_cache.clear();
		select_hosts.clear();
		list_hosts.clear();
	} else if (full) {
		_rescan_controls(dom);
		select_hosts.clear();
		list_hosts.clear();
		for (NodeId h : hosts_cache) {
			if (dom.is_alive(h)) {
				sync_stats_hosts++;
				_sync_host(p_view, h);
			}
		}
		sync_validity(p_view, controls_cache, forms_cache);
		sync_stats_full++;
	} else {
		for (NodeId h : hosts_cache) {
			if (!dirty.has(h) || !dom.is_alive(h)) {
				continue;
			}
			select_hosts.erase(h);
			list_hosts.erase(h);
			sync_stats_hosts++;
			_sync_host(p_view, h);
		}
		LocalVector<NodeId> forms_to_check;
		for (NodeId c : controls_cache) {
			if (!dirty.has(c) || !dom.is_alive(c)) {
				continue;
			}
			const bool was_invalid = (dom.get(c).state & STATE_INVALID) != 0;
			update_validity(p_view, c);
			if (was_invalid != ((dom.get(c).state & STATE_INVALID) != 0)) {
				const NodeId f = find_form(dom, c);
				if (f != INVALID_NODE && !forms_to_check.has(f)) {
					forms_to_check.push_back(f);
				}
			}
		}
		for (NodeId f : forms_to_check) {
			if (!dom.is_alive(f)) {
				continue;
			}
			bool invalid = false;
			for (NodeId n : controls_cache) {
				if (dom.is_alive(n) && find_form(dom, n) == f && (dom.get(n).state & STATE_INVALID)) {
					invalid = true;
					break;
				}
			}
			dom.set_state(f, STATE_INVALID, invalid);
		}
		sync_stats_incremental++;
	}
	if (bubble_node != INVALID_NODE && dom.is_alive(bubble_node, bubble_generation)) {
		_sync_bubble(p_view, bubble_node);
	}
	if (popup_node != INVALID_NODE && (!dom.is_alive(popup_node, popup_generation) || is_list_box(dom, popup_node))) {
		popup_node = INVALID_NODE;
		popup_highlight = INVALID_NODE;
	}
	popup_synced = popup_node;
	parts_cache_valid = true;
	dom.clear_touched(); // what this wrote is not a change for the next sync_parts() to look at
	parts_version = dom.get_version();
}

// The parts of an <input> of the types that are drawn from parts; none for the others.
void FormControls::_sync_input(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	switch (kind_of(dom, p_node)) {
		case KIND_CHECKBOX:
		case KIND_RADIO: {
			LocalVector<NodeId> ids;
			if (kind_of(dom, p_node) == KIND_CHECKBOX && dom.has_attribute(p_node, SNAME("switch"))) {
				// A switch: its track, and the thumb that slides along it.
				static const PartSpec switch_specs[] = { { "switch-track", -1 }, { "switch-thumb", 0 } };
				_ensure_parts(p_view, p_node, switch_specs, 2, ids);
				break;
			}
			static const PartSpec specs[] = { { "checkmark", -1 } };
			_ensure_parts(p_view, p_node, specs, 1, ids);
		} break;
		case KIND_RANGE:
			_sync_range(p_view, p_node);
			break;
		case KIND_DATETIME:
			_sync_datetime(p_view, p_node);
			break;
		case KIND_COLOR:
			_sync_color(p_view, p_node);
			break;
		case KIND_FILE:
			_sync_file(p_view, p_node);
			break;
		default: {
			// The number field's spin button and the search field's cancel button (Blink's ::-webkit-inner-spin-button and
			// ::-webkit-search-cancel-button), which the text field's layout leaves room for, and the list indicator and the suggestions
			// of a field with a <datalist> (::-webkit-calendar-picker-indicator).
			const bool text = kind_of(dom, p_node) == KIND_TEXT;
			const String type = text ? attr_text(dom, p_node, SNAME("type")).strip_edges().to_lower() : String();
			const char *want = type == "number" ? "inner-spin-button" : (type == "search" ? "search-cancel-button" : nullptr);
			const bool listed = text && _datalist_of(dom, p_node) != INVALID_NODE;
			if (want || listed) {
				PartSpec specs[3];
				int count = 0;
				if (want) {
					specs[count++] = { want, -1 };
				}
				if (listed) {
					specs[count++] = { "calendar-picker-indicator", -1 };
					specs[count++] = { "picker", -1 };
				}
				LocalVector<NodeId> ids;
				_ensure_parts(p_view, p_node, specs, count, ids);
				if (type == "search") {
					// The cancel button shows only over text (`[data-godot-filled]`).
					const bool filled = !attr_text(dom, p_node, SNAME("value")).is_empty();
					if (dom.has_attribute(ids[0], SNAME("data-godot-filled")) != filled) {
						if (filled) {
							dom.set_attribute(ids[0], SNAME("data-godot-filled"), String());
						} else {
							dom.remove_attribute(ids[0], SNAME("data-godot-filled"));
						}
					}
				}
				if (!listed && popup_node == p_node) {
					close_popup(p_view);
				}
				break;
			}
			bool has_parts = false;
			for (NodeId c = dom.get(p_node).first_child; c != INVALID_NODE && !has_parts; c = dom.get(c).next_sibling) {
				has_parts = dom.get(c).internal && !is_overlay_part(dom.get(c).tag);
			}
			if (has_parts) {
				LocalVector<NodeId> none;
				_ensure_parts(p_view, p_node, nullptr, 0, none);
			}
		} break;
	}
}

void FormControls::_sync_progress(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	static const PartSpec specs[] = { { "progress-bar", -1 }, { "progress-value", 0 } };
	LocalVector<NodeId> ids;
	_ensure_parts(p_view, p_node, specs, 2, ids);
	const double max = MAX(0.0001, attr_number(dom, p_node, SNAME("max"), 1.0));
	const bool determinate = dom.has_attribute(p_node, SNAME("value")) && attr_text(dom, p_node, SNAME("value")).strip_edges().is_valid_float();
	if (determinate) {
		const double v = CLAMP(attr_number(dom, p_node, SNAME("value"), 0.0) / max, 0.0, 1.0);
		_set_part_style(p_view, ids[1], "inline-size:" + percent_text(v));
	} else {
		_set_part_style(p_view, ids[1], "inline-size:25%");
	}
	if (((dom.get(p_node).state & STATE_INDETERMINATE) != 0) == determinate) {
		dom.set_state(p_node, STATE_INDETERMINATE, !determinate);
	}
}

void FormControls::_sync_meter(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	const double mn = attr_number(dom, p_node, SNAME("min"), 0.0);
	const double mx = MAX(mn, attr_number(dom, p_node, SNAME("max"), 1.0));
	const double v = CLAMP(attr_number(dom, p_node, SNAME("value"), 0.0), mn, mx);
	const double low = CLAMP(attr_number(dom, p_node, SNAME("low"), mn), mn, mx);
	const double high = CLAMP(attr_number(dom, p_node, SNAME("high"), mx), low, mx);
	const double opt = CLAMP(attr_number(dom, p_node, SNAME("optimum"), (mn + mx) * 0.5), mn, mx);
	// HTML 4.10.14: the region of the value against the region of the optimum.
	const int region = v < low ? 0 : (v > high ? 2 : 1);
	const int opt_region = opt < low ? 0 : (opt > high ? 2 : 1);
	const int distance = Math::abs(region - opt_region);
	const char *value_part = distance == 0 ? "meter-optimum" : (distance == 1 ? "meter-suboptimum" : "meter-even-less-good");
	const PartSpec specs[] = { { "meter-bar", -1 }, { value_part, 0 } };
	LocalVector<NodeId> ids;
	_ensure_parts(p_view, p_node, specs, 2, ids);
	const double t = mx > mn ? (v - mn) / (mx - mn) : 0.0;
	_set_part_style(p_view, ids[1], "inline-size:" + percent_text(t));
}

// ---------------------------------------------------------------------------------------------------------------------
// <select>

bool FormControls::_option_usable(const Dom &p_dom, NodeId p_option) {
	if (p_dom.get(p_option).tag != tag_option()) {
		return false;
	}
	for (NodeId n = p_option; n != INVALID_NODE && p_dom.get(n).tag != tag_select(); n = p_dom.get(n).parent) {
		if (p_dom.has_attribute(n, attr_disabled())) {
			return false;
		}
	}
	return true;
}

void FormControls::_sync_select(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	LocalVector<NodeId> options;
	collect_options(dom, p_node, options);
	const bool list = is_list_box(dom, p_node);
	const bool multiple = dom.has_attribute(p_node, SNAME("multiple"));
	const NodeId selected = selected_option(dom, p_node);
	for (NodeId o : options) {
		const bool on = dom.has_attribute(o, attr_selected()) || (!multiple && o == selected);
		if (((dom.get(o).state & STATE_CHECKED) != 0) != on) {
			dom.set_state(o, STATE_CHECKED, on);
		}
	}
	// <selectedcontent> shows (a copy of) what is inside the selected option, markup and all.
	if (selected != INVALID_NODE) {
		LocalVector<NodeId> stack;
		stack.push_back(p_node);
		while (!stack.is_empty()) {
			const NodeId n = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			for (NodeId c = dom.public_first_child(n); c != INVALID_NODE; c = dom.public_next_sibling(c)) {
				if (dom.get(c).type != NODE_ELEMENT || dom.get(c).tag == tag_option()) {
					continue;
				}
				if (dom.get(c).tag == SNAME("selectedcontent")) {
					const String want = dom.serialize_children(selected);
					if (dom.serialize_children(c) != want) {
						Vector<NodeId> fresh;
						html_parse_fragment(want, dom, c, fresh);
						LocalVector<NodeId> old;
						for (NodeId k = dom.public_first_child(c); k != INVALID_NODE; k = dom.public_next_sibling(k)) {
							old.push_back(k);
						}
						for (NodeId k : old) {
							p_view.notify_subtree_removed(k);
							dom.destroy_subtree(k);
						}
						for (const NodeId k : fresh) {
							dom.append_child(c, k);
						}
					}
				} else {
					stack.push_back(c);
				}
			}
		}
	}
	if (list) {
		static const PartSpec list_specs[] = { { "select-list", -1 } };
		LocalVector<NodeId> list_ids;
		_ensure_parts(p_view, p_node, list_specs, 1, list_ids);
		// fit_parts() gives it the height of `size` rows (four unless `size` says otherwise) once it knows how tall a row is.
		list_hosts.push_back(p_node);
		return;
	}
	static const PartSpec specs[] = { { "select-text", -1 }, { "select-line", 0 }, { "select-sizer", 0 }, { "picker-icon", -1 }, { "picker", -1 } };
	LocalVector<NodeId> ids;
	_ensure_parts(p_view, p_node, specs, 5, ids);
	select_hosts.push_back(p_node);
	// An empty label still has a line, so the select keeps its baseline and height.
	const String label = selected == INVALID_NODE ? String() : option_label(dom, selected);
	set_part_text(dom, ids[1], label.is_empty() ? String::chr(0x200B) : label);
	// The sizer gives the select the width of its longest option, whichever is showing.
	String labels;
	for (uint32_t i = 0; i < options.size(); i++) {
		labels += (i ? "\n" : "") + option_label(dom, options[i]);
	}
	set_part_text(dom, ids[2], labels);
	const bool open = popup_node == p_node;
	if (((dom.get(ids[4]).state & STATE_POPOVER_OPEN) != 0) != open) {
		set_picker_open(dom, ids[4], open);
	}
}

// A picker is a part of its control that shows in the top layer, above the page whatever clips or transforms its ancestors.
void FormControls::set_picker_open(Dom &p_dom, NodeId p_part, bool p_open) {
	// The picker is a popover of its control: `::picker(select):popover-open` is the rule of an open one, and `:open` is the control's
	// own (Chrome 159: `select::picker(select):open` matches nothing, `:popover-open` matches while it is showing).
	if (((p_dom.get(p_part).state & STATE_POPOVER_OPEN) != 0) != p_open) {
		p_dom.set_state(p_part, STATE_POPOVER_OPEN, p_open);
	}
	if (p_open) {
		if (!p_dom.is_in_top_layer(p_part)) {
			p_dom.top_layer_add(p_part);
		}
	} else {
		p_dom.top_layer_remove(p_part);
	}
}

void FormControls::_open_select_popup(HtmlView &p_view, NodeId p_node, bool p_by_keyboard) {
	Dom &dom = p_view.dom;
	if (is_disabled_node(dom, p_node) || is_list_box(dom, p_node)) {
		return;
	}
	if (popup_node != INVALID_NODE) {
		close_popup(p_view);
	}
	LocalVector<NodeId> options;
	collect_options(dom, p_node, options);
	if (options.is_empty()) {
		return;
	}
	popup_node = p_node;
	popup_generation = dom.get(p_node).generation;
	popup_highlight = INVALID_NODE;
	p_view._ui_sound(ComputedStyle::SOUND_OPEN, p_node);
	type_buffer = String();
	dom.set_state(p_node, STATE_OPEN, true);
	const NodeId picker = _find_part(dom, p_node, HTML_FORM_PART("picker"));
	if (picker != INVALID_NODE) {
		set_picker_open(dom, picker, true);
	}
	// A customizable select shows a check mark by the chosen option: a part of each, made when the picker opens.
	const ComputedStyle *sel_style = p_view.style_result.get(dom, p_node);
	if (sel_style && sel_style->appearance == 2) {
		for (NodeId o : options) {
			bool has = false;
			for (NodeId c = dom.get(o).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
				has = has || (dom.get(c).internal && dom.get(c).tag == SNAME("-godot-pe-checkmark"));
			}
			if (!has) {
				dom.create_internal(o, SNAME("-godot-pe-checkmark"));
			}
		}
	}
	NodeId start = selected_option(dom, p_node);
	if (start == INVALID_NODE || !_option_usable(dom, start)) {
		start = INVALID_NODE;
		for (NodeId o : options) {
			if (_option_usable(dom, o)) {
				start = o;
				break;
			}
		}
	}
	// The ring of a customizable select's focused option is for the keyboard: opened by a click, the chosen option shows no ring (Chrome 159),
	// while a classic list paints its highlight with the same state.
	_set_highlight(p_view, start, true, p_by_keyboard || !(sel_style && sel_style->appearance == 2));
	p_view.queue_update();
}

void FormControls::close_popup(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	if (popup_node == INVALID_NODE) {
		return;
	}
	const NodeId node = popup_node;
	const bool alive = dom.is_alive(node, popup_generation);
	_set_highlight(p_view, INVALID_NODE, false);
	popup_node = INVALID_NODE;
	if (alive) {
		p_view._ui_sound(ComputedStyle::SOUND_CLOSE, node);
		dom.set_state(node, STATE_OPEN, false);
		const NodeId picker = _find_part(dom, node, HTML_FORM_PART("picker"));
		if (picker != INVALID_NODE) {
			set_picker_open(dom, picker, false);
		}
	}
	p_view.queue_update();
}

bool FormControls::popup_owns(const Dom &p_dom, NodeId p_node) const {
	if (popup_node == INVALID_NODE || !p_dom.is_alive(popup_node, popup_generation)) {
		return false;
	}
	for (NodeId n = p_node; n != INVALID_NODE; n = p_dom.get(n).parent) {
		if (n == popup_node) {
			return true;
		}
	}
	return false;
}

void FormControls::_set_highlight(HtmlView &p_view, NodeId p_option, bool p_scroll, bool p_visible) {
	Dom &dom = p_view.dom;
	if (popup_highlight != INVALID_NODE && popup_highlight != p_option && dom.is_alive(popup_highlight)) {
		dom.set_state(popup_highlight, STATE_FOCUS | STATE_FOCUS_VISIBLE, false);
	}
	popup_highlight = p_option;
	if (p_option != INVALID_NODE && dom.is_alive(p_option)) {
		dom.set_state(p_option, p_visible ? (STATE_FOCUS | STATE_FOCUS_VISIBLE) : STATE_FOCUS, true);
	}
	popup_scroll_pending = p_scroll && p_option != INVALID_NODE;
	p_view.queue_update();
}

void FormControls::_move_highlight(HtmlView &p_view, NodeId p_select, int p_direction, bool p_absolute) {
	Dom &dom = p_view.dom;
	LocalVector<NodeId> options;
	collect_options(dom, p_select, options);
	if (options.is_empty()) {
		return;
	}
	int at = -1;
	for (uint32_t i = 0; i < options.size(); i++) {
		if (options[i] == popup_highlight) {
			at = i;
		}
	}
	int target = -1;
	const int step = p_direction < 0 ? -1 : 1;
	if (p_absolute) {
		for (int i = p_direction < 0 ? 0 : (int)options.size() - 1; i >= 0 && i < (int)options.size(); i -= step) {
			if (_option_usable(dom, options[i])) {
				target = i;
				break;
			}
		}
	} else {
		int count = Math::abs(p_direction);
		for (int i = at + step; i >= 0 && i < (int)options.size(); i += step) {
			if (_option_usable(dom, options[i])) {
				target = i;
				if (--count <= 0) {
					break;
				}
			}
		}
	}
	if (target >= 0) {
		_set_highlight(p_view, options[target], true);
	}
}

bool FormControls::_choose_highlighted(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	if (popup_node == INVALID_NODE || popup_highlight == INVALID_NODE || !dom.is_alive(popup_highlight) || !_option_usable(dom, popup_highlight)) {
		return false;
	}
	const NodeId select = popup_node;
	const NodeId option = popup_highlight;
	close_popup(p_view);
	select_option(p_view, select, option, true);
	return true;
}

bool FormControls::_type_ahead(HtmlView &p_view, NodeId p_select, char32_t p_char) {
	Dom &dom = p_view.dom;
	const uint64_t now = p_view.interaction_msec();
	if (now - type_ms > 1000) {
		type_buffer = String();
	}
	type_ms = now;
	type_buffer += String::chr(p_char).to_lower();
	LocalVector<NodeId> options;
	collect_options(dom, p_select, options);
	if (options.is_empty()) {
		return true;
	}
	NodeId current = popup_node == p_select ? popup_highlight : selected_option(dom, p_select);
	int at = 0;
	for (uint32_t i = 0; i < options.size(); i++) {
		if (options[i] == current) {
			at = i;
		}
	}
	// One repeated letter cycles through the options that start with it; a longer prefix looks from the current option on.
	const bool repeated = type_buffer.length() > 1 && type_buffer.count(type_buffer.substr(0, 1)) == type_buffer.length();
	const String wanted = repeated ? type_buffer.substr(0, 1) : type_buffer;
	const int first = type_buffer.length() == 1 || repeated ? 1 : 0;
	for (int k = first; k < (int)options.size() + first; k++) {
		const int i = (at + k) % options.size();
		if (_option_usable(dom, options[i]) && option_label(dom, options[i]).to_lower().begins_with(wanted)) {
			if (popup_node == p_select) {
				_set_highlight(p_view, options[i], true);
			} else {
				select_option(p_view, p_select, options[i], true);
			}
			return true;
		}
	}
	return true;
}

bool FormControls::_select_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	const Key kc = p_event->get_keycode();
	const bool open = popup_node == p_node;
	const char32_t unicode = p_event->get_unicode();
	const bool printable = unicode >= 32 && unicode != 127 && !p_event->is_ctrl_pressed() && !p_event->is_meta_pressed() && !p_event->is_alt_pressed();
	if (is_list_box(dom, p_node)) {
		return _list_key(p_view, p_node, p_event);
	}
	if (open) {
		switch (kc) {
			case Key::ESCAPE:
				close_popup(p_view);
				return true;
			case Key::ENTER:
			case Key::KP_ENTER:
				_choose_highlighted(p_view);
				return true;
			case Key::SPACE:
				if (type_buffer.is_empty() || p_view.interaction_msec() - type_ms > 1000) {
					_choose_highlighted(p_view);
					return true;
				}
				return _type_ahead(p_view, p_node, ' ');
			case Key::UP:
			case Key::DOWN:
				if (p_event->is_alt_pressed()) {
					_choose_highlighted(p_view);
				} else {
					_move_highlight(p_view, p_node, kc == Key::UP ? -1 : 1, false);
				}
				return true;
			case Key::LEFT:
			case Key::RIGHT:
				_move_highlight(p_view, p_node, kc == Key::LEFT ? -1 : 1, false);
				return true;
			case Key::PAGEUP:
			case Key::PAGEDOWN:
				_move_highlight(p_view, p_node, kc == Key::PAGEUP ? -9 : 9, false);
				return true;
			case Key::HOME:
			case Key::END:
				_move_highlight(p_view, p_node, kc == Key::HOME ? -1 : 1, true);
				return true;
			case Key::TAB:
				_choose_highlighted(p_view);
				return false; // The focus moves on.
			default:
				if (printable) {
					return _type_ahead(p_view, p_node, unicode);
				}
				return true;
		}
	}
	if (kc == Key::SPACE && !type_buffer.is_empty() && p_view.interaction_msec() - type_ms <= 1000) {
		return _type_ahead(p_view, p_node, ' ');
	}
	if (kc == Key::SPACE || kc == Key::ENTER || kc == Key::KP_ENTER || kc == Key::F4 || ((kc == Key::DOWN || kc == Key::UP) && p_event->is_alt_pressed())) {
		_open_select_popup(p_view, p_node, true);
		return true;
	}
	LocalVector<NodeId> options;
	collect_options(dom, p_node, options);
	if (options.is_empty()) {
		return false;
	}
	const NodeId cur = selected_option(dom, p_node);
	int idx = 0;
	for (uint32_t i = 0; i < options.size(); i++) {
		if (options[i] == cur) {
			idx = i;
		}
	}
	int step = 0;
	int target = idx;
	switch (kc) {
		case Key::UP:
		case Key::LEFT:
			step = -1;
			break;
		case Key::DOWN:
		case Key::RIGHT:
			step = 1;
			break;
		case Key::HOME:
			target = -1;
			step = 1;
			break;
		case Key::END:
			target = options.size();
			step = -1;
			break;
		default:
			if (printable) {
				return _type_ahead(p_view, p_node, unicode);
			}
			return false;
	}
	for (int i = target + step; i >= 0 && i < (int)options.size(); i += step) {
		if (_option_usable(dom, options[i])) {
			select_option(p_view, p_node, options[i], true);
			break;
		}
	}
	return true;
}

// A list box (`multiple`, or `size` above one): the options are in the page; the arrows move the one that is selected.
bool FormControls::_list_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	LocalVector<NodeId> options;
	collect_options(dom, p_node, options);
	if (options.is_empty()) {
		return false;
	}
	const bool multiple = dom.has_attribute(p_node, SNAME("multiple"));
	int cur = -1;
	for (uint32_t i = 0; i < options.size(); i++) {
		if (options[i] == list_cursor) {
			cur = i;
		}
	}
	if (cur < 0) {
		const NodeId selected = selected_option(dom, p_node);
		for (uint32_t i = 0; i < options.size(); i++) {
			if (options[i] == selected) {
				cur = i;
			}
		}
	}
	int target = cur;
	int step = 0;
	switch (p_event->get_keycode()) {
		case Key::UP:
			step = -1;
			break;
		case Key::DOWN:
			step = 1;
			break;
		case Key::HOME:
			target = -1;
			step = 1;
			break;
		case Key::END:
			target = options.size();
			step = -1;
			break;
		case Key::SPACE:
			if (multiple && cur >= 0 && _option_usable(dom, options[cur])) {
				_set_option_selected(p_view, p_node, options[cur], !dom.has_attribute(options[cur], attr_selected()));
				return true;
			}
			return false;
		default: {
			const char32_t u = p_event->get_unicode();
			if (u >= 32 && !p_event->is_ctrl_pressed() && !p_event->is_alt_pressed() && !p_event->is_meta_pressed()) {
				return _type_ahead(p_view, p_node, u);
			}
			return false;
		}
	}
	for (int i = target + step; i >= 0 && i < (int)options.size(); i += step) {
		if (_option_usable(dom, options[i])) {
			list_cursor = options[i];
			if (multiple && p_event->is_shift_pressed()) {
				_select_range(p_view, p_node, options, list_anchor == INVALID_NODE ? options[cur < 0 ? 0 : cur] : list_anchor, options[i]);
			} else if (multiple && p_event->is_ctrl_pressed()) {
				// Ctrl moves the cursor and leaves the selection (Space toggles).
			} else {
				list_anchor = options[i];
				select_option(p_view, p_node, options[i], true);
			}
			p_view.queue_update();
			return true;
		}
	}
	return true;
}

void FormControls::_set_option_selected(HtmlView &p_view, NodeId p_select, NodeId p_option, bool p_on) {
	Dom &dom = p_view.dom;
	if (dom.has_attribute(p_option, attr_selected()) == p_on) {
		return;
	}
	if (p_on) {
		dom.set_attribute(p_option, attr_selected(), String());
	} else {
		dom.remove_attribute(p_option, attr_selected());
	}
	_touch(p_view, p_select);
	p_view._fire("input", p_select, true, false);
	p_view._fire("change", p_select, true, false);
}

void FormControls::_select_range(HtmlView &p_view, NodeId p_select, const LocalVector<NodeId> &p_options, NodeId p_from, NodeId p_to) {
	Dom &dom = p_view.dom;
	int a = -1, b = -1;
	for (uint32_t i = 0; i < p_options.size(); i++) {
		if (p_options[i] == p_from) {
			a = i;
		}
		if (p_options[i] == p_to) {
			b = i;
		}
	}
	if (a < 0 || b < 0) {
		return;
	}
	bool changed = false;
	for (int i = 0; i < (int)p_options.size(); i++) {
		const bool on = i >= MIN(a, b) && i <= MAX(a, b) && _option_usable(dom, p_options[i]);
		if (dom.has_attribute(p_options[i], attr_selected()) != on) {
			if (on) {
				dom.set_attribute(p_options[i], attr_selected(), String());
			} else {
				dom.remove_attribute(p_options[i], attr_selected());
			}
			changed = true;
		}
	}
	if (changed) {
		_touch(p_view, p_select);
		p_view._fire("input", p_select, true, false);
		p_view._fire("change", p_select, true, false);
	}
}

// A press on an option of a list box.
bool FormControls::_list_press(HtmlView &p_view, NodeId p_select, NodeId p_hit, const Ref<InputEventMouseButton> &p_event) {
	Dom &dom = p_view.dom;
	NodeId option = INVALID_NODE;
	for (NodeId o = p_hit; o != INVALID_NODE && o != p_select; o = dom.get(o).parent) {
		if (dom.get(o).tag == tag_option() && !dom.get(o).internal) {
			option = o;
			break;
		}
	}
	if (option == INVALID_NODE || !_option_usable(dom, option)) {
		return true;
	}
	const bool multiple = dom.has_attribute(p_select, SNAME("multiple"));
	LocalVector<NodeId> options;
	collect_options(dom, p_select, options);
	if (multiple && p_event->is_shift_pressed()) {
		_select_range(p_view, p_select, options, list_anchor == INVALID_NODE ? option : list_anchor, option);
	} else if (multiple && (p_event->is_ctrl_pressed() || p_event->is_meta_pressed())) {
		_set_option_selected(p_view, p_select, option, !dom.has_attribute(option, attr_selected()));
		list_anchor = option;
	} else {
		if (multiple) {
			for (NodeId o : options) {
				if (o != option && dom.has_attribute(o, attr_selected())) {
					dom.remove_attribute(o, attr_selected());
				}
			}
		}
		select_option(p_view, p_select, option, true);
		list_anchor = option;
	}
	list_cursor = option;
	return true;
}

void FormControls::popup_hover(HtmlView &p_view, NodeId p_node) {
	Dom &dom = p_view.dom;
	if (popup_node == INVALID_NODE || !dom.is_alive(popup_node, popup_generation)) {
		return;
	}
	if (kind_of(dom, popup_node) == KIND_TEXT) {
		const NodeId row = _dl_row_of(dom, p_node);
		if (row != INVALID_NODE && row != dl_highlight) {
			_dl_set_highlight(p_view, row);
		}
		return;
	}
	for (NodeId o = p_node; o != INVALID_NODE && o != popup_node; o = dom.get(o).parent) {
		if (dom.get(o).tag == tag_option() && !dom.get(o).internal) {
			if (o != popup_highlight && _option_usable(dom, o)) {
				// The pointer highlights an option without the ring a key press gives it, in a customizable select (it has :hover to show where it is).
				const ComputedStyle *popup_style = p_view.style_result.get(dom, popup_node);
				_set_highlight(p_view, o, false, !(popup_style && popup_style->appearance == 2));
			}
			return;
		}
	}
}

bool FormControls::popup_nav(HtmlView &p_view, const Ref<InputEvent> &p_event) {
	if (popup_node == INVALID_NODE || p_event.is_null() || !p_event->is_pressed()) {
		return false;
	}
	if (p_event->is_class("InputEventKey") || p_event->is_class("InputEventMouse")) {
		return false; // The keys come through key_down().
	}
	if (kind_of(p_view.dom, popup_node) == KIND_TEXT) {
		return false; // suggestions: the keys come through key_down() (_dl_key)
	}
	if (kind_of(p_view.dom, popup_node) != KIND_SELECT) {
		// A calendar, a time picker, a colour area: the same actions move the cursor in it.
		const bool joy_a = p_event->is_class("InputEventJoypadButton") && Object::cast_to<InputEventJoypadButton>(*p_event) && Object::cast_to<InputEventJoypadButton>(*p_event)->get_button_index() == JoyButton::A;
		const bool joy_b = p_event->is_class("InputEventJoypadButton") && Object::cast_to<InputEventJoypadButton>(*p_event) && Object::cast_to<InputEventJoypadButton>(*p_event)->get_button_index() == JoyButton::B;
		if (p_event->is_action_pressed("ui_up", true)) {
			_picker_move(p_view, popup_node, 0, -1);
		} else if (p_event->is_action_pressed("ui_down", true)) {
			_picker_move(p_view, popup_node, 0, 1);
		} else if (p_event->is_action_pressed("ui_left", true)) {
			_picker_move(p_view, popup_node, -1, 0);
		} else if (p_event->is_action_pressed("ui_right", true)) {
			_picker_move(p_view, popup_node, 1, 0);
		} else if (p_event->is_action_pressed("ui_accept") || joy_a) {
			Ref<InputEventKey> k;
			k.instantiate();
			k->set_keycode(Key::ENTER);
			k->set_pressed(true);
			_picker_key(p_view, popup_node, k);
		} else if (p_event->is_action_pressed("ui_cancel") || joy_b) {
			close_popup(p_view);
		} else {
			return false;
		}
		return true;
	}
	if (p_event->is_action_pressed("ui_up", true)) {
		_move_highlight(p_view, popup_node, -1, false);
	} else if (p_event->is_action_pressed("ui_down", true)) {
		_move_highlight(p_view, popup_node, 1, false);
	} else if (p_event->is_action_pressed("ui_accept") || (p_event->is_class("InputEventJoypadButton") && Object::cast_to<InputEventJoypadButton>(*p_event) && Object::cast_to<InputEventJoypadButton>(*p_event)->get_button_index() == JoyButton::A)) {
		_choose_highlighted(p_view);
	} else if (p_event->is_action_pressed("ui_cancel") || (p_event->is_class("InputEventJoypadButton") && Object::cast_to<InputEventJoypadButton>(*p_event) && Object::cast_to<InputEventJoypadButton>(*p_event)->get_button_index() == JoyButton::B)) {
		close_popup(p_view);
	} else if (p_event->is_action_pressed("ui_left", true) || p_event->is_action_pressed("ui_right", true)) {
		// Sideways does nothing in a list but must not move the focus away from the open picker.
	} else {
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// <datalist> suggestions

// The <datalist> a field's `list` attribute names, or INVALID_NODE.
NodeId FormControls::_datalist_of(const Dom &p_dom, NodeId p_field) const {
	const String *id = p_dom.get_attribute(p_field, SNAME("list"));
	if (!id || id->strip_edges().is_empty()) {
		return INVALID_NODE;
	}
	const NodeId list = p_dom.get_element_by_id(StringName(id->strip_edges()));
	return list != INVALID_NODE && p_dom.get(list).tag == SNAME("datalist") ? list : INVALID_NODE;
}

namespace {
struct Suggestion {
	NodeId option = INVALID_NODE;
	String value;
	String label;
};
} // namespace

// The options of the field's datalist that suggest something: not disabled, with a value, and (when filtering) the typed text a
// case-insensitive part of the value or the label.
void FormControls::_dl_candidates(const Dom &p_dom, NodeId p_field, bool p_filter, LocalVector<NodeId> &r_options) const {
	r_options.clear();
	const NodeId list = _datalist_of(p_dom, p_field);
	if (list == INVALID_NODE) {
		return;
	}
	const String typed = _get_text_value(p_dom, p_field).to_lower();
	for (NodeId o = p_dom.next_in_tree_order(list, list); o != INVALID_NODE; o = p_dom.next_in_tree_order(o, list)) {
		if (p_dom.get(o).type != NODE_ELEMENT || p_dom.get(o).tag != tag_option() || p_dom.get(o).internal || p_dom.has_attribute(o, attr_disabled())) {
			continue;
		}
		const String *vattr = p_dom.get_attribute(o, SNAME("value"));
		const String value = vattr ? *vattr : p_dom.get_text_content(o).strip_edges();
		if (value.is_empty()) {
			continue;
		}
		const String *lattr = p_dom.get_attribute(o, SNAME("label"));
		const String label = lattr ? *lattr : (vattr ? p_dom.get_text_content(o).strip_edges() : String());
		if (p_filter && !typed.is_empty() && !value.to_lower().contains(typed) && !label.to_lower().contains(typed)) {
			continue;
		}
		r_options.push_back(o);
	}
}

NodeId FormControls::_dl_row_of(const Dom &p_dom, NodeId p_node) const {
	for (NodeId n = p_node; n != INVALID_NODE && p_dom.is_alive(n); n = p_dom.get(n).parent) {
		if (p_dom.get(n).internal && p_dom.get(n).tag == SNAME("-godot-pe-dl-option")) {
			return n;
		}
		if (p_dom.get(n).internal && p_dom.get(n).tag == SNAME("-godot-pe-picker")) {
			break;
		}
	}
	return INVALID_NODE;
}

// Shows the suggestions for what is typed (or all of them): the rows are made again for the matches. No match closes it.
void FormControls::_dl_show(HtmlView &p_view, NodeId p_field, bool p_all) {
	Dom &dom = p_view.dom;
	const NodeId picker = _find_part(dom, p_field, HTML_FORM_PART("picker"));
	if (picker == INVALID_NODE || is_disabled_node(dom, p_field) || dom.has_attribute(p_field, SNAME("readonly"))) {
		return;
	}
	LocalVector<NodeId> options;
	_dl_candidates(dom, p_field, !p_all, options);
	if (options.is_empty()) {
		if (popup_node == p_field) {
			close_popup(p_view);
		}
		return;
	}
	if (popup_node != INVALID_NODE && popup_node != p_field) {
		close_popup(p_view);
	}
	// Rows: made again, so what was typed decides them.
	for (NodeId c = dom.get(picker).first_child; c != INVALID_NODE;) {
		const NodeId next = dom.get(c).next_sibling;
		p_view.notify_subtree_removed(c);
		dom.destroy_subtree(c);
		c = next;
	}
	dl_highlight = INVALID_NODE;
	for (NodeId o : options) {
		const String *vattr = dom.get_attribute(o, SNAME("value"));
		const String value = vattr ? *vattr : dom.get_text_content(o).strip_edges();
		const String *lattr = dom.get_attribute(o, SNAME("label"));
		const String label = lattr ? *lattr : (vattr ? dom.get_text_content(o).strip_edges() : String());
		const NodeId row = dom.create_internal(picker, SNAME("-godot-pe-dl-option"));
		dom.set_attribute(row, SNAME("data-godot-value"), value);
		const NodeId text = dom.create_internal(row, SNAME("-godot-pe-dl-value"));
		const NodeId tn = dom.create_text(value);
		dom.get_mut(tn).internal = true;
		dom.append_child(text, tn);
		if (!label.is_empty() && label != value) {
			const NodeId lab = dom.create_internal(row, SNAME("-godot-pe-dl-label"));
			const NodeId ln = dom.create_text(label);
			dom.get_mut(ln).internal = true;
			dom.append_child(lab, ln);
		}
	}
	if (popup_node != p_field) {
		popup_node = p_field;
		popup_generation = dom.get(p_field).generation;
		popup_highlight = INVALID_NODE;
		dom.set_state(p_field, STATE_OPEN, true);
		p_view._ui_sound(ComputedStyle::SOUND_OPEN, p_field);
	}
	set_picker_open(dom, picker, true);
	p_view.queue_update();
}

// Typing: the suggestions follow the text while the field has the focus; an open list with no match closes, a closed one opens only
// when something typed matches.
void FormControls::_dl_refresh(HtmlView &p_view, NodeId p_field) {
	Dom &dom = p_view.dom;
	if (!p_view._alive(p_view.focused) || p_view.focused.id != p_field || _datalist_of(dom, p_field) == INVALID_NODE) {
		return;
	}
	if (_get_text_value(dom, p_field).is_empty()) {
		if (popup_node == p_field) {
			close_popup(p_view);
		}
		return; // nothing typed: the list opens on the arrow or a click on the indicator
	}
	_dl_show(p_view, p_field, false);
}

void FormControls::_dl_set_highlight(HtmlView &p_view, NodeId p_row) {
	Dom &dom = p_view.dom;
	if (dl_highlight != INVALID_NODE && dl_highlight != p_row && dom.is_alive(dl_highlight)) {
		dom.set_state(dl_highlight, STATE_FOCUS | STATE_FOCUS_VISIBLE, false);
	}
	dl_highlight = p_row;
	if (p_row != INVALID_NODE && dom.is_alive(p_row)) {
		dom.set_state(p_row, STATE_FOCUS | STATE_FOCUS_VISIBLE, true);
		// Into view in the list, from the layout the rows have now.
		const NodeId picker = dom.get(p_row).parent;
		NodeBoxMap::ConstIterator pit = p_view.layout_tree.node_to_box.find(picker);
		NodeBoxMap::ConstIterator rit = p_view.layout_tree.node_to_box.find(p_row);
		if (pit && rit) {
			const Box &pb = p_view.layout_tree.boxes[pit->value];
			const Rect2 view_rect = pb.scrollport_rect();
			const Rect2 row = p_view.layout_tree.boxes[rit->value].border_rect;
			const float top = row.position.y - pb.scroll_offset.y;
			const float bottom = top + row.size.y;
			if (top < view_rect.position.y) {
				p_view._scroll_box_by(pit->value, Vector2(0.0f, top - view_rect.position.y));
			} else if (bottom > view_rect.position.y + view_rect.size.y) {
				p_view._scroll_box_by(pit->value, Vector2(0.0f, bottom - view_rect.position.y - view_rect.size.y));
			}
		}
	}
	p_view.queue_update();
}

void FormControls::_dl_choose(HtmlView &p_view, NodeId p_field, NodeId p_row) {
	Dom &dom = p_view.dom;
	const String *value = p_row != INVALID_NODE && dom.is_alive(p_row) ? dom.get_attribute(p_row, SNAME("data-godot-value")) : nullptr;
	if (!value) {
		return;
	}
	const String chosen = *value;
	close_popup(p_view);
	State &st = _state(dom, p_field);
	_write_text_value(p_view, p_field, chosen);
	st.caret = st.anchor = chosen.length();
	st.want_scroll = true;
	_touch(p_view, p_field);
	p_view._fire("input", p_field, true, false);
	p_view._fire("change", p_field, true, false);
}

// Keys of a field with suggestions: the arrows open the list and move in it, Enter takes the highlighted one, Escape closes it.
bool FormControls::_dl_key(HtmlView &p_view, NodeId p_field, const Ref<InputEventKey> &p_event) {
	Dom &dom = p_view.dom;
	if (_datalist_of(dom, p_field) == INVALID_NODE || p_event->is_ctrl_pressed() || p_event->is_alt_pressed() || p_event->is_meta_pressed()) {
		return false;
	}
	const Key kc = p_event->get_keycode();
	const bool open = popup_node == p_field && dom.is_alive(popup_node, popup_generation);
	if (!open) {
		if (kc == Key::DOWN && !p_event->is_shift_pressed()) {
			_dl_show(p_view, p_field, false);
			if (popup_node == p_field) {
				const NodeId picker = _find_part(dom, p_field, HTML_FORM_PART("picker"));
				if (picker != INVALID_NODE && dom.get(picker).first_child != INVALID_NODE) {
					_dl_set_highlight(p_view, dom.get(picker).first_child);
				}
				return true;
			}
		}
		return false;
	}
	const NodeId picker = _find_part(dom, p_field, HTML_FORM_PART("picker"));
	if (picker == INVALID_NODE) {
		return false;
	}
	LocalVector<NodeId> rows;
	for (NodeId c = dom.get(picker).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		rows.push_back(c);
	}
	int at = -1;
	for (uint32_t i = 0; i < rows.size(); i++) {
		at = rows[i] == dl_highlight ? (int)i : at;
	}
	switch (kc) {
		case Key::DOWN:
			_dl_set_highlight(p_view, rows[CLAMP(at + 1, 0, (int)rows.size() - 1)]);
			return true;
		case Key::UP:
			_dl_set_highlight(p_view, rows[at <= 0 ? (int)rows.size() - 1 : at - 1]);
			return true;
		case Key::ENTER:
		case Key::KP_ENTER:
			if (dl_highlight != INVALID_NODE) {
				_dl_choose(p_view, p_field, dl_highlight);
				return true;
			}
			close_popup(p_view);
			return false; // no suggestion chosen: Enter is the field's own (submit)
		case Key::ESCAPE:
			close_popup(p_view);
			return true;
		case Key::TAB:
			close_popup(p_view);
			return false;
		default:
			return false;
	}
}

// Whether p_text is `<p_property>:<p_px>px`, without making that string (asked of every select, every frame something is laid out).
static bool _is_px_declaration(const String *p_text, const char *p_property, int p_px) {
	char want[64];
	const int length = snprintf(want, sizeof(want), "%s:%dpx", p_property, p_px);
	if (!p_text || p_text->length() != length) {
		return false;
	}
	const char32_t *text = p_text->ptr();
	for (int i = 0; i < length; i++) {
		if (text[i] != (char32_t)want[i]) {
			return false;
		}
	}
	return true;
}

bool FormControls::fit_parts(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	bool changed = false;
	if (select_hosts.is_empty() && list_hosts.is_empty()) {
		return false;
	}
	// A layout of some regions only says nothing new of a select that is in none of them.
	const LayoutTree &lt = p_view.layout_tree;
	const auto untouched = [&](NodeId p_select) {
		if (!lt.last_layout_regional) {
			return false;
		}
		const NodeBoxMap::ConstIterator own = lt.node_to_box.find(p_select);
		if (!own) {
			return false;
		}
		for (BoxId r : lt.last_regions) {
			for (BoxId a = own->value; a != INVALID_BOX; a = lt.boxes[a].parent) {
				if (a == r) {
					return false;
				}
			}
			// (by element: the picker of a select is a box beside it, not in it)
			for (NodeId a = lt.boxes[r].node; a != INVALID_NODE; a = dom.get(a).parent) {
				if (a == p_select) {
					return false;
				}
			}
		}
		return true;
	};
	for (NodeId select : select_hosts) {
		if (!dom.is_alive(select) || untouched(select)) {
			continue;
		}
		const NodeId sizer = _find_part(dom, select, HTML_FORM_PART("select-sizer"));
		if (sizer != INVALID_NODE) {
			// field-sizing: content: the select is as wide as the option it shows, so its sizer (the widest option) takes no room.
			const ComputedStyle *select_style = p_view.style_result.get(dom, select);
			const bool content = select_style && select_style->field_sizing_content;
			const String *sizer_style = dom.get_attribute(sizer, attr_style());
			const bool hidden = sizer_style && *sizer_style == "display:none";
			if (content != hidden) {
				_set_part_style(p_view, sizer, content ? String("display:none") : String());
				changed = true;
				continue;
			}
			if (content) {
				continue;
			}
		}
		NodeBoxMap::ConstIterator it = sizer != INVALID_NODE ? p_view.layout_tree.node_to_box.find(sizer) : NodeBoxMap::ConstIterator();
		if (!it || it->value >= p_view.layout_tree.boxes.size()) {
			continue;
		}
		// The widest line of the option labels.
		float widest = 0.0f;
		LocalVector<BoxId> stack;
		stack.push_back(it->value);
		while (!stack.is_empty()) {
			const BoxId b = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const Box &box = p_view.layout_tree.boxes[b];
			for (int i = 0; i < box.text_fragments.size(); i++) {
				const Rect2 &fr = box.text_fragments[i].rect;
				widest = MAX(widest, frame_vertical(box.text_fragments[i].flow) ? fr.size.y : fr.size.x); // along the line
			}
			for (BoxId c = box.first_child; c != INVALID_BOX; c = p_view.layout_tree.boxes[c].next_sibling) {
				stack.push_back(c);
			}
		}
		const int want_px = (int)Math::ceil(widest - 0.01f);
		const String *cur = dom.get_attribute(sizer, attr_style());
		if (widest > 0.0f && _is_px_declaration(cur, "inline-size", want_px)) {
			continue;
		}
		const String want = widest > 0.0f ? vformat("inline-size:%dpx", want_px) : String();
		if ((cur ? *cur : String()) != want) {
			_set_part_style(p_view, sizer, want);
			changed = true;
		}
	}
	for (NodeId select : list_hosts) {
		if (!dom.is_alive(select)) {
			continue;
		}
		const NodeId list = _find_part(dom, select, HTML_FORM_PART("select-list"));
		LocalVector<NodeId> options;
		collect_options(dom, select, options);
		if (list == INVALID_NODE) {
			continue;
		}
		float row = 0.0f;
		if (options.is_empty()) {
			// A list box without options still has its rows: the height one option row would have (1.2em and the pixel under it).
			if (const ComputedStyle *sst = p_view.style_result.get(dom, select)) {
				row = Math::round(1.2f * sst->font_size) + 1.0f;
			}
		} else {
			NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(options[0]);
			if (!it || it->value >= p_view.layout_tree.boxes.size()) {
				continue;
			}
			const Box &ob = p_view.layout_tree.boxes[it->value];
			row = frame_vertical(ob.frame) ? ob.border_rect.size.x : ob.border_rect.size.y; // across the lines
		}
		const String *size = dom.get_attribute(select, SNAME("size"));
		const int rows = size && size->strip_edges().is_valid_int() && size->strip_edges().to_int() > 1 ? size->strip_edges().to_int() : 4;
		const String want = row > 0.0f ? vformat("block-size:%spx", String::num(row * rows, 3)) : String();
		const String *cur = dom.get_attribute(list, attr_style());
		if ((cur ? *cur : String()) != want) {
			_set_part_style(p_view, list, want);
			changed = true;
		}
	}
	return changed;
}

// Every element `resize` applies to gets a corner to drag: a textarea, and a block container with an overflow other than visible or clip.
// The corner is a `position: fixed` part (the DOM child -godot-pe-resizer, laid out as a sibling of its host's box, so the host's own scrolling
// does not move it) put at the corner of the host's padding box once layout is known.
bool FormControls::place_resizers(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	bool changed = false;
	if (!p_view.style_result.may_have_resize && resizer_hosts.is_empty()) {
		return false; // no style asks for a resizer, and none is out: no box to look at
	}
	static const StringName resizer_tag("-godot-pe-resizer");
	LocalVector<NodeId> hosts;
	const LayoutTree &tree = p_view.layout_tree;
	for (uint32_t b = 1; b < tree.boxes.size(); b++) {
		const Box &bx = tree.boxes[b];
		if (!bx.style || bx.node == INVALID_NODE || bx.anonymous || bx.pseudo != PSEUDO_ELEMENT_NONE || bx.style->resize == 0 || bx.type == BOX_TEXT || bx.type == BOX_INLINE || bx.top_layer) {
			continue;
		}
		if (!dom.is_alive(bx.node) || dom.get(bx.node).internal || dom.get(bx.node).type != NODE_ELEMENT) {
			continue;
		}
		const bool area = dom.get(bx.node).tag == SNAME("textarea");
		if (!area) {
			// Not a replaced element (an image, a field), and one that clips: `resize` is for scrollable boxes.
			const bool clips = bx.style->overflow_x != OVERFLOW_VISIBLE && bx.style->overflow_x != OVERFLOW_CLIP;
			const bool clips_y = bx.style->overflow_y != OVERFLOW_VISIBLE && bx.style->overflow_y != OVERFLOW_CLIP;
			if (bx.type == BOX_REPLACED || (!clips && !clips_y)) {
				continue;
			}
		}
		hosts.push_back(bx.node);
	}
	// Corners of hosts that no longer qualify (resize: none, overflow: visible, display: none) go.
	for (NodeId old : resizer_hosts) {
		if (!dom.is_alive(old) || hosts.find(old) >= 0) {
			continue;
		}
		for (NodeId c = dom.get(old).first_child; c != INVALID_NODE;) {
			const NodeId next = dom.get(c).next_sibling;
			if (dom.get(c).internal && dom.get(c).tag == resizer_tag) {
				p_view.notify_subtree_removed(c);
				dom.destroy_subtree(c);
				p_view.queue_update();
				changed = true;
			}
			c = next;
		}
	}
	resizer_hosts = hosts;
	for (NodeId host : hosts) {
		NodeId part = INVALID_NODE;
		for (NodeId c = dom.get(host).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			if (dom.get(c).internal && dom.get(c).tag == resizer_tag) {
				part = c;
			}
		}
		if (part == INVALID_NODE) {
			dom.create_internal(host, resizer_tag);
			p_view.queue_update();
			changed = true; // laid out again at once, with the corner in place
			continue;
		}
		NodeBoxMap::ConstIterator it = tree.node_to_box.find(host);
		if (!it) {
			continue;
		}
		const Box &hb = tree.boxes[it->value];
		const Rect2 r = p_view._rect_of(host, true);
		if (r.size.x <= 0.0f) {
			continue;
		}
		// The corner of the padding box, inside the border. A native textarea's border is 2px of nothing around a 1px edge (the
		// native look, view/form_controls.cpp): Blink's is the 1px.
		const ComputedStyle *hs = p_view.style_result.get(dom, host);
		const bool edge_only = dom.get(host).tag == SNAME("textarea") && hs && hs->appearance == 0 && hb.border.right == 2.0f && hb.border.bottom == 2.0f;
		const bool rtl = hs && hs->direction == DIRECTION_RTL; // the corner is at the end of the line: the left, with the strokes mirrored
		const float bx = edge_only ? 1.0f : (rtl ? hb.border.left : hb.border.right);
		const float by = edge_only ? 1.0f : hb.border.bottom;
		const float corner_x = rtl ? r.position.x + bx : r.position.x + r.size.x - bx - 15.0f;
		const String style = vformat("left:%spx;top:%spx", String::num(corner_x, 2), String::num(r.position.y + r.size.y - by - 15.0f, 2));
		if (dom.has_attribute(part, SNAME("data-godot-rtl")) != rtl) {
			if (rtl) {
				dom.set_attribute(part, SNAME("data-godot-rtl"), String());
			} else {
				dom.remove_attribute(part, SNAME("data-godot-rtl"));
			}
			changed = true;
		}
		const String *cur = dom.get_attribute(part, attr_style());
		if (!cur || *cur != style) {
			dom.set_attribute(part, attr_style(), style);
			changed = true;
		}
	}
	return changed;
}

bool FormControls::_start_resize(HtmlView &p_view, NodeId p_node, const Vector2 &p_pos) {
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(p_node);
	if (!it) {
		return false;
	}
	resize_node = p_node;
	resize_press = p_pos;
	resize_start = p_view.layout_tree.boxes[it->value].border_rect.size;
	return true;
}

void FormControls::_resize_to(HtmlView &p_view, const Vector2 &p_pos) {
	Dom &dom = p_view.dom;
	if (resize_node == INVALID_NODE || !dom.is_alive(resize_node)) {
		resize_node = INVALID_NODE;
		return;
	}
	NodeBoxMap::ConstIterator it = p_view.layout_tree.node_to_box.find(resize_node);
	const ComputedStyle *st = p_view.style_result.get(dom, resize_node);
	if (!it || !st) {
		return;
	}
	const Box &bx = p_view.layout_tree.boxes[it->value];
	Vector2 d = p_pos - resize_press;
	if (st->direction == DIRECTION_RTL) {
		d.x = -d.x; // the corner is at the left: pulling it left makes the box wider
	}
	// The box becomes what the pointer made it, at least a few pixels, and only along the axes `resize` names.
	const Size2 border_size(MAX(24.0f, resize_start.x + d.x), MAX(24.0f, resize_start.y + d.y));
	const float extra_x = st->box_sizing == BOX_SIZING_BORDER_BOX ? 0.0f : bx.border.left + bx.border.right + bx.padding.left + bx.padding.right;
	const float extra_y = st->box_sizing == BOX_SIZING_BORDER_BOX ? 0.0f : bx.border.top + bx.border.bottom + bx.padding.top + bx.padding.bottom;
	if (st->resize == 1 || st->resize == 2) {
		p_view.style_engine.set_inline_property(dom, resize_node, SNAME("width"), String::num(MAX(0.0f, border_size.x - extra_x), 2) + "px");
	}
	if (st->resize == 1 || st->resize == 3) {
		p_view.style_engine.set_inline_property(dom, resize_node, SNAME("height"), String::num(MAX(0.0f, border_size.y - extra_y), 2) + "px");
	}
	p_view.queue_update();
}

// The picker is `position: fixed` (a top layer box): where it goes is the select's rectangle in the view, below it or, when
// there is more room, above it, and inside the view either way.
bool FormControls::place_popup(HtmlView &p_view) {
	Dom &dom = p_view.dom;
	if (popup_node == INVALID_NODE) {
		return false;
	}
	if (!dom.is_alive(popup_node, popup_generation)) {
		popup_node = INVALID_NODE;
		return false;
	}
	const NodeId picker = _find_part(dom, popup_node, HTML_FORM_PART("picker"));
	if (picker == INVALID_NODE) {
		return false;
	}
	NodeBoxMap::ConstIterator pit = p_view.layout_tree.node_to_box.find(picker);
	if (!pit || pit->value >= p_view.layout_tree.boxes.size()) {
		return false;
	}
	const Box &pb = p_view.layout_tree.boxes[pit->value];
	if (pb.node != picker) {
		return false;
	}
	const Rect2 area = p_view._popup_area(picker); // the view, or the viewport when the picker is laid out there (task 632): left and top count from its corner
	Rect2 host = p_view._rect_of(popup_node, true);
	host.position -= area.position;
	const Size2 view = area.size;
	const float gap = 0.0f;
	// A base select that runs down the page opens its picker beside it (a classic select's menu is a horizontal native one, below it), on the side its blocks stack towards (the left of a vertical-rl select, the
	// right of a vertical-lr and a sideways-lr one), as long as the picker's blocks fit there and there is no more room on the other side,
	// from where the line starts (the top; the bottom of a sideways-lr one, or of a right-to-left line) and at least as long as the select.
	NodeBoxMap::ConstIterator hit = p_view.layout_tree.node_to_box.find(popup_node);
	const Box *host_box = hit && hit->value < p_view.layout_tree.boxes.size() ? &p_view.layout_tree.boxes[hit->value] : nullptr;
	if (host_box && host_box->node == popup_node && dom.get(popup_node).tag == tag_select() && frame_vertical(host_box->frame) && host_box->style && host_box->style->appearance == 2) {
		const bool blocks_to_left = host_box->frame == FRAME_RL;
		const bool start_at_bottom = (host_box->frame == FRAME_SLR) != (host_box->style && host_box->style->direction == DIRECTION_RTL);
		const float natural_w = pb.border_rect.size.x + MAX(0.0f, pb.scroll_size.x - pb.padding_rect().size.x);
		const float length = MAX(pb.border_rect.size.y, host.size.y);
		const float room_left = host.position.x - gap;
		const float room_right = view.x - (host.position.x + host.size.x) - gap;
		const float room_end = blocks_to_left ? room_left : room_right;
		const float room_start = blocks_to_left ? room_right : room_left;
		const bool at_end = natural_w <= room_end || room_end >= room_start;
		const bool to_left = at_end == blocks_to_left;
		const float room = MAX(40.0f, at_end ? room_end : room_start);
		const float w = MIN(natural_w, room);
		float left = to_left ? host.position.x - gap - w : host.position.x + host.size.x + gap;
		left = CLAMP(left, 0.0f, MAX(0.0f, view.x - w));
		float top = start_at_bottom ? host.position.y + host.size.y - length : host.position.y;
		top = CLAMP(top, 0.0f, MAX(0.0f, view.y - length));
		const String style = vformat("left:%spx;top:%spx;min-height:%spx;max-width:%spx;max-height:%spx", String::num(left, 2), String::num(top, 2), String::num(host.size.y, 2), String::num(room, 2), String::num(view.y, 2));
		const String *cur = dom.get_attribute(picker, attr_style());
		if (!cur || *cur != style) {
			dom.set_attribute(picker, attr_style(), style);
			p_view.queue_update();
			return true;
		}
		return false;
	}
	// The height it would have without a limit.
	const float natural_h = pb.border_rect.size.y + MAX(0.0f, pb.scroll_size.y - pb.padding_rect().size.y);
	const float width = MAX(pb.border_rect.size.x, host.size.x);
	const float below = view.y - (host.position.y + host.size.y) - gap;
	const float above = host.position.y - gap;
	const bool place_below = natural_h <= below || below >= above;
	const float room = MAX(40.0f, place_below ? below : above);
	const float h = MIN(natural_h, room);
	float top = place_below ? host.position.y + host.size.y + gap : host.position.y - gap - h;
	top = CLAMP(top, 0.0f, MAX(0.0f, view.y - h));
	float left = host.position.x;
	left = CLAMP(left, 0.0f, MAX(0.0f, view.x - width));
	const String style = vformat("left:%spx;top:%spx;min-width:%spx;max-height:%spx", String::num(left, 2), String::num(top, 2), String::num(host.size.x, 2), String::num(room, 2));
	bool changed = false;
	const String *cur = dom.get_attribute(picker, attr_style());
	if (!cur || *cur != style) {
		dom.set_attribute(picker, attr_style(), style);
		changed = true;
	}
	if (popup_scroll_pending && !changed && popup_highlight == INVALID_NODE) {
		// Time columns: the current value is scrolled into the middle of its column.
		popup_scroll_pending = false;
		LocalVector<NodeId> stack;
		stack.push_back(picker);
		while (!stack.is_empty()) {
			const NodeId n = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			for (NodeId c = dom.get(n).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
				if (!dom.get(c).internal || dom.get(c).type != NODE_ELEMENT) {
					continue;
				}
				if (dom.get(c).tag == SNAME("-godot-pe-time-column")) {
					NodeBoxMap::ConstIterator cit = p_view.layout_tree.node_to_box.find(c);
					if (!cit) {
						continue;
					}
					for (NodeId cell = dom.get(c).first_child; cell != INVALID_NODE; cell = dom.get(cell).next_sibling) {
						if (!dom.has_attribute(cell, SNAME("data-godot-current"))) {
							continue;
						}
						NodeBoxMap::ConstIterator kit = p_view.layout_tree.node_to_box.find(cell);
						if (!kit) {
							break;
						}
						const Box &col = p_view.layout_tree.boxes[cit->value];
						const Box &cb = p_view.layout_tree.boxes[kit->value];
						const float want = cb.border_rect.position.y - col.padding_rect().position.y - (col.padding_rect().size.y - cb.border_rect.size.y) * 0.5f;
						p_view._scroll_box_by(cit->value, Vector2(0.0f, want - col.scroll_offset.y));
						break;
					}
				} else {
					stack.push_back(c);
				}
			}
		}
	}
	if (popup_scroll_pending && !changed) {
		popup_scroll_pending = false;
		NodeBoxMap::ConstIterator oit = popup_highlight != INVALID_NODE ? p_view.layout_tree.node_to_box.find(popup_highlight) : NodeBoxMap::ConstIterator();
		if (oit && oit->value < p_view.layout_tree.boxes.size()) {
			const Box &ob = p_view.layout_tree.boxes[oit->value];
			const Rect2 client = pb.padding_rect();
			const float top_in = ob.border_rect.position.y - client.position.y;
			const float bottom_in = top_in + ob.border_rect.size.y;
			const float scroll = pb.scroll_offset.y;
			float delta = 0.0f;
			if (top_in < scroll) {
				delta = top_in - scroll;
			} else if (bottom_in > scroll + client.size.y) {
				delta = bottom_in - (scroll + client.size.y);
			}
			if (delta != 0.0f) {
				p_view._scroll_box_by(pit->value, Vector2(0.0f, delta));
			}
		}
	}
	return changed;
}

} // namespace HtmlUI
