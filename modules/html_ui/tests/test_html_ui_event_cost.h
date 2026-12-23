/**************************************************************************/
/*  test_html_ui_event_cost.h                                             */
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

#include "core/input/input_event.h"
#include "core/object/class_db.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Task 721: an event is built only when something could see it, and an on:* handler's receiver and arguments are compiled once.
// The counters are HtmlView::get_events_made_for_test() (every HtmlEvent built, by any path) and get_handler_compiles_for_test().

namespace TestHtmlUIEventCost {

using namespace HtmlUI;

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

struct Log : public Object {
	Vector<String> types;
	void on(const Ref<HtmlEvent> &p_event) { types.push_back(p_event->get_type()); }
	void on_signal(const Ref<HtmlEvent> &p_event) { types.push_back(p_event->get_type()); }
	int count(const String &p_type) const {
		int n = 0;
		for (const String &t : types) {
			n += t == p_type ? 1 : 0;
		}
		return n;
	}
};

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_manual_clock(true);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<InputEventMouseButton> wheel(const Vector2 &p_pos) {
	Ref<InputEventMouseButton> w;
	w.instantiate();
	w->set_position(p_pos);
	w->set_button_index(MouseButton::WHEEL_DOWN);
	w->set_pressed(true);
	return w;
}

static Ref<InputEventScreenTouch> touch(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventScreenTouch> t;
	t.instantiate();
	t->set_index(0);
	t->set_position(p_pos);
	t->set_pressed(p_pressed);
	return t;
}

static Ref<InputEventScreenDrag> touch_drag(const Vector2 &p_pos, const Vector2 &p_relative) {
	Ref<InputEventScreenDrag> d;
	d.instantiate();
	d->set_index(0);
	d->set_position(p_pos);
	d->set_relative(p_relative);
	d->set_velocity(p_relative * 60.0f);
	return d;
}

static Ref<InputEventKey> key(Key p_key, bool p_pressed) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(p_pressed);
	return k;
}

static const char *PAGE =
		"<style>body{margin:0;font:16px sans-serif} #s{overflow:auto;height:100px;width:200px} #t{width:100px;height:20px;opacity:1;transition:opacity 0.1s linear}"
		" #w{-godot-typewriter: 40ms} #h{-godot-hold-duration:1s}</style>"
		"<div id='s'><div style='height:3000px'>tall</div></div>"
		"<button id='a'>a</button><button id='b'>b</button><button id='h'>hold</button>"
		"<div id='t'>fade</div><p id='w'>typewriter text that is revealed letter by letter</p>";

// Every path that built an event whether or not anything listened. Each returns how many events the page made while it ran.
static uint32_t scroll_by_wheel(HtmlView *p_view, int p_notches) {
	const uint32_t before = p_view->get_events_made_for_test();
	const Vector2 inside(50, 50);
	for (int i = 0; i < p_notches; i++) {
		p_view->gui_input(wheel(inside));
		p_view->process_frame_for_test(0.016);
	}
	return p_view->get_events_made_for_test() - before;
}

static uint32_t move_focus(HtmlView *p_view, int p_moves) {
	Ref<HtmlElement> a = p_view->get_element_by_id("a");
	Ref<HtmlElement> b = p_view->get_element_by_id("b");
	a->focus();
	const uint32_t before = p_view->get_events_made_for_test();
	for (int i = 0; i < p_moves; i++) {
		((i % 2) ? a : b)->focus();
	}
	return p_view->get_events_made_for_test() - before;
}

static uint32_t drag_by_touch(HtmlView *p_view, int p_steps) {
	const uint32_t before = p_view->get_events_made_for_test();
	Vector2 pos(60, 80);
	p_view->gui_input(touch(pos, true));
	for (int i = 0; i < p_steps; i++) {
		pos.y -= 3;
		p_view->gui_input(touch_drag(pos, Vector2(0, -3)));
		p_view->process_frame_for_test(0.016);
	}
	p_view->gui_input(touch(pos, false));
	p_view->process_frame_for_test(0.016);
	return p_view->get_events_made_for_test() - before;
}

static uint32_t run_transition(HtmlView *p_view) {
	const uint32_t before = p_view->get_events_made_for_test();
	Ref<HtmlElement> t = p_view->get_element_by_id("t");
	for (int round = 0; round < 3; round++) {
		t->set_style("opacity", round % 2 ? "1" : "0.2");
		for (int i = 0; i < 12; i++) {
			p_view->process_frame_for_test(0.016);
		}
	}
	return p_view->get_events_made_for_test() - before;
}

static uint32_t run_typewriter(HtmlView *p_view) {
	const uint32_t before = p_view->get_events_made_for_test();
	for (int i = 0; i < 200; i++) {
		p_view->process_frame_for_test(0.016);
	}
	return p_view->get_events_made_for_test() - before;
}

static uint32_t hold_progress(HtmlView *p_view) {
	p_view->get_element_by_id("h")->focus();
	p_view->gui_input(key(Key::ENTER, true)); // the key's own events and holdstart are not what is counted
	const uint32_t before = p_view->get_events_made_for_test();
	for (int i = 0; i < 40; i++) {
		p_view->process_frame_for_test(0.016);
	}
	const uint32_t made = p_view->get_events_made_for_test() - before;
	p_view->gui_input(key(Key::ENTER, false));
	return made;
}

TEST_CASE("[HtmlUI][Events][EventCost] an event nothing listens to is not built, on every path") {
	HtmlView *view = make_view(PAGE);
	Log log;
	view->get_element_by_id("t")->add_event_listener("click", callable_mp(&log, &Log::on)); // a listener for some other type
	view->process_frame_for_test(0.016);
	view->process_frame_for_test(0.016);
	CHECK(scroll_by_wheel(view, 20) == 0); // wheel and scroll
	CHECK(move_focus(view, 10) == 0); // blur, focusout, focus, focusin
	CHECK(run_transition(view) == 0); // transitionrun, transitionstart, transitionend
	CHECK(run_typewriter(view) == 0); // typewriterstart, typewriterchar for every letter, typewriterend
	CHECK(hold_progress(view) == 0); // holdprogress every frame
	CHECK(drag_by_touch(view, 20) == 0); // pointerdown, pointermove, pointerup, scroll
	CHECK(log.types.is_empty());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Events][EventCost] what something listens to is still built and delivered") {
	HtmlView *view = make_view(PAGE);
	Log scrolls, focuses, fades, chars, holds, moves;
	view->get_element_by_id("s")->add_event_listener("scroll", callable_mp(&scrolls, &Log::on));
	view->get_element_by_id("a")->add_event_listener("focusin", callable_mp(&focuses, &Log::on));
	view->get_element_by_id("t")->add_event_listener("transitionend", callable_mp(&fades, &Log::on));
	view->get_element_by_id("w")->add_event_listener("typewriterchar", callable_mp(&chars, &Log::on));
	view->get_element_by_id("h")->add_event_listener("holdprogress", callable_mp(&holds, &Log::on));
	view->get_element_by_id("s")->add_event_listener("pointermove", callable_mp(&moves, &Log::on));
	view->process_frame_for_test(0.016);
	view->process_frame_for_test(0.016);

	const uint32_t scroll_made = scroll_by_wheel(view, 5);
	CHECK(scrolls.count("scroll") == 5);
	// Wanted is by type, so a scroll of another element (the page's) is built too; the wheel events, the scrollend and the rest are not.
	// Before the change the same five notches built 12 events.
	CHECK(scroll_made >= 5);
	CHECK(scroll_made <= 8);

	const uint32_t focus_made = move_focus(view, 10);
	CHECK(focuses.count("focusin") == 6); // #a gets the focus first, then on every second move
	CHECK(focus_made == 10); // one focusin per move: blur, focusout and focus are not built

	run_transition(view);
	CHECK(fades.count("transitionend") == 3);
	run_typewriter(view);
	CHECK(chars.count("typewriterchar") > 10);
	hold_progress(view);
	CHECK(holds.count("holdprogress") > 10);
	drag_by_touch(view, 10);
	CHECK(moves.count("pointermove") > 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Events][EventCost] a connection to html_event, and an on: attribute, still see every event of the types they cover") {
	ScriptingOn scripting;
	HtmlView *view = make_view(PAGE);
	Log all;
	view->connect("html_event", callable_mp(&all, &Log::on_signal));
	view->process_frame_for_test(0.016);
	move_focus(view, 4);
	CHECK(all.count("blur") == 4);
	CHECK(all.count("focusout") == 4);
	CHECK(all.count("focus") == 5); // the first focus too
	CHECK(all.count("focusin") == 5);
	const int scrolls_before = all.count("scroll");
	scroll_by_wheel(view, 3);
	CHECK(all.count("scroll") > scrolls_before);
	memdelete(view);

	// An `on:scroll` attribute makes the scroll event wanted, and its method runs.
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\nvar scrolled = 0\nfunc did_scroll():\n\tscrolled += 1\n");
	REQUIRE(script->reload() == OK);
	HtmlView *scripted = memnew(HtmlView);
	scripted->set_script(script);
	scripted->set_size(Size2(400, 300));
	scripted->set_manual_clock(true);
	scripted->load_html_string(String(PAGE).replace("<div id='s'>", "<div id='s' on:scroll='did_scroll()'>"));
	scripted->update_now();
	scripted->process_frame_for_test(0.016);
	scroll_by_wheel(scripted, 5);
	CHECK((int)scripted->get("scrolled") > 0);
	memdelete(scripted);
	script.unref();
}

TEST_CASE("[HtmlUI][Events][HandlerCompile] an on: handler's arguments are compiled once, not for every event") {
	ScriptingOn scripting;
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\nvar picks = []\nfunc pick(id, i, up):\n\tpicks.append([id, i, up])\nfunc with_event(id, e):\n\tpicks.append([id, e.type])\n");
	REQUIRE(script->reload() == OK);
	Array items;
	for (int i = 0; i < 3; i++) {
		Dictionary d;
		d["id"] = 10 * (i + 1);
		d["name"] = String("n") + itos(i);
		items.push_back(d);
	}
	Dictionary model;
	model["items"] = items;
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(400, 300));
	view->set_model(model);
	view->load_html_string("<body><template bind:for='item in items' bind:key='item.id'><div class='line'>"
						   "<b class='row' on:click=\"pick(item.id, $index, item.name.to_upper())\">x</b>"
						   "<i class='ev' on:click='with_event(item.id)'>x</i>"
						   "</div></template></body>");
	view->update_now();
	TypedArray<HtmlElement> rows = view->query_selector_all(".row");
	TypedArray<HtmlElement> evs = view->query_selector_all(".ev");
	REQUIRE(rows.size() == 3);
	Ref<HtmlElement> row = rows[1];
	Ref<HtmlElement> ev = evs[2];
	row->click(); // the first call compiles
	ev->click();
	const uint64_t compiled = view->get_handler_compiles_for_test();
	for (int i = 0; i < 100; i++) {
		row->click();
		ev->click();
	}
	CHECK(view->get_handler_compiles_for_test() == compiled); // 0 more (it was 400 more: four expressions for every pair of clicks)
	Array picks = view->get("picks");
	REQUIRE(picks.size() == 2 + 200);
	CHECK(Array(picks[2 + 198]) == Array({ 20, 1, "N1" }));
	CHECK(Array(picks[2 + 199]) == Array({ 30, "click" }));

	// The page changes the rows: the compiled programs of the old rows are not used for the new ones.
	Array next;
	for (int id : { 70, 80 }) {
		Dictionary d;
		d["id"] = id;
		d["name"] = String("m") + itos(id);
		next.push_back(d);
	}
	model["items"] = next;
	view->notify_changed("items");
	view->update_now();
	rows = view->query_selector_all(".row");
	REQUIRE(rows.size() == 2);
	Ref<HtmlElement> second = rows[1];
	second->click();
	picks = view->get("picks");
	CHECK(Array(picks[picks.size() - 1]) == Array({ 80, 1, "M80" }));
	// The same row element is read from the new row's variable after a reorder.
	Array reordered;
	reordered.push_back(next[1]);
	reordered.push_back(next[0]);
	model["items"] = reordered;
	view->notify_changed("items");
	view->update_now();
	rows = view->query_selector_all(".row");
	Ref<HtmlElement> first = rows[0];
	first->click();
	picks = view->get("picks");
	CHECK(Array(picks[picks.size() - 1]) == Array({ 80, 0, "M80" }));
	memdelete(view);
	script.unref();
}

static Ref<InputEventMouseMotion> motion(const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> m;
	m.instantiate();
	m->set_position(p_pos);
	m->set_global_position(p_pos);
	return m;
}

static Ref<InputEventMouseButton> mouse_button(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> e;
	e.instantiate();
	e->set_position(p_pos);
	e->set_global_position(p_pos);
	e->set_button_index(MouseButton::LEFT);
	e->set_pressed(p_pressed);
	if (p_pressed) {
		e->set_button_mask(MouseButtonMask::LEFT);
	}
	return e;
}

// The timing job of task 721 (bq, machine media): a page of about 1,900 boxes, 300 of them rows with a click and a mouse move handler
// that take arguments, and the input a player gives it: pointer moves, wheel notches, focus moves, a finger dragging, clicks. The page
// listens for none of the scroll, focus or touch events. Only the input calls are timed (not the frames between them). Set HTMLUI_BENCH=1
// to run it for real (it prints `BENCH {...}`: microseconds a round, median and 90th percentile, of each kind of input); without it a few rounds run.
TEST_CASE("[HtmlUI][Events][EventBench] benchmark: pointer moves, scrolling, focus and clicks on a large page with a few handlers (task 721)") {
	ScriptingOn scripting;
	const bool real = OS::get_singleton()->has_environment("HTMLUI_BENCH");
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\nvar picks = 0\nvar tracks = 0\nvar last = 0\nfunc pick(id, i, name):\n\tpicks += 1\n\tlast = id\nfunc track(id, e):\n\ttracks += 1\n");
	REQUIRE(script->reload() == OK);
	Array items;
	for (int i = 0; i < 300; i++) {
		Dictionary d;
		d["id"] = i;
		d["name"] = String("row ") + itos(i);
		items.push_back(d);
	}
	Dictionary model;
	model["items"] = items;
	String html = "<style>body{margin:0;font:14px sans-serif} #s{overflow:auto;height:300px;width:380px} .row{height:30px;display:flex;gap:4px} .row b{width:60px} .box{display:inline-block;width:20px;height:20px;margin:1px}</style>"
				  "<button id='a'>a</button><button id='b'>b</button><div id='s'>"
				  "<template bind:for='item in items' bind:key='item.id'><div class='row' on:click=\"pick(item.id, $index, item.name)\" on:mousemove=\"track(item.id)\"><b>{{ item.id }}</b><i>{{ item.name }}</i></div></template></div>";
	for (int i = 0; i < 1500; i++) {
		html += "<span class='box'></span>";
	}
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(400, 600));
	view->set_manual_clock(true);
	view->set_model(model);
	view->load_html_string(html);
	view->update_now();
	view->process_frame_for_test(0.016);
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	const int warmup = real ? 20 : 1;
	const int rounds = real ? 150 : 3;
	// Each kind of input is timed on its own: the pointer moves inside one row (a hover that does not change, so no style pass runs
	// between them; each calls the row's mousemove handler), the clicks (a handler with three arguments), then what nothing listens to.
	Vector<double> moves, clicks, scrolls, focuses, touches;
	const auto elapsed = [](uint64_t p_from) { return double(OS::get_singleton()->get_ticks_usec() - p_from); };
	for (int round = 0; round < warmup + rounds; round++) {
		uint64_t t = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 60; i++) {
			view->gui_input(motion(Vector2(20 + i * 5, 45)));
		}
		const double t_moves = elapsed(t);
		view->process_frame_for_test(0.016);
		t = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 8; i++) {
			const Vector2 at(30, 45);
			view->gui_input(mouse_button(at, true));
			view->gui_input(mouse_button(at, false));
		}
		const double t_clicks = elapsed(t);
		view->process_frame_for_test(0.016);
		t = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 10; i++) {
			view->gui_input(wheel(Vector2(100, 150)));
		}
		const double t_scroll = elapsed(t);
		view->process_frame_for_test(0.016);
		t = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 6; i++) {
			((i % 2) ? a : b)->focus();
		}
		const double t_focus = elapsed(t);
		view->process_frame_for_test(0.016);
		Vector2 pos(100, 250);
		t = OS::get_singleton()->get_ticks_usec();
		view->gui_input(touch(pos, true));
		for (int i = 0; i < 10; i++) {
			pos.y -= 4;
			view->gui_input(touch_drag(pos, Vector2(0, -4)));
		}
		view->gui_input(touch(pos, false));
		const double t_touch = elapsed(t);
		view->process_frame_for_test(0.016);
		view->get_element_by_id("s")->scroll_to(Vector2(0, 0)); // back to the top: the rows under the pointer are the same every round
		view->process_frame_for_test(0.016);
		view->process_frame_for_test(0.016);
		if (round >= warmup) {
			moves.push_back(t_moves);
			clicks.push_back(t_clicks);
			scrolls.push_back(t_scroll);
			focuses.push_back(t_focus);
			touches.push_back(t_touch);
		}
	}
	CHECK((int)view->get("picks") > 0);
	CHECK((int)view->get("tracks") > 0);
	if (real) {
		const auto p50 = [](Vector<double> &p_values) {
			p_values.sort();
			return (int64_t)p_values[p_values.size() / 2];
		};
		const auto p90 = [](Vector<double> &p_values) {
			return (int64_t)p_values[p_values.size() * 9 / 10];
		};
		print_line(vformat("BENCH {\"moves\":{\"p50\":%d,\"p90\":%d},\"clicks\":{\"p50\":%d,\"p90\":%d},\"wheel\":{\"p50\":%d,\"p90\":%d},\"focus\":{\"p50\":%d,\"p90\":%d},\"touch\":{\"p50\":%d,\"p90\":%d},\"picks\":%d,\"tracks\":%d,\"events\":%d,\"compiles\":%d}",
				p50(moves), p90(moves), p50(clicks), p90(clicks), p50(scrolls), p90(scrolls), p50(focuses), p90(focuses), p50(touches), p90(touches),
				(int)view->get("picks"), (int)view->get("tracks"), (int64_t)view->get_events_made_for_test(), (int64_t)view->get_handler_compiles_for_test()));
	}
	memdelete(view);
	script.unref();
}

} // namespace TestHtmlUIEventCost
