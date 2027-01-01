/**************************************************************************/
/*  html_probe.cpp                                                        */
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

#include "html_probe.h"

#include <godot_cpp/classes/html_element.hpp>
#include <godot_cpp/classes/html_event.hpp>
#include <godot_cpp/classes/html_ui_tester.hpp>
#include <godot_cpp/classes/html_view.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

ProbeModel::ProbeModel() {
	for (int i = 1; i <= 2; i++) {
		Dictionary item;
		item["id"] = i;
		item["name"] = i == 1 ? "Lantern" : "Rope";
		items.push_back(item);
	}
}

void ProbeModel::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_gold", "gold"), &ProbeModel::set_gold);
	ClassDB::bind_method(D_METHOD("get_gold"), &ProbeModel::get_gold);
	ClassDB::bind_method(D_METHOD("set_selected", "selected"), &ProbeModel::set_selected);
	ClassDB::bind_method(D_METHOD("get_selected"), &ProbeModel::get_selected);
	ClassDB::bind_method(D_METHOD("set_items", "items"), &ProbeModel::set_items);
	ClassDB::bind_method(D_METHOD("get_items"), &ProbeModel::get_items);
	ClassDB::bind_method(D_METHOD("get_note_count"), &ProbeModel::get_note_count);
	ClassDB::bind_method(D_METHOD("get_last_event_type"), &ProbeModel::get_last_event_type);
	ClassDB::bind_method(D_METHOD("buy"), &ProbeModel::buy);
	ClassDB::bind_method(D_METHOD("select", "id"), &ProbeModel::select);
	ClassDB::bind_method(D_METHOD("note", "event"), &ProbeModel::note);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "gold"), "set_gold", "get_gold");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "selected"), "set_selected", "get_selected");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "items"), "set_items", "get_items");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "note_count"), "", "get_note_count");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "last_event_type"), "", "get_last_event_type");
}

void ProbeModel::buy() {
	gold -= 40;
}

void ProbeModel::select(int p_id) {
	selected = p_id;
}

void ProbeModel::note(const Variant &p_event) {
	note_count++;
	if (Object *o = p_event) {
		HtmlEvent *event = Object::cast_to<HtmlEvent>(o);
		if (event) {
			last_event_type = event->get_type();
		}
	}
}

void HtmlProbe::_bind_methods() {
	ClassDB::bind_method(D_METHOD("run"), &HtmlProbe::run);
}

void HtmlProbe::check(bool p_condition, const String &p_name, const String &p_detail) {
	if (!p_condition) {
		failures++;
	}
	UtilityFunctions::print(p_condition ? "CHECK ok   " : "CHECK FAIL ", p_name, p_condition || p_detail.is_empty() ? String() : String(" : ") + p_detail);
}

static const char *PAGE = R"HTML(
<h1 id="title">Shop</h1>
<p>Gold: <span id="gold">{{ gold }}</span></p>
<button id="buy" on:click="buy">Buy</button>
<button id="note" on:click="note">Note</button>
<ul>
	<template bind:for="item in items" bind:key="item.id">
		<li id="row{{ item.id }}" bind:class.selected="item.id == selected" on:click="select(item.id)">{{ item.name }}</li>
	</template>
</ul>
)HTML";

int HtmlProbe::run() {
	failures = 0;

	// The class is made, sized, put in the tree and given a page like any other Control.
	HtmlView *view = memnew(HtmlView);
	view->set_size(Vector2(800, 600));
	add_child(view);
	view->load_html_string(PAGE);
	view->process_frame_for_test(0.016);

	Ref<HtmlElement> title = view->get_element_by_id("title");
	check(title.is_valid(), "get_element_by_id finds the heading");
	check(title.is_valid() && title->get_text_content() == "Shop", "get_text_content reads the heading", title.is_valid() ? String(title->get_text_content()) : String());
	check(view->query_selector_all("li").size() == 0, "no rows before a model is set");

	// A native object as the model: properties read in {{ }}, handlers found by their bound names.
	Ref<ProbeModel> model;
	model.instantiate();
	view->set_model(model);
	view->process_frame_for_test(0.016);
	Ref<HtmlElement> gold = view->get_element_by_id("gold");
	check(gold.is_valid() && gold->get_text_content() == "120", "{{ gold }} reads a bound property of a C++ model", gold.is_valid() ? String(gold->get_text_content()) : String());
	check(view->query_selector_all("li").size() == 2, "bind:for makes a row for each item of a C++ model's Array", String::num_int64(view->query_selector_all("li").size()));

	Ref<HtmlElement> buy = view->get_element_by_id("buy");
	buy->click();
	view->process_frame_for_test(0.016);
	check(model->get_gold() == 80, "on:click=\"buy\" calls the model's bound method", String::num_int64(model->get_gold()));
	view->notify_changed("gold");
	view->process_frame_for_test(0.016);
	check(gold->get_text_content() == "80", "notify_changed(\"gold\") updates the text", String(gold->get_text_content()));

	Ref<HtmlElement> row2 = view->get_element_by_id("row2");
	check(row2.is_valid(), "a row's id is bound");
	if (row2.is_valid()) {
		row2->click();
		view->process_frame_for_test(0.016);
	}
	check(model->get_selected() == 2, "on:click=\"select(item.id)\" passes the row's value", String::num_int64(model->get_selected()));
	view->notify_changed("selected");
	view->process_frame_for_test(0.016);
	check(row2.is_valid() && row2->has_class("selected"), "bind:class.selected follows the model");

	Ref<HtmlElement> note = view->get_element_by_id("note");
	note->click();
	view->process_frame_for_test(0.016);
	check(model->get_note_count() == 1 && model->get_last_event_type() == "click", "a handler with one parameter gets the HtmlEvent", model->get_last_event_type());

	// A Dictionary as the model needs no class at all.
	Dictionary data;
	data["gold"] = 7;
	data["items"] = Array();
	view->set_model(data);
	view->process_frame_for_test(0.016);
	check(view->get_element_by_id("gold")->get_text_content() == "7", "a Dictionary is a model too");
	check(view->query_selector_all("li").size() == 0, "an empty Array in a Dictionary model has no rows");

	// HtmlUITester: the game's own UI tests from C++.
	Ref<HtmlUITester> tester = HtmlUITester::from_html("<button id=\"b\" on:click=\"buy\">Buy</button><span id=\"g\">{{ gold }}</span>");
	Ref<ProbeModel> model2;
	model2.instantiate();
	tester->get_view()->set_model(model2);
	check(tester->click("#b"), "HtmlUITester.click from C++");
	check(model2->get_gold() == 80, "the tester's click ran the handler", String::num_int64(model2->get_gold()));

	view->queue_free();
	return failures;
}
