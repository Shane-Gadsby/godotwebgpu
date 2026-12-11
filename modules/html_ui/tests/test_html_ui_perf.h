#pragma once

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/style/style_engine.h"

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "scene/resources/font.h"
#include "tests/test_macros.h"

#ifdef __linux__
#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <sys/time.h>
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
.slot.big .icon { width: 32px; height: 32px; }
#list { flex: 1 1 auto; display: flex; flex-direction: column; background: var(--panel); border-radius: 8px; padding: 8px; }
.row { display: flex; flex-direction: row; align-items: center; justify-content: space-between; height: 28px; padding: 0 8px; border-bottom: 1px solid #263044; }
.row:nth-child(odd) { background: #181e2b; }
.row:hover { background: #26304a; }
.row .name { flex: 1 1 auto; color: var(--text); }
.row .qty { width: 60px; text-align: right; color: var(--accent); }
.row .tag { color: #8a93a8; font-size: 11px; }
.row.active .name { color: var(--accent); font-weight: bold; }
.row.hidden { display: none; }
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
	bool relaid_out = false;

	static Ref<Font> load_font() {
		Ref<FontFile> f;
		f.instantiate();
		Error err = f->load_dynamic_font("thirdparty/fonts/Inter_Regular.woff2");
		CHECK_MESSAGE(err == OK, "cannot load the test font (run from the repository root)");
		return f;
	}

	Page() {
		FontResolver::clear_font_faces();
		FontResolver::register_font_face("PerfInter", 400, FONT_STYLE_NORMAL, load_font());
		String body = "<html><body>" + build_html() + "</body></html>";
		html_parse_document(body, dom);
		css_parse_stylesheet(build_css(), sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
		MediaEnvironment env;
		env.viewport_size = viewport;
		engine.set_environment(env);
	}

	~Page() {
		tree.clear();
		FontResolver::clear_font_faces();
	}

	NodeId root_element() const { return dom.get_document_element(); }

	// What HtmlView::_update does between style and the display list: style, then layout when anything is layout dirty.
	void update(bool p_full = false) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		engine.update(dom, result, p_full);
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		uint8_t flags = 0;
		for (uint32_t i = 0; i < dom.size(); i++) {
			if (dom.is_alive(i)) {
				flags |= dom.get(i).dirty;
			}
		}
		relaid_out = false;
		if (p_full || (flags & DIRTY_LAYOUT)) {
			layout.layout(dom, result, viewport, tree);
			relaid_out = true;
		}
		const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		for (uint32_t i = 0; i < dom.size(); i++) {
			if (dom.is_alive(i)) {
				dom.get_mut(i).dirty &= ~(DIRTY_LAYOUT | DIRTY_PAINT);
			}
		}
		t_style = double(t1 - t0);
		t_layout = double(t2 - t1);
	}

	NodeId id(const char *p_id) { return dom.get_element_by_id(StringName(p_id)); }
};

struct Sample {
	LocalVector<double> total;
	LocalVector<double> style;
	LocalVector<double> layout;
	int relayouts = 0;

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
		total.push_back(p_page.t_style + p_page.t_layout);
		relayouts += p_page.relaid_out ? 1 : 0;
	}
};

static void print_row(const String &p_name, const Sample &p_s, double p_target_ms = -1.0) {
	const double total = Sample::median(p_s.total) / 1000.0;
	String verdict = p_target_ms < 0 ? String() : (total <= p_target_ms ? "  ok" : "  OVER");
	print_line(vformat("| %-52s | %8.3f | %8.3f | %8.3f | %5d/%d |%s", p_name, total, Sample::median(p_s.style) / 1000.0, Sample::median(p_s.layout) / 1000.0, p_s.relayouts, (int)p_s.total.size(), verdict));
}

struct Op {
	const char *key;
	const char *name;
	double target_ms;
};

static const Op OPS[] = {
	{ "a", "a  full style + layout from scratch", 0.6 },
	{ "a2", "a2 update with nothing dirty", 0.05 },
	{ "b1", "b1 :hover on one slot (shows its absolute tooltip)", 0.6 },
	{ "b2", "b2 class toggled on one slot (paint only)", 0.6 },
	{ "b3", "b3 class toggled on one slot (size change inside)", 0.6 },
	{ "c", "c  text changed (score counter, fixed size panel)", 0.6 },
	{ "c2", "c2 text changed in a list row (fixed height row)", 0.6 },
	{ "d", "d  custom property set on the root (200 users)", 0.6 },
	{ "e", "e  100 element subtree inserted into the list", 0.6 },
};

// One run of operation p_op (index into OPS): applies the edit and runs the update; the timings are left in the page.
static void run_op(Page &p_page, int p_op, int p_iter) {
	Page &p = p_page;
	const String key = OPS[p_op].key;
	if (key == "a") {
		p.update(true);
	} else if (key == "a2") {
		p.update();
	} else if (key == "b1") {
		p.dom.set_state(p.id("s42"), STATE_HOVER, (p_iter & 1) == 0);
		p.update();
	} else if (key == "b2") {
		p.dom.set_attribute(p.id("s43"), "class", (p_iter & 1) == 0 ? "slot selected" : "slot");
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
#ifdef __linux__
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

static void profile(Page &p_page, int p_op, const String &p_out) {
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
		run_op(p_page, p_op, iter++);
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
#endif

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

#ifdef __linux__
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
	print_line("| operation                                            |    total |    style |   layout | relayout |");
	print_line("|------------------------------------------------------|----------|----------|----------|----------|");
	print_line(vformat("elements: %d, rules: %d", elements, page.sheet.rules.size()));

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

} // namespace TestHtmlUIPerf
