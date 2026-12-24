/**************************************************************************/
/*  html_ui_cdp_link.h                                                    */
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

#include "core/io/tcp_server.h"
#include "core/templates/local_vector.h"
#include "core/variant/array.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_WEBSOCKET_ENABLED
#include "modules/websocket/websocket_peer.h"
#endif

class HtmlUICdp;

// The editor's end of the device link (view/html_devtools_link.h is the game's): a listener, only while the editor settings
// network/html_ui_devtools/device_link_enable (and the DevTools listener itself) are on, that a RELEASE export connects to. A release export has
// no remote debugger, so it cannot reach the editor the way a debug export does; it connects out to this, over one WebSocket, and speaks the
// messages of the debugger (view/html_devtools_codec.h) after the same pairing. To HtmlUICdp the connected game is a debugger session of its own:
// the numbers from SESSION_BASE up are the link's, so everything the editor already does for a game (listing its pages, relaying a client, writing
// a style sheet edit to the project's file) is the same code.
//
// What it holds to: one game at a time (a second connection is closed at once, and one that has not finished the WebSocket handshake does not
// count); a game that has not proved it holds one of this project's export tokens within a few seconds is dropped, and so is one the pairing
// refused; the messages of the link are the pairing's and DevTools' only, a bounded number a frame and a bounded size. The connection is not
// encrypted (ws://, never wss://): use a cable (adb reverse) or a network you trust, and bind the listener to the address the device can reach and
// no other (the setting's default is 127.0.0.1).

namespace HtmlUI {

class CdpDeviceLink {
public:
	static constexpr int SESSION_BASE = 1 << 20; // A debugger session of the editor is a small number.
	static constexpr int MAX_PENDING = 4;
	static constexpr uint64_t HANDSHAKE_MSEC = 5000;
	static constexpr uint64_t PAIRING_MSEC = 10000;
	static constexpr int MAX_PACKETS_PER_POLL = 64;
	static constexpr int MAX_BAD_MESSAGES = 8;
	static constexpr int INBOUND_BYTES = 16 << 20; // A game's answers come in pieces of up to a million characters.
	static constexpr int OUTBOUND_BYTES = 4 << 20;

	static bool is_link_session(int p_session) { return p_session >= SESSION_BASE; }

private:
	HtmlUICdp *cdp = nullptr;
	Ref<TCPServer> listener;
	int port = 0;
	int session = 0;
	uint64_t since = 0;
	int bad_messages = 0;
	int next_session = SESSION_BASE;
#ifdef MODULE_WEBSOCKET_ENABLED
	struct Pending {
		Ref<WebSocketPeer> peer;
		uint64_t since = 0;
	};
	LocalVector<Pending> pending;
	// The game that is connected, if one is.
	Ref<WebSocketPeer> peer;
	void _adopt(Ref<WebSocketPeer> p_peer, uint64_t p_now);
	void _receive();
	void _drop(const String &p_why);
#endif

public:
	// Listens on p_address (an IP address, or "*" for every interface) and p_port; stop() first when already listening.
	Error start(const String &p_address, int p_port);
	void stop();
	bool is_listening() const { return listener.is_valid() && listener->is_listening(); }
	int get_port() const { return port; }
	bool has_game() const;
	int get_session() const { return session; }
	// Once a frame while listening.
	void poll();
	// A message of the editor for the game of p_session. False: that game is not connected.
	bool send(int p_session, const String &p_message, const Array &p_args);
	// The editor ends the game's connection (the pairing refused it, or the editor stops listening).
	void close_session(int p_session, const String &p_why);

	explicit CdpDeviceLink(HtmlUICdp *p_cdp);
	~CdpDeviceLink();
};

} // namespace HtmlUI
