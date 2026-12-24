/**************************************************************************/
/*  test_html_ui_devtools_pairing.h                                       */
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

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/cdp/game_devtools.h"
#include "modules/html_ui/editor/cdp/html_ui_cdp.h"
#include "modules/html_ui/editor/html_ui_editor_plugin.h"
#include "modules/html_ui/tests/test_html_ui_user_dir.h"
#include "modules/html_ui/view/html_devtools_pairing.h"

// DevTools on a game that is not run by the editor in the same breath (board task 655): an export on a phone connects out to the editor's
// remote debugger, and the editor lists its pages and writes its files only once the game has proved it holds a token this editor knows.
// The tests put a stand-in for the device on the other end of the same messages the debugger carries (the game's half is the real
// GameDevTools and the real pairing; only the connection is replaced by two function pointers), so nothing leaves the process.

namespace TestHtmlUIDevtoolsPairing {

using namespace HtmlUI;

TEST_CASE("[HtmlUI][DevTools][Pairing] a proof of the wrong token is refused, a right one pairs once, and five wrong ones lock the game") {
	const String token = DevToolsPairing::new_token();
	const String other = DevToolsPairing::new_token();
	REQUIRE(token.length() == 32);
	CHECK(token != other);

	DevToolsPairing game;
	CHECK_FALSE(game.is_enabled()); // No token: nothing to answer with.
	CHECK(game.begin_challenge().is_empty());
	CHECK(game.answer("anything") == DevToolsPairing::RESULT_NOT_ENABLED);

	game.set_token(token, DevToolsPairing::SOURCE_PACK);
	String nonce = game.begin_challenge();
	REQUIRE_FALSE(nonce.is_empty());
	CHECK(game.answer(DevToolsPairing::proof(other, nonce, false)) == DevToolsPairing::RESULT_WRONG_PROOF);
	CHECK_FALSE(game.is_paired());
	// The challenge is spent by a wrong answer: the same nonce cannot be tried again with another guess.
	CHECK(game.answer(DevToolsPairing::proof(token, nonce, false)) == DevToolsPairing::RESULT_NO_CHALLENGE);
	CHECK_FALSE(game.is_paired());

	nonce = game.begin_challenge();
	// The game's own proof (what the editor checks) is not the editor's, so one cannot be sent back as the other.
	CHECK(game.answer(DevToolsPairing::proof(token, nonce, true)) == DevToolsPairing::RESULT_WRONG_PROOF);
	nonce = game.begin_challenge();
	CHECK(game.answer(DevToolsPairing::proof(token, nonce, false)) == DevToolsPairing::RESULT_PAIRED);
	CHECK(game.is_paired());
	CHECK(game.get_game_proof() == DevToolsPairing::proof(token, nonce, true));
	CHECK(game.answer(DevToolsPairing::proof(token, nonce, false)) == DevToolsPairing::RESULT_NO_CHALLENGE); // A replay.

	// Asking again unpairs until the answer comes: whoever is on the line is asked to prove it again.
	(void)game.begin_challenge();
	CHECK_FALSE(game.is_paired());

	// Guessing: the fifth wrong proof (in a row) locks it, and a right proof no longer opens it.
	DevToolsPairing guarded;
	guarded.set_token(token, DevToolsPairing::SOURCE_PACK);
	for (int i = 0; i < DevToolsPairing::MAX_FAILURES; i++) {
		REQUIRE_FALSE(guarded.begin_challenge().is_empty());
		const DevToolsPairing::Result r = guarded.answer("guess " + itos(i));
		CHECK(r == (i + 1 < DevToolsPairing::MAX_FAILURES ? DevToolsPairing::RESULT_WRONG_PROOF : DevToolsPairing::RESULT_LOCKED));
	}
	CHECK(guarded.is_locked());
	CHECK(guarded.begin_challenge().is_empty());
	CHECK_FALSE(guarded.is_paired());
}

TEST_CASE("[HtmlUI][DevTools][Pairing] the key id and the proofs never give the token away") {
	const String token = DevToolsPairing::new_token();
	const String id = DevToolsPairing::key_id(token);
	CHECK(id.length() == 16);
	CHECK_FALSE(token.contains(id));
	const String nonce = DevToolsPairing::new_nonce();
	CHECK(DevToolsPairing::proof(token, nonce, false) != DevToolsPairing::proof(token, nonce, true));
	CHECK_FALSE(DevToolsPairing::proof(token, nonce, false).contains(token));
	CHECK(DevToolsPairing::equal("abc", "abc"));
	CHECK_FALSE(DevToolsPairing::equal("abc", "abx"));
	CHECK_FALSE(DevToolsPairing::equal("abc", "ab"));
}

TEST_CASE("[HtmlUI][DevTools][Pairing] a debug export carries a token by default, a release export only with its own toggle, and the game reads only what is for it") {
	String token, message;
	// A debug export with the option on (its default): a file that gives the token back, and the token for the editor to keep.
	const String config = DevToolsPairing::export_config(true, false, true, token, message);
	REQUIRE_FALSE(config.is_empty());
	CHECK(token.length() == 32);
	String problem;
	CHECK(DevToolsPairing::parse_config(config, problem) == token);
	CHECK(problem.is_empty());
	CHECK_FALSE(message.is_empty());
	// Every export has a token of its own.
	String other_token;
	(void)DevToolsPairing::export_config(true, false, true, other_token, message);
	CHECK(other_token != token);

	// The option off: no file, nothing said, for a debug export and for a release one.
	CHECK(DevToolsPairing::export_config(false, false, true, token, message).is_empty());
	CHECK(token.is_empty());
	CHECK(message.is_empty());
	CHECK(DevToolsPairing::export_config(false, false, false, token, message).is_empty());

	// A release export with the debug option on (the default) and no toggle of its own: no token, so the game half stays inert.
	CHECK(DevToolsPairing::export_config(true, false, false, token, message).is_empty());
	CHECK(token.is_empty());
	CHECK(message.is_empty());

	// A release export with its own toggle: a token, a loud message, and a file the game takes only because it says it opted in.
	const String release_config = DevToolsPairing::export_config(false, true, false, token, message);
	REQUIRE_FALSE(release_config.is_empty());
	CHECK(token.length() == 32);
	CHECK(message.contains("RELEASE EXPORT CARRIES A DEVTOOLS TOKEN"));
	problem = String();
	CHECK(DevToolsPairing::parse_config(release_config, problem) == token);
	// The toggle of a release export does nothing for a debug one.
	CHECK(DevToolsPairing::export_config(false, true, true, token, message).is_empty());
}

TEST_CASE("[HtmlUI][DevTools][Pairing] a game with no token file is inert: it does not pair, loads nothing and holds nothing") {
	DevToolsPairing game;
	CHECK_FALSE(game.is_enabled());
	CHECK(game.get_source() == DevToolsPairing::SOURCE_NONE);
	CHECK(game.begin_challenge().is_empty());
	CHECK(game.answer(DevToolsPairing::proof("x", "y", false)) == DevToolsPairing::RESULT_NOT_ENABLED);
	CHECK_FALSE(game.is_paired());
	CHECK(game.get_game_proof().is_empty());
}

TEST_CASE("[HtmlUI][DevTools][Pairing] a configuration that is not for a debug export, or has no token, is not used") {
	String problem;
	const String token = DevToolsPairing::new_token();
	CHECK(DevToolsPairing::parse_config(DevToolsPairing::make_config(token, false), problem).is_empty());
	CHECK(problem.contains("not for a debug export"));
	problem = String();
	CHECK(DevToolsPairing::parse_config("{\"debug\": true, \"token\": \"short\"}", problem).is_empty());
	CHECK_FALSE(problem.is_empty());
	problem = String();
	ERR_PRINT_OFF; // The JSON parser reports what it cannot read.
	CHECK(DevToolsPairing::parse_config("not json", problem).is_empty());
	ERR_PRINT_ON;
	CHECK_FALSE(problem.is_empty());
}

// ---- The stand-in for the device ----

struct Wire {
	HtmlUICdp *cdp = nullptr;
	int session = 7;
	Vector<String> to_editor; // The names of what the game said, in order.
	Vector<String> to_game;
	Array last_out; // The pieces of the last cdp_out.
};
static Wire *wire = nullptr;

static void game_to_editor(const String &p_message, const Array &p_args) {
	wire->to_editor.push_back(p_message);
	if (p_message == "cdp_out" && p_args.size() > 0) {
		wire->last_out = p_args[0];
	}
	wire->cdp->game_message(wire->session, p_message, p_args);
}

static void editor_to_game(void *, int, const String &p_message, const Array &p_args) {
	wire->to_game.push_back(p_message);
	GameDevTools::capture(p_message, p_args);
}

static const char *CSS_FILE = "res://html_ui_devtools_pairing_test.css";
static const char *CSS_TEXT = "#a { color: red; }\n";

static HtmlUIEditor *open_editor() {
	TestHtmlUIUserDir::ensure();
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join("html_ui_pairing"));
	const String page_path = "user://html_ui_pairing/page.html";
	{
		Ref<FileAccess> f = FileAccess::open(page_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("<!DOCTYPE html>\n<html><body><div id=\"a\">A</div></body></html>\n");
	}
	{
		Ref<FileAccess> f = FileAccess::open(CSS_FILE, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(CSS_TEXT);
	}
	HtmlUIEditor *editor = memnew(HtmlUIEditor);
	Ref<Resource> doc;
	doc.instantiate();
	doc->set_path(page_path, true);
	editor->edit_document(doc);
	return editor;
}

static String css_on_disk() {
	return FileAccess::get_file_as_string(CSS_FILE);
}

static Array views_of_game() {
	Dictionary view;
	view["path"] = "/root/Menu";
	view["document"] = "res://menu.html";
	Array views;
	views.push_back(view);
	return views;
}

// What the game's DevTools node says when a client's edit of a style sheet reaches it: the same cdp_write message GameDevTools sends.
static void game_writes_css(const String &p_new_text) {
	GameDevTools *node = memnew(GameDevTools);
	node->write_file(1, CSS_FILE, CSS_TEXT, p_new_text, "Edit style");
	memdelete(node);
}

struct DeviceFixture {
	HtmlUIEditor *editor = nullptr;
	Wire w;
	DeviceFixture() {
		editor = open_editor();
		w.cdp = editor->get_cdp();
		wire = &w;
		w.cdp->set_game_sink(&editor_to_game, nullptr);
		GameDevTools::set_editor_sink(&game_to_editor);
	}
	~DeviceFixture() {
		GameDevTools::set_editor_sink(nullptr);
		w.cdp->set_game_sink(nullptr, nullptr);
		DevToolsPairing::get_singleton().set_token(String(), DevToolsPairing::SOURCE_NONE);
		wire = nullptr;
		memdelete(editor);
		DirAccess::remove_absolute(CSS_FILE);
	}
	// The device comes up: it says what HtmlViews it has.
	void connect() { w.cdp->game_views_changed(w.session, views_of_game()); }
};

TEST_CASE("[SceneTree][HtmlUI][EditorTools][DevTools][Pairing] a device that holds a token of this project is listed and its edit of a style sheet is written to the file") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DeviceFixture f;
	const String token = DevToolsPairing::new_token();
	HtmlUICdp::remember_device_token(token); // What the export plugin does when an export carries it.
	DevToolsPairing::get_singleton().set_token(token, DevToolsPairing::SOURCE_PACK);

	f.connect();
	CHECK(f.w.to_game == Vector<String>({ "cdp_hello", "cdp_pair" }));
	CHECK(f.w.to_editor == Vector<String>({ "cdp_challenge", "cdp_paired" }));
	REQUIRE(f.w.cdp->is_game_paired(f.w.session));
	Vector<CdpRelay::Target> targets;
	f.w.cdp->get_relay_targets(targets);
	REQUIRE(targets.size() == 1);
	CHECK(targets[0].title.contains("/root/Menu"));

	// The device's client changed a rule: the editor patches the file, which is the only place it is written.
	const String edited = "#a { color: blue; }\n";
	game_writes_css(edited);
	CHECK(css_on_disk() == edited);
	CHECK(f.w.to_editor[f.w.to_editor.size() - 1] == "cdp_write");
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][DevTools][Pairing] a device with another token is not listed, answers nothing and writes no file") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	DeviceFixture f;
	// The device holds a token this editor was never given (an export of another project, or a guess).
	DevToolsPairing::get_singleton().set_token(DevToolsPairing::new_token(), DevToolsPairing::SOURCE_PACK);

	ERR_PRINT_OFF; // The editor warns that it does not know the token.
	f.connect();
	ERR_PRINT_ON;
	CHECK(f.w.to_game == Vector<String>({ "cdp_hello" })); // The editor did not even send a proof: it has no token for that id.
	CHECK_FALSE(f.w.cdp->is_game_paired(f.w.session));
	Vector<CdpRelay::Target> targets;
	f.w.cdp->get_relay_targets(targets);
	CHECK(targets.is_empty());
	CHECK_FALSE(f.w.cdp->relay_open(1, "anything"));

	game_writes_css("#a { color: green; }\n");
	CHECK(css_on_disk() == CSS_TEXT);
	// What it sends as its own word does not make it trusted either.
	Array claim;
	claim.push_back(true);
	claim.push_back("a proof I made up");
	f.w.cdp->game_message(f.w.session, "cdp_paired", claim); // Nobody asked for a proof, so this is not even looked at.
	CHECK_FALSE(f.w.cdp->is_game_paired(f.w.session));
	Array unsolicited;
	unsolicited.push_back(DevToolsPairing::key_id(HtmlUICdp::get_editor_token()));
	unsolicited.push_back("nonce");
	f.w.cdp->game_message(f.w.session, "cdp_challenge", unsolicited);
	CHECK(f.w.to_game.size() == 1); // No proof was sent for a challenge nobody asked for.
	CHECK_FALSE(f.w.cdp->is_game_paired(f.w.session));
	game_writes_css("#a { color: green; }\n");
	CHECK(css_on_disk() == CSS_TEXT);
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][DevTools][Pairing] a game with no token says DevTools is off, and a game the editor ran pairs with the editor's own token") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	{
		DeviceFixture f;
		f.connect(); // The device holds no token at all (an export without the option).
		CHECK(f.w.to_editor == Vector<String>({ "cdp_unavailable" }));
		CHECK_FALSE(f.w.cdp->is_game_paired(f.w.session));
		Vector<CdpRelay::Target> targets;
		f.w.cdp->get_relay_targets(targets);
		CHECK(targets.is_empty());
	}
	{
		DeviceFixture f;
		DevToolsPairing::get_singleton().set_token(HtmlUICdp::get_editor_token(), DevToolsPairing::SOURCE_ENVIRONMENT);
		f.connect();
		CHECK(f.w.cdp->is_game_paired(f.w.session));
	}
}

TEST_CASE("[SceneTree][HtmlUI][EditorTools][DevTools][Pairing] an unpaired game's pages are not opened, and an export takes one client at a time") {
	if (!ClassDB::class_exists("HtmlView")) {
		return;
	}
	::Node *root = SceneTree::get_singleton()->get_root();
	REQUIRE(root != nullptr);
	DeviceFixture f;
	Array open;
	open.push_back((int64_t)1);
	open.push_back("target");
	open.push_back("/root/Menu");
	// Not paired: the message is dropped, no node is made in the game.
	GameDevTools::capture("cdp_open", open);
	MessageQueue::get_singleton()->flush();
	CHECK(root->get_node_or_null(NodePath("HtmlUIDevTools")) == nullptr);

	const String token = DevToolsPairing::new_token();
	HtmlUICdp::remember_device_token(token);
	DevToolsPairing::get_singleton().set_token(token, DevToolsPairing::SOURCE_PACK);
	f.connect();
	REQUIRE(f.w.cdp->is_game_paired(f.w.session));
	GameDevTools::capture("cdp_open", open);
	f.w.to_editor.clear();
	Array second;
	second.push_back((int64_t)2);
	second.push_back("target");
	second.push_back("/root/Menu");
	GameDevTools::capture("cdp_open", second);
	// The second client is let go at once.
	REQUIRE(f.w.to_editor.size() == 1);
	CHECK(f.w.to_editor[0] == "cdp_out");
	REQUIRE(f.w.last_out.size() == 1);
	const Array piece = f.w.last_out[0];
	CHECK(int64_t(piece[0]) == 2);
	CHECK(int(piece[2]) == GamePage::OUT_CLOSE);

	// Asking to pair again lets the first one go too.
	f.w.to_editor.clear();
	GameDevTools::capture("cdp_hello", Array());
	bool dropped = false;
	for (const Variant &v : f.w.last_out) {
		const Array p = v;
		dropped = dropped || (int64_t(p[0]) == 1 && int(p[2]) == GamePage::OUT_CLOSE);
	}
	CHECK(dropped);

	DevToolsPairing::get_singleton().set_token(String(), DevToolsPairing::SOURCE_NONE);
	MessageQueue::get_singleton()->flush();
	if (::Node *node = root->get_node_or_null(NodePath("HtmlUIDevTools"))) {
		root->remove_child(node);
		memdelete(node);
	}
}

} // namespace TestHtmlUIDevtoolsPairing

#endif // TOOLS_ENABLED
