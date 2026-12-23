/**************************************************************************/
/*  test_html_ui_hidden_style.h                                           */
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
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/paint/svg_raster.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_accessibility.h"
#include "modules/html_ui/view/html_animation.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_inspector.h"
#include "modules/html_ui/view/html_view.h"

// Task 400, part A: no computed style for display: none subtrees.
// StyleEngine::update() stops at a display: none element, clears descendants when an element becomes display: none
// (and cancels CSS animations and transitions there), and computes styles on demand when a reader asks for a style
// inside a hidden subtree. These tests verify counts, equivalence against full styling (set_skip_hidden_subtrees_for_test(false)),
// CSS and Web Animation behaviour, and every reader that can query hidden subtrees.

namespace TestHtmlUIHiddenStyle {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, bool p_skip_hidden = true, Size2 p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->get_style_engine().set_skip_hidden_subtrees_for_test(p_skip_hidden);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String display_list_signature(const HtmlView &p_view) {
	const DisplayList &dl = p_view.get_display_list();
	const LayoutTree &lt = p_view.get_layout_tree();
	String out = vformat("ops=%d;", (int)dl.ops.size());
	for (uint32_t i = 0; i < dl.ops.size(); i++) {
		const PaintOp &op = dl.ops[i];
		String text;
		if (op.type == PAINT_TEXT && op.box != INVALID_BOX && op.box < lt.boxes.size()) {
			const Box &b = lt.boxes[op.box];
			if (op.text_fragment >= 0 && op.text_fragment < b.text_fragments.size()) {
				const TextFragment &tf = b.text_fragments[op.text_fragment];
				text = b.text.substr(tf.text_start, MAX(0, tf.text_end - tf.text_start));
			}
		}
		out += vformat("[%d:t=%d,r=(%.1f,%.1f,%.1f,%.1f),c=%s,bw=(%.1f,%.1f,%.1f,%.1f),o=%.2f,m=%d,f=%d,v=%d,p=%d,txt=%s]",
				(int)i, (int)op.type,
				op.shape.rect.position.x, op.shape.rect.position.y, op.shape.rect.size.x, op.shape.rect.size.y,
				op.color.to_html(true),
				op.border_widths[0], op.border_widths[1], op.border_widths[2], op.border_widths[3],
				op.x().opacity, op.x().mask_index >= 0 ? 1 : 0, op.x().filter_index >= 0 ? 1 : 0,
				op.x().viewport_index >= 0 ? 1 : 0, op.x().polygon_index >= 0 ? 1 : 0, text);
	}
	return out;
}

static String compare_views(HtmlView *p_skip, HtmlView *p_full, const Vector<String> &p_ids, const Vector<String> &p_extra_props = Vector<String>()) {
	const String layout_skip = JSON::stringify(p_skip->dump_layout());
	const String layout_full = JSON::stringify(p_full->dump_layout());
	if (layout_skip != layout_full) {
		return "layout dump differs:\n  skip=" + layout_skip + "\n  full=" + layout_full;
	}
	const String dl_skip = display_list_signature(*p_skip);
	const String dl_full = display_list_signature(*p_full);
	if (dl_skip != dl_full) {
		return "display list differs:\n  skip=" + dl_skip + "\n  full=" + dl_full;
	}
	for (const String &id : p_ids) {
		Ref<HtmlElement> es = p_skip->get_element_by_id(id);
		Ref<HtmlElement> ef = p_full->get_element_by_id(id);
		if (es.is_valid() != ef.is_valid()) {
			return vformat("element #%s presence differs", id);
		}
		if (es.is_null()) {
			continue;
		}
		const Dictionary cs = p_skip->get_computed_styles(es);
		const Dictionary cf = p_full->get_computed_styles(ef);
		if (cs.size() != cf.size()) {
			return vformat("#%s computed style count differs: skip=%d full=%d", id, cs.size(), cf.size());
		}
		for (const Variant &key : cf.keys()) {
			if (!cs.has(key) || cs[key] != cf[key]) {
				return vformat("#%s property '%s' differs: skip='%s' full='%s'", id, String(key), String(cs.get(key, "<missing>")), String(cf[key]));
			}
		}
		for (const String &prop : p_extra_props) {
			const String vs = p_skip->get_computed_style(es, prop);
			const String vf = p_full->get_computed_style(ef, prop);
			if (vs != vf) {
				return vformat("#%s extra property '%s' differs: skip='%s' full='%s'", id, prop, vs, vf);
			}
		}
	}
	return String();
}

struct AnimSink : public Object {
	int finished = 0;
	int cancelled = 0;
	void on_finished(const Ref<HtmlAnimation> &) { finished++; }
	void on_cancelled(const Ref<HtmlAnimation> &) { cancelled++; }
	void watch(const Ref<HtmlAnimation> &p_anim) {
		p_anim->connect("finished", callable_mp(this, &AnimSink::on_finished));
		p_anim->connect("cancelled", callable_mp(this, &AnimSink::on_cancelled));
	}
};

TEST_CASE("[HtmlUI][HiddenStyle] hidden subtree stores no styles, clears on hide and reparent, restyles on show") {
	const int N = 200;
	String inner;
	for (int i = 0; i < N; i++) {
		inner += vformat("<div id='h%d' class='item'><span id='s%d'>text</span></div>", i, i);
	}
	const String html = "<style>"
						".hidden { display: none; }"
						".hidden::before { content: 'tip'; }"
						".item::before { content: '*'; }"
						".cq { container-type: inline-size; }"
						"@keyframes pulse { from { opacity: 0.2; } to { opacity: 1; } }"
						".anim { animation: pulse 1s linear infinite; }"
						"</style>"
						"<div id='vis'>visible</div>"
						"<div id='tip' class='hidden'><div id='cq' class='cq'>" +
			inner +
			"</div></div>"
			"<div id='mover' class='anim'><span id='mover_child'>m</span></div>";

	HtmlView *view = make_view(html, true);
	const Dom &dom = view->get_dom();
	const StyleResult &sr = view->get_style_result();
	const StyleEngine &se = view->get_style_engine();

	// 400+ hidden descendants under #tip must store zero ComputedStyles.
	// Stored styles are only: html, head/style, body, #vis, #tip, #mover, #mover_child (<= 10).
	CHECK(sr.styles.size() < 20);
	const NodeId tip_node = view->get_element_by_id("tip")->get_node();
	const NodeId cq_node = view->get_element_by_id("cq")->get_node();
	const NodeId h0_node = view->get_element_by_id("h0")->get_node();
	const NodeId s199_node = view->get_element_by_id("s199")->get_node();
	CHECK(dom.get(tip_node).style_index >= 0);
	CHECK(sr.get(dom, tip_node) != nullptr);
	CHECK(sr.get_pseudo(tip_node, PSEUDO_ELEMENT_BEFORE) == nullptr);
	CHECK(dom.get(cq_node).style_index == -1);
	CHECK(dom.get(h0_node).style_index == -1);
	CHECK(dom.get(s199_node).style_index == -1);
	CHECK(sr.get(dom, h0_node) == nullptr);
	CHECK(sr.get_pseudo(h0_node, PSEUDO_ELEMENT_BEFORE) == nullptr);
	CHECK(se.get_query_containers().is_empty());

	// Show #tip: all descendants and pseudos get styled, and #cq registers as a query container.
	view->get_element_by_id("tip")->remove_class("hidden");
	view->update_now();
	// (Elements with equal styles share one slot, so count the elements that have a style, not the slots.)
	int styled_elements = 0;
	for (uint32_t i = 0; i < dom.size(); i++) {
		styled_elements += (dom.is_alive(i) && dom.get(i).style_index >= 0) ? 1 : 0;
	}
	CHECK(styled_elements > 2 * N);
	CHECK(dom.get(cq_node).style_index >= 0);
	CHECK(dom.get(h0_node).style_index >= 0);
	CHECK(dom.get(s199_node).style_index >= 0);
	CHECK(sr.get_pseudo(h0_node, PSEUDO_ELEMENT_BEFORE) != nullptr);
	CHECK(se.get_query_containers().has(cq_node));

	// Hide #tip again: every descendant's style_index, pseudo style and query container clears.
	view->get_element_by_id("tip")->add_class("hidden");
	view->update_now();
	CHECK(dom.get(tip_node).style_index >= 0);
	CHECK(sr.get_pseudo(tip_node, PSEUDO_ELEMENT_BEFORE) == nullptr);
	CHECK(dom.get(cq_node).style_index == -1);
	CHECK(dom.get(h0_node).style_index == -1);
	CHECK(dom.get(s199_node).style_index == -1);
	CHECK(sr.get(dom, h0_node) == nullptr);
	CHECK(sr.get_pseudo(h0_node, PSEUDO_ELEMENT_BEFORE) == nullptr);
	CHECK(se.get_query_containers().is_empty());

	// Reparent a previously visible styled subtree with a running CSS animation under the already-hidden #tip.
	const NodeId mover_node = view->get_element_by_id("mover")->get_node();
	const NodeId mover_child = view->get_element_by_id("mover_child")->get_node();
	CHECK(dom.get(mover_node).style_index >= 0);
	CHECK(dom.get(mover_child).style_index >= 0);
	CHECK(se.has_active_animations());
	view->get_element_by_id("tip")->append_child(view->get_element_by_id("mover"));
	view->update_now();
	CHECK(dom.get(mover_node).style_index == -1);
	CHECK(dom.get(mover_child).style_index == -1);
	CHECK_FALSE(se.has_active_animations());

	memdelete(view);
}

TEST_CASE("[HtmlUI][HiddenStyle] equivalence with full styling across nested hidden, inheritance, custom properties, :has(), siblings and counters") {
	const String html = "<style>"
						"@property --reg-inh { syntax: '<color>'; inherits: true; initial-value: rgb(10, 20, 30); }"
						"@property --reg-noinh { syntax: '<length>'; inherits: false; initial-value: 12px; }"
						"body { margin: 0; font-size: 16px; color: rgb(20, 30, 40); --a: 24px; }"
						"#h1 { display: none; color: rgb(100, 10, 10); font-size: 20px; --a: 40px; --reg-inh: rgb(1, 2, 3); --reg-noinh: 50px; }"
						"#h1.show { display: block; }"
						"#h2 { display: none; font-size: 1.5em; --b: var(--a); }"
						"#h2.show { display: block; }"
						"#h3 { font-size: smaller; padding-left: var(--b); color: var(--reg-inh); border-top-width: var(--reg-noinh); border-top-style: solid; }"
						"#mono { font-family: monospace; font-size: medium; }"
						"#card { width: 100px; height: 20px; background: rgb(1, 1, 1); }"
						"#card:has(.flag) { background: rgb(2, 2, 2); }"
						"#card:has(.flag.on) { background: rgb(3, 3, 3); height: 40px; }"
						".hid-sib { display: none; }"
						".hid-sib + #after { color: rgb(200, 0, 0); }"
						".hid-sib ~ #far { color: rgb(0, 200, 0); }"
						"#list { counter-reset: item; }"
						".cnt { counter-increment: item; }"
						".cnt::before { content: counter(item) '. '; }"
						".cnt-hide { display: none; counter-increment: item; }"
						"</style>"
						"<div id='card'>"
						"  <div id='h1'>"
						"    <div id='h2'>"
						"      <div id='h3'><span id='mono' class='flag'>m</span></div>"
						"    </div>"
						"  </div>"
						"</div>"
						"<div class='hid-sib'><span>hidden sibling</span></div>"
						"<div id='after'>after</div>"
						"<div id='far'>far</div>"
						"<div id='list'>"
						"  <div id='c1' class='cnt'>one</div>"
						"  <div id='c2' class='cnt-hide'><div id='c2_in' class='cnt'>skipped</div></div>"
						"  <div id='c3' class='cnt'>two</div>"
						"</div>";

	const Vector<String> ids = { "card", "h1", "h2", "h3", "mono", "after", "far", "list", "c1", "c2", "c2_in", "c3" };
	const Vector<String> extra = { "--a", "--b", "--reg-inh", "--reg-noinh" };

	HtmlView *skip = make_view(html, true);
	HtmlView *full = make_view(html, false);

	// Step 0: initial state (h1 and h2 hidden).
	CHECK(skip->get_dom().get(skip->get_element_by_id("h3")->get_node()).style_index == -1);
	CHECK_MESSAGE(compare_views(skip, full, ids, extra).is_empty(), compare_views(skip, full, ids, extra));

	// Step 1: mutate class inside hidden subtree; :has(.flag.on) must invalidate #card identically.
	skip->get_element_by_id("mono")->add_class("on");
	full->get_element_by_id("mono")->add_class("on");
	skip->update_now();
	full->update_now();
	CHECK(skip->get_computed_style(skip->get_element_by_id("card"), "height") == "40px");
	CHECK_MESSAGE(compare_views(skip, full, ids, extra).is_empty(), compare_views(skip, full, ids, extra));

	// Step 2: show #h1 while #h2 stays hidden.
	skip->get_element_by_id("h1")->add_class("show");
	full->get_element_by_id("h1")->add_class("show");
	skip->update_now();
	full->update_now();
	CHECK(skip->get_dom().get(skip->get_element_by_id("h2")->get_node()).style_index >= 0);
	CHECK(skip->get_dom().get(skip->get_element_by_id("h3")->get_node()).style_index == -1);
	CHECK_MESSAGE(compare_views(skip, full, ids, extra).is_empty(), compare_views(skip, full, ids, extra));

	// Step 3: show #h2, then mutate custom property on #h1.
	skip->get_element_by_id("h2")->add_class("show");
	full->get_element_by_id("h2")->add_class("show");
	skip->update_now();
	full->update_now();
	CHECK(skip->get_dom().get(skip->get_element_by_id("h3")->get_node()).style_index >= 0);
	CHECK_MESSAGE(compare_views(skip, full, ids, extra).is_empty(), compare_views(skip, full, ids, extra));

	skip->get_element_by_id("h1")->set_style("--a", "64px");
	full->get_element_by_id("h1")->set_style("--a", "64px");
	skip->update_now();
	full->update_now();
	CHECK(skip->get_computed_style(skip->get_element_by_id("h3"), "padding-left") == "64px");
	CHECK_MESSAGE(compare_views(skip, full, ids, extra).is_empty(), compare_views(skip, full, ids, extra));

	// Step 4: hide #h1 again; #h2/#h3 clear their stored styles and still read identically via public API.
	skip->get_element_by_id("h1")->remove_class("show");
	full->get_element_by_id("h1")->remove_class("show");
	skip->update_now();
	full->update_now();
	CHECK(skip->get_dom().get(skip->get_element_by_id("h2")->get_node()).style_index == -1);
	CHECK(skip->get_dom().get(skip->get_element_by_id("h3")->get_node()).style_index == -1);
	CHECK_MESSAGE(compare_views(skip, full, ids, extra).is_empty(), compare_views(skip, full, ids, extra));

	memdelete(skip);
	memdelete(full);
}

TEST_CASE("[HtmlUI][HiddenStyle] transition-behavior allow-discrete and @starting-style leaving and entering display: none") {
	const String html = "<style>"
						".panel { display: none; opacity: 0; width: 120px; height: 40px; transition: opacity 1s linear, display 1s allow-discrete; }"
						".panel.open { display: block; opacity: 1; }"
						"@starting-style { .panel.open { opacity: 0; } }"
						".child { opacity: 1; transition: opacity 1s linear; }"
						"@starting-style { .child { opacity: 0; } }"
						"</style>"
						"<div id='p' class='panel'><div id='c' class='child'>hi</div></div>";
	const Vector<String> ids = { "p", "c" };

	HtmlView *skip = make_view(html, true);
	HtmlView *full = make_view(html, false);
	skip->process_frame_for_test(0.0);
	full->process_frame_for_test(0.0);

	CHECK(skip->get_dom().get(skip->get_element_by_id("c")->get_node()).style_index == -1);
	// While #p is display: none, #c does not run a @starting-style transition yet (opacity stays 1).
	CHECK(skip->get_computed_style(skip->get_element_by_id("c"), "opacity") == "1");
	CHECK_MESSAGE(compare_views(skip, full, { "p" }).is_empty(), compare_views(skip, full, { "p" }));

	// Open #p: becomes block at once, fades from @starting-style along with #c.
	skip->get_element_by_id("p")->add_class("open");
	full->get_element_by_id("p")->add_class("open");
	skip->update_now();
	full->update_now();
	CHECK(skip->get_dom().get(skip->get_element_by_id("c")->get_node()).style_index >= 0);
	CHECK(skip->get_computed_style(skip->get_element_by_id("p"), "display") == "block");
	CHECK(skip->get_computed_style(skip->get_element_by_id("p"), "opacity") == "0");
	CHECK(skip->get_computed_style(skip->get_element_by_id("c"), "opacity") == "0");
	CHECK_MESSAGE(compare_views(skip, full, ids).is_empty(), compare_views(skip, full, ids));

	skip->process_frame_for_test(0.5);
	full->process_frame_for_test(0.5);
	CHECK(skip->get_computed_style(skip->get_element_by_id("p"), "opacity") == "0.5");
	CHECK(skip->get_computed_style(skip->get_element_by_id("c"), "opacity") == "0.5");
	CHECK_MESSAGE(compare_views(skip, full, ids).is_empty(), compare_views(skip, full, ids));

	skip->process_frame_for_test(0.7);
	full->process_frame_for_test(0.7);
	CHECK(skip->get_computed_style(skip->get_element_by_id("p"), "opacity") == "1");
	CHECK_MESSAGE(compare_views(skip, full, ids).is_empty(), compare_views(skip, full, ids));

	// Close #p: allow-discrete keeps #p and #c visible and styled mid-transition, then clears #c when the exit finishes.
	skip->get_element_by_id("p")->remove_class("open");
	full->get_element_by_id("p")->remove_class("open");
	skip->update_now();
	full->update_now();
	skip->process_frame_for_test(0.5);
	full->process_frame_for_test(0.5);
	CHECK(skip->get_computed_style(skip->get_element_by_id("p"), "display") == "block");
	CHECK(skip->get_computed_style(skip->get_element_by_id("p"), "opacity") == "0.5");
	CHECK(skip->get_dom().get(skip->get_element_by_id("c")->get_node()).style_index >= 0);
	CHECK_MESSAGE(compare_views(skip, full, ids).is_empty(), compare_views(skip, full, ids));

	skip->process_frame_for_test(0.7);
	full->process_frame_for_test(0.7);
	CHECK(skip->get_computed_style(skip->get_element_by_id("p"), "display") == "none");
	CHECK(skip->get_dom().get(skip->get_element_by_id("c")->get_node()).style_index == -1);
	CHECK_FALSE(skip->get_style_engine().has_active_animations());
	CHECK_MESSAGE(compare_views(skip, full, ids).is_empty(), compare_views(skip, full, ids));

	// Open #p a second time: #c's styled_once was cleared on hide, so #c starts from @starting-style again.
	skip->get_element_by_id("p")->add_class("open");
	skip->update_now();
	CHECK(skip->get_computed_style(skip->get_element_by_id("c"), "opacity") == "0");

	memdelete(skip);
	memdelete(full);

	// Delayed allow-discrete enter transition: stays display: none during delay, then anim_update_element()
	// flips display to block and marks the subtree dirty so the next update styles descendants.
	const String delayed_html = "<style>"
								".delayed { display: none; width: 80px; height: 30px; transition: display 1s linear 0.5s allow-discrete; }"
								".delayed.open { display: block; }"
								"@starting-style { .delayed.open { display: none; } }"
								"</style>"
								"<div id='d' class='delayed'><span id='dc'>late</span></div>";
	HtmlView *dskip = make_view(delayed_html, true);
	HtmlView *dfull = make_view(delayed_html, false);
	dskip->process_frame_for_test(0.0);
	dfull->process_frame_for_test(0.0);
	CHECK(dskip->get_dom().get(dskip->get_element_by_id("dc")->get_node()).style_index == -1);

	dskip->get_element_by_id("d")->add_class("open");
	dfull->get_element_by_id("d")->add_class("open");
	dskip->update_now();
	dfull->update_now();
	dskip->process_frame_for_test(0.2);
	dfull->process_frame_for_test(0.2);
	CHECK(dskip->get_computed_style(dskip->get_element_by_id("d"), "display") == "none");
	CHECK(dskip->get_dom().get(dskip->get_element_by_id("dc")->get_node()).style_index == -1);
	CHECK_MESSAGE(compare_views(dskip, dfull, { "d", "dc" }).is_empty(), compare_views(dskip, dfull, { "d", "dc" }));

	dskip->process_frame_for_test(0.4);
	dfull->process_frame_for_test(0.4);
	CHECK(dskip->get_computed_style(dskip->get_element_by_id("d"), "display") == "block");
	CHECK(dskip->get_dom().get(dskip->get_element_by_id("dc")->get_node()).style_index >= 0);
	CHECK_MESSAGE(compare_views(dskip, dfull, { "d", "dc" }).is_empty(), compare_views(dskip, dfull, { "d", "dc" }));

	memdelete(dskip);
	memdelete(dfull);
}

TEST_CASE("[HtmlUI][HiddenStyle] CSS animations and transitions cancel when an ancestor becomes display: none and restart when shown") {
	const String html = "<style>"
						"@keyframes fade { from { opacity: 0; } to { opacity: 1; } }"
						"#box.hide { display: none; }"
						"#child { position: relative; left: 0px; opacity: 0.8; animation: fade 1s linear forwards; transition: left 1s linear; }"
						"#child.go { left: 100px; }"
						"</style>"
						"<div id='box'><div id='child'>c</div></div>";

	HtmlView *view = make_view(html, true);
	Ref<HtmlElement> box = view->get_element_by_id("box");
	Ref<HtmlElement> child = view->get_element_by_id("child");

	// Start both CSS animation and CSS transition, advance halfway.
	child->add_class("go");
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.5);
	CHECK(view->get_computed_style(child, "opacity") == "0.5");
	CHECK(view->get_computed_style(child, "left") == "50px");
	const TypedArray<HtmlAnimation> running = child->get_animations();
	REQUIRE(running.size() == 2);
	AnimSink sink;
	for (int i = 0; i < running.size(); i++) {
		Ref<HtmlAnimation> a = running[i];
		sink.watch(a);
	}

	// Hide ancestor: CSS animation and transition are cancelled (per CSS Animations 1 / Transitions 1).
	box->add_class("hide");
	view->update_now();
	view->process_frame_for_test(0.0);
	CHECK_FALSE(view->get_style_engine().has_active_animations());
	CHECK(child->get_animations().size() == 0);
	CHECK(sink.cancelled == 2);
	CHECK(view->get_computed_style(child, "opacity") == "0.8");
	CHECK(view->get_computed_style(child, "left") == "100px");

	// Advance time while hidden, then show again: CSS animation restarts from 0, transition does not replay.
	view->process_frame_for_test(3.0);
	box->remove_class("hide");
	view->update_now();
	CHECK(view->get_computed_style(child, "opacity") == "0");
	CHECK(view->get_computed_style(child, "left") == "100px");
	view->process_frame_for_test(0.5);
	CHECK(view->get_computed_style(child, "opacity") == "0.5");
	view->process_frame_for_test(0.6);
	CHECK(view->get_computed_style(child, "opacity") == "1");

	// Verify visible state matches a freshly rendered view at the same phase.
	HtmlView *ref = make_view(html, false);
	ref->get_element_by_id("child")->add_class("go");
	ref->process_frame_for_test(0.0);
	ref->process_frame_for_test(1.1);
	CHECK_MESSAGE(compare_views(view, ref, { "box", "child" }).is_empty(), compare_views(view, ref, { "box", "child" }));

	memdelete(view);
	memdelete(ref);
}

TEST_CASE("[HtmlUI][HiddenStyle] Web Animations persist in display: none subtrees and commit_styles works") {
	const String html = "<style>#wrap { display: none; } #target { opacity: 0.2; }</style>"
						"<div id='wrap'><div id='target'>t</div></div>";
	HtmlView *view = make_view(html, true);
	Ref<HtmlElement> wrap = view->get_element_by_id("wrap");
	Ref<HtmlElement> target = view->get_element_by_id("target");
	CHECK(view->get_dom().get(target->get_node()).style_index == -1);

	Array frames;
	Dictionary f0, f1;
	f0["opacity"] = 0.0;
	f1["opacity"] = 1.0;
	frames.push_back(f0);
	frames.push_back(f1);
	Dictionary opts;
	opts["duration"] = 1000.0;
	opts["fill"] = "forwards";

	Ref<HtmlAnimation> anim = target->animate(frames, opts);
	REQUIRE(anim.is_valid());
	AnimSink sink;
	sink.watch(anim);

	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.5);
	CHECK(anim->get_play_state() == "running");
	CHECK(view->get_computed_style(target, "opacity") == "0.5");

	// commit_styles() while still inside display: none must write the animated value inline.
	anim->commit_styles();
	CHECK(target->get_style("opacity") == "0.5");

	// Advancing past the end finishes the animation and fires its signal even while hidden.
	view->process_frame_for_test(0.6);
	CHECK(anim->get_play_state() == "finished");
	CHECK(sink.finished == 1);

	// Cancelling leaves the committed inline value when the subtree is shown.
	anim->cancel();
	wrap->set_style("display", "block");
	view->update_now();
	CHECK(view->get_computed_style(target, "opacity") == "0.5");

	memdelete(view);
}

TEST_CASE("[HtmlUI][HiddenStyle] readers on hidden subtrees: inspector, tooling, accessibility, SVG, offset-path, select, scrollbars and slots") {
	const String html =
			"<style>"
			"body { margin: 0; }"
			".hide { display: none; }"
			"#hlbl { display: none; }"
			"#hlbl::before { content: 'Prefix '; }"
			"#hlbl .blk::after { content: '!'; }"
			"#hsub { color: rgb(11, 22, 33); font-size: 22px; overflow: scroll; }"
			"#hsub::-webkit-scrollbar { width: 14px; }"
			".ms { fill: rgb(255, 255, 255); }"
			".sf { fill: rgb(255, 0, 0); }"
			"#m1 { mask-type: alpha; }"
			"#mover_ok { position: absolute; left: 0; top: 0; width: 20px; height: 20px; offset-path: url(#p_ok); offset-distance: 50%; }"
			"#mover_bad { position: absolute; left: 0; top: 0; width: 20px; height: 20px; offset-path: url(#p_bad); offset-distance: 50%; }"
			"#sel_custom, #sel_custom::picker(select) { appearance: base-select; }"
			"#sel_custom::picker(select) { color: rgb(7, 8, 9); font-size: 19px; }"
			"</style>"
			"<div id='hwrap' class='hide'>"
			"  <div id='hsub'><span id='hleaf'>leaf</span></div>"
			"  <select id='sel_native'><option id='opt_native'>N</option></select>"
			"  <select id='sel_custom'><option id='opt_custom'>C</option></select>"
			"  <div id='bad_owner' aria-owns='owned_target'></div>"
			"  <godot-slot name='slotted' style='width: 90px; height: 40px;'></godot-slot>"
			"</div>"
			"<button id='owned_target'>visible</button>"
			"<button id='btn' aria-labelledby='hlbl' aria-describedby='hdesc'></button>"
			"<div id='hlbl'><div class='blk'>First</div><span style='display: none'>Secret</span><div class='blk'>Second</div></div>"
			"<div id='hdesc' style='display: none'><p>Extra detail</p></div>"
			"<svg id='defs_svg' style='display: none'>"
			"  <defs>"
			"    <mask id='m1'><rect width='40' height='40' class='ms'/></mask>"
			"    <clipPath id='cp1'><circle cx='20' cy='20' r='15'/></clipPath>"
			"    <symbol id='sym1'><rect width='10' height='10' class='sf'/></symbol>"
			"  </defs>"
			"</svg>"
			"<svg id='use_svg' width='20' height='20'><use href='#sym1'/></svg>"
			"<svg width='200' height='100'>"
			"  <g style='display: none'>"
			"    <path id='p_ok' d='M 0 0 L 100 0'/>"
			"    <path id='p_bad' style='display: none' d='M 0 0 L 100 0'/>"
			"  </g>"
			"</svg>"
			"<div id='mover_ok'></div>"
			"<div id='mover_bad'></div>";

	HtmlView *skip = make_view(html, true);
	HtmlView *full = make_view(html, false);

	// Attach a Control for <godot-slot> on skip view.
	Control *ctrl = memnew(Control);
	ctrl->set_name("slotted");
	skip->add_child(ctrl);
	skip->update_now();

	// 1. Inspector & tooling on hidden descendant (#hsub, #hleaf).
	const NodeId hsub_skip = skip->get_element_by_id("hsub")->get_node();
	const NodeId hsub_full = full->get_element_by_id("hsub")->get_node();
	CHECK(skip->get_dom().get(hsub_skip).style_index == -1);
	const Dictionary ins_skip = Inspector::serialize_element(skip, hsub_skip);
	const Dictionary ins_full = Inspector::serialize_element(full, hsub_full);
	CHECK(JSON::stringify(ins_skip["computed"]) == JSON::stringify(ins_full["computed"]));
	CHECK(JSON::stringify(ins_skip["computed_default"]) == JSON::stringify(ins_full["computed_default"]));
	CHECK(Dictionary(ins_skip["computed"])["color"] == "rgb(11, 22, 33)");
	CHECK(Dictionary(ins_skip["computed"])["font-size"] == "22px");

	// Scrollbar part style on a hidden descendant.
	ComputedStyle sb_skip, sb_full;
	CHECK(skip->get_style_engine().compute_part_style(skip->get_dom(), skip->get_style_result(), hsub_skip, PSEUDO_ELEMENT_SCROLLBAR, 0, sb_skip));
	CHECK(full->get_style_engine().compute_part_style(full->get_dom(), full->get_style_result(), hsub_full, PSEUDO_ELEMENT_SCROLLBAR, 0, sb_full));
	CHECK(StyleEngine::get_property_value_text(sb_skip, StringName("width")) == "14px");
	CHECK(StyleEngine::get_property_value_text(sb_skip, StringName("width")) == StyleEngine::get_property_value_text(sb_full, StringName("width")));

	// 2. Accessibility: aria-labelledby / aria-describedby into hidden subtree + hidden aria-owns ignored.
	const A11yTree &at_skip = skip->get_accessibility().get_tree(true);
	const A11yTree &at_full = full->get_accessibility().get_tree(true);
	const int btn_si = at_skip.find(skip->get_element_by_id("btn")->get_node());
	const int btn_fi = at_full.find(full->get_element_by_id("btn")->get_node());
	REQUIRE(btn_si >= 0);
	REQUIRE(btn_fi >= 0);
	CHECK(at_skip.nodes[btn_si].name == at_full.nodes[btn_fi].name);
	CHECK(at_skip.nodes[btn_si].name == "Prefix First! Second!");
	CHECK(at_skip.nodes[btn_si].description == at_full.nodes[btn_fi].description);
	CHECK(at_skip.nodes[btn_si].description == "Extra detail");
	// Hidden aria-owns must not hide or steal #owned_target.
	const int owned_si = at_skip.find(skip->get_element_by_id("owned_target")->get_node());
	const int owned_fi = at_full.find(full->get_element_by_id("owned_target")->get_node());
	CHECK(owned_si >= 0);
	CHECK(owned_fi >= 0);
	CHECK(at_skip.find(skip->get_element_by_id("bad_owner")->get_node()) == -1);

	// 3. SVG references into <svg style="display: none"> (<mask mask-type:alpha>, <clipPath>, <use href="#sym1">).
	const String mask_skip = svg_serialize_reference(skip->get_dom(), skip->get_style_result(), "m1", true, Vector2(40, 40));
	const String mask_full = svg_serialize_reference(full->get_dom(), full->get_style_result(), "m1", true, Vector2(40, 40));
	CHECK(mask_skip == mask_full);
	CHECK(mask_skip.contains("fill=\"#ffffff\""));
	CHECK(mask_skip.contains("<g")); // mask-type: alpha turned <mask> into <g>

	const String clip_skip = svg_serialize_reference(skip->get_dom(), skip->get_style_result(), "cp1", false, Vector2(40, 40));
	const String clip_full = svg_serialize_reference(full->get_dom(), full->get_style_result(), "cp1", false, Vector2(40, 40));
	CHECK(clip_skip == clip_full);

	const String use_skip = svg_serialize_inline(skip->get_dom(), skip->get_element_by_id("use_svg")->get_node(), skip->get_style_result());
	const String use_full = svg_serialize_inline(full->get_dom(), full->get_element_by_id("use_svg")->get_node(), full->get_style_result());
	CHECK(use_skip == use_full);
	CHECK(use_skip.contains("fill=\"#ff0000\""));

	// 4. SVG offset-path under <g style="display: none"> (followed) vs <path style="display: none"> under it (refused).
	const Rect2 ok_skip = skip->get_node_transformed_rect(skip->get_element_by_id("mover_ok")->get_node());
	const Rect2 ok_full = full->get_node_transformed_rect(full->get_element_by_id("mover_ok")->get_node());
	const Rect2 bad_skip = skip->get_node_transformed_rect(skip->get_element_by_id("mover_bad")->get_node());
	const Rect2 bad_full = full->get_node_transformed_rect(full->get_element_by_id("mover_bad")->get_node());
	CHECK(ok_skip.is_equal_approx(ok_full));
	CHECK(bad_skip.is_equal_approx(bad_full));
	CHECK(ok_skip.position.x > bad_skip.position.x + 20.0f);

	// 5. Closed <select> (native and base-select) inside hidden subtree: option inherits ::picker(select) on demand.
	CHECK(skip->get_computed_style(skip->get_element_by_id("opt_custom"), "color") == "rgb(7, 8, 9)");
	CHECK(skip->get_computed_style(skip->get_element_by_id("opt_custom"), "font-size") == "19px");
	CHECK_MESSAGE(compare_views(skip, full, { "opt_native", "opt_custom" }).is_empty(), compare_views(skip, full, { "opt_native", "opt_custom" }));

	// 6. <godot-slot> inside display: none hides its Control, shows and sizes it when revealed, hides again on hide.
	CHECK_FALSE(ctrl->is_visible());
	skip->get_element_by_id("hwrap")->remove_class("hide");
	skip->update_now();
	CHECK(ctrl->is_visible());
	CHECK(ctrl->get_size().is_equal_approx(Size2(90, 40)));
	skip->get_element_by_id("hwrap")->add_class("hide");
	skip->update_now();
	CHECK_FALSE(ctrl->is_visible());

	memdelete(skip);
	memdelete(full);
}

} // namespace TestHtmlUIHiddenStyle
