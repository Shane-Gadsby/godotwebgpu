/**************************************************************************/
/*  test_html_ui_subtree_scans.h                                          */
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

#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_paint_chunks.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 712 (DL-11, second half, and DL-17). The scans of the boxes below an element (does it fade as a group, how far does its picture reach, is there a
// backdrop-filter in it) are kept with its chunk, and an element that collects its positioned boxes does not walk into the clips it holds that
// cannot give it one. The counts: walks made (PaintCache::subtree_scans), answers taken from what was kept (scan_hits), boxes looked at, and the boxes
// visited to find positioned boxes (collect_visits). The old way is PaintCache::test_no_scan_cache and test_old_collect, in the same process, and
// every step equals a build with no paint cache (which keeps nothing). PaintCache::test_check_scans works every kept answer out again and counts the
// ones that differ (scan_mismatches), which must stay 0; test_no_scan_drop shows that the tests see a stale answer.
namespace TestHtmlUISubtreeScans {

using namespace TestHtmlUIPaintChunks;

struct ScanSwitches {
	bool no_cache;
	ScanSwitches(bool p_no_cache, bool p_check) {
		no_cache = p_no_cache;
		PaintCache::test_no_scan_cache = p_no_cache;
		PaintCache::test_check_scans = p_check;
		PaintCache::test_no_scan_drop = false;
		PaintCache::scan_mismatches = 0;
	}
	~ScanSwitches() {
		PaintCache::test_no_scan_cache = false;
		PaintCache::test_check_scans = false;
		PaintCache::test_no_scan_drop = false;
		PaintCache::test_old_collect = false;
	}
};

// Cells that overlap each other (so a fade of the panel is a group), a rounded clip and an element with a filter and a fade, beside a backdrop-filter
// (without which the page asks no backdrop question).
static String scan_page(int p_cells) {
	String html = "<style>body{margin:0;font:12px sans-serif}#a{position:relative;width:300px;padding:4px;background:#223;opacity:.6}"
				  ".k{height:16px;margin:2px;background:#468;display:flex;gap:4px}.k b{width:40px;background:#864}.k i{width:20px;background:#486}"
				  "#ov{position:absolute;left:20px;top:5px;width:60px;height:20px;background:#a63}"
				  "#r{width:300px;height:80px;overflow:hidden;border-radius:12px;background:#312}"
				  "#f{width:200px;padding:3px;background:#132;filter:blur(1px);opacity:.7}"
				  "#bd{position:absolute;right:0;top:300px;width:30px;height:30px;backdrop-filter:blur(2px)}</style>"
				  "<div id='a'><span id='ov'>over</span>";
	for (int i = 0; i < p_cells; i++) {
		html += vformat("<div class='k' id='k%d'><b></b><i></i><span id='t%d'>cell %d</span></div>", i, i, i);
	}
	html += "</div><div id='r'>";
	for (int i = 0; i < 6; i++) {
		html += vformat("<div class='k' id='rk%d'>row %d</div>", i, i);
	}
	html += "</div><div id='f'>";
	for (int i = 0; i < 4; i++) {
		html += vformat("<div class='k' id='fk%d'>filtered %d</div>", i, i);
	}
	return html + "</div><div id='bd'></div>";
}

struct ScanCounts {
	uint32_t scans = 0;
	uint32_t hits = 0;
	uint32_t visits = 0;
	int ops = 0;
	int chunks = 0;
};

// Steps of the element's own animation: its opacity, and what repaints its box (a colour) beside it, which asks the scans again.
static ScanCounts run_animation(bool p_old, int p_steps) {
	ScanSwitches sw(p_old, false);
	LayerStepper s(scan_page(30), Size2(420, 700), false);
	PaintCache::scan_mismatches = 0;
	ScanCounts c;
	PaintCache::subtree_scans = 0;
	PaintCache::scan_hits = 0;
	PaintCache::scan_box_visits = 0;
	for (int i = 1; i <= p_steps; i++) {
		s.step(vformat("fade %d old=%d", i, (int)p_old), [&](HtmlView *v) {
			v->get_element_by_id("a")->set_style("opacity", vformat("0.%d", 3 + (i % 6)));
			v->get_element_by_id("f")->set_style("opacity", vformat("0.%d", 3 + ((i + 2) % 6)));
			v->get_element_by_id("r")->set_style("background", i % 2 ? "#521" : "#312");
		});
		CHECK_FALSE_MESSAGE(s.pc().full_rebuild, vformat("fade %d old=%d", i, (int)p_old));
		c.ops += (int)s.pc().ops_rebuilt;
		c.chunks += (int)s.pc().chunks_rebuilt;
	}
	c.scans = PaintCache::subtree_scans;
	c.hits = PaintCache::scan_hits;
	c.visits = PaintCache::scan_box_visits;
	return c;
}

TEST_CASE("[HtmlUI][Paint][Scans] the scans of an element's subtree are not made again for every frame of its own animation") {
	const int steps = 12;
	const ScanCounts old_way = run_animation(true, steps);
	const ScanCounts now = run_animation(false, steps);
	MESSAGE("12 frames of a fade, a second fade and a recoloured rounded clip, walks / boxes looked at / answers kept / ops rebuilt / chunks rebuilt: old ", old_way.scans,
			" / ", old_way.visits, " / ", old_way.hits, " / ", old_way.ops, " / ", old_way.chunks, ", now ", now.scans, " / ", now.visits, " / ", now.hits, " / ", now.ops, " / ", now.chunks);
	// The old way asks three questions of each element every frame (opacity, ink bounds of the filter, backdrop of the rounded clip).
	CHECK_MESSAGE(old_way.scans >= (uint32_t)steps * 3, "the old way walks for each of them every frame: ", old_way.scans);
	CHECK_MESSAGE(old_way.hits == 0, "the old way keeps nothing: ", old_way.hits);
	CHECK_MESSAGE(now.scans == 0, "walks made by the frames of the animation: ", now.scans);
	CHECK_MESSAGE(now.hits >= (uint32_t)steps * 3, "answers taken from what was kept: ", now.hits);
	// The same ops are recorded: only the questions are not asked again.
	CHECK_MESSAGE(now.ops == old_way.ops, "ops rebuilt now ", now.ops, " and before ", old_way.ops);
}

TEST_CASE("[HtmlUI][Paint][Scans] what is kept is dropped when a box below it changes, and a change of the box's own paint keeps it") {
	ScanSwitches sw(false, false); // (a check that works the answers out again would count its own walks)
	LayerStepper s(scan_page(30), Size2(420, 700), false);
	PaintCache::scan_mismatches = 0;
	// A cell's colour: below #a, so #a asks again (once), and then keeps the answer.
	PaintCache::subtree_scans = 0;
	s.step("a cell below the fade", [&](HtmlView *v) {
		v->get_element_by_id("k3")->set_style("background", "#a33");
		v->get_element_by_id("a")->set_style("opacity", "0.5");
	});
	const uint32_t after_cell = PaintCache::subtree_scans;
	MESSAGE("a cell changed below a faded panel: ", after_cell, " walks");
	CHECK_MESSAGE(after_cell >= 1, "the answer kept for the panel was dropped by a change below it");
	PaintCache::subtree_scans = 0;
	for (int i = 0; i < 4; i++) {
		s.step(vformat("fade again %d", i), [&](HtmlView *v) { v->get_element_by_id("a")->set_style("opacity", vformat("0.%d", 4 + i)); });
	}
	CHECK_MESSAGE(PaintCache::subtree_scans == 0, "walks after that, with only the panel's own opacity changing: ", PaintCache::subtree_scans);
	PaintCache::test_check_scans = true;
	// A cell that now has nothing over it and one that does: the group is not needed, then it is.
	s.step("a cell is hidden", [&](HtmlView *v) { v->get_element_by_id("ov")->set_style("display", "none"); });
	s.step("the fade", [&](HtmlView *v) { v->get_element_by_id("a")->set_style("opacity", "0.35"); });
	s.step("the overlap is back", [&](HtmlView *v) { v->get_element_by_id("ov")->set_style("display", "block"); });
	s.step("the fade again", [&](HtmlView *v) { v->get_element_by_id("a")->set_style("opacity", "0.55"); });
	// A text below it: its visibility comes from the panel.
	s.step("visibility of the panel", [&](HtmlView *v) { v->get_element_by_id("a")->set_style("visibility", "hidden"); });
	s.step("visibility back", [&](HtmlView *v) { v->get_element_by_id("a")->set_style("visibility", "visible"); });
	// A perspective on the panel moves what its children are drawn at.
	s.step("perspective", [&](HtmlView *v) { v->get_element_by_id("a")->set_style("perspective", "300px"); });
	s.step("a child rotated", [&](HtmlView *v) { v->get_element_by_id("k2")->set_style("transform", "rotateY(30deg)"); });
	s.step("no perspective", [&](HtmlView *v) { v->get_element_by_id("a")->set_style("perspective", "none"); });
	s.step("child back", [&](HtmlView *v) { v->get_element_by_id("k2")->set_style("transform", "none"); });
	// Boxes taken away and added.
	s.step("cells replaced", [&](HtmlView *v) { v->get_element_by_id("r")->set_inner_html("<div class='k' style='height:90px'>one</div><div class='k'>two</div>"); });
	s.step("rounded clip recoloured", [&](HtmlView *v) { v->get_element_by_id("r")->set_style("background", "#161"); });
	s.step("a backdrop in the clip", [&](HtmlView *v) { v->get_element_by_id("r")->set_inner_html("<div class='k' id='bk' style='backdrop-filter:blur(3px)'>glass</div>"); });
	s.step("recoloured again", [&](HtmlView *v) { v->get_element_by_id("r")->set_style("background", "#611"); });
	CHECK_MESSAGE(PaintCache::scan_mismatches == 0, "a kept answer was not what a walk gives: ", PaintCache::scan_mismatches);
}

// A page of nested panels with fades, a rounded clip, a filter and a backdrop, edited at random (seeded). Each step equals a build with no cache, and the
// kept answers are worked out again at every use.
static String scan_fuzz_page() {
	String html = "<style>body{margin:0;font:12px sans-serif}.p{position:relative;width:360px;padding:4px;margin:4px;background:#223}.k{height:16px;margin:2px;background:#468;display:flex;gap:4px}"
				  ".k b{width:30px;background:#864}.k i{width:20px;background:#486}.rc{overflow:hidden;border-radius:10px}#bd0{position:absolute;right:0;top:600px;width:30px;height:30px;backdrop-filter:blur(2px)}</style>";
	for (int p = 0; p < 6; p++) {
		const char *extra[] = { "opacity:.6", "opacity:.7;border-radius:8px;overflow:hidden", "filter:blur(1px);opacity:.8", "opacity:.5", "overflow:hidden;border-radius:6px", "opacity:.9;transform:translate(2px,1px)" };
		html += vformat("<div class='p' id='p%d' style='%s'>", p, extra[p]);
		for (int i = 0; i < 5; i++) {
			html += vformat("<div class='k' id='k%d_%d'><b id='b%d_%d'></b><i></i><span id='t%d_%d'>cell %d</span>", p, i, p, i, p, i, i);
			if (i == 2) {
				html += vformat("<div class='p' id='n%d' style='width:100px;opacity:.7;margin:0'><div class='k' id='nk%d'>nested</div></div>", p, p);
			}
			html += "</div>";
		}
		html += "</div>";
	}
	return html + "<div id='bd0'></div>";
}

static void run_scan_fuzz(bool p_stale, int &r_mismatches, int &r_failed_steps) {
	struct Edit {
		const char *prop;
		const char *values[4];
	};
	static const Edit edits[] = {
		{ "background", { "#a33", "#234", "rgba(40,200,40,0.5)", "transparent" } },
		{ "opacity", { "0.5", "1", "0.8", "0.3" } },
		{ "visibility", { "hidden", "visible", "visible", "hidden" } },
		{ "display", { "none", "block", "flex", "block" } },
		{ "width", { "30px", "200px", "360px", "100px" } },
		{ "height", { "30px", "16px", "40px", "8px" } },
		{ "border", { "3px solid #fa0", "none", "1px solid #0f0", "none" } },
		{ "box-shadow", { "4px 4px 8px #000", "none", "0 0 12px #f0f", "none" } },
		{ "outline", { "2px solid #0f0", "none", "6px dotted #f0f", "none" } },
		{ "transform", { "translate(3px, 0px)", "none", "scale(1.1)", "rotate(4deg)" } },
		{ "perspective", { "200px", "none", "500px", "none" } },
		{ "overflow", { "hidden", "visible", "visible", "hidden" } },
		{ "border-radius", { "12px", "0px", "5px", "0px" } },
		{ "filter", { "blur(2px)", "none", "drop-shadow(2px 2px 2px #000)", "none" } },
		{ "backdrop-filter", { "blur(3px)", "none", "none", "blur(1px)" } },
		{ "position", { "absolute", "relative", "static", "relative" } },
		{ "mix-blend-mode", { "multiply", "normal", "normal", "screen" } },
		{ "isolation", { "isolate", "auto", "auto", "isolate" } },
		{ "margin-left", { "20px", "0px", "-8px", "2px" } },
	};
	ScanSwitches sw(false, true);
	PaintCache::test_no_scan_drop = p_stale;
	LayerStepper s(scan_fuzz_page(), Size2(420, 900), false, false);
	PaintCache::scan_mismatches = 0;
	uint32_t seed = 20261224u;
	auto rnd = [&](uint32_t p_n) {
		seed = seed * 1664525u + 1013904223u;
		return (seed >> 8) % p_n;
	};
	r_failed_steps = 0;
	for (int step = 0; step < 260; step++) {
		const uint32_t kind = rnd(10);
		String label;
		std::function<void(HtmlView *)> edit;
		const int p = rnd(6);
		const int i = rnd(5);
		if (kind == 0) {
			const String text = vformat("edited at %d", step);
			label = vformat("step %d text of t%d_%d", step, p, i);
			edit = [p, i, text](HtmlView *v) {
				Ref<HtmlElement> t = v->get_element_by_id(vformat("t%d_%d", p, i));
				if (t.is_valid()) {
					t->set_text_content(text);
				}
			};
		} else if (kind == 1) {
			label = vformat("step %d cells of p%d replaced", step, p);
			const int n = 1 + rnd(5);
			edit = [p, n](HtmlView *v) {
				String html;
				for (int k = 0; k < n; k++) {
					html += vformat("<div class='k' id='k%d_%d'><b id='b%d_%d'></b><span id='t%d_%d'>new %d</span></div>", p, k, p, k, p, k, k);
				}
				Ref<HtmlElement> t = v->get_element_by_id(vformat("p%d", p));
				if (t.is_valid()) {
					t->set_inner_html(html);
				}
			};
		} else {
			const Edit &e = edits[rnd(sizeof(edits) / sizeof(edits[0]))];
			const String value = e.values[rnd(4)];
			String id;
			switch (rnd(6)) {
				case 0:
				case 1:
					id = vformat("p%d", p);
					break;
				case 2:
					id = vformat("k%d_%d", p, i);
					break;
				case 3:
					id = vformat("b%d_%d", p, i);
					break;
				case 4:
					id = vformat("n%d", p);
					break;
				default:
					id = vformat("nk%d", p);
					break;
			}
			label = vformat("step %d %s: %s = %s", step, id, e.prop, value);
			const String prop = e.prop;
			edit = [id, prop, value](HtmlView *v) {
				Ref<HtmlElement> target = v->get_element_by_id(id);
				if (target.is_valid()) {
					target->set_style(prop, value);
				}
			};
		}
		edit(s.inc);
		edit(s.fresh);
		s.inc->process_frame_for_test(0.016);
		s.fresh->process_frame_for_test(0.016);
		if (!p_stale) {
			check_equiv(s.inc, s.fresh, label);
		} else {
			String diff;
			if (!compare_display_lists(s.inc->get_display_list(), s.fresh->get_display_list(), diff)) {
				r_failed_steps++;
			}
		}
	}
	r_mismatches = (int)PaintCache::scan_mismatches;
}

TEST_CASE("[HtmlUI][Paint][Scans] random edits of nested fades, clips, filters and backdrops: every kept answer is what a walk gives, and the list equals a fresh build") {
	int mismatches = 0;
	int failed = 0;
	run_scan_fuzz(false, mismatches, failed);
	MESSAGE("260 random edits: ", mismatches, " kept answers differ from a walk");
	CHECK_MESSAGE(mismatches == 0, "kept answers that differ from a walk: ", mismatches);
}

TEST_CASE("[HtmlUI][Paint][Scans] the checks see a stale answer when nothing drops what is kept") {
	int mismatches = 0;
	int failed = 0;
	run_scan_fuzz(true, mismatches, failed);
	MESSAGE("with the drops off: ", mismatches, " kept answers differ from a walk, ", failed, " steps differ from a fresh build");
	CHECK_MESSAGE(mismatches > 0, "no kept answer went stale with the drops off, so the check above cannot fail");
}

// DL-17: three nested clips, with boxes in the innermost. p_abs: 0 no absolute box, 1 one inside the innermost clip (it may escape), 2 one outside the clips.
static String clips_page(int p_abs) {
	String html = "<style>body{margin:0;font:12px sans-serif}.c{overflow:hidden;padding:4px;background:#223;margin:2px}.cell{height:14px;margin:1px;background:#468}"
				  ".rel{position:relative;background:#864}#esc{position:absolute;left:5px;top:5px;width:30px;height:12px;background:#fa0}</style>"
				  "<div class='c' id='c1'>";
	for (int i = 0; i < 4; i++) {
		html += vformat("<div class='cell rel' id='o%d'>outer %d</div>", i, i);
	}
	html += "<div class='c' id='c2'>";
	for (int i = 0; i < 4; i++) {
		html += vformat("<div class='cell rel' id='m%d'>middle %d</div>", i, i);
	}
	html += "<div class='c' id='c3' style='position:relative'>";
	for (int i = 0; i < 40; i++) {
		html += vformat("<div class='cell%s' id='i%d'><span>inner %d</span></div>", i % 5 == 0 ? " rel" : "", i, i);
	}
	if (p_abs == 1) {
		html += "<div id='esc'>out</div>";
	}
	html += "</div></div></div><div style='opacity:.8;position:relative'>after</div>";
	if (p_abs == 2) {
		html += "<div id='esc'>out</div>";
	}
	return html;
}

TEST_CASE("[HtmlUI][Paint][Scans] an owner does not walk the clips below it twice when nothing in them can be taken by it") {
	for (int abs = 0; abs < 3; abs++) {
		uint32_t visits[2] = { 0, 0 };
		HtmlView *views[2] = { nullptr, nullptr };
		for (int old = 1; old >= 0; old--) {
			PaintCache::test_old_collect = old == 1;
			PaintCache::collect_visits = 0;
			views[old] = make_fx_view(clips_page(abs), true, Size2(400, 500));
			visits[old] = PaintCache::collect_visits;
		}
		PaintCache::test_old_collect = false;
		MESSAGE("three nested clips, ", String(abs == 0 ? "no absolute box" : (abs == 1 ? "an absolute box inside the innermost" : "an absolute box outside them")), ": boxes visited by the walks that find positioned boxes: old ", visits[1], ", now ", visits[0]);
		check_equiv(views[0], views[1], vformat("nested clips abs=%d", abs));
		if (abs != 1) {
			CHECK_MESSAGE(visits[0] * 3 <= visits[1] * 2, "visits now ", visits[0], ", before ", visits[1]);
		} else {
			CHECK_MESSAGE(visits[0] <= visits[1], "visits now ", visits[0], ", before ", visits[1]);
		}
		// An edit in the innermost clip still equals a fresh build, and so does one that takes the absolute box out of it.
		for (int old = 0; old < 2; old++) {
			views[old]->get_element_by_id("i7")->set_style("background", "#a33");
			views[old]->get_element_by_id("c2")->set_style("overflow", "visible");
			views[old]->update_now();
		}
		check_equiv(views[0], views[1], vformat("nested clips edited abs=%d", abs));
		memdelete(views[0]);
		memdelete(views[1]);
	}
}

// The build queue's bench (a doctest case that does nothing unless HTML_UI_BENCH_712 is set to "old" or "new"; "old" turns the two rules off in the same
// binary). It prints one line, BENCH712 {...}, microseconds a frame (the median of several).
static String big_scan_page(int p_cells) {
	String html = "<style>body{margin:0;font:12px sans-serif}.p{position:relative;width:600px;padding:4px;background:#223}.k{height:10px;margin:1px;background:#468;display:flex}"
				  ".k b{width:30px;background:#864}#ov{position:absolute;left:20px;top:5px;width:60px;height:20px;background:#a63}"
				  "#r{width:600px;overflow:hidden;border-radius:12px;background:#312;height:400px}#bd{position:absolute;right:0;top:0;width:30px;height:30px;backdrop-filter:blur(2px)}</style>"
				  "<div id='bd'></div><div class='p' id='a' style='opacity:.6'><span id='ov'>over</span>";
	for (int i = 0; i < p_cells; i++) {
		html += "<div class='k'><b></b><span>c</span></div>";
	}
	html += "</div><div class='p' id='f' style='filter:blur(1px);opacity:.7'>";
	for (int i = 0; i < p_cells; i++) {
		html += "<div class='k'><b></b><span>c</span></div>";
	}
	html += "</div><div id='r'>";
	for (int i = 0; i < p_cells; i++) {
		html += "<div class='k'><b></b><span>c</span></div>";
	}
	return html + "</div>";
}

static double median_us(Vector<double> &p_values) {
	p_values.sort();
	return p_values[p_values.size() / 2];
}

static double time_frames(HtmlView *p_view, const std::function<void(HtmlView *, int)> &p_edit, int p_rounds) {
	Vector<double> times;
	for (int round = 0; round < p_rounds + 3; round++) {
		p_edit(p_view, round);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		p_view->process_frame_for_test(0.016);
		if (round >= 3) {
			times.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
		}
	}
	return median_us(times);
}

TEST_CASE("[HtmlUI][Bench712] frames of a fade, a filtered fade and a recoloured rounded clip, and the first build of nested clips") {
	const String mode = OS::get_singleton()->get_environment("HTML_UI_BENCH_712");
	if (mode.is_empty()) {
		return;
	}
	const bool old = mode == "old";
	PaintCache::test_no_scan_cache = old;
	PaintCache::test_old_collect = old;
	const int rounds = 40;
	HtmlView *view = make_fx_view(big_scan_page(1200), true, Size2(700, 900));
	const double fade = time_frames(view, [](HtmlView *v, int i) { v->get_element_by_id("a")->set_style("opacity", vformat("0.%d", 3 + (i % 6))); }, rounds);
	const double filter = time_frames(view, [](HtmlView *v, int i) { v->get_element_by_id("f")->set_style("opacity", vformat("0.%d", 3 + (i % 6))); }, rounds);
	const double clip = time_frames(view, [](HtmlView *v, int i) { v->get_element_by_id("r")->set_style("background", i % 2 ? "#521" : "#312"); }, rounds);
	memdelete(view);
	Vector<double> loads;
	for (int i = 0; i < 9; i++) {
		const String page = clips_page(2) + big_scan_page(200);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		HtmlView *v = make_fx_view(page, true, Size2(700, 900));
		loads.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
		memdelete(v);
	}
	const double load = median_us(loads);
	PaintCache::test_no_scan_cache = false;
	PaintCache::test_old_collect = false;
	print_line(vformat("BENCH712 {\"fade\":{\"p50\":%d},\"filter\":{\"p50\":%d},\"clip\":{\"p50\":%d},\"load\":{\"p50\":%d}}", (int64_t)fade, (int64_t)filter, (int64_t)clip, (int64_t)load));
	CHECK(fade >= 0);
}

} // namespace TestHtmlUISubtreeScans
