/**************************************************************************/
/*  test_html_ui_tester.h                                                 */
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
#include "core/io/image.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_screens.h"
#include "modules/html_ui/view/html_ui_tester.h"
#include "modules/html_ui/view/html_view.h"

// HtmlUITester: every call of the test API, the clock, the failure list, and the golden comparison (headless: the picture
// side is exercised with images made in the test; a real capture needs a window, see examples/pause_menu/tests).

namespace TestHtmlUITester {

using namespace HtmlUI;

struct Log : public Object {
	Vector<String> log;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) { log.push_back(p_event->get_type() + "@" + p_name); }
	String joined() const { return String(",").join(log); }
};

// The InputMap and Input singletons a unit test run does not create, for the tests that press actions as a player does.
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

static Ref<HtmlUITester> make(const String &p_html, const Vector2 &p_size = Vector2(400, 400)) {
	Ref<HtmlUITester> t = HtmlUITester::from_html(p_html, p_size);
	t->set_print_failures(false); // the failures are what the test looks at
	return t;
}

static const char *PAGE = "<style>body{margin:0} button{display:block;width:100px;height:40px;margin:0} .b:hover{width:140px}"
						  " #in{display:block;width:200px;height:30px;margin:0}</style>"
						  "<button id='one' class='b'>One</button><button id='two' class='b'>Two</button><input id='in' value=''>"
						  "<ul><li class='item'>a</li><li class='item'>b</li><li class='item'>c</li></ul>";

TEST_CASE("[HtmlUI][Tester] query, query_all, exists and count") {
	Ref<HtmlUITester> t = make(PAGE);
	CHECK(t->query("#one").is_valid());
	CHECK(t->query("#nope").is_null());
	CHECK(t->query_all(".item").size() == 3);
	CHECK(t->exists(".b"));
	CHECK_FALSE(t->exists(".nothing"));
	CHECK(t->count(".b") == 2);
	CHECK(t->get_rect("#one").size.is_equal_approx(Vector2(100, 40)));
	CHECK(t->get_failure_count() == 0);
}

TEST_CASE("[HtmlUI][Tester] click presses at the element's centre and the page hears the whole click") {
	Ref<HtmlUITester> t = make(PAGE);
	Log log;
	Ref<HtmlElement> one = t->query("#one");
	for (const char *type : { "mousemove", "mousedown", "mouseup", "click" }) {
		one->add_event_listener(type, callable_mp(&log, &Log::on).bind("one"));
	}
	CHECK(t->click("#one"));
	CHECK(log.joined() == "mousemove@one,mousedown@one,mouseup@one,click@one");
	log.log.clear();
	CHECK(t->click(one)); // an HtmlElement works as well as a selector
	CHECK(log.joined() == "mousemove@one,mousedown@one,mouseup@one,click@one");
	CHECK(t->get_failure_count() == 0);

	// A selector that matches nothing is a failure with the selector in it.
	CHECK_FALSE(t->click("#missing"));
	CHECK(t->get_failure_count() == 1);
	CHECK(t->get_last_error().contains("#missing"));
}

TEST_CASE("[HtmlUI][Tester] click refuses an element that something else covers, and one that has no box") {
	Ref<HtmlUITester> t = make("<style>body{margin:0} #a{position:absolute;left:0;top:0;width:100px;height:100px} #cover{position:absolute;left:0;top:0;width:100px;height:100px}"
							   " #gone{display:none}</style><button id='a'>a</button><div id='cover'></div><button id='gone'>g</button>");
	Log log;
	t->query("#a")->add_event_listener("click", callable_mp(&log, &Log::on).bind("a"));
	CHECK_FALSE(t->click("#a"));
	CHECK(t->get_last_error().contains("covered"));
	CHECK(t->get_last_error().contains("#cover"));
	CHECK(log.joined().is_empty());
	CHECK_FALSE(t->click("#gone"));
	CHECK(t->get_last_error().contains("no box"));
	// A test that wants the real mouse path can turn the check off: the click goes to what is on top.
	t->set_strict_hit_test(false);
	Log cover;
	t->query("#cover")->add_event_listener("click", callable_mp(&cover, &Log::on).bind("cover"));
	CHECK(t->click("#a"));
	CHECK(cover.joined() == "click@cover");
}

TEST_CASE("[HtmlUI][Tester] hover applies :hover and a frame passes") {
	Ref<HtmlUITester> t = make(PAGE);
	CHECK(t->assert_style("#one", "width", "100px"));
	CHECK(t->hover("#one"));
	CHECK(t->assert_style("#one", "width", "140px"));
	CHECK(t->hover("#two"));
	CHECK(t->assert_style("#one", "width", "100px"));
	CHECK(t->assert_style("#two", "width", "140px"));
}

TEST_CASE("[HtmlUI][Tester] type_text, press_key, focus and blur") {
	Ref<HtmlUITester> t = make(PAGE);
	CHECK_FALSE(t->type_text("x")); // nothing has focus yet
	CHECK(t->get_failure_count() == 1);
	CHECK(t->type_text("Hi there 42", "#in"));
	CHECK(t->assert_focused("#in"));
	CHECK(t->assert_value("#in", "Hi there 42"));
	CHECK(t->press_key(Key::BACKSPACE));
	CHECK(t->assert_value("#in", "Hi there 4"));
	CHECK(t->press_key(Key::A, false, true)); // ctrl+a, then typing replaces the selection
	CHECK(t->type_text("new"));
	CHECK(t->assert_value("#in", "new"));
	CHECK(t->blur());
	CHECK(t->get_focused().is_null());
	CHECK(t->focus("#one"));
	CHECK(t->assert_focused("#one"));
	CHECK_FALSE(t->focus(".item")); // a list item cannot take focus
	CHECK(t->get_last_error().contains("cannot take focus"));
}

TEST_CASE("[HtmlUI][Tester] press_action reaches the focused element; hold_seconds runs the clock between press and release") {
	InputGuard input;
	Ref<HtmlUITester> t = make("<button id='b'>b</button>");
	Log log;
	Ref<HtmlElement> b = t->query("#b");
	b->add_event_listener("action", callable_mp(&log, &Log::on).bind("b"));
	b->add_event_listener("actionup", callable_mp(&log, &Log::on).bind("b"));
	b->add_event_listener("click", callable_mp(&log, &Log::on).bind("b"));
	CHECK(t->focus("#b"));
	t->press_action("ui_accept");
	CHECK(log.joined() == "action@b,click@b,actionup@b");
	const double before = t->get_time();
	t->press_action("ui_accept", 0.5);
	CHECK(t->get_time() - before >= 0.5);
}

TEST_CASE("[HtmlUI][Tester] press_action holds: a hold-to-confirm button completes after its time and not before") {
	InputGuard input;
	Ref<HtmlUITester> t = make("<button id='h' style='-godot-hold-duration:1s'>hold</button>");
	Log log;
	Ref<HtmlElement> h = t->query("#h");
	h->add_event_listener("holdcomplete", callable_mp(&log, &Log::on).bind("h"));
	h->add_event_listener("holdcancel", callable_mp(&log, &Log::on).bind("h"));
	h->add_event_listener("click", callable_mp(&log, &Log::on).bind("h"));
	CHECK(t->focus("#h"));
	t->press_action("ui_accept", 0.4);
	CHECK(log.joined() == "holdcancel@h");
	log.log.clear();
	t->press_action("ui_accept", 1.2);
	CHECK(log.joined() == "holdcomplete@h,click@h");
}

TEST_CASE("[HtmlUI][Tester] drag moves the pointer in steps and the drag and drop events follow") {
	Ref<HtmlUITester> t = make("<style>body{margin:0} .r{width:100px;height:100px}</style>"
							   "<div class='r' id='a' draggable='true'>A</div><div class='r' id='b'>B</div>");
	Log log;
	Ref<HtmlElement> a = t->query("#a");
	Ref<HtmlElement> b = t->query("#b");
	for (const char *type : { "dragstart", "dragend" }) {
		a->add_event_listener(type, callable_mp(&log, &Log::on).bind("a"));
	}
	struct Accept : public Object {
		Vector<String> log;
		void on(const Ref<HtmlEvent> &p_event) {
			log.push_back(p_event->get_type());
			p_event->prevent_default();
		}
	} accept;
	b->add_event_listener("dragover", callable_mp(&accept, &Accept::on));
	b->add_event_listener("drop", callable_mp(&accept, &Accept::on));
	CHECK(t->drag("#a", "#b"));
	CHECK(log.joined() == "dragstart@a,dragend@a");
	CHECK(accept.log.has("dragover"));
	CHECK(accept.log.has("drop"));
	CHECK_FALSE(t->drag("#a", "#missing"));
}

TEST_CASE("[HtmlUI][Tester] scroll moves a scroll container, and an element out of view is scrolled to before a click") {
	Ref<HtmlUITester> t = make("<style>body{margin:0} #box{width:200px;height:100px;overflow:auto} .row{height:50px}</style>"
							   "<div id='box'><div class='row'>1</div><div class='row'>2</div><div class='row'>3</div><div class='row'>4</div>"
							   "<div class='row' id='last'>5</div></div>");
	Log log;
	t->query("#last")->add_event_listener("click", callable_mp(&log, &Log::on).bind("last"));
	CHECK(t->assert_visible("#last", false));
	CHECK(t->click("#last"));
	CHECK(log.joined() == "click@last");
	CHECK(t->assert_visible("#last"));
}

TEST_CASE("[HtmlUI][Tester] the clock: advance, step, settle and wait_for are deterministic") {
	const char *html = "<style>body{margin:0} #t{width:10px;height:10px;opacity:0;transition:opacity 1s linear} #t.on{opacity:1}"
					   " @keyframes show{0%,50%{visibility:hidden}51%,100%{visibility:visible}} #late{width:10px;height:10px;animation:show 1s linear forwards}</style>"
					   "<div id='t'></div><div id='late'></div>";
	Ref<HtmlUITester> t = make(html);
	t->query("#t")->add_class("on");
	t->advance(0.5);
	CHECK(t->get_time() == doctest::Approx(0.5));
	const double half = t->query("#t")->get_computed_style("opacity").to_float();
	CHECK(half == doctest::Approx(0.5).epsilon(0.05));
	CHECK(t->settle());
	CHECK(t->assert_style("#t", "opacity", "1"));

	// A second tester over the same page walks the same values at the same virtual times.
	Ref<HtmlUITester> u = make(html);
	u->query("#t")->add_class("on");
	u->advance(0.5);
	CHECK(u->query("#t")->get_computed_style("opacity").to_float() == doctest::Approx(half));

	// wait_for: a selector waits for the element to be there and visible; the clock is the test's own.
	Ref<HtmlUITester> w = make(html);
	CHECK(w->wait_for("#late", 2.0));
	CHECK(w->get_time() >= 0.5);
	CHECK(w->get_time() < 0.6);
	Ref<HtmlUITester> early = make(html);
	CHECK_FALSE(early->wait_for("#late", 0.3));
	CHECK(early->get_last_error().contains("#late"));
	CHECK(early->get_time() >= 0.3);
}

struct Counter : public Object {
	int n = 0;
	bool reached() { return ++n >= 5; }
	bool never() { return false; }
};

TEST_CASE("[HtmlUI][Tester] wait_for takes a predicate; wait_until_gone and wait_for_text") {
	Ref<HtmlUITester> t = make("<style>body{margin:0} #x{width:10px;height:10px;animation:gone .5s linear forwards} @keyframes gone{to{display:none}}</style>"
							   "<div id='x'></div><p id='p'>one</p>");
	Counter c;
	CHECK(t->wait_for(callable_mp(&c, &Counter::reached), 1.0));
	CHECK(c.n == 5);
	CHECK_FALSE(t->wait_for(callable_mp(&c, &Counter::never), 0.2));
	CHECK(t->wait_until_gone("#x", 2.0));
	t->query("#p")->set_text_content("two");
	CHECK(t->wait_for_text("#p", "two", 0.1));
	CHECK_FALSE(t->wait_for_text("#p", "three", 0.1));
	CHECK_FALSE(t->wait_for(5)); // neither a selector nor a Callable
}

TEST_CASE("[HtmlUI][Tester] assertions pass and fail with a message that names the target and both values") {
	Ref<HtmlUITester> t = make(PAGE);
	CHECK(t->assert_exists(".item", 3));
	CHECK_FALSE(t->assert_exists(".item", 2));
	CHECK(t->get_last_error().contains("matches 3"));
	CHECK(t->assert_missing(".nope"));
	CHECK_FALSE(t->assert_missing(".item"));
	CHECK(t->assert_text("#one", "One"));
	CHECK(t->assert_text("ul", "a b c", true) == false); // the text of a list is a, b and c with no spaces between the items
	CHECK(t->assert_text(".item", "a"));
	CHECK_FALSE(t->assert_text("#one", "Two"));
	CHECK(t->get_last_error().contains("holds \"One\""));
	CHECK(t->assert_text("#one", "On", true));
	CHECK(t->assert_visible("#one"));
	CHECK(t->assert_visible("#nothing-here", false));
	CHECK_FALSE(t->assert_visible("#nothing-here"));
	CHECK(t->assert_attribute("#one", "class", "b"));
	CHECK_FALSE(t->assert_attribute("#one", "class", "c"));
	CHECK_FALSE(t->assert_attribute("#one", "title", "x"));
	CHECK(t->assert_rect("#one", Rect2(0, 0, 100, 40)));
	CHECK_FALSE(t->assert_rect("#one", Rect2(0, 0, 90, 40)));
	CHECK_FALSE(t->assert_style("#one", "width", "99px"));
	CHECK(t->get_last_error().contains("width: 100px"));
	CHECK_FALSE(t->assert_focused("#one"));
	CHECK(t->get_failure_count() == 10);
	t->clear_failures();
	CHECK(t->get_failure_count() == 0);
	CHECK(t->get_last_error().is_empty());
}

TEST_CASE("[HtmlUI][Tester] assert_visible knows display, visibility, opacity and position") {
	Ref<HtmlUITester> t = make("<style>body{margin:0} div{width:20px;height:20px} #a{display:none} #b{visibility:hidden} #c{opacity:0} #d{position:absolute;left:900px}</style>"
							   "<div id='a'></div><div id='b'></div><div id='c'></div><div id='d'></div><div id='e'></div>");
	CHECK(t->assert_visible("#a", false));
	CHECK(t->assert_visible("#b", false));
	CHECK(t->assert_visible("#c", false));
	CHECK(t->assert_visible("#d", false)); // off to the side of a 400 px view
	CHECK(t->assert_visible("#e"));
	CHECK(t->get_failure_count() == 0);
}

TEST_CASE("[HtmlUI][Tester] the outline names what the page holds, for failure messages") {
	Ref<HtmlUITester> t = make(PAGE);
	const String outline = t->get_outline();
	CHECK(outline.contains("button#one.b"));
	CHECK(outline.contains("\"Two\""));
	CHECK(outline.contains("li.item"));
	CHECK_FALSE(t->assert_exists("#absent"));
	CHECK(t->get_last_error().contains("button#one.b")); // the failure carries the outline
}

TEST_CASE("[HtmlUI][Tester] deterministic: the caret does not blink and the view runs only when the tester steps it") {
	Ref<HtmlUITester> t = make(PAGE);
	CHECK(t->is_deterministic());
	CHECK(t->get_view()->is_manual_clock());
	CHECK_FALSE(t->get_view()->get_forms().is_caret_blink_enabled());
	t->set_deterministic(false);
	CHECK(t->get_view()->get_forms().is_caret_blink_enabled());
	t->set_deterministic(true);
}

// ---- Pictures ----

static Ref<Image> solid(int p_w, int p_h, const Color &p_color) {
	Ref<Image> img = Image::create_empty(p_w, p_h, false, Image::FORMAT_RGBA8);
	img->fill(p_color);
	return img;
}

TEST_CASE("[HtmlUI][Tester] diff_images counts the pixels that differ and draws them in red") {
	Ref<Image> a = solid(10, 10, Color(1, 1, 1));
	Ref<Image> b = solid(10, 10, Color(1, 1, 1));
	Dictionary same = HtmlUITester::diff_images(a, b);
	CHECK((int64_t)same["differing_pixels"] == 0);
	CHECK((bool)same["same_size"]);
	b->set_pixel(3, 4, Color(0, 0, 0));
	b->set_pixel(5, 5, Color(1, 1, 0.9)); // 26 levels off blue
	Dictionary d = HtmlUITester::diff_images(a, b);
	CHECK((int64_t)d["differing_pixels"] == 2);
	CHECK((double)d["share"] == doctest::Approx(0.02));
	CHECK((int)d["max_channel_difference"] == 255);
	Ref<Image> diff = d["diff"];
	CHECK(diff->get_pixel(3, 4) == Color(1, 0, 0));
	CHECK(diff->get_pixel(0, 0) != Color(1, 0, 0));
	// A channel threshold: 26 of 255 is within 0.2, so only the black pixel counts.
	Dictionary loose = HtmlUITester::diff_images(a, b, 0.2);
	CHECK((int64_t)loose["differing_pixels"] == 1);
	// Different sizes never match.
	Dictionary sized = HtmlUITester::diff_images(solid(10, 10, Color(1, 1, 1)), solid(12, 10, Color(1, 1, 1)));
	CHECK_FALSE((bool)sized["same_size"]);
	CHECK((int64_t)sized["differing_pixels"] == 20);
}

struct GoldenDir {
	String dir;
	GoldenDir() {
		dir = OS::get_singleton()->get_user_data_dir().path_join("html_ui_tester_golden_test");
		DirAccess::remove_absolute(dir.path_join("expected.png"));
		DirAccess::make_dir_recursive_absolute(dir);
		DirAccess::remove_absolute(dir.path_join("expected.png"));
		DirAccess::remove_absolute(dir.path_join("out").path_join("expected.diff.png"));
		DirAccess::remove_absolute(dir.path_join("out").path_join("expected.actual.png"));
	}
};

TEST_CASE("[HtmlUI][Tester] compare_golden: update writes it, a match passes, a mismatch fails and writes the actual and the diff") {
	GoldenDir g;
	Ref<HtmlUITester> t = make("<p>x</p>");
	t->set_output_dir(g.dir.path_join("out"));
	const String golden = g.dir.path_join("expected.png");
	Ref<Image> img = solid(32, 32, Color(0.2f, 0.4f, 0.8f));
	for (int i = 0; i < 32; i++) {
		img->set_pixel(i, i, Color(1, 1, 1));
	}

	// No golden yet: a failure that says how to make one.
	CHECK_FALSE(t->compare_image_golden(img, golden));
	CHECK(t->get_last_error().contains("HTML_UI_UPDATE_GOLDENS"));
	CHECK_FALSE(FileAccess::exists(golden));

	t->set_update_goldens(true);
	CHECK(t->compare_image_golden(img, golden));
	CHECK(FileAccess::exists(golden));
	t->set_update_goldens(false);

	// The same picture: passes and writes nothing.
	CHECK(t->compare_image_golden(img, golden));
	CHECK((bool)t->get_last_comparison()["passed"]);
	CHECK((int64_t)t->get_last_comparison()["differing_pixels"] == 0);
	CHECK_FALSE(FileAccess::exists(g.dir.path_join("out").path_join("expected.diff.png")));

	// A little off, inside the tolerance (a 2/255 channel difference is no difference at all).
	Ref<Image> close = img->duplicate();
	close->set_pixel(10, 3, Color(0.2f + 1.0f / 255.0f, 0.4f, 0.8f));
	CHECK(t->compare_image_golden(close, golden));

	// A deliberately wrong picture: 20 pixels turned red, a failure, and the two pictures on disk.
	Ref<Image> wrong = img->duplicate();
	for (int i = 0; i < 20; i++) {
		wrong->set_pixel(i, 31 - i, Color(1, 0, 0));
	}
	CHECK_FALSE(t->compare_image_golden(wrong, golden));
	CHECK((int64_t)t->get_last_comparison()["differing_pixels"] == 20);
	CHECK(t->get_last_error().contains("20 of 1024 pixels differ"));
	const String diff_path = t->get_last_comparison()["diff_path"];
	const String actual_path = t->get_last_comparison()["actual_path"];
	CHECK(FileAccess::exists(diff_path));
	CHECK(FileAccess::exists(actual_path));
	Ref<Image> diff = Image::load_from_file(diff_path);
	REQUIRE(diff.is_valid());
	CHECK(diff->get_pixel(0, 31) == Color(1, 0, 0));
	CHECK(diff->get_pixel(31, 0) != Color(1, 0, 0));
	// ... and a tolerance that allows 2% of the pixels lets it through.
	CHECK(t->compare_image_golden(wrong, golden, 0.02));
	// A different size is a failure whatever the tolerance.
	CHECK_FALSE(t->compare_image_golden(solid(16, 16, Color(1, 1, 1)), golden, 1.0));
	CHECK(t->get_last_error().contains("32"));
}

TEST_CASE("[HtmlUI][Tester] the double click window runs on the tester's clock, not the machine's") {
	Ref<HtmlUITester> t = make("<style>body{margin:0} #in{display:block;width:300px;height:30px;margin:0;font-size:16px}</style><input id='in' value='alpha beta gamma delta epsilon zeta'>");
	Ref<HtmlElement> in = t->query("#in");
	// Two clicks 2 s of the view's time apart are two single clicks, however quickly the machine ran them: a caret, no word.
	CHECK(t->click("#in"));
	t->advance(2.0);
	CHECK(t->click("#in"));
	CHECK(in->get_selection_range().x == in->get_selection_range().y);
	// Two clicks a frame or two apart are a double click, however slowly the machine got from one to the other.
	t->advance(2.0);
	CHECK(t->click("#in"));
	OS::get_singleton()->delay_usec(700000);
	CHECK(t->click("#in"));
	CHECK(in->get_selection_range().y > in->get_selection_range().x); // a word is selected
	CHECK(t->get_failure_count() == 0);
}

TEST_CASE("[HtmlUI][Tester] capture maps the view to the window's pixels through the viewport's transform") {
	// Content scale 2 (a 400 x 300 canvas on an 800 x 600 window): the view at (50, 40), 100 x 60, is 200 x 120 pixels at (100, 80).
	const Transform2D scale2 = Transform2D().scaled(Size2(2, 2));
	const Transform2D view_at = Transform2D(0.0f, Vector2(50, 40));
	CHECK(HtmlUITester::capture_pixel_rect(scale2 * view_at, Rect2(Vector2(), Size2(100, 60)), Size2i(800, 600)) == Rect2i(100, 80, 200, 120));
	// An element of the view: its rectangle is in the view's own coordinates.
	CHECK(HtmlUITester::capture_pixel_rect(scale2 * view_at, Rect2(10, 5, 20, 10), Size2i(800, 600)) == Rect2i(120, 90, 40, 20));
	// Letterboxed (keep aspect): a 400 x 300 canvas in an 800 x 800 window is scaled by 2 and moved down 100 px. The size ratio of the
	// window to the canvas, which the capture used to take for the scale, is 2 across and 2.67 down, and has no margin in it.
	Transform2D boxed = Transform2D().scaled(Size2(2, 2));
	boxed.set_origin(Vector2(0, 100));
	const Rect2i right = HtmlUITester::capture_pixel_rect(boxed * view_at, Rect2(Vector2(), Size2(100, 60)), Size2i(800, 800));
	CHECK(right == Rect2i(100, 180, 200, 120));
	const Vector2 old_scale(800.0f / 400.0f, 800.0f / 300.0f);
	CHECK(Rect2i((int)Math::floor(50 * old_scale.x), (int)Math::floor(40 * old_scale.y), (int)Math::ceil(100 * old_scale.x), (int)Math::ceil(60 * old_scale.y)) != right);
	// Fractions cover whole pixels, and what falls outside the window is cut off.
	CHECK(HtmlUITester::capture_pixel_rect(Transform2D(), Rect2(0.25f, 0.25f, 10.5f, 10.5f), Size2i(100, 100)) == Rect2i(0, 0, 11, 11));
	CHECK(HtmlUITester::capture_pixel_rect(Transform2D(), Rect2(90, 90, 50, 50), Size2i(100, 100)) == Rect2i(90, 90, 10, 10));
	CHECK(HtmlUITester::capture_pixel_rect(Transform2D(), Rect2(200, 200, 5, 5), Size2i(100, 100)).size.x <= 0);
}

TEST_CASE("[HtmlUI][Tester] capture without a window says so, and compare_golden returns false") {
	Ref<HtmlUITester> t = make("<p>x</p>");
	CHECK(t->capture().is_null());
	CHECK(t->get_last_error().contains("scene tree"));
	CHECK_FALSE(t->compare_golden("user://nothing.png"));
}

TEST_CASE("[HtmlUI][Tester] a tester made with create() leaves the view to its owner") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	view->load_html_string("<button id='b'>b</button>");
	{
		Ref<HtmlUITester> t = HtmlUITester::create(view);
		t->set_print_failures(false);
		CHECK(t->click("#b"));
	}
	CHECK(ObjectDB::get_instance(view->get_instance_id()) == view); // still there
	memdelete(view);
}

TEST_CASE("[HtmlUI][Tester] a screen of a stack settles through its enter style, so a click lands on a checkbox inside a label") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	// The entering style shifts the whole page, as the pause menu's theme does, and the label is much wider than its checkbox.
	sheet->set_source("html { transition: transform 0.2s linear } html.-godot-screen-entering { transform: translateX(48px) } body { margin: 0 }"
					  " label { display: flex; justify-content: space-between; width: 300px; padding: 4px } input { margin: 0 }");
	TypedArray<CssStyleSheet> sheets;
	sheets.push_back(sheet);
	stack->set_stylesheets(sheets);
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source("<label>Subtitles <input id='c' type='checkbox' checked></label>");
	HtmlView *screen = stack->push(doc);
	REQUIRE(screen != nullptr);
	CHECK(stack->get_screen_state(screen) == HtmlScreenStack::STATE_ENTERING);
	Ref<HtmlUITester> t = HtmlUITester::create(screen);
	t->set_print_failures(false);
	CHECK(t->settle());
	CHECK(stack->get_screen_state(screen) == HtmlScreenStack::STATE_ACTIVE);
	// Where the checkbox is, the input and not the label under it takes the pointer (the page is no longer shifted).
	const Rect2 r = t->get_rect("#c");
	Ref<HtmlElement> hit = screen->get_element_at_point(r.get_center());
	REQUIRE(hit.is_valid());
	CHECK(hit->get_tag_name() != "label");
	CHECK(t->click("#c"));
	CHECK_FALSE(screen->get_element_by_id("c")->is_checked());
	CHECK(t->get_failure_count() == 0);
	memdelete(stack);
}

TEST_CASE("[HtmlUI][Tester] hit testing follows the scroll of a container and of the document") {
	// Found by the tester's first scrolled click: the hit test used the unscrolled boxes, so a scrolled list answered with the row
	// that sat there before it moved.
	Ref<HtmlUITester> t = make("<style>body{margin:0} #box{width:200px;height:100px;overflow:auto} .row{height:50px}</style>"
							   "<div id='box'><div class='row' id='r1'>1</div><div class='row' id='r2'>2</div><div class='row' id='r3'>3</div><div class='row' id='r4'>4</div></div>"
							   "<div style='height:600px'></div>");
	HtmlView *v = t->get_view();
	CHECK(v->get_element_at_point(Vector2(10, 10))->get_id() == "r1");
	CHECK(t->scroll("#box", Vector2(0, 100)));
	CHECK(v->get_element_at_point(Vector2(10, 10))->get_id() == "r3");
	CHECK(v->get_element_at_point(Vector2(10, 60))->get_id() == "r4");
	CHECK(v->get_element_at_point(Vector2(10, 150))->get_id().is_empty()); // below the box: the spacer, not a row
	// The document: a tall page scrolled by 300 px shows what was at 300 on top.
	t->query("#box")->set_style("display", "none");
	v->set_scroll_offset(Vector2(0, 300));
	t->step();
	CHECK(v->get_element_at_point(Vector2(10, 10)).is_valid());
	CHECK(v->get_element_at_point(Vector2(10, 10))->get_tag_name() == "div"); // the spacer, not the (hidden) box at the top
}

} // namespace TestHtmlUITester
