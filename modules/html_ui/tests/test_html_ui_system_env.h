/**************************************************************************/
/*  test_html_ui_system_env.h                                             */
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

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_system_env.h"
#include "modules/html_ui/view/html_view.h"

// The display server's answers (colour scheme, scale, high contrast, safe area) are asked once for every view, not by each view on its
// own timer: new views and updates ask nothing, a notification or the slow poll asks again.

namespace TestHtmlUISystemEnv {

using namespace HtmlUI;

static void update_view(HtmlView *p_view) {
	p_view->set_size(Size2(300, 200));
	p_view->load_html_string("<div id='a'>x</div>");
	p_view->update_now();
	p_view->set_size(Size2(320, 200));
	p_view->update_now();
}

TEST_CASE("[HtmlUI][SystemEnvironment] views share one set of answers and ask the display server once") {
	SystemEnvironment::reset_for_tests();
	HtmlView *first = memnew(HtmlView);
	update_view(first);
	const uint32_t after_first = SystemEnvironment::get_poll_count();
	CHECK(after_first >= 1);
	// More views, more updates, even a view that comes later: no question to the display server (it used to be one per view and
	// then one a second per view).
	Vector<HtmlView *> views;
	for (int i = 0; i < 5; i++) {
		HtmlView *v = memnew(HtmlView);
		update_view(v);
		views.push_back(v);
	}
	first->update_now();
	CHECK_MESSAGE(SystemEnvironment::get_poll_count() == after_first, "a new view or an update asked the display server");
	// Time passing alone does not ask either: the slow poll is run by tick().
	OS::get_singleton()->delay_usec(2000);
	first->update_now();
	CHECK(SystemEnvironment::get_poll_count() == after_first);

	const uint32_t polls = SystemEnvironment::get_poll_count();

	// A notification (invalidate()) makes the next read ask, once for all the views.
	SystemEnvironment::invalidate();
	for (HtmlView *v : views) {
		v->set_size(Size2(310, 200));
		v->update_now();
	}
	first->update_now();
	CHECK(SystemEnvironment::get_poll_count() > polls);
	const uint32_t after_invalidate = SystemEnvironment::get_poll_count();

	// The slow poll: nothing while the interval has not passed, then one question a frame however many views tick in it.
	uint64_t frame = 100;
	CHECK_FALSE(SystemEnvironment::tick(frame));
	CHECK(SystemEnvironment::get_poll_count() == after_invalidate);
	SystemEnvironment::set_poll_interval_usec(1);
	OS::get_singleton()->delay_usec(50);
	CHECK_FALSE(SystemEnvironment::tick(frame)); // the first question of several
	CHECK(SystemEnvironment::get_poll_count() == after_invalidate + 1);
	SystemEnvironment::set_poll_interval_usec(60000000);
	for (int i = 0; i < 5; i++) {
		CHECK_FALSE(SystemEnvironment::tick(frame));
	}
	CHECK_MESSAGE(SystemEnvironment::get_poll_count() == after_invalidate + 1, "two questions in one frame");
	int asked = 1;
	bool done = false;
	while (!done && asked < 50) {
		done = SystemEnvironment::tick(++frame);
		asked++;
		CHECK(SystemEnvironment::get_poll_count() == after_invalidate + asked);
	}
	CHECK(done);
	CHECK_FALSE(SystemEnvironment::tick(++frame)); // and then the interval starts again
	CHECK(SystemEnvironment::get_poll_count() == after_invalidate + asked);

	// A notification in the middle of it asks everything at once, and the slow poll is over.
	SystemEnvironment::set_poll_interval_usec(1);
	OS::get_singleton()->delay_usec(50);
	CHECK_FALSE(SystemEnvironment::tick(++frame));
	SystemEnvironment::set_poll_interval_usec(60000000);
	SystemEnvironment::invalidate();
	CHECK(SystemEnvironment::tick(++frame));
	CHECK_FALSE(SystemEnvironment::tick(++frame));

	for (HtmlView *v : views) {
		memdelete(v);
	}
	memdelete(first);
	SystemEnvironment::reset_for_tests();
}

TEST_CASE("[SceneTree][HtmlUI][SystemEnvironment] a view entering a tree asks the display server nothing once one has asked about the window") {
	SystemEnvironment::reset_for_tests();
	// They get the theme notification on entering and ask for their window: the first one asks about it, the next ones nothing.
	HtmlView *in_tree = memnew(HtmlView);
	SceneTree::get_singleton()->get_root()->add_child(in_tree);
	update_view(in_tree);
	const uint32_t after_window = SystemEnvironment::get_poll_count();
	CHECK(after_window >= 1);
	for (int i = 0; i < 3; i++) {
		HtmlView *v = memnew(HtmlView);
		SceneTree::get_singleton()->get_root()->add_child(v);
		update_view(v);
		SceneTree::get_singleton()->get_root()->remove_child(v);
		memdelete(v);
	}
	CHECK_MESSAGE(SystemEnvironment::get_poll_count() == after_window, "a view entering the tree asked the display server");
	SceneTree::get_singleton()->get_root()->remove_child(in_tree);
	memdelete(in_tree);
	SystemEnvironment::reset_for_tests();
}

TEST_CASE("[HtmlUI][SystemEnvironment] the answers still reach media queries and env()") {
	SystemEnvironment::reset_for_tests();
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 100));
	view->add_stylesheet_string("body{margin:0} #a{height:10px;width:calc(100px + env(safe-area-inset-left, 7px))} @media (hover: hover) {#a{height:20px}}");
	view->load_html_string("<div id='a'></div>");
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x == doctest::Approx(100.0f)); // headless: no inset
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.y == doctest::Approx(20.0f));
	view->set_env_variable("safe-area-inset-left", "30px");
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x == doctest::Approx(130.0f));
	memdelete(view);
	SystemEnvironment::reset_for_tests();
}

} // namespace TestHtmlUISystemEnv
