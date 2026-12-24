/**************************************************************************/
/*  html_devtools_link.cpp                                                */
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

#include "html_devtools_link.h"

#ifdef HTML_UI_RELEASE_DEVTOOLS

#include "../editor/cdp/cdp_output.h"
#include "../editor/cdp/game_devtools.h"
#include "html_devtools_codec.h"
#include "html_devtools_pairing.h"
#include "html_inspector.h"
#include "html_view.h"

#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"

#include "modules/websocket/websocket_peer.h"

namespace HtmlUI {

namespace {

constexpr uint64_t RETRY_FIRST_MSEC = 1000;
constexpr uint64_t RETRY_LAST_MSEC = 15000;
constexpr uint64_t CONNECT_TIMEOUT_MSEC = 10000;
constexpr uint64_t CLOSE_TIMEOUT_MSEC = 2000; // A close the other end does not answer: the connection is let go.
constexpr uint64_t PAIRING_TIMEOUT_MSEC = 15000; // Open, and not believed by then: the other end is not an editor that holds the token.
constexpr int MAX_PACKETS_PER_POLL = 64;
constexpr int MAX_BAD_MESSAGES = 8;
constexpr int INBOUND_BYTES = 4 << 20; // What the editor sends is small: a client's message is at most a megabyte.
constexpr int OUTBOUND_BYTES = 16 << 20; // A page's answers come in pieces of up to a million characters.
constexpr int MAX_TEXT_CHARACTERS = 12 << 20;

struct Link {
	bool active = false; // The pack asked for it.
	bool stopped = false; // Locked for good.
	Ref<WebSocketPeer> peer;
	String url;
	uint64_t next_try_msec = 0;
	uint64_t retry_msec = RETRY_FIRST_MSEC;
	uint64_t started_msec = 0;
	uint64_t closing_msec = 0; // When this end asked to close; 0 while it has not.
	bool was_open = false;
	bool was_paired = false;
	int bad_messages = 0;
	uint64_t views_signature = 0;
	bool views_told = false;
};

Link link;

uint64_t _signature() {
	uint64_t h = 1469598103934665603ULL;
	for (HtmlView *v : HtmlView::get_live_views()) {
		h = (h ^ (uint64_t)v->get_instance_id()) * 1099511628211ULL;
		h = (h ^ (uint64_t)v->get_epoch()) * 1099511628211ULL; // Another page in it.
	}
	return h;
}

void _send(const String &p_message, const Array &p_args) {
	if (link.peer.is_null() || link.peer->get_ready_state() != WebSocketPeer::STATE_OPEN) {
		return;
	}
	const String text = DevToolsCodec::encode(p_message, p_args);
	if (text.length() > MAX_TEXT_CHARACTERS) {
		return;
	}
	link.peer->send_text(text);
}

void _end(const String &p_why, int p_code = 1008) {
	if (link.peer.is_valid() && link.peer->get_ready_state() == WebSocketPeer::STATE_OPEN) {
		link.peer->close(p_code, p_why);
		link.closing_msec = OS::get_singleton()->get_ticks_msec();
	}
}

void _connect(uint64_t p_now) {
	link.peer = WebSocketPeer::create();
	link.peer->set_inbound_buffer_size(INBOUND_BYTES);
	link.peer->set_outbound_buffer_size(OUTBOUND_BYTES);
	link.peer->set_max_queued_packets(256);
	link.peer->set_heartbeat_interval(5.0);
	link.started_msec = p_now;
	link.closing_msec = 0;
	link.was_open = false;
	link.was_paired = false;
	link.bad_messages = 0;
	link.views_told = false;
	if (link.peer->connect_to_url(link.url) != OK) {
		link.peer.unref();
		link.next_try_msec = p_now + link.retry_msec;
	}
}

void _closed(uint64_t p_now) {
	if (link.was_open) {
		GameDevTools::editor_gone();
	}
	const bool locked = DevToolsPairing::get_singleton().is_locked();
	// A try that never got as far as being believed waits longer the next time: an editor that is not there, or one that does not know the token.
	link.retry_msec = link.was_paired ? RETRY_FIRST_MSEC : MIN(link.retry_msec * 2, RETRY_LAST_MSEC);
	link.next_try_msec = p_now + link.retry_msec;
	link.peer.unref();
	if (locked) {
		link.stopped = true;
		print_line("HtmlUI DevTools: too many wrong proofs, so this game stops connecting to the editor.");
	}
}

void _receive() {
	DevToolsPairing &pairing = DevToolsPairing::get_singleton();
	for (int i = 0; i < MAX_PACKETS_PER_POLL && link.peer.is_valid() && link.peer->get_ready_state() == WebSocketPeer::STATE_OPEN && link.peer->get_available_packet_count() > 0; i++) {
		const uint8_t *data = nullptr;
		int size = 0;
		if (link.peer->get_packet(&data, size) != OK || !link.peer->was_string_packet()) {
			if (++link.bad_messages > MAX_BAD_MESSAGES) {
				_end("too many messages that are not DevTools'");
			}
			continue;
		}
		String message;
		Array args;
		if (!DevToolsCodec::decode(String::utf8((const char *)data, size), message, args)) {
			if (++link.bad_messages > MAX_BAD_MESSAGES) {
				_end("too many messages that are not DevTools'");
			}
			continue;
		}
		GameDevTools::capture(message, args); // Only the pairing is answered until the editor has proved it holds the token.
		if (message == "cdp_pair" || message == "cdp_hello") {
			if (message == "cdp_pair" && pairing.is_paired()) {
				link.was_paired = true;
			} else if (message == "cdp_pair" || pairing.is_locked()) {
				// A wrong proof closes the connection: an editor that does not hold the token is not talked to.
				_end("the pairing failed");
			}
		}
	}
}

void _tell_views() {
	if (!DevToolsPairing::get_singleton().is_paired()) {
		link.views_told = false;
		return;
	}
	const uint64_t signature = _signature();
	if (link.views_told && signature == link.views_signature) {
		return;
	}
	link.views_told = true;
	link.views_signature = signature;
	Array views;
	for (const Variant &v : Inspector::list_views()) {
		const Dictionary d = v;
		Dictionary out;
		out["path"] = d.get("path", String());
		out["document"] = d.get("document", String());
		views.push_back(out);
	}
	Array args;
	args.push_back(views);
	_send("views", args);
}

void _poll() {
	if (!link.active || link.stopped) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (link.peer.is_null()) {
		if (now < link.next_try_msec) {
			return;
		}
		_connect(now);
		if (link.peer.is_null()) {
			return;
		}
	}
	link.peer->poll();
	switch (link.peer->get_ready_state()) {
		case WebSocketPeer::STATE_CONNECTING: {
			if (now - link.started_msec > CONNECT_TIMEOUT_MSEC) {
				link.peer->close();
				link.closing_msec = now;
			}
			if (link.closing_msec != 0 && now - link.closing_msec > CLOSE_TIMEOUT_MSEC) {
				_closed(now);
			}
		} break;
		case WebSocketPeer::STATE_OPEN: {
			if (!link.was_open) {
				link.was_open = true;
				link.started_msec = now;
				GameDevTools::set_editor_sink(&_send);
			}
			_receive();
			if (link.peer.is_valid() && link.peer->get_ready_state() == WebSocketPeer::STATE_OPEN) {
				if (!DevToolsPairing::get_singleton().is_paired() && now - link.started_msec > PAIRING_TIMEOUT_MSEC) {
					_end("the pairing did not happen");
				} else {
					_tell_views();
				}
			}
		} break;
		case WebSocketPeer::STATE_CLOSING: {
			// A close that the other end does not answer does not hold the connection (or the retry) for long.
			if (link.closing_msec == 0) {
				link.closing_msec = now;
			} else if (now - link.closing_msec > CLOSE_TIMEOUT_MSEC) {
				_closed(now);
			}
		} break;
		case WebSocketPeer::STATE_CLOSED: {
			_closed(now);
		} break;
	}
}

} // namespace

void devtools_link_initialize() {
	DevToolsPairing &pairing = DevToolsPairing::get_singleton();
	pairing.load_release(); // The one thing read: whether the pack has a release export's file.
	if (!pairing.is_enabled()) {
		return;
	}
	GDREGISTER_INTERNAL_CLASS(GameDevTools);
	cdp_output_install(); // What the game prints is what DevTools' console shows.
	link.active = true;
	link.url = "ws://" + pairing.get_link_address();
	print_line(vformat("HtmlUI DevTools: this build was exported with DevTools on and connects to the editor at %s.", pairing.get_link_address()));
	SceneTree::add_idle_callback(&_poll);
}

void devtools_link_deinitialize() {
	if (link.active) {
		link.active = false;
		if (link.peer.is_valid()) {
			link.peer->close(1001, "the game ended");
			link.peer.unref();
		}
		cdp_output_uninstall();
	}
}

} // namespace HtmlUI

#else

namespace HtmlUI {

void devtools_link_initialize() {}
void devtools_link_deinitialize() {}

} // namespace HtmlUI

#endif // HTML_UI_RELEASE_DEVTOOLS
