/**************************************************************************/
/*  test_html_ui_messages.h                                               */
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
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/dom/html_limits.h"
#include "modules/html_ui/dom/html_message.h"
#include "modules/html_ui/view/html_console.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_text_effect.h"
#include "modules/html_ui/view/html_view.h"

// What an author is told (task 646): every message about a page names the page file, the line (and the column where the source says)
// and what to do, and says it once however often it repeats.

namespace TestHtmlUIMessages {

using namespace HtmlUI;

// Everything the engine prints, in order: the messages themselves are what these tests read.
struct Messages {
	Vector<String> warnings;
	Vector<String> errors;
	ErrorHandlerList handler;
	Messages() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~Messages() { remove_error_handler(&handler); }
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		Messages *self = (Messages *)p_self;
		const String text = String::utf8(p_errorexp && p_errorexp[0] ? p_errorexp : p_error);
		if (p_type == ERR_HANDLER_WARNING) {
			self->warnings.push_back(text);
		} else {
			self->errors.push_back(text);
		}
	}
	// The messages (warnings and errors) that contain p_text.
	int count(const String &p_text) const {
		int n = 0;
		for (const String &s : warnings) {
			n += s.contains(p_text) ? 1 : 0;
		}
		for (const String &s : errors) {
			n += s.contains(p_text) ? 1 : 0;
		}
		return n;
	}
	String find(const String &p_text) const {
		for (const String &s : warnings) {
			if (s.contains(p_text)) {
				return s;
			}
		}
		for (const String &s : errors) {
			if (s.contains(p_text)) {
				return s;
			}
		}
		return String();
	}
};

static HtmlView *make_view(const String &p_html, const String &p_page = "res://messages_page.html") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html, p_page);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Messages] one format: the page, the line, the column, what is wrong, what to do") {
	CHECK(html_author_message("res://ui/a.html", 12, 5, "<link href=\"x.css\">", "it is missing.", "Check the href.") == "HtmlView: res://ui/a.html:12:5: <link href=\"x.css\">: it is missing. Check the href.");
	CHECK(html_author_message("res://ui/a.html", 12, 0, String(), "it is missing.", String()) == "HtmlView: res://ui/a.html:12: it is missing.");
	CHECK(html_author_message("res://ui/a.html", 0, 0, String(), "it is missing.", "Fix it.") == "HtmlView: res://ui/a.html: it is missing. Fix it.");
	CHECK(html_author_message(String(), 0, 0, String(), "it is missing.", String()) == "HtmlView: <string>: it is missing.");
}

TEST_CASE("[HtmlUI][Messages] a link to a style sheet that does not exist names the page, the line and the file, once, and is in get_css_warnings") {
	Messages messages;
	HtmlView *view = make_view("<html><head>\n<title>x</title>\n<link rel=\"stylesheet\" href=\"nothere.css\">\n</head><body><p>x</p></body></html>");
	view->update_now();
	view->update_now();
	// One message, with the place and the way out; the engine's own "Failed loading resource" is not printed at all.
	CHECK(messages.count("nothere.css") == 1);
	CHECK(messages.count("Failed loading resource") == 0);
	const String text = messages.find("nothere.css");
	CHECK(text.contains("res://messages_page.html:3:"));
	CHECK(text.contains("res://nothere.css"));
	CHECK(text.contains("does not exist"));
	CHECK(text.contains("Check the href"));
	// The console has it as one entry with the line, and it is the CSS warnings' too.
	const HtmlConsole &console = view->get_console();
	REQUIRE(console.get_entries().size() == 1);
	CHECK(console.get_entries()[0].level == HtmlConsole::LEVEL_ERROR);
	REQUIRE(console.get_entries()[0].stack.size() == 1);
	CHECK(console.get_entries()[0].stack[0].file == "res://messages_page.html");
	CHECK(console.get_entries()[0].stack[0].line == 3);
	const Array warnings = view->get_css_warnings();
	REQUIRE(warnings.size() == 1);
	const Dictionary w = warnings[0];
	CHECK(String(w["kind"]) == "missing-file");
	CHECK(String(w["file"]) == "res://messages_page.html");
	CHECK(int(w["line"]) == 3);
	CHECK(String(w["message"]).contains("res://nothere.css"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Messages] an @import of a file that does not exist names the sheet, the line and the file") {
	Messages messages;
	HtmlView *view = make_view("<html><head><style>\n/* a comment */\n@import url(missing_import.css);\np { color: red }\n</style></head><body><p>x</p></body></html>");
	const String text = messages.find("missing_import.css");
	CHECK(text.contains("res://messages_page.html:3"));
	CHECK(text.contains("does not exist"));
	CHECK(text.contains("an @import is relative to the style sheet that has it"));
	CHECK(messages.count("Failed loading resource") == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Messages] a selector dropped for its size says so, and a typo says what to check") {
	// 300 simple selectors: past the default limit of 256 (task 784 raised it from 64)
	HtmlView *view = make_view(String("<html><head><style>\nd:nonsense { color: red }\n") + String("div ").repeat(300) + "{ color: blue }\n</style></head><body><p>x</p></body></html>");
	bool typo = false, big = false;
	for (const Variant &v : view->get_css_warnings()) {
		const Dictionary w = v;
		const String message = w["message"];
		if (message.contains("Check the spelling")) {
			typo = int(w["line"]) == 2;
		}
		if (message.contains("max_selector_complexity")) {
			big = int(w["line"]) == 3 && message.contains("Split it");
			CHECK(String(w["kind"]) == "invalid_selector");
		}
	}
	CHECK(typo);
	CHECK(big);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Messages] a text effect nobody registered names the page, the line and how to register it") {
	Messages messages;
	HtmlView *view = make_view("<html><body>\n<p>fine</p>\n<p id=\"a\" style=\"-godot-text-effect: nosuch_effect()\">text</p>\n</body></html>");
	view->update_now();
	const String text = messages.find("nosuch_effect");
	REQUIRE(!text.is_empty());
	CHECK(text.contains("res://messages_page.html:3:"));
	CHECK(text.contains("text effect 'nosuch_effect'"));
	CHECK(text.contains("register_text_effect"));
	CHECK(messages.count("nosuch_effect") == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Messages] a component whose template is missing says where it is used and what to check") {
	Messages messages;
	HtmlView::register_component("msg-card", "res://no_such_card_template.html");
	HtmlView *view = make_view("<html><body>\n<p>x</p>\n<msg-card></msg-card>\n</body></html>");
	HtmlView::unregister_component("msg-card");
	const String text = messages.find("no_such_card_template");
	REQUIRE(!text.is_empty());
	CHECK(text.contains("res://messages_page.html:3:"));
	CHECK(text.contains("<msg-card>"));
	CHECK(text.contains("could not be read"));
	CHECK(text.contains("Check the path"));
	CHECK(messages.count("Failed loading resource") == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Messages] the sandbox and the allowed folders say which page, and what to change") {
	Messages messages;
	Limits limits;
	ResourceGate gate;
	gate.set_limits(&limits);
	gate.set_page("res://messages_page.html");
	gate.warn_once("k", "HtmlView: '/etc/x.png' is outside the folders this page may read (html_ui/security/allowed_roots). Move the file into an allowed folder, or add its folder to that setting.");
	gate.warn_once("k", "HtmlView: '/etc/x.png' is outside the folders this page may read (html_ui/security/allowed_roots). Move the file into an allowed folder, or add its folder to that setting.");
	CHECK(messages.count("/etc/x.png") == 1); // once
	const String text = messages.find("/etc/x.png");
	CHECK(text.begins_with("HtmlView: res://messages_page.html: '/etc/x.png'"));
	CHECK(text.contains("add its folder to that setting"));
}

TEST_CASE("[HtmlUI][Messages] a method that is given an element it cannot use names itself and the way out") {
	Messages messages;
	HtmlView *view = make_view("<html><body><p>x</p></body></html>");
	view->get_computed_styles(Ref<HtmlElement>());
	const String text = messages.find("get_computed_styles");
	CHECK(text.contains("HtmlView.get_computed_styles()"));
	CHECK(text.contains("get_element_by_id() or query_selector()"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Messages] a repeat is one line in the log and a count in the console") {
	Messages messages;
	HtmlView *view = make_view("<html><body><p>x</p></body></html>");
	for (int i = 0; i < 5; i++) {
		view->report_problem(HtmlConsole::LEVEL_WARNING, String(), 7, 3, INVALID_NODE, "thing", "went wrong.", "Do this.");
	}
	CHECK(messages.count("went wrong") == 1);
	CHECK(messages.find("went wrong") == "HtmlView: res://messages_page.html:7:3: thing: went wrong. Do this.");
	REQUIRE(view->get_console().get_entries().size() == 1);
	CHECK(view->get_console().get_entries()[0].count == 5);
	memdelete(view);
}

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

TEST_CASE("[HtmlUI][Messages] a handler that names no method, and one the engine refuses to call, say where the attribute is and what to do") {
	ScriptingOn scripting;
	Messages messages;
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\nfunc three(a, b, c):\n\tpass\nfunc two(a, b):\n\tpass\n");
	script->set_path("res://messages_handlers.gd");
	REQUIRE(script->reload() == OK);
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body>\n<button id='gone' on:click='missing(1)'>a</button>\n<button id='arg' on:click='three(1)'>b</button>\n<button id='lis'>c</button>\n</body>", "res://messages_page.html");
	view->update_now();
	view->get_element_by_id("gone")->click();
	view->get_element_by_id("gone")->click();
	CHECK(messages.count("no such method 'missing'") == 1); // once
	const String missing = messages.find("no such method 'missing'");
	CHECK(missing.begins_with("HtmlView: res://messages_page.html:2:"));
	CHECK(missing.contains("on:click=\"missing(1)\""));
	CHECK(missing.contains("Add func missing(event)"));
	view->get_element_by_id("arg")->click();
	const String refused = messages.find("calling three");
	CHECK(refused.begins_with("HtmlView: res://messages_page.html:3:"));
	CHECK(refused.contains("on:click=\"three(1)\""));
	CHECK(refused.contains("Check the arguments"));
	// A listener that fails: the script and the line of the method, the element, what to check.
	view->get_element_by_id("lis")->add_event_listener("click", Callable(view, "two"));
	view->get_element_by_id("lis")->click();
	const String listener = messages.find("listener of 'click' on button#lis");
#ifdef TOOLS_ENABLED
	CHECK(listener.begins_with("HtmlView: res://messages_handlers.gd:4:"));
#else
	CHECK(listener.begins_with("HtmlView: res://messages_handlers.gd: ")); // GDScript keeps method lines in editor builds only
#endif
	CHECK(listener.contains("calling two failed"));
	CHECK(listener.contains("the HtmlEvent as its one argument, or none"));
	memdelete(view);
	script.unref();
}

// A script with the given source, made the way the tests above make one.
static Ref<GDScript> make_script(const String &p_source, const String &p_path) {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(p_source);
	script->set_path(p_path);
	REQUIRE(script->reload() == OK);
	return script;
}

// Task 637: a handler no receiver has is told when the page is loaded, not when the first player clicks it.
// The load check is for authors, so it is only in debug builds (editor runs and debug exports): a release build says nothing until the
// handler runs. The tests below expect each build's own behaviour.
TEST_CASE("[HtmlUI][Messages][HandlerCheck] a misspelt on:click method is told at load, with the nearest name, once") {
	ScriptingOn scripting;
	Messages messages;
	Ref<GDScript> script = make_script("extends HtmlView\nfunc buy_item(event):\n\tpass\nfunc sell(event):\n\tpass\n", "res://messages_check.gd");
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body>\n<button id='ok' on:click='buy_item'>a</button>\n<button id='typo' on:click='buy_itme(1)'>b</button>\n<button id='gone' on:click='nothing_like_it'>c</button>\n</body>", "res://messages_check.html");
	CHECK(messages.count("no such method") == 0); // (nothing is told before the page has been through an update)
	view->update_now();
	view->update_now();
#ifdef DEBUG_ENABLED
	CHECK(messages.count("no such method 'buy_item'") == 0);
	REQUIRE(messages.count("no such method 'buy_itme'") == 1);
	const String typo = messages.find("no such method 'buy_itme'");
	CHECK(typo.begins_with("HtmlView: res://messages_check.html:3:"));
	CHECK(typo.contains("on:click=\"buy_itme(1)\""));
	CHECK(typo.contains("Did you mean 'buy_item'?"));
	REQUIRE(messages.count("no such method 'nothing_like_it'") == 1);
	const String gone = messages.find("no such method 'nothing_like_it'");
	CHECK(gone.contains("Add func nothing_like_it(event)"));
	CHECK_FALSE(gone.contains("Did you mean"));
	// The click that follows does not tell it again, and the console has the entry the load made.
	view->get_element_by_id("typo")->click();
	view->get_element_by_id("typo")->click();
	CHECK(messages.count("no such method 'buy_itme'") == 1);
	int told = 0;
	for (const HtmlConsole::Entry &e : view->get_console().get_entries()) {
		told += e.text.contains("no such method 'buy_itme'") && e.origin == HtmlConsole::ORIGIN_PAGE ? 1 : 0;
	}
	CHECK(told == 1);
	// A page loaded again (hot reload) is checked again.
	view->load_html_string("<body>\n<button on:click='buy_itme'>b</button>\n</body>", "res://messages_check.html");
	view->update_now();
	CHECK(messages.count("no such method 'buy_itme'") == 2);
#else
	CHECK(messages.count("no such method") == 0); // nothing is looked at when the page loads
	view->get_element_by_id("typo")->click();
	view->get_element_by_id("typo")->click();
	CHECK(messages.count("no such method 'buy_itme'") == 1); // the first click tells it, once
	CHECK(messages.count("no such method") == 1);
#endif
	memdelete(view);
	script.unref();
}

TEST_CASE("[HtmlUI][Messages][HandlerCheck] a receiver that comes later is not a mistake: the check runs again when a model is set") {
	ScriptingOn scripting;
	Messages messages;
	Ref<GDScript> model_script = make_script("extends RefCounted\nvar gold := 5\nfunc go():\n\tpass\n", "res://messages_check_model.gd");
	// A plain view has no script, no scene owner and no model: nothing the handler could be on is known, so nothing is told.
	HtmlView *view = make_view("<body>\n<button on:click='go'>a</button>\n<button id='gone' on:click='gone'>b</button>\n</body>", "res://messages_check_later.html");
	CHECK(messages.count("no such method") == 0);
	CHECK_FALSE(view->has_rare_state());
	// The model is set from script: `go` is on it. `gone` is on nothing, and now that there is a receiver it is told.
	Ref<RefCounted> model;
	model.instantiate();
	model->set_script(model_script);
	view->set_model(model);
	view->update_now();
	CHECK(messages.count("no such method 'go'") == 0);
#ifdef DEBUG_ENABLED
	REQUIRE(messages.count("no such method 'gone'") == 1);
	CHECK(messages.find("no such method 'gone'").begins_with("HtmlView: res://messages_check_later.html:3:"));
	// The model set again tells nothing twice.
	view->set_model(model);
	view->update_now();
	CHECK(messages.count("no such method 'gone'") == 1);
#else
	CHECK(messages.count("no such method 'gone'") == 0); // no load check in a release build
	view->get_element_by_id("gone")->click();
	CHECK(messages.count("no such method 'gone'") == 1);
#endif
	memdelete(view);
	model.unref();
	model_script.unref();
}

TEST_CASE("[HtmlUI][Messages][HandlerCheck] a page with bindings that is still waiting for its model is not told about handlers") {
	ScriptingOn scripting;
	Messages messages;
	Ref<GDScript> script = make_script("extends HtmlView\nfunc other():\n\tpass\n", "res://messages_check_wait.gd");
	Ref<GDScript> model_script = make_script("extends RefCounted\nvar gold := 5\nfunc spend():\n\tpass\n", "res://messages_check_wait_model.gd");
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body>\n<p bind:text='gold'>0</p>\n<button on:click='spend'>a</button>\n</body>", "res://messages_check_wait.html");
	view->update_now();
	CHECK(messages.count("no such method") == 0); // `spend` is on the model that is still to come
	Ref<RefCounted> model;
	model.instantiate();
	model->set_script(model_script);
	view->set_model(model);
	view->update_now();
	CHECK(messages.count("no such method") == 0);
	memdelete(view);
	model.unref();
	model_script.unref();
	script.unref();
}

TEST_CASE("[HtmlUI][Messages][HandlerCheck] a handler that names its receiver, and a page with only good handlers, are left alone") {
	ScriptingOn scripting;
	Messages messages;
	Ref<GDScript> script = make_script("extends HtmlView\nfunc fine(event):\n\tpass\n", "res://messages_check_fine.gd");
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body><button on:click='fine'>a</button><button on:click='gm.start()'>b</button></body>", "res://messages_check_fine.html");
	view->update_now();
	CHECK(messages.count("no such method") == 0);
	CHECK_FALSE(view->has_rare_state()); // (nothing was told, so the record of rare state was not made)
	memdelete(view);
	script.unref();
}

TEST_CASE("[HtmlUI][Messages][HandlerCheck] a bind: path the model has not is told at load with the nearest name") {
	ScriptingOn scripting;
	Messages messages;
	Ref<GDScript> model_script = make_script("extends RefCounted\nvar gold := 5\nvar player = {\"name\": \"x\"}\n", "res://messages_check_bind_model.gd");
	Ref<RefCounted> model;
	model.instantiate();
	model->set_script(model_script);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_model(model);
	view->load_html_string("<body>\n<p bind:text='gld'>0</p>\n<p bind:text='player.nmae'>0</p>\n<p bind:text='gold'>0</p>\n</body>", "res://messages_check_bind.html");
	view->update_now();
	REQUIRE(messages.count("'gld' is not a property of the model") == 1);
	CHECK(messages.find("'gld' is not a property of the model").contains("Did you mean 'gold'?"));
	CHECK(messages.find("'gld' is not a property of the model").contains("res://messages_check_bind.html:2"));
	REQUIRE(messages.count("cannot read 'nmae'") == 1);
	CHECK(messages.find("cannot read 'nmae'").contains("Did you mean 'name'?"));
	CHECK(messages.count("'gold' is not") == 0);
	// A model set later is read when it comes.
	HtmlView *late = memnew(HtmlView);
	late->set_size(Size2(400, 300));
	late->load_html_string("<body>\n<p bind:text='golds'>0</p>\n</body>", "res://messages_check_bind_late.html");
	late->update_now();
	CHECK(messages.count("'golds' is not a property") == 0);
	late->set_model(model);
	late->update_now();
	REQUIRE(messages.count("'golds' is not a property") == 1);
	CHECK(messages.find("'golds' is not a property").contains("Did you mean 'gold'?"));
	memdelete(late);
	memdelete(view);
	model.unref();
	model_script.unref();
}

} // namespace TestHtmlUIMessages
