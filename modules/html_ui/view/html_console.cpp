/**************************************************************************/
/*  html_console.cpp                                                      */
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

#include "html_console.h"

#include "html_view.h"

#include "core/object/script_backtrace.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"

using namespace HtmlUI;

thread_local HtmlConsole::Scope *HtmlConsole::current = nullptr;
thread_local int HtmlConsole::own_printing = 0;

static ErrorHandlerList tap_list;
static bool tap_installed = false;
static thread_local bool in_tap = false; // An error made while an entry is made is the engine's alone: it must not make another entry.
static const int MAX_AWAIT_RECORDS = 64;
static LocalVector<HtmlConsole::AwaitRecord> await_records; // The main thread's only.

String HtmlConsole::level_name(Level p_level) {
	switch (p_level) {
		case LEVEL_LOG:
			return "log";
		case LEVEL_INFO:
			return "info";
		case LEVEL_WARNING:
			return "warning";
		case LEVEL_ERROR:
			return "error";
	}
	return "log";
}

static String clamp_text(const String &p_text) {
	return p_text.length() > HtmlConsole::MAX_TEXT ? p_text.left(HtmlConsole::MAX_TEXT) + "..." : p_text;
}

uint64_t HtmlConsole::add(Entry &p_entry) {
	p_entry.text = clamp_text(p_entry.text);
	p_entry.note = clamp_text(p_entry.note);
	if (p_entry.stack.size() > MAX_FRAMES) {
		p_entry.stack.resize(MAX_FRAMES);
	}
	if (p_entry.key == 0) {
		uint32_t h = hash_murmur3_one_32((uint32_t)p_entry.origin);
		h = hash_murmur3_one_32((uint32_t)p_entry.level, h);
		h = hash_murmur3_one_32(p_entry.text.hash(), h);
		h = hash_murmur3_one_32(p_entry.event_type.hash(), h);
		h = hash_murmur3_one_32(p_entry.handler.hash(), h);
		h = hash_murmur3_one_32(p_entry.element.hash(), h);
		h = hash_murmur3_one_32((uint32_t)p_entry.node, h);
		h = hash_murmur3_one_32(p_entry.epoch, h);
		if (!p_entry.stack.is_empty()) {
			h = hash_murmur3_one_32(p_entry.stack[0].file.hash(), h);
			h = hash_murmur3_one_32((uint32_t)p_entry.stack[0].line, h);
		}
		p_entry.key = h | 1; // Not 0, which means "not computed".
	}
	const uint64_t now = OS::get_singleton() ? OS::get_singleton()->get_ticks_msec() : 0;
	counts[p_entry.level]++;
	revision++;
	for (int i = entries.size() - 1, seen = 0; i >= 0 && seen < DEDUPE_WINDOW; i--, seen++) {
		Entry &e = entries.write[i];
		if (e.key == p_entry.key && e.level == p_entry.level && e.origin == p_entry.origin && e.node == p_entry.node && e.epoch == p_entry.epoch && e.text == p_entry.text && e.event_type == p_entry.event_type && e.handler == p_entry.handler) {
			e.count++;
			e.last_msec = now;
			e.revision = revision;
			return e.serial;
		}
	}
	if (entries.size() >= MAX_ENTRIES) {
		entries.remove_at(0);
	}
	p_entry.serial = next_serial++;
	p_entry.revision = revision;
	p_entry.count = 1;
	p_entry.first_msec = now;
	p_entry.last_msec = now;
	entries.push_back(p_entry);
	return p_entry.serial;
}

const HtmlConsole::Entry *HtmlConsole::find(uint64_t p_serial) const {
	if (entries.is_empty() || p_serial < entries[0].serial || p_serial >= next_serial) {
		return nullptr;
	}
	// Serials rise along the list, and only the oldest are ever removed: a binary search.
	int lo = 0, hi = entries.size() - 1;
	while (lo <= hi) {
		const int mid = (lo + hi) / 2;
		if (entries[mid].serial == p_serial) {
			return &entries[mid];
		}
		if (entries[mid].serial < p_serial) {
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}
	return nullptr;
}

void HtmlConsole::clear() {
	entries.clear();
	revision++;
}

void HtmlConsole::detach_handlers(ObjectID p_view) {
	for (Scope *s = current; s; s = s->previous) {
		if (s->view == p_view && s->kind == Scope::INLINE) {
			s->handler = nullptr;
		}
	}
}

void HtmlConsole::note_await(const AwaitRecord &p_record) {
	if (!Thread::is_main_thread()) {
		return;
	}
	for (AwaitRecord &r : await_records) {
		if (r.view == p_record.view && r.function == p_record.function && r.file == p_record.file) {
			r = p_record;
			return;
		}
	}
	if ((int)await_records.size() >= MAX_AWAIT_RECORDS) {
		await_records.remove_at(0);
	}
	await_records.push_back(p_record);
}

void HtmlConsole::install_error_tap() {
	if (tap_installed) {
		return;
	}
	tap_list.errfunc = _error_tap;
	tap_list.userdata = nullptr;
	add_error_handler(&tap_list);
	tap_installed = true;
}

void HtmlConsole::remove_error_tap() {
	if (!tap_installed) {
		return;
	}
	remove_error_handler(&tap_list);
	tap_installed = false;
	await_records.clear();
}

// Called by _err_print_error() for every error and warning of the engine, with its global lock held, on the thread that made it. The
// engine's own printing has already happened: this only adds an entry. An error made in here is printed by the engine's fallback and
// does not come back (the engine's own re-entrancy guard, and in_tap).
void HtmlConsole::_error_tap(void *p_userdata, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
	if (own_printing > 0 || in_tap) {
		return;
	}
	Scope *scope = current;
	// With no handler on the stack the error belongs to no event, unless it ends a handler that awaited and is now running its rest.
	if (!scope && (await_records.is_empty() || !Thread::is_main_thread())) {
		return;
	}
	in_tap = true;

	EngineError e;
	e.level = p_type == ERR_HANDLER_WARNING ? LEVEL_WARNING : LEVEL_ERROR;
	e.is_script = p_type == ERR_HANDLER_SCRIPT;
	e.function = String::utf8(p_function ? p_function : "");
	e.file = String::utf8(p_file ? p_file : "");
	e.line = p_line;
	const String error = String::utf8(p_error ? p_error : "");
	const String message = String::utf8(p_message ? p_message : "");
	e.text = message.is_empty() ? error : message;
	if (!e.is_script) {
		// The engine's own source, not something an author can open.
		e.text += vformat(" (%s:%d)", e.file, e.line);
		e.file = String();
	}
	if (e.is_script || !scope) {
		const Vector<Ref<ScriptBacktrace>> backtraces = ScriptServer::capture_script_backtraces(false);
		for (const Ref<ScriptBacktrace> &b : backtraces) {
			if (b.is_null()) {
				continue;
			}
			for (int i = 0; i < b->get_frame_count() && e.frames.size() < MAX_FRAMES; i++) {
				Frame f;
				f.function = b->get_frame_function(i);
				f.file = b->get_frame_file(i);
				f.line = b->get_frame_line(i);
				e.frames.push_back(f);
			}
		}
		if (e.is_script) {
			if (e.frames.is_empty() || e.frames[0].function != e.function || e.frames[0].file != e.file) {
				Frame f;
				f.function = e.function;
				f.file = e.file;
				f.line = e.line;
				e.frames.insert(0, f);
			} else {
				e.frames.write[0].line = e.line; // The error's own line is the one that is true.
			}
		}
	}

	if (scope) {
		if (HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(scope->view))) {
			view->_console_engine_error(*scope, e);
		}
	} else {
		for (int i = (int)await_records.size() - 1; i >= 0; i--) {
			const AwaitRecord r = await_records[i];
			bool match = false;
			for (const Frame &f : e.frames) {
				if (f.function == String(r.function) && f.file == r.file) {
					match = true;
					break;
				}
			}
			if (!match) {
				continue;
			}
			HtmlView *view = Object::cast_to<HtmlView>(ObjectDB::get_instance(r.view));
			if (!view) {
				await_records.remove_at(i);
				continue;
			}
			view->_console_await_error(r, e);
			break;
		}
	}
	in_tap = false;
}
