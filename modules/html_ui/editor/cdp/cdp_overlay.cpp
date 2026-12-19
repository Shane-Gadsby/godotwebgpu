/**************************************************************************/
/*  cdp_overlay.cpp                                                       */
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
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_session.h"

#include "core/math/math_funcs.h"
#include "core/templates/hash_set.h"

namespace HtmlUI {

static const int MAX_OVERLAYS = 256;

// The Overlay domain: the highlight and the pick mode are the preview's own (the screen's overlay and its pick button), so what
// DevTools shows is what the UI screen shows. The grid and flex overlays (setShowGridOverlays, setShowFlexOverlays) are the Layout
// pane's own too (HtmlUILayoutOverlay): the page draws them over the ones the user ticked there, for the elements a client names, and
// takes them away when the client disables the domain or leaves. What the screen cannot show (scroll snap and container query overlays,
// isolated elements, the hinge and the window controls) answers an error when a client asks for one and is fine with an empty list, so
// the client is not told it works. What is accepted and does nothing is listed at the end of this file, each for a reason.

static bool _highlight_target(CdpSession &p_session, const Dictionary &p_params, NodeId &r_node, CdpResponse &r_response) {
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
	HtmlView *view = p_session.get_page()->get_view();
	if (!view || !p_session.get_page()->id_to_node(id, r_node) || !view->get_dom().is_alive(r_node)) {
		r_response.fail(CDP_ERROR_SERVER, "No node with given id found");
		return false;
	}
	return true;
}

// What the screen's highlight can show of Chrome's highlightConfig: whether the name tag is drawn (showInfo) and the colours of the four
// layers of the box. A colour is {r, g, b, a} with 0 to 255 and a 0 to 1.
static bool _parse_color(const Variant *p_value, Color &r_color) {
	if (!p_value || p_value->get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary d = *p_value;
	double r = 0, g = 0, b = 0, a = 1;
	if (!cdp_get_number(d, "r", r) || !cdp_get_number(d, "g", g) || !cdp_get_number(d, "b", b)) {
		return false;
	}
	cdp_get_number(d, "a", a);
	if (!Math::is_finite(r) || !Math::is_finite(g) || !Math::is_finite(b) || !Math::is_finite(a)) {
		return false;
	}
	r_color = Color(CLAMP(r, 0.0, 255.0) / 255.0, CLAMP(g, 0.0, 255.0) / 255.0, CLAMP(b, 0.0, 255.0) / 255.0, CLAMP(a, 0.0, 1.0));
	return true;
}

static void _overlay_highlight_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node;
	if (!_highlight_target(p_session, p_params, node, r_response)) {
		return;
	}
	CdpHighlightStyle style;
	const Variant *config = p_params.getptr("highlightConfig");
	if (config && config->get_type() != Variant::DICTIONARY) {
		r_response.fail_params("highlightConfig must be an object");
		return;
	}
	if (config) {
		const Dictionary c = *config;
		const Variant *info = c.getptr("showInfo");
		if (info && info->get_type() == Variant::BOOL) {
			style.show_info = bool(*info);
		}
		const char *keys[4] = { "marginColor", "borderColor", "paddingColor", "contentColor" };
		for (int i = 0; i < 4; i++) {
			style.has_colors[i] = _parse_color(c.getptr(keys[i]), style.colors[i]);
		}
	}
	p_session.get_page()->highlight_node(node, style);
}

static void _overlay_hide_highlight(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.get_page()->hide_highlight();
}

static void _overlay_set_inspect_mode(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const String mode = cdp_get_string(p_params, "mode");
	if (mode.is_empty()) {
		r_response.fail_params("mode must be a string");
		return;
	}
	p_session.get_page()->set_inspect_mode(mode == "searchForNode" || mode == "searchForUAShadowDOM");
	if (mode == "none") {
		p_session.get_page()->hide_highlight();
	}
}

static void _overlay_enable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("Overlay", true);
}

static void _overlay_disable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("Overlay", false);
	p_session.get_page()->clear_overlays(p_session.get_connection_id());
}

// The node a grid or flex overlay is for. The id is the one the client holds: it names the same element through every edit.
static bool _overlay_node(CdpSession &p_session, const Variant &p_entry, int64_t &r_id, Dictionary &r_entry, CdpResponse &r_response) {
	if (p_entry.get_type() != Variant::DICTIONARY) {
		r_response.fail_params("each overlay must be an object with a nodeId");
		return false;
	}
	r_entry = p_entry;
	if (!cdp_get_int(r_entry, "nodeId", r_id) || r_id <= 0) {
		r_response.fail_params("nodeId must be a node id");
		return false;
	}
	NodeId node;
	HtmlView *view = p_session.get_page()->get_view();
	if (!view || !p_session.get_page()->id_to_node(r_id, node) || !view->get_dom().is_alive(node) || view->get_dom().get(node).type != NODE_ELEMENT) {
		r_response.fail(CDP_ERROR_SERVER, "No node with given id found");
		return false;
	}
	return true;
}

static bool _overlay_list(const Dictionary &p_params, const char *p_key, Array &r_list, CdpResponse &r_response) {
	const Variant *list = p_params.getptr(p_key);
	if (!list || list->get_type() != Variant::ARRAY) {
		r_response.fail_params(String(p_key) + " must be an array");
		return false;
	}
	r_list = *list;
	if (r_list.size() > MAX_OVERLAYS) {
		r_response.fail_params(vformat("at most %d overlays at a time", MAX_OVERLAYS));
		return false;
	}
	return true;
}

static void _overlay_set_show_grid_overlays(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Array list;
	if (!_overlay_list(p_params, "gridNodeHighlightConfigs", list, r_response)) {
		return;
	}
	Vector<CdpGridOverlay> overlays;
	HashSet<int64_t> seen;
	for (int i = 0; i < list.size(); i++) {
		Dictionary entry;
		CdpGridOverlay overlay;
		if (!_overlay_node(p_session, list[i], overlay.id, entry, r_response)) {
			return;
		}
		const Variant *config = entry.getptr("gridHighlightConfig");
		if (!config || config->get_type() != Variant::DICTIONARY) {
			r_response.fail_params("gridHighlightConfig must be an object");
			return;
		}
		const Dictionary c = *config;
		// The screen's setting of the line labels is one choice of three; Chrome's are two flags.
		const bool names = cdp_get_bool(c, "showLineNames");
		const bool numbers = cdp_get_bool(c, "showPositiveLineNumbers") || cdp_get_bool(c, "showNegativeLineNumbers");
		overlay.line_labels = names ? 2 : (numbers ? 1 : 0);
		overlay.track_sizes = cdp_get_bool(c, "showTrackSizes");
		overlay.area_names = cdp_get_bool(c, "showAreaNames");
		overlay.extend_lines = cdp_get_bool(c, "showGridExtensionLines");
		const char *color_keys[3] = { "gridBorderColor", "rowLineColor", "columnLineColor" };
		for (int k = 0; k < 3 && !overlay.has_color; k++) {
			overlay.has_color = _parse_color(c.getptr(color_keys[k]), overlay.color);
		}
		if (seen.has(overlay.id)) {
			continue; // The same element twice: once.
		}
		seen.insert(overlay.id);
		overlays.push_back(overlay);
	}
	p_session.get_page()->set_grid_overlays(p_session.get_connection_id(), overlays);
}

static void _overlay_set_show_flex_overlays(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Array list;
	if (!_overlay_list(p_params, "flexNodeHighlightConfigs", list, r_response)) {
		return;
	}
	Vector<CdpFlexOverlay> overlays;
	HashSet<int64_t> seen;
	for (int i = 0; i < list.size(); i++) {
		Dictionary entry;
		CdpFlexOverlay overlay;
		if (!_overlay_node(p_session, list[i], overlay.id, entry, r_response)) {
			return;
		}
		const Variant *config = entry.getptr("flexContainerHighlightConfig");
		if (!config || config->get_type() != Variant::DICTIONARY) {
			r_response.fail_params("flexContainerHighlightConfig must be an object");
			return;
		}
		const Variant *border = Dictionary(*config).getptr("containerBorder");
		if (border && border->get_type() == Variant::DICTIONARY) {
			overlay.has_color = _parse_color(Dictionary(*border).getptr("color"), overlay.color);
		}
		if (seen.has(overlay.id)) {
			continue;
		}
		seen.insert(overlay.id);
		overlays.push_back(overlay);
	}
	p_session.get_page()->set_flex_overlays(p_session.get_connection_id(), overlays);
}

static void _empty(CdpSession &, const Dictionary &, CdpResponse &) {}

// Overlays the preview has nothing to draw: asking for none is fine (it is how a client takes them away), asking for one is an error.
template <const char *KEY>
static void _only_none(CdpSession &, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *list = p_params.getptr(KEY);
	if (list && list->get_type() != Variant::ARRAY && list->get_type() != Variant::DICTIONARY) {
		r_response.fail_params(String(KEY) + " has the wrong type");
	} else if (list && (list->get_type() == Variant::ARRAY ? Array(*list).size() > 0 : true)) {
		r_response.fail(CDP_ERROR_SERVER, "this overlay is not supported by the preview");
	}
}
static const char SCROLL_SNAP_KEY[] = "scrollSnapHighlightConfigs";
static const char CONTAINER_QUERY_KEY[] = "containerQueryHighlightConfigs";
static const char ISOLATED_KEY[] = "isolatedElementHighlightConfigs";
static const char HINGE_KEY[] = "hingeConfig";
static const char WINDOW_CONTROLS_KEY[] = "windowControlsOverlayConfig";

void cdp_register_overlay(CdpMethodTable &r_methods) {
	r_methods["Overlay.enable"] = _overlay_enable;
	r_methods["Overlay.disable"] = _overlay_disable;
	r_methods["Overlay.highlightNode"] = _overlay_highlight_node;
	r_methods["Overlay.hideHighlight"] = _overlay_hide_highlight;
	r_methods["Overlay.setInspectMode"] = _overlay_set_inspect_mode;
	r_methods["Overlay.setShowGridOverlays"] = _overlay_set_show_grid_overlays;
	r_methods["Overlay.setShowFlexOverlays"] = _overlay_set_show_flex_overlays;
	r_methods["Overlay.setShowScrollSnapOverlays"] = _only_none<SCROLL_SNAP_KEY>;
	r_methods["Overlay.setShowContainerQueryOverlays"] = _only_none<CONTAINER_QUERY_KEY>;
	r_methods["Overlay.setShowIsolatedElements"] = _only_none<ISOLATED_KEY>;
	r_methods["Overlay.setShowHinge"] = _only_none<HINGE_KEY>;
	r_methods["Overlay.setShowWindowControlsOverlay"] = _only_none<WINDOW_CONTROLS_KEY>;
	// The older spelling of the same two commands.
	r_methods["DOM.highlightNode"] = _overlay_highlight_node;
	r_methods["DOM.hideHighlight"] = _overlay_hide_highlight;

	// Accepted and doing nothing, because there is nothing for the preview to draw or the answer is the same: the debugging overlays of a
	// browser's compositor (frame rate, paint rects, layout shifts, scroll bottlenecks, hit test borders, web vitals, ads), the viewport size
	// shown while resizing, the paused-in-debugger message (there is no debugger).
	const char *ignored[] = {
		"Overlay.setShowViewportSizeOnResize", "Overlay.setShowAdHighlights", "Overlay.setShowDebugBorders", "Overlay.setShowFPSCounter",
		"Overlay.setShowPaintRects", "Overlay.setShowLayoutShiftRegions", "Overlay.setShowScrollBottleneckRects", "Overlay.setShowHitTestBorders",
		"Overlay.setShowWebVitals", "Overlay.setPausedInDebuggerMessage"
	};
	for (const char *name : ignored) {
		r_methods[name] = _empty;
	}
}

} // namespace HtmlUI
