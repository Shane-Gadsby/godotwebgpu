/**************************************************************************/
/*  test_html_ui_resize_counters.h                                        */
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
#include "core/math/random_pcg.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/tests/test_html_ui_paint_chunks.h"
#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 687: a resize is an ordinary change. Counts per resize step of a page of about 2,000 elements: elements restyled, boxes laid out,
// chunks of the display list built again, canvas items made and freed. Counts, never times. Only a media query that flips and an element
// that uses a viewport unit may restyle; a height-only change of a page that does not read the height lays out nothing. The "before" of
// each count is the same binary with the old rule switched on (StyleEngine::set_resize_selective(false), LayoutTree::cb_width_free,
// PaintCache::test_viewport_epoch); every result is also held against a view that was made at the size it ended at.

namespace TestHtmlUIResizeCounters {

using namespace HtmlUI;

static const char *BASE_CSS = "body{margin:0;font:14px sans-serif} .grid{display:flex;flex-wrap:wrap} .card{width:120px;margin:2px;padding:2px;background:#246;border:1px solid #fff} .card span{color:#fff} .card b{color:#eee} .card i{color:#ddd}";

static String card_html(int p_cards, const String &p_extra_body = String()) {
	String h = "<div class='grid' id='grid'>";
	for (int i = 0; i < p_cards; i++) {
		h += vformat("<div class='card'><span>item %d</span><b>b</b><i>i</i></div>", i);
	}
	return h + "</div>" + p_extra_body;
}

struct StepCounts {
	uint64_t restyled = 0;
	uint32_t blocks = 0;
	uint32_t full_layouts = 0;
	uint32_t inc_layouts = 0;
	uint32_t chunks_rebuilt = 0;
	uint32_t chunks_total = 0;
	int created = 0;
	int freed = 0;
	int kept = 0;
	bool painter_full = false;
	String text() const {
		return vformat("restyled %d, blocks %d, layouts full %d incremental %d, chunks rebuilt %d of %d, items created %d freed %d kept %d%s", (int64_t)restyled, blocks, full_layouts, inc_layouts, chunks_rebuilt, chunks_total, created, freed, kept, painter_full ? " (painter full)" : "");
	}
};

struct ResizeRun {
	Vector<StepCounts> steps;
	StepCounts sum;
	String report(const String &p_name) const {
		String s = p_name + ":\n";
		for (int i = 0; i < steps.size(); i++) {
			s += vformat("  step %d: %s\n", i, steps[i].text());
		}
		s += "  total: " + sum.text();
		return s;
	}
};

static ResizeRun run_sizes(HtmlView *p_view, const Vector<Size2> &p_sizes) {
	ResizeRun run;
	for (const Size2 &sz : p_sizes) {
		const LayoutTree &tree = p_view->get_layout_tree();
		const uint64_t restyled = p_view->get_style_engine().get_restyled_element_count();
		const uint32_t blocks = tree.blocks_laid_out;
		const uint32_t full = tree.full_layouts;
		const uint32_t inc = tree.incremental_layouts;
		p_view->set_size(sz);
		p_view->update_now();
		StepCounts c;
		c.restyled = p_view->get_style_engine().get_restyled_element_count() - restyled;
		c.blocks = tree.blocks_laid_out - blocks;
		c.full_layouts = tree.full_layouts - full;
		c.inc_layouts = tree.incremental_layouts - inc;
		c.chunks_rebuilt = p_view->get_paint_cache().chunks_rebuilt;
		c.chunks_total = p_view->get_paint_cache().chunks_total;
		const Dictionary ps = p_view->get_paint_stats();
		c.created = ps["created"];
		c.freed = ps["freed"];
		c.kept = ps["kept"];
		c.painter_full = ps["full"];
		run.steps.push_back(c);
		run.sum.restyled += c.restyled;
		run.sum.blocks += c.blocks;
		run.sum.full_layouts += c.full_layouts;
		run.sum.inc_layouts += c.inc_layouts;
		run.sum.chunks_rebuilt += c.chunks_rebuilt;
		run.sum.created += c.created;
		run.sum.freed += c.freed;
		run.sum.kept += c.kept;
	}
	run.sum.chunks_total = run.steps.is_empty() ? 0 : run.steps[run.steps.size() - 1].chunks_total;
	return run;
}

static Vector<Size2> widths(int p_steps, float p_from, float p_by, float p_height) {
	Vector<Size2> v;
	for (int i = 1; i <= p_steps; i++) {
		v.push_back(Size2(p_from + p_by * i, p_height));
	}
	return v;
}

static Vector<Size2> heights(int p_steps, float p_from, float p_by, float p_width) {
	Vector<Size2> v;
	for (int i = 1; i <= p_steps; i++) {
		v.push_back(Size2(p_width, p_from + p_by * i));
	}
	return v;
}

struct Old {
	bool selective = true; // restyle only what read the size, and make the index again only when a query flips
	bool width_free = true; // a box that reads no width of its parent is not laid out again for another one
	bool epoch_free = true; // the display list keeps its chunks across a resize
};

static HtmlView *make_toggled(const String &p_css, const String &p_body, const Size2 &p_size, const Old &p_old) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->get_style_engine().set_resize_selective(p_old.selective);
	const_cast<LayoutTree &>(view->get_layout_tree()).cb_width_free = p_old.width_free;
	view->get_paint_cache_mut().test_viewport_epoch = !p_old.epoch_free;
	view->load_html_string("<html><head><style>" + String(BASE_CSS) + p_css + "</style></head><body>" + p_body + "</body></html>");
	view->update_now();
	view->update_now();
	return view;
}

static String line_of(const ResizeRun &p_run, const String &p_what) {
	return vformat("%s: restyled %d, blocks laid out %d, full layouts %d, chunks rebuilt %d, canvas items made %d freed %d (20 steps)", p_what, (int64_t)p_run.sum.restyled, p_run.sum.blocks, p_run.sum.full_layouts, p_run.sum.chunks_rebuilt, p_run.sum.created, p_run.sum.freed);
}

TEST_CASE("[HtmlUI][Perf][Counts][Resize] counts of a resize step, printed") {
	if (OS::get_singleton()->get_environment("HTML_UI_RESIZE_REPORT").is_empty()) {
		return;
	}
	const int cards = 500;
	for (int old = 1; old >= 0; old--) {
		const Old o = { !old, !old, !old };
		print_line(old ? "--- the old rules" : "--- the new rules");
		{
			HtmlView *v = make_toggled("", card_html(cards), Size2(800, 600), o);
			print_line(line_of(run_sizes(v, widths(20, 800, -7, 600)), "plain page, width"));
			print_line(line_of(run_sizes(v, heights(20, 600, -5, 660)), "plain page, height"));
			memdelete(v);
		}
		{
			HtmlView *v = make_toggled(".vw{width:50vw;height:20px}", card_html(cards, "<div class='vw'></div>"), Size2(800, 600), o);
			print_line(line_of(run_sizes(v, widths(20, 800, -7, 600)), "one vw element, width"));
			print_line(line_of(run_sizes(v, heights(20, 600, -5, 660)), "one vw element, height"));
			memdelete(v);
		}
		{
			HtmlView *v = make_toggled("@media (min-width: 400px){.card b{color:#f00}}", card_html(cards), Size2(800, 600), o);
			print_line(line_of(run_sizes(v, widths(20, 800, -7, 600)), "a media rule that never flips, width"));
			memdelete(v);
		}
		{
			HtmlView *v = make_toggled("@media (min-width: 700px){.card b{color:#f00}}", card_html(cards), Size2(800, 600), o);
			ResizeRun r = run_sizes(v, widths(20, 800, -7, 600));
			print_line(line_of(r, "a media rule that flips at step 15, width"));
			for (int i = 12; i < 18; i++) {
				print_line(vformat("  step %d: %s", i, r.steps[i].text()));
			}
			memdelete(v);
		}
	}
}

TEST_CASE("[HtmlUI][Perf][Counts][Resize] a page that reads no viewport unit restyles nothing and a width step lays out the container, not the fixed-width cards in it") {
	const int cards = 500;
	HtmlView *v = make_toggled("", card_html(cards), Size2(800, 600), Old());
	const ResizeRun w = run_sizes(v, widths(20, 800, -7, 600));
	MESSAGE(line_of(w, "width"));
	CHECK(w.sum.restyled == 0);
	CHECK(w.sum.full_layouts == 0);
	CHECK(w.sum.blocks <= 20 * 6); // the page, the body, the grid: the cards keep their layout (it was 1,003 a step)
	memdelete(v);
	HtmlView *old = make_toggled("", card_html(cards), Size2(800, 600), Old{ true, false, true });
	const ResizeRun wo = run_sizes(old, widths(20, 800, -7, 600));
	MESSAGE(line_of(wo, "width, the width of the parent in every box's key"));
	CHECK(wo.sum.blocks >= 20 * cards); // (the control: every card laid out again)
	memdelete(old);
}

TEST_CASE("[HtmlUI][Perf][Counts][Resize] a height step of a page that does not read the height builds no chunk") {
	const int cards = 500;
	HtmlView *v = make_toggled("", card_html(cards), Size2(800, 600), Old());
	const ResizeRun h = run_sizes(v, heights(20, 600, -5, 800));
	MESSAGE(line_of(h, "height"));
	CHECK(h.sum.blocks <= 20 * 4);
	CHECK(h.sum.restyled == 0);
	CHECK(h.sum.chunks_rebuilt <= 20 * 10); // the root's own, and what reads the visible rectangle (it was every chunk of the page, about 190 a step)
	memdelete(v);
	HtmlView *old = make_toggled("", card_html(cards), Size2(800, 600), Old{ true, true, false });
	const ResizeRun ho = run_sizes(old, heights(20, 600, -5, 800));
	MESSAGE(line_of(ho, "height, the viewport in the display list's epoch"));
	CHECK(ho.sum.chunks_rebuilt >= 20 * 100);
	memdelete(old);
}

TEST_CASE("[HtmlUI][Perf][Counts][Resize] one element with a viewport unit restyles that one, with no full layout and no full paint") {
	const int cards = 500;
	HtmlView *v = make_toggled(".vw{width:50vw;height:20px}", card_html(cards, "<div class='vw'></div>"), Size2(800, 600), Old());
	const ResizeRun w = run_sizes(v, widths(20, 800, -7, 600));
	MESSAGE(line_of(w, "width"));
	CHECK(w.sum.restyled <= 20 * 4); // (it was 2,005 a step)
	CHECK(w.sum.full_layouts == 0);
	CHECK(w.sum.created < 100);
	const ResizeRun h = run_sizes(v, heights(20, 600, -5, 660));
	CHECK(h.sum.restyled <= 20 * 4);
	CHECK(h.sum.full_layouts == 0);
	memdelete(v);
	HtmlView *old = make_toggled(".vw{width:50vw;height:20px}", card_html(cards, "<div class='vw'></div>"), Size2(800, 600), Old{ false, true, true });
	const ResizeRun wo = run_sizes(old, widths(20, 800, -7, 600));
	MESSAGE(line_of(wo, "width, every element restyled"));
	CHECK(wo.sum.restyled >= 20 * 2000);
	CHECK(wo.sum.full_layouts == 20);
	memdelete(old);
}

TEST_CASE("[HtmlUI][Perf][Counts][Resize] a media query that says what it said restyles nothing, and one that flips restyles at that step only") {
	const int cards = 500;
	HtmlView *v = make_toggled("@media (min-width: 400px){.card b{color:#f00}}", card_html(cards), Size2(800, 600), Old());
	const ResizeRun same = run_sizes(v, widths(20, 800, -7, 600));
	MESSAGE(line_of(same, "a rule that never flips"));
	CHECK(same.sum.restyled == 0);
	CHECK(same.sum.full_layouts == 0);
	memdelete(v);
	// (the width is 800 - 7 * i: 700 is passed at step 14, so (min-width: 700px) turns off at step 15)
	HtmlView *f = make_toggled("@media (min-width: 700px){.card b{color:#f00}}", card_html(cards), Size2(800, 600), Old());
	const ResizeRun flip = run_sizes(f, widths(20, 800, -7, 600));
	MESSAGE(line_of(flip, "a rule that flips at step 15"));
	int restyling_steps = 0;
	for (int i = 0; i < flip.steps.size(); i++) {
		restyling_steps += flip.steps[i].restyled > 0 ? 1 : 0;
	}
	CHECK(restyling_steps == 1);
	memdelete(f);
	HtmlView *old = make_toggled("@media (min-width: 400px){.card b{color:#f00}}", card_html(cards), Size2(800, 600), Old{ false, true, true });
	const ResizeRun same_old = run_sizes(old, widths(20, 800, -7, 600));
	CHECK(same_old.sum.restyled >= 20 * 2000);
	memdelete(old);
}

// ---- The same results.

static const char *UNITS_CSS = R"(
:root { --w: 20vw; --pad: 2vmin; }
html { height: 100vh; }
.a { width: 50vw; height: 10vh; background: #f00; }
.b { font-size: calc(1rem + 2vmin); padding: 1em; } .b span { margin-left: 2em; } .b i { font-size: 0.5em; width: 5em; display: inline-block; }
.c { width: var(--w); min-height: calc(100vh - 500px); padding: var(--pad); }
.d::before { content: 'x'; display: block; width: 30vw; height: 5vh; }
.e { transition: color 0.3s; width: 40vw; color: #f00; }
.f { width: min(50vw, 400px); } .g { width: clamp(100px, 20vw, 300px); height: 20svh; }
.h { width: 200px; margin: 0 auto; } .p { width: 25%; padding: 2%; }
.k { width: 120px; margin: 3px; padding: 2px; float: left; } .row { display: flex; flex-wrap: wrap; width: 90%; } .row > div { width: 100px; padding: 4px; }
.gr { display: grid; grid-template-columns: repeat(auto-fill, 90px); } .gr > div { width: 80px; }
@media (min-width: 700px) { .m { color: #00f; width: 100px; } }
@media (max-height: 500px) { .n { display: none; } }
@media (min-aspect-ratio: 3/2) { .o { width: 10px; } }
@media (min-width: 600px) and (max-width: 900px) { .q { margin-left: 30px; } }
)";

static const char *UNITS_BODY = "<div class='a' id='a'>a</div><div class='b' id='b'><span id='bs'>b span</span> <i id='bi'>i</i></div><div class='c' id='c'>c</div><div class='d' id='d'>d</div>"
								"<div class='e' id='e'>e</div><div class='f' id='f'>f</div><div class='g' id='g'>g</div><div class='h' id='h'>h</div><div class='p' id='p'>p</div>"
								"<div class='m' id='m'>m</div><div class='n' id='n'>n</div><div class='o' id='o'>o</div><div class='q' id='q'>q</div>"
								"<div class='row' id='row'><div id='r1'>one</div><div id='r2'>two</div><div id='r3'>three</div><div id='r4'>four</div><div id='r5'>five</div></div>"
								"<div class='gr' id='gr'><div id='g1'>1</div><div id='g2'>2</div><div id='g3'>3</div><div id='g4'>4</div></div>"
								"<div style='overflow:hidden'><div class='k' id='k1'>k1</div><div class='k' id='k2'>k2</div><div class='k' id='k3'>k3</div></div>";

static const char *UNIT_IDS[] = { "a", "b", "bs", "bi", "c", "d", "e", "f", "g", "h", "p", "m", "n", "o", "q", "row", "r1", "r2", "r3", "r4", "r5", "gr", "g1", "g4", "k1", "k2", "k3" };

static String snapshot(HtmlView *p_view) {
	String s = JSON::stringify(p_view->dump_layout());
	for (const char *id : UNIT_IDS) {
		Ref<HtmlElement> e = p_view->get_element_by_id(id);
		if (e.is_valid()) {
			s += String("\n") + id + " " + JSON::stringify(p_view->get_computed_styles(e)) + " " + String(e->get_bounding_rect());
		}
	}
	return s;
}

static String first_difference(const String &p_a, const String &p_b) {
	const int n = MIN(p_a.length(), p_b.length());
	int i = 0;
	while (i < n && p_a[i] == p_b[i]) {
		i++;
	}
	return vformat("at %d: ...%s... against ...%s...", i, p_a.substr(MAX(0, i - 60), 140), p_b.substr(MAX(0, i - 60), 140));
}

TEST_CASE("[HtmlUI][Resize] a view resized again and again equals one made at the size it ended at, in styles, layout and display list") {
	const String page = "<html><head><style>" + String(BASE_CSS) + UNITS_CSS + "</style></head><body>" + UNITS_BODY + "</body></html>";
	RandomPCG rng(687);
	HtmlView *a = memnew(HtmlView);
	a->set_content_minimum_size(false);
	a->set_size(Size2(900, 700));
	a->get_painter().set_record_digest(true);
	a->get_painter().set_hot_cuts(false);
	a->load_html_string(page);
	a->update_now();
	HtmlView *b = TestHtmlUIPaintChunks::make_chunk_view(page, false, Size2(900, 700));
	for (int step = 0; step < 60; step++) {
		Size2 size = a->get_size();
		const int what = rng.rand() % 3;
		if (what != 1) {
			size.x = 320 + float(rng.rand() % 1000);
		}
		if (what != 0) {
			size.y = 240 + float(rng.rand() % 700);
		}
		for (HtmlView *v : { a, b }) {
			v->set_size(size);
			v->update_now();
		}
		TestHtmlUIPaintChunks::check_equiv(a, b, vformat("step %d at %s", step, String(size)));
		TestHtmlUIPaintChunks::check_painter_equiv(a, vformat("step %d at %s", step, String(size)), false);
		if (step % 4 == 3) {
			HtmlView *fresh = TestHtmlUIPaintChunks::make_chunk_view(page, true, size);
			const String sa = snapshot(a), sf = snapshot(fresh);
			CHECK_MESSAGE(sa == sf, vformat("step %d at %s: ", step, String(size)), first_difference(sa, sf));
			memdelete(fresh);
		}
	}
	memdelete(a);
	memdelete(b);
}

TEST_CASE("[HtmlUI][Resize] the layout cache that ignores the width of a parent is a full layout, on every fixture page, through random resizes") {
	RandomPCG rng(6870);
	Vector<TestHtmlUIIncremental::Doc> docs = TestHtmlUIIncremental::make_docs();
	for (const TestHtmlUIIncremental::Doc &d : docs) {
		TestHtmlUIIncremental::IncPage page(d.html, d.css);
		REQUIRE_MESSAGE(page.diff_from_scratch().is_empty(), d.name);
		for (int step = 0; step < 12; step++) {
			page.viewport = Vector2(260 + float(rng.rand() % 1100), 200 + float(rng.rand() % 800));
			page.tree.damage.clear();
			page.layout.layout(page.dom, page.result, page.viewport, page.tree);
			page.tree.boxes[0].scroll_offset = page.doc_scroll;
			page.layout.apply_sticky_offsets(page.dom, page.result, page.tree);
			const String diff = page.diff_from_scratch();
			CHECK_MESSAGE(diff.is_empty(), d.name, " at ", String(page.viewport), ": ", diff);
		}
	}
}

} // namespace TestHtmlUIResizeCounters
