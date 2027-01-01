/**************************************************************************/
/*  cdp_server.cpp                                                        */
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

#include "cdp_server.h"

#include "cdp_domains.h"
#include "cdp_model_history.h"
#include "cdp_page.h"
#include "cdp_session.h"

#include "core/crypto/crypto_core.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "core/version.h"

namespace HtmlUI {

static const char *WEBSOCKET_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

// ---- What a request is judged on ----

bool CdpServer::is_host_allowed(const String &p_host, int p_port) {
	const String host = p_host.strip_edges().to_lower();
	const int colon = host.rfind_char(':');
	// A port is required: a client that leaves it out means port 80, which is not this listener. An IPv6 literal never names this
	// listener (it listens on IPv4 loopback only), and nor does a name that merely starts with 127.0.0.1.
	if (colon < 0) {
		return false;
	}
	const String name = host.left(colon);
	const String port = host.substr(colon + 1);
	if (name != "127.0.0.1" && name != "localhost") {
		return false;
	}
	if (port.is_empty() || port.length() > 5 || !port.is_valid_int()) {
		return false;
	}
	for (int i = 0; i < port.length(); i++) {
		if (port[i] < '0' || port[i] > '9') {
			return false;
		}
	}
	return port.to_int() == p_port;
}

bool CdpServer::is_origin_allowed(const String &p_origin, int p_port) {
	// DevTools' own page, or a page this listener served. Anything else, "null" included, is a website.
	return p_origin == "devtools://devtools" || p_origin == vformat("http://127.0.0.1:%d", p_port) || p_origin == vformat("http://localhost:%d", p_port);
}

static bool _ids_equal(const String &p_a, const String &p_b) {
	// Not a secret an attacker can time over a loopback socket, but cheap to do right.
	if (p_a.length() != p_b.length()) {
		return false;
	}
	int difference = 0;
	for (int i = 0; i < p_a.length(); i++) {
		difference |= (int)p_a[i] ^ (int)p_b[i];
	}
	return difference == 0;
}

static bool _is_valid_utf8(const uint8_t *p_data, size_t p_size) {
	size_t i = 0;
	while (i < p_size) {
		const uint8_t c = p_data[i];
		if (c < 0x80) {
			i++;
			continue;
		}
		int extra = 0;
		uint32_t minimum = 0;
		uint32_t code = 0;
		if ((c & 0xE0) == 0xC0) {
			extra = 1, minimum = 0x80, code = c & 0x1F;
		} else if ((c & 0xF0) == 0xE0) {
			extra = 2, minimum = 0x800, code = c & 0x0F;
		} else if ((c & 0xF8) == 0xF0) {
			extra = 3, minimum = 0x10000, code = c & 0x07;
		} else {
			return false;
		}
		if (i + extra >= p_size) {
			return false;
		}
		for (int k = 1; k <= extra; k++) {
			if ((p_data[i + k] & 0xC0) != 0x80) {
				return false;
			}
			code = (code << 6) | (p_data[i + k] & 0x3F);
		}
		if (code < minimum || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
			return false;
		}
		i += extra + 1;
	}
	return true;
}

// ---- Lifecycle ----
//
// Why this does not use WebSocketPeer (modules/websocket), though the task named it: WebSocketPeer::accept_stream() reads the HTTP
// handshake off the socket itself and answers it, with no hook to look at the Host and Origin headers first, so a hostile page's
// upgrade would already be accepted when the checks could run. The discovery endpoints share the socket and the request parser, and
// bounding what a client may send (request, frame, message, output) is simpler to guarantee in one small piece of code than around a
// peer that buffers on its own. The cost is the framing below, which is tested as a parser of hostile input
// (tests/html_ui_devtools/). It also needs no guard for builds without the websocket module: it uses core's TCPServer only.

void CdpServer::_build_methods() {
	methods.clear();
	cdp_register_browser(methods);
	cdp_register_console(methods);
	cdp_register_dom(methods);
	cdp_register_overlay(methods);
	cdp_register_css(methods);
	cdp_register_dom_edit(methods);
	cdp_register_emulation(methods);
	cdp_register_accessibility(methods);
	cdp_register_resources(methods);
	cdp_register_events(methods);
	cdp_register_animation(methods);
	cdp_register_performance(methods);
	cdp_register_screencast(methods);
	cdp_register_input(methods);
	cdp_register_model_history(methods);
}

Error CdpServer::start(int p_port, CdpPage *p_page) {
	stop();
	ERR_FAIL_NULL_V(p_page, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_port < 1 || p_port > 65535, ERR_INVALID_PARAMETER);
	Ref<TCPServer> server;
	server.instantiate();
	// Loopback only: never "*", so nothing off this PC can reach it.
	const Error err = server->listen((uint16_t)p_port, IPAddress("127.0.0.1"));
	if (err != OK) {
		return err;
	}
	listener = server;
	port = p_port;
	page = p_page;
	uint8_t random[16];
	if (CryptoCore::generate_random(random, sizeof(random)) != OK) {
		listener.unref();
		return FAILED;
	}
	target_id = String::hex_encode_buffer(random, sizeof(random));
	uint8_t browser_random[16];
	if (CryptoCore::generate_random(browser_random, sizeof(browser_random)) != OK) {
		listener.unref();
		return FAILED;
	}
	browser_id = String::hex_encode_buffer(browser_random, sizeof(browser_random));
	_build_methods();
	return OK;
}

void CdpServer::note_unknown_method(const String &p_method) {
	if (unknown_methods.size() < 128 && !unknown_methods.has(p_method.left(120))) {
		unknown_methods.push_back(p_method.left(120));
		print_verbose(vformat("UI screen: DevTools asked for %s, which is not implemented.", p_method.left(120)));
	}
}

void CdpServer::stop() {
	css.reset();
	unknown_methods.clear();
	for (Connection *c : connections) {
		_drop(c);
		memdelete(c);
	}
	connections.clear();
	if (listener.is_valid()) {
		listener->stop();
		listener.unref();
	}
	methods.clear();
	port = 0;
	page = nullptr;
	sessions = 0;
	relayed = 0;
	output = nullptr;
	output_userdata = nullptr;
}

CdpServer::~CdpServer() {
	stop();
}

CdpServer::Connection *CdpServer::_find(uint32_t p_id) {
	for (Connection *c : connections) {
		if (c->id == p_id) {
			return c;
		}
	}
	return nullptr;
}

// The sessions of a browser connection end with it, and nobody is left to tell.
void CdpServer::_end_children(Connection *p_browser) {
	if (!p_browser->browser) {
		return;
	}
	for (Connection *child : connections) {
		if (child->parent == p_browser->id && !child->dead) {
			_end_session(child);
			child->dead = true;
		}
	}
}

int CdpServer::_real_connection_count() const {
	int count = 0;
	for (const Connection *c : connections) {
		if (c->parent == 0) {
			count++;
		}
	}
	return count;
}

void CdpServer::_end_session(Connection *p_connection) {
	if (p_connection->relayed) {
		p_connection->relayed = false;
		relayed--;
		if (relay) {
			relay->relay_closed(p_connection->id);
		}
		return;
	}
	if (!p_connection->session) {
		return;
	}
	CdpSession *session = p_connection->session;
	const uint32_t connection_id = session->get_connection_id();
	p_connection->session = nullptr;
	sessions--;
	// The session is gone before the page hears of it, so the page never reaches for it.
	memdelete(session);
	if (page) {
		page->session_closed(connection_id, sessions);
	}
}

void CdpServer::_drop(Connection *p_connection) {
	_end_children(p_connection);
	_end_session(p_connection);
	p_connection->dead = true;
	if (p_connection->peer.is_valid()) {
		p_connection->peer->disconnect_from_host();
	}
	p_connection->input.clear();
	p_connection->output.clear();
	p_connection->message.clear();
}

// ---- The loop ----

void CdpServer::poll() {
	if (!is_listening()) {
		return;
	}
	for (int accepted = 0; accepted < MAX_CONNECTIONS && listener->is_connection_available(); accepted++) {
		Ref<StreamPeerTCP> peer = listener->take_connection();
		if (peer.is_null()) {
			break;
		}
		if (_real_connection_count() >= MAX_CONNECTIONS) {
			peer->disconnect_from_host();
			continue;
		}
		peer->set_no_delay(true);
		Connection *c = memnew(Connection);
		c->id = next_connection_id++;
		c->peer = peer;
		c->opened_msec = OS::get_singleton()->get_ticks_msec();
		c->output_progress_msec = c->opened_msec;
		connections.push_back(c);
	}
	// By index: a session's handler may broadcast, but never adds or removes a connection.
	for (uint32_t i = 0; i < connections.size(); i++) {
		Connection *c = connections[i];
		if (!c->dead && c->parent == 0) {
			_service(c);
		}
	}
	for (uint32_t i = 0; i < connections.size(); i++) {
		Connection *c = connections[i];
		if (!c->dead && c->browser && c->state == Connection::STATE_WEBSOCKET) {
			_browser_sync(c);
		}
	}
	for (int i = (int)connections.size() - 1; i >= 0; i--) {
		if (connections[i]->dead) {
			memdelete(connections[i]);
			connections.remove_at(i);
		}
	}
}

void CdpServer::_service(Connection *p_connection) {
	Connection *c = p_connection;
	c->peer->poll();
	if (c->peer->get_status() != StreamPeerTCP::STATUS_CONNECTED) {
		_drop(c);
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	_read(c);
	if (c->dead) {
		return;
	}
	if (c->state == Connection::STATE_REQUEST) {
		// The end of the headers, looked for in what has arrived.
		int header_end = -1;
		for (int i = 3; i < (int)c->input.size(); i++) {
			if (c->input[i] == '\n' && c->input[i - 1] == '\r' && c->input[i - 2] == '\n' && c->input[i - 3] == '\r') {
				header_end = i + 1;
				break;
			}
		}
		if (header_end >= 0) {
			_handle_request(c, header_end);
		} else if ((int)c->input.size() > MAX_REQUEST_BYTES) {
			_respond(c, 431, "Request Header Fields Too Large", "text/plain", "Request too large");
		} else if (now - c->opened_msec > REQUEST_TIMEOUT_MSEC) {
			_respond(c, 408, "Request Timeout", "text/plain", "Request timeout");
		}
	}
	if (c->state == Connection::STATE_WEBSOCKET && !c->dead) {
		_handle_frames(c);
	}
	if (c->dead) {
		return;
	}
	_flush(c);
	if (c->dead) {
		return;
	}
	if (c->output.is_empty() && c->state == Connection::STATE_CLOSING) {
		_drop(c);
	} else if (!c->output.is_empty() && now - c->output_progress_msec > STALL_TIMEOUT_MSEC) {
		_drop(c);
	}
}

void CdpServer::_read(Connection *p_connection) {
	// Bounded per poll, so a client that sends as fast as it can does not hold the editor's frame.
	uint8_t buffer[16384];
	for (int round = 0; round < 4; round++) {
		// A client that sends faster than its messages are handled waits in the socket's own buffer, not in ours.
		if ((int)p_connection->input.size() >= 2 * MAX_MESSAGE_BYTES) {
			break;
		}
		int received = 0;
		const Error err = p_connection->peer->get_partial_data(buffer, sizeof(buffer), received);
		if (received > 0) {
			// Input a closing connection no longer cares about is not kept.
			if (p_connection->state != Connection::STATE_CLOSING) {
				const uint32_t old = p_connection->input.size();
				p_connection->input.resize(old + received);
				memcpy(p_connection->input.ptr() + old, buffer, received);
			}
		}
		if (err != OK) {
			// The client closed, or the socket failed.
			_drop(p_connection);
			return;
		}
		if (received < (int)sizeof(buffer)) {
			break;
		}
	}
}

void CdpServer::_flush(Connection *p_connection) {
	if (p_connection->output.is_empty()) {
		return;
	}
	int sent = 0;
	const Error err = p_connection->peer->put_partial_data(p_connection->output.ptr(), (int)p_connection->output.size(), sent);
	if (err != OK) {
		_drop(p_connection);
		return;
	}
	if (sent > 0) {
		p_connection->output_progress_msec = OS::get_singleton()->get_ticks_msec();
		const uint32_t left = p_connection->output.size() - sent;
		if (left > 0) {
			memmove(p_connection->output.ptr(), p_connection->output.ptr() + sent, left);
		}
		p_connection->output.resize(left);
	}
}

void CdpServer::_queue(Connection *p_connection, const uint8_t *p_data, size_t p_size) {
	if (p_connection->dead) {
		return;
	}
	if (p_connection->output.size() + p_size > (size_t)MAX_OUTPUT_BYTES) {
		// A client that does not read is not worth the memory.
		_drop(p_connection);
		return;
	}
	if (p_connection->output.is_empty()) {
		p_connection->output_progress_msec = OS::get_singleton()->get_ticks_msec();
	}
	const uint32_t old = p_connection->output.size();
	p_connection->output.resize(old + p_size);
	memcpy(p_connection->output.ptr() + old, p_data, p_size);
}

// ---- HTTP ----

void CdpServer::_respond(Connection *p_connection, int p_code, const String &p_status, const String &p_content_type, const String &p_body) {
	const CharString body = p_body.utf8();
	String head = vformat("HTTP/1.1 %d %s\r\n", p_code, p_status);
	head += "Content-Type: " + p_content_type + "\r\n";
	head += vformat("Content-Length: %d\r\n", (int)body.length());
	// No Access-Control-* header, ever: a web page must not be able to read an answer.
	head += "Cache-Control: no-cache\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
	const CharString head_bytes = head.utf8();
	_queue(p_connection, (const uint8_t *)head_bytes.get_data(), head_bytes.length());
	_queue(p_connection, (const uint8_t *)body.get_data(), body.length());
	p_connection->state = Connection::STATE_CLOSING;
	p_connection->input.clear();
}

Dictionary CdpServer::_target_info(const String &p_id, const String &p_title, const String &p_url) const {
	const String websocket_url = vformat("127.0.0.1:%d/devtools/page/%s", port, p_id);
	Dictionary d;
	d["description"] = "";
	d["devtoolsFrontendUrl"] = "devtools://devtools/bundled/inspector.html?ws=" + websocket_url;
	d["id"] = p_id;
	d["title"] = p_title;
	d["type"] = "page";
	d["url"] = p_url;
	d["webSocketDebuggerUrl"] = "ws://" + websocket_url;
	return d;
}

static bool _header_has_token(const String &p_value, const String &p_token) {
	const Vector<String> parts = p_value.to_lower().split(",");
	for (const String &part : parts) {
		if (part.strip_edges() == p_token) {
			return true;
		}
	}
	return false;
}

void CdpServer::_handle_request(Connection *p_connection, int p_header_end) {
	Connection *c = p_connection;
	if (p_header_end > MAX_REQUEST_BYTES) {
		_respond(c, 431, "Request Header Fields Too Large", "text/plain", "Request too large");
		return;
	}
	// Plain printable ASCII, and the line breaks: a header with anything else is not one a browser or a DevTools client sends.
	for (int i = 0; i < p_header_end; i++) {
		const uint8_t b = c->input[i];
		if ((b < 0x20 && b != '\r' && b != '\n' && b != '\t') || b >= 0x7F) {
			_respond(c, 400, "Bad Request", "text/plain", "Bad request");
			return;
		}
	}
	String text;
	text.append_latin1(Span<char>((const char *)c->input.ptr(), p_header_end - 4));
	const Vector<String> lines = text.split("\r\n", true);
	if (lines.size() < 2 || lines.size() > 64) {
		_respond(c, 400, "Bad Request", "text/plain", "Bad request");
		return;
	}
	const Vector<String> request_line = lines[0].split(" ", true);
	if (request_line.size() != 3 || request_line[2] != "HTTP/1.1" || !request_line[1].begins_with("/")) {
		_respond(c, 400, "Bad Request", "text/plain", "Bad request");
		return;
	}
	if (request_line[0] != "GET") {
		_respond(c, 405, "Method Not Allowed", "text/plain", "Only GET is served");
		return;
	}
	HashMap<String, String> headers;
	for (int i = 1; i < lines.size(); i++) {
		const String &line = lines[i];
		const int colon = line.find_char(':');
		if (colon <= 0 || line[0] == ' ' || line[0] == '\t') {
			_respond(c, 400, "Bad Request", "text/plain", "Bad request");
			return;
		}
		const String name = line.left(colon).to_lower();
		if (name.contains_char(' ') || name.contains_char('\t')) {
			_respond(c, 400, "Bad Request", "text/plain", "Bad request");
			return;
		}
		const String value = line.substr(colon + 1).strip_edges();
		if (headers.has(name)) {
			// Two Host or Origin headers are how a proxy and a server end up disagreeing; the ones that decide an answer must be single.
			if (name == "host" || name == "origin" || name == "upgrade" || name == "sec-websocket-key" || name == "sec-websocket-version" || name == "content-length") {
				_respond(c, 400, "Bad Request", "text/plain", "Bad request");
				return;
			}
			headers[name] += "," + value;
		} else {
			headers[name] = value;
		}
	}
	if (headers.has("transfer-encoding") || (headers.has("content-length") && headers["content-length"] != "0")) {
		_respond(c, 400, "Bad Request", "text/plain", "A request has no body here");
		return;
	}
	// DNS rebinding: a name the attacker controls that points at 127.0.0.1 reaches this listener with that name as its Host.
	if (!headers.has("host") || !is_host_allowed(headers["host"], port)) {
		_respond(c, 403, "Forbidden", "text/plain", "Host header is not allowed. It must be 127.0.0.1 or localhost with this port.");
		return;
	}
	// A web page that reaches this listener says which page it is. DevTools itself and tools that are not pages say nothing or `devtools://devtools`.
	if (headers.has("origin") && !is_origin_allowed(headers["origin"], port)) {
		_respond(c, 403, "Forbidden", "text/plain", "Origin is not allowed.");
		return;
	}

	String path = request_line[1];
	const int query = path.find_char('?');
	if (query >= 0) {
		path = path.left(query);
	}
	Vector<CdpRelay::Target> relay_targets;
	if (relay) {
		relay->get_relay_targets(relay_targets);
	}
	const String activate = "/json/activate/";
	// The target a path names: this listener's own page, or one of the relay's.
	const String path_id = path.begins_with(activate) ? path.substr(activate.length()) : path.trim_prefix("/devtools/page/");
	String relay_target;
	for (const CdpRelay::Target &t : relay_targets) {
		if (_ids_equal(path_id, t.id)) {
			relay_target = t.id;
		}
	}
	if (path == "/json/version") {
		Dictionary d;
		d["Browser"] = "Godot/" + String(GODOT_VERSION_FULL_BUILD);
		d["Protocol-Version"] = "1.3";
		d["User-Agent"] = "Godot UI main screen";
		d["V8-Version"] = "";
		d["WebKit-Version"] = "";
		// What a tool that attaches to a browser (chrome-devtools-mcp, Puppeteer) connects to: the Target domain is there.
		d["webSocketDebuggerUrl"] = vformat("ws://127.0.0.1:%d/devtools/browser/%s", port, browser_id);
		_respond(c, 200, "OK", "application/json; charset=UTF-8", JSON::stringify(d, "\t", false));
	} else if (path == "/json" || path == "/json/list" || path == "/json/list/") {
		Array list;
		// The game that runs is what was started last: its pages come first.
		for (const CdpRelay::Target &t : relay_targets) {
			list.push_back(_target_info(t.id, t.title, t.url));
		}
		list.push_back(_target_info(target_id, page->get_page_title(), page->get_page_url()));
		_respond(c, 200, "OK", "application/json; charset=UTF-8", JSON::stringify(list, "\t", false));
	} else if (path.begins_with(activate) && (!relay_target.is_empty() || _ids_equal(path_id, target_id))) {
		_respond(c, 200, "OK", "text/plain", "Target activated");
	} else if (path.begins_with("/devtools/page/") || path.begins_with("/devtools/browser/")) {
		const bool browser = path.begins_with("/devtools/browser/");
		if (browser ? !_ids_equal(path.trim_prefix("/devtools/browser/"), browser_id) : (relay_target.is_empty() && !_ids_equal(path_id, target_id))) {
			_respond(c, 404, "Not Found", "text/plain", "No such target");
			return;
		}
		if (!headers.has("upgrade") || !_header_has_token(headers["upgrade"], "websocket") || !headers.has("connection") || !_header_has_token(headers["connection"], "upgrade")) {
			_respond(c, 400, "Bad Request", "text/plain", "Expected a WebSocket upgrade");
			return;
		}
		if (!headers.has("sec-websocket-version") || headers["sec-websocket-version"] != "13") {
			_respond(c, 426, "Upgrade Required", "text/plain", "WebSocket version 13 only");
			return;
		}
		if (!headers.has("sec-websocket-key")) {
			_respond(c, 400, "Bad Request", "text/plain", "Missing Sec-WebSocket-Key");
			return;
		}
		int browsers = 0;
		for (const Connection *other : connections) {
			browsers += other->browser && !other->dead ? 1 : 0;
		}
		if (browser ? browsers >= MAX_BROWSERS : (relay_target.is_empty() ? sessions >= MAX_SESSIONS : relayed >= MAX_RELAYED)) {
			_respond(c, 503, "Service Unavailable", "text/plain", "Too many DevTools sessions");
			return;
		}
		// A refused key is answered and closes the connection (which also empties its input): nothing of the request is consumed then.
		if (_upgrade(c, headers["sec-websocket-key"], relay_target, browser)) {
			// What came after the request on the same connection is the first frames.
			const uint32_t rest = c->input.size() - p_header_end;
			if (rest > 0) {
				memmove(c->input.ptr(), c->input.ptr() + p_header_end, rest);
			}
			c->input.resize(rest);
		}
	} else {
		_respond(c, 404, "Not Found", "text/plain", "Not found");
	}
}

bool CdpServer::_upgrade(Connection *p_connection, const String &p_key, const String &p_relay_target, bool p_browser) {
	// The key is 16 random bytes in base64: 24 characters.
	uint8_t decoded[18];
	size_t decoded_size = 0;
	const CharString key = p_key.utf8();
	if (key.length() != 24 || CryptoCore::b64_decode(decoded, sizeof(decoded), &decoded_size, (const uint8_t *)key.get_data(), key.length()) != OK || decoded_size != 16) {
		_respond(p_connection, 400, "Bad Request", "text/plain", "Bad Sec-WebSocket-Key");
		return false;
	}
	const CharString material = (p_key + WEBSOCKET_GUID).utf8();
	uint8_t hash[20];
	CryptoCore::sha1((const uint8_t *)material.get_data(), material.length(), hash);
	const String accept = CryptoCore::b64_encode_str(hash, sizeof(hash));
	const CharString head = ("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept + "\r\n\r\n").utf8();
	_queue(p_connection, (const uint8_t *)head.get_data(), head.length());
	p_connection->state = Connection::STATE_WEBSOCKET;
	if (p_browser) {
		p_connection->browser = true;
		return true;
	}
	if (!p_relay_target.is_empty()) {
		p_connection->relayed = true;
		relayed++;
		if (!relay->relay_open(p_connection->id, p_relay_target)) {
			_close_websocket(p_connection, 1001); // The page went away as the client came.
			return false;
		}
		return true;
	}
	p_connection->session = memnew(CdpSession(this, page, &methods, p_connection->id));
	sessions++;
	return true;
}

// ---- WebSocket ----

void CdpServer::_send_frame(Connection *p_connection, int p_opcode, const uint8_t *p_data, size_t p_size) {
	uint8_t header[10];
	int header_size = 0;
	header[header_size++] = 0x80 | (p_opcode & 0x0F);
	if (p_size < 126) {
		header[header_size++] = (uint8_t)p_size;
	} else if (p_size < 65536) {
		header[header_size++] = 126;
		header[header_size++] = (uint8_t)(p_size >> 8);
		header[header_size++] = (uint8_t)(p_size & 0xFF);
	} else {
		header[header_size++] = 127;
		for (int shift = 56; shift >= 0; shift -= 8) {
			header[header_size++] = (uint8_t)(((uint64_t)p_size >> shift) & 0xFF);
		}
	}
	_queue(p_connection, header, header_size);
	_queue(p_connection, p_data, p_size);
}

void CdpServer::_close_websocket(Connection *p_connection, int p_code) {
	const uint8_t payload[2] = { (uint8_t)(p_code >> 8), (uint8_t)(p_code & 0xFF) };
	_send_frame(p_connection, 8, payload, 2);
	// The session ends now, whatever the client does next.
	_end_children(p_connection);
	_end_session(p_connection);
	p_connection->state = Connection::STATE_CLOSING;
	p_connection->input.clear();
}

void CdpServer::_handle_frames(Connection *p_connection) {
	Connection *c = p_connection;
	int messages = 0;
	uint32_t at = 0;
	while (!c->dead && c->state == Connection::STATE_WEBSOCKET && messages < MAX_MESSAGES_PER_POLL) {
		const uint32_t available = c->input.size() - at;
		if (available < 2) {
			break;
		}
		const uint8_t b0 = c->input[at];
		const uint8_t b1 = c->input[at + 1];
		const bool fin = b0 & 0x80;
		const int opcode = b0 & 0x0F;
		if (b0 & 0x70) {
			_close_websocket(c, 1002);
			return;
		}
		// A client's frames are always masked (RFC 6455, 5.1).
		if (!(b1 & 0x80)) {
			_close_websocket(c, 1002);
			return;
		}
		uint64_t length = b1 & 0x7F;
		uint32_t header_size = 2;
		if (length == 126) {
			if (available < 4) {
				break;
			}
			length = ((uint64_t)c->input[at + 2] << 8) | c->input[at + 3];
			header_size = 4;
			if (length < 126) { // The shortest form of a length is the only one allowed (RFC 6455, 5.2).
				_close_websocket(c, 1002);
				return;
			}
		} else if (length == 127) {
			if (available < 10) {
				break;
			}
			length = 0;
			for (int i = 0; i < 8; i++) {
				length = (length << 8) | c->input[at + 2 + i];
			}
			header_size = 10;
			if (length < 65536) {
				_close_websocket(c, 1002);
				return;
			}
		}
		const bool control = opcode >= 8;
		if (control && (length > 125 || !fin)) {
			_close_websocket(c, 1002);
			return;
		}
		if (length > (uint64_t)MAX_MESSAGE_BYTES || c->message.size() + length > (uint64_t)MAX_MESSAGE_BYTES) {
			// Refused on the header, before the payload is waited for.
			_close_websocket(c, 1009);
			return;
		}
		if (available < header_size + 4 + length) {
			break;
		}
		uint8_t mask[4];
		memcpy(mask, c->input.ptr() + at + header_size, 4);
		uint8_t *payload = c->input.ptr() + at + header_size + 4;
		for (uint64_t i = 0; i < length; i++) {
			payload[i] ^= mask[i & 3];
		}
		const uint32_t frame_end = at + header_size + 4 + (uint32_t)length;
		messages++;
		switch (opcode) {
			case 0: // Continuation.
			case 1: // Text.
			case 2: { // Binary.
				if (opcode == 0) {
					if (c->message_opcode == 0) {
						_close_websocket(c, 1002);
						return;
					}
				} else {
					if (c->message_opcode != 0) {
						_close_websocket(c, 1002);
						return;
					}
					c->message_opcode = opcode;
				}
				const uint32_t old = c->message.size();
				c->message.resize(old + (uint32_t)length);
				if (length > 0) {
					memcpy(c->message.ptr() + old, payload, (size_t)length);
				}
				if (fin) {
					const int kind = c->message_opcode;
					c->message_opcode = 0;
					if (kind == 2) {
						c->message.clear();
						_close_websocket(c, 1003);
						return;
					}
					if (!_is_valid_utf8(c->message.ptr(), c->message.size())) {
						c->message.clear();
						_close_websocket(c, 1007);
						return;
					}
					String text;
					text.append_utf8((const char *)c->message.ptr(), (int)c->message.size());
					c->message.clear();
					// The frame is spent before the handler runs, so the handler's own sends never see it.
					const uint32_t rest = c->input.size() - frame_end;
					if (rest > 0) {
						memmove(c->input.ptr(), c->input.ptr() + frame_end, rest);
					}
					c->input.resize(rest);
					at = 0;
					if (c->relayed) {
						relay->relay_receive(c->id, text);
						continue;
					}
					if (c->browser) {
						if (!_browser_message(c, text)) {
							_close_websocket(c, 1008);
							return;
						}
						continue;
					}
					if (c->session && !c->session->handle_message(text)) {
						_close_websocket(c, 1008);
						return;
					}
					continue;
				}
			} break;
			case 8: { // Close: answered with a close, then the connection ends.
				_close_websocket(c, length >= 2 ? (((int)payload[0] << 8) | payload[1]) : 1000);
				return;
			}
			case 9: { // Ping.
				_send_frame(c, 10, payload, (size_t)length);
			} break;
			case 10: // Pong.
				break;
			default:
				_close_websocket(c, 1002);
				return;
		}
		at = frame_end;
	}
	if (at > 0 && !c->dead && c->state == Connection::STATE_WEBSOCKET) {
		const uint32_t rest = c->input.size() - at;
		if (rest > 0) {
			memmove(c->input.ptr(), c->input.ptr() + at, rest);
		}
		c->input.resize(rest);
	}
}

// ---- What the sessions send ----

void CdpServer::send_text(uint32_t p_connection_id, const String &p_text) {
	Connection *c = _find(p_connection_id);
	if (!c || c->dead || c->state != Connection::STATE_WEBSOCKET) {
		return;
	}
	if (c->parent != 0) {
		// A flattened session: what it says goes out on its browser connection, tagged with the session.
		Connection *browser = _find(c->parent);
		if (browser && !browser->dead && browser->state == Connection::STATE_WEBSOCKET && p_text.begins_with("{") && p_text.length() > 2) {
			const CharString utf8 = ("{\"sessionId\":\"" + c->session_id + "\"," + p_text.substr(1)).utf8();
			_send_frame(browser, 1, (const uint8_t *)utf8.get_data(), utf8.length());
		}
		return;
	}
	if (output) {
		output(output_userdata, p_connection_id, p_text);
		return;
	}
	const CharString utf8 = p_text.utf8();
	_send_frame(c, 1, (const uint8_t *)utf8.get_data(), utf8.length());
}

void CdpServer::broadcast_event(const String &p_method, const Dictionary &p_params) {
	for (Connection *c : connections) {
		if (c->session && !c->dead) {
			c->session->send_event(p_method, p_params);
		}
	}
}

// ---- Pages of another process ----

void CdpServer::relay_close(uint32_t p_connection_id, int p_code) {
	Connection *c = _find(p_connection_id);
	if (c && !c->dead && c->relayed && c->parent != 0) {
		_detach(c, true);
	} else if (c && !c->dead && c->relayed && c->state == Connection::STATE_WEBSOCKET) {
		_close_websocket(c, p_code);
	}
}

void CdpServer::start_remote(CdpPage *p_page, const String &p_target_id, void (*p_output)(void *, uint32_t, const String &), void *p_userdata) {
	stop();
	ERR_FAIL_NULL(p_page);
	ERR_FAIL_NULL(p_output);
	page = p_page;
	target_id = p_target_id;
	output = p_output;
	output_userdata = p_userdata;
	_build_methods();
}

void CdpServer::open_remote_session(uint32_t p_connection_id) {
	ERR_FAIL_NULL(output);
	if (_find(p_connection_id)) {
		return;
	}
	Connection *c = memnew(Connection);
	c->id = p_connection_id;
	c->state = Connection::STATE_WEBSOCKET;
	c->session = memnew(CdpSession(this, page, &methods, p_connection_id));
	connections.push_back(c);
	sessions++;
}

bool CdpServer::receive_remote(uint32_t p_connection_id, const String &p_text) {
	Connection *c = _find(p_connection_id);
	return c && c->session && c->session->handle_message(p_text);
}

void CdpServer::close_remote_session(uint32_t p_connection_id) {
	for (uint32_t i = 0; i < connections.size(); i++) {
		if (connections[i]->id == p_connection_id) {
			Connection *c = connections[i];
			connections.remove_at(i);
			_drop(c);
			memdelete(c);
			return;
		}
	}
}

} // namespace HtmlUI
