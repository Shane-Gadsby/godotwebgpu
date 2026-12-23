/**************************************************************************/
/*  cdp_console.h                                                         */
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

#include "cdp_evaluate.h"
#include "cdp_output.h"
#include "cdp_protocol.h"

#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/vector.h"

// What one DevTools client has been told of the page's console (DESIGN.md, "The console"): which entries and how many times each, what
// it cleared, which style warnings it has seen. It belongs to the session, so it goes away with it (HtmlUICdp::session_closed() has
// nothing of the console to undo: the page keeps no per-client console state).

namespace HtmlUI {

class CdpServer;
class CdpPage;
class CdpSession;

struct CdpConsoleState {
	// What the list held when the client cleared its console (Log.clear, Runtime.discardConsoleEntries): serial -> occurrences, which are not
	// told again. An entry that repeats afterwards is, as Chrome shows a message again after the console was cleared.
	HashMap<uint64_t, int> cleared_counts;
	HashMap<uint64_t, int> sent; // serial -> how many occurrences the client was told of.
	uint64_t seen_revision = 0; // The console's revision the client has been brought up to.
	bool notice_sent = false;

	// The style warnings (HtmlView::get_css_warnings()) the client was told of, so each is sent once while it holds.
	HashSet<String> lint_sent;
	uint32_t lint_revision = UINT32_MAX; // The page's reload count when they were last read.
	uint64_t lint_msec = 0;

	// Result lists of `$$()` and querySelectorAll, which Runtime.getProperties lists. Bounded; the oldest is forgotten first.
	HashMap<String, Vector<int64_t>> lists;
	Vector<String> list_order;
	int next_list = 1;

	// The values of the game the client holds (cdp_evaluate.h), and what it was told of the game's output (cdp_output.h).
	CdpEvalState eval;
	CdpOutputState output;
};

// A client enabled Runtime or Log: it is told the notice about the preview, the entries from before it attached, and the style warnings.
void cdp_console_enabled(CdpSession &p_session);
// Once a frame while listening: what was added to the console since, to every client that has the domain on.
void cdp_console_deliver(CdpServer &p_server, CdpPage &p_page);

} // namespace HtmlUI
