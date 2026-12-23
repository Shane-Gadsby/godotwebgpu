/**************************************************************************/
/*  test_html_ui_csharp_names.h                                           */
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

#include "core/object/class_db.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 642: a C# method is named in PascalCase, so `on:click="buy"` has to find `Buy` when nothing is called `buy`. A GDScript method
// spelled the C# way stands in for the C# script here (the lookup asks the object whether it has the method, whatever the language).

namespace TestHtmlUICsharpNames {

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

static Ref<GDScript> make_script(const String &p_source) {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(p_source);
	REQUIRE(script->reload() == OK);
	return script;
}

TEST_CASE("[HtmlUI][Binding][CSharp] on: handlers find a PascalCase method on the model, the view's script and by exact name first") {
	ScriptingOn scripting;
	// The model is an object with C#-style methods.
	Ref<GDScript> model_script = make_script(
			"extends RefCounted\n"
			"var calls = []\n"
			"func Buy():\n\tcalls.append('Buy')\n"
			"func SelectItem(id):\n\tcalls.append(['SelectItem', id])\n"
			"func exact():\n\tcalls.append('exact')\n"
			"func Exact():\n\tcalls.append('Exact')\n");
	Ref<RefCounted> model;
	model.instantiate();
	model->set_script(model_script);

	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_model(model);
	view->load_html_string(
			"<button id='buy' on:click='buy'>x</button>"
			"<button id='select' on:click='select_item(7)'>x</button>"
			"<button id='cs' on:click='Buy'>x</button>"
			"<button id='exact' on:click='exact'>x</button>"
			"<button id='none' on:click='missing_method'>x</button>");
	view->update_now();

	view->get_element_by_id("buy")->click();
	view->get_element_by_id("select")->click();
	view->get_element_by_id("cs")->click();
	view->get_element_by_id("exact")->click(); // both spellings exist: the one written wins
	view->get_element_by_id("none")->click(); // nothing has it, in either spelling: a warning, no call
	const Array calls = model->get("calls");
	CHECK(calls.size() == 4);
	if (calls.size() == 4) {
		CHECK(String(calls[0]) == "Buy");
		CHECK(Array(calls[1]) == Array({ "SelectItem", 7 }));
		CHECK(String(calls[2]) == "Buy");
		CHECK(String(calls[3]) == "exact");
	}
	memdelete(view);

	// The view's own script, the `model = self` pattern.
	Ref<GDScript> view_script = make_script("extends HtmlView\nvar calls = []\nfunc LeaveNow():\n\tcalls.append('LeaveNow')\n");
	view = memnew(HtmlView);
	view->set_script(view_script);
	view->set_size(Size2(400, 300));
	view->load_html_string("<button id='leave' on:click='leave_now'>x</button>");
	view->update_now();
	view->get_element_by_id("leave")->click();
	CHECK(Array(view->get("calls")) == Array({ "LeaveNow" }));
	memdelete(view);
	view_script.unref();
	model_script.unref();
}

} // namespace TestHtmlUICsharpNames
