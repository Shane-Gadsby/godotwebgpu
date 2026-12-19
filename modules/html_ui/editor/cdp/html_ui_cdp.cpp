/**************************************************************************/
/*  html_ui_cdp.cpp                                                       */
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

#include "html_ui_cdp.h"

#include "../../view/html_view.h"
#include "../html_ui_editor_plugin.h"
#include "cdp_console.h"
#include "cdp_domains.h"
#include "cdp_session.h"

#include "core/config/project_settings.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/button.h"

using namespace HtmlUI;

static const char *SETTING_ENABLE = "network/html_ui_devtools/enable";
static const char *SETTING_PORT = "network/html_ui_devtools/port";
static const String SOURCE_MARK = "data-hu-n";

HtmlUICdp::HtmlUICdp(HtmlUIEditor *p_editor) {
	editor = p_editor;
}

HtmlView *HtmlUICdp::get_view() {
	// A screen with no page open has no document to show.
	if (editor->path.is_empty()) {
		return nullptr;
	}
	return Object::cast_to<HtmlView>(editor->view);
}

String HtmlUICdp::get_page_url() const {
	if (editor->path.is_empty()) {
		return "about:blank";
	}
	return "file://" + ProjectSettings::get_singleton()->globalize_path(editor->path);
}

String HtmlUICdp::get_page_title() const {
	return editor->path.is_empty() ? String("UI (no page open)") : editor->path.get_file();
}

// ---- Node ids ----

void HtmlUICdp::_forget_ids() {
	id_by_node.clear();
	node_by_id.clear();
}

int64_t HtmlUICdp::node_to_id(NodeId p_node) {
	HtmlView *view = get_view();
	if (!view || !view->get_dom().is_alive(p_node)) {
		return 0;
	}
	if (p_node >= (NodeId)id_by_node.size()) {
		id_by_node.resize_initialized(MAX<int64_t>(view->get_dom().size(), (int64_t)p_node + 1));
	}
	if (id_by_node[p_node] == 0) {
		id_by_node.write[p_node] = next_id++;
		node_by_id[id_by_node[p_node]] = p_node;
	}
	return id_by_node[p_node];
}

bool HtmlUICdp::id_to_node(int64_t p_id, NodeId &r_node) {
	HtmlView *view = get_view();
	HashMap<int64_t, NodeId>::ConstIterator it = node_by_id.find(p_id);
	if (!view || !it || !view->get_dom().is_alive(it->value)) {
		return false;
	}
	r_node = it->value;
	return true;
}

// ---- The page and the source ----

void HtmlUICdp::_rebuild_map() {
	dom_by_source.clear();
	map_valid = true;
	HtmlView *view = get_view();
	if (!view) {
		return;
	}
	const Dom &dom = view->get_dom();
	for (NodeId i = 0; i < dom.size(); i++) {
		if (!dom.is_alive(i) || dom.get(i).type != NODE_ELEMENT) {
			continue;
		}
		const String *value = dom.get_attribute(i, SOURCE_MARK);
		if (value && value->is_valid_int()) {
			dom_by_source[value->to_int()] = i;
		}
	}
}

NodeId HtmlUICdp::_dom_node_for_source(int p_source_node) {
	if (p_source_node < 0) {
		return INVALID_NODE;
	}
	if (!map_valid) {
		_rebuild_map();
	}
	HashMap<int, NodeId>::ConstIterator it = dom_by_source.find(p_source_node);
	return it ? it->value : INVALID_NODE;
}

// The element of the source an element of the page stands for: its own mark, or the nearest ancestor's (the parser makes some
// elements the source does not have: <head>, <body>, <tbody>).
int HtmlUICdp::_source_node_for(NodeId p_node) {
	HtmlView *view = get_view();
	if (!view) {
		return -1;
	}
	const Dom &dom = view->get_dom();
	for (int guard = 0; guard < 100000 && p_node != INVALID_NODE && dom.is_alive(p_node); guard++) {
		if (dom.get(p_node).type == NODE_ELEMENT) {
			const String *value = dom.get_attribute(p_node, SOURCE_MARK);
			if (value && value->is_valid_int()) {
				const int n = value->to_int();
				return editor->tree.is_valid_node(n) ? n : -1;
			}
		}
		p_node = dom.get(p_node).parent;
	}
	return -1;
}

String HtmlUICdp::get_source_outer_html(NodeId p_node) {
	HtmlView *view = get_view();
	if (!view || !view->get_dom().is_alive(p_node)) {
		return String();
	}
	const String *value = view->get_dom().get_attribute(p_node, SOURCE_MARK);
	if (!value || !value->is_valid_int() || !editor->tree.is_valid_node(value->to_int())) {
		return String();
	}
	const SourceSpan span = editor->tree.get(value->to_int()).span;
	if (!span.is_valid() || span.end > editor->source.length() || span.end < span.begin) {
		return String();
	}
	return editor->source.substr(span.begin, span.end - span.begin);
}

// ---- Selection and the overlay ----

NodeId HtmlUICdp::get_selected_node() {
	return _dom_node_for_source(editor->selected_node);
}

void HtmlUICdp::select_node(NodeId p_node) {
	const int source_node = _source_node_for(p_node);
	if (source_node < 0 || source_node == editor->selected_node) {
		return;
	}
	// The screen's selection changed because the client selected: the client is not told its own choice.
	applying_remote_selection = true;
	editor->_select_node(source_node);
	applying_remote_selection = false;
	told_node_id = node_to_id(p_node);
	told_epoch = epoch;
}

void HtmlUICdp::highlight_node(NodeId p_node, const CdpHighlightStyle &p_style) {
	const int source_node = _source_node_for(p_node);
	editor->_show_hover(source_node);
	if (!editor->overlay || !editor->overlay->has_hover_box()) {
		return;
	}
	HtmlUIOverlay::HoverStyle style;
	style.show_info = p_style.show_info;
	for (int i = 0; i < 4; i++) {
		style.has_colors[i] = p_style.has_colors[i];
		style.colors[i] = p_style.colors[i];
	}
	editor->overlay->set_hover_style(style);
}

void HtmlUICdp::hide_highlight() {
	if (editor->overlay) {
		editor->overlay->clear_hover();
	}
}

void HtmlUICdp::set_inspect_mode(bool p_on) {
	remote_pick = p_on;
	pick_answered = false;
	if (editor->pick_button && editor->pick_button->is_pressed() != p_on) {
		editor->pick_button->set_pressed(p_on);
	}
}

String HtmlUICdp::get_console_notice() {
	if (editor->path.is_empty()) {
		return String();
	}
	// What the preview does and does not do (view->set("script_handlers_enabled", false), bind_preview, scripting off in the editor).
	return "The UI screen's preview does not run the page's scripts: on:* handlers are off (script_handlers_enabled is false), the scripts of components that are not @tool do not run, and data bindings read the page's html-sample-model and not a game's model. So no event handler runs here and none can fail here; the errors of a page's handlers are listed in this console when the page runs in a game. Listed here: style warnings, bindings that cannot be read, files that are missing. Queries: $0, $('selector'), $$('selector'), document.querySelector('selector'), document.querySelectorAll('selector').";
}

uint32_t HtmlUICdp::get_reload_count() const {
	return editor->stats.reloads;
}

void HtmlUICdp::session_closed(uint32_t p_connection, int p_sessions_left) {
	// What the client asked the preview to show or pretend goes with it.
	_drop_client(p_connection);
	if (p_sessions_left == 0) {
		cdp_animation_reset(*this);
		cdp_performance_reset(*this);
		// Nobody is left to receive the pick: the preview is not left waiting for one.
		if (remote_pick) {
			set_inspect_mode(false);
		}
		hide_highlight();
	}
}

void HtmlUICdp::selection_changed() {
	if (!server.is_listening() || applying_remote_selection) {
		return;
	}
	selection_pending = true;
}

void HtmlUICdp::_send_selection() {
	selection_pending = false;
	const int source_node = editor->selected_node;
	if (source_node < 0) {
		return;
	}
	const NodeId node = _dom_node_for_source(source_node);
	if (node == INVALID_NODE) {
		return;
	}
	// The node, not the element's place in the source: an edit that shifts every place after it leaves the selection where it was.
	const int64_t id = node_to_id(node);
	if (id == told_node_id && told_epoch == epoch) {
		return;
	}
	told_node_id = id;
	told_epoch = epoch;
	if (remote_pick) {
		pick_answered = true;
	}
	// What Chrome sends when the user picks a node on the page; the frontend reveals the node in the Elements panel.
	Dictionary params;
	params["backendNodeId"] = id;
	server.broadcast_event("Overlay.inspectNodeRequested", params);
}

void HtmlUICdp::pick_toggled(bool p_on) {
	if (!server.is_listening() || p_on || !remote_pick) {
		return;
	}
	remote_pick = false;
	if (pick_answered) {
		// A click chose an element: that is reported as the node, and the mode ends as it does in Chrome.
		pick_answered = false;
		return;
	}
	// Escape, or the button: the mode ended without a choice.
	server.broadcast_event("Overlay.inspectModeCanceled", Dictionary());
}

// ---- The document ----

void HtmlUICdp::_take_snapshot(Vector<NodeSnapshot> &r_snapshot) {
	r_snapshot.clear();
	HtmlView *view = get_view();
	if (!view) {
		return;
	}
	const Dom &dom = view->get_dom();
	r_snapshot.resize(dom.size());
	for (NodeId i = 0; i < dom.size(); i++) {
		NodeSnapshot &n = r_snapshot.write[i];
		if (!dom.is_alive(i)) {
			continue;
		}
		const HtmlUI::Node &node = dom.get(i);
		n.alive = true;
		n.type = node.type;
		n.internal = node.internal;
		n.tag = node.tag;
		n.parent = node.parent;
		n.first_child = node.first_child;
		n.next = node.next_sibling;
		n.listed = !node.internal && (node.type != NODE_TEXT || !node.text.strip_edges().is_empty());
		if (node.type == NODE_TEXT || node.type == NODE_COMMENT) {
			n.text = node.text;
		} else if (node.type == NODE_ELEMENT) {
			for (const Attribute &a : node.attributes) {
				if (String(a.name) == SOURCE_MARK) {
					continue;
				}
				n.attributes.push_back(String(a.name));
				n.attributes.push_back(a.value);
			}
		}
	}
}

static bool _same_strings(const Vector<String> &p_a, const Vector<String> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		if (p_a[i] != p_b[i]) {
			return false;
		}
	}
	return true;
}

// What changed on the nodes both trees have, told the way a browser tells it. p_diff names the old node of each new one; none means the
// trees have the same shape and a node is its own old self.
void HtmlUICdp::_send_changes(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new, const CdpTreeDiff *p_diff) {
	HtmlView *view = get_view();
	for (int i = 0; i < p_new.size(); i++) {
		const NodeSnapshot &b = p_new[i];
		if (!b.alive || !b.listed) {
			continue;
		}
		const NodeId old_node = p_diff ? p_diff->old_of_new[i] : (NodeId)i;
		if (old_node == INVALID_NODE || old_node >= (NodeId)p_old.size()) {
			continue;
		}
		const NodeSnapshot &a = p_old[old_node];
		if (b.type == NODE_ELEMENT) {
			if (_same_strings(a.attributes, b.attributes)) {
				continue;
			}
			const int64_t id = node_to_id(i);
			for (int j = 0; j + 1 < a.attributes.size(); j += 2) {
				bool kept = false;
				for (int k = 0; k + 1 < b.attributes.size(); k += 2) {
					kept = kept || a.attributes[j] == b.attributes[k];
				}
				if (!kept) {
					Dictionary params;
					params["nodeId"] = id;
					params["name"] = a.attributes[j];
					server.broadcast_event("DOM.attributeRemoved", params);
				}
			}
			for (int k = 0; k + 1 < b.attributes.size(); k += 2) {
				bool same = false;
				for (int j = 0; j + 1 < a.attributes.size(); j += 2) {
					same = same || (a.attributes[j] == b.attributes[k] && a.attributes[j + 1] == b.attributes[k + 1]);
				}
				if (!same) {
					Dictionary params;
					params["nodeId"] = id;
					params["name"] = b.attributes[k];
					params["value"] = b.attributes[k + 1];
					server.broadcast_event("DOM.attributeModified", params);
				}
			}
		} else if (a.text != b.text && view) {
			Dictionary params;
			params["nodeId"] = node_to_id(i);
			params["characterData"] = view->get_dom().get(i).text;
			server.broadcast_event("DOM.characterDataModified", params);
		}
	}
}

// The tree has other nodes than the clients were told of, and the match says which are still there: the clients are told what went, what
// came and where, and keep everything else (their open nodes, their selection). The protocol ids follow the match.
void HtmlUICdp::_send_structure(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new, const CdpTreeDiff &p_diff) {
	HtmlView *view = get_view();
	if (!view) {
		return;
	}
	const Dom &dom = view->get_dom();
	// The numbers the clients know follow their nodes into the new tree; a node that is new has none until a client is told of it.
	const Vector<int64_t> old_ids = id_by_node;
	id_by_node.clear();
	node_by_id.clear();
	id_by_node.resize_initialized(p_new.size());
	for (int n = 0; n < p_new.size(); n++) {
		const NodeId o = p_diff.old_of_new[n];
		if (o != INVALID_NODE && o < (NodeId)old_ids.size() && old_ids[o] != 0) {
			id_by_node.write[n] = old_ids[o];
			node_by_id[old_ids[o]] = n;
		}
	}
	// The changes to the child lists, parent by parent in document order.
	struct ParentChange {
		NodeId parent = INVALID_NODE;
		int64_t id = 0;
		Vector<int64_t> removed;
		Vector<NodeId> children; // The new child list.
		bool count_changed = false;
	};
	LocalVector<ParentChange> changes;
	{
		LocalVector<NodeId> stack;
		stack.push_back(0);
		Vector<NodeId> old_children, new_children;
		while (!stack.is_empty()) {
			const NodeId n = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const NodeId o = p_diff.old_of_new[n];
			CdpTreeDiff::listed_children(p_new, n, new_children);
			for (int i = new_children.size() - 1; i >= 0; i--) {
				stack.push_back(new_children[i]);
			}
			if (o == INVALID_NODE) {
				continue; // A node that is new comes with its children.
			}
			CdpTreeDiff::listed_children(p_old, o, old_children);
			ParentChange change;
			change.parent = n;
			change.id = n < (NodeId)id_by_node.size() ? id_by_node[n] : 0;
			bool structural = old_children.size() != new_children.size();
			for (NodeId oc : old_children) {
				if (p_diff.new_of_old[oc] == INVALID_NODE) {
					structural = true;
					if (oc < (NodeId)old_ids.size() && old_ids[oc] != 0) {
						change.removed.push_back(old_ids[oc]);
					}
				}
			}
			for (NodeId nc : new_children) {
				structural = structural || p_diff.old_of_new[nc] == INVALID_NODE;
			}
			if (!structural || change.id == 0) {
				continue; // Nobody was told of this node's children.
			}
			change.children = new_children;
			change.count_changed = old_children.size() != new_children.size();
			changes.push_back(change);
		}
	}
	server.for_each_session([&](CdpSession *p_session) {
		for (const ParentChange &change : changes) {
			if (!p_session->get_children_sent().has(change.id)) {
				if (change.count_changed) {
					Dictionary params;
					params["nodeId"] = change.id;
					params["childNodeCount"] = change.children.size();
					p_session->send_event("DOM.childNodeCountUpdated", params);
				}
				continue;
			}
			for (int64_t removed : change.removed) {
				Dictionary params;
				params["parentNodeId"] = change.id;
				params["nodeId"] = removed;
				p_session->send_event("DOM.childNodeRemoved", params);
			}
			int64_t previous = 0;
			for (NodeId c : change.children) {
				if (p_diff.old_of_new[c] == INVALID_NODE) {
					Dictionary params;
					params["parentNodeId"] = change.id;
					params["previousNodeId"] = previous;
					params["node"] = cdp_describe_node(*p_session, dom, c, -1);
					p_session->send_event("DOM.childNodeInserted", params);
				}
				previous = node_to_id(c);
			}
		}
	});
	// Attributes and text of the nodes that stayed.
	_send_changes(p_old, p_new, &p_diff);
}

void HtmlUICdp::document_reloaded() {
	if ((!emulations.is_empty() || !client_overlays.is_empty()) && editor->path != emulation_path) {
		// Another page: what the clients asked of the last one is put back.
		emulations.clear();
		client_overlays.clear();
		_apply_emulation();
	}
	map_valid = false;
	dom_by_source.clear();
	loaded_source = editor->source;
	mark_at.clear();
	mark_length.clear();
	leaf_by_begin.clear();
	if (!server.is_listening() || server.get_session_count() == 0) {
		// Every node id a client may come to hold is of the document it fetches then.
		epoch++;
		snapshot_valid = false;
		_forget_ids();
		client_overlays.clear();
		overlay_reloads = editor->stats.reloads;
		return;
	}
	Vector<NodeSnapshot> now;
	_take_snapshot(now);
	if (snapshot_valid && CdpTreeDiff::same_shape(snapshot, now)) {
		// The same tree: the ids still name the same nodes, so the clients keep their place and are told what changed on them.
		_send_changes(snapshot, now, nullptr);
		snapshot = now;
	} else {
		CdpTreeDiff diff;
		if (snapshot_valid) {
			diff.compute(snapshot, now);
		}
		if (snapshot_valid && diff.ok) {
			// Other nodes, but some of the old ones are still there: the clients are told what went and what came.
			_send_structure(snapshot, now, diff);
			snapshot = now;
			// The selection is told again: it may be a node that is new.
			told_node_id = 0;
		} else {
			// Nothing to tell the old document from the new one: every node id the clients hold is of the old document.
			epoch++;
			snapshot = now;
			snapshot_valid = true;
			_forget_ids();
			told_node_id = 0;
			server.for_each_session([&](CdpSession *p_session) {
				p_session->reset_document_state();
				p_session->set_document_epoch(epoch);
			});
			server.broadcast_event("DOM.documentUpdated", Dictionary());
		}
	}
	// The screen selects again after a reload; the clients are told once it has.
	if (editor->selected_node >= 0) {
		selection_pending = true;
	}
	server.get_css().sync(server, *this, edit_origin);
	cdp_accessibility_document_reloaded(server, *this);
	// The overlays follow their elements to the new page: the ids are the clients' now, and what was drawn from the old ones is drawn again.
	overlay_reloads = editor->stats.reloads;
	if (!client_overlays.is_empty()) {
		_prune_overlays();
		_refresh_layout_overlays();
	}
}

// ---- The listener ----

void HtmlUICdp::settings_changed() {
	EditorSettings *settings = EditorSettings::get_singleton();
	if (!settings) {
		return;
	}
	const bool enabled = settings->has_setting(SETTING_ENABLE) && bool(settings->get_setting(SETTING_ENABLE));
	const int port = settings->has_setting(SETTING_PORT) ? int(settings->get_setting(SETTING_PORT)) : 9333;
	if (!enabled) {
		failed_port = 0;
		if (server.is_listening()) {
			server.stop();
			print_line("UI screen: DevTools listener stopped.");
		}
		editor->set_process(false);
		return;
	}
	if ((server.is_listening() && server.get_port() == port) || failed_port == port) {
		return;
	}
	const Error err = server.start(port, this);
	failed_port = err == OK ? 0 : port; // Not tried again on every unrelated setting change.
	if (err != OK) {
		WARN_PRINT(vformat("The UI screen could not listen for Chrome DevTools on 127.0.0.1:%d (%s). Is the port in use? It is set in the editor settings, Network > Html UI Devtools.", port, error_names[err]));
		editor->set_process(false);
		return;
	}
	editor->set_process(true);
	print_line(vformat("UI screen: Chrome DevTools listening on 127.0.0.1:%d.", port));
}

void HtmlUICdp::poll() {
	if (!server.is_listening()) {
		return;
	}
	server.poll();
	cdp_console_deliver(server, *this); // what the page's console gained since the last frame
	cdp_animation_deliver(server, *this);
	cdp_performance_deliver(server, *this);
	if (!snapshot_valid && server.get_session_count() > 0) {
		// A client has fetched the document the page has now.
		_take_snapshot(snapshot);
		snapshot_valid = true;
	}
	if (selection_pending && server.get_session_count() > 0) {
		_send_selection();
	} else if (server.get_session_count() == 0) {
		selection_pending = false;
	}
}

Dictionary HtmlUICdp::get_state() const {
	Dictionary d;
	d["listening"] = server.is_listening();
	d["port"] = server.get_port();
	d["sessions"] = server.get_session_count();
	d["connections"] = server.get_connection_count();
	d["target_id"] = server.get_target_id();
	d["remote_pick"] = remote_pick;
	d["epoch"] = epoch;
	PackedStringArray unknown;
	for (const String &m : server.get_unknown_methods()) {
		unknown.push_back(m);
	}
	d["unknown_methods"] = unknown;
	return d;
}
