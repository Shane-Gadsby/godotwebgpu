/**************************************************************************/
/*  cdp_console.cpp                                                       */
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

#include "cdp_console.h"

#include "../../css/css_types.h"
#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_evaluate.h"
#include "cdp_output.h"
#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"

namespace HtmlUI {

// The console: Runtime and Log, the page's entries (HtmlConsole) as the protocol's console messages, and the few queries Runtime.evaluate
// understands. There is no JavaScript: a running game's page also takes Godot expressions (cdp_evaluate.cpp), the UI screen's does not.
//
// Which event carries what:
//  - a handler's failure with its element still in the page: Runtime.consoleAPICalled (type error or warning) whose arguments name the event,
//    the reason, the handler and the element as a node remote object, which the frontend shows as a link that selects it in Elements;
//  - one whose element is gone (the page was loaded again, the handler removed it): Runtime.exceptionThrown for an error, a plain
//    consoleAPICalled for a warning;
//  - what is about the page itself (a binding that cannot be read, a file that is missing, a style that was dropped): Log.entryAdded.
// Each message carries the script's or the page's file and line as its stack trace, which the frontend shows as a link.

static const int EXECUTION_CONTEXT = 1;
static const int MAX_LISTS = 32;
static const int MAX_LIST_NODES = 2000;
static const int MAX_EXPRESSION = 4096;
static const int MAX_SELECTOR = 1024;
static const int MAX_PREVIEW = 100;

String cdp_file_url(const String &p_file) {
	if (p_file.is_empty()) {
		return String();
	}
	String path = p_file;
	if (path.begins_with("res://") || path.begins_with("user://")) {
		path = ProjectSettings::get_singleton()->globalize_path(path);
	}
	if (path.begins_with("/")) {
		return "file://" + path;
	}
	if (path.length() > 2 && path[1] == ':') {
		return "file:///" + path.replace("\\", "/");
	}
	return p_file;
}

static double _wall_ms(uint64_t p_ticks_msec) {
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	return OS::get_singleton()->get_unix_time() * 1000.0 - (double)(now - MIN(p_ticks_msec, now));
}

static Dictionary _call_frame(const HtmlConsole::Frame &p_frame) {
	Dictionary d;
	d["functionName"] = p_frame.function;
	d["scriptId"] = "0";
	d["url"] = cdp_file_url(p_frame.file);
	d["lineNumber"] = MAX(0, p_frame.line - 1);
	d["columnNumber"] = 0;
	return d;
}

static bool _stack_trace(const HtmlConsole::Entry &p_entry, Dictionary &r_trace) {
	Array frames;
	for (const HtmlConsole::Frame &f : p_entry.stack) {
		if (!f.file.is_empty()) {
			frames.push_back(_call_frame(f));
		}
	}
	if (frames.is_empty()) {
		return false;
	}
	r_trace["callFrames"] = frames;
	return true;
}

static String _api_type(HtmlConsole::Level p_level) {
	switch (p_level) {
		case HtmlConsole::LEVEL_ERROR:
			return "error";
		case HtmlConsole::LEVEL_WARNING:
			return "warning";
		case HtmlConsole::LEVEL_INFO:
			return "info";
		default:
			return "log";
	}
}

static String _log_level(HtmlConsole::Level p_level) {
	switch (p_level) {
		case HtmlConsole::LEVEL_ERROR:
			return "error";
		case HtmlConsole::LEVEL_WARNING:
			return "warning";
		case HtmlConsole::LEVEL_INFO:
			return "info";
		default:
			return "verbose";
	}
}

static Dictionary _string_object(const String &p_text) {
	Dictionary d;
	d["type"] = "string";
	d["value"] = p_text;
	return d;
}

// The text of an entry as one string, for what has no arguments to show (an exception's description, a log entry's text).
static String _entry_text(const HtmlConsole::Entry &p_entry, int p_total) {
	String text = p_entry.text;
	if (!p_entry.event_type.is_empty()) {
		text = vformat("Event handler %s (%s): %s", p_entry.level == HtmlConsole::LEVEL_ERROR ? "error" : "warning", p_entry.event_type, text);
	}
	if (!p_entry.handler.is_empty()) {
		text += "\nHandler: " + p_entry.handler;
	}
	if (!p_entry.element.is_empty()) {
		text += "\nElement: " + p_entry.element;
	}
	if (!p_entry.note.is_empty()) {
		text += "\n" + p_entry.note;
	}
	if (p_total > 1) {
		text += vformat("\n(seen %d times)", p_total);
	}
	return text;
}

static void _send_api_call(CdpSession &p_session, const String &p_type, const Array &p_args, double p_timestamp, const HtmlConsole::Entry &p_entry) {
	Dictionary params;
	params["type"] = p_type;
	params["args"] = p_args;
	params["executionContextId"] = EXECUTION_CONTEXT;
	params["timestamp"] = p_timestamp;
	Dictionary trace;
	if (_stack_trace(p_entry, trace)) {
		params["stackTrace"] = trace;
	}
	p_session.send_event("Runtime.consoleAPICalled", params);
}

// One entry of the console to one client. p_already is how many occurrences it was told of before (0: the first time).
static void _send_entry(CdpSession &p_session, HtmlView *p_view, const HtmlConsole::Entry &p_entry, int p_already) {
	const double timestamp = _wall_ms(p_entry.last_msec);
	const bool live = p_entry.node != INVALID_NODE && p_view->is_handle_valid(p_entry.node, p_entry.generation, p_entry.epoch) && p_session.get_page()->node_to_id(p_entry.node) > 0;
	if (p_entry.origin == HtmlConsole::ORIGIN_EVENT) {
		if (!p_session.is_domain_enabled("Runtime")) {
			return;
		}
		if (!live && p_entry.level == HtmlConsole::LEVEL_ERROR) {
			// No element to link to: an exception, as the frontend shows an uncaught error, with the stack.
			Dictionary exception;
			exception["type"] = "object";
			exception["subtype"] = "error";
			exception["className"] = "Error";
			exception["description"] = "Error: " + _entry_text(p_entry, p_entry.count);
			Dictionary details;
			details["exceptionId"] = (int64_t)p_entry.serial;
			details["text"] = "Uncaught";
			details["lineNumber"] = p_entry.stack.is_empty() ? 0 : MAX(0, p_entry.stack[0].line - 1);
			details["columnNumber"] = 0;
			details["url"] = p_entry.stack.is_empty() ? String() : cdp_file_url(p_entry.stack[0].file);
			details["executionContextId"] = EXECUTION_CONTEXT;
			details["exception"] = exception;
			Dictionary trace;
			if (_stack_trace(p_entry, trace)) {
				details["stackTrace"] = trace;
			}
			Dictionary params;
			params["timestamp"] = timestamp;
			params["exceptionDetails"] = details;
			p_session.send_event("Runtime.exceptionThrown", params);
			return;
		}
		// The words are separate arguments: the frontend reads the first one as a format string, so nothing a page chose (an event's type,
		// a handler's text) goes in it.
		Array args;
		args.push_back(_string_object(p_entry.level == HtmlConsole::LEVEL_ERROR ? "Event handler error" : "Event handler warning"));
		if (!p_entry.event_type.is_empty()) {
			args.push_back(_string_object(vformat("(%s)", p_entry.event_type)));
		}
		args.push_back(_string_object(p_entry.text));
		if (!p_entry.handler.is_empty()) {
			args.push_back(_string_object("\nHandler:"));
			args.push_back(_string_object(p_entry.handler));
		}
		if (live) {
			args.push_back(_string_object("\nElement:"));
			args.push_back(cdp_node_remote_object(p_session, p_entry.node));
		} else if (!p_entry.element.is_empty()) {
			args.push_back(_string_object("\nElement (no longer in the page):"));
			args.push_back(_string_object(p_entry.element));
		}
		if (!p_entry.note.is_empty()) {
			args.push_back(_string_object("\n" + p_entry.note));
		}
		if (p_entry.count > 1) {
			args.push_back(_string_object(vformat("\n(seen %d times, %d since the last time it was shown)", p_entry.count, p_entry.count - p_already)));
		}
		_send_api_call(p_session, _api_type(p_entry.level), args, timestamp, p_entry);
		return;
	}
	if (!p_session.is_domain_enabled("Log")) {
		return;
	}
	Dictionary entry;
	entry["source"] = "other";
	entry["level"] = _log_level(p_entry.level);
	entry["text"] = _entry_text(p_entry, p_entry.count);
	entry["timestamp"] = timestamp;
	if (!p_entry.stack.is_empty() && !p_entry.stack[0].file.is_empty()) {
		entry["url"] = cdp_file_url(p_entry.stack[0].file);
		entry["lineNumber"] = MAX(0, p_entry.stack[0].line - 1);
	}
	Dictionary trace;
	if (_stack_trace(p_entry, trace)) {
		entry["stackTrace"] = trace;
	}
	if (live) {
		// With arguments the frontend shows them instead of the text: the text, then the element as a link.
		Array args;
		args.push_back(_string_object(entry["text"]));
		args.push_back(cdp_node_remote_object(p_session, p_entry.node));
		entry["args"] = args;
	}
	Dictionary params;
	params["entry"] = entry;
	p_session.send_event("Log.entryAdded", params);
}

static void _send_notice(CdpSession &p_session, const String &p_notice) {
	const double timestamp = OS::get_singleton()->get_unix_time() * 1000.0;
	if (p_session.is_domain_enabled("Log")) {
		Dictionary entry;
		entry["source"] = "other";
		entry["level"] = "info";
		entry["text"] = p_notice;
		entry["timestamp"] = timestamp;
		Dictionary params;
		params["entry"] = entry;
		p_session.send_event("Log.entryAdded", params);
	} else {
		Dictionary params;
		params["type"] = "info";
		Array args;
		args.push_back(_string_object(p_notice));
		params["args"] = args;
		params["executionContextId"] = EXECUTION_CONTEXT;
		params["timestamp"] = timestamp;
		p_session.send_event("Runtime.consoleAPICalled", params);
	}
}

// The style warnings the page has (the CSS lint), each told once while it holds.
static void _sync_lint(CdpSession &p_session, HtmlView *p_view) {
	CdpConsoleState &state = p_session.get_console_state();
	const uint32_t revision = p_session.get_page()->get_reload_count();
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (state.lint_revision == revision) {
		return;
	}
	if (state.lint_revision != UINT32_MAX && now - state.lint_msec < 300) {
		return; // Typing reloads the page at every key: the lint is read when it settles.
	}
	state.lint_revision = revision;
	state.lint_msec = now;
	const Array warnings = p_view->get_css_warnings();
	HashSet<String> present;
	for (int i = 0; i < warnings.size() && i < 500; i++) {
		const Dictionary w = warnings[i];
		const String file = w.get("file", String());
		const int line = w.get("line", 0);
		const int column = w.get("column", 0);
		String text = w.get("message", String());
		const String property = w.get("property", String());
		const String selector = w.get("selector", String());
		if (!selector.is_empty()) {
			text += vformat(" (in %s)", selector);
		}
		const String key = vformat("%s:%d:%d:%s:%s", file, line, column, property, text);
		present.insert(key);
		if (state.lint_sent.has(key)) {
			continue;
		}
		Dictionary entry;
		entry["source"] = "other";
		entry["level"] = "warning";
		entry["text"] = text;
		entry["timestamp"] = OS::get_singleton()->get_unix_time() * 1000.0;
		if (!file.is_empty()) {
			entry["url"] = cdp_file_url(file);
			entry["lineNumber"] = MAX(0, line - 1);
			Dictionary frame;
			frame["functionName"] = "";
			frame["scriptId"] = "0";
			frame["url"] = cdp_file_url(file);
			frame["lineNumber"] = MAX(0, line - 1);
			frame["columnNumber"] = MAX(0, column - 1);
			Array frames;
			frames.push_back(frame);
			Dictionary trace;
			trace["callFrames"] = frames;
			entry["stackTrace"] = trace;
		}
		Dictionary params;
		params["entry"] = entry;
		p_session.send_event("Log.entryAdded", params);
	}
	state.lint_sent = present;
}

static void _deliver_session(CdpSession &p_session) {
	cdp_output_deliver(p_session); // The game's own output belongs to no page.
	cdp_evaluate_tick(p_session); // An input that waits for a signal may have waited long enough.
	CdpPage *page = p_session.get_page();
	const bool runtime = p_session.is_domain_enabled("Runtime");
	const bool log = p_session.is_domain_enabled("Log");
	HtmlView *view = page->get_view();
	if ((!runtime && !log) || !view) {
		return;
	}
	CdpConsoleState &state = p_session.get_console_state();
	if (!state.notice_sent) {
		state.notice_sent = true;
		const String notice = page->get_console_notice();
		if (!notice.is_empty()) {
			_send_notice(p_session, notice);
		}
	}
	if (log) {
		_sync_lint(p_session, view);
	}
	const HtmlConsole &console = view->get_console();
	if (console.get_revision() == state.seen_revision) {
		return;
	}
	state.seen_revision = console.get_revision();
	const Vector<HtmlConsole::Entry> &entries = console.get_entries();
	if (!entries.is_empty()) {
		// What fell out of the list is no longer remembered.
		Vector<uint64_t> gone;
		for (const KeyValue<uint64_t, int> &kv : state.sent) {
			if (kv.key < entries[0].serial) {
				gone.push_back(kv.key);
			}
		}
		for (const uint64_t s : gone) {
			state.sent.erase(s);
		}
	}
	for (const HtmlConsole::Entry &e : entries) {
		const int cleared = state.cleared_counts.has(e.serial) ? state.cleared_counts[e.serial] : 0;
		const int already = MAX(cleared, state.sent.has(e.serial) ? state.sent[e.serial] : 0);
		if (e.count <= already) {
			continue;
		}
		// An entry of a domain the client has not enabled stays unsent, to be told when it does.
		if ((e.origin == HtmlConsole::ORIGIN_EVENT && !runtime) || (e.origin == HtmlConsole::ORIGIN_PAGE && !log)) {
			continue;
		}
		_send_entry(p_session, view, e, already);
		state.sent[e.serial] = e.count;
	}
}

void cdp_console_enabled(CdpSession &p_session) {
	CdpConsoleState &state = p_session.get_console_state();
	// Chrome tells a client that enables the domain everything it kept; so does this. What the client was told before is told again.
	state.sent.clear();
	state.seen_revision = 0;
	_deliver_session(p_session);
}

void cdp_console_deliver(CdpServer &p_server, CdpPage &p_page) {
	p_server.for_each_session([](CdpSession *p_session) { _deliver_session(*p_session); });
}

// ---------------------------------------------------------------------------------------------------------------------
// Runtime.evaluate: the queries a page of this screen can answer. There is no JavaScript.

namespace {
enum QueryKind {
	QUERY_SELECTED, // $0
	QUERY_ONE, // $('sel'), document.querySelector('sel')
	QUERY_ALL, // $$('sel'), document.querySelectorAll('sel')
};

struct Query {
	QueryKind kind = QUERY_SELECTED;
	String selector;
	String function; // As written, for the error text: querySelector.
	String member; // `.listeners`, `.bindings` or `.pointer` after a single element: what the page does with it (cdp_events.cpp).
};

class ExpressionParser {
	const String &text;
	int at = 0;

	void _skip_space() {
		while (at < text.length() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\n' || text[at] == '\r')) {
			at++;
		}
	}
	bool _take(const char *p_word) {
		const int length = (int)strlen(p_word);
		if (at + length > text.length()) {
			return false;
		}
		for (int i = 0; i < length; i++) {
			if (text[at + i] != (char32_t)p_word[i]) {
				return false;
			}
		}
		at += length;
		return true;
	}
	bool _take_char(char32_t p_char) {
		_skip_space();
		if (at < text.length() && text[at] == p_char) {
			at++;
			return true;
		}
		return false;
	}
	// A string literal in single or double quotes with the escapes \\, \', \" and \n.
	bool _string(String &r_value) {
		_skip_space();
		if (at >= text.length() || (text[at] != '"' && text[at] != '\'')) {
			error = "SyntaxError: Unexpected token: a selector must be a string in quotes";
			return false;
		}
		const char32_t quote = text[at++];
		while (at < text.length()) {
			const char32_t c = text[at++];
			if (c == quote) {
				return true;
			}
			if (c == '\\') {
				if (at >= text.length()) {
					break;
				}
				const char32_t n = text[at++];
				if (n == '\\' || n == '\'' || n == '"') {
					r_value += n;
				} else if (n == 'n') {
					r_value += '\n';
				} else {
					error = "SyntaxError: Unsupported escape sequence in a string";
					return false;
				}
				continue;
			}
			if (c == '\n' || c == '\r') {
				break;
			}
			r_value += c;
			if (r_value.length() > MAX_SELECTOR) {
				error = "SyntaxError: The selector is too long";
				return false;
			}
		}
		error = "SyntaxError: Invalid or unexpected token";
		return false;
	}
	bool _call_with_string(String &r_selector) {
		if (!_take_char('(')) {
			error = "SyntaxError: Unexpected token: expected (";
			return false;
		}
		if (!_string(r_selector)) {
			return false;
		}
		if (!_take_char(')')) {
			error = "SyntaxError: Unexpected token: expected ) after the selector";
			return false;
		}
		return true;
	}
	bool _end() {
		_skip_space();
		if (at < text.length() && text[at] == ';') {
			at++;
			_skip_space();
		}
		if (at != text.length()) {
			error = "SyntaxError: Unexpected token after the expression";
			return false;
		}
		return true;
	}
	// The end of a query for one element, which may name what the page does with it: $0.listeners, $0.bindings, $0.pointer.
	bool _end_member(Query &r_query) {
		_skip_space();
		if (at < text.length() && text[at] == '.') {
			at++;
			_skip_space();
			String member;
			while (at < text.length() && _identifier_char(text[at])) {
				member += text[at++];
			}
			if (member != "listeners" && member != "bindings" && member != "pointer") {
				error = "TypeError: An element has the members listeners, bindings and pointer here, and no '" + member + "'";
				return false;
			}
			r_query.member = member;
		}
		return _end();
	}
	static bool _identifier_char(char32_t c) {
		return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
	}

public:
	String error;
	bool looked_like_query = false; // Starts as one of the queries: a failure is a SyntaxError and not "there is no JavaScript".

	explicit ExpressionParser(const String &p_text) :
			text(p_text) {}

	bool parse(Query &r_query) {
		_skip_space();
		if (_take("$$")) {
			looked_like_query = true;
			r_query.kind = QUERY_ALL;
			r_query.function = "$$";
			return _call_with_string(r_query.selector) && _end();
		}
		if (_take("$0")) {
			looked_like_query = true;
			if (at < text.length() && _identifier_char(text[at])) {
				looked_like_query = false;
				return false;
			}
			r_query.kind = QUERY_SELECTED;
			return _end_member(r_query);
		}
		if (_take("$")) {
			looked_like_query = true;
			if (at < text.length() && _identifier_char(text[at])) {
				looked_like_query = false;
				return false;
			}
			r_query.kind = QUERY_ONE;
			r_query.function = "$";
			return _call_with_string(r_query.selector) && _end_member(r_query);
		}
		if (_take("document")) {
			if (at < text.length() && _identifier_char(text[at])) {
				return false;
			}
			looked_like_query = true;
			if (!_take_char('.')) {
				error = "SyntaxError: Unexpected token: only document.querySelector and document.querySelectorAll exist here";
				return false;
			}
			_skip_space();
			if (_take("querySelectorAll")) {
				r_query.kind = QUERY_ALL;
				r_query.function = "querySelectorAll";
			} else if (_take("querySelector")) {
				r_query.kind = QUERY_ONE;
				r_query.function = "querySelector";
			} else {
				error = "TypeError: Only document.querySelector() and document.querySelectorAll() exist here";
				return false;
			}
			return _call_with_string(r_query.selector) && (r_query.kind == QUERY_ALL ? _end() : _end_member(r_query));
		}
		return false;
	}
};
} // namespace

static String _node_label(const Dom &p_dom, NodeId p_node) {
	const Node &n = p_dom.get(p_node);
	String label = String(n.tag);
	if (!String(n.id).is_empty()) {
		label += "#" + String(n.id);
	}
	for (const StringName &c : n.classes) {
		label += "." + String(c);
	}
	return label;
}

static String _list_object_id(CdpConsoleState &p_state, const Vector<int64_t> &p_ids) {
	const String id = vformat("list:%d", p_state.next_list++);
	p_state.lists[id] = p_ids;
	p_state.list_order.push_back(id);
	while (p_state.list_order.size() > MAX_LISTS) {
		p_state.lists.erase(p_state.list_order[0]);
		p_state.list_order.remove_at(0);
	}
	return id;
}

static void _evaluate_query(CdpSession &p_session, const Query &p_query, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	HtmlView *view = page->get_view();
	if (!view) {
		cdp_evaluate_throws(r_response, "Error", "No page is open on the UI screen.");
		return;
	}
	const Dom &dom = view->get_dom();
	if (p_query.kind == QUERY_SELECTED) {
		const NodeId selected = page->get_selected_node();
		if (selected == INVALID_NODE || !dom.is_alive(selected)) {
			if (!p_query.member.is_empty()) {
				cdp_evaluate_throws(r_response, "TypeError", vformat("Cannot read properties of undefined (reading '%s')", p_query.member));
				return;
			}
			Dictionary undefined;
			undefined["type"] = "undefined";
			r_response.result["result"] = undefined;
			return;
		}
		r_response.result["result"] = p_query.member.is_empty() ? cdp_node_remote_object(p_session, selected) : cdp_events_node_member(p_session, selected, p_query.member);
		return;
	}
	SelectorList list;
	if (!css_parse_selector_list(p_query.selector, list)) {
		const String on = p_query.function == "querySelector" || p_query.function == "querySelectorAll" ? "'Document'" : "'CommandLineAPI'";
		cdp_evaluate_throws(r_response, "SyntaxError", vformat("Failed to execute '%s' on %s: '%s' is not a valid selector.", p_query.function, on, p_query.selector));
		return;
	}
	Vector<int64_t> found;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		const Node &node = dom.get(n);
		if (node.type != NODE_ELEMENT || node.internal || !css_selector_list_matches(list, dom, n)) {
			continue;
		}
		found.push_back(page->node_to_id(n));
		if (p_query.kind == QUERY_ONE || found.size() >= MAX_LIST_NODES) {
			break;
		}
	}
	if (p_query.kind == QUERY_ONE) {
		if (found.is_empty() && !p_query.member.is_empty()) {
			cdp_evaluate_throws(r_response, "TypeError", vformat("Cannot read properties of null (reading '%s')", p_query.member));
			return;
		}
		if (found.is_empty()) {
			Dictionary null_value;
			null_value["type"] = "object";
			null_value["subtype"] = "null";
			null_value["value"] = Variant();
			r_response.result["result"] = null_value;
			return;
		}
		NodeId node = INVALID_NODE;
		page->id_to_node(found[0], node);
		r_response.result["result"] = p_query.member.is_empty() ? cdp_node_remote_object(p_session, node) : cdp_events_node_member(p_session, node, p_query.member);
		return;
	}
	// A list: it is an array-like object whose elements Runtime.getProperties lists, with a preview so it shows in the console at once.
	const String description = vformat("NodeList(%d)", found.size());
	Dictionary object;
	object["type"] = "object";
	object["subtype"] = "array";
	object["className"] = "NodeList";
	object["description"] = description;
	object["objectId"] = _list_object_id(p_session.get_console_state(), found);
	Dictionary preview;
	preview["type"] = "object";
	preview["subtype"] = "array";
	preview["description"] = description;
	preview["overflow"] = found.size() > MAX_PREVIEW;
	Array properties;
	for (int i = 0; i < found.size() && i < MAX_PREVIEW; i++) {
		NodeId node = INVALID_NODE;
		Dictionary p;
		p["name"] = itos(i);
		p["type"] = "object";
		p["subtype"] = "node";
		p["value"] = page->id_to_node(found[i], node) ? _node_label(dom, node) : String();
		properties.push_back(p);
	}
	preview["properties"] = properties;
	object["preview"] = preview;
	r_response.result["result"] = object;
}

static void _runtime_evaluate(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *expression = p_params.getptr("expression");
	if (!expression || expression->get_type() != Variant::STRING) {
		r_response.fail_params("expression must be a string");
		return;
	}
	const Variant *context = p_params.getptr("contextId");
	if (context) {
		int64_t id = 0;
		if (!cdp_get_int(p_params, "contextId", id)) {
			r_response.fail_params("contextId must be an integer");
			return;
		}
		if (id != EXECUTION_CONTEXT) {
			r_response.fail(CDP_ERROR_SERVER, "Cannot find context with specified id");
			return;
		}
	}
	const String text = *expression;
	if (text.length() > MAX_EXPRESSION) {
		r_response.fail_params("expression is too long");
		return;
	}
	if (text.contains_char(0)) {
		r_response.fail_params("expression cannot hold a NUL character");
		return;
	}
	Query query;
	ExpressionParser parser(text);
	if (!parser.parse(query)) {
		if (p_session.get_page()->console_runs_expressions()) {
			// An expression of the game: `model.gold * 2`, `$0.text_content`, `Engine.get_frames_drawn()` (cdp_evaluate.cpp).
			cdp_evaluate_expression(p_session, p_params, text, r_response);
			return;
		}
		if (parser.looked_like_query && !parser.error.is_empty()) {
			const int colon = parser.error.find(":");
			cdp_evaluate_throws(r_response, parser.error.left(colon), parser.error.substr(colon + 2));
			return;
		}
		// What the frontend sends to itself at start (completion probes, `1+1`) and what a person types.
		cdp_evaluate_throws(r_response, "Error", "The UI screen's preview runs no expressions, and a page runs no JavaScript. This console answers $0, $('selector'), $$('selector'), document.querySelector('selector') and document.querySelectorAll('selector'); a running game's page also takes expressions such as model.gold * 2.");
		return;
	}
	_evaluate_query(p_session, query, r_response);
}

static void _runtime_get_properties(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const Variant *id = p_params.getptr("objectId");
	if (!id || id->get_type() != Variant::STRING) {
		r_response.fail_params("objectId must be a string");
		return;
	}
	const String object_id = *id;
	CdpConsoleState &state = p_session.get_console_state();
	CdpPage *page = p_session.get_page();
	Array result;
	Array internal;
	if (object_id.begins_with("list:")) {
		HashMap<String, Vector<int64_t>>::ConstIterator it = state.lists.find(object_id);
		if (!it) {
			r_response.fail(CDP_ERROR_SERVER, "Could not find object with given id");
			return;
		}
		const Dom *dom = page->get_view() ? &page->get_view()->get_dom() : nullptr;
		const Vector<int64_t> &ids = it->value;
		for (int i = 0; i < ids.size(); i++) {
			NodeId node = INVALID_NODE;
			if (!dom || !page->id_to_node(ids[i], node)) {
				continue; // The element has left the page since.
			}
			Dictionary p;
			p["name"] = itos(i);
			p["value"] = cdp_node_remote_object(p_session, node);
			p["writable"] = false;
			p["configurable"] = true;
			p["enumerable"] = true;
			p["isOwn"] = true;
			result.push_back(p);
		}
		Dictionary length;
		length["name"] = "length";
		Dictionary value;
		value["type"] = "number";
		value["value"] = ids.size();
		value["description"] = itos(ids.size());
		length["value"] = value;
		length["writable"] = true;
		length["configurable"] = false;
		length["enumerable"] = false;
		length["isOwn"] = true;
		result.push_back(length);
	} else if (object_id.begins_with("node:")) {
		// The Elements panel shows what a node is; what it lists here is what the page does with it: its handlers, its bindings, its click.
		NodeId node = INVALID_NODE;
		if (object_id.substr(5).is_valid_int() && page->id_to_node(object_id.substr(5).to_int(), node)) {
			cdp_events_node_properties(p_session, node, result);
		}
	} else if (object_id.begins_with("godot-scope:")) {
		// A scope of a frame of the game stopped at a breakpoint (cdp_debugger.h builds the id as godot-scope:<frame>:<scope>).
		const Vector<String> parts = object_id.split(":");
		if (parts.size() != 3 || !cdp_evaluate_frame_scope(p_session, parts[1].to_int(), parts[2].to_int(), result)) {
			r_response.fail(CDP_ERROR_SERVER, "The game is not stopped in that frame.");
			return;
		}
	} else if (object_id.begins_with("obj:")) {
		if (!cdp_evaluate_properties(p_session, p_params, object_id, result, internal)) {
			r_response.fail(CDP_ERROR_SERVER, "Could not find object with given id");
			return;
		}
	} else if (!cdp_events_object_properties(p_session, object_id, result, internal)) {
		r_response.fail(CDP_ERROR_SERVER, "Could not find object with given id");
		return;
	}
	r_response.result["result"] = result;
	if (!internal.is_empty()) {
		r_response.result["internalProperties"] = internal;
	}
}

// The object ids a client is done with: the lists it holds are forgotten (a node's id names the node as long as it is in the page).
static void _runtime_release_object(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	const String id = cdp_get_string(p_params, "objectId");
	CdpConsoleState &state = p_session.get_console_state();
	if (state.lists.erase(id)) {
		state.list_order.erase(id);
	}
	cdp_evaluate_release(p_session, id);
}

static void _runtime_release_object_group(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	// The lists belong to no group the client names; the ones of a console session go when the console is cleared or the client leaves.
	cdp_evaluate_release_group(p_session, cdp_get_string(p_params, "objectGroup"));
}

static void _runtime_enable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("Runtime", true);
	// What Chrome sends first: the context the console's messages and the prompt belong to.
	Dictionary aux;
	aux["isDefault"] = true;
	aux["type"] = "default";
	aux["frameId"] = p_session.get_server()->get_target_id();
	Dictionary context;
	context["id"] = EXECUTION_CONTEXT;
	context["origin"] = "file://";
	context["name"] = "top";
	context["uniqueId"] = "godot-ui-context-1";
	context["auxData"] = aux;
	Dictionary params;
	params["context"] = context;
	p_session.send_event("Runtime.executionContextCreated", params);
	cdp_console_enabled(p_session);
	cdp_output_enabled(p_session);
}

static void _log_enable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	p_session.set_domain_enabled("Log", true);
	CdpConsoleState &state = p_session.get_console_state();
	state.lint_sent.clear();
	state.lint_revision = UINT32_MAX;
	cdp_console_enabled(p_session);
}

// The client's console was cleared: what is in it is not sent again to this client (the page's list stays, for the others).
static void _clear(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	HtmlView *view = p_session.get_page()->get_view();
	if (view) {
		CdpConsoleState &state = p_session.get_console_state();
		state.cleared_counts.clear();
		for (const HtmlConsole::Entry &e : view->get_console().get_entries()) {
			state.cleared_counts[e.serial] = e.count;
		}
		state.sent.clear();
	}
}

static void _log_start_violations_report(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	// There are no long tasks or forced layouts to report (a page here has no scripts); the config is checked and accepted.
	const Variant *config = p_params.getptr("config");
	if (!config || config->get_type() != Variant::ARRAY) {
		r_response.fail_params("config must be an array");
		return;
	}
	for (const Variant &v : Array(*config)) {
		if (v.get_type() != Variant::DICTIONARY || !Dictionary(v).has("name") || Dictionary(v)["name"].get_type() != Variant::STRING) {
			r_response.fail_params("each violation setting needs a name");
			return;
		}
	}
}

void cdp_register_console(CdpMethodTable &r_methods) {
	r_methods["Runtime.enable"] = _runtime_enable;
	r_methods["Runtime.disable"] = [](CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) { p_session.set_domain_enabled("Runtime", false); };
	r_methods["Runtime.evaluate"] = _runtime_evaluate;
	r_methods["Runtime.getProperties"] = _runtime_get_properties;
	cdp_register_evaluate(r_methods); // Runtime.compileScript, globalLexicalScopeNames and callFunctionOn
	r_methods["Runtime.releaseObject"] = _runtime_release_object;
	r_methods["Runtime.releaseObjectGroup"] = _runtime_release_object_group;
	r_methods["Runtime.discardConsoleEntries"] = _clear;
	r_methods["Log.enable"] = _log_enable;
	r_methods["Log.disable"] = [](CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) { p_session.set_domain_enabled("Log", false); };
	r_methods["Log.clear"] = _clear;
	r_methods["Log.startViolationsReport"] = _log_start_violations_report;
	r_methods["Log.stopViolationsReport"] = [](CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {};
}

} // namespace HtmlUI
