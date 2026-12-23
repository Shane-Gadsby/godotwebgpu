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
	HtmlView *view = make_view("<html><head><style>\n"
							   "d:nonsense { color: red }\n"
							   "div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div div { color: blue }\n"
							   "</style></head><body><p>x</p></body></html>");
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
	CHECK(listener.begins_with("HtmlView: res://messages_handlers.gd:4:"));
	CHECK(listener.contains("calling two failed"));
	CHECK(listener.contains("the HtmlEvent as its one argument, or none"));
	memdelete(view);
	script.unref();
}

} // namespace TestHtmlUIMessages
