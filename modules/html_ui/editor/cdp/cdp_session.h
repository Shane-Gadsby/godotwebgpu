/**************************************************************************/
/*  cdp_session.h                                                         */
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

#include "cdp_accessibility.h"
#include "cdp_animation.h"
#include "cdp_console.h"
#include "cdp_events.h"
#include "cdp_performance.h"
#include "cdp_protocol.h"
#include "cdp_screencast.h"

#include "core/templates/hash_set.h"

namespace HtmlUI {

class CdpPage;
class CdpServer;

// One DevTools client's WebSocket: parses its messages, runs the command and answers, and sends the events its enabled domains ask for.
class CdpSession {
public:
	// A message from a client is at most this deep; deeper is refused before the command table sees it.
	static constexpr int MAX_PARAMS_DEPTH = 32;

private:
	CdpServer *server = nullptr;
	CdpPage *page = nullptr;
	const CdpMethodTable *methods = nullptr;
	uint32_t connection_id = 0;
	HashSet<String> enabled_domains;
	// The nodes whose child list this client has been sent (DOM.getDocument, DOM.requestChildNodes, DOM.setChildNodes events).
	HashSet<int64_t> children_sent;
	uint32_t document_epoch = 0;
	int bad_messages = 0;
	int64_t current_id = 0; // The id of the message being handled.
	CdpConsoleState console_state;
	CdpAccessibilityState accessibility_state;
	CdpEventsState events_state;
	CdpAnimationState animation_state;
	CdpPerformanceState performance_state;
	CdpScreencastState screencast_state;

	void _send(const Dictionary &p_message);

public:
	CdpSession(CdpServer *p_server, CdpPage *p_page, const CdpMethodTable *p_methods, uint32_t p_connection_id);

	// One text message. Returns false when the client has sent too many that are not protocol messages and should be dropped.
	bool handle_message(const String &p_text);

	// The id of the command being handled, and the answer to a command that was deferred (CdpResponse::deferred).
	int64_t get_current_id() const { return current_id; }
	void send_response(int64_t p_id, const CdpResponse &p_response);

	// Sends an event, when the client enabled the domain it belongs to (the part of the method before the dot).
	void send_event(const String &p_method, const Dictionary &p_params);
	// Sends an event whatever the client enabled: a screencast frame is the answer to a command of its own, not to enabling the domain.
	void send_event_always(const String &p_method, const Dictionary &p_params);

	CdpPage *get_page() const { return page; }
	CdpServer *get_server() const { return server; }
	uint32_t get_connection_id() const { return connection_id; }

	void set_domain_enabled(const String &p_domain, bool p_enabled);
	bool is_domain_enabled(const String &p_domain) const { return enabled_domains.has(p_domain); }

	// What the client was told of the console, and the result lists it can list (cdp_console.cpp).
	CdpConsoleState &get_console_state() { return console_state; }
	// The accessibility tree the client was last given (cdp_accessibility.cpp).
	CdpAccessibilityState &get_accessibility_state() { return accessibility_state; }
	// The scripts, functions and values the client was given (cdp_events.cpp).
	CdpEventsState &get_events_state() { return events_state; }
	// The animations the client was told of (cdp_animation.cpp).
	CdpAnimationState &get_animation_state() { return animation_state; }
	// What the client's Performance and Tracing domains keep (cdp_performance.cpp).
	CdpPerformanceState &get_performance_state() { return performance_state; }
	// What the client asked of Page.startScreencast (cdp_screencast.cpp).
	CdpScreencastState &get_screencast_state() { return screencast_state; }

	// What the client knows of the document: cleared when it asks for the document again, and when the document is replaced.
	HashSet<int64_t> &get_children_sent() { return children_sent; }
	void reset_document_state();
	// The document this client's node ids belong to.
	uint32_t get_document_epoch() const { return document_epoch; }
	void set_document_epoch(uint32_t p_epoch) { document_epoch = p_epoch; }
};

} // namespace HtmlUI
