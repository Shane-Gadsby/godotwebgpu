/**************************************************************************/
/*  test_html_ui_api_sharp_edges.h                                        */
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

#include "core/error/error_macros.h"
#include "core/object/callable_mp.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_document.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_screens.h"
#include "modules/html_ui/view/html_view.h"

// The script API's sharp edges (task 650): a call that does nothing, or is given a name the engine does not have, says so; one name for
// one method; a link that is not a #fragment reaches the game as a signal.

namespace TestHtmlUIApiSharpEdges {

using namespace HtmlUI;

// Everything the engine prints while it lives.
struct Printed {
	Vector<String> warnings;
	Vector<String> errors;
	ErrorHandlerList handler;
	Printed() {
		handler.errfunc = _handle;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~Printed() { remove_error_handler(&handler); }
	static void _handle(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_errorexp, bool p_editor_notify, ErrorHandlerType p_type) {
		Printed *self = (Printed *)p_self;
		const String text = String::utf8(p_errorexp && p_errorexp[0] ? p_errorexp : p_error);
		(p_type == ERR_HANDLER_WARNING ? self->warnings : self->errors).push_back(text);
	}
	int count(const String &p_text) const {
		int n = 0;
		for (const String &s : warnings) {
			n += s.contains(p_text) ? 1 : 0;
		}
		for (const String &s : errors) {
			n += s.contains(p_text) ? 1 : 0;
		}
		return n;
	}
	String find(const String &p_text) const {
		for (const String &s : warnings) {
			if (s.contains(p_text)) {
				return s;
			}
		}
		for (const String &s : errors) {
			if (s.contains(p_text)) {
				return s;
			}
		}
		return String();
	}
};

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html, "res://sharp_edges.html");
	view->update_now();
	return view;
}

static Ref<HtmlDocument> make_doc(const String &p_html) {
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source(p_html);
	return doc;
}

struct Listener : public Object {
	int calls = 0;
	String last_href;
	Ref<HtmlElement> last_element;
	void on_link(const String &p_href, const Ref<HtmlElement> &p_element) {
		calls++;
		last_href = p_href;
		last_element = p_element;
	}
	void on_event() { calls++; }
};

TEST_CASE("[HtmlUI][ApiSharpEdges] set_style with a property the engine does not have says so, with the property that was meant") {
	Printed printed;
	HtmlView *view = make_view("<html><body><div id=\"a\" style=\"width: 20px\">x</div></body></html>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->set_style("backgroundColor", "red");
	a->set_style("font_size", "12px");
	a->set_style("wdth", "10px");
	a->set_style("backgroundColor", "red"); // the same again: the console counts it, the log says it once
	CHECK(printed.count("backgroundColor") == 1);
	CHECK(printed.find("backgroundColor").contains("Did you mean 'background-color'?"));
	CHECK(printed.find("font_size").contains("Did you mean 'font-size'?"));
	CHECK(printed.find("wdth").contains("Did you mean 'width'?"));
	CHECK(a->get_style("width") == "20px"); // the page is as it was
	memdelete(view);
}

TEST_CASE("[HtmlUI][ApiSharpEdges] set_style with a value that does not parse says so, and get_css_warnings lists it") {
	Printed printed;
	HtmlView *view = make_view("<html><body><div id=\"a\" style=\"width: 20px\">x</div></body></html>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->set_style("width", "10");
	const String text = printed.find("set_style(\"width\", \"10\")");
	REQUIRE(!text.is_empty());
	CHECK(text.contains("not a valid value for 'width'"));
	CHECK(text.contains("10px"));
	CHECK(a->get_style("width") == "20px");
	bool listed = false;
	for (const Variant &v : view->get_css_warnings()) {
		const Dictionary w = v;
		if (String(w["property"]) == "width" && String(w["value"]) == "10") {
			listed = String(w["kind"]) == "invalid_value" && String(w["source"]) == "script";
		}
	}
	CHECK(listed);
	// Good writes, taking a property back and writing the value that is already there stay silent.
	printed.warnings.clear();
	a->set_style("width", "30px");
	a->set_style("width", "30px");
	a->set_style("--hp", "5");
	a->set_style("width", "");
	a->set_style("height", "");
	CHECK(printed.warnings.size() == 0);
	CHECK(view->get_css_warnings().size() == 1); // only the refused one
	memdelete(view);
}

TEST_CASE("[HtmlUI][ApiSharpEdges] a write on an element that is gone says so once, and a read still reports") {
	Printed printed;
	HtmlView *view = make_view("<html><body><div id=\"a\">x</div></body></html>");
	Ref<HtmlElement> a = view->get_element_by_id("a");
	view->get_body()->set_inner_html(""); // destroys it; remove() would only take it out
	CHECK_FALSE(a->is_valid());
	for (int i = 0; i < 5; i++) {
		a->set_attribute("title", "t"); // a timer that goes on firing
		a->add_class("x");
	}
	a->set_style("width", "10px");
	CHECK(printed.count("HtmlElement.set_attribute()") == 1);
	CHECK(printed.count("HtmlElement.add_class()") == 1);
	CHECK(printed.count("HtmlElement.set_style()") == 1);
	const String text = printed.find("HtmlElement.set_attribute()");
	CHECK(text.contains("no longer on the page"));
	CHECK(text.contains("is_valid()"));
	// Nothing was written anywhere, and a live element says nothing.
	printed.warnings.clear();
	view->get_body()->set_attribute("data-x", "1");
	CHECK(printed.warnings.size() == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ApiSharpEdges] add_event_listener with a name one slip from an event says so; custom names do not") {
	Printed printed;
	HtmlView *view = make_view("<html><body><button id=\"b\">x</button></body></html>");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	Listener listener;
	const Callable cb = callable_mp(&listener, &Listener::on_event);
	b->add_event_listener("clck", cb);
	CHECK(printed.count("\"clck\"") == 1);
	CHECK(printed.find("\"clck\"").contains("Did you mean 'click'?"));
	b->add_event_listener("Click", cb);
	CHECK(printed.find("\"Click\"").contains("Did you mean 'click'?"));
	b->add_event_listener("onclick", cb);
	CHECK(printed.find("\"onclick\"").contains("Did you mean 'click'?"));
	b->add_event_listener("pointerdwon", cb);
	CHECK(printed.find("pointerdwon").contains("Did you mean 'pointerdown'?"));
	const int before = printed.warnings.size();
	for (const char *fine : { "click", "pointerdown", "mouseenter", "inventory-full", "clicked", "screen-enter", "my_event", "-godot-pan" }) {
		b->add_event_listener(fine, cb);
	}
	CHECK(printed.warnings.size() == before);
	// The listener of a misspelt name is still added: a game may mean a custom event with a like name.
	b->add_event_listener("clck", cb);
	Ref<HtmlEvent> e = HtmlEvent::create("clck", true, false);
	b->dispatch_event(e);
	CHECK(listener.calls == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ApiSharpEdges] a misspelt key of the options of push() or replace() is named, with the key that was meant") {
	Printed printed;
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	Dictionary options;
	options["hide_bellow"] = true;
	HtmlView *first = stack->push(make_doc("<html><body>one</body></html>"), options);
	REQUIRE(first != nullptr);
	CHECK(printed.count("hide_bellow") == 1);
	const String text = printed.find("hide_bellow");
	CHECK(text.contains("push()"));
	CHECK(text.contains("Did you mean 'hide_below'?"));
	CHECK(text.contains("blocks_input"));
	Dictionary options2;
	options2["blocks_inputs"] = false;
	stack->replace(make_doc("<html><body>two</body></html>"), options2);
	CHECK(printed.find("blocks_inputs").contains("replace()"));
	CHECK(printed.find("blocks_inputs").contains("Did you mean 'blocks_input'?"));
	// The right keys are not remarked on.
	printed.warnings.clear();
	Dictionary fine;
	fine["blocks_input"] = true;
	fine["hide_below"] = false;
	stack->push(make_doc("<html><body>three</body></html>"), fine);
	CHECK(printed.warnings.size() == 0);
	memdelete(stack);
}

TEST_CASE("[HtmlUI][ApiSharpEdges] get_element_at and get_element_at_point are one method") {
	HtmlView *view = make_view("<html><body style=\"margin:0\"><div id=\"k\" style=\"height: 50px\">x</div></body></html>");
	Ref<HtmlElement> by_point = view->get_element_at_point(Vector2(20, 20));
	Ref<HtmlElement> by_old_name = view->get_element_at(Vector2(20, 20));
	REQUIRE(by_point.is_valid());
	CHECK(by_point->get_id() == "k");
	CHECK(by_old_name.is_valid());
	CHECK(by_old_name->is_same(by_point));
	// Both are on the script API, so a GDScript or C# call by either name finds it.
	CHECK(view->has_method("get_element_at_point"));
	CHECK(view->has_method("get_element_at"));
	CHECK(view->call("get_element_at_point", Vector2(20, 20)).get_type() == Variant::OBJECT);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ApiSharpEdges] a link that is not a #fragment is reported by link_clicked, and a #fragment is not") {
	HtmlView *view = make_view("<html><body style=\"margin:0\"><a id=\"web\" href=\"https://example.com/x?y=1\">web</a><a id=\"rel\" href=\"shop/page.html\">rel</a>"
							   "<a id=\"frag\" href=\"#end\">frag</a><a id=\"none\">none</a><a id=\"empty\" href=\"\">empty</a><a id=\"stopped\" href=\"https://example.com/no\">stopped</a><p id=\"end\">end</p></body></html>");
	Listener listener;
	view->connect("link_clicked", callable_mp(&listener, &Listener::on_link));
	view->get_element_by_id("web")->click();
	CHECK(listener.calls == 1);
	CHECK(listener.last_href == "https://example.com/x?y=1");
	REQUIRE(listener.last_element.is_valid());
	CHECK(listener.last_element->get_id() == "web");
	view->get_element_by_id("rel")->click();
	CHECK(listener.calls == 2);
	CHECK(listener.last_href == "shop/page.html"); // as it was written
	view->get_element_by_id("frag")->click();
	view->get_element_by_id("none")->click();
	view->get_element_by_id("empty")->click();
	CHECK(listener.calls == 2);
	// A click listener that prevents the default keeps the game from hearing of it: the link was not followed.
	struct Preventer : public Object {
		void on(const Ref<HtmlEvent> &p_event) { p_event->prevent_default(); }
	} preventer;
	view->get_element_by_id("stopped")->add_event_listener("click", callable_mp(&preventer, &Preventer::on));
	view->get_element_by_id("stopped")->click();
	CHECK(listener.calls == 2);
	memdelete(view);
}

} // namespace TestHtmlUIApiSharpEdges
