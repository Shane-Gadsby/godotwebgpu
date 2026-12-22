/**************************************************************************/
/*  cdp_events.cpp                                                        */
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

#include "cdp_events.h"

#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/io/file_access.h"

// DOMDebugger.getEventListeners, the Debugger domain's scripts (so a handler's place in the Sources panel can be opened), and the
// properties the console lists for an element: its listeners, its data bindings and why a click does or does not reach it.

namespace HtmlUI {

static const int MAX_OBJECTS = 512;
static const int MAX_NODES = 2000;
static const int MAX_SOURCE = 4 * 1024 * 1024;
static const int MAX_TEXT = 200;

static String _short(const String &p_text) {
	return p_text.length() > MAX_TEXT ? p_text.substr(0, MAX_TEXT) + "..." : p_text;
}

static void _remember(CdpEventsState &p_state, const String &p_id) {
	p_state.order.push_back(p_id);
	while (p_state.order.size() > MAX_OBJECTS) {
		const String old = p_state.order[0];
		p_state.order.remove_at(0);
		p_state.functions.erase(old);
		p_state.values.erase(old);
	}
}

// The scriptId of a file (the empty string: the page itself), told to the client as a script it has parsed when it has the Debugger on.
static String _script_id(CdpSession &p_session, const String &p_file) {
	if (!p_session.is_domain_enabled("Debugger")) {
		return String();
	}
	CdpEventsState &state = p_session.get_events_state();
	CdpPage *page = p_session.get_page();
	HtmlView *view = page->get_view();
	if (!view) {
		return String();
	}
	const String file = p_file.is_empty() ? view->get_base_path() : p_file;
	HashMap<String, String>::ConstIterator it = state.script_ids.find(file);
	if (it) {
		return it->value;
	}
	const String id = itos(state.next_script++);
	state.script_ids[file] = id;
	state.script_files[id] = file;
	String text;
	if (file == view->get_base_path()) {
		text = page->get_file_text(file);
	} else if (FileAccess::exists(file)) {
		text = FileAccess::get_file_as_string(file);
	}
	int lines = 0;
	for (int i = 0; i < text.length(); i++) {
		lines += text[i] == '\n' ? 1 : 0;
	}
	Dictionary params;
	params["scriptId"] = id;
	params["url"] = cdp_file_url(file);
	params["startLine"] = 0;
	params["startColumn"] = 0;
	params["endLine"] = lines;
	params["endColumn"] = 0;
	params["executionContextId"] = 1;
	params["hash"] = itos(text.hash());
	params["isLiveEdit"] = false;
	params["sourceMapURL"] = "";
	params["hasSourceURL"] = false;
	params["isModule"] = false;
	params["length"] = text.length();
	params["scriptLanguage"] = "JavaScript";
	p_session.send_event("Debugger.scriptParsed", params);
	return id;
}

static void _debugger_enable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("Debugger", true);
	r_response.result["debuggerId"] = "godot-ui";
}

static void _debugger_disable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("Debugger", false);
	CdpEventsState &state = p_session.get_events_state();
	state.script_ids.clear();
	state.script_files.clear();
}

static void _debugger_get_script_source(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const String id = cdp_get_string(p_params, "scriptId");
	CdpEventsState &state = p_session.get_events_state();
	HashMap<String, String>::ConstIterator it = state.script_files.find(id);
	if (!it) {
		r_response.fail(CDP_ERROR_SERVER, "No script for id: " + id);
		return;
	}
	CdpPage *page = p_session.get_page();
	HtmlView *view = page->get_view();
	String text;
	if (view && it->value == view->get_base_path()) {
		text = page->get_file_text(it->value);
	} else if (FileAccess::exists(it->value)) {
		text = FileAccess::get_file_as_string(it->value);
	}
	if (text.length() > MAX_SOURCE) {
		text = text.substr(0, MAX_SOURCE);
	}
	r_response.result["scriptSource"] = text;
}

static String _kind_text(const ListenerInfo &p_info) {
	switch (p_info.kind) {
		case ListenerInfo::KIND_ATTRIBUTE:
			return "an on:* attribute";
		case ListenerInfo::KIND_ACTION:
			return "an on:action attribute";
		default:
			return "a listener added by a script";
	}
}

// What the frontend shows as the handler: a function whose text says what runs and where it is.
static String _function_text(const ListenerInfo &p_info) {
	String text;
	if (p_info.kind == ListenerInfo::KIND_CALLABLE) {
		text = vformat("func %s()", p_info.method);
	} else {
		text = vformat("function %s(event) { %s }", p_info.attribute, p_info.text.strip_edges());
	}
	if (!p_info.file.is_empty()) {
		text += vformat("  # %s:%d", p_info.file, p_info.line);
	} else if (p_info.found && !p_info.target_class.is_empty()) {
		text += vformat("  # %s::%s", p_info.target_class, p_info.method);
	} else if (p_info.freed) {
		text += "  # its object was freed";
	} else if (!p_info.found && p_info.receiver.is_empty() && p_info.enabled) {
		text += "  # no such method";
	}
	if (!p_info.enabled) {
		text += "  # handlers do not run in this preview";
	}
	return text;
}

static Dictionary _listener_payload(CdpSession &p_session, const ListenerInfo &p_info, NodeId p_node) {
	CdpEventsState &state = p_session.get_events_state();
	Dictionary l;
	l["type"] = p_info.type;
	l["useCapture"] = p_info.capture;
	l["passive"] = false;
	l["once"] = false;
	// Where it is: the method's script for a listener, the line of the attribute in the page for an attribute.
	String script_id;
	int line = 0;
	if (p_info.kind == ListenerInfo::KIND_CALLABLE) {
		if (!p_info.file.is_empty()) {
			script_id = _script_id(p_session, p_info.file);
			line = MAX(0, p_info.line - 1);
		}
	} else if (p_info.page_line > 0) {
		script_id = _script_id(p_session, String());
		line = p_info.page_line - 1;
	}
	if (script_id.is_empty()) {
		script_id = "0";
	}
	l["scriptId"] = script_id;
	l["lineNumber"] = line;
	l["columnNumber"] = 0;
	Dictionary handler;
	handler["type"] = "function";
	handler["className"] = "Function";
	handler["description"] = _function_text(p_info);
	const String fn = vformat("fn:%d", state.next_object++);
	handler["objectId"] = fn;
	CdpEventsState::Function f;
	f.script_id = script_id;
	f.line = line;
	state.functions[fn] = f;
	_remember(state, fn);
	l["handler"] = handler;
	l["backendNodeId"] = p_session.get_page()->node_to_id(p_node);
	return l;
}

static void _collect_listeners(CdpSession &p_session, HtmlView &p_view, NodeId p_node, int p_depth, Array &r_out, int &r_budget) {
	if (r_budget-- <= 0) {
		return;
	}
	for (const ListenerInfo &info : p_view.get_listener_infos(p_node)) {
		r_out.push_back(_listener_payload(p_session, info, p_node));
	}
	if (p_depth == 1) {
		return;
	}
	const Dom &dom = p_view.get_dom();
	for (NodeId c = dom.get(p_node).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		if (dom.get(c).type == NODE_ELEMENT) {
			_collect_listeners(p_session, p_view, c, p_depth < 0 ? -1 : p_depth - 1, r_out, r_budget);
		}
	}
}

static void _get_event_listeners(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	NodeId node = INVALID_NODE;
	if (!cdp_node_param(p_session, p_params, node, r_response)) {
		return;
	}
	HtmlView *view = p_session.get_page()->get_view();
	if (!view) {
		r_response.fail(CDP_ERROR_SERVER, "No page is open.");
		return;
	}
	int64_t depth = 1;
	cdp_get_int(p_params, "depth", depth);
	Array out;
	int budget = MAX_NODES;
	_collect_listeners(p_session, *view, node, (int)CLAMP(depth, (int64_t)-1, (int64_t)64), out, budget);
	r_response.result["listeners"] = out;
}

static void _unsupported_breakpoint(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	r_response.fail(CDP_ERROR_SERVER, "There is no JavaScript in a page of this screen, so there is nothing to pause on.");
}

static void _empty(CdpSession &, const Dictionary &, CdpResponse &) {}

// ---- What the console lists under an element ----

static Dictionary _plain(const Variant &p_value) {
	Dictionary o;
	o["type"] = "string";
	o["value"] = _short(String(p_value));
	return o;
}

// What a row of the lists says about itself, so the console shows it closed: a binding with what it reads, a handler with where it is.
static String _describe(const Dictionary &p_row) {
	if (p_row.has("binding")) {
		const String what = p_row.has("error") ? String(p_row["error"]) : (p_row.has("unavailable") ? String(p_row["unavailable"]) : (p_row.has("value") ? _short(String(p_row["value"])) : String("null")));
		return String(p_row["binding"]) + " = " + what;
	}
	if (p_row.has("type") && p_row.has("handler")) {
		return String(p_row["type"]) + ": " + String(p_row["handler"]);
	}
	return p_row.size() == 0 ? String("{}") : vformat("Object(%d)", p_row.size());
}

// The remote object for a value: scalars as they are, a Dictionary or Array as an object the client can open, a node (a Dictionary with
// only "$node") as the element it names, anything else as its text.
static Dictionary _value_remote(CdpSession &p_session, const Variant &p_value) {
	CdpEventsState &state = p_session.get_events_state();
	Dictionary o;
	switch (p_value.get_type()) {
		case Variant::NIL: {
			o["type"] = "object";
			o["subtype"] = "null";
			o["value"] = Variant();
			o["description"] = "null";
		} break;
		case Variant::BOOL: {
			o["type"] = "boolean";
			o["value"] = p_value;
			o["description"] = String(p_value);
		} break;
		case Variant::INT:
		case Variant::FLOAT: {
			o["type"] = "number";
			o["value"] = p_value;
			o["description"] = String(p_value);
		} break;
		case Variant::STRING:
		case Variant::STRING_NAME: {
			o["type"] = "string";
			o["value"] = _short(String(p_value));
		} break;
		case Variant::DICTIONARY: {
			const Dictionary d = p_value;
			if (d.size() == 1 && d.has("$node")) {
				NodeId node = INVALID_NODE;
				HtmlView *view = p_session.get_page()->get_view();
				if (view && p_session.get_page()->id_to_node((int64_t)d["$node"], node) && view->get_dom().is_alive(node)) {
					return cdp_node_remote_object(p_session, node);
				}
				return _plain("(removed from the page)");
			}
			const String id = vformat("val:%d", state.next_object++);
			state.values[id] = p_value;
			_remember(state, id);
			o["type"] = "object";
			o["className"] = "Object";
			o["description"] = _describe(d);
			o["objectId"] = id;
		} break;
		case Variant::ARRAY: {
			const Array a = p_value;
			const String id = vformat("val:%d", state.next_object++);
			state.values[id] = p_value;
			_remember(state, id);
			o["type"] = "object";
			o["subtype"] = "array";
			o["className"] = "Array";
			o["description"] = vformat("Array(%d)", a.size());
			o["objectId"] = id;
		} break;
		case Variant::OBJECT: {
			Object *obj = p_value.get_validated_object(); // kept since the list was sent: the object may be gone
			o["type"] = "string";
			o["value"] = obj ? vformat("<%s>", obj->get_class()) : String("<freed object>");
		} break;
		default: {
			o["type"] = "string";
			o["value"] = _short(String(p_value));
		} break;
	}
	return o;
}

static Dictionary _property(const String &p_name, const Dictionary &p_value) {
	Dictionary p;
	p["name"] = p_name;
	p["value"] = p_value;
	p["writable"] = false;
	p["configurable"] = true;
	p["enumerable"] = true;
	p["isOwn"] = true;
	return p;
}

static Dictionary _node_ref(CdpSession &p_session, NodeId p_node) {
	Dictionary d;
	d["$node"] = p_session.get_page()->node_to_id(p_node);
	return d;
}

static const char *_verdict_text(PointerReport::Verdict p_verdict) {
	switch (p_verdict) {
		case PointerReport::VERDICT_LANDS:
			return "lands";
		case PointerReport::VERDICT_BUBBLES:
			return "bubbles";
		default:
			return "blocked";
	}
}

static Array _listeners_value(HtmlView &p_view, NodeId p_node) {
	Array listeners;
	for (const ListenerInfo &info : p_view.get_listener_infos(p_node)) {
		Dictionary l;
		l["type"] = info.type;
		l["kind"] = _kind_text(info);
		if (!info.attribute.is_empty()) {
			l["attribute"] = info.attribute + "=\"" + info.text + "\"";
		}
		l["capture"] = info.capture;
		l["handler"] = _function_text(info);
		if (!info.file.is_empty()) {
			l["script"] = vformat("%s:%d", info.file, info.line);
		}
		if (info.page_line > 0) {
			l["page_line"] = info.page_line;
		}
		l["runs_here"] = info.enabled;
		listeners.push_back(l);
	}
	return listeners;
}

static Array _bindings_value(HtmlView &p_view, NodeId p_node) {
	Array bindings;
	for (const BindingInfo &info : p_view.get_binding_infos(p_node)) {
		Dictionary b;
		b["binding"] = info.attribute + "=\"" + info.expression + "\"";
		if (!info.error.is_empty()) {
			b[info.unavailable ? "unavailable" : "error"] = info.error;
		} else if (info.value.get_type() == Variant::ARRAY || info.value.get_type() == Variant::DICTIONARY) {
			b["value"] = info.value;
		} else if (info.value.get_type() == Variant::OBJECT) {
			b["value"] = _short(String(info.value));
		} else {
			b["value"] = info.value;
		}
		bindings.push_back(b);
	}
	return bindings;
}

static Dictionary _pointer_value(CdpSession &p_session, HtmlView &p_view, NodeId p_node) {
	const PointerReport report = p_view.explain_pointer(p_node);
	Dictionary pointer;
	pointer["verdict"] = _verdict_text(report.verdict);
	Array reasons;
	for (const String &s : report.reasons) {
		reasons.push_back(s);
	}
	pointer["why"] = reasons;
	if (report.rendered) {
		pointer["point"] = vformat("(%d, %d)", (int)report.point.x, (int)report.point.y);
		pointer["box"] = vformat("(%d, %d, %d x %d)", (int)report.rect.position.x, (int)report.rect.position.y, (int)report.rect.size.x, (int)report.rect.size.y);
	}
	if (report.hit != INVALID_NODE) {
		pointer["hit"] = _node_ref(p_session, report.hit);
	}
	if (report.covered_by != INVALID_NODE) {
		pointer["coveredBy"] = _node_ref(p_session, report.covered_by);
	}
	if (report.clipped_by != INVALID_NODE) {
		pointer["clippedBy"] = _node_ref(p_session, report.clipped_by);
	}
	Array handlers;
	for (NodeId h : report.handlers) {
		handlers.push_back(_node_ref(p_session, h));
	}
	pointer["clickHandlersFromHit"] = handlers;
	return pointer;
}

Dictionary cdp_events_node_member(CdpSession &p_session, NodeId p_node, const String &p_member) {
	HtmlView *view = p_session.get_page()->get_view();
	if (!view || !view->get_dom().is_alive(p_node) || view->get_dom().get(p_node).type != NODE_ELEMENT) {
		return _plain("(not an element)");
	}
	if (p_member == "listeners") {
		return _value_remote(p_session, _listeners_value(*view, p_node));
	}
	if (p_member == "bindings") {
		return _value_remote(p_session, _bindings_value(*view, p_node));
	}
	return _value_remote(p_session, _pointer_value(p_session, *view, p_node));
}

void cdp_events_node_properties(CdpSession &p_session, NodeId p_node, Array &r_properties) {
	HtmlView *view = p_session.get_page()->get_view();
	if (!view || !view->get_dom().is_alive(p_node) || view->get_dom().get(p_node).type != NODE_ELEMENT) {
		return;
	}
	const Array listeners = _listeners_value(*view, p_node);
	if (!listeners.is_empty()) {
		r_properties.push_back(_property("listeners", _value_remote(p_session, listeners)));
	}
	const Array bindings = _bindings_value(*view, p_node);
	if (!bindings.is_empty()) {
		r_properties.push_back(_property("bindings", _value_remote(p_session, bindings)));
	}
	r_properties.push_back(_property("pointer", _value_remote(p_session, _pointer_value(p_session, *view, p_node))));
}

bool cdp_events_object_properties(CdpSession &p_session, const String &p_object_id, Array &r_properties, Array &r_internal) {
	CdpEventsState &state = p_session.get_events_state();
	if (p_object_id.begins_with("fn:")) {
		HashMap<String, CdpEventsState::Function>::ConstIterator it = state.functions.find(p_object_id);
		if (!it) {
			return false;
		}
		Dictionary location;
		location["scriptId"] = it->value.script_id;
		location["lineNumber"] = it->value.line;
		location["columnNumber"] = 0;
		Dictionary value;
		value["type"] = "object";
		value["subtype"] = "internal#location";
		value["className"] = "Object";
		value["description"] = "Object";
		value["value"] = location;
		Dictionary internal;
		internal["name"] = "[[FunctionLocation]]";
		internal["value"] = value;
		r_internal.push_back(internal);
		return true;
	}
	if (!p_object_id.begins_with("val:")) {
		return false;
	}
	HashMap<String, Variant>::ConstIterator it = state.values.find(p_object_id);
	if (!it) {
		return false;
	}
	if (it->value.get_type() == Variant::ARRAY) {
		const Array a = it->value;
		for (int i = 0; i < a.size() && i < 1000; i++) {
			r_properties.push_back(_property(itos(i), _value_remote(p_session, a[i])));
		}
	} else if (it->value.get_type() == Variant::DICTIONARY) {
		const Dictionary d = it->value;
		const Array keys = d.keys();
		for (int i = 0; i < keys.size() && i < 1000; i++) {
			r_properties.push_back(_property(String(keys[i]), _value_remote(p_session, d[keys[i]])));
		}
	}
	return true;
}

void cdp_register_events(CdpMethodTable &r_methods) {
	r_methods["Debugger.enable"] = _debugger_enable;
	r_methods["Debugger.disable"] = _debugger_disable;
	r_methods["Debugger.getScriptSource"] = _debugger_get_script_source;
	r_methods["DOMDebugger.getEventListeners"] = _get_event_listeners;
	for (const char *m : { "DOMDebugger.setEventListenerBreakpoint", "DOMDebugger.setInstrumentationBreakpoint", "DOMDebugger.setDOMBreakpoint", "DOMDebugger.setXHRBreakpoint", "DOMDebugger.setBreakOnCSPViolation", "Debugger.setBreakpointByUrl", "Debugger.setBreakpoint", "Debugger.pause" }) {
		r_methods[m] = _unsupported_breakpoint;
	}
	for (const char *m : { "DOMDebugger.removeEventListenerBreakpoint", "DOMDebugger.removeInstrumentationBreakpoint", "DOMDebugger.removeDOMBreakpoint", "DOMDebugger.removeXHRBreakpoint", "Debugger.removeBreakpoint", "Debugger.resume" }) {
		r_methods[m] = _empty;
	}
}

} // namespace HtmlUI
