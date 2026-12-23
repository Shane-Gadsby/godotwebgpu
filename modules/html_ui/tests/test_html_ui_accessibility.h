/**************************************************************************/
/*  test_html_ui_accessibility.h                                          */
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

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_accessibility.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Accessibility (view/html_accessibility.cpp, html_view_accessibility.cpp, style/forced_colors.cpp): the tree a screen reader
// is handed (roles, names, states, live regions), what of it is sent again after a change, the actions that come back, the
// preference media queries, forced colours, the text scale and the audit. The tree is checked as the model and through a
// recording sink; a real assistive technology is not involved (none runs in the test environment).

namespace TestHtmlUIAccessibility {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(600, 400)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static const A11yNode *node_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	const A11yTree &t = p_view->get_accessibility().get_tree(true);
	const int i = t.find(e->get_node());
	return i >= 0 ? &t.nodes[i] : nullptr;
}

static String role_of(HtmlView *p_view, const String &p_id) {
	const A11yNode *n = node_of(p_view, p_id);
	if (!n) {
		return String("<none>");
	}
	return n->aria_role.is_empty() ? String("<generic>") : String(n->aria_role);
}

static String name_of(HtmlView *p_view, const String &p_id) {
	const A11yNode *n = node_of(p_view, p_id);
	return n ? n->name : String("<none>");
}

// A sink that remembers what it was told.
struct RecordingSink : public A11ySink {
	uint64_t next = 1;
	int creates = 0, frees = 0, pushes = 0;
	Vector<NodeId> pushed; // the DOM node of each element sent
	HashMap<uint64_t, String> names; // rid -> name last sent
	HashMap<uint64_t, int> roles; // rid -> AccessibilityRole last sent
	RID create(const RID &p_parent, const A11yNode &p_node, int p_position) override {
		creates++;
		return RID::from_uint64(next++);
	}
	void free(const RID &p_rid) override {
		frees++;
		freed.push_back(p_rid.get_id());
	}
	Vector<String> spoken; // what speak() was asked to say, in order
	Vector<bool> spoken_assertive;
	Vector<uint64_t> freed;
	RID speak(const RID &p_parent, const String &p_text, bool p_assertive) override {
		spoken.push_back(p_text);
		spoken_assertive.push_back(p_assertive);
		return RID::from_uint64(next++);
	}
	int text_lines_made = 0;
	Vector<int> text_line_last; // for each line made: 1 when it was the last of its field
	struct TextPush {
		int lines = 0, start_line = -1, start_char = 0, end_line = -1, end_char = 0;
		Point2 first_origin;
	};
	HashMap<uint64_t, TextPush> text_pushes; // field -> the last push_text
	RID create_text_line(const RID &p_field, const RID &p_shaped, float p_min_height, bool p_last) override {
		text_lines_made++;
		text_line_last.push_back(p_last);
		return RID::from_uint64(next++);
	}
	void push_text(const RID &p_field, const Vector<RID> &p_lines, const Vector<Point2> &p_origins, int p_start_line, int p_start_char, int p_end_line, int p_end_char) override {
		TextPush t;
		t.lines = p_lines.size();
		t.start_line = p_start_line;
		t.start_char = p_start_char;
		t.end_line = p_end_line;
		t.end_char = p_end_char;
		t.first_origin = p_origins.is_empty() ? Point2() : p_origins[0];
		text_pushes[p_field.get_id()] = t;
	}
	void push(const RID &p_rid, const A11yNode &p_node, const Accessibility &p_owner) override {
		pushes++;
		pushed.push_back(p_node.node);
		names[p_rid.get_id()] = p_node.name;
		roles[p_rid.get_id()] = p_node.role;
	}
	void reset_counts() {
		creates = frees = pushes = 0;
		pushed.clear();
	}
};

static int sync_all(HtmlView *p_view, RecordingSink &p_sink) {
	p_view->update_now();
	Accessibility &a = p_view->get_accessibility();
	a.sync_structure(p_sink, RID::from_uint64(1000000));
	a.sync_text(p_sink);
	return a.push_pending(p_sink);
}

struct ClickCounter : public Object {
	int clicks = 0;
	void on(const Ref<HtmlEvent> &p_event) { clicks++; }
};

TEST_CASE("[HtmlUI][Accessibility] elements get the role HTML-AAM and ARIA give them") {
	HtmlView *v = make_view(R"(<body>
<header id="top"><h1 id="h1">Title</h1></header>
<nav id="nav"><a id="link" href="/x">Go</a><a id="plain">no href</a></nav>
<main id="main"><h2 id="h2">Two</h2><h6 id="h6">Six</h6><p id="p">Text</p>
<ul id="ul"><li id="li">one</li><li>two</li></ul>
<table id="tbl"><caption>Scores</caption><thead><tr><th id="th_col">Name</th><th>Pts</th></tr></thead><tbody><tr id="tr"><td id="td">Ann</td><td>3</td></tr></tbody></table>
<button id="btn">Play</button>
<input id="txt" type="text" aria-label="Name"><input id="chk" type="checkbox" aria-label="C"><input id="rad" type="radio" aria-label="R">
<input id="rng" type="range" aria-label="Volume"><input id="num" type="number" aria-label="N"><input id="pwd" type="password" aria-label="P"><input id="sub" type="submit">
<select id="sel" aria-label="S"><option>a</option><option>b</option></select><textarea id="ta" aria-label="T"></textarea>
<progress id="prog" aria-label="Load" value="3" max="10"></progress><meter id="met" aria-label="Fuel" value="0.5"></meter>
<img id="img" src="x.png" alt="A cat"><img id="deco" src="y.png" alt="">
<div id="role_btn" role="button" tabindex="0">Fake</div><div id="generic">plain</div>
<div id="presentational" role="presentation">in presentation</div><div id="unknown" role="nonsense button" tabindex="0">U</div>
<article id="art"><header id="art_head">inner</header></article><section id="sec_plain">s</section><section id="sec_named" aria-label="Named">s</section>
<form id="form_plain"></form><form id="form_named" aria-label="Sign in"></form><hr id="hr">
<dialog id="dlg" open>d</dialog><details id="det"><summary id="sum">More</summary>body</details>
</main><footer id="foot">foot</footer></body>)");
	CHECK(role_of(v, "top") == "banner");
	CHECK(role_of(v, "h1") == "heading");
	CHECK(node_of(v, "h1")->level == 1);
	CHECK(node_of(v, "h2")->level == 2);
	CHECK(node_of(v, "h6")->level == 6);
	CHECK(role_of(v, "nav") == "navigation");
	CHECK(role_of(v, "link") == "link");
	CHECK(node_of(v, "link")->url == "/x");
	CHECK(role_of(v, "plain") == "<none>"); // an anchor without href is not a link
	CHECK(role_of(v, "main") == "main");
	CHECK(role_of(v, "p") == "paragraph");
	CHECK(role_of(v, "ul") == "list");
	CHECK(node_of(v, "ul")->list_count == 2);
	CHECK(role_of(v, "li") == "listitem");
	CHECK(node_of(v, "li")->list_index == 1);
	CHECK(role_of(v, "tbl") == "table");
	CHECK(node_of(v, "tbl")->table_rows == 2);
	CHECK(node_of(v, "tbl")->table_columns == 2);
	CHECK(role_of(v, "th_col") == "columnheader");
	CHECK(role_of(v, "tr") == "row");
	CHECK(role_of(v, "td") == "cell");
	CHECK(node_of(v, "td")->row_index == 2);
	CHECK(node_of(v, "td")->column_index == 1);
	CHECK(role_of(v, "btn") == "button");
	CHECK(role_of(v, "txt") == "textbox");
	CHECK(role_of(v, "chk") == "checkbox");
	CHECK(role_of(v, "rad") == "radio");
	CHECK(role_of(v, "rng") == "slider");
	CHECK(role_of(v, "num") == "spinbutton");
	CHECK(node_of(v, "pwd")->role == AccessibilityServerEnums::ROLE_PASSWORD_FIELD);
	CHECK(role_of(v, "sub") == "button");
	CHECK(role_of(v, "sel") == "combobox");
	CHECK(role_of(v, "ta") == "textbox");
	CHECK(node_of(v, "ta")->role == AccessibilityServerEnums::ROLE_MULTILINE_TEXT_FIELD);
	CHECK(role_of(v, "prog") == "progressbar");
	CHECK(role_of(v, "met") == "meter");
	CHECK(role_of(v, "img") == "img");
	CHECK(role_of(v, "deco") == "<none>"); // alt="" is decorative
	CHECK(role_of(v, "role_btn") == "button");
	CHECK(role_of(v, "generic") == "<none>");
	CHECK(role_of(v, "presentational") == "<none>");
	CHECK(role_of(v, "unknown") == "button"); // the first token it knows
	CHECK(role_of(v, "art") == "article");
	CHECK(role_of(v, "art_head") == "<none>"); // a header inside an article is not the banner
	CHECK(role_of(v, "sec_plain") == "<none>");
	CHECK(role_of(v, "sec_named") == "region");
	CHECK(role_of(v, "form_plain") == "<none>");
	CHECK(role_of(v, "form_named") == "form");
	CHECK(role_of(v, "hr") == "separator");
	CHECK(role_of(v, "dlg") == "dialog");
	CHECK(role_of(v, "sum") == "button");
	CHECK(role_of(v, "foot") == "contentinfo");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] a presentational role is ignored on an element that can be focused") {
	HtmlView *v = make_view("<body><div id='a' role='presentation' tabindex='0'>x</div><div id='b' role='none'>y</div></body>");
	CHECK(role_of(v, "a") == "<generic>"); // kept as a generic node because it takes focus
	CHECK(role_of(v, "b") == "<none>");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] the accessible name follows the accname precedence") {
	SUBCASE("aria-labelledby beats aria-label beats a label element beats content beats title") {
		HtmlView *v = make_view(R"(<body><span id="l1">First</span> <span id="l2">Second</span>
<button id="b1" aria-labelledby="l1 l2" aria-label="Lbl" title="Tip">Content</button>
<button id="b2" aria-label="Lbl" title="Tip">Content</button>
<button id="b3" title="Tip">Content</button>
<button id="b4" title="Tip"></button>
<label for="i1">Label text</label><input id="i1" aria-label="  " title="T" placeholder="P">
<input id="i2" title="T" placeholder="P"><input id="i3" placeholder="P"></body>)");
		CHECK(name_of(v, "b1") == "First Second");
		CHECK(name_of(v, "b2") == "Lbl");
		CHECK(name_of(v, "b3") == "Content");
		CHECK(name_of(v, "b4") == "Tip");
		CHECK(name_of(v, "i1") == "Label text"); // a blank aria-label does not count
		CHECK(name_of(v, "i2") == "T");
		CHECK(name_of(v, "i3") == "P");
		memdelete(v);
	}
	SUBCASE("a wrapping label, and label for pointing at an id") {
		HtmlView *v = make_view("<body><label>Wrap <input id='w' type='text'></label><label for='f'>Far</label><div><input id='f'></div></body>");
		CHECK(name_of(v, "w") == "Wrap");
		CHECK(name_of(v, "f") == "Far");
		memdelete(v);
	}
	SUBCASE("aria-labelledby may name hidden elements and itself") {
		HtmlView *v = make_view(R"(<body><div id="hid" style="display:none">Secret <b>words</b></div>
<button id="a" aria-labelledby="hid">x</button>
<button id="self" aria-labelledby="self other">Own</button><span id="other">Other</span>
<div id="cyc1" role="group" aria-labelledby="cyc2">c1</div><div id="cyc2" role="group" aria-labelledby="cyc1">c2</div></body>)");
		CHECK(name_of(v, "a") == "Secret words");
		CHECK(name_of(v, "self") == "Own Other");
		CHECK(name_of(v, "cyc1") == "c2"); // the cycle ends where it started: c2's own content
		memdelete(v);
	}
	SUBCASE("content: hidden parts are left out, blocks are separated, generated content counts") {
		HtmlView *v = make_view(R"(<style>.pre::before { content: "Buy "; } .post::after { content: " now"; }</style>
<body><button id="b1"><div>one</div><div>two</div></button>
<button id="b2">a<span style="display:none">HIDDEN</span><span aria-hidden="true">NO</span>b<span style="visibility:hidden">V</span>c</button>
<button id="b3" class="pre post"><span>it</span></button>
<a id="l" href="#">Read <b>more</b> <i>here</i></a></body>)");
		CHECK(name_of(v, "b1") == "one two");
		CHECK(name_of(v, "b2") == "abc");
		CHECK(name_of(v, "b3") == "Buy it now");
		CHECK(name_of(v, "l") == "Read more here");
		memdelete(v);
	}
	SUBCASE("native text alternatives") {
		HtmlView *v = make_view(R"(<body><img id="i1" alt="Alt text" title="Tip"><img id="i2" title="Only title"><input id="s" type="submit"><input id="r" type="reset" value="Clear">
<input id="img_in" type="image" alt="Go"><fieldset id="fs"><legend>Group name</legend><input aria-label="x"></fieldset>
<table id="t"><caption>Cap</caption><tr><td>x</td></tr></table><figure id="fig"><img alt="p"><figcaption>Fig cap</figcaption></figure></body>)");
		CHECK(name_of(v, "i1") == "Alt text");
		CHECK(name_of(v, "i2") == "Only title");
		CHECK(name_of(v, "s") == "Submit");
		CHECK(name_of(v, "r") == "Clear");
		CHECK(name_of(v, "img_in") == "Go");
		CHECK(name_of(v, "fs") == "Group name");
		CHECK(name_of(v, "t") == "Cap");
		CHECK(name_of(v, "fig") == "Fig cap");
		memdelete(v);
	}
	SUBCASE("a control inside a label contributes its value") {
		HtmlView *v = make_view("<body><label for='t'>Volume <input id='inner' type='text' value='11'> percent</label><input id='t' type='text'></body>");
		CHECK(name_of(v, "t") == "Volume 11 percent");
		memdelete(v);
	}
	SUBCASE("title is the tooltip when it is not the name, and the description when something else is") {
		HtmlView *v = make_view("<body><button id='a' title='Tip'>Go</button><button id='b' title='Only'></button><button id='c' aria-describedby='d' title='T'>C</button><p id='d'>Described</p></body>");
		CHECK(name_of(v, "a") == "Go");
		CHECK(node_of(v, "a")->description == "Tip");
		CHECK(name_of(v, "b") == "Only");
		CHECK(node_of(v, "b")->description.is_empty());
		CHECK(node_of(v, "b")->tooltip.is_empty());
		CHECK(node_of(v, "c")->description == "Described");
		memdelete(v);
	}
}

TEST_CASE("[HtmlUI][Accessibility] hidden content is not in the tree") {
	HtmlView *v = make_view(R"(<body><div id="a" style="display:none"><button id="in_a">x</button></div>
<div id="b" aria-hidden="true"><button id="in_b">x</button></div>
<div id="c" inert><button id="in_c">x</button></div>
<div id="d" hidden><button id="in_d">x</button></div>
<div id="e" style="visibility:hidden"><button id="in_e">x</button><button id="in_e2" style="visibility:visible">y</button></div></body>)");
	CHECK(role_of(v, "in_a") == "<none>");
	CHECK(role_of(v, "in_b") == "<none>");
	CHECK(role_of(v, "in_c") == "<none>");
	CHECK(role_of(v, "in_d") == "<none>");
	CHECK(role_of(v, "in_e") == "<none>");
	CHECK(role_of(v, "in_e2") == "button"); // a visible descendant of visibility: hidden is exposed
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] states and values") {
	HtmlView *v = make_view(R"(<body>
<input id="c1" type="checkbox" aria-label="a" checked><input id="c2" type="checkbox" aria-label="b"><div id="c3" role="checkbox" aria-checked="mixed" tabindex="0">m</div>
<div id="sw" role="switch" aria-checked="true" tabindex="0">on</div><button id="pr" aria-pressed="true">Mute</button>
<fieldset disabled><button id="dis">d</button></fieldset><div aria-disabled="true"><button id="dis2">d</button></div><button id="dis3" disabled>x</button>
<details id="det" open><summary id="sum">S</summary>c</details><details id="det2"><summary id="sum2">S2</summary>c</details>
<button id="ex" aria-expanded="false" aria-haspopup="menu">Menu</button>
<select id="sel" aria-label="s"><option>a</option><option selected>b</option></select>
<input id="req" aria-label="r" required readonly aria-invalid="true" value="v">
<input id="rng" type="range" min="10" max="50" step="5" value="25" aria-label="rg"><progress id="p1" max="4" value="1" aria-label="p"></progress><progress id="p2" aria-label="q"></progress>
<div id="sl" role="slider" aria-valuemin="0" aria-valuemax="10" aria-valuenow="7" aria-valuetext="seven" tabindex="0">x</div>
<div id="busy" aria-busy="true" role="status">b</div><div id="modal" role="dialog" aria-modal="true">m</div><h3 id="h" aria-level="5">x</h3>
<input id="pw" type="password" aria-label="p" value="secret"><input id="txt" aria-label="t" value="hello"></body>)");
	CHECK(node_of(v, "c1")->checked == 1);
	CHECK(node_of(v, "c2")->checked == 0);
	CHECK(node_of(v, "c3")->checked == 2);
	CHECK(node_of(v, "sw")->checked == 1);
	CHECK(role_of(v, "sw") == "switch");
	CHECK(node_of(v, "pr")->checked == 1); // aria-pressed
	CHECK(node_of(v, "dis")->disabled);
	CHECK(node_of(v, "dis2")->disabled);
	CHECK(node_of(v, "dis3")->disabled);
	CHECK_FALSE(node_of(v, "c2")->disabled);
	CHECK(node_of(v, "sum")->expanded == 1);
	CHECK(node_of(v, "sum2")->expanded == 0);
	CHECK(node_of(v, "ex")->expanded == 0);
	CHECK(node_of(v, "ex")->popup == AccessibilityServerEnums::POPUP_MENU);
	CHECK(node_of(v, "sel")->value == "b");
	CHECK(node_of(v, "sel")->popup == AccessibilityServerEnums::POPUP_LIST);
	CHECK(node_of(v, "req")->required);
	CHECK(node_of(v, "req")->readonly);
	CHECK(node_of(v, "req")->invalid);
	CHECK(node_of(v, "req")->value == "v");
	CHECK(node_of(v, "rng")->has_range);
	CHECK(node_of(v, "rng")->range_min == 10);
	CHECK(node_of(v, "rng")->range_max == 50);
	CHECK(node_of(v, "rng")->range_value == 25);
	CHECK(node_of(v, "rng")->range_step == 5);
	CHECK(node_of(v, "p1")->range_max == 4);
	CHECK(node_of(v, "p1")->range_value == 1);
	CHECK(node_of(v, "p1")->range_has_value);
	CHECK_FALSE(node_of(v, "p2")->range_has_value); // no value attribute: indeterminate
	CHECK(node_of(v, "sl")->range_value == 7);
	CHECK(node_of(v, "sl")->value == "seven");
	CHECK(node_of(v, "busy")->busy);
	CHECK(node_of(v, "busy")->live == 1);
	CHECK(node_of(v, "modal")->modal);
	CHECK(node_of(v, "h")->level == 5);
	CHECK(node_of(v, "pw")->value.is_empty()); // never the password
	CHECK(node_of(v, "txt")->value == "hello");
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] static text, bounds and the order of the tree") {
	HtmlView *v = make_view("<body style='margin:0'><h1 id='h' style='margin:0'>Hello <b>big</b> world</h1><button id='b' style='width:80px;height:30px;margin:0;display:block'>Go</button></body>");
	const A11yNode *h = node_of(v, "h");
	REQUIRE(h);
	CHECK(h->name == "Hello big world");
	CHECK(h->children.size() == 3); // "Hello", "big", "world" are text, the bold span has no node of its own
	const A11yNode *b = node_of(v, "b");
	REQUIRE(b);
	CHECK(b->bounds.size.x == doctest::Approx(80));
	CHECK(b->bounds.size.y == doctest::Approx(30));
	const A11yTree &t = v->get_accessibility().get_tree(true);
	// Document order: the heading comes before the button.
	CHECK(t.find(v->get_element_by_id("h")->get_node()) < t.find(v->get_element_by_id("b")->get_node()));
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] live regions announce what changed") {
	HtmlView *v = make_view(R"(<body><div id="p" aria-live="polite">Score 1</div><div id="a" role="alert">Fine</div><div id="at" aria-live="polite" aria-atomic="true">Level <span id="n">1</span></div><div id="off">quiet</div></body>)");
	Accessibility &acc = v->get_accessibility();
	acc.get_tree(true);
	acc.take_announcements();
	v->get_element_by_id("p")->set_text_content("Score 2");
	v->update_now();
	acc.get_tree(true);
	Vector<A11yAnnouncement> got = acc.take_announcements();
	REQUIRE(got.size() == 1);
	CHECK(got[0].text == "Score 2");
	CHECK_FALSE(got[0].assertive);

	v->get_element_by_id("a")->set_text_content("Disk full");
	v->get_element_by_id("n")->set_text_content("2");
	v->get_element_by_id("off")->set_text_content("changed");
	v->update_now();
	acc.get_tree(true);
	got = acc.take_announcements();
	REQUIRE(got.size() == 2);
	CHECK(got[0].text == "Disk full");
	CHECK(got[0].assertive);
	CHECK(got[1].text == "Level 2"); // aria-atomic: the whole region
	CHECK_FALSE(got[1].assertive);

	SUBCASE("a region that appears says nothing unless it is an alert; aria-busy holds a region back") {
		Ref<HtmlElement> body = v->get_body();
		Ref<HtmlElement> polite = v->create_element("div");
		polite->set_attribute("aria-live", "polite");
		polite->set_text_content("new polite");
		body->append_child(polite);
		Ref<HtmlElement> alert = v->create_element("div");
		alert->set_attribute("role", "alert");
		alert->set_text_content("new alert");
		body->append_child(alert);
		v->get_element_by_id("p")->set_attribute("aria-busy", "true");
		v->get_element_by_id("p")->set_text_content("Score 3");
		v->update_now();
		acc.get_tree(true);
		got = acc.take_announcements();
		REQUIRE(got.size() == 1);
		CHECK(got[0].text == "new alert");
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] announcements become live elements that are heard once and freed later") {
	// A screen reader on AT-SPI hears an element that appears with live text or changes it; the container of a live region says nothing
	// there (task 218), so every announcement is made into an element of its own, even the same text twice.
	HtmlView *v = make_view(R"(<body><div id="p" aria-live="polite">Score 1</div><div id="a" role="alert">Fine</div></body>)");
	Accessibility &acc = v->get_accessibility();
	acc.get_tree(true);
	acc.take_announcements();
	RecordingSink sink;
	const RID root = RID::from_uint64(1000000);
	CHECK_FALSE(acc.has_speech());

	v->get_element_by_id("p")->set_text_content("Score 2");
	v->get_element_by_id("a")->set_text_content("Disk full");
	v->update_now();
	acc.get_tree(true);
	REQUIRE(acc.has_speech());
	CHECK(acc.push_speech(sink, root) == 2);
	REQUIRE(sink.spoken.size() == 2);
	CHECK(sink.spoken[0] == "Score 2");
	CHECK_FALSE(sink.spoken_assertive[0]);
	CHECK(sink.spoken[1] == "Disk full");
	CHECK(sink.spoken_assertive[1]);
	CHECK_FALSE(acc.has_speech()); // said once

	SUBCASE("the same text twice is two elements") {
		acc.queue_speech("Same", false);
		acc.push_speech(sink, root);
		acc.queue_speech("Same", false);
		acc.push_speech(sink, root);
		CHECK(sink.spoken.size() == 4);
		CHECK(sink.spoken[2] == "Same");
		CHECK(sink.spoken[3] == "Same");
	}
	SUBCASE("an element is freed only once it was held long enough") {
		CHECK(acc.release_speech(sink) == 0);
		CHECK(sink.frees == 0);
		CHECK(acc.release_speech(sink, true) == 2);
		CHECK(sink.frees == 2);
		CHECK(acc.release_speech(sink, true) == 0); // nothing is freed twice
	}
	SUBCASE("a blank text says nothing, and a hidden view's queue stays bounded") {
		acc.queue_speech("   ", true);
		CHECK_FALSE(acc.has_speech());
		for (int i = 0; i < 40; i++) {
			acc.queue_speech(String::num_int64(i), false);
		}
		sink.spoken.clear();
		acc.push_speech(sink, root);
		REQUIRE(sink.spoken.size() == Accessibility::MAX_QUEUED_SPEECH);
		CHECK(sink.spoken[sink.spoken.size() - 1] == "39"); // the newest are kept
	}
	SUBCASE("losing the server's elements forgets them") {
		acc.reset_sync();
		CHECK(acc.release_speech(sink, true) == 0);
	}
	memdelete(v);
}

// The tree as Chrome 159 builds it (Accessibility.getFullAXTree on the same markup, task 218): `orientation` there is the
// aria-orientation, or the role's default for the roles that have one, and nothing for any other role.
TEST_CASE("[HtmlUI][Accessibility] aria-orientation is exposed as Chrome exposes it") {
	HtmlView *v = make_view(R"(<body>
<div id="toolbar" role="toolbar"></div><div id="tablist" role="tablist"></div><div id="listbox" role="listbox"></div><div id="menu" role="menu"></div>
<div id="menubar" role="menubar"></div><div id="scrollbar" role="scrollbar" aria-valuenow="1" tabindex="0"></div><div id="separator" role="separator"></div>
<div id="slider" role="slider" aria-valuenow="1" tabindex="0"></div><div id="tree" role="tree"></div><input id="range" type="range">
<div id="toolbar_v" role="toolbar" aria-orientation="vertical"></div><div id="listbox_h" role="listbox" aria-orientation="horizontal"></div>
<div id="separator_v" role="separator" aria-orientation="vertical"></div><div id="listbox_bogus" role="listbox" aria-orientation="bogus"></div>
<div id="tablist_v" role="tablist" aria-orientation="VERTICAL"></div>
<div id="progress" role="progressbar" aria-orientation="vertical" aria-valuenow="2"></div><div id="group" role="group" aria-orientation="vertical"></div>
<div id="button" role="button" aria-orientation="vertical"></div><ul id="list" aria-orientation="horizontal"><li>x</li></ul><div id="grid" role="grid" aria-orientation="vertical"></div>
</body>)");
	const char *const horizontal[] = { "toolbar", "tablist", "menubar", "slider", "separator", "range", "listbox_h", nullptr };
	for (int i = 0; horizontal[i]; i++) {
		const A11yNode *n = node_of(v, horizontal[i]);
		REQUIRE(n);
		CHECK_MESSAGE(n->orientation == 0, horizontal[i]);
	}
	const char *const vertical[] = { "listbox", "menu", "scrollbar", "tree", "toolbar_v", "separator_v", "listbox_bogus", "tablist_v", nullptr };
	for (int i = 0; vertical[i]; i++) {
		const A11yNode *n = node_of(v, vertical[i]);
		REQUIRE(n);
		CHECK_MESSAGE(n->orientation == 1, vertical[i]);
	}
	const char *const none[] = { "progress", "group", "button", "list", "grid", nullptr };
	for (int i = 0; none[i]; i++) {
		const A11yNode *n = node_of(v, none[i]);
		REQUIRE(n);
		CHECK_MESSAGE(n->orientation == -1, none[i]);
	}
	CHECK(v->get_accessibility().get_tree(true).to_text().contains("vertical"));
	memdelete(v);
}

// Chrome 159 puts aria-current in no CDP property; its platform trees carry it (AT-SPI attribute `current`, UIA AriaProperties).
// Any non-empty value but "false" is a state, and the ones ARIA does not list are "true".
TEST_CASE("[HtmlUI][Accessibility] aria-current is in the model") {
	HtmlView *v = make_view(R"(<body><nav><a id="page" href="#a" aria-current="page">1</a><a id="step" href="#b" aria-current="step">2</a><a id="true" href="#c" aria-current="true">3</a>
<a id="false" href="#d" aria-current="false">4</a><a id="location" href="#e" aria-current="Location">5</a><a id="date" href="#f" aria-current="date">6</a><a id="time" href="#g" aria-current="time">7</a>
<a id="bogus" href="#h" aria-current="bogus">8</a><a id="empty" href="#i" aria-current="">9</a><a id="none" href="#j">10</a></nav></body>)");
	const char *const ids[] = { "page", "step", "true", "false", "location", "date", "time", "bogus", "empty", "none" };
	const int expected[] = { 1, 2, 0, -1, 3, 4, 5, 0, -1, -1 };
	for (int i = 0; i < 10; i++) {
		const A11yNode *n = node_of(v, ids[i]);
		REQUIRE(n);
		CHECK_MESSAGE(n->current == expected[i], ids[i]);
	}
	CHECK(v->get_accessibility().get_tree(true).to_text().contains("current=page"));
	memdelete(v);
}

// Chrome 159, same markup: the owner's children are its own, then the owned ones in the order it names them; an owned element
// is no longer where it was written.
TEST_CASE("[HtmlUI][Accessibility] aria-owns reparents like Chrome") {
	HtmlView *v = make_view(R"(<body>
<div id="owner" role="group" aria-label="owner" aria-owns="o1 o2"><span>own child</span></div>
<div id="o1" role="button">One</div><p id="o2" role="button">Two</p>
<div id="other" role="group" aria-label="other"><div id="o3" role="button">Three</div></div>
<div id="owner2" role="list" aria-owns="o3"><div role="listitem">native</div></div>
</body>)");
	auto child_names = [&](const char *id) {
		Vector<String> r;
		const A11yNode *n = node_of(v, id);
		const A11yTree &t = v->get_accessibility().get_tree();
		if (n) {
			for (int c : n->children) {
				r.push_back(t.nodes[c].name);
			}
		}
		return String(",").join(r);
	};
	CHECK(child_names("owner") == "own child,One,Two");
	CHECK(child_names("other") == ""); // o3 left it
	CHECK(child_names("owner2") == ",Three"); // the list item has no name of its own, as in Chrome
	// Not at its own place any more: the tree has each button once.
	const A11yTree &t = v->get_accessibility().get_tree(true);
	int buttons = 0;
	for (const A11yNode &n : t.nodes) {
		buttons += n.aria_role == StringName("button");
	}
	CHECK(buttons == 3);

	SUBCASE("the first owner wins, a cycle owns nothing, a hidden owner keeps nothing, a missing id is skipped") {
		v->get_body()->set_inner_html(R"(<div id="a" role="group" aria-label="a" aria-owns="x y"><div id="b" role="group" aria-label="b" aria-owns="a"></div></div>
<div id="a2" role="group" aria-label="a2" aria-owns="x"></div><div id="x" role="button">X</div><div id="y" role="button">Y</div>
<div id="h" role="group" hidden aria-owns="z"></div><div id="z" role="button">Z</div><div id="m" role="group" aria-label="m" aria-owns="nothere"></div>)");
		v->update_now();
		CHECK(child_names("a") == "b,X,Y"); // b: its own child, then x and y
		CHECK(child_names("a2") == ""); // x is a's
		CHECK(child_names("b") == ""); // b cannot own its owner a
		CHECK(role_of(v, "z") == "button");
		const A11yNode *z = node_of(v, "z");
		REQUIRE(z);
		CHECK(v->get_accessibility().get_tree().nodes[z->parent].aria_role == StringName("document"));
		CHECK(child_names("m") == "");
	}
	SUBCASE("a change of the attribute moves the element back") {
		v->get_element_by_id("owner")->remove_attribute("aria-owns");
		v->update_now();
		CHECK(child_names("owner") == "own child");
		CHECK(role_of(v, "o1") == "button");
		const A11yNode *o1 = node_of(v, "o1");
		REQUIRE(o1);
		CHECK(v->get_accessibility().get_tree().nodes[o1->parent].aria_role == StringName("document"));
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] a text field's lines, caret and selection reach the sink") {
	HtmlView *v = make_view(R"(<body style="margin:0"><input id="f" value="hello world"><textarea id="t" cols="40" rows="4">ab
cd ef</textarea><input id="pw" type="password" value="secret"><input id="ph" placeholder="hint"></body>)",
			Size2(600, 300));
	Ref<HtmlElement> f = v->get_element_by_id("f");
	Ref<HtmlElement> t = v->get_element_by_id("t");
	f->focus();
	f->set_selection_range(2, 5);
	v->update_now();

	SUBCASE("the model has the caret and the other end of the selection of every field, as set on the focused one") {
		const A11yNode *n = node_of(v, "f");
		REQUIRE(n);
		CHECK(n->text_laid_out);
		CHECK(n->text_caret == 5);
		CHECK(n->text_anchor == 2);
		n = node_of(v, "t");
		REQUIRE(n);
		CHECK(n->text_laid_out);
		CHECK(n->text_caret >= 0); // a text interface needs a selection even in a field without the focus
		n = node_of(v, "ph");
		REQUIRE(n);
		CHECK(n->text_caret == 0); // the placeholder is not text: an empty text with the caret in it
	}
	SUBCASE("lines are made once per text, and the selection is sent with the field") {
		RecordingSink sink;
		sync_all(v, sink);
		const int per_field = sink.text_lines_made;
		CHECK(per_field >= 5); // f: 1, t: 2, pw: 1, ph: 1
		const A11yNode *n = node_of(v, "f");
		REQUIRE(n);
		Accessibility &acc = v->get_accessibility();
		HashMap<uint64_t, int>::ConstIterator ki = acc.peek_tree().key_index.find(n->key());
		REQUIRE(ki);
		int sent = 0;
		for (const KeyValue<uint64_t, RecordingSink::TextPush> &kv : sink.text_pushes) {
			if (kv.value.start_char == 2 && kv.value.end_char == 5) {
				CHECK(kv.value.lines == 1);
				CHECK(kv.value.start_line == 0);
				CHECK(kv.value.end_line == 0);
				sent++;
			}
		}
		CHECK(sent == 1);
		// The last line of each field is marked; a textarea's first is not.
		CHECK(sink.text_line_last[0] == 1);
		// Moving the caret sends the selection again and makes no new lines; typing makes new ones and frees the old.
		sink.reset_counts();
		sink.text_lines_made = 0;
		f->set_selection_range(3, 3);
		sync_all(v, sink);
		CHECK(sink.text_lines_made == 0);
		bool caret_only = false;
		for (const KeyValue<uint64_t, RecordingSink::TextPush> &kv : sink.text_pushes) {
			caret_only = caret_only || (kv.value.start_char == 3 && kv.value.end_char == 3);
		}
		CHECK(caret_only);
		f->set_attribute("value", "hello");
		f->set_selection_range(5, 5);
		v->update_now();
		sink.reset_counts();
		sync_all(v, sink);
		(void)ki;
		CHECK(sink.text_lines_made >= 1);
	}
	SUBCASE("a textarea is one line element per line, and a character is on the line that starts at or before it") {
		t->focus();
		t->set_selection_range(4, 4); // "ab\ncd ef": index 4 is the d
		v->update_now();
		RecordingSink sink;
		sync_all(v, sink);
		bool two_lines = false;
		for (const KeyValue<uint64_t, RecordingSink::TextPush> &kv : sink.text_pushes) {
			if (kv.value.lines == 2) {
				two_lines = true;
				CHECK(kv.value.start_line == 1);
				CHECK(kv.value.end_line == 1);
				CHECK(kv.value.end_char == 4);
			}
		}
		CHECK(two_lines);
		t->set_selection_range(1, 1); // the b: line 0
		v->update_now();
		sink.text_pushes.clear();
		sync_all(v, sink);
		for (const KeyValue<uint64_t, RecordingSink::TextPush> &kv : sink.text_pushes) {
			if (kv.value.lines == 2) {
				CHECK(kv.value.end_line == 0);
			}
		}
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] a soft wrap is no line break in a textarea's accessible text") {
	// The server adds a line break after every line that is not "last", so a soft wrap would put a character in the assistive
	// technology's text that the value does not have (and shift every offset after it). Only a hard break is one (task 335).
	HtmlView *v = make_view(R"(<body style="margin:0"><textarea id="w" cols="5" rows="8">aaaa bbbb cccc dddd
ee</textarea></body>)",
			Size2(600, 300));
	RecordingSink sink;
	sync_all(v, sink);
	const int n = sink.text_line_last.size();
	REQUIRE(n >= 4); // soft wraps make at least three lines out of the first paragraph, and "ee" is another
	CHECK(sink.text_line_last[n - 1] == 1); // the last line of the field
	CHECK(sink.text_line_last[n - 2] == 0); // the line that ends in the hard break is followed by a break
	for (int i = 0; i < n - 2; i++) {
		CHECK(sink.text_line_last[i] == 1); // a soft wrap is followed by none
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] only changed nodes are sent again") {
	HtmlView *v = make_view(R"(<body><h1 id="h">Title</h1><button id="btn">Go</button><p id="para">text</p><ul id="ul"><li id="a">one</li><li id="b">two</li></ul></body>)");
	RecordingSink sink;
	const int total = v->get_accessibility().get_tree(true).nodes.size() - 1; // the document is the view's own element
	sync_all(v, sink);
	CHECK(sink.creates == total);
	CHECK(sink.pushes == total);
	CHECK(sink.frees == 0);

	SUBCASE("nothing changed: nothing is sent") {
		sink.reset_counts();
		CHECK(sync_all(v, sink) == 0);
		CHECK(sink.creates == 0);
		CHECK(sink.frees == 0);
	}
	SUBCASE("a text change sends that text node and its parents' name only") {
		sink.reset_counts();
		v->get_element_by_id("para")->set_text_content("changed");
		sync_all(v, sink);
		// The paragraph (its name changed) and its text node, which keeps its place and takes the new text: none is created or freed.
		CHECK(sink.pushes <= 3);
		CHECK(sink.pushes >= 1);
		CHECK(sink.pushes < total);
		CHECK(sink.frees == 0);
		CHECK(sink.creates == 0);
	}
	SUBCASE("a state change sends one node") {
		sink.reset_counts();
		v->get_element_by_id("btn")->set_attribute("aria-pressed", "true");
		sync_all(v, sink);
		CHECK(sink.pushes == 1);
		CHECK(sink.pushed[0] == v->get_element_by_id("btn")->get_node());
		CHECK(sink.creates == 0);
		CHECK(sink.frees == 0);
	}
	SUBCASE("adding a list item creates the item, its marker and its text and sends the list") {
		sink.reset_counts();
		Ref<HtmlElement> li = v->create_element("li");
		li->set_text_content("three");
		v->get_element_by_id("ul")->append_child(li);
		sync_all(v, sink);
		CHECK(sink.creates == 3);
		CHECK(sink.frees == 0);
		CHECK(sink.pushes == 4); // the item, its marker, its text, and the list (its count and children changed)
	}
	SUBCASE("removing an element frees it once, with its children") {
		sink.reset_counts();
		Ref<HtmlElement> b = v->get_element_by_id("b");
		b->remove();
		sync_all(v, sink);
		CHECK(sink.frees == 1);
		CHECK(sink.creates == 0);
		CHECK(sink.pushes <= 2); // the list: count and children
	}
	SUBCASE("moving an element elsewhere makes it again where it belongs") {
		sink.reset_counts();
		Ref<HtmlElement> a = v->get_element_by_id("a");
		Ref<HtmlElement> ul = v->get_element_by_id("ul");
		ul->append_child(a); // moves it to the end
		sync_all(v, sink);
		CHECK(sink.frees >= 1);
		CHECK(sink.creates >= 1);
		const A11yTree &t = v->get_accessibility().get_tree(true);
		const A11yNode *list = &t.nodes[t.find(ul->get_node())];
		CHECK(t.nodes[list->children[1]].node == a->get_node());
	}
	SUBCASE("moving a box (layout) re-sends it and not its far relatives") {
		sink.reset_counts();
		v->get_element_by_id("h")->set_attribute("style", "margin-bottom: 40px");
		sync_all(v, sink);
		CHECK(sink.pushes > 0);
		CHECK(sink.pushes < total); // the heading is the first thing on the page; all below it move, the heading itself does not
		CHECK(sink.creates == 0);
	}
	SUBCASE("the server dropped every element: everything is sent again") {
		v->get_accessibility().reset_sync();
		sink.reset_counts();
		sync_all(v, sink);
		CHECK(sink.creates == total);
		CHECK(sink.pushes == total);
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] actions come back to the DOM") {
	HtmlView *v = make_view(R"(<body><button id="btn">Go</button><input id="chk" type="checkbox" aria-label="c"><input id="rng" type="range" min="0" max="10" step="1" value="5" aria-label="r">
<input id="txt" aria-label="t"><details id="det"><summary id="sum">S</summary>body text</details><select id="sel" aria-label="s"><option id="o1">a</option><option id="o2">b</option></select>
<div id="scroller" style="height:50px;overflow:auto"><div style="height:400px">tall</div></div></body>)");
	ClickCounter counter;
	Ref<HtmlElement> btn = v->get_element_by_id("btn");
	btn->add_event_listener("click", callable_mp(&counter, &ClickCounter::on));
	Accessibility &acc = v->get_accessibility();
	auto act = [&](const char *p_id, int p_action, const Variant &p_data = Variant()) {
		Ref<HtmlElement> e = v->get_element_by_id(p_id);
		REQUIRE(e.is_valid());
		acc.get_tree(true);
		acc.perform_action(e->get_node(), v->get_dom().get(e->get_node()).generation, p_action, p_data);
		v->update_now();
	};
	namespace AS = AccessibilityServerEnums;
	SUBCASE("the nodes offer the actions") {
		CHECK((node_of(v, "btn")->actions & (1u << AS::ACTION_CLICK)) != 0);
		CHECK((node_of(v, "btn")->actions & (1u << AS::ACTION_FOCUS)) != 0);
		CHECK((node_of(v, "rng")->actions & (1u << AS::ACTION_INCREMENT)) != 0);
		CHECK((node_of(v, "rng")->actions & (1u << AS::ACTION_DECREMENT)) != 0);
		CHECK((node_of(v, "txt")->actions & (1u << AS::ACTION_SET_VALUE)) != 0);
		CHECK((node_of(v, "sum")->actions & (1u << AS::ACTION_EXPAND)) != 0);
		CHECK(node_of(v, "scroller") == nullptr); // a plain scroll container has no node of its own
	}
	SUBCASE("click") {
		act("btn", AS::ACTION_CLICK);
		CHECK(counter.clicks == 1);
		act("chk", AS::ACTION_CLICK);
		CHECK(node_of(v, "chk")->checked == 1);
	}
	SUBCASE("focus and blur") {
		act("txt", AS::ACTION_FOCUS);
		CHECK(v->get_focused_node() == v->get_element_by_id("txt")->get_node());
		CHECK(acc.get_tree(true).nodes.size() > 0);
		act("txt", AS::ACTION_BLUR);
		CHECK(v->get_focused_node() == INVALID_NODE);
	}
	SUBCASE("increment and decrement") {
		act("rng", AS::ACTION_INCREMENT);
		CHECK(node_of(v, "rng")->range_value == 6);
		act("rng", AS::ACTION_DECREMENT);
		act("rng", AS::ACTION_DECREMENT);
		CHECK(node_of(v, "rng")->range_value == 4);
	}
	SUBCASE("expand and collapse") {
		act("sum", AS::ACTION_EXPAND);
		CHECK(node_of(v, "sum")->expanded == 1);
		act("sum", AS::ACTION_EXPAND); // already open: nothing happens
		CHECK(node_of(v, "sum")->expanded == 1);
		act("sum", AS::ACTION_COLLAPSE);
		CHECK(node_of(v, "sum")->expanded == 0);
	}
	SUBCASE("set value") {
		act("txt", AS::ACTION_SET_VALUE, "typed by a reader");
		CHECK(node_of(v, "txt")->value == "typed by a reader");
	}
	SUBCASE("choosing an option") {
		act("o2", AS::ACTION_CLICK);
		CHECK(node_of(v, "sel")->value == "b");
	}
	SUBCASE("a stale handle does nothing") {
		Ref<HtmlElement> e = v->get_element_by_id("btn");
		acc.perform_action(e->get_node(), 12345, AS::ACTION_CLICK, Variant());
		CHECK(counter.clicks == 0);
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] the preference media queries follow the view and the project settings") {
	const char *page = R"(<style>
#t { color: rgb(1, 0, 0); }
@media (prefers-reduced-motion: reduce) { #t { color: rgb(2, 0, 0); } }
@media (prefers-contrast: more) { #t { width: 101px; } }
@media (prefers-contrast: less) { #t { width: 102px; } }
@media (prefers-contrast: custom) { #t { height: 103px; } }
@media (forced-colors: active) { #t { margin-left: 7px; } }
@media (prefers-color-scheme: dark) { #t { padding-left: 5px; } }
</style><body><div id="t">x</div></body>)";
	HtmlView *v = make_view(page);
	auto cs = [&](const char *p) { return v->get_element_by_id("t")->get_computed_style(p); };
	CHECK(cs("color") == "rgb(1, 0, 0)");
	v->set_reduced_motion(HtmlView::MOTION_REDUCE);
	v->update_now();
	CHECK(cs("color") == "rgb(2, 0, 0)");
	v->set_reduced_motion(HtmlView::MOTION_NO_PREFERENCE);
	v->update_now();
	CHECK(cs("color") == "rgb(1, 0, 0)");
	v->set_contrast(HtmlView::CONTRAST_MORE);
	v->update_now();
	CHECK(cs("width") == "101px");
	v->set_contrast(HtmlView::CONTRAST_LESS);
	v->update_now();
	CHECK(cs("width") == "102px");
	v->set_contrast(HtmlView::CONTRAST_AUTO);
	v->set_color_scheme(HtmlView::COLOR_SCHEME_DARK);
	v->update_now();
	CHECK(cs("padding-left") == "5px");
	v->set_forced_colors(HtmlView::FORCED_COLORS_ACTIVE);
	v->update_now();
	CHECK(cs("margin-left") == "7px");
	CHECK(cs("height") == "103px"); // forced colours report prefers-contrast: custom
	v->set_forced_colors(HtmlView::FORCED_COLORS_NONE);
	v->set_color_scheme(HtmlView::COLOR_SCHEME_AUTO);
	v->update_now();
	CHECK(cs("margin-left") == "0px");

	SUBCASE("the project settings are the default for a view that says Auto") {
		v->set_reduced_motion(HtmlView::MOTION_AUTO);
		ProjectSettings::get_singleton()->set_setting("html_ui/accessibility/reduced_motion", 2);
		v->refresh_accessibility_settings();
		v->update_now();
		CHECK(cs("color") == "rgb(2, 0, 0)");
		v->set_reduced_motion(HtmlView::MOTION_NO_PREFERENCE); // the view's own choice wins
		v->update_now();
		CHECK(cs("color") == "rgb(1, 0, 0)");
		ProjectSettings::get_singleton()->set_setting("html_ui/accessibility/reduced_motion", 0);
		v->refresh_accessibility_settings();
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] forced colours replace the page's colours with the system palette") {
	const char *page = R"(<style>
body { background: #123456; color: #abcdef; }
#plain { color: red; background-color: blue; border: 2px solid green; box-shadow: 3px 3px 4px black; text-shadow: 1px 1px red; }
#grad { background-image: linear-gradient(red, blue); }
#keep { forced-color-adjust: none; color: red; background-color: blue; }
#child { color: lime; }
#faint { background-color: rgba(255, 0, 0, 0.5); }
</style><body><div id="plain">p</div><div id="grad">g</div><div id="keep">k<span id="kc">inherits none</span></div>
<a id="link" href="#" style="color: orange">link</a><button id="btn" style="color:red;background:yellow">b</button><input id="fld" style="background:pink;color:red" value="v">
<button id="dis" disabled>d</button><div id="faint">f</div></body>)";
	HtmlView *v = make_view(page);
	v->set_color_scheme(HtmlView::COLOR_SCHEME_DARK);
	auto cs = [&](const char *id, const char *p) { return v->get_element_by_id(id)->get_computed_style(p); };
	// Without forced colours the page is as written.
	CHECK(cs("plain", "color") == "rgb(255, 0, 0)");
	CHECK(cs("plain", "background-color") == "rgb(0, 0, 255)");
	CHECK(cs("plain", "outline-color") == "rgb(255, 0, 0)"); // currentcolor
	v->set_forced_colors(HtmlView::FORCED_COLORS_ACTIVE);
	v->update_now();
	CHECK(cs("plain", "color") == "rgb(255, 255, 255)"); // CanvasText, dark palette
	CHECK(cs("plain", "background-color") == "rgb(0, 0, 0)"); // Canvas
	CHECK(cs("plain", "border-top-color") == "rgb(255, 255, 255)");
	CHECK(cs("plain", "box-shadow") == "none");
	CHECK(cs("plain", "text-shadow") == "none");
	CHECK(cs("grad", "background-image") == "none");
	// Every outline, the focus ring included, is Highlight, as in Chrome 159 (an author's outline too, not only the ring).
	CHECK(cs("plain", "outline-color") == "rgb(26, 235, 255)");
	CHECK(cs("btn", "outline-color") == "rgb(26, 235, 255)");
	CHECK(cs("keep", "outline-color") == "rgb(255, 0, 0)");
	CHECK(cs("keep", "color") == "rgb(255, 0, 0)"); // forced-color-adjust: none keeps what the author set
	CHECK(cs("keep", "background-color") == "rgb(0, 0, 255)");
	CHECK(cs("link", "color") == "rgb(255, 255, 0)"); // LinkText
	CHECK(cs("btn", "color") == "rgb(255, 255, 255)"); // ButtonText on ButtonFace
	CHECK(cs("btn", "background-color") == "rgb(0, 0, 0)");
	CHECK(cs("fld", "color") == "rgb(255, 255, 255)"); // FieldText
	CHECK(cs("dis", "color") == "rgb(63, 242, 63)"); // GrayText
	CHECK(cs("faint", "background-color") == "rgba(0, 0, 0, 0.5)"); // the alpha is the author's
	CHECK(cs("faint", "color") == "rgb(255, 255, 255)");
	// The page is painted on Canvas whatever the author put on html and body.
	CHECK(v->get_document_element()->get_computed_style("background-color") == "rgb(0, 0, 0)");

	SUBCASE("a light scheme gets the light palette") {
		v->set_color_scheme(HtmlView::COLOR_SCHEME_LIGHT);
		v->update_now();
		CHECK(cs("plain", "color") == "rgb(0, 0, 0)");
		CHECK(cs("plain", "background-color") == "rgb(255, 255, 255)");
		CHECK(cs("link", "color") == "rgb(0, 0, 255)");
		CHECK(cs("btn", "outline-color") == "rgb(55, 0, 110)");
	}
	SUBCASE("turning it off restores the author's colours") {
		v->set_forced_colors(HtmlView::FORCED_COLORS_NONE);
		v->update_now();
		CHECK(cs("plain", "color") == "rgb(255, 0, 0)");
		CHECK(cs("grad", "background-image") != "none");
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] the text scale scales authored sizes and the page reflows") {
	const char *page = R"(<style>
html { font-size: 20px; }
#em { font-size: 2em; }
#px { font-size: 16px; }
#pt { font-size: 12pt; }
#rem { font-size: 1.5rem; }
#kw { font-size: large; }
#pc { font-size: 50%; }
#wrap { width: 200px; }
</style><body><div id="em">a</div><div id="px">b</div><div id="pt">c</div><div id="rem">d</div><div id="kw">e</div><div id="pc">f</div>
<div id="wrap">The quick brown fox jumps over the lazy dog and keeps running far away</div></body>)";
	HtmlView *v = make_view(page);
	auto fs = [&](const char *id) { return v->get_element_by_id(id)->get_computed_style("font-size"); };
	CHECK(fs("em") == "40px");
	CHECK(fs("px") == "16px");
	const float height_before = v->get_node_rect(v->get_element_by_id("wrap")->get_node(), false).size.y;
	v->set_text_scale(1.5f);
	v->update_now();
	CHECK(v->get_document_element()->get_computed_style("font-size") == "30px");
	CHECK(fs("em") == "60px"); // 2em of the scaled root
	CHECK(fs("px") == "24px");
	CHECK(fs("pt") == "24px"); // 12pt is 16px
	CHECK(fs("rem") == "45px");
	CHECK(fs("kw") == "27px"); // large is 18px
	CHECK(fs("pc") == "15px"); // half of the parent's scaled 30px
	const float height_after = v->get_node_rect(v->get_element_by_id("wrap")->get_node(), false).size.y;
	CHECK(height_after > height_before * 1.5f); // wider text wraps onto more lines in the same width

	SUBCASE("a minimum font size lifts the small ones only") {
		v->set_text_scale(1.0f);
		v->set_min_font_size(30.0f);
		v->update_now();
		CHECK(fs("px") == "30px");
		CHECK(fs("em") == "60px"); // the root is lifted from 20 to 30 and 2em follows it
	}
	SUBCASE("the project setting multiplies with the view's") {
		ProjectSettings::get_singleton()->set_setting("html_ui/accessibility/text_scale", 2.0);
		v->refresh_accessibility_settings();
		v->update_now();
		CHECK(fs("px") == "48px"); // 1.5 x 2 x 16
		ProjectSettings::get_singleton()->set_setting("html_ui/accessibility/text_scale", 1.0);
		v->refresh_accessibility_settings();
		v->update_now();
		CHECK(fs("px") == "24px");
	}
	memdelete(v);
}

static bool has_issue(const Array &p_issues, const String &p_type, const String &p_selector) {
	for (int i = 0; i < p_issues.size(); i++) {
		Dictionary d = p_issues[i];
		if (d["type"] == p_type && String(d["selector"]).begins_with(p_selector)) {
			return true;
		}
	}
	return false;
}

static int count_issues(const Array &p_issues, const String &p_type) {
	int n = 0;
	for (int i = 0; i < p_issues.size(); i++) {
		Dictionary d = p_issues[i];
		n += d["type"] == p_type ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Accessibility] the audit finds small targets, faint text, missing names and unreachable controls") {
	const char *page = R"HTML(<style>body { margin: 0; background: #fff; color: #000; } .b { display: block; margin: 8px; }</style><body>
<button id="tiny" class="b" style="width:16px;height:16px;margin-bottom:2px">x</button>
<button id="mid" class="b" style="width:30px;height:30px;margin-top:2px">y</button>
<button id="big" class="b" style="width:60px;height:50px">z</button>
<img id="noalt" src="x.png"><img id="alt" src="x.png" alt="ok"><img id="deco" src="x.png" alt="">
<button id="noname" class="b" style="width:60px;height:50px"></button>
<p id="faint" style="color:#aaa">Faint grey text on white</p><p id="good" style="color:#222">Good text</p>
<p id="large" style="color:#888; font-size:30px">Large grey</p>
<div id="clicky" onclick="x()" style="width:80px;height:50px">Click me</div>
<p>Read <a id="inline" href="#">this</a> now.</p>
<input id="unlabelled" type="text" style="width:100px;height:30px;margin:8px;display:block">
</body>)HTML";
	HtmlView *v = make_view(page, Size2(500, 700));
	Array issues = v->audit_accessibility();
	CHECK(has_issue(issues, "target-size", "button#tiny"));
	CHECK_FALSE(has_issue(issues, "target-size", "button#mid"));
	CHECK(has_issue(issues, "target-size-comfortable", "button#mid"));
	CHECK_FALSE(has_issue(issues, "target-size", "button#big"));
	CHECK_FALSE(has_issue(issues, "target-size-comfortable", "button#big"));
	CHECK_FALSE(has_issue(issues, "target-size", "a#inline")); // inline links in a sentence are exempt
	CHECK(has_issue(issues, "image-alt", "img#noalt"));
	CHECK_FALSE(has_issue(issues, "image-alt", "img#alt"));
	CHECK_FALSE(has_issue(issues, "image-alt", "img#deco"));
	CHECK(has_issue(issues, "button-name", "button#noname"));
	CHECK(has_issue(issues, "control-name", "input#unlabelled"));
	CHECK(has_issue(issues, "contrast", "p#faint"));
	CHECK_FALSE(has_issue(issues, "contrast", "p#good"));
	CHECK_FALSE(has_issue(issues, "contrast", "p#large")); // #888 on white is 3.5:1, enough for large text
	CHECK(has_issue(issues, "gamepad-unreachable", "div#clicky"));
	for (int i = 0; i < issues.size(); i++) {
		Dictionary d = issues[i];
		if (d["type"] == "contrast") {
			CHECK(double(d["measured"]) < 4.5);
			CHECK(double(d["required"]) == doctest::Approx(4.5));
		}
		if (d["type"] == "target-size") {
			CHECK(Vector2(d["measured"]).x <= 24.0f);
		}
	}
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] the audit counts the area a pointer hits, not only the border box") {
	// WCAG 2.5.8 measures what the user agent responds to. A pointer on an ::after or on a child that reaches past the box is a
	// click on the control, so a 10px control with a 12px halo is a 34px target, as in Chrome; a clipped halo, one that ignores the
	// pointer and a hidden one are not (task 218).
	const char *page = R"HTML(<style>body { margin: 0; background: #fff; color: #000; } .t { position: relative; display: block; margin: 10px 40px; width: 10px; height: 10px; padding: 0; border: 0; }
.halo::after { content: ""; position: absolute; inset: -12px; }
.none::after { content: ""; position: absolute; inset: -12px; pointer-events: none; }
.hid::after { content: ""; position: absolute; inset: -12px; visibility: hidden; }
.clip { overflow: hidden; }
.kid { position: absolute; left: -12px; top: -12px; width: 34px; height: 34px; }
</style><body>
<button id="plain" class="t">a</button>
<button id="halo" class="t halo">b</button>
<button id="none" class="t none">c</button>
<button id="hid" class="t hid">d</button>
<button id="clip" class="t halo clip">e</button>
<button id="kid" class="t"><span class="kid"></span></button>
</body>)HTML";
	HtmlView *v = make_view(page, Size2(500, 700));
	Array issues = v->audit_accessibility();
	CHECK(has_issue(issues, "target-size", "button#plain"));
	CHECK_FALSE(has_issue(issues, "target-size", "button#halo"));
	CHECK(has_issue(issues, "target-size", "button#none"));
	CHECK(has_issue(issues, "target-size", "button#hid"));
	CHECK(has_issue(issues, "target-size", "button#clip"));
	CHECK_FALSE(has_issue(issues, "target-size", "button#kid")); // an overflowing child
	// The size it reports is the area that answers, not the 10px box.
	bool found = false;
	for (int i = 0; i < issues.size(); i++) {
		Dictionary d = issues[i];
		if (d["type"] == "target-size-comfortable" && String(d["selector"]).begins_with("button#halo")) {
			CHECK(Vector2(d["measured"]).x == doctest::Approx(34.0f));
			found = true;
		}
	}
	CHECK(found);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] an undersized target passes when a 24px circle on it meets no other target (WCAG 2.5.8 spacing)") {
	// Every box is 16 px, absolutely placed, so the distances are exact. A circle of diameter 24 is centred on each box's centre.
	const char *page = R"HTML(<style>body { margin: 0; background: #fff; } button { position: absolute; width: 16px; height: 16px; padding: 0; border: 0; }</style><body>
<button id="alone" style="left:200px;top:200px">a</button>
<button id="p1" style="left:20px;top:20px">b</button>
<button id="p2" style="left:50px;top:20px">c</button>
<button id="q1" style="left:20px;top:100px">d</button>
<button id="q2" style="left:50px;top:100px">e</button>
<button id="next_to_big" style="left:400px;top:20px">f</button>
<button id="big" style="left:424px;top:20px;width:60px;height:60px">g</button>
<button id="near_big" style="left:400px;top:120px">h</button>
<button id="big2" style="left:421px;top:114px;width:60px;height:60px">i</button>
</body>)HTML";
	HtmlView *v = make_view(page, Size2(600, 400));
	Array issues = v->audit_accessibility();
	CHECK_FALSE(has_issue(issues, "target-size", "button#alone")); // nothing near it
	// p1 and p2 are 30 px apart (centres), so their circles do not meet and both pass; so do q1 and q2.
	CHECK_FALSE(has_issue(issues, "target-size", "button#p1"));
	CHECK_FALSE(has_issue(issues, "target-size", "button#p2"));
	CHECK_FALSE(has_issue(issues, "target-size", "button#q1"));
	CHECK_FALSE(has_issue(issues, "target-size", "button#q2"));
	// The circle of #next_to_big (centre x 408, radius 12) reaches x 420, short of the big target at 424: it passes; #near_big's
	// circle (centre (408, 128)) reaches x 420 and y 116..140, and big2 starts at x 421: passes too.
	CHECK_FALSE(has_issue(issues, "target-size", "button#next_to_big"));
	CHECK_FALSE(has_issue(issues, "target-size", "button#near_big"));
	// Still under 44, so the comfort warning stays for a target that passes on spacing.
	CHECK(has_issue(issues, "target-size-comfortable", "button#alone"));
	memdelete(v);

	const char *crowded = R"HTML(<style>body { margin: 0; background: #fff; } button { position: absolute; width: 16px; height: 16px; padding: 0; border: 0; }</style><body>
<button id="p1" style="left:20px;top:20px">b</button>
<button id="p2" style="left:36px;top:20px">c</button>
<button id="next_to_big" style="left:400px;top:20px">f</button>
<button id="big" style="left:416px;top:20px;width:60px;height:60px">g</button>
<button id="far" style="left:200px;top:200px">a</button>
<button id="below" style="left:200px;top:230px">z</button>
</body>)HTML";
	v = make_view(crowded, Size2(600, 400));
	issues = v->audit_accessibility();
	CHECK(has_issue(issues, "target-size", "button#p1")); // circles meet its neighbour's circle (centres 16 apart)
	CHECK(has_issue(issues, "target-size", "button#p2"));
	CHECK(has_issue(issues, "target-size", "button#next_to_big")); // its circle meets the big target
	CHECK_FALSE(has_issue(issues, "target-size", "button#big"));
	CHECK_FALSE(has_issue(issues, "target-size", "button#far")); // 30 px between centres: the circles do not meet
	CHECK_FALSE(has_issue(issues, "target-size", "button#below"));
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] a clean page has no findings, and focusables that overlap are reported") {
	HtmlView *clean = make_view(R"(<style>body { margin: 0; background: #fff; color: #000; } button { display: block; width: 100px; height: 50px; margin: 10px; }</style>
<body><h1>Menu</h1><button>Play</button><button>Options</button><label>Name <input type="text" style="width:120px;height:44px"></label></body>)");
	Array issues = clean->audit_accessibility();
	CHECK(issues.size() == 0);
	memdelete(clean);

	HtmlView *stacked = make_view(R"(<style>body { margin: 0; } button { position: absolute; left: 10px; top: 10px; width: 100px; height: 50px; }</style>
<body><button id="a">A</button><button id="b">B</button></body>)");
	issues = stacked->audit_accessibility();
	CHECK(count_issues(issues, "gamepad-unreachable") >= 1);
	memdelete(stacked);
}

TEST_CASE("[HtmlUI][Accessibility] the colour vision filter is a rect over the page that exists only while it is on") {
	HtmlView *v = make_view("<body><button>Go</button></body>");
	CHECK(v->get_child_count(true) == 0);
	v->set_color_vision(HtmlView::COLOR_VISION_DEUTERANOPIA);
	REQUIRE(v->get_child_count(true) == 1);
	CHECK(v->get_child_count(false) == 0); // internal: scripts and the slots never see it
	Control *rect = Object::cast_to<Control>(v->get_child(0, true));
	REQUIRE(rect);
	CHECK(rect->get_mouse_filter() == Control::MOUSE_FILTER_IGNORE);
	Ref<ShaderMaterial> mat = rect->get_material();
	REQUIRE(mat.is_valid());
	const Basis sim = mat->get_shader_parameter("sim");
	CHECK(sim.get_column(0).x == doctest::Approx(0.367322f)); // Machado et al., deuteranopia
	v->set_color_vision(HtmlView::COLOR_VISION_TRITANOPIA);
	v->set_color_vision_correction(true);
	CHECK(v->get_child_count(true) == 1);
	CHECK(float(mat->get_shader_parameter("correct")) == 1.0f);
	CHECK(Basis(mat->get_shader_parameter("sim")).get_column(0).x == doctest::Approx(1.255528f));
	v->set_color_vision(HtmlView::COLOR_VISION_NONE);
	CHECK(v->get_child_count(true) == 0);
	memdelete(v);
}

TEST_CASE("[HtmlUI][Accessibility] the tree dump reads like a screen reader's view") {
	HtmlView *v = make_view("<title>Doc</title><body><h1>Hi</h1><button disabled>Go</button><input type='checkbox' checked aria-label='Opt'></body>");
	const String text = v->get_accessibility_tree_text();
	CHECK(text.contains("heading \"Hi\" [level=1]"));
	CHECK(text.contains("button \"Go\""));
	CHECK(text.contains("disabled"));
	CHECK(text.contains("checkbox \"Opt\""));
	CHECK(text.contains("checked"));
	Dictionary d = v->get_accessibility_tree();
	CHECK(d["role"] == "document");
	CHECK(d["name"] == "Doc");
	CHECK(Array(d["children"]).size() >= 3);
	memdelete(v);
}

// Task 635: a grid made of divs (a tree with columns on a bind:virtual list builds only the rows in view) says its real size, and each row its level,
// number and place among its siblings, with the aria attributes a table's own structure would give.
TEST_CASE("[HtmlUI][Accessibility] a treegrid of divs tells its size, and a row its level, number and place among its siblings") {
	HtmlView *v = make_view("<div role='treegrid' aria-label='T' aria-rowcount='101' aria-colcount='3'>"
							"<div role='row' aria-rowindex='1'><div role='columnheader' aria-colindex='1'>Name</div></div>"
							"<div role='row' aria-rowindex='42' aria-level='3' aria-posinset='7' aria-setsize='90' aria-expanded='true'><div role='gridcell' aria-colindex='2'>x</div></div>"
							"</div>");
	const String text = v->get_accessibility_tree_text();
	CHECK_MESSAGE(text.contains("treegrid \"T\" [101x3]"), text);
	CHECK_MESSAGE(text.contains("level=3"), text);
	CHECK_MESSAGE(text.contains("row=42"), text);
	CHECK_MESSAGE(text.contains("items=90, item=7"), text);
	CHECK_MESSAGE(text.contains("gridcell \"x\" [col=2]"), text);
	CHECK_MESSAGE(text.contains("expanded"), text);
	memdelete(v);
}

// What the tree says for each list marker, per list, joined with |. Chrome 159 (Accessibility.getFullAXTree, ListMarker nodes) gives
// "1. ", "• ", "★. ", "a. |b. " for these lists, and ignores speak-as.
static Vector<String> marker_names(HtmlView *p_view) {
	Vector<String> lists;
	const A11yTree &t = p_view->get_accessibility().get_tree(true);
	String current;
	int list = -2;
	for (const A11yNode &n : t.nodes) {
		if (!n.is_marker) {
			continue;
		}
		const int parent_list = n.parent >= 0 ? t.nodes[n.parent].parent : -1; // the item's parent: the list
		if (list != -2 && parent_list != list) {
			lists.push_back(current);
			current = String();
		}
		list = parent_list;
		current += (current.is_empty() ? "" : "|") + n.name;
	}
	if (list != -2) {
		lists.push_back(current);
	}
	return lists;
}

TEST_CASE("[HtmlUI][Accessibility] a list marker is a node named with its text, as Chrome's tree has it") {
	HtmlView *view = make_view("<ul><li id=a>plain</li><li>second</li></ul><ol><li id=b>plain</li><li>two</li></ol>"
							   "<ol style='list-style:none'><li>no marker</li></ol><ol style='list-style:lower-alpha'><li>x</li><li>y</li></ol>"
							   "<div style='display:list-item;list-style:square inside'>generic item</div>"
							   "<ul><li style='list-style-position:inside'>inside</li></ul>"
							   "<ul style='list-style:linear-gradient(red,blue)'><li>image</li></ul><ul style=\"list-style-type:'ab'\"><li>string</li></ul>");
	Vector<String> lists = marker_names(view);
	REQUIRE(lists.size() == 7);
	CHECK(lists[0] == String::utf8("\xE2\x80\xA2 |\xE2\x80\xA2 ")); // Chrome: "• "
	CHECK(lists[1] == "1. |2. ");
	CHECK(lists[2] == "a. |b. "); // (the list-style: none list has none)
	CHECK(lists[3] == String::utf8("\xE2\x96\xA0 ")); // the generic list-item: Chrome has the square with its space, inside too
	CHECK(lists[4] == String::utf8("\xE2\x80\xA2 "));
	CHECK(lists[5] == "  "); // an image marker: Chrome names it with two spaces
	CHECK(lists[6] == "ab"); // a string, as written
	// The marker is the first thing in its item, and is placed where it is drawn.
	const A11yTree &t = view->get_accessibility().get_tree(true);
	const int li = t.find(view->get_element_by_id("a")->get_node());
	REQUIRE(li >= 0);
	REQUIRE(t.nodes[li].children.size() >= 2);
	const A11yNode &marker = t.nodes[t.nodes[li].children[0]];
	CHECK(marker.is_marker);
	CHECK(marker.role == AccessibilityServerEnums::ROLE_LIST_MARKER); // AccessKit's ListMarker, not static text
	CHECK(marker.bounds.size.x > 0.0f);
	CHECK(marker.bounds.position.x < t.nodes[li].bounds.position.x + t.nodes[li].bounds.size.x);
	CHECK(t.nodes[t.nodes[li].children[1]].name == "plain");
	// A marker is sent to the server like any other node, and keeps its place when the item changes.
	RecordingSink sink;
	const int sent = sync_all(view, sink);
	CHECK(sent > 0);
	int marker_pushes = 0;
	for (const KeyValue<uint64_t, int> &kv : sink.roles) {
		if (kv.value == AccessibilityServerEnums::ROLE_LIST_MARKER) {
			marker_pushes++;
			CHECK(!sink.names[kv.key].is_empty()); // named with the marker's text, which the server reads for a marker
		}
	}
	CHECK(marker_pushes == 10); // 2 + 2 + 2 + 1 + 1 + 1 + 1 items with a marker (the none list has none)
	memdelete(view);
}

TEST_CASE("[HtmlUI][Accessibility] speak-as says how a marker is announced; auto leaves the text as it is") {
	HtmlView *view = make_view("<style>"
							   "@counter-style a-auto { system: numeric; symbols: '0' '1' '2' '3' '4' '5' '6' '7' '8' '9'; speak-as: auto }"
							   "@counter-style a-bullets { system: numeric; symbols: '0' '1' '2' '3' '4' '5' '6' '7' '8' '9'; speak-as: bullets }"
							   "@counter-style a-numbers { system: cyclic; symbols: '\\2605'; speak-as: numbers }"
							   "@counter-style a-words { system: numeric; symbols: '0' '1' '2' '3' '4' '5' '6' '7' '8' '9'; speak-as: words }"
							   "@counter-style a-spell { system: alphabetic; symbols: 'a' 'b' 'c'; speak-as: spell-out }"
							   "@counter-style a-ref { system: cyclic; symbols: '\\25C6'; speak-as: a-spell }"
							   "@counter-style a-ext { system: extends a-bullets }"
							   "@counter-style a-loop1 { system: cyclic; symbols: 'x'; speak-as: a-loop2 }"
							   "@counter-style a-loop2 { system: cyclic; symbols: 'y'; speak-as: a-loop1 }"
							   "@counter-style a-unknown { system: cyclic; symbols: 'z'; speak-as: nowhere }"
							   "</style>"
							   "<ol style='list-style:a-auto'><li>1</li></ol><ol style='list-style:a-bullets'><li>1</li></ol>"
							   "<ol style='list-style:a-numbers'><li>1</li><li>2</li><li>3</li></ol><ol style='list-style:a-words'><li>1</li></ol>"
							   "<ol style='list-style:a-spell'><li>1</li><li>2</li><li>3</li><li>4</li></ol><ol style='list-style:a-ref'><li>1</li><li>2</li></ol>"
							   "<ol style='list-style:a-ext'><li>1</li></ol><ol style='list-style:a-loop1'><li>1</li></ol><ol style='list-style:a-unknown'><li>1</li></ol>");
	Vector<String> lists = marker_names(view);
	REQUIRE(lists.size() == 9);
	CHECK(lists[0] == "1. "); // auto: the text, which is what Chrome gives for every style
	CHECK(lists[1] == "bullet");
	CHECK(lists[2] == "1. |2. |3. "); // numbers: the counter's value, not the star
	CHECK(lists[3] == "1. ");
	CHECK(lists[4] == "a. |b. |c. |a a. "); // spell-out: letter by letter (4 is "aa")
	CHECK(lists[5] == "a. |b. "); // another style's way of saying the value
	CHECK(lists[6] == "bullet"); // extends takes the descriptor with the rest
	CHECK(lists[7] == "x. "); // a loop of speak-as references counts as auto
	CHECK(lists[8] == "z. "); // so does a style that is not there
	memdelete(view);
}

} // namespace TestHtmlUIAccessibility
