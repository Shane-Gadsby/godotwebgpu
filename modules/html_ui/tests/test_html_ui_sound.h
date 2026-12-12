/**************************************************************************/
/*  test_html_ui_sound.h                                                  */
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
#include "core/object/callable_mp.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_sound_theme.h"
#include "modules/html_ui/view/html_view.h"

// UI sounds (-godot-sound-*, HtmlSoundTheme, the UI bus): which sound a view asks for on which event. The view's
// ui_sound_requested signal is the hook: it fires for every request that passed the rate limit, so no audio device is needed.

namespace TestHtmlUISound {

using namespace HtmlUI;

struct SoundLog : public Object {
	Vector<String> log;
	Vector<float> volumes;
	Vector<float> pitches;
	void on(const String &p_sound, const String &p_event, const Ref<HtmlElement> &p_element, float p_db, float p_pitch) {
		log.push_back(p_event + ":" + p_sound + "@" + (p_element.is_valid() ? p_element->get_id() : String()));
		volumes.push_back(p_db);
		pitches.push_back(p_pitch);
	}
	String joined() const { return String(",").join(log); }
	void clear() {
		log.clear();
		volumes.clear();
		pitches.clear();
	}
};

// A view that has had its first update, listening to a SoundLog, whose sound theme never rate limits (so tests are not timing
// dependent) unless a test asks for it.
struct Fixture {
	HtmlView *view;
	SoundLog rec;
	Ref<HtmlSoundTheme> theme;
	Fixture(const String &p_html, float p_min_interval = 0.0f, Size2 p_size = Size2(400, 400)) {
		view = memnew(HtmlView);
		view->set_size(p_size);
		theme.instantiate();
		theme->set_min_interval(p_min_interval);
		view->set_sound_theme(theme);
		view->connect("ui_sound_requested", callable_mp(&rec, &SoundLog::on));
		view->load_html_string(p_html);
		view->update_now();
	}
	~Fixture() { memdelete(view); }
	Ref<HtmlElement> el(const String &p_id) { return view->get_element_by_id(p_id); }
};

static Ref<InputEventMouseMotion> motion(const Vector2 &p_pos, bool p_down = false) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_button_mask(p_down ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	return mm;
}

static Ref<InputEventMouseButton> button(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	mb->set_button_mask(p_pressed ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
	return mb;
}

static Ref<InputEventKey> key(Key p_key, bool p_pressed = true) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(p_pressed);
	return k;
}

static void tap_key(HtmlView *p_view, Key p_key) {
	p_view->gui_input(key(p_key, true));
	p_view->gui_input(key(p_key, false));
}

static void click(HtmlView *p_view, const Vector2 &p_pos) {
	p_view->gui_input(motion(p_pos));
	p_view->gui_input(button(p_pos, true));
	p_view->gui_input(button(p_pos, false));
}

static Vector2 center(const Ref<HtmlElement> &p_el) {
	return p_el->get_bounding_rect().get_center();
}

// Three stacked 100x40 buttons (a, b, c) with a label in a, then a gap.
static const char *BUTTONS_CSS = "body{margin:0} button{display:block;width:100px;height:40px;margin:0;padding:0;border:0} #gap{height:60px}";

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("[HtmlUI][Sound] the properties cascade, inherit, and none cancels an inherited sound") {
	Fixture f(String("<style>") + BUTTONS_CSS + " body{-godot-sound-hover: tick; -godot-sound-press: url(res://ui/click.ogg)} .quiet{-godot-sound-hover: none}"
												" #c{-godot-sound-hover: 'soft tick'}</style><button id='a'>a</button><button id='b' class='quiet'>b</button><button id='c'>c</button><div id='d'>d</div>");
	CHECK(f.el("a")->get_computed_style("-godot-sound-hover") == "tick"); // inherited from body
	CHECK(f.el("a")->get_computed_style("-godot-sound-press") == "url(\"res://ui/click.ogg\")");
	CHECK(f.el("d")->get_computed_style("-godot-sound-hover") == "tick");
	CHECK(f.el("b")->get_computed_style("-godot-sound-hover") == "none"); // none cancels the inherited one
	CHECK(f.el("b")->get_computed_style("-godot-sound-press") != "none"); // and only that event
	CHECK(f.el("c")->get_computed_style("-godot-sound-hover") == "soft tick");
	CHECK(f.el("a")->get_computed_style("-godot-sound-focus") == "none"); // the initial value
}

TEST_CASE("[HtmlUI][Sound] volume and pitch values") {
	Fixture f("<style>#a{-godot-sound-volume: -6db; -godot-sound-pitch: 0.95 1.05} #b{-godot-sound-volume: 50%; -godot-sound-pitch: 1.2} #c{-godot-sound-volume: 0.25} #bad{-godot-sound-pitch: 0; -godot-sound-volume: loud}</style>"
			  "<button id='a'>a</button><button id='b'>b</button><button id='c'>c</button><button id='bad'>bad</button>");
	CHECK(f.el("a")->get_computed_style("-godot-sound-pitch") == "0.95 1.05");
	CHECK(String(f.el("a")->get_computed_style("-godot-sound-volume")).to_float() == doctest::Approx(Math::db_to_linear(-6.0)).epsilon(0.01));
	CHECK(f.el("b")->get_computed_style("-godot-sound-volume") == "0.5");
	CHECK(String(f.el("b")->get_computed_style("-godot-sound-pitch")).to_float() == doctest::Approx(1.2f));
	CHECK(f.el("c")->get_computed_style("-godot-sound-volume") == "0.25");
	CHECK(String(f.el("bad")->get_computed_style("-godot-sound-pitch")).to_float() == 1.0f); // invalid values are dropped
	CHECK(String(f.el("bad")->get_computed_style("-godot-sound-volume")).to_float() == 1.0f);
}

TEST_CASE("[HtmlUI][Sound] hover plays once per element, not on every move") {
	Fixture f(String("<style>") + BUTTONS_CSS + " button{-godot-sound-hover: tick}</style><button id='a'><span id='s'>label</span></button><button id='b'>b</button><div id='gap'>gap</div>");
	f.view->gui_input(motion(Vector2(10, 20)));
	CHECK(f.rec.joined() == "hover:tick@a");
	f.view->gui_input(motion(Vector2(12, 21)));
	f.view->gui_input(motion(Vector2(14, 22)));
	CHECK(f.rec.log.size() == 1); // moving inside the element
	Rect2 span = f.el("s")->get_bounding_rect();
	f.view->gui_input(motion(span.get_center()));
	CHECK(f.rec.log.size() == 1); // onto the label inside the button: the same element's sound
	f.view->gui_input(motion(Vector2(10, 60)));
	CHECK(f.rec.joined() == "hover:tick@a,hover:tick@b");
	f.view->gui_input(motion(Vector2(10, 110))); // off the buttons: nothing owns a sound there
	CHECK(f.rec.log.size() == 2);
	f.view->gui_input(motion(Vector2(10, 20))); // and back on: it sounds again
	CHECK(f.rec.log.size() == 3);
}

TEST_CASE("[HtmlUI][Sound] a sound on a plain element sounds on hover when a rule was written for it, a disabled control is silent") {
	Fixture f(String("<style>") + BUTTONS_CSS + " body{-godot-sound-hover: tick} .card{-godot-sound-hover: card; height: 40px}</style>"
												"<div id='card' class='card'>card</div><div id='text'>text</div><button id='dis' disabled>x</button>");
	f.view->gui_input(motion(Vector2(10, 20)));
	CHECK(f.rec.joined() == "hover:card@card");
	f.view->gui_input(motion(Vector2(10, 60))); // a plain div that only inherits body's sound: not a thing to hover
	CHECK(f.rec.log.size() == 1);
	f.view->gui_input(motion(center(f.el("dis"))));
	CHECK(f.rec.log.size() == 1);
}

TEST_CASE("[HtmlUI][Sound] press from the pointer, Enter on a focused element, none for a disabled one") {
	Fixture f(String("<style>") + BUTTONS_CSS + " body{-godot-sound-press: click}</style><button id='a'>a</button><button id='b' disabled>b</button><button id='c'>c</button>");
	f.view->gui_input(motion(center(f.el("a"))));
	f.view->gui_input(button(center(f.el("a")), true));
	CHECK(f.rec.joined() == "press:click@a"); // on the press, not the release
	f.view->gui_input(button(center(f.el("a")), false));
	CHECK(f.rec.log.size() == 1);
	click(f.view, center(f.el("b")));
	CHECK(f.rec.log.size() == 1);
	f.el("c")->focus();
	tap_key(f.view, Key::ENTER);
	CHECK(f.rec.joined() == "press:click@a,press:click@c");
}

TEST_CASE("[HtmlUI][Sound] focus moves from the keyboard sound, a click does not") {
	Fixture f(String("<style>") + BUTTONS_CSS + " body{-godot-sound-focus: move}</style><button id='a'>a</button><button id='b'>b</button><button id='c'>c</button>");
	click(f.view, center(f.el("a")));
	CHECK(f.rec.log.size() == 0); // a pointer focus is silent
	tap_key(f.view, Key::TAB);
	CHECK(f.rec.joined() == "focus:move@b");
	CHECK(f.view->navigate_spatial(HtmlView::DIR_DOWN)); // what the D-pad does
	CHECK(f.rec.joined() == "focus:move@b,focus:move@c");
}

TEST_CASE("[HtmlUI][Sound] a held direction is rate limited by the theme, and polyphony is its own limit") {
	Fixture f(String("<style>") + BUTTONS_CSS + " body{-godot-sound-focus: move}</style><button id='a'>a</button><button id='b'>b</button><button id='c'>c</button>", 1000.0f);
	f.el("a")->focus();
	tap_key(f.view, Key::TAB);
	tap_key(f.view, Key::TAB);
	CHECK(f.rec.joined() == "focus:move@b"); // a second one inside the interval is dropped
	f.theme->set_min_interval(0.0f);
	CHECK(f.view->navigate_spatial(HtmlView::DIR_UP));
	CHECK(f.rec.log.size() == 2);
	// Different sounds do not limit each other.
	f.rec.clear();
	f.theme->set_min_interval(1000.0f);
	f.view->play_ui_sound("other"); // a script call ignores the interval, even for a name last played a moment ago
	f.view->play_ui_sound("other");
	CHECK(f.rec.log.size() == 2);
}

TEST_CASE("[HtmlUI][Sound] open and close: select picker, details, dialog") {
	Fixture f(String("<style>") + BUTTONS_CSS + " body{-godot-sound-open: up; -godot-sound-close: down; -godot-sound-focus: move}</style>"
												"<select id='sel'><option>one</option><option>two</option></select><details id='det'><summary id='sum'>more</summary>text</details>"
												"<dialog id='dlg'><button id='ok'>ok</button></dialog>");
	click(f.view, center(f.el("sel")));
	CHECK(f.rec.joined() == "open:up@sel");
	tap_key(f.view, Key::ESCAPE);
	CHECK(f.rec.joined() == "open:up@sel,close:down@sel");

	f.rec.clear();
	click(f.view, center(f.el("sum")));
	CHECK(f.rec.joined() == "open:up@det");
	click(f.view, center(f.el("sum")));
	CHECK(f.rec.joined() == "open:up@det,close:down@det");

	f.rec.clear();
	f.el("dlg")->show_modal();
	CHECK(f.rec.joined() == "open:up@dlg"); // the focus moving into the dialog is not a second sound
	f.el("dlg")->close();
	CHECK(f.rec.joined() == "open:up@dlg,close:down@dlg");
}

TEST_CASE("[HtmlUI][Sound] value changes: slider while it moves, checkbox, select; typing is silent") {
	Fixture f("<style>body{-godot-sound-change: tock}input,select{display:block;width:120px;height:30px;margin:0}</style><input id='r' type='range' min='0' max='10' value='5'>"
			  "<input id='cb' type='checkbox'><select id='sel'><option>one</option><option>two</option></select><input id='t' type='text'>");
	f.el("r")->focus();
	tap_key(f.view, Key::RIGHT);
	CHECK(f.rec.joined() == "change:tock@r"); // the input event, not the change on release as well
	tap_key(f.view, Key::RIGHT);
	CHECK(f.rec.log.size() == 2);
	f.rec.clear();
	f.el("cb")->click();
	CHECK(f.rec.joined() == "change:tock@cb");
	f.rec.clear();
	f.el("t")->focus();
	tap_key(f.view, Key::A);
	tap_key(f.view, Key::B);
	CHECK(f.rec.log.size() == 0);
	f.el("sel")->focus();
	tap_key(f.view, Key::DOWN);
	CHECK(f.rec.joined() == "change:tock@sel");
}

TEST_CASE("[HtmlUI][Sound] a blocked submit sounds the error") {
	Fixture f("<style>body{-godot-sound-error: nope} form{margin:0} input,button{display:block;width:100px;height:30px;margin:0}</style>"
			  "<form id='form'><input id='name' required><button id='go' type='submit'>go</button></form>");
	click(f.view, center(f.el("go")));
	CHECK(f.rec.joined() == "error:nope@name"); // the control that is wrong
	f.rec.clear();
	f.el("name")->set_attribute("value", "Ada");
	f.view->update_now();
	f.el("form")->request_submit();
	CHECK(f.rec.joined() == ""); // a valid form submits quietly
}

TEST_CASE("[HtmlUI][Sound] none cancels, and an element with no sound requests nothing") {
	Fixture f(String("<style>") + BUTTONS_CSS + " body{-godot-sound-press: click} #b{-godot-sound-press: none}</style><button id='a'>a</button><button id='b'>b</button>");
	click(f.view, center(f.el("b")));
	CHECK(f.rec.log.size() == 0);
	CHECK_FALSE(f.el("b")->play_sound("press"));
	CHECK(f.el("a")->play_sound("press")); // the script call for the element's own sound
	CHECK(f.rec.joined() == "press:click@a");
	CHECK_FALSE(f.el("a")->play_sound("hover"));
}

TEST_CASE("[HtmlUI][Sound] volume and pitch reach the request, a pitch range is picked from") {
	Fixture f(String("<style>") + BUTTONS_CSS + " #a{-godot-sound-press: click; -godot-sound-volume: -6db; -godot-sound-pitch: 0.9 1.1} #b{-godot-sound-press: click; -godot-sound-pitch: 1.25}</style><button id='a'>a</button><button id='b'>b</button>");
	for (int i = 0; i < 20; i++) {
		f.el("a")->play_sound("press");
	}
	float lo = 10.0f, hi = 0.0f;
	for (float p : f.rec.pitches) {
		lo = MIN(lo, p);
		hi = MAX(hi, p);
	}
	CHECK(lo >= 0.9f);
	CHECK(hi <= 1.1f);
	CHECK(hi - lo > 0.02f); // it varies
	CHECK(f.rec.volumes[0] == doctest::Approx(-6.0f).epsilon(0.01));
	f.rec.clear();
	f.el("b")->play_sound("press");
	CHECK(f.rec.pitches[0] == doctest::Approx(1.25f));
	CHECK(f.rec.volumes[0] == doctest::Approx(0.0f).epsilon(0.01));
}

TEST_CASE("[HtmlUI][Sound] sounds_enabled keeps the requests, and play_ui_sound names a sound or a path") {
	Fixture f("<style>body{-godot-sound-press: click}</style><button id='a'>a</button>");
	f.view->set_sounds_enabled(false);
	CHECK(f.view->play_ui_sound("click", -3.0f, 1.5f));
	CHECK(f.rec.joined() == ":click@"); // the event is empty for a script call
	CHECK(f.rec.volumes[0] == doctest::Approx(-3.0f));
	CHECK(f.rec.pitches[0] == doctest::Approx(1.5f));
	f.view->set_sounds_enabled(true);
	CHECK(f.view->play_ui_sound("res://ui/none.ogg"));
}

TEST_CASE("[HtmlUI][Sound] the theme maps names to streams, the project default fills in") {
	Ref<HtmlSoundTheme> theme;
	theme.instantiate();
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	CHECK_FALSE(theme->has_sound("tick"));
	theme->set_sound("tick", wav);
	CHECK(theme->has_sound("tick"));
	CHECK(theme->get_sound("tick") == wav);
	CHECK(theme->get_sound_names() == PackedStringArray({ "tick" }));
	theme->set_sound("tick", Ref<AudioStream>());
	CHECK_FALSE(theme->has_sound("tick"));
	CHECK(theme->get_sound("tick").is_null());
	CHECK(theme->get_max_polyphony() == 2);
	theme->set_max_polyphony(0);
	CHECK(theme->get_max_polyphony() == 1);
}

TEST_CASE("[HtmlUI][Sound] bus: the view's, then the theme's, then the project's UI bus, then Master") {
	// The harness makes an AudioServer only for the [Audio] suites: this test makes (and removes) its own.
	const bool own_server = !AudioServer::get_singleton();
	if (own_server) {
		AudioDriverManager::initialize(AudioDriverManager::get_driver_count() - 1); // the last one is the dummy driver
		memnew(AudioServer)->init();
	}
	AudioServer *audio = AudioServer::get_singleton();
	REQUIRE(audio);
	Fixture f("<p>x</p>");
	CHECK(f.view->get_ui_sound_bus() == StringName("Master")); // the project has no UI bus
	const int base = audio->get_bus_count();
	audio->add_bus();
	audio->set_bus_name(base, "UI");
	audio->add_bus();
	audio->set_bus_name(base + 1, "Menus");
	audio->add_bus();
	audio->set_bus_name(base + 2, "Cinematic");
	CHECK(f.view->get_ui_sound_bus() == StringName("UI")); // the project setting's default
	f.theme->set_bus("Menus");
	CHECK(f.view->get_ui_sound_bus() == StringName("Menus"));
	f.view->set_sound_bus("Cinematic");
	CHECK(f.view->get_ui_sound_bus() == StringName("Cinematic"));
	f.view->set_sound_bus("Nowhere"); // a bus the project does not have is skipped
	CHECK(f.view->get_ui_sound_bus() == StringName("Menus"));
	audio->remove_bus(base + 2);
	audio->remove_bus(base + 1);
	audio->remove_bus(base);
	if (own_server) {
		audio->finish();
		memdelete(audio);
	}
}

TEST_CASE("[HtmlUI][Sound] drag start and drop") {
	Fixture f("<style>body{margin:0;-godot-sound-drag: lift; -godot-sound-drop: set} div{width:100px;height:100px}</style>"
			  "<div id='a' draggable='true'>A</div><div id='b'>B</div>");
	struct Accept : public Object {
		void on(const Ref<HtmlEvent> &p_event) { p_event->prevent_default(); }
	} accept;
	f.el("b")->add_event_listener("dragover", callable_mp(&accept, &Accept::on), false);
	f.view->gui_input(button(Vector2(50, 50), true));
	f.view->gui_input(motion(Vector2(50, 52), true));
	CHECK(f.rec.log.size() == 0); // below the drag threshold
	f.view->gui_input(motion(Vector2(50, 150), true));
	CHECK(f.rec.joined() == "drag:lift@a");
	f.view->gui_input(button(Vector2(50, 150), false));
	CHECK(f.rec.joined() == "drag:lift@a,drop:set@b");
}

} // namespace TestHtmlUISound
