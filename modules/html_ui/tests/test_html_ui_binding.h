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

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/player_settings.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/tests/test_html_ui_timing.h"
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

TEST_CASE("[SceneTree][HtmlUI][Binding] PlayerSettings: bound both ways by name, and followed without notify_changed()") {
	ScriptingOn scripting;
	PlayerSettings *settings = PlayerSettings::get_singleton();
	const String path = TestUtils::get_temp_path("html_player_settings.cfg");
	settings->set_path(path);
	settings->add("test/amount", 0.5);
	settings->add("test/on", false);
	const Variant model = make_object("extends RefCounted\n");
	HtmlView *view = make_view(R"(<input id="r" type="range" min="0" max="1" step="0.01" bind:value="PlayerSettings.test_amount">
		<input id="c" type="checkbox" bind:checked="PlayerSettings.test_on"><p id="t" bind:text="'on' if PlayerSettings.test_on else 'off'"></p>)",
			model);
	CHECK(view->get_element_by_id("r")->get_value() == "0.5");
	CHECK(text_of(view, "t") == "off");
	settings->set_value("test/amount", 0.25);
	settings->set_value("test/on", true);
	view->update_now();
	CHECK(view->get_element_by_id("r")->get_value() == "0.25");
	CHECK(view->get_element_by_id("c")->matches(":checked"));
	CHECK(text_of(view, "t") == "on");
	view->get_element_by_id("c")->click();
	view->update_now();
	CHECK(settings->get_value("test/on") == Variant(false));
	CHECK(text_of(view, "t") == "off");
	memdelete(view);
	settings->reset_all();
	settings->finish();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[HtmlUI][Binding] bind:move and bind:leave: rows slide to their place, and a removed one is seen leaving") {
	ScriptingOn scripting;
	const Variant model = make_object("extends RefCounted\nvar items = ['a', 'b', 'c', 'd']\n");
	Object *m = model.get_validated_object();
	HtmlView *view = make_view(R"(<style>body{margin:0} p{margin:0;height:20px}</style><div id="top"></div><p bind:for="item in items" bind:key="item" bind:move="1s linear" bind:leave="500ms" bind:attr.id="item" bind:text="item"></p><div id="end">end</div>)", model);
	view->set_reduced_motion(HtmlView::MOTION_NO_PREFERENCE);
	view->set_manual_clock(true);
	view->process_frame_for_test(0);
	const auto y = [&](const char *p_id) { return view->get_element_by_id(p_id)->get_transformed_bounding_rect().position.y; };
	const auto set = [&](const Array &p_items) {
		m->set("items", p_items);
		view->notify_changed("items");
		view->update_now();
	};
	CHECK(y("d") == doctest::Approx(60));
	Array order = { "d", "a", "b", "c" };
	set(order);
	CHECK(y("d") == doctest::Approx(60)); // Seen where it was, in the very first frame.
	CHECK(y("a") == doctest::Approx(0));
	CHECK(view->get_element_by_id("d")->get_bounding_rect().position.y == doctest::Approx(0)); // Its place is already the new one.
	view->process_frame_for_test(0.5);
	CHECK(Math::abs(y("d") - 30) < 1);
	CHECK(Math::abs(y("a") - 10) < 1);

	SUBCASE("Sorted again halfway, it goes on from where it is") {
		Array back = { "a", "b", "c", "d" };
		const real_t d = y("d"), a = y("a");
		set(back);
		CHECK(Math::abs(y("d") - d) < 1);
		CHECK(Math::abs(y("a") - a) < 1);
		view->process_frame_for_test(1.1);
		view->process_frame_for_test(0);
		CHECK(y("d") == doctest::Approx(60));
		CHECK(y("a") == doctest::Approx(0));
	}
	SUBCASE("Leaving") {
		view->process_frame_for_test(1);
		view->process_frame_for_test(0);
		Array fewer = { "d", "b", "c" };
		Ref<HtmlElement> gone = view->get_element_by_id("a");
		set(fewer);
		REQUIRE(gone->is_valid());
		CHECK(gone->has_class("leaving"));
		CHECK(gone->has_attribute("inert"));
		CHECK(gone->get_transformed_bounding_rect().is_equal_approx(Rect2(0, 20, 400, 20)));
		CHECK(view->get_element_by_id("end")->get_bounding_rect().position.y == doctest::Approx(60)); // It takes no room.
		CHECK(y("b") == doctest::Approx(40));
		view->process_frame_for_test(0.3);
		CHECK(gone->is_valid());
		CHECK(y("b") < 35);
		view->process_frame_for_test(0.3);
		CHECK_FALSE(gone->is_valid());
		set(Array());
		view->process_frame_for_test(0.6);
		view->process_frame_for_test(0);
		CHECK(view->query_selector_all("p").is_empty());
	}
	SUBCASE("With reduced motion everything is in its place at once") {
		view->process_frame_for_test(1);
		view->set_reduced_motion(HtmlView::MOTION_REDUCE);
		Array fewer = { "c", "d" };
		set(fewer);
		CHECK(y("c") == doctest::Approx(0));
		CHECK(view->query_selector_all("p").size() == 2);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] bind:roll: a number counts to its new value, in its own format") {
	ScriptingOn scripting;
	const Variant model = make_object(String::utf8("extends RefCounted\nvar a = '$900'\nvar b = 10\nvar c = '1:30'\nvar d = '1.234,50 €'\nvar e = '٥'\n"));
	Object *m = model.get_validated_object();
	HtmlView *view = make_view(R"(<p id="a" bind:text="a" bind:roll="1s linear"></p><p id="b" bind:roll="1000ms linear">Score {{ b }} of 100</p><p id="c" bind:text="c" bind:roll="1s linear"></p><p id="d" bind:text="d" bind:roll="1s linear"></p><p id="e" bind:text="e" bind:roll="1s linear"></p>)", model);
	view->set_reduced_motion(HtmlView::MOTION_NO_PREFERENCE);
	view->set_manual_clock(true);
	view->process_frame_for_test(0);
	CHECK(text_of(view, "a") == "$900"); // At once, not from 0.
	CHECK(text_of(view, "b") == "Score 10 of 100");
	const auto set = [&](const char *p_name, const Variant &p_value) {
		m->set(p_name, p_value);
		view->notify_changed(p_name);
		view->update_now();
	};
	set("a", "$1,300");
	set("b", 20);
	set("c", "2:30");
	set("d", String::utf8("1.334,50 €"));
	set("e", String::utf8("١٥"));
	view->process_frame_for_test(0.5);
	CHECK(text_of(view, "a") == "$1,100");
	CHECK(text_of(view, "b") == "Score 15 of 100");
	CHECK(text_of(view, "d") == String::utf8("1.284,50 €"));
	CHECK(text_of(view, "e") == String::utf8("١٠"));
	// Halfway it is sent elsewhere, and goes on from what is shown.
	set("b", 5);
	CHECK(text_of(view, "b") == "Score 15 of 100");
	view->process_frame_for_test(0.5);
	CHECK(text_of(view, "b") == "Score 10 of 100");
	CHECK(text_of(view, "a") == "$1,300");
	CHECK(text_of(view, "c") == "2:30");
	view->process_frame_for_test(0.6);
	CHECK(text_of(view, "b") == "Score 5 of 100");
	set("a", "$-200");
	view->process_frame_for_test(0.2);
	CHECK(text_of(view, "a") == "$1,000");
	view->process_frame_for_test(0.8);
	CHECK(text_of(view, "a") == "$-200");
	set("a", "sold out"); // Another text altogether is not counted to.
	CHECK(text_of(view, "a") == "sold out");
	view->set_reduced_motion(HtmlView::MOTION_REDUCE);
	set("b", 90);
	CHECK(text_of(view, "b") == "Score 90 of 100");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a conditional picks a value, and both sides and the condition are dependencies") {
	ScriptingOn scripting;
	const Variant model = make_object(R"(
extends RefCounted
var on = false
var yes = "On"
var no = "Off"
var item = null
)");
	Object *m = model.get_validated_object();
	HtmlView *view = make_view(R"(<p id="a" bind:text="yes if on else no"></p><p id="b" bind:text="on ? yes : no"></p><p id="c">{{ on ? 'x' : 'y' }}</p><p id="d" bind:text="item.name if item else 'empty'"></p>)", model);
	CHECK(text_of(view, "a") == "Off");
	CHECK(text_of(view, "b") == "Off");
	CHECK(text_of(view, "c") == "y");
	CHECK(text_of(view, "d") == "empty"); // `item.name` is not read while item is null.
	m->set("no", "No");
	view->notify_changed("no");
	view->update_now();
	CHECK(text_of(view, "a") == "No");
	CHECK(text_of(view, "b") == "No");
	m->set("on", true);
	view->notify_changed("on");
	view->update_now();
	CHECK(text_of(view, "a") == "On");
	CHECK(text_of(view, "b") == "On");
	CHECK(text_of(view, "c") == "x");
	m->set("yes", "Yes");
	view->notify_changed("yes");
	view->update_now();
	CHECK(text_of(view, "a") == "Yes");
	CHECK(text_of(view, "b") == "Yes");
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

TEST_CASE("[HtmlUI][Binding] a bind:if on the root of a bind:for row keeps its row while hidden: nothing is rebuilt when nothing changed (task 507)") {
	for (const bool keyed : { false, true }) {
		Array items;
		for (int i = 0; i < 4; i++) {
			items.push_back(dict({ { "id", i }, { "name", String("n") + itos(i) }, { "hide", i % 2 == 1 } }));
		}
		Dictionary model = dict({ { "items", items } });
		const String key = keyed ? " bind:key='item.id'" : "";
		HtmlView *view = make_view("<body><ul id='l'><template bind:for='item in items'" + key + "><li class='row' bind:if='not item.hide' bind:text='item.name'></li></template><li id='tail'>end</li></ul></body>", model);
		CHECK(row_texts(view) == Vector<String>({ "n0", "n2" }));
		CHECK(stat(view, "rows_created") == 4);
		TypedArray<HtmlElement> shown = view->query_selector_all(".row");
		Ref<HtmlElement> n0 = shown[0], n2 = shown[1];

		// Nothing changed: the same rows, none made or removed (the hidden ones used to be made again at every flush).
		for (int i = 0; i < 3; i++) {
			view->notify_changed("items");
			view->update_now();
		}
		CHECK(stat(view, "rows_created") == 4);
		CHECK(stat(view, "rows_removed") == 0);
		CHECK(row_texts(view) == Vector<String>({ "n0", "n2" }));
		shown = view->query_selector_all(".row");
		CHECK(Ref<HtmlElement>(shown[0])->is_same(n0));
		CHECK(Ref<HtmlElement>(shown[1])->is_same(n2));

		// A row that is hidden is shown by its condition changing, in its place among the others, and the other way round.
		items[1] = dict({ { "id", 1 }, { "name", "n1" }, { "hide", false } });
		view->notify_changed("items");
		view->update_now();
		CHECK(row_texts(view) == Vector<String>({ "n0", "n1", "n2" }));
		items[0] = dict({ { "id", 0 }, { "name", "n0" }, { "hide", true } });
		view->notify_changed("items");
		view->update_now();
		CHECK(row_texts(view) == Vector<String>({ "n1", "n2" }));
		CHECK(stat(view, "rows_removed") == 0);

		// Reordering keeps the hidden rows' places: the rows that show come out in the new order, before the tail.
		Array reversed;
		for (int i = items.size() - 1; i >= 0; i--) {
			reversed.push_back(items[i]);
		}
		model["items"] = reversed;
		view->notify_changed("items");
		view->update_now();
		CHECK(row_texts(view) == Vector<String>({ "n2", "n1" }));
		Ref<HtmlElement> tail = view->get_element_by_id("tail");
		REQUIRE(tail.is_valid());
		CHECK(view->query_selector("#l")->get_children().size() == 4); // the template, two rows and the tail: no placeholder shows as an element
		if (keyed) {
			CHECK(stat(view, "rows_created") == 4);
		}

		// Removing a hidden row and a shown one.
		reversed.remove_at(3); // n0 (hidden)
		reversed.remove_at(0); // n3 (hidden)
		view->notify_changed("items");
		view->update_now();
		CHECK(row_texts(view) == Vector<String>({ "n2", "n1" }));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Binding] new rows with a hidden bind:if inside do not make the next layout a full one (task 525)") {
	// A page turn: every key is new, so every row is made, and the elements their bind:if hides are out of the tree with their dirty bits
	// set. Those used to send the layout to the whole page; it must stay incremental, and place everything as a fresh view does.
	auto items_of = [](int p_from) {
		Array items;
		for (int i = p_from; i < p_from + 3; i++) {
			items.push_back(dict({ { "id", i }, { "name", String("n") + itos(i) }, { "show", i % 2 == 0 } }));
		}
		return items;
	};
	const String html = "<body style='margin:0'><div id='box' style='width:300px'><ul id='l' style='margin:0;padding:0'><template bind:for='item in items' bind:key='item.id'><li class='row' style='height:20px'><span class='mark' bind:if='item.show'>x</span><b bind:text='item.name'></b></li></template></ul><p id='tail'>end</p></div></body>";
	Dictionary model = dict({ { "items", items_of(0) } });
	HtmlView *view = make_view(html, model);
	REQUIRE(view->query_selector_all(".row").size() == 3);
	const uint32_t full = view->get_layout_tree().full_layouts;
	const uint32_t incremental = view->get_layout_tree().incremental_layouts;
	for (int turn = 1; turn <= 3; turn++) {
		model["items"] = items_of(turn * 10);
		view->notify_changed("items");
		view->update_now();
		CHECK(row_texts(view) == Vector<String>({ "xn" + itos(turn * 10), "n" + itos(turn * 10 + 1), "xn" + itos(turn * 10 + 2) }));
	}
	CHECK(stat(view, "rows_created") == 12);
	CHECK(view->get_layout_tree().full_layouts == full);
	CHECK(view->get_layout_tree().incremental_layouts == incremental + 3);

	// The same boxes as a view that was made with these rows.
	Dictionary fresh_model = dict({ { "items", items_of(30) } });
	HtmlView *fresh = make_view(html, fresh_model);
	for (const String &sel : Vector<String>({ ".row", ".mark", "#tail", "#box" })) {
		TypedArray<HtmlElement> a = view->query_selector_all(sel), b = fresh->query_selector_all(sel);
		REQUIRE(a.size() == b.size());
		for (int i = 0; i < a.size(); i++) {
			CHECK(Ref<HtmlElement>(a[i])->get_bounding_rect() == Ref<HtmlElement>(b[i])->get_bounding_rect());
		}
	}
	memdelete(fresh);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding][SceneTree] a view in the tree that is hidden flushes no bindings and runs no update until it is shown or asked (task 506)") {
	Array items;
	items.push_back(item(1, "A"));
	items.push_back(item(2, "B"));
	Dictionary model = dict({ { "n", 1 }, { "items", items } });
	HtmlView *view = make_view("<body><p id='n' bind:text='n'></p><ul><template bind:for='item in items' bind:key='item.id'><li class='row' bind:text='item.name'></li></template></ul></body>", model);
	view->set_manual_clock(true);
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->process_frame_for_test(0.016);
	CHECK(text_of(view, "n") == "1");
	const int64_t evaluations = stat(view, "evaluations");
	const int64_t rows = stat(view, "rows_created");
	const int64_t updates = view->get_paint_stats()["updates"];

	// Hidden: model changes only mark. Nothing is evaluated, built, laid out or painted, however many frames pass.
	view->hide();
	for (int i = 0; i < 4; i++) {
		model["n"] = 2 + i;
		items.push_back(item(10 + i, "C"));
		view->notify_changed("n");
		view->notify_changed("items");
		view->process_frame_for_test(0.016);
	}
	CHECK(stat(view, "evaluations") == evaluations);
	CHECK(stat(view, "rows_created") == rows);
	CHECK((int64_t)view->get_paint_stats()["updates"] == updates);
	CHECK(text_of(view, "n") == "1");

	// A script that asks gets the current page, still hidden.
	view->update_now();
	CHECK(text_of(view, "n") == "5");
	CHECK(row_texts(view).size() == 6);

	// Shown: the next frame catches up with what changed since.
	model["n"] = 9;
	view->notify_changed("n");
	view->process_frame_for_test(0.016);
	CHECK(text_of(view, "n") == "5");
	view->show();
	view->process_frame_for_test(0.016);
	CHECK(text_of(view, "n") == "9");
	CHECK((int64_t)view->get_paint_stats()["updates"] > updates);

	SceneTree::get_singleton()->get_root()->remove_child(view);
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

TEST_CASE("[HtmlUI][Binding][Console] a binding whose method notifies what it reads stops, and is named once (task 614)") {
	ScriptingOn scripting;
	// The method stops notifying after 2000 evaluations only so that a build without the fix ends the test instead of hanging.
	Variant model = make_object(
			"extends RefCounted\n"
			"var view\n"
			"var n = 0\n"
			"func shown():\n"
			"	n += 1\n"
			"	if n < 2000:\n"
			"		view.notify_changed('n')\n"
			"	return true\n");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	Object *model_object = model;
	model_object->set("view", Variant((Object *)view));
	view->set_model(model);
	{
		MessageCounter messages; // the engine's warning is expected
		view->load_html_string("<!DOCTYPE html><p id='p' bind:if=\"shown() and n >= 0\">x</p>");
		view->update_now();
		CHECK(messages.warnings == 1);
	}
	const int64_t evaluations = model_object->get("n");
	CHECK(evaluations < 200); // cut off at the cap, not run to the end
	REQUIRE(view->get_console().get_entries().size() == 1);
	const HtmlConsole::Entry &entry = view->get_console().get_entries()[0];
	CHECK(entry.level == HtmlConsole::LEVEL_WARNING);
	CHECK(entry.text.contains("did not settle"));
	CHECK(entry.text.contains("shown() and n >= 0")); // the binding
	CHECK(entry.element.contains("p")); // and its element

	// Asking again runs the loop again but says nothing more.
	view->notify_changed("n");
	view->update_now();
	CHECK(view->get_console().get_entries().size() == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a method that changes another value once, and tells the view, still updates what reads it (task 614)") {
	ScriptingOn scripting;
	Variant model = make_object(
			"extends RefCounted\n"
			"var view\n"
			"var m = 0\n"
			"var done = false\n"
			"func shown():\n"
			"	if not done:\n"
			"		done = true\n"
			"		m = 5\n"
			"		view.notify_changed('m')\n"
			"	return true\n");
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	Object *model_object = model;
	model_object->set("view", Variant((Object *)view));
	view->set_model(model);
	MessageCounter messages;
	view->load_html_string("<body><p bind:if='shown()'>x</p><b id='t' bind:text='m'></b></body>");
	view->update_now();
	CHECK(messages.warnings == 0);
	CHECK(view->get_console().get_entries().size() == 0);
	CHECK(text_of(view, "t") == "5");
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

// A model whose getters count their calls: `reads` is how many times the page's expressions ran a getter of the game's own script.
static const char *COUNTING_MODEL = R"(
extends RefCounted
var reads = 0
var flag = true
var _hp = 5
var _mp = 7
var node = null
var hp:
	get:
		reads += 1
		return _hp
var mp:
	get:
		reads += 1
		return _mp
)";

static int reads_of(const Variant &p_model) {
	return (int)p_model.get_validated_object()->get("reads");
}

static void reset_reads(const Variant &p_model) {
	p_model.get_validated_object()->set("reads", 0);
}

TEST_CASE("[HtmlUI][Binding] an expression reads each model path once per evaluation, a getter runs once (task 725)") {
	ScriptingOn scripting;
	const Variant model = make_object(COUNTING_MODEL);
	HtmlView *view = make_view("<body><i id='a'>{{ hp + 1 }}</i><i id='b' bind:text='hp + mp'></i><i id='c' bind:text='hp * hp + hp'></i><i id='d' bind:text='flag ? hp : mp'></i></body>", model);
	CHECK(text_of(view, "a") == "6");
	CHECK(text_of(view, "b") == "12");
	CHECK(text_of(view, "c") == "30");
	CHECK(text_of(view, "d") == "5");

	// `{{ hp + 1 }}` alone: one evaluation, one getter call (two before the change: the walk that observes read it again).
	Object *m = model.get_validated_object();
	HtmlView *one = make_view("<body><i id='a'>{{ hp + 1 }}</i></body>", model);
	reset_reads(model);
	one->notify_changed("hp");
	one->update_now();
	CHECK(reads_of(model) == 1);
	memdelete(one);

	// `hp + mp`: each once.
	HtmlView *two = make_view("<body><i id='b' bind:text='hp + mp'></i></body>", model);
	reset_reads(model);
	two->notify_changed();
	two->update_now();
	CHECK(reads_of(model) == 2);
	memdelete(two);

	// The same path three times in one text is read once.
	HtmlView *same = make_view("<body><i id='c' bind:text='hp * hp + hp'></i></body>", model);
	reset_reads(model);
	same->notify_changed();
	same->update_now();
	CHECK(reads_of(model) == 1);
	memdelete(same);

	// A conditional reads both of its sides (the one it does not take is read today too, by the walk that observes).
	HtmlView *cond = make_view("<body><i id='d' bind:text='flag ? hp : mp'></i></body>", model);
	reset_reads(model);
	cond->notify_changed();
	cond->update_now();
	CHECK(reads_of(model) == 2);
	CHECK(text_of(cond, "d") == "5");
	memdelete(cond);

	// And the values still follow the model.
	m->set("_hp", 9);
	view->notify_changed("hp");
	view->update_now();
	CHECK(text_of(view, "a") == "10");
	CHECK(text_of(view, "b") == "16");
	CHECK(text_of(view, "c") == "90");
	CHECK(text_of(view, "d") == "9");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] rows read an item's field once per evaluation (task 725)") {
	ScriptingOn scripting;
	const String item_source = "extends RefCounted\nvar reads = 0\nvar _v = 2\nvar v:\n\tget:\n\t\treads += 1\n\t\treturn _v\n";
	Array items;
	Vector<Variant> objects;
	for (int i = 0; i < 3; i++) {
		const Variant o = make_object(item_source);
		objects.push_back(o);
		items.push_back(o);
	}
	HtmlView *view = make_view("<body><i class='row' bind:for='it in items'>{{ it.v + it.v * 2 }}</i></body>", dict({ { "items", items } }));
	const Vector<String> texts = row_texts(view);
	REQUIRE(texts.size() == 3);
	CHECK(texts[0] == "6");
	CHECK(texts[2] == "6");
	int reads = 0;
	for (const Variant &o : objects) {
		reads += (int)o.get_validated_object()->get("reads");
	}
	CHECK(reads == 3); // one getter call a row (six before the change: each of the two paths, read twice)
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a path that does not resolve in an expression keeps its original errors, and a side not taken stays quiet (task 725)") {
	ScriptingOn scripting;
	const Variant model = make_object(COUNTING_MODEL);
	MessageCounter counter;
	HtmlView *view = make_view("<body><i id='a' bind:text='node ? node.name : \"none\"'></i><i id='b' bind:text='typo + 1'></i><i id='c' bind:text='\"x\" + hp'></i><i id='d' bind:text='hp.nope'></i><i id='e' bind:text='hp < 0 ? 1 : mp'></i></body>", model);
	CHECK(text_of(view, "a") == "none"); // `node.name` is not on a null node, and not taken
	CHECK(text_of(view, "e") == "7");
	CHECK(counter.warnings == 3); // typo, "x" + 5 and hp.nope, once each
	for (int i = 0; i < 4; i++) {
		view->notify_changed();
		view->update_now();
	}
	CHECK(counter.warnings == 3);
	CHECK(counter.errors == 0);
	memdelete(view);

	// The side not taken fails to resolve, so the original text runs: still no more reads than before (the taken path twice).
	HtmlView *guarded = make_view("<body><i id='g' bind:text='flag ? hp : node.name'></i></body>", model);
	CHECK(text_of(guarded, "g") == "5");
	reset_reads(model);
	guarded->notify_changed();
	guarded->update_now();
	CHECK(reads_of(model) <= 2);
	CHECK(text_of(guarded, "g") == "5");
	CHECK(counter.warnings == 3);
	memdelete(guarded);
}

// The timing job of task 725 (bq, machine media): a page of 360 bindings over a model whose getters are script calls, and a model that
// changes every frame. Set HTMLUI_BENCH=1 to run it for real (it prints `BENCH {...}`: microseconds a frame, median and 90th percentile
// of the binding pass, and of the pass with the update after it); without it the test runs a few frames, so a suite is not slowed.
TEST_CASE("[HtmlUI][Binding][BindingBench] benchmark: 360 bindings over script getters, a model that changes every frame (task 725)") {
	ScriptingOn scripting;
	const bool real = OS::get_singleton()->has_environment("HTMLUI_BENCH");
	const Variant model = make_object(R"(
extends RefCounted
var tick = 0
var _hp = 10
var _mp = 20
var _sp = 30
var _lvl = 4
var hp:
	get:
		return _hp
var mp:
	get:
		return _mp
var sp:
	get:
		return _sp
var lvl:
	get:
		return _lvl
var party = [{"hp": 3, "mp": 4}, {"hp": 5, "mp": 6}]
func step():
	tick += 1
	_hp = 10 + tick % 7
	_mp = 20 + tick % 5
)");
	String html = "<body>";
	for (int i = 0; i < 90; i++) {
		html += vformat("<i>{{ hp + mp * lvl }}</i><i bind:text=\"sp > 25 ? 'high' : 'low'\"></i><i bind:text=\"(sp + lvl) * 2 - mp\"></i><i bind:text=\"party[%d].hp + party[%d].mp + lvl\"></i>", i % 2, i % 2);
	}
	html += "</body>";
	HtmlView *view = make_view(html, model);
	Object *m = model.get_validated_object();
	const int warmup = real ? 60 : 2;
	const int frames = real ? 600 : 5;
	Vector<double> times; // the binding pass: every binding evaluated, the changed ones written into the document
	Vector<double> totals; // and the whole update, style, layout and paint included
	for (int f = 0; f < warmup + frames; f++) {
		m->call("step");
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->notify_changed();
		view->get_bindings().flush(*view);
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		if (f >= warmup) {
			times.push_back(double(t1 - t0));
			totals.push_back(double(t2 - t0));
		}
	}
	CHECK(stat(view, "evaluations") >= (int64_t)360 * (warmup + frames));
	if (real) {
		times.sort();
		totals.sort();
		print_line(vformat("BENCH {\"bind\":{\"p50\":%d,\"p90\":%d,\"evals\":%d},\"frame\":{\"p50\":%d,\"p90\":%d}}", (int64_t)times[times.size() / 2], (int64_t)times[times.size() * 9 / 10], (int64_t)stat(view, "evaluations"), (int64_t)totals[totals.size() / 2], (int64_t)totals[totals.size() * 9 / 10]));
	}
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
	view->free_detached_elements(); // the next frame: nothing holds it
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

	// One value changed, announced narrowly: the frame is the binding flush plus style and layout. The same with a full notify_changed()
	// (every binding re-evaluates, none writes). Each pair is a narrow update and then a full one, back to back, so whatever the machine
	// is doing lands on both; the smallest single call of each is kept (task 344): a call that was preempted shows how busy the machine
	// was, not what the update costs, and the smallest of 100 calls is the one that ran undisturbed. The sums of blocks of 20 calls that
	// stood here put a preempted block into the ratio and read 0.73 against its 0.70 limit once at a load of 30.
	const int PAIRS = 100;
	Vector<double> narrow_us, layout_us, full_us;
	for (int k = 0; k < PAIRS; k++) {
		Dictionary hot = items[500];
		hot["name"] = "changed " + itos(k);
		const uint64_t a = OS::get_singleton()->get_ticks_usec();
		view->notify_changed("items[500].name");
		view->get_bindings().flush(*view);
		const uint64_t b = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		const uint64_t c = OS::get_singleton()->get_ticks_usec();
		narrow_us.push_back(double(b - a));
		layout_us.push_back(double(c - a));
		const int64_t writes = stat(view, "dom_writes");
		const uint64_t d = OS::get_singleton()->get_ticks_usec();
		view->notify_changed();
		view->get_bindings().flush(*view);
		const uint64_t e = OS::get_singleton()->get_ticks_usec();
		full_us.push_back(double(e - d));
		CHECK(stat(view, "dom_writes") == writes);
	}
	const double bind_only = TestHtmlUITiming::smallest(narrow_us);
	const double with_layout = TestHtmlUITiming::smallest(layout_us);
	const double full = TestHtmlUITiming::smallest(full_us);
	// Poll mode: every frame compares all of them.
	const int N = 20;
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
			(t1 - t0) / 1000.0, (t2 - t1) / 1000.0, bind_only / 1000.0, with_layout / 1000.0, full / 1000.0, poll / (1000.0 * N)));
	// One value changed, announced narrowly, must cost well under announcing everything (which re-evaluates every binding): both are the
	// smallest of 100 calls taken here, in pairs, so a busy machine slows them alike (an absolute 2 ms was five times what a quiet one
	// takes). A narrow notify costs about a seventh of the full one (0.13 to 0.2 here, at a load of 1 and of 40 alike); one that
	// re-evaluates all the bindings costs all of it, and a narrow path that has slipped to a third of the full one is already a loss.
	CHECK_MESSAGE(bind_only * 20 < full * 7, vformat("a narrow notify_changed() took %.3f ms beside %.3f ms for a full one", bind_only / 1000.0, full / 1000.0));
	double slow = 1.0;
	if (TestHtmlUITiming::absolute_budget_applies("binding update", &slow)) {
		CHECK_LT(bind_only, 2000 * slow); // under 2 ms per frame: a frame is the point
	}
	memdelete(view);
}

// ---- Binding leftovers (task 212): handler arguments, {{ }}, bind:html, bare row variables, class name case ----

static Ref<GDScript> make_view_script(const String &p_body) {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\n" + p_body);
	REQUIRE(script->reload() == OK);
	return script;
}

static HtmlView *make_scripted_view(const Ref<GDScript> &p_script, const String &p_html, const Variant &p_model) {
	HtmlView *view = memnew(HtmlView);
	view->set_script(p_script);
	view->set_size(Size2(400, 300));
	view->set_model(p_model);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<HtmlElement> nth(HtmlView *p_view, const String &p_selector, int p_index) {
	TypedArray<HtmlElement> all = p_view->query_selector_all(p_selector);
	REQUIRE(p_index < all.size());
	return all[p_index];
}

TEST_CASE("[HtmlUI][Binding] on:click arguments are expressions over the row, $index and the model") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_view_script(
			"var picks = []\nvar removed = []\nvar misc = []\n"
			"func pick(id, i, up):\n\tpicks.append([id, i, up])\n"
			"func remove_row(i):\n\tremoved.append(i)\n"
			"func lit(a, b, c):\n\tmisc.append([a, b, c])\n"
			"func word(w):\n\tmisc.append(w)\n"
			"func two(arr, id):\n\tmisc.append([arr, id])\n"
			"func with_event(id, e):\n\tmisc.append([id, e.type])\n"
			"func sel(v):\n\tmisc.append(v)\n");
	Array items;
	items.push_back(dict({ { "id", 10 }, { "name", "ada" }, { "note", Variant() } }));
	items.push_back(dict({ { "id", 20 }, { "name", "bo" }, { "note", "hi" } }));
	items.push_back(dict({ { "id", 30 }, { "name", "cy" }, { "note", Variant() } }));
	Dictionary model = dict({ { "items", items }, { "selected", 20 } });
	HtmlView *view = make_scripted_view(script,
			"<body><template bind:for='item in items' bind:key='item.id'><div class='line'>"
			"<b class='row' on:click=\"pick(item.id, $index, item.name.to_upper())\">x</b>"
			"<i class='rm' on:click='remove_row($index)'>x</i>"
			"<u class='lit' on:click=\"lit(3, 'x, y', true)\">x</u>"
			"<s class='two' on:click='two([1, 2], item.id)'>x</s>"
			"<q class='ev' on:click='with_event(item.id)'>x</q>"
			"<em class='note' on:click='sel(item.note)'>x</em>"
			"<span class='model' on:click='sel(selected + item.id)'>x</span>"
			"</div></template><a id='plain' on:click='word(foo)'>x</a></body>",
			model);
	nth(view, ".row", 1)->click();
	Array picks = view->get("picks");
	REQUIRE(picks.size() == 1);
	CHECK(Array(picks[0]) == Array({ 20, 1, "BO" }));
	nth(view, ".rm", 2)->click();
	CHECK(Array(view->get("removed")) == Array({ 2 }));
	nth(view, ".lit", 0)->click();
	CHECK(Array(Array(view->get("misc"))[0]) == Array({ 3, "x, y", true }));
	nth(view, ".two", 2)->click(); // a comma inside brackets does not split the arguments
	CHECK(Array(Array(view->get("misc"))[1]) == Array({ Array({ 1, 2 }), 30 }));
	nth(view, ".ev", 0)->click(); // the event still comes after the expressions when the method takes one more
	CHECK(Array(Array(view->get("misc"))[2]) == Array({ 10, "click" }));
	nth(view, ".note", 0)->click(); // a null field is passed as null
	CHECK(Array(view->get("misc")).size() == 4);
	CHECK(Array(view->get("misc"))[3].get_type() == Variant::NIL);
	nth(view, ".note", 1)->click();
	CHECK(String(Array(view->get("misc"))[4]) == "hi");
	nth(view, ".model", 2)->click(); // the model is read when the click happens: 20 + 30
	CHECK(int(Array(view->get("misc"))[5]) == 50);
	model["selected"] = 100;
	nth(view, ".model", 0)->click();
	CHECK(int(Array(view->get("misc"))[6]) == 110);
	// A bare word that is no variable is still the text itself.
	view->get_element_by_id("plain")->click();
	CHECK(String(Array(view->get("misc"))[7]) == "foo");

	// $index follows a reorder: the row for id 30 moves to the front.
	Array reordered;
	reordered.push_back(items[2]);
	reordered.push_back(items[0]);
	reordered.push_back(items[1]);
	model["items"] = reordered;
	view->notify_changed("items");
	view->update_now();
	nth(view, ".rm", 0)->click();
	CHECK(Array(view->get("removed")) == Array({ 2, 0 }));
	nth(view, ".row", 0)->click();
	CHECK(Array(Array(view->get("picks"))[1]) == Array({ 30, 0, "CY" }));
	memdelete(view);
	script.unref();
}

TEST_CASE("[HtmlUI][Binding] on:click with nested rows sees the outer and the inner variable") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_view_script("var got = []\nfunc cell(g, m, i, j):\n\tgot.append([g, m, i, j])\n");
	Array groups;
	groups.push_back(dict({ { "name", "A" }, { "members", Array({ "a1", "a2" }) } }));
	groups.push_back(dict({ { "name", "B" }, { "members", Array({ "b1" }) } }));
	HtmlView *view = make_scripted_view(script,
			"<body><template bind:for='g, gi in groups'><template bind:for='m in g.members'>"
			"<p class='c' on:click='cell(g.name, m, gi, $index)'>x</p></template></template></body>",
			dict({ { "groups", groups } }));
	nth(view, ".c", 1)->click();
	nth(view, ".c", 2)->click();
	Array got = view->get("got");
	REQUIRE(got.size() == 2);
	CHECK(Array(got[0]) == Array({ "A", "a2", 0, 1 }));
	CHECK(Array(got[1]) == Array({ "B", "b1", 1, 0 }));
	memdelete(view);
	script.unref();
}

TEST_CASE("[HtmlUI][Binding] a handler argument that fails is reported once with file and line, and the method is not called") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_view_script("var calls = 0\nfunc pick(v):\n\tcalls += 1\nfunc bad(v):\n\tcalls += 1\n");
	Array items;
	items.push_back(dict({ { "id", 1 } }));
	MessageCounter counter;
	HtmlView *view = make_scripted_view(script,
			"<body>\n<template bind:for='item in items'>\n<b class='row' on:click='pick(item.nope)'>x</b>\n<i class='syntax' on:click='bad(item.id +)'>x</i>\n</template>\n"
			"<u id='nomodel' on:click='pick(missing.thing)'>x</u></body>",
			dict({ { "items", items } }));
	nth(view, ".row", 0)->click();
	CHECK(int(view->get("calls")) == 0);
	CHECK(counter.warnings == 1);
	CHECK(counter.last.contains("<string>:3:"));
	CHECK(counter.last.contains("on:click"));
	CHECK(counter.last.contains("item.nope"));
	nth(view, ".row", 0)->click();
	CHECK(counter.warnings == 1); // once per handler
	nth(view, ".syntax", 0)->click();
	CHECK(counter.warnings == 2);
	CHECK(counter.last.contains("<string>:4:"));
	CHECK(int(view->get("calls")) == 0);
	memdelete(view);
	script.unref();
}

TEST_CASE("[HtmlUI][Binding] {{ }} interpolates text and attributes, escaped, writing only what it touches") {
	Dictionary player = dict({ { "name", "Ada" }, { "nick", Variant() } });
	Dictionary model = dict({ { "player", player }, { "n", 3 }, { "cls", "hot" }, { "other", "x" } });
	HtmlView *view = make_view(
			"<body><p id='a'>Hello {{ player.name }}, you have {{ n }} items.</p>"
			"<p id='nick'>[{{ player.nick }}]</p>"
			"<p id='o' bind:text='other'></p>"
			"<a id='l' class='k {{ cls }}' title='Delete {{ player.name }}' data-n='{{ n }}'>link</a>"
			"<p id='q'>{{ \"}}\" }} and {{ {\"a\": {\"b\": 2}}[\"a\"][\"b\"] }}</p>"
			"<p id='mixed'>{{ n + 1 }}{{ n * 2 }}</p></body>",
			model);
	CHECK(text_of(view, "a") == "Hello Ada, you have 3 items.");
	CHECK(text_of(view, "nick") == "[]"); // null is empty
	CHECK(text_of(view, "q") == "}} and 2");
	CHECK(text_of(view, "mixed") == "46");
	Ref<HtmlElement> l = view->get_element_by_id("l");
	CHECK(l->get_attribute("title") == "Delete Ada");
	CHECK(l->get_attribute("data-n") == "3");
	CHECK(l->has_class("k"));
	CHECK(l->has_class("hot"));

	// Escaped: markup in the data is text.
	player["name"] = "<b>x</b>";
	view->notify_changed("player.name");
	view->update_now();
	CHECK(text_of(view, "a") == "Hello <b>x</b>, you have 3 items.");
	CHECK(view->query_selector("#a b").is_null());
	CHECK(l->get_attribute("title") == "Delete <b>x</b>");

	// One path changes: only the bindings that read it evaluate and write.
	const int64_t evaluations = stat(view, "evaluations");
	const int64_t writes = stat(view, "dom_writes");
	model["n"] = 4;
	view->notify_changed("n");
	view->update_now();
	CHECK(text_of(view, "a") == "Hello <b>x</b>, you have 4 items.");
	CHECK(l->get_attribute("data-n") == "4");
	CHECK(text_of(view, "mixed") == "58");
	CHECK(stat(view, "dom_writes") - writes == 3); // the two texts and the one attribute that read n
	CHECK(stat(view, "evaluations") - evaluations == 5); // `a` (two expressions), data-n (one), mixed (two); the ones that read `cls` or only `player` sleep
	// The same value again writes nothing.
	const int64_t writes2 = stat(view, "dom_writes");
	view->notify_changed("n");
	view->update_now();
	CHECK(stat(view, "dom_writes") == writes2);
	// The attribute the class interpolation made follows.
	model["cls"] = "cold";
	view->notify_changed("cls");
	view->update_now();
	CHECK(l->has_class("cold"));
	CHECK(!l->has_class("hot"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] {{ }} waits for a model, and is not interpolated where it is code or data") {
	HtmlView *view = make_view(
			"<body><p id='a'>Hi {{ who }}</p><code id='c'>{{ who }}</code><textarea id='t'>{{ who }}</textarea>"
			"<p id='b' bind:text='raw'></p><div id='host'><span id='s'>x</span></div></body>");
	CHECK(text_of(view, "a") == "Hi {{ who }}"); // no model: left as written
	view->set_model(dict({ { "who", "Ada" }, { "raw", "{{ who }}" } }));
	view->update_now();
	CHECK(text_of(view, "a") == "Hi Ada");
	CHECK(text_of(view, "c") == "{{ who }}");
	CHECK(view->get_element_by_id("t")->get_text_content() == "{{ who }}");
	// Text a binding wrote, or script set, is data: moving it around never makes it an expression.
	CHECK(text_of(view, "b") == "{{ who }}");
	view->get_element_by_id("s")->set_text_content("{{ who }}");
	Ref<HtmlElement> host = view->get_element_by_id("host");
	Ref<HtmlElement> holder = host->get_parent();
	holder->append_child(host); // re-inserted: scanned again
	view->get_element_by_id("b")->get_parent()->append_child(view->get_element_by_id("b"));
	view->update_now();
	CHECK(text_of(view, "s") == "{{ who }}");
	CHECK(text_of(view, "b") == "{{ who }}");
	// Markup that script makes with innerHTML is markup, so it interpolates like the page's own.
	host->set_inner_html("<em id='e'>by {{ who }}</em>");
	view->update_now();
	CHECK(text_of(view, "e") == "by Ada");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] {{ }} in rows reads the row, updates one row only, and reports errors with file and line") {
	Array items;
	for (int i = 0; i < 4; i++) {
		items.push_back(dict({ { "id", i }, { "name", "n" + itos(i) }, { "tags", Array({ "x", "y" }) } }));
	}
	Dictionary model = dict({ { "items", items } });
	HtmlView *view = make_view(
			"<body><template bind:for='item in items' bind:key='item.id'><div class='row' title='#{{ $index }} {{ item.name }}'>{{ item.name }}/{{ index }}"
			"<template bind:for='t in item.tags'><i class='tag'>{{ item.name }}{{ t }}</i></template></div></template></body>",
			model);
	CHECK(row_texts(view, ".row")[2] == "n2/2n2xn2y");
	CHECK(nth(view, ".row", 3)->get_attribute("title") == "#3 n3");
	const int64_t evaluations = stat(view, "evaluations");
	const int64_t writes = stat(view, "dom_writes");
	Dictionary changed_row = items[1];
	changed_row["name"] = "changed";
	view->notify_changed("items[1].name");
	view->update_now();
	CHECK(row_texts(view, ".row")[1] == "changed/1changedxchangedy");
	CHECK(nth(view, ".row", 1)->get_attribute("title") == "#1 changed");
	CHECK(row_texts(view, ".row")[0] == "n0/0n0xn0y");
	// Row 1's title, its text and its two tags: four writes. The other three rows evaluated nothing.
	CHECK(stat(view, "dom_writes") - writes == 4);
	CHECK(stat(view, "evaluations") - evaluations == 8); // row 1's title (2 expressions), text (2) and two tags (2 each); no other row
	memdelete(view);

	// Errors: a missing field, a syntax error and an unclosed `{{`; each warns once with the line, the text stays as written.
	MessageCounter counter;
	HtmlView *bad = make_view("<body>\n<p id='a'>one {{ player.gone }}</p>\n<p id='b'>two {{ 1 + }}</p>\n<p id='c'>three {{ n</p>\n<p id='d' title='x {{ nope.nope }}'>four</p>\n<p id='ok'>{{ n }}</p></body>",
			dict({ { "player", dict({ { "name", "Ada" } }) }, { "n", 5 } }));
	CHECK(counter.warnings == 4);
	CHECK(text_of(bad, "a") == "one {{ player.gone }}");
	CHECK(text_of(bad, "b") == "two {{ 1 + }}");
	CHECK(text_of(bad, "c") == "three {{ n");
	CHECK(text_of(bad, "ok") == "5");
	for (int i = 0; i < 3; i++) {
		bad->notify_changed();
		bad->update_now();
	}
	CHECK(counter.warnings == 4);
	memdelete(bad);

	MessageCounter first;
	HtmlView *line = make_view("<body>\n\n<p>x {{ player.gone }}</p></body>", dict({ { "player", dict({ { "name", "Ada" } }) } }));
	CHECK(first.warnings == 1);
	CHECK(first.last.contains("<string>:3:"));
	CHECK(first.last.contains("player.gone"));
	memdelete(line);
}

TEST_CASE("[HtmlUI][Binding] binding errors name the line of the attribute, rows included") {
	MessageCounter counter;
	HtmlView *view = make_view("<body>\n<i id='x' bind:text='missing.path'></i>\n<template bind:for='r in rows'>\n<b bind:text='r.nope'></b>\n</template></body>",
			dict({ { "rows", Array({ dict({ { "a", 1 } }) }) } }));
	CHECK(counter.warnings == 2);
	CHECK(counter.last.contains("<string>:4:"));
	memdelete(view);
	MessageCounter other;
	HtmlView *view2 = make_view("<body>\n\n\n<i bind:text='1 +'></i></body>", dict({ { "a", 1 } }));
	CHECK(other.last.contains("<string>:4:"));
	memdelete(view2);
}

TEST_CASE("[HtmlUI][Binding] bind:html shows sanitised markup and never scans it") {
	const String markup = String(
			"<b class='x'>Bold</b> and <i>it</i><script>bad()</script>"
			"<a href='javascript:alert(1)' onclick='x()' on:click='_evil' bind:text='n' style='color:red' id='y'>link</a>"
			"<a class='ok' href='https://example.com/a' title='t'>site</a><a class='anchor' href='#top'>top</a>"
			"<a class='sneaky' href=' Java\tScript:alert(1)'>s</a><a class='data' href='data:text/html,x'>d</a>"
			"<img class='im' src='res://icons/a.png' alt='A' onerror='z()'><img class='bad' src='file:///etc/passwd'>"
			"<my-comp id='comp'>custom</my-comp><form><input class='in'><button>b</button></form>"
			"<font>plain</font><!-- gone --><span class='sp' bind:text='n'>{{ n }}</span>");
	Dictionary model = dict({ { "desc", markup }, { "n", 7 }, { "raw", "<b>no</b>" } });
	ERR_PRINT_OFF; // the res:// image does not exist
	HtmlView *view = make_view("<body><div id='h' bind:html='desc'>fallback</div><p id='t' bind:text='raw'></p></body>", model);
	Ref<HtmlElement> h = view->get_element_by_id("h");
	REQUIRE(h.is_valid());
	CHECK(!h->get_text_content().contains("fallback"));
	REQUIRE(view->query_selector("#h b.x").is_valid());
	CHECK(view->query_selector("#h b.x")->get_text_content() == "Bold");
	CHECK(view->query_selector("#h i").is_valid());
	CHECK(view->query_selector("#h script").is_null());
	CHECK(!h->get_text_content().contains("bad()"));
	CHECK(view->query_selector("#h form").is_null());
	CHECK(view->query_selector("#h input").is_null());
	CHECK(view->query_selector("#h button").is_null());
	CHECK(view->query_selector("#comp").is_null());
	CHECK(!h->get_text_content().contains("custom")); // a component tag (any tag with a dash) goes with its content
	CHECK(h->get_text_content().contains("plain")); // any other tag that is not allowed is unwrapped: its text stays
	CHECK(!h->get_inner_html().contains("gone"));
	TypedArray<HtmlElement> links = view->query_selector_all("#h a");
	Ref<HtmlElement> js = links[0];
	for (const char *name : { "href", "onclick", "on:click", "bind:text", "style", "id" }) {
		CHECK(!js->has_attribute(name));
	}
	CHECK(js->get_text_content() == "link");
	CHECK(view->query_selector("#h a.ok")->get_attribute("href") == "https://example.com/a");
	CHECK(view->query_selector("#h a.ok")->get_attribute("title") == "t");
	CHECK(view->query_selector("#h a.anchor")->get_attribute("href") == "#top");
	CHECK(!view->query_selector("#h a.sneaky")->has_attribute("href"));
	CHECK(!view->query_selector("#h a.data")->has_attribute("href"));
	CHECK(view->query_selector("#h img.im")->get_attribute("src") == "res://icons/a.png");
	CHECK(view->query_selector("#h img.im")->get_attribute("alt") == "A");
	CHECK(!view->query_selector("#h img.im")->has_attribute("onerror"));
	CHECK(!view->query_selector("#h img.bad")->has_attribute("src"));
	// What is in it is never bound: not bind:text, not {{ }}, even when the page is scanned again.
	CHECK(!view->query_selector("#h .sp")->has_attribute("bind:text"));
	CHECK(view->query_selector("#h .sp")->get_text_content() == "{{ n }}");
	h->get_parent()->append_child(h);
	view->notify_changed();
	view->update_now();
	CHECK(view->query_selector("#h .sp")->get_text_content() == "{{ n }}");
	// bind:text stays text.
	CHECK(text_of(view, "t") == "<b>no</b>");
	CHECK(view->query_selector("#t b").is_null());

	// Replaced when the value changes, untouched when it does not, empty for null.
	const int64_t writes = stat(view, "dom_writes");
	model["desc"] = "<u>new</u>";
	view->notify_changed("desc");
	view->update_now();
	CHECK(view->query_selector("#h u").is_valid());
	CHECK(view->query_selector("#h b").is_null());
	CHECK(stat(view, "dom_writes") - writes == 1);
	view->notify_changed("desc");
	view->update_now();
	CHECK(stat(view, "dom_writes") - writes == 1);
	model["desc"] = Variant();
	view->notify_changed("desc");
	view->update_now();
	CHECK(h->get_text_content().is_empty());
	CHECK(h->get_inner_html().is_empty());

	// For comparison: the page's own innerHTML is the author's and is not cleaned.
	h->set_inner_html("<a id='z' on:click='_e' style='color:red'>x</a>");
	CHECK(view->get_element_by_id("z")->has_attribute("on:click"));
	ERR_PRINT_ON;
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] bind:html in a row, with a number and a missing field") {
	MessageCounter counter;
	Array items;
	items.push_back(dict({ { "d", "<b>one</b>" } }));
	items.push_back(dict({ { "d", 5 } }));
	items.push_back(dict({ { "other", 1 } }));
	HtmlView *view = make_view("<body><template bind:for='it in items'><div class='r' bind:html='it.d'></div></template></body>", dict({ { "items", items } }));
	CHECK(nth(view, ".r", 0)->get_inner_html() == "<b>one</b>");
	CHECK(nth(view, ".r", 1)->get_inner_html() == "5");
	CHECK(counter.warnings == 1); // the row without `d`
	Dictionary first_row = items[0];
	first_row["d"] = "<i>two</i>";
	view->notify_changed("items[0].d");
	view->update_now();
	CHECK(nth(view, ".r", 0)->get_inner_html() == "<i>two</i>");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] bind:value on a bare row variable writes the backing Array element") {
	Array names = Array({ "a", "b", "c" });
	Array numbers = Array({ 1, 2, 3 });
	Array flags = Array({ true, false });
	Dictionary model = dict({ { "names", names }, { "numbers", numbers }, { "flags", flags } });
	HtmlView *view = make_view(
			"<body><template bind:for='n in names'><input class='in' bind:value='n'><b class='out' bind:text='n'></b></template>"
			"<template bind:for='x in numbers'><input class='num' type='number' bind:value='x'></template>"
			"<template bind:for='f in flags'><input class='chk' type='checkbox' bind:checked='f'></template>"
			"<i id='all' bind:text='str(names)'></i><i id='sum' bind:text='numbers[0] + numbers[1] + numbers[2]'></i></body>",
			model);
	CHECK(row_texts(view, ".out") == Vector<String>({ "a", "b", "c" }));
	const int64_t rows = stat(view, "rows_created");
	Ref<HtmlElement> second = nth(view, ".in", 1);
	second->set_value("zed");
	second->dispatch_event(HtmlEvent::create("input", true));
	CHECK(String(names[1]) == "zed");
	CHECK(String(names[0]) == "a");
	view->update_now();
	CHECK(row_texts(view, ".out") == Vector<String>({ "a", "zed", "c" })); // the row's other bindings follow
	CHECK(text_of(view, "all") == "[\"a\", \"zed\", \"c\"]"); // so does everything that reads the list
	CHECK(stat(view, "rows_created") == rows); // no rows were rebuilt
	CHECK(stat(view, "write_backs") == 1);

	// The type of the element is kept.
	Ref<HtmlElement> third = nth(view, ".num", 2);
	third->set_value("40");
	third->dispatch_event(HtmlEvent::create("input", true));
	CHECK(numbers[2].get_type() == Variant::INT);
	CHECK(int(numbers[2]) == 40);
	view->update_now();
	CHECK(text_of(view, "sum") == "43");
	Ref<HtmlElement> chk = nth(view, ".chk", 1);
	chk->set_checked(true);
	chk->dispatch_event(HtmlEvent::create("change", true));
	CHECK(bool(flags[1]) == true);

	// After the list changed, a row writes to the place it holds now (an unkeyed list reuses rows by position).
	names.remove_at(0);
	view->notify_changed("names");
	view->update_now();
	Ref<HtmlElement> first = nth(view, ".in", 0);
	CHECK(first->get_value() == "zed");
	first->set_value("front");
	first->dispatch_event(HtmlEvent::create("input", true));
	CHECK(names.size() == 2);
	CHECK(String(names[0]) == "front");
	CHECK(String(names[1]) == "c");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] bind:value on a bare row variable: Packed arrays, nested rows, and what cannot be written") {
	PackedStringArray packed;
	packed.push_back("p");
	packed.push_back("q");
	Array grid = Array({ Array({ "a", "b" }), Array({ "c", "d" }) });
	Dictionary dictionary = dict({ { "k", "v" } });
	Dictionary model = dict({ { "packed", packed }, { "grid", grid }, { "dictionary", dictionary } });
	MessageCounter counter;
	HtmlView *view = make_view(
			"<body><template bind:for='p in packed'><input class='p' bind:value='p'></template>"
			"<template bind:for='row in grid'><template bind:for='cell in row'><input class='cell' bind:value='cell'><b class='c' bind:text='cell'></b></template></template>"
			"<template bind:for='k in dictionary'><input class='k' bind:value='k'></template>"
			"<template bind:for='s in packed.slice(0)'><input class='slice' bind:value='s'></template></body>",
			model);
	Ref<HtmlElement> q = nth(view, ".p", 1);
	q->set_value("QQ");
	q->dispatch_event(HtmlEvent::create("input", true));
	PackedStringArray now = model["packed"];
	CHECK(now[1] == "QQ"); // a Packed array is a value: the model got the changed copy
	CHECK(now[0] == "p");
	view->update_now();
	CHECK(nth(view, ".p", 1)->get_value() == "QQ");

	Ref<HtmlElement> cell = nth(view, ".cell", 2); // grid[1][0]
	cell->set_value("C!");
	cell->dispatch_event(HtmlEvent::create("input", true));
	CHECK(String(Array(grid[1])[0]) == "C!");
	CHECK(String(Array(grid[0])[0]) == "a");
	view->update_now();
	CHECK(row_texts(view, ".c") == Vector<String>({ "a", "b", "C!", "d" }));

	CHECK(counter.warnings == 0);
	nth(view, ".k", 0)->set_value("x");
	nth(view, ".k", 0)->dispatch_event(HtmlEvent::create("input", true));
	CHECK(counter.warnings == 1);
	CHECK(counter.last.contains("Dictionary"));
	CHECK(String(dictionary["k"]) == "v");
	nth(view, ".slice", 0)->set_value("x");
	nth(view, ".slice", 0)->dispatch_event(HtmlEvent::create("input", true));
	CHECK(counter.warnings == 2);
	CHECK(counter.last.contains("plain path"));
	CHECK(PackedStringArray(model["packed"])[0] == "p");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] bind:class.<name> keeps the case of the class name") {
	Dictionary model = dict({ { "on", true }, { "sel", false }, { "items", Array({ dict({ { "hot", true } }), dict({ { "hot", false } }) }) } });
	HtmlView *view = make_view(
			"<body><div id='c' class='base' bind:class.isActive='on' bind:class.Selected='sel' BIND:CLASS.camelCase='on'></div>"
			"<template bind:for='it in items'><p class='row' bind:class.isHot='it.hot'></p></template></body>",
			model);
	Ref<HtmlElement> c = view->get_element_by_id("c");
	CHECK(c->has_class("isActive"));
	CHECK(!c->has_class("isactive"));
	CHECK(c->has_class("camelCase"));
	CHECK(!c->has_class("Selected"));
	CHECK(view->query_selector(".isActive") == c);
	CHECK(nth(view, ".row", 0)->has_class("isHot"));
	CHECK(!nth(view, ".row", 1)->has_class("isHot"));
	CHECK(c->get_attribute("bind:class.isActive") == "on");
	CHECK(c->has_attribute("BIND:CLASS.isActive"));
	model["sel"] = true;
	model["on"] = false;
	view->notify_changed();
	view->update_now();
	CHECK(c->has_class("Selected"));
	CHECK(!c->has_class("isActive"));
	CHECK(!c->has_class("camelCase"));
	CHECK(c->has_class("base"));
	// Set from script after load, then removed.
	c->set_attribute("bind:class.fooBar", "sel");
	view->update_now();
	CHECK(c->has_class("fooBar"));
	c->remove_attribute("BIND:CLASS.fooBar");
	model["sel"] = false;
	view->notify_changed();
	view->update_now();
	CHECK(c->has_class("fooBar")); // removing a binding leaves what it applied, as before
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] benchmark: 1,000 rows with {{ }}, handler arguments and a bare row variable") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_view_script("var picked = 0\nfunc pick(id, i):\n\tpicked += id + i\n");
	Array items;
	Array names;
	for (int i = 0; i < 1000; i++) {
		items.push_back(dict({ { "id", i }, { "name", "item " + itos(i) }, { "qty", i % 7 } }));
		names.push_back("n" + itos(i));
	}
	Dictionary model = dict({ { "items", items }, { "names", names } });
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(400, 300));
	view->set_model(model);
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	view->load_html_string("<body><template bind:for='it in items' bind:key='it.id'><div class='row' title='{{ it.name }}' on:click='pick(it.id, $index)'><span>{{ it.name }}</span><b>{{ it.qty }} left</b></div></template>"
						   "<template bind:for='n in names'><input class='in' bind:value='n'></template></body>");
	view->get_bindings().flush(*view);
	const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
	view->update_now();
	REQUIRE(view->query_selector_all(".row").size() == 1000);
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
	CHECK(String(nth(view, ".row", 500)->get_attribute("title")) == "changed 19");
	Ref<HtmlElement> row = nth(view, ".row", 500);
	const uint64_t c0 = OS::get_singleton()->get_ticks_usec();
	for (int k = 0; k < N; k++) {
		row->click();
	}
	const uint64_t c1 = OS::get_singleton()->get_ticks_usec();
	CHECK(int(view->get("picked")) == N * 1000);
	Ref<HtmlElement> in = nth(view, ".in", 700);
	const uint64_t w0 = OS::get_singleton()->get_ticks_usec();
	for (int k = 0; k < N; k++) {
		in->set_value("v" + itos(k));
		in->dispatch_event(HtmlEvent::create("input", true));
		view->get_bindings().flush(*view);
	}
	const uint64_t w1 = OS::get_singleton()->get_ticks_usec();
	CHECK(String(names[700]) == "v19");
	print_line(vformat("[HtmlUI][Binding] 1000 rows with {{ }} and handlers: build %.1f ms; one value changed: binding update %.3f ms, with style and layout %.3f ms; a click with expression arguments %.3f ms; a bare-variable write-back %.3f ms",
			(t1 - t0) / 1000.0, bind_only / (1000.0 * N), with_layout / (1000.0 * N), (c1 - c0) / (1000.0 * N), (w1 - w0) / (1000.0 * N)));
	// One value changed must cost a small part of building the same rows (a binding update that re-evaluated them all would cost about as
	// much), both taken here and now: an absolute 2 ms failed whenever the machine was busy, at 5 times what a quiet one takes. It is
	// a fortieth of the build; an eighth leaves room for noise. The 2 ms stays, where the machine is not starved: a frame is the point.
	const double bind_us = bind_only / double(N);
	const double build_us = double(t1 - t0);
	CHECK_MESSAGE(bind_us < build_us / 8.0, vformat("one changed value took %.3f ms to bind beside %.1f ms to build all the rows", bind_us / 1000.0, build_us / 1000.0));
	double slow = 1.0;
	if (TestHtmlUITiming::absolute_budget_applies("binding update", &slow)) {
		CHECK_LT(bind_us, 2000 * slow);
	}
	memdelete(view);
	script.unref();
}

// ---- Binding leftovers (task 251): $event, handlers on the model, calls in handler arguments, components, custom property names ----

TEST_CASE("[HtmlUI][Binding] $event in a handler argument is the event, alone or inside an expression, in a row too") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_view_script(
			"var got = []\n"
			"func ev(e):\n\tgot.append([e.type, e.target.get_attribute('id')])\n"
			"func mixed(id, t, k):\n\tgot.append([id, t, k])\n"
			"func quoted(a, b):\n\tgot.append([a, b])\n");
	Array items;
	items.push_back(dict({ { "id", 7 } }));
	HtmlView *view = make_scripted_view(script,
			"<body><b id='one' on:click='ev($event)'>x</b>"
			"<template bind:for='item in items'><i class='r' on:click='mixed(item.id, $event.type, $event.type + \"!\")'>x</i></template>"
			"<u id='q' on:click=\"quoted('$event', $event.type)\">x</u></body>",
			dict({ { "items", items } }));
	view->get_element_by_id("one")->click();
	nth(view, ".r", 0)->click();
	view->get_element_by_id("q")->click();
	Array got = view->get("got");
	REQUIRE(got.size() == 3);
	CHECK(Array(got[0]) == Array({ "click", "one" }));
	CHECK(Array(got[1]) == Array({ 7, "click", "click!" }));
	CHECK(Array(got[2]) == Array({ "$event", "click" })); // inside quotes it is the text
	memdelete(view);
	script.unref();
}

TEST_CASE("[HtmlUI][Binding] a handler the view's script lacks is found on the model, nearest first, after every older target") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_view_script("var from_view = []\nfunc shared():\n\tfrom_view.append('view')\n");
	const String model_source =
			"extends RefCounted\n"
			"var calls = []\n"
			"var tag = 'view model'\n"
			"func shared():\n\tcalls.append('model')\n"
			"func add(n):\n\tcalls.append(n)\n"
			"func who():\n\tcalls.append(tag)\n";
	MessageCounter counter;
	Variant model = make_object(model_source);
	Variant inner = make_object(model_source);
	Object::cast_to<RefCounted>((Object *)inner)->set("tag", "element model");
	HtmlView *view = make_scripted_view(script,
			"<body><a id='a' on:click='add(5)'>x</a><a id='s' on:click='shared'>x</a><div id='box'><a id='w' on:click='who'>x</a></div><a id='n' on:click='nope'>x</a></body>",
			model);
	Object *vm = model.get_validated_object();
	view->get_element_by_id("a")->click();
	CHECK(Array(vm->get("calls")) == Array({ 5 }));
	// The view's own script has `shared`, so the model's is not called.
	view->get_element_by_id("s")->click();
	CHECK(Array(view->get("from_view")) == Array({ "view" }));
	CHECK(Array(vm->get("calls")) == Array({ 5 }));
	// A model set on an element is nearer than the view's.
	view->get_element_by_id("w")->click();
	CHECK(Array(vm->get("calls")) == Array({ 5, "view model" }));
	view->get_element_by_id("box")->set_model(inner);
	view->get_element_by_id("w")->click();
	CHECK(Array(inner.get_validated_object()->get("calls")) == Array({ "element model" }));
	CHECK(Array(vm->get("calls")) == Array({ 5, "view model" }));
	// The view's model replaced later: the next click goes to the new one.
	Variant other = make_object(model_source);
	view->set_model(other);
	view->get_element_by_id("a")->click();
	CHECK(Array(other.get_validated_object()->get("calls")) == Array({ 5 }));
	CHECK(Array(vm->get("calls")) == Array({ 5, "view model" }));
	// No model has it: one warning, told when the page loaded (task 637), not one per click.
	view->get_element_by_id("n")->click();
	view->get_element_by_id("n")->click();
	CHECK(counter.warnings == 1);
	CHECK(counter.last.contains("no such method 'nope'"));
	memdelete(view);
	script.unref();
}

// An autoload for the receiver tests: a scripted node under /root, registered in Project Settings like a real one, removed again.
struct TestAutoload {
	::Node *node = nullptr;
	Ref<GDScript> script;
	TestAutoload(const String &p_name, const String &p_source) {
		script.instantiate();
		script->set_source_code(p_source);
		REQUIRE(script->reload() == OK);
		node = memnew(::Node);
		node->set_name(p_name);
		node->set_script(script);
		SceneTree::get_singleton()->get_root()->add_child(node);
		ProjectSettings::AutoloadInfo info;
		info.name = p_name;
		info.path = "res://" + p_name + ".gd";
		info.is_singleton = true;
		ProjectSettings::get_singleton()->add_autoload(info);
	}
	~TestAutoload() {
		ProjectSettings::get_singleton()->remove_autoload(node->get_name());
		SceneTree::get_singleton()->get_root()->remove_child(node);
		memdelete(node);
	}
};

TEST_CASE("[HtmlUI][Binding][SceneTree] a handler calls a method on an autoload, an engine singleton, a unique node, the tree or a value") {
	ScriptingOn scripting;
	TestAutoload gm("TestGm",
			"extends Node\n"
			"var calls = []\n"
			"var scenes = {'game': 'G'}\n"
			"func load_scene(s, fade: float = 1.0):\n\tcalls.append([s, fade])\n"
			"func untyped_optional(s, e = null):\n\tcalls.append([s, e is HtmlEvent])\n"
			"func with_event(s, e):\n\tcalls.append([s, e.type])\n");
	Ref<GDScript> script = make_view_script("var seen = []\nvar items = [1, 2]\nfunc note(v):\n\tseen.append(v)\n");
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(400, 300));
	SceneTree::get_singleton()->get_root()->add_child(view);
	::Node *child = memnew(::Node);
	child->set_name("Child");
	view->add_child(child);
	child->set_owner(view);
	child->set_unique_name_in_owner(true);
	view->load_html_string(
			"<body><b id='a' on:click='TestGm.load_scene(TestGm.scenes.game)'>x</b>"
			"<b id='f' on:click=\"TestGm.load_scene('menu', 0.5)\">x</b>"
			"<b id='e' on:click=\"TestGm.with_event('w')\">x</b>"
			"<b id='o' on:click=\"TestGm.untyped_optional('o')\">x</b>"
			"<b id='n' on:click=\"note(TestGm.scenes['game'])\">x</b>"
			"<b id='t' on:click='items.clear()'>x</b>"
			"<b id='u' on:click=\"%Child.set_meta('hit', 3)\">x</b>"
			"<b id='g' on:click=\"get_tree().root.set_meta('html_tree_hit', 1)\">x</b>"
			"<b id='s' on:click=\"Engine.set_meta('html_engine_hit', 2)\">x</b>"
			"<b id='m' on:click='TestGm.nope()'>x</b>"
			"<b id='z' on:click='Nobody.go()'>x</b>"
			"<i id='bt' bind:text='TestGm.scenes.game'></i></body>");
	view->update_now();
	Object *g = gm.node;
	view->get_element_by_id("a")->click();
	view->get_element_by_id("f")->click();
	view->get_element_by_id("e")->click();
	view->get_element_by_id("o")->click();
	// A typed float left to its default does not get the event; an untyped parameter does, as it always has.
	CHECK(Array(g->get("calls")) == Array({ Array({ "G", 1.0 }), Array({ "menu", 0.5 }), Array({ "w", "click" }), Array({ "o", true }) }));
	view->get_element_by_id("n")->click();
	CHECK(Array(view->get("seen")) == Array({ "G" }));
	view->get_element_by_id("t")->click(); // a member of the view's script, a built-in method
	CHECK(Array(view->get("items")).is_empty());
	view->get_element_by_id("u")->click();
	CHECK(int(child->get_meta("hit", 0)) == 3);
	Window *root = SceneTree::get_singleton()->get_root();
	view->get_element_by_id("g")->click();
	CHECK(int(root->get_meta("html_tree_hit", 0)) == 1);
	root->remove_meta("html_tree_hit");
	view->get_element_by_id("s")->click();
	Object *engine = Engine::get_singleton()->get_singleton_object("Engine"); // the script-facing Engine
	CHECK(int(engine->get_meta("html_engine_hit", 0)) == 2);
	engine->remove_meta("html_engine_hit");
	{
		MessageCounter counter;
		view->get_element_by_id("m")->click(); // no such method: told once, nothing called
		view->get_element_by_id("m")->click();
		view->get_element_by_id("z")->click(); // no such target
		CHECK(counter.warnings == 2);
	}
	CHECK(Array(g->get("calls")).size() == 4);
	// A binding reads an autoload by name, with no model at all.
	CHECK(text_of(view, "bt") == "G");
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
	script.unref();
}

TEST_CASE("[HtmlUI][Binding][SceneTree] a model member wins over an autoload of the same name; an autoload not running is no error in a binding") {
	ScriptingOn scripting;
	{
		TestAutoload gm("TestGm", "extends Node\nvar label = 'autoload'\n");
		HtmlView *view = make_view("<body><i id='b' bind:text='TestGm'></i></body>", dict({ { "TestGm", "model" } }));
		CHECK(text_of(view, "b") == "model");
		memdelete(view);
		HtmlView *plain = make_view("<body><i id='a' bind:text='TestGm.label'></i></body>");
		CHECK(text_of(plain, "a") == "autoload");
		memdelete(plain);
	}
	// Registered but not in the tree (the editor's preview): nothing to show, no warning.
	ProjectSettings::AutoloadInfo info;
	info.name = "TestGhost";
	info.path = "res://ghost.gd";
	info.is_singleton = true;
	ProjectSettings::get_singleton()->add_autoload(info);
	MessageCounter counter;
	HtmlView *view = make_view("<body><i id='a' bind:text='TestGhost.label'></i></body>");
	CHECK(text_of(view, "a") == "");
	CHECK(counter.warnings == 0);
	memdelete(view);
	ProjectSettings::get_singleton()->remove_autoload("TestGhost");
}

TEST_CASE("[HtmlUI][Binding] a handler argument may call methods that change the model; a binding still may not") {
	ScriptingOn scripting;
	Ref<GDScript> script = make_view_script("var seen = []\nfunc take(v):\n\tseen.append(v)\n");
	Array queue = Array({ 1, 2, 3, 4 });
	Dictionary model = dict({ { "queue", queue } });
	MessageCounter counter;
	HtmlView *view = make_scripted_view(script,
			"<body><b id='b' on:click='take(queue.pop_front())'>x</b><i id='i' bind:text='queue.pop_back()'></i><u id='u' bind:text='queue.size()'></u></body>",
			model);
	CHECK(queue.size() == 4); // the binding's pop_back() was refused, size() is allowed
	CHECK(counter.warnings >= 1);
	CHECK(text_of(view, "u") == "4");
	view->get_element_by_id("b")->click();
	view->get_element_by_id("b")->click();
	CHECK(Array(view->get("seen")) == Array({ 1, 2 }));
	CHECK(queue == Array({ 3, 4 }));
	memdelete(view);
	script.unref();
}

// A binding is meant to read. Expression refuses what it can tell is not a read (a built-in type's non-const method, a native
// object's non-const method, free()), but a script method has no const flag in GDScript, so one that changes the model runs, once per
// evaluation, and re-evaluates whatever reads what it changed. This pins that, so the documented limit cannot drift unnoticed.
TEST_CASE("[HtmlUI][Binding] a binding refuses native writes, but runs a script method that writes (documented, not checked)") {
	ScriptingOn scripting;
	Variant model = make_object(
			"extends RefCounted\n"
			"var count = 0\n"
			"var tag = 'x'\n"
			"func bump():\n\tcount += 1\n\treturn count\n"
			"func peek():\n\treturn count\n");
	Object *m = model.get_validated_object();
	MessageCounter counter;
	HtmlView *view = make_view("<body><b id='native' bind:text='set(\"tag\", \"y\")'></b><i id='free' bind:text='free()'></i><u id='bump' bind:text='bump()'></u><s id='peek' bind:text='peek()'></s></body>", model);
	CHECK(m->get("tag") == Variant("x")); // set() is a native non-const method of Object: refused
	CHECK(counter.warnings >= 2); // set() and free(), each reported
	CHECK(text_of(view, "peek") == "1"); // the script method ran, and peek() read what it left behind
	CHECK(int(m->get("count")) == 1);
	const int after_first = m->get("count");
	for (int i = 0; i < 5; i++) {
		view->update_now();
	}
	CHECK_MESSAGE(int(m->get("count")) == after_first, "an idle view does not evaluate the binding again");
	view->notify_changed("count"); // whoever reads count (peek) is evaluated again; bump() itself reads nothing the model announces
	view->update_now();
	CHECK(text_of(view, "peek") == String::num_int64(int(m->get("count"))));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Binding] a component template interpolates {{ }} and passes expression arguments from its own script") {
	ScriptingOn scripting;
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(
			"extends RefCounted\n"
			"var label = 'from component'\n"
			"var picks = []\n"
			"var nums = [4, 5]\n"
			"func pick(l, t, i):\n\tpicks.append([l, t, i])\n");
	REQUIRE(script->reload() == OK);
	HtmlView::register_component_source("bind-chip",
			"<span class='l' title='{{ label }}!'>{{ label }} ({{ label.length() }})</span>"
			"<div class='rows'><template bind:for='n in nums'><i class='r' on:click='pick(label, $event.type, n * $index)'>x</i></template></div>",
			script);
	{
		HtmlView *view = make_view("<body><bind-chip id='a'></bind-chip><b id='page'>{{ label }}</b></body>", dict({ { "label", "page model" } }));
		Ref<HtmlElement> a = view->get_element_by_id("a");
		CHECK(a->query_selector(".l")->get_text_content() == "from component (14)");
		CHECK(a->query_selector(".l")->get_attribute("title") == "from component!");
		CHECK(text_of(view, "page") == "page model");
		TypedArray<HtmlElement> chips = a->query_selector_all(".r");
		REQUIRE(chips.size() == 2);
		Ref<HtmlElement> second = chips[1];
		second->click();
		Object *comp = a->get_component().ptr();
		Array picks = comp->get("picks");
		REQUIRE(picks.size() == 1);
		CHECK(Array(picks[0]) == Array({ "from component", "click", 5 })); // the component's label, not the page's
		comp->set("label", "changed");
		a->notify_changed("label");
		view->update_now();
		CHECK(a->query_selector(".l")->get_text_content() == "changed (7)");
		memdelete(view);
	}
	HtmlView::unregister_component("bind-chip");
}

TEST_CASE("[HtmlUI][Binding] bind:style.--Custom keeps the case of the custom property") {
	Dictionary model = dict({ { "c", "red" }, { "w", 12 } });
	HtmlView *view = make_view(
			"<body><div id='d' bind:style.--MyColor='c' BIND:STYLE.--Gap.px='w' bind:style.COLOR='c'></div></body>",
			model);
	Ref<HtmlElement> d = view->get_element_by_id("d");
	CHECK(d->get_style("--MyColor") == "red");
	CHECK(d->get_attribute("style").contains("--MyColor: red")); // written under the name as spelled, not lower-cased
	CHECK_FALSE(d->get_attribute("style").contains("--mycolor"));
	CHECK(d->get_style("--Gap") == "12px");
	CHECK(d->get_style("color") == "red"); // an ordinary property is still case-insensitive
	CHECK(d->has_attribute("bind:style.--MyColor"));
	model["c"] = "blue";
	view->notify_changed();
	view->update_now();
	CHECK(d->get_style("--MyColor") == "blue");
	d->set_attribute("bind:style.--Other", "c"); // from script
	view->update_now();
	CHECK(d->get_attribute("style").contains("--Other: blue"));
	memdelete(view);
}

} // namespace TestHtmlUIBinding
