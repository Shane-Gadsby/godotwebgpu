/**************************************************************************/
/*  test_html_ui_anim_golden.h                                            */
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
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style.h"

// Tasks 685 and 686: the animation values at fixed times are the same to the last digit before and after the performance work.
// anim_golden/expected.txt was written by this test on the tree before the change (HTML_UI_ANIM_GOLDEN_WRITE=<path>), and the test reads
// it back and compares line by line. Only the engine's public API is used, so it builds on both trees.

namespace TestHtmlUIAnimGolden {

using namespace HtmlUI;
using TestHtmlUIStyle::Page;

struct Scenario {
	String name;
	String html;
	String css;
	Vector<double> times;
	Vector<Pair<double, Pair<String, String>>> sets; // (time, (element id, class)): a class change before the tick at that time
	bool script = false; // a script animation on #a made at time 0
};

static String num(double p_value) {
	return String::num(p_value, 8);
}

static String sample(Page &p_page, const String &p_id) {
	const ComputedStyle &s = p_page.style(p_id);
	String out = vformat("op=%s w=%s h=%s ml=%s bg=%s,%s,%s,%s col=%s,%s,%s,%s", num(s.opacity), num(s.width.px), num(s.height.px), num(s.margin[3].px), num(s.background_color.r), num(s.background_color.g), num(s.background_color.b), num(s.background_color.a), num(s.color.r), num(s.color.g), num(s.color.b), num(s.color.a));
	const char *props[] = { "transform", "translate", "rotate", "scale", "filter", "box-shadow", "text-shadow", "border-top-left-radius", "left", "z-index", "visibility" };
	for (const char *prop : props) {
		out += vformat(" %s=%s", prop, p_page.computed(p_id, prop));
	}
	return out;
}

static String run_scenario(const Scenario &p_sc) {
	Page p(p_sc.html, p_sc.css);
	String out;
	Vector<String> ids;
	for (int i = 0; i < 3; i++) {
		ids.push_back(vformat("e%d", i));
	}
	if (p_sc.script) {
		Vector<AnimationKeyframeSpec> kfs;
		AnimationKeyframeSpec a, b, c;
		a.offset = 0.0;
		a.properties.push_back(::Pair<StringName, String>("opacity", "0.1"));
		a.properties.push_back(::Pair<StringName, String>("width", "10px"));
		a.properties.push_back(::Pair<StringName, String>("transform", "translateX(0px)"));
		b.offset = 0.6;
		b.composite = "add";
		b.properties.push_back(::Pair<StringName, String>("opacity", "0.5"));
		b.properties.push_back(::Pair<StringName, String>("width", "30px"));
		b.properties.push_back(::Pair<StringName, String>("transform", "translateX(50px)"));
		c.offset = 1.0;
		c.easing = "ease-in";
		c.properties.push_back(::Pair<StringName, String>("opacity", "0.9"));
		c.properties.push_back(::Pair<StringName, String>("background-color", "#336699"));
		kfs.push_back(a);
		kfs.push_back(b);
		kfs.push_back(c);
		AnimationTimingSpec t;
		t.duration = 1000.0;
		t.iterations = 2.0;
		t.direction = "alternate";
		t.fill = "both";
		t.easing = "ease-in-out";
		String error;
		p.engine.create_script_animation(p.dom, p.id("e0"), kfs, t, "x", error);
		AnimationTimingSpec t2;
		t2.duration = 700.0;
		t2.delay = 200.0;
		t2.fill = "forwards";
		t2.composite = "accumulate";
		Vector<AnimationKeyframeSpec> kfs2;
		AnimationKeyframeSpec d;
		d.properties.push_back(::Pair<StringName, String>("opacity", "0.3"));
		d.properties.push_back(::Pair<StringName, String>("transform", "translateX(20px) scale(1.5)"));
		kfs2.push_back(d);
		p.engine.create_script_animation(p.dom, p.id("e1"), kfs2, t2, "y", error);
		p.update();
	}
	for (double t : p_sc.times) {
		for (const Pair<double, Pair<String, String>> &set : p_sc.sets) {
			if (set.first == t) {
				p.dom.set_attribute(p.id(set.second.first), "class", set.second.second);
				p.update();
			}
		}
		p.engine.animate(p.dom, p.result, t);
		for (const String &id : ids) {
			if (p.id(id) != INVALID_NODE) {
				out += vformat("%s t=%s %s: %s\n", p_sc.name, num(t), id, sample(p, id));
			}
		}
	}
	return out;
}

static Vector<Scenario> scenarios() {
	Vector<Scenario> list;
	const String three = "<div id=e0 class=c></div><div id=e1 class=c></div><div id=e2 class=c></div>";
	Vector<double> ticks;
	for (int i = 0; i <= 24; i++) {
		ticks.push_back(i * 0.09);
	}
	{
		Scenario s;
		s.name = "transitions";
		s.html = three;
		s.css = ".c { opacity: 1; width: 100px; height: 20px; margin-left: 0px; background-color: #102030; color: #ff8800; transform: none; box-shadow: none; filter: none; border-radius: 0; transition: opacity 1s ease, width 0.8s cubic-bezier(.2,.8,.4,1), background-color 1s linear, color 0.5s steps(4), transform 1s ease-in-out, box-shadow 1s linear, filter 0.9s linear, border-top-left-radius 1s linear, margin-left 1s ease-out, left 1s linear }"
				".c.on { opacity: 0.25; width: 220px; margin-left: 40px; background-color: #a0c0e0; color: #0088ff; transform: translate(30px, 5px) rotate(20deg) scale(1.2); box-shadow: 4px 6px 8px 2px rgba(10,20,30,.5); filter: blur(3px) brightness(.8); border-radius: 12px; left: 9px }"
				".c.alt { opacity: 0.8; width: 50px; transform: scale(0.5) translateX(11px) }";
		s.times = ticks;
		s.sets.push_back(Pair<double, Pair<String, String>>(0.09, Pair<String, String>("e0", "c on")));
		s.sets.push_back(Pair<double, Pair<String, String>>(0.36, Pair<String, String>("e1", "c on")));
		s.sets.push_back(Pair<double, Pair<String, String>>(0.72, Pair<String, String>("e0", "c")));
		s.sets.push_back(Pair<double, Pair<String, String>>(0.99, Pair<String, String>("e0", "c alt")));
		s.sets.push_back(Pair<double, Pair<String, String>>(1.35, Pair<String, String>("e1", "c")));
		s.sets.push_back(Pair<double, Pair<String, String>>(1.44, Pair<String, String>("e1", "c on")));
		list.push_back(s);
	}
	{
		Scenario s;
		s.name = "transition-all";
		s.html = three;
		s.css = ".c { opacity: 1; width: 100px; background-color: #102030; transform: none; transition: all 0.7s ease-in } .c.on { opacity: 0.3; width: 10px; background-color: #ffffff; transform: rotate(45deg); cursor: pointer; z-index: 3 }";
		s.times = ticks;
		s.sets.push_back(Pair<double, Pair<String, String>>(0.0, Pair<String, String>("e2", "c on")));
		s.sets.push_back(Pair<double, Pair<String, String>>(0.45, Pair<String, String>("e2", "c")));
		list.push_back(s);
	}
	{
		Scenario s;
		s.name = "keyframes";
		s.html = three;
		s.css = "@keyframes k { from { opacity: 0.2; width: 10px; transform: translateX(0px) } 40% { opacity: 0.9; transform: translateX(30px) rotate(10deg) } to { width: 90px; background-color: #ff0000; transform: translateX(10px) rotate(90deg) } }"
				"@keyframes m { 0% { opacity: 0.5; animation-timing-function: ease-in } 50% { opacity: 1 } 100% { opacity: 0.1; box-shadow: 3px 3px 5px #000 } }"
				".c { opacity: 0.7; width: 40px; background-color: #00ff00 }"
				"#e0 { animation: k 1s ease-in-out 2 alternate both }"
				"#e1 { animation: k 0.8s linear 0.3s infinite, m 1.3s steps(5) infinite reverse }"
				"#e2 { animation: m 1s linear 1s forwards; animation-play-state: running }";
		s.times = ticks;
		s.sets.push_back(Pair<double, Pair<String, String>>(0.9, Pair<String, String>("e2", "c other")));
		list.push_back(s);
	}
	{
		Scenario s;
		s.name = "script";
		s.html = three;
		s.css = ".c { opacity: 0.7; width: 40px; background-color: #00ff00; transform: translateY(5px) } #e1 { animation: k 1s linear both } @keyframes k { from { opacity: 0.2 } to { opacity: 1 } }";
		s.times = ticks;
		s.script = true;
		s.sets.push_back(Pair<double, Pair<String, String>>(0.54, Pair<String, String>("e0", "c")));
		list.push_back(s);
	}
	return list;
}

TEST_CASE("[HtmlUI][AnimGolden] animation values at fixed times are the ones recorded before tasks 685 and 686") {
	String all;
	for (const Scenario &sc : scenarios()) {
		all += run_scenario(sc);
	}
	const String write = OS::get_singleton()->get_environment("HTML_UI_ANIM_GOLDEN_WRITE");
	if (!write.is_empty()) {
		Ref<FileAccess> f = FileAccess::open(write, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(all);
		return;
	}
	const String path = String(__FILE__).get_base_dir().path_join("anim_golden/expected.txt");
	REQUIRE_MESSAGE(FileAccess::exists(path), path);
	const Vector<String> want = FileAccess::get_file_as_string(path).split("\n");
	// The code as it is, and with the old ways switched on: both give the recorded values.
	for (int mode = 0; mode < 2; mode++) {
		html_ui_set_animation_legacy_for_test(mode == 1);
		String now;
		for (const Scenario &sc : scenarios()) {
			now += run_scenario(sc);
		}
		html_ui_set_animation_legacy_for_test(false);
		const Vector<String> got = now.split("\n");
		REQUIRE_MESSAGE(want.size() == got.size(), "lines ", got.size(), " against ", want.size());
		int wrong = 0;
		for (int i = 0; i < got.size() && wrong < 5; i++) {
			if (got[i] != want[i]) {
				wrong++;
				FAIL_CHECK("mode ", mode, " line ", i, "\n got:  ", got[i], "\n want: ", want[i]);
			}
		}
		CHECK(wrong == 0);
	}
}

} // namespace TestHtmlUIAnimGolden
