/**************************************************************************/
/*  test_html_ui_ua_index.h                                               */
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

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style_sharing.h"

// The user-agent index (task 203): the built-in sheet is indexed once for the process, per quirks flag, and every view reads that index
// beside its own, which holds the author's rules only. The cascade must come out as it did when each view registered the sheet itself
// (set_user_agent_index_shared_for_test(false) is that), in standard and quirks mode, and a view must never read the index of the
// other flag, nor any when it has the sheet off.

namespace TestHtmlUIUaIndex {

using namespace HtmlUI;
using TestHtmlUIStyleSharing::Rig;

static const char *PAGE_CSS = "p { color: #123456; } .a { width: 7px; } h1 { margin: 5px } td:hover { color: red } input:checked + label { color: blue }";

// A page that runs through much of the user-agent sheet: headings, lists, tables, forms, details, media, links, pre and a quirks case.
static String page_html() {
	return "<div style='font-size: 30px; color: #345678'><h1 id='h'>t</h1><h2>t</h2><p class='a' id='p'>x <b>b</b> <i>i</i> <a href='#' id='lnk'>l</a> <code>c</code></p>"
		   "<ul><li>1</li><li>2<ol><li>3</li></ol></li></ul><dl><dt>a</dt><dd>b</dd></dl><pre>pre</pre><blockquote>q</blockquote><hr>"
		   "<table id='t'><thead><tr><th>h</th></tr></thead><tbody><tr><td id='td'>c</td></tr></tbody></table>"
		   "<form id='f'><input id='in' type='text'><input type='checkbox' id='cb'><label>l</label><button id='b'>b</button><select><option>o</option></select><textarea>t</textarea>"
		   "<fieldset><legend>l</legend></fieldset><progress></progress><meter></meter></form>"
		   "<details id='d'><summary>s</summary>body</details><img src='x.png' align='left' id='im' width='10' height='10'><video id='v' controls></video><button disabled id='bd'>d</button></div>";
}

typedef void (*EditFn)(Dom &p_dom);

// Two views of the same page, the second registering the user-agent sheet itself: every computed value, and the rules the inspector lists
// for an element (their order too), must agree, now and after each edit.
static void check_pair(const String &p_what, bool p_quirks, bool p_with_author) {
	const String css = p_with_author ? String(PAGE_CSS) : String();
	Rig shared(page_html(), css, true);
	Rig own(page_html(), css, true);
	shared.engine.set_quirks_mode(p_quirks);
	own.engine.set_quirks_mode(p_quirks);
	own.engine.set_user_agent_index_shared_for_test(false);
	shared.update(true);
	own.update(true);
	CHECK_MESSAGE(shared.engine.get_user_agent_index_for_test() != nullptr, p_what, ": the shared view reads the shared index");
	CHECK_MESSAGE(own.engine.get_user_agent_index_for_test() == nullptr, p_what, ": the other view registers the sheet itself");
	Vector<EditFn> edits;
	edits.push_back([](Dom &d) { d.set_state(d.get_element_by_id("td"), STATE_HOVER, true); d.set_state(d.get_element_by_id("lnk"), STATE_HOVER, true); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("cb"), "checked", ""); d.set_attribute(d.get_element_by_id("d"), "open", ""); });
	edits.push_back([](Dom &d) { d.set_attribute(d.get_element_by_id("bd"), "style", "color: green"); d.set_state(d.get_element_by_id("in"), STATE_FOCUS, true); });
	for (int step = -1; step < edits.size(); step++) {
		if (step >= 0) {
			edits[step](shared.dom);
			edits[step](own.dom);
			shared.update();
			own.update();
		}
		const String diff = TestHtmlUIStyleSharing::compare_rigs(shared, own);
		CHECK_MESSAGE(diff.is_empty(), p_what, " step ", step, ": ", diff);
		for (const char *id : { "h", "p", "lnk", "td", "in", "cb", "b", "d", "im", "v", "bd" }) {
			const NodeId n = shared.dom.get_element_by_id(id);
			const Vector<MatchedRule> a = shared.engine.get_matched_rules(shared.dom, n);
			const Vector<MatchedRule> b = own.engine.get_matched_rules(own.dom, own.dom.get_element_by_id(id));
			bool same = a.size() == b.size();
			for (int i = 0; same && i < a.size(); i++) {
				same = (a[i].origin != ORIGIN_USER_AGENT || a[i].sheet == b[i].sheet) && a[i].rule_index == b[i].rule_index && a[i].specificity == b[i].specificity && a[i].origin == b[i].origin && a[i].declaration_count == b[i].declaration_count;
			}
			String detail;
			if (!same) {
				for (int i = 0; i < MAX(a.size(), b.size()); i++) {
					detail += vformat(" [%s | %s]", i < a.size() ? vformat("%d/%d/%d/%d", a[i].rule_index, (int)a[i].specificity, (int)a[i].origin, a[i].declaration_count) : "-", i < b.size() ? vformat("%d/%d/%d/%d", b[i].rule_index, (int)b[i].specificity, (int)b[i].origin, b[i].declaration_count) : "-");
				}
			}
			CHECK_MESSAGE(same, p_what, " step ", step, ": the matched rules of #", String(id), " differ", detail);
			const Vector<MatchedDeclaration> da = shared.engine.get_matched_declarations(shared.dom, n);
			const Vector<MatchedDeclaration> db = own.engine.get_matched_declarations(own.dom, own.dom.get_element_by_id(id));
			CHECK_MESSAGE(da.size() == db.size(), p_what, " step ", step, ": the matched declarations of #", id, " differ (", da.size(), " against ", db.size(), ")");
		}
	}
	const StyleEngine::SharingStats a = shared.engine.get_sharing_stats();
	const StyleEngine::SharingStats b = own.engine.get_sharing_stats();
	const bool same_counts = a.shared == b.shared && a.cascaded == b.cascaded;
	CHECK_MESSAGE(same_counts, p_what, ": sharing counts differ, ", (int)a.shared, "/", (int)a.cascaded, " against ", (int)b.shared, "/", (int)b.cascaded);
}

TEST_CASE("[HtmlUI][UaIndex] a view that reads the shared user-agent index computes what one that registers the sheet itself does") {
	check_pair("standard, author sheet", false, true);
	check_pair("standard, no author sheet", false, false);
	check_pair("quirks, author sheet", true, true);
	check_pair("quirks, no author sheet", true, false);
}

TEST_CASE("[HtmlUI][UaIndex] views share one index per quirks flag and keep only the author's rules of their own") {
	Rig a("<p class='a'>x</p>", PAGE_CSS, true);
	Rig b("<p>y</p>", "p { color: red }", true);
	Rig q1("<p>y</p>", "p { color: red }", true);
	Rig q2("<p>y</p>", "", true);
	Rig off("<p>y</p>", "p { color: red } .z { width: 1px }", true);
	Rig own("<p>y</p>", "p { color: red }", true);
	q1.engine.set_quirks_mode(true);
	q2.engine.set_quirks_mode(true);
	off.engine.set_user_agent_sheet_enabled(false);
	own.engine.set_user_agent_index_shared_for_test(false);

	CHECK(a.engine.get_user_agent_index_for_test() != nullptr);
	CHECK_MESSAGE(a.engine.get_user_agent_index_for_test() == b.engine.get_user_agent_index_for_test(), "two standard views read the same index");
	CHECK_MESSAGE(q1.engine.get_user_agent_index_for_test() != nullptr, "a quirks view has an index");
	CHECK_MESSAGE(q1.engine.get_user_agent_index_for_test() == q2.engine.get_user_agent_index_for_test(), "two quirks views read the same index");
	CHECK_MESSAGE(q1.engine.get_user_agent_index_for_test() != a.engine.get_user_agent_index_for_test(), "a quirks view does not read the standard index");
	CHECK_MESSAGE(off.engine.get_user_agent_index_for_test() == nullptr, "a view with the user-agent sheet off reads no index");

	// Their own indexes hold the author's rules, not the sheet's ~350.
	CHECK(a.engine.get_own_rule_count_for_test() == 5);
	CHECK(b.engine.get_own_rule_count_for_test() == 1);
	CHECK(q2.engine.get_own_rule_count_for_test() == 0);
	CHECK(off.engine.get_own_rule_count_for_test() == 2);
	CHECK_MESSAGE(own.engine.get_own_rule_count_for_test() > 300, "registering the sheet itself fills the view's own index: ", (int)own.engine.get_own_rule_count_for_test());

	// What each one computes says it read the right sheet: p's margin comes from the user-agent sheet, a table cell's font size in a
	// standard page is the page's and in quirks mode the initial one (the quirks sheet's rule).
	const String html = "<div style='font-size: 30px'><p id='p'>x</p><table><tr><td id='c'>c</td></tr></table></div>";
	Rig s(html, "", true), q(html, "", true), n(html, "", true);
	q.engine.set_quirks_mode(true);
	n.engine.set_user_agent_sheet_enabled(false);
	s.update(true);
	q.update(true);
	n.update(true);
	const StringName margin("margin-top"), size("font-size");
	CHECK(s.engine.get_computed_value_text(s.dom, s.result, s.dom.get_element_by_id("p"), margin) == "30px");
	CHECK(n.engine.get_computed_value_text(n.dom, n.result, n.dom.get_element_by_id("p"), margin) == "0px");
	CHECK(s.engine.get_computed_value_text(s.dom, s.result, s.dom.get_element_by_id("c"), size) == "30px");
	CHECK_MESSAGE(q.engine.get_computed_value_text(q.dom, q.result, q.dom.get_element_by_id("c"), size) == "16px", "the quirks view has the quirks sheet's table rule");

	// A view that goes from standard to quirks mode (and back) takes the other index.
	s.engine.set_quirks_mode(true);
	s.update(true);
	CHECK(s.engine.get_user_agent_index_for_test() == q.engine.get_user_agent_index_for_test());
	CHECK(s.engine.get_computed_value_text(s.dom, s.result, s.dom.get_element_by_id("c"), size) == "16px");
	s.engine.set_quirks_mode(false);
	s.update(true);
	CHECK(s.engine.get_user_agent_index_for_test() == a.engine.get_user_agent_index_for_test());
	CHECK(s.engine.get_computed_value_text(s.dom, s.result, s.dom.get_element_by_id("c"), size) == "30px");
}

} // namespace TestHtmlUIUaIndex
