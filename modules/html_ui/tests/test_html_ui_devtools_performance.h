/**************************************************************************/
/*  test_html_ui_devtools_performance.h                                   */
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

#pragma once

// The DevTools server is editor code (editor/cdp/, built only in editor builds).
#ifdef TOOLS_ENABLED

#include "tests/test_macros.h"

#include "modules/html_ui/editor/cdp/cdp_domains.h"
#include "modules/html_ui/editor/cdp/cdp_performance.h"
#include "modules/html_ui/tests/test_html_ui_cdp_domains.h"
#include "modules/html_ui/view/html_view.h"

// Task 433: what the Performance and Tracing domains read from the view's updates, and the paint flashing of Overlay.setShowPaintRects,
// through the command table (editor/cdp/cdp_performance.cpp) against the view (view/html_view_devtools.cpp, get_update_sample()).

namespace TestHtmlUIDevtoolsPerformance {

using namespace HtmlUI;
using namespace TestHtmlUICdpDomains;

static const char *PERF_PAGE = "<html><head><style>#a { width: 50px; height: 20px } #b { width: 50px; height: 20px; background: red }"
							   "</style></head><body><div id='a'>a</div><div id='b' on:click='x'>b</div></body></html>";

static Fixture &with_performance(Fixture &p_f) {
	cdp_register_performance(p_f.methods);
	return p_f;
}

static void change_width(Fixture &p_f, int p_width) {
	Dom &dom = p_f.page.view->get_dom();
	dom.set_attribute(p_f.by_id("a"), "style", "width:" + itos(p_width) + "px");
	p_f.page.view->update_now();
}

static double metric(const Array &p_metrics, const String &p_name) {
	for (int i = 0; i < p_metrics.size(); i++) {
		const Dictionary m = p_metrics[i];
		if (String(m["name"]) == p_name) {
			return m["value"];
		}
	}
	return -1;
}

TEST_CASE("[HtmlUI][DevTools][Performance] the view reports what its last update did") {
	Fixture f(PERF_PAGE);
	f.page.view->update_now();
	const UpdateSample before = f.page.view->get_update_sample();
	change_width(f, 80);
	const UpdateSample after = f.page.view->get_update_sample();
	CHECK(after.serial > before.serial);
	CHECK(after.laid_out);
	CHECK(after.boxes > 2);
	CHECK(after.display_ops > 0);
	CHECK(after.layout + after.style + after.display_list + after.paint > 0);
}

TEST_CASE("[HtmlUI][DevTools][Performance] nothing is read for a client that has neither Performance nor Tracing on") {
	Fixture f(PERF_PAGE);
	with_performance(f);
	change_width(f, 80);
	cdp_performance_deliver(f.server, f.page);
	cdp_performance_deliver_session(*f.session);
	const CdpPerformanceState &state = f.session->get_performance_state();
	CHECK_FALSE(state.seen);
	CHECK(state.updates == 0);
	CHECK(state.events.is_empty());
	CHECK(f.call("Performance.getMetrics").is_error()); // not enabled
}

TEST_CASE("[HtmlUI][DevTools][Performance] the metrics count the updates after the domain was enabled") {
	Fixture f(PERF_PAGE);
	with_performance(f);
	CHECK_FALSE(f.call("Performance.enable").is_error());
	CdpResponse r = f.call("Performance.getMetrics");
	REQUIRE_FALSE(r.is_error());
	Array metrics = r.result["metrics"];
	CHECK(metric(metrics, "Documents") == 1);
	CHECK(metric(metrics, "Frames") == 1);
	CHECK(metric(metrics, "Nodes") >= 8);
	CHECK(metric(metrics, "JSEventListeners") == 1); // the on:click
	CHECK(metric(metrics, "LayoutCount") == 0);
	CHECK(metric(metrics, "TaskDuration") == 0);
	CHECK(metric(metrics, "Timestamp") > 0);
	for (int i = 0; i < 3; i++) {
		change_width(f, 80 + i * 10);
	}
	metrics = f.call("Performance.getMetrics").result["metrics"];
	CHECK(metric(metrics, "UpdateCount") >= 1);
	CHECK(metric(metrics, "LayoutCount") >= 1);
	CHECK(metric(metrics, "PaintCount") >= 1);
	CHECK(metric(metrics, "RecalcStyleCount") >= 1);
	CHECK(metric(metrics, "LayoutDuration") > 0);
	CHECK(metric(metrics, "TaskDuration") >= metric(metrics, "LayoutDuration"));
	CHECK(metric(metrics, "ScriptDuration") == 0);
	const double layouts = metric(metrics, "LayoutCount");
	metrics = f.call("Performance.getMetrics").result["metrics"]; // nothing changed since: the counters stand still
	CHECK(metric(metrics, "LayoutCount") == layouts);
	CHECK_FALSE(f.call("Performance.disable").is_error());
	CHECK(f.call("Performance.getMetrics").is_error());
}

TEST_CASE("[HtmlUI][DevTools][Performance] a trace holds a Layout and a Paint event for each update that did them, after the metadata") {
	Fixture f(PERF_PAGE);
	with_performance(f);
	CHECK_FALSE(f.call("Tracing.start").is_error());
	CHECK(f.call("Tracing.start").is_error()); // already started
	change_width(f, 90);
	cdp_performance_deliver_session(*f.session); // the poll reads the last update of the editor frame: one a poll
	change_width(f, 100);
	cdp_performance_deliver_session(*f.session);
	const CdpPerformanceState &state = f.session->get_performance_state();
	int layouts = 0, paints = 0, tasks = 0;
	for (const Dictionary &e : state.events) {
		const String name = e["name"];
		layouts += name == "Layout";
		paints += name == "Paint";
		tasks += name == "RunTask";
		CHECK(String(e["ph"]) == "X");
		CHECK(int64_t(e["dur"]) >= 0);
		if (name == "Layout") {
			const Dictionary begin = Dictionary(e["args"])["beginData"];
			CHECK(int(begin["totalObjects"]) > 2);
		}
	}
	CHECK(tasks == 2);
	CHECK(layouts == 2);
	CHECK(paints >= 1);
	// The events of one update follow each other without overlap.
	int64_t last_end = 0;
	for (const Dictionary &e : state.events) {
		if (String(e["name"]) == "RunTask") {
			CHECK(int64_t(e["ts"]) >= last_end);
			last_end = int64_t(e["ts"]) + int64_t(e["dur"]);
		}
	}
	CHECK_FALSE(f.call("Tracing.end").is_error());
	CHECK(f.call("Tracing.end").is_error()); // not started any more
	CHECK(state.finishing);
	cdp_performance_deliver_session(*f.session);
	CHECK_FALSE(state.finishing);
	CHECK(state.events.is_empty()); // sent and let go
}

TEST_CASE("[HtmlUI][DevTools][Performance] an update is recorded once, and the Profiler's recording is a profile with no samples") {
	Fixture f(PERF_PAGE);
	with_performance(f);
	CHECK_FALSE(f.call("Tracing.start").is_error());
	CHECK(f.session->get_performance_state().events.is_empty());
	change_width(f, 70);
	cdp_performance_deliver_session(*f.session);
	const int one_update = f.session->get_performance_state().events.size();
	CHECK(one_update > 0);
	cdp_performance_deliver_session(*f.session); // the same update is not recorded twice
	cdp_performance_deliver_session(*f.session);
	CHECK(f.session->get_performance_state().events.size() == one_update);
	CHECK_FALSE(f.call("Profiler.start").is_error());
	CdpResponse r = f.call("Profiler.stop");
	REQUIRE_FALSE(r.is_error());
	const Dictionary profile = r.result["profile"];
	CHECK(Array(profile["nodes"]).size() == 1);
	CHECK(Array(profile["samples"]).is_empty());
	CHECK(f.call("Tracing.getCategories").result.has("categories"));
	CHECK(f.call("Tracing.requestMemoryDump").is_error());
}

TEST_CASE("[HtmlUI][DevTools][Performance] setShowPaintRects turns the view's paint flashing on and off, and the last client leaving puts it back") {
	Fixture f(PERF_PAGE);
	with_performance(f);
	HtmlView *view = f.page.view;
	CHECK(view->get_debug_draw() == HtmlView::DEBUG_DRAW_NONE);
	CHECK(f.call("Overlay.setShowPaintRects", Dictionary()).is_error());
	CHECK_FALSE(f.call("Overlay.setShowPaintRects", params_of("result", true)).is_error());
	CHECK(view->get_debug_draw() == HtmlView::DEBUG_DRAW_PAINT_FLASH);
	change_width(f, 120);
	CHECK_FALSE(view->get_paint_flashes().is_empty());
	CHECK_FALSE(f.call("Overlay.setShowPaintRects", params_of("result", false)).is_error());
	CHECK(view->get_debug_draw() == HtmlView::DEBUG_DRAW_NONE);
	CHECK_FALSE(f.call("Overlay.setShowPaintRects", params_of("result", true)).is_error());
	cdp_performance_reset(f.page);
	CHECK(view->get_debug_draw() == HtmlView::DEBUG_DRAW_NONE);
}

} // namespace TestHtmlUIDevtoolsPerformance

#endif // TOOLS_ENABLED
