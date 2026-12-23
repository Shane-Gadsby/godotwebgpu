/**************************************************************************/
/*  cdp_server.h                                                          */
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

#include "cdp_css.h"
#include "cdp_protocol.h"

#include "core/io/stream_peer_tcp.h"
#include "core/io/tcp_server.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

namespace HtmlUI {

class CdpPage;
class CdpSession;

// Pages of another process the listener lists beside its own: a client of one is carried to it and back as text (a running game's pages,
// html_ui_cdp_games.cpp). The checks of who may connect are the listener's and the same for every target.
class CdpRelay {
public:
	struct Target {
		String id;
		String title;
		String url;
	};
	virtual ~CdpRelay() {}
	virtual void get_relay_targets(Vector<Target> &r_targets) = 0;
	virtual bool relay_open(uint32_t p_connection, const String &p_target) = 0;
	virtual void relay_receive(uint32_t p_connection, const String &p_text) = 0;
	virtual void relay_closed(uint32_t p_connection) = 0;
};

// The listener a DevTools frontend connects to (DESIGN.md, "Chrome DevTools"): HTTP for the discovery endpoints Chrome polls and the
// WebSocket upgrade for /devtools/page/<id>, on 127.0.0.1 only, with its own small WebSocket server. WebSocketPeer is not used: it reads
// the handshake off the socket itself, so the Host and Origin headers could not be checked before it accepts (cdp_server.cpp).
//
// What a website the user visits can try, and what stops it:
//   - open ws://127.0.0.1:<port> from a page, so the WebSocket upgrade is refused unless its Origin is absent (a tool, not a browser),
//     `devtools://devtools`, or this listener's own;
//   - make a name it controls resolve to 127.0.0.1 (DNS rebinding), so every request must name 127.0.0.1 or localhost in its Host header;
//
// Besides the per-page endpoints there is one for the browser, /devtools/browser/<id> (its URL is `webSocketDebuggerUrl` of /json/version): the
// endpoint a stock tool such as chrome-devtools-mcp or Puppeteer connects to. It answers the Target domain (the pages as targets, discovery
// events, auto-attach) and routes the flattened sessions it attaches to the same sessions the page endpoints have. A session of it is a
// Connection of its own that has no socket: its messages are the browser connection's, tagged with the sessionId (cdp_browser_endpoint.cpp).
//   - read /json to learn the target id, so no response carries a CORS header, and the id (128 random bits) is not guessable;
//   - fill the listener's memory or its time: requests, messages, queued output, connections and sessions are bounded, a client that
//     does not finish its request or does not read what it is sent is dropped, and malformed input drops the connection.
class CdpServer {
public:
	static constexpr int MAX_CONNECTIONS = 10;
	static constexpr int MAX_SESSIONS = 4;
	static constexpr int MAX_RELAYED = 4; // Clients of the relay's pages, besides those.
	static constexpr int MAX_BROWSERS = 2; // Browser endpoint connections.
	static constexpr int MAX_REQUEST_BYTES = 8192; // The request line and headers.
	static constexpr int MAX_MESSAGE_BYTES = 1 << 20; // One WebSocket message from a client.
	static constexpr int MAX_OUTPUT_BYTES = 32 << 20; // What may wait unread for a client.
	static constexpr int MAX_MESSAGES_PER_POLL = 32;
	static constexpr uint64_t REQUEST_TIMEOUT_MSEC = 5000; // A request must be complete this soon after the connection.
	static constexpr uint64_t STALL_TIMEOUT_MSEC = 10000; // A client that reads nothing of its output for this long is dropped.

	// What a request or an upgrade is judged on, for the tests of the rules without a socket.
	static bool is_host_allowed(const String &p_host, int p_port);
	static bool is_origin_allowed(const String &p_origin, int p_port);

private:
	struct Connection {
		enum State {
			STATE_REQUEST, // Reading the request.
			STATE_WEBSOCKET,
			STATE_CLOSING, // Everything queued is sent, then the connection ends.
		};
		uint32_t id = 0;
		Ref<StreamPeerTCP> peer;
		State state = STATE_REQUEST;
		LocalVector<uint8_t> input;
		LocalVector<uint8_t> output;
		uint64_t opened_msec = 0;
		uint64_t output_progress_msec = 0;
		CdpSession *session = nullptr;
		bool relayed = false; // A client of one of the relay's pages: its messages go there.
		LocalVector<uint8_t> message; // A fragmented message so far.
		int message_opcode = 0;
		bool dead = false;
		// The browser endpoint (cdp_browser_endpoint.cpp).
		bool browser = false; // A client of /devtools/browser/<id>.
		bool discover = false; // Target.setDiscoverTargets: tell it of targets that come, change and go.
		bool auto_attach = false; // Target.setAutoAttach: attach every target at once.
		int bad_messages = 0;
		HashMap<String, String> known; // Discovery: the targets it was told of, with what it was told (title and url).
		HashSet<String> auto_attached; // Auto-attach: the targets it was attached to once (one detached is not attached again).
		uint32_t parent = 0; // A flattened session: the browser connection it belongs to; it has no socket.
		String session_id;
		String target;
	};

	Ref<TCPServer> listener;
	int port = 0;
	String target_id;
	String browser_id;
	CdpPage *page = nullptr;
	CdpRelay *relay = nullptr;
	void (*output)(void *, uint32_t, const String &) = nullptr; // start_remote(): where the sessions' messages go.
	void *output_userdata = nullptr;
	CdpMethodTable methods;
	CdpCssState css;
	Vector<String> unknown_methods; // What clients asked for that no domain answers (the first few distinct ones), for the tests and for what to build next.
	LocalVector<Connection *> connections;
	uint32_t next_connection_id = 1;
	int sessions = 0;
	int relayed = 0;

	void _build_methods();
	Connection *_find(uint32_t p_id);
	void _service(Connection *p_connection);
	void _read(Connection *p_connection);
	void _flush(Connection *p_connection);
	void _handle_request(Connection *p_connection, int p_header_end);
	void _handle_frames(Connection *p_connection);
	void _respond(Connection *p_connection, int p_code, const String &p_status, const String &p_content_type, const String &p_body);
	bool _upgrade(Connection *p_connection, const String &p_key, const String &p_relay_target, bool p_browser = false); // False: the key was refused and answered.
	void _queue(Connection *p_connection, const uint8_t *p_data, size_t p_size);
	void _send_frame(Connection *p_connection, int p_opcode, const uint8_t *p_data, size_t p_size);
	void _close_websocket(Connection *p_connection, int p_code);
	void _drop(Connection *p_connection);
	void _end_session(Connection *p_connection);
	Dictionary _target_info(const String &p_id, const String &p_title, const String &p_url) const;
	int _real_connection_count() const;
	void _end_children(Connection *p_browser);

	// The browser endpoint, cdp_browser_endpoint.cpp.
	void _list_targets(Vector<CdpRelay::Target> &r_targets) const;
	Dictionary _browser_target_info(const CdpRelay::Target &p_target) const;
	bool _browser_message(Connection *p_browser, const String &p_text); // False: the client sends too much that is not the protocol.
	void _browser_send(Connection *p_browser, const Dictionary &p_message);
	void _browser_reply(Connection *p_browser, int64_t p_id, const Dictionary &p_result);
	void _browser_error(Connection *p_browser, int64_t p_id, int p_code, const String &p_message);
	void _browser_event(Connection *p_browser, const String &p_method, const Dictionary &p_params);
	bool _browser_command(Connection *p_browser, int64_t p_id, const String &p_method, const Dictionary &p_params);
	void _browser_sync(Connection *p_browser);
	Connection *_attach(Connection *p_browser, const CdpRelay::Target &p_target, String &r_error);
	void _detach(Connection *p_session, bool p_tell);
	Connection *_find_session(Connection *p_browser, const String &p_session_id);

public:
	// Starts listening on 127.0.0.1:p_port; stop() first when already listening.
	Error start(int p_port, CdpPage *p_page);
	void stop();

	// The pages of other processes to list, or nullptr.
	void set_relay(CdpRelay *p_relay) { relay = p_relay; }
	void relay_text(uint32_t p_connection_id, const String &p_text) { send_text(p_connection_id, p_text); }
	void relay_close(uint32_t p_connection_id, int p_code = 1001);

	// The other end of a relay, in the process the page is in: no socket; the sessions are opened, fed and closed by the owner, and what they
	// send goes to p_output.
	void start_remote(CdpPage *p_page, const String &p_target_id, void (*p_output)(void *, uint32_t, const String &), void *p_userdata);
	void open_remote_session(uint32_t p_connection_id);
	bool receive_remote(uint32_t p_connection_id, const String &p_text); // False: the client sent too much that is not the protocol.
	void close_remote_session(uint32_t p_connection_id);
	bool is_listening() const { return listener.is_valid() && listener->is_listening(); }
	int get_port() const { return port; }
	const String &get_target_id() const { return target_id; }
	const String &get_browser_id() const { return browser_id; }
	int get_session_count() const { return sessions; }
	int get_connection_count() const { return _real_connection_count(); }
	CdpCssState &get_css() { return css; }
	void note_unknown_method(const String &p_method);
	const Vector<String> &get_unknown_methods() const { return unknown_methods; }

	// Accepts, reads, answers and writes; once a frame by the owner while listening.
	void poll();

	// Text for the client behind a connection (a session's replies and events).
	void send_text(uint32_t p_connection_id, const String &p_text);
	// An event to every session that enabled the domain it belongs to.
	void broadcast_event(const String &p_method, const Dictionary &p_params);
	// The sessions, for the page's own bookkeeping (a document update resets what each client knows of the old one).
	template <typename F>
	void for_each_session(F p_function) {
		for (Connection *c : connections) {
			if (c->session && !c->dead) {
				p_function(c->session);
			}
		}
	}

	~CdpServer();
};

} // namespace HtmlUI
