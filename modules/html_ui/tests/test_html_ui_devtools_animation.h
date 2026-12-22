/**************************************************************************/
/*  test_html_ui_devtools_animation.h                                     */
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

// The DevTools server is editor code (editor/cdp/, built only in editor builds).
#ifdef TOOLS_ENABLED

#include "tests/test_macros.h"

#include "modules/html_ui/editor/cdp/cdp_animation.h"
#include "modules/html_ui/editor/cdp/cdp_domains.h"
#include "modules/html_ui/editor/designer_patch.h"
#include "modules/html_ui/tests/test_html_ui_cdp_domains.h"
#include "modules/html_ui/view/html_view.h"

// Task 431: the animations of a page as the Animation domain lists them, the controls of the Animations panel (rate, pause, seek) and the
// timing edit, through the command table (editor/cdp/cdp_animation.cpp) against the view's own API (view/html_view_devtools.cpp).

namespace TestHtmlUIDevtoolsAnimation {

using namespace HtmlUI;
using namespace TestHtmlUICdpDomains;

static const char *ANIMATION_PAGE = "<html><head><style>"
									"@keyframes spin { from { opacity: 1 } 50% { opacity: .5 } to { opacity: 0 } }"
									"#a { animation: spin 2s linear 100ms infinite; width: 50px; height: 20px }"
									"#two { animation: spin 1s, spin 3s; width: 50px; height: 20px }"
									"#none { width: 50px; height: 20px }"
									"</style></head><body><div id='a'>a</div><div id='two'>b</div><div id='none'>c</div></body></html>";

static Fixture &with_animation_domain(Fixture &p_f) {
	cdp_register_animation(p_f.methods);
	return p_f;
}

static Dictionary one_id(const String &p_key, const String &p_id) {
	return params_of(p_key, p_id);
}

static String animation_of(Fixture &p_f, const String &p_element) {
	const NodeId node = p_f.by_id(p_element);
	for (const AnimationSnapshot &s : p_f.page.view->get_animation_snapshots(false)) {
		if (s.node == node) {
			return "anim:" + itos(s.uid);
		}
	}
	return String();
}

TEST_CASE("[HtmlUI][DevTools][Animation] the page's CSS animations as snapshots, with keyframes only when asked") {
	Fixture f(ANIMATION_PAGE);
	const Vector<AnimationSnapshot> plain = f.page.view->get_animation_snapshots(false);
	REQUIRE(plain.size() == 3); // #a, and the two of #two
	int on_a = 0;
	for (const AnimationSnapshot &s : plain) {
		CHECK(s.kind == AnimationHandle::CSS_ANIMATION);
		CHECK(String(s.info.name) == "spin");
		CHECK(s.keyframes.is_empty());
		if (s.node == f.by_id("a")) {
			on_a++;
			CHECK(s.info.timing.duration == doctest::Approx(2000.0));
			CHECK(s.info.timing.delay == doctest::Approx(100.0));
			CHECK(Math::is_inf(s.info.timing.iterations));
		}
	}
	CHECK(on_a == 1);
	const Vector<AnimationSnapshot> full = f.page.view->get_animation_snapshots(true);
	REQUIRE(full.size() == 3);
	CHECK(full[0].keyframes.size() == 3);
	CHECK_FALSE(full[0].properties.is_empty());
	CHECK(String(full[0].properties[0]) == "opacity");
}

TEST_CASE("[HtmlUI][DevTools][Animation] a client that enabled the domain is told of the animations once, and a client that did not is not") {
	Fixture f(ANIMATION_PAGE);
	with_animation_domain(f);
	cdp_animation_deliver(f.server, f.page);
	cdp_animation_deliver_session(*f.session, 1000);
	CHECK(f.session->get_animation_state().known.is_empty()); // not enabled: nothing is read, nothing kept
	CHECK_FALSE(f.call("Animation.enable").is_error());
	cdp_animation_deliver_session(*f.session, 1000);
	CHECK(f.session->get_animation_state().known.size() == 3);
	for (const KeyValue<uint32_t, CdpAnimationState::Known> &kv : f.session->get_animation_state().known) {
		CHECK(kv.value.started); // announced as started
	}
	cdp_animation_deliver_session(*f.session, 1010); // inside the poll interval: nothing is read again
	CHECK(f.session->get_animation_state().last_poll_msec == 1000);
	CHECK_FALSE(f.call("Animation.disable").is_error());
	CHECK(f.session->get_animation_state().known.is_empty());
}

TEST_CASE("[HtmlUI][DevTools][Animation] the playback rate slows the animations' clock, and is put back by disable") {
	Fixture f(ANIMATION_PAGE);
	with_animation_domain(f);
	CHECK(double(f.call("Animation.getPlaybackRate").result["playbackRate"]) == doctest::Approx(1.0));
	CHECK_FALSE(f.call("Animation.setPlaybackRate", params_of("playbackRate", 0.25)).is_error());
	CHECK(double(f.call("Animation.getPlaybackRate").result["playbackRate"]) == doctest::Approx(0.25));
	CHECK(f.page.view->get_animation_time_scale() == doctest::Approx(0.25));
	CHECK(f.call("Animation.setPlaybackRate", params_of("playbackRate", -1.0)).is_error());
	CHECK(f.call("Animation.setPlaybackRate", params_of("playbackRate", 1e9)).is_error());
	CHECK(f.call("Animation.setPlaybackRate", params_of("playbackRate", "fast")).is_error());
	CHECK(f.page.view->get_animation_time_scale() == doctest::Approx(0.25));
	f.call("Animation.disable");
	CHECK(f.page.view->get_animation_time_scale() == doctest::Approx(1.0));
}

TEST_CASE("[HtmlUI][DevTools][Animation] pause, seek and the current time of an animation, and an id that is not one") {
	Fixture f(ANIMATION_PAGE);
	with_animation_domain(f);
	const String id = animation_of(f, "a");
	REQUIRE_FALSE(id.is_empty());
	Dictionary pause;
	pause["animations"] = Array({ id });
	pause["paused"] = true;
	CHECK_FALSE(f.call("Animation.setPaused", pause).is_error());
	f.page.view->update_now();
	AnimationSnapshot s = f.page.view->get_animation_snapshots(false)[0];
	for (const AnimationSnapshot &candidate : f.page.view->get_animation_snapshots(false)) {
		if (candidate.node == f.by_id("a")) {
			s = candidate;
		}
	}
	CHECK(s.info.play_state == "paused");
	Dictionary seek;
	seek["animations"] = Array({ id });
	seek["currentTime"] = 750.0;
	CHECK_FALSE(f.call("Animation.seekAnimations", seek).is_error());
	CHECK(double(f.call("Animation.getCurrentTime", one_id("id", id)).result["currentTime"]) == doctest::Approx(750.0));
	pause["paused"] = false;
	CHECK_FALSE(f.call("Animation.setPaused", pause).is_error());
	f.page.view->update_now();
	for (const AnimationSnapshot &candidate : f.page.view->get_animation_snapshots(false)) {
		if (candidate.node == f.by_id("a")) {
			CHECK(candidate.info.play_state == "running");
		}
	}
	CHECK(f.call("Animation.getCurrentTime", one_id("id", "anim:99999")).is_error());
	CHECK(f.call("Animation.getCurrentTime", one_id("id", "banana")).is_error());
	seek["currentTime"] = "soon";
	CHECK(f.call("Animation.seekAnimations", seek).is_error());
	CHECK(f.call("Animation.resolveAnimation", one_id("animationId", id)).is_error());
}

TEST_CASE("[HtmlUI][DevTools][Animation] the timing edit asks the page for the duration and the delay as the source's text, and refuses what has none") {
	Fixture f(ANIMATION_PAGE);
	with_animation_domain(f);
	Dictionary timing;
	timing["animationId"] = animation_of(f, "a");
	timing["duration"] = 1500.0;
	timing["delay"] = 250.4;
	CHECK_FALSE(f.call("Animation.setTiming", timing).is_error());
	REQUIRE(f.page.property_edits.size() == 2);
	CHECK(f.page.property_edits[0].first == "animation-duration");
	CHECK(f.page.property_edits[0].second == "1500ms");
	CHECK(f.page.property_edits[1].first == "animation-delay");
	CHECK(f.page.property_edits[1].second == "250ms"); // whole milliseconds
	// A value the page already has is not written again: asking for the timing it has changes nothing.
	f.page.property_edits.clear();
	timing["duration"] = 2000.4;
	timing["delay"] = 99.6;
	CHECK_FALSE(f.call("Animation.setTiming", timing).is_error());
	CHECK(f.page.property_edits.is_empty());
	timing["duration"] = 2000.0;
	timing["delay"] = 300.0;
	CHECK_FALSE(f.call("Animation.setTiming", timing).is_error());
	REQUIRE(f.page.property_edits.size() == 1);
	CHECK(f.page.property_edits[0].first == "animation-delay");
	timing["duration"] = 1500.0;
	timing["delay"] = 250.5;
	// A negative duration is not a duration; an element with a list of animations has a list of durations, which is not one number.
	Dictionary bad = timing;
	bad["duration"] = -5.0;
	CHECK(f.call("Animation.setTiming", bad).is_error());
	Dictionary many = timing;
	many["animationId"] = animation_of(f, "two");
	CHECK(f.call("Animation.setTiming", many).is_error());
	Dictionary missing = timing;
	missing.erase("delay");
	CHECK(f.call("Animation.setTiming", missing).is_error());
	// What the page says (a read-only source, a missing file) comes back as the command's error.
	f.page.property_edit_error = "The file is read only.";
	CHECK(f.call("Animation.setTiming", timing).is_error());
}

TEST_CASE("[HtmlUI][DevTools][Animation] the longhands of animation and transition go after the shorthand the rule declares") {
	CHECK(DesignerPatch::shorthands_of("animation-duration") == Vector<String>({ "animation" }));
	CHECK(DesignerPatch::shorthands_of("animation-delay") == Vector<String>({ "animation" }));
	CHECK(DesignerPatch::shorthands_of("transition-duration") == Vector<String>({ "transition" }));
	CHECK(DesignerPatch::shorthands_of("transition-delay") == Vector<String>({ "transition" }));
	CHECK(DesignerPatch::shorthands_of("opacity").is_empty());
}

} // namespace TestHtmlUIDevtoolsAnimation

#endif // TOOLS_ENABLED
