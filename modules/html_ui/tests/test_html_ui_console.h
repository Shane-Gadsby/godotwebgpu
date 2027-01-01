/**************************************************************************/
/*  test_html_ui_console.h                                                */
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

#include "core/config/engine.h"
#include "core/error/error_macros.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/thread.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/view/html_component.h"
#include "modules/html_ui/view/html_console.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// The console (view/html_console.*, view/html_view_console.cpp): every failure while an event is handled is an entry that names the
// event, the element, the handler and the place, whether the engine printed it or kept quiet; a handler that works makes none; and the
// engine's own output is what it was.

namespace TestHtmlUIConsole {

using namespace HtmlUI;

// Counts what the engine prints (the console is a second record, not a replacement).
struct MessageCounter {
	int warnings = 0;
	int errors = 0;
	String last;
	ErrorHandlerList handler;
	MessageCounter() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~MessageCounter() { remove_error_handler(&handler); }
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		MessageCounter *self = (MessageCounter *)p_self;
		if (p_type == ERR_HANDLER_WARNING) {
			self->warnings++;
		} else {
			self->errors++;
		}
		self->last = String::utf8(p_errorexp && p_errorexp[0] ? p_errorexp : p_error);
	}
};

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

struct Probe : public Object {
	int calls = 0;
	void on(const Ref<HtmlEvent> &p_event) { calls++; }
	void two(const Ref<HtmlEvent> &p_event, int p_extra) { calls++; }
};

static Ref<GDScript> make_script(const String &p_path, const String &p_body) {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\n" + p_body);
	script->set_path(p_path);
	REQUIRE(script->reload() == OK);
	return script;
}

static HtmlView *make_view(const Ref<GDScript> &p_script, const String &p_html, const Variant &p_model = Variant(), const String &p_page = "res://console_page.html") {
	HtmlView *view = memnew(HtmlView);
	if (p_script.is_valid()) {
		view->set_script(p_script);
	}
	view->set_size(Size2(400, 300));
	view->set_model(p_model);
	view->load_html_string(p_html, p_page);
	view->update_now();
	return view;
}

static int entry_count(HtmlView *p_view) {
	return p_view->get_console().get_entries().size();
}

static const HtmlConsole::Entry &entry_at(HtmlView *p_view, int p_index) {
	return p_view->get_console().get_entries()[p_index];
}

static void click(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	e->click();
}

TEST_CASE("[HtmlUI][Console] a handler that works makes no entry, however it is attached") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> script = make_script("res://console_ok.gd", "var n = 0\nfunc ok(e):\n\tn += 1\nfunc ok0():\n\tn += 1\nfunc on_html(e):\n\tn += 1\n");
	HtmlView *view = make_view(script, "<body><button id='go' class='primary' on:click='ok'>x</button><button id='go2' on:click='ok0()'>y</button><button id='go3'>z</button></body>");
	view->connect("html_event", Callable(view, "on_html"));
	view->get_element_by_id("go3")->add_event_listener("click", Callable(view, "ok"));
	Probe *probe = memnew(Probe);
	view->get_element_by_id("go3")->add_event_listener("click", callable_mp(probe, &Probe::on));
	click(view, "go");
	click(view, "go2");
	click(view, "go3");
	CHECK(int(view->get("n")) >= 5); // on:click twice, the listeners, and the html_event signal
	CHECK(probe->calls == 1);
	CHECK(entry_count(view) == 0);
	CHECK(view->get_console().get_total(HtmlConsole::LEVEL_ERROR) == 0);
	CHECK(counter.errors == 0);
	CHECK(counter.warnings == 0);
	memdelete(probe);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] case 1: a listener whose object was freed is an entry every time it is skipped") {
	MessageCounter counter;
	HtmlView *view = make_view(Ref<GDScript>(), "<body><button id='go' class='primary'>x</button></body>");
	Probe *probe = memnew(Probe);
	view->get_element_by_id("go")->add_event_listener("click", callable_mp(probe, &Probe::on));
	click(view, "go");
	CHECK(probe->calls == 1);
	CHECK(entry_count(view) == 0);
	memdelete(probe);
	click(view, "go");
	click(view, "go");
	REQUIRE(entry_count(view) == 1);
	const HtmlConsole::Entry &e = entry_at(view, 0);
	CHECK(e.count == 2);
	CHECK(counter.warnings == 1); // printed once
	CHECK(e.level == HtmlConsole::LEVEL_ERROR);
	CHECK(e.origin == HtmlConsole::ORIGIN_EVENT);
	CHECK(e.event_type == "click");
	CHECK(e.element == "button#go.primary");
	CHECK(e.handler.begins_with("listener of 'click'"));
	CHECK(e.text.contains("freed"));
	CHECK(view->is_handle_valid(e.node, e.generation, e.epoch));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] case 2: an inline handler that fails every time is told every time, the engine's warning stays one") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> script = make_script("res://console_inline.gd", "func pick(a, b):\n\tpass\n");
	HtmlView *view = make_view(script,
			"<body>\n"
			"<button id='gone' on:click='missing(1)'>a</button>\n"
			"<button id='arg' on:click='pick(nope.x)'>b</button>\n"
			"<button id='recv' on:click='holder.go()'>c</button>\n"
			"</body>",
			Dictionary());
	// The load told the handler no receiver has (task 637): one page entry, and the engine's warning that goes with it.
	// That check is in debug builds only: in a release build the first click is what tells it.
#ifdef DEBUG_ENABLED
	const int at_load = 1;
	REQUIRE(entry_count(view) == 1);
	CHECK(entry_at(view, 0).origin == HtmlConsole::ORIGIN_PAGE);
	CHECK(entry_at(view, 0).text.contains("no such method 'missing'"));
#else
	const int at_load = 0;
	REQUIRE(entry_count(view) == 0);
#endif // DEBUG_ENABLED
	CHECK(counter.warnings == at_load);
	click(view, "gone");
	click(view, "gone");
	click(view, "gone");
	REQUIRE(entry_count(view) == at_load + 1);
	{
		const HtmlConsole::Entry &e = entry_at(view, at_load);
		CHECK(e.count == 3);
		CHECK(e.event_type == "click");
		CHECK(e.element == "button#gone");
		CHECK(e.handler == "on:click=\"missing(1)\"");
		CHECK(e.text.contains("no such method 'missing'"));
		// The line of the page that names the handler is the entry's link.
		REQUIRE(e.stack.size() >= 1);
		CHECK(e.stack[e.stack.size() - 1].file == "res://console_page.html");
		CHECK(e.stack[e.stack.size() - 1].line == 2);
	}
	CHECK(counter.warnings == 1);

	click(view, "arg");
	click(view, "arg");
	REQUIRE(entry_count(view) == at_load + 2);
	{
		const HtmlConsole::Entry &e = entry_at(view, at_load + 1);
		CHECK(e.count == 2);
		CHECK(e.element == "button#arg");
		CHECK(e.text.contains("nope.x"));
		CHECK(e.stack[e.stack.size() - 1].line == 3);
	}
	CHECK(counter.warnings == 2);

	click(view, "recv"); // `holder` is nothing the page can reach
	click(view, "recv");
	REQUIRE(entry_count(view) == at_load + 3);
	CHECK(entry_at(view, at_load + 2).count == 2);
	CHECK(entry_at(view, at_load + 2).element == "button#recv");
	CHECK(counter.warnings == 3);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] case 2: a handler found on an object that was freed says so") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> script = make_script("res://console_freed.gd", "");
	Ref<GDScript> model_script;
	model_script.instantiate();
	model_script->set_source_code("extends Node\nfunc go():\n\tpass\n");
	model_script->set_path("res://console_freed_model.gd");
	REQUIRE(model_script->reload() == OK);
	::Node *model = memnew(::Node);
	model->set_script(model_script);
	HtmlView *view = make_view(script, "<body><button id='go' on:click='go'>x</button></body>", model);
	click(view, "go"); // found on the model
	CHECK(entry_count(view) == 0);
	memdelete(model);
	click(view, "go");
	click(view, "go");
	REQUIRE(entry_count(view) == 1);
	const HtmlConsole::Entry &e = entry_at(view, 0);
	CHECK(e.count == 2);
	CHECK(e.element == "button#go");
	CHECK(e.text.contains("freed"));
	memdelete(view);
}

// Editor builds only: a template tracks GDScript call stacks only with debug/settings/gdscript/always_track_call_stacks
// (the boom frame is missing), and a release template does not pass the script error on at all.
#ifdef TOOLS_ENABLED
TEST_CASE("[HtmlUI][Console] case 3: a script error inside a handler is tied to the event, the element and the handler, with its stack") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> script = make_script("res://console_boom.gd", "func helper():\n\tvar n = null\n\tn.explode()\nfunc boom(e):\n\thelper()\n");
	HtmlView *view = make_view(script, "<body><button id='a' on:click='boom'>x</button><button id='b'>y</button></body>");
	view->get_element_by_id("b")->add_event_listener("click", Callable(view, "boom"));
	click(view, "a");
	REQUIRE(entry_count(view) == 1);
	{
		const HtmlConsole::Entry &e = entry_at(view, 0);
		CHECK(e.level == HtmlConsole::LEVEL_ERROR);
		CHECK(e.event_type == "click");
		CHECK(e.element == "button#a");
		CHECK(e.handler.begins_with("on:click=\"boom\""));
		CHECK(e.text.contains("explode"));
		REQUIRE(e.stack.size() >= 3);
		CHECK(e.stack[0].function == "helper");
		CHECK(e.stack[0].file == "res://console_boom.gd");
		CHECK(e.stack[0].line == 4);
		CHECK(e.stack[1].function == "boom");
		CHECK(e.stack[e.stack.size() - 1].file == "res://console_page.html");
		CHECK(e.stack[e.stack.size() - 1].line == 1);
	}
	CHECK(counter.errors >= 1); // the engine's own line is still printed
	click(view, "b");
	REQUIRE(entry_count(view) == 2);
	{
		const HtmlConsole::Entry &e = entry_at(view, 1);
		CHECK(e.element == "button#b");
		CHECK(e.handler.begins_with("listener of 'click'"));
		CHECK(e.handler.contains("res://console_boom.gd"));
		CHECK(e.stack[0].function == "helper");
	}
	memdelete(view);
}
#endif // TOOLS_ENABLED

TEST_CASE("[HtmlUI][Console] a handler may return an object it freed") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_script("res://console_returns_freed.gd", "func gone(e):\n\tvar o = Object.new()\n\to.free()\n\treturn o\n");
	HtmlView *view = make_view(script, "<body><button id='a' on:click='gone'>x</button></body>");
	click(view, "a");
	CHECK(entry_count(view) == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] a font that cannot be loaded is an entry with the rule's line") {
	MessageCounter counter;
	HtmlView *view = make_view(Ref<GDScript>(), "<html><head><style>\np { color: red }\n@font-face { font-family: Nope; src: url(no_such_font.ttf) }\np { font-family: Nope }\n</style></head><body><p>x</p></body></html>");
	REQUIRE(entry_count(view) == 1);
	const HtmlConsole::Entry &e = entry_at(view, 0);
	CHECK(e.level == HtmlConsole::LEVEL_WARNING);
	CHECK(e.text.contains("no_such_font.ttf"));
	REQUIRE(e.stack.size() == 1);
	CHECK(e.stack[0].file == "res://console_page.html");
	CHECK(e.stack[0].line == 3);
	CHECK(counter.warnings >= 1); // still printed
	view->update_now();
	CHECK(entry_count(view) == 1);
	CHECK(entry_at(view, 0).count == 1); // told once
	memdelete(view);
}

// Editor builds only, for the reasons case 3 gives.
#ifdef TOOLS_ENABLED
TEST_CASE("[HtmlUI][Console] case 4: a handler that fails after an await is told with the event that started it, and says how sure that is") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> script = make_script("res://console_await.gd", "signal go\nfunc later(e):\n\tawait go\n\tvar n = null\n\tn.explode()\n");
	HtmlView *view = make_view(script, "<body><button id='a' on:click='later'>x</button></body>");
	click(view, "a");
	CHECK(entry_count(view) == 0); // it only awaited
	view->emit_signal("go");
	REQUIRE(entry_count(view) == 1);
	const HtmlConsole::Entry &e = entry_at(view, 0);
	CHECK(e.level == HtmlConsole::LEVEL_ERROR);
	CHECK(e.event_type == "click");
	CHECK(e.element == "button#a");
	CHECK(e.handler.contains("on:click=\"later\""));
	CHECK(e.note.contains("await"));
	CHECK(e.stack[0].function == "later");
	CHECK(e.stack[0].line == 6);
	CHECK(counter.errors >= 1);
	memdelete(view);
}
#endif // TOOLS_ENABLED

TEST_CASE("[HtmlUI][Console] an error that no handler of an event is running is not an entry") {
	MessageCounter counter;
	HtmlView *view = make_view(Ref<GDScript>(), "<body><button id='a'>x</button></body>");
	ERR_PRINT("an error that belongs to no event");
	CHECK(entry_count(view) == 0);
	CHECK(counter.errors == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] case 5: a wrong argument count and a failing call say why") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> script = make_script("res://console_args.gd", "func three(a, b, c):\n\tpass\nfunc two(a, b):\n\tpass\n");
	HtmlView *view = make_view(script, "<body><button id='a' on:click='three(1)'>x</button><button id='b'>y</button></body>");
	view->get_element_by_id("b")->add_event_listener("click", Callable(view, "two"));
	click(view, "a");
	REQUIRE(entry_count(view) >= 1);
	const HtmlConsole::Entry &inline_entry = entry_at(view, 0);
	CHECK(inline_entry.element == "button#a");
	CHECK(inline_entry.handler.begins_with("on:click=\"three(1)\""));
	CHECK(inline_entry.text.contains("three"));
	CHECK(inline_entry.text.to_lower().contains("argument"));
	CHECK(counter.errors >= 1);
	const int before = entry_count(view);
	click(view, "b");
	REQUIRE(entry_count(view) == before + 1);
	const HtmlConsole::Entry &listener_entry = entry_at(view, before);
	CHECK(listener_entry.element == "button#b");
	CHECK(listener_entry.handler.begins_with("listener of 'click'"));
	CHECK(listener_entry.text.to_lower().contains("argument"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] case 5: a component method that fails to be called says why") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> component;
	component.instantiate();
	component->set_source_code("extends RefCounted\nfunc _ready(host: int):\n\tpass\n");
	component->set_path("res://console_component.gd");
	REQUIRE(component->reload() == OK);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(100, 100));
	HtmlView::register_component_source("console-comp", "<div id='inner'>x</div>", component);
	view->load_html_string("<body><console-comp></console-comp></body>", "res://console_page.html");
	view->update_now();
	REQUIRE(entry_count(view) >= 1);
	const HtmlConsole::Entry &e = entry_at(view, 0);
	CHECK(e.origin == HtmlConsole::ORIGIN_PAGE);
	CHECK(e.level == HtmlConsole::LEVEL_ERROR);
	CHECK(e.text.contains("_ready"));
	CHECK(e.text.contains("failed:"));
	CHECK(counter.errors >= 1);
	HtmlView::unregister_component("console-comp");
	memdelete(view);
}

// Debug builds only: these handlers call a method on null, which a release build's GDScript does not check (it crashes).
#ifdef DEBUG_ENABLED
TEST_CASE("[HtmlUI][Console] case 6: the handler of a signal the view emits for an event is the event's") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> script = make_script("res://console_signal.gd", "func on_event(e):\n\tvar n = null\n\tn.explode()\nfunc on_sound(key, event, element, volume, pitch):\n\tvar n = null\n\tn.explode()\n");
	HtmlView *view = make_view(script, "<body><button id='a'>x</button></body>");
	view->connect("html_event", Callable(view, "on_event"));
	click(view, "a");
	REQUIRE(entry_count(view) >= 1);
	const HtmlConsole::Entry &e = entry_at(view, 0);
	CHECK(e.event_type == "click");
	CHECK(e.element == "button#a");
	CHECK(e.handler == "a handler of the signal 'html_event'");
	CHECK(e.text.contains("explode"));
	CHECK(e.stack[0].function == "on_event");

	view->connect("ui_sound_requested", Callable(view, "on_sound"));
	const int before = entry_count(view);
	view->play_ui_sound("click");
	REQUIRE(entry_count(view) > before);
	const HtmlConsole::Entry &s = entry_at(view, before);
	CHECK(s.handler == "a handler of the signal 'ui_sound_requested'");
	CHECK(s.stack[0].function == "on_sound");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] case 6: a binding written because of an event, whose model fails, is the event's") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> model_script;
	model_script.instantiate();
	model_script->set_source_code("extends RefCounted\nvar name: String = \"a\":\n\tset(v):\n\t\tvar n = null\n\t\tn.explode()\n");
	model_script->set_path("res://console_model.gd");
	REQUIRE(model_script->reload() == OK);
	Ref<RefCounted> model;
	{
		Object *o = ClassDB::instantiate(model_script->get_instance_base_type());
		model = Ref<RefCounted>(Object::cast_to<RefCounted>(o));
		model->set_script(model_script);
	}
	HtmlView *view = make_view(Ref<GDScript>(), "<body><input id='i' type='text' bind:value='name'></body>", model);
	Ref<HtmlElement> input = view->get_element_by_id("i");
	input->set_value("typed");
	Ref<HtmlEvent> ev = HtmlEvent::create("input", true);
	input->dispatch_event(ev);
	REQUIRE(entry_count(view) >= 1);
	const HtmlConsole::Entry &e = entry_at(view, 0);
	CHECK(e.event_type == "input");
	CHECK(e.element == "input#i");
	CHECK(e.handler.contains("data binding"));
	CHECK(e.text.contains("explode"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] nested events: each failure belongs to the handler that was running") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> script = make_script("res://console_nested.gd",
			"func inner(e):\n\tvar n = null\n\tn.inner_fails()\n"
			"func outer(e):\n\tget_element_by_id('b').click()\n\tvar n = null\n\tn.outer_fails()\n");
	HtmlView *view = make_view(script, "<body><button id='a' on:click='outer'>x</button><button id='b' on:click='inner'>y</button></body>");
	click(view, "a");
	REQUIRE(entry_count(view) == 2);
	const HtmlConsole::Entry &first = entry_at(view, 0);
	const HtmlConsole::Entry &second = entry_at(view, 1);
	CHECK(first.element == "button#b");
	CHECK(first.text.contains("inner_fails"));
	CHECK(first.handler.begins_with("on:click=\"inner\""));
	CHECK(second.element == "button#a");
	CHECK(second.text.contains("outer_fails"));
	CHECK(second.handler.begins_with("on:click=\"outer\""));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] a handler that removes its element, or replaces the page, still has its error told") {
	ScriptingOn scripting;
	MessageCounter counter;
	Ref<GDScript> script = make_script("res://console_gone.gd",
			"func remove_self(e):\n\te.target.remove()\n\tvar n = null\n\tn.after_remove()\n"
			"func replace_page(e):\n\tload_html_string('<p>new</p>')\n\tvar n = null\n\tn.after_replace()\n");
	HtmlView *view = make_view(script, "<body><button id='a' on:click='remove_self'>x</button></body>");
	click(view, "a");
	REQUIRE(entry_count(view) == 1);
	CHECK(entry_at(view, 0).text.contains("after_remove"));
	CHECK(entry_at(view, 0).event_type == "click");
	CHECK(entry_at(view, 0).element.is_empty()); // the element left the page: there is nothing to link
	view->load_html_string("<body><button id='c' on:click='replace_page'>x</button></body>");
	view->update_now();
	click(view, "c");
	bool found = false;
	for (const HtmlConsole::Entry &e : view->get_console().get_entries()) {
		found = found || e.text.contains("after_replace");
	}
	CHECK(found);
	memdelete(view);
}

#endif // DEBUG_ENABLED

TEST_CASE("[HtmlUI][Console] errors on another thread, and the view's own prints, are not an event's") {
	MessageCounter counter;
	HtmlView *view = make_view(Ref<GDScript>(), "<body><button id='a'>x</button></body>");
	Ref<HtmlEvent> ev = HtmlEvent::create("click", true);
	{
		HtmlConsole::Scope scope(view->get_instance_id(), ev.ptr(), HtmlConsole::Scope::SIGNAL, &SNAME("html_event"));
		Thread thread;
		thread.start([](void *) { ERR_PRINT("an error on another thread"); }, nullptr);
		thread.wait_to_finish();
		CHECK(entry_count(view) == 0);
		{
			HtmlConsole::OwnPrint own;
			ERR_PRINT("an error the view told the console about itself");
		}
		CHECK(entry_count(view) == 0);
		ERR_PRINT("an error in the handler");
		CHECK(entry_count(view) == 1);
	}
	ERR_PRINT("an error after the handler");
	CHECK(entry_count(view) == 1);
	CHECK(counter.errors == 4);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] the page's own problems are entries with a link to the page's line") {
	MessageCounter counter;
	HtmlView *view = make_view(Ref<GDScript>(), "<body>\n<i id='y' bind:text='1 +'></i>\n</body>", Dictionary({ { "a", 1 } }));
	REQUIRE(entry_count(view) >= 1);
	const HtmlConsole::Entry &e = entry_at(view, 0);
	CHECK(e.origin == HtmlConsole::ORIGIN_PAGE);
	CHECK(e.level == HtmlConsole::LEVEL_WARNING);
	CHECK(e.text.contains("bind:text"));
	CHECK(e.element == "i#y");
	REQUIRE(e.stack.size() == 1);
	CHECK(e.stack[0].file == "res://console_page.html");
	CHECK(e.stack[0].line == 2);
	CHECK(counter.warnings == 1); // still printed
	memdelete(view);
}

TEST_CASE("[HtmlUI][Console] the list is bounded, repeats are counted, and a repeat moves the revision") {
	HtmlConsole console;
	for (int i = 0; i < HtmlConsole::MAX_ENTRIES + 50; i++) {
		HtmlConsole::Entry e;
		e.text = vformat("failure %d", i);
		console.add(e);
	}
	CHECK(console.get_entries().size() == HtmlConsole::MAX_ENTRIES);
	CHECK(console.get_entries()[0].text == "failure 50");
	CHECK(console.find(1) == nullptr);
	REQUIRE(console.find(console.get_next_serial() - 1) != nullptr);
	const uint64_t revision = console.get_revision();
	HtmlConsole::Entry again;
	again.text = vformat("failure %d", HtmlConsole::MAX_ENTRIES + 49);
	console.add(again);
	CHECK(console.get_entries().size() == HtmlConsole::MAX_ENTRIES);
	CHECK(console.get_entries()[HtmlConsole::MAX_ENTRIES - 1].count == 2);
	CHECK(console.get_revision() > revision);
	CHECK(console.get_entries()[HtmlConsole::MAX_ENTRIES - 1].revision == console.get_revision());
	HtmlConsole::Entry huge;
	huge.text = String("x").repeat(100000);
	console.add(huge);
	CHECK(console.get_entries()[HtmlConsole::MAX_ENTRIES - 1].text.length() < HtmlConsole::MAX_TEXT + 10);
}

} // namespace TestHtmlUIConsole
