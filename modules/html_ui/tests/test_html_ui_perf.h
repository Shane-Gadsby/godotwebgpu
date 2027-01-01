/**************************************************************************/
/*  test_html_ui_perf.h                                                   */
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
#include "core/string/print_string.h"
#include "scene/resources/font.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/paint/canvas_painter.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/paint/paint_debug.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <sys/time.h>
#include <time.h>
#endif

// Perf package: a realistic game UI of about 1,100 elements (an inventory grid of 200 slots, a HUD, a list of 100 rows) is
// styled and laid out from scratch and then edited the way a game edits it. Gate G3 of the plan is 1,000 elements
// restyled and laid out in 2 ms in a single-threaded wasm export, which is about 0.6 ms natively.
// Skipped unless the environment variable HTML_UI_PERF=1 is set; run it from the repository root (it loads a font from
// thirdparty/fonts):
//   HTML_UI_PERF=1 bin/godot.linuxbsd.editor.x86_64 --headless --test --test-case="*[HtmlUI][Perf]*"

namespace TestHtmlUIPerf {

using namespace HtmlUI;

static String build_css() {
	String css = R"(
:root { --accent: #ffb000; --panel: #1d2330; --slot: #2b3243; --gap: 4px; --text: #e8ecf4; --hp: #d03a3a; }
* { box-sizing: border-box; }
body { margin: 0; font-family: PerfInter; font-size: 14px; color: var(--text); background: #0d1017; }
.hud { position: relative; display: flex; flex-direction: row; justify-content: space-between; align-items: center; width: 1280px; height: 64px; padding: 8px 16px; background: var(--panel); }
.hud .panel { display: flex; align-items: center; width: 220px; height: 40px; padding: 0 12px; border-radius: 6px; background: #151a24; border: 1px solid #333c52; }
.hud .panel .label { color: #8a93a8; margin-right: 8px; font-size: 12px; text-transform: uppercase; }
.hud .panel .value { font-weight: bold; color: var(--accent); }
.hud .bar { width: 220px; height: 16px; border-radius: 8px; background: #3a1f1f; overflow: hidden; }
.hud .bar .fill { width: 70%; height: 100%; background: var(--hp); transition: width 0.2s ease; }
.hud .bar.mana .fill { background: #3a6fd0; }
.hud .score { width: 260px; height: 40px; }
.hud .minimap { width: 48px; height: 48px; border: 2px solid var(--accent); border-radius: 24px; }
.wrap { display: flex; flex-direction: row; gap: 16px; padding: 16px; }
#inventory { display: grid; grid-template-columns: repeat(10, 56px); grid-auto-rows: 56px; gap: var(--gap); padding: 8px; background: var(--panel); border-radius: 8px; width: 620px; }
.slot { position: relative; width: 56px; height: 56px; background: var(--slot); border: 2px solid transparent; border-radius: 6px; overflow: hidden; transition: background-color 0.15s, border-color 0.15s; }
.slot:hover { background: #3a4560; border-color: var(--accent); }
.slot.selected { border-color: #fff; background: #4a5578; }
.slot.rare { border-color: #4a7bd0; }
.slot.epic { border-color: #a35bd6; }
.slot.legendary { border-color: var(--accent); }
.slot.locked { opacity: 0.4; }
.slot .icon { width: 40px; height: 40px; margin: 4px; border-radius: 4px; background: linear-gradient(#556, #334); }
.slot .count { position: absolute; right: 4px; bottom: 2px; font-size: 11px; font-weight: bold; text-shadow: 0 1px 0 #000; }
.slot .tooltip { display: none; position: absolute; left: 60px; top: 0; width: 160px; padding: 6px; background: #000; color: #fff; z-index: 5; }
.slot:hover .tooltip { display: block; }
.slot.big .count { font-size: 15px; }
.slot.wide { margin-left: 2px; }
.slot.big .icon { width: 32px; height: 32px; }
#list { flex: 1 1 auto; display: flex; flex-direction: column; background: var(--panel); border-radius: 8px; padding: 8px; }
.row { display: flex; flex-direction: row; align-items: center; justify-content: space-between; height: 28px; padding: 0 8px; border-bottom: 1px solid #263044; }
.row:nth-child(odd) { background: #181e2b; }
.row:hover { background: #26304a; }
.row.flash { background: #702020; }
.row .name { flex: 1 1 auto; color: var(--text); }
.row .qty { width: 60px; text-align: right; color: var(--accent); }
.row .tag { color: #8a93a8; font-size: 11px; }
.row.active .name { color: var(--accent); font-weight: bold; }
.row.hidden { display: none; }
.row.tall { height: 40px; }
button { padding: 4px 10px; background: #2a3248; color: var(--text); border: 1px solid #44506c; border-radius: 4px; }
button:hover { background: #38425e; }
button:active { background: #202638; }
.small { font-size: 11px; }
.muted { color: #8a93a8; }
.accent { color: var(--accent); }
.hide { display: none; }
.title { font-size: 18px; font-weight: bold; margin: 0 0 8px 0; }
#toast { position: absolute; right: 16px; top: 80px; padding: 8px 12px; background: #000; opacity: 0.9; }
.panel.warn .value { color: var(--hp); }
.panel.dim { opacity: 0.6; }
.hud .bar.low .fill { background: #ff3030; }
.slot.empty .icon { visibility: hidden; }
.slot.empty { background: #1a2030; }
.theme-b { --accent: #40d0b0; --panel: #1a2a28; }
.row:last-child { border-bottom: none; }
.row > .tag { margin-left: 8px; }
#inventory .slot:nth-child(10n) { margin-right: 0; }
)";
	return css;
}

static String build_html() {
	String h = "<div class='hud'>";
	h += "<div class='panel'><span class='label'>HP</span><span class='value' id='hpval'>100</span></div>";
	h += "<div class='bar'><div class='fill' id='hpfill'></div></div>";
	h += "<div class='bar mana'><div class='fill'></div></div>";
	h += "<div class='panel score'><span class='label'>Score</span><span class='value' id='score'>0</span></div>";
	h += "<div class='minimap'></div></div>";
	h += "<div class='wrap'><div id='inventory'>";
	const char *rarity[] = { "", " rare", " epic", " legendary", "" };
	for (int i = 0; i < 200; i++) {
		h += vformat("<div class='slot%s%s' id='s%d'><div class='icon'></div><span class='count'>%d</span><div class='tooltip'>Item %d of the set</div></div>", rarity[i % 5], i % 17 == 0 ? " locked" : "", i, 1 + i % 99, i);
	}
	h += "</div><div id='list'><div class='title'>Quests</div>";
	for (int i = 0; i < 100; i++) {
		h += vformat("<div class='row%s' id='r%d'><span class='name'>Quest number %d</span><span class='tag small'>lv %d</span><span class='qty'>%d</span></div>", i % 9 == 0 ? " active" : "", i, i, 1 + i % 30, i * 3);
	}
	h += "</div></div>";
	return h;
}

struct Page {
	Dom dom;
	StyleEngine engine;
	StyleResult result;
	CssStyleSheetData sheet;
	LayoutTree tree;
	LayoutEngine layout;
	Vector2 viewport = Vector2(1280, 720);

	double t_style = 0;
	double t_layout = 0;
	double c_style = 0; // The same two in thread CPU time (this machine is shared: wall time includes being preempted).
	double c_layout = 0;
	double t_build = 0; // build_display_list
	double t_paint = 0; // CanvasPainter::replay
	bool painted = false;
	DisplayList display_list;
	CanvasPainter painter;
	RID canvas_item; // what the painter attaches to
	bool relaid_out = false;
	bool layout_was_incremental = false;

	static Ref<Font> load_font() {
		Ref<FontFile> f;
		f.instantiate();
		Error err = f->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2");
		CHECK_MESSAGE(err == OK, "cannot load the test font (run from the repository root)");
		return f;
	}

	Page() :
			Page(build_html(), build_css()) {}

	Page(const String &p_body_html, const String &p_css) {
		tree.incremental_enabled = true;
		FontResolver::clear_font_faces();
		FontResolver::register_font_face("PerfInter", 400, FONT_STYLE_NORMAL, load_font());
		String body = "<html><body>" + p_body_html + "</body></html>";
		html_parse_document(body, dom);
		css_parse_stylesheet(p_css, sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
		MediaEnvironment env;
		env.viewport_size = viewport;
		engine.set_environment(env);
		canvas_item = RenderingServer::get_singleton()->canvas_item_create();
	}

	~Page() {
		painter.clear();
		RenderingServer::get_singleton()->free_rid(canvas_item);
		tree.clear();
		paragraph_cache_clear();
		FontResolver::clear_font_faces();
	}

	NodeId root_element() const { return dom.get_document_element(); }

	// What HtmlView::_update does between style and the display list: style, then layout when anything is layout dirty.
	double anim_time = 0.0;
	bool paint_enabled = false; // the timed rows below turn it on
	static uint64_t cpu_usec() {
#if defined(__linux__) && !defined(__ANDROID__)
		struct timespec ts;
		clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
		return uint64_t(ts.tv_sec) * 1000000 + uint64_t(ts.tv_nsec) / 1000;
#else
		return OS::get_singleton()->get_ticks_usec();
#endif
	}

	void update(bool p_full = false) {
		const bool p_paint = paint_enabled;
		const uint64_t c0 = cpu_usec();
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		engine.update(dom, result, p_full);
		tree.sync_styles(dom, result); // (what HtmlView::_update does: the boxes of an element whose style moved to another slot)
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		const uint64_t c1 = cpu_usec();
		uint8_t flags = 0;
		for (uint32_t i = 0; i < dom.size(); i++) {
			if (dom.is_alive(i)) {
				flags |= dom.get(i).dirty;
			}
		}
		relaid_out = false;
		layout_was_incremental = false;
		if (p_full || (flags & DIRTY_LAYOUT)) {
			const uint32_t before = tree.incremental_layouts;
			layout.layout(dom, result, viewport, tree);
			relaid_out = true;
			layout_was_incremental = tree.incremental_layouts != before;
		}
		const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		const uint64_t c2 = cpu_usec();
		c_style = double(c1 - c0);
		c_layout = double(c2 - c1);
		// What HtmlView::_update does next: the display list and the canvas items, when layout ran or paint is dirty.
		painted = relaid_out || (flags & DIRTY_PAINT);
		t_build = t_paint = 0;
		if (painted && p_paint) {
			DisplayListContext ctx;
			ctx.dom = &dom;
			ctx.viewport_size = viewport;
			ctx.cull_min_boxes = 0; // these rows time and compare the painter on the whole page
			const uint64_t p0 = OS::get_singleton()->get_ticks_usec();
			build_display_list(tree, ctx, display_list);
			const uint64_t p1 = OS::get_singleton()->get_ticks_usec();
			painter.replay(tree, display_list, canvas_item);
			const uint64_t p2 = OS::get_singleton()->get_ticks_usec();
			t_build = double(p1 - p0);
			t_paint = double(p2 - p1);
		}
		for (uint32_t i = 0; i < dom.size(); i++) {
			if (dom.is_alive(i)) {
				dom.get_mut(i).dirty &= ~(DIRTY_LAYOUT | DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST | DIRTY_PAINT);
			}
		}
		dom.compact_dirty_nodes();
		t_style = double(t1 - t0);
		t_layout = double(t2 - t1);
	}

	NodeId id(const char *p_id) { return dom.get_element_by_id(StringName(p_id)); }
};

struct Sample {
	LocalVector<double> total;
	LocalVector<double> style;
	LocalVector<double> layout;
	LocalVector<double> build;
	LocalVector<double> paint;
	int relayouts = 0;
	int incremental = 0;

	static double median(const LocalVector<double> &p_v) {
		Vector<double> sorted;
		for (double d : p_v) {
			sorted.push_back(d);
		}
		sorted.sort();
		return sorted.is_empty() ? 0.0 : sorted[sorted.size() / 2];
	}
	void add(const Page &p_page) {
		style.push_back(p_page.t_style);
		layout.push_back(p_page.t_layout);
		build.push_back(p_page.t_build);
		paint.push_back(p_page.t_paint);
		total.push_back(p_page.t_style + p_page.t_layout + p_page.t_build + p_page.t_paint);
		relayouts += p_page.relaid_out ? 1 : 0;
		incremental += p_page.layout_was_incremental ? 1 : 0;
	}
};

static void print_row(const String &p_name, const Sample &p_s, double p_target_ms = -1.0) {
	const double total = Sample::median(p_s.total) / 1000.0;
	String verdict = p_target_ms < 0 ? String() : (total <= p_target_ms ? "  ok" : "  OVER");
	print_line(vformat("| %-52s | %8.3f | %8.3f | %8.3f | %8.3f | %8.3f | %3d inc / %2d |%s", p_name, total, Sample::median(p_s.style) / 1000.0, Sample::median(p_s.layout) / 1000.0, Sample::median(p_s.build) / 1000.0, Sample::median(p_s.paint) / 1000.0, p_s.incremental, p_s.relayouts, verdict));
}

struct Op {
	const char *key;
	const char *name;
	double target_ms;
};

static const Op OPS[] = {
	{ "a", "a  full style + layout from scratch", 0.6 },
	{ "a0", "a0 the same with a cold text shaping cache", 0.6 },
	{ "a2", "a2 update with nothing dirty", 0.05 },
	{ "b1", "b1 :hover on one slot (shows its absolute tooltip)", 0.6 },
	{ "b2", "b2 class toggled on one slot (paint only)", 0.6 },
	{ "b2t", "b2t class toggled on one slot, one transition frame", 0.6 },
	{ "b5", "b5 :hover on a list row (background only)", 0.6 },
	{ "b6", "b6 class toggled on a list row (colour only)", 0.6 },
	{ "b5c", "b5c :hover on a list row and its ancestors (a view's way)", 0.6 },
	{ "b3", "b3 class toggled on one slot (size change inside)", 0.6 },
	{ "c", "c  text changed (score counter, fixed size panel)", 0.6 },
	{ "c2", "c2 text changed in a list row (fixed height row)", 0.6 },
	{ "d", "d  custom property set on the root (200 users)", 0.6 },
	{ "e", "e  100 element subtree inserted into the list", 0.6 },
	{ "g1", "g1 slot margin changed (owner: the 200 slot grid)", 0.6 },
	{ "g2", "g2 list row height changed (owner: the 100 row list)", 0.6 },
	{ "g3", "g3 list row hidden, shown again", 0.6 },
	{ "g4", "g4 slot hidden, shown again", 0.6 },
	{ "v1", "v1 viewport width changed by 1 px (layout only)", 99.0 },
};

// One run of operation p_op (index into OPS): applies the edit and runs the update; the timings are left in the page.
static void run_op(Page &p_page, int p_op, int p_iter) {
	Page &p = p_page;
	const String key = OPS[p_op].key;
	if (key == "a") {
		p.update(true);
	} else if (key == "a0") {
		p.tree.clear(); // Hands its paragraphs back to the cache, which is then emptied.
		paragraph_cache_clear();
		p.update(true);
	} else if (key == "a2") {
		p.update();
	} else if (key == "b1") {
		p.dom.set_state(p.id("s42"), STATE_HOVER, (p_iter & 1) == 0);
		p.update();
	} else if (key == "b2") {
		p.dom.set_attribute(p.id("s43"), "class", (p_iter & 1) == 0 ? "slot selected" : "slot");
		p.update();
	} else if (key == "b2t") {
		p.dom.set_attribute(p.id("s43"), "class", (p_iter & 1) == 0 ? "slot selected" : "slot");
		p.update();
		p.anim_time += 0.05; // a transition started by that update is a third of the way through now
		p.engine.animate(p.dom, p.result, p.anim_time);
		p.update();
	} else if (key == "b5") {
		p.dom.set_state(p.id("r60"), STATE_HOVER, (p_iter & 1) == 0);
		p.update();
	} else if (key == "b5c") {
		for (NodeId n = p.id("r60"); n != INVALID_NODE; n = p.dom.get(n).parent) {
			p.dom.set_state(n, STATE_HOVER, (p_iter & 1) == 0);
		}
		p.update();
	} else if (key == "b6") {
		p.dom.set_attribute(p.id("r61"), "class", (p_iter & 1) == 0 ? "row flash" : "row");
		p.update();
	} else if (key == "b3") {
		p.dom.set_attribute(p.id("s44"), "class", (p_iter & 1) == 0 ? "slot big" : "slot");
		p.update();
	} else if (key == "c") {
		NodeId text = p.dom.get(p.id("score")).first_child;
		p.dom.set_text(text, String::num_int64(1000 + p_iter * 37));
		p.update();
	} else if (key == "c2") {
		NodeId text = p.dom.get(p.dom.get(p.id("r50")).first_child).first_child;
		p.dom.set_text(text, vformat("Quest number %d", 5000 + p_iter));
		p.update();
	} else if (key == "d") {
		p.engine.set_inline_property(p.dom, p.root_element(), StringName("--slot"), (p_iter & 1) == 0 ? "#334055" : "#2b3243");
		p.update();
	} else if (key == "g1") {
		p.dom.set_attribute(p.id("s45"), "class", (p_iter & 1) == 0 ? "slot wide" : "slot");
		p.update();
	} else if (key == "g2") {
		p.dom.set_attribute(p.id("r61"), "class", (p_iter & 1) == 0 ? "row tall" : "row");
		p.update();
	} else if (key == "g3") {
		p.dom.set_attribute(p.id("r62"), "class", (p_iter & 1) == 0 ? "row hidden" : "row");
		p.update();
	} else if (key == "g4") {
		p.dom.set_attribute(p.id("s46"), "class", (p_iter & 1) == 0 ? "slot hide" : "slot");
		p.update();
	} else if (key == "v1") {
		p.viewport.x = (p_iter & 1) == 0 ? 1281 : 1280;
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		p.layout.layout(p.dom, p.result, p.viewport, p.tree);
		p.t_layout = double(OS::get_singleton()->get_ticks_usec() - t0);
		p.t_style = 0;
		p.relaid_out = true;
	} else if (key == "e") {
		static String frag;
		if (frag.is_empty()) {
			for (int i = 0; i < 25; i++) {
				frag += vformat("<div class='row'><span class='name'>Extra %d</span><span class='tag small'>new</span><span class='qty'>%d</span></div>", i, i);
			}
		}
		NodeId list = p.id("list");
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		Vector<NodeId> added;
		html_parse_fragment(frag, p.dom, list, added);
		for (NodeId n : added) {
			p.dom.append_child(list, n);
		}
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		p.update();
		p.t_style += double(t1 - t0); // building the nodes counts as style time, it is the script's cost
		// The removal is not timed (the caller reads the timings first).
		const double ts = p.t_style, tl = p.t_layout;
		const bool rl = p.relaid_out;
		for (NodeId n : added) {
			p.dom.destroy_subtree(n);
		}
		p.update();
		p.t_style = ts;
		p.t_layout = tl;
		p.relaid_out = rl;
	}
}

// ---- A sampling profiler for the dev loop: HTML_UI_PERF_PROFILE=<op key> writes raw stack samples (offsets into the
// executable) to the file named by HTML_UI_PERF_PROFILE_OUT; modules/html_ui/tests/perf_profile.py turns them into a table.
#if defined(__linux__) && !defined(__ANDROID__)
static const int PROF_MAX_SAMPLES = 400000;
static const int PROF_DEPTH = 24;
static void *prof_frames[PROF_MAX_SAMPLES][PROF_DEPTH];
static int prof_depth_of[PROF_MAX_SAMPLES];
static volatile int prof_count = 0;

static void prof_handler(int) {
	if (prof_count >= PROF_MAX_SAMPLES) {
		return;
	}
	const int n = backtrace(prof_frames[prof_count], PROF_DEPTH);
	prof_depth_of[prof_count] = n;
	prof_count = prof_count + 1;
}

template <typename F>
static void profile_fn(F p_run, const String &p_out) {
	void *warm[4];
	backtrace(warm, 4);
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = prof_handler;
	sigaction(SIGPROF, &sa, nullptr);
	struct itimerval tv;
	tv.it_interval.tv_sec = 0;
	tv.it_interval.tv_usec = 200;
	tv.it_value = tv.it_interval;
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	int iter = 0;
	setitimer(ITIMER_PROF, &tv, nullptr);
	while (OS::get_singleton()->get_ticks_usec() - start < 4000000) {
		p_run(iter++);
	}
	tv.it_value.tv_usec = 0;
	tv.it_interval.tv_usec = 0;
	setitimer(ITIMER_PROF, &tv, nullptr);
	Dl_info info;
	dladdr((void *)&prof_handler, &info);
	const uintptr_t base = (uintptr_t)info.dli_fbase;
	Ref<FileAccess> f = FileAccess::open(p_out, FileAccess::WRITE);
	for (int i = 0; i < prof_count; i++) {
		String line;
		for (int d = 2; d < prof_depth_of[i]; d++) { // skip the handler and the signal trampoline
			line += String::num_int64((int64_t)((uintptr_t)prof_frames[i][d] - base), 16) + " ";
		}
		f->store_line(line);
	}
	print_line(vformat("profile: %d iterations, %d samples written to %s", iter, (int)prof_count, p_out));
}

static void profile(Page &p_page, int p_op, const String &p_out) {
	profile_fn([&](int p_iter) { run_op(p_page, p_op, p_iter); }, p_out);
}
#endif

// ---- Incremental layout must give exactly what a full layout gives.

static String describe_rect(const Rect2 &p_r) {
	return vformat("(%.3f, %.3f, %.3f, %.3f)", p_r.position.x, p_r.position.y, p_r.size.x, p_r.size.y);
}

static bool same_float(float p_a, float p_b) {
	return (Math::is_nan(p_a) && Math::is_nan(p_b)) || Math::abs(p_a - p_b) < 0.001f;
}

static bool same_rect(const Rect2 &p_a, const Rect2 &p_b) {
	return same_float(p_a.position.x, p_b.position.x) && same_float(p_a.position.y, p_b.position.y) && same_float(p_a.size.x, p_b.size.x) && same_float(p_a.size.y, p_b.size.y);
}

// Compares two box trees in tree order; returns a description of the first difference, or an empty string.
static String compare_trees(const LayoutTree &p_a, const LayoutTree &p_b) {
	struct Pair {
		BoxId a, b;
	};
	LocalVector<Pair> stack;
	stack.push_back({ 0, 0 });
	int visited = 0;
	while (!stack.is_empty()) {
		Pair p = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &x = p_a.boxes[p.a];
		const Box &y = p_b.boxes[p.b];
		visited++;
		const String where = vformat("box %d (node %d, type %d)", (int)p.a, (int)x.node, (int)x.type);
		if (x.type != y.type || x.node != y.node || x.anonymous != y.anonymous || x.pseudo != y.pseudo || x.inline_level != y.inline_level || x.has_inline_children != y.has_inline_children) {
			return where + ": kind differs";
		}
		if (!same_rect(x.border_rect, y.border_rect)) {
			return where + ": border_rect " + describe_rect(x.border_rect) + " vs " + describe_rect(y.border_rect);
		}
		if (!same_float(x.margin.top, y.margin.top) || !same_float(x.margin.left, y.margin.left) || !same_float(x.padding.top, y.padding.top) || !same_float(x.padding.left, y.padding.left) || !same_float(x.border.top, y.border.top)) {
			return where + vformat(": edges differ, margin (%f, %f) vs (%f, %f), padding (%f, %f) vs (%f, %f), border top %f vs %f", x.margin.top, x.margin.left, y.margin.top, y.margin.left, x.padding.top, x.padding.left, y.padding.top, y.padding.left, x.border.top, y.border.top);
		}
		if (!same_float(x.first_baseline, y.first_baseline) || !same_float(x.last_baseline, y.last_baseline)) {
			return where + vformat(": baseline %f/%f vs %f/%f", x.first_baseline, x.last_baseline, y.first_baseline, y.last_baseline);
		}
		if (x.type != BOX_TEXT && x.type != BOX_INLINE && (!same_float(x.scroll_size.x, y.scroll_size.x) || !same_float(x.scroll_size.y, y.scroll_size.y))) {
			return where + vformat(": scroll_size (%f, %f) vs (%f, %f)", x.scroll_size.x, x.scroll_size.y, y.scroll_size.x, y.scroll_size.y);
		}
		// The scrollable overflow and the hit ink: what a region layout settles from the boxes around it instead of walking the page.
		if (x.hit_ink_valid != y.hit_ink_valid || (x.hit_ink_valid && !same_rect(x.hit_ink, y.hit_ink))) {
			return where + ": hit_ink " + describe_rect(x.hit_ink) + " vs " + describe_rect(y.hit_ink);
		}
		if (x.type != BOX_TEXT && x.type != BOX_INLINE && (!same_float(x.scroll_min.x, y.scroll_min.x) || !same_float(x.scroll_min.y, y.scroll_min.y))) {
			return where + ": scroll_min differs";
		}
		if (x.hit_ink_valid && !same_rect(x.overflow_ink, y.overflow_ink)) {
			return where + ": overflow_ink " + describe_rect(x.overflow_ink) + " vs " + describe_rect(y.overflow_ink);
		}
		if (x.text != y.text || x.text_fragments.size() != y.text_fragments.size() || x.lines.size() != y.lines.size() || x.inline_fragments.size() != y.inline_fragments.size()) {
			return where + ": text or line counts differ";
		}
		for (int i = 0; i < x.text_fragments.size(); i++) {
			if (!same_rect(x.text_fragments[i].rect, y.text_fragments[i].rect) || x.text_fragments[i].text_start != y.text_fragments[i].text_start || x.text_fragments[i].text_end != y.text_fragments[i].text_end || !same_float(x.text_fragments[i].baseline, y.text_fragments[i].baseline)) {
				return where + vformat(": text fragment %d %s vs %s", i, describe_rect(x.text_fragments[i].rect), describe_rect(y.text_fragments[i].rect));
			}
		}
		for (int i = 0; i < x.lines.size(); i++) {
			if (!same_rect(x.lines[i].rect, y.lines[i].rect) || !same_float(x.lines[i].baseline, y.lines[i].baseline)) {
				return where + vformat(": line %d differs: %s base %f vs %s base %f", i, describe_rect(x.lines[i].rect), x.lines[i].baseline, describe_rect(y.lines[i].rect), y.lines[i].baseline);
			}
		}
		for (int i = 0; i < x.inline_fragments.size(); i++) {
			if (!same_rect(x.inline_fragments[i].border_rect, y.inline_fragments[i].border_rect)) {
				return where + vformat(": inline fragment %d differs", i);
			}
		}
		if (x.block_fragments.size() != y.block_fragments.size() || x.column_rules.size() != y.column_rules.size()) {
			return where + ": column fragment or rule counts differ";
		}
		for (int i = 0; i < x.block_fragments.size(); i++) {
			if (!same_rect(x.block_fragments[i].border_rect, y.block_fragments[i].border_rect) || x.block_fragments[i].first != y.block_fragments[i].first || x.block_fragments[i].last != y.block_fragments[i].last) {
				return where + vformat(": column fragment %d differs", i);
			}
		}
		for (int i = 0; i < x.column_rules.size(); i++) {
			if (!same_rect(x.column_rules[i], y.column_rules[i])) {
				return where + vformat(": column rule %d differs", i);
			}
		}
		BoxId ca = x.first_child, cb = y.first_child;
		LocalVector<Pair> kids;
		while (ca != INVALID_BOX && cb != INVALID_BOX) {
			kids.push_back({ ca, cb });
			ca = p_a.boxes[ca].next_sibling;
			cb = p_b.boxes[cb].next_sibling;
		}
		if (ca != INVALID_BOX || cb != INVALID_BOX) {
			return where + ": child counts differ";
		}
		for (int i = (int)kids.size() - 1; i >= 0; i--) {
			stack.push_back(kids[i]);
		}
		// Containing blocks of positioned boxes agree by node.
		if (x.containing_block != INVALID_BOX || y.containing_block != INVALID_BOX) {
			if (x.containing_block == INVALID_BOX || y.containing_block == INVALID_BOX || p_a.boxes[x.containing_block].node != p_b.boxes[y.containing_block].node) {
				return where + ": containing block differs";
			}
		}
	}
	if (!same_float(p_a.document_scroll_size.x, p_b.document_scroll_size.x) || !same_float(p_a.document_scroll_size.y, p_b.document_scroll_size.y)) {
		return "document_scroll_size differs";
	}
	if (!same_float(p_a.boxes[0].scroll_min.x, p_b.boxes[0].scroll_min.x) || !same_float(p_a.boxes[0].scroll_min.y, p_b.boxes[0].scroll_min.y)) {
		return "the document's scroll_min differs";
	}
	{
		// The scroll containers are the same boxes (the lists may be in another order).
		LocalVector<uint64_t> ka, kb;
		for (BoxId id : p_a.scroll_containers) {
			ka.push_back(((uint64_t)p_a.boxes[id].node << 8) | p_a.boxes[id].pseudo);
		}
		for (BoxId id : p_b.scroll_containers) {
			kb.push_back(((uint64_t)p_b.boxes[id].node << 8) | p_b.boxes[id].pseudo);
		}
		ka.sort();
		kb.sort();
		bool same = ka.size() == kb.size();
		for (uint32_t i = 0; same && i < ka.size(); i++) {
			same = ka[i] == kb[i];
		}
		if (!same) {
			return vformat("scroll_containers differ (%d vs %d)", (int)ka.size(), (int)kb.size());
		}
		// ... and so are the boxes of content-visibility.
		LocalVector<uint64_t> ca, cb;
		for (BoxId id : p_a.cv_boxes) {
			ca.push_back(((uint64_t)p_a.boxes[id].node << 8) | p_a.boxes[id].pseudo);
		}
		for (BoxId id : p_b.cv_boxes) {
			cb.push_back(((uint64_t)p_b.boxes[id].node << 8) | p_b.boxes[id].pseudo);
		}
		ca.sort();
		cb.sort();
		bool cv_same = ca.size() == cb.size() && p_a.has_skipped == p_b.has_skipped && p_a.has_cv_auto == p_b.has_cv_auto;
		for (uint32_t i = 0; cv_same && i < ca.size(); i++) {
			cv_same = ca[i] == cb[i];
		}
		if (!cv_same) {
			return vformat("content-visibility boxes differ (%d vs %d, skipped %d/%d)", (int)ca.size(), (int)cb.size(), (int)p_a.has_skipped, (int)p_b.has_skipped);
		}
	}
	// Every node the full layout maps to a box is mapped to the equivalent box in the incremental tree.
	// (A box the builder dropped, white space nothing shows, is not among them: where it is made at all is the business of the builder, task 697.)
	HashSet<BoxId> dropped_a, dropped_b;
	for (const KeyValue<BoxId, LocalVector<BoxId>> &kv : p_a.dropped_children) {
		for (BoxId d : kv.value) {
			dropped_a.insert(d);
		}
	}
	for (const KeyValue<BoxId, LocalVector<BoxId>> &kv : p_b.dropped_children) {
		for (BoxId d : kv.value) {
			dropped_b.insert(d);
		}
	}
	for (const NodeBoxMap::Pair &kv : p_b.node_to_box) {
		if (dropped_b.has(kv.value)) {
			continue;
		}
		const BoxId *m = p_a.node_to_box.getptr(kv.key);
		if (!m || dropped_a.has(*m) || p_a.boxes[*m].node != p_b.boxes[kv.value].node) {
			return vformat("node_to_box of node %d differs", (int)kv.key);
		}
	}
	for (const NodeBoxMap::Pair &kv : p_a.node_to_box) {
		if (dropped_a.has(kv.value)) {
			continue;
		}
		const BoxId *m = p_b.node_to_box.getptr(kv.key);
		if (!m || dropped_b.has(*m)) {
			return vformat("node_to_box has a stale node %d", (int)kv.key);
		}
	}
	(void)visited;
	return String();
}

TEST_CASE("[HtmlUI][Perf] incremental layout equals a full layout") {
	Page page;
	page.update(true);
	REQUIRE(page.tree.retained);

	auto check = [&](const String &p_what) {
		LayoutTree fresh;
		LayoutEngine engine;
		engine.layout(page.dom, page.result, page.viewport, fresh);
		const String diff = compare_trees(page.tree, fresh);
		CHECK_MESSAGE(diff.is_empty(), p_what, ": ", diff);
	};
	auto class_of = [&](const char *p_id, const char *p_class) {
		page.dom.set_attribute(page.id(p_id), "class", p_class);
		page.update();
	};

	int incremental = 0;
	uint32_t seen = page.tree.incremental_layouts;
	auto step = [&](const String &p_what) {
		check(p_what);
		incremental += page.tree.incremental_layouts - seen;
		seen = page.tree.incremental_layouts;
	};

	for (int o = 0; o < (int)(sizeof(OPS) / sizeof(OPS[0])); o++) {
		for (int i = 0; i < 4; i++) {
			run_op(page, o, i);
			step(String("op ") + OPS[o].key + " #" + itos(i));
		}
	}
	class_of("s7", "slot big rare");
	step("slot big");
	class_of("s7", "slot");
	step("slot plain");
	page.dom.set_attribute(page.id("s9"), "style", "width: 70px");
	page.update();
	step("slot wider by inline style");
	page.dom.set_attribute(page.id("s9"), "style", "");
	page.update();
	step("slot width removed");
	{
		NodeId slot = page.id("s11");
		NodeId extra = page.dom.create_element("span");
		page.dom.set_attribute(extra, "class", "count");
		page.dom.append_child(extra, page.dom.create_text("new"));
		page.dom.append_child(slot, extra);
		page.update();
		step("child added to a slot");
		page.dom.destroy_subtree(extra);
		page.update();
		step("child removed from a slot");
	}
	{
		NodeId icon = page.dom.get(page.id("s12")).first_child;
		NodeId t = page.dom.create_text("ab");
		page.dom.append_child(icon, t);
		page.update();
		step("text added to an icon");
		page.dom.set_text(t, "a much longer piece of text that wraps inside the forty pixel icon box");
		page.update();
		step("long text in an icon");
		page.dom.destroy_subtree(t);
		page.update();
		step("text removed");
	}
	class_of("r3", "row hidden");
	step("row hidden");
	class_of("r3", "row");
	step("row shown");
	page.engine.set_inline_property(page.dom, page.id("hpfill"), StringName("width"), "20%");
	page.update();
	step("bar fill width");
	page.dom.set_attribute(page.id("hpval"), "class", "value accent small");
	page.update();
	step("hud value font size");
	page.dom.set_state(page.id("s20"), STATE_HOVER, true);
	page.update();
	step("hover on");
	page.dom.set_state(page.id("s20"), STATE_HOVER, false);
	page.update();
	step("hover off");
	page.dom.set_state(page.id("s199"), STATE_HOVER, true);
	page.update();
	step("hover on the last slot");
	page.dom.set_state(page.id("s199"), STATE_HOVER, false);
	page.update();
	CHECK_MESSAGE(incremental >= 10, "too few updates took the incremental path");
	print_line(vformat("incremental layout checked: %d incremental layouts, %d full", incremental, (int)page.tree.full_layouts));
}

// A layout of confined regions settles the scrollable overflow, the scroll sizes and the hit ink of the regions and of the boxes above them
// (FlowCtx::finish_regions()), where a full layout walks every box: they must come out the same.
TEST_CASE("[HtmlUI][Perf][Incremental] a region layout settles the overflow a full walk settles") {
	const String css = R"(
body { margin: 0; font-family: PerfInter; font-size: 14px; }
.wrap { width: 600px; }
.sc { width: 300px; height: 150px; overflow: auto; }
.row { display: flex; width: 280px; height: 40px; }
.plain { display: flex; width: 600px; height: 50px; }
.slot { display: flow-root; width: 60px; height: 40px; flex: none; }
.blk { display: flow-root; width: 200px; height: 40px; }
.clip { overflow: hidden; }
.persp { width: 200px; height: 60px; perspective: 300px; }
.tall { width: 20px; height: 500px; }
.far { margin-left: 400px; width: 20px; height: 20px; }
.xf { width: 10px; height: 10px; transform: translate(50px, 200px); }
.px { width: 30px; height: 30px; transform: rotateY(60deg); }
.moved { position: relative; left: 30px; top: 20px; width: 20px; height: 20px; }
.inner { overflow: auto; width: 40px; height: 30px; }
.stk { position: sticky; top: 0; width: 50px; height: 10px; }
.cvh { content-visibility: hidden; width: 50px; height: 20px; contain-intrinsic-size: 50px 20px; }
.cva { content-visibility: hidden; width: 50px; contain-intrinsic-size: auto 40px; }
)";
	const String html = R"(
<div class="wrap">
  <div id="sc" class="sc">
    <div class="stk" id="stk"></div>
    <div class="row" id="r1"><div class="slot" id="a1"></div><div class="slot" id="a2"></div><div class="slot" id="a3"></div></div>
    <div class="row" id="r2"><div class="slot" id="b1"></div><div class="slot" id="b2"></div></div>
  </div>
  <div class="plain" id="pl"><div class="slot" id="c1"></div><div class="slot clip" id="c2"></div></div>
  <div class="persp" id="ps"><div class="blk" id="p1"></div></div>
  <div class="blk" id="d1"></div>
  <div class="cvh" id="cv0"><span>skipped content</span></div>
</div>
)";
	Page page(html, css);
	page.update(true);
	REQUIRE(page.tree.retained);

	uint32_t regions = page.tree.region_layouts;
	auto check = [&](const String &p_what) {
		LayoutTree fresh;
		LayoutEngine engine;
		engine.layout(page.dom, page.result, page.viewport, fresh);
		const String diff = compare_trees(page.tree, fresh);
		CHECK_MESSAGE(diff.is_empty(), p_what, ": ", diff);
	};
	auto add = [&](const char *p_parent, const char *p_class) {
		const NodeId n = page.dom.create_element("div");
		page.dom.set_attribute(n, "class", p_class);
		page.dom.append_child(page.id(p_parent), n);
		page.update();
		return n;
	};
	auto drop = [&](NodeId p_node) {
		page.dom.destroy_subtree(p_node);
		page.update();
	};
	// A sticky box is moved by scrolling (what the view applies after each layout) and put back before the next one.
	page.tree.boxes[page.tree.node_to_box[page.id("sc")]].scroll_offset = Vector2(0, 30);
	page.layout.apply_sticky_offsets(page.dom, page.result, page.tree);
	REQUIRE(page.tree.boxes[page.tree.node_to_box[page.id("stk")]].rare().sticky_shift.y > 0.0f);
	const NodeId tall = add("a1", "tall");
	check("a tall child in a slot of the scroll container (a sticky box put back)");
	CHECK(page.tree.boxes[page.tree.node_to_box[page.id("sc")]].scroll_size.y > 400.0f);
	drop(tall);
	check("the tall child removed");
	CHECK(page.tree.boxes[page.tree.node_to_box[page.id("sc")]].scroll_size.y < 160.0f);
	const NodeId far_child = add("b1", "far");
	check("a child far to the right");
	CHECK(page.tree.boxes[page.tree.node_to_box[page.id("sc")]].scroll_size.x > 400.0f);
	const NodeId xf = add("a2", "xf");
	check("a transformed child");
	const NodeId doc_tall = add("c1", "tall");
	check("a tall child that grows the document");
	CHECK(page.tree.document_scroll_size.y > 0.0f);
	drop(doc_tall);
	check("the document's growth removed");
	const NodeId clipped = add("c2", "tall");
	check("a tall child in a clipping slot");
	drop(clipped);
	check("and removed");
	const NodeId persp = add("p1", "px");
	check("a child of a perspective parent");
	drop(persp);
	check("and removed");
	const NodeId moved = add("d1", "moved");
	check("a relatively positioned child");
	drop(moved);
	check("and removed");
	// A scroll container comes into a region and goes out of it again.
	const NodeId inner = add("a3", "inner");
	check("a scroll container in a region");
	const uint32_t with_inner = page.tree.scroll_containers.size();
	const NodeId in_tall = [&] {
		const NodeId n = page.dom.create_element("div");
		page.dom.set_attribute(n, "class", "tall");
		page.dom.append_child(inner, n);
		page.update();
		return n;
	}();
	check("its content grows");
	drop(in_tall);
	check("its content removed");
	drop(inner);
	check("the scroll container removed");
	CHECK(page.tree.scroll_containers.size() == with_inner - 1);
	// Boxes of content-visibility come into a region, and go out of it.
	const NodeId cvh = add("b2", "cvh");
	check("a content-visibility: hidden box in a region");
	const NodeId beside = add("b1", "tall");
	check("a change beside a content-visibility box of the same region");
	drop(beside);
	check("and undone");
	const NodeId cva = add("a3", "cva");
	check("a box that remembers its size in a region");
	CHECK(page.tree.cv_boxes.size() >= 3);
	drop(cvh);
	check("the hidden box removed");
	drop(cva);
	check("the remembering box removed");
	drop(xf);
	check("the transformed child removed");
	drop(far_child);
	check("the far child removed");
	CHECK_MESSAGE(page.tree.region_layouts - regions >= 10, "too few updates were laid out as regions");
	print_line(vformat("region overflow checked: %d region layouts, %d full layouts", (int)(page.tree.region_layouts - regions), (int)page.tree.full_layouts));
}

// A page with a border-collapse table lays out in full: the collapsed borders are resolved for a whole table from its cells.
TEST_CASE("[HtmlUI][Perf][Incremental] a page with a collapsed table lays out in full") {
	Page page(R"(<div class="w"><table class="ct" id="t"><tr><td id="t1">a</td><td id="t2">b</td></tr></table><div class="blk" id="x"></div></div>)", R"(
body { margin: 0; font-family: PerfInter; font-size: 14px; }
.w { width: 400px; }
.ct { border-collapse: collapse; }
td { border: 3px solid #333; padding: 2px; }
.blk { display: flow-root; width: 100px; height: 20px; }
)");
	page.update(true);
	REQUIRE(page.tree.retained);
	CHECK(page.tree.has_collapsed_tables);
	const uint32_t incremental = page.tree.incremental_layouts;
	page.dom.set_text(page.dom.get(page.id("t1")).first_child, "a much longer cell text");
	page.update();
	CHECK(page.relaid_out);
	CHECK_MESSAGE(page.tree.incremental_layouts == incremental, "a page with a collapsed table took the incremental path");
	LayoutTree fresh;
	LayoutEngine engine;
	engine.layout(page.dom, page.result, page.viewport, fresh);
	CHECK_MESSAGE(compare_trees(page.tree, fresh).is_empty(), compare_trees(page.tree, fresh));
}

// ---- An incremental paint must record what a fresh paint records.

TEST_CASE("[HtmlUI][Perf] incremental paint records what a fresh paint records") {
	Page page;
	page.paint_enabled = true;
	page.painter.set_record_digest(true);
	page.update(true);
	String error;
	CHECK_MESSAGE(page.painter.check_integrity(error), error);

	const char *keys[] = { "b1", "b2t", "b3", "b5", "b6", "c", "c2", "d", "e", "b5", "b1" };
	int step = 0;
	int cheap = 0;
	for (const char *key : keys) {
		int op = -1;
		for (int o = 0; o < (int)(sizeof(OPS) / sizeof(OPS[0])); o++) {
			if (String(key) == OPS[o].key) {
				op = o;
			}
		}
		REQUIRE(op >= 0);
		for (int iter = 0; iter < 3; iter++) {
			run_op(page, op, iter);
			const String where = vformat("%s, run %d (step %d)", key, iter, step++);
			CHECK_MESSAGE(page.painter.check_integrity(error), (where + ": " + error));
			// A fresh painter records the same display list from nothing.
			CanvasPainter fresh;
			fresh.set_record_digest(true);
			RID fresh_item = RenderingServer::get_singleton()->canvas_item_create();
			fresh.replay(page.tree, page.display_list, fresh_item);
			CHECK_MESSAGE(page.painter.get_recorded_digest() == fresh.get_recorded_digest(), (where + ": the incremental paint differs from a fresh one"));
			CHECK_MESSAGE(fresh.check_integrity(error), (where + ": fresh: " + error));
			if (page.painter.get_stats().created * 4 < fresh.get_stats().created) {
				cheap++;
			}
			fresh.clear();
			RenderingServer::get_singleton()->free_rid(fresh_item);
		}
	}
	// Edits that paint only a little record only a little: hover, class toggles and text changes of a fixed size box.
	CHECK_MESSAGE(cheap >= 12, vformat("only %d of the edits recorded under a quarter of the items", cheap));
}

// A painter fed the same list twice records nothing the second time, and a changed list re-records only what changed.
TEST_CASE("[HtmlUI][Perf] painter keeps what did not change") {
	Page page;
	page.paint_enabled = true;
	page.update(true);
	const CanvasPainter::Stats first = page.painter.get_stats();
	page.painter.replay(page.tree, page.display_list, page.canvas_item);
	CHECK(page.painter.get_stats().created == 0);
	CHECK_FALSE(page.painter.get_stats().uploaded);
	page.dom.set_state(page.id("r60"), STATE_HOVER, true);
	page.update();
	const CanvasPainter::Stats hover = page.painter.get_stats();
	CHECK(hover.created + hover.rows_rewritten > 0); // a row's hover is a colour: its op row is rewritten in place and no item is recorded
	CHECK(hover.created * 2 < first.created);
	CHECK_FALSE(hover.full);
	CHECK(hover.uploaded);
	// Everything again from scratch when asked to.
	page.painter.replay(page.tree, page.display_list, page.canvas_item, true);
	CHECK(page.painter.get_stats().full);
	CHECK(page.painter.get_stats().created == first.created);
}

// The game UI document in an HtmlView takes the incremental paths too (the Page above is the same work without the view).
TEST_CASE("[HtmlUI][Perf] HtmlView takes the incremental layout on the game UI document") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(1280, 720));
	view->add_stylesheet_string(build_css().replace("PerfInter", "sans-serif"));
	view->load_html_string("<html><body>" + build_html() + "</body></html>");
	view->update_now();
	view->update_now();
	const LayoutTree &tree = view->get_layout_tree();
	Ref<HtmlElement> score = view->get_element_by_id("score");
	Ref<HtmlElement> slot = view->get_element_by_id("s44");
	for (int i = 0; i < 6; i++) {
		const uint32_t before = tree.incremental_layouts;
		score->set_text_content(String::num_int64(1000 + i * 37));
		view->update_now();
		CHECK_MESSAGE(tree.incremental_layouts == before + 1, vformat("score text change %d was laid out in full", i));
		const uint32_t before2 = tree.incremental_layouts;
		slot->toggle_class("big");
		view->update_now();
		CHECK_MESSAGE(tree.incremental_layouts == before2 + 1, vformat("slot class toggle %d was laid out in full", i));
	}
	memdelete(view);
}

// The view's minimum size is measured in a scratch tree that is laid out incrementally too: it must come out as a fresh view's.
TEST_CASE("[HtmlUI][Perf] HtmlView measures its minimum size incrementally and exactly") {
	const String css = "body{margin:0;font:14px sans-serif} .box{width:200px;padding:8px;background:#222} .wide{width:340px} .grow{height:90px} .row{display:flex;gap:4px} p{margin:4px}";
	auto make = [&](const String &p_body) {
		HtmlView *v = memnew(HtmlView);
		v->set_size(Size2(640, 480));
		v->add_stylesheet_string(css);
		v->load_html_string(p_body);
		v->update_now();
		return v;
	};
	HtmlView *view = make("<div id='a' class='box'><span id='t'>score 0</span></div><div id='b' class='box'><div class='row'><span>x</span><span>y</span></div></div><p id='p'>after</p>");
	(void)view->get_combined_minimum_size(); // asks for the size: from here on every layout measures it
	CHECK(view->get_measured_min_size().x > 200.0f);
	view->get_element_by_id("t")->set_text_content("score 12345 and a longer text that makes the box taller");
	view->update_now();
	view->get_element_by_id("a")->add_class("wide");
	view->update_now();
	view->get_element_by_id("b")->add_class("grow");
	view->update_now();
	view->get_element_by_id("t")->set_text_content("again");
	view->update_now();
	HtmlView *fresh = make("<div id='a' class='box wide'><span id='t'>again</span></div><div id='b' class='box grow'><div class='row'><span>x</span><span>y</span></div></div><p id='p'>after</p>");
	(void)fresh->get_combined_minimum_size();
	const Size2 a = view->get_measured_min_size(); // (a control outside the tree does not refresh its cached combined size)
	const Size2 b = fresh->get_measured_min_size();
	CHECK_MESSAGE(a == b, vformat("minimum size %s after edits, %s fresh", String(Variant(a)), String(Variant(b))));
	CHECK(a.x > 300.0f);
	memdelete(view);
	memdelete(fresh);
}

// A view that is as wide as its content needs measures its minimum height from the layout it just made: the same size a second
// layout gives (board task 211).
TEST_CASE("[HtmlUI][Perf] HtmlView at its minimum width derives its minimum size from its own layout") {
	const String css = "body{margin:0;font:14px sans-serif} .box{width:200px;padding:8px;background:#222} .wide{width:260px} .grow{height:90px} .hide{display:none} .row{display:flex;gap:4px} p{margin:4px}";
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(640, 480));
	view->add_stylesheet_string(css);
	// (A standard page: in quirks mode the root and the body fill the view, so its own layout is never the content's height.)
	view->load_html_string("<!DOCTYPE html><div id='a' class='box'><span id='t'>score 0</span></div><div id='b' class='box'><div class='row'><span>x</span><span>y</span></div></div><p id='p'>after</p>");
	view->update_now();
	(void)view->get_combined_minimum_size();
	view->set_size(Size2(view->get_measured_min_size().x, 480));
	view->update_now();
	CHECK(view->get_min_size_derived_count() > 0);
	const uint32_t first = view->get_min_size_derived_count();
	struct Step {
		const char *id;
		const char *cls;
		const char *text;
	};
	const Step steps[] = { { "t", nullptr, "score 12345 and a longer text that makes the box taller" }, { "b", "box grow", nullptr }, { "a", "box hide", nullptr }, { "a", "box", nullptr }, { "t", nullptr, "short" }, { "p", "hide", nullptr }, { "p", "", nullptr }, { "a", "box wide", nullptr }, { "a", "box", nullptr }, { "b", "box", nullptr } };
	int derived_steps = 0;
	for (const Step &st : steps) {
		Ref<HtmlElement> el = view->get_element_by_id(st.id);
		if (st.cls) {
			el->set_attribute("class", st.cls);
		} else {
			el->set_text_content(st.text);
		}
		const uint32_t before = view->get_min_size_derived_count();
		view->update_now();
		derived_steps += view->get_min_size_derived_count() != before ? 1 : 0;
		const Size2 got = view->get_measured_min_size();
		// The same view asked again from scratch: a second layout in the scratch tree.
		const Size2 expected = view->measure_min_size_for_test();
		CHECK_MESSAGE(got == expected, vformat("after %s: minimum size %s, a second layout gives %s", st.id, String(Variant(got)), String(Variant(expected))));
		view->set_size(Size2(expected.x, 480)); // stays as wide as its content
		view->update_now();
	}
	CHECK_MESSAGE(derived_steps >= 3, vformat("only %d steps took the size from the main layout (first %d)", derived_steps, (int)first));
	memdelete(view);

	// A view wider than its content needs: the height at the minimum width is not the layout's, so a second layout measures it.
	HtmlView *wide = memnew(HtmlView);
	wide->set_size(Size2(640, 480));
	wide->add_stylesheet_string("body{margin:0;font:14px sans-serif} p{margin:0}");
	wide->load_html_string("<p id='p'>some words that wrap when the view is narrow but not when it is wide supercalifragilistic</p><p id='q'>tail</p>");
	wide->update_now();
	(void)wide->get_combined_minimum_size();
	const char *texts[] = { "a second paragraph of words that wrap at the minimum width of this view", "short", "and one more that wraps at a narrow width but sits on a line here" };
	const uint32_t derived_before = wide->get_min_size_derived_count();
	for (const char *t : texts) {
		wide->get_element_by_id("p")->set_text_content(t);
		wide->update_now();
		const Size2 got = wide->get_measured_min_size();
		const Size2 expected = wide->measure_min_size_for_test();
		CHECK_MESSAGE(got == expected, vformat("wide view, '%s': minimum size %s, a second layout gives %s", t, String(Variant(got)), String(Variant(expected))));
		CHECK((expected.y > 40.0f || String(t) == "short"));
	}
	CHECK(wide->get_min_size_derived_count() == derived_before);
	memdelete(wide);
}

// ---- Incremental style must give exactly what a full restyle gives.

TEST_CASE("[HtmlUI][Perf] incremental style equals a full restyle") {
	Page page;
	page.update(true);

	int mismatches = 0;
	double clock = 0.0;
	auto check = [&](const String &p_what) {
		// Transitions that started are run to their end, so the styles on show are the computed ones.
		clock += 100.0;
		page.engine.animate(page.dom, page.result, clock);
		page.engine.settle_custom_maps(page.dom, page.result); // (the elements below a subtree no element of which read a changed custom property keep the old map until a walk reaches them)
		// A second engine restyles the same DOM from scratch; the DOM's dirty bits it touches are put back afterwards.
		StyleEngine fresh_engine;
		StyleResult fresh;
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &page.sheet;
		sheets.push_back(e);
		fresh_engine.set_sheets(sheets);
		MediaEnvironment env;
		env.viewport_size = page.viewport;
		fresh_engine.set_environment(env);
		LocalVector<int32_t> inc_slot;
		inc_slot.resize(page.dom.size());
		for (uint32_t i = 0; i < page.dom.size(); i++) {
			inc_slot[i] = page.dom.is_alive(i) ? page.dom.get(i).style_index : -1;
		}
		fresh_engine.update(page.dom, fresh, true);
		for (uint32_t i = 0; i < page.dom.size(); i++) {
			if (!page.dom.is_alive(i)) {
				continue;
			}
			const int32_t fresh_slot = page.dom.get(i).style_index;
			page.dom.get_mut(i).style_index = inc_slot[i];
			page.dom.get_mut(i).dirty &= ~(DIRTY_LAYOUT | DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST | DIRTY_PAINT | DIRTY_STYLE | DIRTY_CHILD_STYLE);
			if (page.dom.get(i).type != NODE_ELEMENT) {
				continue;
			}
			const ComputedStyle *a = (inc_slot[i] >= 0 && inc_slot[i] < page.result.styles.size()) ? &page.result.styles[inc_slot[i]] : nullptr;
			const ComputedStyle *b = (fresh_slot >= 0 && fresh_slot < fresh.styles.size()) ? &fresh.styles[fresh_slot] : nullptr;
			if ((a != nullptr) != (b != nullptr)) {
				if (mismatches < 5) {
					mismatches++;
					MESSAGE(p_what, ": node ", (int)i, " <", String(page.dom.get(i).tag), "> styled in ", a ? "incremental" : "fresh", " only");
					CHECK_MESSAGE(false, p_what);
				}
				continue;
			}
			if (!a) {
				continue; // Inside a display: none subtree: neither engine stores a style.
			}
			if (css_diff_styles(*a, *b) != 0 && mismatches < 5) {
				mismatches++;
				MESSAGE(p_what, ": node ", (int)i, " <", String(page.dom.get(i).tag), " class=", String(" ").join(Vector<String>()), "> styles differ, diff bits ", (int)css_diff_styles(*a, *b));
				CHECK_MESSAGE(false, p_what);
			}
		}
		// The first engine's per-slot bookkeeping is untouched; the next update continues from its own state.
	};

	for (int o = 0; o < (int)(sizeof(OPS) / sizeof(OPS[0])); o++) {
		for (int i = 0; i < 4; i++) {
			run_op(page, o, i);
			check(String("op ") + OPS[o].key + " #" + itos(i));
		}
	}
	page.dom.set_attribute(page.id("hpval"), "class", "value accent small");
	page.update();
	check("class on a value");
	page.dom.set_attribute(page.id("s5"), "class", "slot theme-b");
	page.update();
	check("a custom property set by a class");
	page.dom.set_attribute(page.id("s5"), "class", "slot");
	page.update();
	check("and removed again");
	page.dom.set_attribute(page.root_element(), "class", "theme-b");
	page.update();
	check("theme class on the root");
	page.dom.set_attribute(page.root_element(), "class", "");
	page.update();
	check("theme class removed");
	page.dom.set_state(page.id("s30"), STATE_HOVER, true);
	page.update();
	check("hover");
	page.dom.set_state(page.id("s30"), STATE_HOVER, false);
	page.update();
	check("hover off");
}

// A state flipped on an element and its ancestors, with rules that read the state from a compound that is not the subject
// (`.a:hover .b`...): the style engine restyles only what such a rule can reach, and must still give what a full restyle gives.
TEST_CASE("[HtmlUI][Perf] incremental style equals a full restyle: state on the ancestor chain") {
	const String html = "<html><body><div id='r'>"
						"<div id='a1' class='a'><span id='s1' class='b'><i id='c1' class='c'></i><i id='c1b' class='c'></i></span><span id='s2' class='b'></span><p id='p1' class='b'></p></div>"
						"<div id='a2' class='a'><div id='in' class='x'><b id='bb' class='b'><i id='c2' class='c'></i></b></div></div>"
						"<div id='sib' class='b'></div><div id='sib2' class='x'></div></div><div id='other' class='b'></div></body></html>";
	// Each rule alone (so that no other rule's wider invalidation hides a miss), then all of them together.
	Vector<String> sheets_css;
	sheets_css.push_back(".a:hover .b { width: 11px }");
	sheets_css.push_back(".a:hover > .b { margin-left: 3px }");
	sheets_css.push_back(".a:hover + .b { padding-left: 4px }");
	sheets_css.push_back(".a:hover ~ .b { padding-top: 5px }");
	sheets_css.push_back(".a:hover ~ .x { padding-right: 6px }");
	sheets_css.push_back(":hover > i { min-width: 7px }");
	sheets_css.push_back(".a:hover .b .c { margin-top: 9px }");
	sheets_css.push_back(":is(.a:hover) .b { margin-bottom: 2px }");
	sheets_css.push_back(":not(:hover) .b { min-height: 6px }");
	sheets_css.push_back(".a:focus .b { max-width: 50px }");
	sheets_css.push_back(".x:hover > .b { min-width: 13px }");
	sheets_css.push_back(".a:hover + .b .c { margin-right: 8px }");
	sheets_css.push_back(":hover > * { max-height: 70px }");
	sheets_css.push_back("#in:hover .c { border-top-width: 3px; border-top-style: solid }");
	sheets_css.push_back("div:hover b { margin-top: 4px } .a:hover + * { margin-top: 5px }");
	String all;
	for (const String &s : sheets_css) {
		all += s + " ";
	}
	sheets_css.push_back(all);

	for (const String &css : sheets_css) {
		Dom dom;
		StyleEngine engine;
		StyleResult result;
		CssStyleSheetData sheet;
		html_parse_document(html, dom);
		css_parse_stylesheet(css, sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry se;
		se.sheet = &sheet;
		sheets.push_back(se);
		engine.set_sheets(sheets);
		MediaEnvironment env;
		engine.set_environment(env);
		engine.update(dom, result, true);

		auto chain = [&](const char *p_id, uint16_t p_bit, bool p_on) {
			for (NodeId n = dom.get_element_by_id(StringName(p_id)); n != INVALID_NODE && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
				dom.set_state(n, p_bit, p_on);
			}
		};
		auto check = [&](const String &p_what) {
			engine.update(dom, result);
			StyleEngine fresh_engine;
			StyleResult fresh;
			fresh_engine.set_sheets(sheets);
			fresh_engine.set_environment(env);
			// The second engine styles the same DOM, which keeps the slot of each node in the one result it was styled by: the slots
			// of the incremental result are put back afterwards.
			LocalVector<int32_t> inc_slot;
			inc_slot.resize(dom.size());
			for (uint32_t i = 0; i < dom.size(); i++) {
				inc_slot[i] = dom.is_alive(i) ? dom.get(i).style_index : -1;
			}
			fresh_engine.update(dom, fresh, true);
			int bad = 0;
			for (uint32_t i = 0; i < dom.size(); i++) {
				if (!dom.is_alive(i) || dom.get(i).type != NODE_ELEMENT) {
					continue;
				}
				const ComputedStyle *a = result.styles.get_or_null(inc_slot[i]);
				const ComputedStyle *b = fresh.get(dom, i);
				REQUIRE(a != nullptr);
				REQUIRE(b != nullptr);
				if (css_diff_styles(*a, *b) != 0) {
					bad++;
					MESSAGE(css, " | ", p_what, ": <", String(dom.get(i).tag), " id=", String(dom.get(i).id), "> differs, diff bits ", (int)css_diff_styles(*a, *b));
				}
			}
			CHECK_MESSAGE(bad == 0, css, " | ", p_what);
			for (uint32_t i = 0; i < dom.size(); i++) {
				if (dom.is_alive(i)) {
					dom.get_mut(i).style_index = inc_slot[i];
					dom.get_mut(i).dirty &= ~(DIRTY_LAYOUT | DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST | DIRTY_PAINT | DIRTY_STYLE | DIRTY_CHILD_STYLE);
				}
			}
		};
		const char *targets[] = { "a1", "c1", "s2", "p1", "a2", "in", "bb", "c2", "sib", "other", "r" };
		for (const char *id : targets) {
			chain(id, STATE_HOVER, true);
			check(String("hover on ") + id);
			chain(id, STATE_HOVER, false);
			check(String("hover off ") + id);
		}
		// Hover moving from one chain to another in one update.
		chain("c1", STATE_HOVER, true);
		check("hover c1");
		chain("c1", STATE_HOVER, false);
		chain("bb", STATE_HOVER, true);
		check("hover moved to bb");
		chain("bb", STATE_HOVER, false);
		chain("a1", STATE_FOCUS, true);
		check("focus on a1");
		chain("a1", STATE_FOCUS, false);
		check("focus off a1");
		// A state and a class flipping together.
		dom.set_state(dom.get_element_by_id("a1"), STATE_HOVER, true);
		dom.set_attribute(dom.get_element_by_id("a1"), "class", "a q");
		check("hover and class on a1");
		dom.set_attribute(dom.get_element_by_id("a1"), "class", "a");
		dom.set_state(dom.get_element_by_id("a1"), STATE_HOVER, false);
		check("and back");
	}
}

// The same through the HtmlView: edits through the element handles lay out incrementally and dump what a fresh view dumps.
TEST_CASE("[HtmlUI][Perf] HtmlView lays out edits incrementally and exactly") {
	const String css = "body{margin:0;font:14px sans-serif} .panel{width:200px;height:60px;overflow:hidden;background:#222} .row{display:flex;gap:4px} .tip{display:none;position:absolute;width:80px} .panel:hover .tip{display:block} .panel{position:relative} .wide{width:300px}";
	const String body = "<div id='a' class='panel'><span id='t'>score 0</span><div class='tip'>tip</div></div><div id='b' class='panel'><div class='row'><span>x</span><span>y</span></div></div><p id='p'>after</p>";
	auto make = [&](const String &p_body) {
		HtmlView *v = memnew(HtmlView);
		v->set_size(Size2(640, 480));
		v->add_stylesheet_string(css);
		v->load_html_string(p_body);
		v->update_now();
		return v;
	};
	HtmlView *view = make(body);
	Ref<HtmlElement> t = view->get_element_by_id("t");
	t->set_text_content("score 12345 and a longer text that has to wrap inside the panel box");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->add_class("wide");
	view->update_now();
	Ref<HtmlElement> b = view->get_element_by_id("b");
	b->get_first_child()->append_child(view->create_element("span"));
	view->update_now();
	t->set_text_content("again");
	view->update_now();

	String final_body = "<div id='a' class='panel wide'><span id='t'>again</span><div class='tip'>tip</div></div><div id='b' class='panel'><div class='row'><span>x</span><span>y</span><span></span></div></div><p id='p'>after</p>";
	HtmlView *fresh = make(final_body);
	const Dictionary d1 = view->dump_layout();
	const Dictionary d2 = fresh->dump_layout();
	CHECK_MESSAGE(d1.hash() == d2.hash(), "the incrementally updated view dumps another layout than a fresh one");
	memdelete(view);
	memdelete(fresh);
}

TEST_CASE("[HtmlUI][Perf] game UI of about 1,100 elements") {
	const String enabled = OS::get_singleton()->get_environment("HTML_UI_PERF");
	if (enabled != "1") {
		return;
	}
	const int RUNS = 50;

	Page page;
	int elements = 0;
	for (uint32_t i = 0; i < page.dom.size(); i++) {
		elements += page.dom.is_alive(i) && page.dom.get(i).type == NODE_ELEMENT ? 1 : 0;
	}

#if defined(__linux__) && !defined(__ANDROID__)
	const String prof = OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE");
	if (!prof.is_empty()) {
		for (int o = 0; o < (int)(sizeof(OPS) / sizeof(OPS[0])); o++) {
			if (prof == OPS[o].key) {
				page.update(true);
				page.update();
				profile(page, o, OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE_OUT"));
				return;
			}
		}
	}
#endif

	print_line("");
	print_line("html_ui perf: median of 50 runs, milliseconds, native single thread (G3 target: 0.6 ms native = 2 ms wasm)");
	print_line("| operation                                            |    total |    style |   layout |    build |    paint | layouts of 50    |");
	print_line("|------------------------------------------------------|----------|----------|----------|----------|----------|------------------|");
	print_line(vformat("elements: %d, rules: %d", elements, page.sheet.rules.size()));

	page.paint_enabled = true;
	page.update(true);
	for (int o = 0; o < (int)(sizeof(OPS) / sizeof(OPS[0])); o++) {
		Sample s;
		for (int i = 0; i < RUNS; i++) {
			run_op(page, o, i);
			s.add(page);
		}
		print_row(OPS[o].name, s, OPS[o].target_ms);
		page.update();
	}
	print_line("");
}

// A leaderboard of alike rows: the case style sharing is for (a list of 2,000 <li>s, 4 cells each, zebra striped).
static String build_list_html(int p_rows) {
	String h = "<ul id='board'>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<li class='entry%s' id='e%d' data-rank='%d'><span class='rank'>%d</span><span class='who'>Player %d</span><span class='score'>%d</span><span class='badge'>x</span></li>", i % 7 == 0 ? " me" : "", i, i, i + 1, i, 100000 - i * 7);
	}
	h += "</ul>";
	return h;
}

static String build_list_css() {
	return R"(
:root { --accent: #ffb000; }
body { margin: 0; font-family: PerfInter; font-size: 14px; color: #e8ecf4; background: #0d1017; }
#board { list-style: none; margin: 0; padding: 8px; width: 600px; background: #1d2330; }
.entry { display: flex; flex-direction: row; align-items: center; height: 28px; padding: 0 8px; border-bottom: 1px solid #263044; }
.entry:nth-child(odd) { background: #181e2b; }
.entry:hover { background: #26304a; }
.entry.me { color: var(--accent); font-weight: bold; }
.entry:first-child { border-top: 1px solid #44506c; }
.rank { width: 48px; color: #8a93a8; }
.who { flex: 1 1 auto; }
.score { width: 80px; text-align: right; }
.badge { width: 16px; height: 16px; margin-left: 8px; background: #3a4560; border-radius: 8px; }
.entry.tall { height: 40px; }
.entry.gone { display: none; }
)";
}

// Cold style and layout of whole pages, the numbers of gate G3 (1,000 elements in 2 ms in a wasm export). Not skipped by
// the environment variable: it only prints when HTML_UI_PERF=1 and otherwise just runs the pass once.
TEST_CASE("[HtmlUI][Perf] cold style and layout of a game UI and of a 2,000 row list") {
	const bool print = OS::get_singleton()->get_environment("HTML_UI_PERF") == "1";
	const int RUNS = print ? 40 : 1;
	for (int which = 0; which < 2; which++) {
		Page page = which == 0 ? Page() : Page(build_list_html(2000), build_list_css());
		int elements = 0;
		for (uint32_t i = 0; i < page.dom.size(); i++) {
			elements += page.dom.is_alive(i) && page.dom.get(i).type == NODE_ELEMENT ? 1 : 0;
		}
		page.update(true); // Warm: fonts, text shaping.
		page.engine.reset_sharing_stats();
		page.update(true);
		const StyleEngine::SharingStats sharing = page.engine.get_sharing_stats();
		LocalVector<double> style, total, cpu_style, cpu_total;
		for (int i = 0; i < RUNS; i++) {
			page.update(true);
			style.push_back(page.t_style);
			total.push_back(page.t_style + page.t_layout);
			cpu_style.push_back(page.c_style);
			cpu_total.push_back(page.c_style + page.c_layout);
		}
		if (print) {
			print_line(vformat("cold pass, %s: %d elements, style %.3f ms, style + layout %.3f ms; thread CPU time: style %.3f ms, style + layout %.3f ms (median of %d); %d elements took a shared style, %d ran the cascade", which == 0 ? "game UI" : "2,000 row list", elements, Sample::median(style) / 1000.0, Sample::median(total) / 1000.0, Sample::median(cpu_style) / 1000.0, Sample::median(cpu_total) / 1000.0, RUNS, (int)sharing.shared, (int)sharing.cascaded));
		}
	}
}

// Edits of the 2,000 row list (10,004 elements): the owner of every change here has 2,000 children (board task 208).
struct ListOp {
	const char *name;
	const char *key;
};

static const ListOp LIST_OPS[] = {
	{ "l1 row class toggled: bold, colour (text widths change)", "l1" },
	{ "l2 row height changed", "l2" },
	{ "l3 row hidden, shown again", "l3" },
	{ "l4 text of a cell changed", "l4" },
	{ "l5 an <li> appended to the <ul> and taken from it", "l5" },
};

static void run_list_op(Page &p_page, int p_op, int p_iter) {
	const String key = LIST_OPS[p_op].key;
	if (key == "l1") {
		p_page.dom.set_attribute(p_page.id("e10"), "class", (p_iter & 1) == 0 ? "entry" : "entry me");
	} else if (key == "l2") {
		p_page.dom.set_attribute(p_page.id("e1000"), "class", (p_iter & 1) == 0 ? "entry tall" : "entry");
	} else if (key == "l3") {
		p_page.dom.set_attribute(p_page.id("e1500"), "class", (p_iter & 1) == 0 ? "entry gone" : "entry");
	} else if (key == "l5") {
		const NodeId board = p_page.id("board");
		const NodeId li = p_page.dom.create_element("li");
		p_page.dom.set_attribute(li, "class", "entry");
		p_page.dom.append_child(board, li);
		p_page.update();
		p_page.dom.destroy_subtree(li);
	} else if (key == "l4") {
		NodeId text = p_page.dom.get(p_page.dom.get(p_page.dom.get(p_page.id("e700")).first_child).next_sibling).first_child;
		p_page.dom.set_text(text, vformat("Player %d", 9000 + p_iter));
	}
	p_page.update();
}

TEST_CASE("[HtmlUI][Perf] edits of a 2,000 row list equal a full layout") {
	Page page(build_list_html(2000), build_list_css());
	page.update(true);
	for (int o = 0; o < (int)(sizeof(LIST_OPS) / sizeof(LIST_OPS[0])); o++) {
		for (int i = 0; i < 3; i++) {
			run_list_op(page, o, i);
			LayoutTree fresh;
			LayoutEngine engine;
			engine.layout(page.dom, page.result, page.viewport, fresh);
			const String diff = compare_trees(page.tree, fresh);
			CHECK_MESSAGE(diff.is_empty(), vformat("list op %s #%d: %s", LIST_OPS[o].key, i, diff));
		}
	}
}

TEST_CASE("[HtmlUI][Perf] list edits timing") {
	if (OS::get_singleton()->get_environment("HTML_UI_PERF") != "1") {
		return;
	}
	Page page(build_list_html(2000), build_list_css());
	page.update(true);
	page.update(true);
#if defined(__linux__) && !defined(__ANDROID__)
	{
		const String prof = OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE");
		if (prof == "v1") {
			for (int o = 0; o < (int)(sizeof(OPS) / sizeof(OPS[0])); o++) {
				if (String(OPS[o].key) == "v1") {
					profile(page, o, OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE_OUT"));
					return;
				}
			}
		}
		for (int o = 0; o < (int)(sizeof(LIST_OPS) / sizeof(LIST_OPS[0])); o++) {
			if (prof == LIST_OPS[o].key) {
				profile_fn([&](int p_iter) { run_list_op(page, o, p_iter); }, OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE_OUT"));
				return;
			}
		}
	}
#endif
	print_line("");
	print_line("html_ui perf, 2,000 row list: median of 30 runs, milliseconds");
	print_line("| operation                                            |    total |    style |   layout |    build |    paint | layouts of 30    |");
	for (int o = 0; o < (int)(sizeof(LIST_OPS) / sizeof(LIST_OPS[0])); o++) {
		Sample s;
		for (int i = 0; i < 30; i++) {
			run_list_op(page, o, i);
			s.add(page);
		}
		print_row(LIST_OPS[o].name, s);
		page.update();
	}
	print_line("");
}

// What a view costs per edit with and without the control's minimum size being measured (board task 211): the second layout.
TEST_CASE("[HtmlUI][Perf] HtmlView update with the minimum size measured") {
	if (OS::get_singleton()->get_environment("HTML_UI_PERF") != "1") {
		return;
	}
	struct Edit {
		const char *name;
		const char *id;
		const char *cls_on;
		const char *cls_off;
	};
	struct Doc {
		const char *name;
		String html;
		String css;
		Vector<Edit> edits;
	};
	Doc docs[2];
	docs[0].name = "game UI";
	docs[0].html = "<html><body>" + build_html() + "</body></html>";
	docs[0].css = build_css().replace("PerfInter", "sans-serif");
	docs[0].edits.push_back({ "slot class (paint only)", "s43", "slot selected", "slot" });
	docs[0].edits.push_back({ "slot big (confined)", "s44", "slot big", "slot" });
	docs[0].edits.push_back({ "slot margin (200 slot grid owner)", "s45", "slot wide", "slot" });
	docs[0].edits.push_back({ "row height (100 row list owner)", "r61", "row tall", "row" });
	docs[0].edits.push_back({ "row hidden", "r62", "row hidden", "row" });
	docs[1].name = "2,000 row list";
	docs[1].html = "<html><body>" + build_list_html(2000) + "</body></html>";
	docs[1].css = build_list_css().replace("PerfInter", "sans-serif");
	docs[1].edits.push_back({ "row bold (text widths change)", "e10", "entry me", "entry" });
	docs[1].edits.push_back({ "row height", "e1000", "entry tall", "entry" });
	docs[1].edits.push_back({ "row hidden", "e1500", "entry gone", "entry" });
	print_line("");
	print_line("html_ui perf, HtmlView::update_now(): median of 30 runs, milliseconds (native)");
	print_line("| page / edit                                          | min size measured | not measured |");
	for (int d = 0; d < 2; d++) {
		for (int e = 0; e < docs[d].edits.size(); e++) {
			double med[2] = { 0, 0 };
			for (int mode = 0; mode < 2; mode++) {
				HtmlView *view = memnew(HtmlView);
				view->set_size(Size2(1280, 720));
				view->set_content_minimum_size(mode == 0);
				view->add_stylesheet_string(docs[d].css);
				view->load_html_string(docs[d].html);
				view->update_now();
				if (mode == 0) {
					(void)view->get_combined_minimum_size();
				}
				Ref<HtmlElement> el = view->get_element_by_id(docs[d].edits[e].id);
				LocalVector<double> times;
				for (int i = 0; i < 34; i++) {
					el->set_attribute("class", (i & 1) == 0 ? docs[d].edits[e].cls_on : docs[d].edits[e].cls_off);
					const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
					view->update_now();
					if (i >= 4) {
						times.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
					}
				}
				med[mode] = Sample::median(times) / 1000.0;
				memdelete(view);
			}
			print_line(vformat("| %-8s %-43s | %17.3f | %12.3f |", docs[d].name, docs[d].edits[e].name, med[0], med[1]));
		}
	}
	print_line("");
}

// Pointer input on a page of 5,000 rows (task 229): a hit test, a wheel notch and a mouse move each cost what the page has to walk, so the
// cost shows only on a long page. Prints the numbers when HTML_UI_PERF=1; always checks that input does not run a full pass.
static Ref<InputEventMouseButton> perf_wheel(const Vector2 &p_pos) {
	Ref<InputEventMouseButton> b;
	b.instantiate();
	b->set_position(p_pos);
	b->set_button_index(MouseButton::WHEEL_DOWN);
	b->set_pressed(true);
	return b;
}

static Ref<InputEventMouseMotion> perf_motion(const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> m;
	m.instantiate();
	m->set_position(p_pos);
	return m;
}

TEST_CASE("[HtmlUI][Perf] pointer input on a 5,000 row page") {
	const bool print = OS::get_singleton()->get_environment("HTML_UI_PERF") == "1";
	const int ROWS = print ? 5000 : 500;
	for (int which = 0; which < 2; which++) {
		// 0: the document scrolls; 1: a scroll container does.
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(800, 600));
		view->add_stylesheet_string(build_list_css().replace("PerfInter", "sans-serif") + (which == 1 ? " html,body{height:100%;overflow:hidden} #wrap{height:600px;overflow:auto}" : ""));
		view->load_html_string(which == 0 ? "<html><body>" + build_list_html(ROWS) + "</body></html>" : "<html><body><div id='wrap'>" + build_list_html(ROWS) + "</div></body></html>");
		view->update_now();
		view->update_now();
		const int N = print ? 200 : 20;
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < N; i++) {
			CHECK(view->get_node_at(Vector2(100, 8 + (i * 7) % 580)) != 0);
		}
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		const uint32_t layouts_before = view->get_layout_tree().incremental_layouts;
		// A wheel notch as the view takes it (the handler), and the frame that draws the scrolled page after it, timed apart.
		uint64_t wheel_us = 0, frame_us = 0, move_us = 0;
		for (int i = 0; i < N; i++) {
			const uint64_t a = OS::get_singleton()->get_ticks_usec();
			view->gui_input(perf_wheel(Vector2(100, 300)));
			const uint64_t b = OS::get_singleton()->get_ticks_usec();
			view->process_frame_for_test(1.0 / 60.0);
			frame_us += OS::get_singleton()->get_ticks_usec() - b;
			wheel_us += b - a;
		}
		for (int i = 0; i < N; i++) {
			const uint64_t a = OS::get_singleton()->get_ticks_usec();
			view->gui_input(perf_motion(Vector2(100 + (i % 5), 8 + (i * 13) % 580)));
			move_us += OS::get_singleton()->get_ticks_usec() - a;
			view->process_frame_for_test(1.0 / 60.0);
		}
		(void)layouts_before;
		uint64_t same_us = 0; // moving inside one row: the hover does not change
		for (int i = 0; i < N; i++) {
			const uint64_t a = OS::get_singleton()->get_ticks_usec();
			view->gui_input(perf_motion(Vector2(100 + (i % 50), 100)));
			same_us += OS::get_singleton()->get_ticks_usec() - a;
		}
		if (print) {
			print_line(vformat("  mouse move inside one row: %.3f ms", same_us / 1000.0 / N));
			print_line(vformat("5,000 rows, %s scrolls: hit test %.3f ms, wheel notch %.3f ms (+ %.3f ms for the frame after it), mouse move %.3f ms (mean of %d)", which == 0 ? "the document" : "a container", (t1 - t0) / 1000.0 / N, wheel_us / 1000.0 / N, frame_us / 1000.0 / N, move_us / 1000.0 / N, N));
		}
		memdelete(view);
	}
}

// A hit test that leaves out the children whose ink does not hold the pointer must answer as one that visits them all, on pages where a box can
// be hit outside where its parent is: overflow, absolute and fixed boxes, negative margins, transforms (and an animation that gives one), sticky
// headers, scrolled containers, overlapping z-indexes, columns, a perspective.
TEST_CASE("[HtmlUI][Perf] a hit test that prunes answers as one that does not") {
	const String css = "body{margin:0;font:14px sans-serif} .box{position:relative;width:120px;height:60px;margin:6px;background:#468} .abs{position:absolute;left:-40px;top:-30px;width:50px;height:50px;background:#a44}"
					   ".neg{margin-top:-30px;height:50px;background:#4a4} .tr{transform:translate(150px,40px) rotate(10deg);background:#aa4} .scr{height:150px;width:260px;overflow:auto;background:#223;margin:4px}"
					   ".stk{position:sticky;top:0;height:20px;background:#c80} .row{height:24px;border-bottom:1px solid #fff;width:300px} .fx{position:fixed;right:5px;top:5px;width:30px;height:30px;background:#0cc}"
					   ".z1{position:absolute;left:30px;top:30px;width:90px;height:90px;z-index:2;background:#f0f}.z2{position:absolute;left:60px;top:60px;width:90px;height:90px;z-index:1;background:#0ff}"
					   ".cols{columns:3;width:240px;height:60px;column-gap:10px;background:#555}.cols p{margin:0;height:50px;background:#777;break-inside:avoid;margin-bottom:4px}"
					   ".persp{perspective:300px;width:100px;height:100px;background:#333}.persp .kid{width:60px;height:60px;transform:rotateY(40deg);background:#e66}"
					   ".over{overflow:hidden;width:80px;height:40px;background:#555}.over i{display:block;width:200px;height:200px;background:#999} .hov:hover{transform:scale(1.8)}.inl span{background:#8a8}";
	String body = "<div class='box'><div class='abs'></div></div><div class='box neg'></div><div class='box tr'></div><div class='scr' id='scr'><div class='stk'></div>";
	for (int i = 0; i < 30; i++) {
		body += vformat("<div class='row'><span class='hov' style='display:inline-block;width:30px'>%d</span></div>", i);
	}
	body += "</div><div class='fx'></div><div style='position:relative;height:130px;width:160px'><div class='z1'></div><div class='z2'></div></div><div class='cols'><p></p><p></p><p></p><p></p><p></p></div>";
	body += "<div class='persp'><div class='kid'></div></div><div class='over'><i></i></div><div class='inl' style='width:60px'><span>aaa bbb ccc ddd eee fff ggg hhh</span></div>";
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(420, 360));
	view->add_stylesheet_string(css);
	view->load_html_string("<html><body>" + body + "</body></html>");
	view->update_now();
	view->update_now();
	LayoutTree &tree = const_cast<LayoutTree &>(view->get_layout_tree());
	int compared = 0, hit_something = 0;
	for (int phase = 0; phase < 3; phase++) {
		if (phase == 1) {
			view->get_element_by_id("scr")->scroll_to(Vector2(0, 100), HtmlView::SCROLL_BEHAVIOR_INSTANT);
			view->update_now();
		} else if (phase == 2) {
			view->scroll_to(Vector2(0, 40), HtmlView::SCROLL_BEHAVIOR_INSTANT);
			view->gui_input(perf_motion(Vector2(40, 200))); // a hovered row that scales (a transform that came with the style, not the layout)
			view->update_now();
		}
		for (float y = 1; y < 360; y += 5) {
			for (float x = 1; x < 420; x += 5) {
				tree.hit_pruning = true;
				const BoxId pruned = tree.hit_test(Vector2(x, y), view->get_style_engine().get_computed_stamp());
				tree.hit_pruning = false;
				const BoxId full = tree.hit_test(Vector2(x, y), view->get_style_engine().get_computed_stamp());
				tree.hit_pruning = true;
				compared++;
				hit_something += full != INVALID_BOX ? 1 : 0;
				if (pruned != full) {
					FAIL(vformat("phase %d (%f, %f): pruned %d, full %d", phase, x, y, (int)pruned, (int)full));
				}
			}
		}
	}
	CHECK(compared > 15000);
	CHECK(hit_something > compared / 2);
	memdelete(view);
}

// A big page does not paint the plain boxes nowhere near the part that can be seen (task 219): at every scroll position the list
// holds every op that can be seen, and far fewer ops than the whole page; boxes that are not plain (a transform, a form control,
// a far positioned child that reaches into view) are painted wherever they are.
static String op_key(const LayoutTree &p_tree, const PaintOp &p_op) {
	const Rect2 r = paint_op_bounds(p_tree, p_op);
	return vformat("%d %.2f %.2f %.2f %.2f %d", (int)p_op.type, r.position.x, r.position.y, r.size.x, r.size.y, (int)p_op.box);
}

TEST_CASE("[HtmlUI][Perf] painting skips plain boxes far from the visible part and nothing visible") {
	String rows;
	for (int i = 0; i < 1500; i++) {
		rows += vformat("<li class='r%d'><span class='n'>%d</span><span class='w'>Player %d</span><b>%d</b></li>", i % 3, i, i, 100000 - i);
	}
	// Row 700 is a form control, row 900 a transformed row, row 1100 has a child that reaches up to the top of the list.
	rows = rows.replace("<li class='r1'><span class='n'>700</span>", "<li class='r1'><input value='x'><span class='n'>700</span>");
	const String html = "<ul id='list'>" + rows + "</ul>";
	const String css = "body { margin: 0; } #list { margin: 0; padding: 0; list-style: none; height: 400px; width: 600px; overflow-y: auto; } li { height: 28px; display: flex; background: #223; box-shadow: 0 2px 6px #000; position: relative; } .r1 { background: #345; } .r2 { border: 1px solid #567; } li:nth-child(901) { transform: rotate(2deg); } li:nth-child(1101) b { position: absolute; top: -30000px; left: 4px; }";
	Page page(html, css);
	page.update(true);
	REQUIRE(page.tree.boxes.size() >= 1500);
	const BoxId list_box = page.tree.node_to_box[page.id("list")];
	int total_full = 0, total_culled = 0, checked = 0;
	for (float y : { 0.0f, 5000.0f, 21000.0f, 25200.0f, 30800.0f, 41000.0f }) {
		page.tree.boxes[list_box].scroll_offset = Vector2(0, y);
		DisplayListContext off;
		off.dom = &page.dom;
		off.viewport_size = page.viewport;
		off.cull_min_boxes = 0;
		DisplayList full;
		build_display_list(page.tree, off, full);
		DisplayListContext on = off;
		on.cull_min_boxes = 1500;
		DisplayList culled;
		build_display_list(page.tree, on, culled);
		HashSet<String> have;
		for (const PaintOp &op : culled.ops) {
			have.insert(op_key(page.tree, op));
		}
		// What can be seen: the list's window of its content (the list is at the top of the page, and nothing else is on it).
		const Rect2 window(Vector2(0, y), Vector2(600, 400));
		for (const PaintOp &op : full.ops) {
			if (op.type == PAINT_PUSH_LAYER || op.type == PAINT_POP_LAYER || op.type == PAINT_PUSH_CLIP || op.type == PAINT_POP_CLIP) {
				continue;
			}
			const Rect2 r = paint_op_bounds(page.tree, op);
			if (r.size.x <= 0.0f || r.size.y <= 0.0f || !r.intersects(window)) {
				continue;
			}
			checked++;
			CHECK_MESSAGE(have.has(op_key(page.tree, op)), vformat("scroll %d: the culled list lacks op type %d at %s", (int)y, (int)op.type, String(Variant(r))));
		}
		total_full += full.ops.size();
		total_culled += culled.ops.size();
		CHECK_MESSAGE(culled.ops.size() * 3 < full.ops.size() + 3 * 60, vformat("scroll %d: %d ops culled against %d", (int)y, (int)culled.ops.size(), (int)full.ops.size()));
	}
	CHECK(checked > 100);
	CHECK(total_culled * 4 < total_full);
}

// The minimum height is the content's, whatever height the view has: measuring the initial containing block (always the view's own
// height) let a view grow in the editor and never shrink back, since Reset Size and undo asked for the larger height again.
TEST_CASE("[SceneTree][HtmlUI][Perf] HtmlView's minimum height follows its content, not its own height") {
	HtmlView *view = memnew(HtmlView);
	SceneTree::get_singleton()->get_root()->add_child(view); // in a tree, as in the editor: the minimum size is measured with each layout
	view->add_stylesheet_string("body{margin:8px;font:14px sans-serif} button{height:30px}");
	// A page with no doctype (quirks mode: the root and the body fill the view) and a standard one.
	for (const String &page : { String("<button>Play</button>"), String("<!DOCTYPE html><button>Play</button>") }) {
		view->load_html_string(page);
		for (float h : { 200.0f, 1000.0f, 3644.0f, 120.0f }) {
			view->set_size(Size2(400, h));
			view->update_now();
			view->update_minimum_size();
			const Size2 m = view->get_combined_minimum_size();
			CHECK_MESSAGE(m.y >= 46.0f, vformat("%s at height %f: min %s", page, h, m));
			CHECK_MESSAGE(m.y <= 60.0f, vformat("%s at height %f: min %s", page, h, m));
		}
	}
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

} // namespace TestHtmlUIPerf
