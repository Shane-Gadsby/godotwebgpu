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

namespace HtmlUI {

// The Overlay domain: the highlight and the pick mode are the preview's own (the screen's overlay and its pick button), so what
// DevTools shows is what the UI screen shows. The grid and flex overlays (setShowGridOverlays, setShowFlexOverlays) are a later stage's:
// the preview already draws them (HtmlUILayoutOverlay), and for now they are accepted and ignored.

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

static void _overlay_highlight_node(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node;
	if (_highlight_target(p_session, p_params, node, r_response)) {
		p_session.get_page()->highlight_node(node);
	}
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
}

static void _empty(CdpSession &, const Dictionary &, CdpResponse &) {}

void cdp_register_overlay(CdpMethodTable &r_methods) {
	r_methods["Overlay.enable"] = _overlay_enable;
	r_methods["Overlay.disable"] = _overlay_disable;
	r_methods["Overlay.highlightNode"] = _overlay_highlight_node;
	r_methods["Overlay.hideHighlight"] = _overlay_hide_highlight;
	r_methods["Overlay.setInspectMode"] = _overlay_set_inspect_mode;
	// The older spelling of the same two commands.
	r_methods["DOM.highlightNode"] = _overlay_highlight_node;
	r_methods["DOM.hideHighlight"] = _overlay_hide_highlight;

	const char *ignored[] = {
		"Overlay.setShowGridOverlays", "Overlay.setShowFlexOverlays", "Overlay.setShowScrollSnapOverlays",
		"Overlay.setShowContainerQueryOverlays", "Overlay.setShowIsolatedElements", "Overlay.setShowViewportSizeOnResize",
		"Overlay.setShowAdHighlights", "Overlay.setShowDebugBorders", "Overlay.setShowFPSCounter", "Overlay.setShowPaintRects",
		"Overlay.setShowLayoutShiftRegions", "Overlay.setShowScrollBottleneckRects", "Overlay.setShowHitTestBorders",
		"Overlay.setShowWebVitals", "Overlay.setPausedInDebuggerMessage", "Overlay.setShowHinge", "Overlay.setShowWindowControlsOverlay"
	};
	for (const char *name : ignored) {
		r_methods[name] = _empty;
	}
}

} // namespace HtmlUI
