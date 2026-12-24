/**************************************************************************/
/*  test_html_ui_perf_incremental.h                                       */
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

#include "core/math/random_pcg.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "scene/resources/font.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/layout/paragraph_cache.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_perf.h"
#include "modules/html_ui/view/html_view.h"

#include <initializer_list>

// Incremental layout under auto-size ancestors (TASKS.md 2.92 follow-up 3). Every check lays a document out incrementally
// after an edit and compares the whole box tree, box for box, with a layout from scratch: fixtures of nested blocks,
// wrapping inline text, flex, grid, tables, floats, positioned boxes and intrinsic sizing, then a randomised run of many
// edits on each. The expectation is "equal"; the tests also count how many edits took the incremental path, so a change that
// quietly gives up (always laying out in full) fails them.

namespace TestHtmlUIIncremental {

using namespace HtmlUI;

static const char *BASE_CSS = R"(
* { box-sizing: border-box; }
body { margin: 8px; font-family: PerfInter; font-size: 14px; }
.card { padding: 6px; margin: 4px 0; border: 1px solid #888; }
p { margin: 6px 0; }
.flex { display: flex; }
.col { flex-direction: column; }
.wrap { flex-wrap: wrap; }
.item { padding: 4px; margin: 2px; }
.grow { flex: 1 1 auto; }
.grid { display: grid; grid-template-columns: repeat(3, auto); gap: 4px; }
.grid2 { display: grid; grid-template-columns: 1fr 2fr; }
.rel { position: relative; }
.abs { position: absolute; left: 4px; top: 4px; }
.ib { display: inline-block; padding: 3px; border: 1px solid #444; }
.fit { width: fit-content; }
.mc { width: min-content; }
.fl { float: left; width: 60px; height: 40px; }
.big { font-size: 22px; }
.pad { padding: 14px; }
.hid { display: none; }
.sc { overflow: auto; }
.nowrap { white-space: nowrap; }
table { border-collapse: collapse; }
td { padding: 3px; border: 1px solid #666; }
)";

struct Fixture {
	// One scripted edit: element id, kind and value. Kind "t" replaces the element's first text child, "c" sets the class
	// attribute, "s" the style attribute, "a" appends a child element holding the value as text, "r" removes the last child.
	struct Edit {
		const char *id;
		const char *kind;
		const char *value;
	};
};

struct IncPage {
	Dom dom;
	StyleEngine engine;
	StyleResult result;
	CssStyleSheetData sheet;
	CssStyleSheetData extra_sheet;
	LayoutTree tree;
	LayoutEngine layout;
	Vector2 viewport = Vector2(800, 600);
	Vector2 laid_out_viewport = Vector2(-1, -1); // the viewport the last layout was made for
	Vector2 doc_scroll = Vector2(0, 30); // the document is scrolled, so a sticky box has shifted (the view applies them after every layout)
	bool layout_was_incremental = false;
	bool relaid_out = false;
	int incremental_count = 0;
	int update_count = 0;
	int moved_scrolls = 0; // boxes whose scroll range followed a transform
	double t_style = 0; // microseconds of the last update()
	double t_layout = 0;
	double t_inline = 0; // microseconds the frame spent in set_inline_property (set by the benchmark frames)

	IncPage(const String &p_html, const String &p_css, const Vector2 &p_viewport = Vector2(800, 600)) {
		viewport = p_viewport;
		tree.incremental_enabled = true;
		if (OS::get_singleton()->get_environment("HTML_UI_REGION_CACHE") == "0") {
			tree.region_cache_enabled = false; // (a control run of any test: the layout of a region without the cache, task 698)
		}
		{
			// (a control run of any test: the box tree as it was before tasks 696 and 697. HTML_UI_BOX_OFF holds k (a change of geometry
			// keeps the boxes), b (several children handled alone), w (white space that is dropped gets no box), any of them.)
			const String off = OS::get_singleton()->get_environment("HTML_UI_BOX_OFF");
			tree.keep_geometry_enabled = !off.contains("k");
			tree.batch_children_enabled = !off.contains("b");
			tree.white_space_skip_enabled = !off.contains("w");
		}
		FontResolver::clear_font_faces();
		FontResolver::register_font_face("PerfInter", 400, FONT_STYLE_NORMAL, TestHtmlUIPerf::Page::load_font());
		html_parse_document("<html><body>" + p_html + "</body></html>", dom);
		css_parse_stylesheet(String(BASE_CSS) + p_css, sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
		MediaEnvironment env;
		env.viewport_size = viewport;
		engine.set_environment(env);
		update(true);
	}

	~IncPage() {
		tree.clear();
		paragraph_cache_clear();
		FontResolver::clear_font_faces();
	}

	// What HtmlView::_update does: style, then layout when anything is layout dirty.
	void update(bool p_full = false) {
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		engine.update(dom, result, p_full);
		tree.sync_styles(dom, result); // (HtmlView::_update does too: the boxes of an element whose style moved to another slot)
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		uint8_t flags = 0;
		for (uint32_t i = 0; i < dom.size(); i++) {
			if (dom.is_alive(i)) {
				flags |= dom.get(i).dirty;
			}
		}
		relaid_out = false;
		layout_was_incremental = false;
		if (p_full || (flags & DIRTY_LAYOUT) || viewport != laid_out_viewport) { // (HtmlView lays out when the size it laid out for is not its size)
			const uint32_t before = tree.incremental_layouts;
			layout.layout(dom, result, viewport, tree);
			laid_out_viewport = viewport;
			relaid_out = true;
			layout_was_incremental = tree.incremental_layouts != before;
			update_count++;
			incremental_count += layout_was_incremental ? 1 : 0;
			tree.boxes[0].scroll_offset = doc_scroll;
			layout.apply_sticky_offsets(dom, result, tree);
		} else if (!dom.get_moved_nodes().is_empty()) {
			LocalVector<BoxId> scrolls;
			(void)layout.refresh_moved_overflow(dom, result, viewport, tree, scrolls);
			layout.apply_sticky_offsets(dom, result, tree);
			moved_scrolls += scrolls.size();
		}
		dom.clear_moved_nodes();
		const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		t_style = double(t1 - t0);
		t_layout = double(t2 - t1);
		for (uint32_t i = 0; i < dom.size(); i++) {
			if (dom.is_alive(i)) {
				dom.get_mut(i).dirty &= ~(DIRTY_LAYOUT | DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST | DIRTY_PAINT);
				dom.get_mut(i).dirty_paint_self = false;
			}
		}
	}

	NodeId id(const char *p_id) { return dom.get_element_by_id(StringName(p_id)); }

	// The box tree compared with one laid out from scratch; empty when equal.
	String diff_from_scratch() {
		LayoutTree fresh;
		LayoutEngine engine2;
		engine2.layout(dom, result, viewport, fresh);
		fresh.boxes[0].scroll_offset = doc_scroll;
		engine2.apply_sticky_offsets(dom, result, fresh);
		String d = TestHtmlUIPerf::compare_trees(tree, fresh);
		if (d.is_empty()) {
			d = more_differences(tree, fresh);
		}
		return d;
	}

	// What TestHtmlUIPerf::compare_trees leaves out: every side of the edges, and the positioned boxes of each containing block.
	static String more_differences(const LayoutTree &p_a, const LayoutTree &p_b) {
		struct Pair {
			BoxId a, b;
		};
		LocalVector<Pair> stack;
		stack.push_back({ 0, 0 });
		while (!stack.is_empty()) {
			Pair p = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const Box &x = p_a.boxes[p.a];
			const Box &y = p_b.boxes[p.b];
			const String where = vformat("box %d (node %d, type %d)", (int)p.a, (int)x.node, (int)x.type);
			const float xe[12] = { x.margin.top, x.margin.right, x.margin.bottom, x.margin.left, x.padding.top, x.padding.right, x.padding.bottom, x.padding.left, x.border.top, x.border.right, x.border.bottom, x.border.left };
			const float ye[12] = { y.margin.top, y.margin.right, y.margin.bottom, y.margin.left, y.padding.top, y.padding.right, y.padding.bottom, y.padding.left, y.border.top, y.border.right, y.border.bottom, y.border.left };
			for (int i = 0; i < 12; i++) {
				if (Math::abs(xe[i] - ye[i]) > 0.001f) {
					return where + vformat(": edge %d is %f, not %f", i, xe[i], ye[i]);
				}
			}
			if (x.type != BOX_TEXT && x.type != BOX_INLINE && (Math::abs(x.scroll_offset.x - y.scroll_offset.x) > 0.001f)) {
				return where + ": scroll offset differs";
			}
			BoxId ca = x.first_child, cb = y.first_child;
			LocalVector<Pair> kids;
			while (ca != INVALID_BOX && cb != INVALID_BOX) {
				kids.push_back({ ca, cb });
				ca = p_a.boxes[ca].next_sibling;
				cb = p_b.boxes[cb].next_sibling;
			}
			for (int i = (int)kids.size() - 1; i >= 0; i--) {
				stack.push_back(kids[i]);
			}
		}
		// The lists of positioned boxes, by node, in order.
		HashMap<NodeId, Vector<NodeId>> fa, fb;
		for (const KeyValue<BoxId, LocalVector<BoxId>> &kv : p_a.positioned_children) {
			Vector<NodeId> &v = fa[p_a.boxes[kv.key].node];
			for (BoxId d : kv.value) {
				v.push_back(p_a.boxes[d].node);
			}
		}
		for (const KeyValue<BoxId, LocalVector<BoxId>> &kv : p_b.positioned_children) {
			Vector<NodeId> &v = fb[p_b.boxes[kv.key].node];
			for (BoxId d : kv.value) {
				v.push_back(p_b.boxes[d].node);
			}
		}
		for (const KeyValue<NodeId, Vector<NodeId>> &kv : fb) {
			if (kv.value.is_empty()) {
				continue;
			}
			const Vector<NodeId> *mine = fa.getptr(kv.key);
			if (!mine || *mine != kv.value) {
				return vformat("positioned boxes of containing block node %d differ", (int)kv.key);
			}
		}
		for (const KeyValue<NodeId, Vector<NodeId>> &kv : fa) {
			if (kv.value.is_empty()) {
				continue;
			}
			const Vector<NodeId> *theirs = fb.getptr(kv.key);
			if (!theirs || *theirs != kv.value) {
				return vformat("stale positioned boxes of containing block node %d", (int)kv.key);
			}
		}
		return String();
	}
};

// Applies one scripted edit.
static void apply_edit(IncPage &p_page, const Fixture::Edit &p_edit) {
	NodeId n = p_page.id(p_edit.id);
	REQUIRE_MESSAGE(n != INVALID_NODE, (String("no element ") + p_edit.id));
	const String kind = p_edit.kind;
	const String value = p_edit.value;
	if (kind == "t") {
		NodeId t = p_page.dom.get(n).first_child;
		while (t != INVALID_NODE && p_page.dom.get(t).type != NODE_TEXT) {
			t = p_page.dom.get(t).next_sibling;
		}
		REQUIRE_MESSAGE(t != INVALID_NODE, (String("no text in ") + p_edit.id));
		p_page.dom.set_text(t, value);
	} else if (kind == "c") {
		p_page.dom.set_attribute(n, "class", value);
	} else if (kind == "s") {
		p_page.dom.set_attribute(n, "style", value);
	} else if (kind == "a") {
		NodeId e = p_page.dom.create_element("div");
		p_page.dom.set_attribute(e, "class", "item");
		p_page.dom.append_child(e, p_page.dom.create_text(value));
		p_page.dom.append_child(n, e);
	} else if (kind == "r") {
		NodeId last = p_page.dom.get(n).last_child;
		if (last != INVALID_NODE) {
			p_page.dom.destroy_subtree(last);
		}
	}
	p_page.update();
}

static const char *LONG_TEXT = "a much longer piece of text that has to wrap onto several lines because the box it sits in is not wide enough to hold it on one line, and then some more words to be sure of it";

// ---- Fixtures: documents whose every box is content-sized.

struct Doc {
	const char *name;
	const char *html;
	const char *css;
	bool incremental_expected; // the edits below stay clear of floats, tables and sticky boxes: they must not all give up
	Vector<Fixture::Edit> edits;
};

static Vector<Doc> make_docs() {
	Vector<Doc> docs;
	auto add = [&](const char *p_name, const char *p_html, const char *p_css, bool p_inc, std::initializer_list<Fixture::Edit> p_edits) {
		Doc d;
		d.name = p_name;
		d.html = p_html;
		d.css = p_css;
		d.incremental_expected = p_inc;
		for (const Fixture::Edit &e : p_edits) {
			d.edits.push_back(e);
		}
		docs.push_back(d);
	};

	add("nested blocks",
			"<div id='a' class='card'><div id='b' class='card'><div id='c' class='card'><p id='t1'>Hello world</p><p id='t2'>Second paragraph</p></div>"
			"<div id='d' class='card'>tail text</div></div><div id='e' class='card'>after the nest</div></div><div id='f' class='card'>last</div>",
			"", true,
			{ { "t1", "t", LONG_TEXT }, { "t1", "t", "x" }, { "t2", "t", LONG_TEXT }, { "c", "s", "margin: 20px 0" }, { "a", "s", "padding: 30px" }, { "a", "s", "" }, { "d", "c", "card big" }, { "e", "a", "appended" }, { "d", "r", "" }, { "b", "s", "display: none" }, { "b", "s", "" }, { "t1", "t", "Hello world" }, { "f", "t", LONG_TEXT }, { "c", "s", "margin: -8px 0 4px" }, { "c", "s", "border: 0; padding: 0; margin: 0" }, { "t1", "s", "margin-top: 30px" } });

	add("inline text wrapping",
			"<div class='card' id='w1'>Some <span id='s1'>short</span> text with <b id='s2'>bold words</b> and <i>italic</i> and more, so it can wrap when edited.</div>"
			"<div class='card' id='w2'><span class='ib' id='ib1'>inline block</span> <span class='ib' id='ib2'>second</span> trailing text that wraps</div>"
			"<div id='w3' class='card nowrap'>no wrap region here</div><div id='w4' class='card'>after</div>",
			"", true,
			{ { "s1", "t", LONG_TEXT }, { "s1", "t", "short" }, { "s2", "t", LONG_TEXT }, { "ib1", "t", LONG_TEXT }, { "ib1", "s", "width: 200px" }, { "ib1", "s", "" }, { "ib2", "t", "b" }, { "w3", "c", "card" }, { "w3", "t", LONG_TEXT }, { "w1", "s", "font-size: 24px" }, { "w1", "s", "" }, { "w2", "t", "x" } });

	add("flex row and column",
			"<div id='fr' class='card flex'><div id='i1' class='item grow'>alpha</div><div id='i2' class='item'>beta beta</div><div id='i3' class='item grow'><div id='i3a'>nested</div></div></div>"
			"<div id='fc' class='card flex col'><div id='j1' class='item'>one</div><div id='j2' class='item'>two</div></div>"
			"<div id='fw' class='card flex wrap' style='width:300px'><div class='item' id='k1'>w1</div><div class='item' id='k2'>w2 w2</div><div class='item' id='k3'>w3</div>"
			"<div class='item' id='k4'>w4 w4 w4</div><div class='item' id='k5'>w5</div><div class='item' id='k6'>w6</div></div><div id='fa' class='card'>after flex</div>"
			"<div class='card flex' id='fp'><div class='item' id='pa1'>text</div><div class='item grow' id='pb1'><div id='pc1' style='width:50%;padding:5%'>percent child</div><p id='pd1'>sibling text</p></div></div>",
			"", true,
			{ { "i1", "t", LONG_TEXT }, { "i1", "t", "alpha" }, { "i3a", "t", LONG_TEXT }, { "j2", "t", LONG_TEXT }, { "fr", "s", "align-items: center" }, { "fr", "s", "" }, { "k3", "t", "w3 with a lot more text in it" }, { "k3", "t", "w3" }, { "fr", "a", "added item" }, { "fc", "c", "card flex" }, { "fc", "c", "card flex col" }, { "i2", "s", "flex: 0 0 200px" }, { "i2", "s", "" }, { "j1", "t", LONG_TEXT }, { "fa", "t", LONG_TEXT }, { "fw", "s", "width: 180px" }, { "k4", "s", "width: 90px" }, { "fr", "r", "" }, { "pa1", "t", LONG_TEXT }, { "pa1", "t", "text" }, { "pa1", "s", "width: 300px" }, { "pa1", "s", "" } });

	add("grid",
			"<div id='g' class='card grid'><div id='g1' class='item'>1</div><div id='g2' class='item'>2 two</div><div id='g3' class='item'>3</div><div id='g4' class='item'>4</div>"
			"<div id='g5' class='item'>5</div><div id='g6' class='item'>6 six six</div><div id='g7' class='item'>7</div></div>"
			"<div id='gg' class='card grid2'><div id='h1' class='item'>left</div><div id='h2' class='item'>right right</div></div><div id='ga' class='card'>after grid</div>",
			"", true,
			{ { "g3", "t", LONG_TEXT }, { "g3", "t", "3" }, { "h2", "t", LONG_TEXT }, { "h1", "t", "left side with more words in it" }, { "g", "s", "grid-template-columns: 1fr 1fr" }, { "g", "s", "" }, { "g", "a", "eighth" }, { "g2", "s", "grid-column: span 2" }, { "g2", "s", "" }, { "gg", "s", "gap: 12px" }, { "ga", "t", LONG_TEXT }, { "g6", "r", "" } });

	add("table",
			"<table id='tb'><tr><td id='c1'>a</td><td id='c2'>bb</td></tr><tr><td id='c3'>c</td><td id='c4'>d</td></tr></table><div id='ta' class='card'>after the table</div>"
			"<div id='tw' class='card'><span id='tx'>no table here</span></div>",
			"", false,
			{ { "c1", "t", LONG_TEXT }, { "c1", "t", "a" }, { "c4", "t", "dddddddddddddddddddd" }, { "c2", "s", "width: 300px" }, { "c2", "s", "" }, { "ta", "t", LONG_TEXT }, { "tx", "t", LONG_TEXT } });

	add("float beside text",
			"<div class='card' id='fc1'><div class='fl' id='fl1'></div><p id='fp'>Text beside the float, enough of it to run past the bottom of the float.</p></div>"
			"<div class='card' id='fc2'><div id='fp2'>plain after</div></div>",
			"", true,
			{ { "fp", "t", LONG_TEXT }, { "fp", "t", "short" }, { "fl1", "s", "height: 90px" }, { "fl1", "s", "" }, { "fp2", "c", "fl" }, { "fp2", "c", "" }, { "fp2", "t", "x" } });

	add("floats among blocks",
			"<div class='card' id='fa1'><div class='fl' id='fa2'></div><p id='fa3'>Text beside the float, enough of it to run past the bottom of the float and wrap.</p><p id='fa4'>Second paragraph, also beside it.</p>"
			"<div id='fa5' style='clear:both'>cleared</div><div class='sc' id='fa6' style='height:50px'>scroller beside nothing</div></div>"
			"<div class='card' id='fb1'><div class='fl' id='fb2' style='float:right'></div><div id='fb3' style='display:flow-root'>flow root beside the float, with text that can wrap around</div><p id='fb4'>after</p></div>"
			"<div class='card' id='fc1x'><p id='fc2x'>no floats here, <span id='fc3x'>just text</span></p><p id='fc4x'>and more</p></div>",
			"", true,
			{ { "fa3", "t", LONG_TEXT }, { "fa3", "t", "short" }, { "fa4", "t", LONG_TEXT }, { "fa2", "s", "height: 120px" }, { "fa2", "s", "" }, { "fa5", "s", "clear: none" }, { "fa5", "s", "clear: both" }, { "fa6", "s", "height: 90px" }, { "fb3", "t", LONG_TEXT }, { "fb4", "t", LONG_TEXT }, { "fb2", "s", "float: left; height: 80px" }, { "fb2", "s", "float: right" }, { "fc2x", "t", LONG_TEXT }, { "fc4x", "c", "fl" }, { "fc4x", "c", "" }, { "fc1x", "a", "appended" }, { "fa1", "a", "appended in the float card" }, { "fa1", "r", "" }, { "fb1", "s", "width: 300px" }, { "fb1", "s", "" } });

	add("separate table",
			"<table id='st' style='border-collapse:separate;border-spacing:3px'><tr><td id='sc1'>a</td><td id='sc2'>bb</td><td id='sc3'>ccc</td></tr><tr><td id='sc4'>d</td><td id='sc5' colspan='2'>e</td></tr><tr><td id='sc6'>f</td><td id='sc7'>g</td><td id='sc8'>h</td></tr></table>"
			"<div id='sa' class='card'>after the table <span id='sax'>x</span></div><table id='st2' style='width:300px;border-collapse:separate;border-spacing:3px'><tr><td id='sd1'>one</td><td id='sd2'>two</td></tr></table>",
			"", true,
			{ { "sc1", "t", LONG_TEXT }, { "sc1", "t", "a" }, { "sc5", "t", LONG_TEXT }, { "sc8", "s", "width: 120px" }, { "sc8", "s", "" }, { "sc2", "s", "display: none" }, { "sc2", "s", "" }, { "sa", "t", LONG_TEXT }, { "sax", "t", "yyyyyyyy" }, { "sd1", "t", LONG_TEXT }, { "sd2", "s", "padding: 20px" }, { "sd2", "s", "" }, { "st", "s", "border-collapse:separate;border-spacing:3px;width: 400px" }, { "st", "s", "border-collapse:separate;border-spacing:3px" }, { "sc7", "a", "added" }, { "sc3", "r", "" }, { "st2", "s", "width:300px;border-collapse:separate;border-spacing:10px" }, { "st2", "s", "width:300px;border-collapse:separate;border-spacing:3px" }, { "st", "c", "flex" }, { "st", "c", "item" }, { "sc3", "c", "flex" }, { "sc3", "c", "" } });

	add("sticky boxes",
			"<div id='sk0' class='card'><div id='sk1' class='card' style='position:sticky;top:0'>sticky header</div><p id='sk2'>paragraph one</p><p id='sk3'>paragraph two</p>"
			"<div id='sk4' style='position:sticky;top:10px;padding:4px'><span id='sk5'>second sticky</span></div><p id='sk6'>tail</p></div><div class='card' id='sk7'>after</div>",
			"", true,
			{ { "sk1", "t", LONG_TEXT }, { "sk1", "t", "sticky" }, { "sk2", "t", LONG_TEXT }, { "sk5", "t", LONG_TEXT }, { "sk1", "s", "position: sticky; top: 0; height: 60px" }, { "sk1", "s", "position: sticky; top: 0" }, { "sk3", "t", LONG_TEXT }, { "sk4", "s", "position: static" }, { "sk4", "s", "position: sticky; top: 10px" }, { "sk6", "t", LONG_TEXT }, { "sk7", "t", LONG_TEXT }, { "sk0", "a", "added" }, { "sk0", "r", "" } });

	add("absolute child of a grid",
			"<div id='ag' class='grid card' style='padding:2%'><div id='ag1' class='item'>first</div><div id='ag2' class='item' style='position:absolute;right:3px;bottom:3px'>abs</div><div id='ag3' class='item'>third</div></div>",
			"", true,
			{ { "ag2", "c", "flex" }, { "ag2", "c", "item" }, { "ag2", "c", "flex" }, { "ag2", "t", LONG_TEXT }, { "ag1", "c", "item big" }, { "ag2", "c", "item" }, { "ag3", "t", LONG_TEXT }, { "ag2", "s", "position:absolute;left:0;top:0" }, { "ag2", "c", "flex" }, { "ag2", "s", "position:absolute;right:3px;bottom:3px" } });

	add("table and absolute box in a grid",
			"<div id='tg' class='grid card' style='padding:2%'><div id='tg1' style='display:table;width:100px'><div style='display:table-cell' id='tg1c'>cell</div></div><div id='tg2' class='item' style='position:absolute;right:3px;bottom:3px'>abs</div><div id='tg3'>third</div></div>",
			"", true,
			{ { "tg2", "c", "flex" }, { "tg2", "c", "item" }, { "tg1c", "t", LONG_TEXT }, { "tg2", "c", "flex" }, { "tg3", "t", LONG_TEXT }, { "tg2", "c", "item" }, { "tg", "s", "padding: 2%; align-self: center" }, { "tg2", "c", "flex" }, { "tg1", "s", "display:table;width:100px;float:right" }, { "tg2", "c", "item" }, { "tg1", "s", "display:table" }, { "tg2", "c", "flex" }, { "tg1", "s", "overflow:hidden" }, { "tg2", "c", "item" }, { "tg1", "s", "display:table;position:relative" }, { "tg2", "c", "flex" } });

	add("positioned boxes",
			"<div id='pr' class='card rel'><div id='pa' class='abs item'>badge</div><div id='pt'>Some text in a relatively positioned card</div></div>"
			"<div id='pr2' class='card' style='position:relative;left:5px;top:3px'><span id='pt2'>shifted</span></div>"
			"<div id='pab' style='position:absolute;right:10px;top:10px'>toast</div><div id='psb' class='card'>after</div>"
			"<div id='pr3' class='card' style='position:relative'><div class='card' id='pin'><div id='pdeep' class='abs'>deep</div><span id='pit'>inner</span></div></div>",
			"", true,
			{ { "pt", "t", LONG_TEXT }, { "pa", "t", LONG_TEXT }, { "pa", "t", "badge" }, { "pt2", "t", LONG_TEXT }, { "pab", "t", LONG_TEXT }, { "pr", "s", "position: static" }, { "pr", "s", "" }, { "pr2", "s", "position: relative; left: 15px; top: -4px" }, { "psb", "t", LONG_TEXT }, { "pit", "t", LONG_TEXT }, { "pdeep", "t", LONG_TEXT }, { "pr3", "s", "padding: 20px" }, { "pin", "c", "card big" }, { "pab", "s", "position: absolute; left: 0; top: 0" } });

	add("intrinsic sizes",
			"<div id='ib0' class='card fit'><span id='ibt'>fit content text</span></div><div id='mc' class='card mc'><span id='mct'>min content wrap words</span></div>"
			"<div id='ibx' class='card'><div class='ib' id='ibA'>inline-block A</div><div class='ib' id='ibB'>B</div></div>"
			"<div id='pct' class='card' style='width:50%'><div id='pct2' style='width:50%;padding:5%'>percent</div></div>"
			"<div id='mm' class='card' style='min-width:300px;max-width:400px'><span id='mmt'>clamped</span></div>"
			"<div class='card flex'><div id='fi' class='item' style='width:min-content'>flexed min-content text</div><div id='fj' class='item' style='flex:0 0 auto'>auto basis</div></div>",
			"", true,
			{ { "ibt", "t", LONG_TEXT }, { "mct", "t", LONG_TEXT }, { "ibA", "t", LONG_TEXT }, { "pct2", "t", LONG_TEXT }, { "mmt", "t", LONG_TEXT }, { "fi", "t", LONG_TEXT }, { "fj", "t", LONG_TEXT }, { "ibt", "t", "fit" }, { "ib0", "s", "width: max-content" }, { "pct", "s", "width: 80%" }, { "ibB", "t", LONG_TEXT } });

	add("margin collapsing",
			"<div id='m1' class='card' style='padding:0;border:0'><div id='m2' style='margin-top:20px'>first child margin collapses through</div></div><div id='m3' style='margin:10px 0'></div>"
			"<div id='m4' style='margin:-5px 0 15px'><p id='m5'>negative</p></div><div id='m6'>tail</div>",
			"", true,
			{ { "m2", "s", "margin-top: 0" }, { "m3", "s", "height: 20px" }, { "m3", "s", "margin: 10px 0" }, { "m5", "t", LONG_TEXT }, { "m5", "t", "negative" }, { "m4", "s", "margin: 30px 0 5px" }, { "m1", "s", "padding: 8px" }, { "m6", "t", LONG_TEXT }, { "m2", "t", LONG_TEXT }, { "m3", "a", "now it has content" } });

	add("lists, scrolling, replaced",
			"<ul id='ul'><li id='li1'>one</li><li id='li2'>two</li></ul><div id='sc' class='card sc' style='max-height:60px'><p id='sct'>scroll content</p><p>more</p><p>and more</p></div>"
			"<div id='el' style='width:120px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap'>some long text that is clipped</div>"
			"<button id='btn'>Button</button> <img id='img' style='width:30px;height:20px'><div id='after'>after</div>",
			"", true,
			{ { "li1", "t", LONG_TEXT }, { "sct", "t", LONG_TEXT }, { "el", "t", "short" }, { "btn", "t", LONG_TEXT }, { "img", "s", "width: 60px; height: 40px" }, { "ul", "a", "three" }, { "sc", "s", "max-height: 120px" }, { "after", "t", LONG_TEXT } });

	add("fixed boxes among content-sized ones",
			"<div id='fx' style='width:200px;height:80px;overflow:hidden'><div id='fxi'>content</div></div><div id='fy' class='card'><div style='width:120px;height:40px' id='fyi'><span id='fyt'>fixed</span></div></div>"
			"<div id='fz' class='card'><span id='fzt'>content sized</span></div>",
			"", true,
			{ { "fxi", "t", LONG_TEXT }, { "fyt", "t", LONG_TEXT }, { "fzt", "t", LONG_TEXT }, { "fyi", "s", "width: 120px; height: 90px" }, { "fx", "s", "width: 100px; height: 80px; overflow: hidden" }, { "fxi", "a", "more" } });

	return docs;
}

static void dump_both_forward(IncPage &p_page);

static void run_scripted(const Doc &p_doc) {
	IncPage page(p_doc.html, p_doc.css);
	const String base = page.diff_from_scratch();
	CHECK_MESSAGE(base.is_empty(), vformat("%s: the first layout differs from a second one: %s", p_doc.name, base));
	int edits = 0, incremental = 0, shifted = 0;
	for (const Fixture::Edit &e : p_doc.edits) {
		const int before = page.incremental_count;
		apply_edit(page, e);
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("%s after %s %s '%s': %s", p_doc.name, e.id, e.kind, e.value, diff));
		edits++;
		incremental += page.incremental_count - before;
		if (String(p_doc.name) == "sticky boxes") {
			for (uint32_t i = 0; i < page.tree.boxes.size(); i++) {
				shifted += page.tree.boxes[i].rare().sticky_shift != Vector2() ? 1 : 0;
			}
		}
		if (page.incremental_count == before && !OS::get_singleton()->get_environment("HTML_UI_INC_DUMP").is_empty()) {
			print_line(vformat("%s: not incremental after %s %s '%s'", p_doc.name, e.id, e.kind, String(e.value).left(20)));
		}
	}
	if (String(p_doc.name) == "sticky boxes") {
		CHECK_MESSAGE(shifted > 0, "no sticky box was ever shifted: the test would not see a stale shift");
	}
	if (p_doc.incremental_expected) {
		CHECK_MESSAGE(incremental * 3 >= edits * 2, vformat("%s: only %d of %d edits were laid out incrementally", p_doc.name, incremental, edits));
	}
}

TEST_CASE("[HtmlUI][Perf][Incremental] edits under content-sized ancestors equal a full layout") {
	Vector<Doc> docs = make_docs();
	for (const Doc &d : docs) {
		run_scripted(d);
	}
}

// ---- Randomised edits.

static const char *WORDS[] = { "alpha", "beta", "gamma", "delta", "wrap", "a", "supercalifragilistic", "text", "x", "lorem", "ipsum", "dolor sit" };

static String random_text(RandomPCG &p_rng) {
	const int n = p_rng.rand() % 30;
	String t;
	for (int i = 0; i < n; i++) {
		t += String(WORDS[p_rng.rand() % (sizeof(WORDS) / sizeof(WORDS[0]))]) + " ";
	}
	return t;
}

static const char *SAFE_STYLES[] = { "", "", "width: 120px", "height: 40px", "width: 80px; height: 30px", "padding: 10px", "margin: 12px 0", "margin: -4px 0 6px", "font-size: 20px", "display: none", "display: flex", "display: block", "display: inline-block", "display: grid", "display: inline", "position: relative; top: 3px; left: 2px", "position: absolute; left: 10px; top: 5px", "position: absolute; right: 3px; bottom: 3px", "min-width: 300px", "max-width: 150px", "width: 50%", "height: 50%", "flex: 1 1 0", "flex: 0 0 100px", "overflow: hidden", "overflow: auto; max-height: 40px", "line-height: 30px", "border: 3px solid red", "white-space: nowrap", "text-align: center", "width: min-content", "width: fit-content", "align-self: center", "order: 2", "gap: 6px", "flex-direction: column", "flex-wrap: wrap", "visibility: hidden", "aspect-ratio: 2 / 1; width: 100px", "margin: 0 auto; width: 100px", "position: relative", "position: fixed; top: 2px; left: 2px", "padding: 2%", "height: 0", "min-height: 50px" };
// (transform is left out of these lists: the style engine files it as paint-only, yet it makes the box the containing block of fixed and
// absolute descendants, so changing it asks for no layout at all and the containing blocks stay as they were.)
static const char *RISKY_STYLES[] = { "float: left; width: 60px", "float: right", "position: sticky; top: 0", "display: table", "display: table-cell", "clear: both" };
static const char *CLASSES[] = { "card", "card big", "item", "item grow", "flex", "flex col", "grid", "ib", "pad", "hid", "rel", "abs", "sc", "nowrap", "fit", "mc", "" };

static void collect_nodes(IncPage &p_page, LocalVector<NodeId> &r_elements, LocalVector<NodeId> &r_texts) {
	for (uint32_t i = 1; i < p_page.dom.size(); i++) {
		if (!p_page.dom.is_alive(i)) {
			continue;
		}
		const HtmlUI::Node &n = p_page.dom.get(i);
		if (n.type == NODE_TEXT) {
			r_texts.push_back(i);
		} else if (n.type == NODE_ELEMENT && n.tag != StringName("html") && n.tag != StringName("head") && n.tag != StringName("title") && n.tag != StringName("meta") && n.tag != StringName("style")) {
			r_elements.push_back(i);
		}
	}
}

static bool is_void_tag(const StringName &p_tag) {
	return p_tag == StringName("img") || p_tag == StringName("input") || p_tag == StringName("br") || p_tag == StringName("hr") || p_tag == StringName("textarea") || p_tag == StringName("select");
}

// One random edit; returns a short description.
static String random_edit(IncPage &p_page, RandomPCG &p_rng, bool p_risky) {
	LocalVector<NodeId> elements, texts;
	collect_nodes(p_page, elements, texts);
	const int kind = p_rng.rand() % 11;
	String what;
	if (kind <= 2 && !texts.is_empty()) {
		const NodeId t = texts[p_rng.rand() % texts.size()];
		const String v = random_text(p_rng);
		p_page.dom.set_text(t, v);
		what = vformat("text of node %d := '%s'", (int)t, v);
	} else if (kind <= 5 && !elements.is_empty()) {
		const NodeId e = elements[p_rng.rand() % elements.size()];
		const int total = (int)(sizeof(SAFE_STYLES) / sizeof(SAFE_STYLES[0])) + (p_risky ? (int)(sizeof(RISKY_STYLES) / sizeof(RISKY_STYLES[0])) : 0);
		const int pick = p_rng.rand() % total;
		const String v = pick < (int)(sizeof(SAFE_STYLES) / sizeof(SAFE_STYLES[0])) ? SAFE_STYLES[pick] : RISKY_STYLES[pick - (int)(sizeof(SAFE_STYLES) / sizeof(SAFE_STYLES[0]))];
		p_page.dom.set_attribute(e, "style", v);
		what = vformat("style of node %d := '%s'", (int)e, v);
	} else if (kind == 6 && !elements.is_empty()) {
		const NodeId e = elements[p_rng.rand() % elements.size()];
		const String v = CLASSES[p_rng.rand() % (sizeof(CLASSES) / sizeof(CLASSES[0]))];
		p_page.dom.set_attribute(e, "class", v);
		what = vformat("class of node %d := '%s'", (int)e, v);
	} else if (kind == 7 && !elements.is_empty()) {
		const NodeId e = elements[p_rng.rand() % elements.size()];
		if (!is_void_tag(p_page.dom.get(e).tag)) {
			static const char *TAGS[] = { "div", "span", "p", "b", "div" };
			NodeId c = p_page.dom.create_element(TAGS[p_rng.rand() % 5]);
			p_page.dom.set_attribute(c, "class", CLASSES[p_rng.rand() % (sizeof(CLASSES) / sizeof(CLASSES[0]))]);
			p_page.dom.append_child(c, p_page.dom.create_text(random_text(p_rng)));
			p_page.dom.append_child(e, c);
			what = vformat("append to node %d", (int)e);
		}
	} else if (kind == 8 && elements.size() > 8) {
		const NodeId e = elements[p_rng.rand() % elements.size()];
		if (p_page.dom.get(e).tag != StringName("body")) {
			p_page.dom.destroy_subtree(e);
			what = vformat("remove node %d", (int)e);
		}
	} else if (kind == 9 && !elements.is_empty()) {
		const NodeId e = elements[p_rng.rand() % elements.size()];
		if (!is_void_tag(p_page.dom.get(e).tag) && p_page.dom.get(e).tag != StringName("body")) {
			p_page.dom.set_text_content(e, random_text(p_rng));
			what = vformat("text content of node %d", (int)e);
		}
	} else if (!elements.is_empty()) {
		// Move a leaf-ish element to the end of another one (not into its own subtree).
		const NodeId e = elements[p_rng.rand() % elements.size()];
		const NodeId target = elements[p_rng.rand() % elements.size()];
		bool inside = false;
		for (NodeId a = target; a != INVALID_NODE; a = p_page.dom.get(a).parent) {
			inside = inside || a == e;
		}
		if (!inside && p_page.dom.get(e).tag != StringName("body") && !is_void_tag(p_page.dom.get(target).tag) && p_page.dom.get(e).parent != INVALID_NODE) {
			p_page.dom.remove_child(e);
			p_page.dom.append_child(target, e);
			what = vformat("move node %d into %d", (int)e, (int)target);
		}
	}
	return what;
}

// Both trees as text, for a failing comparison (set HTML_UI_INC_DUMP=1).
static const Dom *dump_dom = nullptr;

static String describe_static(const Box &p_b) {
	return p_b.has_static_area ? TestHtmlUIPerf::describe_rect(p_b.rare().static_area) : String("-");
}

static void dump_box(const LayoutTree &p_tree, BoxId p_id, int p_depth, String &r_out) {
	const Box &b = p_tree.boxes[p_id];
	r_out += String("  ").repeat(p_depth) + vformat("[%d] type %d node %d anon %d inl %d rect %s lines %d frags %d text '%s'\n", (int)p_id, (int)b.type, (int)b.node, (int)b.anonymous, (int)b.inline_level, TestHtmlUIPerf::describe_rect(b.border_rect), (int)b.lines.size(), (int)b.text_fragments.size(), b.text.left(10));
	if (b.style && b.type != BOX_TEXT) {
		r_out += String("  ").repeat(p_depth) + vformat("    sa %s lp %d lazy %d anchor %s\n", describe_static(b), (int)b.laid_pass, (int)b.lazy_origin, TestHtmlUIPerf::describe_rect(Rect2(b.anchor, Vector2()))) + String("  ").repeat(p_depth) + vformat("    position %d display %d cb %d static_area %d float %d style='%s' class='%s'\n", (int)b.style->position, (int)b.style->display, (int)b.containing_block, (int)b.has_static_area, (int)b.style->float_side, b.node != INVALID_NODE && dump_dom && dump_dom->get_attribute(b.node, "style") ? *dump_dom->get_attribute(b.node, "style") : String(), b.node != INVALID_NODE && dump_dom && dump_dom->get_attribute(b.node, "class") ? *dump_dom->get_attribute(b.node, "class") : String());
	}
	for (BoxId c = b.first_child; c != INVALID_BOX; c = p_tree.boxes[c].next_sibling) {
		dump_box(p_tree, c, p_depth + 1, r_out);
	}
}

static void dump_both(IncPage &p_page) {
	if (OS::get_singleton()->get_environment("HTML_UI_INC_DUMP").is_empty()) {
		return;
	}
	LayoutTree fresh;
	LayoutEngine e2;
	e2.layout(p_page.dom, p_page.result, p_page.viewport, fresh);
	String a, b;
	dump_dom = &p_page.dom;
	dump_box(p_page.tree, 0, 0, a);
	dump_box(fresh, 0, 0, b);
	print_line("INCREMENTAL\n" + a + "\nFRESH\n" + b);
}

[[maybe_unused]] static void dump_both_forward(IncPage &p_page) {
	dump_both(p_page);
}

struct RandomStats {
	int laid_out = 0;
	int incremental = 0;
};

// HTML_UI_INC_SOAK=<n> runs n times as many random edits (a longer hunt for a difference; the default run is the test).
static int soak_factor() {
	const String v = OS::get_singleton()->get_environment("HTML_UI_INC_SOAK");
	return v.is_empty() ? 1 : MAX(1, v.to_int());
}

static RandomStats run_random(const char *p_name, const String &p_html, uint32_t p_seed, int p_edits, bool p_risky, const char *p_css = "") {
	IncPage page(p_html, p_css);
	RandomPCG rng(p_seed);
	int laid_out = 0;
	const int edits = p_edits * soak_factor();
	for (int i = 0; i < edits; i++) {
		const String what = random_edit(page, rng, p_risky);
		page.update();
		const String diff = page.diff_from_scratch();
		if (!diff.is_empty()) {
			dump_both(page);
		}
		REQUIRE_MESSAGE(diff.is_empty(), vformat("%s seed %d edit %d (%s): %s", p_name, (int)p_seed, i, what, diff));
		laid_out += page.relaid_out ? 1 : 0;
	}
	RandomStats stats;
	stats.laid_out = laid_out;
	stats.incremental = page.incremental_count;
	return stats;
}

static String all_docs_html(bool p_only_incremental) {
	Vector<Doc> docs = make_docs();
	String h;
	for (const Doc &d : docs) {
		// (A style edit of the table here drops the inline border-collapse the fixture sets, and a collapsed table lays out in full.)
		if ((!p_only_incremental || d.incremental_expected) && !(p_only_incremental && String(d.name) == "separate table")) {
			h += String("<section>") + d.html + "</section>";
		}
	}
	return h;
}

TEST_CASE("[HtmlUI][Perf][Incremental] random edits equal a full layout, one fixture page at a time") {
	Vector<Doc> docs = make_docs();
	uint32_t seed = 1;
	int laid_out = 0, incremental = 0;
	for (const Doc &d : docs) {
		const RandomStats st = run_random(d.name, d.html, seed++, 120, false);
		if (d.incremental_expected) {
			laid_out += st.laid_out;
			incremental += st.incremental;
		}
	}
	// (A page stays on the full layout while a split inline, a float or a table is in it; the edits make those by chance.)
	CHECK_MESSAGE(incremental * 100 >= laid_out * 40, vformat("only %d of %d layouts were incremental", incremental, laid_out));
}

TEST_CASE("[HtmlUI][Perf][Incremental] random edits, floats, tables and sticky boxes included") {
	Vector<Doc> docs = make_docs();
	uint32_t seed = 100;
	for (const Doc &d : docs) {
		run_random(d.name, d.html, seed++, 80, true);
	}
}

TEST_CASE("[HtmlUI][Perf][Incremental] random edits on all the fixtures at once") {
	const String html = all_docs_html(true);
	int laid_out = 0, incremental = 0;
	for (uint32_t seed = 7; seed < 11; seed++) {
		const RandomStats st = run_random("all fixtures", html, seed, 200, false);
		laid_out += st.laid_out;
		incremental += st.incremental;
	}
	CHECK_MESSAGE(incremental * 100 >= laid_out * 30, vformat("only %d of %d layouts were incremental", incremental, laid_out));
	run_random("all fixtures, risky", all_docs_html(false), 21, 200, true);
}

// ---- The same game UI as the Perf page, but with every box sized by its content.

static String auto_css() {
	return R"(
:root { --accent: #ffb000; --panel: #1d2330; --slot: #2b3243; --text: #e8ecf4; }
* { box-sizing: border-box; }
body { margin: 0; font-family: PerfInter; font-size: 14px; color: var(--text); background: #0d1017; }
.hud { position: relative; display: flex; flex-direction: row; justify-content: space-between; align-items: center; padding: 8px 16px; background: var(--panel); }
.hud .panel { display: flex; align-items: center; padding: 6px 12px; border-radius: 6px; background: #151a24; border: 1px solid #333c52; }
.hud .panel .label { color: #8a93a8; margin-right: 8px; font-size: 12px; }
.hud .panel .value { font-weight: bold; color: var(--accent); }
.hud .bar { width: 220px; padding: 2px; border-radius: 8px; background: #3a1f1f; }
.hud .bar .fill { width: 70%; padding: 6px; background: #d03a3a; }
.hud .minimap { padding: 24px; border: 2px solid var(--accent); border-radius: 24px; }
.wrap { display: flex; flex-direction: row; gap: 16px; padding: 16px; }
#inventory { display: grid; grid-template-columns: repeat(10, auto); gap: 4px; padding: 8px; background: var(--panel); border-radius: 8px; }
.slot { position: relative; padding: 4px; border: 2px solid transparent; border-radius: 6px; background: var(--slot); }
.slot.selected { border-color: #fff; background: #4a5578; }
.slot.rare { border-color: #4a7bd0; }
.slot .icon { width: 40px; height: 40px; margin: 4px; border-radius: 4px; background: #445; }
.slot .count { position: absolute; right: 4px; bottom: 2px; font-size: 11px; font-weight: bold; }
.slot .tooltip { display: none; position: absolute; left: 60px; top: 0; padding: 6px; background: #000; z-index: 5; }
.slot.big .icon { width: 32px; height: 32px; }
#list { flex: 1 1 auto; display: flex; flex-direction: column; background: var(--panel); border-radius: 8px; padding: 8px; }
.row { display: flex; flex-direction: row; align-items: center; justify-content: space-between; padding: 4px 8px; border-bottom: 1px solid #263044; }
.row .name { flex: 1 1 auto; }
.row .qty { min-width: 60px; text-align: right; color: var(--accent); }
.row .tag { color: #8a93a8; font-size: 11px; margin-left: 8px; }
.title { font-size: 18px; font-weight: bold; margin: 0 0 8px 0; }
)";
}

static String auto_html() {
	String h = "<div class='hud'>";
	h += "<div class='panel'><span class='label'>HP</span><span class='value' id='hpval'>100</span></div>";
	h += "<div class='bar'><div class='fill' id='hpfill'></div></div>";
	h += "<div class='bar'><div class='fill'></div></div>";
	h += "<div class='panel'><span class='label'>Score</span><span class='value' id='score'>0</span></div>";
	h += "<div class='minimap'></div></div>";
	h += "<div class='wrap'><div id='inventory'>";
	const char *rarity[] = { "", " rare", "", "", "" };
	for (int i = 0; i < 200; i++) {
		h += vformat("<div class='slot%s' id='s%d'><div class='icon'></div><span class='count'>%d</span><div class='tooltip'>Item %d of the set</div></div>", rarity[i % 5], i, 1 + i % 99, i);
	}
	h += "</div><div id='list'><div class='title'>Quests</div>";
	for (int i = 0; i < 100; i++) {
		h += vformat("<div class='row' id='r%d'><span class='name'>Quest number %d</span><span class='tag'>lv %d</span><span class='qty'>%d</span></div>", i, i, 1 + i % 30, i * 3);
	}
	h += "</div></div>";
	return h;
}

struct AutoOp {
	const char *key;
	const char *name;
	int min_incremental_percent; // 100 unless the edit rebuilds so many boxes that the tree is compacted by a full layout now and then
};

static const AutoOp AUTO_OPS[] = {
	{ "text", "row text changed, row keeps its size", 100 },
	{ "score", "HUD counter changed, its panel changes width", 100 },
	{ "slot", "slot icon 40 -> 32 px (a grid track changes)", 50 },
	{ "grow", "row text wraps to a second line (list grows)", 100 },
	{ "class", "row class toggled, colour only (no layout)", 100 },
	{ "row", "one row appended and removed", 50 },
};

static void run_auto_op(IncPage &p_page, int p_op, int p_iter) {
	const String key = AUTO_OPS[p_op].key;
	if (key == "text") {
		NodeId text = p_page.dom.get(p_page.dom.get(p_page.id("r50")).first_child).first_child;
		p_page.dom.set_text(text, vformat("Quest number %d", 5000 + p_iter % 7));
	} else if (key == "score") {
		p_page.dom.set_text(p_page.dom.get(p_page.id("score")).first_child, String::num_int64((p_iter & 1) ? 7 : 1000 + p_iter * 37));
	} else if (key == "slot") {
		p_page.dom.set_attribute(p_page.id("s44"), "class", (p_iter & 1) == 0 ? "slot big" : "slot");
	} else if (key == "grow") {
		NodeId text = p_page.dom.get(p_page.dom.get(p_page.id("r61")).first_child).first_child;
		p_page.dom.set_text(text, (p_iter & 1) == 0 ? LONG_TEXT : "Quest number 61");
	} else if (key == "class") {
		p_page.dom.set_attribute(p_page.id("r62"), "class", (p_iter & 1) == 0 ? "row flash" : "row");
	} else if (key == "row") {
		NodeId list = p_page.id("list");
		NodeId row = p_page.dom.create_element("div");
		p_page.dom.set_attribute(row, "class", "row");
		NodeId name = p_page.dom.create_element("span");
		p_page.dom.set_attribute(name, "class", "name");
		p_page.dom.append_child(name, p_page.dom.create_text("Extra"));
		p_page.dom.append_child(row, name);
		p_page.dom.append_child(list, row);
		p_page.update();
		p_page.dom.destroy_subtree(row);
	}
	p_page.update();
}

TEST_CASE("[HtmlUI][Perf][Incremental] localised edits on a page with no fixed sizes") {
	IncPage page(auto_html(), auto_css(), Vector2(1280, 720));
	CHECK(page.diff_from_scratch().is_empty());
	// A full layout of the page, for scale.
	{
		LocalVector<double> full;
		for (int i = 0; i < 20; i++) {
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			LayoutTree fresh;
			LayoutEngine engine2;
			engine2.layout(page.dom, page.result, page.viewport, fresh);
			full.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
		}
		print_line(vformat("auto page: %d boxes, full layout from scratch (box tree and layout) median %.3f ms", (int)page.tree.boxes.size(), TestHtmlUIPerf::Sample::median(full) / 1000.0));
	}
	print_line("| operation                                            | layout ms | full layout ms | style ms | incremental |");
	for (int op = 0; op < (int)(sizeof(AUTO_OPS) / sizeof(AUTO_OPS[0])); op++) {
		LocalVector<double> layout_times, style_times;
		int incremental = 0, relaid = 0;
		for (int i = 0; i < 60; i++) {
			run_auto_op(page, op, i);
			if (i >= 4) { // the first few warm the caches
				layout_times.push_back(page.t_layout);
				style_times.push_back(page.t_style);
				relaid += page.relaid_out ? 1 : 0;
				incremental += page.layout_was_incremental ? 1 : 0;
			}
		}
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("%s: %s", AUTO_OPS[op].name, diff));
		// The same edits with the incremental layout off: what the page cost before this work (nothing above the edit has a fixed size).
		LocalVector<double> full_times;
		page.tree.incremental_enabled = false;
		for (int i = 0; i < 20; i++) {
			run_auto_op(page, op, i);
			if (i >= 2 && page.relaid_out) {
				full_times.push_back(page.t_layout);
			}
		}
		page.tree.incremental_enabled = true;
		page.update(true);
		print_line(vformat("| %-52s | %9.4f | %14.4f | %8.4f | %3d / %3d |", AUTO_OPS[op].name, TestHtmlUIPerf::Sample::median(layout_times) / 1000.0, TestHtmlUIPerf::Sample::median(full_times) / 1000.0, TestHtmlUIPerf::Sample::median(style_times) / 1000.0, incremental, relaid));
		CHECK_MESSAGE(incremental * 100 >= relaid * AUTO_OPS[op].min_incremental_percent, vformat("%s: %d of %d layouts were full", AUTO_OPS[op].name, relaid - incremental, relaid));
	}
}

// ---- Owners with many children: only the children a change reaches get new boxes (board task 208).

static String big_item(const char *p_id_prefix, int p_i, const char *p_class = "item") {
	return vformat("<div id='%s%d' class='%s'><span id='%st%d'>cell %d</span><div class='ib'>x</div></div>", p_id_prefix, p_i, p_class, p_id_prefix, p_i, p_i);
}

struct BigDoc {
	const char *name;
	String html;
	Vector<Fixture::Edit> edits;
};

static Vector<BigDoc> make_big_owner_docs() {
	Vector<BigDoc> docs;
	auto add = [&](const char *p_name, const String &p_html, std::initializer_list<Fixture::Edit> p_edits) {
		BigDoc d;
		d.name = p_name;
		d.html = p_html;
		for (const Fixture::Edit &e : p_edits) {
			d.edits.push_back(e);
		}
		docs.push_back(d);
	};
	String grid = "<div id='bg' class='card grid'>";
	for (int i = 0; i < 14; i++) {
		grid += big_item("bg", i);
	}
	grid += "</div><div id='bgafter'>after the grid</div>";
	add("big grid", grid,
			{ { "bg3", "c", "item pad" }, { "bg3", "c", "item" }, { "bg4", "c", "hid" }, { "bg4", "c", "item" }, { "bg5", "s", "width: 90px" }, { "bg5", "s", "" }, { "bg6", "c", "item big" }, { "bgt6", "t", LONG_TEXT }, { "bg7", "s", "margin: 9px" }, { "bg7", "s", "display: none" }, { "bg7", "s", "" }, { "bg8", "s", "grid-column: span 2" }, { "bg8", "s", "" }, { "bg0", "s", "display: none" }, { "bg0", "s", "" }, { "bg13", "s", "display: none" }, { "bg13", "s", "" }, { "bg9", "s", "position: absolute; left: 3px; top: 3px" }, { "bg9", "s", "" }, { "bg10", "s", "float: left" }, { "bg10", "s", "" }, { "bg11", "s", "display: flex" }, { "bg11", "s", "" }, { "bg", "a", "added" }, { "bg", "r", "" }, { "bg2", "s", "display: inline-block" }, { "bg2", "s", "" } });

	String list = "<div id='bl' class='card'>\n";
	for (int i = 0; i < 12; i++) {
		list += big_item("bl", i, i % 3 == 0 ? "item" : "item pad") + "\n";
	}
	list += "</div><div id='blafter'>after the list</div>";
	add("big block list with white space between", list,
			{ { "bl2", "c", "item big" }, { "bl2", "c", "item" }, { "bl3", "c", "hid" }, { "bl3", "c", "item" }, { "bl0", "s", "display: none" }, { "bl0", "s", "" }, { "bl11", "s", "display: none" }, { "bl11", "s", "" }, { "bl5", "s", "margin: 30px 0" }, { "bl5", "s", "margin: -6px 0" }, { "bl5", "s", "" }, { "bl6", "s", "height: 70px" }, { "bl6", "s", "" }, { "blt7", "t", LONG_TEXT }, { "bl7", "s", "display: flex" }, { "bl7", "s", "" }, { "bl8", "s", "display: inline" }, { "bl8", "s", "" }, { "bl9", "s", "position: relative; top: 4px" }, { "bl9", "s", "" }, { "bl1", "s", "overflow: hidden; height: 20px" }, { "bl1", "s", "" }, { "bl4", "s", "width: 50%" }, { "bl4", "s", "" }, { "bl", "a", "tail" }, { "bl", "r", "" } });

	String mixed = "<div id='bm' class='card'>leading text <div id='bm0' class='item'>first block</div> between <div id='bm1' class='item'>second</div><div id='bm2' class='item'>third</div> trailing text</div>";
	add("blocks among inline content", mixed,
			{ { "bm0", "c", "item big" }, { "bm0", "c", "hid" }, { "bm0", "c", "item" }, { "bm1", "c", "hid" }, { "bm1", "c", "item" }, { "bm2", "s", "display: none" }, { "bm2", "s", "" }, { "bm1", "s", "display: inline" }, { "bm1", "s", "" }, { "bm0", "s", "float: right; width: 50px" }, { "bm0", "s", "" } });

	String flexlist = "<div id='bf' class='card flex col'>";
	for (int i = 0; i < 10; i++) {
		flexlist += big_item("bf", i, i % 2 ? "item grow" : "item");
	}
	flexlist += "</div><div id='bfafter'>after</div>";
	add("big flex column", flexlist,
			{ { "bf1", "c", "item" }, { "bf1", "c", "item grow" }, { "bf2", "c", "hid" }, { "bf2", "c", "item" }, { "bf4", "s", "flex: 0 0 90px" }, { "bf4", "s", "" }, { "bf5", "s", "order: -1" }, { "bf5", "s", "" }, { "bf6", "s", "align-self: center; width: 70px" }, { "bf6", "s", "" }, { "bf7", "s", "margin: auto" }, { "bf7", "s", "" }, { "bft3", "t", LONG_TEXT }, { "bf8", "s", "display: none" }, { "bf8", "s", "" }, { "bf9", "s", "position: absolute; right: 3px; top: 3px" }, { "bf9", "s", "" }, { "bf0", "s", "display: none" }, { "bf0", "s", "" }, { "bf", "s", "flex-direction: row" }, { "bf", "s", "" } });

	String ul = "<ul id='ul2'>";
	for (int i = 0; i < 10; i++) {
		ul += vformat("<li id='ul2_%d' class='%s'>entry %d</li>", i, i % 4 == 0 ? "flex" : "", i);
	}
	ul += "</ul><ul id='ul3'>";
	for (int i = 0; i < 6; i++) {
		ul += vformat("<li id='ul3_%d' class='flex item'>row %d</li>", i, i);
	}
	ul += "</ul>";
	add("lists", ul,
			{ { "ul2_1", "c", "big" }, { "ul2_1", "c", "" }, { "ul2_4", "c", "flex big" }, { "ul2_4", "c", "flex" }, { "ul2_2", "s", "display: none" }, { "ul2_2", "s", "" }, { "ul2_0", "s", "display: block" }, { "ul2_0", "s", "" }, { "ul3_1", "c", "flex item pad" }, { "ul3_1", "c", "flex item" }, { "ul3_2", "c", "hid" }, { "ul3_2", "c", "flex item" }, { "ul3_3", "s", "display: list-item" }, { "ul3_3", "s", "" }, { "ul3_4", "s", "display: none" }, { "ul3_4", "s", "" }, { "ul3", "a", "extra" }, { "ul3", "r", "" } });

	String nested = "<div id='bn' class='card'>";
	for (int i = 0; i < 6; i++) {
		nested += vformat("<div id='bn%d' class='card'><div id='bn%da' class='card'>%s</div><div id='bn%db' class='card'>b</div></div>", i, i, big_item("bnn", i), i);
	}
	nested += "</div>";
	add("nested owners", nested,
			{ { "bn1a", "c", "card big" }, { "bn1a", "c", "card" }, { "bn1", "c", "hid" }, { "bn1", "c", "card" }, { "bnn2", "c", "item pad" }, { "bnn2", "c", "item" }, { "bn3", "s", "padding: 12px" }, { "bn3a", "s", "display: none" }, { "bn3", "s", "" }, { "bn3a", "s", "" }, { "bn4b", "s", "display: none" }, { "bn4", "s", "display: none" }, { "bn4b", "s", "" }, { "bn4", "s", "" }, { "bnn5", "s", "width: 120px" }, { "bn5", "s", "margin: 10px" }, { "bnn5", "s", "" }, { "bn5", "s", "" } });
	// Absolutely positioned children are replaced alone (a status label, a tooltip, a HUD counter beside a long list).
	const char *abs_style = "position: absolute; left: 12px; top: 7px";
	String absdoc = "<div id='ba' class='card'>";
	for (int i = 0; i < 12; i++) {
		if (i % 3 == 1) {
			absdoc += vformat("<div id='ba%d' class='item' style='%s'><span id='bat%d'>cell %d</span><div class='ib'>x</div></div>", i, abs_style, i, i);
		} else {
			absdoc += big_item("ba", i);
		}
	}
	absdoc += "</div><div id='baafter'>after</div><div id='bz' style='position: relative'><div id='bz0' class='item' style='position: absolute; right: 4px; bottom: 4px'><span id='bzt0'>x</span></div><div id='bz1' class='item'>y</div></div>";
	add("absolutely positioned children", absdoc,
			{ { "ba1", "c", "item big" }, { "ba1", "c", "item" }, { "bat1", "t", LONG_TEXT }, { "bat1", "t", "short" }, { "ba4", "s", "position: absolute; left: 30px; top: 7px; width: 90px" }, { "ba4", "s", "position: absolute; left: 12px; top: 7px" }, { "bat4", "t", LONG_TEXT }, { "ba7", "s", "position: absolute; left: 12px; top: 7px; display: none" }, { "ba7", "s", "position: absolute; left: 12px; top: 7px" }, { "ba10", "s", "position: absolute; right: 3px; top: 3px" }, { "bat10", "t", "moved" }, { "ba3", "s", "position: absolute; left: 5px; top: 5px" }, { "ba3", "s", "" }, { "ba1", "s", "position: fixed; left: 40px; top: 20px" }, { "bat1", "t", LONG_TEXT }, { "ba1", "s", "position: absolute; left: 12px; top: 7px" }, { "bzt0", "t", "a longer label for the corner" }, { "bz0", "s", "position: absolute; right: 40px; bottom: 4px" }, { "bz0", "s", "position: absolute; right: 4px; bottom: 4px" }, { "bz1", "s", "position: absolute; left: 3px; top: 3px" }, { "bz1", "s", "" } });
	return docs;
}

TEST_CASE("[HtmlUI][Perf][Incremental] owners with many children rebuild only the changed children") {
	Vector<BigDoc> docs = make_big_owner_docs();
	uint32_t replaced = 0, removed = 0, inserted = 0, owners = 0;
	for (const BigDoc &d : docs) {
		IncPage page(d.html, "");
		CHECK_MESSAGE(page.diff_from_scratch().is_empty(), d.name, ": the first layout differs from a second one");
		for (const Fixture::Edit &e : d.edits) {
			apply_edit(page, e);
			const String diff = page.diff_from_scratch();
			CHECK_MESSAGE(diff.is_empty(), vformat("%s after %s %s '%s': %s", d.name, e.id, e.kind, e.value, diff));
		}
		if (String(d.name) == "absolutely positioned children") {
			// The edits of its absolutely positioned children (text, class, size) replace each one alone, not the whole owner.
			CHECK_MESSAGE(page.tree.child_kind_counts[0] >= 11, vformat("only %d absolutely positioned or plain children were replaced alone", (int)page.tree.child_kind_counts[0]));
		}
		replaced += page.tree.child_kind_counts[0];
		removed += page.tree.child_kind_counts[1];
		inserted += page.tree.child_kind_counts[2];
		owners += page.tree.owner_rebuilds;
		// The same documents with random edits.
		static uint32_t seed = 300;
		run_random(d.name, d.html, seed++, 150, false);
		run_random(d.name, d.html, seed++, 100, true);
	}
	// The edits above reach every way of rebuilding one child alone (and the owners that cannot).
	CHECK_MESSAGE(replaced >= 30, vformat("only %d children were replaced alone", (int)replaced));
	CHECK_MESSAGE(removed >= 8, vformat("only %d children were removed alone", (int)removed));
	CHECK_MESSAGE(inserted >= 8, vformat("only %d children were inserted alone", (int)inserted));
	CHECK_MESSAGE(owners >= 5, vformat("only %d owners were rebuilt whole", (int)owners));
}

// ---- Grid items of definite size are regions of their own (task 203): a count changing in one slot of an inventory grid lays out
// that slot, not the page around it.

static String slot_grid_html(const char *p_item_css, int p_slots) {
	String h = "<div id='grid' style='display:grid;grid-template-columns:repeat(6,48px);grid-auto-rows:48px;gap:4px;margin:8px'>";
	for (int i = 0; i < p_slots; i++) {
		h += vformat("<div class='slot' id='s%d' style='%s'><div class='ic'></div><span class='ct' id='n%d'>%d</span></div>", i, p_item_css, i, i + 1);
	}
	return h + "</div><p id='after'>after the grid</p>";
}

static const char *SLOT_CSS = ".slot { display: grid; border: 2px solid #444; } .ic { grid-area: 1 / 1; width: 20px; height: 20px; margin: 4px; } .ct { grid-area: 1 / 1; font-size: 11px; margin: 22px 0 0 22px; }";

TEST_CASE("[HtmlUI][Perf][Incremental] a fixed-size grid item is laid out alone") {
	IncPage page(slot_grid_html("width:48px;height:48px", 24), SLOT_CSS);
	CHECK(page.diff_from_scratch().is_empty());
	const char *texts[] = { "7", "1234567890 a long count that wraps and overflows the slot", "", "99" };
	const uint32_t before = page.tree.region_layouts;
	for (int i = 0; i < 12; i++) {
		Fixture::Edit e = { i % 2 ? "n8" : "n14", "t", texts[i % 4] }; // (rows 1 and 2 of 4: the first and last rows give the grid its baselines)
		apply_edit(page, e);
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("after text %d: %s", i, diff));
	}
	CHECK_MESSAGE(page.tree.region_layouts - before >= 11, vformat("only %d of 12 edits were laid out as a region of their own", (int)(page.tree.region_layouts - before)));
	// A class that changes the slot's own layout still gives the same result as a full layout.
	apply_edit(page, Fixture::Edit{ "s5", "s", "width:48px;height:48px;padding:10px" });
	CHECK(page.diff_from_scratch().is_empty());
	run_random("fixed-size grid items", slot_grid_html("width:48px;height:48px", 24), 777, 120, false);
}

// Tuckr's inventory bar (task 563): a count in the corner of its slot is `position: absolute; right: 0; bottom: -1px` with the left
// and the width auto, a width from its content. Its text changing is nobody's business but its own: the flex row and the grid around
// it are not laid out again.
static String corner_count_html(int p_slots) {
	String rows[2];
	for (int r = 0; r < 2; r++) {
		for (int i = 0; i < p_slots; i++) {
			rows[r] += vformat("<div class='cs'><div class='ci'></div><span class='cc' id='c%d'>%d</span></div>", r * p_slots + i, i);
		}
	}
	return "<div id='bar' style='box-sizing:border-box;display:grid;grid-template-columns:minmax(0,1fr) 3px minmax(0,1fr);width:600px;height:69px;margin:11px auto 0;padding:11px 11px 0'>"
		   "<div class='cr'>" +
			rows[0] + "</div><div style='margin:4px 0 8px;background:#444'></div><div class='cr'>" + rows[1] + "</div></div><p id='after'>after the bar</p>";
}

static const char *CORNER_CSS = ".cr { display: flex; align-items: center; padding: 0 8px; } .cs { position: relative; flex: 0 1 40px; min-width: 0; height: 40px; } .ci { position: absolute; top: 4px; left: 4px; width: 24px; height: 24px; } .cc { position: absolute; right: 0; bottom: -1px; font-size: 18px; line-height: 1; }";

TEST_CASE("[HtmlUI][Perf][Incremental] a count in the corner of a slot is laid out alone, whatever width its text takes") {
	IncPage page(corner_count_html(6), CORNER_CSS);
	CHECK(page.diff_from_scratch().is_empty());
	const char *texts[] = { "7", "1234", "", "99", "100000", "5" };
	const uint32_t regions = page.tree.positioned_regions;
	const uint32_t fulls = page.tree.incremental_layouts;
	for (int i = 0; i < 12; i++) {
		Fixture::Edit e = { i % 2 ? "c2" : "c9", "t", texts[i % 6] };
		apply_edit(page, e);
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("after text %d: %s", i, diff));
	}
	CHECK_MESSAGE(page.tree.incremental_layouts - fulls == 12, "every edit takes the incremental path");
	CHECK_MESSAGE(page.tree.positioned_regions - regions >= 11, vformat("only %d of 12 edits laid the count out alone", (int)(page.tree.positioned_regions - regions)));
	// What the count is given in its own style still gives what a full layout gives: a width, a margin, a left edge, a wide font.
	const char *styles[] = { "width: 30px", "margin-right: 7px", "left: 2px; right: auto", "font-size: 40px", "right: 5px; bottom: 3px", "padding: 2px 5px; border: 1px solid", "" };
	for (int i = 0; i < 7; i++) {
		Fixture::Edit e = { "c3", "s", styles[i] };
		apply_edit(page, e);
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("after style %d: %s", i, diff));
	}
	// A slot that is moved (the row is told another padding) takes its count with it.
	apply_edit(page, Fixture::Edit{ "bar", "s", "box-sizing:border-box;display:grid;grid-template-columns:minmax(0,1fr) 3px minmax(0,1fr);width:600px;height:69px;margin:11px auto 0;padding:11px 31px 0" });
	CHECK(page.diff_from_scratch().is_empty());
	apply_edit(page, Fixture::Edit{ "c5", "t", "123456789" });
	CHECK(page.diff_from_scratch().is_empty());
	run_random("counts in the corner of slots", corner_count_html(6), 563, 150, false, CORNER_CSS);
	run_random("counts in the corner of slots, risky edits", corner_count_html(4), 5630, 100, true, CORNER_CSS);
}

TEST_CASE("[HtmlUI][Perf][Incremental] the item that fills a fixed-size row is laid out alone, as a slider's track") {
	const char *CSS = ".in { display: flex; width: 300px; height: 24px; align-items: center } .tr { display: flex; flex: 1 1 auto; min-width: 0; height: 8px; margin: 0 1px; border: 1px solid #333 }"
					  " .p { flex: 1 1 0%; min-width: 0; height: 100% } .th { flex: none; width: 16px; height: 16px; margin: -5px -2px 0 -1px }";
	struct Case {
		const char *what;
		const char *in; // the container's style
		const char *track; // its item's
		const char *after; // what follows the item in the container
		bool alone;
	} cases[] = {
		{ "fills", "", "", "", true },
		{ "in a fixed-size grid item", "grid-area: 1 / 1", "", "", true },
		{ "a container as wide as its content", "width:max-content", "", "", false },
		{ "a container as high as its content", "height:auto", "", "", false },
		{ "a minimum that reads the content", "", "min-width:auto", "", false },
		{ "a maximum", "", "max-width:max-content", "", false },
		{ "as high as its content", "", "height:auto", "", false },
		{ "does not grow", "", "flex-grow:0", "", false },
		{ "grows by a part", "", "flex-grow:0.5", "", false },
		{ "does not shrink", "", "flex-shrink:0", "", false },
		{ "a second item", "", "", "<i>second</i>", false },
		{ "a column", "flex-direction:column", "", "", false },
	};
	for (const Case &c : cases) {
		const bool grid = String(c.in).contains("grid-area");
		const String html = vformat("<div id=\"top\" style=\"%s\"><p id=\"above\">above</p><div class=\"in\" id=\"in\" style=\"%s\"><div class=\"tr\" id=\"tr\" style=\"%s\"><div class=\"p\" id=\"a\">a</div><div class=\"th\"></div><div class=\"p\" id=\"b\">b</div></div>%s</div></div>", grid ? "display:grid" : "", c.in, c.track, c.after);
		IncPage page(html, CSS);
		page.tree.soft_regions_enabled = false; // (this is the rule for a region of a fixed size: a box that sizes by its content has its own test, [SoftRegions])
		CHECK(page.diff_from_scratch().is_empty());
		const BoxId track = page.tree.node_to_box.find(page.id("tr"))->value;
		const char *styles[] = { "flex-grow:0.2", "flex-grow:0.9", "flex-grow:0", "flex-grow:0.5;width:700px;flex-basis:auto" };
		for (int i = 0; i < 8; i++) {
			Fixture::Edit e = { i % 2 ? "a" : "b", "s", styles[(i * 3 + i / 4) % 4] };
			apply_edit(page, e);
			const String diff = page.diff_from_scratch();
			CHECK_MESSAGE(diff.is_empty(), vformat("%s, edit %d: %s", c.what, i, diff));
			const bool alone = page.tree.last_layout_regional && page.tree.last_regions.size() == 1 && page.tree.last_regions[0] == track;
			CHECK_MESSAGE(alone == c.alone, vformat("%s, edit %d", c.what, i));
		}
		for (const char *text : { "1234567890 1234567890 1234567890 1234567890 1234567890", "x" }) {
			Fixture::Edit e = { "a", "t", text };
			apply_edit(page, e);
			const String diff = page.diff_from_scratch();
			CHECK_MESSAGE(diff.is_empty(), vformat("%s, text: %s", c.what, diff));
		}
	}
}

TEST_CASE("[HtmlUI][Perf][Incremental] the box of an empty element is made new in place when its style changes") {
	const char *CSS = ".w { width: 300px } .f { height: 10px; background: #333; border: 1px solid #000 } .pb::before { content: 'x' } .pa::after { content: ''; display: block; height: 7px }";
	struct Case {
		const char *what;
		const char *owner;
		const char *element; // has id="e"
		bool renewed;
	} cases[] = {
		{ "a bar's fill", "", "<div class=\"f\" id=\"e\"></div>", true },
		{ "a flex item", "display:flex", "<div class=\"f\" id=\"e\"></div>", true },
		{ "a grid item", "display:grid", "<div class=\"f\" id=\"e\"></div>", true },
		{ "a relative box", "", "<div class=\"f\" id=\"e\" style=\"position:relative;top:2px\"></div>", true },
		{ "text inside", "", "<div class=\"f\" id=\"e\">t</div>", false },
		{ "a child", "", "<div class=\"f\" id=\"e\"><p></p></div>", false },
		{ "white space inside", "", "<div class=\"f\" id=\"e\"> </div>", false },
		{ "::before", "", "<div class=\"f pb\" id=\"e\"></div>", false },
		{ "::after", "", "<div class=\"f pa\" id=\"e\"></div>", false },
		{ "a button", "", "<button class=\"f\" id=\"e\" style=\"display:block\"></button>", false },
		{ "a picture", "", "<img class=\"f\" id=\"e\" style=\"display:block\">", false },
		{ "a field", "", "<input class=\"f\" id=\"e\" style=\"display:block\">", false },
	};
	// What each edit sets; the ones from `first_other` on make another kind of box, which is never made new in place.
	const char *styles[] = { "width:10%", "width:70%", "margin:5px 3px;width:40px", "flex-grow:2;min-width:20px", "overflow:hidden;height:30px", "height:4px", "display:flex;width:50px", "display:none", "width:33px", "position:absolute;width:20px;left:9px", "width:21px", "float:right;width:30px", "width:22px" };
	for (const Case &c : cases) {
		IncPage page(vformat("<p>above</p><div class=\"w\" style=\"%s\"><p>one</p>%s<p>two</p></div><p>below</p>", c.owner, c.element), CSS);
		CHECK(page.diff_from_scratch().is_empty());
		for (int i = 0; i < (int)std::size(styles); i++) {
			const uint32_t before = page.tree.renewed_boxes;
			Fixture::Edit e = { "e", "s", styles[i] };
			apply_edit(page, e);
			const String diff = page.diff_from_scratch();
			CHECK_MESSAGE(diff.is_empty(), vformat("%s, %s: %s", c.what, styles[i], diff));
			if (i < 6) {
				CHECK_MESSAGE((page.tree.renewed_boxes - before == 1) == c.renewed, vformat("%s, %s", c.what, styles[i]));
			}
		}
	}
}

TEST_CASE("[HtmlUI][Perf][Incremental] a content-sized grid item is not a region, and the layout stays right") {
	// No fixed size: the item's size is the content's, so a change inside it moves the grid (never confined).
	IncPage page(slot_grid_html("", 24), SLOT_CSS);
	page.tree.soft_regions_enabled = false; // (the rule for a region of a fixed size: a box that sizes by its content has its own test, [SoftRegions])
	CHECK(page.diff_from_scratch().is_empty());
	const uint32_t before = page.tree.region_layouts;
	for (int i = 0; i < 6; i++) {
		Fixture::Edit e = { "n3", "t", i % 2 ? "1234567890123456789012345678901234567890" : "5" };
		apply_edit(page, e);
		CHECK_MESSAGE(page.diff_from_scratch().is_empty(), "content-sized grid item");
	}
	CHECK(page.tree.region_layouts == before);
	// Baseline-aligned fixed-size items read the baseline inside them.
	IncPage base_page(slot_grid_html("width:48px;height:48px;align-self:baseline", 12), SLOT_CSS);
	base_page.tree.soft_regions_enabled = false;
	for (int i = 0; i < 4; i++) {
		Fixture::Edit e = { "n2", "t", i % 2 ? "x" : "y" };
		apply_edit(base_page, e);
		CHECK(base_page.diff_from_scratch().is_empty());
	}
	CHECK(base_page.tree.region_layouts == 0);
}

// A tooltip in a slot: an absolutely positioned box whose containing block is the page, shown by a change inside a fixed-size grid item.
static String tooltip_grid_html(const char *p_cell_css, int p_cells) {
	String h = "<div id='grid' style='display:grid;grid-template-columns:repeat(6,60px);grid-auto-rows:40px;gap:6px 4px;margin:30px 0 0 20px'>";
	for (int i = 0; i < p_cells; i++) {
		h += vformat("<div class='cell' id='c%d' style='%s'>A%d<div class='tip' id='tip%d'><b>Item A%d</b><span>Damage %d</span></div></div>", i, p_cell_css, i, i, i, i % 40);
	}
	return h + "</div><p id='after'>after the grid</p>";
}

static const char *TIP_CSS = ".cell { width: 60px; height: 40px; padding: 6px; border: 1px solid #333; } .tip { display: none; position: absolute; margin: -14px 0 0 50px; padding: 4px; width: 120px; border: 1px solid #fa0; }"
							 " .tip b { display: block; } .tip span { display: block; font-size: 12px; } .shown { display: block; }";

TEST_CASE("[HtmlUI][Perf][Incremental] a transform that comes or goes lays nothing out, unless it contains a positioned box") {
	IncPage page(slot_grid_html("width:48px;height:48px", 24) + "<div id='box'><div id='in' style='position:absolute;top:5px;left:5px'>in</div></div>", String(SLOT_CSS) + ".up { transform: translateY(400px); } .blur { filter: blur(2px); }");
	const uint32_t regions = page.tree.region_layouts;
	uint32_t patches = page.tree.transform_patches;
	const char *classes[] = { "slot up", "slot", "slot blur", "slot" };
	for (int i = 0; i < 4; i++) {
		apply_edit(page, Fixture::Edit{ "s21", "c", classes[i] });
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("after class '%s': %s", classes[i], diff));
		CHECK(page.tree.transform_patches - patches == 1);
		patches = page.tree.transform_patches;
	}
	CHECK(page.tree.region_layouts == regions);
	// With an absolute box inside, it is placed by the one that has the transform now.
	for (const char *cls : { "up", "", "blur", "" }) {
		apply_edit(page, Fixture::Edit{ "box", "c", cls });
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("with a positioned box inside, after class '%s': %s", cls, diff));
	}
	CHECK(page.tree.transform_patches == patches);
	// Together with another change of the same element.
	apply_edit(page, Fixture::Edit{ "s21", "s", "width:30px;height:48px;transform:scale(2)" });
	CHECK(page.diff_from_scratch().is_empty());
}

TEST_CASE("[HtmlUI][Perf][Incremental] the scroll range follows a change from one transform to another, with no layout") {
	// A box at the bottom of the page, one in a scroller, one inside two boxes that do not move, and a sticky box beside them.
	IncPage page("<div style='position:sticky;top:0;height:20px'>top</div><div id='port' style='overflow:auto;width:200px;height:100px'><div id='in' style='width:50px;height:50px;transform:translateX(0)'>in</div></div>"
				 "<div><div id='wrap'><div id='low' style='width:80px;height:900px;transform:translateY(0)'>low</div></div></div>",
			"");
	const uint32_t layouts = page.tree.incremental_layouts + page.tree.full_layouts;
	struct Case {
		const char *id, *style;
	};
	const Case cases[] = {
		{ "low", "width:80px;height:900px;transform:translateY(400px)" },
		{ "low", "width:80px;height:900px;transform:translateY(40px) scale(1.5)" },
		{ "in", "width:50px;height:50px;transform:translateX(500px)" },
		{ "in", "width:50px;height:50px;transform:translateX(10px)" },
		{ "in", "width:50px;height:50px;transform:translateX(10px);transform-origin:0 200px;rotate:45deg" },
		{ "low", "width:80px;height:900px;transform:translateY(0)" },
	};
	for (const Case &c : cases) {
		const Vector2 document_size = page.tree.document_scroll_size;
		const int scrolls = page.moved_scrolls;
		apply_edit(page, Fixture::Edit{ c.id, "s", c.style });
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("#%s with '%s': %s", c.id, c.style, diff));
		CHECK(page.moved_scrolls > scrolls);
		CHECK((page.tree.document_scroll_size != document_size) == (String(c.id) == "low"));
	}
	CHECK(page.tree.incremental_layouts + page.tree.full_layouts == layouts);
}

TEST_CASE("[HtmlUI][Perf][Incremental] the scroll range follows an animated transform when the animation ends") {
	IncPage page("<div id='low' style='width:80px;height:900px;transform:translateY(0)'>low</div>", "#low { transition: transform 1s linear; }");
	const float before = page.tree.document_scroll_size.y;
	page.engine.animate(page.dom, page.result, 0.0);
	apply_edit(page, Fixture::Edit{ "low", "s", "width:80px;height:900px;transform:translateY(400px)" });
	for (double t : { 0.25, 0.5, 0.75 }) {
		page.engine.animate(page.dom, page.result, t);
		page.update();
		CHECK(page.tree.document_scroll_size.y == before);
	}
	page.engine.animate(page.dom, page.result, 1.5);
	page.update();
	CHECK(page.tree.document_scroll_size.y > before + 350.0f);
	CHECK(page.diff_from_scratch().is_empty());
}

TEST_CASE("[HtmlUI][Perf][Incremental] with a popover open or an anchored box on the page, a slot is still laid out alone") {
	const String grid = slot_grid_html("width:48px;height:48px", 24);
	struct Case {
		const char *name;
		const char *extra; // after the grid
		bool in_top_layer; // #pop
		const char *implicit; // the anchor of #pop
	};
	const Case cases[] = {
		{ "an open popover", "<div id='pop' style='position:fixed;left:30px;top:30px;width:100px'>popover <b id='inpop'>1</b></div>", true, nullptr },
		{ "a tooltip on a slot", "<div id='pop' style='position:fixed;position-area:bottom;'>tip <b id='inpop'>1</b></div>", true, "s9" },
		{ "a box at a named anchor", "<div id='pop' style='position:absolute;position-anchor:--a;position-area:right'>here <b id='inpop'>1</b></div>", false, nullptr },
	};
	for (const Case &c : cases) {
		IncPage page(grid + c.extra, SLOT_CSS);
		apply_edit(page, Fixture::Edit{ "s3", "s", "width:48px;height:48px;anchor-name:--a" });
		if (c.in_top_layer) {
			page.dom.top_layer_add(page.id("pop"));
		}
		if (c.implicit) {
			page.dom.set_implicit_anchor(page.id("pop"), page.id(c.implicit));
		}
		page.update(true);
		REQUIRE_MESSAGE(page.diff_from_scratch().is_empty(), c.name);
		const uint32_t before = page.tree.region_layouts;
		const char *texts[] = { "7", "1234567890 a long count that wraps and overflows the slot", "", "99" };
		for (int i = 0; i < 12; i++) {
			apply_edit(page, Fixture::Edit{ i % 2 ? "n8" : "n14", "t", texts[i % 4] });
			const String diff = page.diff_from_scratch();
			CHECK_MESSAGE(diff.is_empty(), vformat("%s, after text %d: %s", c.name, i, diff));
		}
		CHECK_MESSAGE(page.tree.region_layouts - before >= 11, vformat("%s: only %d of 12 edits were laid out as a region of their own", c.name, (int)(page.tree.region_layouts - before)));
		// What does reach it: its own content, its anchor, a new anchor of the same name, and the page's flow above the anchor.
		const Fixture::Edit reaching[] = {
			{ "inpop", "t", "a much longer text than before" },
			{ "s9", "s", "width:48px;height:20px;margin-left:10px" },
			{ "s3", "s", "width:48px;height:30px;anchor-name:--a" },
			{ "n3", "t", "in the anchor" },
			{ "n17", "s", "anchor-name:--a" },
			{ "n17", "s", "" },
			{ "grid", "s", "display:grid;grid-template-columns:repeat(6,60px);margin:40px" },
			{ "pop", "s", "display:none" },
			{ "n8", "t", "x" },
		};
		for (const Fixture::Edit &e : reaching) {
			apply_edit(page, e);
			const String diff = page.diff_from_scratch();
			CHECK_MESSAGE(diff.is_empty(), vformat("%s, after an edit of %s: %s", c.name, e.id, diff));
		}
		if (c.in_top_layer) {
			page.dom.top_layer_remove(page.id("pop"));
			apply_edit(page, Fixture::Edit{ "n8", "t", "closed" });
			CHECK(page.diff_from_scratch().is_empty());
		}
		RandomPCG rng(99);
		for (int i = 0; i < 80 * soak_factor(); i++) {
			const String what = random_edit(page, rng, false);
			page.update();
			const String diff = page.diff_from_scratch();
			REQUIRE_MESSAGE(diff.is_empty(), vformat("%s, random edit %d (%s): %s", c.name, i, what, diff));
		}
	}
}

TEST_CASE("[HtmlUI][Perf][Incremental] an anchored box inside a slot follows an edit of the slot") {
	const String tip = "<div id='pop' style='position:absolute;position-anchor:--n;position-area:bottom right;width:30px'>tip</div></div>";
	for (const char *slot_css : { "width:48px;height:48px;position:relative", "width:48px;height:48px" }) {
		String html = slot_grid_html(slot_css, 12);
		html = html.replace("<span class='ct' id='n8'>9</span></div>", "<span class='ct' id='n8' style='anchor-name:--n'>9</span>" + tip);
		REQUIRE(html.contains("id='pop'"));
		IncPage page(html, SLOT_CSS);
		for (const char *text : { "1234567890", "7", "a long count that wraps", "" }) {
			apply_edit(page, Fixture::Edit{ "n8", "t", text });
			const String diff = page.diff_from_scratch();
			CHECK_MESSAGE(diff.is_empty(), slot_css, ", ", text, ": ", diff);
		}
	}
}

TEST_CASE("[HtmlUI][Perf][Incremental] a tooltip shown inside a fixed-size grid item is laid out with the item alone") {
	IncPage page(tooltip_grid_html("", 24), TIP_CSS);
	CHECK(page.diff_from_scratch().is_empty());
	const uint32_t before = page.tree.region_layouts;
	const int shown_cells[] = { 3, 3, 9, 9, 14, 14, 20 };
	for (int i = 0; i < 7; i++) {
		const String tip = vformat("tip%d", shown_cells[i]);
		const String cls = i % 2 == 0 ? "tip shown" : "tip";
		const CharString tip_utf8 = tip.utf8();
		const CharString cls_utf8 = cls.utf8();
		const Fixture::Edit e = { tip_utf8.get_data(), "c", cls_utf8.get_data() };
		apply_edit(page, e);
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("after showing or hiding tip %d: %s", shown_cells[i], diff));
	}
	CHECK_MESSAGE(page.tree.region_layouts - before >= 6, vformat("only %d of 7 tooltip edits were laid out as a region of their own", (int)(page.tree.region_layouts - before)));
	// A tooltip that is shown while the text around it changes, and one that makes the page taller (it is at the bottom of the grid).
	apply_edit(page, Fixture::Edit{ "tip23", "c", "tip shown" });
	CHECK(page.diff_from_scratch().is_empty());
	apply_edit(page, Fixture::Edit{ "tip23", "s", "margin:300px 0 0 0;height:900px" });
	CHECK(page.diff_from_scratch().is_empty());
	apply_edit(page, Fixture::Edit{ "tip23", "s", "" });
	apply_edit(page, Fixture::Edit{ "tip23", "c", "tip" });
	CHECK(page.diff_from_scratch().is_empty());
	// Random: tooltips shown and hidden, two at once, their cells' text changed.
	RandomPCG rng(4242);
	for (int i = 0; i < 80; i++) {
		const int cell = rng.rand() % 24;
		const int what = rng.rand() % 4;
		const String tip = vformat("tip%d", cell), cid = vformat("c%d", cell);
		String desc;
		if (what == 0) {
			apply_edit(page, Fixture::Edit{ tip.utf8().get_data(), "c", "tip shown" });
			desc = "show";
		} else if (what == 1) {
			apply_edit(page, Fixture::Edit{ tip.utf8().get_data(), "c", "tip" });
			desc = "hide";
		} else if (what == 2) {
			apply_edit(page, Fixture::Edit{ cid.utf8().get_data(), "t", rng.rand() % 2 ? "A long cell text that wraps around" : "x" });
			desc = "cell text";
		} else {
			apply_edit(page, Fixture::Edit{ tip.utf8().get_data(), "s", rng.rand() % 2 ? "margin:-30px 0 0 20px;width:200px" : "" });
			desc = "tip style";
		}
		const String diff = page.diff_from_scratch();
		REQUIRE_MESSAGE(diff.is_empty(), vformat("random edit %d (%s of cell %d): %s", i, desc, cell, diff));
	}
}

TEST_CASE("[HtmlUI][Perf][Incremental] a tooltip under a positioned ancestor is still right (the page is laid out from the root)") {
	// The cell is `position: relative` and so is the containing block of its tooltip, which a region contains; a relative box above it
	// would move the tooltip's place, which the region cannot tell: both must give what a full layout gives.
	IncPage inner(tooltip_grid_html("position:relative", 12), TIP_CSS);
	for (int i = 0; i < 4; i++) {
		const String tip = vformat("tip%d", 2 + i);
		apply_edit(inner, Fixture::Edit{ tip.utf8().get_data(), "c", "tip shown" });
		CHECK(inner.diff_from_scratch().is_empty());
	}
	IncPage outer(String("<div style='position:relative;left:7px;top:5px'>") + tooltip_grid_html("", 12) + "</div>", TIP_CSS);
	for (int i = 0; i < 4; i++) {
		const String tip = vformat("tip%d", 2 + i);
		apply_edit(outer, Fixture::Edit{ tip.utf8().get_data(), "c", "tip shown" });
		CHECK(outer.diff_from_scratch().is_empty());
	}
}

// ---- The per-frame work of the Control-vs-HtmlView benchmark screens (tests/bench_vs_control, task 203), style and layout only:
// HTML_UI_PERF_PROFILE=bench_inventory (or bench_hud) with HTML_UI_PERF_PROFILE_OUT=<file> samples one of them for perf_profile.py.

struct BenchScreen {
	const char *key;
	String html;
	const char *css;
	int frame_edits; // per frame
};

static String bench_inventory_html() {
	String h = "<div id='grid'>";
	for (int i = 0; i < 500; i++) {
		static const char *rarity[] = { "", " rare", " epic", " legendary", "" };
		h += vformat("<div class='slot%s%s' id='s%d'><div class='icon' style='background:#%06x'></div><span class='count' id='n%d'>%d</span></div>", rarity[i % 5], i % 17 == 0 ? " locked" : "", i, (i * 2654435) & 0xffffff, i, 1 + i % 99);
	}
	return h + "</div><div class='cap'>Inventory: 500 slots</div>";
}

static const char *BENCH_INVENTORY_CSS = R"(
	#grid { margin: 24px 0 0 24px; display: grid; grid-template-columns: repeat(36, 48px); grid-auto-rows: 48px; gap: 4px; }
	.slot { display: grid; width: 48px; height: 48px; background: #2b3243; border: 2px solid transparent; border-radius: 6px; }
	.slot.rare { border-color: #4a7bd0; } .slot.epic { border-color: #a35bd6; } .slot.legendary { border-color: #ffb000; }
	.slot.locked { opacity: 0.4; } .slot.sel { background: #4a5578; border-color: #ffffff; }
	.icon { grid-area: 1 / 1; margin: 4px; width: 36px; height: 36px; }
	.count { grid-area: 1 / 1; margin: 22px 0 0 22px; font-size: 11px; }
	.cap { position: absolute; left: 24px; top: 800px; font-size: 20px; color: #ffb000; }
)";

static void bench_inventory_frame(IncPage &p_page, int p_frame, int &r_selected) {
	for (int k = 0; k < 5; k++) {
		const int i = (p_frame * 13 + k * 97) % 500;
		const NodeId n = p_page.id(vformat("n%d", i).utf8().get_data());
		p_page.dom.set_text(p_page.dom.get(n).first_child, String::num_int64((p_frame + k) % 99 + 1));
	}
	const int sel = (p_frame * 7) % 500;
	if (r_selected >= 0) {
		const NodeId o = p_page.id(vformat("s%d", r_selected).utf8().get_data());
		const String *c = p_page.dom.get_attribute(o, "class");
		p_page.dom.set_attribute(o, "class", c->replace(" sel", ""));
	}
	r_selected = sel;
	const NodeId n = p_page.id(vformat("s%d", sel).utf8().get_data());
	const String *c = p_page.dom.get_attribute(n, "class");
	p_page.dom.set_attribute(n, "class", *c + " sel");
	p_page.update();
}

static String bench_hud_html() {
	String h = "<div class='bar' style='top:32px;height:28px'><div class='fill' id='hp' style='background:#d03a3a;width:100%'><span id='hptxt'>HP 100</span></div></div>";
	h += "<div class='bar' style='top:68px;height:20px'><div class='fill' id='mana' style='background:#3a6fd0;width:100%;font-size:12px'><span id='mptxt'>MP 100</span></div></div>";
	h += "<div class='bar' style='top:94px;height:12px'><div class='fill' id='stam' style='background:#3aa05a;width:100%'></div></div>";
	h += "<div class='a score' id='score'>SCORE 000000</div><div class='a timer' id='timer'>TIME 00:00.0</div><div class='a ammo' id='ammo'>30 / 120</div>";
	h += "<div class='a fps' id='fps'>FPS 144  PING 23ms</div><div class='a compass'>N   NE   E   SE   S</div><div class='a mini'></div>";
	for (int k = 0; k < 8; k++) {
		h += vformat("<div class='a st' style='left:%dpx' id='st%d'>%d</div>", 40 + k * 44, k, k * 3 + 1);
	}
	h += "<div class='a quests'><h3>QUESTS</h3>";
	for (int k = 0; k < 4; k++) {
		h += vformat("<p id='q%d'>Quest number %d  0/10</p>", k, k);
	}
	h += "</div><div class='a chat'>";
	for (int k = 0; k < 6; k++) {
		h += vformat("<p id='c%d'>Mira: over here %d</p>", k, k);
	}
	return h + "</div><button class='a btn' id='potion'>Use potion</button><div class='a bs' id='bs'></div>";
}

static const char *BENCH_HUD_CSS = R"(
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

static void bench_set_text(IncPage &p_page, const char *p_id, const String &p_text) {
	const NodeId n = p_page.id(p_id);
	const NodeId t = p_page.dom.get(n).first_child;
	if (t != INVALID_NODE) {
		p_page.dom.set_text(t, p_text);
	}
}

static void bench_hud_frame(IncPage &p_page, int p_frame) {
	const int hp = 50 + (p_frame * 7) % 50;
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	p_page.engine.set_inline_property(p_page.dom, p_page.id("hp"), "width", vformat("%d%%", hp));
	p_page.engine.set_inline_property(p_page.dom, p_page.id("mana"), "width", vformat("%d%%", 50 + (p_frame * 11) % 50));
	p_page.engine.set_inline_property(p_page.dom, p_page.id("stam"), "width", vformat("%d%%", 50 + (p_frame * 17) % 50));
	p_page.t_inline = double(OS::get_singleton()->get_ticks_usec() - t0);
	bench_set_text(p_page, "hptxt", vformat("HP %d", hp));
	bench_set_text(p_page, "mptxt", vformat("MP %d", p_frame % 100));
	bench_set_text(p_page, "score", vformat("SCORE %06d", p_frame * 37));
	bench_set_text(p_page, "timer", vformat("TIME %02d:%04.1f", p_frame / 3750, Math::fmod(p_frame * 0.016, 60.0)));
	bench_set_text(p_page, "ammo", vformat("%d / %d", 30 - p_frame % 31, 120 - p_frame / 31 % 120));
	bench_set_text(p_page, "fps", vformat("FPS %d  PING %dms", 140 + p_frame % 9, 20 + p_frame % 7));
	bench_set_text(p_page, vformat("st%d", p_frame % 8).utf8().get_data(), String::num_int64(p_frame % 97));
	bench_set_text(p_page, vformat("q%d", p_frame % 4).utf8().get_data(), vformat("Quest number %d  %d/10", p_frame % 4, p_frame % 11));
	bench_set_text(p_page, vformat("c%d", p_frame % 6).utf8().get_data(), vformat("Mira: over here %d", p_frame % 100));
	p_page.update();
}

TEST_CASE("[HtmlUI][Perf][Bench] per-frame style and layout of the benchmark's inventory and HUD screens") {
	[[maybe_unused]] const String prof = OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE");
	for (int which = 0; which < 2; which++) {
		const char *key = which == 0 ? "bench_inventory" : "bench_hud";
		IncPage page(which == 0 ? bench_inventory_html() : bench_hud_html(), which == 0 ? BENCH_INVENTORY_CSS : BENCH_HUD_CSS, Vector2(1920, 1080));
		int selected = -1;
		auto frame = [&](int p_frame) {
			if (which == 0) {
				bench_inventory_frame(page, p_frame, selected);
			} else {
				bench_hud_frame(page, p_frame);
			}
		};
		for (int i = 0; i < 20; i++) {
			frame(i);
		}
#if defined(__linux__) && !defined(__ANDROID__)
		if (prof == key) {
			TestHtmlUIPerf::profile_fn([&](int p_iter) { frame(100 + p_iter); }, OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE_OUT"));
			continue;
		}
#endif
		LocalVector<double> style_ms, layout_ms, inline_ms;
		paragraph_cache_reset_stats();
		const uint32_t regions0 = page.tree.region_layouts, inc0 = page.tree.incremental_layouts, full0 = page.tree.full_layouts;
		for (int i = 0; i < 200; i++) {
			frame(100 + i);
			style_ms.push_back(page.t_style);
			layout_ms.push_back(page.t_layout);
			inline_ms.push_back(page.t_inline);
		}
		print_line(vformat("%s: style %.3f ms, layout %.3f ms per frame (200 frames; %d boxes; %d regions, %d incremental, %d full)", key, TestHtmlUIPerf::Sample::median(style_ms) / 1000.0, TestHtmlUIPerf::Sample::median(layout_ms) / 1000.0, (int)page.tree.boxes.size(), (int)(page.tree.region_layouts - regions0), (int)(page.tree.incremental_layouts - inc0), (int)(page.tree.full_layouts - full0)));
		if (which == 1) {
			print_line(vformat("%s: set_inline_property x3 %.3f ms per frame", key, TestHtmlUIPerf::Sample::median(inline_ms) / 1000.0));
		}
		{
			const ParagraphCacheStats ps = paragraph_cache_stats();
			print_line(vformat("%s: paragraph cache per frame: %.1f hits, %.1f misses (shaped)", key, ps.hits / 200.0, ps.misses / 200.0));
		}
		CHECK_MESSAGE(page.diff_from_scratch().is_empty(), key);
	}
}

// What a screen costs the first time it is shown, the benchmark's "load: first frame ready" row (task 203): a new HtmlView with the
// HUD page, up to its first update. HTML_UI_PERF_PROFILE=first_frame with HTML_UI_PERF_PROFILE_OUT=<file> samples it.
TEST_CASE("[HtmlUI][Perf][FirstFrame] a new view's first update, HUD page") {
	const String html = bench_hud_html();
	const String css = String(BENCH_HUD_CSS);
	auto one = [&](double *r_parts) {
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(1920, 1080));
		view->set_content_minimum_size(false);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->add_stylesheet_string("* { box-sizing: border-box; } body { margin: 0; font-size: 16px; } " + css);
		view->load_html_string(html);
		const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
		view->update_now();
		const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
		const Dictionary d = view->get_update_timings();
		if (r_parts) {
			r_parts[0] = double(t1 - t0) / 1000.0;
			r_parts[1] = double(t2 - t1) / 1000.0;
			r_parts[2] = double(int64_t(d["sheets"])) / 1000.0;
			r_parts[3] = double(int64_t(d["style"])) / 1000.0;
			r_parts[4] = double(int64_t(d["layout"])) / 1000.0;
			r_parts[5] = double(int64_t(d["display_list"])) / 1000.0;
			r_parts[6] = double(int64_t(d["paint"])) / 1000.0;
		}
		memdelete(view);
	};
	for (int i = 0; i < 3; i++) {
		one(nullptr); // the first view of the process warms fonts and tables
	}
#if defined(__linux__) && !defined(__ANDROID__)
	if (OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE") == "first_frame") {
		TestHtmlUIPerf::profile_fn([&](int) { one(nullptr); }, OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE_OUT"));
		return;
	}
#endif
	LocalVector<double> cols[7];
	for (int i = 0; i < 20; i++) {
		double parts[7] = {};
		one(parts);
		for (int k = 0; k < 7; k++) {
			cols[k].push_back(parts[k]);
		}
	}
	print_line(vformat("first frame (HUD page, ms): load_html_string %.2f, update_now %.2f = sheets %.2f + style %.2f + layout %.2f + display list %.2f + paint %.2f", TestHtmlUIPerf::Sample::median(cols[0]), TestHtmlUIPerf::Sample::median(cols[1]), TestHtmlUIPerf::Sample::median(cols[2]), TestHtmlUIPerf::Sample::median(cols[3]), TestHtmlUIPerf::Sample::median(cols[4]), TestHtmlUIPerf::Sample::median(cols[5]), TestHtmlUIPerf::Sample::median(cols[6])));
}

// A new view's first update clears the registered faces; with none registered that must not start over the fonts, the metrics and the
// system font lookups of the last view (task 203: it was most of the first layout), and what a face being added does clear must not
// make the engine's emoji copy again.
// The chains this compares end in the editor's built-in fallback faces (make_builtin_fallbacks()), which an export template has none of.
#ifdef TOOLS_ENABLED
TEST_CASE("[HtmlUI][Perf][FirstFrame] clearing no faces keeps the resolved fonts, adding one keeps the emoji copy") {
	FontResolver::clear_font_faces(true);
	ComputedStyle style;
	const Ref<Font> first = FontResolver::resolve(style);
	REQUIRE(first.is_valid());
	FontResolver::clear_font_faces(); // what a new view does first
	CHECK(FontResolver::resolve(style) == first);
	Ref<FontFile> face;
	face.instantiate();
	FontResolver::register_font_face("PerfFace", 400, FONT_STYLE_NORMAL, face);
	const Ref<Font> second = FontResolver::resolve(style);
	REQUIRE(second.is_valid());
	CHECK(second != first); // a face was added: the chains are made again
	// The theme's default font, sized as Chrome sizes emoji, is a copy the engine makes once: both chains use that one.
	auto fonts_of = [](const Ref<Font> &p_chain) {
		HashSet<uint64_t> ids;
		Ref<FontVariation> fv = p_chain;
		if (fv.is_valid()) {
			ids.insert(fv->get_base_font()->get_instance_id());
			const TypedArray<Font> fb = fv->get_fallbacks();
			for (int i = 0; i < fb.size(); i++) {
				ids.insert(Object::cast_to<Font>(fb[i])->get_instance_id());
			}
		}
		return ids;
	};
	const HashSet<uint64_t> a = fonts_of(first), b = fonts_of(second);
	bool shared = false;
	for (const uint64_t &id : a) {
		shared = shared || b.has(id);
	}
	CHECK(shared);
	FontResolver::clear_font_faces(true);
}
#endif // TOOLS_ENABLED

// ---- Layout damage soundness and precision (task 397 part a) ----

struct BoxPaintSnap {
	bool live = false;
	NodeId node = INVALID_NODE;
	BoxType type = BOX_BLOCK_CONTAINER;
	BoxId parent = INVALID_BOX;
	BoxId first_child = INVALID_BOX;
	BoxId next_sibling = INVALID_BOX;
	const ComputedStyle *style = nullptr;
	Rect2 border_rect;
	EdgeSizes border, padding, scrollbar;
	Vector2 scroll_size, scroll_min, sticky_shift;
	bool contents_skipped = false;
	bool position_hidden = false;
	bool top_layer = false;
	uint64_t frags_hash = 0;

	// An element whose style moved to another slot of the style pool (task 400 part B) has another address, with a style that may
	// differ in what only paints: layout damage is about what layout reads. (The slot the snapshot saw is parked, not freed, until
	// the frame ends.)
	static bool same_style(const ComputedStyle *p_a, const ComputedStyle *p_b) {
		return p_a == p_b || (p_a && p_b && (css_diff_styles(*p_a, *p_b) & STYLE_DIFF_LAYOUT) == 0);
	}

	bool operator==(const BoxPaintSnap &p_o) const {
		return live == p_o.live && node == p_o.node && type == p_o.type && parent == p_o.parent && first_child == p_o.first_child && next_sibling == p_o.next_sibling && same_style(style, p_o.style) && border_rect == p_o.border_rect && border.top == p_o.border.top && border.right == p_o.border.right && border.bottom == p_o.border.bottom && border.left == p_o.border.left && padding.top == p_o.padding.top && padding.right == p_o.padding.right && padding.bottom == p_o.padding.bottom && padding.left == p_o.padding.left && scrollbar.top == p_o.scrollbar.top && scrollbar.right == p_o.scrollbar.right && scrollbar.bottom == p_o.scrollbar.bottom && scrollbar.left == p_o.scrollbar.left && scroll_size == p_o.scroll_size && scroll_min == p_o.scroll_min && sticky_shift == p_o.sticky_shift && contents_skipped == p_o.contents_skipped && position_hidden == p_o.position_hidden && top_layer == p_o.top_layer && frags_hash == p_o.frags_hash;
	}
};

static uint64_t damage_mix(uint64_t p_h, uint64_t p_v) {
	return (p_h ^ p_v) * 0x9E3779B97F4A7C15ULL;
}

static uint64_t damage_f32(float p_f) {
	uint32_t u = 0;
	memcpy(&u, &p_f, sizeof(u));
	return u;
}

static uint64_t snap_box_frags(const Box &p_b) {
	uint64_t h = damage_mix(0xF2A6ULL, (uint64_t)p_b.text_fragments.size());
	for (const TextFragment &tf : p_b.text_fragments) {
		h = damage_mix(h, damage_f32(tf.rect.position.x) | (damage_f32(tf.rect.position.y) << 32));
		h = damage_mix(h, damage_f32(tf.rect.size.x) | (damage_f32(tf.rect.size.y) << 32));
		h = damage_mix(h, damage_f32(tf.baseline) | (damage_f32(tf.inset()) << 32));
		h = damage_mix(h, tf.shaped.get_id());
	}
	h = damage_mix(h, (uint64_t)p_b.inline_fragments.size());
	for (const InlineFragment &fr : p_b.inline_fragments) {
		h = damage_mix(h, damage_f32(fr.border_rect.position.x) | (damage_f32(fr.border_rect.position.y) << 32));
		h = damage_mix(h, damage_f32(fr.border_rect.size.x) | (damage_f32(fr.border_rect.size.y) << 32));
	}
	h = damage_mix(h, (uint64_t)p_b.block_fragments.size());
	for (const InlineFragment &fr : p_b.block_fragments) {
		h = damage_mix(h, damage_f32(fr.border_rect.position.x) | (damage_f32(fr.border_rect.position.y) << 32));
		h = damage_mix(h, damage_f32(fr.border_rect.size.x) | (damage_f32(fr.border_rect.size.y) << 32));
	}
	h = damage_mix(h, (uint64_t)p_b.column_rules.size());
	for (const Rect2 &r : p_b.column_rules) {
		h = damage_mix(h, damage_f32(r.position.x) | (damage_f32(r.position.y) << 32));
		h = damage_mix(h, damage_f32(r.size.x) | (damage_f32(r.size.y) << 32));
	}
	return h;
}

static LocalVector<BoxPaintSnap> snapshot_boxes(const LayoutTree &p_tree) {
	LocalVector<BoxPaintSnap> out;
	out.resize(p_tree.boxes.size());
	for (uint32_t i = 0; i < p_tree.boxes.size(); i++) {
		const Box &b = p_tree.boxes[i];
		BoxPaintSnap &s = out[i];
		s.live = i == 0 || b.parent != INVALID_BOX;
		if (!s.live) {
			continue;
		}
		s.node = b.node;
		s.type = b.type;
		s.parent = b.parent;
		s.first_child = b.first_child;
		s.next_sibling = b.next_sibling;
		s.style = b.style;
		s.border_rect = b.border_rect;
		s.border = b.border;
		s.padding = b.padding;
		s.scrollbar = b.scrollbar;
		s.scroll_size = b.scroll_size;
		s.scroll_min = b.scroll_min;
		s.sticky_shift = b.rare().sticky_shift;
		s.contents_skipped = b.contents_skipped;
		s.position_hidden = b.position_hidden;
		s.top_layer = b.top_layer;
		s.frags_hash = snap_box_frags(b);
	}
	return out;
}

static bool damage_covers_box(const LayoutTree &p_tree, BoxId p_box) {
	if (p_tree.damage.full) {
		return true;
	}
	if (p_tree.damage.self_boxes.has(p_box)) {
		return true;
	}
	for (BoxId a = p_box; a != INVALID_BOX; a = p_tree.boxes[a].parent) {
		if (p_tree.damage.subtree_boxes.has(a)) {
			return true;
		}
	}
	return false;
}

static String diff_box_snap(const BoxPaintSnap &p_a, const BoxPaintSnap &p_b) {
	String d;
	if (p_a.live != p_b.live) {
		d += "live ";
	}
	if (p_a.node != p_b.node) {
		d += "node ";
	}
	if (p_a.type != p_b.type) {
		d += "type ";
	}
	if (p_a.parent != p_b.parent) {
		d += "parent ";
	}
	if (p_a.first_child != p_b.first_child) {
		d += "first_child ";
	}
	if (p_a.next_sibling != p_b.next_sibling) {
		d += "next_sibling ";
	}
	if (p_a.style != p_b.style) {
		d += "style ";
	}
	if (p_a.border_rect != p_b.border_rect) {
		d += vformat("border_rect(%s->%s) ", String(p_a.border_rect), String(p_b.border_rect));
	}
	if (p_a.border.top != p_b.border.top || p_a.border.right != p_b.border.right || p_a.border.bottom != p_b.border.bottom || p_a.border.left != p_b.border.left) {
		d += "border ";
	}
	if (p_a.padding.top != p_b.padding.top || p_a.padding.right != p_b.padding.right || p_a.padding.bottom != p_b.padding.bottom || p_a.padding.left != p_b.padding.left) {
		d += "padding ";
	}
	if (p_a.scrollbar.top != p_b.scrollbar.top || p_a.scrollbar.right != p_b.scrollbar.right || p_a.scrollbar.bottom != p_b.scrollbar.bottom || p_a.scrollbar.left != p_b.scrollbar.left) {
		d += "scrollbar ";
	}
	if (p_a.scroll_size != p_b.scroll_size) {
		d += "scroll_size ";
	}
	if (p_a.scroll_min != p_b.scroll_min) {
		d += "scroll_min ";
	}
	if (p_a.sticky_shift != p_b.sticky_shift) {
		d += "sticky_shift ";
	}
	if (p_a.contents_skipped != p_b.contents_skipped) {
		d += "contents_skipped ";
	}
	if (p_a.position_hidden != p_b.position_hidden) {
		d += "position_hidden ";
	}
	if (p_a.top_layer != p_b.top_layer) {
		d += "top_layer ";
	}
	if (p_a.frags_hash != p_b.frags_hash) {
		d += "frags ";
	}
	return d;
}

static String verify_damage_covers_changes(const LayoutTree &p_tree, const LocalVector<BoxPaintSnap> &p_before, const Vector2 &p_doc_size_before, const Vector2 &p_doc_min_before) {
	if (p_tree.damage.full) {
		return String();
	}
	const LocalVector<BoxPaintSnap> after = snapshot_boxes(p_tree);
	if ((p_tree.document_scroll_size != p_doc_size_before || (!p_tree.boxes.is_empty() && p_tree.boxes[0].scroll_min != p_doc_min_before)) && !p_tree.damage.document_scroll_changed) {
		return "document scroll changed without damage.document_scroll_changed";
	}
	for (uint32_t i = 0; i < after.size(); i++) {
		if (!after[i].live) {
			continue;
		}
		const bool existed = i < p_before.size() && p_before[i].live;
		if (!existed || !(after[i] == p_before[i])) {
			if (!damage_covers_box(p_tree, i)) {
				// Box::next_sibling is part of the parent's child list: if only next_sibling changed, coverage of the parent suffices.
				if (existed) {
					BoxPaintSnap ignore_sib = p_before[i];
					ignore_sib.next_sibling = after[i].next_sibling;
					if (ignore_sib == after[i] && after[i].parent != INVALID_BOX && damage_covers_box(p_tree, after[i].parent)) {
						continue;
					}
				}
				const String fields = existed ? diff_box_snap(p_before[i], after[i]) : String("new");
				return vformat("box %d (node %d, type %d) changed [%s] without damage coverage", (int)i, (int)after[i].node, (int)after[i].type, fields);
			}
		}
	}
	return String();
}

TEST_CASE("[HtmlUI][Perf][Damage] an anchored box that follows a scroll is drawn again") {
	IncPage page("<div id='sc' style='width:200px;height:100px;overflow:auto'><div style='height:60px'></div><div id='a' style='width:50px;height:20px;anchor-name:--a'></div><div style='height:400px'></div></div>"
				 "<div id='pop' style='position:absolute;position-anchor:--a;position-area:right'>here <b>1</b></div>",
			"");
	const BoxId scroller = page.tree.node_to_box[page.id("sc")];
	const BoxId pop = page.tree.node_to_box[page.id("pop")];
	const Vector2 before_at = page.tree.boxes[pop].border_rect.position;
	const LocalVector<BoxPaintSnap> before = snapshot_boxes(page.tree);
	page.tree.damage.clear();
	page.tree.boxes[scroller].scroll_offset = Vector2(0, 35);
	page.layout.apply_sticky_offsets(page.dom, page.result, page.tree);
	CHECK(page.tree.boxes[pop].border_rect.position != before_at);
	CHECK_FALSE(page.tree.damage.full);
	const String err = verify_damage_covers_changes(page.tree, before, page.tree.document_scroll_size, page.tree.boxes[0].scroll_min);
	CHECK_MESSAGE(err.is_empty(), err);
}

TEST_CASE("[HtmlUI][Perf][Damage] layout damage covers every mutated box and stays small on local edits") {
	// 1. 500-slot inventory grid: one count edit damages only its slot; class highlight sets dirty_paint_self only on the two slots.
	{
		IncPage page(bench_inventory_html(), BENCH_INVENTORY_CSS, Vector2(1920, 1080));
		page.doc_scroll = Vector2();
		CHECK_FALSE(page.result.may_have_blend);
		page.tree.damage.clear();
		LocalVector<BoxPaintSnap> before = snapshot_boxes(page.tree);
		Vector2 doc_s = page.tree.document_scroll_size;
		Vector2 doc_m = page.tree.boxes[0].scroll_min;

		const NodeId n10 = page.id("n10");
		page.dom.set_text(page.dom.get(n10).first_child, "99");
		page.update();
		CHECK(page.layout_was_incremental);
		CHECK_FALSE(page.tree.damage.full);
		CHECK_MESSAGE(verify_damage_covers_changes(page.tree, before, doc_s, doc_m).is_empty(), verify_damage_covers_changes(page.tree, before, doc_s, doc_m));
		CHECK_MESSAGE(page.tree.damage.subtree_boxes.size() <= 2, "rebuilt subtree boxes: ", page.tree.damage.subtree_boxes.size());
		CHECK(page.diff_from_scratch().is_empty());

		// Highlight swap (paint-only): no layout runs, dirty_paint_self is set only on the changed slot, not #grid or body.
		page.tree.damage.clear();
		const NodeId s10 = page.id("s10");
		const NodeId grid = page.id("grid");
		page.dom.set_attribute(s10, "class", *page.dom.get_attribute(s10, "class") + " sel");
		page.engine.update(page.dom, page.result, false);
		CHECK(page.dom.get(s10).dirty_paint_self);
		CHECK_FALSE(page.dom.get(grid).dirty_paint_self);
		CHECK_FALSE(page.dom.get(page.dom.get_body()).dirty_paint_self);
		page.update();
		CHECK_FALSE(page.relaid_out);
		CHECK(page.tree.damage.is_empty());

		// A width edit on slot 5 forces Step 5 (cached root layout): damage must cover all shifted boxes and stay valid.
		page.tree.damage.clear();
		before = snapshot_boxes(page.tree);
		doc_s = page.tree.document_scroll_size;
		doc_m = page.tree.boxes[0].scroll_min;
		page.engine.set_inline_property(page.dom, page.id("s5"), "height", "64px");
		page.update();
		CHECK_MESSAGE(verify_damage_covers_changes(page.tree, before, doc_s, doc_m).is_empty(), verify_damage_covers_changes(page.tree, before, doc_s, doc_m));
		CHECK(page.diff_from_scratch().is_empty());
	}

	// 2. Tooltip grid (region path and root-cached path, including escaping abspos and document scroll growth).
	{
		IncPage page(tooltip_grid_html("", 24), TIP_CSS);
		page.doc_scroll = Vector2();
		const Fixture::Edit edits[] = {
			{ "tip3", "c", "tip shown" },
			{ "tip3", "c", "tip" },
			{ "tip23", "c", "tip shown" },
			{ "tip23", "s", "margin:300px 0 0 0;height:900px" },
			{ "tip23", "s", "" },
			{ "tip23", "c", "tip" },
		};
		for (const Fixture::Edit &e : edits) {
			page.tree.damage.clear();
			const LocalVector<BoxPaintSnap> before = snapshot_boxes(page.tree);
			const Vector2 doc_s = page.tree.document_scroll_size;
			const Vector2 doc_m = page.tree.boxes[0].scroll_min;
			apply_edit(page, e);
			const String err = verify_damage_covers_changes(page.tree, before, doc_s, doc_m);
			CHECK_MESSAGE(err.is_empty(), e.id, " ", e.kind, ": ", err);
			CHECK(page.diff_from_scratch().is_empty());
		}
	}

	// 3. Step 5 (cached root layout): flex/block reflow, text width changes, insert/remove, scroll container overflow growth.
	{
		const String html = R"(
			<div id='sc' style='width:240px;height:120px;overflow:auto;border:1px solid #333'>
				<div id='a' style='height:40px;background:#246'>short</div>
				<div id='b' style='height:40px;background:#468'>middle</div>
				<div id='c' style='height:40px;background:#68a'>end</div>
			</div>
			<div class='flex wrap' id='fx'>
				<div class='item' id='f0' style='width:80px'>one</div>
				<div class='item' id='f1' style='width:80px'>two</div>
				<div class='item rel' id='f2' style='width:80px;top:6px'>three</div>
			</div>
			<div id='below'>after everything</div>
		)";
		IncPage page(html, "");
		page.doc_scroll = Vector2();
		const Fixture::Edit edits[] = {
			{ "a", "s", "height:180px;background:#246" }, // grows scroll_size of #sc
			{ "a", "s", "height:40px;background:#246" }, // shrinks scroll_size of #sc
			{ "f0", "t", "much longer wrapping text inside flex item" },
			{ "f1", "s", "width:160px" },
			{ "fx", "a", "inserted child" },
			{ "fx", "r", "" },
			{ "b", "c", "hid" },
			{ "b", "c", "" },
		};
		for (const Fixture::Edit &e : edits) {
			page.tree.damage.clear();
			const LocalVector<BoxPaintSnap> before = snapshot_boxes(page.tree);
			const Vector2 doc_s = page.tree.document_scroll_size;
			const Vector2 doc_m = page.tree.boxes[0].scroll_min;
			apply_edit(page, e);
			const String err = verify_damage_covers_changes(page.tree, before, doc_s, doc_m);
			CHECK_MESSAGE(err.is_empty(), e.id, " ", e.kind, ": ", err);
			CHECK(page.diff_from_scratch().is_empty());
		}
	}

	// 4. Sticky header: scrolling marks sticky subtree only when sticky_shift changes.
	{
		const String html = "<div style='height:100px'>top</div><div id='st' style='position:sticky;top:0;height:40px'>sticky</div><div style='height:1500px'>body</div>";
		IncPage page(html, "");
		page.doc_scroll = Vector2();
		page.tree.boxes[0].scroll_offset = Vector2();
		page.layout.apply_sticky_offsets(page.dom, page.result, page.tree);
		page.tree.damage.clear();

		// Scroll within top 100px: sticky header hasn't engaged yet, sticky_shift stays (0,0).
		page.tree.boxes[0].scroll_offset = Vector2(0, 50);
		page.layout.apply_sticky_offsets(page.dom, page.result, page.tree);
		CHECK(page.tree.damage.is_empty());

		// Scroll past 100px: sticky header shifts and is marked damaged.
		LocalVector<BoxPaintSnap> before = snapshot_boxes(page.tree);
		page.tree.boxes[0].scroll_offset = Vector2(0, 250);
		page.layout.apply_sticky_offsets(page.dom, page.result, page.tree);
		CHECK_FALSE(page.tree.damage.is_empty());
		CHECK(verify_damage_covers_changes(page.tree, before, page.tree.document_scroll_size, page.tree.boxes[0].scroll_min).is_empty());
	}

	// 5. StyleResult::may_have_blend tracks mix-blend-mode.
	{
		IncPage page("<div id='m' style='width:40px;height:40px;background:#f00'></div>", "");
		CHECK_FALSE(page.result.may_have_blend);
		page.engine.set_inline_property(page.dom, page.id("m"), "mix-blend-mode", "multiply");
		page.update();
		CHECK(page.result.may_have_blend);
		page.engine.set_inline_property(page.dom, page.id("m"), "mix-blend-mode", "normal");
		page.update(true);
		CHECK_FALSE(page.result.may_have_blend);
	}

	// 6. content-visibility: auto relevance toggle covers the newly shown/hidden subtree.
	{
		IncPage page("<div id='cv' style='content-visibility:auto;contain-intrinsic-size:200px 40px'><p>inside</p></div><div id='after'>after</div>", "");
		page.doc_scroll = Vector2();
		const NodeId cv_node = page.id("cv");
		page.tree.damage.clear();
		LocalVector<BoxPaintSnap> before = snapshot_boxes(page.tree);
		Vector2 doc_s = page.tree.document_scroll_size;
		Vector2 doc_m = page.tree.boxes[0].scroll_min;
		page.tree.cv_relevant.insert(cv_node);
		page.dom.mark_dirty(cv_node, DIRTY_LAYOUT);
		page.update();
		String err = verify_damage_covers_changes(page.tree, before, doc_s, doc_m);
		CHECK_MESSAGE(err.is_empty(), "cv relevant on: ", err);

		page.tree.damage.clear();
		before = snapshot_boxes(page.tree);
		doc_s = page.tree.document_scroll_size;
		doc_m = page.tree.boxes[0].scroll_min;
		page.tree.cv_relevant.erase(cv_node);
		page.dom.mark_dirty(cv_node, DIRTY_LAYOUT);
		page.update();
		err = verify_damage_covers_changes(page.tree, before, doc_s, doc_m);
		CHECK_MESSAGE(err.is_empty(), "cv relevant off: ", err);
	}

	// 7. Randomised edits over flex, grid, block, and abspos documents.
	{
		Vector<BigDoc> docs = make_big_owner_docs();
		for (const BigDoc &d : docs) {
			IncPage page(d.html, "");
			page.doc_scroll = Vector2();
			for (const Fixture::Edit &e : d.edits) {
				page.tree.damage.clear();
				const LocalVector<BoxPaintSnap> before = snapshot_boxes(page.tree);
				const Vector2 doc_s = page.tree.document_scroll_size;
				const Vector2 doc_m = page.tree.boxes[0].scroll_min;
				apply_edit(page, e);
				const String err = verify_damage_covers_changes(page.tree, before, doc_s, doc_m);
				REQUIRE_MESSAGE(err.is_empty(), vformat("%s after %s %s '%s': %s", d.name, e.id, e.kind, e.value, err));
			}
		}
	}
}

} // namespace TestHtmlUIIncremental
