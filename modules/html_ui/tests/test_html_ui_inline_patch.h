/**************************************************************************/
/*  test_html_ui_inline_patch.h                                           */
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

#include "core/io/json.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

#include <functional>

// Task 398 (HtmlView against Control, wave 3 W-C/D): what a script that rewrites a few values every frame makes an update do.
// Counts, never times: the elements restyled and the boxes laid out again (HtmlView::get_update_stats()), against what the same
// final page gives when it is loaded fresh (a full style and layout).

namespace TestHtmlUIInlinePatch {

using namespace HtmlUI;

static HtmlView *make_page(const String &p_css, const String &p_body, const Size2 &p_size = Size2(1920, 1080)) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->add_stylesheet_string("* { box-sizing: border-box; } body { margin: 0; font-size: 16px; } button, input, select { font-size: 16px; } " + p_css);
	view->load_html_string(p_body);
	view->update_now();
	return view;
}

static const char *HUD_CSS = R"(
	.a { position: absolute; }
	.bar { position: absolute; left: 40px; background: #151a24; border: 1px solid #333c52; border-radius: 4px; width: 420px; }
	.fill { height: 100%; border-radius: 3px; white-space: nowrap; overflow: hidden; padding-left: 11px; }
	.score { right: 40px; width: 380px; text-align: right; font-size: 28px; color: #ffb000; height: 40px; top: 32px; }
	.timer { right: 40px; width: 380px; text-align: right; font-size: 20px; top: 76px; }
	.ammo { right: 40px; width: 320px; text-align: right; font-size: 44px; top: 960px; }
	.fps { left: 40px; top: 1030px; font-size: 14px; color: #8a93a8; }
	.compass { left: 760px; top: 24px; width: 400px; text-align: center; font-size: 20px; }
	.mini { left: 1620px; top: 130px; width: 240px; height: 240px; background: #101520; border: 2px solid #ffb000; border-radius: 120px; }
	.st { top: 120px; width: 36px; height: 36px; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; font-size: 14px; padding: 6px 0 0 8px; }
	.quests { left: 40px; top: 420px; width: 420px; height: 200px; background: #1d2330; border: 1px solid #333c52; border-radius: 8px; padding: 8px 12px; }
	.quests h3 { margin: 0 0 12px 0; font-size: 20px; font-weight: normal; color: #ffb000; }
	.quests p { margin: 0 0 6px 0; height: 24px; }
	.chat { left: 40px; top: 760px; width: 520px; height: 200px; background: rgba(20,26,36,0.8); border-radius: 6px; padding: 8px 10px; }
	.chat p { margin: 0 0 4px 0; font-size: 14px; color: #8a93a8; height: 24px; }
	.btn { left: 1560px; top: 880px; width: 200px; height: 44px; font-size: 16px; }
	.bs { left: 1780px; top: 890px; color: #8a93a8; }
)";

// The HUD's values: what each text element says and how wide each bar is, so the page after any number of frames can be written out
// whole and loaded fresh (a full style and layout) to compare with the page the frames edited.
struct HudState {
	HashMap<String, String> text;
	int width[3] = { 100, 100, 100 };
	Vector<String> written; // the ids the last step() wrote (the script writes only what it computes that frame)
	HudState() {
		text["hptxt"] = "HP 100";
		text["mptxt"] = "MP 100";
		text["score"] = "SCORE 000000";
		text["timer"] = "TIME 00:00.0";
		text["ammo"] = "30 / 120";
		text["fps"] = "FPS 144  PING 23ms";
		for (int k = 0; k < 8; k++) {
			text[vformat("st%d", k)] = String::num_int64(k * 3 + 1);
		}
		for (int k = 0; k < 4; k++) {
			text[vformat("q%d", k)] = vformat("Quest number %d  0/10", k);
		}
		for (int k = 0; k < 6; k++) {
			text[vformat("c%d", k)] = vformat("Mira: over here %d", k);
		}
	}
	// What the benchmark's HUD script does in one frame (tests/bench_vs_control/project/screens/hud.gd, step()).
	void step(int p_frame) {
		written.clear();
		auto put = [&](const String &p_id, const String &p_text) {
			text[p_id] = p_text;
			written.push_back(p_id);
		};
		const int hp = 50 + (p_frame * 7) % 50;
		width[0] = hp;
		width[1] = 50 + (p_frame * 11) % 50;
		width[2] = 50 + (p_frame * 17) % 50;
		put("hptxt", vformat("HP %d", hp));
		put("mptxt", vformat("MP %d", p_frame % 100));
		put("score", vformat("SCORE %06d", p_frame * 37));
		put("timer", vformat("TIME %02d:%04.1f", p_frame / 3750, Math::fmod(p_frame * 0.016, 60.0)));
		put("ammo", vformat("%d / %d", 30 - p_frame % 31, 120 - p_frame / 31 % 120));
		put("fps", vformat("FPS %d  PING %dms", 140 + p_frame % 9, 20 + p_frame % 7));
		put(vformat("st%d", p_frame % 8), String::num_int64(p_frame % 97));
		put(vformat("q%d", p_frame % 4), vformat("Quest number %d  %d/10", p_frame % 4, p_frame % 11));
		put(vformat("c%d", p_frame % 6), vformat("Mira: over here %d", p_frame % 100));
	}
	// The script's writes of that frame to a page.
	void apply(HtmlView *p_view) const {
		static const char *bars[3] = { "hp", "mana", "stam" };
		for (int k = 0; k < 3; k++) {
			p_view->get_element_by_id(bars[k])->set_style("width", vformat("%d%%", width[k]));
		}
		for (const String &id : written) {
			p_view->get_element_by_id(id)->set_text_content(text[id]);
		}
	}
	String html() const {
		String h = vformat("<div class='bar' style='top:32px;height:28px'><div class='fill' id='hp' style='background:#d03a3a;width:%d%%'><span id='hptxt'>%s</span></div></div>", width[0], text["hptxt"]);
		h += vformat("<div class='bar' style='top:68px;height:20px'><div class='fill' id='mana' style='background:#3a6fd0;width:%d%%;font-size:12px'><span id='mptxt'>%s</span></div></div>", width[1], text["mptxt"]);
		h += vformat("<div class='bar' style='top:94px;height:12px'><div class='fill' id='stam' style='background:#3aa05a;width:%d%%'></div></div>", width[2]);
		h += vformat("<div class='a score' id='score'>%s</div><div class='a timer' id='timer'>%s</div><div class='a ammo' id='ammo'>%s</div>", text["score"], text["timer"], text["ammo"]);
		h += vformat("<div class='a fps' id='fps'>%s</div><div class='a compass'>N   NE   E   SE   S</div><div class='a mini'></div>", text["fps"]);
		for (int k = 0; k < 8; k++) {
			h += vformat("<div class='a st' style='left:%dpx' id='st%d'>%s</div>", 40 + k * 44, k, text[vformat("st%d", k)]);
		}
		h += "<div class='a quests'><h3>QUESTS</h3>";
		for (int k = 0; k < 4; k++) {
			h += vformat("<p id='q%d'>%s</p>", k, text[vformat("q%d", k)]);
		}
		h += "</div><div class='a chat'>";
		for (int k = 0; k < 6; k++) {
			h += vformat("<p id='c%d'>%s</p>", k, text[vformat("c%d", k)]);
		}
		return h + "</div><button class='a btn' id='potion'>Use potion</button><div class='a bs' id='bs'></div>";
	}
};

// The dirty bytes of every node, to see what a script's writes changed (the view leaves some bits set between updates: only a
// difference from the bytes just after an update says a write marked anything).
struct DirtySnapshot {
	Vector<uint8_t> bytes;
	explicit DirtySnapshot(Dom &p_dom) {
		for (uint32_t i = 0; i < p_dom.size(); i++) {
			bytes.push_back(p_dom.is_alive(i) ? p_dom.get(i).dirty : 0);
		}
	}
	bool differs(Dom &p_dom) const {
		for (uint32_t i = 0; i < p_dom.size(); i++) {
			if ((p_dom.is_alive(i) ? p_dom.get(i).dirty : 0) != (i < (uint32_t)bytes.size() ? bytes[i] : 0)) {
				return true;
			}
		}
		return false;
	}
};

// The two pages' boxes as the layout dump writes them (sorted, so only what is different shows): empty when equal, else where they part.
static String layout_difference(HtmlView *p_a, HtmlView *p_b) {
	const String a = JSON::stringify(p_a->dump_layout(), "", true);
	const String b = JSON::stringify(p_b->dump_layout(), "", true);
	if (a == b) {
		return String();
	}
	int at = 0;
	while (at < a.length() && at < b.length() && a[at] == b[at]) {
		at++;
	}
	const int from = MAX(0, at - 120);
	return vformat("the layouts differ at character %d:\n  live:  ...%s\n  fresh: ...%s", at, a.substr(from, 260), b.substr(from, 260));
}

struct FrameCounts {
	int64_t restyled = 0, relaid = 0, incremental = 0, full = 0, regions = 0, owners = 0;
	int frames = 0;
	int64_t regions_before = 0, owners_before = 0, blocks = 0, blocks_before = 0;
	void add(const Dictionary &p_stats, int64_t &r_inc_before, int64_t &r_full_before) {
		blocks += int64_t(p_stats["blocks_laid_out_total"]) - blocks_before;
		blocks_before = int64_t(p_stats["blocks_laid_out_total"]);
		regions += int64_t(p_stats["region_layouts"]) - regions_before;
		owners += int64_t(p_stats["owner_rebuilds"]) - owners_before;
		regions_before = int64_t(p_stats["region_layouts"]);
		owners_before = int64_t(p_stats["owner_rebuilds"]);
		restyled += int64_t(p_stats["restyled_elements"]);
		relaid += int64_t(p_stats["relaid_boxes"]);
		incremental += int64_t(p_stats["incremental_layouts"]) - r_inc_before;
		full += int64_t(p_stats["full_layouts"]) - r_full_before;
		r_inc_before = int64_t(p_stats["incremental_layouts"]);
		r_full_before = int64_t(p_stats["full_layouts"]);
		frames++;
	}
};

TEST_CASE("[HtmlUI][Perf][Counts] the benchmark's HUD frame: elements restyled and boxes laid out per frame") {
	HudState state;
	HtmlView *view = make_page(HUD_CSS, state.html());
	for (int i = 0; i < 20; i++) {
		state.step(i);
		state.apply(view);
		view->update_now();
	}
	int64_t inc = int64_t(view->get_update_stats()["incremental_layouts"]), full = int64_t(view->get_update_stats()["full_layouts"]);
	FrameCounts c;
	c.regions_before = int64_t(view->get_update_stats()["region_layouts"]);
	c.blocks_before = int64_t(view->get_update_stats()["blocks_laid_out_total"]);
	c.owners_before = int64_t(view->get_update_stats()["owner_rebuilds"]);
	paragraph_cache_reset_stats();
	for (int i = 0; i < 60; i++) {
		state.step(100 + i);
		state.apply(view);
		view->update_now();
		c.add(view->get_update_stats(), inc, full);
	}
	print_line(vformat("COUNTS hud: per frame %.2f restyled, %.2f boxes laid out (relaid_boxes), %.2f block layouts run, %.2f incremental layouts, %.2f full layouts, %.2f regions, %.2f owner rebuilds (%d boxes)", double(c.restyled) / c.frames, double(c.relaid) / c.frames, double(c.blocks) / c.frames, double(c.incremental) / c.frames, double(c.full) / c.frames, double(c.regions) / c.frames, double(c.owners) / c.frames, int(view->get_update_stats()["boxes"])));
	const ParagraphCacheStats ps = paragraph_cache_stats();
	print_line(vformat("COUNTS hud: paragraphs per frame: %.1f cache hits, %.1f shaped (60 frames, 9 text writes and 3 width writes a frame)", ps.hits / 60.0, ps.misses / 60.0));
	memdelete(view);
}

static const char *SETTINGS_CSS = R"(
	.sec { position: absolute; top: 40px; width: 580px; padding: 12px; background: #1d2330; border: 1px solid #333c52; border-radius: 8px; }
	.sec h2 { margin: 0 0 12px 0; font-size: 24px; font-weight: normal; color: #ffb000; }
	.g { display: grid; grid-template-columns: 200px 300px; column-gap: 16px; row-gap: 12px; align-items: center; }
	input[type=range] { width: 300px; height: 24px; accent-color: #ffb000; }
	input[type=text] { width: 300px; height: 36px; color: #e8ecf4; background: #151a24; border: 1px solid #333c52; border-radius: 4px; padding: 4px 8px; }
)";

static String settings_html(const int *p_values) {
	String h = "<div class='sec' style='left:40px'><h2>Video and audio</h2><div class='g'>";
	for (int k = 0; k < 9; k++) {
		h += vformat("<span>Slider %d</span><input type='range' min='0' max='100' value='%d' id='sl%d'>", k, p_values ? p_values[k] : 50, k);
	}
	h += "</div></div><div class='sec' style='left:670px'><h2>Gameplay</h2><div class='g'><span>Player name</span><input type='text' value='Ember'></div></div>";
	return h;
}

static void settings_values(int p_frame, int *r_values) {
	for (int k = 0; k < 9; k++) {
		r_values[k] = 50;
	}
	for (int k = 0; k < 3; k++) {
		r_values[k] = int(50.0 + 50.0 * Math::sin(p_frame * 0.05 + k));
	}
}

TEST_CASE("[HtmlUI][Perf][Counts] the benchmark's settings frame: three sliders move") {
	HtmlView *view = make_page(SETTINGS_CSS, settings_html(nullptr));
	int v[9];
	for (int i = 0; i < 20; i++) {
		settings_values(i, v);
		for (int k = 0; k < 3; k++) {
			view->get_element_by_id(vformat("sl%d", k))->set_value(String::num_int64(v[k]));
		}
		view->update_now();
	}
	int64_t inc = int64_t(view->get_update_stats()["incremental_layouts"]), full = int64_t(view->get_update_stats()["full_layouts"]);
	FrameCounts c;
	c.regions_before = int64_t(view->get_update_stats()["region_layouts"]);
	c.blocks_before = int64_t(view->get_update_stats()["blocks_laid_out_total"]);
	c.owners_before = int64_t(view->get_update_stats()["owner_rebuilds"]);
	for (int i = 0; i < 60; i++) {
		settings_values(100 + i, v);
		for (int k = 0; k < 3; k++) {
			view->get_element_by_id(vformat("sl%d", k))->set_value(String::num_int64(v[k]));
		}
		view->update_now();
		c.add(view->get_update_stats(), inc, full);
	}
	print_line(vformat("COUNTS settings: per frame %.2f restyled, %.2f boxes laid out (relaid_boxes), %.2f block layouts run, %.2f incremental layouts, %.2f full layouts, %.2f regions, %.2f owner rebuilds (%d boxes)", double(c.restyled) / c.frames, double(c.relaid) / c.frames, double(c.blocks) / c.frames, double(c.incremental) / c.frames, double(c.full) / c.frames, double(c.regions) / c.frames, double(c.owners) / c.frames, int(view->get_update_stats()["boxes"])));
	memdelete(view);
}

// Task 815: the frame of the settings page writes inline values straight into the styles. A whole ComputedStyle, which is costly to make and
// free, is for an update that works an element out, not for every update.
TEST_CASE("[HtmlUI][Perf][Counts] an update that only patches inline values makes no whole style") {
	HtmlView *view = make_page(SETTINGS_CSS, settings_html(nullptr));
	int v[9];
	for (int i = 0; i < 4; i++) {
		settings_values(i, v);
		view->get_element_by_id("sl0")->set_value(String::num_int64(v[0]));
		view->update_now();
	}
	const uint32_t before = view->get_style_engine().get_whole_style_updates_for_test();
	const uint64_t restyled = view->get_style_engine().get_restyled_element_count();
	for (int i = 0; i < 20; i++) {
		settings_values(100 + i, v);
		view->get_element_by_id("sl0")->set_value(String::num_int64(v[0]));
		view->update_now();
	}
	CHECK(view->get_style_engine().get_restyled_element_count() > restyled); // (the frames did restyle)
	CHECK(view->get_style_engine().get_whole_style_updates_for_test() == before);
	// An update that does work an element out counts.
	view->get_element_by_id("sl0")->set_attribute("disabled", "");
	view->update_now();
	CHECK(view->get_style_engine().get_whole_style_updates_for_test() == before + 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][InlineSetters] a value written twice marks nothing") {
	HtmlView *view = make_page("", "<div id='a' style='width:100px'>x</div><input type='range' id='r' value='30'><p id='t'>abc</p>");
	Dom &dom = view->get_dom();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> r = view->get_element_by_id("r");
	Ref<HtmlElement> t = view->get_element_by_id("t");
	// Whether the writes of fn() marked anything, after the page has settled.
	auto marks = [&](const std::function<void()> &p_write) {
		view->update_now();
		DirtySnapshot before(dom);
		p_write();
		return before.differs(dom);
	};
	a->set_style("width", "50%");
	view->update_now();

	// The same inline value, the same text, the same slider value, a property that was never set taken back: nothing is marked.
	CHECK_FALSE(marks([&] { a->set_style("width", "50%"); }));
	CHECK_FALSE(marks([&] { a->set_style("height", ""); }));
	CHECK_FALSE(marks([&] { t->set_text_content("abc"); }));
	CHECK_FALSE(marks([&] { r->set_value("30"); }));
	// An update with nothing marked restyles nothing (a settled view makes no pass, so the last pass's count is not the answer: count across it).
	const uint64_t restyled_before = view->get_style_engine().get_restyled_element_count();
	view->update_now();
	CHECK(view->get_style_engine().get_restyled_element_count() == restyled_before);

	// Controls: a different value, text and slider position do mark.
	CHECK(marks([&] { a->set_style("width", "51%"); }));
	CHECK(marks([&] { t->set_text_content("abx"); }));
	CHECK(marks([&] { r->set_value("31"); }));
	// A value that differs only by its unit or its priority is not "the same".
	CHECK(marks([&] { a->set_style("width", "51px"); }));
	CHECK(marks([&] { a->set_style("width", "51px !important"); }));
	CHECK(a->get_style("width") == "51px !important");
	// Taking back a property that is set marks.
	CHECK(marks([&] { a->set_style("width", ""); }));
	memdelete(view);
}

TEST_CASE("[HtmlUI][InlineSetters] the slider's thumb spacers are written only when the value moves them") {
	HtmlView *view = make_page(SETTINGS_CSS, settings_html(nullptr));
	Dom &dom = view->get_dom();
	Ref<HtmlElement> r = view->get_element_by_id("sl0");
	r->set_value("73");
	view->update_now();
	DirtySnapshot settled(dom);
	// The same value again, written as another number: the spacers keep their flex-grow and nothing is marked.
	r->set_value("73.0");
	CHECK_FALSE(settled.differs(dom));
	r->set_value("74");
	CHECK(settled.differs(dom));
	view->update_now();
	// The page after the move is the page loaded with the value.
	int values[9] = { 74, 50, 50, 50, 50, 50, 50, 50, 50 };
	HtmlView *fresh = make_page(SETTINGS_CSS, settings_html(values));
	const String d = layout_difference(view, fresh);
	CHECK_MESSAGE(d.is_empty(), d);
	memdelete(fresh);
	memdelete(view);
}

TEST_CASE("[HtmlUI][InlineSetters] the numbers of a slider's spacers are written as String::num() writes them") {
	HtmlView *view = make_page(SETTINGS_CSS, "<input type='range' min='0' max='3000' step='any' value='1' id='s'>");
	Dom &dom = view->get_dom();
	Ref<HtmlElement> r = view->get_element_by_id("s");
	const NodeId track = dom.get(r->get_node()).first_child;
	REQUIRE(track != INVALID_NODE);
	for (const char *value : { "0", "3000", "1500", "1", "1000", "2999.9999", "0.001", "0.0001", "2", "750", "33", "2700" }) {
		r->set_value(value);
		view->update_now();
		const double t = CLAMP(String(value).to_float() / 3000.0, 0.0, 1.0);
		const String *grow = dom.get_attribute(dom.get(track).first_child, "style");
		const String *rest = dom.get_attribute(dom.get(track).last_child, "style");
		REQUIRE(grow);
		REQUIRE(rest);
		CHECK_MESSAGE(grow->trim_prefix("flex-grow:").to_float() == doctest::Approx(t).epsilon(0.000001), *grow);
		CHECK_MESSAGE(grow->trim_prefix("flex-grow:").trim_suffix(".0") == String::num(t, 6).trim_suffix(".0"), vformat("%s: %s", value, *grow));
		CHECK_MESSAGE(rest->trim_prefix("flex-grow:").trim_suffix(".0") == String::num(1.0 - t, 6).trim_suffix(".0"), vformat("%s: %s", value, *rest));
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][InlineSetters] the HUD page after many frames is the page loaded whole") {
	HudState state;
	HtmlView *view = make_page(HUD_CSS, state.html());
	for (int i = 0; i < 60; i++) {
		state.step(i);
		state.apply(view);
		view->update_now();
		if (i % 15 == 14) {
			HtmlView *fresh = make_page(HUD_CSS, state.html());
			const String d = layout_difference(view, fresh);
			CHECK_MESSAGE(d.is_empty(), vformat("frame %d: %s", i, d));
			memdelete(fresh);
		}
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][InlineSetters] the settings page after moving sliders is the page loaded whole") {
	HtmlView *view = make_page(SETTINGS_CSS, settings_html(nullptr));
	int v[9];
	for (int i = 0; i < 40; i++) {
		settings_values(i * 3, v);
		for (int k = 0; k < 3; k++) {
			view->get_element_by_id(vformat("sl%d", k))->set_value(String::num_int64(v[k]));
		}
		view->update_now();
	}
	HtmlView *fresh = make_page(SETTINGS_CSS, settings_html(v));
	CHECK_MESSAGE(layout_difference(view, fresh).is_empty(), layout_difference(view, fresh));
	memdelete(fresh);
	memdelete(view);
}

// Boxes placed against the initial containing block by their insets, edited from a script: each is laid out again by itself (the page
// around it kept), and the page is what a full layout of the same document gives. The boxes that are not placed by their insets
// alone (an auto inset on one axis takes the flow's static position), whose containing block is another box, or that sit in a flex
// container, are in the page as controls: they must still come out right whichever way they are laid out.
struct PlacedState {
	HashMap<String, String> t;
	PlacedState() {
		t["a"] = "bottom right";
		t["bp"] = "paragraph";
		t["bd"] = "inner";
		t["c"] = "centred";
		t["dd"] = "leaks to the page";
		t["e"] = "static position";
		t["f"] = "in the flow";
		t["g"] = "scrolls";
		t["hh"] = "in a relative";
		t["x"] = "a flex item";
		t["p"] = "one line";
		t["s"] = "placed where the flow leaves it";
		t["w"] = "half the page wide";
	}
	String html() const {
		String h = vformat("<div id='a' style='position:absolute;right:20px;bottom:20px;width:200px'>%s</div>", t["a"]);
		h += vformat("<div id='b' style='position:absolute;left:10px;top:10px;width:150px;padding:4px;border:2px solid #888'><p id='bp'>%s</p><div id='bd' style='position:absolute;right:0;top:0'>%s</div></div>", t["bp"], t["bd"]);
		h += vformat("<div id='c' style='position:absolute;left:50%%;top:50%%;margin-left:-50px;width:100px'>%s</div>", t["c"]);
		h += vformat("<div id='d' style='position:absolute;left:300px;top:300px'><div id='dd' style='position:absolute;left:5px;top:5px'>%s</div>text</div>", t["dd"]);
		h += vformat("<div id='e' style='position:absolute;left:400px'>%s</div>", t["e"]);
		h += vformat("<div style='margin:10px'><div id='f' style='position:absolute;top:5px;left:5px'>%s</div>flow</div>", t["f"]);
		h += vformat("<div id='g' style='position:absolute;left:0;right:0;top:400px;margin:0 auto;width:300px;overflow:auto;height:60px'>%s</div>", t["g"]);
		h += vformat("<div id='h' style='position:relative;left:7px;top:3px;width:200px'><div id='hh' style='position:absolute;left:0;top:0'>%s</div>relative</div>", t["hh"]);
		h += vformat("<div style='display:flex;position:absolute;left:600px;top:200px;width:300px'><div id='x'>%s</div></div>", t["x"]);
		h += vformat("<div style='position:absolute;left:700px;top:500px;width:120px'><p id='p'>%s</p><div id='s' style='position:absolute'>%s</div></div>", t["p"], t["s"]);
		h += vformat("<div id='w' style='position:absolute;left:10px;right:10px;bottom:60px;width:50%%'>%s</div>", t["w"]);
		return h;
	}
};

TEST_CASE("[HtmlUI][InlineSetters] boxes placed by their insets, edited from a script, lay out as a full layout does") {
	static const char *ids[] = { "a", "bp", "bd", "c", "dd", "e", "f", "g", "hh", "x", "p", "s", "w" };
	static const char *texts[] = { "short", "a rather longer line of text that wraps in a narrow box more than once, perhaps even three times over", "x", "", "twelve chars" };
	PlacedState state;
	HtmlView *view = make_page("", state.html());
	for (int round = 0; round < 40; round++) {
		const char *id = ids[round % 13];
		const String text = String(texts[(round * 3 + round / 10) % 5]);
		state.t[id] = text;
		view->get_element_by_id(id)->set_text_content(text);
		view->update_now();
		HtmlView *fresh = make_page("", state.html());
		const String d = layout_difference(view, fresh);
		CHECK_MESSAGE(d.is_empty(), vformat("round %d (%s <- '%s'): %s", round, id, text, d));
		memdelete(fresh);
	}
	// A smaller page: the boxes that kept their cached layout are asked again with other inputs (a percentage width, a bottom inset).
	view->set_size(Size2(1000, 700));
	HtmlView *small = make_page("", state.html(), Size2(1000, 700));
	const String d = layout_difference(view, small);
	CHECK_MESSAGE(d.is_empty(), vformat("after the resize: %s", d));
	memdelete(small);
	memdelete(view);
}

TEST_CASE("[HtmlUI][InlineSetters] an inset-placed box edited many times at once lays out as a full layout does") {
	PlacedState state;
	HtmlView *view = make_page("", state.html());
	for (int round = 0; round < 8; round++) {
		for (const char *id : { "a", "bp", "c", "dd", "g", "hh" }) {
			state.t[id] = vformat("round %d of %s, with words enough to wrap sometimes", round, id);
			view->get_element_by_id(id)->set_text_content(state.t[id]);
		}
		view->update_now();
		HtmlView *fresh = make_page("", state.html());
		const String d = layout_difference(view, fresh);
		CHECK_MESSAGE(d.is_empty(), vformat("round %d: %s", round, d));
		memdelete(fresh);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][InlineSetters] the HUD frame lays out the positioned boxes it changes, not all of them") {
	HudState state;
	HtmlView *view = make_page(HUD_CSS, state.html());
	for (int i = 0; i < 20; i++) {
		state.step(i);
		state.apply(view);
		view->update_now();
	}
	FrameCounts c;
	int64_t inc = int64_t(view->get_update_stats()["incremental_layouts"]), full = int64_t(view->get_update_stats()["full_layouts"]);
	c.regions_before = int64_t(view->get_update_stats()["region_layouts"]);
	c.blocks_before = int64_t(view->get_update_stats()["blocks_laid_out_total"]);
	for (int i = 0; i < 40; i++) {
		state.step(100 + i);
		state.apply(view);
		view->update_now();
		c.add(view->get_update_stats(), inc, full);
	}
	const double boxes = double(view->get_update_stats()["boxes"]);
	CHECK(c.full <= 2);
	// A frame used to run 28.2 block layouts on this page of 66 boxes: every positioned box was laid out again, changed or not.
	const double per_frame = double(c.blocks) / c.frames;
	CHECK_MESSAGE(per_frame <= 20.0, vformat("%.1f block layouts per frame", per_frame));
	CHECK_MESSAGE(per_frame <= 0.3 * boxes, vformat("%.1f of %d boxes laid out per frame", per_frame, (int)boxes));
	memdelete(view);
}

TEST_CASE("[HtmlUI][InlineSetters] a style change restyles the children only when what they inherit changed") {
	// A page with no rule of its own that gives `inherit`: a width on a parent restyles the parent alone, and the properties the
	// user-agent sheet gives `inherit` (a table cell's vertical-align, a select's overflow) still reach the children.
	const char *plain_page = "<div id='p' style='width: 200px'><span>kid</span><span>other</span></div>"
							 "<table><tr id='r' style='vertical-align: top'><td id='t'>cell</td><td style='height: 80px'>tall</td></tr></table>";
	HtmlView *plain = make_page("", plain_page);
	plain->get_element_by_id("p")->set_style("width", "300px");
	plain->update_now();
	CHECK(int(plain->get_update_stats()["restyled_elements"]) == 1);
	plain->get_element_by_id("r")->set_style("vertical-align", "bottom");
	plain->update_now();
	CHECK_MESSAGE(int(plain->get_update_stats()["restyled_elements"]) >= 2, "the cells did not follow their row");
	HtmlView *fresh_plain = make_page("", "<div id='p' style='width: 300px'><span>kid</span><span>other</span></div>"
										  "<table><tr id='r' style='vertical-align: bottom'><td id='t'>cell</td><td style='height: 80px'>tall</td></tr></table>");
	String d = layout_difference(plain, fresh_plain);
	CHECK_MESSAGE(d.is_empty(), d);
	memdelete(fresh_plain);
	memdelete(plain);

	// A rule of the page that gives `inherit` to a property the engine does not know the page by: every child follows its parent's
	// every change, as before.
	const char *css = "#c { border-top-color: inherit; border-top-style: solid; } #d { overflow: inherit; }";
	HtmlView *view = make_page(css, "<div id='p' style='border-top-color: red; width: 200px'><span id='c'>kid</span><span id='d'>other</span></div>");
	Ref<HtmlElement> p = view->get_element_by_id("p");
	p->set_style("width", "300px");
	view->update_now();
	CHECK(int(view->get_update_stats()["restyled_elements"]) == 3);
	p->set_style("border-top-color", "blue");
	view->update_now();
	CHECK(view->get_element_by_id("c")->get_computed_style("border-top-color") == "rgb(0, 0, 255)");
	p->set_style("overflow", "hidden");
	view->update_now();
	CHECK(view->get_element_by_id("d")->get_computed_style("overflow-x") == "hidden");
	HtmlView *fresh = make_page(css, "<div id='p' style='border-top-color: blue; width: 300px; overflow: hidden'><span id='c'>kid</span><span id='d'>other</span></div>");
	d = layout_difference(view, fresh);
	CHECK_MESSAGE(d.is_empty(), d);
	memdelete(fresh);
	memdelete(view);
}

// Task 1008: inline values that are all there is to style are patched where they are, with no walk down to them. The control page takes the
// same writes and one class change on a box of its own, so its updates walk: every style and every box must come out the same.
TEST_CASE("[HtmlUI][InlineSetters] inline values alone are patched without the style walk, and come out as the walk leaves them") {
	const char *css = ".tick { color: rgb(1, 1, 1); } .wide { height: 33px; } .on #kid { height: 21px; } #slow { transition: width 1s; } .gone { display: none; }"
					  " #list > :last-child { height: 17px; }";
	const char *body = "<div id='a' style='width: 100px; height: 40px; opacity: 1'><div id='b' style='width: 50px; height: 20px'><i id='kid'>kid</i></div></div>"
					   "<div id='c' style='width: 60px; height: 10px; transform: translate(0px, 0px)'>c</div><div id='slow' style='width: 10px; height: 5px'></div>"
					   "<div id='list'><p id='l1' style='height: 9px'>1</p></div><div id='other'>other</div>";
	HtmlView *view = make_page(css, body);
	HtmlView *walks = make_page(css, body);
	const StyleEngine &engine = view->get_style_engine();
	const StyleEngine &control = walks->get_style_engine();
	const char *ids[] = { "a", "b", "kid", "c", "slow", "list", "l1" };
	const char *props[] = { "width", "height", "opacity", "transform", "font-size", "color", "display" };
	bool tick = false;
	auto frame = [&](const String &p_what, bool p_no_walk, const std::function<void(HtmlView *)> &p_write) {
		const uint64_t looked_at = engine.get_style_walk_children(), control_looked_at = control.get_style_walk_children();
		const uint32_t hit = engine.get_hit_stamp(), control_hit = control.get_hit_stamp();
		p_write(view);
		p_write(walks);
		tick = !tick;
		walks->get_element_by_id("other")->toggle_class("tick", tick);
		view->update_now();
		walks->update_now();
		CHECK_MESSAGE((engine.get_style_walk_children() == looked_at) == p_no_walk, p_what);
		CHECK_MESSAGE(control.get_style_walk_children() > control_looked_at, p_what);
		CHECK_MESSAGE((engine.get_hit_stamp() != hit) == (control.get_hit_stamp() != control_hit), p_what);
		for (const char *id : ids) {
			Ref<HtmlElement> one = view->get_element_by_id(id), two = walks->get_element_by_id(id);
			CHECK_MESSAGE(one->get_bounding_rect() == two->get_bounding_rect(), p_what, ": #", id);
			for (const char *prop : props) {
				CHECK_MESSAGE(one->get_computed_style(prop) == two->get_computed_style(prop), p_what, ": #", id, " ", prop);
			}
		}
	};
	auto set = [](const char *p_id, const char *p_prop, const char *p_value) {
		return [=](HtmlView *p_view) { p_view->get_element_by_id(p_id)->set_style(p_prop, p_value); };
	};
	frame("a width", true, set("b", "width", "55px"));
	frame("a width again", true, set("b", "width", "56px"));
	frame("two boxes, one in the other", true, [&](HtmlView *p_view) {
		set("b", "width", "57px")(p_view);
		set("a", "width", "120px")(p_view);
	});
	frame("a moved box", true, set("c", "transform", "translate(4px, 2px)"));
	frame("a transform that goes", false, set("c", "transform", "none"));
	frame("and comes back", false, set("c", "transform", "translate(1px, 1px)"));
	frame("a value its children inherit", false, set("a", "font-size", "20px"));
	frame("after it", true, set("a", "width", "121px"));
	frame("a class elsewhere", false, [&](HtmlView *p_view) {
		set("b", "width", "58px")(p_view);
		p_view->get_element_by_id("c")->add_class("wide");
	});
	frame("a class an element below reads", false, [&](HtmlView *p_view) {
		set("b", "width", "59px")(p_view);
		p_view->get_element_by_id("a")->add_class("on");
	});
	frame("one that can be patched and one that starts a transition", false, [&](HtmlView *p_view) {
		set("b", "width", "60px")(p_view);
		set("slow", "width", "90px")(p_view);
		set("a", "width", "122px")(p_view);
	});
	frame("a width and a transform that starts, on one box", false, [&](HtmlView *p_view) {
		set("b", "width", "77px")(p_view);
		set("b", "transform", "translate(3px, 0px)")(p_view);
	});
	frame("a new child", false, [&](HtmlView *p_view) {
		set("l1", "height", "11px")(p_view);
		p_view->get_element_by_id("list")->insert_adjacent_html("beforeend", "<p>2</p>");
	});
	frame("a child that goes", false, [&](HtmlView *p_view) {
		set("b", "width", "78px")(p_view);
		p_view->query_selector("#list > :last-child")->remove();
	});
	frame("a box that goes, and one in it", false, [&](HtmlView *p_view) {
		set("b", "width", "61px")(p_view);
		p_view->get_element_by_id("a")->add_class("gone");
	});
	frame("a write in a box that is not shown", false, set("b", "width", "62px"));
	frame("it comes back", false, [&](HtmlView *p_view) { p_view->get_element_by_id("a")->remove_class("gone"); });
	frame("a width at the end", true, set("b", "width", "63px"));
	memdelete(walks);
	memdelete(view);
}

} // namespace TestHtmlUIInlinePatch
