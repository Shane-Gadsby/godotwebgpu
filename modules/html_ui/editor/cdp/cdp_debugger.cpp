/**************************************************************************/
/*  cdp_debugger.cpp                                                      */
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

#include "cdp_debugger.h"

#include "cdp_server.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "editor/debugger/editor_debugger_node.h"
#include "editor/debugger/script_editor_debugger.h"

namespace HtmlUI {

// ---------------------------------------------------------------------------------------------------------------------
// Names and places

static const int MAX_SCRIPTS = 2000;
static const int MAX_VALUE_TEXT = 200;
static const int MAX_VARIABLES = 1000;

// A script of the project is announced with the url of its file, so the Sources panel files it under the folders of the project.
String CdpGameDebugger::_url_of(const String &p_path) {
	return "file://" + ProjectSettings::get_singleton()->globalize_path(p_path);
}

// The res:// path of an url this class made, or an empty string for any other (the page's own scripts).
String CdpGameDebugger::_path_of(const String &p_url) {
	if (!p_url.begins_with("file://")) {
		return String();
	}
	const String local = ProjectSettings::get_singleton()->localize_path(p_url.substr(7));
	if (!local.begins_with("res://")) {
		return String();
	}
	const String extension = local.get_extension();
	return (extension == "gd" || extension == "gdb") ? local : String();
}

String CdpGameDebugger::_remote_text(const String &p_path) {
	return FileAccess::get_file_as_string(p_path);
}

void CdpGameDebugger::_list_scripts(const String &p_dir, Vector<String> &r_paths) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	da->set_include_hidden(false);
	Vector<String> subdirs;
	da->list_dir_begin();
	for (String name = da->get_next(); !name.is_empty(); name = da->get_next()) {
		if (name.begins_with(".")) {
			continue;
		}
		if (da->current_is_dir()) {
			subdirs.push_back(name);
		} else if (r_paths.size() < MAX_SCRIPTS) {
			const String extension = name.get_extension();
			if (extension == "gd" || extension == "gdb") {
				r_paths.push_back(p_dir.path_join(name));
			}
		}
	}
	da->list_dir_end();
	subdirs.sort();
	for (const String &name : subdirs) {
		_list_scripts(p_dir.path_join(name), r_paths);
	}
}

// A line the debugger can stop on: a statement inside a function body. A comment, a blank line and a declaration at the top of a file (not
// indented) never are, and the engine only stops at the line of a statement it runs.
bool CdpGameDebugger::_is_executable_line(const String &p_line) {
	if (p_line.is_empty() || (p_line[0] != '\t' && p_line[0] != ' ')) {
		return false;
	}
	const String s = p_line.strip_edges();
	if (s.is_empty() || s.begins_with("#") || s.begins_with("//") || s == "}" || s == "{") {
		return false;
	}
	return !(s.begins_with("func ") || s.begins_with("static func ") || s.begins_with("class ") || s.begins_with("@"));
}

Dictionary CdpGameDebugger::_script_parsed(const String &p_path) const {
	const String text = _remote_text(p_path);
	Dictionary d;
	d["scriptId"] = _script_id(p_path);
	d["url"] = _url_of(p_path);
	d["startLine"] = 0;
	d["startColumn"] = 0;
	d["endLine"] = text.split("\n").size();
	d["endColumn"] = 0;
	d["executionContextId"] = 1;
	d["hash"] = text.md5_text();
	d["isLiveEdit"] = false;
	d["sourceMapURL"] = "";
	d["hasSourceURL"] = false;
	d["isModule"] = false;
	d["length"] = text.length();
	d["scriptLanguage"] = "JavaScript"; // The protocol knows JavaScript and WebAssembly; the panel shows the text as it is.
	return d;
}

void CdpGameDebugger::_tell_script(uint32_t p_connection, Client &r_client, const String &p_path) {
	if (r_client.told.has(p_path)) {
		return;
	}
	r_client.told.insert(p_path);
	_event(p_connection, "Debugger.scriptParsed", _script_parsed(p_path));
}

// ---------------------------------------------------------------------------------------------------------------------
// Sending

void CdpGameDebugger::_send(uint32_t p_connection, const Dictionary &p_message) {
	server->relay_text(p_connection, JSON::stringify(p_message));
}

void CdpGameDebugger::_result(uint32_t p_connection, int64_t p_id, const Dictionary &p_result) {
	Dictionary d;
	d["id"] = p_id;
	d["result"] = p_result;
	_send(p_connection, d);
}

void CdpGameDebugger::_error(uint32_t p_connection, int64_t p_id, const String &p_message) {
	Dictionary e;
	e["code"] = -32000;
	e["message"] = p_message;
	Dictionary d;
	d["id"] = p_id;
	d["error"] = e;
	_send(p_connection, d);
}

void CdpGameDebugger::_event(uint32_t p_connection, const String &p_method, const Dictionary &p_params) {
	Dictionary d;
	d["method"] = p_method;
	d["params"] = p_params;
	_send(p_connection, d);
}

void CdpGameDebugger::_event_all(const String &p_method, const Dictionary &p_params) {
	LocalVector<uint32_t> targets;
	for (const KeyValue<uint32_t, Client> &kv : clients) {
		if (kv.value.enabled) {
			targets.push_back(kv.key);
		}
	}
	for (uint32_t connection : targets) {
		_event(connection, p_method, p_params);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Values

Dictionary CdpGameDebugger::_remote_object(const Variant &p_value) {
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
		case Variant::STRING_NAME:
		case Variant::NODE_PATH: {
			o["type"] = "string";
			o["value"] = String(p_value);
		} break;
		default: {
			String text = String(p_value);
			if (text.length() > MAX_VALUE_TEXT) {
				text = text.left(MAX_VALUE_TEXT) + "...";
			}
			o["type"] = "object";
			o["className"] = Variant::get_type_name(p_value.get_type());
			o["description"] = text; // No objectId: the spike shows a value, it does not open one.
		} break;
	}
	return o;
}

// ---------------------------------------------------------------------------------------------------------------------
// The editor's debugger

CdpGameDebugger::CdpGameDebugger(CdpServer *p_server) {
	server = p_server;
}

void CdpGameDebugger::_connect() {
	if (connected || !EditorDebuggerNode::get_singleton()) {
		return;
	}
	ScriptEditorDebugger *debugger = EditorDebuggerNode::get_singleton()->get_default_debugger();
	ERR_FAIL_NULL(debugger);
	connected = true;
	debugger->connect("breaked", callable_mp(this, &CdpGameDebugger::_breaked));
	debugger->connect("stack_dump", callable_mp(this, &CdpGameDebugger::_stack_dump));
	debugger->connect("stack_frame_vars", callable_mp(this, &CdpGameDebugger::_stack_frame_vars));
	debugger->connect("stack_frame_var", callable_mp(this, &CdpGameDebugger::_stack_frame_var));
}

void CdpGameDebugger::_breaked(bool p_really, bool p_can_debug, const String &p_reason, bool p_has_stackdump) {
	if (!p_really) {
		// The game runs again, whichever tool said so.
		const bool was = stopped;
		stopped = false;
		has_frames = false;
		frames = Array();
		frame_vars.clear();
		var_requests.clear();
		expected_frames.clear();
		stop_serial++;
		if (was) {
			LocalVector<uint32_t> targets;
			for (KeyValue<uint32_t, Client> &kv : clients) {
				if (kv.value.paused) {
					kv.value.paused = false;
					targets.push_back(kv.key);
				}
			}
			for (uint32_t connection : targets) {
				_event(connection, "Debugger.resumed", Dictionary());
			}
		}
		return;
	}
	stopped = true;
	has_frames = false;
	stop_reason = p_reason;
	frames = Array();
	frame_vars.clear();
	var_requests.clear();
	expected_frames.clear();
	stop_serial++;
}

void CdpGameDebugger::_stack_dump(const Array &p_frames) {
	if (!stopped) {
		return;
	}
	frames = p_frames;
	has_frames = true;
	// The editor asks for the variables of the frame it selects (the top one) as soon as it has the dump: that answer is the next one.
	expected_frames.clear();
	expected_frames.push_back(0);
	LocalVector<uint32_t> targets;
	for (const KeyValue<uint32_t, Client> &kv : clients) {
		if (kv.value.enabled) {
			targets.push_back(kv.key);
		}
	}
	for (uint32_t connection : targets) {
		_send_paused(connection);
	}
}

Dictionary CdpGameDebugger::_paused_params(uint32_t p_connection, Client &r_client) {
	Array call_frames;
	Array hits;
	for (int i = 0; i < frames.size(); i++) {
		const Dictionary f = frames[i];
		const String path = f.get("file", String());
		const int line = f.get("line", 1);
		_tell_script(p_connection, r_client, path);
		Dictionary location;
		location["scriptId"] = _script_id(path);
		location["lineNumber"] = MAX(0, line - 1);
		location["columnNumber"] = 0;
		Array scopes;
		const char *types[3] = { "local", "closure", "global" };
		const char *names[3] = { "Locals", "Members", "Globals" };
		for (int s = 0; s < 3; s++) {
			Dictionary object;
			object["type"] = "object";
			object["className"] = "Object";
			object["description"] = names[s];
			object["objectId"] = vformat("godot-scope:%d:%d:%d", stop_serial, i, s);
			Dictionary scope;
			scope["type"] = types[s];
			scope["object"] = object;
			scope["name"] = names[s];
			scopes.push_back(scope);
		}
		Dictionary frame;
		frame["callFrameId"] = vformat("godot:%d:%d", stop_serial, i);
		frame["functionName"] = f.get("function", String());
		frame["location"] = location;
		frame["url"] = _url_of(path);
		frame["scopeChain"] = scopes;
		Dictionary self;
		self["type"] = "undefined";
		frame["this"] = self;
		frame["canBeRestarted"] = false;
		call_frames.push_back(frame);
		if (i == 0) {
			for (const KeyValue<String, Array> &kv : breakpoints) {
				if (String(kv.value[0]) == path && int(kv.value[1]) == line) {
					hits.push_back(kv.key);
				}
			}
		}
	}
	Dictionary params;
	params["callFrames"] = call_frames;
	params["hitBreakpoints"] = hits;
	// The engine's own words for a stop that is no error: a breakpoint, a `breakpoint` statement and a step (which says "Breakpoint" too).
	if (stop_reason.is_empty() || stop_reason == "Breakpoint" || stop_reason == "Breakpoint Statement") {
		params["reason"] = "other";
	} else {
		params["reason"] = "exception";
		Dictionary data;
		data["type"] = "object";
		data["className"] = "Error";
		data["description"] = stop_reason;
		params["data"] = data;
	}
	return params;
}

void CdpGameDebugger::_send_paused(uint32_t p_connection) {
	Client *c = clients.getptr(p_connection);
	if (!c || !c->enabled || !has_frames) {
		return;
	}
	c->paused = true;
	_event(p_connection, "Debugger.paused", _paused_params(p_connection, *c));
}

void CdpGameDebugger::_ensure_vars(int p_frame) {
	if (frame_vars.has(p_frame) || expected_frames.has(p_frame)) {
		return;
	}
	ScriptEditorDebugger *debugger = EditorDebuggerNode::get_singleton() ? EditorDebuggerNode::get_singleton()->get_default_debugger() : nullptr;
	if (debugger && debugger->request_stack_dump(p_frame)) {
		expected_frames.push_back(p_frame);
	}
}

void CdpGameDebugger::_stack_frame_vars(int p_count) {
	vars_frame = expected_frames.is_empty() ? -1 : expected_frames[0];
	if (vars_frame >= 0) {
		expected_frames.remove_at(0);
	}
	vars_remaining = p_count;
	vars_received = Array();
	if (p_count <= 0) {
		_vars_done();
	}
}

void CdpGameDebugger::_stack_frame_var(const Array &p_data) {
	if (vars_frame < 0 || vars_remaining <= 0 || p_data.size() < 4) {
		return;
	}
	Array row;
	row.push_back(p_data[0]); // name
	row.push_back(p_data[1]); // 0 local, 1 member, 2 global
	row.push_back(p_data[3]); // value
	vars_received.push_back(row);
	if (--vars_remaining == 0) {
		_vars_done();
	}
}

void CdpGameDebugger::_vars_done() {
	const int frame = vars_frame;
	vars_frame = -1;
	if (frame < 0) {
		return;
	}
	frame_vars[frame] = vars_received;
	LocalVector<VarRequest> rest;
	LocalVector<VarRequest> answer;
	for (const VarRequest &r : var_requests) {
		(r.frame == frame ? answer : rest).push_back(r);
	}
	var_requests = rest;
	for (const VarRequest &r : answer) {
		_answer_vars(r);
	}
}

void CdpGameDebugger::_answer_vars(const VarRequest &p_request) {
	Array rows;
	const Array *vars = frame_vars.getptr(p_request.frame);
	if (vars) {
		for (int i = 0; i < vars->size() && rows.size() < MAX_VARIABLES; i++) {
			const Array row = (*vars)[i];
			if (int(row[1]) != p_request.scope) {
				continue;
			}
			Dictionary property;
			property["name"] = String(row[0]);
			property["value"] = _remote_object(row[2]);
			property["configurable"] = true;
			property["enumerable"] = true;
			property["writable"] = false;
			property["isOwn"] = true;
			rows.push_back(property);
		}
	}
	Dictionary result;
	result["result"] = rows;
	_result(p_request.connection, p_request.id, result);
}

// ---------------------------------------------------------------------------------------------------------------------
// The client's messages

bool CdpGameDebugger::handle(uint32_t p_connection, const Dictionary &p_message, String &r_forward) {
	const String method = p_message.get("method", String());
	if (!method.begins_with("Debugger.") && !method.begins_with("Page.waitFor") && !method.begins_with("Runtime.runIf") && method != "Runtime.getProperties" && method != "Runtime.releaseObject") {
		return false;
	}
	const int64_t id = p_message.get("id", 0);
	const Dictionary params = p_message.get("params", Dictionary());
	Client &client = clients[p_connection];

	if (method == "Page.waitForDebugger") {
		client.waiting = true;
		return false;
	}
	if (method == "Runtime.runIfWaitingForDebugger") {
		client.waiting = false;
		return false;
	}
	EditorDebuggerNode *node = EditorDebuggerNode::get_singleton();
	ScriptEditorDebugger *debugger = node ? node->get_default_debugger() : nullptr;

	if (method == "Runtime.getProperties" || method == "Runtime.releaseObject") {
		const String object_id = params.get("objectId", String());
		if (!object_id.begins_with("godot-scope:")) {
			return false;
		}
		if (method == "Runtime.releaseObject") {
			_result(p_connection, id);
			return true;
		}
		const Vector<String> parts = object_id.split(":");
		if (parts.size() != 4 || parts[1].to_int() != int(stop_serial) || !stopped) {
			Dictionary result;
			result["result"] = Array();
			_result(p_connection, id, result);
			return true;
		}
		VarRequest request;
		request.connection = p_connection;
		request.id = id;
		request.frame = parts[2].to_int();
		request.scope = parts[3].to_int();
		if (frame_vars.has(request.frame)) {
			_answer_vars(request);
		} else {
			var_requests.push_back(request);
			_ensure_vars(request.frame);
		}
		return true;
	}

	if (method == "Debugger.enable") {
		client.enabled = true;
		_connect();
		client.told.clear();
		Vector<String> paths;
		_list_scripts("res://", paths);
		for (const String &path : paths) {
			_tell_script(p_connection, client, path);
		}
		if (stopped && has_frames) {
			_send_paused(p_connection);
		}
		return false; // The game answers, and tells of its page's own scripts.
	}
	if (method == "Debugger.disable") {
		client.enabled = false;
		client.paused = false;
		return false;
	}
	if (method == "Debugger.getScriptSource") {
		const String script_id = params.get("scriptId", String());
		if (!script_id.begins_with("gd:")) {
			return false;
		}
		Dictionary result;
		result["scriptSource"] = _remote_text(script_id.substr(3));
		_result(p_connection, id, result);
		return true;
	}
	if (method == "Debugger.getPossibleBreakpoints") {
		const Dictionary start = params.get("start", Dictionary());
		const String script_id = start.get("scriptId", String());
		if (!script_id.begins_with("gd:")) {
			return false;
		}
		const Vector<String> lines = _remote_text(script_id.substr(3)).split("\n");
		const Dictionary end = params.get("end", start);
		Array locations;
		const int from = start.get("lineNumber", 0);
		const int to = MIN((int)end.get("lineNumber", from), lines.size() - 1);
		for (int line = from; line <= to && line >= 0; line++) {
			if (_is_executable_line(lines[line])) {
				Dictionary location;
				location["scriptId"] = script_id;
				location["lineNumber"] = line;
				location["columnNumber"] = 0;
				locations.push_back(location);
			}
		}
		Dictionary result;
		result["locations"] = locations;
		_result(p_connection, id, result);
		return true;
	}
	if (method == "Debugger.setBreakpointByUrl") {
		const String path = _path_of(params.get("url", String()));
		if (path.is_empty() || !node) {
			return false;
		}
		const Vector<String> lines = _remote_text(path).split("\n");
		int line = params.get("lineNumber", 0);
		const int limit = MIN(lines.size(), line + 10);
		for (; line < limit && !_is_executable_line(lines[line]); line++) {
		}
		Array locations;
		// An id of its own for every request, though two may land on the same line (a click on a line that has no statement moves to the next
		// one, and the frontend asks again for that line and removes the first): the line stays set until the last of them is removed.
		const String breakpoint_id = vformat("gd:%d:%s:%d", ++breakpoint_serial, path, line + 1);
		if (line < limit) {
			node->set_breakpoint(path, line + 1, true);
			Array bp = { path, line + 1 };
			breakpoints[breakpoint_id] = bp;
			Dictionary location;
			location["scriptId"] = _script_id(path);
			location["lineNumber"] = line;
			location["columnNumber"] = 0;
			locations.push_back(location);
		}
		Dictionary result;
		result["breakpointId"] = breakpoint_id;
		result["locations"] = locations;
		_result(p_connection, id, result);
		return true;
	}
	if (method == "Debugger.removeBreakpoint") {
		const String breakpoint_id = params.get("breakpointId", String());
		if (!breakpoint_id.begins_with("gd:")) {
			return false;
		}
		const Array *found = breakpoints.getptr(breakpoint_id);
		if (found && node) {
			const Array bp = *found;
			breakpoints.erase(breakpoint_id);
			bool shared = false;
			for (const KeyValue<String, Array> &kv : breakpoints) {
				shared = shared || (String(kv.value[0]) == String(bp[0]) && int(kv.value[1]) == int(bp[1]));
			}
			if (!shared) {
				node->set_breakpoint(String(bp[0]), int(bp[1]), false);
			}
		}
		_result(p_connection, id);
		return true;
	}
	if (method == "Debugger.setBreakpointsActive") {
		if (debugger && bool(params.get("active", true)) == debugger->is_skip_breakpoints()) {
			debugger->debug_skip_breakpoints();
		}
		_result(p_connection, id);
		return true;
	}
	if (method == "Debugger.resume" || method == "Debugger.stepOver" || method == "Debugger.stepInto" || method == "Debugger.stepOut") {
		if (debugger && debugger->is_breaked()) {
			if (method == "Debugger.resume") {
				debugger->debug_continue();
			} else if (method == "Debugger.stepOver") {
				debugger->debug_next();
			} else if (method == "Debugger.stepInto") {
				debugger->debug_step();
			} else {
				debugger->debug_out();
			}
		}
		_result(p_connection, id); // Debugger.resumed follows when the game says it runs.
		return true;
	}
	if (method == "Debugger.pause") {
		// The frontend sends one when it attaches to a page that waits for it, just before it lets the page run: that is not a pause.
		if (!client.waiting && debugger && !debugger->is_breaked()) {
			debugger->debug_break();
		}
		_result(p_connection, id);
		return true;
	}
	if (method == "Debugger.evaluateOnCallFrame") {
		// The console's own evaluation, which reads the names of the top frame (phase 2): the frame in the message is not looked at.
		Dictionary m = p_message.duplicate();
		m["method"] = "Runtime.evaluate";
		Dictionary p = params.duplicate();
		p.erase("callFrameId");
		m["params"] = p;
		r_forward = JSON::stringify(m);
		return true;
	}
	if (method == "Debugger.setVariableValue") {
		_error(p_connection, id, "A local of a paused frame is a copy: change a member from the Console.");
		return true;
	}
	return false;
}

void CdpGameDebugger::client_closed(uint32_t p_connection) {
	clients.erase(p_connection);
	LocalVector<VarRequest> rest;
	for (const VarRequest &r : var_requests) {
		if (r.connection != p_connection) {
			rest.push_back(r);
		}
	}
	var_requests = rest;
}

void CdpGameDebugger::game_stopped() {
	_breaked(false, false, String(), false);
	breakpoints.clear();
}

} // namespace HtmlUI
