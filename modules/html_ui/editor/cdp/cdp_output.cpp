/**************************************************************************/
/*  cdp_output.cpp                                                        */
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

#include "cdp_output.h"

#include "../../view/html_console.h"
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_session.h"

#include "core/error/error_macros.h"
#include "core/object/script_backtrace.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/string/print_string.h"

namespace HtmlUI {

static const int EXECUTION_CONTEXT = 1;

void CdpOutputLog::add(Level p_level, const String &p_text, const String &p_function, const String &p_file, int p_line) {
	Entry e;
	e.wall_ms = OS::get_singleton()->get_unix_time() * 1000.0;
	e.level = p_level;
	e.text = p_text.length() > MAX_TEXT ? p_text.left(MAX_TEXT) + String::utf8("…") : p_text;
	e.function = p_function;
	e.file = p_file;
	e.line = p_line;
	MutexLock lock(mutex);
	e.serial = next_serial++;
	if ((int)entries.size() >= MAX_ENTRIES) {
		entries.remove_at(0);
	}
	entries.push_back(e);
}

uint64_t CdpOutputLog::get_since(uint64_t p_from, Vector<Entry> &r_entries) const {
	MutexLock lock(mutex);
	for (const Entry &e : entries) {
		if (e.serial >= p_from) {
			r_entries.push_back(e);
		}
	}
	return next_serial;
}

uint64_t CdpOutputLog::get_next_serial() const {
	MutexLock lock(mutex);
	return next_serial;
}

// ---------------------------------------------------------------------------------------------------------------------
// The game's list

static CdpOutputLog *game_log = nullptr;
static PrintHandlerList print_handler;
static ErrorHandlerList error_handler;
static bool installed = false;

CdpOutputLog *cdp_output_game_log() {
	return game_log;
}

static void _first_script_frame(String &r_function, String &r_file, int &r_line) {
	// The script that called print(): only on the main thread, and not for every message of a flood.
	static uint64_t window = 0;
	static int in_window = 0;
	if (!Thread::is_main_thread()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec() / 16;
	if (now != window) {
		window = now;
		in_window = 0;
	}
	if (++in_window > 20) {
		return;
	}
	const Vector<Ref<ScriptBacktrace>> backtraces = ScriptServer::capture_script_backtraces(false);
	for (const Ref<ScriptBacktrace> &b : backtraces) {
		if (b.is_valid() && b->get_frame_count() > 0 && !b->get_frame_file(0).is_empty()) {
			r_function = b->get_frame_function(0);
			r_file = b->get_frame_file(0);
			r_line = b->get_frame_line(0);
			return;
		}
	}
}

static void _print_handler(void *p_userdata, const String &p_text, bool p_error, bool p_rich) {
	if (!game_log) {
		return;
	}
	String function, file;
	int line = 0;
	_first_script_frame(function, file, line);
	game_log->add(p_error ? CdpOutputLog::LEVEL_ERROR : CdpOutputLog::LEVEL_LOG, p_text, function, file, line);
}

static CdpErrorCapture *active_capture = nullptr;

static void _capture_handler(void *p_userdata, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
	CdpErrorCapture *capture = static_cast<CdpErrorCapture *>(p_userdata);
	if (p_type != ERR_HANDLER_SCRIPT || !Thread::is_main_thread() || capture->errors.size() >= 20) {
		return;
	}
	const String error = String::utf8(p_error ? p_error : "");
	const String message = String::utf8(p_message ? p_message : "");
	CdpErrorCapture::Error e;
	e.text = message.is_empty() ? error : message;
	e.file = String::utf8(p_file ? p_file : "");
	e.line = p_line;
	capture->errors.push_back(e);
}

CdpErrorCapture::CdpErrorCapture() {
	list.errfunc = _capture_handler;
	list.userdata = this;
	add_error_handler(&list);
	previous = active_capture;
	active_capture = this;
}

CdpErrorCapture::~CdpErrorCapture() {
	active_capture = previous;
	remove_error_handler(&list);
}

static void _error_handler(void *p_userdata, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
	if (!game_log || HtmlConsole::in_handler()) {
		return; // A page's handler failed: the page's console has it, with its element.
	}
	if (active_capture && p_type == ERR_HANDLER_SCRIPT && Thread::is_main_thread()) {
		return; // The answer to a console input.
	}
	const String error = String::utf8(p_error ? p_error : "");
	const String message = String::utf8(p_message ? p_message : "");
	String text = message.is_empty() ? error : message;
	String function = String::utf8(p_function ? p_function : "");
	String file = String::utf8(p_file ? p_file : "");
	int line = p_line;
	if (p_type != ERR_HANDLER_SCRIPT) {
		// The engine's own source is not something the author can open: the text says where it is, and the link is the line of the
		// script that was running (push_error() and push_warning() of a script, or an engine method it called).
		text += vformat(" (%s:%d)", file, line);
		file = String();
		line = 0;
		_first_script_frame(function, file, line);
	}
	game_log->add(p_type == ERR_HANDLER_WARNING ? CdpOutputLog::LEVEL_WARNING : CdpOutputLog::LEVEL_ERROR, text, function, file, line);
}

void cdp_output_install() {
	if (installed) {
		return;
	}
	installed = true;
	game_log = memnew(CdpOutputLog);
	print_handler.printfunc = _print_handler;
	add_print_handler(&print_handler);
	error_handler.errfunc = _error_handler;
	add_error_handler(&error_handler);
}

void cdp_output_uninstall() {
	if (!installed) {
		return;
	}
	installed = false;
	remove_print_handler(&print_handler);
	remove_error_handler(&error_handler);
	memdelete(game_log);
	game_log = nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Telling a client

static void _send_entry(CdpSession &p_session, const CdpOutputLog::Entry &p_entry) {
	Dictionary params;
	params["type"] = p_entry.level == CdpOutputLog::LEVEL_ERROR ? "error" : (p_entry.level == CdpOutputLog::LEVEL_WARNING ? "warning" : "log");
	// The first argument is the frontend's format string: it is "%s", and the text the game wrote is only ever a value (it may hold %d or %c).
	Array args;
	Dictionary format;
	format["type"] = "string";
	format["value"] = "%s";
	args.push_back(format);
	Dictionary text;
	text["type"] = "string";
	text["value"] = p_entry.text;
	args.push_back(text);
	params["args"] = args;
	params["executionContextId"] = EXECUTION_CONTEXT;
	params["timestamp"] = p_entry.wall_ms;
	if (!p_entry.file.is_empty()) {
		Dictionary frame;
		frame["functionName"] = p_entry.function;
		frame["scriptId"] = "0";
		frame["url"] = cdp_file_url(p_entry.file);
		frame["lineNumber"] = MAX(0, p_entry.line - 1);
		frame["columnNumber"] = 0;
		Array frames;
		frames.push_back(frame);
		Dictionary trace;
		trace["callFrames"] = frames;
		params["stackTrace"] = trace;
	}
	p_session.send_event("Runtime.consoleAPICalled", params);
}

static void _send_dropped(CdpSession &p_session, int p_count) {
	Dictionary text;
	text["type"] = "string";
	text["value"] = vformat("%d messages of the game were not shown here: a client is told of %d a frame and %d a second at most.", p_count, CdpOutputState::PER_FRAME, CdpOutputState::PER_SECOND);
	Array args;
	args.push_back(text);
	Dictionary params;
	params["type"] = "warning";
	params["args"] = args;
	params["executionContextId"] = EXECUTION_CONTEXT;
	params["timestamp"] = OS::get_singleton()->get_unix_time() * 1000.0;
	p_session.send_event("Runtime.consoleAPICalled", params);
}

void cdp_output_enabled(CdpSession &p_session) {
	CdpOutputLog *log = p_session.get_page()->get_output_log();
	if (!log) {
		return;
	}
	CdpOutputState &state = p_session.get_console_state().output;
	// Chrome tells a client that enables the domain what it kept: the last of the game's output.
	const uint64_t next = log->get_next_serial();
	state.seen = next > (uint64_t)CdpOutputState::REPLAY + 1 ? next - CdpOutputState::REPLAY : 1;
	state.primed = true;
	state.dropped = 0;
	cdp_output_deliver(p_session);
}

void cdp_output_deliver(CdpSession &p_session) {
	CdpOutputLog *log = p_session.get_page()->get_output_log();
	if (!log || !p_session.is_domain_enabled("Runtime")) {
		return;
	}
	CdpOutputState &state = p_session.get_console_state().output;
	if (!state.primed) {
		state.primed = true;
		state.seen = log->get_next_serial(); // Nothing before the client enabled the domain, until it does.
		return;
	}
	if (state.seen >= log->get_next_serial() && state.dropped == 0) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (state.budget_msec == 0) {
		state.budget_msec = now;
	}
	state.budget = MIN((double)CdpOutputState::PER_SECOND, state.budget + (double)(now - state.budget_msec) * CdpOutputState::PER_SECOND / 1000.0);
	state.budget_msec = now;
	Vector<CdpOutputLog::Entry> entries;
	const uint64_t next = log->get_since(state.seen, entries);
	// What fell out of the list before it could be told.
	if (!entries.is_empty() && entries[0].serial > state.seen) {
		state.dropped += (int)(entries[0].serial - state.seen);
	} else if (entries.is_empty() && next > state.seen) {
		state.dropped += (int)(next - state.seen);
	}
	int sent = 0;
	for (const CdpOutputLog::Entry &e : entries) {
		if (sent >= CdpOutputState::PER_FRAME || state.budget < 1.0) {
			state.dropped += (int)(entries.size() - (&e - entries.ptr()));
			break;
		}
		_send_entry(p_session, e);
		sent++;
		state.budget -= 1.0;
	}
	state.seen = next;
	if (state.dropped > 0 && (state.dropped_msec == 0 || now - state.dropped_msec >= 1000)) {
		_send_dropped(p_session, state.dropped);
		state.dropped = 0;
		state.dropped_msec = now == 0 ? 1 : now; // 0 means no notice was sent yet
	}
}

} // namespace HtmlUI
