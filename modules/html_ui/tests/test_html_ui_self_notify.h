/**************************************************************************/
/*  test_html_ui_self_notify.h                                            */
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

#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/object/class_db.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/gdscript/gdscript_tokenizer.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_model.h"
#include "modules/html_ui/view/html_view.h"

// Models that notify themselves (task 654): HtmlModel and `@observable` (a setter the compiler makes, calling notify_property()), the
// narrow reading of a `property_changed(name)` signal, and the debug build's detector of a change nothing announced.

namespace TestHtmlUISelfNotify {

using namespace HtmlUI;

struct Messages {
	int warnings = 0;
	int errors = 0;
	String last;
	ErrorHandlerList handler;
	Messages() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~Messages() { remove_error_handler(&handler); }
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		Messages *self = (Messages *)p_self;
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

// An instance of a script made from source; p_path may end in .gdb for a braced script. Empty when it does not compile.
static Variant make_object(const String &p_source, const String &p_path = String()) {
	Ref<GDScript> script;
	script.instantiate();
	if (!p_path.is_empty()) {
		script->set_path(p_path, true);
	}
	script->set_source_code(p_source);
	if (script->reload() != OK) {
		return Variant();
	}
	Object *o = ClassDB::instantiate(script->get_instance_base_type());
	REQUIRE(o != nullptr);
	RefCounted *rc = Object::cast_to<RefCounted>(o);
	REQUIRE(rc != nullptr);
	Ref<RefCounted> ref(rc);
	o->set_script(script);
	return Variant(ref);
}

static HtmlView *make_view(const String &p_html, const Variant &p_model) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_model(p_model);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static int64_t stat(HtmlView *p_view, const String &p_name) {
	return (int64_t)p_view->get_binding_stats()[p_name];
}

static String text_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	return e.is_valid() ? e->get_text_content() : String("<missing>");
}

static const char *PLAYER = R"(
@observable
extends HtmlModel

var gold := 0
var hp := 10
var title := "Ada"
var _secret := 1

var affordable: bool:
	get:
		return gold >= 5

func earn(amount: int):
	gold += amount
)";

TEST_CASE("[HtmlUI][SelfNotify] a write to an @observable variable updates the bindings that read it, with no notify_changed()") {
	ScriptingOn scripting;
	const Variant model = make_object(PLAYER);
	REQUIRE(model.get_type() == Variant::OBJECT);
	Object *m = model.get_validated_object();
	HtmlView *view = make_view("<body><i id='g' bind:text='gold'></i><i id='h' bind:text='hp'></i><i id='t'>{{ title }}</i></body>", model);
	CHECK(text_of(view, "g") == "0");

	m->set("gold", 7); // from outside
	view->update_now();
	CHECK(text_of(view, "g") == "7");

	m->call("earn", 3); // from a method of the model: `gold += amount`
	view->update_now();
	CHECK(text_of(view, "g") == "10");

	m->set("title", "Bo");
	view->update_now();
	CHECK(text_of(view, "t") == "Bo");
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] only the bindings that read the property are evaluated") {
	ScriptingOn scripting;
	const Variant model = make_object(PLAYER);
	Object *m = model.get_validated_object();
	// Two bindings read gold, three read hp, and `gold > 0` is an expression over a path.
	HtmlView *view = make_view("<body><i id='g1' bind:text='gold'></i><i id='g2' bind:class.rich='gold > 100'></i><i id='h1' bind:text='hp'></i><i id='h2' bind:text='hp'></i><i id='h3'>{{ hp }}</i></body>", model);
	const int64_t before = stat(view, "evaluations");
	m->set("gold", 5);
	view->update_now();
	CHECK(stat(view, "evaluations") - before == 2);
	const int64_t middle = stat(view, "evaluations");
	m->set("hp", 4);
	view->update_now();
	CHECK(stat(view, "evaluations") - middle == 3);
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] a derived property, a method call and a path through the model follow too") {
	ScriptingOn scripting;
	const Variant model = make_object(PLAYER);
	Object *m = model.get_validated_object();
	HtmlView *view = make_view("<body><i id='a' bind:text='affordable'></i><i id='b' bind:text=\"'yes' if affordable else 'no'\"></i></body>", model);
	CHECK(text_of(view, "a") == "false");
	m->set("gold", 9);
	view->update_now();
	CHECK(text_of(view, "a") == "true"); // `affordable` has a getter, no setter: every announcement of the model re-reads it
	CHECK(text_of(view, "b") == "yes");
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] an annotation on a variable marks that variable only; underscore names and own setters are left alone") {
	ScriptingOn scripting;
	const Variant model = make_object(R"(
extends HtmlModel

@observable var seen := 1
var unseen := 1
)");
	REQUIRE(model.get_type() == Variant::OBJECT);
	Object *m = model.get_validated_object();
	HtmlView *view = make_view("<body><i id='a' bind:text='seen'></i><i id='b' bind:text='unseen'></i></body>", model);
	m->set("unseen", 2);
	view->update_now();
	CHECK(text_of(view, "b") == "1"); // not marked: nothing announced it
	m->set("seen", 2);
	view->update_now();
	CHECK(text_of(view, "a") == "2");
	CHECK(text_of(view, "b") == "2"); // a variable that cannot announce itself is read again when its model announces anything

	// Underscore names are the script's own.
	const Variant hidden = make_object("@observable\nextends HtmlModel\nvar _own := 1\nvar shown := 1\n");
	REQUIRE(hidden.get_type() == Variant::OBJECT);
	Object *h = hidden.get_validated_object();
	HtmlView *second = make_view("<body><i id='a' bind:text='_own'></i><i id='b' bind:text='shown'></i></body>", hidden);
	h->set("_own", 2);
	second->update_now();
	CHECK(text_of(second, "a") == "1");
	h->set("shown", 2);
	second->update_now();
	CHECK(text_of(second, "b") == "2");
	memdelete(second);
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] @observable on a variable that has its own setter, or on a static one, is an error") {
	ScriptingOn scripting;
	ERR_PRINT_OFF;
	const Variant own = make_object("extends HtmlModel\n@observable var a := 0:\n\tset(v):\n\t\ta = v\n");
	const Variant stat_var = make_object("extends HtmlModel\n@observable static var a := 0\n");
	ERR_PRINT_ON;
	CHECK(own.get_type() == Variant::NIL);
	CHECK(stat_var.get_type() == Variant::NIL);
}

TEST_CASE("[HtmlUI][SelfNotify] a class that is not an HtmlModel says what is missing") {
	ScriptingOn scripting;
	ERR_PRINT_OFF;
	const Variant model = make_object("@observable\nextends RefCounted\nvar a := 0\n");
	ERR_PRINT_ON;
	CHECK(model.get_type() == Variant::NIL); // there is no notify_property() to call
}

static const char *ROW = R"(
@observable
extends HtmlModel

var label := ""
var count := 0
)";

TEST_CASE("[HtmlUI][SelfNotify] rows that are models: one row changes, one row is evaluated") {
	ScriptingOn scripting;
	const Variant model = make_object("@observable\nextends HtmlModel\nvar items := []\n");
	Object *m = model.get_validated_object();
	Array items;
	for (int i = 0; i < 5; i++) {
		const Variant row = make_object(ROW);
		REQUIRE(row.get_type() == Variant::OBJECT);
		row.get_validated_object()->set("label", vformat("row %d", i));
		row.get_validated_object()->set("count", i);
		items.push_back(row);
	}
	m->set("items", items);
	HtmlView *view = make_view("<body><ul><template bind:for='item in items' bind:key='item.label'><li class='r' bind:text='item.count'></li></template></ul><b id='n' bind:text='items.size()'></b></body>", model);
	CHECK(text_of(view, "n") == "5");
	const int64_t before = stat(view, "evaluations");
	Object *third = ((Variant)items[3]).get_validated_object();
	third->set("count", 40); // items[3].count = 40
	view->update_now();
	CHECK(stat(view, "evaluations") - before == 1);
	TypedArray<HtmlElement> rows = view->query_selector_all(".r");
	REQUIRE(rows.size() == 5);
	CHECK(Ref<HtmlElement>(rows[3])->get_text_content() == "40");
	CHECK(Ref<HtmlElement>(rows[2])->get_text_content() == "2");
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] an Array changed in place is announced with notify_property(); assigning a new one needs nothing") {
	ScriptingOn scripting;
	const Variant model = make_object(R"(
@observable
extends HtmlModel

var items := ["a", "b"]

func add(x):
	items.append(x)
	notify_property(&"items")
)");
	Object *m = model.get_validated_object();
	HtmlView *view = make_view("<body><template bind:for='item in items' bind:key='item'><i class='r' bind:text='item'></i></template><b id='n' bind:text='items.size()'></b></body>", model);
	CHECK(text_of(view, "n") == "2");
	m->call("add", "c");
	view->update_now();
	CHECK(text_of(view, "n") == "3");
	CHECK(view->query_selector_all(".r").size() == 3);
	m->set("items", Array({ "z" }));
	view->update_now();
	CHECK(text_of(view, "n") == "1");
	CHECK(view->query_selector_all(".r").size() == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] braced GDScript: the same annotation in a .gdb script") {
	if (!GDScriptTokenizer::is_braced_path("a.gdb")) {
		return; // a build without braced GDScript
	}
	ScriptingOn scripting;
	const Variant model = make_object("@observable\nextends HtmlModel\n\nvar gold := 0\n\nfunc earn(amount: int) {\n\tgold += amount\n}\n", "res://self_notify_model.gdb");
	REQUIRE(model.get_type() == Variant::OBJECT);
	Object *m = model.get_validated_object();
	HtmlView *view = make_view("<body><i id='g' bind:text='gold'></i></body>", model);
	m->call("earn", 4);
	view->update_now();
	CHECK(text_of(view, "g") == "4");
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] property_changed(name) from any object: a member with a setter is narrow, the rest is read as before") {
	ScriptingOn scripting;
	// `a` has a setter that announces itself; `b` is a plain variable the script announces by name; `c` is announced with something that is no name.
	const Variant model = make_object(R"(
extends RefCounted
signal property_changed(name)
var a = 1:
	set(v):
		a = v
		property_changed.emit(&"a")
var b = 1
var c = 1
func set_b(v):
	b = v
	property_changed.emit(&"b")
func set_c(v):
	c = v
	property_changed.emit(7)
)");
	Object *m = model.get_validated_object();
	HtmlView *view = make_view("<body><i id='a' bind:text='a'></i><i id='b' bind:text='b'></i><i id='c' bind:text='c'></i></body>", model);
	int64_t base = stat(view, "evaluations");
	m->set("a", 2);
	view->update_now();
	CHECK(text_of(view, "a") == "2");
	CHECK(stat(view, "evaluations") - base == 3); // the one that reads `a`, and the two that read members which cannot announce themselves
	base = stat(view, "evaluations");
	m->call("set_b", 2);
	view->update_now();
	CHECK(text_of(view, "b") == "2");
	CHECK(stat(view, "evaluations") - base == 2); // `b` has no setter: the bindings of members with none are read again, `a`'s is left alone
	base = stat(view, "evaluations");
	m->call("set_c", 2);
	view->update_now();
	CHECK(text_of(view, "c") == "2");
	CHECK(stat(view, "evaluations") - base == 3); // a first argument that is no name: everything, as `changed` does
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] 500 bindings: one @observable write costs the readers, the old announcement all of them") {
	ScriptingOn scripting;
	const Variant model = make_object("@observable\nextends HtmlModel\nvar gold := 0\nvar other := 0\n");
	Object *m = model.get_validated_object();
	String html = "<body>";
	for (int i = 0; i < 498; i++) {
		html += "<i bind:text='other'></i>";
	}
	html += "<i id='g1' bind:text='gold'></i><i id='g2' bind:text='gold'></i></body>";
	HtmlView *view = make_view(html, model);
	int64_t base = stat(view, "evaluations");
	m->set("gold", 1);
	view->update_now();
	CHECK(stat(view, "evaluations") - base == 2);
	base = stat(view, "evaluations");
	view->notify_changed(""); // what a model that announces "everything" costs
	view->update_now();
	CHECK(stat(view, "evaluations") - base == 500);
	memdelete(view);
}

// ---- The detector of a change nothing announced (debug builds) ----

#ifdef DEBUG_ENABLED
TEST_CASE("[HtmlUI][SelfNotify] debug builds: a bound value that changed without notify_changed() is warned about once, with its path") {
	ScriptingOn scripting;
	Dictionary player;
	player["gold"] = 1;
	Dictionary model;
	model["player"] = player;
	HtmlView *view = make_view("<body><i id='g' bind:text='player.gold'></i></body>", model);
	view->process_frame_for_test(0.016);
	{
		Messages messages;
		for (int i = 0; i < 4; i++) {
			view->process_frame_for_test(0.016);
		}
		CHECK(messages.warnings == 0); // nothing changed
		player["gold"] = 2; // no notify_changed
		for (int i = 0; i < 4; i++) {
			view->process_frame_for_test(0.016);
		}
		CHECK(messages.warnings == 1);
		CHECK(messages.last.contains("notify_changed(\"player.gold\")"));
		player["gold"] = 3;
		for (int i = 0; i < 4; i++) {
			view->process_frame_for_test(0.016);
		}
		CHECK(messages.warnings == 1); // once per binding
	}
	CHECK(text_of(view, "g") == "1"); // the detector only says so: the page is not changed
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] debug builds: a change that was announced, or made by a self-notifying model, is not warned about") {
	ScriptingOn scripting;
	Dictionary model;
	model["gold"] = 1;
	const Variant observable = make_object("@observable\nextends HtmlModel\nvar hp := 1\n");
	model["p"] = observable;
	HtmlView *view = make_view("<body><i id='g' bind:text='gold'></i><i id='h' bind:text='p.hp'></i></body>", model);
	Messages messages;
	for (int i = 0; i < 3; i++) {
		view->process_frame_for_test(0.016);
	}
	model["gold"] = 2;
	view->notify_changed("gold");
	observable.get_validated_object()->set("hp", 5);
	for (int i = 0; i < 6; i++) {
		view->process_frame_for_test(0.016);
	}
	CHECK(text_of(view, "g") == "2");
	CHECK(text_of(view, "h") == "5");
	CHECK(messages.warnings == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] debug builds: a row's path names its row, and html_ui/debug/warn_unnotified_changes turns the check off") {
	ScriptingOn scripting;
	Array items;
	for (int i = 0; i < 3; i++) {
		Dictionary d;
		d["id"] = i;
		d["count"] = i;
		items.push_back(d);
	}
	Dictionary model;
	model["items"] = items;
	HtmlView *view = make_view("<body><template bind:for='item in items' bind:key='item.id'><i class='r' bind:text='item.count'></i></template></body>", model);
	for (int i = 0; i < 3; i++) {
		view->process_frame_for_test(0.016);
	}
	{
		Messages messages;
		Dictionary second = items[1];
		second["count"] = 9;
		for (int i = 0; i < 6; i++) {
			view->process_frame_for_test(0.016);
		}
		CHECK(messages.warnings == 1);
		CHECK(messages.last.contains("items[1].count"));
	}
	ProjectSettings::get_singleton()->set_setting("html_ui/debug/warn_unnotified_changes", false);
	{
		Messages messages;
		Dictionary third = items[2];
		third["count"] = 9;
		for (int i = 0; i < 6; i++) {
			view->process_frame_for_test(0.016);
		}
		CHECK(messages.warnings == 0);
	}
	ProjectSettings::get_singleton()->set_setting("html_ui/debug/warn_unnotified_changes", true);
	memdelete(view);
}

TEST_CASE("[HtmlUI][SelfNotify] debug builds: the detector's evaluations are not counted, and poll mode is left alone") {
	Dictionary model;
	model["a"] = 1;
	HtmlView *view = make_view("<body><i id='a' bind:text='a'></i></body>", model);
	const int64_t base = stat(view, "evaluations");
	for (int i = 0; i < 10; i++) {
		view->process_frame_for_test(0.016);
	}
	CHECK(stat(view, "evaluations") == base);
	view->set_bind_poll(true);
	Messages messages;
	model["a"] = 2;
	for (int i = 0; i < 4; i++) {
		view->process_frame_for_test(0.016);
	}
	CHECK(messages.warnings == 0);
	CHECK(text_of(view, "a") == "2");
	memdelete(view);
}
// A component that edits, in place, the data its host's `bind:attr.nodes` was given (the kit's <ui-tree>): HtmlElement.notify_bound_changed().
static HtmlView *make_handed_data_view(const Array &p_items) {
	Dictionary model;
	model["items"] = p_items;
	return make_view("<body><div id='host' bind:attr.data-nodes='items'></div><i id='second' bind:text='items[1].name'></i><template bind:for='item in items' bind:key='item.id'><i class='r' bind:text='item.name'></i></template></body>", model);
}

static Array make_handed_items() {
	Array items;
	for (int i = 0; i < 2; i++) {
		Dictionary d;
		d["id"] = i;
		d["name"] = String("n") + itos(i);
		items.push_back(d);
	}
	return items;
}

TEST_CASE("[HtmlUI][SelfNotify] a component's in-place edit of the data it was handed is announced with notify_bound_changed()") {
	// Control: the same edit with no announcement is the bug the detector finds.
	{
		Array items = make_handed_items();
		HtmlView *view = make_handed_data_view(items);
		for (int i = 0; i < 3; i++) {
			view->process_frame_for_test(0.016);
		}
		Messages messages;
		Dictionary second = items[1];
		second["name"] = "changed";
		for (int i = 0; i < 8; i++) {
			view->process_frame_for_test(0.016);
		}
		CHECK(messages.warnings > 0);
		CHECK(text_of(view, "second") == "n1");
		memdelete(view);
	}
	Array items = make_handed_items();
	HtmlView *view = make_handed_data_view(items);
	for (int i = 0; i < 3; i++) {
		view->process_frame_for_test(0.016);
	}
	Ref<HtmlElement> host = view->get_element_by_id("host");
	REQUIRE(host.is_valid());
	Messages messages;
	Dictionary second = items[1];
	second["name"] = "changed";
	host->notify_bound_changed("some-other-attribute"); // not the attribute the data came in on: nothing is announced
	view->update_now(); // (no frame yet: the detector looks at the frames)
	CHECK(text_of(view, "second") == "n1");
	host->notify_bound_changed("data-nodes");
	for (int i = 0; i < 8; i++) {
		view->process_frame_for_test(0.016);
	}
	CHECK(text_of(view, "second") == "changed"); // another binding that reads the data
	TypedArray<HtmlElement> rows = view->query_selector_all(".r");
	REQUIRE(rows.size() == 2);
	Ref<HtmlElement> row = rows[1];
	CHECK(row->get_text_content() == "changed"); // and the row's
	// An edit that is announced is not warned about, and the next one needs announcing again (nothing is turned off).
	CHECK(messages.warnings == 0);
	second["name"] = "again";
	host->notify_bound_changed(); // every attribute binding on the element
	for (int i = 0; i < 8; i++) {
		view->process_frame_for_test(0.016);
	}
	CHECK(text_of(view, "second") == "again");
	CHECK(messages.warnings == 0);
	memdelete(view);
}
#endif // DEBUG_ENABLED

} // namespace TestHtmlUISelfNotify
