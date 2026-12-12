/**************************************************************************/
/*  test_html_ui_view_transition.h                                        */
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

#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/html_view_transition.h"

// View transitions: the old and the new state snapshotted around a script's change, the pseudo-elements the view adds while it runs
// (styled and animated by the cascade), their default animations at fixed times, what authors can restyle, and how it ends.

namespace TestHtmlUIViewTransition {

using namespace HtmlUI;

struct Changer : public Object {
	HtmlView *view = nullptr;
	int calls = 0;
	String id;
	String style;
	bool remove = false;
	bool add = false;
	void run() {
		calls++;
		if (remove) {
			view->get_element_by_id(id)->remove();
			return;
		}
		if (add) {
			Ref<HtmlElement> e = view->create_element("div");
			e->set_attribute("id", id);
			e->set_attribute("style", style);
			view->get_body()->append_child(e);
			return;
		}
		view->get_element_by_id(id)->set_attribute("style", style);
	}
};

static const char *CARD_STYLE = "view-transition-name:card;position:absolute;background:#f00;";

static HtmlView *make(const String &p_body, const String &p_css = String()) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>html,body{margin:0} " + p_css + "</style>" + p_body);
	view->update_now();
	return view;
}

// Starts a transition and runs the frame it begins in: the old state is captured, the callback runs and the new state is captured there, not
// in the call (as document.startViewTransition() does, a transition starts at the next frame).
static Ref<HtmlViewTransition> begin(HtmlView *p_view, const Callable &p_update) {
	Ref<HtmlViewTransition> t = p_view->start_view_transition(p_update);
	p_view->process_frame_for_test(0.0);
	return t;
}

static String value(HtmlView *p_view, const String &p_selector, const String &p_property) {
	Ref<HtmlElement> e = p_view->query_selector(p_selector);
	REQUIRE_MESSAGE(e.is_valid(), p_selector);
	return e->get_computed_style(p_property);
}

TEST_CASE("[HtmlUI][ViewTransition] a named element morphs from where it was to where it is") {
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:10px;top:20px;width:100px;height:50px'></div>");
	Changer changer;
	changer.view = view;
	changer.id = "a";
	changer.style = String(CARD_STYLE) + "left:210px;top:120px;width:200px;height:100px";
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&changer, &Changer::run));
	REQUIRE(t.is_valid());
	CHECK(changer.calls == 1);
	CHECK_FALSE(t->is_finished());
	CHECK(view->get_view_transition() == t);
	const PackedStringArray names = t->get_names();
	REQUIRE(names.size() == 2);
	CHECK(names[0] == "root");
	CHECK(names[1] == "card");
	// The page already has its new state; the group still shows the old rectangle.
	CHECK(view->get_element_by_id("a")->get_computed_style("left") == "210px");
	CHECK(value(view, "::view-transition-group(card)", "left") == "10px");
	CHECK(value(view, "::view-transition-group(card)", "top") == "20px");
	CHECK(value(view, "::view-transition-group(card)", "width") == "100px");
	CHECK(value(view, "::view-transition-group(card)", "height") == "50px");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.125); // halfway through 0.25s: ease is not linear, so look only for "between"
	const float mid_left = value(view, "::view-transition-group(card)", "left").trim_suffix("px").to_float();
	CHECK(mid_left > 10.0f);
	CHECK(mid_left < 210.0f);
	const float mid_width = value(view, "::view-transition-group(card)", "width").trim_suffix("px").to_float();
	CHECK(mid_width > 100.0f);
	CHECK(mid_width < 200.0f);
	view->process_frame_for_test(0.11);
	CHECK(value(view, "::view-transition-group(card)", "left").trim_suffix("px").to_float() > 205.0f); // nearly there, still animating
	CHECK_FALSE(t->is_finished());
	view->process_frame_for_test(0.05);
	CHECK(t->is_finished()); // the animations ended: the pseudo-elements are gone
	CHECK_FALSE(t->is_skipped());
	CHECK(view->get_view_transition().is_null());
	CHECK(view->query_selector("::view-transition-group(card)").is_null()); // the pseudo-elements went with it
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] the default is a cross-fade of the old and the new image") {
	HtmlView *view = make("<p id='p'>before</p>");
	Changer changer;
	changer.view = view;
	changer.id = "p";
	changer.style = "color:#00f";
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&changer, &Changer::run));
	CHECK(value(view, "::view-transition-old(root)", "opacity") == "1");
	CHECK(value(view, "::view-transition-new(root)", "opacity") == "0");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.2);
	const float old_opacity = value(view, "::view-transition-old(root)", "opacity").to_float();
	const float new_opacity = value(view, "::view-transition-new(root)", "opacity").to_float();
	CHECK(old_opacity < 1.0f);
	CHECK(old_opacity > 0.0f);
	CHECK(new_opacity > 0.0f);
	CHECK(new_opacity < 1.0f);
	CHECK(Math::is_equal_approx(old_opacity + new_opacity, 1.0f)); // the two fades mirror each other
	view->process_frame_for_test(0.2);
	view->process_frame_for_test(0.1);
	CHECK(t->is_finished());
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] the pseudo-elements take author rules and animations") {
	const String css = "::view-transition-group(card) { animation-duration: 1s; animation-timing-function: linear }"
					   "::view-transition-old(root), ::view-transition-new(root) { animation: none }"
					   "::view-transition-old(card) { animation-name: custom-out; animation-duration: 2s; animation-timing-function: linear }"
					   "@keyframes custom-out { from { opacity: 1 } to { opacity: 0.5 } }";
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:0;top:0;width:100px;height:100px'></div>", css);
	Changer changer;
	changer.view = view;
	changer.id = "a";
	changer.style = String(CARD_STYLE) + "left:100px;top:0;width:100px;height:100px";
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&changer, &Changer::run));
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.5);
	CHECK(value(view, "::view-transition-group(card)", "left") == "50px"); // linear, one second
	CHECK(value(view, "::view-transition-old(card)", "opacity") == "0.875"); // a quarter of the way from 1 to 0.5
	CHECK(value(view, "::view-transition-old(root)", "opacity") == "1"); // `animation: none` froze the cross-fade
	CHECK_FALSE(t->is_finished());
	view->process_frame_for_test(0.6);
	CHECK_FALSE(t->is_finished()); // the old image's animation runs for two seconds
	view->process_frame_for_test(1.0);
	view->process_frame_for_test(0.1);
	CHECK(t->is_finished());
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] an element that goes away fades out, one that comes fades in") {
	HtmlView *view = make(String("<div id='gone' style='") + CARD_STYLE + "left:0;top:0;width:50px;height:50px'></div>");
	view->get_element_by_id("gone")->set_attribute("style", String("view-transition-name:old-one;position:absolute;left:0;top:0;width:50px;height:50px;background:#f00"));
	view->update_now();
	Changer remove;
	remove.view = view;
	remove.id = "gone";
	remove.remove = true;
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&remove, &Changer::run));
	PackedStringArray names = t->get_names();
	REQUIRE(names.size() == 2);
	CHECK(names[1] == "old-one");
	CHECK(view->query_selector("::view-transition-old(old-one)").is_valid());
	CHECK(view->query_selector("::view-transition-new(old-one)").is_null()); // nothing to show of the new state
	CHECK(value(view, "::view-transition-group(old-one)", "width") == "50px");
	t->skip_transition();
	memdelete(view);

	view = make("<p>page</p>");
	Changer add;
	add.view = view;
	add.id = "fresh";
	add.add = true;
	add.style = "view-transition-name:fresh;position:absolute;left:30px;top:40px;width:60px;height:70px;background:#0f0";
	t = begin(view, callable_mp(&add, &Changer::run));
	names = t->get_names();
	REQUIRE(names.size() == 2);
	CHECK(names[1] == "fresh");
	CHECK(view->query_selector("::view-transition-old(fresh)").is_null());
	CHECK(view->query_selector("::view-transition-new(fresh)").is_valid());
	CHECK(value(view, "::view-transition-group(fresh)", "left") == "30px");
	CHECK(value(view, "::view-transition-new(fresh)", "opacity") == "0");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] skipping, a second transition, and names that cannot work") {
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:0;top:0;width:10px;height:10px'></div>");
	Changer changer;
	changer.view = view;
	changer.id = "a";
	changer.style = String(CARD_STYLE) + "left:50px;top:0;width:10px;height:10px";
	Ref<HtmlViewTransition> first = begin(view, callable_mp(&changer, &Changer::run));
	CHECK_FALSE(first->is_finished());
	first->skip_transition();
	CHECK(first->is_finished());
	CHECK(first->is_skipped());
	CHECK(view->get_view_transition().is_null());
	CHECK(view->query_selector("::view-transition-group(root)").is_null());
	CHECK(view->get_element_by_id("a")->get_computed_style("left") == "50px"); // the new state stays

	changer.style = String(CARD_STYLE) + "left:80px;top:0;width:10px;height:10px";
	Ref<HtmlViewTransition> second = begin(view, callable_mp(&changer, &Changer::run));
	changer.style = String(CARD_STYLE) + "left:90px;top:0;width:10px;height:10px";
	Ref<HtmlViewTransition> third = begin(view, callable_mp(&changer, &Changer::run));
	CHECK(second->is_finished()); // a new transition skips the one that was running
	CHECK(second->is_skipped());
	CHECK_FALSE(third->is_finished());
	CHECK(changer.calls == 3);
	third->skip_transition();

	// Two elements with one name: the change still happens, nothing animates.
	view->get_body()->append_child(view->create_element("div"));
	Ref<HtmlElement> b = view->get_body()->get_last_child();
	b->set_attribute("style", String(CARD_STYLE) + "left:0;top:50px;width:10px;height:10px");
	view->update_now();
	changer.style = String(CARD_STYLE) + "left:5px;top:0;width:10px;height:10px";
	Ref<HtmlViewTransition> twice = begin(view, callable_mp(&changer, &Changer::run));
	CHECK(twice->is_skipped());
	CHECK(twice->is_finished());
	CHECK(changer.calls == 4);
	CHECK(view->get_element_by_id("a")->get_computed_style("left") == "5px");
	memdelete(view);
}

// A frame is only complete if the page has canvas items to draw: the painter keeps none while its tree is cleared, and a view
// that clears it and repaints a frame later shows the clear colour for that frame (task 231).
TEST_CASE("[HtmlUI][ViewTransition] every frame from the start to the end of a transition has the page drawn") {
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:10px;top:20px;width:100px;height:50px'></div>");
	REQUIRE(view->get_painter().count_items() > 0);
	Changer changer;
	changer.view = view;
	changer.id = "a";
	changer.style = String(CARD_STYLE) + "left:210px;top:120px;width:200px;height:100px";
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&changer, &Changer::run));
	REQUIRE(t.is_valid());
	CHECK_MESSAGE(view->get_painter().count_items() > 0, "the frame the transition starts in has no page");
	int frames = 0;
	while (!t->is_finished() && frames < 120) {
		view->process_frame_for_test(1.0 / 60.0);
		frames++;
		CHECK_MESSAGE(view->get_painter().count_items() > 0, "frame ", frames, " has no page");
	}
	REQUIRE(t->is_finished());
	CHECK(frames > 5);
	CHECK(view->get_view_transition().is_null());
	CHECK_MESSAGE(view->get_painter().count_items() > 0, "the frame the transition ends in has no page");
	view->process_frame_for_test(1.0 / 60.0);
	CHECK(view->get_painter().count_items() > 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] skipping a transition leaves the page drawn at once") {
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:0;top:0;width:10px;height:10px'></div>");
	Changer changer;
	changer.view = view;
	changer.id = "a";
	changer.style = String(CARD_STYLE) + "left:50px;top:0;width:10px;height:10px";
	Ref<HtmlViewTransition> first = begin(view, callable_mp(&changer, &Changer::run));
	view->process_frame_for_test(1.0 / 60.0);
	first->skip_transition();
	CHECK(first->is_skipped());
	CHECK_MESSAGE(view->get_painter().count_items() > 0, "no page between the skip and the next frame");
	// A second transition ends the first one the same way.
	changer.style = String(CARD_STYLE) + "left:80px;top:0;width:10px;height:10px";
	Ref<HtmlViewTransition> second = begin(view, callable_mp(&changer, &Changer::run));
	changer.style = String(CARD_STYLE) + "left:90px;top:0;width:10px;height:10px";
	Ref<HtmlViewTransition> third = begin(view, callable_mp(&changer, &Changer::run));
	CHECK(second->is_skipped());
	CHECK(view->get_painter().count_items() > 0);
	third->skip_transition();
	CHECK(view->get_painter().count_items() > 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] @view-transition and view-transition-name parse") {
	CssStyleSheetData sheet;
	css_parse_stylesheet("@view-transition { navigation: auto } a { view-transition-name: hero }", sheet);
	REQUIRE(sheet.top_level.size() == 2);
	CHECK(sheet.rules[sheet.top_level[0]].type == CSS_RULE_VIEW_TRANSITION);
	CHECK(sheet.rules[sheet.top_level[0]].declarations.size() == 1);
	HtmlView *view = make("<div id='a' style='view-transition-name: hero'></div><div id='b' style='view-transition-name: none'></div><div id='c' style='view-transition-name: auto'></div>");
	CHECK(view->get_element_by_id("a")->get_computed_style("view-transition-name") == "hero");
	CHECK(view->get_element_by_id("b")->get_computed_style("view-transition-name") == "none");
	CHECK(view->get_element_by_id("c")->get_computed_style("view-transition-name") == "none"); // `auto` is not a name
	memdelete(view);
	SelectorList list;
	CHECK(css_parse_selector_list("::view-transition", list));
	CHECK(css_parse_selector_list(":root::view-transition-group(*)", list));
	CHECK(css_parse_selector_list("html::view-transition-old(card), ::view-transition-new(card)", list));
	CHECK_FALSE(css_parse_selector_list("::view-transition-group", list)); // a name is needed
	CHECK_FALSE(css_parse_selector_list("div::view-transition-group(a)", list)); // only the root has them
}

TEST_CASE("[HtmlUI][ViewTransition] the old and the new image add (plus-lighter) inside an isolated image pair") {
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:0;top:0;width:100px;height:50px'></div>");
	Changer changer;
	changer.view = view;
	changer.id = "a";
	changer.style = String(CARD_STYLE) + "left:100px;top:0;width:100px;height:50px";
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&changer, &Changer::run));
	CHECK(value(view, "::view-transition-old(card)", "mix-blend-mode") == "plus-lighter");
	CHECK(value(view, "::view-transition-new(card)", "mix-blend-mode") == "plus-lighter");
	CHECK(value(view, "::view-transition-old(root)", "mix-blend-mode") == "plus-lighter");
	CHECK(value(view, "::view-transition-image-pair(card)", "isolation") == "isolate");
	CHECK(value(view, "::view-transition-group(card)", "mix-blend-mode") == "normal");
	t->skip_transition();
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] the images add through an animation of their own: an author animation that replaces the fade replaces it too") {
	// Chrome 159: the UA names `-ua-mix-blend-mode-plus-lighter` beside the fade, so `animation-name: slide` on one image leaves that image blended normally.
	const String css = "::view-transition-new(root){animation-name:slide} @keyframes slide{from{transform:translateX(100px)}}";
	HtmlView *view = make("<p id='p'>page</p>", css);
	Changer changer;
	changer.view = view;
	changer.id = "p";
	changer.style = "color:#00f";
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&changer, &Changer::run));
	CHECK(value(view, "::view-transition-old(root)", "mix-blend-mode") == "plus-lighter");
	CHECK(value(view, "::view-transition-new(root)", "mix-blend-mode") == "normal");
	t->skip_transition();
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] the new state is live: the group moves towards where the new element is now") {
	// The new element grows for a second after the change. Captured once, the group would end where it stood at the start (100px wide,
	// the same as before, so it would not move at all); following the element it widens as the element does.
	const String css = "@keyframes grow { from { width: 100px } to { width: 300px } }"
					   "::view-transition-group(card) { animation-duration: 1s; animation-timing-function: linear }"
					   "::view-transition-old(card), ::view-transition-new(card), ::view-transition-group(root), ::view-transition-old(root), ::view-transition-new(root) { animation-duration: 1s }";
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:0;top:0;width:100px;height:50px'></div>", css);
	Changer changer;
	changer.view = view;
	changer.id = "a";
	changer.style = String(CARD_STYLE) + "left:0;top:0;width:100px;height:50px;animation:grow 1s linear forwards";
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&changer, &Changer::run));
	CHECK(value(view, "::view-transition-group(card)", "width") == "100px");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.5);
	// Half way: the element is 200px wide, the group is half way from 100 to that.
	const float width = value(view, "::view-transition-group(card)", "width").trim_suffix("px").to_float();
	CHECK(width > 140.0f);
	CHECK(width < 160.0f);
	// The new image keeps the element's own ratio, which changed with it.
	CHECK(view->query_selector("::view-transition-new(card)")->get_attribute("data-vt-w").to_float() > 150.0f);
	view->process_frame_for_test(0.4);
	CHECK(value(view, "::view-transition-group(card)", "width").trim_suffix("px").to_float() > 250.0f);
	t->skip_transition();
	memdelete(view);
}

// A script's update callback that waits: it returns a Signal, or (a GDScript coroutine) an object that emits `completed`.
struct Waiter : public Object {
	int hits = 0;
	Waiter() {
		add_user_signal(MethodInfo("go"));
		add_user_signal(MethodInfo("completed")); // the signal a coroutine's state emits
	}
	Signal wait_for_go() {
		return Signal(this, SNAME("go"));
	}
	Object *wait_for_state() {
		return this;
	}
	void hit() { hits++; }
	void hit_transition(const Ref<HtmlViewTransition> &) { hits++; }
};

TEST_CASE("[HtmlUI][ViewTransition] an update callback that waits keeps the old state, and the new one is captured when it is done") {
	for (const bool coroutine : { false, true }) {
		HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:10px;top:20px;width:100px;height:50px'></div>");
		Changer changer;
		changer.view = view;
		changer.id = "a";
		changer.style = String(CARD_STYLE) + "left:210px;top:120px;width:200px;height:100px";
		Waiter waiter;
		Ref<HtmlViewTransition> t = begin(view, coroutine ? callable_mp(&waiter, &Waiter::wait_for_state) : callable_mp(&waiter, &Waiter::wait_for_go));
		REQUIRE(t.is_valid());
		CHECK_FALSE(t->is_finished());
		CHECK_FALSE(t->is_ready());
		CHECK_FALSE(t->is_update_callback_done());
		CHECK(view->get_view_transition() == t); // the transition is under way, on the old state
		CHECK(view->query_selector("::view-transition-group(card)").is_null()); // nothing to animate yet
		CHECK(t->get_names().size() == 0);
		view->process_frame_for_test(0.5); // a pending callback does not time out here, nor does time move anything
		CHECK_FALSE(t->is_ready());
		// The page changes while the callback waits, then the callback completes.
		changer.run();
		waiter.emit_signal(coroutine ? SNAME("completed") : SNAME("go"));
		CHECK(t->is_update_callback_done());
		CHECK(t->is_ready());
		REQUIRE(t->get_names().size() == 2);
		CHECK(t->get_names()[1] == "card");
		CHECK(value(view, "::view-transition-group(card)", "left") == "10px"); // from where the card was
		for (int i = 0; i < 40 && !t->is_finished(); i++) {
			view->process_frame_for_test(0.05);
		}
		CHECK(t->is_finished());
		CHECK_FALSE(t->is_skipped());
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][ViewTransition] skipping a transition whose update callback waits, and a callback that completes after") {
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:10px;top:20px;width:100px;height:50px'></div>");
	Waiter waiter;
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&waiter, &Waiter::wait_for_go));
	t->skip_transition();
	CHECK(t->is_finished());
	CHECK(t->is_skipped());
	CHECK(view->get_view_transition().is_null());
	CHECK_FALSE(t->is_update_callback_done()); // the callback has not finished, which finished does not wait for here
	waiter.emit_signal(SNAME("go"));
	CHECK(t->is_update_callback_done());
	CHECK(view->get_view_transition().is_null()); // late: nothing starts
	CHECK_FALSE(t->is_ready());
	// A second transition replaces one that waits.
	Ref<HtmlViewTransition> first = begin(view, callable_mp(&waiter, &Waiter::wait_for_go));
	Ref<HtmlViewTransition> second = begin(view, Callable());
	CHECK(first->is_skipped());
	waiter.emit_signal(SNAME("go"));
	CHECK(view->get_view_transition() == second);
	second->skip_transition();
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] ready, finished and the update callback are awaitable at any time") {
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:10px;top:20px;width:100px;height:50px'></div>");
	Changer changer;
	changer.view = view;
	changer.id = "a";
	changer.style = String(CARD_STYLE) + "left:210px;top:120px;width:200px;height:100px";
	Ref<HtmlViewTransition> t = begin(view, callable_mp(&changer, &Changer::run));
	Waiter waiter;
	// Asked before it happens: the signal fires when it does. Asked after: it fires at the next idle frame.
	Signal finished = t->wait_finished();
	finished.connect(callable_mp(&waiter, &Waiter::hit));
	MessageQueue::get_singleton()->flush();
	CHECK(waiter.hits == 0);
	Signal ready_now = t->wait_ready(); // already ready: nothing was waiting for it
	ready_now.connect(callable_mp(&waiter, &Waiter::hit));
	Signal update_now = t->wait_update_callback_done();
	update_now.connect(callable_mp(&waiter, &Waiter::hit));
	CHECK(waiter.hits == 0);
	MessageQueue::get_singleton()->flush();
	CHECK(waiter.hits == 2);
	for (int i = 0; i < 40 && !t->is_finished(); i++) {
		view->process_frame_for_test(0.05);
	}
	REQUIRE(t->is_finished());
	MessageQueue::get_singleton()->flush();
	CHECK(waiter.hits == 3);
	Signal again = t->wait_finished(); // long after
	again.connect(callable_mp(&waiter, &Waiter::hit));
	MessageQueue::get_singleton()->flush();
	CHECK(waiter.hits == 4);
	memdelete(view);
}

struct Order : public Object {
	String log;
	void first() { log += "1"; }
	void second() { log += "2"; }
	void third() { log += "3"; }
};

static String page(bool p_opt_in, int p_left) {
	return String("<style>") + (p_opt_in ? "@view-transition { navigation: auto }" : "") + " html,body{margin:0} #a{view-transition-name:card;position:absolute;top:20px;width:100px;height:50px;background:#f00;left:" + itos(p_left) + "px}</style><div id='a'></div>";
}

TEST_CASE("[HtmlUI][ViewTransition] @view-transition navigation: loading another page animates when both pages opt in") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	Waiter waiter;
	view->connect(SNAME("view_transition_started"), callable_mp(&waiter, &Waiter::hit_transition));
	view->load_html_string(page(true, 10));
	view->update_now();
	CHECK(view->get_view_transition().is_null());
	view->load_html_string(page(true, 210));
	// The old page is held while the new one is made ready.
	Ref<HtmlViewTransition> t = view->get_view_transition();
	REQUIRE(t.is_valid());
	CHECK_FALSE(t->is_ready());
	CHECK(waiter.hits == 0);
	view->update_now();
	CHECK(t->is_ready());
	CHECK(waiter.hits == 1);
	REQUIRE(t->get_names().size() == 2);
	CHECK(t->get_names()[1] == "card");
	CHECK(view->get_element_by_id("a")->get_computed_style("left") == "210px"); // the page is the new one
	CHECK(value(view, "::view-transition-group(card)", "left") == "10px"); // the group starts where the old page's card was
	for (int i = 0; i < 40 && !t->is_finished(); i++) {
		view->process_frame_for_test(0.05);
	}
	CHECK(t->is_finished());
	CHECK_FALSE(t->is_skipped());
	CHECK(view->get_view_transition().is_null());
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] @view-transition navigation: both pages have to opt in, and a reload is no navigation") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(page(false, 10));
	view->update_now();
	view->load_html_string(page(true, 210)); // the page being left did not opt in
	CHECK(view->get_view_transition().is_null());
	view->update_now();
	CHECK(view->get_view_transition().is_null());
	// The page being left opted in; the page coming did not: held until the new page says, then it shows at once.
	view->load_html_string(page(false, 20));
	Ref<HtmlViewTransition> held = view->get_view_transition();
	REQUIRE(held.is_valid());
	view->update_now();
	CHECK(held->is_finished());
	CHECK(held->is_skipped());
	CHECK(view->get_view_transition().is_null());
	CHECK(view->get_element_by_id("a")->get_computed_style("left") == "20px");
	// The same source again: a reload.
	view->load_html_string(page(true, 10));
	view->update_now();
	view->load_html_string(page(true, 10));
	CHECK(view->get_view_transition().is_null());
	memdelete(view);
}

// ---- Deferred callbacks, types, pageswap and pagereveal ----

TEST_CASE("[HtmlUI][ViewTransition] the update callback runs at the next frame, after the old state is captured") {
	// Chrome 159: startViewTransition() returns at once, the callback runs after the next frame's rendering, so a change made right after the
	// call is in the old state, and `:active-view-transition` matches from the call.
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:10px;top:20px;width:100px;height:50px'></div><p id='m'>m</p>", "#m{color:#0000ff} html:active-view-transition #m{color:#ff0000}");
	Changer changer;
	changer.view = view;
	changer.id = "a";
	changer.style = String(CARD_STYLE) + "left:210px;top:120px;width:200px;height:100px";
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(0, 0, 255)");
	Ref<HtmlViewTransition> t = view->start_view_transition(callable_mp(&changer, &Changer::run));
	CHECK(changer.calls == 0);
	CHECK(view->get_view_transition() == t);
	CHECK_FALSE(t->is_ready());
	CHECK_FALSE(t->is_update_callback_done());
	CHECK(t->get_names().size() == 0);
	view->update_now(); // a layout pass is not a frame: the transition has not begun
	CHECK(changer.calls == 0);
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(255, 0, 0)");
	// A change made after the call, before the frame: the old state is the page as it is at the frame.
	view->get_element_by_id("a")->set_attribute("style", String(CARD_STYLE) + "left:30px;top:20px;width:100px;height:50px");
	view->process_frame_for_test(0.0);
	CHECK(changer.calls == 1);
	CHECK(t->is_update_callback_done());
	CHECK(t->is_ready());
	CHECK(value(view, "::view-transition-group(card)", "left") == "30px");
	for (int i = 0; i < 40 && !t->is_finished(); i++) {
		view->process_frame_for_test(0.05);
	}
	CHECK(t->is_finished());
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(0, 0, 255)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] a transition skipped before its frame still runs its callback, in order") {
	HtmlView *view = make(String("<div id='a' style='") + CARD_STYLE + "left:10px;top:20px;width:100px;height:50px'></div>");
	Order order;
	Ref<HtmlViewTransition> first = view->start_view_transition(callable_mp(&order, &Order::first));
	first->skip_transition();
	CHECK(view->get_view_transition().is_null());
	CHECK(order.log == "");
	CHECK_FALSE(first->is_finished()); // it finishes after its callback, as in a browser
	Ref<HtmlViewTransition> second = view->start_view_transition(callable_mp(&order, &Order::second));
	Ref<HtmlViewTransition> third = view->start_view_transition(callable_mp(&order, &Order::third));
	CHECK(view->get_view_transition() == third);
	CHECK(order.log == "");
	view->process_frame_for_test(0.0);
	CHECK(order.log == "123"); // the skipped ones first, then the one that goes on
	CHECK(first->is_finished());
	CHECK(first->is_skipped());
	CHECK(second->is_finished());
	CHECK(second->is_skipped());
	CHECK(third->is_ready());
	CHECK_FALSE(third->is_skipped());
	third->skip_transition();
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] types: start_view_transition(update, types), :active-view-transition-type() and the type set") {
	const String css = "#m{color:#0000ff} html:active-view-transition-type(slide) #m{color:#ff0000} html:active-view-transition-type(other, fade) #m{color:#00ff00}"
					   "html:active-view-transition-type(slide)::view-transition-group(root){animation-duration:3s}";
	HtmlView *view = make("<div id='a' style='view-transition-name:card;position:absolute;width:10px;height:10px'></div><p id='m'>m</p>", css);
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(0, 0, 255)");
	PackedStringArray types;
	types.push_back("slide");
	types.push_back("slide"); // a set
	Ref<HtmlViewTransition> t = view->start_view_transition(Callable(), types);
	CHECK(t->get_types().size() == 1);
	CHECK(t->has_type("slide"));
	view->update_now();
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(255, 0, 0)"); // active from the call, before its frame
	view->process_frame_for_test(0.0);
	CHECK(value(view, "::view-transition-group(root)", "animation-duration") == "3s"); // the pseudo-element reads it from the document element
	t->add_type("fade");
	view->update_now();
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(0, 255, 0)"); // the later rule wins, one of its types is there
	t->remove_type("fade");
	t->remove_type("slide");
	CHECK(t->get_types().size() == 0);
	view->update_now();
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(0, 0, 255)"); // active, with no type that a rule names
	t->set_types(types);
	view->update_now();
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(255, 0, 0)");
	t->skip_transition();
	view->update_now();
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(0, 0, 255)"); // not active any more
	CHECK_FALSE(view->query_selector("html")->matches("html:active-view-transition-type(slide)"));
	// The selector's forms.
	SelectorList list;
	CHECK(css_parse_selector_list(":root:active-view-transition", list));
	CHECK(css_parse_selector_list("html:active-view-transition-type(a, b)::view-transition-old(root)", list));
	CHECK_FALSE(css_parse_selector_list(":active-view-transition-type()", list));
	CHECK_FALSE(css_parse_selector_list(":active-view-transition-type(1)", list));
	CHECK_FALSE(css_parse_selector_list("div:active-view-transition-type(a)::view-transition-old(root)", list)); // only the root has a transition
	memdelete(view);
}

// pageswap and pagereveal: the events of a page change, and the types the pages name.
struct PageEvents : public Object {
	String log;
	Ref<HtmlViewTransition> swap_transition;
	Ref<HtmlViewTransition> reveal_transition;
	bool skip_in_swap = false;
	bool skip_in_reveal = false;
	String add_in_swap;
	String add_in_reveal;
	String types_in_swap;
	String types_in_reveal;
	static String join(const Ref<HtmlViewTransition> &p_t) {
		String out;
		for (const String &t : p_t->get_types()) {
			out += (out.is_empty() ? "" : "|") + t;
		}
		return out;
	}
	void on_swap(const Ref<HtmlEvent> &p_event) {
		log += "S";
		swap_transition = p_event->get_view_transition();
		log += swap_transition.is_valid() ? "t" : "n";
		if (swap_transition.is_valid()) {
			types_in_swap = join(swap_transition);
			if (!add_in_swap.is_empty()) {
				swap_transition->add_type(add_in_swap);
			}
			if (skip_in_swap) {
				swap_transition->skip_transition();
			}
		}
	}
	void on_reveal(const Ref<HtmlEvent> &p_event) {
		log += "R";
		reveal_transition = p_event->get_view_transition();
		log += reveal_transition.is_valid() ? "t" : "n";
		if (reveal_transition.is_valid()) {
			types_in_reveal = join(reveal_transition);
			if (!add_in_reveal.is_empty()) {
				reveal_transition->add_type(add_in_reveal);
			}
			if (skip_in_reveal) {
				reveal_transition->skip_transition();
			}
		}
	}
};

static String nav_page(const String &p_navigation, const String &p_types, int p_left) {
	return String("<style>@view-transition {") + (p_navigation.is_empty() ? "" : " navigation:" + p_navigation + ";") + (p_types.is_empty() ? "" : " types:" + p_types + ";") +
			" } html,body{margin:0} #a{view-transition-name:card;position:absolute;top:20px;width:100px;height:50px;background:#f00;left:" + itos(p_left) +
			"px} #m{color:#0000ff} html:active-view-transition-type(c) #m{color:#ff0000}</style><div id='a'></div><p id='m'>m</p>";
}

static void listen(HtmlView *p_view, PageEvents &p_events) {
	p_view->get_document_element()->add_event_listener("pageswap", callable_mp(&p_events, &PageEvents::on_swap));
	p_view->get_document_element()->add_event_listener("pagereveal", callable_mp(&p_events, &PageEvents::on_reveal));
}

TEST_CASE("[HtmlUI][ViewTransition] pageswap and pagereveal: the old page names its types, the new page its own") {
	// Chrome 159: pageswap on the page that is left carries the transition with that page's `types`; pagereveal on the page that comes carries
	// it with the new page's `types` (the old page's are not passed on); a handler may add types, and both pages' rules see them.
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	PageEvents events;
	view->load_html_string(nav_page("auto", "a b", 10));
	listen(view, events);
	view->update_now();
	CHECK(events.log == "Rn"); // the first page: pagereveal, no transition
	events.log = "";
	events.add_in_swap = "swapadded";
	events.add_in_reveal = "revealadded";
	view->load_html_string(nav_page("auto", "c d", 210));
	CHECK(events.log == "St"); // pageswap is dispatched before the page goes, with the transition
	CHECK(events.types_in_swap == "a|b");
	CHECK(events.swap_transition->get_types().size() == 3);
	CHECK(view->get_view_transition() == events.swap_transition);
	listen(view, events);
	view->update_now();
	CHECK(events.log == "StRt");
	CHECK(events.reveal_transition == events.swap_transition); // the one transition of the change
	CHECK(events.types_in_reveal == "c|d");
	CHECK(events.reveal_transition->has_type("revealadded"));
	CHECK_FALSE(events.reveal_transition->has_type("a"));
	CHECK(events.reveal_transition->is_ready());
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(255, 0, 0)"); // the new page's rule reads the new page's type
	for (int i = 0; i < 40 && !events.reveal_transition->is_finished(); i++) {
		view->process_frame_for_test(0.05);
	}
	CHECK(events.reveal_transition->is_finished());
	CHECK(view->get_element_by_id("m")->get_computed_style("color") == "rgb(0, 0, 255)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] pagereveal fires in the first frame of a page, once") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	PageEvents events;
	view->load_html_string(nav_page("", "", 10));
	listen(view, events);
	CHECK(events.log == "");
	view->process_frame_for_test(0.0);
	CHECK(events.log == "Rn");
	view->process_frame_for_test(0.1);
	view->update_now();
	CHECK(events.log == "Rn");
	memdelete(view);
}

TEST_CASE("[HtmlUI][ViewTransition] pageswap and pagereveal when a page does not opt in, when a handler skips, and for a reload") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	PageEvents events;
	// Neither page opts in: both events fire, without a transition.
	view->load_html_string(nav_page("", "", 10));
	listen(view, events);
	view->update_now();
	events.log = "";
	view->load_html_string(nav_page("", "", 20));
	listen(view, events);
	view->update_now();
	CHECK(events.log == "SnRn");
	CHECK(view->get_view_transition().is_null());
	// The page left opted in, the page that comes did not: pageswap had the transition, pagereveal has none.
	events.log = "";
	view->load_html_string(nav_page("auto", "", 30));
	listen(view, events);
	view->update_now();
	view->process_frame_for_test(0.0);
	events.log = "";
	for (int i = 0; i < 40 && view->get_view_transition().is_valid(); i++) {
		view->process_frame_for_test(0.05);
	}
	view->load_html_string(nav_page("", "", 40));
	listen(view, events);
	Ref<HtmlViewTransition> held = events.swap_transition;
	CHECK(events.log == "St");
	view->update_now();
	CHECK(events.log == "StRn");
	CHECK(held->is_skipped());
	CHECK(view->get_view_transition().is_null());
	// A handler that skips in pageswap: no transition, pagereveal has none.
	view->load_html_string(nav_page("auto", "", 10));
	listen(view, events);
	view->update_now();
	view->process_frame_for_test(0.0);
	events.log = "";
	events.skip_in_swap = true;
	view->load_html_string(nav_page("auto", "", 50));
	listen(view, events);
	CHECK(view->get_view_transition().is_null());
	view->update_now();
	CHECK(events.log == "StRn");
	CHECK(events.swap_transition->is_skipped());
	events.skip_in_swap = false;
	// A handler that skips in pagereveal: the new page shows at once.
	view->load_html_string(nav_page("auto", "", 60));
	listen(view, events);
	view->update_now();
	view->process_frame_for_test(0.0);
	for (int i = 0; i < 40 && view->get_view_transition().is_valid(); i++) {
		view->process_frame_for_test(0.05);
	}
	events.log = "";
	events.skip_in_reveal = true;
	view->load_html_string(nav_page("auto", "", 70));
	listen(view, events);
	view->update_now();
	CHECK(events.log == "StRt");
	CHECK(events.reveal_transition->is_skipped());
	CHECK(view->get_view_transition().is_null());
	CHECK(view->get_element_by_id("a")->get_computed_style("left") == "70px");
	// The same source again is a reload, not a navigation: no events.
	events.log = "";
	view->load_html_string(nav_page("auto", "", 70));
	listen(view, events);
	view->update_now();
	CHECK(events.log == "");
	memdelete(view);
}

} // namespace TestHtmlUIViewTransition
