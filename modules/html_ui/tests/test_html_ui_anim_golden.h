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
	bool update = false; // a style pass after each tick, as a view makes one: what a custom property animates reaches the style then
	Vector<String> extra; // custom properties (and any other property name) to print as well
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

static String sample_extra(Page &p_page, const String &p_id, const Vector<String> &p_extra) {
	String out;
	for (const String &name : p_extra) {
		out += vformat(" %s=%s", name, p_page.computed(p_id, name));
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
		if (p_sc.update) {
			p.update();
		}
		for (const String &id : ids) {
			if (p.id(id) != INVALID_NODE) {
				out += vformat("%s t=%s %s: %s%s\n", p_sc.name, num(t), id, sample(p, id), sample_extra(p, id, p_sc.extra));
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
	{
		// Task 686 (VAL-4): custom properties animated by keyframes and transitions: a shader uniform that no @property registers (a number, a
		// list of numbers, a length, a colour, a word), registered ones, one with currentcolor under a colour that changes, and a plain one.
		Scenario s;
		s.name = "customs";
		s.html = three;
		s.css = "@property --n { syntax: '<number>'; inherits: false; initial-value: 0 } @property --len { syntax: '<length>'; inherits: false; initial-value: 0px } @property --col { syntax: '<color>'; inherits: true; initial-value: #000000 } @property --tl { syntax: '<transform-function>'; inherits: false; initial-value: translateX(0px) }"
				"@keyframes kc { from { --shader-p: 0; --shader-v: 1 2 3; --shader-len: 10px; --shader-c: #ff0000; --shader-w: one; --n: 0; --len: 0px; --col: #ff0000; --tl: translateX(0px); opacity: 0.2 } 50% { --shader-p: 0.5; --shader-v: 4 5 6; --shader-c: #00ff00; --n: 5; --len: 20px; --col: #00ff00; --tl: translateX(30px); } to { --shader-p: 1; --shader-v: 7 8 9; --shader-len: 50px; --shader-c: #0000ff; --shader-w: two; --n: 10; --len: 100px; --col: #0000ff; --tl: translateX(100px); opacity: 0.9 } }"
				"@keyframes kd { from { --shader-p: 2 } to { --shader-p: 4; --shader-c: currentcolor } }"
				"@keyframes ke { 0% { --shader-p: 1 } 100% { --shader-p: 0 } }"
				".c { opacity: 0.6; color: #ff8800; --shader-c: #112233; --plain: 3 } #e0 { animation: kc 1s ease-in-out 2 alternate both } #e1 { animation: kd 0.9s linear infinite, ke 1.4s steps(4) infinite; --shader-p: 0.25 } .c.cool { color: #0044ff }"
				"#e2 { transition: --shader-p 1s ease, --shader-v 0.8s linear, --shader-c 1s linear, --n 0.7s, --len 1s ease-in, --col 1s linear, --plain 1s, --shader-w 1s; --shader-p: 0; --shader-v: 0 0 0; --shader-c: #000000; --n: 0; --len: 0px; --col: #ffffff; --shader-w: a }"
				"#e2.on { --shader-p: 1; --shader-v: 3 6 9; --shader-c: #ffffff; --n: 8; --len: 40px; --col: #112233; --plain: 9; --shader-w: b } #e2.on2 { --shader-p: 0.4; --shader-v: 1 1 1; --n: 2 }";
		s.times = ticks;
		s.update = true;
		s.extra.push_back("--shader-p");
		s.extra.push_back("--shader-v");
		s.extra.push_back("--shader-len");
		s.extra.push_back("--shader-c");
		s.extra.push_back("--shader-w");
		s.extra.push_back("--n");
		s.extra.push_back("--len");
		s.extra.push_back("--col");
		s.extra.push_back("--tl");
		s.extra.push_back("--plain");
		s.sets.push_back(Pair<double, Pair<String, String>>(0.09, Pair<String, String>("e2", "c on")));
		s.sets.push_back(Pair<double, Pair<String, String>>(0.54, Pair<String, String>("e2", "c on2")));
		s.sets.push_back(Pair<double, Pair<String, String>>(0.81, Pair<String, String>("e1", "c cool")));
		s.sets.push_back(Pair<double, Pair<String, String>>(1.17, Pair<String, String>("e0", "c cool")));
		s.sets.push_back(Pair<double, Pair<String, String>>(1.53, Pair<String, String>("e2", "c")));
		list.push_back(s);
	}
	{
		// Task 686 (VAL-9): lists that are interpolated element by element, and ones that are not the same length or kind.
		Scenario s;
		s.name = "lists";
		s.html = three;
		s.css = "@keyframes la { from { transform: translate(0px, 0px) scale(1); filter: blur(0px) brightness(1); box-shadow: 0 0 0 0 #000000; text-shadow: 1px 1px 2px #ff0000; translate: 0 0; scale: 1; rotate: 0deg } 50% { transform: translate(40px, 10px) scale(1.5) rotate(30deg); filter: blur(4px) brightness(0.5) contrast(1.5); box-shadow: 2px 3px 4px 1px #336699, 5px 5px 0 #ff0000; text-shadow: 3px 3px 4px #00ff00, 0 0 8px #0000ff; translate: 10px 20px; scale: 2 1.5; rotate: 45deg } to { transform: rotate(90deg) translateX(20px); filter: blur(8px); box-shadow: 4px 4px 8px 2px #000000; text-shadow: none; translate: 0 5px; scale: 0.5; rotate: -30deg } }"
				"@keyframes lb { from { transform: translateX(calc(10px + 5%)) skewX(5deg); width: calc(50px + 10%) } to { transform: translateX(min(30px, 50%)) skewX(-10deg); width: max(20px, 40px) } }"
				"@keyframes lc { from { transform: matrix(1, 0, 0, 1, 0, 0) } to { transform: matrix(0.8, 0.6, -0.6, 0.8, 30, 40) } }"
				".c { width: 100px; height: 20px; transform: scale(1.1); filter: contrast(1.2); box-shadow: 1px 1px 1px #123456; text-shadow: 0 0 2px #abcdef }"
				"#e0 { animation: la 1s ease-in-out infinite alternate } #e1 { animation: lb 0.8s linear infinite alternate, lc 1.1s ease infinite } #e2 { transition: transform 1s, filter 1s, box-shadow 1s, text-shadow 1s }"
				"#e2.on { transform: translateX(50px) scale(2) rotate(10deg); filter: blur(2px) contrast(2); box-shadow: 1px 1px 1px #123456, 4px 4px 4px #654321; text-shadow: 2px 2px 3px #111111 }";
		s.times = ticks;
		s.sets.push_back(Pair<double, Pair<String, String>>(0.18, Pair<String, String>("e2", "c on")));
		s.sets.push_back(Pair<double, Pair<String, String>>(0.99, Pair<String, String>("e2", "c")));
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
