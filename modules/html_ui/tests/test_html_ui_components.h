/**************************************************************************/
/*  test_html_ui_components.h                                             */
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
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/view/html_component.h"
#include "modules/html_ui/view/html_document.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Components: expansion, slots, scoped styles and :host, the script's lifecycle, on:click resolution, nesting and elements
// created from script. Components are registered process-wide, so every test removes what it registered (Registered).

namespace TestHtmlUIComponents {

using namespace HtmlUI;

// Unregisters its tags when the test ends, however it ends.
struct Registered {
	Vector<String> tags;
	bool was_enabled = ScriptServer::is_scripting_enabled(); // Component scripts only run with scripting on (off in --test).
	Registered() { ScriptServer::set_scripting_enabled(true); }
	void add(const String &p_tag, const String &p_html, const Ref<Script> &p_script = Ref<Script>()) {
		HtmlView::register_component_source(p_tag, p_html, p_script);
		tags.push_back(p_tag);
	}
	~Registered() {
		ScriptServer::set_scripting_enabled(was_enabled);
		for (const String &t : tags) {
			HtmlView::unregister_component(t);
		}
	}
};

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<GDScript> make_script(const String &p_source) {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(p_source);
	REQUIRE(script->reload() == OK);
	return script;
}

TEST_CASE("[HtmlUI][Components] the template is instantiated inside the element") {
	Registered reg;
	reg.add("inventory-slot", "<div class='icon'></div><span class='count'>0</span>");
	HtmlView *view = make_view("<body><inventory-slot id='a' count='3'></inventory-slot><p id='after'>x</p></body>");
	Ref<HtmlElement> host = view->get_element_by_id("a");
	REQUIRE(host.is_valid());
	CHECK(host->get_tag_name() == "inventory-slot");
	CHECK(host->get_attribute("count") == "3");
	CHECK(host->get_child_count() == 2);
	CHECK(host->get_inner_html() == "<div class=\"icon\"></div><span class=\"count\">0</span>");
	CHECK(host->query_selector(".count")->get_text_content() == "0");
	CHECK(view->query_selector_all(".icon").size() == 1);
	CHECK(view->get_element_by_id("after").is_valid());

	// A second instance gets its own copy.
	view->get_body()->set_inner_html("<inventory-slot></inventory-slot><inventory-slot></inventory-slot>");
	CHECK(view->query_selector_all(".icon").size() == 2);
	CHECK(view->query_selector_all("inventory-slot > .icon").size() == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Components] an unregistered or unreadable component is left alone") {
	Registered reg;
	HtmlView::register_component("missing-file", "res://does/not/exist/missing-file.html");
	reg.tags.push_back("missing-file");
	HtmlView *view = memnew(HtmlView);
	ERR_PRINT_OFF;
	view->load_html_string("<body><other-thing id='o'>hi</other-thing><missing-file id='m'>keep</missing-file></body>");
	ERR_PRINT_ON;
	CHECK(view->get_element_by_id("o")->get_text_content() == "hi");
	CHECK(view->get_element_by_id("m")->get_text_content() == "keep");
	CHECK_FALSE(ComponentRegistry::is_valid_tag("nohyphen"));
	CHECK_FALSE(ComponentRegistry::is_valid_tag("Has-Upper"));
	CHECK_FALSE(ComponentRegistry::is_valid_tag("godot-slot"));
	CHECK(ComponentRegistry::is_valid_tag("inventory-slot"));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Components] slots: default, named, fallback, and children nothing wants") {
	Registered reg;
	reg.add("card-box", "<header><slot name='title'>Untitled</slot></header><section><slot></slot></section><footer><slot name='foot'><i>none</i></slot></footer>");
	HtmlView *view = make_view("<body>"
							   "<card-box id='a'><h2 slot='title' id='t'>Hello</h2><p id='p1'>one</p>text<p id='p2'>two</p></card-box>"
							   "<card-box id='b'></card-box>"
							   "<card-box id='c'><b id='x' slot='nowhere'>lost</b></card-box>"
							   "</body>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(a->query_selector("header > h2#t")->get_text_content() == "Hello");
	CHECK(a->query_selector("section")->get_text_content() == "onetexttwo");
	CHECK(a->query_selector("section > #p2").is_valid());
	CHECK(a->query_selector("footer > i")->get_text_content() == "none"); // fallback, nothing assigned
	CHECK(a->query_selector("slot").is_null()); // the <slot> elements are replaced by what they hold
	// The slotted elements are the original nodes: their handles stay valid and their ids resolve.
	CHECK(view->get_element_by_id("p1")->closest("card-box")->get_id() == "a");

	Ref<HtmlElement> b = view->get_element_by_id("b");
	CHECK(b->query_selector("header")->get_text_content() == "Untitled");
	CHECK(b->query_selector("section")->get_text_content() == "");

	CHECK(view->get_element_by_id("x").is_null()); // slot="nowhere" matches no slot: removed
	memdelete(view);
}

TEST_CASE("[HtmlUI][Components] scoped styles apply inside instances only") {
	Registered reg;
	reg.add("badge-x", "<style>.dot { background-color: rgb(255, 0, 0); } @media (min-width: 1px) { .dot { width: 17px; } } @keyframes k { from { opacity: 0 } to { opacity: 1 } }</style><span class='dot' id='in'></span>");
	HtmlView *view = make_view("<body><badge-x></badge-x><span class='dot' id='out'></span></body>");
	CHECK(view->get_computed_style(view->get_element_by_id("in"), "background-color") == "rgb(255, 0, 0)");
	CHECK(view->get_computed_style(view->get_element_by_id("in"), "width") != view->get_computed_style(view->get_element_by_id("out"), "width"));
	CHECK(view->get_computed_style(view->get_element_by_id("out"), "background-color") == "rgba(0, 0, 0, 0)");
	// The component's <style> is not left in the document (it would be an unscoped sheet).
	CHECK(view->query_selector("badge-x style").is_null());

	// A rule in the page with the same specificity wins: it comes later, like an outer rule beats a shadow-tree one.
	view->add_stylesheet_string(".dot { background-color: rgb(0, 0, 255); }");
	view->update_now();
	CHECK(view->get_computed_style(view->get_element_by_id("in"), "background-color") == "rgb(0, 0, 255)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Components] :host and :host(selector) style the element itself") {
	Registered reg;
	reg.add("panel-x", "<style>:host { display: block; background-color: rgb(1, 2, 3); } :host(.big) { background-color: rgb(9, 9, 9); } :host(:hover) .inner { color: rgb(5, 5, 5); } :host .inner { margin-top: 4px; }</style><div class='inner'>x</div>");
	HtmlView *view = make_view("<body><panel-x id='a'></panel-x><panel-x id='b' class='big'></panel-x></body>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	CHECK(view->get_computed_style(a, "display") == "block");
	CHECK(view->get_computed_style(a, "background-color") == "rgb(1, 2, 3)");
	CHECK(view->get_computed_style(view->get_element_by_id("b"), "background-color") == "rgb(9, 9, 9)");
	CHECK(view->get_computed_style(a->query_selector(".inner"), "margin-top") == "4px");

	// Page rules beat :host rules.
	view->add_stylesheet_string("panel-x { display: flex; }");
	view->update_now();
	CHECK(view->get_computed_style(a, "display") == "flex");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Components] the CSS rewrite") {
	CHECK(html_ui_scope_component_css(".a, .b > c { x: y }", "t-x") == ":where(t-x) .a, :where(t-x) .b > c { x: y }");
	CHECK(html_ui_scope_component_css(":host{a:b} :host(.k){c:d} :host .e{f:g}", "t-x") == ":where(t-x){a:b} :where(t-x):is(.k){c:d} :where(t-x) .e{f:g}");
	CHECK(html_ui_scope_component_css("@media (a) { .a { b: c } } @keyframes k { from { a: b } } @font-face { src: url(x) }", "t-x") == "@media (a) { :where(t-x) .a { b: c } } @keyframes k { from { a: b } } @font-face { src: url(x) }");
	CHECK(html_ui_scope_component_css(".a { color: red; .b & { c: d } } /* .z { } */ .c[x=\"{\"] { e: f }", "t-x") == ":where(t-x) .a { color: red; .b & { c: d } } /* .z { } */ :where(t-x) .c[x=\"{\"] { e: f }");
}

TEST_CASE("[HtmlUI][Components] script lifecycle: _ready, _attribute_changed, _removed") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		Ref<GDScript> script = make_script(
				"extends RefCounted\n"
				"var log = []\n"
				"func _ready(host):\n"
				"\tlog.append('ready:' + host.get_attribute('count') + ':' + str(host.query_selector('.count') != null))\n"
				"\thost.query_selector('.count').text_content = host.get_attribute('count')\n"
				"func _attribute_changed(name, old_value, new_value):\n"
				"\tlog.append('attr:%s:%s:%s' % [name, old_value, new_value])\n"
				"func _removed():\n"
				"\tlog.append('removed')\n");
		reg.add("counter-x", "<span class='count'></span>", script);
		HtmlView *view = make_view("<body><counter-x id='c' count='3'></counter-x></body>");
		Ref<HtmlElement> host = view->get_element_by_id("c");
		Ref<RefCounted> comp = host->get_component();
		REQUIRE(comp.is_valid());
		CHECK(host->query_selector(".count")->get_text_content() == "3"); // _ready saw the template and the attributes
		CHECK(comp->get("log") == Variant(Array({ "ready:3:true" })));

		host->set_attribute("count", "4");
		host->set_attribute("count", "4"); // unchanged: no call
		host->set_attribute("Label", "x");
		host->remove_attribute("count");
		CHECK(comp->get("log") == Variant(Array({ "ready:3:true", "attr:count:3:4", "attr:label::x", "attr:count:4:" })));

		host->remove();
		CHECK(comp->get("log") == Variant(Array({ "ready:3:true", "attr:count:3:4", "attr:label::x", "attr:count:4:", "removed" })));
		CHECK(host->is_valid()); // taken out, not destroyed
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components] a script extending HtmlComponent gets its host") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		Ref<GDScript> script = make_script(
				"extends HtmlComponent\n"
				"var seen = ''\n"
				"func _ready(_h):\n"
				"\tseen = host.get_tag_name()\n"
				"\thost.add_class('ready')\n");
		reg.add("hc-widget", "<b></b>", script);
		HtmlView *view = make_view("<body><hc-widget id='w'></hc-widget></body>");
		Ref<HtmlElement> w = view->get_element_by_id("w");
		CHECK(w->has_class("ready"));
		CHECK(String(w->get_component()->get("seen")) == "hc-widget");
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components] on:click in a template calls the component script first, then the view's") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		Ref<GDScript> comp_script = make_script(
				"extends RefCounted\n"
				"var picks = 0\n"
				"func _pick(e):\n"
				"\tpicks += 1\n"
				"func _shared():\n"
				"\tpicks += 100\n");
		reg.add("pick-x", "<button class='b1' on:click='_pick'>a</button><button class='b2' on:click='_view_only'>b</button><button class='b3' on:click='_shared'>c</button><slot></slot>", comp_script);
		Ref<GDScript> view_script = make_script(
				"extends HtmlView\n"
				"var view_clicks = 0\n"
				"func _view_only(e):\n"
				"\tview_clicks += 1\n"
				"func _shared():\n"
				"\tview_clicks += 10\n"
				"func _pick(e):\n"
				"\tview_clicks += 1000\n");
		HtmlView *view = memnew(HtmlView);
		view->set_script(view_script);
		view->set_size(Size2(400, 300));
		view->load_html_string("<body><pick-x id='p'><button id='slotted' on:click='_pick'>s</button></pick-x></body>");
		view->update_now();
		Ref<RefCounted> comp = view->get_element_by_id("p")->get_component();
		REQUIRE(comp.is_valid());

		view->query_selector(".b1")->click();
		CHECK((int)comp->get("picks") == 1);
		CHECK((int)view->get("view_clicks") == 0);
		view->query_selector(".b2")->click(); // not on the component script: the view's
		CHECK((int)view->get("view_clicks") == 1);
		view->query_selector(".b3")->click(); // both define it: the component's wins
		CHECK((int)comp->get("picks") == 101);
		CHECK((int)view->get("view_clicks") == 1);
		// Slotted content belongs to the page, so its handlers resolve on the view's script.
		view->get_element_by_id("slotted")->click();
		CHECK((int)view->get("view_clicks") == 1001);
		CHECK((int)comp->get("picks") == 101);
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components] components inside components") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		Ref<GDScript> inner_script = make_script(
				"extends RefCounted\n"
				"func _ready(host):\n"
				"\thost.set_attribute('data-ready', 'inner')\n");
		Ref<GDScript> outer_script = make_script(
				"extends RefCounted\n"
				"var inner_ready = ''\n"
				"func _ready(host):\n"
				"\tinner_ready = host.query_selector('item-in').get_attribute('data-ready')\n");
		reg.add("item-in", "<style>.leaf { background-color: rgb(7, 7, 7); }</style><i class='leaf'><slot></slot></i>", inner_script);
		reg.add("list-out", "<style>.leaf { width: 33px; } .row { display: block; }</style><div class='row'><item-in><slot></slot></item-in></div>", outer_script);
		HtmlView *view = make_view("<body><list-out id='o'><u id='u'>page</u></list-out></body>");
		Ref<HtmlElement> o = view->get_element_by_id("o");
		CHECK(o->query_selector("div.row > item-in > i.leaf > u#u").is_valid()); // slotted through both
		// Innermost first: the outer component's _ready already sees the inner one ready.
		CHECK(String(o->get_component()->get("inner_ready")) == "inner");
		CHECK(view->get_computed_style(o->query_selector(".leaf"), "background-color") == "rgb(7, 7, 7)");
		CHECK(view->get_computed_style(o->query_selector(".leaf"), "width") == "33px");
		memdelete(view);

		// A component that contains itself does not expand forever.
		reg.add("loop-x", "<div><loop-x></loop-x></div>");
		ERR_PRINT_OFF;
		HtmlView *v2 = make_view("<body><loop-x id='l'></loop-x></body>");
		ERR_PRINT_ON;
		CHECK(v2->query_selector_all("loop-x").size() == 2);
		memdelete(v2);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components] an element created from script expands when it is appended") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		Ref<GDScript> script = make_script(
				"extends RefCounted\n"
				"func _ready(host):\n"
				"\thost.query_selector('.n').text_content = 'n=' + host.get_attribute('n')\n");
		reg.add("made-x", "<span class='n'></span>", script);
		HtmlView *view = make_view("<body id='b'></body>");
		Ref<HtmlElement> el = view->create_element("made-x");
		el->set_attribute("n", "7");
		CHECK(el->get_child_count() == 0); // detached: not expanded yet
		view->get_body()->append_child(el);
		CHECK(el->get_child_count() == 1);
		CHECK(el->query_selector(".n")->get_text_content() == "n=7");
		CHECK(el->get_component().is_valid());

		// A subtree built off-document expands when it is attached, nested hosts included.
		Ref<HtmlElement> wrap = view->create_element("div");
		Ref<HtmlElement> inner = view->create_element("made-x");
		inner->set_attribute("n", "9");
		wrap->append_child(inner);
		CHECK(inner->get_child_count() == 0);
		view->get_body()->append_child(wrap);
		CHECK(inner->query_selector(".n")->get_text_content() == "n=9");

		// Moving an expanded element does not expand it again.
		view->get_body()->insert_before(inner, el);
		CHECK(inner->get_child_count() == 1);
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components] reloading the document drops the old instances") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		Ref<GDScript> script = make_script("extends RefCounted\nvar log = []\nfunc _removed():\n\tlog.append('removed')\n");
		reg.add("again-x", "<b></b>", script);
		HtmlView *view = make_view("<body><again-x id='a'></again-x></body>");
		Ref<RefCounted> comp = view->get_element_by_id("a")->get_component();
		view->load_html_string("<body><again-x id='a'></again-x></body>");
		CHECK(comp->get("log") == Variant(Array({ "removed" })));
		CHECK(view->get_element_by_id("a")->get_child_count() == 1);
		CHECK(view->get_element_by_id("a")->get_component() != comp);
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

// ---- Exported variables as attributes (task 636) ----

static const char *EXPORTS_SCRIPT =
		"extends HtmlComponent\n"
		"enum Mode { SMALL, BIG }\n"
		"@export var max_hp: int = 3\n"
		"@export var ratio: float = 0.5\n"
		"@export var enabled: bool = false\n"
		"@export var label: String = \"none\"\n"
		"@export var tint: Color = Color.WHITE\n"
		"@export var mode: Mode = Mode.SMALL\n"
		"@export var offset: Vector2 = Vector2.ZERO\n"
		"@export var items: Array = []\n"
		"@export var data: Resource\n"
		"@export var table: Dictionary = {}\n"
		"var private_state = 7\n"
		"var log = []\n"
		"func _ready(_h):\n"
		"\tlog.append('ready:%d' % max_hp)\n"
		"func _attribute_changed(n, o, v):\n"
		"\tlog.append('%s:%s:%s:%d' % [n, o, v, max_hp])\n";

TEST_CASE("[HtmlUI][Components] exported script variables receive the host's same-named attributes, typed, before _ready (task 636)") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		reg.add("stat-bar", "<b></b>", make_script(EXPORTS_SCRIPT));
		HtmlView *view = make_view("<body><stat-bar id='a' max-hp='5' ratio='0.25' enabled label='hi there' tint='#ff0000' mode='big' offset='3 4.5' private-state='9'></stat-bar><stat-bar id='d'></stat-bar><stat-bar id='u' MAX_HP='7'></stat-bar></body>");
		Ref<RefCounted> c = view->get_element_by_id("a")->get_component();
		REQUIRE(c.is_valid());
		CHECK(int(c->get("max_hp")) == 5);
		CHECK(double(c->get("ratio")) == doctest::Approx(0.25));
		CHECK(bool(c->get("enabled")) == true);
		CHECK(String(c->get("label")) == "hi there");
		CHECK(Color(c->get("tint")) == Color(1, 0, 0));
		CHECK(int(c->get("mode")) == 1); // the enum, by name
		CHECK(Vector2(c->get("offset")) == Vector2(3, 4.5));
		CHECK(int(c->get("private_state")) == 7); // not exported: a page cannot reach it
		CHECK(Array(c->get("log"))[0] == Variant("ready:5")); // set before _ready
		// An element with no attributes keeps the script's own values.
		Ref<RefCounted> d = view->get_element_by_id("d")->get_component();
		CHECK(int(d->get("max_hp")) == 3);
		CHECK(String(d->get("label")) == "none");
		CHECK(int(view->get_element_by_id("u")->get_component()->get("max_hp")) == 7); // any spelling of the name
		CHECK(view->get_console().get_entries().size() == 0);
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components] an attribute changed later updates the variable, then calls _attribute_changed; removing it restores the default (task 636)") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		reg.add("stat-bar", "<b></b>", make_script(EXPORTS_SCRIPT));
		HtmlView *view = make_view("<body><stat-bar id='a' max-hp='5'></stat-bar></body>");
		Ref<HtmlElement> host = view->get_element_by_id("a");
		Ref<RefCounted> c = host->get_component();
		host->set_attribute("max-hp", "8");
		CHECK(int(c->get("max_hp")) == 8);
		host->set_attribute("enabled", ""); // a flag
		CHECK(bool(c->get("enabled")) == true);
		host->remove_attribute("enabled");
		CHECK(bool(c->get("enabled")) == false);
		host->remove_attribute("max-hp");
		CHECK(int(c->get("max_hp")) == 3); // the script's default is back
		// The hook saw the new value of the variable, and the old string arguments are as before.
		const Array log = c->get("log");
		CHECK(log[1] == Variant("max-hp:5:8:8"));
		CHECK(log[2] == Variant("enabled:::8"));
		CHECK(log[3] == Variant("enabled:::8"));
		CHECK(log[4] == Variant("max-hp:8::3"));
		CHECK(view->get_console().get_entries().size() == 0);
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components] a value that does not fit the variable is one problem at the attribute, not a crash (task 636)") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		reg.add("stat-bar", "<b></b>", make_script(EXPORTS_SCRIPT));
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 300));
		ERR_PRINT_OFF; // the engine prints each problem too
		view->load_html_string("<body>\n<stat-bar id='a' max-hp='lots' offset='1 2 3'></stat-bar></body>", "res://ui/bars.html");
		view->update_now();
		Ref<RefCounted> c = view->get_element_by_id("a")->get_component();
		REQUIRE(c.is_valid());
		CHECK(int(c->get("max_hp")) == 3); // kept
		CHECK(Vector2(c->get("offset")) == Vector2());
		REQUIRE(view->get_console().get_entries().size() == 2);
		const HtmlConsole::Entry &entry = view->get_console().get_entries()[0];
		CHECK(entry.level == HtmlConsole::LEVEL_WARNING);
		CHECK(entry.text.contains("\"lots\" is not an int"));
		CHECK(entry.text.contains("Write a whole number")); // what to write instead
		CHECK(entry.element.contains("stat-bar"));
		// Where: the attribute, line 2 of the page.
		REQUIRE(!entry.stack.is_empty());
		CHECK(entry.stack[0].file == "res://ui/bars.html");
		CHECK(entry.stack[0].line == 2);

		// A later bad value too, and an enum name that does not exist.
		Ref<HtmlElement> host = view->get_element_by_id("a");
		host->set_attribute("mode", "huge");
		CHECK(int(c->get("mode")) == 0);
		CHECK(view->get_console().get_entries().size() == 3);
		CHECK(view->get_console().get_entries()[2].text.contains("Small, Big")); // the names as GDScript lists them
		ERR_PRINT_ON;
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components][Binding] bind:attr.<name> hands an exported variable the real Variant, not its text (task 636)") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		reg.add("stat-bar", "<b></b>", make_script(EXPORTS_SCRIPT));
		Ref<GDScript> model_script = make_script(
				"extends RefCounted\n"
				"var things = [1, 'two', {'k': 3}]\n"
				"var res = Resource.new()\n"
				"var table = {'a': [1, 2]}\n"
				"var hp = 12\n");
		Ref<RefCounted> model;
		model.instantiate();
		model->set_script(model_script);
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 300));
		view->set_model(model);
		view->load_html_string("<body><stat-bar id='a' bind:attr.items='things' bind:attr.data='res' bind:attr.table='table' bind:attr.max-hp='hp' bind:attr.enabled='hp > 10'></stat-bar></body>");
		view->update_now();
		Ref<RefCounted> c = view->get_element_by_id("a")->get_component();
		REQUIRE(c.is_valid());
		const Array items = c->get("items");
		REQUIRE(items.size() == 3);
		CHECK(items[1] == Variant("two"));
		CHECK(Dictionary(items[2])["k"] == Variant(3)); // a real Dictionary inside the real Array, not text
		CHECK(c->get("data") == model->get("res")); // the very same Resource
		CHECK(Dictionary(c->get("table")).has("a"));
		CHECK(int(c->get("max_hp")) == 12);
		CHECK(bool(c->get("enabled")) == true);
		// An Array is not written to the page as text.
		CHECK_FALSE(view->get_element_by_id("a")->has_attribute("items"));

		// The model changes: the component hears of it.
		model->set("hp", 4);
		view->notify_changed("hp");
		view->update_now();
		CHECK(int(c->get("max_hp")) == 4);
		CHECK(bool(c->get("enabled")) == false);
		model->set("things", Array({ 7 }));
		view->notify_changed("things");
		view->update_now();
		CHECK(Array(c->get("items")).size() == 1);
		CHECK(view->get_console().get_entries().size() == 0);
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components] a component whose script exports nothing and reads attributes by hand works as before (task 636)") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		Ref<GDScript> script = make_script(
				"extends RefCounted\n"
				"var count = 0\n"
				"var seen = []\n"
				"func _ready(host):\n"
				"\tcount = int(host.get_attribute('count'))\n"
				"func _attribute_changed(name, old_value, new_value):\n"
				"\tif name == 'count':\n"
				"\t\tcount = int(new_value)\n"
				"\tseen.append(name)\n");
		reg.add("old-style", "<b></b>", script);
		HtmlView *view = make_view("<body><old-style id='a' count='2'></old-style></body>");
		Ref<HtmlElement> host = view->get_element_by_id("a");
		Ref<RefCounted> c = host->get_component();
		CHECK(int(c->get("count")) == 2);
		host->set_attribute("count", "6");
		CHECK(int(c->get("count")) == 6);
		CHECK(c->get("seen") == Variant(Array({ "count" })));
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components] the exported variables of a script, listed by the shared reader (task 636)") {
	GDScriptLanguage::get_singleton()->init();
	{
		Ref<GDScript> script = make_script(EXPORTS_SCRIPT);
		Vector<ComponentExport> exports;
		ComponentProps::collect(script, exports);
		Vector<String> names;
		for (const ComponentExport &e : exports) {
			names.push_back(e.attribute);
		}
		CHECK(names == Vector<String>({ "max-hp", "ratio", "enabled", "label", "tint", "mode", "offset", "items", "data", "table" }));
		CHECK(ComponentProps::attribute_for("MaxHp") == "max-hp");
		const ComponentExport *mode = ComponentProps::find(exports, "Mode");
		REQUIRE(mode != nullptr);
		Variant value;
		String what, fix;
		CHECK(ComponentProps::from_text(*mode, "BIG", value, what, fix));
		CHECK(int(value) == 1);
		CHECK(ComponentProps::to_text(*mode, 1) == "Big");
		const ComponentExport *tint = ComponentProps::find(exports, "tint");
		REQUIRE(tint != nullptr);
		CHECK(ComponentProps::to_text(*tint, Color(1, 0, 0)) == "#ff0000");
		const ComponentExport *offset = ComponentProps::find(exports, "offset");
		REQUIRE(offset != nullptr);
		CHECK(ComponentProps::to_text(*offset, Vector2(3, 4.5)) == "3 4.5");
		CHECK_FALSE(ComponentProps::from_text(*offset, "3", value, what, fix));
		CHECK(what.contains("is not a Vector2"));
	}
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Components][Binding] a component made by bind:for binds its own template after its script attached (task 773)") {
	GDScriptLanguage::get_singleton()->init();
	{
		Registered reg;
		reg.add("name-tag", "<button class='b' bind:attr.aria-label=\"label_for()\" bind:attr.data-n=\"count\"></button>",
				make_script(
						"extends HtmlComponent\n"
						"@export var who := ''\n"
						"var count := 7\n"
						"func label_for():\n"
						"\treturn 'Hello ' + who\n"));
		Ref<GDScript> model_script = make_script(
				"extends RefCounted\n"
				"var names = ['a', 'b']\n");
		Ref<RefCounted> model;
		model.instantiate();
		model->set_script(model_script);
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(400, 300));
		view->set_model(model);
		view->load_html_string("<body><name-tag id='solo' who='solo'></name-tag><div bind:for='n in names'><name-tag bind:attr.who='n'></name-tag></div></body>");
		view->update_now();
		// Outside a list, as before.
		CHECK(view->get_element_by_id("solo")->query_selector("button")->get_attribute("aria-label") == "Hello solo");
		// In a list: the script is there when the template's bindings first run.
		TypedArray<HtmlElement> buttons = view->query_selector_all("div button");
		REQUIRE(buttons.size() == 2);
		CHECK(Ref<HtmlElement>(buttons[0])->get_attribute("aria-label") == "Hello a");
		CHECK(Ref<HtmlElement>(buttons[1])->get_attribute("aria-label") == "Hello b");
		CHECK(Ref<HtmlElement>(buttons[0])->get_attribute("data-n") == "7");
		CHECK(view->get_console().get_entries().size() == 0);

		// Rows added later are the same.
		model->set("names", Array({ "a", "b", "c" }));
		view->notify_changed("names");
		view->update_now();
		buttons = view->query_selector_all("div button");
		REQUIRE(buttons.size() == 3);
		CHECK(Ref<HtmlElement>(buttons[2])->get_attribute("aria-label") == "Hello c");
		CHECK(view->get_console().get_entries().size() == 0);
		memdelete(view);
	}
	GDScriptLanguage::get_singleton()->finish();
}

static HtmlView *make_view_925(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	ProjectSettings::get_singleton()->set_meta("v925", view);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

// Task 925: load_html_string() had the page's sheets collected before the components' _ready and marked them as taken afterwards,
// so a <style> a _ready added, changed or removed was missed.
TEST_CASE("[HtmlUI][Components][Style] a <style> a component's _ready adds, changes or removes is applied (task 925)") {
	GDScriptLanguage::get_singleton()->init();
	{
		struct Way {
			String name;
			String ready; // the body of _ready(h)
			String width; // of #t afterwards
		};
		const Way ways[] = {
			{ "inner_html", "h.inner_html = '<style>#t { width: 33px }</style>'", "33px" },
			{ "nested inner_html", "h.inner_html = '<div><p><style>#t { width: 34px }</style></p></div>'", "34px" },
			{ "insert_adjacent_html", "h.insert_adjacent_html('beforeend', '<div><style>#t { width: 35px }</style></div>')", "35px" },
			{ "append_child", "var s = ProjectSettings.get_meta('v925').create_element('style')\n\ts.text_content = '#t { width: 36px }'\n\th.append_child(s)", "36px" },
			{ "append_child of a wrapper", "var v = ProjectSettings.get_meta('v925')\n\tvar d = v.create_element('div')\n\tvar p = v.create_element('p')\n\tvar s = v.create_element('style')\n\ts.text_content = '#t { width: 37px }'\n\tp.append_child(s)\n\td.append_child(p)\n\th.append_child(d)", "37px" },
			{ "text of the page's <style>", "ProjectSettings.get_meta('v925').get_element_by_id('page').text_content = '#t { width: 38px }'", "38px" },
			{ "removing the page's <style>", "ProjectSettings.get_meta('v925').get_element_by_id('page').remove()", "100px" },
			{ "emptying what holds the page's <style>", "ProjectSettings.get_meta('v925').get_element_by_id('holder').inner_html = ''", "100px" },
		};
		for (const Way &way : ways) {
			INFO(way.name);
			Registered reg;
			reg.add("sty-le", "<b></b>", make_script(String("extends HtmlComponent\nfunc _ready(h):\n\t") + way.ready + "\n"));
			const String page = "<style>#t { display: block; width: 100px }</style><div id='holder'><style id='page'>#t { width: 50px }</style></div><body><div id='t'></div><sty-le id='w'></sty-le></body>";

			// Added by _ready as the page loads.
			HtmlView *view = make_view_925(page);
			CHECK(view->get_computed_style(view->get_element_by_id("t"), "width") == way.width);
			memdelete(view);

			// The same page from an HtmlDocument.
			Ref<HtmlDocument> document;
			document.instantiate();
			document->set_source(page);
			view = memnew(HtmlView);
			ProjectSettings::get_singleton()->set_meta("v925", view);
			view->set_size(Size2(400, 300));
			view->set_document(document);
			view->update_now();
			CHECK(view->get_computed_style(view->get_element_by_id("t"), "width") == way.width);
			memdelete(view);

			// The same component put into a page that is already up.
			view = make_view_925("<style>#t { display: block; width: 100px }</style><div id='holder'><style id='page'>#t { width: 50px }</style></div><body><div id='t'></div></body>");
			view->query_selector("body")->insert_adjacent_html("beforeend", "<sty-le></sty-le>");
			view->update_now();
			CHECK(view->get_computed_style(view->get_element_by_id("t"), "width") == way.width);
			memdelete(view);
		}
	}
	ProjectSettings::get_singleton()->remove_meta("v925");
	GDScriptLanguage::get_singleton()->finish();
}

// The same gap on a page that is up: only the changed element's own children were looked at for a <style>.
TEST_CASE("[HtmlUI][Components][Style] a <style> deeper inside what script inserts is applied (task 925)") {
	HtmlView *view = make_view("<body><style>#t { display: block; width: 100px }</style><div id='t'></div><div id='h'></div></body>");
	Ref<HtmlElement> h = view->get_element_by_id("h");
	Ref<HtmlElement> t = view->get_element_by_id("t");

	h->set_inner_html("<div><p><style>#t { width: 41px }</style></p></div>");
	view->update_now();
	CHECK(view->get_computed_style(t, "width") == "41px");

	h->insert_adjacent_html("beforeend", "<div><style>#t { width: 42px }</style></div>");
	view->update_now();
	CHECK(view->get_computed_style(t, "width") == "42px");

	Ref<HtmlElement> wrapper = view->create_element("div");
	Ref<HtmlElement> style = view->create_element("style");
	style->set_text_content("#t { width: 43px }");
	wrapper->append_child(style);
	h->append_child(wrapper);
	view->update_now();
	CHECK(view->get_computed_style(t, "width") == "43px");

	h->set_inner_html("");
	view->update_now();
	CHECK(view->get_computed_style(t, "width") == "100px");
	memdelete(view);
}

} // namespace TestHtmlUIComponents
