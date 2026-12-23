/**************************************************************************/
/*  test_html_ui_moved_patch.h                                            */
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

#include "modules/html_ui/tests/test_html_ui_paint_chunks.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 712 (the rest, DL-7): an element with content in it that only moves is patched in place, on a page that culls as well. The counts are of
// one transform change of a panel with children: chunks and ops rebuilt (none now), chunks patched (one). The old rule (PaintCache::
// test_old_moved_patch) is the control: it records the panel again. Every step equals a build with no paint cache.
namespace TestHtmlUIMovedPatch {

using namespace TestHtmlUIPaintChunks;

static String panel_page(int p_cells, bool p_chunk_children) {
	String html = "<style>body{margin:0;font:12px sans-serif}#mv{position:relative;width:300px;padding:4px;background:#223;transform:translate(0px,0px) scale(1.01)}"
				  ".cell{height:16px;line-height:14px;display:flex;gap:4px}.cell b{width:40px;background:#468}.cell i{width:20px;background:#864}"
				  ".cell.rel{position:relative}#note{position:absolute;right:2px;top:2px;color:#fc0}</style><div id='mv'><span id='note'>moved</span>";
	for (int i = 0; i < p_cells; i++) {
		html += vformat("<div class='cell%s' id='k%d'><b></b><i></i><span>cell %d</span></div>", p_chunk_children && i % 3 == 0 ? " rel" : "", i, i);
	}
	return html + "</div><div id='after'>after</div>";
}

static String culled_page(int p_rows) {
	String html = "<style>body{margin:0;font:12px sans-serif}#sc{width:400px;height:300px;overflow-y:auto;background:#111}"
				  ".row{position:relative;height:24px;background:#234;color:#eee;border-bottom:1px solid #456}"
				  "#mv{position:relative;width:200px;padding:4px;background:#223;transform:translate(0px,0px) scale(1.01)}.cell{height:16px}</style><div id='sc'>";
	for (int i = 0; i < p_rows; i++) {
		html += vformat("<div class='row' id='r%d'><span>row %d</span></div>", i, i);
	}
	html += "</div><div id='mv'>";
	for (int i = 0; i < 6; i++) {
		html += vformat("<div class='cell' id='k%d'>cell <b>%d</b></div>", i, i);
	}
	return html + "</div>";
}

struct MoveCost {
	int patched = 0;
	int rebuilt = 0;
	int ops = 0;
	int layer_calls = 0;
};

static MoveCost run_moves(LayerStepper &p_s, const String &p_label, int p_steps, bool p_translate_only) {
	MoveCost worst;
	worst.patched = 1000;
	for (int i = 1; i <= p_steps; i++) {
		const String xf = p_translate_only ? vformat("translate(%d.5px, %dpx) scale(1.01)", i, i % 4) : vformat("translate(%dpx, 0px) rotate(%ddeg) scale(1.0%d)", i, i, i % 5);
		p_s.step(vformat("%s %d", p_label, i), [&](HtmlView *v) { v->get_element_by_id("mv")->set_style("transform", xf); });
		const PaintCache &pc = p_s.pc();
		CHECK_FALSE_MESSAGE(pc.full_rebuild, vformat("%s %d", p_label, i));
		if (pc.chunks_rebuilt > 0) {
			MESSAGE(p_label, " ", i, ": patched ", pc.chunks_patched, ", rebuilt ", pc.chunks_rebuilt, ", ops ", pc.ops_rebuilt, ", kept ", pc.chunks_kept);
		}
		worst.patched = MIN(worst.patched, (int)pc.chunks_patched);
		worst.rebuilt = MAX(worst.rebuilt, (int)pc.chunks_rebuilt);
		worst.ops = MAX(worst.ops, (int)pc.ops_rebuilt);
		worst.layer_calls = MAX(worst.layer_calls, p_s.inc->get_painter().get_stats().layer_item_calls);
	}
	return worst;
}

TEST_CASE("[HtmlUI][Paint][Chunks][Moved] a panel with children that only moves is patched in place, as a leaf is") {
	for (int chunk_children = 0; chunk_children < 2; chunk_children++) {
		for (int old = 0; old < 2; old++) {
			LayerStepper s(panel_page(40, chunk_children == 1), Size2(420, 400), false);
			s.inc->get_paint_cache_mut().test_old_moved_patch = old == 1;
			s.step("first transform", [&](HtmlView *v) { v->get_element_by_id("mv")->set_style("transform", "translate(1px, 0px) scale(1.01)"); });
			const MoveCost c = run_moves(s, vformat("slide children=%d old=%d", chunk_children, old), 8, true);
			MESSAGE((old ? "old rule" : "now"), ", chunk children ", chunk_children, ": a slide patches ", c.patched, " chunks at least, rebuilds ", c.rebuilt, " chunks and ", c.ops, " ops at most");
			if (old == 0) {
				CHECK_MESSAGE(c.patched == 1, "chunks patched by a slide: ", c.patched);
				CHECK_MESSAGE(c.rebuilt == 0, "chunks rebuilt by a slide: ", c.rebuilt);
				CHECK_MESSAGE(c.ops == 0, "ops rebuilt by a slide: ", c.ops);
			} else {
				CHECK_MESSAGE(c.rebuilt >= 1, "the old rule records the panel again: ", c.rebuilt);
			}
			// A rotation changes what the text in the panel is drawn at: never wrong, patched when the class holds.
			run_moves(s, vformat("rotate children=%d old=%d", chunk_children, old), 6, false);
			// A change in the panel beside a move is a record, and still equals a fresh build.
			s.step("a cell and a move", [&](HtmlView *v) {
				v->get_element_by_id("k3")->set_style("background", "#a33");
				v->get_element_by_id("mv")->set_style("transform", "translate(20px, 0px) scale(1.01)");
			});
			s.step("a move again", [&](HtmlView *v) { v->get_element_by_id("mv")->set_style("transform", "translate(21px, 0px) scale(1.01)"); });
			s.step("a change of a text in it, then a move", [&](HtmlView *v) {
				v->get_element_by_id("k6")->set_text_content("changed");
				v->get_element_by_id("mv")->set_style("transform", "translate(22px, 0px) scale(1.01)");
			});
			s.step("the end", [&](HtmlView *v) { v->get_element_by_id("mv")->set_style("transform", "none"); });
		}
	}
	PaintCache::test_old_moved_patch = false;
}

TEST_CASE("[HtmlUI][Paint][Chunks][Moved] a panel that moves on a page that culls is patched, and what the move shows or hides is right") {
	for (int old = 0; old < 2; old++) {
		LayerStepper s(culled_page(900), Size2(420, 440), false);
		s.inc->get_paint_cache_mut().test_old_moved_patch = old == 1;
		s.step("first transform", [&](HtmlView *v) { v->get_element_by_id("mv")->set_style("transform", "translate(1px, 0px) scale(1.01)"); });
		const MoveCost c = run_moves(s, vformat("culled slide old=%d", old), 8, true);
		MESSAGE((old ? "old rule" : "now"), ", culled page: a slide patches ", c.patched, " chunks at least, rebuilds ", c.rebuilt, " chunks and ", c.ops, " ops at most");
		if (old == 0) {
			CHECK_MESSAGE(c.patched == 1, "chunks patched by a slide: ", c.patched);
			CHECK_MESSAGE(c.rebuilt == 0, "chunks rebuilt by a slide: ", c.rebuilt);
		} else {
			CHECK_MESSAGE(c.rebuilt >= 1, "the old rule records the panel again: ", c.rebuilt);
		}
		// The panel carried out of the view and back: what is culled in it follows the move.
		s.step("out of the view", [&](HtmlView *v) { v->get_element_by_id("mv")->set_style("transform", "translate(0px, 600px) scale(1.01)"); });
		s.step("back", [&](HtmlView *v) { v->get_element_by_id("mv")->set_style("transform", "translate(2px, 0px) scale(1.01)"); });
		s.step("half out", [&](HtmlView *v) { v->get_element_by_id("mv")->set_style("transform", "translate(2px, 40px) scale(1.01)"); });
		s.step("scrolled with the panel moved", [&](HtmlView *v) {
			v->get_element_by_id("sc")->scroll_to(Vector2(0, 240));
			v->get_element_by_id("mv")->set_style("transform", "translate(3px, 40px) scale(1.01)");
		});
		for (int i = 0; i < 4; i++) {
			s.step(vformat("scroll and move %d", i), [&](HtmlView *v) {
				v->get_element_by_id("sc")->scroll_to(Vector2(0, 264.0f + i * 24.0f));
				v->get_element_by_id("mv")->set_style("transform", vformat("translate(%dpx, 41px) scale(1.01)", 4 + i));
			});
		}
	}
	PaintCache::test_old_moved_patch = false;
}

// DL-11: a box that clips with rounded corners looked through everything in it for a backdrop-filter each time it was painted, on a page
// that has none anywhere. The style result says whether any style has one.
TEST_CASE("[HtmlUI][Paint][Chunks][Moved] a page with no backdrop-filter does not look for one in every rounded clip") {
	String html = "<style>body{margin:0}.p{overflow:hidden;border-radius:8px;width:120px;height:60px;background:#223;margin:2px}.p div{height:10px;background:#468}</style>";
	for (int i = 0; i < 20; i++) {
		html += vformat("<div class='p' id='p%d'><div></div><div></div><div></div></div>", i);
	}
	uint32_t walks[2] = {};
	for (int old = 0; old < 2; old++) {
		LayerStepper s(html, Size2(300, 400), false);
		s.inc->get_paint_cache_mut().test_old_moved_patch = old == 1;
		const uint32_t before = s.pc().backdrop_walks;
		for (int i = 0; i < 6; i++) {
			s.step(vformat("edit %d", i), [&](HtmlView *v) { v->get_element_by_id(vformat("p%d", i))->set_style("background", i % 2 ? "#a33" : "#3a3"); });
		}
		walks[old] = s.pc().backdrop_walks - before;
		MESSAGE((old ? "old way" : "now"), ": ", walks[old], " walks for a backdrop-filter in 6 edits of rounded clips");
		// One page that has one still finds it and equals a fresh build.
		s.step("a backdrop-filter comes", [&](HtmlView *v) { v->get_element_by_id("p3")->set_style("backdrop-filter", "blur(2px)"); });
		s.step("and goes", [&](HtmlView *v) { v->get_element_by_id("p3")->set_style("backdrop-filter", "none"); });
	}
	CHECK_MESSAGE(walks[0] == 0, "walks made: ", walks[0]);
	CHECK_MESSAGE(walks[1] >= 6, "the old way walked: ", walks[1]);
	PaintCache::test_old_moved_patch = false;
}

// PNT-21: a fade or a slide of a plain layer sets what changed on its item, not all three of transform, group mode and modulate.
TEST_CASE("[HtmlUI][Paint][Chunks][Moved] a layer that fades or slides sends only what changed to its item") {
	const String html = "<style>body{margin:0}#a{width:60px;height:40px;background:#c33;transform:translate(1px,1px);opacity:.9}</style><div id='a'></div>";
	int calls[2][2] = {};
	for (int old = 0; old < 2; old++) {
		LayerStepper s(html, Size2(200, 120), false);
		s.inc->get_painter().test_set_resend_layers(old == 1);
		int fade = 0;
		int slide = 0;
		for (int i = 0; i < 6; i++) {
			s.step(vformat("fade %d", i), [&](HtmlView *v) { v->get_element_by_id("a")->set_style("opacity", vformat("0.%d", 8 - i)); });
			fade = MAX(fade, s.inc->get_painter().get_stats().layer_item_calls);
			s.step(vformat("slide %d", i), [&](HtmlView *v) { v->get_element_by_id("a")->set_style("transform", vformat("translate(%dpx, 1px)", 2 + i)); });
			slide = MAX(slide, s.inc->get_painter().get_stats().layer_item_calls);
		}
		calls[old][0] = fade;
		calls[old][1] = slide;
		MESSAGE((old ? "old way" : "now"), ": a fade step sends ", fade, " calls at most, a slide step ", slide);
	}
	CHECK_MESSAGE(calls[0][0] <= 1, "a fade step sends: ", calls[0][0]);
	CHECK_MESSAGE(calls[0][1] <= 1, "a slide step sends: ", calls[0][1]);
	CHECK_MESSAGE(calls[1][0] >= 2, "the old way sends: ", calls[1][0]);
}

} //namespace TestHtmlUIMovedPatch
