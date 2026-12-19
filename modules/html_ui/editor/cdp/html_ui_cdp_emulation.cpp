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
	if (changed) {
		_refresh_layout_overlays();
	}
}

void HtmlUICdp::_prune_overlays() {
	// An element that is gone has no overlay; the id of one the clients were not told of again is no id at all.
	for (ClientOverlays &c : client_overlays) {
		for (int i = c.grids.size() - 1; i >= 0; i--) {
			NodeId n;
			if (!id_to_node(c.grids[i].id, n)) {
				c.grids.remove_at(i);
			}
		}
		for (int i = c.flexes.size() - 1; i >= 0; i--) {
			NodeId n;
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
			NodeId node;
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
			NodeId node;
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

// ---- Emulation ----

CdpEmulation HtmlUICdp::get_emulation(uint32_t p_connection) {
	for (const ClientEmulation &e : emulations) {
		if (e.connection == p_connection) {
			return e.state;
		}
	}
	return CdpEmulation();
}

// What a client asks for one setting, as a number (-1: nothing).
int64_t HtmlUICdp::_emulated_value(const CdpEmulation &p_state, int p_setting) {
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

void HtmlUICdp::set_emulation(uint32_t p_connection, const CdpEmulation &p_emulation) {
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
		emulation_path = editor->path;
	}
	_apply_emulation();
}

// The preview shows, for each setting, what the client that asked for it last wants; with none asking, what it had.
void HtmlUICdp::_apply_emulation() {
	HtmlView *view = Object::cast_to<HtmlView>(editor->view);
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
		editor->_set_emulated_size(metrics, width, height);
	}
	if (view) {
		view->update_now();
	}
	_refresh_layout_overlays();
}
