/**************************************************************************/
/*  test_html_ui_text_fx.h                                                */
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
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "servers/text/text_server.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/text_effects.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_sound_theme.h"
#include "modules/html_ui/view/html_text_effect.h"
#include "modules/html_ui/view/html_view.h"

// The typewriter and the per-glyph text effects of dialogue (-godot-typewriter, -godot-text-effect, task 292): the reveal order
// (right to left text, clusters), pauses and waits, skipping, events, the blip sound, layout that does not move, reduced motion,
// the whole text for a screen reader, and the expressions the effects are made of.

namespace TestHtmlUITextFx {

using namespace HtmlUI;

struct Log : public Object {
	Vector<String> log;
	void on(const Ref<HtmlEvent> &p_event) {
		log.push_back(p_event->get_type() + ":" + p_event->get_key() + ":" + itos(p_event->get_detail()));
	}
	int count(const String &p_type) const {
		int n = 0;
		for (const String &s : log) {
			n += s.begins_with(p_type + ":") ? 1 : 0;
		}
		return n;
	}
	String joined_keys(const String &p_type) const {
		String r;
		for (const String &s : log) {
			if (s.begins_with(p_type + ":")) {
				r += s.get_slicec(':', 1);
			}
		}
		return r;
	}
};

struct Sounds : public Object {
	Vector<float> pitches;
	void on(const String &, const String &p_event, const Ref<HtmlElement> &, float, float p_pitch) {
		if (p_event == "type") {
			pitches.push_back(p_pitch);
		}
	}
};

struct Dialog {
	HtmlView *view = nullptr;
	Log log;
	Sounds sounds;
	Ref<HtmlSoundTheme> theme;

	Dialog(const String &p_html, Size2 p_size = Size2(500, 300)) {
		view = memnew(HtmlView);
		view->set_size(p_size);
		view->set_manual_clock(true);
		theme.instantiate();
		theme->set_min_interval(0.0f);
		view->set_sound_theme(theme);
		view->connect("ui_sound_requested", callable_mp(&sounds, &Sounds::on));
		view->load_html_string("<style>body{margin:0;font:20px sans-serif} p{margin:0}</style>" + p_html);
		view->update_now();
	}
	~Dialog() { memdelete(view); }

	Ref<HtmlElement> el(const String &p_id) { return view->get_element_by_id(p_id); }
	void listen(const String &p_id) {
		for (const char *type : { "typewriterstart", "typewriterchar", "typewriterwait", "typewriterend" }) {
			el(p_id)->add_event_listener(type, callable_mp(&log, &Log::on));
		}
	}
	void run(double p_seconds, double p_dt = 0.01) {
		double left = p_seconds;
		while (left > 1e-9) {
			const double dt = MIN(left, p_dt);
			view->process_frame_for_test(dt);
			left -= dt;
		}
	}

	// What the display list draws of the text, in logical order: a character that is not drawn is `_`.
	String shown() {
		String out;
		const DisplayList &list = view->get_display_list();
		const LayoutTree &tree = view->get_layout_tree();
		for (const PaintOp &op : list.ops) {
			if (op.type != PAINT_TEXT) {
				continue;
			}
			const Box &box = tree.boxes[op.box];
			const TextFragment &frag = box.text_fragments[op.text_fragment];
			const int len = frag.text_end - frag.text_start;
			Vector<bool> visible;
			visible.resize(len);
			for (int i = 0; i < len; i++) {
				visible.write[i] = op.x().fx_begin < 0;
			}
			if (op.x().fx_begin >= 0) {
				const Glyph *glyphs = TS->shaped_text_get_glyphs(frag.shaped);
				const Vector2i range = TS->shaped_text_get_range(frag.shaped);
				for (int i = 0; i < op.x().fx_count; i++) {
					const Glyph &g = glyphs[i];
					if (g.flags & TextServer::GRAPHEME_IS_VIRTUAL) {
						continue;
					}
					if (list.glyph_fx[op.x().fx_begin + i].visible) {
						for (int c = g.start - range.x; c < g.end - range.x; c++) {
							if (c >= 0 && c < len) {
								visible.write[c] = true;
							}
						}
					}
				}
			}
			for (int i = 0; i < len; i++) {
				const char32_t c = box.text[frag.text_start + i];
				out += visible[i] ? String::chr(c) : String("_");
			}
		}
		return out;
	}
	Vector<GlyphFx> glyph_states(int p_op_text_index = 0) {
		Vector<GlyphFx> r;
		const DisplayList &list = view->get_display_list();
		int n = 0;
		for (const PaintOp &op : list.ops) {
			if (op.type == PAINT_TEXT && n++ == p_op_text_index) {
				for (int i = 0; i < op.x().fx_count; i++) {
					r.push_back(list.glyph_fx[op.x().fx_begin + i]);
				}
			}
		}
		return r;
	}
};

// An expression or an effect list, parsed as the cascade does.
static Ref<TextFxProgram> parse_effects(const String &p_text, bool *r_ok = nullptr) {
	CssTokenList tokens;
	css_tokenize(p_text, tokens);
	TokenReader reader(tokens);
	StyleContext ctx;
	Ref<TextFxProgram> program;
	const bool ok = css_parse_text_effects(reader, ctx, program);
	if (r_ok) {
		*r_ok = ok;
	}
	return ok ? program : Ref<TextFxProgram>();
}

static GlyphFx eval_glyph(const Ref<TextFxProgram> &p_program, int p_index, int p_count, float p_elapsed, float p_age = -1.0f, bool p_reduced = false) {
	TextFxEnv env;
	env.char_index = (float)p_index;
	env.char_count = (float)p_count;
	env.elapsed = p_elapsed;
	env.age = p_age < 0.0f ? p_elapsed : p_age;
	GlyphFx fx;
	text_fx_eval(*p_program.ptr(), env, p_reduced, nullptr, fx);
	return fx;
}

// ---------------------------------------------------------------------------------------------------------------------
// The properties

TEST_CASE("[HtmlUI][TextFx] the properties parse, cascade, inherit where they should and serialise") {
	Dialog d("<style>#a{-godot-typewriter: 40ms} #b{-godot-typewriter: 25cps word} #c{-godot-typewriter: 0.5s line}"
			 "#d{-godot-typewriter: fast} #e{-godot-typewriter: 40ms; -godot-typewriter-pauses: '.!?' 400ms, ',;' 150ms} #f{-godot-typewriter: 40ms}"
			 " #f span{-godot-typewriter-speed: 0.5} #g{-godot-text-effect: wave(4px, 1s) rainbow()} #h{-godot-text-effect: wave(oops)}"
			 " #i{-godot-sound-type: blip; -godot-sound-pitch: 0.9 1.1}</style>"
			 "<p id='a'>a</p><p id='b'>b</p><p id='c'>c</p><p id='d'>d</p><p id='e'>e</p><p id='f'><span id='fs'>f</span><b id='fb'>g</b></p><p id='g'>g</p><p id='h'>h</p><p id='i'><span id='is'>i</span></p>");
	CHECK(d.el("a")->get_computed_style("-godot-typewriter") == "0.04s");
	CHECK(d.el("b")->get_computed_style("-godot-typewriter") == "0.04s word");
	CHECK(d.el("c")->get_computed_style("-godot-typewriter") == "0.5s line");
	CHECK(d.el("d")->get_computed_style("-godot-typewriter") == "none"); // not a time
	CHECK(d.el("a")->get_computed_style("-godot-text-effect") == "none");
	CHECK(d.el("e")->get_computed_style("-godot-typewriter-pauses") == "\".!?\" 0.4s, \",;\" 0.15s");
	CHECK(d.el("fs")->get_computed_style("-godot-typewriter-speed") == "0.5"); // inherited
	CHECK(d.el("fb")->get_computed_style("-godot-typewriter-speed") == "1");
	CHECK(d.el("g")->get_computed_style("-godot-text-effect") == "wave(4px, 1s) rainbow()");
	CHECK(d.el("h")->get_computed_style("-godot-text-effect") == "none"); // wave(oops) is not valid
	CHECK(d.el("is")->get_computed_style("-godot-sound-type") == "blip"); // inherited
	CHECK(d.el("is")->get_computed_style("-godot-typewriter") == "none"); // the typewriter is not
}

TEST_CASE("[HtmlUI][TextFx] effects are CSS math: units, functions, kinds, and what is refused") {
	bool ok = false;
	// wave: translateY(sin(2 pi (t - i * step) / period) * amplitude)
	Ref<TextFxProgram> wave = parse_effects("wave(4px, 1.2s, 0.1s)", &ok);
	REQUIRE(ok);
	CHECK(eval_glyph(wave, 0, 10, 0.3f).dy == doctest::Approx(4.0f).epsilon(0.001)); // a quarter of the period: the top of the sine
	CHECK(eval_glyph(wave, 0, 10, 0.0f).dy == doctest::Approx(0.0f).epsilon(0.001));
	CHECK(eval_glyph(wave, 3, 10, 0.6f).dy == doctest::Approx(4.0f).epsilon(0.001)); // each glyph a step later
	CHECK(eval_glyph(wave, 0, 10, 0.3f).dx == 0.0f);
	// A custom transform with calc(), em, deg and the glyph's place.
	Ref<TextFxProgram> custom = parse_effects("transform(translate(calc(char-index() * 2px), 1px) rotate(calc(char-index() * 10deg)) scale(1.5))", &ok);
	REQUIRE(ok);
	const GlyphFx c = eval_glyph(custom, 3, 8, 0.0f);
	CHECK(c.dx == doctest::Approx(6.0f));
	CHECK(c.dy == doctest::Approx(1.0f));
	CHECK(c.rotation == doctest::Approx(Math::deg_to_rad(30.0f)).epsilon(0.001));
	CHECK(c.sx == doctest::Approx(1.5f));
	// fade-in with the age of the glyph.
	Ref<TextFxProgram> fade = parse_effects("fade-in(200ms)", &ok);
	REQUIRE(ok);
	CHECK(eval_glyph(fade, 0, 4, 5.0f, 0.1f).tint.a == doctest::Approx(0.5f));
	CHECK(eval_glyph(fade, 0, 4, 5.0f, 0.4f).tint.a == doctest::Approx(1.0f));
	// pop: each glyph grows from nothing a step after the one before it, so at a given age the earlier glyphs are the bigger.
	Ref<TextFxProgram> pop = parse_effects("pop(0, 400ms, 60ms)", &ok);
	REQUIRE(ok);
	CHECK(eval_glyph(pop, 0, 12, 5.0f, 0.2f).sx > eval_glyph(pop, 2, 12, 5.0f, 0.2f).sx);
	CHECK(eval_glyph(pop, 2, 12, 5.0f, 0.2f).sx > eval_glyph(pop, 3, 12, 5.0f, 0.2f).sx);
	CHECK(eval_glyph(pop, 11, 12, 5.0f, 0.0f).sx == doctest::Approx(0.0f).epsilon(0.001));
	CHECK(eval_glyph(pop, 11, 12, 5.0f, 2.0f).sx == doctest::Approx(1.0f).epsilon(0.001));
	// rainbow replaces the colour, a hue going round.
	Ref<TextFxProgram> rainbow = parse_effects("rainbow(2s, 0s)", &ok);
	REQUIRE(ok);
	const GlyphFx r0 = eval_glyph(rainbow, 0, 4, 0.0f), r1 = eval_glyph(rainbow, 0, 4, 1.0f);
	CHECK(r0.replace_rgb);
	CHECK(r0.tint.r > r0.tint.g); // hue 0 is red
	CHECK(r1.tint.r < r0.tint.r); // half a turn on, it is cyan
	// Refused: a rotation from a length, a time as a scale, unknown functions in expressions, unbalanced input.
	for (const char *bad : { "transform(rotate(4px))", "transform(scale(1s))", "transform(translate(foo(1)))", "transform(translate(calc(1px +)))", "transform()", "opacity(3px)", "color(hsl(1))", "wave(1px, 2s, 3s, 4s, 5s)", "none wave()" }) {
		INFO(bad);
		parse_effects(bad, &ok);
		CHECK_FALSE(ok);
	}
	// rand() repeats for the same arguments and differs for others, in [0, 1).
	Ref<TextFxProgram> rnd = parse_effects("transform(translateX(calc(rand(char-index()) * 10px)))", &ok);
	REQUIRE(ok);
	CHECK(eval_glyph(rnd, 4, 9, 0.0f).dx == eval_glyph(rnd, 4, 9, 7.0f).dx);
	CHECK(eval_glyph(rnd, 4, 9, 0.0f).dx != eval_glyph(rnd, 5, 9, 0.0f).dx);
	CHECK(eval_glyph(rnd, 4, 9, 0.0f).dx >= 0.0f);
	CHECK(eval_glyph(rnd, 4, 9, 0.0f).dx < 10.0f);
	// Under reduced motion the movement is left out and the colour is at rest.
	const GlyphFx still = eval_glyph(wave, 0, 10, 0.3f, -1.0f, true);
	CHECK(still.dy == 0.0f);
	CHECK(eval_glyph(fade, 0, 4, 5.0f, 0.1f, true).tint.a == doctest::Approx(1.0f));
	// A settled effect: fade-in(0.3s, 0.1s) of 5 glyphs is still at 0.7s.
	Ref<TextFxProgram> staggered = parse_effects("fade-in(0.3s, 0.1s)", &ok);
	REQUIRE(ok);
	CHECK(text_fx_settle_time(*staggered.ptr(), 5) == doctest::Approx(0.8f));
	CHECK(text_fx_settle_time(*wave.ptr(), 5) < 0.0); // a wave never rests
}

// ---------------------------------------------------------------------------------------------------------------------
// The reveal

// The characters drawn are exactly the first `n` in reading order (and the rest are not).
static bool is_prefix(const String &p_shown, int p_graphemes_text_len_hint, int p_chars_visible) {
	(void)p_graphemes_text_len_hint;
	for (int i = 0; i < p_shown.length(); i++) {
		const bool hidden = p_shown[i] == '_';
		if ((i < p_chars_visible) == hidden) {
			return false;
		}
	}
	return true;
}

TEST_CASE("[HtmlUI][TextFx] the typewriter reveals a grapheme at a time, in order, with an event each") {
	Dialog d("<p id='t' style='-godot-typewriter: 100ms'>Hello</p>");
	d.listen("t");
	CHECK(d.shown() == "_____"); // the first picture shows none of it
	CHECK(d.el("t")->get_typewriter_count() == 5);
	CHECK(d.el("t")->is_typewriter_running());
	d.run(0.05);
	CHECK(d.shown() == "H____");
	d.run(0.1);
	CHECK(d.shown() == "He___");
	d.run(0.1);
	CHECK(d.shown() == "Hel__");
	d.run(0.5);
	CHECK(d.shown() == "Hello");
	CHECK_FALSE(d.el("t")->is_typewriter_running());
	CHECK(d.el("t")->get_typewriter_revealed() == 5);
	CHECK(d.log.count("typewriterstart") == 1);
	CHECK(d.log.count("typewriterchar") == 5);
	CHECK(d.log.joined_keys("typewriterchar") == "Hello");
	CHECK(d.log.count("typewriterend") == 1);
	CHECK(d.log.joined_keys("typewriterend") == "finished");
}

TEST_CASE("[HtmlUI][TextFx] words and lines are revealed whole") {
	{
		Dialog d("<p id='t' style='-godot-typewriter: 100ms word'>Hello brave world</p>");
		d.run(0.05);
		CHECK(d.shown() == "Hello ___________"); // a word with the space after it
		d.run(0.1);
		CHECK(d.shown() == "Hello brave _____");
		d.run(0.2);
		CHECK(d.shown() == "Hello brave world");
	}
	{
		Dialog d("<p id='t' style='-godot-typewriter: 100ms line; width: 150px'>alpha beta gamma delta epsilon zeta</p>");
		d.run(0.01);
		const LayoutTree &tree = d.view->get_layout_tree();
		const Box &box = tree.boxes[tree.node_to_box[d.el("t")->get_node()]];
		(void)box;
		// The first line only.
		const String shown = d.shown();
		CHECK(shown.begins_with("alpha"));
		CHECK(shown.contains("_"));
		const int first_hidden = shown.find("_");
		d.run(0.1);
		const String second = d.shown();
		const int second_hidden = second.find("_");
		CHECK((second_hidden < 0 || second_hidden > first_hidden)); // the next line came whole
		d.run(2.0);
		CHECK(d.shown().replace(" ", "") == String("alpha beta gamma delta epsilon zeta").replace(" ", "")); // the spaces at the breaks are not drawn
	}
}

TEST_CASE("[HtmlUI][TextFx] right to left and mixed text is revealed in the order it is read") {
	const String he = String::chr(0x5D0) + String::chr(0x5D1) + String::chr(0x5D2) + String::chr(0x5D3);
	{
		Dialog d("<p id='t' dir='rtl' style='-godot-typewriter: 100ms'>" + he + "</p>");
		d.run(0.15);
		CHECK(d.shown() == he.substr(0, 2) + "__"); // the first two letters, which stand at the right
		const Vector<GlyphFx> states = d.glyph_states();
		REQUIRE(states.size() == 4);
		CHECK_FALSE(states[0].visible); // the leftmost glyph is the last letter
		CHECK(states[3].visible); // the rightmost is the first
		CHECK(states[2].visible);
		CHECK_FALSE(states[1].visible);
	}
	{
		const String text = String("abc ") + he + " def";
		Dialog d("<p id='t' style='-godot-typewriter: 100ms'>" + text + "</p>");
		for (int step = 1; step <= text.length(); step++) {
			d.run(0.1);
			const int revealed = d.el("t")->get_typewriter_revealed();
			INFO("step ", step, " revealed ", revealed);
			CHECK(is_prefix(d.shown(), 0, revealed));
		}
		CHECK(d.shown() == text);
	}
}

TEST_CASE("[HtmlUI][TextFx] a cluster is revealed whole: a combining mark, an emoji sequence") {
	const String e_acute = String("e") + String::chr(0x301);
	const String family = String::chr(0x1F468) + String::chr(0x200D) + String::chr(0x1F469) + String::chr(0x200D) + String::chr(0x1F467);
	Dialog d("<p id='t' style='-godot-typewriter: 100ms'>" + e_acute + "x" + family + "y</p>");
	CHECK(d.el("t")->get_typewriter_count() == 4); // e+acute, x, the family, y
	d.run(0.05);
	CHECK(d.shown() == e_acute + "_" + String("_____") + "_"); // the family is 5 code points
	d.run(0.1);
	CHECK(d.shown() == e_acute + "x" + String("_____") + "_");
	d.run(0.1);
	CHECK(d.shown() == e_acute + "x" + family + "_");
	d.run(0.2);
	CHECK(d.shown() == e_acute + "x" + family + "y");
}

TEST_CASE("[HtmlUI][TextFx] pauses after punctuation, data-pause, and waiting for input") {
	{
		Dialog d("<p id='t' style='-godot-typewriter: 100ms; -godot-typewriter-pauses: \",\" 500ms'>Hi, you 1,5</p>");
		d.run(0.25);
		CHECK(d.shown() == "Hi,________"); // H 0, i 0.1, comma 0.2
		d.run(0.35); // 0.6: the pause is until 0.8
		CHECK(d.shown() == "Hi,________");
		d.run(0.25); // 0.85
		CHECK(d.shown() == "Hi, _______");
		d.run(3.0);
		CHECK(d.shown() == "Hi, you 1,5"); // "1,5" has no pause: the comma is followed by a digit
	}
	{
		Dialog d("<p id='t' style='-godot-typewriter: 100ms'>Wait<span data-pause='500ms'></span> for it</p>");
		d.run(0.6);
		CHECK(d.shown() == "Wait_______"); // 0, .1, .2, .3, then 0.4 + 0.5
		d.run(0.5);
		CHECK(d.shown().begins_with("Wait "));
		CHECK(d.shown().contains("_"));
	}
	{
		Dialog d("<p id='t' style='-godot-typewriter: 100ms'>One<godot-pause time='input'></godot-pause> two</p>");
		d.listen("t");
		d.run(3.0);
		CHECK(d.shown() == "One____");
		CHECK(d.el("t")->is_typewriter_waiting());
		CHECK(d.el("t")->is_typewriter_running());
		CHECK(d.log.count("typewriterwait") == 1);
		CHECK(d.log.count("typewriterend") == 0);
		CHECK(d.el("t")->typewriter_advance()); // the player's accept: go on
		d.run(1.0);
		CHECK(d.shown() == "One two");
		CHECK(d.log.count("typewriterend") == 1);
		CHECK_FALSE(d.el("t")->typewriter_advance()); // finished: the game's to answer
	}
}

TEST_CASE("[HtmlUI][TextFx] skipping shows everything at once and says so once") {
	Dialog d("<p id='t' style='-godot-typewriter: 100ms'>Skip this line please<godot-pause time='input'></godot-pause> more</p>");
	d.listen("t");
	d.run(0.35);
	CHECK(d.shown().contains("_"));
	CHECK(d.el("t")->typewriter_skip());
	d.run(0.02);
	CHECK(d.shown() == "Skip this line please more");
	CHECK_FALSE(d.el("t")->is_typewriter_running());
	CHECK(d.log.count("typewriterchar") <= 4); // the ones typed before; none for the skipped
	CHECK(d.log.count("typewriterend") == 1);
	CHECK(d.log.joined_keys("typewriterend") == "skipped");
	CHECK_FALSE(d.el("t")->typewriter_skip());
	// advance() on a running one skips, past waits too.
	CHECK(d.el("t")->typewriter_restart());
	d.run(0.35);
	CHECK(d.el("t")->typewriter_advance());
	d.run(0.02);
	CHECK(d.shown() == "Skip this line please more");
}

TEST_CASE("[HtmlUI][TextFx] the reveal does not move anything: no layout runs and every box stays where it was") {
	Dialog d("<div id='box' style='width:200px'><p id='t' style='-godot-typewriter: 50ms'>Hello brave <b>new</b> world, here is a longer line that wraps</p><p id='after'>below</p></div>");
	const Dictionary before = d.view->dump_layout();
	const Rect2 after_rect = d.el("after")->get_bounding_rect();
	int layouts = 0;
	for (int i = 0; i < 40; i++) {
		d.run(0.05);
		const Dictionary stats = d.view->get_update_stats();
		layouts += (bool)stats["laid_out"] ? 1 : 0;
		CHECK(d.el("after")->get_bounding_rect() == after_rect);
	}
	CHECK(layouts == 0);
	CHECK(d.view->dump_layout() == before);
	CHECK(d.el("t")->is_typewriter_running()); // still going: 2 s of 50 ms are 40 graphemes of 53
	d.run(2.0);
	CHECK_FALSE(d.el("t")->is_typewriter_running());
	CHECK(d.view->dump_layout() == before);
}

TEST_CASE("[HtmlUI][TextFx] new text starts the typewriter again, and a finished one costs nothing") {
	Dialog d("<p id='t' style='-godot-typewriter: 20ms'>First line</p>");
	d.run(1.0);
	CHECK(d.shown() == "First line");
	const int64_t updates = d.view->get_paint_stats()["updates"];
	d.run(0.5);
	CHECK((int64_t)d.view->get_paint_stats()["updates"] == updates); // nothing to do: no update runs
	d.el("t")->set_text_content("Second one");
	d.run(0.01);
	CHECK(d.shown().contains("_"));
	CHECK(d.el("t")->is_typewriter_running());
	d.run(1.0);
	CHECK(d.shown() == "Second one");
}

TEST_CASE("[HtmlUI][TextFx] reduced motion shows the text whole, and takes the movement out of the effects") {
	Dialog d("<p id='t' style='-godot-typewriter: 100ms; -godot-text-effect: wave(4px) fade-in(300ms)'>Hello</p>");
	d.listen("t");
	d.view->set_reduced_motion(HtmlView::MOTION_REDUCE);
	d.run(0.02);
	CHECK(d.shown() == "Hello");
	CHECK(d.log.joined_keys("typewriterend") == "reduced");
	for (const GlyphFx &fx : d.glyph_states()) {
		CHECK(fx.dy == 0.0f);
		CHECK(fx.tint.a == doctest::Approx(1.0f));
	}
	d.run(0.5);
	for (const GlyphFx &fx : d.glyph_states()) {
		CHECK(fx.dy == 0.0f);
	}
	// And a view that starts out reduced never shows a half typed line.
	Dialog e("<p id='t' style='-godot-typewriter: 100ms'>Hello</p>");
	e.view->set_reduced_motion(HtmlView::MOTION_REDUCE);
	e.el("t")->set_text_content("Hello there");
	e.view->update_now();
	CHECK(e.shown() == "Hello there");
}

TEST_CASE("[HtmlUI][TextFx] a screen reader gets the whole text while it is being typed") {
	Dialog d("<h1 id='t' style='-godot-typewriter: 100ms'>Welcome home</h1><button id='b' style='-godot-typewriter: 100ms'>Press here</button>");
	d.run(0.25);
	CHECK(d.shown().contains("_"));
	const String tree = d.view->get_accessibility_tree_text();
	CHECK(tree.contains("heading \"Welcome home\""));
	CHECK(tree.contains("button \"Press here\""));
	CHECK(d.el("t")->get_text_content() == "Welcome home");
}

TEST_CASE("[HtmlUI][TextFx] the blip: one -godot-sound-type per tick that shows a character, with the pitch varied") {
	Dialog d("<p id='t' style='-godot-typewriter: 50ms; -godot-sound-type: blip; -godot-sound-pitch: 0.8 1.2'>a b c d e f</p>");
	d.run(2.0, 0.01);
	CHECK(d.sounds.pitches.size() == 6); // the six letters; the spaces are silent
	float lo = 10.0f, hi = 0.0f;
	for (const float p : d.sounds.pitches) {
		CHECK(p >= 0.8f);
		CHECK(p <= 1.2f);
		lo = MIN(lo, p);
		hi = MAX(hi, p);
	}
	CHECK(hi > lo);
	// Reduced sound is quiet, and a skipped line is not a row of blips.
	Dialog q("<p id='t' style='-godot-typewriter: 50ms; -godot-sound-type: blip'>a b c</p>");
	q.view->set_reduced_sound(HtmlView::SOUNDS_REDUCED);
	q.run(1.0);
	CHECK(q.sounds.pitches.size() == 0);
	Dialog s("<p id='t' style='-godot-typewriter: 50ms; -godot-sound-type: blip'>a b c d e f</p>");
	s.run(0.12);
	const int typed = s.sounds.pitches.size();
	s.el("t")->typewriter_skip();
	s.run(0.5);
	CHECK(s.sounds.pitches.size() == typed);
}

// ---------------------------------------------------------------------------------------------------------------------
// The effects, as painted

struct TestShimmer : public HtmlTextEffect {
	int calls = 0;
	bool process_glyph(const Ref<HtmlGlyphFx> &p_fx) override {
		calls++;
		p_fx->set_offset(Vector2((float)(double)p_fx->get_args()[0] * (float)p_fx->get_index(), 0));
		p_fx->set_visible(p_fx->get_index() != 1);
		p_fx->set_color(Color(1, 0, 0, 0.5f));
		return true;
	}
};

TEST_CASE("[HtmlUI][TextFx] -godot-text-effect gives each glyph its own state in the display list") {
	Dialog d("<p id='t' style='-godot-text-effect: transform(translateX(calc(char-index() * 2px)) scale(calc(1 + char-index() / 10)))'>abcd</p>");
	const Vector<GlyphFx> states = d.glyph_states();
	REQUIRE(states.size() == 4);
	for (int i = 0; i < 4; i++) {
		CHECK(states[i].dx == doctest::Approx(2.0f * i));
		CHECK(states[i].sx == doctest::Approx(1.0f + i / 10.0f));
	}
	// The same text without it has no state at all, which is the plain fast path.
	Dialog plain("<p id='t'>abcd</p>");
	CHECK(plain.glyph_states().size() == 0);
}

TEST_CASE("[HtmlUI][TextFx] a script effect, registered by name, runs on every glyph") {
	Dialog d("<p id='t'>abcd</p>");
	Ref<TestShimmer> shimmer;
	shimmer.instantiate();
	d.view->register_text_effect("shimmer", shimmer);
	d.el("t")->set_style("-godot-text-effect", "shimmer(3)");
	d.run(0.05);
	const Vector<GlyphFx> states = d.glyph_states();
	REQUIRE(states.size() == 4);
	CHECK(shimmer->calls >= 4);
	CHECK(states[2].dx == doctest::Approx(6.0f));
	CHECK_FALSE(states[1].visible);
	CHECK(states[0].tint.a == doctest::Approx(0.5f));
	CHECK(d.shown() == "a_cd");
	// Reduced motion skips an effect that moves.
	d.view->set_reduced_motion(HtmlView::MOTION_REDUCE);
	const int calls = shimmer->calls;
	d.run(0.05);
	CHECK(shimmer->calls == calls);
	CHECK(d.glyph_states().size() == 0);
}

TEST_CASE("[HtmlUI][TextFx] a frame of a 500 character typewriter or wave records one canvas item, not the page") {
	String text;
	while (text.length() < 500) {
		text += "The quick brown fox jumps over the lazy dog, again and again. ";
	}
	text = text.substr(0, 500);
	String rows;
	for (int i = 0; i < 40; i++) {
		rows += "<div style='margin:4px;padding:4px;border:1px solid #888;background:#eee'>row " + itos(i) + " some other content</div>";
	}
	for (const char *style : { "-godot-typewriter: 33ms", "-godot-text-effect: wave() rainbow()", "-godot-typewriter: 33ms; -godot-text-effect: shake()" }) {
		INFO(style);
		Dialog d("<p style='" + String(style) + "; margin:8px; width:460px'>" + text + "</p>" + rows, Size2(500, 900));
		d.run(0.2);
		int most = 0, laid = 0;
		for (int i = 0; i < 30; i++) {
			d.run(0.016, 0.016);
			most = MAX(most, (int)d.view->get_paint_stats()["created"]);
			laid += (bool)d.view->get_update_stats()["laid_out"] ? 1 : 0;
		}
		CHECK(most <= 3); // the run of ops the text is in, not the 40 rows
		CHECK(laid == 0);
	}
}

TEST_CASE("[HtmlUI][TextFx] a one-shot effect plays from its first glyph, and again from a restart") {
	Dialog d("<p id='t' style='-godot-text-effect: pop(0, 400ms, 60ms)'>Hello, world</p>");
	d.run(0.2);
	Vector<GlyphFx> states = d.glyph_states();
	REQUIRE(states.size() == 12);
	CHECK(states[0].sx > states[2].sx); // the first glyph is ahead
	CHECK(states[2].sx > states[3].sx);
	CHECK(states[11].sx == doctest::Approx(0.0f));
	d.run(2.0);
	CHECK(d.glyph_states().size() == 0); // settled: every glyph at rest, so nothing to draw specially
	CHECK(d.el("t")->typewriter_restart());
	d.run(0.2);
	states = d.glyph_states();
	REQUIRE(states.size() == 12);
	CHECK(states[0].sx > states[2].sx);
	CHECK(states[2].sx > states[3].sx);
	// The same inside a flex row, as the demo page has it.
	Dialog f("<div style='display:flex'><span style='width:100px'>x</span><span id='t' style='width:250px; -godot-text-effect: pop(0, 400ms, 60ms)'>Hello, world</span></div>");
	f.run(0.2);
	states = f.glyph_states(1);
	REQUIRE(states.size() == 12);
	CHECK(states[0].sx > states[2].sx);
	CHECK(states[2].sx > states[3].sx);
}

// ---------------------------------------------------------------------------------------------------------------------
// The leftovers of 292 (task 304): the accept action, nested typewriters, generated content, the shadow's colour, the cost of a script effect

struct Clicks : public Object {
	int count = 0;
	void on(const Ref<HtmlEvent> &) { count++; }
};

static Ref<InputEventAction> accept_event(const char *p_name, bool p_pressed) {
	Ref<InputEventAction> a;
	a.instantiate();
	a->set_action(p_name);
	a->set_pressed(p_pressed);
	return a;
}

// One press and release of an action, as the view sees them.
static void press(HtmlView *p_view, const char *p_name = "ui_accept") {
	p_view->gui_input(accept_event(p_name, true));
	p_view->gui_input(accept_event(p_name, false));
}

TEST_CASE("[SceneTree][HtmlUI][TextFx] the accept action answers a typewriter before anything else, and then is the button's again") {
	REQUIRE(InputMap::get_singleton());
	if (!InputMap::get_singleton()->has_action("ui_accept")) {
		return; // no default actions in this run
	}
	Dialog d("<p id='t' style='-godot-typewriter: 100ms'>One<godot-pause time='input'></godot-pause> two three</p><button id='b'>Next</button>");
	Clicks clicks;
	d.el("b")->add_event_listener("click", callable_mp(&clicks, &Clicks::on));
	d.el("b")->focus();
	d.run(0.35);
	CHECK(d.el("t")->is_typewriter_waiting()); // "One", then the wait
	// A wait takes the press as "go on", and only goes on: the focused button is not also pressed.
	press(d.view);
	CHECK_FALSE(d.el("t")->is_typewriter_waiting());
	CHECK(d.el("t")->is_typewriter_running());
	CHECK(clicks.count == 0);
	// Typing: the press shows the rest.
	d.run(0.15);
	CHECK(d.shown().contains("_"));
	press(d.view);
	d.run(0.02);
	CHECK(d.shown() == "One two threeNext");
	CHECK(clicks.count == 0);
	// Nothing is typing now: the same press is the button's.
	press(d.view);
	CHECK(clicks.count == 1);
	// A wait takes the press as "go on", and only goes on.
	CHECK(d.el("t")->typewriter_restart());
	d.run(1.0);
	CHECK(d.el("t")->is_typewriter_waiting());
	press(d.view);
	CHECK_FALSE(d.el("t")->is_typewriter_waiting());
	CHECK(d.el("t")->is_typewriter_running());
	CHECK(clicks.count == 1);
	d.run(1.5);
	CHECK(d.shown() == "One two threeNext");
	// A page that handles the action itself keeps it.
	CHECK(d.el("t")->typewriter_restart());
	d.run(0.15);
	d.view->set_typewriter_accept(false);
	press(d.view);
	CHECK(d.el("t")->is_typewriter_running());
	CHECK(clicks.count == 2);
	d.view->set_typewriter_accept(true);
}

TEST_CASE("[SceneTree][HtmlUI][TextFx] a project's own ui_html_typewriter_accept replaces ui_accept for typewriters") {
	REQUIRE(InputMap::get_singleton());
	if (!InputMap::get_singleton()->has_action("ui_accept")) {
		return;
	}
	InputMap::get_singleton()->add_action("ui_html_typewriter_accept");
	Dialog d("<p id='t' style='-godot-typewriter: 100ms'>A line of dialogue</p><button id='b'>Next</button>");
	Clicks clicks;
	d.el("b")->add_event_listener("click", callable_mp(&clicks, &Clicks::on));
	d.el("b")->focus();
	d.run(0.25);
	press(d.view); // ui_accept is the button's now
	CHECK(clicks.count == 1);
	CHECK(d.el("t")->is_typewriter_running());
	press(d.view, "ui_html_typewriter_accept");
	d.run(0.02);
	CHECK_FALSE(d.el("t")->is_typewriter_running());
	CHECK(d.shown() == "A line of dialogueNext");
	CHECK(clicks.count == 1);
	InputMap::get_singleton()->erase_action("ui_html_typewriter_accept");
}

TEST_CASE("[HtmlUI][TextFx] a typewriter nested in another types its own text, at its own pace, when the outer one gets to it") {
	Dialog d("<p id='o' style='-godot-typewriter: 100ms'>Hi <span id='i' style='-godot-typewriter: 300ms'>slow</span> end</p>");
	d.listen("o");
	d.listen("i");
	d.run(0.25);
	CHECK(d.shown() == "Hi ________"); // the inner one has not begun: the outer one is not there yet
	d.run(0.45); // 0.7: the outer one got to it at 0.3: its s at 0.3 and its l at 0.6
	CHECK(d.shown() == "Hi sl______");
	CHECK(d.el("o")->get_typewriter_revealed() == 3); // the outer one waits where it is
	CHECK(d.el("o")->is_typewriter_running());
	CHECK(d.el("i")->get_typewriter_revealed() == 2);
	d.run(0.6); // 1.3: its o at 0.9 and w at 1.2, and the outer one is on " end"
	CHECK(d.shown().begins_with("Hi slow"));
	CHECK(d.shown().contains("_"));
	d.run(1.0);
	CHECK(d.shown() == "Hi slow end");
	CHECK_FALSE(d.el("o")->is_typewriter_running());
	CHECK(d.el("o")->get_typewriter_revealed() == 11);
	// Each typed its own graphemes: 3 and 4 and 4 events, the inner one's ends bubble to the outer element.
	CHECK(d.log.count("typewriterend") == 3); // the inner one's on its own element and on the outer one's, then the outer one's
}

TEST_CASE("[HtmlUI][TextFx] accept finishes the nested typewriter that is typing, then the outer one; skip finishes both") {
	{
		Dialog d("<p id='o' style='-godot-typewriter: 100ms'>Hi <span id='i' style='-godot-typewriter: 300ms'>slow</span> end</p>");
		d.run(0.5);
		CHECK(d.shown() == "Hi s_______");
		CHECK(d.view->advance_typewriters()); // the inner one's
		d.run(0.02);
		CHECK(d.shown().begins_with("Hi slow"));
		CHECK_FALSE(d.el("i")->is_typewriter_running());
		CHECK(d.el("o")->is_typewriter_running()); // the rest of the line is still to type
		CHECK(d.view->advance_typewriters()); // the outer one's
		d.run(0.02);
		CHECK(d.shown() == "Hi slow end");
		CHECK_FALSE(d.view->advance_typewriters());
	}
	{
		Dialog d("<p id='o' style='-godot-typewriter: 100ms'>Hi <span id='i' style='-godot-typewriter: 300ms'>slow</span> end</p>");
		d.run(0.15);
		CHECK(d.view->advance_typewriters()); // before the inner one begins: the whole line
		d.run(0.02);
		CHECK(d.shown() == "Hi slow end");
		CHECK_FALSE(d.el("i")->is_typewriter_running());
	}
	{
		Dialog d("<p id='o' style='-godot-typewriter: 100ms'>Hi <span id='i' style='-godot-typewriter: 300ms'>slow</span> end</p>");
		d.run(0.5);
		CHECK(d.el("o")->typewriter_skip());
		d.run(0.02);
		CHECK(d.shown() == "Hi slow end");
		CHECK_FALSE(d.el("i")->is_typewriter_running());
	}
}

TEST_CASE("[HtmlUI][TextFx] a wait inside a nested typewriter holds the outer one too, and typewriter_continue goes on") {
	Dialog d("<p id='o' style='-godot-typewriter: 100ms'>Hi <span id='i' style='-godot-typewriter: 100ms'>ab<godot-pause time='input'></godot-pause>cd</span> end</p>");
	d.run(1.0);
	CHECK(d.shown() == "Hi ab______");
	CHECK(d.el("i")->is_typewriter_waiting());
	CHECK(d.el("o")->is_typewriter_running());
	CHECK(d.el("o")->typewriter_continue()); // the one waiting is the inner one
	d.run(2.0);
	CHECK(d.shown() == "Hi abcd end");
}

TEST_CASE("[HtmlUI][TextFx] nested typewriters, three deep, and the same page in vertical writing") {
	Dialog d("<p id='a' style='-godot-typewriter: 100ms'>1<span id='b' style='-godot-typewriter: 200ms'>2<span id='c' style='-godot-typewriter: 300ms'>3x</span>4</span>5</p>");
	d.run(0.15); // "1" at 0, the outer one is at b at 0.1, and b's 2 is the first of its own time
	CHECK(d.shown() == "12____");
	d.run(0.3); // 0.45: b is at c from 0.2 of its time, and c's 3 is the first of its own
	CHECK(d.shown() == "123___");
	d.run(3.0);
	CHECK(d.shown() == "123x45");
	Dialog v("<p id='a' style='writing-mode: vertical-rl; -godot-typewriter: 100ms'>ab<span id='b' style='-godot-typewriter: 300ms'>cd</span>ef</p>", Size2(200, 300));
	v.run(0.15);
	CHECK(v.shown() == "ab____");
	v.run(0.2); // 0.35: the nested one began at 0.2
	CHECK(v.shown() == "abc___");
	v.run(2.0);
	CHECK(v.shown() == "abcdef");
}

TEST_CASE("[HtmlUI][TextFx] generated content in a typewriter is typed in its place, and blips for its element") {
	Dialog d("<style>#t::before{content:'> '} #t::after{content:' <'} #t b::before{content:'['}</style><p id='t' style='-godot-typewriter: 100ms; -godot-sound-type: blip'>H<b>i</b></p>");
	d.listen("t");
	CHECK(d.el("t")->get_typewriter_count() == 7); // "> H[i <"
	d.run(0.05);
	CHECK(d.shown() == ">______"); // (the space after the > is not drawn either)
	CHECK(d.sounds.pitches.size() == 1);
	d.run(0.3); // 0.35: > at 0, the space at 0.1, H at 0.2, [ at 0.3
	CHECK(d.shown() == "> H[___");
	d.run(3.0);
	CHECK(d.shown() == "> H[i <");
	CHECK(d.log.joined_keys("typewriterchar") == "> H[i <");
	// Reduced motion shows it whole; skipping does too.
	Dialog s("<style>#t::before{content:'> '}</style><p id='t' style='-godot-typewriter: 100ms'>Hi</p>");
	s.run(0.15);
	CHECK(s.shown() == "> __");
	CHECK(s.el("t")->typewriter_skip());
	s.run(0.02);
	CHECK(s.shown() == "> Hi");
}

TEST_CASE("[HtmlUI][TextFx] generated content counts in the typewriter's word unit") {
	Dialog d("<style>#t::before{content:'One two '}</style><p id='t' style='-godot-typewriter: 100ms word'>three</p>");
	d.run(0.05);
	CHECK(d.shown() == "One _________");
	d.run(0.1);
	CHECK(d.shown() == "One two _____");
	d.run(0.5);
	CHECK(d.shown() == "One two three");
}

// ---------------------------------------------------------------------------------------------------------------------
// The leftovers of 304 (task 351)

TEST_CASE("[HtmlUI][TextFx] an effect in the text of a typewriter runs from the moment its first glyph is revealed") {
	// "ab" appear at 0 and 0.1, the span's "c" at 0.2. pop() lasts 400 ms a glyph and overshoots its size on the way: at 0.45 the effect is
	// 0.25 s old (the first glyph is at 1.1 times its size), where a clock that began with the page would have finished it (1.0).
	Dialog d("<p id='o' style='-godot-typewriter: 100ms'>ab<span id='e' style='-godot-text-effect: pop(0, 400ms, 60ms)'>cdef</span></p>");
	d.run(0.45);
	Vector<GlyphFx> states = d.glyph_states(1);
	REQUIRE(states.size() == 4);
	CHECK(states[0].sx > 1.05f);
	d.run(3.0);
	CHECK(d.shown() == "abcdef");
	CHECK(d.glyph_states(1).size() == 0); // settled
	// A restart plays it again, from the reveal.
	CHECK(d.el("o")->typewriter_restart());
	d.run(0.15);
	CHECK(d.shown() == "ab____");
	d.run(0.3); // 0.45
	states = d.glyph_states(1);
	REQUIRE(states.size() == 4);
	CHECK(states[0].sx > 1.05f);
	// Skipping puts the effect at its end, as the typewriter's own text has appeared long ago.
	CHECK(d.el("o")->typewriter_restart());
	d.run(0.05);
	CHECK(d.el("o")->typewriter_skip());
	d.run(0.05);
	CHECK(d.shown() == "abcdef");
	CHECK(d.glyph_states(1).size() == 0);
}

TEST_CASE("[HtmlUI][TextFx] -godot-typewriter on a ::before or ::after types that generated text") {
	{
		Dialog d("<style>#t::before{content:'> '; -godot-typewriter: 100ms}</style><p id='t'>Hi</p>");
		d.listen("t");
		CHECK(d.el("t")->get_typewriter_count() == 0); // (the element itself has no typewriter)
		d.run(0.05);
		CHECK(d.shown() == ">_Hi"); // the text of the element is not typed, the generated text is
		d.run(0.3);
		CHECK(d.shown() == "> Hi");
		CHECK(d.log.count("typewriterstart") == 1); // the events go to the element
		CHECK(d.log.count("typewriterend") == 1);
		CHECK(d.log.joined_keys("typewriterchar") == "> ");
	}
	{
		// In a typewriter: its own pace, when the outer one gets to it.
		Dialog d("<style>#o::after{content:' there'; -godot-typewriter: 200ms}</style><p id='o' style='-godot-typewriter: 100ms'>Hi</p>");
		d.run(0.15);
		CHECK(d.shown() == "Hi______");
		d.run(0.3); // 0.45: the pseudo-element began at 0.2, its space at 0.2 and its t at 0.4
		CHECK(d.shown() == "Hi t____");
		d.run(3.0);
		CHECK(d.shown() == "Hi there");
		CHECK_FALSE(d.view->advance_typewriters());
	}
	{
		// Accept finishes the one that is typing.
		Dialog d("<style>#t::after{content:' there'; -godot-typewriter: 200ms}</style><p id='t'>Hi</p>");
		d.run(0.3);
		CHECK(d.shown() == "Hi t____");
		CHECK(d.view->advance_typewriters());
		d.run(0.05);
		CHECK(d.shown() == "Hi there");
	}
}

TEST_CASE("[HtmlUI][TextFx] a wait at the first grapheme of a nested typewriter is the nested one's") {
	Dialog d("<p id='o' style='-godot-typewriter: 100ms'>Hi <span id='i' style='-godot-typewriter: 100ms'><godot-pause time='input'></godot-pause>ab</span> end</p>");
	d.run(1.0);
	CHECK(d.shown() == "Hi ______");
	CHECK(d.el("i")->is_typewriter_waiting());
	CHECK_FALSE(d.el("o")->is_typewriter_waiting());
	CHECK(d.el("o")->typewriter_continue()); // the one waiting is the inner one
	d.run(2.0);
	CHECK(d.shown() == "Hi ab end");
	// A pause after the nested one, in the outer one's text, is still the outer one's.
	Dialog e("<p id='o' style='-godot-typewriter: 100ms'>Hi <span id='i' style='-godot-typewriter: 100ms'>ab</span><godot-pause time='input'></godot-pause> end</p>");
	e.run(2.0);
	CHECK(e.shown() == "Hi ab____");
	CHECK(e.el("o")->is_typewriter_waiting());
	CHECK_FALSE(e.el("i")->is_typewriter_waiting());
}

// The box of the text node with this text.
static const Box *text_box(HtmlView *p_view, const String &p_text) {
	const LayoutTree &tree = p_view->get_layout_tree();
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		if (tree.boxes[i].type == BOX_TEXT && tree.boxes[i].text == p_text) {
			return &tree.boxes[i];
		}
	}
	return nullptr;
}

TEST_CASE("[HtmlUI][TextFx] a text-shadow with no colour of its own (or currentcolor) is marked as following the text's colour") {
	Dialog d("<p style='text-shadow: 2px 2px'>plain</p><p style='text-shadow: 2px 2px currentcolor'>keyword</p><p style='text-shadow: 2px 2px #000'>black</p>"
			 "<p style='color:red; text-shadow: 2px 2px, -2px 0 blue'>two</p>");
	const Box *plain = text_box(d.view, "plain");
	const Box *keyword = text_box(d.view, "keyword");
	const Box *black = text_box(d.view, "black");
	const Box *two = text_box(d.view, "two");
	REQUIRE((plain && keyword && black && two));
	CHECK(plain->style->inherited_text().text_shadow[0].current_color);
	CHECK(keyword->style->inherited_text().text_shadow[0].current_color);
	CHECK_FALSE(black->style->inherited_text().text_shadow[0].current_color);
	REQUIRE(two->style->inherited_text().text_shadow.size() == 2);
	CHECK(two->style->inherited_text().text_shadow[0].current_color);
	CHECK_FALSE(two->style->inherited_text().text_shadow[1].current_color);
}

} // namespace TestHtmlUITextFx
