/**************************************************************************/
/*  html_ui_cdp_games.cpp                                                 */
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

#include "../../view/html_devtools_pairing.h"
#include "../designer_patch.h"
#include "../html_ui_debugger.h"
#include "../html_ui_editor_plugin.h"
#include "cdp_console.h"
#include "cdp_debugger.h"
#include "game_devtools.h"
#include "html_ui_cdp.h"
#include "html_ui_cdp_link.h"

#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "editor/settings/editor_settings.h"

using namespace HtmlUI;

// The running games' pages in the listener's list (DESIGN.md, "Chrome DevTools on a running game"): the editor's half. A game says which
// HtmlViews it has (the "views" message of the live inspector); a client of one is a relayed connection, whose messages go to the game and
// back over the debugger's connection (the half in the game is game_devtools.h). What a client changes in a style sheet is written here, as
// any other edit of the UI main screen.

static HtmlUICdp *cdp_singleton = nullptr;

// ---- Tokens ----

static String editor_token;
static HashMap<String, String> device_tokens; // By key id.
static const char *TOKEN_SECTION = "html_ui";
static const char *TOKEN_KEY = "devtools_device_tokens";
static constexpr int MAX_DEVICE_TOKENS = 16;
static bool device_tokens_loaded = false;

String HtmlUICdp::get_editor_token() {
	if (editor_token.is_empty()) {
		editor_token = DevToolsPairing::new_token();
		// Every game this editor runs inherits it, and proves it knows it before it is believed. A game that does not have it (one started
		// by hand with --remote-debug) is not offered to DevTools.
		if (!editor_token.is_empty()) {
			OS::get_singleton()->set_environment(DevToolsPairing::ENVIRONMENT_VARIABLE, editor_token);
		}
	}
	return editor_token;
}

static void _load_device_tokens() {
	if (device_tokens_loaded) {
		return;
	}
	device_tokens_loaded = true;
	if (!EditorSettings::get_singleton()) {
		return;
	}
	const Array stored = EditorSettings::get_singleton()->get_project_metadata(TOKEN_SECTION, TOKEN_KEY, Array());
	for (const Variant &v : stored) {
		const String token = v;
		if (token.length() >= 32) {
			device_tokens[DevToolsPairing::key_id(token)] = token;
		}
	}
}

void HtmlUICdp::remember_device_token(const String &p_token) {
	if (p_token.length() < 32) {
		return;
	}
	_load_device_tokens();
	device_tokens[DevToolsPairing::key_id(p_token)] = p_token;
	if (!EditorSettings::get_singleton()) {
		return;
	}
	// The newest ones: a project that exports every few minutes does not grow the list for good.
	Array stored = EditorSettings::get_singleton()->get_project_metadata(TOKEN_SECTION, TOKEN_KEY, Array());
	stored.push_back(p_token);
	while (stored.size() > MAX_DEVICE_TOKENS) {
		stored.remove_at(0);
	}
	EditorSettings::get_singleton()->set_project_metadata(TOKEN_SECTION, TOKEN_KEY, stored);
	EditorSettings::get_singleton()->save_project_metadata();
}

String HtmlUICdp::find_token(const String &p_key_id) {
	if (DevToolsPairing::equal(DevToolsPairing::key_id(get_editor_token()), p_key_id)) {
		return get_editor_token();
	}
	_load_device_tokens();
	const String *token = device_tokens.getptr(p_key_id);
	return token ? *token : String();
}

HtmlUICdp *HtmlUICdp::get_singleton() {
	return cdp_singleton;
}

HtmlUICdp::HtmlUICdp(HtmlUIEditor *p_editor) {
	editor = p_editor;
	cdp_singleton = this;
	server.set_relay(this);
	(void)get_editor_token(); // In the environment before the first game is run.
}

HtmlUICdp::~HtmlUICdp() {
	stop_device_link(); // Its game's sessions end here, while the page can still hear of them.
	server.stop(); // While the page can still hear of the sessions that end.
	if (game_sources) {
		memdelete(game_sources);
		game_sources = nullptr;
	}
	if (cdp_singleton == this) {
		cdp_singleton = nullptr;
	}
}

void HtmlUICdp::_game_send(int p_session, const String &p_message, const Array &p_args) {
	if (game_sink) {
		game_sink(game_sink_user, p_session, p_message, p_args);
		return;
	}
	if (CdpDeviceLink::is_link_session(p_session)) {
		if (device_link) {
			device_link->send(p_session, p_message, p_args);
		}
		return;
	}
	if (HtmlUIEditorDebugger *debugger = ObjectDB::get_instance<HtmlUIEditorDebugger>(game_debugger)) {
		debugger->send(p_session, p_message, p_args);
	}
}

// The same view of the same project has the same id in the next run, so DevTools' "Reconnect" finds it again. It is as hard to guess as the
// listener's own id, which it is made from.
String HtmlUICdp::_game_target_id(int p_session, const String &p_path) const {
	return vformat("%s|%d|%s", server.get_target_id(), p_session, p_path).sha256_text().left(32);
}

bool HtmlUICdp::is_game_paired(int p_session) const {
	const GameTrust *trust = game_trust.getptr(p_session);
	return trust && trust->state == GameTrust::PAIRED;
}

bool HtmlUICdp::is_game_refused(int p_session) const {
	const GameTrust *trust = game_trust.getptr(p_session);
	return trust && trust->state == GameTrust::REFUSED;
}

// A game of the device link has no sign of life to wait for: the editor asks it to pair as soon as it is there.
void HtmlUICdp::link_opened(int p_session) {
	print_verbose(vformat("HtmlUI DevTools: a release export connected (session %d).", p_session));
	game_trust[p_session] = GameTrust();
	_game_send(p_session, "cdp_hello", Array());
}

void HtmlUICdp::link_closed(int p_session, const String &p_why) {
	print_verbose(vformat("HtmlUI DevTools: the release export of session %d is gone: %s.", p_session, p_why));
}

void HtmlUICdp::_game_refused(int p_session, const String &p_reason, bool p_warn) {
	game_trust[p_session].state = GameTrust::REFUSED;
	const String text = vformat("HtmlUI DevTools: the game of debugger session %d is not offered to DevTools: %s", p_session, p_reason);
	if (p_warn) {
		WARN_PRINT(text);
	} else {
		print_verbose(text);
	}
}

// The editor's half of the pairing (view/html_devtools_pairing.h). Only a game that proves it holds a token this editor knows is listed, and
// only its messages are acted on: the game cannot be trusted to say who it is, so it is not asked to.
void HtmlUICdp::_game_pairing(int p_session, const String &p_message, const Array &p_args) {
	GameTrust *trust = game_trust.getptr(p_session);
	if (!trust) {
		return; // Nobody asked.
	}
	if (p_message == "cdp_unavailable" && trust->state == GameTrust::ASKED) {
		_game_refused(p_session, p_args.is_empty() ? String("it is not turned on there") : String(p_args[0]), false);
	} else if (p_message == "cdp_challenge" && trust->state == GameTrust::ASKED && p_args.size() >= 2) {
		const String token = find_token(p_args[0]);
		if (token.is_empty()) {
			_game_refused(p_session, "it holds a token this editor does not know (an export made by another editor, or before this project's tokens were kept). Export it again from this editor.", true);
			return;
		}
		trust->state = GameTrust::CHALLENGED;
		trust->token = token;
		trust->nonce = p_args[1];
		Array args;
		args.push_back(DevToolsPairing::proof(token, trust->nonce, false));
		_game_send(p_session, "cdp_pair", args);
	} else if (p_message == "cdp_paired" && trust->state == GameTrust::CHALLENGED) {
		const bool ok = p_args.size() >= 2 && bool(p_args[0]);
		if (!ok) {
			_game_refused(p_session, p_args.size() >= 2 ? String(p_args[1]) : String("it refused the pairing"), true);
		} else if (!DevToolsPairing::equal(String(p_args[1]), DevToolsPairing::proof(trust->token, trust->nonce, true))) {
			_game_refused(p_session, "it did not prove that it holds the token", true);
		} else {
			trust->state = GameTrust::PAIRED;
			print_verbose(vformat("HtmlUI DevTools: the game of debugger session %d is paired.", p_session));
			if (game_sources) {
				game_sources->send_table(p_session); // The breakpoints set before it came are its too.
			}
		}
		trust->token = String();
		trust->nonce = String();
	}
}

void HtmlUICdp::get_relay_targets(Vector<Target> &r_targets) {
	for (const GameView &v : game_views) {
		if (!is_game_paired(v.session)) {
			continue;
		}
		Target t;
		t.id = _game_target_id(v.session, v.path);
		t.title = vformat("Game: %s (%s)", v.document.is_empty() ? String("no file") : v.document.get_file(), v.path);
		t.url = v.document.is_empty() ? String("about:blank") : "file://" + ProjectSettings::get_singleton()->globalize_path(v.document);
		r_targets.push_back(t);
	}
}

bool HtmlUICdp::relay_open(uint32_t p_connection, const String &p_target) {
	for (const GameView &v : game_views) {
		if (!is_game_paired(v.session)) {
			continue;
		}
		if (_game_target_id(v.session, v.path) != p_target) {
			continue;
		}
		GameConnection c;
		c.session = v.session;
		c.path = v.path;
		game_connections[p_connection] = c;
		Array args;
		args.push_back((int64_t)p_connection);
		args.push_back(p_target);
		args.push_back(v.path);
		_game_send(v.session, "cdp_open", args);
		return true;
	}
	return false;
}

void HtmlUICdp::relay_receive(uint32_t p_connection, const String &p_text) {
	const GameConnection *c = game_connections.getptr(p_connection);
	if (!c) {
		return;
	}
	String text = p_text;
	// The Debugger domain of a game's scripts is the editor's (cdp_debugger.h); the rest goes to the game.
	if (p_text.contains("Debugger.") || p_text.contains("waitForDebugger") || p_text.contains("runIfWaitingForDebugger") || p_text.contains("godot-scope:")) {
		Variant parsed = JSON::parse_string(p_text);
		if (parsed.get_type() == Variant::DICTIONARY) {
			if (!game_sources) {
				game_sources = memnew(CdpGameDebugger(&server, this));
			}
			String forward;
			if (game_sources->handle(p_connection, c->session, parsed, forward)) {
				if (forward.is_empty()) {
					return;
				}
				text = forward;
			}
		}
	}
	Array args;
	args.push_back((int64_t)p_connection);
	args.push_back(text);
	_game_send(c->session, "cdp_in", args);
}

void HtmlUICdp::game_relay(uint32_t p_connection, const String &p_text) {
	const GameConnection *c = game_connections.getptr(p_connection);
	if (!c) {
		return;
	}
	Array args;
	args.push_back((int64_t)p_connection);
	args.push_back(p_text);
	_game_send(c->session, "cdp_in", args);
}

void HtmlUICdp::game_table(const Array &p_table, int p_session) {
	HashSet<int> sessions;
	if (p_session >= 0) {
		sessions.insert(p_session);
	} else {
		for (const GameView &v : game_views) {
			sessions.insert(v.session);
		}
		for (const KeyValue<uint32_t, GameConnection> &kv : game_connections) {
			sessions.insert(kv.value.session);
		}
	}
	Array args;
	args.push_back(p_table);
	for (int session : sessions) {
		if (!is_game_paired(session)) {
			continue;
		}
		_game_send(session, "cdp_breakpoints", args);
	}
}

void HtmlUICdp::relay_closed(uint32_t p_connection) {
	const GameConnection *c = game_connections.getptr(p_connection);
	if (!c) {
		return;
	}
	const int session = c->session;
	game_connections.erase(p_connection);
	if (game_sources) {
		game_sources->client_closed(p_connection);
	}
	Array args;
	args.push_back((int64_t)p_connection);
	_game_send(session, "cdp_close", args);
}

void HtmlUICdp::game_views_changed(int p_session, const Array &p_views) {
	for (int i = game_views.size() - 1; i >= 0; i--) {
		if (game_views[i].session == p_session) {
			game_views.remove_at(i);
		}
	}
	if (!p_views.is_empty() && !game_trust.has(p_session)) {
		// The first sign of a game: it is asked to prove itself before it is listed.
		game_trust[p_session] = GameTrust();
		_game_send(p_session, "cdp_hello", Array());
	}
	for (const Variant &v : p_views) {
		const Dictionary d = v;
		GameView view;
		view.session = p_session;
		view.path = d.get("path", String());
		view.document = d.get("document", String());
		if (!view.path.is_empty()) {
			game_views.push_back(view);
		}
	}
	// A client whose view is gone stays: the view may come back at the same path (the scene is loaded again), and the game tells it.
	if (game_sources && !p_views.is_empty() && is_game_paired(p_session)) {
		game_sources->send_table(p_session); // A game that started after the breakpoints were set knows their conditions now.
	}
}

void HtmlUICdp::game_stopped(int p_session) {
	if (game_sources) {
		game_sources->game_stopped(p_session);
	}
	game_views_changed(p_session, Array());
	LocalVector<uint32_t> gone;
	for (const KeyValue<uint32_t, GameConnection> &kv : game_connections) {
		if (kv.value.session == p_session) {
			gone.push_back(kv.key);
		}
	}
	for (uint32_t connection : gone) {
		game_connections.erase(connection);
		if (game_sources) {
			game_sources->client_closed(connection); // The breakpoints it set go from Godot's debugger with it.
		}
		server.relay_close(connection);
	}
	game_trust.erase(p_session);
}

bool HtmlUICdp::game_message(int p_session, const String &p_message, const Array &p_args) {
	if (p_message == "cdp_challenge" || p_message == "cdp_paired" || p_message == "cdp_unavailable") {
		_game_pairing(p_session, p_message, p_args);
		return true;
	}
	if ((p_message == "cdp_out" || p_message == "cdp_write") && !is_game_paired(p_session)) {
		return true; // Not from a game that has proved itself: no page is answered for it and no file is written for it.
	}
	if (p_message == "cdp_out") {
		const Array pieces = p_args.size() > 0 ? Array(p_args[0]) : Array();
		for (const Variant &v : pieces) {
			const Array piece = v;
			if (piece.size() < 3) {
				continue;
			}
			const uint32_t connection = (uint32_t)(int64_t)piece[0];
			GameConnection *c = game_connections.getptr(connection);
			if (!c || c->session != p_session) {
				continue; // The client left while the game was answering.
			}
			const int flags = piece[2];
			if (flags & GamePage::OUT_CLOSE) {
				server.relay_close(connection, 1008);
			} else if (flags & GamePage::OUT_MORE) {
				c->partial += String(piece[1]);
				if (c->partial.length() > CdpServer::MAX_OUTPUT_BYTES) {
					server.relay_close(connection, 1009);
				}
			} else {
				const String text = c->partial + String(piece[1]);
				c->partial = String();
				if (game_sources && game_sources->take_game_reply(connection, text)) {
					continue; // The answer to a question of the debugger's own.
				}
				server.relay_text(connection, text);
			}
		}
		return true;
	}
	if (p_message == "cdp_write") {
		_game_write(p_args);
		return true;
	}
	return false;
}

void HtmlUICdp::_game_write(const Array &p_args) {
	if (p_args.size() < 5) {
		return;
	}
	const uint32_t connection = (uint32_t)(int64_t)p_args[0];
	const String file = p_args[1];
	String problem;
	// Only what the project has: a game can say any path.
	const String extension = file.get_extension().to_lower();
	if (!file.begins_with("res://") || file.simplify_path() != file || (extension != "css" && extension != "html" && extension != "htm")) {
		problem = "it is not a file of the project";
	} else if (_file_text(file) != String(p_args[2])) {
		problem = "the file does not say what the game has (it changed since the game loaded it)";
	} else {
		DesignerWrite w;
		w.file = file;
		w.old_text = p_args[2];
		w.new_text = p_args[3];
		problem = _commit_writes(Vector<DesignerWrite>({ w }), p_args[4], 0, -1);
	}
	if (problem.is_empty()) {
		return;
	}
	const String text = vformat("The change is in the running game only: %s was not written, because %s.", file, problem);
	WARN_PRINT(text);
	Dictionary entry;
	entry["source"] = "other";
	entry["level"] = "warning";
	entry["text"] = text;
	entry["timestamp"] = Time::get_singleton()->get_unix_time_from_system() * 1000.0;
	Dictionary params;
	params["entry"] = entry;
	Dictionary message;
	message["method"] = "Log.entryAdded";
	message["params"] = params;
	if (game_connections.has(connection)) {
		server.relay_text(connection, JSON::stringify(message, String(), false));
	}
}
