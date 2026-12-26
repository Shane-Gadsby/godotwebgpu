/**************************************************************************/
/*  html_devtools_pairing.h                                               */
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

#if defined(DEBUG_ENABLED) || defined(HTML_UI_RELEASE_DEVTOOLS)

#include "core/string/ustring.h"

// The pairing of Chrome DevTools on a game that is not run by the editor in the same breath: an export on a phone, a handheld or another
// PC (board task 655). The game opens no socket: it connects out to the editor's remote debugger (the one "Deploy with Remote Debug" and
// --remote-debug use), and the editor's listener on 127.0.0.1 hands the pages to a desktop browser as it does for a local run. So there is
// nothing to bind on the device, and what has to be settled is who may ask the game for its pages (Runtime.evaluate runs expressions) and
// who may write the project's files (the editor does that, from what the game sends). The debugger's connection has no login of its own, so
// the two sides prove they hold the same secret before a "cdp_" message is acted on, in either direction:
//
//   editor -> game   cdp_hello []
//   game -> editor   cdp_challenge [key id, nonce]       the key id says which of the editor's secrets to use, never the secret
//   editor -> game   cdp_pair [proof of the editor]      sha256(token | nonce | "editor")
//   game -> editor   cdp_paired [true, proof of the game] sha256(token | nonce | "game"), or cdp_paired [false, why]
//   game -> editor   cdp_unavailable [why]               the build holds no secret: DevTools was not turned on for it
//
// The secret reaches the game one of two ways: the editor puts one in the environment of every game it runs (GODOT_HTML_UI_DEVTOOLS_TOKEN),
// and an export made with the export option html_ui/devtools/enable carries a fresh one in its pack (res://.godot/html_ui_devtools.json),
// remembered by the editor of that project. The secret is never sent. A wrong proof is counted and the fifth one locks the game until it is
// started again. A debug export by default: a release export gets a token only with its own toggle (html_ui/devtools/enable_in_release, off).
//
// A release template has no remote debugger to connect out through, so a release export that was asked for DevTools carries, besides the token,
// the address of the editor (view/html_devtools_link.h): the game then opens one WebSocket to it, speaks the same messages (view/html_devtools_codec.h)
// and proves itself the same way. Without that toggle the file is not in the pack and the game does nothing: no socket, no polling.
//
// What this does not do: it does not encrypt the debugger's connection, so what follows the pairing can be read, and taken over, by whoever
// can sit on the path between the device and the editor. Use USB (adb reverse) or a network you trust.

namespace HtmlUI {

class DevToolsPairing {
public:
	static constexpr const char *ENVIRONMENT_VARIABLE = "GODOT_HTML_UI_DEVTOOLS_TOKEN";
	static constexpr const char *PACK_FILE = "res://.godot/html_ui_devtools.json";
	static constexpr int MAX_FAILURES = 5;

	enum Source {
		SOURCE_NONE,
		SOURCE_ENVIRONMENT, // The editor that ran the game.
		SOURCE_PACK, // An export that was made for it.
	};
	enum Result {
		RESULT_PAIRED,
		RESULT_WRONG_PROOF,
		RESULT_LOCKED, // Too many wrong proofs.
		RESULT_NO_CHALLENGE, // A proof nobody asked for, or one that was answered already.
		RESULT_NOT_ENABLED,
	};

private:
	String token;
	String link_address; // A release export: the editor to connect out to.
	Source source = SOURCE_NONE;
	String nonce; // The challenge that is open; empty when none is.
	String answered_nonce; // The one the last proof was for, which the game's own proof is made from.
	bool paired = false;
	int failures = 0;

public:
	// The pieces, for both sides.
	static String new_token(); // 32 hexadecimal digits from the system's random generator.
	static String new_nonce();
	static String key_id(const String &p_token); // What a game may say of its token: the first 16 digits of its hash.
	static String proof(const String &p_token, const String &p_nonce, bool p_from_game);
	static bool equal(const String &p_a, const String &p_b); // Takes as long for a wrong proof as for a right one.

	// The file an export carries. A file that is not for a debug export is refused by parse_config unless it says the release export opted in
	// (p_release_opt_in, the export's own toggle for a release export): a stray file never turns it on.
	static String make_config(const String &p_token, bool p_debug, bool p_release_opt_in = false, const String &p_address = String());
	// The token of a file; "" and a reason in r_problem when it is not a configuration of a debug export. r_address is the editor's address
	// ("host:port") of a release export's file, "" for a debug export's.
	static String parse_config(const String &p_text, String &r_problem, String *r_address = nullptr);
	// "host:port" of an editor to connect out to: a name or an IPv4 address, and a port. False when it is anything else (a path, a URL, spaces).
	static bool is_valid_address(const String &p_address);
	// What the export plugin does for the options and the kind of export: the file's text (empty: no file) and a message for the export's log
	// (empty: nothing to say). r_token is the token the editor has to remember. p_enabled is the option for a debug export (on by default);
	// p_enabled_in_release is the separate, manual one for a release export (off by default); a release export also needs the editor's address.
	static String export_config(bool p_enabled, bool p_enabled_in_release, bool p_debug, String &r_token, String &r_message, const String &p_release_address = String());

	// The game's side.
	void set_token(const String &p_token, Source p_source);
	void load(); // The environment first, then the pack's file.
	void load_release(); // A release template: the pack's file only (never the environment), and only a release export's own.
	const String &get_link_address() const { return link_address; }
	bool is_enabled() const { return !token.is_empty(); }
	Source get_source() const { return source; }
	String get_key_id() const { return key_id(token); }
	String begin_challenge();
	Result answer(const String &p_proof);
	String get_game_proof() const; // For the editor, once answer() paired.
	bool is_paired() const { return paired; }
	bool is_locked() const { return failures >= MAX_FAILURES; }
	void unpair();

	static DevToolsPairing &get_singleton();
};

} // namespace HtmlUI

#endif // DEBUG_ENABLED || HTML_UI_RELEASE_DEVTOOLS
