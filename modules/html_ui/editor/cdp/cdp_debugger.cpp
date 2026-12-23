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
#include "html_ui_cdp.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "core/object/script_language.h"
#include "editor/debugger/editor_debugger_node.h"
#include "editor/debugger/script_editor_debugger.h"

#include "modules/modules_enabled.gen.h" // For gdscript.

#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript_parser.h"
#endif

namespace HtmlUI {

// ---------------------------------------------------------------------------------------------------------------------
// Names and places

static const int MAX_SCRIPTS = 2000;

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

#ifdef MODULE_GDSCRIPT_ENABLED
static void _collect_suite(const GDScriptParser::SuiteNode *p_suite, HashSet<int> &r_lines, LocalVector<Vector2i> &r_spans);

static void _collect_function(const GDScriptParser::FunctionNode *p_function, HashSet<int> &r_lines, LocalVector<Vector2i> &r_spans) {
	if (p_function) {
		_collect_suite(p_function->body, r_lines, r_spans);
	}
}

static void _collect_suite(const GDScriptParser::SuiteNode *p_suite, HashSet<int> &r_lines, LocalVector<Vector2i> &r_spans) {
	if (!p_suite) {
		return;
	}
	for (const GDScriptParser::Node *s : p_suite->statements) {
		if (!s) {
			continue;
		}
		r_lines.insert(s->start_line);
		if (s->end_line > s->start_line) {
			r_spans.push_back(Vector2i(s->start_line, s->end_line));
		}
		switch (s->type) {
			case GDScriptParser::Node::IF: {
				const GDScriptParser::IfNode *n = static_cast<const GDScriptParser::IfNode *>(s);
				_collect_suite(n->true_block, r_lines, r_spans);
				_collect_suite(n->false_block, r_lines, r_spans);
			} break;
			case GDScriptParser::Node::FOR: {
				_collect_suite(static_cast<const GDScriptParser::ForNode *>(s)->loop, r_lines, r_spans);
			} break;
			case GDScriptParser::Node::WHILE: {
				_collect_suite(static_cast<const GDScriptParser::WhileNode *>(s)->loop, r_lines, r_spans);
			} break;
			case GDScriptParser::Node::MATCH: {
				for (const GDScriptParser::MatchBranchNode *branch : static_cast<const GDScriptParser::MatchNode *>(s)->branches) {
					r_lines.insert(branch->start_line);
					_collect_suite(branch->block, r_lines, r_spans);
				}
			} break;
			default:
				break;
		}
	}
}

static void _collect_class(const GDScriptParser::ClassNode *p_class, HashSet<int> &r_lines, LocalVector<Vector2i> &r_spans) {
	for (const GDScriptParser::ClassNode::Member &member : p_class->members) {
		switch (member.type) {
			case GDScriptParser::ClassNode::Member::FUNCTION:
				_collect_function(member.function, r_lines, r_spans);
				break;
			case GDScriptParser::ClassNode::Member::CLASS:
				_collect_class(member.m_class, r_lines, r_spans);
				break;
			case GDScriptParser::ClassNode::Member::VARIABLE: {
				const GDScriptParser::VariableNode *v = member.variable;
				if (v->initializer) {
					r_lines.insert(v->initializer->start_line);
				} else if (v->datatype_specifier) {
					r_lines.insert(v->start_line);
				}
				if (v->property == GDScriptParser::VariableNode::PROP_INLINE) {
					_collect_function(v->setter, r_lines, r_spans);
					_collect_function(v->getter, r_lines, r_spans);
				}
			} break;
			default:
				break;
		}
	}
}
#endif

bool CdpGameDebugger::statement_lines(const String &p_source, const String &p_path, HashSet<int> &r_lines) {
#ifdef MODULE_GDSCRIPT_ENABLED
	GDScriptParser parser;
	if (parser.parse(p_source, p_path, false) != OK || !parser.get_tree()) {
		return false;
	}
	LocalVector<Vector2i> spans;
	_collect_class(parser.get_tree(), r_lines, spans);
	// A lambda's body is not a statement of the function that holds it, and the parser's tree here does not reach into expressions: the lines inside a
	// statement that spells out a `func` are taken as statements (a line that only closes a bracket is not).
	const Vector<String> lines = p_source.split("\n");
	for (const Vector2i &span : spans) {
		bool has_lambda = false;
		for (int line = span.x; line <= span.y && line <= lines.size() && !has_lambda; line++) {
			has_lambda = lines[line - 1].contains("func(") || lines[line - 1].contains("func (");
		}
		if (!has_lambda) {
			continue;
		}
		for (int line = span.x + 1; line <= span.y && line <= lines.size(); line++) {
			const String text = lines[line - 1].strip_edges();
			if (!text.is_empty() && !text.begins_with("#") && !text.begins_with(")") && !text.begins_with("]") && !text.begins_with("}")) {
				r_lines.insert(line);
			}
		}
	}
	return true;
#else
	return false;
#endif
}

bool CdpGameDebugger::_is_statement_line(const String &p_path, const String &p_text, const Vector<String> &p_lines, int p_line) {
	if (p_line < 0 || p_line >= p_lines.size()) {
		return false;
	}
	Statements &cached = statements[p_path];
	const String hash = p_text.md5_text();
	if (cached.hash != hash) {
		cached.hash = hash;
		cached.lines.clear();
		cached.parsed = statement_lines(p_text, p_path, cached.lines);
	}
	return cached.parsed ? cached.lines.has(p_line + 1) : _is_executable_line(p_lines[p_line]);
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

// ---------------------------------------------------------------------------------------------------------------------
// The editor's debugger

CdpGameDebugger::CdpGameDebugger(CdpServer *p_server, HtmlUICdp *p_cdp) {
	server = p_server;
	cdp = p_cdp;
}

// The signals of the game's debugger (a tab of the debugger panel, one for each game run from the editor), connected once.
void CdpGameDebugger::_connect(int p_session) {
	EditorDebuggerNode *node = EditorDebuggerNode::get_singleton();
	ScriptEditorDebugger *debugger = node ? node->get_debugger(p_session) : nullptr;
	if (!debugger) {
		return;
	}
	Stop &stop = stops[p_session];
	if (stop.debugger == debugger->get_instance_id()) {
		return;
	}
	stop.debugger = debugger->get_instance_id();
	debugger->connect("breaked", callable_mp(this, &CdpGameDebugger::_breaked).bind(p_session));
	debugger->connect("stack_dump", callable_mp(this, &CdpGameDebugger::_stack_dump).bind(p_session));
}

void CdpGameDebugger::_to_game(uint32_t p_connection, const Dictionary &p_message) {
	if (cdp) {
		cdp->game_relay(p_connection, JSON::stringify(p_message));
	}
}

void CdpGameDebugger::_breaked(bool p_really, bool p_can_debug, const String &p_reason, bool p_has_stackdump, int p_session) {
	if (!p_really) {
		_end_stop(p_session, true); // The game runs again, whichever tool said so.
		return;
	}
	Stop &stop = stops[p_session];
	stop.stopped = true;
	stop.has_frames = false;
	stop.reason = p_reason;
	stop.frames = Array();
	stop.serial = ++stop_counter;
	_forget_questions(p_session);
}

// The questions of a stop that is over have no use.
void CdpGameDebugger::_forget_questions(int p_session) {
	LocalVector<int64_t> gone;
	for (const KeyValue<int64_t, Question> &kv : questions) {
		const Client *c = clients.getptr(kv.value.connection);
		if (!c || c->session == p_session) {
			gone.push_back(kv.key);
		}
	}
	for (int64_t id : gone) {
		questions.erase(id);
	}
}

void CdpGameDebugger::_end_stop(int p_session, bool p_game_runs) {
	Stop *found = stops.getptr(p_session);
	if (!found) {
		return;
	}
	Stop &stop = *found;
	const bool was = stop.stopped;
	stop.stopped = false;
	stop.has_frames = false;
	stop.frames = Array();
	stop.serial = ++stop_counter;
	_forget_questions(p_session);
	if (!was) {
		return;
	}
	LocalVector<uint32_t> told;
	LocalVector<uint32_t> held;
	for (KeyValue<uint32_t, Client> &kv : clients) {
		if (kv.value.session != p_session) {
			continue;
		}
		kv.value.this_request = 0;
		if (kv.value.paused) {
			kv.value.paused = false;
			told.push_back(kv.key);
		}
		if (kv.value.enabled) {
			held.push_back(kv.key);
		}
	}
	for (uint32_t connection : told) {
		_event(connection, "Debugger.resumed", Dictionary());
	}
	if (!p_game_runs) {
		return;
	}
	for (uint32_t connection : held) {
		// What the stop held in the game goes with it (the answer is not for the client).
		Question q;
		q.connection = connection;
		const int64_t id = GAME_ID_BASE + (++question_serial);
		questions[id] = q;
		Dictionary params;
		params["objectGroup"] = "godot-scope";
		Dictionary m;
		m["id"] = id;
		m["method"] = "Runtime.releaseObjectGroup";
		m["params"] = params;
		_to_game(connection, m);
	}
}

void CdpGameDebugger::_stack_dump(const Array &p_frames, int p_session) {
	Stop *found = stops.getptr(p_session);
	if (!found || !found->stopped) {
		return;
	}
	found->frames = p_frames;
	found->has_frames = true;
	LocalVector<uint32_t> targets;
	for (const KeyValue<uint32_t, Client> &kv : clients) {
		if (kv.value.enabled && kv.value.session == p_session) {
			targets.push_back(kv.key);
		}
	}
	for (uint32_t connection : targets) {
		_ask_this(connection);
	}
}

// The `this` of each frame is the object of its script: the game holds it for the client and describes it, so the frame shows what it is. The
// stop is told to the client when the game has answered.
void CdpGameDebugger::_ask_this(uint32_t p_connection) {
	Client *c = clients.getptr(p_connection);
	const Stop *stop = c ? stops.getptr(c->session) : nullptr;
	if (!c || !stop || !c->enabled || !stop->has_frames) {
		return;
	}
	Question q;
	q.connection = p_connection;
	q.serial = stop->serial;
	q.is_this = true;
	const int64_t id = GAME_ID_BASE + (++question_serial);
	questions[id] = q;
	c->this_request = id;
	Dictionary params;
	params["frames"] = stop->frames.size();
	Dictionary m;
	m["id"] = id;
	m["method"] = "Godot.frameThis";
	m["params"] = params;
	_to_game(p_connection, m);
}

bool CdpGameDebugger::take_game_reply(uint32_t p_connection, const String &p_text) {
	if (questions.is_empty()) {
		return false;
	}
	const Variant parsed = JSON::parse_string(p_text);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary d = parsed;
	if (!d.has("id") || d["id"].get_type() == Variant::NIL) {
		return false;
	}
	const int64_t id = d["id"];
	if (id < GAME_ID_BASE) {
		return false;
	}
	const Question *q = questions.getptr(id);
	if (!q) {
		return true; // Ours, and from a stop that is over.
	}
	const Question question = *q;
	questions.erase(id);
	Client *c = clients.getptr(question.connection);
	const Stop *stop = c ? stops.getptr(c->session) : nullptr;
	if (question.is_this && c && stop && stop->stopped && question.serial == stop->serial && c->this_request == id) {
		c->this_request = 0;
		Array this_list;
		if (d.has("result") && Dictionary(d["result"]).has("this")) {
			this_list = Dictionary(d["result"])["this"];
		}
		_send_paused(question.connection, this_list);
	}
	return true;
}

Dictionary CdpGameDebugger::_paused_params(uint32_t p_connection, Client &r_client, const Stop &p_stop, const Array &p_this) {
	Array call_frames;
	Array hits;
	for (int i = 0; i < p_stop.frames.size(); i++) {
		const Dictionary f = p_stop.frames[i];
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
			object["objectId"] = vformat("godot-scope:%d:%d:%d", p_stop.serial, i, s);
			Dictionary scope;
			scope["type"] = types[s];
			scope["object"] = object;
			scope["name"] = names[s];
			scopes.push_back(scope);
		}
		Dictionary frame;
		frame["callFrameId"] = vformat("godot:%d:%d", p_stop.serial, i);
		frame["functionName"] = f.get("function", String());
		frame["location"] = location;
		frame["url"] = _url_of(path);
		frame["scopeChain"] = scopes;
		Dictionary self;
		if (i < p_this.size() && p_this[i].get_type() == Variant::DICTIONARY) {
			self = p_this[i];
		} else {
			self["type"] = "undefined";
		}
		frame["this"] = self;
		frame["canBeRestarted"] = false;
		call_frames.push_back(frame);
		if (i == 0) {
			for (const KeyValue<String, Breakpoint> &kv : breakpoints) {
				if (kv.value.path == path && kv.value.line == line) {
					hits.push_back(kv.key);
				}
			}
		}
	}
	Dictionary params;
	params["callFrames"] = call_frames;
	params["hitBreakpoints"] = hits;
	// The engine's own words for a stop that is no error: a breakpoint, a `breakpoint` statement and a step (which says "Breakpoint" too).
	if (p_stop.reason.is_empty() || p_stop.reason == "Breakpoint" || p_stop.reason == "Breakpoint Statement") {
		params["reason"] = "other";
	} else {
		params["reason"] = "exception";
		Dictionary data;
		data["type"] = "object";
		data["className"] = "Error";
		data["description"] = p_stop.reason;
		params["data"] = data;
	}
	return params;
}

void CdpGameDebugger::_send_paused(uint32_t p_connection, const Array &p_this) {
	Client *c = clients.getptr(p_connection);
	const Stop *stop = c ? stops.getptr(c->session) : nullptr;
	if (!c || !stop || !c->enabled || !stop->has_frames) {
		return;
	}
	c->paused = true;
	_event(p_connection, "Debugger.paused", _paused_params(p_connection, *c, *stop, p_this));
}

int CdpGameDebugger::_frame_of(const Client &p_client, const String &p_id) const {
	const Stop *stop = stops.getptr(p_client.session);
	const Vector<String> parts = p_id.split(":");
	if (!stop || parts.size() < 3 || !stop->stopped || parts[1].to_int() != int(stop->serial)) {
		return -1;
	}
	const int frame = parts[2].to_int();
	return frame >= 0 && frame < stop->frames.size() ? frame : -1;
}

// ---------------------------------------------------------------------------------------------------------------------
// Breakpoints

Array CdpGameDebugger::_breakpoint_table() const {
	struct Row {
		String path;
		int line = 0;
		bool plain = false; // A breakpoint with no condition is on the line (a client's, or Godot's own): the game always stops there.
		Array entries;
	};
	HashMap<String, Row> rows;
	for (const KeyValue<String, Breakpoint> &kv : breakpoints) {
		const Breakpoint &bp = kv.value;
		Row &row = rows[vformat("%s:%d", bp.path, bp.line)];
		row.path = bp.path;
		row.line = bp.line;
		if (bp.condition.is_empty()) {
			row.plain = true;
		} else {
			Dictionary entry;
			entry["log"] = bp.log;
			entry["text"] = bp.condition;
			row.entries.push_back(entry);
		}
	}
	Array table;
	for (const KeyValue<String, Row> &kv : rows) {
		if (kv.value.plain || godot_had.has(kv.key)) {
			continue;
		}
		Dictionary row;
		row["path"] = kv.value.path;
		row["line"] = kv.value.line;
		row["entries"] = kv.value.entries;
		table.push_back(row);
	}
	return table;
}

void CdpGameDebugger::send_table(int p_session) {
	if (cdp) {
		cdp->game_table(_breakpoint_table(), p_session);
	}
}

void CdpGameDebugger::_show_in_script_editor(const String &p_path, int p_line, bool p_on) {
	EditorDebuggerNode *node = EditorDebuggerNode::get_singleton();
	Ref<Script> script = ResourceLoader::load(p_path);
	if (node && script.is_valid()) {
		node->emit_signal(SNAME("breakpoint_set_in_tree"), script, p_line - 1, p_on);
	}
}

// A client's breakpoint is gone. The line goes from Godot when no other id is on it and Godot did not have it before a client set it.
void CdpGameDebugger::_remove_breakpoint(const String &p_id) {
	const Breakpoint *found = breakpoints.getptr(p_id);
	if (!found) {
		return;
	}
	const Breakpoint bp = *found;
	breakpoints.erase(p_id);
	Client *c = clients.getptr(bp.connection);
	if (c) {
		c->breakpoints.erase(p_id);
	}
	for (const KeyValue<String, Breakpoint> &kv : breakpoints) {
		if (kv.value.path == bp.path && kv.value.line == bp.line) {
			return; // The caller tells the games.
		}
	}
	EditorDebuggerNode *node = EditorDebuggerNode::get_singleton();
	if (node && !godot_had.has(vformat("%s:%d", bp.path, bp.line))) {
		node->set_breakpoint(bp.path, bp.line, false);
		_show_in_script_editor(bp.path, bp.line, false);
	}
	godot_had.erase(vformat("%s:%d", bp.path, bp.line));
}

// ---------------------------------------------------------------------------------------------------------------------
// The client's messages

bool CdpGameDebugger::handle(uint32_t p_connection, int p_session, const Dictionary &p_message, String &r_forward) {
	const String method = p_message.get("method", String());
	if (!method.begins_with("Debugger.") && !method.begins_with("Page.waitFor") && !method.begins_with("Runtime.runIf") && method != "Runtime.getProperties" && method != "Runtime.releaseObject") {
		return false;
	}
	const int64_t id = p_message.get("id", 0);
	const Dictionary params = p_message.get("params", Dictionary());
	Client &client = clients[p_connection];
	client.session = p_session;

	if (method == "Page.waitForDebugger") {
		client.waiting = true;
		return false;
	}
	if (method == "Runtime.runIfWaitingForDebugger") {
		client.waiting = false;
		return false;
	}
	EditorDebuggerNode *node = EditorDebuggerNode::get_singleton();
	ScriptEditorDebugger *debugger = node ? node->get_debugger(p_session) : nullptr;
	const Stop *stop = stops.getptr(p_session);

	if (method == "Runtime.getProperties" || method == "Runtime.releaseObject") {
		const String object_id = params.get("objectId", String());
		if (!object_id.begins_with("godot-scope:")) {
			return false;
		}
		if (method == "Runtime.releaseObject") {
			_result(p_connection, id);
			return true;
		}
		const int frame = _frame_of(client, object_id);
		if (frame < 0) {
			Dictionary result;
			result["result"] = Array();
			_result(p_connection, id, result);
			return true;
		}
		// The game lists the scope: the frame and the scope are in its own words.
		Dictionary m = p_message.duplicate();
		Dictionary p = params.duplicate();
		const Vector<String> parts = object_id.split(":");
		p["objectId"] = vformat("godot-scope:%d:%d", frame, parts.size() > 3 ? parts[3].to_int() : 0);
		m["params"] = p;
		r_forward = JSON::stringify(m);
		return true;
	}

	if (method == "Debugger.setPauseOnExceptions") {
		// Godot's debugger stops at an error unless the switch of the Debugger panel (the bell) says to ignore them, and DevTools' button is the same
		// switch: "none" ignores errors, any other state stops at them (Godot reports only errors it did not catch, so uncaught, caught and all are alike).
		// The setting a frontend sends when it attaches is not a choice of the user and changes nothing.
		const String state = params.get("state", String("none"));
		if (!client.exceptions_seen) {
			client.exceptions_seen = true;
			return false;
		}
		if (debugger) {
			if (!ignore_errors_before.has(p_session)) {
				ignore_errors_before[p_session] = debugger->is_ignore_error_breaks();
			}
			if (debugger->is_ignore_error_breaks() != (state == "none")) {
				debugger->debug_ignore_error_breaks();
			}
			client.exceptions_changed = true;
		}
		return false; // The game answers.
	}
	if (method == "Debugger.enable") {
		client.enabled = true;
		_connect(p_session);
		stop = stops.getptr(p_session);
		client.told.clear();
		Vector<String> paths;
		_list_scripts("res://", paths);
		for (const String &path : paths) {
			_tell_script(p_connection, client, path);
		}
		if (stop && stop->stopped && stop->has_frames) {
			_ask_this(p_connection);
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
		const String text = _remote_text(script_id.substr(3));
		const Vector<String> lines = text.split("\n");
		const Dictionary end = params.get("end", start);
		Array locations;
		const int from = start.get("lineNumber", 0);
		const int to = MIN((int)end.get("lineNumber", from), lines.size() - 1);
		for (int line = from; line <= to && line >= 0; line++) {
			if (_is_statement_line(script_id.substr(3), text, lines, line)) {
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
		const String text = _remote_text(path);
		const Vector<String> lines = text.split("\n");
		int line = params.get("lineNumber", 0);
		const int limit = MIN(lines.size(), line + 10);
		for (; line < limit && !_is_statement_line(path, text, lines, line); line++) {
		}
		Array locations;
		// An id of its own for every request, though two may land on the same line (a click on a line that has no statement moves to the next
		// one, and the frontend asks again for that line and removes the first): the line stays set until the last of them is removed.
		const String breakpoint_id = vformat("gd:%d:%s:%d", ++breakpoint_serial, path, line + 1);
		if (line < limit) {
			bool taken = false;
			for (const KeyValue<String, Breakpoint> &kv : breakpoints) {
				taken = taken || (kv.value.path == path && kv.value.line == line + 1);
			}
			if (!taken && node->has_breakpoint(path, line + 1)) {
				godot_had.insert(vformat("%s:%d", path, line + 1)); // Godot's own: it stays when the client goes.
			}
			node->set_breakpoint(path, line + 1, true);
			_show_in_script_editor(path, line + 1, true);
			Breakpoint bp;
			bp.path = path;
			bp.line = line + 1;
			bp.connection = p_connection;
			// A condition, or the logpoint DevTools makes of a message: `/** DEVTOOLS_LOGPOINT */ console.log(a, b)`.
			// The frontend adds a comment line to what it sends (`//# sourceURL=debugger://breakpoint`), which is not part of the expression.
			String condition;
			for (const String &part : String(params.get("condition", String())).split("\n")) {
				if (!part.strip_edges().begins_with("//#")) {
					condition += (condition.is_empty() ? "" : "\n") + part;
				}
			}
			condition = condition.strip_edges();
			if (condition.begins_with("/** DEVTOOLS_LOGPOINT */")) {
				condition = condition.substr(String("/** DEVTOOLS_LOGPOINT */").length()).strip_edges();
				bp.log = true;
			}
			bp.condition = condition;
			breakpoints[breakpoint_id] = bp;
			client.breakpoints.push_back(breakpoint_id);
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
		send_table();
		return true;
	}
	if (method == "Debugger.removeBreakpoint") {
		const String breakpoint_id = params.get("breakpointId", String());
		if (!breakpoint_id.begins_with("gd:")) {
			return false;
		}
		_remove_breakpoint(breakpoint_id);
		_result(p_connection, id);
		send_table();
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
		// The game evaluates it with the names of that frame (cdp_evaluate.h): the console's own evaluation, with the frame's number.
		const int frame = _frame_of(client, params.get("callFrameId", String()));
		if (frame < 0) {
			_error(p_connection, id, "The frame is gone: the game runs again.");
			return true;
		}
		Dictionary m = p_message.duplicate();
		m["method"] = "Runtime.evaluate";
		Dictionary p = params.duplicate();
		p.erase("callFrameId");
		p["godotFrame"] = frame;
		m["params"] = p;
		r_forward = JSON::stringify(m);
		return true;
	}
	if (method == "Debugger.setVariableValue") {
		// A member of the frame's object is written; a local is a copy and the game says so.
		const int frame = _frame_of(client, params.get("callFrameId", String()));
		if (frame < 0) {
			_error(p_connection, id, "The frame is gone: the game runs again.");
			return true;
		}
		Dictionary m = p_message.duplicate();
		m["method"] = "Godot.setFrameVariable";
		Dictionary p;
		p["frame"] = frame;
		p["scopeNumber"] = params.get("scopeNumber", 0);
		p["variableName"] = params.get("variableName", String());
		p["newValue"] = params.get("newValue", Dictionary());
		m["params"] = p;
		r_forward = JSON::stringify(m);
		return true;
	}
	return false;
}

void CdpGameDebugger::_restore_error_breaks(int p_session) {
	for (const KeyValue<uint32_t, Client> &kv : clients) {
		if (kv.value.session == p_session && kv.value.exceptions_changed) {
			return; // Another client's choice stands.
		}
	}
	const bool *before = ignore_errors_before.getptr(p_session);
	if (!before) {
		return;
	}
	const bool ignore = *before;
	ignore_errors_before.erase(p_session);
	EditorDebuggerNode *node = EditorDebuggerNode::get_singleton();
	ScriptEditorDebugger *debugger = node ? node->get_debugger(p_session) : nullptr;
	if (debugger && debugger->is_ignore_error_breaks() != ignore) {
		debugger->debug_ignore_error_breaks();
	}
}

// A client left (closed DevTools, or the page was lost): what it set in Godot's debugger goes with it.
void CdpGameDebugger::client_closed(uint32_t p_connection) {
	if (Client *c = clients.getptr(p_connection)) {
		Vector<String> own;
		for (const String &id : c->breakpoints) {
			own.push_back(id);
		}
		for (const String &id : own) {
			_remove_breakpoint(id);
		}
		if (!own.is_empty()) {
			send_table();
		}
	}
	int session = -1;
	bool changed = false;
	if (const Client *c = clients.getptr(p_connection)) {
		session = c->session;
		changed = c->exceptions_changed;
	}
	clients.erase(p_connection);
	if (changed) {
		_restore_error_breaks(session);
	}
	LocalVector<int64_t> gone;
	for (const KeyValue<int64_t, Question> &kv : questions) {
		if (kv.value.connection == p_connection) {
			gone.push_back(kv.key);
		}
	}
	for (int64_t id : gone) {
		questions.erase(id);
	}
}

// The game of a session ended: its stop is over. The breakpoints stay (they are Godot's, and a client set them for the next run too).
void CdpGameDebugger::game_stopped(int p_session) {
	_end_stop(p_session, false);
	ignore_errors_before.erase(p_session);
}

} // namespace HtmlUI
