/**************************************************************************/
/*  html_view_console.cpp                                                 */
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

// HtmlView, the console's half: the entries about a page, above all about its event handlers (DESIGN.md, "The console"). Nothing in
// this file runs unless something failed: the success path of an event only opens a HtmlConsole::Scope (a few stores).

#include "../dom/html_message.h"
#include "../style/css_lint.h"
#include "html_view.h"

#include "core/object/script_language.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// Words

// `button#buy.primary`: the element as a selector, or empty when the node is gone (a node of an older document, a removed one).
String HtmlView::_console_element_label(NodeId p_node, uint32_t p_generation) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node, p_generation)) {
		return String();
	}
	const HtmlUI::Node &n = dom.get(p_node);
	if (n.type == NODE_DOCUMENT) {
		return "#document";
	}
	if (n.type != NODE_ELEMENT) {
		return "#text";
	}
	NodeId root = p_node;
	while (dom.get(root).parent != INVALID_NODE) {
		root = dom.get(root).parent;
	}
	if (dom.get(root).type != NODE_DOCUMENT) {
		return String(); // taken out of the page: nothing to link
	}
	String label = String(n.tag);
	if (!String(n.id).is_empty()) {
		label += "#" + String(n.id);
	}
	int shown = 0;
	for (const StringName &c : n.classes) {
		if (shown++ == 4) {
			label += "...";
			break;
		}
		label += "." + String(c);
	}
	return label;
}

// The 1-based line of the page where the element's attribute is written, 0 when the source does not say (an element made by a script,
// a component's template or innerHTML has offsets into some other text).
int HtmlView::_console_attribute_line(NodeId p_node, const StringName &p_attribute) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return 0;
	}
	for (uint32_t k = 0; k < dom.get(p_node).attributes.size(); k++) {
		const Attribute &a = dom.get(p_node).attributes[k];
		const SourceSpan value_span = dom.get_attribute_value_span(p_node, k);
		if (a.name != p_attribute || !value_span.is_valid()) {
			continue;
		}
		if (value_span.begin < 0 || value_span.end > html_source.length() || html_source.substr(value_span.begin, value_span.end - value_span.begin) != a.value) {
			return 0;
		}
		int line = 1;
		for (int i = 0; i < value_span.begin; i++) {
			if (html_source[i] == '\n') {
				line++;
			}
		}
		return line;
	}
	return 0;
}

// Where a script object's method is: the script that has it (the object's own, or one it extends) and the line it starts at.
void HtmlUI::html_ui_script_method_location(Object *p_object, const StringName &p_method, String &r_file, int &r_line) {
	r_file = String();
	r_line = 0;
	if (!p_object) {
		return;
	}
	ScriptInstance *si = p_object->get_script_instance();
	if (!si) {
		return;
	}
	Ref<Script> s = si->get_script();
	if (s.is_null()) {
		return;
	}
	for (Ref<Script> c = s; c.is_valid(); c = c->get_base_script()) {
		if (c->has_method(p_method)) {
			r_file = c->get_path();
			r_line = MAX(0, c->get_member_line(p_method));
			return;
		}
	}
	r_file = s->get_path();
}

// `_on_buy in res://shop.gd`, `Button::queue_free`, or what is known of a Callable whose object is gone.
static String describe_target(Object *p_object, const StringName &p_method, ObjectID p_id) {
	if (!p_object) {
		return vformat("%s of an object that was freed (id %d)", String(p_method), (int64_t)p_id);
	}
	String file;
	int line = 0;
	html_ui_script_method_location(p_object, p_method, file, line);
	if (!file.is_empty()) {
		return vformat("%s in %s", String(p_method), file);
	}
	return vformat("%s::%s", p_object->get_class(), String(p_method));
}

// Fills what an entry says about the event and the handler: the event's type, the element it ran on, the handler in words, and the
// frames that say where the handler is (its script's line, and the line of the page that names it).
void HtmlView::_console_fill_event(HtmlConsole::Entry &r_entry, const HtmlEvent *p_event, HtmlConsole::Scope::Kind p_kind, const void *p_handler, Object *p_target, const StringName &p_method, NodeId p_node) {
	r_entry.epoch = epoch;
	NodeId node = INVALID_NODE;
	uint32_t generation = 0;
	if (p_event) {
		r_entry.event_type = p_event->type;
		node = p_event->current_target;
		generation = p_event->current_target_generation;
		if (node == INVALID_NODE) {
			// After the dispatch (the html_event signal) there is no current target any more: the element is the event's target.
			node = p_event->target;
			generation = p_event->target_generation;
		}
	} else if (p_node != INVALID_NODE && dom.is_alive(p_node)) {
		node = p_node;
		generation = dom.get(p_node).generation;
	}
	r_entry.element = _console_element_label(node, generation);
	if (!r_entry.element.is_empty()) {
		r_entry.node = node;
		r_entry.generation = generation;
	}
	const String type = r_entry.event_type;
	String handler_file;
	String handler_function;
	int handler_line = 0;
	String page_function;
	int page_line = 0;
	switch (p_kind) {
		case HtmlConsole::Scope::LISTENER: {
			String target_text;
			if (p_handler) {
				const Callable &c = *static_cast<const Callable *>(p_handler);
				Object *object = p_target ? p_target : c.get_object();
				const StringName method = p_method != StringName() ? p_method : c.get_method();
				html_ui_script_method_location(object, method, handler_file, handler_line);
				handler_function = String(method);
				target_text = describe_target(object, method, c.get_object_id());
			} else if (p_target) {
				html_ui_script_method_location(p_target, p_method, handler_file, handler_line);
				handler_function = String(p_method);
				target_text = describe_target(p_target, p_method, p_target->get_instance_id());
			}
			r_entry.handler = vformat("listener of '%s': %s", type, target_text);
		} break;
		case HtmlConsole::Scope::INLINE: {
			const OnHandler *h = static_cast<const OnHandler *>(p_handler);
			if (!h) {
				r_entry.handler = "an on:* handler that the page replaced while it ran";
				break;
			}
			r_entry.handler = vformat("%s=\"%s\"", String(h->attribute), h->method.strip_edges());
			Object *target = p_target ? p_target : ObjectDB::get_instance(h->object);
			const StringName method = p_method != StringName() ? p_method : h->method_name;
			if (target) {
				html_ui_script_method_location(target, method, handler_file, handler_line);
				handler_function = String(method);
				r_entry.handler += vformat(" (%s)", describe_target(target, method, h->object));
			}
			page_function = String(h->attribute);
			page_line = _console_attribute_line(node, h->attribute);
		} break;
		case HtmlConsole::Scope::SIGNAL: {
			const StringName *name = static_cast<const StringName *>(p_handler);
			r_entry.handler = vformat("a handler of the signal '%s'", name ? String(*name) : String());
		} break;
		case HtmlConsole::Scope::BINDING: {
			r_entry.handler = "the data binding of a form control (bind:value, bind:checked)";
		} break;
	}
	// Script frames first (the caller added them), then where the handler is, then the page's line that names it.
	if (!handler_file.is_empty() && handler_line > 0) {
		bool known = false;
		for (const HtmlConsole::Frame &f : r_entry.stack) {
			known = known || (f.file == handler_file && f.function == handler_function);
		}
		if (!known) {
			HtmlConsole::Frame f;
			f.function = handler_function;
			f.file = handler_file;
			f.line = handler_line;
			r_entry.stack.push_back(f);
		}
	}
	if (!page_function.is_empty() && !base_path.is_empty()) {
		HtmlConsole::Frame f;
		f.function = page_function;
		f.file = base_path;
		f.line = page_line;
		r_entry.stack.push_back(f);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Entries

// A handler could not be run, or the engine refused the call: an entry every time it happens.
// True the first time: a caller whose failure the engine does not print says it once then.
bool HtmlView::_console_handler_failure(const HtmlEvent *p_event, HtmlConsole::Scope::Kind p_kind, const void *p_handler, HtmlConsole::Level p_level, const String &p_reason, Object *p_target, const StringName &p_method) {
	HtmlConsole::Entry e;
	e.level = p_level;
	e.origin = HtmlConsole::ORIGIN_EVENT;
	e.text = p_reason;
	_console_fill_event(e, p_event, p_kind, p_handler, p_target, p_method);
	const HtmlConsole::Entry *entry = console.find(console.add(e));
	return entry && entry->count == 1;
}

// An on:* attribute names a method nothing has (or its object was freed): the handler cannot run, and every event says so.
void HtmlView::_console_no_handler(const OnHandler &p_handler, const Ref<HtmlEvent> &p_event) {
	const String method = String(p_handler.method_name);
	const String reason = p_handler.target_freed ? vformat("the object that had the method '%s' was freed, and no other target has it.", method) : vformat("no such method '%s' on the component's script, the view's script, its scene owner or a model.", method);
	_console_handler_failure(p_event.ptr(), HtmlConsole::Scope::INLINE, &p_handler, HtmlConsole::LEVEL_ERROR, reason);
}

// The engine printed an error or a warning while a handler of this view was running: it belongs to the event being handled.
void HtmlView::_console_engine_error(const HtmlConsole::Scope &p_scope, const HtmlConsole::EngineError &p_error) {
	HtmlConsole::Entry e;
	e.level = p_error.level;
	e.origin = HtmlConsole::ORIGIN_EVENT;
	e.text = p_error.text;
	e.stack = p_error.frames;
	_console_fill_event(e, p_scope.event, p_scope.kind, p_scope.handler, nullptr, StringName(), p_scope.node);
	console.add(e);
}

// An error in a function that was awaiting, outside any handler call: the handler that started it is only known by its function and
// file, and the event by the last time that handler was run.
void HtmlView::_console_await_error(const HtmlConsole::AwaitRecord &p_record, const HtmlConsole::EngineError &p_error) {
	HtmlConsole::Entry e;
	e.level = p_error.level;
	e.origin = HtmlConsole::ORIGIN_EVENT;
	e.text = p_error.text;
	e.stack = p_error.frames;
	e.epoch = p_record.epoch;
	e.event_type = p_record.event_type;
	e.element = p_record.epoch == epoch ? _console_element_label(p_record.node, p_record.generation) : String();
	if (!e.element.is_empty()) {
		e.node = p_record.node;
		e.generation = p_record.generation;
	}
	const String function = String(p_record.function);
	e.handler = p_record.kind == HtmlConsole::Scope::INLINE ? vformat("%s=\"%s\" (%s in %s)", String(p_record.attribute), p_record.method_text.strip_edges(), function, p_record.file) : vformat("listener of '%s': %s in %s", p_record.event_type, function, p_record.file);
	if (p_record.kind == HtmlConsole::Scope::INLINE && p_record.epoch == epoch && !base_path.is_empty()) {
		HtmlConsole::Frame f;
		f.function = String(p_record.attribute);
		f.file = base_path;
		f.line = _console_attribute_line(p_record.node, p_record.attribute);
		e.stack.push_back(f);
	}
	e.note = vformat("This ran after the handler's `await`, when no event was being handled. The engine does not say which call it belongs to: it is matched to the latest '%s' that started '%s' in %s.", p_record.event_type, function, p_record.file);
	console.add(e);
}

// A handler's call returned an object: when it is a coroutine (the handler awaited), remember who started it.
void HtmlView::_console_note_returned(const Variant &p_returned, const HtmlEvent *p_event, HtmlConsole::Scope::Kind p_kind, const void *p_handler, Object *p_target, const StringName &p_method) {
	Object *state = p_returned.get_validated_object(); // (a handler can return an object it freed)
	if (!state || state->get_class_name() != SNAME("GDScriptFunctionState") || !p_target || !p_event) {
		return;
	}
	HtmlConsole::AwaitRecord r;
	r.view = get_instance_id();
	r.state = state->get_instance_id();
	r.target = p_target->get_instance_id();
	r.function = p_method;
	int line = 0;
	html_ui_script_method_location(p_target, p_method, r.file, line);
	if (r.file.is_empty()) {
		return;
	}
	r.kind = p_kind;
	if (p_kind == HtmlConsole::Scope::INLINE && p_handler) {
		const OnHandler *h = static_cast<const OnHandler *>(p_handler);
		r.attribute = h->attribute;
		r.method_text = h->method;
	}
	r.event_type = p_event->type;
	r.node = p_event->current_target;
	r.generation = p_event->current_target_generation;
	r.epoch = epoch;
	HtmlConsole::note_await(r);
}

void HtmlView::_console_font_failures() {
	for (const FontDisplay::Failure &f : font_display.failures) {
		report_problem(HtmlConsole::LEVEL_WARNING, f.sheet, f.line, 0, INVALID_NODE, String(), f.text, "Check the url() of the @font-face rule: the file must exist and be a .ttf, .otf, .woff or .woff2 font Godot can read.");
	}
	font_display.failures.clear();
}

void HtmlView::console_page_entry(HtmlConsole::Level p_level, const String &p_text, const String &p_file, int p_line, NodeId p_node) {
	HtmlConsole::Entry e;
	e.level = p_level;
	e.origin = HtmlConsole::ORIGIN_PAGE;
	e.text = p_text;
	e.epoch = epoch;
	if (p_node != INVALID_NODE && dom.is_alive(p_node)) {
		e.element = _console_element_label(p_node, dom.get(p_node).generation);
		e.node = p_node;
		e.generation = dom.get(p_node).generation;
	}
	HtmlConsole::Frame f;
	f.file = p_file;
	f.line = p_line;
	if (!f.file.is_empty()) {
		e.stack.push_back(f);
	}
	console.add(e);
}

bool HtmlView::source_place(NodeId p_node, const StringName &p_attribute, int &r_line, int &r_column) const {
	r_line = 0;
	r_column = 0;
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return false;
	}
	const HtmlUI::Node &node = dom.get(p_node);
	int begin = -1;
	if (p_attribute == StringName()) {
		if (node.type != NODE_ELEMENT || !dom.get_start_tag_span(p_node).is_valid()) {
			return false;
		}
		begin = dom.get_start_tag_span(p_node).begin;
		const String tag = String(node.tag);
		if (begin < 0 || begin + 1 + tag.length() > html_source.length() || html_source[begin] != '<' || html_source.substr(begin + 1, tag.length()).nocasecmp_to(tag) != 0) {
			return false; // the offsets are into some other text
		}
	} else {
		for (uint32_t k = 0; k < node.attributes.size(); k++) {
			const Attribute &a = node.attributes[k];
			const SourceSpan value_span = dom.get_attribute_value_span(p_node, k);
			if (a.name != p_attribute || !value_span.is_valid()) {
				continue;
			}
			if (value_span.begin < 0 || value_span.end > html_source.length() || html_source.substr(value_span.begin, value_span.end - value_span.begin) != a.value) {
				return false;
			}
			begin = value_span.begin;
			break;
		}
		if (begin < 0) {
			return false;
		}
	}
	css_offset_to_line_column(html_source, begin, r_line, r_column);
	return r_line > 0;
}

void HtmlView::report_problem(HtmlConsole::Level p_level, const String &p_file, int p_line, int p_column, NodeId p_node, const String &p_subject, const String &p_what, const String &p_fix) {
	const String file = p_file.is_empty() ? base_path : p_file;
	const uint64_t before = console.get_next_serial();
	String entry_text = p_subject.is_empty() ? p_what : p_subject + ": " + p_what;
	if (!p_fix.is_empty()) {
		entry_text += " " + p_fix;
	}
	console_page_entry(p_level, entry_text, file, p_line, p_node);
	if (console.get_next_serial() == before) {
		return; // a repeat: the console has counted it, the log told it once
	}
	const String text = html_author_message(file, p_line, p_column, p_subject, p_what, p_fix);
	HtmlConsole::OwnPrint own;
	if (bindings.get_preview()) {
		print_verbose(text);
	} else if (p_level == HtmlConsole::LEVEL_ERROR) {
		ERR_PRINT(text);
	} else {
		WARN_PRINT(text);
	}
}
