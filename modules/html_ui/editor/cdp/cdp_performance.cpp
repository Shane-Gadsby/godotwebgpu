/**************************************************************************/
/*  cdp_performance.cpp                                                   */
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

#include "cdp_performance.h"

#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/os/os.h"

// The Performance domain (Performance monitor's counters), Tracing (the Performance panel's recording) and the paint flashing of
// Overlay.setShowPaintRects, from what the view already measures for each update (view/html_view_devtools.cpp, UpdateSample).

namespace HtmlUI {

static constexpr int64_t TRACE_PID = 200; // the preview's "renderer"
static constexpr int64_t TRACE_TID = 201; // its main thread
static constexpr int64_t BROWSER_PID = 100;
static constexpr int64_t BROWSER_TID = 101;
static constexpr int MAX_TRACE_EVENTS = 200000;
static constexpr int EVENTS_PER_CHUNK = 2000;
static const char *TRACE_FRAME = "UIPREVIEWFRAME";

static uint64_t _now_us() {
	return OS::get_singleton()->get_ticks_usec();
}

static Dictionary _event(const String &p_name, const char *p_cat, uint64_t p_ts, uint64_t p_dur, const Dictionary &p_args) {
	Dictionary e;
	e["name"] = p_name;
	e["cat"] = p_cat;
	e["ph"] = "X";
	e["pid"] = TRACE_PID;
	e["tid"] = TRACE_TID;
	e["ts"] = (int64_t)p_ts;
	e["dur"] = (int64_t)p_dur;
	e["args"] = p_args;
	return e;
}

static void _add(CdpPerformanceState &p_state, const Dictionary &p_event) {
	if (p_state.events.size() >= MAX_TRACE_EVENTS) {
		p_state.data_loss = true;
		return;
	}
	p_state.events.push_back(p_event);
}

static Array _rect_quad(double p_w, double p_h) {
	Array a;
	for (double v : { 0.0, 0.0, p_w, 0.0, p_w, p_h, 0.0, p_h }) {
		a.push_back(v);
	}
	return a;
}

// Reads the view's last update when it is one this client has not seen: adds it to the sums, and to the trace when one records.
static void _sample(CdpSession &p_session) {
	CdpPerformanceState &state = p_session.get_performance_state();
	HtmlView *view = p_session.get_page()->get_view();
	if (!view || (!state.metrics && !state.tracing)) {
		return;
	}
	const UpdateSample s = view->get_update_sample();
	if (!state.seen) {
		state.seen = true;
		state.last_serial = s.serial;
		state.last_layouts = s.layouts_total;
		return;
	}
	if (s.serial == state.last_serial) {
		return;
	}
	const uint64_t missed = s.serial - state.last_serial; // the timings are the last one's: the others are counted and have no time
	state.last_serial = s.serial;
	state.updates += missed;
	state.layouts += s.layouts_total - state.last_layouts;
	state.last_layouts = s.layouts_total;
	state.sheets_us += s.sheets;
	state.style_us += s.style;
	state.layout_us += s.layout;
	state.display_list_us += s.display_list;
	state.paint_us += s.paint;
	if (s.restyled > 0 || s.animating) {
		state.style_recalcs++;
		state.restyled_elements += s.restyled;
	}
	if (s.painted) {
		state.paints++;
	}
	if (!state.tracing) {
		return;
	}
	const uint64_t total = s.sheets + s.style + s.layout + s.display_list + s.paint;
	const uint64_t now = _now_us();
	uint64_t at = now > total ? now - total : 0;
	at = MAX(at, MAX(state.last_event_end_us, state.trace_start_us));
	state.last_event_end_us = at + total;
	_add(state, _event("RunTask", "disabled-by-default-devtools.timeline", at, total, Dictionary()));
	const Size2 size = view->get_size();
	if (s.restyled > 0 || s.animating) {
		Dictionary args;
		args["elementCount"] = (int64_t)s.restyled;
		_add(state, _event("UpdateLayoutTree", "devtools.timeline", at, s.sheets + s.style, args));
	}
	at += s.sheets + s.style;
	if (s.laid_out) {
		Dictionary begin, end, args;
		begin["dirtyObjects"] = s.full_layout ? (int64_t)s.boxes : (int64_t)1;
		begin["totalObjects"] = (int64_t)s.boxes;
		begin["partialLayout"] = !s.full_layout;
		begin["frame"] = TRACE_FRAME;
		end["root"] = _rect_quad(size.x, size.y);
		end["rootNode"] = 1;
		args["beginData"] = begin;
		args["endData"] = end;
		_add(state, _event("Layout", "devtools.timeline", at, s.layout, args));
	}
	at += s.layout;
	_add(state, _event("PrePaint", "devtools.timeline", at, s.display_list, Dictionary()));
	at += s.display_list;
	if (s.painted) {
		Dictionary data, args;
		data["clip"] = _rect_quad(size.x, size.y);
		data["frame"] = TRACE_FRAME;
		data["layerId"] = 1;
		data["nodeId"] = 1;
		args["data"] = data;
		_add(state, _event("Paint", "devtools.timeline,rail", at, s.paint, args));
	}
}

// ---- Performance ----

static void _enable(CdpSession &p_session, const Dictionary &, CdpResponse &) {
	p_session.set_domain_enabled("Performance", true);
	CdpPerformanceState &state = p_session.get_performance_state();
	_sample(p_session); // a recording that runs keeps its own start and events, and what came before this is in it
	state.sheets_us = state.style_us = state.layout_us = state.display_list_us = state.paint_us = 0;
	state.updates = state.style_recalcs = state.layouts = state.paints = state.restyled_elements = 0;
	if (!state.tracing) {
		state.seen = false;
	}
	state.metrics = true;
	_sample(p_session); // takes the update the sums start after
}

static void _disable(CdpSession &p_session, const Dictionary &, CdpResponse &) {
	p_session.set_domain_enabled("Performance", false);
	p_session.get_performance_state().metrics = false;
}

static Dictionary _metric(const char *p_name, double p_value) {
	Dictionary d;
	d["name"] = p_name;
	d["value"] = p_value;
	return d;
}

static void _get_metrics(CdpSession &p_session, const Dictionary &, CdpResponse &r_response) {
	CdpPerformanceState &state = p_session.get_performance_state();
	HtmlView *view = p_session.get_page()->get_view();
	if (!p_session.is_domain_enabled("Performance") || !view) {
		r_response.fail(CDP_ERROR_SERVER, "The Performance domain is not enabled.");
		return;
	}
	_sample(p_session);
	const Dom &dom = view->get_dom();
	int64_t nodes = 0, elements = 0, listeners = 0;
	for (uint32_t i = 0; i < dom.size(); i++) {
		if (!dom.is_alive(i)) {
			continue;
		}
		nodes++;
		if (dom.get(i).type == NODE_ELEMENT) {
			elements++;
			for (const Attribute &a : dom.get(i).attributes) {
				if (String(a.name).begins_with("on:")) {
					listeners++;
				}
			}
		}
	}
	const UpdateSample s = view->get_update_sample();
	const double task = (state.sheets_us + state.style_us + state.layout_us + state.display_list_us + state.paint_us) / 1e6;
	Array metrics;
	metrics.push_back(_metric("Timestamp", _now_us() / 1e6));
	metrics.push_back(_metric("Documents", 1));
	metrics.push_back(_metric("Frames", 1));
	metrics.push_back(_metric("JSEventListeners", (double)listeners));
	metrics.push_back(_metric("Nodes", (double)nodes));
	metrics.push_back(_metric("LayoutCount", (double)state.layouts));
	metrics.push_back(_metric("RecalcStyleCount", (double)state.style_recalcs));
	metrics.push_back(_metric("LayoutDuration", state.layout_us / 1e6));
	metrics.push_back(_metric("RecalcStyleDuration", (state.sheets_us + state.style_us) / 1e6));
	metrics.push_back(_metric("ScriptDuration", 0));
	metrics.push_back(_metric("TaskDuration", task));
	// Beyond the browser's list, for whoever reads the rows: the other stages of an update, and the size of what they work on.
	metrics.push_back(_metric("DisplayListDuration", state.display_list_us / 1e6));
	metrics.push_back(_metric("PaintDuration", state.paint_us / 1e6));
	metrics.push_back(_metric("PaintCount", (double)state.paints));
	metrics.push_back(_metric("UpdateCount", (double)state.updates));
	metrics.push_back(_metric("RestyledElements", (double)state.restyled_elements));
	metrics.push_back(_metric("Elements", (double)elements));
	metrics.push_back(_metric("LayoutBoxes", (double)s.boxes));
	metrics.push_back(_metric("DisplayOps", (double)s.display_ops));
	// What the picture pane has cost this page since it was made: the readbacks started and the frames and characters sent.
	if (const CdpScreencaster *screencaster = p_session.get_page()->get_screencaster()) {
		metrics.push_back(_metric("ScreencastSamples", (double)screencaster->get_samples()));
		metrics.push_back(_metric("ScreencastFrames", (double)screencaster->get_frames_sent()));
		metrics.push_back(_metric("ScreencastBytes", (double)screencaster->get_bytes_sent()));
	}
	r_response.result["metrics"] = metrics;
}

// ---- Tracing ----

static void _tracing_start(CdpSession &p_session, const Dictionary &, CdpResponse &r_response) {
	CdpPerformanceState &state = p_session.get_performance_state();
	if (state.tracing) {
		r_response.fail(CDP_ERROR_SERVER, "Tracing is already started");
		return;
	}
	p_session.set_domain_enabled("Tracing", true); // the events of the recording are sent to the client that started it
	state.tracing = true;
	state.events.clear();
	state.data_loss = false;
	state.trace_start_us = _now_us();
	state.last_event_end_us = state.trace_start_us;
	state.seen = false;
	_sample(p_session); // takes the update the recording starts after
}

static Dictionary _meta(const char *p_name, int64_t p_pid, int64_t p_tid, const char *p_value) {
	Dictionary args;
	args["name"] = p_value;
	Dictionary e;
	e["name"] = p_name;
	e["cat"] = "__metadata";
	e["ph"] = "M";
	e["pid"] = p_pid;
	e["tid"] = p_tid;
	e["ts"] = 0;
	e["args"] = args;
	return e;
}

static void _tracing_end(CdpSession &p_session, const Dictionary &, CdpResponse &r_response) {
	CdpPerformanceState &state = p_session.get_performance_state();
	if (!state.tracing) {
		r_response.fail(CDP_ERROR_SERVER, "Tracing is not started");
		return;
	}
	_sample(p_session);
	state.tracing = false;
	state.finishing = true; // the events follow the answer: a client waits for tracingComplete after it
	if (!state.metrics) {
		state.seen = false;
	}
}

// The events a client needs before the updates: which process is which and the frame the page is.
static Vector<Dictionary> _preamble(CdpSession &p_session, uint64_t p_start) {
	Vector<Dictionary> out;
	out.push_back(_meta("process_name", BROWSER_PID, 0, "Browser"));
	out.push_back(_meta("thread_name", BROWSER_PID, BROWSER_TID, "CrBrowserMain"));
	out.push_back(_meta("process_name", TRACE_PID, 0, "Renderer"));
	out.push_back(_meta("thread_name", TRACE_PID, TRACE_TID, "CrRendererMain"));
	Dictionary frame;
	frame["frame"] = TRACE_FRAME;
	frame["name"] = "";
	frame["processId"] = TRACE_PID;
	frame["url"] = p_session.get_page()->get_page_url();
	Array frames;
	frames.push_back(frame);
	Dictionary data, args;
	data["frameTreeNodeId"] = 1;
	data["frames"] = frames;
	data["persistentIds"] = true;
	args["data"] = data;
	Dictionary started;
	started["name"] = "TracingStartedInBrowser";
	started["cat"] = "disabled-by-default-devtools.timeline";
	started["ph"] = "I";
	started["s"] = "t";
	started["pid"] = BROWSER_PID;
	started["tid"] = BROWSER_TID;
	started["ts"] = (int64_t)p_start;
	started["args"] = args;
	out.push_back(started);
	return out;
}

static void _tracing_get_categories(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	Array categories;
	categories.push_back("devtools.timeline");
	categories.push_back("disabled-by-default-devtools.timeline");
	r_response.result["categories"] = categories;
}

static void _tracing_unsupported(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	r_response.fail(CDP_ERROR_SERVER, "The preview has no memory to dump: only the time of its updates is recorded.");
}

static void _empty(CdpSession &, const Dictionary &, CdpResponse &) {}

// ---- Profiler (the Performance panel starts a CPU profile with its recording: the preview runs no script, so the profile is empty) ----

static void _profiler_stop(CdpSession &, const Dictionary &, CdpResponse &r_response) {
	Dictionary frame;
	frame["functionName"] = "(root)";
	frame["scriptId"] = "0";
	frame["url"] = "";
	frame["lineNumber"] = -1;
	frame["columnNumber"] = -1;
	Dictionary root;
	root["id"] = 1;
	root["callFrame"] = frame;
	root["hitCount"] = 0;
	Array nodes;
	nodes.push_back(root);
	Dictionary profile;
	profile["nodes"] = nodes;
	profile["startTime"] = (int64_t)_now_us();
	profile["endTime"] = (int64_t)_now_us();
	profile["samples"] = Array();
	profile["timeDeltas"] = Array();
	r_response.result["profile"] = profile;
}

// ---- Paint flashing ----

static void _set_show_paint_rects(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	if (!p_params.has("result") || p_params["result"].get_type() != Variant::BOOL) {
		r_response.fail_params("result must be a boolean");
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	if (!view) {
		return;
	}
	if ((bool)p_params["result"]) {
		if (view->get_debug_draw() == HtmlView::DEBUG_DRAW_NONE) {
			view->set_debug_draw(HtmlView::DEBUG_DRAW_PAINT_FLASH);
		}
	} else if (view->get_debug_draw() == HtmlView::DEBUG_DRAW_PAINT_FLASH) {
		view->set_debug_draw(HtmlView::DEBUG_DRAW_NONE);
	}
}

void cdp_performance_reset(CdpPage &p_page) {
	HtmlView *view = p_page.get_view();
	if (view && view->get_debug_draw() == HtmlView::DEBUG_DRAW_PAINT_FLASH) {
		view->set_debug_draw(HtmlView::DEBUG_DRAW_NONE); // the editor's preview has no other way to turn it on
	}
}

void cdp_performance_deliver_session(CdpSession &p_session) {
	CdpPerformanceState &state = p_session.get_performance_state();
	_sample(p_session);
	if (!state.finishing) {
		return;
	}
	state.finishing = false;
	Vector<Dictionary> all = _preamble(p_session, state.trace_start_us);
	all.append_array(state.events);
	state.events.clear();
	for (int i = 0; i < all.size(); i += EVENTS_PER_CHUNK) {
		Array chunk;
		for (int j = i; j < MIN(all.size(), i + EVENTS_PER_CHUNK); j++) {
			chunk.push_back(all[j]);
		}
		Dictionary params;
		params["value"] = chunk;
		p_session.send_event("Tracing.dataCollected", params);
	}
	Dictionary done;
	done["dataLossOccurred"] = state.data_loss;
	p_session.send_event("Tracing.tracingComplete", done);
}

void cdp_performance_deliver(CdpServer &p_server, CdpPage &p_page) {
	bool any = false;
	p_server.for_each_session([&any](CdpSession *p_session) {
		const CdpPerformanceState &state = p_session->get_performance_state();
		any = any || state.metrics || state.tracing || state.finishing;
	});
	if (!any) {
		return; // the cost of a page nobody times: this one loop over the sessions
	}
	p_server.for_each_session([](CdpSession *p_session) { cdp_performance_deliver_session(*p_session); });
}

void cdp_register_performance(CdpMethodTable &r_methods) {
	r_methods["Performance.enable"] = _enable;
	r_methods["Performance.disable"] = _disable;
	r_methods["Performance.getMetrics"] = _get_metrics;
	r_methods["Performance.setTimeDomain"] = _empty;
	r_methods["Tracing.start"] = _tracing_start;
	r_methods["Tracing.end"] = _tracing_end;
	r_methods["Tracing.getCategories"] = _tracing_get_categories;
	r_methods["Tracing.requestMemoryDump"] = _tracing_unsupported;
	r_methods["Tracing.recordClockSyncMarker"] = _empty;
	r_methods["Profiler.setSamplingInterval"] = _empty;
	r_methods["Profiler.start"] = _empty;
	r_methods["Profiler.stop"] = _profiler_stop;
	r_methods["Overlay.setShowPaintRects"] = _set_show_paint_rects;
}

} // namespace HtmlUI
