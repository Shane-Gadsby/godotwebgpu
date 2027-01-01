/**************************************************************************/
/*  cdp_output.h                                                          */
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

#include "core/error/error_macros.h"
#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

// What the running game printed (DESIGN.md, "The game's output"): print(), push_warning() and push_error() of the whole game, kept in a
// short list from the moment the game starts and told to every DevTools client that has the console, as console messages with the script
// and line they came from. It is the game's own output and belongs to no page; an error that an event handler of a page raised is the
// page's console entry already (view/html_console.h) and is not listed twice.

namespace HtmlUI {

class CdpSession;
class CdpServer;

class CdpOutputLog {
public:
	enum Level {
		LEVEL_LOG,
		LEVEL_WARNING,
		LEVEL_ERROR,
	};
	struct Entry {
		uint64_t serial = 0; // From 1, never reused.
		double wall_ms = 0;
		Level level = LEVEL_LOG;
		String text;
		String function;
		String file; // A script (`res://shop.gd`); empty when it is not known or not a script.
		int line = 0; // 1-based.
	};
	static constexpr int MAX_ENTRIES = 500;
	static constexpr int MAX_TEXT = 5000;

private:
	mutable Mutex mutex;
	LocalVector<Entry> entries;
	uint64_t next_serial = 1;

public:
	// From any thread.
	void add(Level p_level, const String &p_text, const String &p_function, const String &p_file, int p_line);
	// The entries from serial p_from on (those that are still kept); returns the serial the next one will have.
	uint64_t get_since(uint64_t p_from, Vector<Entry> &r_entries) const;
	uint64_t get_next_serial() const;
};

// What a client was told of the game's output: the serial it has seen, how many it was not shown, and its budget.
struct CdpOutputState {
	static constexpr int PER_FRAME = 40;
	static constexpr int PER_SECOND = 300;
	static constexpr int REPLAY = 200; // What a client that attaches late is given of what came before.

	uint64_t seen = 0; // The serial the client is told up to (the next to tell).
	bool primed = false;
	double budget = PER_SECOND;
	uint64_t budget_msec = 0;
	int dropped = 0;
	uint64_t dropped_msec = 0; // When the last notice of what was dropped was sent; 0: none yet.
};

// While a console input runs, the script errors it raises are the input's answer (a red line), and not a message of the game's output as
// well: this collects them (main thread only) and the game's own error handler leaves them out. Errors that are not a script's (push_error()
// of a script, an engine method that failed) stay in the output.
class CdpErrorCapture {
public:
	struct Error {
		String text;
		String file;
		int line = 0;
	};
	Vector<Error> errors;

private:
	ErrorHandlerList list;
	CdpErrorCapture *previous = nullptr;

public:
	CdpErrorCapture();
	~CdpErrorCapture();
};

// The game's list, or nullptr outside a game run from the editor (nothing is kept then).
CdpOutputLog *cdp_output_game_log();
// Starts keeping the game's output (a print handler and an error handler); stops.
void cdp_output_install();
void cdp_output_uninstall();

// A client enabled Runtime: it is given what came before. Then, once a frame, what was added.
void cdp_output_enabled(CdpSession &p_session);
void cdp_output_deliver(CdpSession &p_session);

} // namespace HtmlUI
