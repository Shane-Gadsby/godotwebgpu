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

} // namespace TestHtmlUIWebAnimations
