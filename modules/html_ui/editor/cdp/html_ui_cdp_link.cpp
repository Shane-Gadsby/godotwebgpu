/**************************************************************************/
/*  html_ui_cdp_link.cpp                                                  */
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

#include "html_ui_cdp_link.h"

#include "../../view/html_devtools_codec.h"
#include "html_ui_cdp.h"

#include "core/os/os.h"

namespace HtmlUI {

CdpDeviceLink::CdpDeviceLink(HtmlUICdp *p_cdp) :
		cdp(p_cdp) {}

#ifdef MODULE_WEBSOCKET_ENABLED

bool CdpDeviceLink::has_game() const {
	return peer.is_valid();
}

Error CdpDeviceLink::start(const String &p_address, int p_port) {
	stop();
	IPAddress address;
	if (p_address == "*") {
		address = IPAddress("*");
	} else {
		address = IPAddress(p_address);
		if (!address.is_valid()) {
			return ERR_INVALID_PARAMETER;
		}
	}
	Ref<TCPServer> server;
	server.instantiate();
	const Error err = server->listen(p_port, address);
	if (err != OK) {
		return err;
	}
	listener = server;
	port = p_port;
	return OK;
}

void CdpDeviceLink::stop() {
	if (peer.is_valid()) {
		_drop("the editor stopped listening");
	}
	for (Pending &p : pending) {
		p.peer->close(1001, "");
	}
	pending.clear();
	if (listener.is_valid()) {
		listener->stop();
		listener.unref();
	}
	port = 0;
}

CdpDeviceLink::~CdpDeviceLink() {
	stop();
}

void CdpDeviceLink::_drop(const String &p_why) {
	if (peer.is_null()) {
		return;
	}
	const int gone = session;
	if (peer->get_ready_state() == WebSocketPeer::STATE_OPEN) {
		peer->close(1008, p_why);
		peer->poll(); // The close frame goes out now: the peer is not polled again.
	}
	peer.unref();
	session = 0;
	cdp->game_stopped(gone); // Its page is not listed any more, its clients are let go.
	cdp->link_closed(gone, p_why);
}

void CdpDeviceLink::close_session(int p_session, const String &p_why) {
	if (peer.is_valid() && session == p_session) {
		_drop(p_why);
	}
}

bool CdpDeviceLink::send(int p_session, const String &p_message, const Array &p_args) {
	if (peer.is_null() || session != p_session || peer->get_ready_state() != WebSocketPeer::STATE_OPEN) {
		return false;
	}
	return peer->send_text(DevToolsCodec::encode(p_message, p_args)) == OK;
}

void CdpDeviceLink::_adopt(Ref<WebSocketPeer> p_peer, uint64_t p_now) {
	if (peer.is_valid()) {
		// One game at a time: this one is turned away, and the game that is connected is not disturbed.
		p_peer->close(1008, "another game is connected");
		p_peer->poll();
		return;
	}
	peer = p_peer;
	session = next_session++;
	since = p_now;
	bad_messages = 0;
	cdp->link_opened(session);
}

void CdpDeviceLink::_receive() {
	for (int i = 0; i < MAX_PACKETS_PER_POLL && peer.is_valid() && peer->get_ready_state() == WebSocketPeer::STATE_OPEN && peer->get_available_packet_count() > 0; i++) {
		const uint8_t *data = nullptr;
		int size = 0;
		String message;
		Array args;
		if (peer->get_packet(&data, size) != OK || !peer->was_string_packet() || !DevToolsCodec::decode(String::utf8((const char *)data, size), message, args)) {
			if (++bad_messages > MAX_BAD_MESSAGES) {
				_drop("too many messages that are not DevTools'");
			}
			continue;
		}
		if (!cdp->game_message(session, message, args) && message == "views" && !args.is_empty() && args[0].get_type() == Variant::ARRAY) {
			cdp->game_views_changed(session, args[0]);
		}
		if (cdp->is_game_refused(session)) {
			_drop("the pairing refused this game");
		}
	}
}

void CdpDeviceLink::poll() {
	if (!is_listening()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	// New connections: a WebSocket handshake of their own, with a time to finish it in.
	while (listener->is_connection_available() && (int)pending.size() < MAX_PENDING) {
		Ref<StreamPeerTCP> stream = listener->take_connection();
		if (stream.is_null()) {
			break;
		}
		stream->set_no_delay(true);
		Ref<WebSocketPeer> ws = Ref<WebSocketPeer>(WebSocketPeer::create());
		ws->set_inbound_buffer_size(INBOUND_BYTES);
		ws->set_outbound_buffer_size(OUTBOUND_BYTES);
		ws->set_max_queued_packets(256);
		if (ws->accept_stream(stream) != OK) {
			continue;
		}
		Pending p;
		p.peer = ws;
		p.since = now;
		pending.push_back(p);
	}
	while ((int)pending.size() >= MAX_PENDING && listener->is_connection_available()) {
		// More than the handshakes that may be under way: dropped at once. (Not one that came since the loop above: the next poll takes it.)
		Ref<StreamPeerTCP> stream = listener->take_connection();
		if (stream.is_valid()) {
			stream->disconnect_from_host();
		}
	}
	// In the order they came: the first whose handshake is done is the game, and the others are turned away.
	for (uint32_t i = 0; i < pending.size();) {
		Ref<WebSocketPeer> candidate = pending[i].peer;
		candidate->poll();
		const WebSocketPeer::State state = candidate->get_ready_state();
		if (state == WebSocketPeer::STATE_OPEN) {
			pending.remove_at(i);
			_adopt(candidate, now);
		} else if (state == WebSocketPeer::STATE_CLOSED || now - pending[i].since > HANDSHAKE_MSEC) {
			candidate->close(1001, "");
			pending.remove_at(i);
		} else {
			i++;
		}
	}
	if (peer.is_null()) {
		return;
	}
	peer->poll();
	switch (peer->get_ready_state()) {
		case WebSocketPeer::STATE_OPEN: {
			_receive();
			if (peer.is_valid() && !cdp->is_game_paired(session) && now - since > PAIRING_MSEC) {
				_drop("the game did not prove that it holds the token");
			}
		} break;
		case WebSocketPeer::STATE_CLOSED: {
			_drop("the game left");
		} break;
		default:
			break;
	}
}

#else // No modules/websocket: the editor has no device link.

bool CdpDeviceLink::has_game() const {
	return false;
}
Error CdpDeviceLink::start(const String &, int) {
	return ERR_UNAVAILABLE;
}
void CdpDeviceLink::stop() {}
CdpDeviceLink::~CdpDeviceLink() {}
void CdpDeviceLink::close_session(int, const String &) {}
bool CdpDeviceLink::send(int, const String &, const Array &) {
	return false;
}
void CdpDeviceLink::poll() {}

#endif

} // namespace HtmlUI
