/**************************************************************************/
/*  cdp_dom_edit.cpp                                                      */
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

#include "../../dom/html_parser.h"
#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

namespace HtmlUI {

// The DOM domain's commands that change the page (stage 3): setAttributeValue, setAttributesAsText, removeAttribute, setNodeValue,
// setNodeName, setOuterHTML, removeNode, moveTo, copyTo, undo, redo. This file reads the protocol and refuses what is not a command; what
// the edit does to the page's source, and refusing what the source cannot take, is the screen's (html_ui_cdp_dom.cpp). Every edit is one
// step of the editor's undo.

static constexpr int MAX_ATTRIBUTE_NAME = 256;
static constexpr int MAX_ATTRIBUTE_VALUE = 256 * 1024;
static constexpr int MAX_ATTRIBUTES_TEXT = 64 * 1024;
static constexpr int MAX_ATTRIBUTES = 256;
static constexpr int MAX_TEXT = 512 * 1024;
static constexpr int MAX_HTML = 512 * 1024;
static constexpr int MAX_TAG_NAME = 64;
static const char *SOURCE_MARK = "data-hu-n";

static bool _is_attribute_name(const String &p_name) {
	if (p_name.is_empty() || p_name.length() > MAX_ATTRIBUTE_NAME) {
		return false;
	}
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		if (c <= 0x20 || c == 0x7f || (c >= 0x80 && c <= 0x9f) || c == '"' || c == '\'' || c == '<' || c == '>' || c == '/' || c == '=' || c == 0xfffe || c == 0xffff) {
			return false;
		}
	}
	// The editor's own mark on the preview's elements: never part of the page, and not the client's to write.
	return p_name.to_lower() != SOURCE_MARK;
}

static bool _read_string(const Dictionary &p_params, const char *p_name, int p_limit, String &r_text, CdpResponse &r_response) {
	const Variant *v = p_params.getptr(p_name);
	if (!v || v->get_type() != Variant::STRING) {
		r_response.fail_params(vformat("%s must be a string", p_name));
		return false;
	}
	r_text = *v;
	if (r_text.length() > p_limit) {
		r_response.fail(CDP_ERROR_SERVER, vformat("The text is too long (the limit is %d characters).", p_limit));
		return false;
	}
	if (r_text.contains_char(0)) {
		r_response.fail(CDP_ERROR_SERVER, "The text cannot hold a NUL character.");
		return false;
	}
	return true;
}

static bool _read_attribute_name(const Dictionary &p_params, const char *p_key, String &r_name, CdpResponse &r_response) {
	String name;
	if (!_read_string(p_params, p_key, MAX_ATTRIBUTE_NAME, name, r_response)) {
		return false;
	}
	if (!_is_attribute_name(name)) {
		r_response.fail(CDP_ERROR_SERVER, "The attribute name is not valid.");
		return false;
	}
	r_name = name.to_lower();
	return true;
}

// The node a command names, when it must be an element, a text or a comment (never the document).
static bool _edit_node(CdpSession &p_session, const Dictionary &p_params, NodeId &r_node, CdpResponse &r_response, bool p_element_only) {
	if (!cdp_node_param(p_session, p_params, r_node, r_response)) {
		return false;
	}
	HtmlView *view = p_session.get_page()->get_view();
	const NodeType type = view->get_dom().get(r_node).type;
	if (type == NODE_DOCUMENT || (p_element_only && type != NODE_ELEMENT)) {
		r_response.fail(CDP_ERROR_SERVER, type == NODE_DOCUMENT ? "The document cannot be edited." : "Node is not an Element");
		return false;
	}
	return true;
}

static void _run(CdpSession &p_session, const CdpDomEdit &p_edit, CdpResponse &r_response, bool p_with_node = false) {
	NodeId result = INVALID_NODE;
	const String error = p_session.get_page()->apply_dom_edit(p_edit, result);
	if (!error.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, error);
		return;
	}
	if (p_with_node) {
		HtmlView *view = p_session.get_page()->get_view();
		if (result == INVALID_NODE || !view || !view->get_dom().is_alive(result)) {
			r_response.fail(CDP_ERROR_SERVER, "The edit was made, but its element is not in the page any more.");
			return;
		}
		// The client may not have the element's place in the tree (a parent it never opened): it is told, so it can name the element.
		cdp_push_node_path(p_session, view->get_dom(), result);
		r_response.result["nodeId"] = p_session.get_page()->node_to_id(result);
	}
}

static void _set_attribute_value(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_edit_node(p_session, p_params, node, r_response, true)) {
		return;
	}
	CdpDomEdit edit;
	edit.kind = CdpDomEdit::SET_ATTRIBUTES;
	edit.node = node;
	CdpAttributeChange change;
	if (!_read_attribute_name(p_params, "name", change.name, r_response) || !_read_string(p_params, "value", MAX_ATTRIBUTE_VALUE, change.value, r_response)) {
		return;
	}
	edit.attributes.push_back(change);
	_run(p_session, edit, r_response);
}

static void _remove_attribute(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_edit_node(p_session, p_params, node, r_response, true)) {
		return;
	}
	CdpDomEdit edit;
	edit.kind = CdpDomEdit::SET_ATTRIBUTES;
	edit.node = node;
	CdpAttributeChange change;
	change.remove = true;
	if (!_read_attribute_name(p_params, "name", change.name, r_response)) {
		return;
	}
	edit.attributes.push_back(change);
	_run(p_session, edit, r_response);
}

// The attributes a text holds, as the HTML parser reads them in a start tag: names lower-cased, character references decoded in the values,
// the first of a repeated name kept. The text must be attributes and nothing else: the tag it is read in ends where the parser ends it.
static bool _parse_attributes(const String &p_text, Vector<CdpAttributeChange> &r_attributes, String &r_error) {
	Dom scratch;
	const NodeId context = scratch.create_element(StringName("body"));
	Vector<NodeId> made;
	if (html_parse_fragment("<div " + p_text + "></div>", scratch, context, made) != OK || made.size() != 1 || scratch.get(made[0]).type != NODE_ELEMENT || scratch.get(made[0]).tag != StringName("div") || scratch.get(made[0]).first_child != INVALID_NODE) {
		r_error = "The text is not a list of attributes.";
		return false;
	}
	for (const Attribute &a : scratch.get(made[0]).attributes) {
		const String name = String(a.name);
		if (!_is_attribute_name(name) || a.value.length() > MAX_ATTRIBUTE_VALUE) {
			r_error = "The text is not a list of attributes.";
			return false;
		}
		CdpAttributeChange change;
		change.name = name;
		change.value = a.value;
		r_attributes.push_back(change);
	}
	return true;
}

static void _set_attributes_as_text(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_edit_node(p_session, p_params, node, r_response, true)) {
		return;
	}
	CdpDomEdit edit;
	edit.kind = CdpDomEdit::SET_ATTRIBUTES;
	edit.node = node;
	String text;
	if (!_read_string(p_params, "text", MAX_ATTRIBUTES_TEXT, text, r_response)) {
		return;
	}
	if (p_params.has("name")) {
		const Variant *name = p_params.getptr("name");
		if (name->get_type() != Variant::STRING) {
			r_response.fail_params("name must be a string");
			return;
		}
		// The name of the attribute the text replaces: what it was before the client edited it, which may be any text the page has.
		if (!String(*name).is_empty() && !_read_attribute_name(p_params, "name", edit.name, r_response)) {
			return;
		}
	}
	String error;
	if (!_parse_attributes(text, edit.attributes, error)) {
		r_response.fail(CDP_ERROR_SERVER, error);
		return;
	}
	if (edit.attributes.size() > MAX_ATTRIBUTES) {
		r_response.fail(CDP_ERROR_SERVER, "Too many attributes.");
		return;
	}
	_run(p_session, edit, r_response);
}

static void _set_node_value(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_edit_node(p_session, p_params, node, r_response, false)) {
		return;
	}
	if (p_session.get_page()->get_view()->get_dom().get(node).type == NODE_ELEMENT) {
		r_response.fail(CDP_ERROR_SERVER, "Can only set value of text nodes.");
		return;
	}
	CdpDomEdit edit;
	edit.kind = CdpDomEdit::SET_TEXT;
	edit.node = node;
	if (!_read_string(p_params, "value", MAX_TEXT, edit.text, r_response)) {
		return;
	}
	_run(p_session, edit, r_response);
}

static void _set_node_name(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_edit_node(p_session, p_params, node, r_response, true)) {
		return;
	}
	CdpDomEdit edit;
	edit.kind = CdpDomEdit::RENAME;
	edit.node = node;
	if (!_read_string(p_params, "name", MAX_TAG_NAME, edit.name, r_response)) {
		return;
	}
	_run(p_session, edit, r_response, true);
}

static void _set_outer_html(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_edit_node(p_session, p_params, node, r_response, true)) {
		return;
	}
	CdpDomEdit edit;
	edit.kind = CdpDomEdit::SET_OUTER_HTML;
	edit.node = node;
	if (!_read_string(p_params, "outerHTML", MAX_HTML, edit.text, r_response)) {
		return;
	}
	_run(p_session, edit, r_response);
}

static void _remove_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!_edit_node(p_session, p_params, node, r_response, false)) {
		return;
	}
	CdpDomEdit edit;
	edit.kind = CdpDomEdit::REMOVE;
	edit.node = node;
	_run(p_session, edit, r_response);
}

static void _move_or_copy(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response, bool p_copy) {
	NodeId node = INVALID_NODE;
	if (!_edit_node(p_session, p_params, node, r_response, true)) {
		return;
	}
	CdpDomEdit edit;
	edit.kind = p_copy ? CdpDomEdit::COPY : CdpDomEdit::MOVE;
	edit.node = node;
	// The target and the node it goes before are named with the same rules as the node itself.
	Dictionary target_params;
	target_params["nodeId"] = p_params.getptr("targetNodeId") ? *p_params.getptr("targetNodeId") : Variant();
	if (!cdp_node_param(p_session, target_params, edit.target, r_response)) {
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	const Dom &dom = view->get_dom();
	if (dom.get(edit.target).type != NODE_ELEMENT) {
		r_response.fail(CDP_ERROR_SERVER, "The target is not an Element.");
		return;
	}
	const Variant *before_value = p_params.getptr("insertBeforeNodeId");
	int64_t before_id = 0;
	if (before_value && (before_value->get_type() != Variant::INT && before_value->get_type() != Variant::FLOAT)) {
		r_response.fail_params("insertBeforeNodeId must be a number");
		return;
	}
	if (before_value && cdp_get_int(p_params, "insertBeforeNodeId", before_id) && before_id != 0) {
		Dictionary before_params;
		before_params["nodeId"] = before_id;
		if (!cdp_node_param(p_session, before_params, edit.before, r_response)) {
			return;
		}
		if (dom.get(edit.before).parent != edit.target) {
			r_response.fail(CDP_ERROR_SERVER, "The node to insert before is not a child of the target.");
			return;
		}
	}
	// An element cannot go into itself or what is inside it.
	int guard = 0;
	for (NodeId a = edit.target; a != INVALID_NODE && guard < 1000000; a = dom.get(a).parent, guard++) {
		if (a == node) {
			r_response.fail(CDP_ERROR_SERVER, "The element cannot be moved into itself or into what is inside it.");
			return;
		}
	}
	_run(p_session, edit, r_response, true);
}

static void _move_to(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	_move_or_copy(p_session, p_params, r_response, false);
}

static void _copy_to(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	_move_or_copy(p_session, p_params, r_response, true);
}

static void _undo(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const String error = p_session.get_page()->undo_dom_edit(false);
	if (!error.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, error);
	}
}

static void _redo(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const String error = p_session.get_page()->undo_dom_edit(true);
	if (!error.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, error);
	}
}

void cdp_register_dom_edit(CdpMethodTable &r_methods) {
	r_methods["DOM.setAttributeValue"] = _set_attribute_value;
	r_methods["DOM.setAttributesAsText"] = _set_attributes_as_text;
	r_methods["DOM.removeAttribute"] = _remove_attribute;
	r_methods["DOM.setNodeValue"] = _set_node_value;
	r_methods["DOM.setNodeName"] = _set_node_name;
	r_methods["DOM.setOuterHTML"] = _set_outer_html;
	r_methods["DOM.removeNode"] = _remove_node;
	r_methods["DOM.moveTo"] = _move_to;
	r_methods["DOM.copyTo"] = _copy_to;
	r_methods["DOM.undo"] = _undo;
	r_methods["DOM.redo"] = _redo;
}

} // namespace HtmlUI
