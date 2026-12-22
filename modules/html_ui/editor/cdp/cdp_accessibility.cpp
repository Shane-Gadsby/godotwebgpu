/**************************************************************************/
/*  cdp_accessibility.cpp                                                 */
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

#include "cdp_accessibility.h"

#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/os/os.h"

namespace HtmlUI {

// The Accessibility domain: the tree HtmlView builds for a screen reader (view/html_accessibility.cpp), as Chrome's Accessibility pane and its
// accessibility tree view read it. The model is built here, into the session's own copy, when a client asks (never by the view's per frame
// work, and not at all while no client has the domain), and is built again when the document, the focus or a second has gone by.
//
// Nodes are named by the protocol number of their DOM node, with ":before", ":after" or ":marker" for the generated content the tree lists
// as static text of its own. An element the tree does not expose (a plain div, a node that is not rendered) answers as an ignored node with
// the reason, as Chrome does, so the pane has something to say about every element the user selects.

static constexpr int MAX_AX_NODES = 100000;
static constexpr uint64_t MAX_AGE_MS = 1000;

static const A11yTree &_tree(CdpSession &p_session) {
	CdpAccessibilityState &state = p_session.get_accessibility_state();
	HtmlView *view = p_session.get_page()->get_view();
	if (!view) {
		state.tree = A11yTree();
		state.valid = false;
		return state.tree;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	const uint32_t reloads = p_session.get_page()->get_reload_count();
	const uint64_t version = view->get_dom().get_version();
	if (!state.valid || state.view != view || state.reloads != reloads || state.version != version || state.focus != view->get_focused_node() || now - state.built_ms > MAX_AGE_MS) {
		A11yTree next;
		view->get_accessibility().build(next, nullptr);
		state.tree = next;
		state.valid = true;
		state.view = view;
		state.reloads = reloads;
		state.version = version;
		state.focus = view->get_focused_node();
		state.built_ms = now;
	}
	return state.tree;
}

static String _ax_id(CdpSession &p_session, const A11yNode &p_node) {
	String id = String::num_int64(p_session.get_page()->node_to_id(p_node.node));
	if (p_node.is_pseudo) {
		id += p_node.is_marker ? ":marker" : (p_node.pseudo_before ? ":before" : ":after");
	}
	return id;
}

static String _ax_id_of(CdpSession &p_session, const A11yTree &p_tree, int p_index) {
	return _ax_id(p_session, p_tree.nodes[p_index]);
}

// The tree's node an AXNodeId names, -1 for one that is not there.
static int _index_of_id(CdpSession &p_session, const A11yTree &p_tree, const String &p_id) {
	const int colon = p_id.find_char(':');
	const String base = colon >= 0 ? p_id.left(colon) : p_id;
	const String which = colon >= 0 ? p_id.substr(colon + 1) : String();
	if (!base.is_valid_int() || base.length() > 15) {
		return -1;
	}
	NodeId node = INVALID_NODE;
	if (!p_session.get_page()->id_to_node(base.to_int(), node)) {
		return -1;
	}
	uint64_t key = (uint64_t)node;
	if (which == "before") {
		key |= uint64_t(1) << 32;
	} else if (which == "after") {
		key |= uint64_t(2) << 32;
	} else if (which == "marker") {
		key |= uint64_t(3) << 32;
	} else if (!which.is_empty()) {
		return -1;
	}
	HashMap<uint64_t, int>::ConstIterator it = p_tree.key_index.find(key);
	return it ? it->value : -1;
}

static Dictionary _value(const String &p_type, const Variant &p_value) {
	Dictionary v;
	v["type"] = p_type;
	v["value"] = p_value;
	return v;
}

static Dictionary _property(const String &p_name, const Dictionary &p_value) {
	Dictionary p;
	p["name"] = p_name;
	p["value"] = p_value;
	return p;
}

static Dictionary _related(CdpSession &p_session, const A11yTree &p_tree, const Vector<NodeId> &p_nodes, const String &p_type) {
	Dictionary v;
	v["type"] = p_type;
	Array related;
	for (NodeId n : p_nodes) {
		Dictionary r;
		r["backendDOMNodeId"] = p_session.get_page()->node_to_id(n);
		const int idx = p_tree.find(n);
		HtmlView *view = p_session.get_page()->get_view();
		String text = idx >= 0 ? p_tree.nodes[idx].name : String();
		if (text.is_empty() && view && view->get_dom().is_alive(n)) {
			text = view->get_dom().get_text_content(n).strip_edges().left(200);
		}
		r["text"] = text;
		if (view && view->get_dom().is_alive(n) && view->get_dom().get(n).type == NODE_ELEMENT && !String(view->get_dom().get(n).id).is_empty()) {
			r["idref"] = String(view->get_dom().get(n).id);
		}
		related.push_back(r);
	}
	v["relatedNodes"] = related;
	if (p_type == "idrefList" || p_type == "idref") {
		// The ids, as the page wrote them (the frontend shows the text and the nodes it could find).
		String ids;
		for (int i = 0; i < related.size(); i++) {
			const String idref = Dictionary(related[i]).get("idref", "");
			if (!idref.is_empty()) {
				ids += (ids.is_empty() ? "" : " ") + idref;
			}
		}
		v["value"] = ids;
	}
	return v;
}

// What Chrome calls a role, for the tree's own names.
static String _role_name(const A11yNode &p_node, bool p_root) {
	if (p_root) {
		return "RootWebArea";
	}
	if (p_node.is_text || p_node.is_pseudo) {
		return p_node.is_marker ? "ListMarker" : "StaticText";
	}
	const String role = String(p_node.aria_role);
	if (role.is_empty()) {
		return "generic";
	}
	if (role == "text") {
		return "StaticText";
	}
	return role;
}

// Where the name came from, as far as the page says: the winner among the attributes that can give one.
static Array _name_sources(CdpSession &p_session, const A11yNode &p_node, const Dom &p_dom) {
	Array sources;
	if (p_node.name.is_empty() || p_node.is_text || p_node.is_pseudo || !p_dom.is_alive(p_node.node)) {
		return sources;
	}
	Dictionary source;
	const String *label = p_dom.get_attribute(p_node.node, "aria-label");
	const String *alt = p_dom.get_attribute(p_node.node, "alt");
	const String *title = p_dom.get_attribute(p_node.node, "title");
	const String *labelledby = p_dom.get_attribute(p_node.node, "aria-labelledby");
	if (!p_node.labelled_by.is_empty() && labelledby) {
		source["type"] = "relatedElement";
		source["attribute"] = "aria-labelledby";
		source["value"] = _related(p_session, p_session.get_accessibility_state().tree, p_node.labelled_by, "idrefList");
	} else if (!p_node.labelled_by.is_empty()) {
		source["type"] = "relatedElement";
		source["nativeSource"] = "label";
		source["nativeSourceValue"] = _related(p_session, p_session.get_accessibility_state().tree, p_node.labelled_by, "nodeList");
	} else if (label && label->strip_edges() == p_node.name) {
		source["type"] = "attribute";
		source["attribute"] = "aria-label";
		source["value"] = _value("string", *label);
	} else if (alt && alt->strip_edges() == p_node.name) {
		source["type"] = "attribute";
		source["attribute"] = "alt";
		source["value"] = _value("string", *alt);
	} else if (title && title->strip_edges() == p_node.name) {
		source["type"] = "attribute";
		source["attribute"] = "title";
		source["value"] = _value("string", *title);
	} else {
		source["type"] = "contents";
		source["value"] = _value("computedString", p_node.name);
	}
	sources.push_back(source);
	return sources;
}

static Array _properties(CdpSession &p_session, const A11yTree &p_tree, const A11yNode &p_node, HtmlView &p_view) {
	Array props;
	const auto boolean = [&](const char *p_name, bool p_value) { props.push_back(_property(p_name, _value("boolean", p_value))); };
	const auto tristate = [&](const char *p_name, int p_state) { props.push_back(_property(p_name, _value("tristate", p_state == 2 ? "mixed" : (p_state == 1 ? "true" : "false")))); };
	if (p_node.busy) {
		boolean("busy", true);
	}
	if (p_node.disabled) {
		boolean("disabled", true);
	}
	if (p_node.focusable) {
		boolean("focusable", true);
	}
	if (p_node.focusable && p_node.node == p_view.get_focused_node() && !p_node.is_pseudo) {
		boolean("focused", true);
	}
	if (p_node.invalid) {
		props.push_back(_property("invalid", _value("token", "true")));
	}
	if (!p_node.shortcut.is_empty()) {
		props.push_back(_property("keyshortcuts", _value("string", p_node.shortcut)));
	}
	if (!p_node.role_description.is_empty()) {
		props.push_back(_property("roledescription", _value("string", p_node.role_description)));
	}
	if (p_node.live > 0) {
		props.push_back(_property("live", _value("token", p_node.live == 2 ? "assertive" : "polite")));
		boolean("atomic", p_node.live_atomic);
	}
	if (p_node.popup >= 0) {
		static const char *const popups[] = { "menu", "listbox", "tree", "dialog" };
		props.push_back(_property("hasPopup", _value("token", popups[CLAMP((int)p_node.popup, 0, 3)])));
	}
	if (p_node.level > 0) {
		props.push_back(_property("level", _value("integer", p_node.level)));
	}
	if (p_node.multiselectable) {
		boolean("multiselectable", true);
	}
	if (p_node.orientation >= 0) {
		props.push_back(_property("orientation", _value("token", p_node.orientation == 1 ? "vertical" : "horizontal")));
	}
	if (p_node.readonly) {
		boolean("readonly", true);
	}
	if (p_node.required) {
		boolean("required", true);
	}
	if (p_node.has_range) {
		props.push_back(_property("valuemin", _value("number", p_node.range_min)));
		props.push_back(_property("valuemax", _value("number", p_node.range_max)));
		if (!p_node.value.is_empty() && !(p_node.value.is_valid_float() && p_node.value.to_float() == (float)p_node.range_value)) {
			props.push_back(_property("valuetext", _value("string", p_node.value)));
		}
	}
	if (p_node.checked >= 0) {
		tristate("checked", p_node.checked);
	}
	if (p_node.expanded >= 0) {
		boolean("expanded", p_node.expanded == 1);
	}
	if (p_node.modal) {
		boolean("modal", true);
	}
	if (p_node.selected >= 0) {
		boolean("selected", p_node.selected == 1);
	}
	if (p_node.active_descendant != INVALID_NODE) {
		Vector<NodeId> one;
		one.push_back(p_node.active_descendant);
		Dictionary v = _related(p_session, p_tree, one, "idref");
		props.push_back(_property("activedescendant", v));
	}
	if (!p_node.controls.is_empty()) {
		props.push_back(_property("controls", _related(p_session, p_tree, p_node.controls, "idrefList")));
	}
	if (!p_node.described_by.is_empty()) {
		props.push_back(_property("describedby", _related(p_session, p_tree, p_node.described_by, "idrefList")));
	}
	if (p_node.error_message != INVALID_NODE) {
		Vector<NodeId> one;
		one.push_back(p_node.error_message);
		props.push_back(_property("errormessage", _related(p_session, p_tree, one, "idref")));
	}
	if (!p_node.flow_to.is_empty()) {
		props.push_back(_property("flowto", _related(p_session, p_tree, p_node.flow_to, "idrefList")));
	}
	if (!p_node.labelled_by.is_empty()) {
		props.push_back(_property("labelledby", _related(p_session, p_tree, p_node.labelled_by, "idrefList")));
	}
	if (!p_node.url.is_empty()) {
		props.push_back(_property("url", _value("string", p_node.url)));
	}
	return props;
}

static Dictionary _ax_node(CdpSession &p_session, const A11yTree &p_tree, int p_index, HtmlView &p_view) {
	const A11yNode &n = p_tree.nodes[p_index];
	Dictionary d;
	d["nodeId"] = _ax_id(p_session, n);
	d["ignored"] = false;
	d["role"] = _value("role", _role_name(n, p_index == 0));
	Dictionary name = _value("computedString", n.name);
	name["sources"] = _name_sources(p_session, n, p_view.get_dom());
	d["name"] = name;
	if (!n.description.is_empty()) {
		d["description"] = _value("computedString", n.description);
	}
	if (n.has_range && n.range_has_value) {
		d["value"] = _value("number", n.range_value);
	} else if (!n.value.is_empty()) {
		d["value"] = _value("string", n.value);
	}
	d["properties"] = _properties(p_session, p_tree, n, p_view);
	if (n.parent >= 0) {
		d["parentId"] = _ax_id_of(p_session, p_tree, n.parent);
	}
	Array children;
	for (int c : n.children) {
		children.push_back(_ax_id_of(p_session, p_tree, c));
	}
	d["childIds"] = children;
	if (!n.is_pseudo) {
		d["backendDOMNodeId"] = p_session.get_page()->node_to_id(n.node);
	}
	d["frameId"] = p_session.get_server()->get_target_id();
	return d;
}

// The nearest ancestor the tree exposes, as an index (the document's node at worst).
static int _exposed_ancestor(const A11yTree &p_tree, const Dom &p_dom, NodeId p_node) {
	for (NodeId a = p_dom.get(p_node).parent; a != INVALID_NODE; a = p_dom.get(a).parent) {
		const int idx = p_tree.find(a);
		if (idx >= 0) {
			return idx;
		}
	}
	return p_tree.nodes.is_empty() ? -1 : 0;
}

static bool _is_aria_hidden(const Dom &p_dom, NodeId p_node, bool &r_own) {
	r_own = false;
	for (NodeId a = p_node; a != INVALID_NODE; a = p_dom.get(a).parent) {
		if (p_dom.get(a).type != NODE_ELEMENT) {
			continue;
		}
		const String *hidden = p_dom.get_attribute(a, "aria-hidden");
		if (hidden && hidden->strip_edges().to_lower() == "true") {
			r_own = a == p_node;
			return true;
		}
	}
	return false;
}

// An element or text the tree does not expose: an ignored node, with why.
static Dictionary _ignored_node(CdpSession &p_session, const A11yTree &p_tree, NodeId p_node, HtmlView &p_view) {
	const Dom &dom = p_view.get_dom();
	Dictionary d;
	d["nodeId"] = String::num_int64(p_session.get_page()->node_to_id(p_node));
	d["ignored"] = true;
	d["role"] = _value("role", "none");
	String reason = "uninteresting";
	bool own = false;
	if (dom.get(p_node).type == NODE_ELEMENT) {
		const String *role = dom.get_attribute(p_node, "role");
		if (!p_view.get_layout_tree().node_to_box.has(p_node)) {
			reason = "notRendered";
		} else if (_is_aria_hidden(dom, p_node, own)) {
			reason = own ? "ariaHiddenElement" : "ariaHiddenSubtree";
		} else if (role && (role->strip_edges().to_lower() == "none" || role->strip_edges().to_lower() == "presentation")) {
			reason = "presentationalRole";
		}
	} else if (dom.get(p_node).type == NODE_TEXT && dom.get(p_node).text.strip_edges().is_empty()) {
		reason = "emptyText";
	} else if (_is_aria_hidden(dom, p_node, own)) {
		reason = "ariaHiddenSubtree";
	}
	Dictionary r;
	r["name"] = reason;
	r["value"] = _value("boolean", true);
	Array reasons;
	reasons.push_back(r);
	d["ignoredReasons"] = reasons;
	const int parent = _exposed_ancestor(p_tree, dom, p_node);
	if (parent >= 0) {
		d["parentId"] = _ax_id_of(p_session, p_tree, parent);
	}
	d["childIds"] = Array();
	d["backendDOMNodeId"] = p_session.get_page()->node_to_id(p_node);
	d["frameId"] = p_session.get_server()->get_target_id();
	return d;
}

// The node a command names (nodeId, backendNodeId or objectId), or the document when none is given.
static bool _target_node(CdpSession &p_session, const Dictionary &p_params, NodeId &r_node, CdpResponse &r_response) {
	if (!p_params.has("nodeId") && !p_params.has("backendNodeId") && !p_params.has("objectId")) {
		r_node = 0;
		return true;
	}
	return cdp_node_param(p_session, p_params, r_node, r_response);
}

static bool _view_and_tree(CdpSession &p_session, CdpResponse &r_response, HtmlView *&r_view, const A11yTree *&r_tree) {
	r_view = p_session.get_page()->get_view();
	if (!r_view) {
		r_response.fail(CDP_ERROR_SERVER, "No page is open");
		return false;
	}
	r_tree = &_tree(p_session);
	if (r_tree->nodes.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, "The page has no accessibility tree");
		return false;
	}
	return true;
}

static void _enable(CdpSession &p_session, const Dictionary &, CdpResponse &) {
	p_session.set_domain_enabled("Accessibility", true);
}

static void _disable(CdpSession &p_session, const Dictionary &, CdpResponse &) {
	p_session.set_domain_enabled("Accessibility", false);
	p_session.get_accessibility_state() = CdpAccessibilityState();
}

static void _get_root(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view;
	const A11yTree *tree;
	if (!_view_and_tree(p_session, r_response, view, tree)) {
		return;
	}
	r_response.result["node"] = _ax_node(p_session, *tree, 0, *view);
}

static void _get_full_tree(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view;
	const A11yTree *tree;
	if (!_view_and_tree(p_session, r_response, view, tree)) {
		return;
	}
	int64_t depth = -1;
	cdp_get_int(p_params, "depth", depth);
	// The nodes are in pre-order; a node's depth is its parent's plus one.
	Vector<int> levels;
	levels.resize(tree->nodes.size());
	Array nodes;
	for (int i = 0; i < tree->nodes.size() && nodes.size() < MAX_AX_NODES; i++) {
		const int parent = tree->nodes[i].parent;
		levels.write[i] = parent < 0 ? 0 : levels[parent] + 1;
		if (depth >= 0 && levels[i] > depth) {
			continue;
		}
		nodes.push_back(_ax_node(p_session, *tree, i, *view));
	}
	r_response.result["nodes"] = nodes;
}

static void _get_child_nodes(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view;
	const A11yTree *tree;
	if (!_view_and_tree(p_session, r_response, view, tree)) {
		return;
	}
	const String id = cdp_get_string(p_params, "id");
	if (id.is_empty()) {
		r_response.fail_params("id is required");
		return;
	}
	const int idx = _index_of_id(p_session, *tree, id);
	if (idx < 0) {
		r_response.fail(CDP_ERROR_SERVER, "No accessibility node with given id");
		return;
	}
	Array nodes;
	for (int c : tree->nodes[idx].children) {
		nodes.push_back(_ax_node(p_session, *tree, c, *view));
	}
	r_response.result["nodes"] = nodes;
}

static void _get_node_and_ancestors(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view;
	const A11yTree *tree;
	if (!_view_and_tree(p_session, r_response, view, tree)) {
		return;
	}
	NodeId node = INVALID_NODE;
	if (!_target_node(p_session, p_params, node, r_response)) {
		return;
	}
	Array nodes;
	int idx = tree->find(node);
	if (idx < 0) {
		nodes.push_back(_ignored_node(p_session, *tree, node, *view));
		idx = _exposed_ancestor(*tree, view->get_dom(), node);
	}
	for (int guard = 0; idx >= 0 && guard < 100000; idx = tree->nodes[idx].parent, guard++) {
		nodes.push_back(_ax_node(p_session, *tree, idx, *view));
	}
	r_response.result["nodes"] = nodes;
}

static void _get_partial_tree(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view;
	const A11yTree *tree;
	if (!_view_and_tree(p_session, r_response, view, tree)) {
		return;
	}
	NodeId node = INVALID_NODE;
	if (!_target_node(p_session, p_params, node, r_response)) {
		return;
	}
	const bool relatives = cdp_get_bool(p_params, "fetchRelatives", true);
	Array nodes;
	int idx = tree->find(node);
	int around = idx;
	if (idx < 0) {
		nodes.push_back(_ignored_node(p_session, *tree, node, *view));
		around = _exposed_ancestor(*tree, view->get_dom(), node);
	} else {
		nodes.push_back(_ax_node(p_session, *tree, idx, *view));
	}
	if (relatives && around >= 0) {
		HashSet<int> done;
		done.insert(idx);
		const auto add = [&](int p_i) {
			if (p_i >= 0 && !done.has(p_i)) {
				done.insert(p_i);
				nodes.push_back(_ax_node(p_session, *tree, p_i, *view));
			}
		};
		// The ancestors, the siblings of the node and its children.
		int guard = 0;
		for (int a = idx >= 0 ? tree->nodes[idx].parent : around; a >= 0 && guard < 100000; a = tree->nodes[a].parent, guard++) {
			add(a);
		}
		if (idx >= 0 && tree->nodes[idx].parent >= 0) {
			for (int s : tree->nodes[tree->nodes[idx].parent].children) {
				add(s);
			}
		}
		if (idx >= 0) {
			for (int c : tree->nodes[idx].children) {
				add(c);
			}
		}
	}
	r_response.result["nodes"] = nodes;
}

static void _query_tree(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view;
	const A11yTree *tree;
	if (!_view_and_tree(p_session, r_response, view, tree)) {
		return;
	}
	NodeId node = INVALID_NODE;
	if (!_target_node(p_session, p_params, node, r_response)) {
		return;
	}
	const bool has_name = p_params.has("accessibleName");
	const bool has_role = p_params.has("role");
	const String name = cdp_get_string(p_params, "accessibleName");
	const String role = cdp_get_string(p_params, "role");
	int start = tree->find(node);
	if (start < 0) {
		start = _exposed_ancestor(*tree, view->get_dom(), node);
	}
	Array nodes;
	// A node's descendants follow it in pre-order, as long as they are deeper than it.
	Vector<int> stack;
	stack.push_back(start);
	while (!stack.is_empty() && nodes.size() < MAX_AX_NODES) {
		const int i = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const A11yNode &n = tree->nodes[i];
		if ((!has_name || n.name == name) && (!has_role || _role_name(n, i == 0) == role)) {
			nodes.push_back(_ax_node(p_session, *tree, i, *view));
		}
		for (int c = n.children.size() - 1; c >= 0; c--) {
			stack.push_back(n.children[c]);
		}
	}
	r_response.result["nodes"] = nodes;
}

void cdp_register_accessibility(CdpMethodTable &r_methods) {
	r_methods["Accessibility.enable"] = _enable;
	r_methods["Accessibility.disable"] = _disable;
	r_methods["Accessibility.getRootAXNode"] = _get_root;
	r_methods["Accessibility.getFullAXTree"] = _get_full_tree;
	r_methods["Accessibility.getChildAXNodes"] = _get_child_nodes;
	r_methods["Accessibility.getAXNodeAndAncestors"] = _get_node_and_ancestors;
	r_methods["Accessibility.getPartialAXTree"] = _get_partial_tree;
	r_methods["Accessibility.queryAXTree"] = _query_tree;
}

// A document that was loaded again: a client that has the domain is given the new root, as a page that finished loading does.
void cdp_accessibility_document_reloaded(CdpServer &p_server, CdpPage &p_page) {
	p_server.for_each_session([&](CdpSession *p_session) {
		p_session->get_accessibility_state().valid = false;
		if (!p_session->is_domain_enabled("Accessibility") || !p_page.get_view()) {
			return;
		}
		p_page.get_view()->update_now();
		const A11yTree &tree = _tree(*p_session);
		if (tree.nodes.is_empty()) {
			return;
		}
		Dictionary params;
		params["root"] = _ax_node(*p_session, tree, 0, *p_page.get_view());
		p_session->send_event("Accessibility.loadComplete", params);
	});
}

} // namespace HtmlUI
