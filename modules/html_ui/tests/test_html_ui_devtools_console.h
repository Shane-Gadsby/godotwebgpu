/**************************************************************************/
/*  test_html_ui_devtools_console.h                                       */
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

// The DevTools server is editor code (editor/cdp/, built only in editor builds).
#ifdef TOOLS_ENABLED

#include "core/config/engine.h"
#include "core/io/json.h"
#include "core/object/script_language.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/editor/cdp/cdp_domains.h"
#include "modules/html_ui/editor/cdp/cdp_evaluate.h"
#include "modules/html_ui/editor/cdp/cdp_output.h"
#include "modules/html_ui/editor/cdp/cdp_snippet.h"
#include "modules/html_ui/tests/test_html_ui_cdp_domains.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 669: the console of a running game reads live values. Runtime.evaluate runs an expression with the game's names in scope, the result
// is a remote object the frontend opens with Runtime.getProperties, and what the game prints is told to the client (editor/cdp/cdp_evaluate.cpp
// and cdp_output.cpp), through the command table and, for the output, through a session on the wire.

namespace TestHtmlUIDevtoolsConsole {

using namespace HtmlUI;

struct ScriptingOn {
	bool was_enabled = ScriptServer::is_scripting_enabled();
	ScriptingOn() {
		GDScriptLanguage::get_singleton()->init();
		ScriptServer::set_scripting_enabled(true);
	}
	~ScriptingOn() {
		ScriptServer::set_scripting_enabled(was_enabled);
		GDScriptLanguage::get_singleton()->finish();
	}
};

static Ref<GDScript> make_model_script() {
	static int made = 0;
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(
			"class_name ConsoleTestHero\n"
			"extends RefCounted\n"
			"var gold := 120\n"
			"var items := [{\"name\": \"Lantern\", \"price\": 40}]\n"
			"var position := Vector2(3, 4)\n"
			"var label := \"Hero\"\n"
			"signal finished(n)\n"
			"func add_gold(n: int) -> int:\n"
			"\tgold += n\n"
			"\treturn gold\n"
			"func finish(n) -> void:\n"
			"\tfinished.emit(n)\n");
	script->set_path(vformat("res://console_test_hero_%d.gd", ++made));
	REQUIRE(script->reload() == OK);
	return script;
}

// A fixture whose page is a game's: expressions run, with a model that has a script.
struct GameFixture {
	ScriptingOn scripting;
	Ref<GDScript> script = make_model_script();
	Ref<RefCounted> model;
	TestHtmlUICdpDomains::Fixture f;

	explicit GameFixture(const String &p_html = "<body><p id='gold' class='stat'>120</p><p class='stat'>second</p></body>") :
			f(p_html) {
		f.page.runs_expressions = true;
		f.page.path = "res://console_test.html";
		model.instantiate();
		model->set_script(script);
		f.page.view->set_model(model);
		cdp_register_console(f.methods);
	}
	Dictionary params(const String &p_expression, bool p_preview_only = false, const String &p_group = String(), bool p_generate_preview = false) {
		Dictionary d;
		d["expression"] = p_expression;
		if (p_preview_only) {
			d["throwOnSideEffect"] = true;
			d["timeout"] = 500;
		}
		if (!p_group.is_empty()) {
			d["objectGroup"] = p_group;
		}
		d["generatePreview"] = p_generate_preview;
		return d;
	}
	CdpResponse eval(const String &p_expression, bool p_preview_only = false, const String &p_group = String(), bool p_generate_preview = false) {
		return f.call("Runtime.evaluate", params(p_expression, p_preview_only, p_group, p_generate_preview));
	}
	// The result object of an evaluation that worked.
	Dictionary value(const String &p_expression) {
		CdpResponse r = eval(p_expression);
		REQUIRE_FALSE(r.is_error());
		const String why = p_expression + " -> " + String(Dictionary(r.result["result"]).get("description", ""));
		REQUIRE_MESSAGE(!r.result.has("exceptionDetails"), why);
		return r.result["result"];
	}
	// The description of the error an evaluation threw, or empty.
	String thrown(const String &p_expression, bool p_preview_only = false) {
		CdpResponse r = eval(p_expression, p_preview_only);
		if (!r.result.has("exceptionDetails")) {
			return String();
		}
		return Dictionary(r.result["result"])["description"];
	}
	// What the frontend sends to edit a value of an opened object (recorded from Chrome 159), and its answer's error, or empty.
	String edit(const String &p_object_id, const String &p_name, const Variant &p_value, bool p_by_object = false) {
		Dictionary name;
		name["value"] = p_name;
		Dictionary value;
		if (p_by_object) {
			value["objectId"] = p_value;
		} else {
			value["value"] = p_value;
		}
		Array args;
		args.push_back(name);
		args.push_back(value);
		Dictionary d;
		d["objectId"] = p_object_id;
		d["functionDeclaration"] = "function(a, b) { this[a] = b; }";
		d["arguments"] = args;
		d["silent"] = true;
		CdpResponse r = f.call("Runtime.callFunctionOn", d);
		REQUIRE_FALSE(r.is_error());
		if (!r.result.has("exceptionDetails")) {
			return String();
		}
		return Dictionary(r.result["result"])["description"];
	}
	CdpResponse props(const String &p_object_id, const Dictionary &p_extra = Dictionary()) {
		Dictionary d = p_extra.duplicate();
		d["objectId"] = p_object_id;
		return f.call("Runtime.getProperties", d);
	}
	static Dictionary row(const Array &p_rows, const String &p_name) {
		for (const Variant &v : p_rows) {
			if (String(Dictionary(v)["name"]) == p_name) {
				return v;
			}
		}
		return Dictionary();
	}
};

TEST_CASE("[HtmlUI][DevTools][Console] an expression reads the game's values with the names of the console in scope") {
	GameFixture g;
	CHECK(double(g.value("model.gold * 2")["value"]) == 240.0);
	CHECK(String(g.value("model.items[0].name")["value"]) == "Lantern");
	CHECK(String(g.value("model.label + '!'")["value"]) == "Hero!");
	CHECK(String(g.value("view.get_element_by_id('gold').text_content")["value"]) == "120");
	CHECK(String(g.value("Engine.get_frames_drawn() >= 0")["type"]) == "boolean"); // an engine singleton by its name
	CHECK(String(g.value("Engine.get_version_info()['major'] >= 4")["type"]) == "boolean");
	// $('selector') and $$('selector') inside a longer expression, and the last result.
	CHECK(String(g.value("$('#gold').text_content + '?'")["value"]) == "120?");
	CHECK(int(g.value("$$('.stat').size()")["value"]) == 2);
	g.value("model.gold + 1");
	CHECK(int(g.value("$_ + 1")["value"]) == 122);
	// A name that is not there, a typo and a sentence that is not an expression are the console's red answers.
	CHECK(g.thrown("nosuchname + 1").begins_with("ReferenceError: nosuchname is not defined"));
	CHECK(g.thrown("model.gold +").begins_with("SyntaxError"));
	CHECK(g.thrown("model.nope").begins_with("Error: Invalid named index 'nope'"));
	CHECK(g.thrown("Engine.nothing()").begins_with("Error"));
}

TEST_CASE("[HtmlUI][DevTools][Console] the UI screen's page runs no expressions; the five queries still answer") {
	GameFixture g;
	g.f.page.runs_expressions = false;
	CHECK(g.thrown("model.gold * 2").contains("runs no expressions"));
	CdpResponse q = g.eval("$$('.stat')");
	CHECK(String(Dictionary(q.result["result"])["description"]) == "NodeList(2)");
}

TEST_CASE("[HtmlUI][DevTools][Console] the frontend's preview while typing (throwOnSideEffect) cannot change the game") {
	GameFixture g;
	// A script's method changes the model: the preview refuses it, and the value is still what it was.
	CHECK(g.thrown("model.add_gold(5)", true).begins_with("EvalError: Possible side-effect"));
	CHECK(int(g.model->get("gold")) == 120);
	// An engine method that changes something is refused by Expression itself; a printing function by the console.
	CHECK(g.thrown("view.set_name('x')", true).begins_with("EvalError"));
	CHECK(g.thrown("print('x')", true).begins_with("EvalError"));
	CHECK(g.thrown("push_error('x')", true).begins_with("EvalError"));
	CHECK(String(g.f.page.view->get_name()) != "x");
	// What reads is shown, in the same mode.
	CHECK(g.thrown("model.gold * 2", true).is_empty());
	CHECK(g.thrown("model.items[0].price + 1", true).is_empty());
	CHECK(g.thrown("'print' + ' is only a word'", true).is_empty());
	// Pressing Enter runs it: the same call, no throwOnSideEffect.
	CHECK(int(g.value("model.add_gold(5)")["value"]) == 125);
	CHECK(int(g.model->get("gold")) == 125);
	// A preview does not set $_.
	g.value("model.gold");
	g.eval("model.gold * 3", true);
	CHECK(int(g.value("$_")["value"]) == 125);
}

TEST_CASE("[HtmlUI][DevTools][Console] an object is a remote object with a preview, and opens to its script variables first") {
	GameFixture g;
	CdpResponse r = g.eval("model", false, "console", true);
	REQUIRE_FALSE(r.is_error());
	Dictionary o = r.result["result"];
	CHECK(String(o["type"]) == "object");
	CHECK(String(o["className"]) == "ConsoleTestHero"); // the script's class name, not RefCounted
	CHECK(String(o["description"]) == "ConsoleTestHero");
	REQUIRE(o.has("objectId"));
	Dictionary preview = o["preview"];
	Array shown = preview["properties"];
	REQUIRE(shown.size() == 4);
	CHECK(String(Dictionary(shown[0])["name"]) == "gold");
	CHECK(String(Dictionary(shown[0])["value"]) == "120");
	CHECK(String(Dictionary(shown[1])["value"]) == "Array(1)");
	CHECK(String(Dictionary(shown[2])["value"]) == "Vector2(3, 4)");
	// The frontend asks for the accessors first, then for the object's own properties: the first has no rows, or each row would show twice.
	Dictionary accessors;
	accessors["accessorPropertiesOnly"] = true;
	accessors["ownProperties"] = false;
	CdpResponse acc = g.props(o["objectId"], accessors);
	REQUIRE_FALSE(acc.is_error());
	CHECK(Array(acc.result["result"]).is_empty());
	Dictionary own;
	own["ownProperties"] = true;
	own["generatePreview"] = true;
	CdpResponse p = g.props(o["objectId"], own);
	REQUIRE_FALSE(p.is_error());
	Array rows = p.result["result"];
	CHECK(String(Dictionary(rows[0])["name"]) == "gold");
	CHECK(String(Dictionary(rows[1])["name"]) == "items");
	CHECK(String(Dictionary(rows[2])["name"]) == "position");
	CHECK(String(Dictionary(rows[3])["name"]) == "label");
	Dictionary gold = GameFixture::row(rows, "gold");
	CHECK(double(Dictionary(gold["value"])["value"]) == 120.0);
	CHECK(bool(gold["writable"]));
	CHECK(GameFixture::row(rows, "add_gold").has("value")); // the script's method, a function
	CHECK(String(Dictionary(Dictionary(GameFixture::row(rows, "add_gold"))["value"])["type"]) == "function");
	CHECK(String(Dictionary(Dictionary(GameFixture::row(rows, "add_gold"))["value"])["description"]).begins_with("function add_gold(n)")); // the form the frontend shows as a function
	Array internal = p.result["internalProperties"];
	bool script_seen = false;
	for (const Variant &v : internal) {
		if (String(Dictionary(v)["name"]) == "[[script]]") {
			script_seen = String(Dictionary(Dictionary(v)["value"])["value"]) == g.script->get_path();
		}
	}
	CHECK(script_seen);
	// An Array opens to its entries and its length; a Dictionary to its keys; a Vector2 to its components.
	Dictionary items = Dictionary(GameFixture::row(rows, "items")["value"]);
	CHECK(String(items["subtype"]) == "array");
	CHECK(String(items["description"]) == "Array(1)");
	CdpResponse ir = g.props(items["objectId"]);
	Array item_rows = ir.result["result"];
	REQUIRE(item_rows.size() == 2);
	CHECK(String(Dictionary(item_rows[0])["name"]) == "0");
	CHECK(String(Dictionary(item_rows[1])["name"]) == "length");
	Dictionary non_indexed;
	non_indexed["nonIndexedPropertiesOnly"] = true;
	CHECK(Array(g.props(items["objectId"], non_indexed).result["result"]).size() == 1); // what completion asks for: no 0, 1, 2...
	Dictionary first = Dictionary(Dictionary(item_rows[0])["value"]);
	CHECK(String(first["description"]) == "Dictionary(2)");
	Array entries = g.props(first["objectId"]).result["result"];
	CHECK(String(Dictionary(GameFixture::row(entries, "name")["value"])["value"]) == "Lantern");
	Dictionary position = Dictionary(GameFixture::row(rows, "position")["value"]);
	CHECK(String(position["description"]) == "Vector2(3, 4)");
	Array comps = g.props(position["objectId"]).result["result"];
	CHECK(double(Dictionary(GameFixture::row(comps, "x")["value"])["value"]) == 3.0);
	CHECK(double(Dictionary(GameFixture::row(comps, "y")["value"])["value"]) == 4.0);
}

TEST_CASE("[HtmlUI][DevTools][Console] an element is the element, and a held object is let go by id and by group") {
	GameFixture g;
	Dictionary el = g.value("$('#gold')");
	CHECK(String(el["subtype"]) == "node");
	CHECK(String(el["objectId"]).begins_with("node:"));
	// An element that an expression answers is the same kind of object, a link into the Elements panel.
	Dictionary by_call = g.value("view.get_element_by_id('gold')");
	CHECK(String(by_call["subtype"]) == "node");
	CHECK(String(by_call["objectId"]).begins_with("node:"));
	// Objects made for a group go together; one id goes alone; a released id is no object.
	Dictionary a = g.eval("model", false, "completion").result["result"];
	Dictionary b = g.eval("model.items", false, "completion").result["result"];
	Dictionary c = g.eval("model", false, "console").result["result"];
	CHECK_FALSE(g.props(a["objectId"]).is_error());
	Dictionary release;
	release["objectGroup"] = "completion";
	REQUIRE_FALSE(g.f.call("Runtime.releaseObjectGroup", release).is_error());
	CHECK(g.props(a["objectId"]).is_error());
	CHECK(g.props(b["objectId"]).is_error());
	CHECK_FALSE(g.props(c["objectId"]).is_error());
	Dictionary one;
	one["objectId"] = c["objectId"];
	g.f.call("Runtime.releaseObject", one);
	CHECK(g.props(c["objectId"]).is_error());
	// What a client holds is bounded to exactly MAX_HELD: the one after that costs the oldest, and only the oldest. (Reading an object's
	// properties holds its values too, so the objects are only read at the end.)
	Dictionary first = g.value("model");
	Dictionary second = g.value("model");
	for (int i = 2; i < CdpEvalState::MAX_HELD; i++) {
		g.value("model");
	}
	g.value("model"); // MAX_HELD + 1
	CHECK(g.props(first["objectId"]).is_error());
	CHECK_FALSE(g.props(second["objectId"]).is_error());
}

TEST_CASE("[HtmlUI][DevTools][Console] an object that is freed says so, and does not crash") {
	GameFixture g;
	::Node *node = memnew(::Node);
	node->set_name("Temp");
	g.f.page.view->add_child(node);
	Dictionary o = g.value("view.get_child(0)");
	REQUIRE(o.has("objectId"));
	CHECK(String(o["description"]).contains("Temp"));
	memdelete(node);
	CdpResponse p = g.props(o["objectId"]);
	REQUIRE_FALSE(p.is_error());
	CHECK(Array(p.result["result"]).is_empty());
	CHECK(String(Dictionary(Array(p.result["internalProperties"])[0])["name"]) == "[[state]]");
	CHECK(String(Dictionary(Dictionary(Array(p.result["internalProperties"])[0])["value"])["value"]) == "freed");
	// A freed object that is a value of an expression is told as one.
	g.f.page.view->set_model(Variant());
	CHECK(g.thrown("model.gold").begins_with("Error"));
}

TEST_CASE("[HtmlUI][DevTools][Console] the console's global object lists the names in scope, and the prompt's other probes answer") {
	GameFixture g;
	CdpResponse names = g.f.call("Runtime.globalLexicalScopeNames");
	REQUIRE_FALSE(names.is_error());
	const Array list = names.result["names"];
	CHECK(list.has("model"));
	CHECK(list.has("view"));
	CHECK(list.has("tree"));
	CHECK(list.has("Engine"));
	// `globalThis` is the object the frontend lists for completion of a name.
	Dictionary global = g.eval("globalThis", false, "completion").result["result"];
	REQUIRE(global.has("objectId"));
	Dictionary non_indexed;
	non_indexed["nonIndexedPropertiesOnly"] = true;
	Array rows = g.props(global["objectId"], non_indexed).result["result"];
	CHECK_FALSE(GameFixture::row(rows, "model").is_empty());
	CHECK_FALSE(GameFixture::row(rows, "view").is_empty());
	CHECK_FALSE(GameFixture::row(rows, "Engine").is_empty());
	// The prompt checks that what was typed is complete before it runs it: a line that stops short is not (task 670: it adds a line), a whole one is.
	CdpResponse compiled = g.f.call("Runtime.compileScript", g.params("model.gold +"));
	REQUIRE_FALSE(compiled.is_error());
	CHECK(compiled.result.has("exceptionDetails"));
	CHECK_FALSE(g.f.call("Runtime.compileScript", g.params("model.gold + 1")).result.has("exceptionDetails"));
	// The edit of a value is the one function the frontend sends; without its arguments it is an error in the console, and nothing changes.
	Dictionary edit;
	edit["objectId"] = g.value("model")["objectId"];
	edit["functionDeclaration"] = "function(a, b) { this[a] = b; }";
	CdpResponse call = g.f.call("Runtime.callFunctionOn", edit);
	CHECK(call.result.has("exceptionDetails"));
	CHECK(JSON::stringify(call.result).contains("two arguments"));
	CHECK(int(g.model->get("gold")) == 120);
}

TEST_CASE("[HtmlUI][DevTools][Console] $0 to $4 are the elements selected in Elements, the latest first") {
	GameFixture g;
	cdp_register_dom(g.f.methods);
	const NodeId gold = g.f.by_id("gold");
	Dictionary pick;
	pick["nodeId"] = g.f.page.node_to_id(gold);
	REQUIRE_FALSE(g.f.call("DOM.setInspectedNode", pick).is_error()); // What the Elements panel sends when an element is selected.
	CHECK(String(g.value("$0.get_id()")["value"]) == "gold");
	CHECK(String(g.value("$1")["subtype"]) == "null");
	// The Elements panel selects the second paragraph: the first is $1 now.
	Dom &dom = g.f.page.view->get_dom();
	NodeId second = INVALID_NODE;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && String(dom.get(n).tag) == "p" && n != gold) {
			second = n;
		}
	}
	REQUIRE(second != INVALID_NODE);
	pick["nodeId"] = g.f.page.node_to_id(second);
	REQUIRE_FALSE(g.f.call("DOM.setInspectedNode", pick).is_error());
	CHECK(String(g.value("$0.text_content")["value"]) == "second");
	CHECK(String(g.value("$1.get_id()")["value"]) == "gold");
}

// ---------------------------------------------------------------------------------------------------------------------
// The game's output

struct Wire {
	Vector<Dictionary> messages;
	static void out(void *p_user, uint32_t p_connection, const String &p_text) {
		Variant v = JSON::parse_string(p_text);
		if (v.get_type() == Variant::DICTIONARY) {
			static_cast<Wire *>(p_user)->messages.push_back(v);
		}
	}
	Vector<Dictionary> events(const String &p_method) const {
		Vector<Dictionary> found;
		for (const Dictionary &m : messages) {
			if (String(m.get("method", "")) == p_method) {
				found.push_back(m);
			}
		}
		return found;
	}
};

struct OutputFixture {
	TestHtmlUICdpDomains::StubPage page;
	CdpOutputLog log;
	CdpServer server;
	Wire wire;
	int next_id = 1;

	OutputFixture() {
		page.output_log = &log;
		server.start_remote(&page, "target", &Wire::out, &wire);
		server.open_remote_session(7);
	}
	void send(const String &p_method) {
		server.receive_remote(7, vformat("{\"id\":%d,\"method\":\"%s\",\"params\":{}}", next_id++, p_method));
	}
	void deliver() {
		server.for_each_session([](CdpSession *p_session) { cdp_output_deliver(*p_session); });
	}
};

TEST_CASE("[HtmlUI][DevTools][Console] what the game prints is a console message with its script and line; what came before is replayed") {
	OutputFixture o;
	o.log.add(CdpOutputLog::LEVEL_LOG, "before the client", "_ready", "res://game.gd", 12);
	o.send("Runtime.enable");
	o.deliver();
	Vector<Dictionary> calls = o.wire.events("Runtime.consoleAPICalled");
	REQUIRE(calls.size() == 1);
	Dictionary params = calls[0]["params"];
	CHECK(String(params["type"]) == "log");
	Array args = params["args"];
	// The first argument is the frontend's format string and the text is a value, so a % in what the game wrote is shown as written.
	CHECK(String(Dictionary(args[0])["value"]) == "%s");
	CHECK(String(Dictionary(args[1])["value"]) == "before the client");
	Dictionary frame = Array(Dictionary(params["stackTrace"])["callFrames"])[0];
	CHECK(int(frame["lineNumber"]) == 11); // zero based
	CHECK(String(frame["url"]).ends_with("game.gd"));
	// Then what is added, in order, warnings and errors with their own type, and an error of the engine's own source with no link.
	o.log.add(CdpOutputLog::LEVEL_WARNING, "careful 100%d %c", "", "", 0);
	o.log.add(CdpOutputLog::LEVEL_ERROR, "broken", "f", "res://game.gd", 30);
	o.deliver();
	calls = o.wire.events("Runtime.consoleAPICalled");
	REQUIRE(calls.size() == 3);
	CHECK(String(Dictionary(calls[1]["params"])["type"]) == "warning");
	CHECK(String(Dictionary(Array(Dictionary(calls[1]["params"])["args"])[1])["value"]) == "careful 100%d %c");
	CHECK_FALSE(Dictionary(calls[1]["params"]).has("stackTrace"));
	CHECK(String(Dictionary(calls[2]["params"])["type"]) == "error");
	// Nothing is told twice.
	o.deliver();
	CHECK(o.wire.events("Runtime.consoleAPICalled").size() == 3);
}

TEST_CASE("[HtmlUI][DevTools][Console] a game that prints in a flood tells a client a few a frame and says what it dropped") {
	OutputFixture o;
	o.send("Runtime.enable");
	o.deliver();
	for (int i = 0; i < 500; i++) {
		o.log.add(CdpOutputLog::LEVEL_LOG, vformat("line %d", i), "", "", 0);
	}
	o.deliver();
	Vector<Dictionary> calls = o.wire.events("Runtime.consoleAPICalled");
	// A frame's worth, and one message with the count of the rest.
	REQUIRE(calls.size() == CdpOutputState::PER_FRAME + 1);
	CHECK(String(Dictionary(Array(Dictionary(calls[0]["params"])["args"])[1])["value"]) == "line 0");
	const Array notice = Dictionary(calls[calls.size() - 1]["params"])["args"];
	CHECK(String(Dictionary(notice[0])["value"]).begins_with("460 messages of the game were not shown"));
	// What was not told is gone, not kept for later: the next frame has nothing new to say.
	o.deliver();
	CHECK(o.wire.events("Runtime.consoleAPICalled").size() == CdpOutputState::PER_FRAME + 1);
	// A second flood is cut the same way, and brings no second notice within the second.
	for (int i = 0; i < 500; i++) {
		o.log.add(CdpOutputLog::LEVEL_LOG, vformat("again %d", i), "", "", 0);
	}
	o.deliver();
	CHECK(o.wire.events("Runtime.consoleAPICalled").size() == 2 * CdpOutputState::PER_FRAME + 1);
	// A client over its budget for the second is dropped from, not buffered.
	o.server.for_each_session([](CdpSession *p_session) { p_session->get_console_state().output.budget = -1000; });
	const int before = o.wire.events("Runtime.consoleAPICalled").size();
	o.log.add(CdpOutputLog::LEVEL_LOG, "over budget", "", "", 0);
	o.deliver();
	CHECK(o.wire.events("Runtime.consoleAPICalled").size() == before);
}

TEST_CASE("[HtmlUI][DevTools][Console] the list keeps the last entries and is safe to add to from another thread") {
	CdpOutputLog log;
	for (int i = 0; i < CdpOutputLog::MAX_ENTRIES + 20; i++) {
		log.add(CdpOutputLog::LEVEL_LOG, itos(i), "", "", 0);
	}
	Vector<CdpOutputLog::Entry> kept;
	log.get_since(0, kept);
	CHECK(kept.size() == CdpOutputLog::MAX_ENTRIES);
	CHECK(kept[0].text == "20");
	CHECK(kept[kept.size() - 1].serial == (uint64_t)CdpOutputLog::MAX_ENTRIES + 20);
	log.add(CdpOutputLog::LEVEL_LOG, String("x").repeat(CdpOutputLog::MAX_TEXT + 100), "", "", 0);
	Vector<CdpOutputLog::Entry> last;
	log.get_since(log.get_next_serial() - 1, last);
	REQUIRE(last.size() == 1);
	CHECK(last[0].text.length() <= CdpOutputLog::MAX_TEXT + 1);
}

// ---------------------------------------------------------------------------------------------------------------------
// Task 670: statements, console variables, editing in place, completion of methods, an input that waits

TEST_CASE("[HtmlUI][DevTools][Console] statements change the game, and the page shows it") {
	GameFixture g("<body><b id='b'>{{ gold }}</b></body>");
	g.f.page.view->update_now();
	REQUIRE(String(g.f.page.view->get_element_by_id("b")->get_text_content()) == "120");
	// An assignment is not an Expression: it runs as a statement, and the answer is the value assigned, as in a browser.
	Dictionary assigned = g.value("model.gold = 500");
	CHECK(double(assigned["value"]) == 500.0);
	CHECK(int(g.model->get("gold")) == 500);
	g.f.page.view->update_now();
	CHECK(String(g.f.page.view->get_element_by_id("b")->get_text_content()) == "500"); // notify_changed() was called for the author
	// A compound assignment, a loop over the game's own list, the last line as the value.
	CHECK(double(g.value("model.gold += 5")["value"]) == 505.0);
	CHECK(double(g.value("var t = 0\nfor i in model.items:\n\tt += i.price\nt")["value"]) == 40.0);
	// A block typed with spaces (as in a browser's console) runs as well as one with tabs.
	CHECK(double(g.value("var u = 0\nfor i in model.items:\n    u += i.price\nu")["value"]) == 40.0);
	// A statement with no value is "undefined"; a call that returns is its value.
	CHECK(String(g.value("var q = 1")["type"]) == "undefined");
	CHECK(double(g.value("model.add_gold(5)")["value"]) == 510.0);
	// $_ is the value of the last line that had one, and the shorthands work in a statement too.
	g.value("model.gold = 7");
	CHECK(int(g.value("$_ + 1")["value"]) == 8);
	CHECK(String(g.value("var s = $('#b')\ns.get_id()")["value"]) == "b");
	CHECK(double(g.value("var all = $$('b')\nall.size()")["value"]) == 1.0);
	// A string that holds a $ or a # is left alone.
	CHECK(String(g.value("var u = \"$0 # not a comment\"\nu")["value"]) == "$0 # not a comment");
}

TEST_CASE("[HtmlUI][DevTools][Console] Expression ignores what follows its first expression, so the console looks for it") {
	// One expression: left to Expression, which keeps the preview and the live expressions.
	for (const char *text : { "model.gold * 2", "model.items[0].name", "$('#x').text_content + '!'", "$$('.a').size()", "$0", "$_ + 1", "x if y else z", "not a", "a in b", "a as int", "Vector2(1, 2) * 2",
				 "'a' + \"b\"", "{'a': 1}", "[1, 2, 3].size()", "-1", "1.5 + 2e3", "a is Node", "a.b.c(1, 2).d", "foo (1)", "model.gold # a comment", "a and b or c" }) {
		CHECK_MESSAGE(!cdp_snippet_is_statements(text), text);
	}
	// More than one: statements. Expression would read `a` of `a b`.
	for (const char *text : { "a b", "a.b c", "var x = 3", "for i in 3:", "await model.done", "a\nb", "if x: y", "'a' 'b'", "a 'b'", "5 6", "a {1}", "return 1", "pass", "model.gold 5", "(a) b", "[1] x" }) {
		CHECK_MESSAGE(cdp_snippet_is_statements(text), text);
	}
}

TEST_CASE("[HtmlUI][DevTools][Console] a variable made in the console stays for the next inputs, in expressions and in statements") {
	GameFixture g;
	g.value("var x = 3");
	CHECK(double(g.value("x * 2")["value"]) == 6.0); // an expression reads it
	g.value("x = x + 1");
	CHECK(double(g.value("x")["value"]) == 4.0); // and a statement changes it
	g.value("var list: Array = [1, 2]\nlist.append(3)");
	CHECK(double(g.value("list.size()")["value"]) == 3.0);
	g.value("var x = 10"); // declared again: it is assigned
	CHECK(double(g.value("x")["value"]) == 10.0);
	CHECK(g.thrown("y").begins_with("ReferenceError: y is not defined"));
	// The names a client completes include the variable.
	bool listed = false;
	for (const Variant &n : Array(g.f.call("Runtime.globalLexicalScopeNames").result["names"])) {
		listed = listed || String(n) == "x";
	}
	CHECK(listed);
	// Each client has its own variables.
	CHECK(g.f.session->get_console_state().eval.vars.has("x"));
	// A preview never makes one, and never runs a statement.
	CHECK(g.thrown("var z = 5", true).begins_with("SyntaxError"));
	CHECK(g.thrown("model.gold = 99", true).begins_with("SyntaxError"));
	CHECK(int(g.model->get("gold")) == 120);
	CHECK(g.thrown("z").begins_with("ReferenceError"));
	// The count is bounded.
	for (int i = 0; i < CdpEvalState::MAX_VARS + 5; i++) {
		g.eval(vformat("var v%d = 1", i));
	}
	CHECK(g.f.session->get_console_state().eval.vars.size() <= CdpEvalState::MAX_VARS);
}

TEST_CASE("[HtmlUI][DevTools][Console] a statement that does not compile or fails is the console's red answer, with its line") {
	GameFixture g;
	CdpResponse r = g.eval("var a = 1\nvar b = nosuch + 1");
	REQUIRE(r.result.has("exceptionDetails"));
	const String text = Dictionary(r.result["result"])["description"];
	CHECK(text.begins_with("SyntaxError:"));
	CHECK(text.contains("(line 2)"));
	CHECK(int(Dictionary(r.result["exceptionDetails"])["lineNumber"]) == 1); // zero based
	// A line that stops in the middle is still an error when it is run.
	CHECK(g.thrown("model.gold +").begins_with("SyntaxError"));
	CHECK(g.thrown("model.gold = ").begins_with("SyntaxError"));
	// A run-time error: its text, and the game goes on.
	CHECK(g.thrown("model.gold = 5\nmodel.no_such_method()").begins_with("Error"));
	CHECK(int(g.model->get("gold")) == 5); // what ran before the error stays done
	CHECK(double(g.value("model.gold")["value"]) == 5.0);
	// A value the property cannot take.
	CHECK(g.thrown("model.gold = Vector2(1, 1)").begins_with("Error"));
	CHECK(int(g.model->get("gold")) == 5);
}

TEST_CASE("[HtmlUI][DevTools][Console] the prompt adds a line for an input that is cut short, and runs the rest") {
	GameFixture g;
	const auto incomplete = [&](const String &p_text) {
		Dictionary d;
		d["expression"] = p_text;
		CdpResponse r = g.f.call("Runtime.compileScript", d);
		REQUIRE_FALSE(r.is_error());
		if (!r.result.has("exceptionDetails")) {
			return false;
		}
		return String(Dictionary(Dictionary(r.result["exceptionDetails"])["exception"])["description"]).begins_with("SyntaxError: Unexpected end of input");
	};
	CHECK(incomplete("model.gold +"));
	CHECK(incomplete("for i in 3:"));
	CHECK(incomplete("if model.gold > 5:\n\tmodel.gold = 1\nelse:"));
	CHECK(incomplete("foo("));
	CHECK(incomplete("var a = [1,\n2,"));
	CHECK(incomplete("var s = \"\"\"abc"));
	CHECK(incomplete("model.gold = "));
	CHECK(incomplete("model."));
	CHECK(incomplete("a and"));
	CHECK_FALSE(incomplete("model.gold * 2"));
	CHECK_FALSE(incomplete("model.gold = 5"));
	CHECK_FALSE(incomplete("for i in 3:\n\tmodel.gold += 1"));
	CHECK_FALSE(incomplete("print(\"(\")")); // a bracket in a string is not an open bracket
	CHECK_FALSE(incomplete("model.gold # a comment ending in an operator +"));
	CHECK_FALSE(incomplete("var s = \"a:\""));
	CHECK_FALSE(incomplete(""));
	CHECK_FALSE(incomplete("nosuchname)")); // wrong, not cut short: it is run, and the red answer says so
	// The UI screen's page runs nothing, so it never asks for a line.
	g.f.page.runs_expressions = false;
	CHECK_FALSE(incomplete("model.gold +"));
}

TEST_CASE("[HtmlUI][DevTools][Console] a value edited in an opened object is written to the game, converted to its type") {
	GameFixture g;
	Dictionary hero = g.value("model");
	const String id = hero["objectId"];
	Dictionary own;
	own["ownProperties"] = true;
	Array rows = g.props(id, own).result["result"];
	// A number from the frontend is a float on the wire: the property is an int.
	CHECK(g.edit(id, "gold", 250.0).is_empty());
	CHECK(g.model->get("gold").get_type() == Variant::INT);
	CHECK(int(g.model->get("gold")) == 250);
	CHECK(g.edit(id, "gold", 5.5).contains("whole number"));
	CHECK(int(g.model->get("gold")) == 250);
	CHECK(g.edit(id, "gold", "text").contains("cannot be used"));
	CHECK(g.edit(id, "label", "Zed").is_empty());
	CHECK(String(g.model->get("label")) == "Zed");
	CHECK(g.edit(id, "nothing_here", 1.0).contains("no property"));
	// The page was told: the property is read again.
	CHECK(double(Dictionary(GameFixture::row(Array(g.props(id, own).result["result"]), "gold")["value"])["value"]) == 250.0);
	// A part of a Vector2: the whole vector is written back to the object it belongs to.
	Dictionary position = Dictionary(GameFixture::row(rows, "position")["value"]);
	CHECK(g.edit(position["objectId"], "x", 9.0).is_empty());
	CHECK(Vector2(g.model->get("position")) == Vector2(9, 4));
	// A value that is an object of the console (typed, evaluated, then passed by its id).
	Dictionary typed = g.value("Vector2(1, 2)");
	CHECK(g.edit(id, "position", typed["objectId"], true).is_empty());
	CHECK(Vector2(g.model->get("position")) == Vector2(1, 2));
	// An entry of a Dictionary in an Array of the model, reached through the rows, keeps the type it had.
	Dictionary items = Dictionary(GameFixture::row(rows, "items")["value"]);
	Array item_rows = g.props(items["objectId"]).result["result"];
	Dictionary first = Dictionary(Dictionary(item_rows[0])["value"]);
	CHECK(g.edit(first["objectId"], "price", 99.0).is_empty());
	CHECK(double(Dictionary(Array(g.model->get("items"))[0])["price"]) == 99.0);
	CHECK(Dictionary(Array(g.model->get("items"))[0])["price"].get_type() == Variant::INT);
	CHECK(g.edit(first["objectId"], "extra", "new").is_empty()); // a key that is not there is added
	CHECK(String(Dictionary(Array(g.model->get("items"))[0])["extra"]) == "new");
	CHECK(g.edit(items["objectId"], "0", "replaced").is_empty());
	CHECK(String(Array(g.model->get("items"))[0]) == "replaced");
	CHECK(g.edit(items["objectId"], "7", "x").contains("not an index"));
	// A Vector2 inside a Dictionary is written back to the Dictionary.
	Dictionary with_vector;
	with_vector["at"] = Vector2(1, 1);
	Array list_of_one;
	list_of_one.push_back(with_vector);
	g.model->set("items", list_of_one);
	Dictionary again = g.eval("model", false, "again").result["result"];
	Array again_rows = g.props(again["objectId"], own).result["result"];
	Dictionary again_items = Dictionary(GameFixture::row(again_rows, "items")["value"]);
	Array entry_rows = g.props(again_items["objectId"]).result["result"];
	Dictionary entry = Dictionary(Dictionary(entry_rows[0])["value"]);
	Array parts = g.props(entry["objectId"]).result["result"];
	Dictionary at = Dictionary(GameFixture::row(parts, "at")["value"]);
	CHECK(g.edit(at["objectId"], "y", 8.0).is_empty());
	CHECK(Vector2(Dictionary(Array(g.model->get("items"))[0])["at"]) == Vector2(1, 8));
	// Only that one function is understood; anything else is JavaScript, and there is none.
	Dictionary other;
	other["objectId"] = id;
	other["functionDeclaration"] = "function() { return this.gold; }";
	CdpResponse o = g.f.call("Runtime.callFunctionOn", other);
	CHECK(o.result.has("exceptionDetails"));
	CHECK(String(Dictionary(o.result["result"])["description"]).contains("JavaScript"));
	// An id the client does not hold, and the UI screen.
	CHECK(g.edit("obj:99999", "gold", 1.0).contains("not held"));
	g.f.page.runs_expressions = false;
	CHECK(g.edit(id, "gold", 1.0).contains("no expressions"));
}

TEST_CASE("[HtmlUI][DevTools][Console] completion after a dot lists the methods too, and an opened object does not") {
	GameFixture g;
	Dictionary hero = g.eval("model", true, "completion").result["result"];
	REQUIRE(hero.has("objectId"));
	// What the frontend sends to complete: ownProperties false and nonIndexedPropertiesOnly.
	Dictionary complete;
	complete["ownProperties"] = false;
	complete["accessorPropertiesOnly"] = false;
	complete["nonIndexedPropertiesOnly"] = true;
	complete["generatePreview"] = false;
	Array rows = g.props(hero["objectId"], complete).result["result"];
	CHECK(GameFixture::row(rows, "gold").has("value")); // a variable
	CHECK(String(Dictionary(GameFixture::row(rows, "add_gold")["value"])["type"]) == "function"); // the script's method
	CHECK(GameFixture::row(rows, "get_class").has("value")); // the engine's, which are on every object
	CHECK_FALSE(GameFixture::row(rows, "_init").has("value")); // not the private ones
	// Opening the object is the other call: no engine methods there.
	Dictionary own;
	own["ownProperties"] = true;
	CHECK_FALSE(GameFixture::row(Array(g.props(hero["objectId"], own).result["result"]), "get_class").has("value"));
	CHECK_FALSE(GameFixture::row(Array(g.props(hero["objectId"]).result["result"]), "get_class").has("value"));
	// A page element, a Vector2, an Array, a Dictionary and the global object.
	Dictionary view = g.eval("view", true, "completion").result["result"];
	CHECK(GameFixture::row(Array(g.props(view["objectId"], complete).result["result"]), "get_element_by_id").has("value"));
	Dictionary vec = g.eval("model.position", true, "completion").result["result"];
	CHECK(GameFixture::row(Array(g.props(vec["objectId"], complete).result["result"]), "normalized").has("value"));
	CHECK(GameFixture::row(Array(g.props(vec["objectId"], complete).result["result"]), "x").has("value"));
	Dictionary list = g.eval("model.items", true, "completion").result["result"];
	CHECK(GameFixture::row(Array(g.props(list["objectId"], complete).result["result"]), "append").has("value"));
	Dictionary global = g.eval("globalThis", true, "completion").result["result"];
	Array global_rows = g.props(global["objectId"], complete).result["result"];
	CHECK(GameFixture::row(global_rows, "model").has("value"));
	CHECK(GameFixture::row(global_rows, "print").has("value")); // the engine's own functions
	CHECK(GameFixture::row(global_rows, "str").has("value"));
	// Completion is a preview: it evaluated the text without side effects.
	CHECK(g.thrown("model.add_gold(5)", true).begins_with("EvalError"));
}

TEST_CASE("[HtmlUI][DevTools][Console] a script error of an input is its answer and not a message of the game") {
	cdp_output_install();
	CdpOutputLog *log = cdp_output_game_log();
	REQUIRE(log != nullptr);
	{
		GameFixture g;
		const uint64_t start = log->get_next_serial();
		CHECK(g.thrown("model.gold = 5\nmodel.no_such_method()").begins_with("Error"));
		CHECK(log->get_next_serial() == start); // it is the answer, so it is not in the output as well
		// What the input printed is the game's output as always, and a push_error() of it is not a script error of the run.
		g.value("print('from the console')");
		CHECK(log->get_next_serial() > start);
	}
	cdp_output_uninstall();
}

TEST_CASE("[HtmlUI][DevTools][Console] an input that awaits a signal answers when it arrives, or gives up") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_model_script();
	Ref<RefCounted> model;
	model.instantiate();
	model->set_script(script);
	TestHtmlUICdpDomains::StubPage page;
	page.runs_expressions = true;
	page.view = memnew(HtmlView);
	page.view->set_size(Size2(100, 100));
	page.view->load_html_string("<body></body>", "res://x.html");
	page.view->set_model(model);
	Wire wire;
	CdpServer server;
	server.start_remote(&page, "target", &Wire::out, &wire);
	server.open_remote_session(7);
	const auto answer_of = [&](int p_id) {
		for (const Dictionary &m : wire.messages) {
			if (m.has("id") && int(m["id"]) == p_id) {
				return m;
			}
		}
		return Dictionary();
	};
	server.receive_remote(7, "{\"id\":11,\"method\":\"Runtime.evaluate\",\"params\":{\"expression\":\"var got = await model.finished\\ngot * 2\"}}");
	CHECK(answer_of(11).is_empty()); // nothing yet: the input waits, and the client may send others
	server.receive_remote(7, "{\"id\":12,\"method\":\"Runtime.evaluate\",\"params\":{\"expression\":\"model.gold\"}}");
	CHECK(double(Dictionary(Dictionary(answer_of(12)["result"])["result"])["value"]) == 120.0);
	model->call("finish", 21);
	REQUIRE_FALSE(answer_of(11).is_empty());
	CHECK(double(Dictionary(Dictionary(answer_of(11)["result"])["result"])["value"]) == 42.0);
	// And another that nobody answers: it gives up when its time is up, once a frame.
	server.for_each_session([](CdpSession *p_session) { p_session->get_console_state().eval.await_seconds = 0; });
	server.receive_remote(7, "{\"id\":13,\"method\":\"Runtime.evaluate\",\"params\":{\"expression\":\"await model.finished\"}}");
	CHECK(answer_of(13).is_empty());
	server.for_each_session([](CdpSession *p_session) { cdp_evaluate_tick(*p_session); });
	REQUIRE_FALSE(answer_of(13).is_empty());
	CHECK(String(Dictionary(Dictionary(answer_of(13)["result"])["result"])["description"]).contains("gave up"));
	// The signal arriving afterwards finds nobody waiting, and does not crash.
	model->call("finish", 1);
	server.close_remote_session(7);
	memdelete(page.view);
}

} // namespace TestHtmlUIDevtoolsConsole

#endif // TOOLS_ENABLED
