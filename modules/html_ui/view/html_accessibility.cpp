/**************************************************************************/
/*  html_accessibility.cpp                                                */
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

#include "core/input/input_map.h"
#include "core/math/math_funcs.h"
#include "core/os/os.h"
#include "core/string/translation_server.h"
#include "servers/text/text_server.h"

// The accessibility model: roles per HTML-AAM and ARIA 1.2, names and descriptions per Accessible Name and Description
// Computation 1.2, states, bounds, actions and live regions. See html_accessibility.h.

using namespace HtmlUI;

namespace HtmlUI {

namespace {

typedef AccessibilityServerEnums::AccessibilityRole Role;

// ---- ARIA role table ----

struct RoleInfo {
	const char *aria;
	Role role;
	bool name_from_content;
	bool children_presentational;
};

const RoleInfo ROLES[] = {
	{ "alert", AccessibilityServerEnums::ROLE_ALERT, false, false },
	{ "alertdialog", AccessibilityServerEnums::ROLE_ALERT_DIALOG, false, false },
	{ "application", AccessibilityServerEnums::ROLE_GROUP, false, false },
	{ "article", AccessibilityServerEnums::ROLE_ARTICLE, false, false },
	{ "banner", AccessibilityServerEnums::ROLE_BANNER, false, false },
	{ "button", AccessibilityServerEnums::ROLE_BUTTON, true, true },
	{ "cell", AccessibilityServerEnums::ROLE_CELL, true, false },
	{ "checkbox", AccessibilityServerEnums::ROLE_CHECK_BOX, true, true },
	{ "columnheader", AccessibilityServerEnums::ROLE_COLUMN_HEADER, true, false },
	{ "combobox", AccessibilityServerEnums::ROLE_COMBO_BOX, false, false },
	{ "complementary", AccessibilityServerEnums::ROLE_COMPLEMENTARY, false, false },
	{ "contentinfo", AccessibilityServerEnums::ROLE_CONTENT_INFO, false, false },
	{ "dialog", AccessibilityServerEnums::ROLE_DIALOG, false, false },
	{ "document", AccessibilityServerEnums::ROLE_DOCUMENT, false, false },
	{ "feed", AccessibilityServerEnums::ROLE_LIST, false, false },
	{ "figure", AccessibilityServerEnums::ROLE_FIGURE, false, false },
	{ "form", AccessibilityServerEnums::ROLE_FORM, false, false },
	{ "grid", AccessibilityServerEnums::ROLE_TABLE, false, false },
	{ "gridcell", AccessibilityServerEnums::ROLE_CELL, true, false },
	{ "group", AccessibilityServerEnums::ROLE_GROUP, false, false },
	{ "heading", AccessibilityServerEnums::ROLE_HEADING, true, false },
	{ "img", AccessibilityServerEnums::ROLE_IMAGE, false, true },
	{ "link", AccessibilityServerEnums::ROLE_LINK, true, false },
	{ "list", AccessibilityServerEnums::ROLE_LIST, false, false },
	{ "listbox", AccessibilityServerEnums::ROLE_LIST_BOX, false, false },
	{ "listitem", AccessibilityServerEnums::ROLE_LIST_ITEM, false, false },
	{ "log", AccessibilityServerEnums::ROLE_STATUS, false, false },
	{ "main", AccessibilityServerEnums::ROLE_MAIN, false, false },
	{ "marquee", AccessibilityServerEnums::ROLE_GROUP, false, false },
	{ "menu", AccessibilityServerEnums::ROLE_MENU, false, false },
	{ "menubar", AccessibilityServerEnums::ROLE_MENU_BAR, false, false },
	{ "menuitem", AccessibilityServerEnums::ROLE_MENU_ITEM, true, false },
	{ "menuitemcheckbox", AccessibilityServerEnums::ROLE_MENU_ITEM_CHECK_BOX, true, true },
	{ "menuitemradio", AccessibilityServerEnums::ROLE_MENU_ITEM_RADIO, true, true },
	{ "meter", AccessibilityServerEnums::ROLE_METER, false, true },
	{ "navigation", AccessibilityServerEnums::ROLE_NAVIGATION, false, false },
	{ "option", AccessibilityServerEnums::ROLE_LIST_BOX_OPTION, true, true },
	{ "paragraph", AccessibilityServerEnums::ROLE_PARAGRAPH, false, false },
	{ "progressbar", AccessibilityServerEnums::ROLE_PROGRESS_INDICATOR, false, true },
	{ "radio", AccessibilityServerEnums::ROLE_RADIO_BUTTON, true, true },
	{ "radiogroup", AccessibilityServerEnums::ROLE_GROUP, false, false },
	{ "region", AccessibilityServerEnums::ROLE_REGION, false, false },
	{ "row", AccessibilityServerEnums::ROLE_ROW, true, false },
	{ "rowgroup", AccessibilityServerEnums::ROLE_ROW_GROUP, false, false },
	{ "rowheader", AccessibilityServerEnums::ROLE_ROW_HEADER, true, false },
	{ "scrollbar", AccessibilityServerEnums::ROLE_SCROLL_BAR, false, true },
	{ "search", AccessibilityServerEnums::ROLE_SEARCH, false, false },
	{ "searchbox", AccessibilityServerEnums::ROLE_SEARCH_FIELD, false, false },
	{ "separator", AccessibilityServerEnums::ROLE_SPLITTER, false, true },
	{ "slider", AccessibilityServerEnums::ROLE_SLIDER, false, true },
	{ "spinbutton", AccessibilityServerEnums::ROLE_SPIN_BUTTON, false, false },
	{ "status", AccessibilityServerEnums::ROLE_STATUS, false, false },
	{ "switch", AccessibilityServerEnums::ROLE_CHECK_BUTTON, true, true },
	{ "tab", AccessibilityServerEnums::ROLE_TAB, true, true },
	{ "table", AccessibilityServerEnums::ROLE_TABLE, false, false },
	{ "tablist", AccessibilityServerEnums::ROLE_TAB_BAR, false, false },
	{ "tabpanel", AccessibilityServerEnums::ROLE_TAB_PANEL, false, false },
	{ "textbox", AccessibilityServerEnums::ROLE_TEXT_FIELD, false, false },
	{ "timer", AccessibilityServerEnums::ROLE_STATUS, false, false },
	{ "toolbar", AccessibilityServerEnums::ROLE_TOOLBAR, false, false },
	{ "tooltip", AccessibilityServerEnums::ROLE_TOOLTIP, true, false },
	{ "tree", AccessibilityServerEnums::ROLE_TREE, false, false },
	{ "treegrid", AccessibilityServerEnums::ROLE_TABLE, false, false },
	{ "treeitem", AccessibilityServerEnums::ROLE_TREE_ITEM, true, false },
};

const RoleInfo *find_role(const String &p_aria) {
	for (const RoleInfo &r : ROLES) {
		if (p_aria == r.aria) {
			return &r;
		}
	}
	return nullptr;
}

String collapse_whitespace(const String &p_text) {
	String out;
	bool space = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == 0xa0) {
			space = true;
		} else {
			if (space && !out.is_empty()) {
				out += " ";
			} else if (space) {
				out += " "; // a leading space is kept: it separates this piece from the one before it
			}
			space = false;
			out += String::chr(c);
		}
	}
	if (space) {
		out += " ";
	}
	return out;
}

String normalise(const String &p_text) {
	return collapse_whitespace(p_text).strip_edges();
}

struct Hasher {
	uint64_t h = 0xcbf29ce484222325ull;
	void add(uint64_t p_v) {
		h = (h ^ p_v) * 0x100000001b3ull;
		h ^= h >> 29;
	}
	void add(const String &p_s) {
		add((uint64_t)p_s.hash());
		add((uint64_t)p_s.length());
	}
	// An infinite, NaN or huge value fits no int64_t, and converting it would be undefined (a range value can be -inf).
	static uint64_t quantise(double p_v) {
		const double r = Math::round(p_v);
		if (r > -9.2e18 && r < 9.2e18) {
			return (uint64_t)(int64_t)r;
		}
		return r > 0.0 ? 1ull : (r < 0.0 ? 2ull : 3ull);
	}
	void add(double p_v) { add(quantise(p_v * 100.0)); }
	void add(const Rect2 &p_r) {
		add(quantise(p_r.position.x * 2.0));
		add(quantise(p_r.position.y * 2.0));
		add(quantise(p_r.size.x * 2.0));
		add(quantise(p_r.size.y * 2.0));
	}
};

uint64_t hash_node(const A11yNode &n) {
	Hasher h;
	h.add((uint64_t)n.node);
	h.add((uint64_t)n.generation);
	h.add((uint64_t)n.is_text);
	h.add((uint64_t)n.is_pseudo);
	h.add((uint64_t)n.is_marker);
	h.add((uint64_t)n.role);
	h.add(String(n.aria_role));
	h.add(n.name);
	h.add(n.description);
	h.add(n.value);
	h.add(n.placeholder);
	h.add(n.tooltip);
	h.add(n.url);
	h.add(n.language);
	h.add(n.shortcut);
	h.add(n.role_description);
	h.add((uint64_t)n.level);
	h.add((uint64_t)(int64_t)n.checked);
	h.add((uint64_t)(int64_t)n.expanded);
	h.add((uint64_t)(int64_t)n.selected);
	h.add((uint64_t)(int64_t)n.popup);
	h.add((uint64_t)(int64_t)n.current);
	h.add((uint64_t)n.text_laid_out);
	h.add((uint64_t)(int64_t)n.text_caret);
	h.add((uint64_t)(int64_t)n.text_anchor);
	h.add(n.text_signature);
	h.add((uint64_t)(int64_t)n.orientation);
	h.add((uint64_t)((int)n.disabled | (n.readonly << 1) | (n.required << 2) | (n.invalid << 3) | (n.busy << 4) | (n.modal << 5) | (n.multiselectable << 6) | (n.visited << 7) | (n.clips_children << 8) | (n.focusable << 9) | (n.live_atomic << 10) | (n.has_range << 11) | (n.range_has_value << 12)));
	h.add((uint64_t)n.live);
	h.add(n.range_min);
	h.add(n.range_max);
	h.add(n.range_value);
	h.add(n.range_step);
	h.add((uint64_t)(int64_t)n.list_count);
	h.add((uint64_t)(int64_t)n.list_index);
	h.add((uint64_t)(int64_t)n.table_rows);
	h.add((uint64_t)(int64_t)n.table_columns);
	h.add((uint64_t)(int64_t)n.row_index);
	h.add((uint64_t)(int64_t)n.column_index);
	h.add((uint64_t)n.row_span);
	h.add((uint64_t)n.column_span);
	h.add(n.bounds);
	h.add((uint64_t)n.actions);
	for (NodeId id : n.labelled_by) {
		h.add((uint64_t)id);
	}
	h.add((uint64_t)0xabc);
	for (NodeId id : n.described_by) {
		h.add((uint64_t)id);
	}
	h.add((uint64_t)0xabd);
	for (NodeId id : n.controls) {
		h.add((uint64_t)id);
	}
	h.add((uint64_t)0xabe);
	for (NodeId id : n.flow_to) {
		h.add((uint64_t)id);
	}
	h.add((uint64_t)n.error_message);
	h.add((uint64_t)n.active_descendant);
	h.add((uint64_t)0xabf);
	for (int c : n.children) {
		h.add((uint64_t)c);
	}
	return h.h;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// The builder

class AccessibilityBuilder {
public:
	HtmlView &view;
	Dom &dom;
	const StyleResult &styles;
	const LayoutTree &layout;
	A11yTree &out;

	HashMap<NodeId, LocalVector<NodeId>> labels_of; // labelable control -> its <label>s
	HashMap<NodeId, Vector2i> cell_position; // td/th -> (row, column), 1-based
	HashMap<NodeId, int> row_position; // tr -> row, 1-based
	HashMap<NodeId, Vector2i> cell_span; // td/th -> (row span, column span)
	HashMap<NodeId, Vector2i> table_size; // table -> (rows, columns)
	HashMap<NodeId, Vector2i> list_info; // li -> (index, count)
	HashMap<NodeId, NodeId> owner_of; // aria-owns: an owned element -> the element that owns it (the first in tree order that names it)
	HashMap<NodeId, Vector<NodeId>> owned_list; // an owner -> the elements it owns, in the order its attribute names them

	struct NameCtx {
		HashSet<NodeId> visited;
		bool in_labelledby = false;
		bool hidden_ok = false; // inside the subtree of a node that aria-labelledby points at
	};

	AccessibilityBuilder(HtmlView &p_view, A11yTree &r_tree) :
			view(p_view), dom(p_view.dom), styles(p_view.style_result), layout(p_view.layout_tree), out(r_tree) {}

	// ---- DOM helpers ----
	// The attribute names are StringNames made once (SNAME) at each place that asks, so a probe is a table lookup and no name is built.
	const String *attr(NodeId p_node, const StringName &p_name) const { return dom.get_attribute(p_node, p_name); }
	// The text of the first key (else the first input) an InputMap action is bound to; empty when there is no such action.
	static String shortcut_of_action(const String &p_action) {
		InputMap *map = InputMap::get_singleton();
		if (p_action.is_empty() || !map || !map->has_action(p_action)) {
			return String();
		}
		const List<Ref<InputEvent>> *events = map->action_get_events(p_action);
		if (!events || events->is_empty()) {
			return String();
		}
		for (const Ref<InputEvent> &ev : *events) {
			if (Object::cast_to<InputEventKey>(ev.ptr())) {
				return ev->as_text();
			}
		}
		return events->front()->get()->as_text();
	}

	String attr_str(NodeId p_node, const StringName &p_name) const {
		const String *s = attr(p_node, p_name);
		return s ? *s : String();
	}
	bool has_attr(NodeId p_node, const StringName &p_name) const { return dom.has_attribute(p_node, p_name); }
	String tag_of(NodeId p_node) const { return String(dom.get(p_node).tag); }
	bool is_element(NodeId p_node) const { return p_node != INVALID_NODE && dom.is_alive(p_node) && dom.get(p_node).type == NODE_ELEMENT; }
	const ComputedStyle *style_of(NodeId p_node) const { return styles.get(dom, p_node); }
	bool aria_true(NodeId p_node, const StringName &p_name) const {
		const String *s = attr(p_node, p_name);
		return s && s->strip_edges().to_lower() == "true";
	}
	String input_type(NodeId p_node) const {
		const String *t = attr(p_node, SNAME("type"));
		return t ? t->strip_edges().to_lower() : String();
	}
	NodeId by_id(const String &p_id) {
		return p_id.is_empty() ? INVALID_NODE : dom.get_element_by_id(StringName(p_id));
	}
	Vector<NodeId> id_refs(NodeId p_node, const StringName &p_name) {
		Vector<NodeId> r;
		const String *s = attr(p_node, p_name);
		if (!s) {
			return r;
		}
		for (const String &part : s->split_spaces()) {
			NodeId t = by_id(part);
			if (t != INVALID_NODE) {
				r.push_back(t);
			}
		}
		return r;
	}
	bool is_block_level(NodeId p_node) const {
		const ComputedStyle *s = style_of(p_node);
		if (s) {
			return s->display != DISPLAY_INLINE && s->display != DISPLAY_CONTENTS && s->display != DISPLAY_INLINE_BLOCK;
		}
		if (styles.engine) {
			ComputedStyle *tmp = memnew(ComputedStyle);
			const bool ok = styles.engine->compute_on_demand(dom, styles, p_node, *tmp);
			const bool block = ok && tmp->display != DISPLAY_INLINE && tmp->display != DISPLAY_CONTENTS && tmp->display != DISPLAY_INLINE_BLOCK;
			memdelete(tmp);
			return block;
		}
		return false;
	}

	// Not rendered: display: none on the element (or an ancestor, which has no style of its own boxes), aria-hidden, inert.
	bool is_hidden(NodeId p_node, bool p_check_visibility = true) const {
		for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
			const ComputedStyle *s = style_of(n);
			if (s && s->display == DISPLAY_NONE) {
				return true;
			}
			if (aria_true(n, SNAME("aria-hidden")) || has_attr(n, SNAME("inert"))) {
				return true;
			}
			if (n == p_node && p_check_visibility && s && s->visibility != VISIBILITY_VISIBLE) {
				return true;
			}
		}
		return false;
	}
	bool own_hidden(NodeId p_node, bool p_allow_on_demand = false) const {
		const ComputedStyle *s = style_of(p_node);
		if (s && s->display == DISPLAY_NONE) {
			return true;
		}
		if (!s && p_allow_on_demand && styles.engine) {
			ComputedStyle *tmp = memnew(ComputedStyle);
			const bool ok = styles.engine->compute_on_demand(dom, styles, p_node, *tmp);
			const bool none = ok && tmp->display == DISPLAY_NONE;
			memdelete(tmp);
			if (none) {
				return true;
			}
		}
		return aria_true(p_node, SNAME("aria-hidden")) || has_attr(p_node, SNAME("inert"));
	}

	Rect2 rect_of(NodeId p_node) const { return view._rect_of(p_node, true); }
	Rect2 text_rect_of(NodeId p_node) const {
		NodeBoxMap::ConstIterator it = layout.node_to_box.find(p_node);
		if (!it) {
			return Rect2();
		}
		const Box &b = layout.boxes[it->value];
		const Vector2 scroll = view._scroll_of_ancestors(it->value);
		Rect2 r = b.border_rect;
		bool first = true;
		for (const TextFragment &f : b.text_fragments) {
			if (f.clamped) {
				continue;
			}
			Rect2 fr = f.rect;
			if (first) {
				r = fr;
				first = false;
			} else {
				r = r.merge(fr);
			}
		}
		r.position -= scroll;
		return r;
	}

	// ---- Role ----
	bool inside_sectioning(NodeId p_node) const {
		for (NodeId n = dom.get(p_node).parent; is_element(n); n = dom.get(n).parent) {
			const String t = tag_of(n);
			if (t == "article" || t == "aside" || t == "main" || t == "nav" || t == "section") {
				return true;
			}
			const String *r = attr(n, SNAME("role"));
			if (r && (r->strip_edges() == "article" || r->strip_edges() == "main" || r->strip_edges() == "navigation" || r->strip_edges() == "complementary" || r->strip_edges() == "region")) {
				return true;
			}
		}
		return false;
	}
	bool has_accessible_label_attr(NodeId p_node) const {
		return !attr_str(p_node, SNAME("aria-label")).strip_edges().is_empty() || has_attr(p_node, SNAME("aria-labelledby")) || !attr_str(p_node, SNAME("title")).strip_edges().is_empty();
	}
	NodeId closest(NodeId p_node, const char *p_tag) const {
		for (NodeId n = dom.get(p_node).parent; is_element(n); n = dom.get(n).parent) {
			if (tag_of(n) == p_tag) {
				return n;
			}
		}
		return INVALID_NODE;
	}

	// The ARIA role an element has: its valid `role` token, else the HTML-AAM implicit role. Empty for generic. "presentation"
	// for an img with empty alt and the like.
	String role_of(NodeId p_node) {
		const String tag = tag_of(p_node);
		const String *r = attr(p_node, SNAME("role"));
		if (r) {
			for (const String &tok : r->strip_edges().to_lower().split_spaces()) {
				if (tok == "presentation" || tok == "none") {
					// Presentational roles are ignored on an element that is focusable or carries a global ARIA state.
					if (view._is_focusable(p_node) || has_attr(p_node, SNAME("aria-label")) || has_attr(p_node, SNAME("aria-labelledby")) || has_attr(p_node, SNAME("aria-live"))) {
						break;
					}
					return "presentation";
				}
				if (tok == "generic") {
					return String();
				}
				if (find_role(tok)) {
					return tok;
				}
			}
		}
		if (tag == "a" || tag == "area") {
			return has_attr(p_node, SNAME("href")) ? "link" : "";
		}
		if (tag == "article") {
			return "article";
		}
		if (tag == "aside") {
			return "complementary";
		}
		if (tag == "audio" || tag == "video") {
			return "";
		}
		if (tag == "button") {
			return "button";
		}
		if (tag == "dialog") {
			return "dialog";
		}
		if (tag == "details") {
			return "group";
		}
		if (tag == "summary") {
			return "button";
		}
		if (tag == "fieldset") {
			return "group";
		}
		if (tag == "figure") {
			return "figure";
		}
		if (tag == "footer") {
			return inside_sectioning(p_node) ? "" : "contentinfo";
		}
		if (tag == "header") {
			return inside_sectioning(p_node) ? "" : "banner";
		}
		if (tag == "form") {
			return has_accessible_label_attr(p_node) ? "form" : "";
		}
		if (tag.length() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6') {
			return "heading";
		}
		if (tag == "hr") {
			return "separator";
		}
		if (tag == "img") {
			const String *alt = attr(p_node, SNAME("alt"));
			if (alt && alt->is_empty() && !has_accessible_label_attr(p_node) && !view._is_focusable(p_node)) {
				return "presentation";
			}
			return "img";
		}
		if (tag == "svg" || tag == "lottie") {
			const String *alt = attr(p_node, SNAME("alt"));
			return has_accessible_label_attr(p_node) || (alt && !alt->strip_edges().is_empty()) ? "img" : "presentation";
		}
		if (tag == "input") {
			const String t = input_type(p_node);
			if (t == "button" || t == "submit" || t == "reset" || t == "image" || t == "color" || t == "file") {
				return "button";
			}
			if (t == "checkbox") {
				return has_attr(p_node, SNAME("switch")) ? "switch" : "checkbox"; // a toggle switch: <input type=checkbox switch>
			}
			if (t == "radio") {
				return "radio";
			}
			if (t == "range") {
				return "slider";
			}
			if (t == "number") {
				return "spinbutton";
			}
			if (t == "hidden") {
				return "presentation";
			}
			if (t == "search") {
				return has_attr(p_node, SNAME("list")) ? "combobox" : "searchbox";
			}
			return has_attr(p_node, SNAME("list")) ? "combobox" : "textbox";
		}
		if (tag == "li") {
			const NodeId p = dom.get(p_node).parent;
			if (is_element(p)) {
				const String pt = tag_of(p);
				if (pt == "ul" || pt == "ol" || pt == "menu") {
					return "listitem";
				}
			}
			return "";
		}
		if (tag == "main") {
			return "main";
		}
		if (tag == "menu" || tag == "ul" || tag == "ol") {
			return "list";
		}
		if (tag == "meter") {
			return "meter";
		}
		if (tag == "nav") {
			return "navigation";
		}
		if (tag == "option") {
			return "option";
		}
		if (tag == "optgroup") {
			return "group";
		}
		if (tag == "output") {
			return "status";
		}
		if (tag == "p") {
			return "paragraph";
		}
		if (tag == "progress") {
			return "progressbar";
		}
		if (tag == "search") {
			return "search";
		}
		if (tag == "section") {
			return has_accessible_label_attr(p_node) ? "region" : "";
		}
		if (tag == "select") {
			return (has_attr(p_node, SNAME("multiple")) || attr_str(p_node, SNAME("size")).to_int() > 1) ? "listbox" : "combobox";
		}
		if (tag == "table") {
			return "table";
		}
		if (tag == "tbody" || tag == "thead" || tag == "tfoot") {
			return "rowgroup";
		}
		if (tag == "tr") {
			return "row";
		}
		if (tag == "td") {
			const NodeId t = closest(p_node, "table");
			if (is_element(t)) {
				const String *tr = attr(t, SNAME("role"));
				if (tr && (tr->strip_edges() == "grid" || tr->strip_edges() == "treegrid")) {
					return "gridcell";
				}
			}
			return "cell";
		}
		if (tag == "th") {
			const String scope = attr_str(p_node, SNAME("scope")).strip_edges().to_lower();
			if (scope == "row" || scope == "rowgroup") {
				return "rowheader";
			}
			if (scope == "col" || scope == "colgroup") {
				return "columnheader";
			}
			const NodeId parent = dom.get(p_node).parent;
			if (is_element(parent) && is_element(dom.get(parent).parent) && tag_of(dom.get(parent).parent) == "thead") {
				return "columnheader";
			}
			// In the first row of a table without a header row it labels a column, else a row.
			if (row_position.has(parent) && row_position[parent] == 1) {
				return "columnheader";
			}
			return "rowheader";
		}
		if (tag == "textarea") {
			return "textbox";
		}
		if (has_attr(p_node, SNAME("contenteditable")) && attr_str(p_node, SNAME("contenteditable")).to_lower() != "false") {
			return "textbox";
		}
		return String();
	}

	// ---- Hidden / disabled / ancestors ----
	bool is_disabled(NodeId p_node) {
		if (dom.get(p_node).state & STATE_DISABLED || has_attr(p_node, SNAME("disabled"))) {
			return true;
		}
		for (NodeId n = p_node; is_element(n); n = dom.get(n).parent) {
			if (aria_true(n, SNAME("aria-disabled"))) {
				return true;
			}
			if (n != p_node && tag_of(n) == "fieldset" && has_attr(n, SNAME("disabled"))) {
				// Controls in the first legend are not disabled by it.
				return true;
			}
		}
		return false;
	}

	// ---- Accessible name ----
	String text_of_node(NodeId p_text) const {
		const String &final_text = view.get_final_text(p_text);
		if (final_text != dom.get(p_text).text) {
			return collapse_whitespace(final_text); // A number on its way: only where it ends is said.
		}
		NodeBoxMap::ConstIterator it = layout.node_to_box.find(p_text);
		if (it && layout.boxes[it->value].node == p_text && !layout.boxes[it->value].text.is_empty()) {
			return layout.boxes[it->value].text;
		}
		return collapse_whitespace(dom.get(p_text).text);
	}

	bool text_visible(NodeId p_text) const {
		const NodeId parent = dom.get(p_text).parent;
		if (!is_element(parent)) {
			return false;
		}
		return !is_hidden(parent, true);
	}

	// The rendered text of ::before / ::after, as the name computation counts generated content.
	String pseudo_text(NodeId p_element, PseudoElement p_which, bool p_allow_hidden = false) const {
		const ComputedStyle *ps = styles.get_pseudo(p_element, p_which);
		if (ps) {
			if (ps->content_none || ps->display == DISPLAY_NONE || ps->visibility != VISIBILITY_VISIBLE) {
				return String();
			}
			return ps->content_text;
		}
		if (p_allow_hidden && styles.engine) {
			const ComputedStyle *own = style_of(p_element);
			if (!own || own->display == DISPLAY_NONE) {
				ComputedStyle *tmp = memnew(ComputedStyle);
				const bool ok = styles.engine->compute_on_demand(dom, styles, p_element, *tmp, p_which);
				String text;
				if (ok && !tmp->content_none && tmp->display != DISPLAY_NONE && tmp->visibility == VISIBILITY_VISIBLE) {
					text = tmp->content_text;
				}
				memdelete(tmp);
				return text;
			}
		}
		return String();
	}

	String embedded_value(NodeId p_node, const String &p_role) {
		const String tag = tag_of(p_node);
		if (p_role == "textbox" || p_role == "searchbox") {
			if (tag == "input" && input_type(p_node) == "password") {
				return String();
			}
			if (tag == "input" || tag == "textarea") {
				return view.forms.get_value(view, p_node);
			}
			return normalise(dom.get_text_content(p_node));
		}
		if (p_role == "combobox" || p_role == "listbox") {
			if (tag == "select") {
				const NodeId o = FormControls::selected_option(dom, p_node);
				return o == INVALID_NODE ? String() : FormControls::option_label(dom, o);
			}
			if (tag == "input") {
				return view.forms.get_value(view, p_node);
			}
			return attr_str(p_node, SNAME("aria-valuetext"));
		}
		if (p_role == "slider" || p_role == "spinbutton" || p_role == "progressbar" || p_role == "meter") {
			const String *vt = attr(p_node, SNAME("aria-valuetext"));
			if (vt && !vt->is_empty()) {
				return *vt;
			}
			if (tag == "input") {
				return view.forms.get_value(view, p_node);
			}
			return attr_str(p_node, SNAME("aria-valuenow"));
		}
		return String();
	}

	String content_name(NodeId p_node, NameCtx &c) {
		String s = pseudo_text(p_node, PSEUDO_ELEMENT_BEFORE, c.hidden_ok);
		for (NodeId ch = dom.get(p_node).first_child; ch != INVALID_NODE; ch = dom.get(ch).next_sibling) {
			const Node &cn = dom.get(ch);
			if (cn.type == NODE_TEXT) {
				if (c.hidden_ok || text_visible(ch)) {
					s += collapse_whitespace(view.get_final_text(ch));
				}
			} else if (cn.type == NODE_ELEMENT) {
				const String part = name_of(ch, false, false, c);
				if (!part.is_empty()) {
					if (is_block_level(ch)) {
						s += " " + part + " ";
					} else {
						s += part;
					}
				}
			}
		}
		s += pseudo_text(p_node, PSEUDO_ELEMENT_AFTER, c.hidden_ok);
		return s;
	}

	String labels_name(NodeId p_node, NameCtx &c) {
		HashMap<NodeId, LocalVector<NodeId>>::ConstIterator it = labels_of.find(p_node);
		String s;
		if (it) {
			for (NodeId label : it->value) {
				const String part = normalise(content_name(label, c));
				if (!part.is_empty()) {
					s += (s.is_empty() ? "" : " ") + part;
				}
			}
		}
		return s;
	}

	// The text alternative of an element (accname 1.2 section 4.3.2). p_root: it is the element the name is for, not a part of
	// another element's name. p_ref: a node aria-labelledby points at. Returns the whitespace-collapsed text of its parts.
	String name_of(NodeId p_node, bool p_root, bool p_ref, NameCtx &c, bool *r_from_title = nullptr) {
		if (c.visited.has(p_node)) {
			return String();
		}
		c.visited.insert(p_node);
		struct Pop {
			NameCtx &c;
			NodeId n = INVALID_NODE;
			~Pop() { c.visited.erase(n); }
		} pop{ c, p_node };

		const bool was_hidden_ok = c.hidden_ok;
		// 2A: hidden nodes contribute nothing unless an aria-labelledby points straight at them.
		if (p_ref) {
			c.hidden_ok = true;
		}
		struct Restore {
			NameCtx &c;
			bool v;
			~Restore() { c.hidden_ok = v; }
		} restore{ c, was_hidden_ok };
		if (c.hidden_ok) {
			if (own_hidden(p_node, true) && !p_ref) {
				return String();
			}
		} else if (is_hidden(p_node, true)) {
			return String();
		}

		const String tag = tag_of(p_node);
		const String role = role_of(p_node);
		// 2B: aria-labelledby.
		if (!c.in_labelledby && has_attr(p_node, SNAME("aria-labelledby"))) {
			NameCtx sub;
			sub.in_labelledby = true;
			String s;
			for (NodeId ref : id_refs(p_node, SNAME("aria-labelledby"))) {
				sub.visited.clear();
				sub.hidden_ok = false;
				const String part = normalise(name_of(ref, false, true, sub));
				if (!part.is_empty()) {
					s += (s.is_empty() ? "" : " ") + part;
				}
			}
			if (!s.is_empty()) {
				return s;
			}
		}
		// 2E (before 2C for embedded controls): a control inside another's label contributes its value.
		const bool embedded = !p_root && (role == "textbox" || role == "searchbox" || role == "combobox" || role == "listbox" || role == "slider" || role == "spinbutton");
		// 2C: aria-label.
		const String aria_label = attr_str(p_node, SNAME("aria-label")).strip_edges();
		if (!aria_label.is_empty() && !embedded) {
			return aria_label;
		}
		if (embedded) {
			const String v = embedded_value(p_node, role);
			if (!v.is_empty()) {
				return v;
			}
		}
		// 2D: the host language's own text alternative.
		if (tag == "img" || tag == "lottie" || (tag == "input" && input_type(p_node) == "image") || tag == "area") {
			const String *alt = attr(p_node, SNAME("alt"));
			if (alt && !alt->strip_edges().is_empty()) {
				return alt->strip_edges();
			}
			if (tag == "input") {
				const String v = attr_str(p_node, SNAME("value")).strip_edges();
				return v.is_empty() ? String("Submit") : v;
			}
		} else if (tag == "input") {
			const String type = input_type(p_node);
			if (type == "button" || type == "submit" || type == "reset") {
				const String lab = labels_name(p_node, c);
				if (!lab.is_empty()) {
					return lab;
				}
				const String v = attr_str(p_node, SNAME("value")).strip_edges();
				if (!v.is_empty()) {
					return v;
				}
				if (type == "submit") {
					return "Submit";
				}
				if (type == "reset") {
					return "Reset";
				}
			} else {
				const String lab = labels_name(p_node, c);
				if (!lab.is_empty()) {
					return lab;
				}
			}
		} else if (tag == "textarea" || tag == "select" || tag == "meter" || tag == "progress" || tag == "output" || tag == "button") {
			const String lab = labels_name(p_node, c);
			if (!lab.is_empty()) {
				return lab;
			}
		} else if (tag == "fieldset") {
			for (NodeId ch = dom.get(p_node).first_child; ch != INVALID_NODE; ch = dom.get(ch).next_sibling) {
				if (is_element(ch) && tag_of(ch) == "legend") {
					const String part = normalise(content_name(ch, c));
					if (!part.is_empty()) {
						return part;
					}
					break;
				}
			}
		} else if (tag == "table" || tag == "figure") {
			const char *want = tag == "table" ? "caption" : "figcaption";
			for (NodeId ch = dom.get(p_node).first_child; ch != INVALID_NODE; ch = dom.get(ch).next_sibling) {
				if (is_element(ch) && tag_of(ch) == want) {
					const String part = normalise(content_name(ch, c));
					if (!part.is_empty()) {
						return part;
					}
					break;
				}
			}
		} else if (tag == "option" || tag == "optgroup") {
			const String lab = attr_str(p_node, SNAME("label")).strip_edges();
			if (!lab.is_empty()) {
				return lab;
			}
		} else if (tag == "svg") {
			for (NodeId ch = dom.get(p_node).first_child; ch != INVALID_NODE; ch = dom.get(ch).next_sibling) {
				if (is_element(ch) && tag_of(ch) == "title") {
					const String part = normalise(dom.get_text_content(ch));
					if (!part.is_empty()) {
						return part;
					}
				}
			}
		}
		// 2F: name from content.
		const RoleInfo *info = find_role(role);
		const bool from_content = !p_root || c.in_labelledby || (info && info->name_from_content) || tag == "summary";
		if (from_content && !(tag == "input" || tag == "textarea" || tag == "select" || tag == "img" || tag == "meter" || tag == "progress")) {
			const String s = normalise(content_name(p_node, c));
			if (!s.is_empty()) {
				return s;
			}
		}
		// 2I: the tooltip attribute.
		const String title = attr_str(p_node, SNAME("title")).strip_edges();
		if (!title.is_empty()) {
			if (r_from_title) {
				*r_from_title = true;
			}
			return title;
		}
		// Placeholder is the last resort of a text control.
		if ((tag == "input" || tag == "textarea") && role != "button") {
			const String ph = attr_str(p_node, SNAME("placeholder")).strip_edges();
			if (!ph.is_empty()) {
				return ph;
			}
		}
		return String();
	}

	String description_of(NodeId p_node, bool p_title_used) {
		if (has_attr(p_node, SNAME("aria-describedby"))) {
			NameCtx sub;
			sub.in_labelledby = true;
			String s;
			for (NodeId ref : id_refs(p_node, SNAME("aria-describedby"))) {
				sub.visited.clear();
				sub.hidden_ok = false;
				const String part = normalise(name_of(ref, false, true, sub));
				if (!part.is_empty()) {
					s += (s.is_empty() ? "" : " ") + part;
				}
			}
			if (!s.is_empty()) {
				return s;
			}
		}
		const String d = attr_str(p_node, SNAME("aria-description")).strip_edges();
		if (!d.is_empty()) {
			return d;
		}
		if (!p_title_used) {
			return attr_str(p_node, SNAME("title")).strip_edges();
		}
		return String();
	}

	// ---- Pre-scans ----
	void collect_labels() {
		for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
			if (!is_element(n) || tag_of(n) != "label") {
				continue;
			}
			NodeId target = INVALID_NODE;
			const String *f = attr(n, SNAME("for"));
			if (f) {
				const NodeId t = by_id(*f);
				if (t != INVALID_NODE && FormControls::is_labelable(dom, t)) {
					target = t;
				}
			} else {
				for (NodeId d = dom.next_in_tree_order(n, n); d != INVALID_NODE; d = dom.next_in_tree_order(d, n)) {
					if (is_element(d) && FormControls::is_labelable(dom, d)) {
						target = d;
						break;
					}
				}
			}
			if (target != INVALID_NODE) {
				labels_of[target].push_back(n);
			}
		}
	}

	void scan_table(NodeId p_table) {
		// Rows in document order (header, body, footer groups in source order), not those of nested tables.
		int row = 0, cols = 0;
		LocalVector<int> pending_rowspan; // remaining rows each column is occupied by an earlier cell
		LocalVector<NodeId> rows;
		// Row groups are direct children of the table.
		for (NodeId g = dom.get(p_table).first_child; g != INVALID_NODE; g = dom.get(g).next_sibling) {
			if (!is_element(g)) {
				continue;
			}
			const String gt = tag_of(g);
			if (gt == "tr") {
				rows.push_back(g);
			} else if (gt == "thead" || gt == "tbody" || gt == "tfoot") {
				for (NodeId r = dom.get(g).first_child; r != INVALID_NODE; r = dom.get(r).next_sibling) {
					if (is_element(r) && tag_of(r) == "tr") {
						rows.push_back(r);
					}
				}
			}
		}
		for (NodeId r : rows) {
			row++;
			row_position[r] = row;
			int col = 0;
			for (NodeId c = dom.get(r).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
				if (!is_element(c)) {
					continue;
				}
				const String ct = tag_of(c);
				if (ct != "td" && ct != "th") {
					continue;
				}
				while ((int)pending_rowspan.size() > col && pending_rowspan[col] > 0) {
					col++;
				}
				const int cs = MAX(1, attr_str(c, SNAME("colspan")).to_int());
				const int rs = MAX(1, attr_str(c, SNAME("rowspan")).to_int());
				cell_position[c] = Vector2i(row, col + 1);
				cell_span[c] = Vector2i(rs, cs);
				while ((int)pending_rowspan.size() < col + cs) {
					pending_rowspan.push_back(0);
				}
				for (int k = 0; k < cs; k++) {
					pending_rowspan[col + k] = rs;
				}
				col += cs;
			}
			cols = MAX(cols, col);
			for (uint32_t k = 0; k < pending_rowspan.size(); k++) {
				if (pending_rowspan[k] > 0) {
					pending_rowspan[k]--;
				}
			}
		}
		const String *rc = attr(p_table, SNAME("aria-rowcount"));
		const String *cc = attr(p_table, SNAME("aria-colcount"));
		table_size[p_table] = Vector2i(rc ? rc->to_int() : row, cc ? cc->to_int() : cols);
	}

	// Whether an element ends up as a node that can take children: the same tests as walk() makes before it adds a node.
	bool owner_exposed(NodeId e) {
		if (!is_element(e) || is_hidden(e, true)) {
			return false;
		}
		const String tag = tag_of(e);
		if (skipped_tag(tag) || tag == "svg" || tag == "canvas" || tag == "select" || tag == "input" || tag == "textarea" || tag == "img" || tag == "progress" || tag == "meter") {
			return false;
		}
		const String role = role_of(e);
		return role != "presentation" && !(role.is_empty() && !keep_generic(e)) && !children_presentational(role);
	}

	// aria-owns: the elements an owner names become its children, after its own (HTML-AAM does not say, ARIA 1.2 does, and Chrome
	// 159 reparents them the same way). An element has one owner (the first that names it), never owns itself or one of its
	// ancestors, and an owner that is not exposed owns nothing.
	void scan_owns(NodeId p_owner) {
		if (!has_attr(p_owner, SNAME("aria-owns")) || !owner_exposed(p_owner)) {
			return;
		}
		for (NodeId t : id_refs(p_owner, SNAME("aria-owns"))) {
			if (t == p_owner || owner_of.has(t) || !is_element(t)) {
				continue;
			}
			bool cycle = false;
			NodeId x = p_owner;
			for (int guard = 0; x != INVALID_NODE && guard < 4096; guard++) {
				if (x == t) {
					cycle = true;
					break;
				}
				HashMap<NodeId, NodeId>::ConstIterator o = owner_of.find(x);
				x = o ? o->value : dom.get(x).parent;
			}
			if (cycle) {
				continue;
			}
			owner_of[t] = p_owner;
			owned_list[p_owner].push_back(t);
		}
	}

	void prescan() {
		owner_of.clear();
		owned_list.clear();
		collect_labels();
		for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
			if (!is_element(n)) {
				continue;
			}
			const String t = tag_of(n);
			scan_owns(n);
			if (t == "table") {
				scan_table(n);
			} else if (t == "ul" || t == "ol" || t == "menu") {
				int count = 0;
				for (NodeId c = dom.get(n).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
					if (is_element(c) && tag_of(c) == "li" && !own_hidden(c)) {
						count++;
					}
				}
				int idx = 0;
				for (NodeId c = dom.get(n).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
					if (is_element(c) && tag_of(c) == "li" && !own_hidden(c)) {
						list_info[c] = Vector2i(++idx, count);
					}
				}
			}
		}
	}

	// ---- Building ----
	int add_node(A11yNode &p_node, int p_parent) {
		const int idx = out.nodes.size();
		p_node.parent = p_parent;
		if (p_parent >= 0) {
			p_node.child_index = out.nodes[p_parent].children.size();
			out.nodes.write[p_parent].children.push_back(idx);
		}
		out.nodes.push_back(p_node);
		if (p_node.node != INVALID_NODE && !p_node.is_pseudo) {
			out.index[p_node.node] = idx;
		}
		out.key_index[p_node.key()] = idx;
		return idx;
	}

	void fill_common(A11yNode &n, NodeId e, const String &role, bool title_used) {
		n.node = e;
		n.generation = dom.get(e).generation;
		n.aria_role = StringName(role);
		const RoleInfo *info = find_role(role);
		n.role = info ? info->role : AccessibilityServerEnums::ROLE_CONTAINER;
		const String tag = tag_of(e);

		NameCtx c;
		bool from_title = false;
		n.name = name_of(e, true, false, c, &from_title);
		title_used = from_title;
		n.description = description_of(e, title_used);
		n.tooltip = title_used ? String() : attr_str(e, SNAME("title")).strip_edges();
		if (n.tooltip == n.description) {
			n.tooltip = String();
		}
		n.language = attr_str(e, SNAME("lang")).strip_edges();
		n.shortcut = attr_str(e, SNAME("aria-keyshortcuts"));
		if (n.shortcut.is_empty()) {
			// accesskey="k" is pressed as Alt+K (Ctrl+Alt+K on macOS), data-shortcut="action" as the keys the action is bound to.
			const Vector<String> access = attr_str(e, SNAME("accesskey")).split_spaces();
			if (!access.is_empty() && access[0].length() == 1) {
#ifdef MACOS_ENABLED
				n.shortcut = "Control+Alt+" + access[0].to_upper();
#else
				n.shortcut = "Alt+" + access[0].to_upper();
#endif
			}
		}
		if (n.shortcut.is_empty()) {
			n.shortcut = shortcut_of_action(attr_str(e, SNAME("data-shortcut")).strip_edges());
		}
		n.role_description = attr_str(e, SNAME("aria-roledescription")).strip_edges();
		if (tag == "a" || tag == "area") {
			n.url = attr_str(e, SNAME("href"));
		}
		if (tag == "input" || tag == "textarea") {
			n.placeholder = attr_str(e, SNAME("placeholder"));
		}
		n.focusable = view._is_focusable(e);
		n.disabled = is_disabled(e);
		n.readonly = has_attr(e, SNAME("readonly")) || aria_true(e, SNAME("aria-readonly"));
		n.required = has_attr(e, SNAME("required")) || aria_true(e, SNAME("aria-required"));
		const String inv = attr_str(e, SNAME("aria-invalid")).strip_edges().to_lower();
		n.invalid = inv == "true" || inv == "grammar" || inv == "spelling";
		n.busy = aria_true(e, SNAME("aria-busy"));
		n.modal = aria_true(e, SNAME("aria-modal"));
		n.multiselectable = aria_true(e, SNAME("aria-multiselectable")) || (tag == "select" && has_attr(e, SNAME("multiple")));
		n.bounds = rect_of(e);
		const ComputedStyle *st = style_of(e);
		n.clips_children = st && (st->overflow_x != OVERFLOW_VISIBLE || st->overflow_y != OVERFLOW_VISIBLE);

		// Heading level.
		if (role == "heading") {
			int lvl = 2;
			if (tag.length() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6') {
				lvl = tag[1] - '0';
			}
			const String *al = attr(e, SNAME("aria-level"));
			if (al && al->strip_edges().is_valid_int()) {
				lvl = CLAMP(al->strip_edges().to_int(), 1, 9);
			} else if (!(tag.length() == 2 && tag[0] == 'h')) {
				lvl = 2;
			}
			n.level = lvl;
		} else if (role == "treeitem" || role == "listitem" || role == "row") {
			// A tree's rows (role=row in a treegrid, role=treeitem in a tree) tell how deep they are (task 635).
			const String *al = attr(e, SNAME("aria-level"));
			if (al && al->strip_edges().is_valid_int()) {
				n.level = al->strip_edges().to_int();
			}
		}

		// Checked, pressed, expanded, selected.
		const String aria_checked = attr_str(e, SNAME("aria-checked")).strip_edges().to_lower();
		const String aria_pressed = attr_str(e, SNAME("aria-pressed")).strip_edges().to_lower();
		if (tag == "input" && (input_type(e) == "checkbox" || input_type(e) == "radio")) {
			if (input_type(e) == "checkbox" && has_attr(e, SNAME("indeterminate"))) {
				n.checked = 2;
			} else {
				n.checked = view.forms.get_checked(view, e) ? 1 : 0;
			}
		} else if (role == "checkbox" || role == "radio" || role == "switch" || role == "menuitemcheckbox" || role == "menuitemradio") {
			n.checked = aria_checked == "true" ? 1 : (aria_checked == "mixed" ? 2 : 0);
		} else if (role == "button" && !aria_pressed.is_empty() && aria_pressed != "undefined") {
			n.checked = aria_pressed == "true" ? 1 : (aria_pressed == "mixed" ? 2 : 0);
		}
		const String aria_expanded = attr_str(e, SNAME("aria-expanded")).strip_edges().to_lower();
		if (aria_expanded == "true") {
			n.expanded = 1;
		} else if (aria_expanded == "false") {
			n.expanded = 0;
		}
		if (tag == "summary") {
			const NodeId d = dom.get(e).parent;
			if (is_element(d) && tag_of(d) == "details") {
				n.expanded = has_attr(d, SNAME("open")) ? 1 : 0;
			}
		}
		const String aria_selected = attr_str(e, SNAME("aria-selected")).strip_edges().to_lower();
		if (aria_selected == "true") {
			n.selected = 1;
		} else if (aria_selected == "false") {
			n.selected = 0;
		}
		if (tag == "option") {
			const NodeId sel = closest(e, "select");
			n.selected = (sel != INVALID_NODE && FormControls::selected_option(dom, sel) == e) ? 1 : (has_attr(e, SNAME("selected")) ? 1 : 0);
		}
		// Popups.
		const String haspopup = attr_str(e, SNAME("aria-haspopup")).strip_edges().to_lower();
		if (haspopup == "true" || haspopup == "menu") {
			n.popup = AccessibilityServerEnums::POPUP_MENU;
		} else if (haspopup == "listbox") {
			n.popup = AccessibilityServerEnums::POPUP_LIST;
		} else if (haspopup == "tree") {
			n.popup = AccessibilityServerEnums::POPUP_TREE;
		} else if (haspopup == "dialog") {
			n.popup = AccessibilityServerEnums::POPUP_DIALOG;
		} else if (tag == "select" && role == "combobox") {
			n.popup = AccessibilityServerEnums::POPUP_LIST;
		}

		// Values and ranges.
		if (role == "textbox" || role == "searchbox") {
			if (!(tag == "input" && input_type(e) == "password")) {
				n.value = embedded_value(e, role);
			}
			if (tag == "textarea" || (tag != "input" && role == "textbox")) {
				n.role = AccessibilityServerEnums::ROLE_MULTILINE_TEXT_FIELD;
			}
			if (tag == "input" && input_type(e) == "password") {
				n.role = AccessibilityServerEnums::ROLE_PASSWORD_FIELD;
			}
			FormControls::TextAccess access;
			if ((tag == "input" || tag == "textarea") && view.forms.get_text_access(dom, e, access)) {
				n.text_laid_out = true;
				n.text_signature = access.signature;
				// Every field has one (a text interface needs a selection to exist), the focused one is the one that moves.
				n.text_caret = access.caret;
				n.text_anchor = access.anchor;
			}
		} else if (role == "combobox" || role == "listbox") {
			n.value = embedded_value(e, role);
		}
		if (role == "slider" || role == "spinbutton" || role == "progressbar" || role == "meter" || role == "scrollbar") {
			n.has_range = true;
			n.range_min = 0;
			n.range_max = 100;
			n.range_step = 0;
			bool native_value_set = false;
			if (tag == "input" && (input_type(e) == "range" || input_type(e) == "number")) {
				const String t = input_type(e);
				if (t == "range") {
					n.range_min = has_attr(e, SNAME("min")) ? attr_str(e, SNAME("min")).to_float() : 0.0;
					n.range_max = has_attr(e, SNAME("max")) ? attr_str(e, SNAME("max")).to_float() : 100.0;
					n.range_step = has_attr(e, SNAME("step")) && attr_str(e, SNAME("step")).to_float() > 0 ? attr_str(e, SNAME("step")).to_float() : 1.0;
				} else {
					n.range_min = has_attr(e, SNAME("min")) ? attr_str(e, SNAME("min")).to_float() : -Math::INF;
					n.range_max = has_attr(e, SNAME("max")) ? attr_str(e, SNAME("max")).to_float() : Math::INF;
					n.range_step = has_attr(e, SNAME("step")) && attr_str(e, SNAME("step")).to_float() > 0 ? attr_str(e, SNAME("step")).to_float() : 1.0;
				}
				const String v = view.forms.get_value(view, e);
				n.range_value = v.to_float();
				n.value = v;
				native_value_set = true;
			} else if (tag == "progress") {
				n.range_min = 0;
				n.range_max = has_attr(e, SNAME("max")) && attr_str(e, SNAME("max")).to_float() > 0 ? attr_str(e, SNAME("max")).to_float() : 1.0;
				n.range_has_value = has_attr(e, SNAME("value"));
				n.range_value = attr_str(e, SNAME("value")).to_float();
				native_value_set = true;
			} else if (tag == "meter") {
				n.range_min = has_attr(e, SNAME("min")) ? attr_str(e, SNAME("min")).to_float() : 0.0;
				n.range_max = has_attr(e, SNAME("max")) ? attr_str(e, SNAME("max")).to_float() : 1.0;
				n.range_value = attr_str(e, SNAME("value")).to_float();
				native_value_set = true;
			}
			if (!native_value_set) {
				if (has_attr(e, SNAME("aria-valuemin"))) {
					n.range_min = attr_str(e, SNAME("aria-valuemin")).to_float();
				}
				if (has_attr(e, SNAME("aria-valuemax"))) {
					n.range_max = attr_str(e, SNAME("aria-valuemax")).to_float();
				}
				n.range_has_value = has_attr(e, SNAME("aria-valuenow"));
				n.range_value = attr_str(e, SNAME("aria-valuenow")).to_float();
				n.value = attr_str(e, SNAME("aria-valuetext"));
			} else if (n.value.is_empty()) {
				n.value = attr_str(e, SNAME("aria-valuetext"));
			}
			if (tag == "input" && input_type(e) == "number") {
				n.role = AccessibilityServerEnums::ROLE_SPIN_BUTTON;
			}
		}

		// aria-current: any non-empty value but "false" says something is current; the unknown ones are "true" (ARIA 1.2).
		{
			const String cur = attr_str(e, SNAME("aria-current")).strip_edges().to_lower();
			if (!cur.is_empty() && cur != "false") {
				static const char *const kinds[] = { "true", "page", "step", "location", "date", "time" };
				n.current = 0; // anything else is "true"
				for (int k = 1; k < 6; k++) {
					if (cur == kinds[k]) {
						n.current = k;
					}
				}
			}
		}
		// aria-orientation, as Chrome 159 exposes it: only the roles that have one, each with its own default when the attribute is
		// missing or not "horizontal" or "vertical".
		{
			static const char *const vertical_default[] = { "listbox", "menu", "scrollbar", "tree" };
			static const char *const horizontal_default[] = { "menubar", "slider", "separator", "tablist", "toolbar" };
			int8_t def = -1;
			for (const char *r : vertical_default) {
				if (role == r) {
					def = 1;
				}
			}
			for (const char *r : horizontal_default) {
				if (role == r) {
					def = 0;
				}
			}
			if (def >= 0) {
				const String o = attr_str(e, SNAME("aria-orientation")).strip_edges().to_lower();
				n.orientation = o == "horizontal" ? 0 : (o == "vertical" ? 1 : def);
			}
		}

		// Live regions.
		const String live = attr_str(e, SNAME("aria-live")).strip_edges().to_lower();
		if (live == "polite") {
			n.live = 1;
		} else if (live == "assertive") {
			n.live = 2;
		} else if (live.is_empty()) {
			if (role == "alert") {
				n.live = 2;
			} else if (role == "status" || role == "log" || tag == "output") {
				n.live = 1;
			}
		}
		n.live_atomic = aria_true(e, SNAME("aria-atomic")) || role == "alert" || role == "status";

		// Table and list structure.
		if (role == "table" || role == "grid" || role == "treegrid") {
			HashMap<NodeId, Vector2i>::ConstIterator it = table_size.find(e);
			if (it) {
				n.table_rows = it->value.x;
				n.table_columns = it->value.y;
			} else {
				// A grid made of divs (a tree with columns, which is a bind:virtual list: only the rows in view are built) says its size itself.
				const String *rc = attr(e, SNAME("aria-rowcount"));
				const String *cc = attr(e, SNAME("aria-colcount"));
				if (rc && rc->strip_edges().is_valid_int()) {
					n.table_rows = rc->strip_edges().to_int();
				}
				if (cc && cc->strip_edges().is_valid_int()) {
					n.table_columns = cc->strip_edges().to_int();
				}
			}
		}
		if (role == "row") {
			HashMap<NodeId, int>::ConstIterator it = row_position.find(e);
			if (it) {
				n.row_index = it->value;
			} else {
				const String *ri = attr(e, SNAME("aria-rowindex"));
				if (ri && ri->strip_edges().is_valid_int()) {
					n.row_index = ri->strip_edges().to_int();
				}
			}
		}
		if (role == "cell" || role == "gridcell" || role == "columnheader" || role == "rowheader") {
			HashMap<NodeId, Vector2i>::ConstIterator it = cell_position.find(e);
			if (it) {
				n.row_index = it->value.x;
				n.column_index = it->value.y;
				n.row_span = cell_span[e].x;
				n.column_span = cell_span[e].y;
			} else {
				const String *ci = attr(e, SNAME("aria-colindex"));
				if (ci && ci->strip_edges().is_valid_int()) {
					n.column_index = ci->strip_edges().to_int();
				}
			}
		}
		if (role == "treeitem" || role == "row") {
			// The place among the siblings, for a tree whose rows are not all built.
			const String *ps = attr(e, SNAME("aria-posinset"));
			const String *ss = attr(e, SNAME("aria-setsize"));
			if (ps && ps->strip_edges().is_valid_int()) {
				n.list_index = ps->strip_edges().to_int();
			}
			if (ss && ss->strip_edges().is_valid_int()) {
				n.list_count = ss->strip_edges().to_int();
			}
		}
		if (role == "listitem" || role == "option") {
			HashMap<NodeId, Vector2i>::ConstIterator it = list_info.find(e);
			if (it && role == "listitem") {
				n.list_index = it->value.x;
			}
			// A row of a bind:virtual list: the position and size of the whole list, not of the rows built (task 631).
			int position = 0, size = 0;
			if (view.bindings.get_virtual_position(e, position, size)) {
				n.list_index = position;
			}
		}
		if (role == "list") {
			int count = 0;
			if (!view.bindings.get_virtual_count(view, e, count)) {
				count = 0;
				for (NodeId child = dom.get(e).first_child; child != INVALID_NODE; child = dom.get(child).next_sibling) {
					if (is_element(child) && (tag_of(child) == "li" || attr_str(child, SNAME("role")) == "listitem") && !own_hidden(child)) {
						count++;
					}
				}
			}
			n.list_count = count;
		} else if (role == "listbox") {
			int count = 0;
			if (view.bindings.get_virtual_count(view, e, count)) {
				n.list_count = count;
			}
		}

		// Relations.
		n.labelled_by = id_refs(e, SNAME("aria-labelledby"));
		if (n.labelled_by.is_empty() && labels_of.has(e)) {
			for (NodeId l : labels_of[e]) {
				n.labelled_by.push_back(l);
			}
		}
		n.described_by = id_refs(e, SNAME("aria-describedby"));
		n.controls = id_refs(e, SNAME("aria-controls"));
		n.flow_to = id_refs(e, SNAME("aria-flowto"));
		const Vector<NodeId> err = id_refs(e, SNAME("aria-errormessage"));
		if (!err.is_empty() && n.invalid) {
			n.error_message = err[0];
		}
		const Vector<NodeId> ad = id_refs(e, SNAME("aria-activedescendant"));
		if (!ad.is_empty()) {
			n.active_descendant = ad[0];
		}

		compute_actions(n, e, role);
	}

	bool has_click_handler(NodeId e) const {
		if (has_attr(e, SNAME("onclick")) || has_attr(e, SNAME("on:click"))) {
			return true;
		}
		HashMap<NodeId, Vector<HtmlView::Listener>>::ConstIterator it = view.listeners.find(e);
		if (it) {
			for (const HtmlView::Listener &l : it->value) {
				if (l.type == SNAME("click")) {
					return true;
				}
			}
		}
		return false;
	}

	void compute_actions(A11yNode &n, NodeId e, const String &role) {
		namespace AS = AccessibilityServerEnums;
		uint32_t a = 0;
		auto add = [&a](int p_action) { a |= 1u << (uint32_t)p_action; };
		const String tag = tag_of(e);
		add(AS::ACTION_SCROLL_INTO_VIEW);
		if (n.focusable && !n.disabled) {
			add(AS::ACTION_FOCUS);
			add(AS::ACTION_BLUR);
		}
		if (!n.disabled) {
			static const char *const clickable[] = { "button", "link", "checkbox", "radio", "switch", "tab", "menuitem", "menuitemcheckbox", "menuitemradio", "option", "treeitem", "summary", nullptr };
			bool click = tag == "summary" || has_click_handler(e);
			for (int i = 0; clickable[i] && !click; i++) {
				click = role == clickable[i];
			}
			if (tag == "select" || tag == "input" || tag == "textarea") {
				click = click || role == "combobox";
			}
			if (click) {
				add(AS::ACTION_CLICK);
			}
			if (role == "slider" || role == "spinbutton" || role == "scrollbar") {
				add(AS::ACTION_INCREMENT);
				add(AS::ACTION_DECREMENT);
			}
			if (n.expanded >= 0) {
				add(AS::ACTION_EXPAND);
				add(AS::ACTION_COLLAPSE);
			}
			if ((role == "textbox" || role == "searchbox") && !n.readonly) {
				add(AS::ACTION_SET_VALUE);
			}
		}
		NodeBoxMap::ConstIterator it = layout.node_to_box.find(e);
		if (it) {
			const Vector2 max_scroll = view._max_scroll(it->value);
			const ComputedStyle *st = style_of(e);
			if (st && st->is_scroll_container()) {
				if (max_scroll.y > 0) {
					add(AS::ACTION_SCROLL_UP);
					add(AS::ACTION_SCROLL_DOWN);
				}
				if (max_scroll.x > 0) {
					add(AS::ACTION_SCROLL_LEFT);
					add(AS::ACTION_SCROLL_RIGHT);
				}
			}
		}
		n.actions = a;
	}

	bool children_presentational(const String &role) const {
		const RoleInfo *info = find_role(role);
		return info && info->children_presentational;
	}

	static bool skipped_tag(const String &t) {
		return t == "head" || t == "script" || t == "style" || t == "link" || t == "meta" || t == "title" || t == "template" || t == "noscript" || t == "datalist" || t == "base" || t == "param" || t == "source" || t == "track" || t == "colgroup" || t == "col";
	}

	// Whether a generic element (no role) is kept as a node: it names itself, is focusable, or is a live region.
	bool keep_generic(NodeId e) const {
		return has_click_handler(e) || has_attr(e, SNAME("aria-label")) || has_attr(e, SNAME("aria-labelledby")) || has_attr(e, SNAME("aria-live")) || has_attr(e, SNAME("aria-owns")) || has_attr(e, SNAME("aria-describedby")) || has_attr(e, SNAME("title")) || view._is_focusable(e) || has_attr(e, SNAME("accesskey")) || has_attr(e, SNAME("data-shortcut")) || has_attr(e, SNAME("aria-roledescription")) || has_attr(e, SNAME("tabindex"));
	}

	void walk_children(NodeId p_node, int p_parent) {
		for (NodeId c = dom.get(p_node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			walk(c, p_parent);
		}
	}

	void add_text(NodeId p_text, int p_parent) {
		if (!text_visible(p_text)) {
			return;
		}
		const String s = normalise(text_of_node(p_text));
		if (s.is_empty()) {
			return;
		}
		A11yNode n;
		n.node = p_text;
		n.generation = dom.get(p_text).generation;
		n.is_text = true;
		n.aria_role = SNAME("text");
		n.role = AccessibilityServerEnums::ROLE_STATIC_TEXT;
		n.name = s;
		n.bounds = text_rect_of(p_text);
		const NodeId parent = dom.get(p_text).parent;
		if (n.bounds.size == Vector2() && is_element(parent)) {
			n.bounds = rect_of(parent);
		}
		add_node(n, p_parent);
	}

	// A list item's marker, as Chrome 159's tree has it: a "ListMarker" node ahead of the item's content, named with the marker's text ("1. ",
	// "\u2022 "). Where the counter style's speak-as says how to say it (bullets, numbers, words, spell-out, another style: not auto), the name
	// is that spoken form instead, which Chrome does not do (it ignores the descriptor). An image marker is named with two spaces, as in Chrome.
	void add_marker(NodeId p_item, int p_parent) {
		const ComputedStyle *st = style_of(p_item);
		if (!st || st->display != DISPLAY_LIST_ITEM) {
			return;
		}
		NodeBoxMap::ConstIterator it = layout.node_to_box.find(p_item);
		if (!it) {
			return;
		}
		BoxId holder = INVALID_BOX;
		for (BoxId c = layout.boxes[it->value].first_child; c != INVALID_BOX; c = layout.boxes[c].next_sibling) {
			if (layout.boxes[c].pseudo == PSEUDO_ELEMENT_MARKER && layout.boxes[c].node == p_item) {
				holder = c;
				break;
			}
		}
		if (holder == INVALID_BOX) {
			return;
		}
		if (layout.boxes[holder].rare().marker_announce.is_empty()) {
			return; // a ::marker with content of its own, or none
		}
		A11yNode n;
		n.node = p_item;
		n.generation = dom.get(p_item).generation;
		n.is_pseudo = true;
		n.is_marker = true;
		n.aria_role = SNAME("listmarker");
		n.role = AccessibilityServerEnums::ROLE_LIST_MARKER; // named, not valued: the server's marker role (AccessKit's ListMarker) reads its name
		n.name = layout.boxes[holder].rare().marker_announce;
		Rect2 r = layout.boxes[holder].border_rect;
		r.position -= view._scroll_of_ancestors(holder);
		n.bounds = r.size == Vector2() ? rect_of(p_item) : r;
		add_node(n, p_parent);
	}

	void add_pseudo(NodeId p_element, PseudoElement p_which, int p_parent) {
		const String s = normalise(pseudo_text(p_element, p_which));
		if (s.is_empty()) {
			return;
		}
		A11yNode n;
		n.node = p_element;
		n.generation = dom.get(p_element).generation;
		n.is_pseudo = true;
		n.pseudo_before = p_which == PSEUDO_ELEMENT_BEFORE;
		n.aria_role = StringName(p_which == PSEUDO_ELEMENT_BEFORE ? "text-before" : "text-after");
		n.role = AccessibilityServerEnums::ROLE_STATIC_TEXT;
		n.name = s;
		n.bounds = rect_of(p_element);
		add_node(n, p_parent);
	}

	void walk(NodeId p_node, int p_parent, bool p_as_owned = false) {
		const Node &dn = dom.get(p_node);
		if (dn.type == NODE_TEXT) {
			add_text(p_node, p_parent);
			return;
		}
		if (dn.type != NODE_ELEMENT) {
			return;
		}
		const String tag = tag_of(p_node);
		if (skipped_tag(tag)) {
			return;
		}
		if (own_hidden(p_node)) {
			return;
		}
		if (!p_as_owned) {
			HashMap<NodeId, NodeId>::ConstIterator owner = owner_of.find(p_node);
			if (owner && owner_exposed(owner->value)) {
				return; // it is a child of its owner, which adds it
			}
		}
		const ComputedStyle *st = style_of(p_node);
		const bool visible = !st || st->visibility == VISIBILITY_VISIBLE;
		const String role = role_of(p_node);
		const bool presentational = role == "presentation";
		if (!visible) {
			walk_children(p_node, p_parent); // a visible descendant of a hidden element is still exposed
			return;
		}
		if (tag == "svg" || tag == "canvas") {
			if (role == "img") {
				A11yNode n;
				fill_common(n, p_node, role, false);
				add_node(n, p_parent);
			}
			return;
		}
		if (presentational || (role.is_empty() && !keep_generic(p_node))) {
			add_marker(p_node, p_parent);
			add_pseudo(p_node, PSEUDO_ELEMENT_BEFORE, p_parent);
			if (tag == "select") {
				return;
			}
			walk_children(p_node, p_parent);
			add_pseudo(p_node, PSEUDO_ELEMENT_AFTER, p_parent);
			return;
		}
		A11yNode n;
		fill_common(n, p_node, role, false);
		const int idx = add_node(n, p_parent);
		if (children_presentational(role)) {
			return;
		}
		if (tag == "select") {
			// The options are the children; they have no boxes of their own, so they take the select's bounds.
			for (NodeId o = dom.next_in_tree_order(p_node, p_node); o != INVALID_NODE; o = dom.next_in_tree_order(o, p_node)) {
				if (is_element(o) && tag_of(o) == "option" && !own_hidden(o)) {
					A11yNode on;
					fill_common(on, o, "option", false);
					on.bounds = out.nodes[idx].bounds;
					on.name = normalise(FormControls::option_label(dom, o));
					add_node(on, idx);
				}
			}
			return;
		}
		if (tag == "input" || tag == "textarea" || tag == "img" || tag == "progress" || tag == "meter") {
			return; // no accessible children
		}
		add_marker(p_node, idx);
		add_pseudo(p_node, PSEUDO_ELEMENT_BEFORE, idx);
		walk_children(p_node, idx);
		add_pseudo(p_node, PSEUDO_ELEMENT_AFTER, idx);
		HashMap<NodeId, Vector<NodeId>>::ConstIterator owned = owned_list.find(p_node);
		if (owned) {
			for (NodeId o : owned->value) {
				walk(o, idx, true);
			}
		}
	}

	void build() {
		out.nodes.clear();
		out.index.clear();
		out.key_index.clear();
		prescan();
		// The document node.
		A11yNode root;
		root.node = dom.get_document();
		root.generation = dom.get(dom.get_document()).generation;
		root.aria_role = SNAME("document");
		root.role = AccessibilityServerEnums::ROLE_DOCUMENT;
		NodeId html = dom.get_document_element();
		if (html != INVALID_NODE) {
			// The document's name: aria-label of <html> or <body>, else the <title>.
			root.name = attr_str(html, SNAME("aria-label")).strip_edges();
			NodeId head = dom.get_head();
			if (root.name.is_empty() && head != INVALID_NODE) {
				for (NodeId c = dom.get(head).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
					if (is_element(c) && tag_of(c) == "title") {
						root.name = normalise(dom.get_text_content(c));
						break;
					}
				}
			}
			root.language = attr_str(html, SNAME("lang")).strip_edges();
		}
		root.bounds = Rect2(Vector2(), view.get_size());
		root.focusable = false;
		root.actions = 1u << AccessibilityServerEnums::ACTION_SCROLL_INTO_VIEW;
		const int r = add_node(root, -1);
		out.index[dom.get_document()] = r;
		if (html != INVALID_NODE) {
			walk(html, r);
		}
		// Signatures last: they include each node's child list.
		for (int i = 0; i < out.nodes.size(); i++) {
			out.nodes.write[i].signature = hash_node(out.nodes[i]);
		}
	}
};

// ---------------------------------------------------------------------------------------------------------------------
// The tree

namespace {

void collect_texts(const A11yTree &p_tree, int p_index, Vector<String> &r_texts) {
	const A11yNode &n = p_tree.nodes[p_index];
	if (n.is_text || n.is_pseudo) {
		r_texts.push_back(n.name);
		return;
	}
	if (n.aria_role == SNAME("img") && !n.name.is_empty()) {
		r_texts.push_back(n.name);
	}
	for (int c : n.children) {
		collect_texts(p_tree, c, r_texts);
	}
}

String join_texts(const Vector<String> &p_texts) {
	String s;
	for (const String &t : p_texts) {
		s += (s.is_empty() ? "" : " ") + t;
	}
	return s;
}

} // namespace

void Accessibility::build(A11yTree &r_tree, const A11yTree *p_previous) {
	r_tree = A11yTree();
	AccessibilityBuilder b(*view, r_tree);
	b.build();
	if (!p_previous) {
		return;
	}
	// Live regions: what changed in a region that was already there says its new text (aria-atomic: all of it, else the
	// text that was not in it before). A region that appears is announced only when it is an alert.
	for (int i = 0; i < r_tree.nodes.size(); i++) {
		const A11yNode &n = r_tree.nodes[i];
		if (n.live == 0 || n.busy || n.is_text || n.is_pseudo) {
			continue;
		}
		Vector<String> now;
		collect_texts(r_tree, i, now);
		if (now.is_empty()) {
			continue;
		}
		HashMap<uint64_t, int>::ConstIterator prev_it = p_previous->key_index.find(n.key());
		bool region_existed = prev_it && p_previous->nodes[prev_it->value].generation == n.generation;
		if (!region_existed) {
			if (n.aria_role == SNAME("alert")) {
				r_tree.announcements.push_back({ join_texts(now), true });
			}
			continue;
		}
		Vector<String> before;
		collect_texts(*p_previous, prev_it->value, before);
		if (join_texts(before) == join_texts(now)) {
			continue;
		}
		String say;
		if (n.live_atomic) {
			say = join_texts(now);
		} else {
			Vector<String> remaining = before;
			Vector<String> added;
			for (const String &t : now) {
				const int found = remaining.find(t);
				if (found >= 0) {
					remaining.remove_at(found);
				} else {
					added.push_back(t);
				}
			}
			say = join_texts(added);
		}
		if (!say.is_empty()) {
			r_tree.announcements.push_back({ say, n.live == 2 });
		}
	}
}

void Accessibility::_rebuild() {
	rebuilds++;
	A11yTree next;
	build(next, tree_valid ? &tree : nullptr);
	for (const A11yAnnouncement &a : next.announcements) {
		announced.push_back(a);
		queue_speech(a.text, a.assertive);
	}
	next.announcements.clear();
	tree = std::move(next); // (a move: the two lookup tables are not copied node by node)
	tree_valid = true;
	dirty = false;
	built_version = view->dom.get_version();
	built_focus = view->get_focused_node();
	last_build_ms = OS::get_singleton()->get_ticks_msec();
}

const A11yTree &Accessibility::get_tree(bool p_force) {
	if (p_force || is_stale()) {
		_rebuild();
	}
	return tree;
}

bool Accessibility::is_stale() const {
	return !tree_valid || dirty || built_version != view->dom.get_version() || built_focus != view->get_focused_node();
}

bool Accessibility::focus_changed() const {
	return tree_valid && built_focus != view->get_focused_node();
}

Vector<A11yAnnouncement> Accessibility::take_announcements() {
	Vector<A11yAnnouncement> r = announced;
	announced.clear();
	return r;
}

void Accessibility::reset_sync() {
	synced.clear();
	pending.clear();
	speech.clear();
	spoken.clear(); // the server dropped them with everything else
	text_edits.clear();
}

void Accessibility::queue_speech(const String &p_text, bool p_assertive) {
	if (p_text.strip_edges().is_empty()) {
		return;
	}
	if (speech.size() >= MAX_QUEUED_SPEECH) {
		speech.remove_at(0); // nobody is draining it (the view is hidden): keep the newest
	}
	speech.push_back({ p_text, p_assertive });
}

int Accessibility::push_speech(A11ySink &p_sink, const RID &p_root) {
	int count = 0;
	for (const A11yAnnouncement &a : speech) {
		Spoken s;
		s.rid = p_sink.speak(p_root, a.text, a.assertive);
		s.at_ms = OS::get_singleton()->get_ticks_msec();
		if (s.rid.is_valid()) {
			spoken.push_back(s);
			count++;
		}
	}
	speech.clear();
	return count;
}

int Accessibility::release_speech(A11ySink &p_sink, bool p_all) {
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	int count = 0;
	for (int i = 0; i < spoken.size();) {
		if (p_all || now - spoken[i].at_ms >= speech_hold_ms) {
			p_sink.free(spoken[i].rid);
			spoken.remove_at(i);
			count++;
		} else {
			i++;
		}
	}
	return count;
}

RID Accessibility::rid_of(NodeId p_node) const {
	// The node itself, or the nearest ancestor that is exposed.
	for (NodeId n = p_node; n != INVALID_NODE && view->dom.is_alive(n); n = view->dom.get(n).parent) {
		HashMap<NodeId, int>::ConstIterator it = tree.index.find(n);
		if (it) {
			HashMap<uint64_t, Synced>::ConstIterator s = synced.find(tree.nodes[it->value].key());
			return s ? s->value.rid : RID();
		}
	}
	return RID();
}

RID Accessibility::focus_rid() const {
	const NodeId f = view->get_focused_node();
	return f == INVALID_NODE ? RID() : rid_of(f);
}

int Accessibility::sync_structure(A11ySink &p_sink, const RID &p_root) {
	const A11yTree &t = get_tree();
	int changes = 0;

	// Which synced elements stay: same node, same generation, same parent.
	HashSet<uint64_t> removed;
	for (const KeyValue<uint64_t, Synced> &kv : synced) {
		HashMap<uint64_t, int>::ConstIterator it = t.key_index.find(kv.key);
		bool keep = false;
		if (it && it->value > 0) {
			const A11yNode &n = t.nodes[it->value];
			const uint64_t parent_key = t.nodes[n.parent].key();
			keep = n.generation == kv.value.generation && (n.parent == 0 ? kv.value.parent == UINT64_MAX : kv.value.parent == parent_key);
		}
		if (!keep) {
			removed.insert(kv.key);
		}
	}
	// A kept node whose siblings were reordered is made again: the server keeps children in creation order.
	for (int i = 0; i < t.nodes.size(); i++) {
		int last = -1;
		for (int c : t.nodes[i].children) {
			const uint64_t key = t.nodes[c].key();
			HashMap<uint64_t, Synced>::ConstIterator s = synced.find(key);
			if (!s || removed.has(key)) {
				continue;
			}
			if (s->value.position < last) {
				removed.insert(key);
			} else {
				last = s->value.position;
			}
		}
	}
	// Whatever hangs under a removed element goes with it.
	bool grew = true;
	HashSet<uint64_t> gone;
	for (const uint64_t k : removed) {
		gone.insert(k);
	}
	while (grew) {
		grew = false;
		for (const KeyValue<uint64_t, Synced> &kv : synced) {
			if (!gone.has(kv.key) && kv.value.parent != UINT64_MAX && gone.has(kv.value.parent)) {
				gone.insert(kv.key);
				grew = true;
			}
		}
	}
	for (const uint64_t key : removed) {
		HashMap<uint64_t, Synced>::Iterator s = synced.find(key);
		if (!s) {
			continue;
		}
		const bool parent_gone = s->value.parent != UINT64_MAX && gone.has(s->value.parent) && !removed.has(s->value.parent);
		if (!parent_gone) {
			// Freed with its children (a child of a freed element is freed by the server).
			if (s->value.parent == UINT64_MAX || !gone.has(s->value.parent)) {
				p_sink.free(s->value.rid);
				changes++;
			}
		}
		if (s->value.parent != UINT64_MAX && !gone.has(s->value.parent)) {
			pending.insert(s->value.parent); // its list of children changed
		}
	}
	for (const uint64_t key : gone) {
		synced.erase(key);
		pending.erase(key);
		text_edits.erase(key); // its lines went with the element
	}

	// Create what is new, parents first.
	for (int i = 1; i < t.nodes.size(); i++) {
		const A11yNode &n = t.nodes[i];
		const uint64_t key = n.key();
		const uint64_t parent_key = n.parent == 0 ? UINT64_MAX : t.nodes[n.parent].key();
		HashMap<uint64_t, Synced>::Iterator s = synced.find(key);
		if (!s) {
			RID parent_rid = p_root;
			if (n.parent != 0) {
				HashMap<uint64_t, Synced>::ConstIterator ps = synced.find(parent_key);
				if (!ps) {
					continue;
				}
				parent_rid = ps->value.rid;
			}
			Synced entry;
			entry.rid = p_sink.create(parent_rid, n, n.child_index);
			entry.generation = n.generation;
			entry.parent = parent_key;
			entry.position = n.child_index;
			synced[key] = entry;
			pending.insert(key);
			if (n.parent != 0) {
				pending.insert(parent_key);
			}
			changes++;
		} else {
			s->value.position = n.child_index;
			if (s->value.signature != n.signature || !s->value.pushed) {
				pending.insert(key);
			}
		}
	}
	return changes;
}

void Accessibility::_free_text_edit(A11ySink &p_sink, uint64_t p_key, bool p_free_elements) {
	HashMap<uint64_t, TextEdit>::Iterator e = text_edits.find(p_key);
	if (!e) {
		return;
	}
	if (p_free_elements) {
		for (const RID &r : e->value.lines) {
			p_sink.free(r);
		}
	}
	text_edits.erase(p_key);
}

int Accessibility::sync_text(A11ySink &p_sink) {
	const A11yTree &t = tree;
	int changed = 0;
	// A field that is no longer one, or whose text elements are out of date, loses them; a text field without any gets them.
	Vector<uint64_t> stale;
	for (const KeyValue<uint64_t, TextEdit> &kv : text_edits) {
		HashMap<uint64_t, int>::ConstIterator it = t.key_index.find(kv.key);
		if (!it || !t.nodes[it->value].text_laid_out || t.nodes[it->value].text_signature != kv.value.signature) {
			stale.push_back(kv.key);
		}
	}
	for (const uint64_t key : stale) {
		_free_text_edit(p_sink, key, true);
		pending.insert(key);
		changed++;
	}
	for (int i = 1; i < t.nodes.size(); i++) {
		const A11yNode &n = t.nodes[i];
		if (!n.text_laid_out || text_edits.has(n.key())) {
			continue;
		}
		HashMap<uint64_t, Synced>::ConstIterator s = synced.find(n.key());
		FormControls::TextAccess access;
		if (!s || !view->forms.get_text_access(view->dom, n.node, access)) {
			continue;
		}
		TextEdit edit;
		edit.signature = n.text_signature;
		TextServer *ts = TS.ptr();
		for (int l = 0; l < access.lines.size(); l++) {
			const FormControls::TextAccess::Line &line = access.lines[l];
			RID shaped = ts->shaped_text_substr(access.full, line.start, MAX(0, line.end - line.start));
			// A line that ends in a soft wrap is followed by no character of the field's text, so the assistive technology gets no line
			// break after it (the server adds one after every line that is not "last"): its text is the field's value, the characters
			// of the lines in order. A hard break is the "\n" the line's range ends with, which get_text_access() leaves out of it, so the next line starts one
			// character after this one ends.
			const bool hard_break = l + 1 < access.lines.size() && access.lines[l + 1].start > line.end;
			const RID root = p_sink.create_text_line(s->value.rid, shaped, access.line_height, l == access.lines.size() - 1 || !hard_break);
			if (shaped.is_valid()) {
				ts->free_rid(shaped); // the server copied what it needs
			}
			if (root.is_valid()) {
				edit.lines.push_back(root);
				edit.origins.push_back(line.origin);
				edit.ranges.push_back(Vector2i(line.start, line.end));
			}
		}
		if (!edit.lines.is_empty()) {
			text_edits[n.key()] = edit;
			pending.insert(n.key());
			changed++;
		}
	}
	return changed;
}

int Accessibility::push_pending(A11ySink &p_sink) {
	const A11yTree &t = tree;
	int count = 0;
	for (const uint64_t key : pending) {
		HashMap<uint64_t, int>::ConstIterator it = t.key_index.find(key);
		HashMap<uint64_t, Synced>::Iterator s = synced.find(key);
		if (!it || !s || it->value == 0) {
			continue;
		}
		p_sink.push(s->value.rid, t.nodes[it->value], *this);
		HashMap<uint64_t, TextEdit>::ConstIterator edit = text_edits.find(key);
		if (edit) {
			const A11yNode &n = t.nodes[it->value];
			// The line a character belongs to: the last one that starts at or before it (a soft wrap puts the character at the wrap on the
			// next line; a hard break's own character is the last of its line).
			auto line_of = [&](int p_index) {
				int found = 0;
				for (int i = 0; i < edit->value.ranges.size(); i++) {
					if (edit->value.ranges[i].x <= p_index) {
						found = i;
					}
				}
				return found;
			};
			int sl = -1, el = -1, sc = 0, ec = 0;
			if (n.text_caret >= 0 && n.text_anchor >= 0) {
				sl = line_of(n.text_anchor);
				el = line_of(n.text_caret);
				sc = n.text_anchor;
				ec = n.text_caret;
			}
			p_sink.push_text(s->value.rid, edit->value.lines, edit->value.origins, sl, sc, el, ec);
		}
		s->value.signature = t.nodes[it->value].signature;
		s->value.pushed = true;
		count++;
	}
	pending.clear();
	return count;
}

// ---------------------------------------------------------------------------------------------------------------------
// Dumps

static String role_flags_text(const A11yNode &n) {
	Vector<String> f;
	if (n.focusable) {
		f.push_back("focusable");
	}
	if (n.level > 0) {
		f.push_back("level=" + itos(n.level));
	}
	if (n.checked >= 0) {
		f.push_back(n.checked == 2 ? "checked=mixed" : (n.checked ? "checked" : "unchecked"));
	}
	if (n.expanded >= 0) {
		f.push_back(n.expanded ? "expanded" : "collapsed");
	}
	if (n.selected >= 0) {
		f.push_back(n.selected ? "selected" : "unselected");
	}
	if (n.disabled) {
		f.push_back("disabled");
	}
	if (n.readonly) {
		f.push_back("readonly");
	}
	if (n.required) {
		f.push_back("required");
	}
	if (n.invalid) {
		f.push_back("invalid");
	}
	if (n.busy) {
		f.push_back("busy");
	}
	if (n.modal) {
		f.push_back("modal");
	}
	if (n.live > 0) {
		f.push_back(n.live == 2 ? "live=assertive" : "live=polite");
	}
	if (n.current >= 0) {
		static const char *const names[] = { "true", "page", "step", "location", "date", "time" };
		f.push_back(String("current=") + names[n.current]);
	}
	if (n.orientation >= 0) {
		f.push_back(n.orientation == 1 ? "vertical" : "horizontal");
	}
	if (n.has_range) {
		f.push_back(vformat("range=%s..%s", String::num(n.range_min), String::num(n.range_max)) + (n.range_has_value ? " now=" + String::num(n.range_value) : String(" indeterminate")));
	}
	if (!n.value.is_empty()) {
		f.push_back("value=\"" + n.value + "\"");
	}
	if (!n.description.is_empty()) {
		f.push_back("description=\"" + n.description + "\"");
	}
	if (!n.url.is_empty()) {
		f.push_back("href=\"" + n.url + "\"");
	}
	if (n.row_index >= 0) {
		f.push_back(vformat("row=%d", n.row_index));
	}
	if (n.column_index >= 0) {
		f.push_back(vformat("col=%d", n.column_index));
	}
	if (n.table_rows >= 0) {
		f.push_back(vformat("%dx%d", n.table_rows, n.table_columns));
	}
	if (n.list_count >= 0) {
		f.push_back(vformat("items=%d", n.list_count));
	}
	if (n.list_index >= 0) {
		f.push_back(vformat("item=%d", n.list_index));
	}
	String s;
	for (const String &x : f) {
		s += (s.is_empty() ? "" : ", ") + x;
	}
	return s;
}

static void dump_text(const A11yTree &p_tree, int p_index, int p_depth, String &r_out) {
	const A11yNode &n = p_tree.nodes[p_index];
	String line;
	for (int i = 0; i < p_depth; i++) {
		line += "  ";
	}
	line += String(n.aria_role.is_empty() ? SNAME("generic") : n.aria_role);
	if (!n.name.is_empty()) {
		line += " \"" + n.name + "\"";
	}
	const String flags = role_flags_text(n);
	if (!flags.is_empty()) {
		line += " [" + flags + "]";
	}
	r_out += line + "\n";
	for (int c : n.children) {
		dump_text(p_tree, c, p_depth + 1, r_out);
	}
}

String A11yTree::to_text() const {
	String s;
	if (!nodes.is_empty()) {
		dump_text(*this, 0, 0, s);
	}
	return s;
}

static Dictionary node_dictionary(const A11yTree &p_tree, int p_index) {
	const A11yNode &n = p_tree.nodes[p_index];
	Dictionary d;
	d["role"] = String(n.aria_role.is_empty() ? SNAME("generic") : n.aria_role);
	d["name"] = n.name;
	if (!n.description.is_empty()) {
		d["description"] = n.description;
	}
	if (!n.value.is_empty()) {
		d["value"] = n.value;
	}
	if (n.level > 0) {
		d["level"] = n.level;
	}
	if (n.checked >= 0) {
		d["checked"] = n.checked == 2 ? Variant("mixed") : Variant(n.checked == 1);
	}
	if (n.expanded >= 0) {
		d["expanded"] = n.expanded == 1;
	}
	if (n.selected >= 0) {
		d["selected"] = n.selected == 1;
	}
	d["focusable"] = n.focusable;
	if (n.current >= 0) {
		static const char *const names[] = { "true", "page", "step", "location", "date", "time" };
		d["current"] = String(names[n.current]);
	}
	if (n.orientation >= 0) {
		d["orientation"] = n.orientation == 1 ? "vertical" : "horizontal";
	}
	if (n.disabled) {
		d["disabled"] = true;
	}
	if (n.readonly) {
		d["readonly"] = true;
	}
	if (n.required) {
		d["required"] = true;
	}
	if (n.invalid) {
		d["invalid"] = true;
	}
	if (n.live > 0) {
		d["live"] = n.live == 2 ? "assertive" : "polite";
	}
	if (n.has_range) {
		d["min"] = n.range_min;
		d["max"] = n.range_max;
		if (n.range_has_value) {
			d["now"] = n.range_value;
		}
	}
	if (!n.url.is_empty()) {
		d["url"] = n.url;
	}
	d["bounds"] = n.bounds;
	d["actions"] = (int64_t)n.actions;
	Array kids;
	for (int c : n.children) {
		kids.push_back(node_dictionary(p_tree, c));
	}
	d["children"] = kids;
	return d;
}

Dictionary A11yTree::to_dictionary() const {
	return nodes.is_empty() ? Dictionary() : node_dictionary(*this, 0);
}

// ---------------------------------------------------------------------------------------------------------------------
// Actions

void Accessibility::perform_action(NodeId p_node, uint32_t p_generation, int p_action, const Variant &p_data) {
	Dom &dom = view->dom;
	if (!dom.is_alive(p_node, p_generation)) {
		return;
	}
	namespace AS = AccessibilityServerEnums;
	switch (p_action) {
		case AS::ACTION_FOCUS: {
			view->focus_node(p_node, true);
			view->scroll_node_into_view(p_node);
		} break;
		case AS::ACTION_BLUR: {
			view->blur_node(p_node);
		} break;
		case AS::ACTION_CLICK: {
			if (dom.get(p_node).tag == SNAME("option")) {
				NodeId sel = dom.get(p_node).parent;
				while (sel != INVALID_NODE && dom.get(sel).tag != SNAME("select")) {
					sel = dom.get(sel).parent;
				}
				if (sel != INVALID_NODE) {
					view->forms.select_option(*view, sel, p_node, true);
					break;
				}
			}
			view->click_node(p_node);
		} break;
		case AS::ACTION_INCREMENT:
		case AS::ACTION_DECREMENT: {
			// A key press on the focused element: native ranges and number fields step, and a custom widget gets the key that
			// its ARIA pattern defines (Up and Down).
			view->focus_node(p_node, true);
			for (int pressed = 1; pressed >= 0; pressed--) {
				Ref<InputEventKey> k;
				k.instantiate();
				k->set_keycode(p_action == AS::ACTION_INCREMENT ? Key::UP : Key::DOWN);
				k->set_physical_keycode(k->get_keycode());
				k->set_pressed(pressed == 1);
				view->_key_event(k);
			}
		} break;
		case AS::ACTION_EXPAND:
		case AS::ACTION_COLLAPSE: {
			const A11yTree &t = get_tree();
			const int idx = t.find(p_node);
			if (idx > 0) {
				const bool open = t.nodes[idx].expanded == 1;
				if (open != (p_action == AS::ACTION_EXPAND)) {
					view->click_node(p_node);
				}
			}
		} break;
		case AS::ACTION_SCROLL_INTO_VIEW: {
			view->scroll_node_into_view(p_node);
		} break;
		case AS::ACTION_SET_VALUE: {
			const String v = p_data.get_type() == Variant::NIL ? String() : String(p_data);
			view->forms.set_value(*view, p_node, v);
			view->_fire("input", p_node, true, false);
			view->_fire("change", p_node, true, false);
		} break;
		case AS::ACTION_SCROLL_UP:
		case AS::ACTION_SCROLL_DOWN:
		case AS::ACTION_SCROLL_LEFT:
		case AS::ACTION_SCROLL_RIGHT: {
			NodeBoxMap::ConstIterator it = view->layout_tree.node_to_box.find(p_node);
			if (!it) {
				break;
			}
			const Rect2 client = view->layout_tree.boxes[it->value].padding_rect();
			const float step = p_data.get_type() == Variant::INT && (int)p_data == AS::SCROLL_UNIT_PAGE ? client.size.y * 0.9f : 48.0f;
			Vector2 delta;
			if (p_action == AS::ACTION_SCROLL_UP) {
				delta.y = -step;
			} else if (p_action == AS::ACTION_SCROLL_DOWN) {
				delta.y = step;
			} else if (p_action == AS::ACTION_SCROLL_LEFT) {
				delta.x = -step;
			} else {
				delta.x = step;
			}
			view->_scroll_box_by(it->value, delta);
		} break;
		default:
			break;
	}
}

} // namespace HtmlUI
