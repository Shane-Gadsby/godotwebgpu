/**************************************************************************/
/*  html_console.h                                                        */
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

#include "../dom/html_dom.h"

#include "core/error/error_macros.h"
#include "core/object/object_id.h"
#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"

class HtmlView;
class HtmlEvent;

// What a page's author needs to be told while the page runs: the console (DESIGN.md, "The console"). One HtmlConsole belongs to each
// HtmlView and keeps a bounded list of entries. An entry says what went wrong, which event was being handled, on which element, by
// which handler, and where (the script's file and line, and the line of the page that names the handler). The editor's DevTools shows
// the list as the Console panel; a running game will show it the same way.
//
// An event handler's failure is never swallowed (the user's rule): a listener whose object is gone, an on:click that names no method or
// a freed receiver, an argument that does not evaluate, a call the engine refuses (wrong argument count), a script error inside the
// handler, and an error in a signal's handler while an event is handled are all entries. Everything the engine printed before it
// prints still, and the same.
//
// The cost when nothing goes wrong is two pointer writes per handler (a Scope, below). No string is made and nothing is allocated on
// the success path: the entry is made when a failure is known.
namespace HtmlUI {

class HtmlConsole {
public:
	enum Level : uint8_t {
		LEVEL_LOG,
		LEVEL_INFO,
		LEVEL_WARNING,
		LEVEL_ERROR,
	};

	// Where an entry comes from.
	enum Origin : uint8_t {
		ORIGIN_EVENT, // A handler of an event, or something the engine said while one ran.
		ORIGIN_PAGE, // The page itself: a binding that cannot be read, a file that is missing, a component that does not load.
	};

	struct Frame {
		String function;
		String file; // A script (`res://shop.gd`) or the page (`res://shop.html`); empty for a frame with no file.
		int line = 0; // 1-based, 0 when not known.
		bool operator==(const Frame &p_other) const { return function == p_other.function && file == p_other.file && line == p_other.line; }
	};

	struct Entry {
		uint64_t serial = 0; // Never reused; the order entries were first made in.
		uint64_t revision = 0; // Moves when the entry is made and every time it repeats, so a reader knows what it has not seen.
		Level level = LEVEL_ERROR;
		Origin origin = ORIGIN_EVENT;
		String text; // What went wrong, without the event, the element or the handler.
		String event_type; // `click`; empty outside an event.
		String handler; // `on:click="buy(3)"`, `listener of 'click' (res://shop.gd: _on_buy)`, `signal html_event`.
		String element; // `button#buy.primary`, as an author would write the selector; empty when there is no element.
		HtmlUI::NodeId node = HtmlUI::INVALID_NODE; // The element, in the document of epoch `epoch`.
		uint32_t generation = 0;
		uint32_t epoch = 0;
		Vector<Frame> stack; // Innermost first. The first frame is where it is: the script's line, or the page's.
		String note; // Anything the reader should know about how sure the entry is (an error after an await).
		int count = 1; // How many times this same failure was seen.
		uint64_t first_msec = 0;
		uint64_t last_msec = 0;
		uint32_t key = 0;
	};

	static constexpr int MAX_ENTRIES = 256;
	static constexpr int MAX_FRAMES = 16;
	static constexpr int MAX_TEXT = 2000; // Characters kept of any one text.
	static constexpr int DEDUPE_WINDOW = 32; // A failure is a repeat when one of this many latest entries is the same.

	// The handler being run, set around each call into script on the stack and read by the engine's error callback. A Scope is a few
	// stores; it holds no string and takes no lock, so a handler that works costs nothing more.
	struct Scope {
		enum Kind : uint8_t {
			LISTENER, // handler: a Callable (addEventListener, add_listener).
			INLINE, // handler: an HtmlView::OnHandler (on:click="...").
			SIGNAL, // handler: a `const StringName *`, the name of a signal the view emits (while an event is handled, or because of one).
			BINDING, // handler: none; a data binding is written, or read again, because of the event (bind:value, bind:checked).
		};
		Scope *previous;
		ObjectID view;
		const HtmlEvent *event;
		const void *handler;
		HtmlUI::NodeId node; // The element, when there is no event (a signal the view emits for an element).
		Kind kind;

		_FORCE_INLINE_ Scope(ObjectID p_view, const HtmlEvent *p_event, Kind p_kind, const void *p_handler, HtmlUI::NodeId p_node = HtmlUI::INVALID_NODE) :
				previous(current), view(p_view), event(p_event), handler(p_handler), node(p_node), kind(p_kind) {
			current = this;
		}
		_FORCE_INLINE_ ~Scope() { current = previous; }
		Scope(const Scope &) = delete;
		Scope &operator=(const Scope &) = delete;
	};

	// Wraps a print the view makes itself (it has made the entry already): the callback does not make a second one.
	struct OwnPrint {
		_FORCE_INLINE_ OwnPrint() { own_printing++; }
		_FORCE_INLINE_ ~OwnPrint() { own_printing--; }
	};

	// What the engine's error callback learned about one error, for the view that owns the handler.
	struct EngineError {
		Level level = LEVEL_ERROR;
		bool is_script = false; // A script error (the file and line are the script's) and not a C++ one.
		String function;
		String file;
		int line = 0;
		String text;
		Vector<Frame> frames; // The script stack at the error, innermost first.
	};

	// A handler that returned a coroutine (it awaited): the engine runs the rest of it later, with no event on the stack, so what a
	// later error in that function is told is only that this handler started it.
	struct AwaitRecord {
		ObjectID view;
		ObjectID state; // The coroutine's GDScriptFunctionState; it is gone when the handler has finished.
		ObjectID target; // The object whose method is the handler.
		StringName function;
		String file;
		Scope::Kind kind = Scope::LISTENER;
		StringName attribute; // INLINE: `on:click`.
		String method_text; // INLINE: what the attribute says.
		String event_type;
		HtmlUI::NodeId node = HtmlUI::INVALID_NODE;
		uint32_t generation = 0;
		uint32_t epoch = 0;
	};

private:
	friend class ::HtmlView;

	Vector<Entry> entries;
	uint64_t next_serial = 1;
	uint64_t revision = 0;
	int counts[4] = {};

	static thread_local Scope *current;
	static thread_local int own_printing;

	static void _error_tap(void *p_userdata, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type);

public:
	// Adds an entry, or counts it again when one of the latest is the same failure. Returns the entry's serial.
	uint64_t add(Entry &p_entry);

	const Vector<Entry> &get_entries() const { return entries; }
	// The entry with that serial, or nullptr (it was evicted, or never was).
	const Entry *find(uint64_t p_serial) const;
	// Moves on whenever an entry is made or repeats; 0 before the first.
	uint64_t get_revision() const { return revision; }
	uint64_t get_next_serial() const { return next_serial; }
	// How many entries of that level were seen, repeats counted, evicted ones too.
	int get_total(Level p_level) const { return counts[p_level]; }
	int get_error_count() const { return counts[LEVEL_ERROR]; }
	void clear();

	static String level_name(Level p_level);
	// The view is about to free its inline handlers (the page is replaced, an element is removed) and a handler of it may be running:
	// the scopes that point at them let go, so a later error in that handler is still an entry, and says its handler is gone.
	static void detach_handlers(ObjectID p_view);
	// Remembers that a handler awaited (replaces the record of the same view and function).
	static void note_await(const AwaitRecord &p_record);

	// The engine's error callback, installed once for the module (register_types.cpp). It makes an entry for what the engine prints
	// while a Scope is open on its thread, and for a script error that ends the handler of an event that awaited.
	static void install_error_tap();
	static void remove_error_tap();
	// Whether the calling thread is inside a handler.
	static bool in_handler() { return current != nullptr; }
};

} // namespace HtmlUI
