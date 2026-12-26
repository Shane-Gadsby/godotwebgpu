/**************************************************************************/
/*  test_html_ui_css_frameworks.h                                         */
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

#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 660: what the CSS of frameworks that run unmodified (Tailwind 4, Open Props, Pico, daisyUI; modules/html_ui/tests/parity/fixtures/frameworks)
// asks of the engine, and what it used to drop. Each case is one thing those style sheets write, in a page of its own.

namespace TestHtmlUICssFrameworks {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html, "res://frameworks.html");
	view->update_now();
	return view;
}

static String style_of(HtmlView *p_view, const String &p_id, const String &p_property) {
	Ref<HtmlElement> el = p_view->get_element_by_id(p_id);
	return el.is_valid() ? el->get_computed_style(p_property) : String("<no element>");
}

static int count_kind(HtmlView *p_view, const String &p_kind) {
	int n = 0;
	const Array found = p_view->get_css_warnings();
	for (int i = 0; i < found.size(); i++) {
		n += String(Dictionary(found[i])["kind"]) == p_kind ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Frameworks] :host in a page is a valid selector that matches nothing, so `:root, :host` still sets the theme") {
	// Tailwind 4 writes `:root, :host { --font-sans: ... }` and `html, :host { line-height: 1.5 }`, Pico `:root:not([data-theme]), :host(:not([data-theme]))`.
	// A list holding an invalid selector is dropped whole, so the whole theme of the framework went with it.
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>:root, :host { --c: rgb(1, 2, 3); } html, :host { line-height: 2; } :host { color: rgb(255, 0, 0); } :host(.a) { color: rgb(255, 0, 0); } .a:host { color: rgb(255, 0, 0); } "
						   ":root:not([data-theme]), :host(:not([data-theme])) { --d: rgb(4, 5, 6); } p:not(:host) { background-color: rgb(7, 8, 9); } p { color: var(--c); border-color: var(--d); }</style><p id=p class=a>x</p>",
			"res://frameworks.html");
	view->update_now();
	CHECK_EQ(count_kind(view, "invalid_selector"), 0);
	CHECK_EQ(style_of(view, "p", "color"), "rgb(1, 2, 3)"); // `:root` of the first list applied, and no `:host` rule matched the paragraph
	CHECK_EQ(style_of(view, "p", "border-top-color"), "rgb(4, 5, 6)");
	CHECK_EQ(style_of(view, "p", "background-color"), "rgb(7, 8, 9)");
	CHECK_EQ(style_of(view, "p", "line-height"), "32px"); // `html, :host { line-height: 2 }` reached the root
	memdelete(view);
}

TEST_CASE("[HtmlUI][Frameworks] the argument of :is(), :not() and :where() in a nested rule is not made relative to the parent rule") {
	// daisyUI writes `.btn { &:not(.btn-disabled) { ... } }` and `> :is(ul, menu)`. The argument got an implicit `&` prefix, so `&:not(.dis)` read as
	// `&:not(& .dis)` (true of an element that is itself .dis) and `> :is(span)` was refused as a selector.
	HtmlView *view = make_view("<style>.a { &:not(.dis) { color: rgb(255, 0, 0); } } .c { > :is(span, em) { color: rgb(0, 0, 255); } :where(.deep) { margin-top: 3px; } } .b { :is(.x) { background-color: rgb(1, 2, 3); } } "
							   ".e { &:not(&.f) { opacity: 0.5; } }</style>"
							   "<div id=d1 class='a dis'>x</div><div id=d2 class=a>y</div>"
							   "<div class=c><span id=sp>q</span><b id=bb>r</b><p><i class=deep id=dp>z</i></p></div><div class=b><p class=x id=px>z</p></div>"
							   "<div id=e1 class=e>e</div><div id=e2 class='e f'>f</div>");
	CHECK_EQ(count_kind(view, "invalid_selector"), 0);
	CHECK_NE(style_of(view, "d1", "color"), "rgb(255, 0, 0)");
	CHECK_EQ(style_of(view, "d2", "color"), "rgb(255, 0, 0)");
	CHECK_EQ(style_of(view, "sp", "color"), "rgb(0, 0, 255)");
	CHECK_NE(style_of(view, "bb", "color"), "rgb(0, 0, 255)");
	CHECK_EQ(style_of(view, "dp", "margin-top"), "3px");
	CHECK_EQ(style_of(view, "px", "background-color"), "rgb(1, 2, 3)");
	CHECK_EQ(style_of(view, "e1", "opacity"), "0.5");
	CHECK_EQ(style_of(view, "e2", "opacity"), "1");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Frameworks] vendor aliases work and hints with nothing to change here are not reported") {
	HtmlView *view = make_view("<style>html { -webkit-font-smoothing: antialiased; -moz-osx-font-smoothing: grayscale; -webkit-text-size-adjust: 100%; text-size-adjust: none; "
							   "-webkit-tap-highlight-color: transparent; -webkit-touch-callout: none; print-color-adjust: exact; -webkit-print-color-adjust: exact; text-rendering: optimizeLegibility; } "
							   "a { -webkit-text-decoration: underline; } span { -webkit-background-clip: text; } i { -webkit-hyphens: auto; } b { colour: red; }</style>"
							   "<a id=a>a</a><span id=sp>s</span><i id=i>i</i><b id=b>b</b>");
	CHECK_EQ(count_kind(view, "unknown_property"), 1); // `colour` only
	CHECK_EQ(style_of(view, "a", "text-decoration-line"), "underline");
	CHECK_EQ(style_of(view, "sp", "background-clip"), "text");
	CHECK_EQ(style_of(view, "i", "hyphens"), "auto");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Frameworks] selectors of Chrome's own parts and :autofill are valid and match nothing") {
	// Tailwind's preflight lists `::-webkit-datetime-edit-meridiem-field` and the like in one rule, and writes `autofill:` variants: one part this engine
	// does not name dropped the whole list.
	HtmlView *view = make_view("<style>[type=search]::-webkit-search-decoration { appearance: none; } ::-webkit-date-and-time-value { min-height: 1lh; } "
							   "::-webkit-datetime-edit, ::-webkit-datetime-edit-year-field, ::-webkit-datetime-edit-millisecond-field, ::-webkit-datetime-edit-meridiem-field { padding-block: 0; } "
							   ".a:autofill { color: rgb(255, 0, 0); } .a:-webkit-autofill { color: rgb(255, 0, 0); } .a:not(:autofill) { background-color: rgb(1, 2, 3); }</style><p id=p class=a>x</p>");
	CHECK_EQ(count_kind(view, "invalid_selector"), 0);
	CHECK_NE(style_of(view, "p", "color"), "rgb(255, 0, 0)");
	CHECK_EQ(style_of(view, "p", "background-color"), "rgb(1, 2, 3)");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Frameworks] -webkit-focus-ring-color is Chrome's focus ring colour, so daisyUI's `outline: 5px auto -webkit-focus-ring-color` is kept") {
	HtmlView *view = make_view("<style>.a { outline: 5px auto -webkit-focus-ring-color; } .b { outline: 2px solid; outline-color: -webkit-focus-ring-color; } :root.dark { color-scheme: dark; }</style>"
							   "<p id=a class=a>a</p><p id=b class=b>b</p>");
	CHECK_EQ(count_kind(view, "invalid_value"), 0);
	CHECK_EQ(style_of(view, "a", "outline-color"), "rgb(16, 16, 16)"); // Chrome 159 on Linux, light scheme
	CHECK_EQ(style_of(view, "a", "outline-width"), "5px");
	CHECK_EQ(style_of(view, "a", "outline-style"), "auto");
	CHECK_EQ(style_of(view, "b", "outline-style"), "solid");
	CHECK_EQ(style_of(view, "b", "outline-color"), "rgb(16, 16, 16)");
	memdelete(view);
	view = make_view("<style>html { color-scheme: dark; } p { outline: 1px solid -webkit-focus-ring-color; }</style><p id=a>a</p>");
	CHECK_EQ(style_of(view, "a", "outline-color"), "rgb(238, 238, 238)"); // Chrome's dark scheme value
	memdelete(view);
}

TEST_CASE("[HtmlUI][Frameworks] daisyUI's `&:not(&:active)` under a four-selector parent is not past the selector complexity limit") {
	// The expansion of the nesting selector is counted in full each time it is written: this one is about 105 simple selectors, over the old default of 64.
	// Chrome has no such limit; the menu of daisyUI 5 writes it.
	HtmlView *view = make_view("<style>.menu :where(li) { & > *:not(ul, menu, .menu-title, details, .btn):active, & > *:not(ul, menu, .menu-title, details, .btn).menu-active, "
							   "& > *:not(ul, menu, .menu-title, details, .btn):is([aria-current]:not([aria-current=\"false\"], [aria-current=\"\"]) ), & > details > summary:active "
							   "{ color: rgb(1, 2, 3); &:not(&:active) { box-shadow: 0 2px 3px red; } } }</style>"
							   "<div class=menu><ul><li><a id=a class=menu-active>a</a></li></ul></div>");
	CHECK_EQ(count_kind(view, "invalid_selector"), 0);
	CHECK_EQ(style_of(view, "a", "color"), "rgb(1, 2, 3)");
	CHECK_NE(style_of(view, "a", "box-shadow"), "none"); // `.menu-active` is not `:active`, so the inner rule matches
	memdelete(view);
}

// The index of the first box op painted with this colour, or -1.
static int box_op_index(const DisplayList &p_list, const Color &p_color) {
	for (int i = 0; i < p_list.ops.size(); i++) {
		if (p_list.ops[i].type == PAINT_BOX && p_list.ops[i].color.is_equal_approx(p_color)) {
			return i;
		}
	}
	return -1;
}

TEST_CASE("[HtmlUI][Frameworks] will-change is taken, and naming a property that makes a stacking context makes one (Chrome 159)") {
	// Tailwind's will-change-* utilities and daisyUI write it. A child with a negative z-index paints behind the backgrounds of its ancestors unless one of them is a
	// stacking context: will-change: opacity makes it one, will-change: color does not. The containing block half is the parity fixture pos_will_change.
	const String html = "<div style='background:#ff0000;width:100px;height:100px'><div id='p' style='width:50px;height:50px;background:#00ff00;will-change:%s'>"
						"<div style='position:relative;z-index:-1;background:#0000ff;width:20px;height:20px'></div></div></div>";
	for (const char *value : { "opacity", "transform, scroll-position", "filter", "mask-image", "clip-path", "isolation", "mix-blend-mode" }) {
		HtmlView *view = make_view(vformat(html, value));
		INFO(value);
		CHECK_EQ(count_kind(view, "unknown_property"), 0);
		CHECK_EQ(count_kind(view, "invalid_value"), 0);
		const DisplayList &list = view->get_display_list();
		CHECK_GT(box_op_index(list, Color(0, 0, 1)), box_op_index(list, Color(0, 1, 0))); // a stacking context: over the parent's background
		memdelete(view);
	}
	for (const char *value : { "color", "scroll-position, contents", "z-index", "auto" }) {
		HtmlView *view = make_view(vformat(html, value));
		INFO(value);
		const DisplayList &list = view->get_display_list();
		CHECK_LT(box_op_index(list, Color(0, 0, 1)), box_op_index(list, Color(1, 0, 0))); // not: behind the grandparent's too
		memdelete(view);
	}
	HtmlView *view = make_view("<style>#a { will-change: opacity; } #b { will-change: opacity, auto; } #c { will-change: none; } #d { will-change: transform , perspective; }</style><div id=a></div><div id=b></div><div id=c></div><div id=d></div>");
	CHECK_EQ(count_kind(view, "invalid_value"), 2); // `opacity, auto` and `none` are not valid
	CHECK_EQ(style_of(view, "a", "will-change"), "opacity");
	CHECK_EQ(style_of(view, "b", "will-change"), "auto");
	CHECK_EQ(style_of(view, "d", "will-change"), "transform, perspective");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Frameworks] clip: rect() clips an absolutely positioned box, its drawing and where it can be hit (Pico's visually-hidden rule)") {
	HtmlView *view = make_view("<style>body { margin: 0; } .p { position: absolute; left: 0; top: 0; width: 90px; height: 90px; }"
							   "#a { clip: rect(0, 40px, 30px, 10px); z-index: 2; } #b { left: 100px; clip: rect(0, 0, 0, 0); z-index: 2; } #c { left: 200px; clip: auto; z-index: 2; } #d { left: 300px; clip: rect(auto, 50px, auto, auto); z-index: 2; } #e { position: static; clip: rect(0, 0, 0, 0); width: 20px; height: 20px; margin-top: 150px; }</style>"
							   "<div class=p id=a></div><div class=p id=b></div><div class=p id=c></div><div class=p id=d></div><div id=e></div>");
	CHECK_EQ(count_kind(view, "unknown_property"), 0);
	CHECK_EQ(count_kind(view, "invalid_value"), 0);
	CHECK_EQ(style_of(view, "a", "clip"), "rect(0px, 40px, 30px, 10px)");
	CHECK_EQ(style_of(view, "c", "clip"), "auto");
	CHECK_EQ(style_of(view, "d", "clip"), "rect(auto, 50px, auto, auto)");
	CHECK_EQ(style_of(view, "e", "clip"), "rect(0px, 0px, 0px, 0px)"); // kept as written for a box it does not apply to
	CHECK_EQ(style_of(view, "a", "clip-path"), "none"); // what clips is not the author's clip-path
	auto hit = [&](float p_x, float p_y) {
		Ref<HtmlElement> el = view->get_element_at_point(Vector2(p_x, p_y));
		return el.is_valid() ? el->get_id() : String("<none>");
	};
	CHECK_EQ(hit(20, 10), "a"); // inside rect(0, 40px, 30px, 10px)
	CHECK_NE(hit(5, 10), "a"); // left of it
	CHECK_NE(hit(50, 10), "a"); // right of it
	CHECK_NE(hit(20, 50), "a"); // below it
	CHECK_NE(hit(110, 10), "b"); // rect(0, 0, 0, 0): nothing of it
	CHECK_EQ(hit(210, 10), "c");
	CHECK_EQ(hit(310, 80), "d"); // auto top, bottom and left: the whole box up to 50px
	CHECK_NE(hit(360, 80), "d");
	CHECK_EQ(hit(10, 160), "e"); // clip does not apply to a box that is not positioned
	memdelete(view);
}

TEST_CASE("[HtmlUI][Frameworks] stretch and -webkit-fill-available sizes fill the containing block (daisyUI's max-block-size: stretch)") {
	HtmlView *view = make_view("<style>body { margin: 0; } .cb { float: left; width: 200px; height: 100px; position: relative; clear: left; } .i { margin: 3px 7px 5px 11px; padding: 4px 6px; border: 2px solid; }"
							   "#a { display: inline-block; width: stretch; } #b { height: stretch; } #c { max-height: -webkit-fill-available; height: 500px; } #d { position: absolute; left: 10px; right: 20px; width: stretch; height: 10px; }"
							   "#e { width: stretch; box-sizing: border-box; display: inline-block; } #f { min-height: stretch; height: 5px; }</style>"
							   "<div class=cb><div class=i id=a>x</div></div><div class=cb><div class=i id=b>x</div></div><div class=cb><div class=i id=c>x</div></div>"
							   "<div class=cb><div class=i id=d>x</div></div><div class=cb><div class=i id=e>x</div></div><div class=cb><div class=i id=f>x</div></div>");
	CHECK_EQ(count_kind(view, "invalid_value"), 0);
	auto size = [&](const String &p_id) { return view->get_element_by_id(p_id)->get_bounding_rect().size; };
	CHECK_EQ(size("a"), Size2(182, size("a").height)); // 200 less the margins 11 and 7
	CHECK_EQ(size("b").height, 92); // 100 less 3 and 5: the parent is a float, so none of the margins collapse
	CHECK_EQ(size("c").height, 92);
	CHECK_EQ(size("d").width, 152); // 200 less the insets 10 and 20 and the margins 11 and 7
	CHECK_EQ(size("e").width, 182);
	CHECK_EQ(size("f").height, 92);
	memdelete(view);
}

} // namespace TestHtmlUICssFrameworks
