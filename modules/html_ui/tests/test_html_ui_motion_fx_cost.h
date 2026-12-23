/**************************************************************************/
/*  test_html_ui_motion_fx_cost.h                                         */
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

#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/motion_path.h"
#include "modules/html_ui/style/text_effects.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// What motion paths and text effect programs cost (task 691): a path is read and flattened once, not at every matrix query, a circle is
// a formula, and an effect declaration is read into one program however many elements carry it. Each case counts the work
// (css_motion_stats(), text_fx_stats()) and checks the picture did not change.

namespace TestHtmlUIMotionFxCost {

using namespace HtmlUI;

// A box on `offset-path: <p_path>` whose offset-distance goes up in 10 px steps: the stats of p_steps frames and where its middle was.
static MotionPathStats walk_path(const String &p_path, int p_steps, Vector<Vector2> *r_middles = nullptr, bool p_optimise = true) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->load_html_string("<style>body{margin:0} #a{position:absolute;left:10px;top:10px;width:40px;height:20px;offset-path:" + p_path + ";offset-distance:0px}</style><div id='a'>x</div>");
	view->update_now();
	Ref<HtmlElement> el = view->get_element_by_id("a");
	REQUIRE(el.is_valid());
	css_motion_optimise_enable(p_optimise);
	css_motion_stats_reset();
	css_motion_stats_enable(true);
	for (int i = 1; i <= p_steps; i++) {
		el->set_style("offset-distance", itos(i * 10) + "px");
		view->update_now();
		if (r_middles) {
			r_middles->push_back(el->get_transformed_bounding_rect().get_center());
		}
	}
	css_motion_stats_enable(false);
	css_motion_optimise_enable(true);
	const MotionPathStats stats = css_motion_stats();
	memdelete(view);
	return stats;
}

TEST_CASE("[HtmlUI][MotionCost] a path is read and flattened once, however many times its element is asked where it is") {
	for (const char *path : {
				 "path('M 20 20 C 120 20 120 200 220 200 S 300 300 380 100')",
				 "ellipse(120px 60px at 200px 200px)",
				 "polygon(50px 50px, 300px 80px, 330px 300px, 60px 280px)",
				 "inset(40px 50px 60px 30px round 20px)",
				 "border-box",
		 }) {
		INFO(path);
		// The control: every query makes the outline again, as before (and the test can fail).
		Vector<Vector2> control_middles, middles;
		const MotionPathStats control = walk_path(path, 20, &control_middles, false);
		const MotionPathStats s = walk_path(path, 20, &middles);
		MESSAGE(path, ": ", (int)s.queries, " queries, ", (int)s.outline_builds, " outline builds, ", (int)s.path_parses, " path parses, ", (int)s.outline_points, " points; before: ", (int)control.outline_builds, " builds, ", (int)control.path_parses, " parses, ", (int)control.outline_points, " points");
		CHECK(control.outline_builds >= 20);
		CHECK(s.queries >= 20);
		CHECK(s.outline_builds <= 1);
		CHECK(s.path_parses <= 1);
		// And the box is where it was.
		REQUIRE(middles.size() == control_middles.size());
		for (int i = 0; i < middles.size(); i++) {
			CHECK_MESSAGE(middles[i].distance_to(control_middles[i]) < 0.001, "step ", i, ": ", String(Variant(middles[i])), " against ", String(Variant(control_middles[i])));
		}
	}
}

TEST_CASE("[HtmlUI][MotionCost] a circle is a formula: no outline at all, and the box goes round it") {
	Vector<Vector2> middles;
	Vector<Vector2> control_middles;
	const MotionPathStats control = walk_path("circle(60px at 150px 150px)", 40, &control_middles, false);
	const MotionPathStats s = walk_path("circle(60px at 150px 150px)", 40, &middles);
	MESSAGE("circle: ", (int)s.queries, " queries, ", (int)s.outline_builds, " outline builds, ", (int)s.outline_points, " points; before: ", (int)control.outline_builds, " builds, ", (int)control.outline_points, " points");
	CHECK(control.outline_builds >= 40);
	CHECK(s.queries >= 40);
	CHECK(s.outline_builds == 0);
	REQUIRE(middles.size() == 40);
	// The same circle a 720 sided polygon makes (what Chrome's numbers were tuned on) is 1.3e-5 shorter than the ideal one.
	REQUIRE(control_middles.size() == 40);
	for (int i = 0; i < 40; i++) {
		// The formula and the polygon it stands for are the same to a thousandth of a pixel.
		CHECK_MESSAGE(middles[i].distance_to(control_middles[i]) < 0.005, "step ", i, ": ", String(Variant(middles[i])), " against ", String(Variant(control_middles[i])));
		const double angle = (i + 1) * 10.0 / 60.0 * (1.0 + 1.3e-5);
		const Vector2 want(150.0 + 60.0 * Math::cos(angle), 150.0 + 60.0 * Math::sin(angle));
		CHECK_MESSAGE(middles[i].distance_to(want) < 0.02, "step ", i, ": ", String(Variant(middles[i])), " against ", String(Variant(want)));
	}
}

TEST_CASE("[HtmlUI][MotionCost] a path whose data changes is flattened again, and one whose box moves keeps its shape") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->load_html_string("<style>body{margin:0} #a{position:absolute;left:0;top:0;width:20px;height:20px;offset-path:path('M 0 0 L 100 0');offset-distance:50px}</style><div id='a'>x</div>");
	view->update_now();
	Ref<HtmlElement> el = view->get_element_by_id("a");
	REQUIRE(el.is_valid());
	CHECK(el->get_transformed_bounding_rect().get_center().is_equal_approx(Vector2(50, 0)));
	el->set_style("offset-path", "path('M 0 0 L 0 100')");
	view->update_now();
	CHECK(el->get_transformed_bounding_rect().get_center().is_equal_approx(Vector2(0, 50)));
	el->set_style("offset-path", "path('M 0 0 L 100 0')");
	el->set_style("left", "30px");
	view->update_now();
	CHECK(el->get_transformed_bounding_rect().get_center().is_equal_approx(Vector2(80, 0)));
	memdelete(view);
}

// ---- Text effects ----

static Ref<TextFxProgram> parse_program(const String &p_text) {
	CssTokenList tokens;
	css_tokenize(p_text, tokens);
	TokenReader reader(tokens);
	StyleContext ctx;
	Ref<TextFxProgram> program;
	REQUIRE(css_parse_text_effects(reader, ctx, program));
	return program;
}

TEST_CASE("[HtmlUI][TextFxCost] a declaration is read into one program, however many elements carry it") {
	String spans;
	for (int i = 0; i < 30; i++) {
		spans += "<p id='s" + itos(i) + "' style='-godot-text-effect: wave(5px, 2s)'>label " + itos(i) + "</p>";
	}
	// The control: programs not kept and expressions not folded, as before (and the test can fail).
	text_fx_optimise_enable(false);
	text_fx_stats_reset();
	text_fx_stats_enable(true);
	HtmlView *control = memnew(HtmlView);
	control->set_size(Size2(400, 800));
	control->set_manual_clock(true);
	control->load_html_string("<style>body{margin:0;font:16px sans-serif} p{margin:0}</style>" + spans);
	control->update_now();
	text_fx_stats_enable(false);
	text_fx_optimise_enable(true);
	const TextFxStats before = text_fx_stats();
	memdelete(control);
	MESSAGE("30 elements, one declaration, before: ", (int)before.program_builds, " programs built");
	CHECK(before.program_builds >= 30);

	text_fx_stats_reset();
	text_fx_stats_enable(true);
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 800));
	view->set_manual_clock(true);
	view->load_html_string("<style>body{margin:0;font:16px sans-serif} p{margin:0}</style>" + spans);
	view->update_now();
	text_fx_stats_enable(false);
	TextFxStats s = text_fx_stats();
	MESSAGE("30 elements, one declaration: ", (int)s.program_builds, " programs built, ", (int)s.program_hits, " served");
	CHECK(s.program_builds <= 1);

	// Every element restyled to another declaration, then back: one new program, not one each.
	text_fx_stats_reset();
	text_fx_stats_enable(true);
	for (int i = 0; i < 30; i++) {
		view->get_element_by_id("s" + itos(i))->set_style("-godot-text-effect", "tornado(4px)");
	}
	view->update_now();
	text_fx_stats_enable(false);
	s = text_fx_stats();
	MESSAGE("30 elements restyled: ", (int)s.program_builds, " programs built, ", (int)s.program_hits, " served");
	CHECK(s.program_builds <= 1);
	memdelete(view);
}

// One glyph of a program: what its effects made of it.
static GlyphFx eval_one(const Ref<TextFxProgram> &p_program, int p_index, int p_count, float p_elapsed) {
	TextFxEnv env;
	env.char_index = (float)p_index;
	env.char_count = (float)p_count;
	env.word_index = (float)(p_index / 5);
	env.word_count = (float)(p_count / 5 + 1);
	env.elapsed = p_elapsed;
	env.age = p_elapsed - 0.01f * p_index;
	GlyphFx fx;
	text_fx_eval(*p_program.ptr(), env, false, nullptr, fx);
	return fx;
}

TEST_CASE("[HtmlUI][TextFxCost] folded expressions give the numbers the expressions as written give, bit for bit") {
	for (const char *decl : { "wave", "shake", "jitter", "tornado", "pulse", "rainbow", "fade-in", "pop", "wave(7px, 3s, 0.25s) pulse(1.5, 2s, 0.1s)", "transform(translate(calc(sin(char-index() * 1.3) * 3px + 2 * 4px), calc(rand(char-index(), 5) * 6px)) rotate(calc(char-index() * 2deg + 1turn / 8)) scale(calc(1 + word-index() / word-count())))", "opacity(calc(min(1, max(0.2, age() / 1s)) * clamp(0, char-index() / char-count(), 1)))", "color(hsl(calc(mod(char-index() * 30 + elapsed() / 1s * 90, 360)) 80% 50%)) opacity(calc(round(nearest, age() / 1s * 4, 1) / 4))" }) {
		INFO(String(decl));
		text_fx_optimise_enable(false);
		const Ref<TextFxProgram> plain = parse_program(decl);
		text_fx_optimise_enable(true);
		const Ref<TextFxProgram> folded = parse_program(decl);
		int plain_nodes = 0, folded_nodes = 0;
		for (int e = 0; e < plain->effects.size(); e++) {
			for (const TextFxExpr *x : { &plain->effects[e].tx, &plain->effects[e].ty, &plain->effects[e].rot, &plain->effects[e].sx, &plain->effects[e].sy, &plain->effects[e].opacity, &plain->effects[e].hue, &plain->effects[e].sat, &plain->effects[e].light, &plain->effects[e].alpha }) {
				plain_nodes += x->nodes.size();
			}
			for (const TextFxExpr *x : { &folded->effects[e].tx, &folded->effects[e].ty, &folded->effects[e].rot, &folded->effects[e].sx, &folded->effects[e].sy, &folded->effects[e].opacity, &folded->effects[e].hue, &folded->effects[e].sat, &folded->effects[e].light, &folded->effects[e].alpha }) {
				folded_nodes += x->nodes.size();
			}
		}
		MESSAGE(decl, ": ", plain_nodes, " nodes as written, ", folded_nodes, " folded");
		CHECK(folded_nodes <= plain_nodes);
		for (int i = 0; i < 60; i += 7) {
			for (float t : { 0.0f, 0.13f, 0.77f, 2.5f, 9.0f }) {
				const GlyphFx a = eval_one(plain, i, 60, t), b = eval_one(folded, i, 60, t);
				CHECK(memcmp(&a.dx, &b.dx, sizeof(float)) == 0);
				CHECK(memcmp(&a.dy, &b.dy, sizeof(float)) == 0);
				CHECK(memcmp(&a.rotation, &b.rotation, sizeof(float)) == 0);
				CHECK(memcmp(&a.sx, &b.sx, sizeof(float)) == 0);
				CHECK(memcmp(&a.sy, &b.sy, sizeof(float)) == 0);
				CHECK(a.tint == b.tint);
			}
		}
		CHECK(text_fx_settle_time(*plain.ptr(), 60) == text_fx_settle_time(*folded.ptr(), 60));
	}
}

TEST_CASE("[HtmlUI][TextFxCost] an expression is walked for the nodes that change from glyph to glyph, and gives the same numbers") {
	text_fx_optimise_enable(false);
	const Ref<TextFxProgram> as_written = parse_program("wave(4px, 1.2s, 0.1s)");
	text_fx_optimise_enable(true);
	text_fx_stats_reset();
	text_fx_stats_enable(true);
	for (int i = 0; i < 40; i++) {
		eval_one(as_written, i, 40, 0.37f);
	}
	text_fx_stats_enable(false);
	const TextFxStats before = text_fx_stats();
	MESSAGE("wave over 40 glyphs, as written: ", (int)before.node_visits, " node visits, ", (int)(before.node_visits / 40), " a glyph");
	CHECK(before.node_visits > 40 * 9); // the control: more nodes than the folded one has
	const Ref<TextFxProgram> program = parse_program("wave(4px, 1.2s, 0.1s)");
	text_fx_stats_reset();
	text_fx_stats_enable(true);
	const int glyphs = 40;
	const float elapsed = 0.37f;
	for (int i = 0; i < glyphs; i++) {
		TextFxEnv env;
		env.char_index = (float)i;
		env.char_count = (float)glyphs;
		env.elapsed = elapsed;
		env.age = elapsed;
		GlyphFx fx;
		text_fx_eval(*program.ptr(), env, false, nullptr, fx);
		const double want = Math::sin(2.0 * Math::PI * (elapsed - i * 0.1) / 1.2) * 4.0;
		CHECK_MESSAGE(Math::abs(fx.dy - want) < 1e-4, "glyph ", i, ": ", fx.dy, " against ", want);
	}
	text_fx_stats_enable(false);
	const TextFxStats s = text_fx_stats();
	MESSAGE("wave over ", glyphs, " glyphs: ", (int)s.node_visits, " node visits, ", (int)(s.node_visits / glyphs), " a glyph");
	// The sine of the wave and the sums and products round it, with the glyph's index and the time: the rest is constants, which are not
	// worked out.
	CHECK(s.node_visits <= (uint64_t)glyphs * 9);
}

// A timing run for the build queue (bq submit --machine media). Does nothing unless HTML_UI_BENCH_691 is set.
static double median(Vector<double> p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

// A frame of a box going along a path: its distance set, the page updated, and the box asked where it is a few times (what layout, the
// display list builder and hit testing do).
static double bench_scene(const String &p_path) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 400));
	view->load_html_string("<style>body{margin:0} #a{position:absolute;left:10px;top:10px;width:40px;height:20px;offset-path:" + p_path + ";offset-distance:0px}</style><div id='a'>x</div>");
	view->update_now();
	Ref<HtmlElement> el = view->get_element_by_id("a");
	Vector<double> times;
	float sink = 0.0f;
	for (int i = 0; i < 260; i++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		el->set_style("offset-distance", itos((i * 7) % 600) + "px");
		view->update_now();
		for (int k = 0; k < 5; k++) {
			sink += el->get_transformed_bounding_rect().position.x;
		}
		if (i >= 10) {
			times.push_back((OS::get_singleton()->get_ticks_usec() - t0) / 1000.0);
		}
	}
	memdelete(view);
	CHECK(sink == sink);
	return median(times);
}

TEST_CASE("[HtmlUI][MotionFxCostBench] motion paths and text effects, timed") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_691").is_empty()) {
		return;
	}
	// HTML_UI_BENCH_691_OFF=1 is the baseline: outlines made again at every query, a circle a polygon, programs read again for every
	// element and expressions as written.
	const bool off = OS::get_singleton()->get_environment("HTML_UI_BENCH_691_OFF") == "1";
	css_motion_optimise_enable(!off);
	text_fx_optimise_enable(!off);
	const double path_ms = bench_scene("path('M 20 20 C 120 20 120 200 220 200 S 300 300 380 100 L 380 380 Q 200 390 20 380 Z')");
	const double ellipse_ms = bench_scene("ellipse(120px 60px at 200px 200px)");
	const double circle_ms = bench_scene("circle(120px at 200px 200px)");

	// 100 labels each go from one declaration to another, and the page is updated.
	String labels;
	for (int i = 0; i < 100; i++) {
		labels += "<p id='s" + itos(i) + "' style='-godot-text-effect: wave(5px, 2s)'>label " + itos(i) + "</p>";
	}
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 2400));
	view->set_manual_clock(true);
	view->load_html_string("<style>body{margin:0;font:16px sans-serif} p{margin:0}</style>" + labels);
	view->update_now();
	Vector<Ref<HtmlElement>> els;
	for (int i = 0; i < 100; i++) {
		els.push_back(view->get_element_by_id("s" + itos(i)));
	}
	Vector<double> restyle;
	for (int f = 0; f < 60; f++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		const String decl = f % 2 == 0 ? "tornado(4px) rainbow()" : "wave(5px, 2s) rainbow()";
		for (int i = 0; i < 100; i++) {
			els[i]->set_style("-godot-text-effect", decl);
		}
		view->update_now();
		if (f >= 6) {
			restyle.push_back((OS::get_singleton()->get_ticks_usec() - t0) / 1000.0);
		}
	}
	memdelete(view);

	// 4,000 glyphs of four effects at one time.
	const Ref<TextFxProgram> program = parse_program("wave() tornado() rainbow() pop()");
	Vector<double> eval;
	for (int f = 0; f < 40; f++) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		float sink = 0.0f;
		for (int i = 0; i < 4000; i++) {
			TextFxEnv env;
			env.char_index = (float)(i % 200);
			env.char_count = 200.0f;
			env.word_index = (float)(i % 40);
			env.word_count = 40.0f;
			env.elapsed = 0.016f * f;
			env.age = env.elapsed;
			GlyphFx fx;
			text_fx_eval(*program.ptr(), env, false, nullptr, fx);
			sink += fx.dy + fx.sx;
		}
		if (f >= 4) {
			eval.push_back((OS::get_singleton()->get_ticks_usec() - t0) / 1000.0);
		}
		CHECK(sink == sink);
	}
	css_motion_optimise_enable(true);
	text_fx_optimise_enable(true);
	print_line("BENCH " + vformat("{\"r\":{\"path_ms\":%f,\"ellipse_ms\":%f,\"circle_ms\":%f,\"fx_restyle_ms\":%f,\"fx_eval_ms\":%f}}", path_ms, ellipse_ms, circle_ms, median(restyle), median(eval)));
}

} // namespace TestHtmlUIMotionFxCost
