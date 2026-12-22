/**************************************************************************/
/*  test_html_ui_devtools_events.h                                        */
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
#include "core/object/script_language.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/editor/cdp/cdp_domains.h"
#include "modules/html_ui/tests/test_html_ui_cdp_domains.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Task 432: the handlers an element has and where they are, its data bindings and what each reads now, and why a click does or does not
// reach it (view/html_view_devtools.cpp), then the same through the DevTools command table (editor/cdp/cdp_events.cpp).

namespace TestHtmlUIDevtoolsEvents {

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

static Ref<GDScript> make_script(const String &p_path, const String &p_body) {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\n" + p_body);
	script->set_path(p_path);
	REQUIRE(script->reload() == OK);
	return script;
}

static HtmlView *make_view(const Ref<GDScript> &p_script, const String &p_html, const Variant &p_model = Variant()) {
	HtmlView *view = memnew(HtmlView);
	if (p_script.is_valid()) {
		view->set_script(p_script);
	}
	view->set_size(Size2(400, 300));
	view->set_model(p_model);
	view->load_html_string(p_html, "res://devtools_events.html");
	view->update_now();
	return view;
}

static NodeId by_id(HtmlView *p_view, const String &p_id) {
	Dom &dom = p_view->get_dom();
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type == NODE_ELEMENT && String(dom.get(n).id) == p_id) {
			return n;
		}
	}
	return INVALID_NODE;
}

struct Probe : public Object {
	void on(const Ref<HtmlEvent> &p_event) {}
};

static bool has_reason(const PointerReport &p_report, const String &p_text) {
	for (const String &s : p_report.reasons) {
		if (s.contains(p_text)) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[HtmlUI][DevTools][Events] an element's handlers: its on:* attributes with the method's place, and the listeners scripts added") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_script("res://devtools_events_a.gd", "var n = 0\nfunc ok(e):\n\tn += 1\nfunc other(e):\n\tn += 1\n");
	HtmlView *view = make_view(script, "<body>\n<button id='go' on:click='ok' on:keydown='nosuch(3)' on:action.ui_accept='other'>x</button>\n<i id='plain'>y</i></body>");
	Probe *probe = memnew(Probe);
	Ref<HtmlElement> go = view->get_element_by_id("go");
	go->add_event_listener("click", Callable(view, "other"), true);
	go->add_event_listener("pointerdown", callable_mp(probe, &Probe::on));
	const Vector<ListenerInfo> infos = view->get_listener_infos(by_id(view, "go"));
	REQUIRE(infos.size() == 5);
	// The attributes first, in the order they are written.
	CHECK(infos[0].kind == ListenerInfo::KIND_ATTRIBUTE);
	CHECK(infos[0].type == "click");
	CHECK(infos[0].method == "ok");
	CHECK(infos[0].found);
	CHECK(infos[0].file == "res://devtools_events_a.gd");
	CHECK(infos[0].line == 3);
	CHECK(infos[0].page_line == 2);
	CHECK(infos[0].enabled);
	CHECK(infos[1].type == "keydown");
	CHECK(infos[1].method == "nosuch");
	CHECK_FALSE(infos[1].found);
	CHECK(infos[2].kind == ListenerInfo::KIND_ACTION);
	CHECK(infos[2].type == "action");
	CHECK(infos[2].method == "other");
	CHECK(infos[2].line == 5);
	// Then the listeners a script added.
	CHECK(infos[3].kind == ListenerInfo::KIND_CALLABLE);
	CHECK(infos[3].type == "click");
	CHECK(infos[3].capture);
	CHECK(infos[3].file == "res://devtools_events_a.gd");
	CHECK(infos[3].line == 5);
	CHECK(infos[4].type == "pointerdown");
	CHECK(infos[4].target_class == "Object");
	CHECK(infos[4].file.is_empty());
	CHECK(view->get_listener_infos(by_id(view, "plain")).is_empty());
	view->set_script_handlers_enabled(false);
	CHECK_FALSE(view->get_listener_infos(by_id(view, "go"))[0].enabled);
	memdelete(probe);
	memdelete(view);
}

TEST_CASE("[HtmlUI][DevTools][Events] a listener whose object was freed is listed as freed") {
	HtmlView *view = make_view(Ref<GDScript>(), "<body><button id='go'>x</button></body>");
	Probe *probe = memnew(Probe);
	view->get_element_by_id("go")->add_event_listener("click", callable_mp(probe, &Probe::on));
	CHECK_FALSE(view->get_listener_infos(by_id(view, "go"))[0].freed);
	memdelete(probe);
	const Vector<ListenerInfo> infos = view->get_listener_infos(by_id(view, "go"));
	REQUIRE(infos.size() == 1);
	CHECK(infos[0].freed);
	CHECK_FALSE(infos[0].found);
	memdelete(view);
}

TEST_CASE("[HtmlUI][DevTools][Events] data bindings: each attribute, what it reads now, and why one cannot be read") {
	Dictionary player;
	player["name"] = "Ada";
	player["hp"] = 3;
	Dictionary model;
	model["player"] = player;
	Array items;
	items.push_back("a");
	items.push_back("b");
	model["items"] = items;
	HtmlView *view = make_view(Ref<GDScript>(), "<body><i id='n' bind:text='player.name' bind:class.low='player.hp < 5'>static</i><ul><li id='row' bind:for='item in items' bind:key='item'>x</li></ul><b id='nope' bind:text='missing.thing'>k</b><u id='none'>u</u></body>", model);
	const Vector<BindingInfo> n = view->get_binding_infos(by_id(view, "n"));
	REQUIRE(n.size() == 2);
	CHECK(n[0].attribute == "bind:text");
	CHECK(n[0].expression == "player.name");
	CHECK(String(n[0].value) == "Ada");
	CHECK(n[0].error.is_empty());
	CHECK(n[1].attribute == "bind:class.low");
	CHECK(bool(n[1].value));
	const Vector<BindingInfo> nope = view->get_binding_infos(by_id(view, "nope"));
	REQUIRE(nope.size() == 1);
	CHECK(nope[0].value.get_type() == Variant::NIL);
	CHECK_FALSE(nope[0].error.is_empty());
	CHECK(view->get_binding_infos(by_id(view, "none")).is_empty());
	memdelete(view);
}

static const char *POINTER_PAGE = "<body style='margin:0'>"
								  "<div id='parent' style='width:200px;height:60px' on:click='x'><button id='kid' style='width:100px;height:30px'>k</button></div>"
								  "<button id='under' style='position:absolute;left:0;top:100px;width:100px;height:40px'>u</button>"
								  "<div id='cover' style='position:absolute;left:0;top:100px;width:100px;height:40px;z-index:5'>c</div>"
								  "<button id='ghost' style='position:absolute;left:150px;top:100px;width:100px;height:40px'>g</button>"
								  "<div id='pass' style='position:absolute;left:150px;top:100px;width:100px;height:40px;z-index:5;pointer-events:none'>p</div>"
								  "<div id='scroller' style='position:absolute;left:0;top:200px;width:100px;height:30px;overflow:hidden'><div style='height:200px'><button id='far' style='margin-top:100px'>f</button></div></div>"
								  "<button id='dis' disabled style='position:absolute;left:300px;top:100px;width:60px;height:30px'>d</button>"
								  "<div id='gone' style='display:none'><button id='hidden'>h</button></div>"
								  "<div id='frozen' inert style='position:absolute;left:300px;top:200px;width:60px;height:30px'><button id='sealed'>s</button></div>"
								  "</body>";

TEST_CASE("[HtmlUI][DevTools][Events] why a click does or does not reach an element") {
	HtmlView *view = make_view(Ref<GDScript>(), POINTER_PAGE);
	{
		const PointerReport r = view->explain_pointer(by_id(view, "kid"));
		CHECK(r.verdict == PointerReport::VERDICT_LANDS);
		CHECK(r.hit == by_id(view, "kid"));
		CHECK(r.handlers.size() == 1); // on:click of the parent, reached by bubbling
		CHECK(r.handlers[0] == by_id(view, "parent"));
	}
	{
		const Vector2 right(150, 10);
		const Vector2 left(10, 10);
		const PointerReport r = view->explain_pointer(by_id(view, "parent"), &right);
		CHECK(r.verdict == PointerReport::VERDICT_LANDS);
		const PointerReport inside = view->explain_pointer(by_id(view, "parent"), &left);
		CHECK(inside.verdict == PointerReport::VERDICT_BUBBLES);
		CHECK(inside.hit == by_id(view, "kid"));
	}
	{
		const PointerReport r = view->explain_pointer(by_id(view, "under"));
		CHECK(r.verdict == PointerReport::VERDICT_BLOCKED);
		CHECK(r.covered_by == by_id(view, "cover"));
		CHECK(has_reason(r, "z-index 5"));
	}
	{
		const PointerReport r = view->explain_pointer(by_id(view, "ghost"));
		CHECK(r.verdict == PointerReport::VERDICT_LANDS); // pointer-events: none is on the element above, which the click goes through
		const PointerReport p = view->explain_pointer(by_id(view, "pass"));
		CHECK(p.pointer_events_none);
		CHECK(p.verdict == PointerReport::VERDICT_BLOCKED);
		CHECK(has_reason(p, "pointer-events: none"));
		CHECK(p.hit == by_id(view, "ghost"));
	}
	{
		const PointerReport r = view->explain_pointer(by_id(view, "far"));
		CHECK(r.verdict == PointerReport::VERDICT_BLOCKED);
		CHECK(r.clipped_by == by_id(view, "scroller"));
		CHECK(has_reason(r, "clips what is inside it"));
	}
	{
		const PointerReport r = view->explain_pointer(by_id(view, "dis"));
		CHECK(r.disabled);
		CHECK(r.verdict == PointerReport::VERDICT_LANDS);
		CHECK(has_reason(r, "disabled"));
	}
	{
		const PointerReport r = view->explain_pointer(by_id(view, "hidden"));
		CHECK_FALSE(r.rendered);
		CHECK(r.verdict == PointerReport::VERDICT_BLOCKED);
		CHECK(has_reason(r, "no box"));
	}
	{
		const PointerReport r = view->explain_pointer(by_id(view, "sealed"));
		CHECK(r.inert);
		CHECK(r.verdict == PointerReport::VERDICT_BLOCKED);
		CHECK(has_reason(r, "inert"));
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][DevTools][Events] DOMDebugger.getEventListeners and the properties of an element in the console") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_script("res://devtools_events_b.gd", "func ok(e):\n\tpass\n");
	TestHtmlUICdpDomains::Fixture f("<body><button id='go' on:click='ok' bind:text='label'>x</button></body>");
	memdelete(f.page.view);
	f.page.view = make_view(script, "<body>\n<button id='go' on:click='ok' bind:text='label'>x</button></body>", Dictionary());
	f.page.view->set_model(Dictionary({ { "label", "Buy" } }));
	f.page.view->update_now();
	f.page.path = "res://devtools_events.html";
	cdp_register_events(f.methods);
	cdp_register_console(f.methods);
	const NodeId go = by_id(f.page.view, "go");
	const int64_t id = f.page.node_to_id(go);
	CdpResponse r = f.call("DOMDebugger.getEventListeners", TestHtmlUICdpDomains::params_of("objectId", vformat("node:%d", id)));
	REQUIRE_FALSE(r.is_error());
	Array listeners = r.result["listeners"];
	REQUIRE(listeners.size() == 1);
	Dictionary l = listeners[0];
	CHECK(String(l["type"]) == "click");
	CHECK(int(l["backendNodeId"]) == id);
	CHECK(int(l["lineNumber"]) == 1); // the page's line 2, zero based (no Debugger is on: no script)
	CHECK(String(l["scriptId"]) == "0");
	const Dictionary handler = l["handler"];
	CHECK(String(handler["type"]) == "function");
	CHECK(String(handler["description"]).contains("on:click"));
	CHECK(String(handler["description"]).contains("res://devtools_events_b.gd:2"));
	// The function's location is listed as an internal property.
	CdpResponse fn = f.call("Runtime.getProperties", TestHtmlUICdpDomains::params_of("objectId", handler["objectId"]));
	REQUIRE_FALSE(fn.is_error());
	CHECK(Array(fn.result["internalProperties"]).size() == 1);
	// The console lists the element's listeners, bindings and pointer.
	CdpResponse props = f.call("Runtime.getProperties", TestHtmlUICdpDomains::params_of("objectId", vformat("node:%d", id)));
	REQUIRE_FALSE(props.is_error());
	HashMap<String, Dictionary> by_name;
	for (const Variant &p : Array(props.result["result"])) {
		by_name[Dictionary(p)["name"]] = Dictionary(Dictionary(p)["value"]);
	}
	REQUIRE(by_name.has("listeners"));
	REQUIRE(by_name.has("bindings"));
	REQUIRE(by_name.has("pointer"));
	CdpResponse b = f.call("Runtime.getProperties", TestHtmlUICdpDomains::params_of("objectId", by_name["bindings"]["objectId"]));
	REQUIRE_FALSE(b.is_error());
	const Array rows = b.result["result"];
	REQUIRE(rows.size() == 1);
	CdpResponse row = f.call("Runtime.getProperties", TestHtmlUICdpDomains::params_of("objectId", Dictionary(Dictionary(rows[0])["value"])["objectId"]));
	bool value_seen = false;
	for (const Variant &p : Array(row.result["result"])) {
		if (String(Dictionary(p)["name"]) == "value") {
			value_seen = String(Dictionary(Dictionary(p)["value"])["value"]) == "Buy";
		}
	}
	CHECK(value_seen);
	CdpResponse click = f.call("Runtime.getProperties", TestHtmlUICdpDomains::params_of("objectId", by_name["pointer"]["objectId"]));
	bool lands = false;
	for (const Variant &p : Array(click.result["result"])) {
		if (String(Dictionary(p)["name"]) == "verdict") {
			lands = String(Dictionary(Dictionary(p)["value"])["value"]) == "lands";
		}
	}
	CHECK(lands);
	// $0.listeners, .bindings and .pointer through Runtime.evaluate share it.
	CdpResponse member = f.call("Runtime.evaluate", TestHtmlUICdpDomains::params_of("expression", "$('#go').bindings"));
	REQUIRE_FALSE(member.is_error());
	CHECK(String(Dictionary(Dictionary(member.result["result"])).get("description", "")) == "Array(1)");
	CdpResponse bad = f.call("Runtime.evaluate", TestHtmlUICdpDomains::params_of("expression", "$('#go').nothing"));
	CHECK(String(Dictionary(bad.result["result"]).get("description", "")).contains("TypeError"));
	// What was never given out is not there; a node that is gone, or no node, is an error.
	CHECK(f.call("Runtime.getProperties", TestHtmlUICdpDomains::params_of("objectId", "val:99999")).is_error());
	CHECK(f.call("DOMDebugger.getEventListeners", TestHtmlUICdpDomains::params_of("objectId", "node:99999")).is_error());
	CHECK(f.call("DOMDebugger.setEventListenerBreakpoint").is_error());
	CdpResponse source = f.call("Debugger.getScriptSource", TestHtmlUICdpDomains::params_of("scriptId", "1"));
	CHECK(source.is_error()); // no script was announced
}

} // namespace TestHtmlUIDevtoolsEvents

#endif // TOOLS_ENABLED
