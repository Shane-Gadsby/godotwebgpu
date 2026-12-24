/**************************************************************************/
/*  test_html_ui_model_history.h                                          */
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

#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_self_notify.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_model_history.h"
#include "modules/html_ui/view/html_view.h"

#ifdef TOOLS_ENABLED
#include "modules/html_ui/editor/cdp/cdp_model_history.h"
#include "modules/html_ui/tests/test_html_ui_cdp_domains.h"
#endif

// The model history (task 664): each notify_changed() and property_changed() is an entry with the bindings it ran, the members before and
// after, and the page line; the model can be stepped back and forward; DevTools reads and steps it through the ModelHistory domain.

namespace TestHtmlUIModelHistory {

using namespace HtmlUI;
using TestHtmlUISelfNotify::make_object;
using TestHtmlUISelfNotify::make_view;
using TestHtmlUISelfNotify::ScriptingOn;
using TestHtmlUISelfNotify::text_of;

static const char *PLAYER = R"(
@observable
extends HtmlModel

var gold := 0
var hp := 10
)";

static const char *PAGE = "<body><i id='g' bind:text='gold'></i>\n<i id='h'>{{ hp }}</i></body>";

TEST_CASE("[HtmlUI][ModelHistory] nothing is kept until it is turned on") {
	ScriptingOn scripting;
	const Variant model = make_object(PLAYER);
	REQUIRE(model.get_type() == Variant::OBJECT);
	HtmlView *view = make_view(PAGE, model);
	CHECK_FALSE(view->is_model_history());
	model.get_validated_object()->set("gold", 3);
	view->update_now();
	CHECK(view->get_model_history().size() == 0);
	CHECK(text_of(view, "g") == "3");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ModelHistory] an entry holds the bindings the change ran, the values before and after, and the page line") {
	ScriptingOn scripting;
	const Variant model = make_object(PLAYER);
	REQUIRE(model.get_type() == Variant::OBJECT);
	Object *m = model.get_validated_object();
	HtmlView *view = make_view(PAGE, model);
	view->set_model_history(true);
	CHECK(view->is_model_history());

	m->set("gold", 5); // @observable: property_changed("gold")
	view->update_now();
	m->set("hp", 7);
	view->update_now();

	const Array entries = view->get_model_history();
	REQUIRE(entries.size() == 2);
	const Dictionary first = entries[0];
	CHECK(String(first["kind"]) == "property_changed");
	CHECK(String(first["detail"]) == "gold");
	Array changes = first["changes"];
	REQUIRE(changes.size() == 1);
	CHECK(String(Dictionary(changes[0])["name"]) == "gold");
	CHECK(String(Dictionary(changes[0])["before"]) == "0");
	CHECK(String(Dictionary(changes[0])["after"]) == "5");
	Array runs = first["bindings"];
	REQUIRE(runs.size() == 1); // only what reads gold
	const Dictionary run = runs[0];
	CHECK(String(run["element"]) == "i#g");
	CHECK(String(run["kind"]) == "text");
	CHECK(String(run["expression"]).contains("gold"));
	CHECK(String(run["before"]) == "0");
	CHECK(String(run["after"]) == "5");
	CHECK(bool(run["wrote"]));
	CHECK(String(run["where"]).ends_with(":1"));

	const Dictionary second = entries[1];
	CHECK(String(second["detail"]) == "hp");
	runs = second["bindings"];
	REQUIRE(runs.size() == 1);
	CHECK(String(Dictionary(runs[0])["kind"]) == "text {{ }}");
	CHECK(String(Dictionary(runs[0])["where"]).ends_with(":2"));
	CHECK(String(Dictionary(runs[0])["before"]) == "10");
	CHECK(String(Dictionary(runs[0])["after"]) == "7");
	CHECK(int64_t(second["seq"]) > int64_t(first["seq"]));
	// Only the entries after a number: what a client that has read the first one asks for.
	CHECK(view->get_model_history(int64_t(first["seq"])).size() == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ModelHistory] stepping back and forward puts the model and the page in the state of each entry, and makes no entries") {
	ScriptingOn scripting;
	const Variant model = make_object(PLAYER);
	Object *m = model.get_validated_object();
	HtmlView *view = make_view(PAGE, model);
	view->set_model_history(true);
	for (int g : { 5, 7, 9 }) {
		m->set("gold", g);
		view->update_now();
	}
	REQUIRE(view->get_model_history().size() == 3);
	CHECK(bool(view->get_model_history_state()["live"]));

	CHECK(view->model_history_step(-1));
	view->update_now();
	CHECK(int(m->get("gold")) == 7);
	CHECK(text_of(view, "g") == "7");
	CHECK_FALSE(bool(view->get_model_history_state()["live"]));
	CHECK(view->get_model_history().size() == 3); // the writes of a step are not history
	CHECK(bool(Dictionary(Array(view->get_model_history())[1])["current"]));

	CHECK(view->model_history_step(-1));
	view->update_now();
	CHECK(int(m->get("gold")) == 5);
	CHECK(view->model_history_step_to(0)); // the state when the history was turned on
	view->update_now();
	CHECK(int(m->get("gold")) == 0);
	CHECK(text_of(view, "g") == "0");
	CHECK_FALSE(view->model_history_step(-1)); // the start
	CHECK_FALSE(view->model_history_step_to(9999));

	CHECK(view->model_history_step(1));
	CHECK(view->model_history_step(1));
	CHECK(view->model_history_step(1));
	view->update_now();
	CHECK(int(m->get("gold")) == 9);
	CHECK(text_of(view, "g") == "9");
	CHECK(bool(view->get_model_history_state()["live"]));
	CHECK_FALSE(view->model_history_step(1)); // the newest
	CHECK(view->get_model_history().size() == 3);

	// A change after a step is an entry again.
	view->model_history_step(-2);
	view->update_now();
	m->set("gold", 100);
	view->update_now();
	CHECK(view->get_model_history().size() == 4);
	CHECK(text_of(view, "g") == "100");
	CHECK(bool(view->get_model_history_state()["live"]));
	memdelete(view);
}

TEST_CASE("[HtmlUI][ModelHistory] a plain Dictionary model with notify_changed(), and the cap") {
	Dictionary model;
	model["gold"] = 1;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->set_model(model);
	view->load_html_string("<body><i id='g' bind:text='gold'></i></body>");
	view->update_now();
	view->set_model_history(true);
	view->set_model_history_cap(3);
	for (int i = 2; i <= 6; i++) {
		model["gold"] = i;
		view->notify_changed("gold");
		view->update_now();
	}
	const Array entries = view->get_model_history();
	REQUIRE(entries.size() == 3);
	CHECK(String(Dictionary(entries[0])["kind"]) == "notify_changed");
	CHECK(String(Dictionary(entries[0])["detail"]) == "gold");
	CHECK(String(Dictionary(Array(Dictionary(entries[0])["changes"])[0])["before"]) == "3");
	CHECK(String(Dictionary(Array(Dictionary(entries[2])["changes"])[0])["after"]) == "6");
	// The oldest are dropped, and the one before the first is the new start.
	CHECK(view->model_history_step_to(0));
	view->update_now();
	CHECK(int(model["gold"]) == 3);
	CHECK(text_of(view, "g") == "3");
	// Turned off, it forgets.
	view->set_model_history(false);
	CHECK_FALSE(view->is_model_history());
	view->set_model_history(true);
	CHECK(view->get_model_history().size() == 0);
	memdelete(view);
}

#ifdef TOOLS_ENABLED
using namespace TestHtmlUICdpDomains;

TEST_CASE("[HtmlUI][ModelHistory][DevTools] the ModelHistory domain lists the entries and steps the model") {
	Fixture f("<body><i id='g' bind:text='gold'></i></body>");
	cdp_register_model_history(f.methods);
	Dictionary model;
	model["gold"] = 1;
	f.page.view->set_model(model);
	f.page.view->update_now();

	CdpResponse r = f.call("ModelHistory.enable");
	REQUIRE_FALSE(r.is_error());
	CHECK(f.page.view->is_model_history());
	for (int g : { 2, 3, 4 }) {
		model["gold"] = g;
		f.page.view->notify_changed("gold");
		f.page.view->update_now();
	}
	r = f.call("ModelHistory.getEntries");
	REQUIRE_FALSE(r.is_error());
	const Array entries = r.result["entries"];
	REQUIRE(entries.size() == 3);
	CHECK(String(Dictionary(Array(Dictionary(entries[2])["bindings"])[0])["after"]) == "4");
	CHECK(int(Dictionary(r.result["state"])["count"]) == 3);

	r = f.call("ModelHistory.stepBack");
	REQUIRE_FALSE(r.is_error());
	CHECK(bool(r.result["moved"]));
	CHECK(int(model["gold"]) == 3);
	CHECK(text_of(f.page.view, "g") == "3");
	r = f.call("ModelHistory.stepTo", params_of("seq", int64_t(Dictionary(entries[0])["seq"])));
	REQUIRE_FALSE(r.is_error());
	CHECK(int(model["gold"]) == 2);
	CHECK(f.call("ModelHistory.stepTo", params_of("seq", 99999)).is_error());
	CHECK(f.call("ModelHistory.stepTo").is_error());
	r = f.call("ModelHistory.stepForward");
	CHECK(bool(r.result["moved"]));
	CHECK(int(model["gold"]) == 3);
	r = f.call("ModelHistory.getEntries", params_of("since", int64_t(Dictionary(entries[1])["seq"])));
	CHECK(Array(r.result["entries"]).size() == 1);
	f.call("ModelHistory.clear");
	CHECK(f.page.view->get_model_history().size() == 0);
	f.call("ModelHistory.disable");
	CHECK_FALSE(f.page.view->is_model_history());
}
#endif

} // namespace TestHtmlUIModelHistory
