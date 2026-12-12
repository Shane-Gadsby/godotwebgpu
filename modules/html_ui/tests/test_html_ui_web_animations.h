/**************************************************************************/
/*  test_html_ui_web_animations.h                                         */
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

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_animation.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Web Animations: element.animate() and getAnimations() from script. The sampled values are Chrome 159's (scenarios.json played by
// chrome_reference.mjs into scenarios_references.json); the rest are the state machine (play, pause, finish, cancel, reverse), the
// signals, and the way an animation lives with the engine.

namespace TestHtmlUIWebAnimations {

using namespace HtmlUI;

#undef CHECK_NEAR
#define CHECK_NEAR(m_got, m_want) CHECK_MESSAGE(Math::abs((double)(m_got) - (double)(m_want)) < 0.01, "got ", (double)(m_got), ", expected ", (double)(m_want))

static const char *PAGE = "<style>html,body{margin:0} #a{position:absolute;left:10px;top:20px;width:100px;height:50px;background:#f00;opacity:0.8}</style><div id=a></div>";

static HtmlView *make(const String &p_page, const String &p_css = String()) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_page + (p_css.is_empty() ? String() : "<style>" + p_css + "</style>"));
	view->update_now();
	return view;
}

static String css(HtmlView *p_view, const String &p_property, const String &p_selector = "#a") {
	Ref<HtmlElement> e = p_view->query_selector(p_selector);
	REQUIRE_MESSAGE(e.is_valid(), p_selector);
	return e->get_computed_style(p_property);
}

static String reference_dir() {
	const String env = OS::get_singleton()->get_environment("HTML_UI_ANIMATION_DIR");
	return env.is_empty() ? String(__FILE__).get_base_dir().path_join("web_animations") : env;
}

static Dictionary load_json(const String &p_path) {
	REQUIRE_MESSAGE(FileAccess::exists(p_path), p_path);
	const Variant v = JSON::parse_string(FileAccess::get_file_as_string(p_path));
	REQUIRE(v.get_type() == Variant::DICTIONARY);
	return v;
}

// Whether two computed values are the same text, numbers within a hundredth (Chrome snaps lengths to 1/64 px).
static bool same_value(const String &p_got, const String &p_want, double p_tolerance = 0.02) {
	if (p_got == p_want) {
		return true;
	}
	const String g = p_got.replace(",", " ").replace("(", " ").replace(")", " ");
	const String w = p_want.replace(",", " ").replace("(", " ").replace(")", " ");
	const Vector<String> a = g.split(" ", false), b = w.split(" ", false);
	if (a.size() != b.size()) {
		return false;
	}
	for (int i = 0; i < a.size(); i++) {
		if (a[i] == b[i]) {
			continue;
		}
		const String na = a[i].trim_suffix("px").trim_suffix("deg"), nb = b[i].trim_suffix("px").trim_suffix("deg");
		if (!na.is_valid_float() || !nb.is_valid_float() || Math::abs(na.to_float() - nb.to_float()) > p_tolerance) {
			return false;
		}
	}
	return true;
}

// Plays one scenario of scenarios.json the way chrome_reference.mjs does, and compares every sample with Chrome's.
static void run_scenario(const Dictionary &p_spec, const Dictionary &p_sc, const Dictionary &p_ref) {
	const String name = p_sc["name"];
	INFO("scenario ", name);
	HtmlView *view = make(String(p_spec["page"]), p_sc.get("css", String()));
	Ref<HtmlElement> el = view->get_element_by_id("a");
	if (p_sc.has("toggle_class")) {
		el->add_class(p_sc["toggle_class"]);
		view->update_now();
	}
	const Array anims = p_sc["animations"];
	for (int i = 0; i < anims.size(); i++) {
		const Dictionary a = anims[i];
		Ref<HtmlAnimation> made = el->animate(a["keyframes"], a["options"]);
		REQUIRE_MESSAGE(made.is_valid(), name);
	}
	const TypedArray<HtmlAnimation> all = el->get_animations();
	REQUIRE_MESSAGE(all.size() == (int)(Array(p_ref["kinds"]).size()), name, ": the number of animations");
	for (int i = 0; i < all.size(); i++) {
		Ref<HtmlAnimation> a = all[i];
		a->pause();
	}
	const Array samples = p_ref["samples"];
	const Array props = p_sc["props"];
	for (int i = 0; i < samples.size(); i++) {
		const Dictionary s = samples[i];
		for (int k = 0; k < all.size(); k++) {
			Ref<HtmlAnimation> a = all[k];
			a->set_current_time(s["t"]);
		}
		for (int k = 0; k < props.size(); k++) {
			const String prop = props[k];
			const String got = el->get_computed_style(prop);
			// Chrome rounds a colour's premultiplied channels to 8 bits between steps, so one level either way is the same colour.
			CHECK_MESSAGE(same_value(got, s[prop], got.begins_with("rgb") ? 1.01 : 0.02), name, " t=", (double)s["t"], " ", prop, ": got ", got, ", Chrome ", String(s[prop]));
		}
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][WebAnimations] sampled values match Chrome 159 (scenarios.json)") {
	const Dictionary spec = load_json(reference_dir().path_join("scenarios.json"));
	const Dictionary refs = load_json(reference_dir().path_join("scenarios_references.json"));
	const Dictionary by_name = refs["scenarios"];
	const Array list = spec["scenarios"];
	for (int i = 0; i < list.size(); i++) {
		const Dictionary sc = list[i];
		REQUIRE(by_name.has(sc["name"]));
		run_scenario(spec, sc, by_name[sc["name"]]);
	}
}

// What a script connects to an animation's signals.
struct Sink : public Object {
	int finished = 0, cancelled = 0, removed = 0;
	void on_finished(const Ref<HtmlAnimation> &) { finished++; }
	void on_cancelled(const Ref<HtmlAnimation> &) { cancelled++; }
	void on_removed(const Ref<HtmlAnimation> &) { removed++; }
	void watch(const Ref<HtmlAnimation> &p_animation) {
		p_animation->connect("finished", callable_mp(this, &Sink::on_finished));
		p_animation->connect("cancelled", callable_mp(this, &Sink::on_cancelled));
		p_animation->connect("removed", callable_mp(this, &Sink::on_removed));
	}
};

static Array opacity_frames(double p_from, double p_to) {
	Array kf;
	Dictionary a, b;
	a["opacity"] = p_from;
	b["opacity"] = p_to;
	kf.push_back(a);
	kf.push_back(b);
	return kf;
}

static Dictionary options(double p_duration, const String &p_fill = "forwards") {
	Dictionary o;
	o["duration"] = p_duration;
	o["easing"] = "linear";
	o["fill"] = p_fill;
	return o;
}

TEST_CASE("[HtmlUI][WebAnimations] animate() starts on the next frame, plays out and sends finished once") {
	HtmlView *view = make(PAGE);
	Ref<HtmlElement> el = view->get_element_by_id("a");
	Ref<HtmlAnimation> a = el->animate(opacity_frames(0.0, 1.0), options(1000));
	REQUIRE(a.is_valid());
	Sink sink;
	sink.watch(a);
	CHECK(a->get_play_state() == "running");
	CHECK(a->is_pending());
	CHECK(a->get_current_time() == Variant(0.0));
	CHECK(a->get_start_time().get_type() == Variant::NIL); // the start time is the next frame's
	CHECK(a->get_kind() == "script");
	CHECK(a->get_target() == el);
	CHECK(css(view, "opacity") == "0");
	view->process_frame_for_test(0.0); // the frame that gives it its start time
	CHECK_FALSE(a->is_pending());
	CHECK(a->get_start_time().get_type() == Variant::FLOAT);
	view->process_frame_for_test(0.25);
	CHECK_NEAR((double)a->get_current_time(), 250.0);
	CHECK(css(view, "opacity") == "0.25");
	CHECK(sink.finished == 0);
	view->process_frame_for_test(0.5);
	CHECK(css(view, "opacity") == "0.75");
	view->process_frame_for_test(0.5);
	CHECK(a->get_play_state() == "finished");
	CHECK_NEAR((double)a->get_current_time(), 1000.0); // held at the end, not running past it
	CHECK(css(view, "opacity") == "1"); // fill: forwards
	CHECK(sink.finished == 1);
	view->process_frame_for_test(0.5);
	view->process_frame_for_test(0.5);
	CHECK(sink.finished == 1);
	CHECK(sink.cancelled == 0);
	CHECK_FALSE(view->is_animating_for_test()); // nothing left to tick
	memdelete(view);
}

TEST_CASE("[HtmlUI][WebAnimations] fill none gives the element back its own value, and the animation leaves getAnimations()") {
	HtmlView *view = make(PAGE);
	Ref<HtmlElement> el = view->get_element_by_id("a");
	Ref<HtmlAnimation> a = el->animate(opacity_frames(0.0, 0.2), options(100, "none"));
	view->process_frame_for_test(0.0);
	CHECK(el->get_animations().size() == 1);
	view->process_frame_for_test(0.05);
	CHECK(css(view, "opacity") == "0.1");
	view->process_frame_for_test(0.1);
	CHECK(a->get_play_state() == "finished");
	CHECK(css(view, "opacity") == "0.8"); // the style's own
	CHECK(el->get_animations().size() == 0);
	CHECK(view->get_animations().size() == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][WebAnimations] pause, play, seek, rate, reverse, finish and cancel") {
	HtmlView *view = make(PAGE);
	Ref<HtmlElement> el = view->get_element_by_id("a");
	Ref<HtmlAnimation> a = el->animate(opacity_frames(0.0, 1.0), options(1000));
	Sink sink;
	sink.watch(a);
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.2);
	a->pause();
	CHECK(a->get_play_state() == "paused");
	CHECK(a->is_pending()); // the pause settles with the next frame
	view->process_frame_for_test(0.3);
	CHECK_FALSE(a->is_pending());
	CHECK_NEAR((double)a->get_current_time(), 200.0); // it did not move
	CHECK(a->get_start_time().get_type() == Variant::NIL);
	a->set_current_time(800.0);
	CHECK(css(view, "opacity") == "0.8"); // a seek shows at once
	a->play();
	CHECK(a->get_play_state() == "running");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.1);
	CHECK_NEAR((double)a->get_current_time(), 900.0);
	a->set_playback_rate(2.0);
	view->process_frame_for_test(0.025);
	CHECK_NEAR((double)a->get_current_time(), 950.0);
	a->set_playback_rate(1.0);
	a->reverse();
	CHECK_NEAR(a->get_playback_rate(), -1.0);
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.2);
	CHECK_NEAR((double)a->get_current_time(), 750.0);
	CHECK(sink.finished == 0);
	view->process_frame_for_test(1.0); // runs back past the start
	CHECK(a->get_play_state() == "finished");
	CHECK_NEAR((double)a->get_current_time(), 0.0);
	CHECK(sink.finished == 1);
	a->finish(); // finishing a reversed animation goes to its start; it is there already
	a->set_playback_rate(1.0);
	a->finish();
	CHECK_NEAR((double)a->get_current_time(), 1000.0);
	CHECK(css(view, "opacity") == "1");
	a->cancel();
	CHECK(a->get_play_state() == "idle");
	CHECK(a->get_current_time().get_type() == Variant::NIL);
	view->process_frame_for_test(0.0);
	CHECK(css(view, "opacity") == "0.8");
	CHECK(sink.cancelled == 1);
	a->play(); // plays again from the start
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.5);
	CHECK(css(view, "opacity") == "0.5");
	memdelete(view);
}

TEST_CASE("[HtmlUI][WebAnimations] finished animations that later ones cover are replaced, so fill: forwards does not pile up") {
	HtmlView *view = make(PAGE);
	Ref<HtmlElement> el = view->get_element_by_id("a");
	Ref<HtmlAnimation> first = el->animate(opacity_frames(0.1, 0.2), options(100));
	Sink sink;
	sink.watch(first);
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.2);
	CHECK(first->get_replace_state() == "active");
	CHECK(css(view, "opacity") == "0.2");
	Ref<HtmlAnimation> second = el->animate(opacity_frames(0.3, 0.4), options(100));
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.05);
	CHECK(first->get_replace_state() == "active"); // the second is still running
	view->process_frame_for_test(0.2);
	CHECK(second->get_play_state() == "finished");
	CHECK(first->get_replace_state() == "removed");
	CHECK(sink.removed == 1);
	CHECK(css(view, "opacity") == "0.4");
	CHECK(el->get_animations().size() == 1);
	// A script that animates every frame with forwards keeps one animation per element in the engine, not thousands.
	for (int i = 0; i < 40; i++) {
		el->animate(opacity_frames(0.0, 0.01 * i), options(10));
		view->process_frame_for_test(0.0);
		view->process_frame_for_test(0.02);
		view->process_frame_for_test(0.0);
	}
	CHECK(view->get_style_engine().get_script_animation_count() <= 4);
	CHECK(css(view, "opacity") == "0.39");
	memdelete(view);
}

TEST_CASE("[HtmlUI][WebAnimations] persist() keeps a replaced animation, commit_styles() writes the shown values into the style attribute") {
	HtmlView *view = make(PAGE);
	Ref<HtmlElement> el = view->get_element_by_id("a");
	Ref<HtmlAnimation> keep = el->animate(opacity_frames(0.1, 0.2), options(100));
	keep->persist();
	Ref<HtmlAnimation> later = el->animate(opacity_frames(0.3, 0.4), options(100));
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.5);
	view->process_frame_for_test(0.0);
	CHECK(keep->get_replace_state() == "persisted");
	Ref<HtmlAnimation> b = el->animate(opacity_frames(0.5, 0.6), options(100, "both"));
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.05);
	b->commit_styles();
	CHECK(el->get_style("opacity") == "0.55");
	b->cancel();
	later->cancel();
	keep->cancel();
	view->process_frame_for_test(0.0);
	CHECK(css(view, "opacity") == "0.55"); // the committed value stays when the animations do not
	memdelete(view);
}

TEST_CASE("[HtmlUI][WebAnimations] keyframe and option forms, timing getters and errors") {
	HtmlView *view = make(PAGE);
	Ref<HtmlElement> el = view->get_element_by_id("a");
	// A plain duration, snake_case and camelCase property names, a Color value and a number for a length.
	Array kf;
	Dictionary k0, k1;
	k0["background_color"] = Color(1, 0, 0);
	k0["width"] = 100;
	k1["backgroundColor"] = Color(0, 0, 1);
	k1["width"] = 200.0;
	kf.push_back(k0);
	kf.push_back(k1);
	Ref<HtmlAnimation> a = el->animate(kf, 1000.0);
	REQUIRE(a.is_valid());
	a->pause();
	a->set_current_time(500.0);
	CHECK(css(view, "width") == "150px");
	CHECK(css(view, "background-color") == "rgb(128, 0, 128)");
	const Dictionary timing = a->get_timing();
	CHECK_NEAR((double)timing["duration"], 1000.0);
	CHECK(timing["fill"] == "auto");
	CHECK(timing["easing"] == "linear");
	CHECK(timing["direction"] == "normal");
	a->update_timing(Dictionary(JSON::parse_string("{\"duration\": 2000, \"delay\": 100, \"fill\": \"both\", \"iterations\": 2}")));
	const Dictionary computed = a->get_computed_timing();
	CHECK_NEAR((double)computed["endTime"], 4100.0);
	CHECK_NEAR((double)computed["activeDuration"], 4000.0);
	CHECK(computed["fill"] == "both");
	CHECK_NEAR((double)computed["localTime"], 500.0);
	CHECK_NEAR((double)computed["progress"], 0.2);
	CHECK_NEAR((double)computed["currentIteration"], 0.0);
	const Array keyframes = a->get_keyframes();
	REQUIRE(keyframes.size() == 2);
	CHECK(Dictionary(keyframes[0])["offset"].get_type() == Variant::NIL); // not given
	CHECK_NEAR((double)Dictionary(keyframes[1])["computedOffset"], 1.0);
	CHECK(Dictionary(keyframes[0])["width"] == "100px");
	a->set_id("slide");
	CHECK(a->get_id() == "slide");
	// Errors: nothing is created, the engine reports and returns null.
	ERR_PRINT_OFF;
	Array bad_offsets;
	Dictionary b0, b1;
	b0["offset"] = 0.8;
	b0["opacity"] = 0;
	b1["offset"] = 0.2;
	b1["opacity"] = 1;
	bad_offsets.push_back(b0);
	bad_offsets.push_back(b1);
	CHECK(el->animate(bad_offsets, 100.0).is_null());
	Dictionary bad_easing = options(100);
	bad_easing["easing"] = "wobble";
	CHECK(el->animate(opacity_frames(0, 1), bad_easing).is_null());
	Dictionary bad_fill = options(100, "sideways");
	CHECK(el->animate(opacity_frames(0, 1), bad_fill).is_null());
	Dictionary negative = options(-5);
	CHECK(el->animate(opacity_frames(0, 1), negative).is_null());
	CHECK(el->animate("opacity", 100.0).is_null());
	Dictionary infinite = options(100);
	infinite["iterations"] = INFINITY;
	Ref<HtmlAnimation> forever = el->animate(opacity_frames(0, 1), infinite);
	REQUIRE(forever.is_valid());
	forever->finish(); // cannot finish an infinite animation
	CHECK(forever->get_play_state() == "running");
	ERR_PRINT_ON;
	// Properties given as a Dictionary of Arrays, and an animation of an element that is no longer there.
	Dictionary indexed;
	Array widths;
	widths.push_back("10px");
	widths.push_back("30px");
	widths.push_back("50px");
	indexed["width"] = widths;
	Ref<HtmlAnimation> c = el->animate(indexed, options(1000));
	c->pause();
	c->set_current_time(250.0);
	CHECK(css(view, "width") == "20px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][WebAnimations] getAnimations() lists CSS animations and transitions, which script can pause, seek and cancel") {
	HtmlView *view = make(PAGE, "@keyframes k { from { left: 0px } to { left: 100px } } #a { animation: k 1s linear forwards; transition: top 1s linear } #a.moved { top: 120px }");
	Ref<HtmlElement> el = view->get_element_by_id("a");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.25);
	TypedArray<HtmlAnimation> list = el->get_animations();
	REQUIRE(list.size() == 1);
	Ref<HtmlAnimation> css_anim = list[0];
	CHECK(css_anim->get_kind() == "css_animation");
	CHECK(css_anim->get_animation_name() == "k");
	CHECK_NEAR((double)css_anim->get_current_time(), 250.0);
	CHECK(css(view, "left") == "25px");
	css_anim->pause();
	view->process_frame_for_test(0.25);
	CHECK(css(view, "left") == "25px"); // held although animation-play-state says running
	css_anim->set_current_time(800.0);
	CHECK(css(view, "left") == "80px");
	css_anim->play();
	view->process_frame_for_test(0.1);
	CHECK(css(view, "left") == "90px");
	Sink sink;
	sink.watch(css_anim);
	view->process_frame_for_test(0.2);
	CHECK(css_anim->get_play_state() == "finished");
	CHECK(sink.finished == 1);
	CHECK(css(view, "left") == "100px");
	css_anim->set_playback_rate(-1.0);
	css_anim->set_current_time(500.0);
	view->process_frame_for_test(0.2);
	CHECK(css(view, "left") == "30px"); // plays backwards
	css_anim->cancel();
	CHECK(css(view, "left") == "10px"); // the style's own
	view->process_frame_for_test(0.0);
	CHECK(sink.cancelled == 1);
	// A transition.
	el->add_class("moved");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.5);
	list = el->get_animations();
	Ref<HtmlAnimation> transition;
	for (int i = 0; i < list.size(); i++) {
		Ref<HtmlAnimation> t = list[i];
		if (t->get_kind() == "css_transition") {
			transition = t;
		}
	}
	REQUIRE(transition.is_valid());
	CHECK(transition->get_transition_property() == "top");
	CHECK(css(view, "top") == "70px");
	Sink tsink;
	tsink.watch(transition);
	transition->finish();
	view->process_frame_for_test(0.0);
	CHECK(css(view, "top") == "120px");
	CHECK(tsink.finished == 1);
	memdelete(view);
}

// Chrome 159: a handle kept from getAnimations() while a transition ran (or a CSS animation) reads "finished" at its end time after the
// engine has dropped the transition, sends finished once, and a transition retargeted mid-way is cancelled ("idle", cancelled once).
TEST_CASE("[HtmlUI][WebAnimations] the handle of a CSS transition that ran out reports finished, and one that was retargeted is cancelled") {
	HtmlView *view = make(PAGE, "#a { transition: width 200ms linear, left 100ms linear } #a.moved { width: 300px; left: 60px } #a.back { width: 20px }");
	Ref<HtmlElement> el = view->get_element_by_id("a");
	view->process_frame_for_test(0.0);
	el->add_class("moved");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.05);
	Ref<HtmlAnimation> width, left;
	const TypedArray<HtmlAnimation> list = el->get_animations();
	for (int i = 0; i < list.size(); i++) {
		Ref<HtmlAnimation> t = list[i];
		if (t->get_transition_property() == "width") {
			width = t;
		} else if (t->get_transition_property() == "left") {
			left = t;
		}
	}
	REQUIRE(width.is_valid());
	REQUIRE(left.is_valid());
	Sink wsink, lsink;
	wsink.watch(width);
	lsink.watch(left);
	CHECK(width->get_play_state() == "running");
	for (int i = 0; i < 6; i++) {
		view->process_frame_for_test(0.05);
	}
	CHECK(el->get_animations().size() == 0);
	CHECK(css(view, "width") == "300px");
	CHECK(width->get_play_state() == "finished");
	CHECK(left->get_play_state() == "finished");
	CHECK_NEAR((double)width->get_current_time(), 200.0);
	CHECK_NEAR((double)left->get_current_time(), 100.0);
	CHECK(wsink.finished == 1);
	CHECK(lsink.finished == 1);
	CHECK(wsink.cancelled == 0);
	// Retargeted half way: cancelled, not finished.
	el->remove_class("moved");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.05);
	Ref<HtmlAnimation> back;
	const TypedArray<HtmlAnimation> list2 = el->get_animations();
	for (int i = 0; i < list2.size(); i++) {
		Ref<HtmlAnimation> t = list2[i];
		if (t->get_transition_property() == "width") {
			back = t;
		}
	}
	REQUIRE(back.is_valid());
	Sink bsink;
	bsink.watch(back);
	view->process_frame_for_test(0.05);
	el->add_class("moved");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.02);
	CHECK(back->get_play_state() == "idle");
	CHECK(bsink.cancelled == 1);
	CHECK(bsink.finished == 0);
	memdelete(view);
}

} // namespace TestHtmlUIWebAnimations
