/**************************************************************************/
/*  test_html_ui_lifetime.h                                               */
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

#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/paint/display_list_builder.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_paint_chunks.h"
#include "modules/html_ui/view/css_style_sheet.h"
#include "modules/html_ui/view/html_document.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_screens.h"
#include "modules/html_ui/view/html_view.h"

// Lifetime and re-entrancy (board task 615): what a game author's ordinary code does to the engine from inside it. A screen freed
// with free(), a handler that clears or pops the stack while it is routing an action, a handler that removes its row and makes new
// elements while the click is still bubbling, `focus()` in a `blur` handler, a style sheet edited between two updates.

namespace TestHtmlUILifetime {

using namespace HtmlUI;

static Ref<HtmlDocument> doc_of(const String &p_source) {
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source(p_source);
	return doc;
}

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

// ---------------------------------------------------------------------------------------------------------------------
// the screen stack

TEST_CASE("[HtmlUI][Lifetime] a screen the game frees leaves the stack, and the one under it takes over") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	HtmlView *a = stack->push(doc_of("<p>a</p>"));
	HtmlView *b = stack->push(doc_of("<p>b</p>"));
	stack->process_for_test(0.016);
	stack->process_for_test(0.016);
	CHECK(a->is_inert());
	memdelete(b); // `stack.get_top().free()`
	CHECK(stack->get_depth() == 1);
	CHECK(stack->get_top() == a);
	CHECK(stack->get_screens().size() == 1);
	stack->process_for_test(0.016);
	stack->process_for_test(0.016);
	CHECK_FALSE(a->is_inert()); // it is the top again: it takes input
	CHECK(stack->get_screen_state(a) == HtmlScreenStack::STATE_ACTIVE);
	stack->pop();
	CHECK(stack->get_depth() == 0);
	stack->process_for_test(0.016);
	stack->process_for_test(0.016);
	memdelete(stack);
}

TEST_CASE("[HtmlUI][Lifetime] a screen freed while it leaves, and every screen freed at once, do not break the next frame") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	stack->set_transition_timeout(10.0f);
	HtmlView *a = stack->push(doc_of("<p>a</p>"));
	HtmlView *b = stack->push(doc_of("<p>b</p>"));
	HtmlView *c = stack->push(doc_of("<p>c</p>"));
	stack->pop();
	CHECK(stack->is_removing_screens());
	memdelete(c); // freed on its way out
	stack->process_for_test(0.016);
	CHECK_FALSE(stack->is_removing_screens());
	memdelete(a);
	memdelete(b);
	CHECK(stack->get_depth() == 0);
	CHECK(stack->get_top() == nullptr);
	stack->process_for_test(0.016);
	CHECK_FALSE(stack->pop() != nullptr); // nothing to pop (an error is printed)
	memdelete(stack);
}

struct StackHandler : public Object {
	HtmlScreenStack *stack = nullptr;
	Ref<HtmlDocument> doc;
	Vector<String> log;
	bool pushed = false;
	void pop_twice(const Ref<HtmlEvent> &p_event) {
		stack->pop();
		stack->pop();
	}
	void push_one(const Ref<HtmlEvent> &p_event) {
		if (!pushed) {
			pushed = true;
			stack->push(doc);
		}
	}
	void clear_all(Object *p_screen) {
		log.push_back("removed");
		stack->clear();
	}
	void note(const Ref<HtmlEvent> &p_event, const String &p_name) { log.push_back(p_name); }
};

TEST_CASE("[HtmlUI][Lifetime] a handler that pops the stack while an action is routed does not make the routing read past it") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	Ref<HtmlDocument> doc = doc_of("<button id='x'>x</button>");
	HtmlView *low = stack->push(doc);
	Dictionary open;
	open["blocks_input"] = false; // the screen below stays active: the routing goes on to it
	HtmlView *high = stack->push(doc, open);
	StackHandler h;
	h.stack = stack;
	high->get_document_element()->add_event_listener("action", callable_mp(&h, &StackHandler::pop_twice));
	StackHandler heard;
	low->get_document_element()->add_event_listener("action", callable_mp(&heard, &StackHandler::note).bind("low"));
	CHECK_FALSE(stack->route_action("ui_accept")); // (a pop that took the last screen off: the next one is not routed to)
	CHECK(stack->get_depth() == 0);
	CHECK(heard.log.size() == 0); // `low` left the stack in the handler: it is not asked
	stack->process_for_test(0.016);
	stack->process_for_test(0.016);
	memdelete(stack);
}

TEST_CASE("[HtmlUI][Lifetime] a screen_removed handler that clears the stack does not break the removal of the screens that are still leaving") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	stack->set_transition_timeout(0.0f);
	stack->push(doc_of("<p>a</p>"));
	stack->push(doc_of("<p>b</p>"));
	stack->push(doc_of("<p>c</p>"));
	stack->pop();
	stack->pop(); // two are leaving
	StackHandler h;
	h.stack = stack;
	stack->connect("screen_removed", callable_mp(&h, &StackHandler::clear_all));
	stack->process_for_test(0.016);
	CHECK(h.log.size() >= 1);
	CHECK(stack->get_depth() == 0);
	CHECK_FALSE(stack->is_removing_screens());
	memdelete(stack);
}

TEST_CASE("[HtmlUI][Lifetime] a screen-leave handler that pushes another screen leaves both under the new one, inert") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	StackHandler h;
	h.stack = stack;
	h.doc = doc_of("<p>x</p>");
	HtmlView *a = stack->push(doc_of("<p>a</p>"));
	a->get_document_element()->add_event_listener("screen-leave", callable_mp(&h, &StackHandler::push_one));
	HtmlView *b = stack->push(doc_of("<p>b</p>"));
	REQUIRE(stack->get_depth() == 3);
	TypedArray<HtmlView> screens = stack->get_screens();
	Object *second = screens[1];
	HtmlView *x = Object::cast_to<HtmlView>(second);
	REQUIRE(x != nullptr);
	CHECK(stack->get_top() == b);
	CHECK(a->is_inert());
	CHECK(x->is_inert()); // it was pushed under `b` by a handler: covered like the rest
	CHECK_FALSE(b->is_inert());
	stack->process_for_test(0.016);
	stack->process_for_test(0.016);
	CHECK(stack->get_screen_state(x) == HtmlScreenStack::STATE_INACTIVE); // (it was still entering when it was covered)
	memdelete(stack);
}

// ---------------------------------------------------------------------------------------------------------------------
// events

struct PageHandler : public Object {
	HtmlView *view = nullptr;
	Vector<String> log;
	void note(const Ref<HtmlEvent> &p_event, const String &p_name) { log.push_back(p_name); }
	// A click removes its own row and makes new elements, as a list that rebuilds itself does: the freed slots of the document are
	// reused by them.
	void rebuild(const Ref<HtmlEvent> &p_event) {
		log.push_back("rebuild");
		view->get_element_by_id("row")->remove();
		Ref<HtmlElement> list = view->get_element_by_id("list");
		for (int i = 0; i < 8; i++) {
			Ref<HtmlElement> e = view->create_element(i % 2 == 0 ? "li" : "button");
			e->add_event_listener("click", callable_mp(this, &PageHandler::note).bind("NEW"));
			e->add_event_listener("click", callable_mp(this, &PageHandler::note).bind("NEW-capture"), true);
			list->append_child(e);
		}
	}
	void focus_c(const Ref<HtmlEvent> &p_event) {
		log.push_back("blur-a");
		view->get_element_by_id("c")->focus();
	}
};

TEST_CASE("[HtmlUI][Lifetime] a click that removes its row and makes new elements is not heard by the new ones") {
	HtmlView *view = make_view("<ul id='list'><li id='row'><button id='go'>go</button></li></ul>");
	PageHandler h;
	h.view = view;
	view->get_element_by_id("go")->add_event_listener("click", callable_mp(&h, &PageHandler::rebuild));
	view->get_element_by_id("row")->add_event_listener("click", callable_mp(&h, &PageHandler::note).bind("row"));
	view->get_element_by_id("list")->add_event_listener("click", callable_mp(&h, &PageHandler::note).bind("list"));
	view->get_element_by_id("go")->click();
	// The row was taken out while the event was on its button: as in a browser the event's path was fixed when it was dispatched, so
	// the row (detached, not destroyed) and the list still hear it, and
	// no element made in the handler is in the event's path, though it has the slot of one that was.
	CHECK(String(",").join(h.log) == "rebuild,row,list");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Lifetime] focus() inside a blur handler leaves exactly one element focused (the one the handler chose, as Chrome)") {
	HtmlView *view = make_view("<button id='a'>a</button><button id='b'>b</button><button id='c'>c</button>");
	PageHandler h;
	h.view = view;
	view->get_element_by_id("a")->focus();
	view->get_element_by_id("a")->add_event_listener("blur", callable_mp(&h, &PageHandler::focus_c));
	view->get_element_by_id("b")->focus();
	CHECK(h.log.size() == 1);
	Ref<HtmlElement> focused = view->get_focused_element();
	REQUIRE(focused.is_valid());
	CHECK(focused->get_id() == "c");
	int focus_count = 0;
	for (const char *id : { "a", "b", "c" }) {
		if (view->get_element_by_id(id)->matches(":focus")) {
			focus_count++;
		}
	}
	CHECK(focus_count == 1);
	CHECK_FALSE(view->get_element_by_id("b")->matches(":focus"));
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// painting

static HtmlView *paint_view(const String &p_html, bool p_cache) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->get_paint_cache_mut().enabled = p_cache;
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Lifetime] an incremental paint pass that runs out of follow-up rounds records the whole list instead of keeping a stale one") {
	// Grid items are chunks that draw no outlines of their own: an outline inside one escapes to the first ancestor that does, and a
	// change in it asks for its ancestors to be recorded again once their children have been (the follow-up rounds).
	const String html = "<style>body{margin:0}#g{display:grid;grid-template-columns:repeat(3,60px);gap:4px}.s{width:60px;height:60px;background:#223;border:1px solid #556}"
						".i{width:10px;height:10px;background:#68a}#o{display:flex}.f{display:flex;width:100px;height:100px}</style>"
						"<div id='g'><div class='s' id='s0'><div class='i' id='i0'></div></div><div class='s' id='s1'><div class='i' id='i1'></div></div><div class='s' id='s2'></div>"
						"<div class='s' id='s3'><div class='f' id='f1'><div class='f' id='f2'><div class='i' id='i3'></div></div></div></div></div>";
	struct Edit {
		const char *id;
		const char *prop;
		const char *value;
	};
	const Edit edits[] = { { "i0", "outline", "6px solid #f00" }, { "i1", "outline", "3px solid #0f0" }, { "i0", "outline", "none" }, { "s1", "background", "#f00" }, { "i3", "outline", "2px solid #00f" }, { "f2", "outline", "2px solid #00f" }, { "s0", "outline", "2px solid #00f" } };
	for (int rounds : { 0, 3 }) {
		html_ui_set_follow_up_rounds_for_test(rounds);
		HtmlView *inc = paint_view(html, true);
		HtmlView *fresh = paint_view(html, false);
		for (const Edit &e : edits) {
			inc->get_element_by_id(e.id)->set_style(e.prop, e.value);
			fresh->get_element_by_id(e.id)->set_style(e.prop, e.value);
			inc->update_now();
			fresh->update_now();
			String diff;
			const bool same = TestHtmlUIPaintChunks::compare_display_lists(inc->get_display_list(), fresh->get_display_list(), diff);
			CHECK_MESSAGE(same, "rounds ", rounds, " ", e.id, " ", e.prop, ": ", diff);
		}
		memdelete(inc);
		memdelete(fresh);
	}
	html_ui_set_follow_up_rounds_for_test(3);
}

// ---------------------------------------------------------------------------------------------------------------------
// style sheets

TEST_CASE("[HtmlUI][Lifetime] a style sheet edited after the engine took it is not read through the rules the edit freed") {
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source("#s::-webkit-scrollbar { width: 12px } #s::-webkit-scrollbar-thumb { background: #f00 }");
	Dom dom;
	html_parse_document("<html><body><div id='s'></div></body></html>", dom);
	StyleEngine engine;
	StyleResult result;
	Vector<StyleSheetEntry> entries;
	StyleSheetEntry e;
	e.sheet = &sheet->get_data();
	entries.push_back(e);
	engine.set_sheets(entries);
	engine.update(dom, result, true);
	CHECK(engine.has_pseudo_rules_for(PSEUDO_ELEMENT_SCROLLBAR));
	ComputedStyle part;
	CHECK(engine.compute_part_style(dom, result, dom.get_element_by_id("s"), PSEUDO_ELEMENT_SCROLLBAR_THUMB, SB_STATE_VERTICAL, part));
	// The edit parses the text again in place and frees the old rules. Nothing has told the engine yet (the view does at its next update).
	sheet->set_source("p { color: blue }");
	CHECK_FALSE(engine.has_pseudo_rules_for(PSEUDO_ELEMENT_SCROLLBAR)); // the old index would still say yes, reading freed rules
	CHECK_FALSE(engine.compute_part_style(dom, result, dom.get_element_by_id("s"), PSEUDO_ELEMENT_SCROLLBAR_THUMB, SB_STATE_HOVER, part));
	// Handed over again, the new text is the sheet.
	entries.write[0].sheet = &sheet->get_data();
	engine.set_sheets(entries);
	engine.update(dom, result, true);
	CHECK_FALSE(engine.has_pseudo_rules_for(PSEUDO_ELEMENT_SCROLLBAR));
	sheet->set_source("#s::-webkit-scrollbar { width: 7px }");
	engine.set_sheets(entries);
	CHECK(engine.has_pseudo_rules_for(PSEUDO_ELEMENT_SCROLLBAR));
}

} // namespace TestHtmlUILifetime
