/**************************************************************************/
/*  cdp_browser.cpp                                                       */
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

#include "cdp_domains.h"

#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "../../view/html_view.h"

#include "core/version.h"

namespace HtmlUI {

// The commands the frontend sends while it starts, and the ones it only sends to switch a domain on. A command the page has nothing to
// say to answers an empty result; a command that would need JavaScript, or a domain a later stage adds, is not registered, and an
// unregistered command answers a proper "wasn't found" error.

static void _empty(CdpSession &, const Dictionary &, CdpResponse &) {}

static Dictionary _frame(CdpSession &p_session) {
	CdpPage *page = p_session.get_page();
	Dictionary frame;
	const String id = p_session.get_server()->get_target_id();
	frame["id"] = id;
	frame["loaderId"] = id;
	frame["url"] = page->get_page_url();
	frame["domainAndRegistry"] = "";
	frame["securityOrigin"] = "file://";
	frame["mimeType"] = "text/html";
	frame["secureContextType"] = "InsecureScheme";
	frame["crossOriginIsolatedContextType"] = "NotIsolated";
	frame["gatedAPIFeatures"] = Array();
	return frame;
}

static Dictionary _target_info(CdpSession &p_session) {
	Dictionary info;
	info["targetId"] = p_session.get_server()->get_target_id();
	info["type"] = "page";
	info["title"] = p_session.get_page()->get_page_title();
	info["url"] = p_session.get_page()->get_page_url();
	info["attached"] = true;
	info["canAccessOpener"] = false;
	return info;
}

static void _browser_get_version(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	r_response.result["protocolVersion"] = "1.3";
	r_response.result["product"] = "Godot/" + String(GODOT_VERSION_FULL_BUILD);
	r_response.result["revision"] = "";
	r_response.result["userAgent"] = "Godot UI main screen";
	r_response.result["jsVersion"] = "";
}

static void _target_get_targets(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Array infos;
	infos.push_back(_target_info(p_session));
	r_response.result["targetInfos"] = infos;
}

static void _target_get_target_info(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	r_response.result["targetInfo"] = _target_info(p_session);
}

static void _page_get_frame_tree(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Dictionary tree;
	tree["frame"] = _frame(p_session);
	r_response.result["frameTree"] = tree;
}

static void _page_get_resource_tree(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Dictionary tree;
	tree["frame"] = _frame(p_session);
	tree["resources"] = Array();
	r_response.result["frameTree"] = tree;
}

static void _page_get_navigation_history(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Dictionary entry;
	entry["id"] = 1;
	entry["url"] = p_session.get_page()->get_page_url();
	entry["userTypedURL"] = p_session.get_page()->get_page_url();
	entry["title"] = p_session.get_page()->get_page_title();
	entry["transitionType"] = "typed";
	Array entries;
	entries.push_back(entry);
	r_response.result["currentIndex"] = 0;
	r_response.result["entries"] = entries;
}

static void _page_get_layout_metrics(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view = p_session.get_page()->get_view();
	const Size2 size = view ? view->get_size() : Size2();
	Dictionary viewport;
	viewport["pageX"] = 0;
	viewport["pageY"] = 0;
	viewport["clientWidth"] = (int)size.x;
	viewport["clientHeight"] = (int)size.y;
	Dictionary visual = viewport.duplicate();
	visual["offsetX"] = 0;
	visual["offsetY"] = 0;
	visual["scale"] = 1;
	visual["zoom"] = 1;
	Dictionary content;
	content["x"] = 0;
	content["y"] = 0;
	content["width"] = size.x;
	content["height"] = size.y;
	r_response.result["layoutViewport"] = viewport;
	r_response.result["visualViewport"] = visual;
	r_response.result["contentSize"] = content;
	r_response.result["cssLayoutViewport"] = viewport;
	r_response.result["cssVisualViewport"] = visual;
	r_response.result["cssContentSize"] = content;
}

static void _page_add_script(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	r_response.result["identifier"] = "1";
}

static void _page_installability_errors(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	r_response.result["installabilityErrors"] = Array();
}

static void _page_app_manifest(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	r_response.result["url"] = "";
	r_response.result["errors"] = Array();
}

static void _runtime_get_isolate_id(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	r_response.result["id"] = "godot-ui";
}

static void _runtime_no_javascript(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	r_response.fail(CDP_ERROR_SERVER, "A page in the UI screen has no JavaScript to run.");
}

static void _debugger_enable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	r_response.result["debuggerId"] = "godot-ui";
}

#define ENABLE_DOMAIN(m_name) \
	r_methods[m_name ".enable"] = [](CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) { p_session.set_domain_enabled(m_name, true); }; \
	r_methods[m_name ".disable"] = [](CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) { p_session.set_domain_enabled(m_name, false); };

void cdp_register_browser(CdpMethodTable &r_methods) {
	r_methods["Browser.getVersion"] = _browser_get_version;

	r_methods["Target.setAutoAttach"] = _empty;
	r_methods["Target.setDiscoverTargets"] = _empty;
	r_methods["Target.activateTarget"] = _empty;
	r_methods["Target.setRemoteLocations"] = _empty;
	r_methods["Target.getTargets"] = _target_get_targets;
	r_methods["Target.getTargetInfo"] = _target_get_target_info;

	ENABLE_DOMAIN("Page")
	r_methods["Page.getFrameTree"] = _page_get_frame_tree;
	r_methods["Page.getResourceTree"] = _page_get_resource_tree;
	r_methods["Page.getNavigationHistory"] = _page_get_navigation_history;
	r_methods["Page.getLayoutMetrics"] = _page_get_layout_metrics;
	r_methods["Page.addScriptToEvaluateOnNewDocument"] = _page_add_script;
	r_methods["Page.removeScriptToEvaluateOnNewDocument"] = _empty;
	r_methods["Page.getInstallabilityErrors"] = _page_installability_errors;
	r_methods["Page.getAppManifest"] = _page_app_manifest;
	r_methods["Page.setLifecycleEventsEnabled"] = _empty;
	r_methods["Page.setAdBlockingEnabled"] = _empty;
	r_methods["Page.bringToFront"] = _empty;

	// No JavaScript: the console has nothing to run, and answers that.
	ENABLE_DOMAIN("Runtime")
	r_methods["Runtime.runIfWaitingForDebugger"] = _empty;
	r_methods["Runtime.getIsolateId"] = _runtime_get_isolate_id;
	r_methods["Runtime.releaseObject"] = _empty;
	r_methods["Runtime.releaseObjectGroup"] = _empty;
	r_methods["Runtime.discardConsoleEntries"] = _empty;
	r_methods["Runtime.setAsyncCallStackDepth"] = _empty;
	r_methods["Runtime.setMaxCallStackSizeToCapture"] = _empty;
	r_methods["Runtime.evaluate"] = _runtime_no_javascript;
	r_methods["Runtime.callFunctionOn"] = _runtime_no_javascript;
	r_methods["Runtime.getProperties"] = _runtime_no_javascript;

	ENABLE_DOMAIN("Inspector")
	ENABLE_DOMAIN("Log")
	r_methods["Log.clear"] = _empty;
	ENABLE_DOMAIN("Network")
	r_methods["Network.setCacheDisabled"] = _empty;
	r_methods["Network.setAttachDebugStack"] = _empty;
	ENABLE_DOMAIN("Profiler")
	ENABLE_DOMAIN("HeapProfiler")
	ENABLE_DOMAIN("Security")
	ENABLE_DOMAIN("ServiceWorker")
	ENABLE_DOMAIN("Animation")
	ENABLE_DOMAIN("Media")
	ENABLE_DOMAIN("Audits")
	ENABLE_DOMAIN("PerformanceTimeline")

	r_methods["Debugger.enable"] = _debugger_enable;
	r_methods["Debugger.disable"] = _empty;
	r_methods["Debugger.setAsyncCallStackDepth"] = _empty;
	r_methods["Debugger.setBlackboxPatterns"] = _empty;
	r_methods["Debugger.setPauseOnExceptions"] = _empty;
	r_methods["Debugger.setBreakpointsActive"] = _empty;
	r_methods["Debugger.skipAllPauses"] = _empty;

	r_methods["Emulation.setEmitTouchEventsForMouse"] = _empty;
	r_methods["Emulation.setTouchEmulationEnabled"] = _empty;
	r_methods["Emulation.setFocusEmulationEnabled"] = _empty;
	r_methods["Emulation.setEmulatedMedia"] = _empty;
	r_methods["Emulation.setAutoDarkModeOverride"] = _empty;
	r_methods["Emulation.setEmulatedVisionDeficiency"] = _empty;
}

#undef ENABLE_DOMAIN

} // namespace HtmlUI
