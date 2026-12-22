/**************************************************************************/
/*  html_ui_cdp_emulation.cpp                                             */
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

#include "../../view/html_view.h"
#include "../html_ui_editor_plugin.h"
#include "../html_ui_layout_pane.h"
#include "html_ui_cdp.h"

using namespace HtmlUI;

// The screen's half of the Overlay domain's grid and flex overlays and of the Emulation domain (DESIGN.md, "Chrome DevTools"): what a
// client asked is kept per client, and the preview shows the sum of what the clients ask. Overlays are drawn by the screen's own layout
// overlay; emulation changes the preview's size and its view's preferences, and nothing else: never a file, the project, the undo history
// or an editor setting.

// ---- Overlays ----

void HtmlUICdp::_drop_client(uint32_t p_connection) {
	bool changed = false;
	for (int i = client_overlays.size() - 1; i >= 0; i--) {
		if (client_overlays[i].connection == p_connection) {
			client_overlays.remove_at(i);
			changed = true;
		}
	}
	_drop_emulation(p_connection);
	if (changed) {
		_refresh_layout_overlays();
	}
}

void HtmlUICdp::_prune_overlays() {
	// An element that is gone has no overlay; the id of one the clients were not told of again is no id at all.
	for (ClientOverlays &c : client_overlays) {
		for (int i = c.grids.size() - 1; i >= 0; i--) {
			NodeId n = INVALID_NODE;
			if (!id_to_node(c.grids[i].id, n)) {
				c.grids.remove_at(i);
			}
		}
		for (int i = c.flexes.size() - 1; i >= 0; i--) {
			NodeId n = INVALID_NODE;
			if (!id_to_node(c.flexes[i].id, n)) {
				c.flexes.remove_at(i);
			}
		}
	}
	for (int i = client_overlays.size() - 1; i >= 0; i--) {
		if (client_overlays[i].grids.is_empty() && client_overlays[i].flexes.is_empty()) {
			client_overlays.remove_at(i);
		}
	}
}

HtmlView *HtmlUICdp::_emulated_view() {
	return Object::cast_to<HtmlView>(editor->view); // The preview, with a page open or not: what it had is put back.
}

void HtmlUICdp::_set_emulated_size(bool p_on, int p_width, int p_height) {
	editor->_set_emulated_size(p_on, p_width, p_height);
}

void HtmlUICdp::_emulation_asked() {
	emulation_path = editor->path;
}

void HtmlUICdp::_refresh_layout_overlays() {
	editor->_refresh_layout();
}

template <typename T>
static int _client_index(const Vector<T> &p_list, uint32_t p_connection) {
	for (int i = 0; i < p_list.size(); i++) {
		if (p_list[i].connection == p_connection) {
			return i;
		}
	}
	return -1;
}

void HtmlUICdp::set_grid_overlays(uint32_t p_connection, const Vector<CdpGridOverlay> &p_overlays) {
	int at = _client_index(client_overlays, p_connection);
	ClientOverlays c = at >= 0 ? client_overlays[at] : ClientOverlays();
	c.connection = p_connection;
	c.grids = p_overlays;
	if (at >= 0) {
		client_overlays.remove_at(at);
	}
	if (!c.grids.is_empty() || !c.flexes.is_empty()) {
		client_overlays.push_back(c); // The client that asked last is last: its settings are the ones drawn.
		emulation_path = editor->path;
	}
	_refresh_layout_overlays();
}

void HtmlUICdp::set_flex_overlays(uint32_t p_connection, const Vector<CdpFlexOverlay> &p_overlays) {
	int at = _client_index(client_overlays, p_connection);
	ClientOverlays c = at >= 0 ? client_overlays[at] : ClientOverlays();
	c.connection = p_connection;
	c.flexes = p_overlays;
	if (at >= 0) {
		client_overlays.remove_at(at);
	}
	if (!c.grids.is_empty() || !c.flexes.is_empty()) {
		client_overlays.push_back(c);
		emulation_path = editor->path;
	}
	_refresh_layout_overlays();
}

void HtmlUICdp::clear_overlays(uint32_t p_connection) {
	const int at = _client_index(client_overlays, p_connection);
	if (at >= 0) {
		client_overlays.remove_at(at);
		_refresh_layout_overlays();
	}
}

void HtmlUICdp::get_layout_request(LayoutRequest &r_request) {
	r_request = LayoutRequest();
	// Until the clients' ids have been made to follow the reload of the page that just happened, they name nothing reliable.
	if (client_overlays.is_empty() || overlay_reloads != (uint32_t)editor->stats.reloads) {
		return;
	}
	for (const ClientOverlays &c : client_overlays) {
		for (const CdpGridOverlay &g : c.grids) {
			NodeId node = INVALID_NODE;
			if (!id_to_node(g.id, node)) {
				continue;
			}
			const int source = _own_source_node(node);
			if (source < 0) {
				continue;
			}
			LayoutItem item;
			item.node = source;
			item.has_color = g.has_color;
			item.color = g.color;
			r_request.grids.push_back(item);
			r_request.has_settings = true;
			r_request.line_labels = g.line_labels;
			r_request.track_sizes = g.track_sizes;
			r_request.area_names = g.area_names;
			r_request.extend_lines = g.extend_lines;
		}
		for (const CdpFlexOverlay &f : c.flexes) {
			NodeId node = INVALID_NODE;
			if (!id_to_node(f.id, node)) {
				continue;
			}
			const int source = _own_source_node(node);
			if (source < 0) {
				continue;
			}
			LayoutItem item;
			item.node = source;
			item.has_color = f.has_color;
			item.color = f.color;
			r_request.flexes.push_back(item);
		}
	}
}
