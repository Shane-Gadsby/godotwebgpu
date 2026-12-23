/**************************************************************************/
/*  cdp_view_page.cpp                                                     */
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

#include "cdp_view_page.h"

#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_session.h"

namespace HtmlUI {

static const String SOURCE_MARK = "data-hu-n";

// ---- Node ids ----

void CdpViewPage::_forget_ids() {
	id_by_node.clear();
	node_by_id.clear();
	id_generations.clear();
}

int64_t CdpViewPage::node_to_id(NodeId p_node) {
	HtmlView *view = get_view();
	if (!view || !view->get_dom().is_alive(p_node)) {
		return 0;
	}
	if (p_node >= (NodeId)id_by_node.size()) {
		id_by_node.resize_initialized(MAX<int64_t>(view->get_dom().size(), (int64_t)p_node + 1));
	}
	if (id_generations.size() < id_by_node.size()) {
		id_generations.resize_initialized(id_by_node.size());
	}
	const uint32_t generation = view->get_dom().get(p_node).generation;
	if (_ids_have_generations() && id_by_node[p_node] != 0 && id_generations[p_node] != generation) {
		_ids_stale();
		if (p_node >= (NodeId)id_by_node.size() || p_node >= (NodeId)id_generations.size()) {
			return 0;
		}
		if (id_by_node[p_node] != 0 && id_generations[p_node] != generation) {
			node_by_id.erase(id_by_node[p_node]);
			id_by_node.write[p_node] = 0;
		}
	}
	if (id_by_node[p_node] == 0) {
		id_generations.write[p_node] = generation;
		id_by_node.write[p_node] = next_id++;
		node_by_id[id_by_node[p_node]] = p_node;
	}
	return id_by_node[p_node];
}

bool CdpViewPage::id_to_node(int64_t p_id, NodeId &r_node) {
	HtmlView *view = get_view();
	HashMap<int64_t, NodeId>::ConstIterator it = node_by_id.find(p_id);
	if (!view || !it || !view->get_dom().is_alive(it->value)) {
		return false;
	}
	if (_ids_have_generations() && (it->value >= (NodeId)id_generations.size() || id_generations[it->value] != view->get_dom().get(it->value).generation)) {
		return false; // Another node is in its place.
	}
	r_node = it->value;
	return true;
}

// ---- What the clients know of the document ----

void CdpViewPage::_take_snapshot(Vector<NodeSnapshot> &r_snapshot) {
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
		n.generation = node.generation;
		n.internal = node.internal;
		n.tag = node.tag;
		n.parent = node.parent;
		n.first_child = node.first_child;
		n.next = node.next_sibling;
		n.listed = !node.internal && (node.type != NODE_TEXT || !node.text.strip_edges().is_empty());
		if (node.type == NODE_TEXT || node.type == NODE_COMMENT) {
			n.text = node.text;
		} else if (node.type == NODE_ELEMENT) {
			dom.materialize_style_text(i);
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
void CdpViewPage::_send_changes(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new, const CdpTreeDiff *p_diff) {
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
void CdpViewPage::_send_structure(const Vector<NodeSnapshot> &p_old, const Vector<NodeSnapshot> &p_new, const CdpTreeDiff &p_diff) {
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
	id_generations.clear();
	id_generations.resize_initialized(p_new.size());
	for (int n = 0; n < p_new.size(); n++) {
		NodeId o = p_diff.old_of_new[n];
		if (o == INVALID_NODE && _ids_have_generations() && n < p_old.size() && p_new[n].alive && !p_new[n].listed && p_old[n].alive && !p_old[n].listed && p_old[n].generation == p_new[n].generation) {
			o = n; // White space the clients are not sent, which an undo may name as the place an element was before.
		}
		if (o != INVALID_NODE && o < (NodeId)old_ids.size() && old_ids[o] != 0) {
			id_by_node.write[n] = old_ids[o];
			id_generations.write[n] = p_new[n].generation;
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

// ---- Emulation ----

void CdpViewPage::_drop_emulation(uint32_t p_connection) {
	bool emulated = false;
	for (int i = emulations.size() - 1; i >= 0; i--) {
		if (emulations[i].connection == p_connection) {
			emulations.remove_at(i);
			emulated = true;
		}
	}
	if (emulated) {
		_apply_emulation();
	}
}

CdpEmulation CdpViewPage::get_emulation(uint32_t p_connection) {
	for (const ClientEmulation &e : emulations) {
		if (e.connection == p_connection) {
			return e.state;
		}
	}
	return CdpEmulation();
}

// What a client asks for one setting, as a number (-1: nothing).
int64_t CdpViewPage::_emulated_value(const CdpEmulation &p_state, int p_setting) {
	switch (p_setting) {
		case EMULATED_SCHEME:
			return p_state.color_scheme;
		case EMULATED_MOTION:
			return p_state.reduced_motion;
		case EMULATED_CONTRAST:
			return p_state.contrast;
		case EMULATED_FORCED:
			return p_state.forced_colors;
		case EMULATED_VISION:
			return p_state.color_vision;
		case EMULATED_RATIO:
			return p_state.pixel_ratio > 0 ? (int64_t)(p_state.pixel_ratio * 1000) : -1;
		default:
			return p_state.metrics ? (int64_t)p_state.width * 100000 + p_state.height : -1;
	}
}

void CdpViewPage::set_emulation(uint32_t p_connection, const CdpEmulation &p_emulation) {
	ClientEmulation entry;
	entry.connection = p_connection;
	for (int i = emulations.size() - 1; i >= 0; i--) {
		if (emulations[i].connection == p_connection) {
			entry = emulations[i];
			emulations.remove_at(i);
		}
	}
	// A setting the client changed is now its latest; one it asked for again with the same value is not a change, so a client that
	// repeats itself does not take a setting from the client that changed it after.
	for (int s = 0; s < EMULATED_COUNT; s++) {
		const int64_t now = _emulated_value(p_emulation, s);
		if (now >= 0 && now != _emulated_value(entry.state, s)) {
			entry.serials[s] = ++emulation_serial;
		}
	}
	entry.state = p_emulation;
	if (!p_emulation.is_empty()) {
		emulations.push_back(entry);
		_emulation_asked();
	}
	_apply_emulation();
}

// The preview shows, for each setting, what the client that asked for it last wants; with none asking, what it had.
void CdpViewPage::_apply_emulation() {
	HtmlView *view = _emulated_view();
	// One entry per setting of CdpEmulation that is one value: 0 colour scheme, 1 reduced motion, 2 contrast, 3 forced colours, 4 vision.
	for (int s = 0; s < 5; s++) {
		int value = -1;
		uint64_t best = 0;
		for (const ClientEmulation &e : emulations) {
			const int64_t v = _emulated_value(e.state, s);
			if (v >= 0 && e.serials[s] >= best) {
				best = e.serials[s];
				value = v;
			}
		}
		if (!view) {
			continue;
		}
		int current = 0;
		switch (s) {
			case 0:
				current = view->get_color_scheme();
				break;
			case 1:
				current = view->get_reduced_motion();
				break;
			case 2:
				current = view->get_contrast();
				break;
			case 3:
				current = view->get_forced_colors();
				break;
			default:
				current = view->get_color_vision();
				break;
		}
		if (value >= 0 && !applied[s]) {
			applied[s] = true;
			baseline[s] = current;
		} else if (value < 0 && applied[s]) {
			applied[s] = false;
			value = baseline[s];
		}
		if (value < 0 || value == current) {
			continue;
		}
		switch (s) {
			case 0:
				view->set_color_scheme((HtmlView::ColorScheme)value);
				break;
			case 1:
				view->set_reduced_motion((HtmlView::MotionPreference)value);
				break;
			case 2:
				view->set_contrast((HtmlView::ContrastPreference)value);
				break;
			case 3:
				view->set_forced_colors((HtmlView::ForcedColors)value);
				break;
			default:
				view->set_color_vision((HtmlView::ColorVision)value);
				break;
		}
	}
	// The device pixel ratio: only what the page reads (media queries, image-set(), SVG), not a bigger preview.
	{
		float ratio = 0;
		uint64_t best = 0;
		for (const ClientEmulation &e : emulations) {
			if (e.state.pixel_ratio > 0 && e.serials[EMULATED_RATIO] >= best) {
				best = e.serials[EMULATED_RATIO];
				ratio = e.state.pixel_ratio;
			}
		}
		if (view) {
			if (ratio > 0) {
				if (!applied[5]) {
					applied[5] = true;
					baseline_ratio = view->get_raster_scale();
				}
				view->set_raster_scale(ratio);
			} else if (applied[5]) {
				applied[5] = false;
				view->set_raster_scale(baseline_ratio);
			}
		}
	}
	// The size.
	{
		bool metrics = false;
		int width = 0, height = 0;
		uint64_t best = 0;
		for (const ClientEmulation &e : emulations) {
			if (e.state.metrics && e.serials[EMULATED_SIZE] >= best) {
				best = e.serials[EMULATED_SIZE];
				metrics = true;
				width = e.state.width;
				height = e.state.height;
			}
		}
		_set_emulated_size(metrics, width, height);
	}
	if (view) {
		view->update_now();
	}
	_emulation_applied();
}

} // namespace HtmlUI
