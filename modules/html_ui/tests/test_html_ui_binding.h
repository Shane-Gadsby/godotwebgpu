/**************************************************************************/
/*  test_html_ui_binding.h                                                */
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

#include "core/error/error_macros.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/view/html_component.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Data binding (view/html_binding.cpp): the bind:* attributes, keyed lists, two-way form values, change propagation (explicit,
// observed Objects, poll) and how errors are reported.

namespace TestHtmlUIBinding {

using namespace HtmlUI;

// Counts warnings and errors, and keeps the last message.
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

static Variant make_object(const String &p_source) {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(p_source);
	REQUIRE(script->reload() == OK);
	Object *o = ClassDB::instantiate(script->get_instance_base_type());
	REQUIRE(o != nullptr);
	RefCounted *rc = Object::cast_to<RefCounted>(o);
	REQUIRE(rc != nullptr);
	Ref<RefCounted> ref(rc);
	o->set_script(script);
	return Variant(ref);
}

static HtmlView *make_view(const String &p_html, const Variant &p_model = Variant()) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_model(p_model);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Dictionary dict(std::initializer_list<std::pair<const char *, Variant>> p_items) {
	Dictionary d;
	for (const std::pair<const char *, Variant> &kv : p_items) {
		d[String(kv.first)] = kv.second;
	}
	return d;
}

static Dictionary item(int p_id, const String &p_name) {
	return dict({ { "id", p_id }, { "name", p_name } });
}

static int64_t stat(HtmlView *p_view, const String &p_name) {
	return (int64_t)p_view->get_binding_stats()[p_name];
}

static String text_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	return e.is_valid() ? e->get_text_content() : String("<missing>");
}

static Vector<String> row_texts(HtmlView *p_view, const String &p_selector = ".row") {
	Vector<String> out;
	TypedArray<HtmlElement> rows = p_view->query_selector_all(p_selector);
	for (int i = 0; i < rows.size(); i++) {
		Ref<HtmlElement> e = rows[i];
		out.push_back(e->get_text_content());
	}
	return out;
}

TEST_CASE("[HtmlUI][Binding] text, attribute, class and style bindings read the model") {
	Dictionary player = dict({ { "name", "Ada" }, { "health", 50 }, { "hidden", false }, { "extra", "a b" }, { "alpha", 0.5 } });
	Dictionary model = dict({ { "player", player } });
	HtmlView *view = make_view(
			"<body>"
			"<h1 id='t' bind:text='player.name'></h1>"
			"<img id='img' bind:attr.alt='player.name' bind:attr.hidden='player.hidden'>"
			"<div id='c' class='base' bind:class.low='player.health < 20' bind:class='player.extra'></div>"
			"<div id='px' bind:style.width='player.health'></div>"
			"<div id='pct' bind:style.width.%='player.health'></div>"
			"<div id='str' bind:style.width=\"str(player.health) + 'em'\"></div>"
			"<div id='op' bind:style.opacity='player.alpha'></div>"
			"</body>",
			model);
	CHECK(text_of(view, "t") == "Ada");
	CHECK(view->get_element_by_id("img")->get_attribute("alt") == "Ada");
	CHECK_FALSE(view->get_element_by_id("img")->has_attribute("hidden")); // false removes the attribute
	Ref<HtmlElement> c = view->get_element_by_id("c");
	CHECK(c->has_class("base"));
	CHECK_FALSE(c->has_class("low"));
	CHECK(c->has_class("a"));
	CHECK(c->has_class("b"));
	CHECK(view->get_element_by_id("px")->get_style("width") == "50px"); // a number is px
	CHECK(view->get_element_by_id("pct")->get_style("width") == "50%"); // a unit after the property name
	CHECK(view->get_element_by_id("str")->get_style("width") == "50em"); // a string is written as it is
	CHECK(view->get_element_by_id("op")->get_style("opacity") == "0.5"); // opacity is unitless

	player["name"] = "Bo";
	player["health"] = 10;
	player["hidden"] = true;
	player["extra"] = "b c";
	view->notify_changed("player");
	view->update_now();
	CHECK(text_of(view, "t") == "Bo");
	CHECK(view->get_element_by_id("img")->get_attribute("alt") == "Bo");
	CHECK(view->get_element_by_id("img")->has_attribute("hidden")); // true sets an empty attribute
	CHECK(c->has_class("low"));
	CHECK_FALSE(c->has_class("a"));
	CHECK(c->has_class("b"));
	CHECK(c->has_class("c"));
	CHECK(c->has_class("base")); // classes the binding did not add stay
	CHECK(view->get_element_by_id("px")->get_style("width") == "10px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] bind:show toggles display and restores an inline display; bind:if removes and restores the element") {
	Dictionary model = dict({ { "on", true } });
	HtmlView *view = make_view(
			"<body>"
			"<div id='s' style='display:flex' bind:show='on'>s</div>"
			"<div id='i' bind:if='on'><b id='inner' bind:text='\"x\"'></b></div>"
			"<span id='after'>after</span>"
			"</body>",
			model);
	Ref<HtmlElement> s = view->get_element_by_id("s");
	Ref<HtmlElement> i = view->get_element_by_id("i");
	CHECK(s->get_style("display") == "flex");
	CHECK(i->get_parent().is_valid());
	CHECK(text_of(view, "inner") == "x");

	model["on"] = false;
	view->notify_changed("on");
	view->update_now();
	CHECK(s->get_style("display") == "none");
	CHECK(i->is_valid());
	CHECK(i->get_parent().is_null()); // out of the document
	CHECK(view->get_element_by_id("i").is_null());
	CHECK(view->get_body()->get_child_count() == 2);

	model["on"] = true;
	view->notify_changed("on");
	view->update_now();
	CHECK(s->get_style("display") == "flex");
	Ref<HtmlElement> back = view->get_element_by_id("i");
	REQUIRE(back.is_valid());
	CHECK(back->is_same(i)); // the same element, not a copy
	CHECK(back->get_next_sibling()->get_id() == "after"); // and in its old place
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] bind:if on a <template> instantiates and removes its content") {
	Dictionary model = dict({ { "n", 2 } });
	HtmlView *view = make_view("<body><template bind:if='n > 1'><p class='x' bind:text='n'></p><p class='x'>b</p></template></body>", model);
	CHECK(view->query_selector_all(".x").size() == 2);
	CHECK(view->query_selector(".x")->get_text_content() == "2");
	model["n"] = 0;
	view->notify_changed("n");
	view->update_now();
	CHECK(view->query_selector_all(".x").size() == 0);
	model["n"] = 5;
	view->notify_changed("n");
	view->update_now();
	CHECK(view->query_selector(".x")->get_text_content() == "5");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] keyed lists: insert creates only the new row, reorder moves, remove removes") {
	Array inventory;
	inventory.push_back(item(1, "Sword"));
	inventory.push_back(item(2, "Shield"));
	inventory.push_back(item(3, "Potion"));
	Dictionary model = dict({ { "inventory", inventory } });
	HtmlView *view = make_view("<body><ul id='l'><template bind:for='item in inventory' bind:key='item.id'><li class='row' bind:text='item.name'></li></template></ul></body>", model);
	Vector<String> texts = row_texts(view);
	REQUIRE(texts.size() == 3);
	CHECK(texts[0] == "Sword");
	CHECK(texts[2] == "Potion");
	CHECK(stat(view, "rows_created") == 3);

	TypedArray<HtmlElement> before = view->query_selector_all(".row");
	Ref<HtmlElement> sword = before[0], shield = before[1], potion = before[2];

	// Reorder: [3, 1, 2]. The same elements, moved; nothing created.
	Array reordered;
	reordered.push_back(inventory[2]);
	reordered.push_back(inventory[0]);
	reordered.push_back(inventory[1]);
	model["inventory"] = reordered;
	view->notify_changed("inventory");
	view->update_now();
	TypedArray<HtmlElement> after = view->query_selector_all(".row");
	REQUIRE(after.size() == 3);
	CHECK(Ref<HtmlElement>(after[0])->is_same(potion));
	CHECK(Ref<HtmlElement>(after[1])->is_same(sword));
	CHECK(Ref<HtmlElement>(after[2])->is_same(shield));
	CHECK(stat(view, "rows_created") == 3);
	CHECK(stat(view, "rows_moved") == 1); // only the one that left the longest ordered run

	// Insert in the middle: exactly one new row, the others untouched.
	reordered.insert(1, item(4, "Bow"));
	view->notify_changed("inventory");
	view->update_now();
	after = view->query_selector_all(".row");
	REQUIRE(after.size() == 4);
	CHECK(Ref<HtmlElement>(after[0])->is_same(potion));
	CHECK(Ref<HtmlElement>(after[1])->get_text_content() == "Bow");
	CHECK(Ref<HtmlElement>(after[2])->is_same(sword));
	CHECK(Ref<HtmlElement>(after[3])->is_same(shield));
	CHECK(stat(view, "rows_created") == 4);
	CHECK(stat(view, "rows_moved") == 1);

	// Remove one.
	reordered.remove_at(2); // Sword
	view->notify_changed("inventory");
	view->update_now();
	CHECK_FALSE(sword->is_valid());
	CHECK(shield->is_valid());
	CHECK(row_texts(view) == Vector<String>({ "Potion", "Bow", "Shield" }));
	CHECK(stat(view, "rows_removed") == 1);
	CHECK(stat(view, "rows_created") == 4);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a reorder keeps focus, form state and sits where the list was") {
	Array items;
	items.push_back(item(1, "a"));
	items.push_back(item(2, "b"));
	items.push_back(item(3, "c"));
	Dictionary model = dict({ { "items", items } });
	HtmlView *view = make_view("<body><p id='first'>first</p><div><template bind:for='it in items' bind:key='it.id'><input class='f' type='text'></template></div><p id='last'>last</p></body>", model);
	TypedArray<HtmlElement> inputs = view->query_selector_all(".f");
	REQUIRE(inputs.size() == 3);
	Ref<HtmlElement> second = inputs[1];
	second->set_value("typed");
	second->focus();
	Array reordered;
	reordered.push_back(items[1]);
	reordered.push_back(items[2]);
	reordered.push_back(items[0]);
	model["items"] = reordered;
	view->notify_changed("items");
	view->update_now();
	inputs = view->query_selector_all(".f");
	CHECK(Ref<HtmlElement>(inputs[0])->is_same(second));
	CHECK(second->get_value() == "typed");
	CHECK(view->get_focused_element().is_valid());
	CHECK(view->get_focused_element()->is_same(second));
	CHECK(view->get_element_by_id("last")->get_previous_sibling()->get_tag_name() == "div");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] an unkeyed list reuses rows by position; index and an alias are in scope") {
	Array names;
	names.push_back("a");
	names.push_back("b");
	Dictionary model = dict({ { "names", names } });
	HtmlView *view = make_view("<body><template bind:for='n, i in names'><p class='row' bind:text='str(i) + \":\" + n + \"/\" + str(index)'></p></template></body>", model);
	CHECK(row_texts(view) == Vector<String>({ "0:a/0", "1:b/1" }));
	TypedArray<HtmlElement> rows = view->query_selector_all(".row");
	names.push_back("c");
	names[0] = "z";
	view->notify_changed("names");
	view->update_now();
	CHECK(row_texts(view) == Vector<String>({ "0:z/0", "1:b/1", "2:c/2" }));
	CHECK(Ref<HtmlElement>(view->query_selector_all(".row")[0])->is_same(Ref<HtmlElement>(rows[0])));
	CHECK(stat(view, "rows_created") == 3);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] bind:for on an element repeats the element; ranges and nested lists work") {
	Array rows;
	for (int r = 0; r < 2; r++) {
		Dictionary row = dict({ { "name", "r" + itos(r) } });
		Array cells;
		for (int c = 0; c < 3; c++) {
			cells.push_back(r * 10 + c);
		}
		row["cells"] = cells;
		rows.push_back(row);
	}
	Dictionary model = dict({ { "rows", rows }, { "count", 3 } });
	HtmlView *view = make_view(
			"<body>"
			"<ul id='range'><li class='n' bind:for='k in count' bind:text='k'></li></ul>"
			"<table><tbody><template bind:for='row in rows'><tr class='r'><th bind:text='row.name'></th>"
			"<template bind:for='cell in row.cells'><td class='c' bind:text='cell'></td></template></tr></template></tbody></table>"
			"</body>",
			model);
	CHECK(row_texts(view, ".n") == Vector<String>({ "0", "1", "2" }));
	CHECK(view->query_selector_all(".r").size() == 2);
	CHECK(row_texts(view, ".c") == Vector<String>({ "0", "1", "2", "10", "11", "12" }));
	CHECK(view->query_selector_all("tr:nth-child(2) > .c").size() == 3);

	Array cells1 = Dictionary(rows[1])["cells"];
	cells1.push_back(13);
	view->notify_changed("rows[1].cells");
	view->update_now();
	CHECK(row_texts(view, ".c") == Vector<String>({ "0", "1", "2", "10", "11", "12", "13" }));
	CHECK(stat(view, "rows_created") == 3 + 2 + 6 + 1); // the range, the two rows, their cells, and the one new cell
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] notify_changed re-evaluates only the bindings that read the path") {
	Dictionary player = dict({ { "name", "Ada" }, { "health", 5 } });
	Dictionary settings = dict({ { "volume", 3 } });
	Dictionary model = dict({ { "player", player }, { "settings", settings } });
	HtmlView *view = make_view("<body><i id='n' bind:text='player.name'></i><i id='h' bind:text='player.health'></i><i id='v' bind:text='settings.volume'></i><i id='both' bind:text='player.health + settings.volume'></i></body>", model);
	CHECK(text_of(view, "both") == "8");

	int64_t base = stat(view, "evaluations");
	player["name"] = "Bo";
	view->notify_changed("player.name");
	view->update_now();
	CHECK(stat(view, "evaluations") - base == 1);
	CHECK(text_of(view, "n") == "Bo");

	base = stat(view, "evaluations");
	settings["volume"] = 4;
	view->notify_changed("settings.volume");
	view->update_now();
	CHECK(stat(view, "evaluations") - base == 2); // the volume text and the sum
	CHECK(text_of(view, "v") == "4");
	CHECK(text_of(view, "both") == "9");

	base = stat(view, "evaluations");
	view->notify_changed("player"); // a prefix wakes everything under it
	view->update_now();
	CHECK(stat(view, "evaluations") - base == 3);

	base = stat(view, "evaluations");
	view->notify_changed("nothing.reads.this");
	view->update_now();
	CHECK(stat(view, "evaluations") - base == 0);

	base = stat(view, "evaluations");
	view->notify_changed();
	view->update_now();
	CHECK(stat(view, "evaluations") - base == 4);

	// A write that does not change the result is not a DOM write.
	const int64_t writes = stat(view, "dom_writes");
	view->notify_changed("player.name");
	view->update_now();
	CHECK(stat(view, "dom_writes") == writes);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a change to one row's field wakes that row only") {
	Array items;
	for (int i = 0; i < 5; i++) {
		items.push_back(item(i, "n" + itos(i)));
	}
	Dictionary model = dict({ { "items", items } });
	HtmlView *view = make_view("<body><template bind:for='it in items' bind:key='it.id'><b class='row' bind:text='it.name'></b></template></body>", model);
	const int64_t base = stat(view, "evaluations");
	Dictionary changed_row = items[3];
	changed_row["name"] = "changed";
	view->notify_changed("items[3].name");
	view->update_now();
	CHECK(stat(view, "evaluations") - base == 1);
	CHECK(row_texts(view)[3] == "changed");
	CHECK(row_texts(view)[2] == "n2");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] Objects: GDScript properties, Resource `changed` and a `property_changed` signal track on their own") {
	ScriptingOn scripting;
	Variant plain = make_object(
			"extends RefCounted\n"
			"var name = 'Ada'\n"
			"var score = 3\n"
			"func double_score():\n"
			"\treturn score * 2\n");
	Variant resource = make_object(
			"extends Resource\n"
			"var title = 'one'\n"
			"func set_title(t):\n"
			"\ttitle = t\n"
			"\temit_changed()\n");
	Variant signalling = make_object(
			"extends RefCounted\n"
			"signal property_changed(prop)\n"
			"var level = 1\n"
			"func set_level(v):\n"
			"\tlevel = v\n"
			"\tproperty_changed.emit('level')\n");
	Dictionary model = dict({ { "plain", plain }, { "res", resource }, { "sig", signalling } });
	HtmlView *view = make_view("<body><i id='a' bind:text='plain.name'></i><i id='d' bind:text='plain.double_score()'></i><i id='r' bind:text='res.title'></i><i id='s' bind:text='sig.level'></i></body>", model);
	CHECK(text_of(view, "a") == "Ada");
	CHECK(text_of(view, "d") == "6");

	// The Object is also the model itself: bare names are its properties and methods.
	HtmlView *direct = make_view("<body><i id='a' bind:text='name'></i><i id='d' bind:text='double_score()'></i></body>", plain);
	CHECK(text_of(direct, "a") == "Ada");
	CHECK(text_of(direct, "d") == "6");
	memdelete(direct);

	// Resource.changed: no notify_changed call.
	Object *res = resource;
	res->call("set_title", "two");
	view->update_now();
	CHECK(text_of(view, "r") == "two");

	Object *sig = signalling;
	sig->call("set_level", 7);
	view->update_now();
	CHECK(text_of(view, "s") == "7");

	// An unrelated Object changing wakes nothing.
	const int64_t base = stat(view, "evaluations");
	res->call("set_title", "three");
	view->update_now();
	CHECK(stat(view, "evaluations") - base == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] poll mode compares every binding each frame and writes only what changed") {
	Dictionary model = dict({ { "a", 1 }, { "b", 2 } });
	HtmlView *view = make_view("<body><i id='a' bind:text='a'></i><i id='b' bind:text='b'></i></body>", model);
	view->set_bind_poll(true);
	CHECK(view->get_bind_poll());
	view->process_frame_for_test(0.016);
	int64_t evals = stat(view, "evaluations");
	int64_t writes = stat(view, "dom_writes");
	view->process_frame_for_test(0.016);
	CHECK(stat(view, "evaluations") - evals == 2);
	CHECK(stat(view, "dom_writes") == writes); // nothing changed, nothing written

	model["b"] = 5; // no notify_changed
	view->process_frame_for_test(0.016);
	CHECK(text_of(view, "b") == "5");
	CHECK(text_of(view, "a") == "1");
	CHECK(stat(view, "dom_writes") - writes == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] two-way: text, number, checkbox, select and radio write back to the model") {
	Dictionary form = dict({ { "name", "Ada" }, { "age", 30 }, { "gain", 0.5 }, { "on", false }, { "mode", "easy" }, { "level", "b" }, { "free", Variant() } });
	Dictionary model = dict({ { "form", form } });
	HtmlView *view = make_view(
			"<body>"
			"<input id='name' type='text' bind:value='form.name'>"
			"<input id='age' type='number' bind:value='form.age'>"
			"<input id='gain' type='range' min='0' max='1' step='0.1' bind:value='form.gain'>"
			"<input id='free' type='number' bind:value='form.free'>"
			"<input id='on' type='checkbox' bind:checked='form.on'>"
			"<select id='level' bind:value='form.level'><option value='a'>A</option><option value='b'>B</option><option value='c'>C</option></select>"
			"<input id='easy' name='mode' type='radio' value='easy' bind:value='form.mode'>"
			"<input id='hard' name='mode' type='radio' value='hard' bind:value='form.mode'>"
			"<i id='echo' bind:text='form.name + \"/\" + str(form.age)'></i>"
			"</body>",
			model);
	CHECK(view->get_element_by_id("name")->get_value() == "Ada");
	CHECK(view->get_element_by_id("age")->get_value() == "30");
	CHECK(view->get_element_by_id("level")->get_value() == "b");
	CHECK_FALSE(view->get_element_by_id("on")->is_checked());
	CHECK(view->get_element_by_id("easy")->is_checked());
	CHECK_FALSE(view->get_element_by_id("hard")->is_checked());
	CHECK(text_of(view, "echo") == "Ada/30");

	// Model to control.
	form["name"] = "Bo";
	view->notify_changed("form.name");
	view->update_now();
	CHECK(view->get_element_by_id("name")->get_value() == "Bo");

	// Control to model: input event, typed by the model's current value.
	const auto fire = [&](const String &p_id, const String &p_type) {
		Ref<HtmlElement> e = view->get_element_by_id(p_id);
		e->dispatch_event(HtmlEvent::create(p_type, true));
	};
	view->get_element_by_id("name")->set_value("Cy");
	fire("name", "input");
	CHECK(String(form["name"]) == "Cy");
	view->update_now();
	CHECK(text_of(view, "echo") == "Cy/30"); // other bindings of the same path follow

	view->get_element_by_id("age")->set_value("41");
	fire("age", "input");
	CHECK(form["age"].get_type() == Variant::INT); // the model held an int
	CHECK(int(form["age"]) == 41);
	view->get_element_by_id("age")->set_value("41.9");
	fire("age", "input");
	CHECK(form["age"].get_type() == Variant::INT);
	CHECK(int(form["age"]) == 41);
	view->get_element_by_id("age")->set_value("");
	fire("age", "input");
	CHECK(int(form["age"]) == 41); // empty text is not a number: the model keeps its last value

	view->get_element_by_id("gain")->set_value("0.7");
	fire("gain", "input");
	CHECK(form["gain"].get_type() == Variant::FLOAT);
	CHECK(double(form["gain"]) == doctest::Approx(0.7));

	view->get_element_by_id("free")->set_value("12");
	fire("free", "input");
	CHECK(form["free"].get_type() == Variant::INT); // nothing to go by: a whole number in a number input is an int
	form["free"] = Variant();
	view->get_element_by_id("free")->set_value("1.5");
	fire("free", "input");
	CHECK(form["free"].get_type() == Variant::FLOAT);

	view->get_element_by_id("on")->set_checked(true);
	fire("on", "change");
	CHECK(form["on"].get_type() == Variant::BOOL);
	CHECK(bool(form["on"]));

	view->get_element_by_id("level")->set_value("c");
	fire("level", "change");
	CHECK(String(form["level"]) == "c");

	view->get_element_by_id("hard")->set_checked(true);
	fire("hard", "change");
	CHECK(String(form["mode"]) == "hard");
	view->update_now();
	CHECK_FALSE(view->get_element_by_id("easy")->is_checked());
	CHECK(view->get_element_by_id("hard")->is_checked());
	CHECK(stat(view, "write_backs") >= 8);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] typing into a bound text field updates the model through the real input path") {
	Dictionary model = dict({ { "name", "ab" } });
	HtmlView *view = make_view("<body><input id='i' type='text' bind:value='name'><i id='echo' bind:text='name'></i></body>", model);
	Ref<HtmlElement> input = view->get_element_by_id("i");
	input->focus();
	input->set_selection_range(2, 2);
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(Key::C);
	k->set_physical_keycode(Key::C);
	k->set_unicode('c');
	k->set_pressed(true);
	view->gui_input(k);
	CHECK(String(model["name"]) == "abc");
	view->update_now();
	CHECK(text_of(view, "echo") == "abc");
	CHECK(input->get_value() == "abc");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] two-way inside a list writes to the row's item") {
	Array rows;
	rows.push_back(dict({ { "id", 1 }, { "qty", 2 } }));
	rows.push_back(dict({ { "id", 2 }, { "qty", 5 } }));
	Dictionary model = dict({ { "rows", rows } });
	HtmlView *view = make_view("<body><template bind:for='r in rows' bind:key='r.id'><div class='row'><input class='q' type='number' bind:value='r.qty'><b class='out' bind:text='r.qty'></b></div></template><i id='sum' bind:text='rows[0].qty + rows[1].qty'></i></body>", model);
	TypedArray<HtmlElement> inputs = view->query_selector_all(".q");
	REQUIRE(inputs.size() == 2);
	Ref<HtmlElement> second = inputs[1];
	CHECK(second->get_value() == "5");
	second->set_value("9");
	second->dispatch_event(HtmlEvent::create("input", true));
	CHECK(int(Dictionary(rows[1])["qty"]) == 9);
	CHECK(int(Dictionary(rows[0])["qty"]) == 2);
	view->update_now();
	CHECK(row_texts(view, ".out") == Vector<String>({ "2", "9" }));
	CHECK(text_of(view, "sum") == "11");
	// The row variable is reachable from a handler.
	CHECK(int(Dictionary(second->get_parent()->get_binding_variable("r"))["id"]) == 2);
	CHECK(int(second->get_parent()->get_binding_variable("index")) == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a bad path or expression warns once, not on every evaluation") {
	Dictionary model = dict({ { "a", 1 } });
	MessageCounter counter;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(100, 100));
	view->set_model(model);
	view->load_html_string("<body><i id='x' bind:text='missing.path'></i><i id='y' bind:text='1 +'></i><i id='z' bind:text='a'></i></body>");
	view->update_now();
	CHECK(counter.warnings == 2); // one for the unreadable path, one for the expression that does not parse
	CHECK(counter.last.contains("bind:text"));
	CHECK(text_of(view, "z") == "1"); // the others are not affected

	for (int i = 0; i < 5; i++) {
		view->notify_changed();
		view->update_now();
	}
	CHECK(counter.warnings == 2);
	CHECK(stat(view, "errors") >= 5);
	CHECK(counter.errors == 0);
	memdelete(view);

	// No model yet: nothing to evaluate, nothing to warn about.
	MessageCounter quiet;
	HtmlView *empty = make_view("<body><i id='x' bind:text='player.name'>static</i></body>");
	CHECK(quiet.warnings == 0);
	CHECK(text_of(empty, "x") == "static");
	empty->set_model(dict({ { "player", dict({ { "name", "Ada" } }) } }));
	empty->update_now();
	CHECK(text_of(empty, "x") == "Ada");
	memdelete(empty);
}

TEST_CASE("[HtmlUI][Binding] the editor preview mode shows the page with a sample model and never warns") {
	MessageCounter counter;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(100, 100));
	view->set_bind_preview(true);
	view->load_html_string(
			"<body><i id='x' bind:text='player.name'>static</i><i id='y' bind:text='nope.nothing'>keep</i>"
			"<script type='application/json' id='html-sample-model'>{\"player\": {\"name\": \"Sample\"}}</script></body>");
	view->update_now();
	CHECK(counter.warnings == 0);
	CHECK(text_of(view, "x") == "Sample");
	CHECK(text_of(view, "y") == "keep");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a component's script object is the model of its template; Element.model overrides") {
	ScriptingOn scripting;
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(
			"extends RefCounted\n"
			"var label = 'from script'\n");
	REQUIRE(script->reload() == OK);
	HtmlView::register_component_source("bind-card", "<span class='l' bind:text='label'></span>", script);
	{
		HtmlView *view = make_view("<body><bind-card id='a'></bind-card><b id='page' bind:text='label'></b></body>", dict({ { "label", "page model" } }));
		CHECK(view->get_element_by_id("a")->query_selector(".l")->get_text_content() == "from script");
		CHECK(text_of(view, "page") == "page model"); // outside the component: the view's model

		Ref<HtmlElement> a = view->get_element_by_id("a");
		Object *comp = a->get_component().ptr();
		comp->set("label", "changed");
		a->notify_changed("label");
		view->update_now();
		CHECK(a->query_selector(".l")->get_text_content() == "changed");

		// A model set on an element reaches its descendants.
		Ref<HtmlElement> body = view->get_body();
		body->set_model(dict({ { "label", "element model" } }));
		view->update_now();
		CHECK(text_of(view, "page") == "element model");
		CHECK(a->query_selector(".l")->get_text_content() == "changed"); // a component's own object is nearer than the body's
		memdelete(view);
	}
	HtmlView::unregister_component("bind-card");
}

TEST_CASE("[HtmlUI][Binding] binding attributes set from script, and elements inserted later, are bound") {
	Dictionary model = dict({ { "t", "hello" } });
	HtmlView *view = make_view("<body><div id='host'></div><p id='late'>x</p></body>", model);
	view->get_element_by_id("late")->set_attribute("bind:text", "t");
	view->update_now();
	CHECK(text_of(view, "late") == "hello");
	view->get_element_by_id("late")->remove_attribute("bind:text");
	model["t"] = "other";
	view->notify_changed("t");
	view->update_now();
	CHECK(text_of(view, "late") == "hello"); // no longer bound

	view->get_element_by_id("host")->set_inner_html("<b id='new' bind:text='t'></b>");
	view->update_now();
	CHECK(text_of(view, "new") == "other");
	Ref<HtmlElement> el = view->create_element("em");
	el->set_attribute("bind:text", "t");
	view->get_body()->append_child(el);
	view->update_now();
	CHECK(el->get_text_content() == "other");

	// Removing an element drops its bindings.
	const int64_t bindings = stat(view, "bindings");
	view->get_element_by_id("host")->remove();
	CHECK(stat(view, "bindings") == bindings - 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a list under a hidden bind:if catches up when it is shown again") {
	Array items;
	items.push_back(item(1, "one"));
	Dictionary model = dict({ { "show", false }, { "items", items } });
	HtmlView *view = make_view("<body><div id='box' bind:if='show'><template bind:for='it in items' bind:key='it.id'><i class='row' bind:text='it.name'></i></template></div></body>", model);
	CHECK(view->get_element_by_id("box").is_valid() == false);
	items.push_back(item(2, "two"));
	Dictionary first = items[0];
	first["name"] = "ONE";
	view->notify_changed("items");
	view->update_now();
	CHECK(stat(view, "rows_created") == 0); // nothing is built for a part that is not shown
	model["show"] = true;
	view->notify_changed("show");
	view->update_now();
	CHECK(row_texts(view) == Vector<String>({ "ONE", "two" }));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] options made by a list select the model's value") {
	Array levels;
	levels.push_back("easy");
	levels.push_back("normal");
	levels.push_back("hard");
	Dictionary model = dict({ { "levels", levels }, { "level", "normal" } });
	HtmlView *view = make_view("<body><select id='s' bind:value='level'><template bind:for='l in levels'><option bind:attr.value='l' bind:text='l'></option></template></select></body>", model);
	CHECK(view->get_element_by_id("s")->get_value() == "normal");
	levels.push_back("insane");
	model["level"] = "insane";
	view->notify_changed();
	view->update_now();
	CHECK(view->get_element_by_id("s")->get_value() == "insane");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a moved row keeps its running transition") {
	Array items;
	for (int i = 0; i < 3; i++) {
		items.push_back(dict({ { "id", i }, { "on", false } }));
	}
	Dictionary model = dict({ { "items", items } });
	HtmlView *view = make_view(
			"<head><style>.row { opacity: 0; transition: opacity 10s linear; } .row.on { opacity: 1; }</style></head>"
			"<body><template bind:for='it in items' bind:key='it.id'><i class='row' bind:class.on='it.on' bind:text='it.id'></i></template></body>",
			model);
	TypedArray<HtmlElement> rows = view->query_selector_all(".row");
	Ref<HtmlElement> last = rows[2];
	Dictionary changed = items[2];
	changed["on"] = true;
	view->notify_changed("items[2].on");
	view->update_now();
	view->process_frame_for_test(1.0);
	view->process_frame_for_test(1.0);
	const double mid = view->get_computed_style(last, "opacity").to_float();
	CHECK(mid > 0.05);
	CHECK(mid < 0.5);
	// Move it to the front.
	Array reordered;
	reordered.push_back(items[2]);
	reordered.push_back(items[0]);
	reordered.push_back(items[1]);
	model["items"] = reordered;
	view->notify_changed("items");
	view->update_now();
	REQUIRE(Ref<HtmlElement>(view->query_selector_all(".row")[0])->is_same(last));
	view->process_frame_for_test(1.0);
	const double after = view->get_computed_style(last, "opacity").to_float();
	CHECK(after > mid); // still moving towards 1 from where it was, not restarted
	CHECK(after < 0.6);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] duplicate keys warn once and still render every row") {
	Array items;
	items.push_back(item(1, "a"));
	items.push_back(item(1, "b"));
	items.push_back(item(2, "c"));
	Dictionary model = dict({ { "items", items } });
	MessageCounter counter;
	HtmlView *view = make_view("<body><template bind:for='it in items' bind:key='it.id'><i class='row' bind:text='it.name'></i></template></body>", model);
	CHECK(row_texts(view) == Vector<String>({ "a", "b", "c" }));
	view->notify_changed("items");
	view->update_now();
	view->notify_changed("items");
	view->update_now();
	CHECK(row_texts(view) == Vector<String>({ "a", "b", "c" }));
	CHECK(counter.warnings == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] benchmark: 1,000 bound rows") {
	Array items;
	for (int i = 0; i < 1000; i++) {
		items.push_back(dict({ { "id", i }, { "name", "item " + itos(i) }, { "qty", i % 7 } }));
	}
	Dictionary model = dict({ { "items", items } });
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_model(model);
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	view->load_html_string("<body><template bind:for='it in items' bind:key='it.id'><div class='row' bind:class.low='it.qty < 2'><span bind:text='it.name'></span><b bind:text='it.qty'></b></div></template></body>");
	view->get_bindings().flush(*view);
	const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
	view->update_now();
	const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
	REQUIRE(view->query_selector_all(".row").size() == 1000);

	// One value changed, announced narrowly: the frame is the binding flush plus style and layout.
	const int N = 20;
	uint64_t bind_only = 0, with_layout = 0;
	for (int k = 0; k < N; k++) {
		Dictionary hot = items[500];
		hot["name"] = "changed " + itos(k);
		const uint64_t a = OS::get_singleton()->get_ticks_usec();
		view->notify_changed("items[500].name");
		view->get_bindings().flush(*view);
		const uint64_t b = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		const uint64_t c = OS::get_singleton()->get_ticks_usec();
		bind_only += b - a;
		with_layout += c - a;
	}
	// The same, with a full notify_changed() (every binding re-evaluates, none writes).
	uint64_t full = 0;
	const int64_t writes = stat(view, "dom_writes");
	for (int k = 0; k < N; k++) {
		const uint64_t a = OS::get_singleton()->get_ticks_usec();
		view->notify_changed();
		view->get_bindings().flush(*view);
		full += OS::get_singleton()->get_ticks_usec() - a;
	}
	CHECK(stat(view, "dom_writes") == writes);
	// Poll mode: every frame compares all of them.
	view->set_bind_poll(true);
	uint64_t poll = 0;
	for (int k = 0; k < N; k++) {
		const uint64_t a = OS::get_singleton()->get_ticks_usec();
		view->get_bindings().tick(*view);
		view->get_bindings().flush(*view);
		poll += OS::get_singleton()->get_ticks_usec() - a;
	}
	view->set_bind_poll(false);
	print_line(vformat("[HtmlUI][Binding] 1000 rows, 3001 bindings: build %.1f ms (+ %.1f ms first style and layout); one value changed: binding update %.3f ms, with style and layout %.3f ms; full notify_changed() %.3f ms; poll frame %.3f ms",
			(t1 - t0) / 1000.0, (t2 - t1) / 1000.0, bind_only / (1000.0 * N), with_layout / (1000.0 * N), full / (1000.0 * N), poll / (1000.0 * N)));
	CHECK(bind_only / N < 2000); // under 2 ms per frame, a loose guard
	memdelete(view);
}

} // namespace TestHtmlUIBinding
