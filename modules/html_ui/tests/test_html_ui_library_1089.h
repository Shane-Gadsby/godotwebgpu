/**************************************************************************/
/*  test_html_ui_library_1089.h                                           */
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
#include "core/input/input_map.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_input_glyphs.h"
#include "modules/html_ui/view/html_view.h"

// Board task 1089, found by a game: large print (text_scale) and fixed line heights, arrow keys in a scrolling panel, and the key
// caps of punctuation keys.

namespace TestHtmlUILibrary1089 {

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(600, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_update_budget_ms(0);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static String computed(HtmlView *p_view, const char *p_id, const char *p_property) {
	return p_view->get_element_by_id(p_id)->get_computed_style(p_property);
}

TEST_CASE("[SceneTree][HtmlUI][Library1089] the text scale scales fixed line heights as a browser's text-only zoom does") {
	const char *page = R"(<style>
body { margin: 0; font-size: 20px; --lh: 24px; }
div { letter-spacing: 2px; word-spacing: 3px; text-indent: 4px; }
#px { line-height: 30px; height: 100px; }
#pt { line-height: 12pt; }
#calc { line-height: calc(10px + 1em); }
#var { line-height: var(--lh); }
#short { font: 16px/22px sans-serif; }
#num { line-height: 1.5; }
#pc { line-height: 150%; }
#em { line-height: 2em; }
#again { line-height: 30px; }
</style><body><div id="px">a</div><div id="pt">b</div><div id="calc">c</div><div id="var">d</div><div id="short">e</div>
<div id="num">f</div><div id="pc">g</div><div id="em">h</div><div id="again">i<span id="child">j</span></div></body>)";
	HtmlView *plain = make_view(page);
	HtmlView *v = make_view(page);
	CHECK(computed(v, "px", "line-height") == "30px");
	v->set_text_scale(1.5f);
	v->update_now();
	CHECK(computed(v, "px", "line-height") == "45px");
	CHECK(computed(v, "again", "line-height") == "45px");
	CHECK(computed(v, "child", "line-height") == "45px"); // inherited, not scaled twice
	CHECK(computed(v, "pt", "line-height") == "24px");
	CHECK(computed(v, "calc", "line-height") == "45px"); // 15px + 1em of 30px
	CHECK(computed(v, "var", "line-height") == "36px");
	CHECK(computed(v, "short", "line-height") == "33px");
	CHECK(computed(v, "num", "line-height") == "45px"); // 1.5 x the scaled 30px, once
	CHECK(computed(v, "pc", "line-height") == "45px");
	CHECK(computed(v, "em", "line-height") == "60px");
	// What a browser's text zoom leaves alone.
	CHECK(computed(v, "px", "letter-spacing") == "2px");
	CHECK(computed(v, "px", "word-spacing") == "3px");
	CHECK(computed(v, "px", "text-indent") == "4px");
	CHECK(computed(v, "px", "height") == "100px");
	// The other view of the same page is not scaled: typed values are not shared across a scale.
	CHECK(computed(plain, "px", "line-height") == "30px");
	plain->update_now();
	CHECK(computed(plain, "again", "line-height") == "30px");
	// A change after the first style, and back.
	v->get_element_by_id("px")->set_style("line-height", "20px");
	v->update_now();
	CHECK(computed(v, "px", "line-height") == "30px");
	v->set_text_scale(1.0f);
	v->update_now();
	CHECK(computed(v, "px", "line-height") == "20px");
	CHECK(computed(v, "again", "line-height") == "30px");
	memdelete(v);
	memdelete(plain);
}

static String focused_id(HtmlView *p_view) {
	Ref<HtmlElement> f = p_view->get_focused_element();
	return f.is_valid() ? String(f->get_id()) : String();
}

static float scroll_top(HtmlView *p_view, const char *p_id) {
	return p_view->get_element_by_id(p_id)->get_scroll_position().y;
}

static const char *PANEL_STYLE = "<style>body{margin:0} button{display:block;width:200px;height:30px;margin:0;border:0;padding:0}"
								 " #panel{height:100px;width:300px;overflow:auto} p{margin:0;height:90px}</style>";

TEST_CASE("[SceneTree][HtmlUI][Library1089] arrow keys walk the rows of a scrolling panel and leave it at its end") {
	HtmlView *v = make_view(String(PANEL_STYLE) + "<button id='tab'>tab</button><div id='panel'><button id='r0'>0</button><p></p><button id='r1'>1</button><p></p><button id='r2'>2</button><p></p></div><button id='back'>back</button>");
	v->get_element_by_id("r0")->focus();
	CHECK(v->move_focus_for_player(HtmlView::DIR_DOWN, 0));
	CHECK(focused_id(v) == "r1"); // not the button below the panel, which is nearer
	const float at_r1 = scroll_top(v, "panel");
	CHECK(at_r1 > 0);
	v->move_focus_for_player(HtmlView::DIR_DOWN, 0);
	CHECK(focused_id(v) == "r2");
	const float at_r2 = scroll_top(v, "panel");
	CHECK(at_r2 > at_r1);
	// What follows the last row is scrolled to before the focus leaves.
	int presses = 0;
	while (focused_id(v) == "r2" && presses < 10) {
		v->move_focus_for_player(HtmlView::DIR_DOWN, 0);
		presses++;
	}
	CHECK(focused_id(v) == "back");
	CHECK(presses > 1);
	const Ref<HtmlElement> panel = v->get_element_by_id("panel");
	CHECK(scroll_top(v, "panel") == doctest::Approx(panel->get_scroll_size().y - panel->get_client_size().y));
	// And back up: into the panel at what shows, then row by row, then out of the top.
	v->move_focus_for_player(HtmlView::DIR_UP, 0);
	CHECK(focused_id(v) == "r2");
	v->move_focus_for_player(HtmlView::DIR_UP, 0);
	CHECK(focused_id(v) == "r1");
	v->move_focus_for_player(HtmlView::DIR_UP, 0);
	CHECK(focused_id(v) == "r0");
	presses = 0;
	while (focused_id(v) == "r0" && presses < 10) {
		v->move_focus_for_player(HtmlView::DIR_UP, 0);
		presses++;
	}
	CHECK(focused_id(v) == "tab");
	CHECK(scroll_top(v, "panel") == 0);
	memdelete(v);
}

TEST_CASE("[SceneTree][HtmlUI][Library1089] from outside a scrolling panel its rows that do not show are not nearer than those that do") {
	HtmlView *v = make_view(String(PANEL_STYLE) + "<div id='panel'><button id='r0'>0</button><p></p><button id='r1'>1</button><p></p><button id='r2'>2</button></div><button id='back' style='margin-top:300px'>back</button>");
	v->get_element_by_id("back")->focus();
	v->move_focus_for_player(HtmlView::DIR_UP, 0);
	CHECK(focused_id(v) == "r0");
	CHECK(scroll_top(v, "panel") == 0);
	memdelete(v);
}

TEST_CASE("[SceneTree][HtmlUI][Library1089] a panel that scrolls sideways is walked before it is left") {
	HtmlView *v = make_view("<style>body{margin:0;display:flex} #panel{display:flex;width:100px;height:60px;overflow:auto;flex:none} button{flex:none;width:60px;height:30px;margin:0 60px 0 0;border:0;padding:0}</style>"
							"<div id='panel'><button id='a'>a</button><button id='b'>b</button></div><button id='out'>o</button>");
	v->get_element_by_id("a")->focus();
	v->move_focus_for_player(HtmlView::DIR_RIGHT, 0);
	CHECK(focused_id(v) == "b");
	int presses = 0;
	while (focused_id(v) == "b" && presses < 10) {
		v->move_focus_for_player(HtmlView::DIR_RIGHT, 0);
		presses++;
	}
	CHECK(focused_id(v) == "out");
	memdelete(v);
}

struct KeyAction {
	const StringName name = "library_1089_key";
	KeyAction(Key p_key) {
		InputMap::get_singleton()->add_action(name);
		Ref<InputEventKey> k;
		k.instantiate();
		k->set_keycode(p_key);
		InputMap::get_singleton()->action_add_event(name, k);
	}
	~KeyAction() {
		InputMap::get_singleton()->erase_action(name);
	}
};

TEST_CASE("[SceneTree][HtmlUI][Library1089] punctuation keys have their key cap, not the engine's name for them") {
	const struct {
		Key key;
		const char *cap;
		bool art;
	} keys[] = {
		{ Key::BRACKETLEFT, "[", true },
		{ Key::BRACKETRIGHT, "]", true },
		{ Key::COMMA, ",", true },
		{ Key::PERIOD, ".", true },
		{ Key::SLASH, "/", true },
		{ Key::BACKSLASH, "\\", true },
		{ Key::SEMICOLON, ";", true },
		{ Key::APOSTROPHE, "'", true },
		{ Key::MINUS, "-", true },
		{ Key::EQUAL, "=", true },
		{ Key::QUOTELEFT, "`", true },
		{ Key::PLUS, "+", true },
		{ Key::ASTERISK, "*", true },
		{ Key::COLON, ":", true },
		{ Key::EXCLAM, "!", true },
		{ Key::QUESTION, "?", true },
		{ Key::UNDERSCORE, "_", true },
		{ Key::LESS, "<", true },
		{ Key::GREATER, ">", true },
		{ Key::ASCIICIRCUM, "^", true },
		{ Key::QUOTEDBL, "\"", true },
		{ Key::NUMBERSIGN, "#", false },
		{ Key::DOLLAR, "$", false },
		{ Key::PERCENT, "%", false },
		{ Key::AMPERSAND, "&", false },
		{ Key::PARENLEFT, "(", false },
		{ Key::PARENRIGHT, ")", false },
		{ Key::AT, "@", false },
		{ Key::BRACELEFT, "{", false },
		{ Key::BAR, "|", false },
		{ Key::BRACERIGHT, "}", false },
		{ Key::ASCIITILDE, "~", false },
	};
	Ref<HtmlInputGlyphs> glyphs;
	glyphs.instantiate();
	for (const auto &k : keys) {
		KeyAction action(k.key);
		INFO(k.cap);
		const Dictionary d = glyphs->describe_action(action.name, "keyboard", "generic");
		CHECK(String(d["label"]) == k.cap);
		if (HtmlInputGlyphs::has_builtin_glyphs()) {
			CHECK(String(d["kind"]) == (k.art ? "svg" : "text"));
		}
	}
	// The token stays the engine's name, so a set of the game's own keyed by it is still found.
	KeyAction action(Key::BRACKETLEFT);
	glyphs->set_label("keyboard", "BracketLeft", "Open");
	const Dictionary d = glyphs->describe_action(action.name, "keyboard", "generic");
	CHECK(String(d["token"]) == "BracketLeft");
	CHECK(String(d["label"]) == "Open");
}

} // namespace TestHtmlUILibrary1089
