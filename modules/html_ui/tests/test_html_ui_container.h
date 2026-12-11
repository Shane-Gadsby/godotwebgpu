/**************************************************************************/
/*  test_html_ui_container.h                                              */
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

#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Container queries (CSS Containment 3): container-type, container-name and the container shorthand, @container conditions
// (size features, range syntax, and, or, not, nesting), cq units, the containment container-type implies, and the style
// engine's side of the layout dependency: a container whose size did not change restyles nothing, one whose size changed
// restyles only its own subtree.

namespace TestHtmlUIContainer {

using namespace HtmlUI;

static CssTokenList toks(const String &p_text) {
	CssTokenList t;
	css_tokenize(p_text, t);
	while (!t.is_empty() && (t[t.size() - 1].type == CSS_TOKEN_EOF || t[t.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		t.remove_at(t.size() - 1);
	}
	return t;
}

// An @container prelude against a container of p_w x p_h (font size 20px, so 1em = 20px).
static bool q(const String &p_prelude, float p_w, float p_h, bool p_named = false) {
	ContainerQueryInput in;
	in.width = p_w;
	in.height = p_h;
	in.font_size = 20.0f;
	MediaEnvironment env;
	return css_container_query_matches(toks(p_prelude), p_named, in, env, 16.0f);
}

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_bounding_rect();
}

static String style_of(HtmlView *p_view, const String &p_id, const String &p_prop) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_computed_style(p_prop);
}

TEST_CASE("[HtmlUI][Container] container-type, container-name and the container shorthand") {
	HtmlView *view = make_view("<style>#a{container-type:size} #b{container-type:inline-size;container-name:card side} #c{container:wide / inline-size} #d{container:solo} #e{container-type:bogus;container-name:none} #f{container-name:and} #g{container:a b / size}</style>"
							   "<div id=a></div><div id=b></div><div id=c></div><div id=d></div><div id=e></div><div id=f></div><div id=g></div>");
	CHECK(style_of(view, "a", "container-type") == "size");
	CHECK(style_of(view, "a", "container-name") == "none");
	CHECK(style_of(view, "b", "container-type") == "inline-size");
	CHECK(style_of(view, "b", "container-name") == "card side");
	CHECK(style_of(view, "c", "container-type") == "inline-size");
	CHECK(style_of(view, "c", "container-name") == "wide");
	CHECK(style_of(view, "d", "container-type") == "normal");
	CHECK(style_of(view, "d", "container-name") == "solo");
	CHECK(style_of(view, "e", "container-type") == "normal"); // An invalid value is dropped.
	CHECK(style_of(view, "f", "container-name") == "none"); // `and` is not a valid name.
	CHECK(style_of(view, "g", "container-type") == "size");
	CHECK(style_of(view, "g", "container-name") == "a b");
	CHECK(style_of(view, "g", "container") == "a b / size");
	CHECK(style_of(view, "d", "container") == "solo");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] container conditions: features, ranges and logic") {
	CHECK(q("(min-width: 400px)", 400, 100));
	CHECK_FALSE(q("(min-width: 400px)", 399.5f, 100));
	CHECK(q("(max-width: 400px)", 400, 100));
	CHECK(q("(width >= 400px)", 400, 100));
	CHECK_FALSE(q("(width > 400px)", 400, 100));
	CHECK(q("(400px <= width < 800px)", 400, 100));
	CHECK(q("(400px <= width < 800px)", 799, 100));
	CHECK_FALSE(q("(400px <= width < 800px)", 800, 100));
	CHECK_FALSE(q("(400px < width < 800px)", 400, 100));
	CHECK(q("(800px > width)", 799, 100));
	CHECK(q("(width: 400px)", 400, 100));
	CHECK(q("(inline-size = 400px)", 400, 100));
	CHECK(q("(height < 120px) and (width > 10px)", 400, 100));
	CHECK(q("(min-height: 200px) or (min-width: 300px)", 400, 100));
	CHECK_FALSE(q("(min-height: 200px) or (min-width: 500px)", 400, 100));
	CHECK(q("not (min-width: 500px)", 400, 100));
	CHECK_FALSE(q("not (min-width: 300px)", 400, 100));
	CHECK(q("(width > 100px) and (not (height > 200px))", 400, 100));
	CHECK(q("((width > 100px) and (height > 50px)) or (width < 10px)", 400, 100));
	CHECK(q("(block-size > 90px)", 400, 100));
	CHECK(q("(width > 20em)", 401, 100)); // em is the container's font size: 20px.
	CHECK_FALSE(q("(width > 20em)", 399, 100));
	CHECK(q("(aspect-ratio > 3)", 400, 100));
	CHECK(q("(aspect-ratio = 4 / 1)", 400, 100));
	CHECK_FALSE(q("(aspect-ratio < 1)", 400, 100));
	CHECK(q("(orientation: landscape)", 400, 100));
	CHECK(q("(orientation: portrait)", 100, 400));
	CHECK(q("(orientation: portrait)", 100, 100)); // Square counts as portrait, as in media queries.
	CHECK(q("(width)", 400, 100));
	CHECK_FALSE(q("(width)", 0, 100));
	// A name in front is not part of the condition.
	CHECK(q("card (min-width: 400px)", 400, 100, true));
	// Anything that is not a size feature is unknown, and an unknown condition never matches, `not` included.
	CHECK_FALSE(q("(color)", 400, 100));
	CHECK_FALSE(q("(hover: hover)", 400, 100));
	CHECK_FALSE(q("not (hover: hover)", 400, 100));
	CHECK_FALSE(q("style(--x: 1)", 400, 100));
	CHECK_FALSE(q("(min-width: 100px) and (min-width: 100px) or (width > 1px)", 400, 100)); // and and or need parentheses.
	CHECK_FALSE(q("(width >= )", 400, 100));
	CHECK_FALSE(q("", 400, 100));
}

TEST_CASE("[HtmlUI][Container] the axes a condition reads decide which containers can answer it") {
	CHECK(css_container_query_axes(toks("(min-width: 1px)"), false) == CONTAINER_AXIS_INLINE);
	CHECK(css_container_query_axes(toks("(400px <= inline-size < 800px)"), false) == CONTAINER_AXIS_INLINE);
	CHECK(css_container_query_axes(toks("(height > 1px)"), false) == CONTAINER_AXIS_BLOCK);
	CHECK(css_container_query_axes(toks("(width > 1px) and (max-block-size: 5px)"), false) == (CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK));
	CHECK(css_container_query_axes(toks("(aspect-ratio > 1)"), false) == (CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK));
	CHECK(css_container_query_axes(toks("(orientation: portrait)"), false) == (CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK));
	CHECK(css_container_query_axes(toks("style(--width: 1)"), false) == 0);
	CHECK(css_container_query_axes(toks("width (min-width: 1px)"), true) == CONTAINER_AXIS_INLINE); // `width` here is a name.
}

TEST_CASE("[HtmlUI][Container] a card switches from column to row at a container width") {
	HtmlView *view = make_view(
			"<style>.wrap{container-type:inline-size} .card{display:flex;flex-direction:column} .pic{width:50px;height:40px} .body{height:30px;flex:1}"
			"@container (min-width: 400px){.card{flex-direction:row}}"
			"#w1{width:300px} #w2{width:500px}</style>"
			"<div class=wrap id=w1><div class=card id=c1><div class=pic id=p1></div><div class=body id=b1></div></div></div>"
			"<div class=wrap id=w2><div class=card id=c2><div class=pic id=p2></div><div class=body id=b2></div></div></div>");
	// Narrow: a column, the body under the picture and as wide as the container.
	CHECK(rect_of(view, "b1").position.x == rect_of(view, "p1").position.x);
	CHECK(rect_of(view, "b1").position.y > rect_of(view, "p1").position.y);
	CHECK(rect_of(view, "b1").size.x == 300.0f);
	// Wide: a row, the body beside the picture and taking the rest.
	CHECK(rect_of(view, "b2").position.y == rect_of(view, "p2").position.y);
	CHECK(rect_of(view, "b2").position.x == rect_of(view, "p2").position.x + 50.0f);
	CHECK(rect_of(view, "b2").size.x == 450.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] named containers and nested queries") {
	HtmlView *view = make_view(
			"<style>.o{container:outer / inline-size;width:600px} .i{container-name:inner;container-type:inline-size;width:300px}"
			".x{height:10px}"
			"@container outer (min-width: 500px){.x{height:30px}}"
			"@container inner (min-width: 500px){.x{width:200px}}"
			"@container (min-width: 500px){.x{margin-top:7px}}"
			"@container (min-width: 250px){@container (max-width: 350px){.x{margin-left:9px}}}</style>"
			"<div class=o><div class=x id=x1></div><div class=i><div class=x id=x2></div></div></div>");
	// x1 sees only the outer container (600 wide); x2's nearest container is the inner one (300 wide) and the outer one by name.
	CHECK(rect_of(view, "x1").size.y == 30.0f);
	CHECK(rect_of(view, "x2").size.y == 30.0f);
	CHECK(style_of(view, "x1", "margin-left") == "0px"); // 600 is outside max-width: 350px
	CHECK(style_of(view, "x2", "margin-left") == "9px"); // the inner container is 300 wide: both nested conditions hold
	CHECK(style_of(view, "x1", "margin-top") == "7px"); // unnamed: the nearest container, the outer one at 600px
	CHECK(style_of(view, "x2", "margin-top") == "0px"); // unnamed: the nearest container, the inner one at 300px
	CHECK(style_of(view, "x2", "width") != "200px"); // the inner container is not 500px wide
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] a query reads the nearest container that contains the axes it needs") {
	// An inline-size container cannot answer a height query, so it is skipped for the size container around it.
	HtmlView *view = make_view(
			"<style>.s{container-type:size;width:400px;height:200px} .i{container-type:inline-size;width:100px} .x{height:5px}"
			"@container (height > 150px){.x{height:25px}} @container (width < 150px){.x{width:40px}}</style>"
			"<div class=s><div class=i><div class=x id=x></div></div></div>");
	CHECK(rect_of(view, "x").size.y == 25.0f); // height: the outer size container
	CHECK(rect_of(view, "x").size.x == 40.0f); // width: the nearest container, the inner one at 100px
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] a pseudo-element queries its own originating element") {
	HtmlView *view = make_view(
			"<style>.c{container-type:inline-size;width:300px} .c::before{content:'';display:block;height:4px}"
			"@container (min-width: 200px){.c::before{height:12px}}</style><div class=c id=c></div>");
	// The container's own ::before reads the container itself.
	CHECK(rect_of(view, "c").size.y == 12.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] container query units") {
	HtmlView *view = make_view(
			"<style>.s{container-type:size;width:400px;height:200px;padding:10px;margin-bottom:5px}"
			".a{width:50cqw;height:10cqh} .b{width:25cqi;height:5cqb} .c{width:10cqmin;height:10cqmax}"
			".d{width:calc(100cqw - 40px);height:2px;margin-left:clamp(10px, 5cqw, 30px)}"
			".i{container-type:inline-size;width:500px} .f{width:10cqw;height:10cqh}"
			"#n{width:10cqw;height:10cqh}</style>"
			"<div class=s><div class=a id=a></div><div class=b id=b></div><div class=c id=c></div><div class=d id=d></div></div>"
			"<div class=i><div class=f id=f></div></div><div id=n></div>");
	// The container's content box is 400 x 200 (box-sizing: content-box): 1cqw = 4px, 1cqh = 2px.
	CHECK(rect_of(view, "a").size == Size2(200, 20));
	CHECK(rect_of(view, "b").size == Size2(100, 10));
	CHECK(rect_of(view, "c").size == Size2(20, 40)); // cqmin = 2px per unit, cqmax = 4px per unit
	CHECK(rect_of(view, "d").size.x == 360.0f);
	CHECK(style_of(view, "d", "margin-left") == "20px");
	// An inline-size container has no block axis: cqh falls back to the small viewport (600px tall: 1svh = 6px).
	CHECK(rect_of(view, "f").size == Size2(50, 60));
	// No container at all: the small viewport, 800 x 600.
	CHECK(rect_of(view, "n").size == Size2(80, 60));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] container-type implies containment") {
	// Inline-size containment: the content does not widen the container's intrinsic inline size.
	HtmlView *view = make_view(
			"<style>.row{display:flex;width:700px} .ic{container-type:inline-size;padding:0 5px} .wide{width:300px;height:20px}"
			".col{display:inline-block;container-type:size;padding:3px} .col .wide{height:90px}"
			".fl{float:left;container-type:inline-size} .abs{position:absolute;right:0;bottom:0;width:50px;height:20px}"
			".rel{position:relative;width:300px;height:200px}</style>"
			"<div class=row><div class=ic id=a><div class=wide></div></div><div id=b><div class=wide></div></div></div>"
			"<div class=col id=c><div class=wide></div></div>"
			"<div class='rel' id=rel><div class=ic id=p style='width:100px;height:60px'><div class=abs id=ab></div></div></div>"
			"<div class=ic id=g><div style='float:left;width:30px;height:40px'></div></div>"
			"<div class=fl id=f><div class=wide></div></div>");
	CHECK(rect_of(view, "a").size.x == 10.0f); // padding only; the 300px child overflows
	CHECK(rect_of(view, "b").size.x == 300.0f);
	CHECK(rect_of(view, "c").size == Size2(6, 6)); // size containment: no content size in either axis
	CHECK(rect_of(view, "f").size.x == 0.0f); // a float shrinks to its (empty) intrinsic width
	// Chrome gives container-type no layout containment: the positioned ancestor beyond the container is still the containing
	// block of an absolutely positioned descendant.
	const Rect2 rel = rect_of(view, "rel"), ab = rect_of(view, "ab");
	CHECK(ab.position.x + ab.size.x == rel.position.x + rel.size.x);
	CHECK(ab.position.y + ab.size.y == rel.position.y + rel.size.y);
	// It does make an independent formatting context: the container holds its float.
	CHECK(rect_of(view, "g").size.y == 40.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] a container on a non-atomic inline or a table part contains nothing") {
	HtmlView *view = make_view("<style>.c{container-type:inline-size;padding:0 5px}</style><span class=c id=s>abc</span><div style='display:table'><div style='display:table-row'><div class=c id=t style='display:table-cell'>abc</div></div></div>");
	CHECK(view->get_style_engine().get_query_containers().is_empty());
	memdelete(view);
}

// A class toggled on the wrapper of one of two containers changes that container's width.
static const char *TWO_CARDS =
		"<style>.wrap{container-type:inline-size;width:300px} .wrap.wide{width:500px} .wrap.mid{width:350px} .wrap.tall{height:80px}"
		".card{display:flex;flex-direction:column} .row{height:10px} .col{width:20px;height:20px}"
		"@container (min-width: 400px){.card{flex-direction:row}}</style>"
		"<div class=wrap id=w1><div class=card><div class=col></div><div class=col></div><div class=row></div></div></div>"
		"<div class=wrap id=w2><div class=card><div class=col></div><div class=col></div><div class=row></div></div></div>";

TEST_CASE("[HtmlUI][Container] a size change that flips a condition restyles only that container's subtree") {
	HtmlView *view = make_view(TWO_CARDS);
	StyleEngine &engine = view->get_style_engine();
	Ref<HtmlElement> w1 = view->get_element_by_id("w1");
	const uint64_t c0 = engine.get_restyled_element_count();

	// 300px -> 500px flips (min-width: 400px). The class change restyles the wrapper and, since its width changed, its
	// first child (2); the flip then restyles the wrapper's 4 descendants (the card, two columns and the row). The other
	// wrapper and its 4 descendants are not touched: 6 in all.
	w1->add_class("wide");
	view->update_now();
	CHECK(engine.get_restyled_element_count() - c0 == 2 + 4);
	CHECK(rect_of(view, "w1").size.x == 500.0f);
	// The first card is a row now, the second still a column.
	Ref<HtmlElement> card1 = w1->get_first_child();
	CHECK(card1->get_computed_style("flex-direction") == "row");
	CHECK(view->get_element_by_id("w2")->get_first_child()->get_computed_style("flex-direction") == "column");

	// 500px -> 350px flips back.
	const uint64_t c1 = engine.get_restyled_element_count();
	w1->remove_class("wide");
	w1->add_class("mid");
	view->update_now();
	CHECK(engine.get_restyled_element_count() - c1 == 2 + 4);
	CHECK(card1->get_computed_style("flex-direction") == "column");

	// 350px -> 300px: the size changed but no condition changed its answer: the wrapper and its first child restyle (as
	// for any class change that alters its width), not the rest of the subtree.
	const uint64_t c2 = engine.get_restyled_element_count();
	w1->remove_class("mid");
	view->update_now();
	CHECK(engine.get_restyled_element_count() - c2 == 2);
	CHECK(rect_of(view, "w1").size.x == 300.0f);

	// A change that leaves the size alone: the wrapper restyles, the subtree does not.
	const uint64_t c3 = engine.get_restyled_element_count();
	w1->add_class("other");
	view->update_now();
	CHECK(engine.get_restyled_element_count() - c3 == 1);

	// Height is not queried by this condition and the container is inline-size only: a taller wrapper restyles no more
	// than any class change that alters its height does.
	const uint64_t c4 = engine.get_restyled_element_count();
	w1->add_class("tall");
	view->update_now();
	CHECK(engine.get_restyled_element_count() - c4 == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] a container query unit restyles the subtree on every size change") {
	HtmlView *view = make_view(
			"<style>.wrap{container-type:inline-size;width:300px} .wrap.wide{width:350px} .k{width:10cqw;height:10px}</style>"
			"<div class=wrap id=w1><div class=k id=k1></div><div><div class=k id=k2></div></div></div>"
			"<div class=wrap id=w2><div class=k id=k3></div></div>");
	StyleEngine &engine = view->get_style_engine();
	CHECK(rect_of(view, "k1").size.x == 30.0f);
	CHECK(rect_of(view, "k2").size.x == 30.0f);
	CHECK(rect_of(view, "k3").size.x == 30.0f);
	const uint64_t c0 = engine.get_restyled_element_count();
	view->get_element_by_id("w1")->add_class("wide");
	view->update_now();
	CHECK(rect_of(view, "k1").size.x == 35.0f);
	CHECK(rect_of(view, "k2").size.x == 35.0f);
	CHECK(rect_of(view, "k3").size.x == 30.0f); // the other container did not change
	// w1 and its first two children (a class change that alters its width), then all three descendants (.k, the div, the
	// inner .k) because a cq unit is in use. The other wrapper is not touched.
	CHECK(engine.get_restyled_element_count() - c0 == 3 + 3);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] nested containers settle: an outer size change reaches the inner queries") {
	// The outer container's width decides the inner container's width through a query, and the inner one's query reads it.
	HtmlView *view = make_view(
			"<style>.o{container-type:inline-size;width:300px} .o.wide{width:600px}"
			".i{container-type:inline-size;width:100px}"
			"@container (min-width: 500px){.i{width:50%}}"
			".x{height:10px} @container (min-width: 250px){.x{height:30px}}</style>"
			"<div class=o id=o><div class=i id=i><div class=x id=x></div></div></div>");
	CHECK(rect_of(view, "i").size.x == 100.0f);
	CHECK(rect_of(view, "x").size.y == 10.0f);
	view->get_element_by_id("o")->add_class("wide");
	view->update_now();
	CHECK(rect_of(view, "i").size.x == 300.0f); // 50% of 600
	CHECK(rect_of(view, "x").size.y == 30.0f); // the inner container is 300 wide now, so its query holds
	view->get_element_by_id("o")->remove_class("wide");
	view->update_now();
	CHECK(rect_of(view, "i").size.x == 100.0f);
	CHECK(rect_of(view, "x").size.y == 10.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] the first size of a container starts no transitions") {
	HtmlView *view = make_view(
			"<style>.c{container-type:inline-size;width:300px} .c.wide{width:500px}"
			".t{height:10px;transition:height 10s linear} @container (min-width: 200px){.t{height:30px}} @container (min-width: 400px){.t{height:50px}}</style>"
			"<div class=c id=c><div class=t id=t></div></div>");
	// 300px wide at the first layout: the style the query gives is on show at once, not a transition from 10px.
	CHECK(style_of(view, "t", "height") == "30px");
	// A later change is a style change like any other: it transitions (10s linear: still near 30px right after).
	view->get_element_by_id("c")->add_class("wide");
	view->update_now();
	CHECK(style_of(view, "t", "height") == "30px");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Container] incrementally updated queries equal a fresh load") {
	const String sheet = "<style>.c{container-type:inline-size;width:300px} .c.wide{width:500px} .card{display:flex;flex-direction:column;gap:4px}"
						 ".p{width:40px;height:20px} .b{height:15px;flex:1} .u{width:20cqw;height:10px}"
						 "@container (min-width: 400px){.card{flex-direction:row;gap:12px} .p{height:30px}}"
						 "@container (min-width: 450px) and (max-width: 550px){.b{height:25px}}</style>";
	const String body_fmt = "<div class='%s' id=c><div class=card><div class=p></div><div class=b></div><div class=u></div></div></div><div class='c' id=d><div class=card><div class=p></div></div></div>";
	HtmlView *view = make_view(sheet + vformat(body_fmt, "c"));
	Ref<HtmlElement> c = view->get_element_by_id("c");
	for (int i = 0; i < 3; i++) {
		c->add_class("wide");
		view->update_now();
		c->remove_class("wide");
		view->update_now();
	}
	c->add_class("wide");
	view->update_now();
	HtmlView *fresh = make_view(sheet + vformat(body_fmt, "c wide"));
	CHECK_MESSAGE(view->dump_layout().hash() == fresh->dump_layout().hash(), "the incrementally updated view dumps another layout than a fresh one");
	memdelete(view);
	memdelete(fresh);
}

TEST_CASE("[HtmlUI][Container] a container removed or its type removed stops answering queries") {
	HtmlView *view = make_view(
			"<style>.c{container-type:inline-size;width:300px} .c.plain{container-type:normal} .x{height:10px}"
			"@container (min-width: 200px){.x{height:30px}}</style><div class=c id=c><div class=x id=x></div></div>");
	CHECK(rect_of(view, "x").size.y == 30.0f);
	view->get_element_by_id("c")->add_class("plain");
	view->update_now();
	CHECK(rect_of(view, "x").size.y == 10.0f); // no query container above it any more
	view->get_element_by_id("c")->remove_class("plain");
	view->update_now();
	CHECK(rect_of(view, "x").size.y == 30.0f);
	memdelete(view);
}

} // namespace TestHtmlUIContainer
