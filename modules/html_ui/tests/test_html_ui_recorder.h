/**************************************************************************/
/*  test_html_ui_recorder.h                                               */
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

#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/tests/test_html_ui_players.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_screens.h"
#include "modules/html_ui/view/html_ui_recorder.h"
#include "modules/html_ui/view/html_ui_tester.h"
#include "modules/html_ui/view/html_view.h"

// HtmlUIRecorder (task 664): a scripted session is recorded, the script it writes replays and passes, and a page that has changed makes
// the replay fail. Also how an element is named, the waits, a screen stack, and the tester's new role-and-name targets.

namespace TestHtmlUIRecorder {

using namespace HtmlUI;

struct InputGuard {
	InputMap *owned_map = nullptr;
	Input *owned_input = nullptr;
	InputGuard() {
		if (!InputMap::get_singleton()) {
			owned_map = memnew(InputMap);
			owned_map->load_default();
		}
		HtmlView::ensure_input_actions();
		if (!Input::get_singleton()) {
			owned_input = memnew(Input);
		}
	}
	~InputGuard() {
		if (owned_input) {
			memdelete(owned_input);
		}
		if (owned_map) {
			memdelete(owned_map);
		}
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

// Plays a recorded script: `run(t)` of the GDScript the recorder wrote.
static bool play(const String &p_script, const Ref<HtmlUITester> &p_tester) {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(p_script);
	REQUIRE_MESSAGE(script->reload() == OK, p_script.utf8().get_data());
	const Variant ret = script->call("run", p_tester);
	return ret.operator bool();
}

static const char *PAGE = "<style>body{margin:0} button,input{display:block;width:120px;height:30px;margin:0} #dlg{display:none} p{margin:0}</style>"
						  "<button id='open'>Open</button>"
						  "<div id='dlg'><input id='nm' value=''><button data-test='ok'>OK</button></div>"
						  "<button class='plain'>Plain Role</button>"
						  "<p id='out'>-</p>";

// The page's behaviour: Open shows the dialog, OK reads the name and hides it, Plain Role says so.
struct Behaviour : public Object {
	ObjectID view;
	HtmlView *v() const { return ObjectDB::get_instance<HtmlView>(view); }
	void on_open(const Ref<HtmlEvent> &) { v()->get_element_by_id("dlg")->set_style("display", "block"); }
	void on_ok(const Ref<HtmlEvent> &) {
		Ref<HtmlElement> name = v()->get_element_by_id("nm"); // (a page that was changed may have no such field)
		v()->get_element_by_id("out")->set_text_content("Hello " + (name.is_valid() ? name->get_value() : String()));
		v()->get_element_by_id("dlg")->set_style("display", "none");
	}
	void on_plain(const Ref<HtmlEvent> &) { v()->get_element_by_id("out")->set_text_content("plain"); }
};

static Ref<HtmlUITester> make_page(Behaviour &r_behaviour, const String &p_html = PAGE) {
	Ref<HtmlUITester> t = HtmlUITester::from_html(p_html, Vector2(400, 400));
	t->set_print_failures(false);
	r_behaviour.view = t->get_view()->get_instance_id();
	HtmlView *view = t->get_view();
	view->query_selector("#open")->add_event_listener("click", callable_mp(&r_behaviour, &Behaviour::on_open));
	view->query_selector("[data-test=ok]")->add_event_listener("click", callable_mp(&r_behaviour, &Behaviour::on_ok));
	view->query_selector(".plain")->add_event_listener("click", callable_mp(&r_behaviour, &Behaviour::on_plain));
	return t;
}

static String types_of(const Array &p_steps) {
	Vector<String> types;
	for (int i = 0; i < p_steps.size(); i++) {
		types.push_back(Dictionary(p_steps[i]).get("type", String()));
	}
	return String(",").join(types);
}

TEST_CASE("[HtmlUI][Recorder] an element is named by id, a test attribute, role and name, tag and class, and only last by its place") {
	Ref<HtmlUITester> t = HtmlUITester::from_html("<style>body{margin:0}</style><button id='a'>A</button><button id='item-83712'>Made up</button>"
												  "<div data-test='card'><span>hi</span></div><a href='#'>Home</a><div class='box'></div>"
												  "<ul><li>x</li><li>y</li></ul>",
			Vector2(300, 300));
	HtmlView *view = t->get_view();
	bool fragile = true;
	auto name_of = [&](const String &p_selector) {
		const NodeId n = view->query_selector(p_selector)->get_node();
		return HtmlUIRecorder::selector_for(view, n, fragile);
	};
	CHECK(name_of("#a") == Variant("#a"));
	CHECK_FALSE(fragile);
	CHECK(name_of("[data-test=card]") == Variant("[data-test=\"card\"]"));
	// An id with a run of digits is a tool's, and not named: the role and the name are.
	Variant by_role = name_of("#item-83712");
	REQUIRE(by_role.get_type() == Variant::DICTIONARY);
	CHECK(String(Dictionary(by_role)["role"]) == "button");
	CHECK(String(Dictionary(by_role)["name"]) == "Made up");
	CHECK_FALSE(fragile);
	by_role = name_of("a");
	REQUIRE(by_role.get_type() == Variant::DICTIONARY);
	CHECK(String(Dictionary(by_role)["role"]) == "link");
	CHECK(name_of(".box") == Variant("div.box"));
	CHECK_FALSE(fragile);
	// Nothing but its place is left of a list item.
	const Variant path = name_of("li:nth-of-type(2)");
	CHECK(fragile);
	REQUIRE(path.get_type() == Variant::STRING);
	CHECK(view->query_selector(path)->get_node() == view->query_selector("li:nth-of-type(2)")->get_node());
	// A click on the text inside a card is a click on the card.
	CHECK(HtmlUIRecorder::target_node(view, view->query_selector("span")->get_node()) == view->query_selector("[data-test=card]")->get_node());
}

TEST_CASE("[HtmlUI][Recorder] the tester takes a role and a name as a target") {
	Behaviour b;
	Ref<HtmlUITester> t = make_page(b);
	Dictionary plain;
	plain["role"] = "button";
	plain["name"] = "Plain Role";
	CHECK(t->click(plain));
	CHECK(t->assert_text("#out", "plain"));
	Dictionary nothing;
	nothing["role"] = "button";
	nothing["name"] = "Missing";
	CHECK_FALSE(t->click(nothing));
	CHECK(t->get_last_error().contains("Missing"));
	CHECK_FALSE(t->wait_for(nothing, 0.2));
	Dictionary open;
	open["role"] = "button";
	open["name"] = "Open";
	CHECK(t->wait_for(open));
}

TEST_CASE("[HtmlUI][Recorder] a recorded session writes a script that replays and passes, and fails when the page has changed") {
	InputGuard input;
	ScriptingOn scripting;
	String script;
	{
		Behaviour b;
		Ref<HtmlUITester> t = make_page(b);
		Ref<HtmlUIRecorder> rec = HtmlUIRecorder::create(t->get_view());
		REQUIRE(rec->start());
		CHECK(rec->is_recording());
		CHECK(t->click("#open"));
		CHECK(t->type_text("Ada", "#nm"));
		CHECK(t->press_key(Key::ENTER));
		CHECK(t->click("[data-test=ok]"));
		Dictionary plain;
		plain["role"] = "button";
		plain["name"] = "Plain Role";
		CHECK(t->click(plain));
		CHECK(t->assert_text("#out", "plain"));
		script = rec->stop();
		CHECK_FALSE(rec->is_recording());
		CHECK(t->get_failure_count() == 0);
		// What it saw: the dialog was not there when the first click began, so the field is waited for before the text goes in.
		CHECK(types_of(rec->get_steps()) == "click,wait_for,type,key,click,click");
		CHECK(rec->get_warnings().size() == 0);
		CHECK(HtmlUIRecorder::to_script(rec->get_steps()) == rec->get_gdscript().replace("from " + t->get_view()->get_base_path(), ""));
	}
	INFO(script.utf8().get_data());
	CHECK(script.contains("t.click(\"#open\")"));
	CHECK(script.contains("t.wait_for(\"#nm\")"));
	CHECK(script.contains("t.type_text(\"Ada\", \"#nm\")"));
	CHECK(script.contains("t.press_key(KEY_ENTER)"));
	CHECK(script.contains("t.click(\"[data-test=\\\"ok\\\"]\")"));
	CHECK(script.contains("t.click({\"role\": \"button\", \"name\": \"Plain Role\"})"));
	CHECK(script.contains("static func run(t: HtmlUITester) -> bool:"));

	// The script replays on a fresh page and passes.
	{
		Behaviour b;
		Ref<HtmlUITester> t = make_page(b);
		CHECK(play(script, t));
		CHECK(t->get_failure_count() == 0);
		CHECK(t->assert_text("#out", "plain"));
		CHECK(t->assert_visible("#dlg", false));
	}
	// The page changed: the field has another id, so the script cannot find it.
	{
		Behaviour b;
		Ref<HtmlUITester> t = make_page(b, String(PAGE).replace("id='nm'", "id='name2'"));
		CHECK_FALSE(play(script, t));
		CHECK(t->get_failure_count() > 0);
		CHECK(t->get_failures()[0].contains("#nm"));
	}
	// The button's name changed.
	{
		Behaviour b;
		Ref<HtmlUITester> t = make_page(b, String(PAGE).replace("Plain Role", "Something else"));
		CHECK_FALSE(play(script, t));
		CHECK(t->get_last_error().contains("Plain Role"));
	}
}

TEST_CASE("[HtmlUI][Recorder] a double click, a right click, a drag and a wheel turn are single steps") {
	Behaviour b;
	Ref<HtmlUITester> t = HtmlUITester::from_html("<style>body{margin:0} .c{display:block;width:100px;height:40px;margin:0} #box{height:80px;overflow:auto} #in{height:300px}</style>"
												  "<div id='a' class='c' draggable='true'>a</div><div id='b' class='c'>b</div><div id='box'><div id='in'>long</div></div>",
			Vector2(300, 400));
	t->set_print_failures(false);
	Ref<HtmlUIRecorder> rec = HtmlUIRecorder::create(t->get_view());
	REQUIRE(rec->start());
	CHECK(t->double_click("#a"));
	CHECK(t->click("#b", 2));
	CHECK(t->drag("#a", "#b"));
	CHECK(t->scroll("#box", Vector2(0, 96)));
	CHECK(t->scroll("#box", Vector2(0, 48)));
	const String script = rec->stop();
	INFO(script.utf8().get_data());
	CHECK(types_of(rec->get_steps()) == "double_click,click,drag,scroll");
	CHECK(script.contains("t.double_click(\"#a\")"));
	CHECK(script.contains("t.click(\"#b\", 2)"));
	CHECK(script.contains("t.drag(\"#a\", \"#b\")"));
	CHECK(script.contains("t.scroll(\"#in\", Vector2(0, 144))"));
}

TEST_CASE("[SceneTree][HtmlUI][Recorder][Players] a pad that belongs to another player is recorded with its player, and replays on that player's focus") {
	TestHtmlUIPlayers::PadMap map;
	const char *page = "<style>body{margin:0} button{display:block;width:60px;height:30px;margin:0}</style><button id='a'>A</button><button id='b'>B</button><button id='c'>C</button>";
	Ref<HtmlUITester> t = HtmlUITester::from_html(page, Vector2(200, 200));
	t->set_print_failures(false);
	HtmlView *view = t->get_view();
	view->set_player_device(1, 4);
	view->set_player_focus(1, view->get_element_by_id("a"));
	Ref<HtmlUIRecorder> rec = HtmlUIRecorder::create(view);
	REQUIRE(rec->start());
	view->input(TestHtmlUIPlayers::pad(4, JoyButton::DPAD_DOWN)); // player 1's pad
	view->input(TestHtmlUIPlayers::pad(4, JoyButton::DPAD_DOWN, false));
	view->gui_input(TestHtmlUIPlayers::pad(0, JoyButton::DPAD_DOWN)); // the first player's
	view->gui_input(TestHtmlUIPlayers::pad(0, JoyButton::DPAD_DOWN, false));
	const String script = rec->stop();
	INFO(script.utf8().get_data());
	CHECK(TestHtmlUIPlayers::player_id(view, 1) == "b");
	const Array steps = rec->get_steps();
	REQUIRE(steps.size() == 2);
	CHECK(int(Dictionary(steps[0]).get("player", 0)) == 1);
	CHECK(!Dictionary(steps[1]).has("player"));
	CHECK(script.contains("t.press_action(&\"ui_down\", 0.0, 1)"));
	CHECK(script.contains("t.press_action(&\"ui_down\")"));

	// The replay moves player 1's focus again, and the first player's.
	Ref<HtmlUITester> t2 = HtmlUITester::from_html(page, Vector2(200, 200));
	t2->set_print_failures(false);
	HtmlView *view2 = t2->get_view();
	view2->set_player_device(1, 4);
	view2->set_player_focus(1, view2->get_element_by_id("a"));
	view2->get_element_by_id("a")->focus();
	CHECK(t2->press_action("ui_down", 0.0, 1));
	CHECK(TestHtmlUIPlayers::player_id(view2, 1) == "b");
	CHECK(TestHtmlUIPlayers::focused_id(view2) == "a");
	CHECK(t2->press_action("ui_down"));
	CHECK(TestHtmlUIPlayers::focused_id(view2) == "b");
	CHECK(TestHtmlUIPlayers::player_id(view2, 1) == "b");
}

TEST_CASE("[HtmlUI][Recorder] a place in the page is marked, and said in the warnings") {
	Ref<HtmlUITester> t = HtmlUITester::from_html("<style>body{margin:0} li{display:block;height:30px}</style><ul><li>x</li><li>y</li></ul>", Vector2(300, 300));
	t->set_print_failures(false);
	Ref<HtmlUIRecorder> rec = HtmlUIRecorder::create(t->get_view());
	REQUIRE(rec->start());
	CHECK(t->click("li:nth-of-type(2)"));
	const String script = rec->stop();
	CHECK(script.contains("# fragile"));
	CHECK(rec->get_warnings().size() == 1);
}

TEST_CASE("[HtmlUI][Recorder] a button that was disabled is waited for until it can be pressed") {
	Behaviour b;
	Ref<HtmlUITester> t = HtmlUITester::from_html("<style>body{margin:0} button{display:block;width:100px;height:30px}</style><button id='go' disabled>Go</button><button id='enable'>Enable</button>", Vector2(300, 300));
	t->set_print_failures(false);
	HtmlView *view = t->get_view();
	// Enable takes the attribute off.
	struct Enabler : public Object {
		HtmlView *view = nullptr;
		void on(const Ref<HtmlEvent> &) { view->get_element_by_id("go")->remove_attribute("disabled"); }
	} enabler;
	enabler.view = view;
	view->get_element_by_id("enable")->add_event_listener("click", callable_mp(&enabler, &Enabler::on));
	Ref<HtmlUIRecorder> rec = HtmlUIRecorder::create(view);
	REQUIRE(rec->start());
	CHECK(t->click("#enable"));
	CHECK(t->click("#go"));
	const String script = rec->stop();
	CHECK(script.contains("t.wait_for(\"#go:not(:disabled)\")"));
}

TEST_CASE("[HtmlUI][Recorder] a stack: the screens it came through are waited for, and the script replays on a stack") {
	InputGuard input;
	ScriptingOn scripting;
	struct Flow : public Object {
		HtmlScreenStack *stack = nullptr;
		void open_options(const Ref<HtmlEvent> &) {
			HtmlView *options = memnew(HtmlView);
			options->set_name("Options");
			options->load_html_string("<style>body{margin:0}</style><button id='back'>Back</button>");
			stack->push(options);
		}
	};
	auto make_stack = [](Flow &r_flow) {
		HtmlScreenStack *stack = memnew(HtmlScreenStack);
		stack->set_size(Size2(400, 300));
		r_flow.stack = stack;
		HtmlView *menu = memnew(HtmlView);
		menu->set_name("Menu");
		menu->load_html_string("<style>body{margin:0} button{display:block;width:100px;height:30px}</style><button id='play'>Play</button>");
		stack->push(menu);
		menu->get_element_by_id("play")->add_event_listener("click", callable_mp(&r_flow, &Flow::open_options));
		return stack;
	};
	String script;
	{
		Flow flow;
		HtmlScreenStack *stack = make_stack(flow);
		Ref<HtmlUITester> t = HtmlUITester::create_for_stack(stack);
		t->set_print_failures(false);
		CHECK(t->wait_for_screen("Menu"));
		Ref<HtmlUIRecorder> rec = HtmlUIRecorder::create(stack->get_top()); // a screen is recorded with its stack
		REQUIRE(rec->start());
		CHECK(t->click("#play"));
		CHECK(t->wait_for_screen("Options"));
		CHECK(t->press_action("ui_cancel"));
		CHECK(t->wait_for_screen("Menu"));
		script = rec->stop();
		INFO(script.utf8().get_data());
		CHECK(types_of(rec->get_steps()) == "wait_for_screen,click,wait_for_screen,action,wait_for_screen");
		CHECK(t->get_failure_count() == 0);
		memdelete(stack);
	}
	CHECK(script.contains("t.wait_for_screen(\"Options\")"));
	CHECK(script.contains("t.press_action(&\"ui_cancel\")"));
	{
		Flow flow;
		HtmlScreenStack *stack = make_stack(flow);
		Ref<HtmlUITester> t = HtmlUITester::create_for_stack(stack);
		t->set_print_failures(false);
		CHECK(play(script, t));
		CHECK(t->get_failure_count() == 0);
		CHECK(t->assert_screen("Menu"));
		memdelete(stack);
	}
	// The Play button does nothing in this version of the game: the replay waits for a screen that never comes.
	{
		Flow flow;
		HtmlScreenStack *stack = make_stack(flow);
		stack->get_top()->get_element_by_id("play")->remove_attribute("id");
		Ref<HtmlUITester> t = HtmlUITester::create_for_stack(stack);
		t->set_print_failures(false);
		CHECK_FALSE(play(script, t));
		memdelete(stack);
	}
}

TEST_CASE("[HtmlUI][Recorder] two recorders, and one stopped, leave the other recording; a freed one leaves the tap") {
	Ref<HtmlUITester> t = HtmlUITester::from_html("<style>body{margin:0} button{display:block;width:100px;height:30px}</style><button id='a'>A</button>", Vector2(300, 300));
	t->set_print_failures(false);
	Ref<HtmlUIRecorder> one = HtmlUIRecorder::create(t->get_view());
	Ref<HtmlUIRecorder> two = HtmlUIRecorder::create(t->get_view());
	REQUIRE(one->start());
	REQUIRE(two->start());
	CHECK_FALSE(two->start()); // already recording
	[[maybe_unused]] const String ignored = two->stop();
	CHECK(t->click("#a"));
	CHECK(one->get_steps().size() == 1);
	CHECK(two->get_steps().size() == 0);
	one.unref();
	CHECK(HtmlView::input_tap == nullptr);
	CHECK(t->click("#a")); // nobody is listening
}

} // namespace TestHtmlUIRecorder
