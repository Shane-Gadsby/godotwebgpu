/**************************************************************************/
/*  test_html_ui_sibling_index.h                                          */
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

// sibling-index() and sibling-count() (CSS Values 5, section 8.2; task 639): the place of an element among the elements of its parent,
// read where a property uses it, kept up as the list changes, and shared only between elements that read the same numbers.

namespace TestHtmlUISiblingIndex {

using namespace HtmlUI;
using TestHtmlUIStyleSharing::Rig;

static String prop(Rig &p_rig, const String &p_id, const String &p_property) {
	return p_rig.engine.get_computed_value_text(p_rig.dom, p_rig.result, p_rig.dom.get_element_by_id(StringName(p_id)), StringName(p_property));
}

// Comments and text between the items do not count, and an item inside another list counts in its own.
static const char *LIST = "<ul id='u'>text<li id='a'>a</li><!--c--> text <li id='b'>b<span id='bs'></span></li><li id='c'>c</li><b id='d'>d</b></ul>";

TEST_CASE("[HtmlUI][SiblingIndex] a property that reads sibling-index() and sibling-count() has the place of its element") {
	for (bool sharing : { true, false }) {
		Rig rig(LIST, "li, b { width: calc(sibling-index() * 10px); height: calc(sibling-count() * 1px); z-index: sibling-index(); margin-top: calc(sibling-index() * 1px) }", sharing);
		rig.update(true);
		CHECK(prop(rig, "a", "width") == "10px");
		CHECK(prop(rig, "b", "width") == "20px");
		CHECK(prop(rig, "c", "width") == "30px");
		CHECK(prop(rig, "d", "width") == "40px");
		CHECK(prop(rig, "a", "height") == "4px");
		CHECK(prop(rig, "d", "height") == "4px");
		CHECK(prop(rig, "c", "z-index") == "3");
		CHECK(prop(rig, "c", "margin-top") == "3px");
		// the span is the only child of its parent
		CHECK(prop(rig, "bs", "width") == "auto");
	}
}

TEST_CASE("[HtmlUI][SiblingIndex] the same rule gives each element its own value whether styles are shared or not") {
	const String css = "li { width: calc(sibling-index() * 10px); transition-delay: calc(sibling-index() * 50ms); animation-name: x; animation-delay: calc(sibling-count() * 1s) }";
	Rig on("<ul id='u'><li id='a'>a</li><li id='b'>b</li><li id='c'>c</li><li id='d'>d</li></ul>", css, true);
	Rig off("<ul id='u'><li id='a'>a</li><li id='b'>b</li><li id='c'>c</li><li id='d'>d</li></ul>", css, false);
	on.update(true);
	off.update(true);
	CHECK(TestHtmlUIStyleSharing::compare_rigs(on, off) == "");
	CHECK(prop(on, "a", "width") == "10px");
	CHECK(prop(on, "d", "width") == "40px");
	CHECK(prop(on, "b", "transition-delay") == "0.1s");
	CHECK(prop(on, "d", "animation-delay") == "4s");
}

TEST_CASE("[HtmlUI][SiblingIndex] a custom property keeps sibling-index() as written and the element that reads it counts") {
	for (bool sharing : { true, false }) {
		Rig rig("<ul id='u' style='--i: sibling-index()'><li id='a'><b id='x'></b>a</li><li id='b'><b id='y'></b>b</li></ul>",
				"b { display: block; height: 1px; width: calc(var(--i) * 7px) } li { --n: sibling-index(); height: calc(var(--n) * 5px) }", sharing);
		rig.update(true);
		// Chrome: the ul's own index is 1 (its parent is the body); a child that reads --i gets the child's index, which is 1 in each li
		CHECK(prop(rig, "x", "width") == "7px");
		CHECK(prop(rig, "y", "width") == "7px");
		// --n is read in the li that declares it: the li's own height (a custom property is not worked out where it is declared)
		CHECK(prop(rig, "a", "height") == "5px");
		CHECK(prop(rig, "b", "height") == "10px");
	}
}

TEST_CASE("[HtmlUI][SiblingIndex] a value that cannot be an integer or a length with sibling-index() is dropped, the one before it stays") {
	Rig rig(LIST, "li { width: 50px; width: sibling-index(); height: calc(sibling-index(3) * 1px); color: rgb(sibling-index() 0 0) }", true);
	rig.update(true);
	CHECK(prop(rig, "b", "width") == "50px");
	CHECK(prop(rig, "b", "height") == "auto");
}

TEST_CASE("[HtmlUI][SiblingIndex] pseudo-elements count as the element they belong to; a shorthand is worked out for each element") {
	for (bool sharing : { true, false }) {
		Rig rig("<ul><li id='a'>a</li><li id='b'>b</li></ul>", "li::before { content: 'x'; display: block; width: calc(sibling-index() * 3px) } li { margin: calc(sibling-index() * 2px) 0 0 calc(sibling-count() * 1px) }", sharing);
		rig.update(true);
		for (const String &id : { String("a"), String("b") }) {
			const NodeId n = rig.dom.get_element_by_id(StringName(id));
			ComputedStyle before;
			REQUIRE(rig.engine.compute_on_demand(rig.dom, rig.result, n, before, PSEUDO_ELEMENT_BEFORE));
			CHECK(before.width.px == (id == "a" ? 3.0f : 6.0f));
		}
		CHECK(prop(rig, "a", "margin-top") == "2px");
		CHECK(prop(rig, "b", "margin-top") == "4px");
		CHECK(prop(rig, "b", "margin-left") == "2px");
	}
}

TEST_CASE("[HtmlUI][SiblingIndex] putting an item in or taking one out restyles the items that count it, and only them") {
	for (bool sharing : { true, false }) {
		Rig rig("<ul id='u'><li id='a'>a</li><li id='b'>b</li><li id='c'>c</li></ul><p id='p'>x</p>", "li { width: calc(sibling-index() * 10px); height: calc(sibling-count() * 1px) } p { width: 5px }", sharing);
		rig.update(true);
		CHECK(prop(rig, "c", "width") == "30px");
		CHECK(prop(rig, "a", "height") == "3px");
		const NodeId u = rig.dom.get_element_by_id("u");
		const NodeId n = rig.dom.create_element("li");
		rig.dom.set_attribute(n, "id", "n");
		rig.dom.insert_before(u, n, rig.dom.get_element_by_id("b"));
		rig.update();
		CHECK(prop(rig, "a", "width") == "10px");
		CHECK(prop(rig, "n", "width") == "20px");
		CHECK(prop(rig, "b", "width") == "30px");
		CHECK(prop(rig, "c", "width") == "40px");
		CHECK(prop(rig, "a", "height") == "4px"); // the one before it counts the list too
		CHECK(prop(rig, "c", "height") == "4px");
		rig.dom.remove_child(rig.dom.get_element_by_id("a"));
		rig.update();
		CHECK(prop(rig, "n", "width") == "10px");
		CHECK(prop(rig, "c", "width") == "30px");
		CHECK(prop(rig, "c", "height") == "3px");
		// an element that is moved to the end takes the place it has there
		rig.dom.insert_before(u, rig.dom.get_element_by_id("n"), INVALID_NODE);
		rig.update();
		CHECK(prop(rig, "n", "width") == "30px");
		CHECK(prop(rig, "b", "width") == "10px");
		// a text node does not count
		rig.dom.insert_before(u, rig.dom.create_text("text"), rig.dom.get_element_by_id("c"));
		rig.update();
		CHECK(prop(rig, "c", "width") == "20px");
	}
}

TEST_CASE("[HtmlUI][SiblingIndex] a rule that reads only the place, or only the count, is restyled by the change it reads") {
	for (bool sharing : { true, false }) {
		const char *html = "<ul id='u'><li id='a'>a</li><li id='b'>b</li><li id='c'>c</li></ul>";
		Rig place(html, "li { width: calc(sibling-index() * 10px) }", sharing);
		place.update(true);
		Rig count(html, "li { width: calc(sibling-count() * 10px) }", sharing);
		count.update(true);
		for (Rig *rig : { &place, &count }) {
			const NodeId n = rig->dom.create_element("li");
			rig->dom.set_attribute(n, "id", "n");
			rig->dom.insert_before(rig->dom.get_element_by_id("u"), n, rig->dom.get_element_by_id("b"));
			rig->update();
		}
		CHECK(prop(place, "a", "width") == "10px");
		CHECK(prop(place, "b", "width") == "30px"); // after the new one: the place moved
		CHECK(prop(place, "c", "width") == "40px");
		CHECK(prop(count, "a", "width") == "40px"); // before it: the count moved
		CHECK(prop(count, "c", "width") == "40px");
	}
}

static String cells_of(int p_count, int p_lists) {
	String h;
	for (int l = 0; l < p_lists; l++) {
		h += "<div class='g'>";
		for (int i = 0; i < p_count; i++) {
			h += "<i class='c'></i>";
		}
		h += "</div>";
	}
	return h;
}

TEST_CASE("[HtmlUI][SiblingIndex] elements share a style when the numbers they read are the same, and not otherwise") {
	// sibling-count() alone is one number for every item of a list: 200 items, one style (and the same for the other lists of that size).
	{
		Rig on(cells_of(200, 2), ".c { width: calc(100px / sibling-count()); height: 4px }", true);
		Rig off(cells_of(200, 2), ".c { width: calc(100px / sibling-count()); height: 4px }", false);
		on.update(true);
		off.update(true);
		CHECK(TestHtmlUIStyleSharing::compare_rigs(on, off) == "");
		const StyleEngine::StyleCounts counts = on.engine.count_styles(on.dom, on.result);
		CHECK(counts.unique_styles < 20);
	}
	// sibling-index(): a style for each place in the list, shared with the item at that place in an alike list.
	{
		Rig on(cells_of(40, 5), ".c { width: calc(sibling-index() * 1px); height: 4px }", true);
		Rig off(cells_of(40, 5), ".c { width: calc(sibling-index() * 1px); height: 4px }", false);
		on.update(true);
		off.update(true);
		CHECK(TestHtmlUIStyleSharing::compare_rigs(on, off) == "");
		const StyleEngine::StyleCounts counts = on.engine.count_styles(on.dom, on.result);
		CHECK(counts.unique_styles >= 40);
		CHECK(counts.unique_styles < 60); // (200 items, 40 places)
	}
	// Two lists that differ in length do not share the places that read the count.
	{
		Rig on("<div><i id='a1' class='c'></i><i id='a2' class='c'></i></div><div><i id='b1' class='c'></i><i id='b2' class='c'></i><i id='b3' class='c'></i></div>",
				".c { display: block; width: calc(sibling-count() * 10px) }", true);
		on.update(true);
		CHECK(prop(on, "a1", "width") == "20px");
		CHECK(prop(on, "a2", "width") == "20px");
		CHECK(prop(on, "b1", "width") == "30px");
		CHECK(prop(on, "b3", "width") == "30px");
	}
}

} // namespace TestHtmlUISiblingIndex
