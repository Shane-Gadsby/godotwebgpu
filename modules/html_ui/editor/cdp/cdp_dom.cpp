/**************************************************************************/
/*  cdp_dom.cpp                                                           */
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

#include "../../view/html_inspector.h"
#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_evaluate.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

namespace HtmlUI {

// The DOM domain, read only (stage 1): the Elements tree over the preview's own DOM. The attribute the editor marks every element with
// (data-hu-n, the element's place in the source tree) is not part of the page and is never sent.

static constexpr int MAX_TREE_DEPTH = 256; // How deep one reply nests, whatever the client asks: a hostile page must not exhaust the stack.
static const char *SOURCE_MARK = "data-hu-n";

// Whitespace-only text between elements is not sent, as Chrome's own DOM agent leaves it out: the Elements panel would list a `" "` row between every two tags.
static bool _is_listed(const Dom &p_dom, NodeId p_node) {
	if (!p_dom.is_alive(p_node) || p_dom.get(p_node).internal) {
		return false;
	}
	const Node &n = p_dom.get(p_node);
	return n.type != NODE_TEXT || !n.text.strip_edges().is_empty();
}

static Dom *_dom_of(CdpSession &p_session) {
	HtmlView *view = p_session.get_page()->get_view();
	return view ? &view->get_dom() : nullptr;
}

static int _child_count(const Dom &p_dom, NodeId p_node) {
	int count = 0;
	for (NodeId c = p_dom.get(p_node).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (_is_listed(p_dom, c)) {
			count++;
		}
	}
	return count;
}

static String _element_description(const Node &p_node) {
	String d = String(p_node.tag);
	if (!String(p_node.id).is_empty()) {
		d += "#" + String(p_node.id);
	}
	for (const StringName &c : p_node.classes) {
		d += "." + String(c);
	}
	return d;
}

static Dictionary _make_node(CdpSession &p_session, const Dom &p_dom, NodeId p_node, int p_depth, int p_level, bool p_track = true);

static Array _make_children(CdpSession &p_session, const Dom &p_dom, NodeId p_parent, int p_depth, int p_level, bool p_track) {
	Array children;
	for (NodeId c = p_dom.get(p_parent).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (_is_listed(p_dom, c)) {
			children.push_back(_make_node(p_session, p_dom, c, p_depth, p_level, p_track));
		}
	}
	return children;
}

// A node as the protocol describes it. p_depth is how many levels of children go with it (-1: all of them); the nodes whose children
// are sent are noted on the session, which is how a later request knows what the client already has.
static Dictionary _make_node(CdpSession &p_session, const Dom &p_dom, NodeId p_node, int p_depth, int p_level, bool p_track) {
	const Node &n = p_dom.get(p_node);
	Dictionary d;
	const int64_t id = p_session.get_page()->node_to_id(p_node);
	d["nodeId"] = id;
	d["backendNodeId"] = id;
	switch (n.type) {
		case NODE_DOCUMENT: {
			d["nodeType"] = 9;
			d["nodeName"] = "#document";
			d["localName"] = "";
			d["nodeValue"] = "";
			d["documentURL"] = p_session.get_page()->get_page_url();
			d["baseURL"] = p_session.get_page()->get_page_url();
			d["xmlVersion"] = "";
			d["frameId"] = p_session.get_server()->get_target_id();
		} break;
		case NODE_ELEMENT: {
			d["nodeType"] = 1;
			d["nodeName"] = String(n.tag).to_upper();
			d["localName"] = String(n.tag);
			d["nodeValue"] = "";
			Array attributes;
			p_dom.materialize_style_text(p_node);
			for (const Attribute &a : n.attributes) {
				if (a.name == SOURCE_MARK) {
					continue;
				}
				attributes.push_back(String(a.name));
				attributes.push_back(a.value);
			}
			d["attributes"] = attributes;
		} break;
		case NODE_COMMENT: {
			d["nodeType"] = 8;
			d["nodeName"] = "#comment";
			d["localName"] = "";
			d["nodeValue"] = n.text;
		} break;
		default: {
			d["nodeType"] = 3;
			d["nodeName"] = "#text";
			d["localName"] = "";
			d["nodeValue"] = n.text;
		} break;
	}
	if (n.parent != INVALID_NODE) {
		d["parentId"] = p_session.get_page()->node_to_id(n.parent);
	}
	if (n.type == NODE_DOCUMENT || n.type == NODE_ELEMENT) {
		const int count = _child_count(p_dom, p_node);
		d["childNodeCount"] = count;
		if (count > 0 && p_depth != 0 && p_level < MAX_TREE_DEPTH) {
			if (p_track) {
				p_session.get_children_sent().insert(id);
			}
			d["children"] = _make_children(p_session, p_dom, p_node, p_depth > 0 ? p_depth - 1 : -1, p_level + 1, p_track);
		}
	}
	return d;
}

// The node a command names: nodeId, backendNodeId (the same numbers here) or the objectId DOM.resolveNode made.
bool cdp_node_param(CdpSession &p_session, const Dictionary &p_params, NodeId &r_node, CdpResponse &r_response) {
	int64_t id = 0;
	bool named = cdp_get_int(p_params, "nodeId", id) && id > 0;
	if (!named) {
		named = cdp_get_int(p_params, "backendNodeId", id) && id > 0;
	}
	if (!named) {
		const String object_id = cdp_get_string(p_params, "objectId");
		if (object_id.begins_with("node:") && object_id.substr(5).is_valid_int()) {
			id = object_id.substr(5).to_int();
			named = true;
		}
	}
	if (!named) {
		r_response.fail_params("Either nodeId, backendNodeId or objectId must be specified");
		return false;
	}
	const Dom *dom = _dom_of(p_session);
	if (!dom || !p_session.get_page()->id_to_node(id, r_node) || !_is_listed(*dom, r_node)) {
		r_response.fail(CDP_ERROR_SERVER, "Could not find node with given id");
		return false;
	}
	return true;
}

static void _send_children(CdpSession &p_session, const Dom &p_dom, NodeId p_parent, int p_depth) {
	Dictionary params;
	const int64_t parent_id = p_session.get_page()->node_to_id(p_parent);
	params["parentId"] = parent_id;
	p_session.get_children_sent().insert(parent_id);
	params["nodes"] = _make_children(p_session, p_dom, p_parent, p_depth, 1, true);
	p_session.send_event("DOM.setChildNodes", params);
}

// Tells the client about every node on the way from the document to p_node, as Chrome does for a node it reports by backend id: the
// client can only name a node whose parent's children it has.
static void _push_path(CdpSession &p_session, const Dom &p_dom, NodeId p_node) {
	Vector<NodeId> chain;
	for (NodeId n = p_dom.get(p_node).parent; n != INVALID_NODE && chain.size() < 100000; n = p_dom.get(n).parent) {
		chain.push_back(n);
	}
	for (int i = chain.size() - 1; i >= 0; i--) {
		if (!p_session.get_children_sent().has(p_session.get_page()->node_to_id(chain[i]))) {
			_send_children(p_session, p_dom, chain[i], 0);
		}
	}
}

Dictionary cdp_describe_node(CdpSession &p_session, const Dom &p_dom, NodeId p_node, int p_depth) {
	return _make_node(p_session, p_dom, p_node, p_depth, 0);
}

void cdp_push_node_path(CdpSession &p_session, const Dom &p_dom, NodeId p_node) {
	_push_path(p_session, p_dom, p_node);
}

static String _outer_html(CdpSession &p_session, const Dom &p_dom, NodeId p_node) {
	String html = p_session.get_page()->get_source_outer_html(p_node);
	if (!html.is_empty()) {
		return html;
	}
	html = p_dom.serialize(p_node);
	// An element the parser made, or a text node: the page's own copy, without the editor's mark.
	int at = 0;
	while ((at = html.find(String(" ") + SOURCE_MARK + "=\"")) >= 0) {
		const int end = html.find_char('"', at + String(SOURCE_MARK).length() + 3);
		if (end < 0) {
			break;
		}
		html = html.left(at) + html.substr(end + 1);
	}
	return html;
}

static void _dom_get_document(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.reset_document_state();
	p_session.set_document_epoch(p_session.get_page()->get_document_epoch());
	int64_t depth = 1;
	cdp_get_int(p_params, "depth", depth);
	const Dom *dom = _dom_of(p_session);
	if (!dom) {
		Dictionary root;
		root["nodeId"] = 1;
		root["backendNodeId"] = 1;
		root["nodeType"] = 9;
		root["nodeName"] = "#document";
		root["localName"] = "";
		root["nodeValue"] = "";
		root["childNodeCount"] = 0;
		root["documentURL"] = p_session.get_page()->get_page_url();
		root["baseURL"] = p_session.get_page()->get_page_url();
		root["xmlVersion"] = "";
		r_response.result["root"] = root;
		return;
	}
	r_response.result["root"] = _make_node(p_session, *dom, dom->get_document(), (int)CLAMP(depth, (int64_t)-1, (int64_t)MAX_TREE_DEPTH), 0);
}

static void _dom_request_child_nodes(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, node, r_response)) {
		return;
	}
	int64_t depth = 1;
	cdp_get_int(p_params, "depth", depth);
	const Dom *dom = _dom_of(p_session);
	_send_children(p_session, *dom, node, (int)CLAMP(depth, (int64_t)-1, (int64_t)MAX_TREE_DEPTH));
}

static void _dom_describe_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, node, r_response)) {
		return;
	}
	int64_t depth = 0;
	cdp_get_int(p_params, "depth", depth);
	// What describeNode sends is a description, not a node the client now holds: it must not count as having the children.
	r_response.result["node"] = _make_node(p_session, *_dom_of(p_session), node, (int)CLAMP(depth, (int64_t)-1, (int64_t)MAX_TREE_DEPTH), 0, false);
}

Dictionary cdp_node_remote_object(CdpSession &p_session, NodeId p_node) {
	const Node &n = _dom_of(p_session)->get(p_node);
	Dictionary object;
	object["type"] = "object";
	object["subtype"] = "node";
	object["className"] = n.type == NODE_ELEMENT ? "HTMLElement" : (n.type == NODE_DOCUMENT ? "HTMLDocument" : "Text");
	object["description"] = n.type == NODE_ELEMENT ? _element_description(n) : String(n.type == NODE_DOCUMENT ? "#document" : "#text");
	object["objectId"] = vformat("node:%d", p_session.get_page()->node_to_id(p_node));
	return object;
}

static void _dom_resolve_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, node, r_response)) {
		return;
	}
	r_response.result["object"] = cdp_node_remote_object(p_session, node);
}

// A remote object that names a node (a console message's element, the result of $0) becomes the node the client can show: the client is
// told the nodes on the way to it first, so it can place it in its tree.
static void _dom_request_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	if (!p_params.has("objectId") || p_params["objectId"].get_type() != Variant::STRING) {
		r_response.fail_params("objectId must be a string");
		return;
	}
	NodeId node = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, node, r_response)) {
		return;
	}
	_push_path(p_session, *_dom_of(p_session), node);
	r_response.result["nodeId"] = p_session.get_page()->node_to_id(node);
}

static void _dom_push_nodes_by_backend_ids(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *ids = p_params.getptr("backendNodeIds");
	if (!ids || ids->get_type() != Variant::ARRAY) {
		r_response.fail_params("backendNodeIds must be an array");
		return;
	}
	const Dom *dom = _dom_of(p_session);
	Array out;
	for (const Variant &v : Array(*ids)) {
		NodeId node = INVALID_NODE;
		if (dom && (v.get_type() == Variant::INT || v.get_type() == Variant::FLOAT) && p_session.get_page()->id_to_node((int64_t)v, node) && _is_listed(*dom, node)) {
			_push_path(p_session, *dom, node);
			out.push_back(p_session.get_page()->node_to_id(node));
		} else {
			out.push_back(0);
		}
	}
	r_response.result["nodeIds"] = out;
}

static void _dom_set_inspected_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, node, r_response)) {
		return;
	}
	// The element the Elements panel selected is the one the main screen shows.
	if (_dom_of(p_session)->get(node).type == NODE_ELEMENT) {
		cdp_evaluate_note_selection(p_session, p_session.get_page()->node_to_id(node)); // what $0 was is $1 now
		p_session.get_page()->select_node(node);
	}
}

static Array _quad(const Rect2 &p_rect) {
	Array q;
	const real_t x0 = p_rect.position.x, y0 = p_rect.position.y;
	const real_t x1 = x0 + p_rect.size.x, y1 = y0 + p_rect.size.y;
	for (real_t v : { x0, y0, x1, y0, x1, y1, x0, y1 }) {
		q.push_back(v);
	}
	return q;
}

static void _dom_get_box_model(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, node, r_response)) {
		return;
	}
	Dictionary box;
	HtmlView *view = p_session.get_page()->get_view();
	if (!view->get_box_model(node, box)) {
		r_response.fail(CDP_ERROR_SERVER, "Could not compute box model.");
		return;
	}
	const Rect2 border = box["border_box"];
	Dictionary model;
	model["content"] = _quad(box["content_box"]);
	model["padding"] = _quad(box["padding_box"]);
	model["border"] = _quad(border);
	model["margin"] = _quad(box["margin_box"]);
	model["width"] = (int)Math::round(border.size.x);
	model["height"] = (int)Math::round(border.size.y);
	r_response.result["model"] = model;
}

static void _dom_get_node_for_location(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	double x = 0, y = 0;
	if (!cdp_get_number(p_params, "x", x) || !cdp_get_number(p_params, "y", y)) {
		r_response.fail_params("x and y must be numbers");
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	NodeId node = view ? Inspector::pick(view, Point2(x, y)) : INVALID_NODE;
	if (!view || node == INVALID_NODE || !_is_listed(view->get_dom(), node)) {
		r_response.fail(CDP_ERROR_SERVER, "No node found at given location");
		return;
	}
	_push_path(p_session, view->get_dom(), node);
	r_response.result["backendNodeId"] = p_session.get_page()->node_to_id(node);
	r_response.result["frameId"] = p_session.get_server()->get_target_id();
	r_response.result["nodeId"] = p_session.get_page()->node_to_id(node);
}

static void _dom_get_outer_html(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, node, r_response)) {
		return;
	}
	r_response.result["outerHTML"] = _outer_html(p_session, *_dom_of(p_session), node);
}

// The elements below a node whose computed style has any of the properties the client lists (the Layout pane asks for display: grid and
// flex to list the containers and to badge them in the Elements panel). In document order; the nodes are made known to the client.
static void _dom_get_nodes_for_subtree_by_style(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId root = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, root, r_response)) {
		return;
	}
	const Variant *styles = p_params.getptr("computedStyles");
	if (!styles || styles->get_type() != Variant::ARRAY) {
		r_response.fail_params("computedStyles must be an array");
		return;
	}
	const Array wanted = *styles;
	if (wanted.size() > 32) {
		r_response.fail_params("too many computedStyles");
		return;
	}
	Vector<String> names, values;
	for (int i = 0; i < wanted.size(); i++) {
		if (wanted[i].get_type() != Variant::DICTIONARY) {
			r_response.fail_params("computedStyles must be {name, value} objects");
			return;
		}
		const Dictionary w = wanted[i];
		const Variant *name = w.getptr("name");
		const Variant *value = w.getptr("value");
		if (!name || name->get_type() != Variant::STRING || !value || value->get_type() != Variant::STRING) {
			r_response.fail_params("computedStyles needs a string name and a string value");
			return;
		}
		names.push_back(String(*name).to_lower());
		values.push_back(String(*value));
	}
	HtmlView *view = p_session.get_page()->get_view();
	const Dom &dom = view->get_dom();
	Array out;
	LocalVector<NodeId> stack;
	stack.push_back(root);
	int visited = 0;
	while (!stack.is_empty() && visited++ < 200000) {
		const NodeId n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		if (dom.get(n).type == NODE_ELEMENT && n != root && !dom.get(n).internal && !names.is_empty()) {
			const Ref<HtmlElement> handle = view->get_element_handle(n);
			for (int i = 0; i < names.size(); i++) {
				if (view->get_computed_style(handle, names[i]) == values[i]) {
					_push_path(p_session, dom, n);
					out.push_back(p_session.get_page()->node_to_id(n));
					break;
				}
			}
		}
		Vector<NodeId> children;
		for (NodeId c = dom.get(n).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
			children.push_back(c);
		}
		for (int i = children.size() - 1; i >= 0; i--) {
			stack.push_back(children[i]);
		}
	}
	r_response.result["nodeIds"] = out;
}

static void _dom_enable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("DOM", true);
}

static void _dom_disable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("DOM", false);
	p_session.reset_document_state();
}

static void _dom_empty(CdpSession &, const Dictionary &, CdpResponse &) {}

static void _dom_no_nodes(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	r_response.result["nodeIds"] = Array();
}

void cdp_register_dom(CdpMethodTable &r_methods) {
	r_methods["DOM.enable"] = _dom_enable;
	r_methods["DOM.disable"] = _dom_disable;
	r_methods["DOM.getDocument"] = _dom_get_document;
	r_methods["DOM.requestChildNodes"] = _dom_request_child_nodes;
	r_methods["DOM.describeNode"] = _dom_describe_node;
	r_methods["DOM.resolveNode"] = _dom_resolve_node;
	r_methods["DOM.requestNode"] = _dom_request_node;
	r_methods["DOM.pushNodesByBackendIdsToFrontend"] = _dom_push_nodes_by_backend_ids;
	r_methods["DOM.setInspectedNode"] = _dom_set_inspected_node;
	r_methods["DOM.getBoxModel"] = _dom_get_box_model;
	r_methods["DOM.getNodeForLocation"] = _dom_get_node_for_location;
	r_methods["DOM.getOuterHTML"] = _dom_get_outer_html;
	r_methods["DOM.getNodesForSubtreeByStyle"] = _dom_get_nodes_for_subtree_by_style;
	// The editing commands (stage 2) will replace these.
	r_methods["DOM.markUndoableState"] = _dom_empty;
	r_methods["DOM.getTopLayerElements"] = _dom_no_nodes;
}

} // namespace HtmlUI
