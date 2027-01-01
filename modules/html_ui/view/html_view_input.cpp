/**************************************************************************/
/*  html_view_input.cpp                                                   */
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

// HtmlView, part two: DOM events, focus, spatial navigation, scrolling and form controls.

#include "../dom/html_message.h"
#include "../language/lang_problems.h"
#include "../layout/transform_context.h"
#include "html_mods_sandbox.h"
#include "html_view.h"

#include "core/input/input.h"
#include "core/input/input_map.h"
#include "core/math/expression.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "scene/main/node.h"

#include "modules/html_ui/view/html_motion.h"

using namespace HtmlUI;

static const char *const ACTION_ACCEPT_NAME = "ui_accept";

namespace {
struct Names {
	AttrName a{ "a" }, button{ "button" }, input{ "input" }, select{ "select" }, textarea{ "textarea" }, summary{ "summary" }, label{ "label" }, form{ "form" };
	AttrName href{ "href" }, tabindex{ "tabindex" }, disabled{ "disabled" }, checked{ "checked" }, type{ "type" }, name{ "name" }, value{ "value" }, id{ "id" }, for_attr{ "for" }, contenteditable{ "contenteditable" };
};
const Names &names() {
	static Names n;
	return n;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Listeners and dispatch (DOM Standard section 2.9)

void HtmlView::add_listener(NodeId p_node, const StringName &p_type, const Callable &p_callable, bool p_capture) {
	Vector<Listener> &list = listeners[p_node];
	for (const Listener &l : list) {
		if (l.type == p_type && l.capture == p_capture && l.callable == p_callable) {
			return; // addEventListener ignores an identical registration
		}
	}
	Listener l;
	l.type = p_type;
	l.callable = p_callable;
	l.capture = p_capture;
	list.push_back(l);
	listener_counts[p_type]++;
}

void HtmlView::remove_listener(NodeId p_node, const StringName &p_type, const Callable &p_callable, bool p_capture) {
	HashMap<NodeId, Vector<Listener>>::Iterator it = listeners.find(p_node);
	if (!it) {
		return;
	}
	Vector<Listener> &list = it->value;
	for (int i = 0; i < list.size(); i++) {
		if (list[i].type == p_type && list[i].capture == p_capture && list[i].callable == p_callable) {
			list.remove_at(i);
			int *count = listener_counts.getptr(p_type);
			if (count && --(*count) <= 0) {
				listener_counts.erase(p_type);
			}
			return;
		}
	}
}

bool HtmlView::_has_listener(NodeId p_node, const Listener &p_listener) const {
	HashMap<NodeId, Vector<Listener>>::ConstIterator it = listeners.find(p_node);
	if (!it) {
		return false;
	}
	for (const Listener &l : it->value) {
		if (l.type == p_listener.type && l.capture == p_listener.capture && l.callable == p_listener.callable) {
			return true;
		}
	}
	return false;
}

const HtmlView::EventNames &HtmlView::_event_names(const StringName &p_type) {
	HashMap<StringName, EventNames>::Iterator it = event_names.find(p_type);
	if (!it) {
		if (event_names.size() >= 256) {
			event_names.clear(); // (script-made types are the only ones that can grow it)
		}
		EventNames names;
		names.type = p_type;
		names.on_attr = StringName("on:" + String(p_type).to_lower());
		it = event_names.insert(p_type, names);
	}
	return it->value;
}

void HtmlView::_drop_listeners(NodeId p_node) {
	HashMap<NodeId, Vector<Listener>>::Iterator it = listeners.find(p_node);
	if (!it) {
		return;
	}
	for (const Listener &l : it->value) {
		int *count = listener_counts.getptr(l.type);
		if (count && --(*count) <= 0) {
			listener_counts.erase(l.type);
		}
	}
	listeners.erase(p_node);
}

bool HtmlView::_event_wanted(const StringName &p_type) {
	if (has_connections(SNAME("html_event"))) {
		return true;
	}
	if (listener_counts.has(p_type)) {
		return true; // a listener on any element, capturing or not
	}
	return script_handlers_enabled && dom.has_seen_on_attributes() && dom.has_seen_on_attribute(_event_names(p_type).on_attr);
}

Ref<HtmlEvent> HtmlView::_new_event(const String &p_type, NodeId p_target, bool p_bubbles, bool p_cancelable) const {
	events_made++;
	Ref<HtmlEvent> ev;
	ev.instantiate();
	ev->view_id = get_instance_id();
	ev->type = p_type;
	ev->bubbles = p_bubbles;
	ev->cancelable = p_cancelable;
	ev->player = active_player;
	if (p_target != INVALID_NODE && dom.is_alive(p_target)) {
		ev->target = p_target;
		ev->target_generation = dom.get(p_target).generation;
	}
	return ev;
}

// " on button#buy" for a message about an event, or nothing when the element is gone.
String HtmlView::_event_target_suffix(const HtmlEvent *p_event) const {
	const String label = p_event ? _console_element_label(p_event->target, p_event->target_generation) : String();
	return label.is_empty() ? String() : " on " + label;
}

void HtmlView::_call_listener(const Callable &p_callable, const Ref<HtmlEvent> &p_event) {
	if (!p_callable.is_valid()) {
		// A listener whose object was freed (or that lost its method) stays in the list and does nothing: the console says so every time, the engine once.
		Object *object = p_callable.get_object();
		const String reason = p_callable.is_null() ? String("the listener is a null Callable.") : (object ? vformat("the listener's object (%s) has no method '%s' any more.", object->get_class(), String(p_callable.get_method())) : vformat("the listener's object (id %d) was freed, so its method '%s' cannot be called.", (int64_t)p_callable.get_object_id(), String(p_callable.get_method())));
		if (_console_handler_failure(p_event.ptr(), HtmlConsole::Scope::LISTENER, &p_callable, HtmlConsole::LEVEL_ERROR, reason)) {
			HtmlConsole::OwnPrint own;
			WARN_PRINT(html_author_message(base_path, 0, 0, vformat("listener of '%s'%s", p_event->type, _event_target_suffix(p_event.ptr())), vformat("the event was not handled: %s", reason), "Remove the listener (remove_event_listener) before freeing its object, or keep the object alive while the page is."));
		}
		return;
	}
	Variant arg = p_event;
	const Variant *args[1] = { &arg };
	Callable::CallError ce;
	Variant ret;
	bool valid = false;
	const int argc = p_callable.get_argument_count(&valid);
	{
		// A script error in the handler (which the call still reports as OK) is told to the console as this event's, by the engine's error callback.
		HtmlConsole::Scope scope(get_instance_id(), p_event.ptr(), HtmlConsole::Scope::LISTENER, &p_callable);
		if (valid && argc == 0) {
			p_callable.callp(nullptr, 0, ret, ce);
		} else {
			p_callable.callp(args, 1, ret, ce);
		}
	}
	if (ce.error != Callable::CallError::CALL_OK) {
		const String text = Variant::get_callable_error_text(p_callable, args, 1, ce);
		_console_handler_failure(p_event.ptr(), HtmlConsole::Scope::LISTENER, &p_callable, HtmlConsole::LEVEL_ERROR, vformat("calling the listener failed: %s", text));
		HtmlConsole::OwnPrint own;
		String file;
		int line = 0;
		if (Object *target = p_callable.get_object()) {
			html_ui_script_method_location(target, p_callable.get_method(), file, line);
		}
		ERR_PRINT(html_author_message(file.is_empty() ? base_path : file, line, 0, vformat("listener of '%s'%s", p_event->type, _event_target_suffix(p_event.ptr())), vformat("calling %s failed: %s", String(p_callable.get_method()), text), "A listener gets the HtmlEvent as its one argument, or none: check the method's parameters."));
	} else if (ret.get_type() == Variant::OBJECT) {
		_console_note_returned(ret, p_event.ptr(), HtmlConsole::Scope::LISTENER, &p_callable, p_callable.get_object(), p_callable.get_method());
	}
}

// Splits `a.b[0].method` at its last `.` outside brackets and quotes: r_receiver `a.b[0]`, r_method `method`. No such dot: the whole
// text is the method and r_receiver is empty.
static void split_receiver(const String &p_callee, String &r_receiver, String &r_method) {
	int depth = 0;
	char32_t quote = 0;
	int dot = -1;
	for (int i = 0; i < p_callee.length(); i++) {
		const char32_t c = p_callee[i];
		if (quote) {
			if (c == '\\') {
				i++;
			} else if (c == quote) {
				quote = 0;
			}
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '(' || c == '[' || c == '{') {
			depth++;
		} else if (c == ')' || c == ']' || c == '}') {
			depth = MAX(0, depth - 1);
		} else if (c == '.' && depth == 0) {
			dot = i;
		}
	}
	if (dot < 0) {
		r_receiver = String();
		r_method = p_callee.strip_edges();
		return;
	}
	r_receiver = p_callee.substr(0, dot).strip_edges();
	r_method = p_callee.substr(dot + 1).strip_edges();
}

// `method`, `method()` or `method(3, 2.5, "text", true)`: the literals are passed first, then the event when the method takes
// one more parameter than there are literals. Anything else between the commas is an expression for the row and the model
// (`select(item.id)`, `remove($index)`): r_expressions holds its text at that position, and r_args the text as a fallback.
// The method may be called on something: `gm.load_scene("x")` (an autoload), `%Menu.open()` (a unique node), `get_tree().quit()`,
// `items.clear()`; r_receiver is the text before the method's dot. The call is the last top-level `(...)`, so a receiver may
// itself contain calls.
void HtmlUI::html_ui_parse_on_value(const String &p_text, String &r_method, String &r_receiver, Vector<Variant> &r_args, Vector<String> &r_expressions) {
	const String text = p_text.strip_edges();
	int open = -1;
	{
		int depth = 0;
		char32_t quote = 0;
		for (int i = 0; i < text.length(); i++) {
			const char32_t c = text[i];
			if (quote) {
				if (c == '\\') {
					i++;
				} else if (c == quote) {
					quote = 0;
				}
			} else if (c == '"' || c == '\'') {
				quote = c;
			} else if (c == '(' || c == '[' || c == '{') {
				if (c == '(' && depth == 0) {
					open = i;
				}
				depth++;
			} else if (c == ')' || c == ']' || c == '}') {
				depth = MAX(0, depth - 1);
			}
		}
	}
	if (open < 0 || !text.ends_with(")")) {
		split_receiver(text, r_receiver, r_method);
		return;
	}
	split_receiver(text.substr(0, open), r_receiver, r_method);
	const String inner = text.substr(open + 1, text.length() - open - 2);
	String current;
	char32_t quote = 0;
	int depth = 0; // commas inside (), [] and {} belong to an expression
	Vector<String> parts;
	for (int i = 0; i < inner.length(); i++) {
		const char32_t c = inner[i];
		if (quote) {
			current += String::chr(c);
			if (c == '\\' && i + 1 < inner.length()) {
				current += String::chr(inner[++i]);
			} else if (c == quote) {
				quote = 0;
			}
		} else if (c == '"' || c == '\'') {
			quote = c;
			current += String::chr(c);
		} else if (c == ',' && depth == 0) {
			parts.push_back(current);
			current = String();
		} else if (c == '(' || c == '[' || c == '{') {
			depth++;
			current += String::chr(c);
		} else if (c == ')' || c == ']' || c == '}') {
			depth = MAX(0, depth - 1);
			current += String::chr(c);
		} else {
			current += String::chr(c);
		}
	}
	if (!current.strip_edges().is_empty() || !parts.is_empty()) {
		parts.push_back(current);
	}
	for (const String &raw : parts) {
		const String t = raw.strip_edges();
		if (t.length() >= 2 && (t[0] == '"' || t[0] == '\'') && t[t.length() - 1] == t[0]) {
			r_args.push_back(t.substr(1, t.length() - 2).replace("\\'", "'").replace("\\\"", "\""));
		} else if (t == "true") {
			r_args.push_back(true);
		} else if (t == "false") {
			r_args.push_back(false);
		} else if (t == "null") {
			r_args.push_back(Variant());
		} else if (t.is_valid_int()) {
			r_args.push_back(t.to_int());
		} else if (t.is_valid_float()) {
			r_args.push_back(t.to_float());
		} else {
			r_args.push_back(t);
			r_expressions.resize(r_args.size());
			r_expressions.write[r_args.size() - 1] = t;
			continue;
		}
		if (!r_expressions.is_empty()) {
			r_expressions.resize(r_args.size());
		}
	}
	if (!r_expressions.is_empty()) {
		r_expressions.resize(r_args.size());
	}
}

// Where an on:* method is looked for, first hit wins: the script of the component whose template the element is in, the view's
// own script, the scene owner's (as a signal connected in the editor would reach it), then the models: the nearest model set on an
// element around it, then HtmlView.model. The models come last so a handler that worked before keeps its target.
Object *HtmlView::_find_on_target(NodeId p_node, const StringName &p_method, bool &r_via_model, StringName *r_resolved) {
	if (r_resolved) {
		*r_resolved = p_method;
	}
	if (Object *found = _find_on_target_exact(p_node, p_method, r_via_model)) {
		return found;
	}
	// A C# method is named in PascalCase (`SelectItem`), the page's `on:click="select_item"` is the GDScript spelling: when nothing has
	// the name as written, the PascalCase form of it is looked for too (task 642). The name as written always wins.
	const String written = String(p_method);
	if (!written.is_empty() && is_ascii_lower_case(written[0])) {
		const StringName pascal_name = StringName(written.to_pascal_case());
		if (pascal_name != p_method) {
			if (Object *found = _find_on_target_exact(p_node, pascal_name, r_via_model)) {
				if (r_resolved) {
					*r_resolved = pascal_name;
				}
				return found;
			}
		}
	}
	return nullptr;
}

Object *HtmlView::_find_on_target_exact(NodeId p_node, const StringName &p_method, bool &r_via_model) {
	r_via_model = false;
	if (Object *c = components.find_handler_object(p_node, p_method)) {
		return c;
	}
	if (get_script_instance() && get_script_instance()->has_method(p_method)) {
		return this;
	}
	// A confined mod's page reaches what it was handed (the view and its model), not the scene the view happens to be in.
	if (Node *owner = get_owner(); !mod_page_confined && owner && owner->get_script_instance() && owner->get_script_instance()->has_method(p_method)) {
		return owner;
	}
	if (Object *m = bindings.find_model_method(*this, p_node, p_method)) {
		r_via_model = true;
		return m;
	}
	return nullptr;
}

HtmlView::OnHandler *HtmlView::_get_on_handler(NodeId p_node, const StringName &p_attr, const String &p_method) {
	HashMap<StringName, OnHandler> &per_node = on_handlers[p_node];
	HashMap<StringName, OnHandler>::Iterator it = per_node.find(p_attr);
	if (it && it->value.method == p_method && !it->value.via_model && it->value.callable.is_valid()) {
		return &it->value;
	}
	// A handler found on a model, or not found yet, only has its target looked for again: that is done in place, with no copy (task 721).
	OnHandler fresh;
	const bool known = it && it->value.method == p_method;
	OnHandler &h = known ? it->value : fresh;
	if (!known) {
		h.method = p_method;
		h.attribute = p_attr;
		String method_text;
		html_ui_parse_on_value(p_method, method_text, h.receiver, h.literal_args, h.arg_expressions);
		h.method_name = StringName(method_text);
	}
	OnHandler *result = known ? &it->value : nullptr;
	const auto stored = [&]() -> OnHandler * {
		if (result) {
			return result;
		}
		per_node[p_attr] = fresh;
		return &per_node[p_attr];
	};
	if (!h.receiver.is_empty()) {
		// `gm.load_scene(...)`: the receiver is evaluated when the event fires (_call_on_handler), as what it names may come later.
		h.callable = Callable();
		h.object = ObjectID();
		h.via_model = false;
		return stored();
	}
	bool via_model = false;
	StringName method = h.method_name;
	Object *target = _find_on_target(p_node, method, via_model, &method);
	if (target) {
		h.method_name = method; // the C# spelling when that is what was found
		h.callable = Callable(target, method);
		h.object = target->get_instance_id();
		h.via_model = via_model;
		h.target_freed = false;
	} else {
		if (h.object.is_valid() && !ObjectDB::get_instance(h.object)) {
			h.target_freed = true; // it was found on an object that is gone now
		}
		h.callable = Callable();
		h.object = ObjectID();
		h.via_model = false;
		if (!h.warned) {
			h.warned = true;
			int line = 0, column = 0;
			source_place(p_node, p_attr, line, column);
			// (The console has this handler already: an entry per event, from _console_no_handler(). The load check may have told it.)
			if (!(rare.is_made() && rare->reported_handlers.has(_unresolved_handler_key(p_node, p_attr, p_method)))) {
				String what, fix;
				_unresolved_handler_texts(p_node, method, what, fix);
				WARN_PRINT(html_author_message(base_path, line, column, vformat("%s=\"%s\"", String(p_attr), p_method), what, fix));
			}
		}
	}
	return stored();
}

// ---------------------------------------------------------------------------------------------------------------------
// The load check of on:* handlers (task 637)

static void append_script_method_names(Object *p_object, Vector<String> &r_names) {
	if (!p_object) {
		return;
	}
	if (ScriptInstance *si = p_object->get_script_instance()) {
		List<MethodInfo> methods;
		si->get_method_list(&methods);
		for (const MethodInfo &m : methods) {
			if (!r_names.has(String(m.name))) {
				r_names.push_back(String(m.name));
			}
		}
	}
}

void HtmlView::_unresolved_handler_texts(NodeId p_node, const StringName &p_method, String &r_what, String &r_fix) {
	r_what = vformat("no such method '%s' on the component's script, the view's script, its scene owner or a model, so this handler does nothing.", String(p_method));
	// The methods a handler here could have named, for the nearest one.
	Vector<String> names;
	append_script_method_names(components.get_scope_object(p_node), names);
	append_script_method_names(this, names);
	append_script_method_names(get_owner(), names);
	if (dom.is_alive(p_node)) {
		for (NodeId n = dom.get(p_node).parent; n != INVALID_NODE; n = dom.get(n).parent) {
			if (bindings.has_node_models()) {
				append_script_method_names(bindings.get_node_model(n).get_validated_object(), names);
			}
		}
	}
	append_script_method_names(bindings.get_model().get_validated_object(), names);
	const Vector<String> nearest = lang_nearest_names(String(p_method), names, 1);
	if (nearest.is_empty()) {
		r_fix = vformat("Add func %s(event) to the script of the view (or of the scene that owns it), or check the spelling.", String(p_method));
	} else {
		r_fix = vformat("Did you mean '%s'? Otherwise add func %s(event) to the script of the view (or of the scene that owns it).", nearest[0], String(p_method));
	}
}

// What names one on:* attribute in the page's source, so that clones of it (list rows, the instances of a component) are one problem.
String HtmlView::_unresolved_handler_key(NodeId p_node, const StringName &p_attr, const String &p_method_text) const {
	int line = 0, column = 0;
	source_place(p_node, p_attr, line, column);
	return line > 0 ? vformat("%s|%s|%d:%d", String(p_attr), p_method_text, line, column) : vformat("%s|%s|%s", String(p_attr), p_method_text, dom.is_alive(p_node) ? String(dom.get(p_node).tag) : String());
}

void HtmlView::schedule_handler_check() {
#ifdef DEBUG_ENABLED
	if (!handlers_due && script_handlers_enabled && dom.has_seen_on_attributes()) {
		handlers_due = true;
		queue_update();
	}
#endif
}

// Every `on:<event>="method"` of the page names a method some receiver has: the component's script, the view's, the scene owner's, a model.
// A typo is told once, here, instead of when the first player clicks. A receiver that is only given later (a model set from script, the
// scene owner before the view is in the tree) cannot be known: with none in sight the miss is print_verbose, and the check runs again
// when a model is set or the page is loaded again. A handler that names its receiver (`gm.go()`) is read when the event fires.
void HtmlView::_check_handlers() {
	handlers_due = false;
#ifdef DEBUG_ENABLED
	if (!script_handlers_enabled || bindings.get_preview() || !dom.has_seen_on_attributes()) {
		return; // (the editor's preview and --html-check have no script to ask)
	}
	// Is there something a handler could be on, that is done being set? A page with bindings and no model yet is waiting for one.
	Node *owner = get_owner();
	const bool receivers = get_script_instance() || (owner && owner->get_script_instance()) || bindings.get_model().get_type() != Variant::NIL || bindings.has_node_models();
	const bool waiting_for_model = bindings.get_model().get_type() == Variant::NIL && bindings.get_binding_count() > 0 && !bindings.has_node_models();
	HashSet<String> told_now;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		const HtmlUI::Node &node = dom.get(n);
		if (node.type != NODE_ELEMENT) {
			continue;
		}
		for (const Attribute &a : node.attributes) {
			if (!dom.has_seen_on_attribute(a.name) || !String(a.name).begins_with("on:") || a.value.strip_edges().is_empty()) {
				continue;
			}
			String method_text, receiver;
			Vector<Variant> args;
			Vector<String> expressions;
			html_ui_parse_on_value(a.value, method_text, receiver, args, expressions);
			if (!receiver.is_empty() || method_text.is_empty()) {
				continue;
			}
			const StringName method(method_text);
			bool via_model = false;
			if (_find_on_target(n, method, via_model)) {
				continue;
			}
			const String key = _unresolved_handler_key(n, a.name, a.value);
			if (told_now.has(key) || (rare.is_made() && rare->reported_handlers.has(key))) {
				continue;
			}
			told_now.insert(key);
			String what, fix;
			_unresolved_handler_texts(n, method, what, fix);
			int line = 0, column = 0;
			source_place(n, a.name, line, column);
			const String subject = vformat("%s=\"%s\"", String(a.name), a.value);
			if (!(receivers || components.get_scope_object(n)) || waiting_for_model) {
				print_verbose(html_author_message(base_path, line, column, subject, what + " (Not checked yet: nothing the handler could be on is set.)", String()));
				continue;
			}
			rare.make().reported_handlers.insert(key);
			report_problem(HtmlConsole::LEVEL_WARNING, base_path, line, column, n, subject, what, fix);
		}
	}
#endif
}

// Whether the event may go into parameter p_index of the method: untyped, or typed as an object class HtmlEvent is (HtmlEvent,
// RefCounted, Object). True when the method's parameters are not known, as before parameter types were looked at.
static bool event_fits_parameter(const Variant &p_receiver, const StringName &p_method, int p_index) {
	Object *object = p_receiver.get_validated_object();
	if (!object) {
		const Variant::Type type = p_receiver.get_type();
		if (!Variant::has_builtin_method(type, p_method) || p_index >= Variant::get_builtin_method_argument_count(type, p_method)) {
			return true;
		}
		const Variant::Type t = Variant::get_builtin_method_argument_type(type, p_method, p_index);
		return t == Variant::NIL || t == Variant::OBJECT;
	}
	MethodInfo info;
	bool found = false;
	for (Ref<Script> s = object->get_script(); s.is_valid() && !found; s = s->get_base_script()) {
		if (s->has_method(p_method)) {
			info = s->get_method_info(p_method);
			found = true;
		}
	}
	if (!found) {
		found = ClassDB::get_method_info(object->get_class_name(), p_method, &info);
	}
	if (!found || p_index >= info.arguments.size()) {
		return true;
	}
	const PropertyInfo &argument = info.arguments[p_index];
	if (argument.type == Variant::NIL) {
		return true;
	}
	if (argument.type != Variant::OBJECT) {
		return false;
	}
	return argument.class_name == StringName() || ClassDB::is_parent_class("HtmlEvent", argument.class_name);
}

Vector<Object *> HtmlView::_handler_fallback_bases() {
	Vector<Object *> bases;
	bases.push_back(this);
	if (Node *owner = get_owner(); owner && !mod_page_confined) {
		bases.push_back(owner);
	}
	return bases;
}

// What `gm` in `gm.load_scene()` is: `%Name` (and what follows it) is a scene-unique node of the view's scene or its owner's;
// anything else is an expression read like a handler argument (rows, `$event`, the model, autoloads and engine singletons), then
// on the view and its scene owner as `self` (`get_tree()`, a member of the view's script).
bool HtmlView::_resolve_handler_receiver(const OnHandler &p_handler, const Ref<HtmlEvent> &p_event, const Vector<Object *> &p_bases, Variant &r_receiver, String &r_error) {
	const String &text = p_handler.receiver;
	if (text.begins_with("%")) {
		if (limits.sandbox) {
			sandbox_blocked("node:" + text, vformat("'%s' names a node of the game's scene, which a sandboxed page may not reach.", text));
			r_error = "a sandboxed page may not reach the game's scene.";
			return false;
		}
		int end = 1;
		while (end < text.length() && (is_unicode_identifier_continue(text[end]))) {
			end++;
		}
		const String head = text.substr(0, end);
		Node *node = get_node_or_null(NodePath(head));
		if (!node && get_owner()) {
			node = get_owner()->get_node_or_null(NodePath(head));
		}
		if (!node) {
			r_error = vformat("there is no node %s in the view's scene.", head);
			return false;
		}
		const String rest = text.substr(end).strip_edges();
		if (rest.is_empty()) {
			r_receiver = node;
			return true;
		}
		// The text after the name is parsed once per handler (task 721); one that is running parses its own.
		Ref<Expression> expression = p_handler.receiver_rest_busy ? Ref<Expression>() : p_handler.receiver_rest;
		if (expression.is_null()) {
			expression.instantiate();
			if (expression->parse("self" + rest) != OK) {
				r_error = expression->get_error_text();
				return false;
			}
			if (!p_handler.receiver_rest_busy) {
				p_handler.receiver_rest = expression;
			}
		}
		const bool outer = !p_handler.receiver_rest_busy && expression == p_handler.receiver_rest;
		if (outer) {
			p_handler.receiver_rest_busy = true;
		}
		r_receiver = expression->execute(Array(), node, false, false);
		if (outer) {
			p_handler.receiver_rest_busy = false;
		}
		if (expression->has_execute_failed()) {
			r_error = expression->get_error_text();
			return false;
		}
		return true;
	}
	bool unavailable = false;
	const Variant event_value = p_event;
	if (!bindings.evaluate_at(*this, p_event->current_target, text, r_receiver, r_error, unavailable, &event_value, p_bases)) {
		if (unavailable) {
			r_error = vformat("`%s` is not a model member, an autoload (outside the running game autoloads are not there), an engine singleton, or a member of the view or its scene owner.", text);
		}
		return false;
	}
	return true;
}

void HtmlView::_call_on_handler(const OnHandler &p_handler, const Ref<HtmlEvent> &p_event) {
	// What the handler does that the engine prints (a script error, a warning of a method it calls) is this event's, until this returns.
	HtmlConsole::Scope scope(get_instance_id(), p_event.ptr(), HtmlConsole::Scope::INLINE, &p_handler);
	// The console is told every time; the engine's own warning stays one per handler, printed after the console has the entry.
	const auto fail = [&](const String &p_reason, bool p_print) {
		_console_handler_failure(p_event.ptr(), HtmlConsole::Scope::INLINE, &p_handler, HtmlConsole::LEVEL_ERROR, p_reason);
		if (p_print && !p_handler.warned) {
			p_handler.warned = true;
			HtmlConsole::OwnPrint own;
			bindings.report_attribute_error(*this, p_event->current_target, p_handler.attribute, p_reason);
		}
	};
	// What an expression of this handler may fall back on: made once per call, and only when the handler has an expression.
	Vector<Object *> bases;
	bool any_expression = !p_handler.receiver.is_empty();
	for (int i = 0; i < p_handler.arg_expressions.size() && !any_expression; i++) {
		any_expression = !p_handler.arg_expressions[i].is_empty();
	}
	if (any_expression) {
		bases = _handler_fallback_bases();
	}
	Variant receiver;
	if (!p_handler.receiver.is_empty()) {
		String error;
		if (!_resolve_handler_receiver(p_handler, p_event, bases, receiver, error)) {
			fail(vformat("the target `%s` failed: %s", p_handler.receiver, error), true);
			return;
		}
	} else {
		Object *target = ObjectDB::get_instance(p_handler.object);
		if (!target) {
			fail(vformat("the object that had the method '%s' was freed.", String(p_handler.method_name)), false);
			return;
		}
		receiver = target;
	}
	bool valid = false;
	int argc = 0;
	Object *receiver_object = receiver.get_validated_object();
	if (receiver_object) {
		if (!p_handler.receiver.is_empty() && !receiver_object->has_method(p_handler.method_name)) {
			fail(vformat("`%s` (%s) has no method '%s'.", p_handler.receiver, receiver_object->get_class(), String(p_handler.method_name)), true);
			return;
		}
		argc = receiver_object->get_method_argument_count(p_handler.method_name, &valid);
	} else {
		const Variant::Type type = receiver.get_type();
		if (type == Variant::NIL || type == Variant::OBJECT || !Variant::has_builtin_method(type, p_handler.method_name)) {
			fail(vformat("`%s` is a %s, which has no method '%s'.", p_handler.receiver, type == Variant::OBJECT ? String("freed object") : Variant::get_type_name(type), String(p_handler.method_name)), true);
			return;
		}
		argc = Variant::get_builtin_method_argument_count(type, p_handler.method_name);
		valid = !Variant::is_builtin_method_vararg(type, p_handler.method_name);
	}
	const int literals = p_handler.literal_args.size();
	// The event goes after the literals when the method takes one more, and that parameter can hold it (untyped, or an object class
	// HtmlEvent is): `gm.load_scene(scene)` leaves a typed `fade: float = 1.0` to its default.
	// Whether it can hold it comes from the method's parameter list, which costs several allocations to read; for an object it is worked out
	// once, and again when the object, its script instance, the argument count or the attribute changes (task 721). The argument count
	// is asked every time (it is a look-up), so a script reloaded with another count is seen at once; one reloaded with the same count
	// and another parameter type is seen when the object's script instance is made again.
	bool pass_event = false;
	if (!valid) {
		pass_event = literals == 0;
	} else if (argc <= literals) {
		pass_event = false;
	} else if (receiver_object) {
		const void *receiver_script = receiver_object->get_script_instance();
		if (p_handler.shape_object == receiver_object->get_instance_id() && p_handler.shape_script == receiver_script && p_handler.shape_argc == argc && p_handler.shape_literals == literals) {
			pass_event = p_handler.shape_pass_event;
		} else {
			pass_event = event_fits_parameter(receiver, p_handler.method_name, literals);
			p_handler.shape_object = receiver_object->get_instance_id();
			p_handler.shape_script = receiver_script;
			p_handler.shape_argc = argc;
			p_handler.shape_literals = literals;
			p_handler.shape_pass_event = pass_event;
		}
	} else {
		pass_event = event_fits_parameter(receiver, p_handler.method_name, literals);
	}
	// The arguments sit on the stack for the usual handler (a few arguments): nothing is allocated to call it.
	constexpr int STACK_ARGS = 8;
	const int total = literals + (pass_event ? 1 : 0);
	Variant stack_values[STACK_ARGS];
	const Variant *stack_ptrs[STACK_ARGS];
	Vector<Variant> heap_values;
	Vector<const Variant *> heap_ptrs;
	Variant *values = stack_values;
	const Variant **ptrs = stack_ptrs;
	if (total > STACK_ARGS) {
		heap_values.resize(total);
		heap_ptrs.resize(total);
		values = heap_values.ptrw();
		ptrs = heap_ptrs.ptrw();
	}
	for (int i = 0; i < literals; i++) {
		values[i] = p_handler.literal_args[i];
	}
	for (int i = 0; i < p_handler.arg_expressions.size() && i < literals; i++) {
		const String &expression = p_handler.arg_expressions[i];
		if (expression.is_empty()) {
			continue;
		}
		Variant value;
		String error;
		bool unavailable = false;
		const Variant event_value = p_event;
		if (bindings.evaluate_at(*this, p_event->current_target, expression, value, error, unavailable, &event_value, bases)) {
			values[i] = value;
			continue;
		}
		// A bare word that is no variable here is the text itself, as handlers took it before expressions.
		bool bare = !expression.is_empty();
		for (int j = 0; j < expression.length() && bare; j++) {
			const char32_t c = expression[j];
			bare = c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (j > 0 && c >= '0' && c <= '9');
		}
		if (bare) {
			continue;
		}
		fail(vformat("the argument `%s` failed: %s", expression, unavailable ? String("there is no model to read it from.") : error), true);
		return; // The handler is not called with an argument that has no value.
	}
	if (pass_event) {
		values[literals] = p_event;
	}
	for (int i = 0; i < total; i++) {
		ptrs[i] = &values[i];
	}
	if (limits.sandbox) {
		// The one place every on:* call is made: what a sandboxed page may call is decided here, whichever way the receiver was found.
		String reason;
		Object *instance = p_handler.receiver.is_empty() ? receiver.get_validated_object() : nullptr; // a bare name: the object that was found
		if (!sandbox_allows_call(receiver, p_handler.method_name, ptrs, total, instance, reason)) {
			const String text = vformat("%s=\"%s\" was not run: %s", String(p_handler.attribute), p_handler.method.strip_edges(), reason);
			sandbox_blocked("call:" + String(p_handler.attribute) + ":" + p_handler.method, text);
			return;
		}
	}
	Callable::CallError ce;
	Variant ret;
	receiver.callp(p_handler.method_name, ptrs, total, ret, ce);
	if (ce.error != Callable::CallError::CALL_OK) {
		Object *target = receiver.get_validated_object();
		const String detail = target ? Variant::get_call_error_text(target, p_handler.method_name, ptrs, total, ce) : Variant::get_call_error_text(p_handler.method_name, ptrs, total, ce);
		const String method = p_handler.method.strip_edges();
		_console_handler_failure(p_event.ptr(), HtmlConsole::Scope::INLINE, &p_handler, HtmlConsole::LEVEL_ERROR, vformat("calling %s failed: %s", method, detail), target, p_handler.method_name);
		HtmlConsole::OwnPrint own;
		int line = 0, column = 0;
		source_place(p_event->current_target, p_handler.attribute, line, column);
		ERR_PRINT(html_author_message(base_path, line, column, vformat("%s=\"%s\"", String(p_handler.attribute), p_handler.method.strip_edges()), vformat("calling %s for '%s' failed%s", method, p_event->type, target ? ": " + detail : String(".")), "Check the arguments the attribute passes against the method's parameters."));
	} else if (ret.get_type() == Variant::OBJECT) {
		_console_note_returned(ret, p_event.ptr(), HtmlConsole::Scope::INLINE, &p_handler, receiver.get_validated_object(), p_handler.method_name);
	}
}

void HtmlView::_invoke_node_listeners(const NodeRef &p_target, const Ref<HtmlEvent> &p_event, const StringName &p_type, const StringName &p_on_attr, int p_phase, bool p_mod_listeners_only, const NodeRef *p_mod_target) {
	// The path was made when the event started. A handler may remove an element and make new ones: the freed slots are reused, so
	// a slot is the same element only while its generation is the one the path saw (the removed one gets no event, the new one at its
	// place gets none either).
	if (!_alive(p_target)) {
		return;
	}
	const NodeId p_node = p_target.id;
	p_event->current_target = p_node;
	p_event->current_target_generation = p_target.generation;
	const StringName &type = p_type;

	// p_phase: 1 = capture listeners only, 2 = at target (capture, then the rest), 3 = bubble (the rest).
	for (int pass = 0; pass < 2; pass++) {
		const bool capture_pass = pass == 0;
		if (capture_pass && p_phase == 3) {
			continue;
		}
		if (!capture_pass && p_phase == 1) {
			continue;
		}
		if (!capture_pass && !p_mod_listeners_only && !dom.get(p_node).inert) {
			// The `on:<type>` attribute is the first non-capturing listener, as if registered when the element was parsed.
			const String *method = script_handlers_enabled && dom.has_seen_on_attribute(p_on_attr) ? dom.get_attribute(p_node, p_on_attr) : nullptr;
			if (method && !method->strip_edges().is_empty()) {
				OnHandler *h = _get_on_handler(p_node, p_on_attr, *method);
				if (h && (h->callable.is_valid() || !h->receiver.is_empty())) {
					_call_on_handler(*h, p_event);
					if (p_event->immediate_propagation_stopped || !_alive(p_target)) {
						return;
					}
				} else if (h) {
					_console_no_handler(*h, p_event);
				}
			}
			// `on:action.ui_accept="_method"`: the same for one action's `action` and `actionup` events.
			if (script_handlers_enabled && !p_event->action.is_empty() && (p_event->type == "action" || p_event->type == "actionup")) {
				const StringName dotted(String(p_on_attr) + "." + p_event->action.to_lower());
				const String *action_method = dom.get_attribute(p_node, dotted);
				if (action_method && !action_method->strip_edges().is_empty()) {
					OnHandler *h = _get_on_handler(p_node, dotted, *action_method);
					if (h && (h->callable.is_valid() || !h->receiver.is_empty())) {
						_call_on_handler(*h, p_event);
						if (p_event->immediate_propagation_stopped || !_alive(p_target)) {
							return;
						}
					} else if (h) {
						_console_no_handler(*h, p_event);
					}
				}
			}
		}
		HashMap<NodeId, Vector<Listener>>::Iterator it = listeners.find(p_node);
		if (!it) {
			continue;
		}
		const Vector<Listener> snapshot = it->value; // listeners may add or remove listeners while running
		for (const Listener &l : snapshot) {
			if (l.type != type || l.capture != capture_pass) {
				continue;
			}
			if (!_has_listener(p_node, l)) {
				continue;
			}
			if (p_mod_listeners_only && !ModSandbox::is_mod_callable(l.callable)) {
				continue;
			}
			// A mod's own listener outside its markup still sees where in it the event happened.
			const NodeId shown = p_event->target;
			const uint32_t shown_generation = p_event->target_generation;
			if (p_mod_target && ModSandbox::is_mod_callable(l.callable)) {
				p_event->target = p_mod_target->id;
				p_event->target_generation = p_mod_target->generation;
			}
			_call_listener(l.callable, p_event);
			p_event->target = shown;
			p_event->target_generation = shown_generation;
			if (p_event->immediate_propagation_stopped) {
				return;
			}
			if (!_alive(p_target)) {
				return;
			}
		}
	}
}

bool HtmlView::dispatch_event(const Ref<HtmlEvent> &p_event, NodeId p_target) {
	return _dispatch(p_event, p_target, INVALID_NODE);
}

bool HtmlView::_is_disabled_control(NodeId p_node) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return false;
	}
	const HtmlUI::Node &n = dom.get(p_node);
	if (n.tag != names().button && n.tag != names().input && n.tag != names().select && n.tag != names().textarea) {
		return false;
	}
	if ((n.state & STATE_DISABLED) || dom.has_attribute(p_node, names().disabled)) {
		return true;
	}
	// In a disabled fieldset, but not in its first legend.
	NodeId below = p_node;
	for (NodeId a = n.parent; a != INVALID_NODE && dom.get(a).type == NODE_ELEMENT; below = a, a = dom.get(a).parent) {
		if (dom.get(a).tag != SNAME("fieldset") || !dom.has_attribute(a, names().disabled)) {
			continue;
		}
		NodeId legend = dom.get(a).first_child;
		while (legend != INVALID_NODE && dom.get(legend).tag != SNAME("legend")) {
			legend = dom.get(legend).next_sibling;
		}
		if (legend == INVALID_NODE || legend != below) {
			return true;
		}
	}
	return false;
}

NodeId HtmlView::_disabled_control_at(NodeId p_node) const {
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		if (_is_disabled_control(n)) {
			return n;
		}
	}
	return INVALID_NODE;
}

// The events that are the player's own doing: these leave a confined mod's markup (see _dispatch()).
static bool is_user_input_event(const String &p_type) {
	static const char *const names[] = { "click", "dblclick", "auxclick", "contextmenu", "wheel", "keydown", "keyup", "keypress", "focus", "blur", "focusin", "focusout",
		"-godot-doubletap", "-godot-long-press", "-godot-swipe", "-godot-pan", "-godot-pinch", "-godot-rotate", "-godot-gesturestart", "-godot-gestureend", nullptr };
	if (p_type.begins_with("pointer") || p_type.begins_with("mouse") || p_type.begins_with("touch")) {
		return true;
	}
	for (int i = 0; names[i]; i++) {
		if (p_type == names[i]) {
			return true;
		}
	}
	return false;
}

bool HtmlView::_dispatch(const Ref<HtmlEvent> &p_event, NodeId p_target, NodeId p_stop) {
	// The listeners and handlers run as themselves, even when a mod's call (focus(), set_checked()) is what fired the event.
	const ModSandbox::HostCall host_call;
	ERR_FAIL_COND_V(p_event.is_null(), false);
	ERR_FAIL_COND_V_MSG(p_target == INVALID_NODE || !dom.is_alive(p_target), false, "Cannot dispatch an event to a removed element.");
	while (dom.get(p_target).internal && dom.get(p_target).parent != INVALID_NODE) {
		p_target = dom.get(p_target).parent; // The parts of a control are not the script's: it sees the control.
	}
	HtmlEvent &ev = **p_event;
	ev.view_id = get_instance_id();
	ev.target = p_target;
	ev.target_generation = dom.get(p_target).generation;
	ev.propagation_stopped = false;
	ev.immediate_propagation_stopped = false;
	ev.dispatched = true;

	// The event path: the target up to the document.
	LocalVector<NodeRef> path;
	for (NodeId n = p_target; n != INVALID_NODE && n != p_stop; n = dom.get(n).parent) {
		path.push_back(_ref(n));
	}
	if (path.is_empty()) {
		return true; // a part of the disabled control itself
	}
	const EventNames &names = _event_names(StringName(ev.type));
	const StringName type = names.type;
	const StringName on_attr = names.on_attr;

	// An event from a confined mod's markup leaves that markup as one from a shadow tree does (task 827): the game's handlers
	// around it get only what the player does (a pointer, a key, focus), with the mod's component as its target. A mod script's
	// own listeners there see everything, as they did.
	uint32_t boundary = path.size(); // The first node of the path that is outside the mod's markup.
	NodeId outer_related = INVALID_NODE;
	if (dom.get(p_target).inert) {
		for (uint32_t i = 0; i < path.size(); i++) {
			if (dom.get(path[i].id).inert) {
				boundary = i + 1;
			}
		}
	}
	const bool leaves = boundary < path.size() && is_user_input_event(ev.type);
	const NodeId inner_related = ev.related_target;
	const uint32_t inner_related_generation = ev.related_target_generation;
	if (boundary < path.size() && inner_related != INVALID_NODE && dom.is_alive(inner_related) && dom.get(inner_related).inert) {
		for (NodeId n = inner_related; n != INVALID_NODE; n = dom.get(n).parent) {
			if (!dom.get(n).inert) {
				outer_related = n;
				break;
			}
		}
	}
	const auto visit = [&](uint32_t p_index, int p_phase) {
		const bool outside = p_index >= boundary;
		const bool retarget = outside && leaves && dom.is_alive(path[boundary].id, path[boundary].generation);
		ev.target = retarget ? path[boundary].id : p_target;
		ev.target_generation = retarget ? path[boundary].generation : path[0].generation;
		if (inner_related != INVALID_NODE) {
			const bool other = retarget && outer_related != INVALID_NODE && dom.is_alive(outer_related);
			ev.related_target = other ? outer_related : inner_related;
			ev.related_target_generation = other ? dom.get(outer_related).generation : inner_related_generation;
		}
		_invoke_node_listeners(path[p_index], p_event, type, on_attr, p_phase, outside && !leaves, retarget ? &path[0] : nullptr);
	};

	// Capture: from the document down to the target's parent.
	ev.event_phase = HtmlEvent::PHASE_CAPTURING;
	for (int i = (int)path.size() - 1; i >= 1 && !ev.propagation_stopped; i--) {
		visit(i, 1);
	}
	// At the target: capture listeners first, then the others.
	if (!ev.propagation_stopped) {
		ev.event_phase = HtmlEvent::PHASE_AT_TARGET;
		visit(0, 2);
	}
	// Bubble.
	if (ev.bubbles && !ev.propagation_stopped) {
		ev.event_phase = HtmlEvent::PHASE_BUBBLING;
		for (uint32_t i = 1; i < path.size() && !ev.propagation_stopped; i++) {
			visit(i, 3);
		}
	}
	const bool stopped = ev.propagation_stopped;
	ev.event_phase = HtmlEvent::PHASE_NONE;
	ev.current_target = INVALID_NODE;
	// The view's html_event signal is the game's too.
	const bool keep_from_game = boundary < path.size() && !leaves;
	ev.target = leaves && dom.is_alive(path[boundary].id, path[boundary].generation) ? path[boundary].id : p_target;
	ev.target_generation = ev.target == p_target ? path[0].generation : path[boundary].generation;
	if (bindings.is_active() && (ev.type == "input" || ev.type == "change") && dom.is_alive(p_target, path[0].generation)) {
		HtmlConsole::Scope scope(get_instance_id(), p_event.ptr(), HtmlConsole::Scope::BINDING, nullptr);
		bindings.form_event(*this, p_target); // binding: bind:value / bind:checked write the control's value into the model
	}
	if (!stopped && p_stop == INVALID_NODE && !keep_from_game) {
		HtmlConsole::Scope scope(get_instance_id(), p_event.ptr(), HtmlConsole::Scope::SIGNAL, &SNAME("html_event"));
		emit_signal(SNAME("html_event"), p_event);
	}
	return !ev.default_prevented;
}

bool HtmlView::_fire(const StringName &p_type, NodeId p_target, bool p_bubbles, bool p_cancelable, NodeId p_related) {
	if (p_target == INVALID_NODE || !dom.is_alive(p_target)) {
		return true;
	}
	const bool form_value = p_type == SNAME("change") || p_type == SNAME("input");
	if (form_value) {
		forms.note_event(*this, String(p_type), p_target); // forms: validity follows the value
	}
	// Nothing listens (no listener, no on: attribute, no connection to html_event): the event would reach no one and cannot be
	// prevented, so it is not made (task 721). An input or change of a bound control is dispatched for what the dispatch does itself:
	// it writes the control's value into the model.
	bool allowed = true;
	if ((form_value && bindings.is_active()) || _event_wanted(p_type)) {
		Ref<HtmlEvent> ev = _new_event(String(p_type), p_target, p_bubbles, p_cancelable);
		if (p_related != INVALID_NODE && dom.is_alive(p_related)) {
			ev->related_target = p_related;
			ev->related_target_generation = dom.get(p_related).generation;
		}
		allowed = dispatch_event(ev, p_target);
	}
	if (form_value) {
		_sound_value_event(String(p_type), p_target); // UI sounds: -godot-sound-change
	}
	return allowed;
}

static int dom_button(MouseButton p_button) {
	switch (p_button) {
		case MouseButton::LEFT:
			return 0;
		case MouseButton::MIDDLE:
			return 1;
		case MouseButton::RIGHT:
			return 2;
		case MouseButton::MB_XBUTTON1:
			return 3;
		case MouseButton::MB_XBUTTON2:
			return 4;
		default:
			return 0;
	}
}

void HtmlView::_fill_mouse(const Ref<HtmlEvent> &p_event, const Ref<InputEventMouse> &p_mouse, int p_button) const {
	if (p_mouse.is_null()) {
		return;
	}
	p_event->position = p_mouse->get_position();
	p_event->button = p_button;
	p_event->buttons = (int)p_mouse->get_button_mask(); // Godot's mask bits (left 1, right 2, middle 4) are the DOM's
	p_event->input_event = p_mouse;
	p_event->set_modifiers_from(p_mouse);
	pointers.fill_mouse(p_event, p_mouse); // pointer_id, pointer_type, pressure
}

bool HtmlView::_fire_mouse(const StringName &p_type, NodeId p_target, bool p_bubbles, bool p_cancelable, const Ref<InputEventMouse> &p_mouse, int p_button, NodeId p_related, int p_detail) {
	if (p_target == INVALID_NODE || !dom.is_alive(p_target)) {
		return true;
	}
	// A disabled form control gets no mousedown, mouseup or click, and neither does anything above it: what is inside it does (as in Chrome).
	// The pointer events and those of the hover reach it as any element.
	NodeId stop = INVALID_NODE;
	if (p_type == SNAME("click") || p_type == SNAME("mousedown") || p_type == SNAME("mouseup") || p_type == SNAME("dblclick")) {
		stop = _disabled_control_at(p_target);
	}
	if (stop == p_target || !_event_wanted(p_type)) {
		// Nothing listens (no listener, no on: attribute, no connection to html_event): the event would reach no one and cannot be
		// prevented, so it is not made. What the caller does by default is the same.
		if (p_mouse.is_valid() && media.has_machines()) {
			media.lottie_pointer(String(p_type), p_target, p_mouse->get_position());
		}
		return true;
	}
	mouse_events_made++;
	Ref<HtmlEvent> ev = _new_event(String(p_type), p_target, p_bubbles, p_cancelable);
	_fill_mouse(ev, p_mouse, p_button);
	ev->detail = p_detail;
	if (p_related != INVALID_NODE && dom.is_alive(p_related)) {
		ev->related_target = p_related;
		ev->related_target_generation = dom.get(p_related).generation;
	}
	const bool ok = _dispatch(ev, p_target, stop);
	if (p_mouse.is_valid() && media.has_machines()) {
		media.lottie_pointer(String(p_type), p_target, p_mouse->get_position()); // a <lottie>'s state machine reads the pointer
	}
	return ok;
}

// ---------------------------------------------------------------------------------------------------------------------
// Mouse

static void ancestor_chain(const Dom &p_dom, NodeId p_node, LocalVector<NodeId> &r_chain) {
	r_chain.reserve(16);
	for (NodeId n = p_node; n != INVALID_NODE && p_dom.is_alive(n) && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
		r_chain.push_back(n);
	}
}

static bool chain_has(const LocalVector<NodeId> &p_chain, NodeId p_node) {
	for (NodeId n : p_chain) {
		if (n == p_node) {
			return true;
		}
	}
	return false;
}

void HtmlView::_set_hover(NodeId p_new, const Ref<InputEventMouse> &p_mouse) {
	const NodeId old = _alive(hovered) ? hovered.id : INVALID_NODE;
	if (old == p_new && (old == INVALID_NODE || hovered.generation == dom.get(old).generation)) {
		return;
	}
	if (hold.active && hold.mouse && !hold.completed && _alive(hold.node) && (p_new == INVALID_NODE || !dom.is_inclusive_ancestor(hold.node.id, p_new))) {
		_hold_cancel(true); // the pointer left the element being held
	}
	// The two chains are kept between calls (a pointer move that changes what is hovered used to allocate both): a call made from inside
	// one of the events below takes lists of its own.
	LocalVector<NodeId> local_old, local_new;
	const bool scratch_free = !hover_chains_busy;
	LocalVector<NodeId> &old_chain = scratch_free ? hover_old_chain : local_old;
	LocalVector<NodeId> &new_chain = scratch_free ? hover_new_chain : local_new;
	struct ScratchGuard {
		bool *busy;
		LocalVector<NodeId> *a, *b;
		~ScratchGuard() {
			if (busy) {
				a->clear();
				b->clear();
				*busy = false;
			}
		}
	} guard{ scratch_free ? &hover_chains_busy : nullptr, &old_chain, &new_chain };
	hover_chains_busy = hover_chains_busy || scratch_free;
	old_chain.clear();
	new_chain.clear();
	ancestor_chain(dom, old, old_chain);
	ancestor_chain(dom, p_new, new_chain);
	for (NodeId n : old_chain) {
		if (!chain_has(new_chain, n)) {
			dom.set_state(n, STATE_HOVER, false);
		}
	}
	for (NodeId n : new_chain) {
		dom.set_state(n, STATE_HOVER, true);
	}
	hovered = _ref(p_new);
	tooltips.hover_changed(*this, p_new);
	queue_update();
	_sound_hover(p_new, p_mouse);
	if (old != INVALID_NODE) {
		_fire_mouse(SNAME("mouseout"), old, true, true, p_mouse, 0, p_new);
		for (NodeId n : old_chain) {
			if (!chain_has(new_chain, n) && dom.is_alive(n)) {
				_fire_mouse(SNAME("mouseleave"), n, false, false, p_mouse, 0, p_new);
			}
		}
	}
	if (p_new != INVALID_NODE && dom.is_alive(p_new)) {
		_fire_mouse(SNAME("mouseover"), p_new, true, true, p_mouse, 0, old);
		for (int i = (int)new_chain.size() - 1; i >= 0; i--) {
			if (!chain_has(old_chain, new_chain[i]) && dom.is_alive(new_chain[i])) {
				_fire_mouse(SNAME("mouseenter"), new_chain[i], false, false, p_mouse, 0, old);
			}
		}
	}
}

void HtmlView::_set_active_chain(NodeId p_node, bool p_on) {
	LocalVector<NodeId> chain;
	ancestor_chain(dom, p_node, chain);
	for (NodeId n : chain) {
		dom.set_state(n, STATE_ACTIVE, p_on);
	}
	active_chain = p_on ? _ref(p_node) : NodeRef();
	queue_update();
}

void HtmlView::_mouse_motion(const Ref<InputEventMouseMotion> &p_event) {
	_update_if_pending(); // not update_now(): that runs the whole pass again even when nothing changed (about 12 ms on 5,000 rows), on every mouse move
	last_mouse_pos = p_event->get_position();
	pointer_inside = true;
	if (display_list.uses_pointer) { // a shader reads html_pointer: its uniform follows the pointer (set in place, nothing is recorded again)
		paint_soft = true; // the builder paints again the chunks that read it, and keeps the rest (task 711)
		queue_update();
	}
	if (scroller.bar_motion(*this, p_event)) { // a scrollbar thumb is being dragged
		accept_event();
		return;
	}
	if (rare.is_made() && rare->drag_drop.mouse_motion(*this, p_event)) { // a drag has the pointer: the page gets drag events instead
		accept_event();
		return;
	}
	if (rare.is_made() && rare->widgets.mouse_motion(*this, p_event)) { // a splitter is being dragged
		accept_event();
		return;
	}
	NodeId node = _node_at(last_mouse_pos);
	if (node != INVALID_NODE && _is_inert(node)) {
		_set_hover(INVALID_NODE, p_event);
		return; // events on inert content are dropped
	}
	if (node == INVALID_NODE) {
		node = _root_element();
	}
	_set_hover(node, p_event);
	forms.popup_hover(*this, node); // forms: the option under the pointer is the highlighted one
	forms.context_menu_hover(*this, node); // forms: so is the item of a text field's context menu
	forms.hover_parts(*this, node, p_event->get_position()); // forms: the spin button's half under the pointer
	if (!popovers.is_empty()) {
		HtmlUI::Widgets::hover(*this, node); // a menu item under the pointer takes the focus, its submenu opens
	}
	const NodeId target = pointers.retarget(*this, 1, node); // pointer capture
	if (!Pointers::is_emulated(p_event)) {
		_fire_mouse(SNAME("pointermove"), target, true, false, p_event, 0);
	}
	_fire_mouse(SNAME("mousemove"), target, true, false, p_event, 0);
	forms.mouse_motion(*this, p_event); // forms: drag selection, range drag
	if (mouse_text_selection && rare.is_made()) {
		rare->touch_selection.mouse_motion(*this, p_event); // a drag that began on page text selects it
	}
	video_controls.pointer_over(*this, node);
	video_controls.mouse_motion(*this, p_event); // <video controls>: the timeline and volume are dragged
}

void HtmlView::_mouse_button(const Ref<InputEventMouseButton> &p_event) {
	const MouseButton mb = p_event->get_button_index();
	if (mb == MouseButton::WHEEL_UP || mb == MouseButton::WHEEL_DOWN || mb == MouseButton::WHEEL_LEFT || mb == MouseButton::WHEEL_RIGHT) {
		if (p_event->is_pressed()) {
			_wheel(p_event);
		}
		return;
	}
	// The release of a press that nothing has changed the page since (what the press set, :active and the focus ring, is drawn by the next
	// frame) hit-tests the layout the press did: it needs no pass of its own before the click reaches the page.
	const bool settled = !p_event->is_pressed() && dom.get_version() == press_settled_version && laid_out_size == get_size() && !sheets_dirty && !layout_forced && !style_full;
	if (!settled) {
		_update_if_pending();
	}
	const uint64_t content_before = dom.get_content_version(); // what the press itself changes (:hover, :active) is not content
	const int button = dom_button(mb);
	if (!tap_mouse && scroller.bar_button(*this, p_event)) { // a press on a scrollbar, or the release that ends one (a tap's are the page's)
		accept_event();
		return;
	}
	NodeId node = _node_at(p_event->get_position());
	if (node != INVALID_NODE && _is_inert(node)) {
		accept_event(); // events on inert content are dropped, and nothing under it gets them either
		return;
	}
	if (node == INVALID_NODE) {
		node = _root_element();
	}
	if (node == INVALID_NODE) {
		return;
	}
	last_mouse_pos = p_event->get_position();
	if (p_event->is_pressed()) {
		keyboard_modality = false;
		if (button == 0) {
			_popover_pointer_down(node);
		} else {
			// Another button dismisses the popovers it is outside of at once, before its own events: a `contextmenu` listener
			// that shows a menu at the new place is not undone by the release.
			_popover_hide_all_until(_nearest_open_popover(node), false);
		}
		if (forms.context_menu_is_open(*this) && !forms.context_menu_owns(*this, node)) {
			// Light dismiss, as for a picker: a press outside the menu closes it, and a left press is not the press of what is underneath.
			forms.context_menu_close(*this);
			if (button == 0) {
				accept_event();
				return;
			}
		}
		if (button == 0 && forms.popup_open() && !forms.popup_owns(dom, node)) {
			// Light dismiss: a press outside the open picker closes it and is not the press of whatever is underneath.
			forms.close_popup(*this);
			accept_event();
			return;
		}
		_set_hover(node, p_event);
		last_press_double = p_event->is_double_click();
		const bool emulated = Pointers::is_emulated(p_event); // a touch fires its own pointer events
		if (!emulated) {
			pointers.mouse_pressed();
		}
		const bool pointer_ok = emulated || _fire_mouse(SNAME("pointerdown"), node, true, true, p_event, button);
		if (!emulated) {
			pointers.mouse_down(*this); // pointer capture asked for in a pointerdown listener
		}
		const bool ok = _fire_mouse(SNAME("mousedown"), node, true, true, p_event, button) && pointer_ok;
		if (button < 3) {
			pressed_target[button] = _ref(node);
		}
		_set_active_chain(node, true);
		if (rare.is_made() || HtmlUI::DragDrop::draggable_for(*this, node) != INVALID_NODE) { // (a view that never had a draggable element pressed has no drag state)
			rare.make().drag_drop.mouse_press(*this, node, p_event); // a draggable element: the drag starts when the pointer moves
		}
		if (ok && button == 0 && mouse_text_selection && !emulated) {
			// Page text is selected by the mouse (opt-in, task 638) unless the page took the press: a drag, a double click for a word, a triple click for a block.
			rare.make().touch_selection.mouse_press(*this, p_event);
		}
		if (ok && button == 0 && focus_on_click) {
			if (is_inside_tree() && !has_focus() && get_focus_mode() != FOCUS_NONE) { // like any Control: FOCUS_NONE takes clicks and never focus (grab_focus() would print an error)
				grab_focus();
			}
			const NodeId f = _focusable_ancestor(node);
			if (f != INVALID_NODE) {
				// The layout above is the one the hit test and _focusable_ancestor() used: when no listener changed the page since,
				// the :active the press set needs no pass before the click (it is drawn by the next frame's, as before).
				// (a click on what already has the focus and shows its ring leaves it, as in Chrome)
				const bool ringed = _alive(focused) && focused.id == f && (dom.get(f).state & STATE_FOCUS_VISIBLE);
				_focus_node(f, ringed, dom.get_content_version() != content_before);
			} else if (_alive(focused)) {
				_set_focus(INVALID_NODE, false);
			}
		}
		if (ok && button == 0) {
			forms.mouse_press(*this, node, node, p_event); // forms: caret, range thumb, select popup
			HtmlUI::Widgets::mouse_press(*this, node, p_event); // a splitter's drag starts
			video_controls.mouse_press(*this, node, p_event); // <video controls>
		}
		if (ok && button == 0) {
			// Hold to confirm: an element (or an ancestor of it) with a hold duration takes the press as the start of a hold.
			bool holding = false;
			for (NodeId h = node; h != INVALID_NODE && dom.is_alive(h) && dom.get(h).type == NODE_ELEMENT; h = dom.get(h).parent) {
				if (_hold_duration_of(h) > 0.0f) {
					mouse_hold_press = true;
					holding = true;
					_hold_start(h, StringName(), true);
					break;
				}
			}
			if (!holding) {
				_ui_sound(ComputedStyle::SOUND_PRESS, _sound_target(node, ComputedStyle::SOUND_PRESS)); // a hold sounds when it completes
			}
			_haptic_for(node);
		}
		if (button == 2 && _fire_mouse(SNAME("contextmenu"), node, true, true, p_event, button)) {
			forms.context_menu_show(*this, node, p_event->get_position(), "mouse"); // the default action of a contextmenu nobody cancelled
		}
		press_settled_version = dom.get_version();
		accept_event();
	} else {
		if (rare.is_made() && rare->drag_drop.mouse_release(*this, p_event)) { // a drag ends: drop, dragend; no mouseup and no click
			accept_event();
			return;
		}
		node = pointers.retarget(*this, 1, node); // pointer capture: the release goes to the capturing element
		if (!Pointers::is_emulated(p_event)) {
			_fire_mouse(SNAME("pointerup"), node, true, true, p_event, button);
		}
		_fire_mouse(SNAME("mouseup"), node, true, true, p_event, button);
		if (!Pointers::is_emulated(p_event)) {
			pointers.mouse_up(*this, p_event->get_button_mask().is_empty());
		}
		forms.mouse_release(*this, p_event); // forms
		if (rare.is_made()) {
			rare->touch_selection.mouse_release(*this, p_event); // the end of a drag over page text
			rare->widgets.mouse_release(*this, p_event); // a splitter's drag ends
		}
		video_controls.mouse_release(*this, p_event); // <video controls>
		if (button == 0) {
			_popover_pointer_up(node); // light dismiss
		}
		if (_alive(active_chain)) {
			_set_active_chain(active_chain.id, false);
		}
		const NodeRef down = pressed_target[MIN(button, 2)];
		const bool held_press = button == 0 && mouse_hold_press;
		if (button == 0) {
			mouse_hold_press = false;
			_hold_release(true, StringName());
		}
		if (button == 0 && _alive(down) && !held_press) {
			// The click goes to the nearest common inclusive ancestor of where the button went down and up.
			LocalVector<NodeId> down_chain;
			ancestor_chain(dom, down.id, down_chain);
			NodeId target = INVALID_NODE;
			for (NodeId n = node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
				if (chain_has(down_chain, n)) {
					target = n;
					break;
				}
			}
			if (target != INVALID_NODE) {
				const bool dbl = last_press_double;
				if (_fire_mouse(SNAME("click"), target, true, true, p_event, 0, INVALID_NODE, dbl ? 2 : 1)) {
					_default_click_action(target);
				}
				if (dbl) {
					_fire_mouse(SNAME("dblclick"), target, true, true, p_event, 0, INVALID_NODE, 2);
				}
			}
		}
		pressed_target[MIN(button, 2)] = NodeRef();
		accept_event();
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Wheel, touch and scrolling

Vector2 HtmlView::_user_scroll_delta(BoxId p_box, const Vector2 &p_delta) const {
	if (p_box == INVALID_BOX || p_box >= layout_tree.boxes.size()) {
		return Vector2();
	}
	bool x_allowed = false, y_allowed = false;
	if (p_box == 0) {
		const ComputedStyle *root_style = style_result.viewport_style(dom);
		x_allowed = !root_style || (root_style->specified_overflow_x() != OVERFLOW_HIDDEN && root_style->specified_overflow_x() != OVERFLOW_CLIP);
		y_allowed = !root_style || (root_style->specified_overflow_y() != OVERFLOW_HIDDEN && root_style->specified_overflow_y() != OVERFLOW_CLIP);
	} else {
		const Box &box = layout_tree.boxes[p_box];
		if (box.style && !box.anonymous) {
			x_allowed = box.style->overflow_x == OVERFLOW_AUTO || box.style->overflow_x == OVERFLOW_SCROLL;
			y_allowed = box.style->overflow_y == OVERFLOW_AUTO || box.style->overflow_y == OVERFLOW_SCROLL;
		}
	}
	return Vector2(x_allowed ? p_delta.x : 0.0f, y_allowed ? p_delta.y : 0.0f);
}

BoxId HtmlView::_find_scroll_box(NodeId p_start, const Vector2 &p_delta, bool *r_contained) const {
	if (r_contained) {
		*r_contained = false;
	}
	BoxId b = INVALID_BOX;
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_start);
	if (it) {
		b = it->value;
	}
	for (; b != INVALID_BOX && b < layout_tree.boxes.size(); b = layout_tree.boxes[b].parent) {
		const Box &box = layout_tree.boxes[b];
		const Vector2 max_scroll = _max_scroll(b);
		const Vector2 cur = b == 0 ? document_scroll : box.scroll_offset;
		const Vector2 reach = _user_scroll_delta(b, max_scroll);
		const bool can_y = reach.y > 0.0f, can_x = reach.x > 0.0f;
		const bool y_ok = p_delta.y != 0.0f && can_y && (p_delta.y > 0.0f ? cur.y < max_scroll.y - 0.01f : cur.y > 0.01f);
		const bool x_ok = p_delta.x != 0.0f && can_x && (p_delta.x > 0.0f ? cur.x < max_scroll.x - 0.01f : cur.x > 0.01f);
		if (y_ok || x_ok) {
			return b;
		}
		// A scroll container that can scroll along an axis the input is on, but is at its end, passes the scroll on to the one
		// outside it unless overscroll-behavior says it does not.
		const ComputedStyle *os = b == 0 ? _style_of(_root_element()) : box.style;
		if (os && ((p_delta.y != 0.0f && can_y && os->scroll_anchor().overscroll_behavior[1] != 0) || (p_delta.x != 0.0f && can_x && os->scroll_anchor().overscroll_behavior[0] != 0))) {
			if (r_contained) {
				*r_contained = true;
			}
			return INVALID_BOX;
		}
	}
	return INVALID_BOX;
}

bool HtmlView::_scroll_box_by(BoxId p_box, const Vector2 &p_delta) {
	if (p_box == INVALID_BOX || p_box >= layout_tree.boxes.size()) {
		return false;
	}
	const Vector2 cur = p_box == 0 ? document_scroll : layout_tree.boxes[p_box].scroll_offset;
	const Vector2 target = (cur + p_delta).clamp(Vector2(), _max_scroll(p_box));
	if (target == cur) {
		return false;
	}
	a11y_mark_dirty(); // accessibility bounds follow the scroll
	NodeId event_node = INVALID_NODE;
	if (p_box == 0) {
		document_scroll = target;
		event_node = _root_element();
	} else {
		event_node = layout_tree.boxes[p_box].node;
		if (event_node != INVALID_NODE) {
			scroll_positions[event_node] = target;
		}
	}
	layout_tree.boxes[p_box].scroll_offset = target;
	_hit_changed();
	layout_engine.apply_sticky_offsets(dom, style_result, layout_tree);
	_position_slots();
	_mark_scrolled_box(p_box);
	queue_update();
	scroller.moved(*this, p_box);
	timelines_dirty = true;
	if (event_node != INVALID_NODE) {
		_fire("scroll", event_node, p_box == 0, false);
	}
	return true;
}

void HtmlView::_wheel(const Ref<InputEventMouseButton> &p_event) {
	_update_if_pending();
	NodeId node = _node_at(p_event->get_position());
	if (node != INVALID_NODE && _is_inert(node)) {
		accept_event();
		return;
	}
	if (node == INVALID_NODE) {
		node = _root_element();
	}
	if (node == INVALID_NODE) {
		return;
	}
	const float step = 48.0f * (p_event->get_factor() > 0.0f ? p_event->get_factor() : 1.0f);
	Vector2 delta;
	switch (p_event->get_button_index()) {
		case MouseButton::WHEEL_UP:
			delta = Vector2(0, -step);
			break;
		case MouseButton::WHEEL_DOWN:
			delta = Vector2(0, step);
			break;
		case MouseButton::WHEEL_LEFT:
			delta = Vector2(-step, 0);
			break;
		default:
			delta = Vector2(step, 0);
			break;
	}
	if (p_event->is_shift_pressed() && delta.x == 0.0f) {
		delta = Vector2(delta.y, 0.0f); // shift + wheel scrolls sideways, as in browsers
	}
	bool not_prevented = true;
	if (_event_wanted(SNAME("wheel"))) { // nothing listens: no one can prevent it (task 721)
		Ref<HtmlEvent> ev = _new_event("wheel", node, true, true);
		_fill_mouse(ev, p_event, 0);
		ev->delta = delta;
		not_prevented = dispatch_event(ev, node);
	}
	if (not_prevented) {
		if (forms.wheel(*this, node, delta)) { // forms: textarea scrolling
			accept_event();
			return;
		}
		bool contained = false;
		const BoxId box = _find_scroll_box(node, delta, &contained);
		if (box != INVALID_BOX) {
			scroller.scroll_by(*this, box, delta, HtmlUI::ScrollController::SOURCE_WHEEL);
			accept_event();
		} else if (contained) {
			accept_event(); // overscroll-behavior: the wheel stops here, and does not reach a Control around the view either
		}
	} else {
		accept_event();
	}
}

// The speed to fling with as the finger lifts at p_pos: its travel over the last FLING_WINDOW seconds, as browsers do. A finger
// that stopped before it lifted does not fling. With too few samples (one quick drag event), the last event's velocity.
Vector2 HtmlView::TouchScroll::release_velocity(const Vector2 &p_pos, double p_time, const Vector2 &p_fallback) const {
	const double FLING_WINDOW = 0.1; // s
	const double STOPPED = 0.06; // s with no movement before the lift: a stop
	if (sample_count < 2) {
		return p_fallback;
	}
	const int newest = (sample_next + SAMPLES - 1) % SAMPLES;
	if (p_time - sample_time[newest] > STOPPED && p_pos.distance_to(sample_pos[newest]) < 1.0f) {
		return Vector2();
	}
	int oldest = newest;
	for (int i = 1; i < sample_count; i++) {
		const int k = (newest + SAMPLES - i) % SAMPLES;
		if (p_time - sample_time[k] > FLING_WINDOW || sample_time[k] > sample_time[oldest]) {
			break; // too old, or from another clock (a test's clock starting mid-touch)
		}
		oldest = k;
	}
	const double dt = p_time - sample_time[oldest];
	if (oldest == newest || dt < 0.008) {
		return p_fallback;
	}
	return (p_pos - sample_pos[oldest]) / (float)dt;
}

void HtmlView::_touch_event(const Ref<InputEvent> &p_event) {
	Ref<InputEventScreenTouch> t = p_event;
	Ref<InputEventScreenDrag> d = p_event;
	// A finger on a selection's handle or its copy bar belongs to the selection: the page and the scroll never see it.
	if (rare.is_made() && rare->touch_selection.touch_input(*this, p_event)) {
		accept_event();
		return;
	}
	if (HtmlUI::Widgets::touch_input(*this, p_event)) { // a finger on a splitter (where Godot makes no mouse events of touches)
		accept_event();
		return;
	}
	// A finger on a scrollbar works the bar: the thumb is dragged, a track or button pages or steps. The page sees nothing of it, as with a mouse.
	if (t.is_valid() && t->is_pressed()) {
		_update_if_pending();
		if (scroller.bar_touch_press(*this, t->get_index(), t->get_position())) {
			accept_event();
			return;
		}
	} else if (t.is_valid()) {
		if (scroller.bar_touch_release(*this, t->get_index())) {
			accept_event();
			return;
		}
	} else if (d.is_valid() && scroller.bar_touch_drag(*this, d->get_index(), d->get_position())) {
		accept_event();
		return;
	}
	// Pointer events, gestures, touch-action and touch drags (view/html_view_pointer.cpp): what the touch may scroll.
	const uint8_t allowed = pointers.touch_event(*this, p_event);
	if (t.is_valid()) {
		if (t->is_pressed()) {
			update_now();
			TouchScroll &touch = rare.make().touch;
			touch.active = true;
			touch.inertia = false;
			touch.index = t->get_index();
			touch.velocity = Vector2();
			touch.allowed = allowed;
			touch.sample_count = 0;
			touch.add_sample(t->get_position(), pointers.now());
			NodeId node = _node_at(t->get_position());
			touch.box = INVALID_BOX;
			touch.choose = false;
			touch.node = _ref(node);
			if (node != INVALID_NODE) {
				touch.box = _find_scroll_box(node, Vector2(1, 1)); // any direction: the scroll container under the finger
				if (touch.box == INVALID_BOX) {
					touch.box = _find_scroll_box(node, Vector2(-1, -1));
				}
				if (touch.box != INVALID_BOX) {
					scroller.cancel(*this, touch.box); // a finger stops a snap or smooth animation where it is
				}
				if (!(allowed & (ComputedStyle::TOUCH_PAN_X | ComputedStyle::TOUCH_PAN_Y))) {
					touch.box = INVALID_BOX; // touch-action: none, or a gesture or drag has it
				}
				touch.choose = touch.box != INVALID_BOX; // until the finger moves, the container under it (a lift snaps it)
			}
		} else if (rare.is_made() && rare->touch.active && rare->touch.index == t->get_index()) {
			TouchScroll &touch = rare->touch;
			touch.active = false;
			touch.velocity = _user_scroll_delta(touch.box, touch.release_velocity(t->get_position(), pointers.now(), touch.velocity));
			if (!(touch.allowed & ComputedStyle::TOUCH_PAN_X)) {
				touch.velocity.x = 0.0f;
			}
			if (!(touch.allowed & ComputedStyle::TOUCH_PAN_Y)) {
				touch.velocity.y = 0.0f;
			}
			touch.inertia = touch.box != INVALID_BOX && touch.velocity.length() > 60.0f;
			if (touch.box != INVALID_BOX && scroller.snaps(*this, touch.box)) {
				touch.inertia = false; // a snapping container does not coast: the fling picks the snap position it lands on
				scroller.fling(*this, touch.box, touch.velocity);
			}
		}
	} else if (d.is_valid() && rare.is_made() && rare->touch.active && rare->touch.index == d->get_index()) {
		TouchScroll &touch = rare->touch;
		if (touch.box != INVALID_BOX) {
			const Vector2 move = pointers.scroll_movement(*this, d->get_index(), d->get_relative(), allowed);
			if (move != Vector2() && touch.choose) {
				touch.choose = false;
				touch.box = _alive(touch.node) ? _find_scroll_box(touch.node.id, -move) : INVALID_BOX;
			}
			if (move != Vector2() && touch.box != INVALID_BOX && _scroll_box_by(touch.box, _user_scroll_delta(touch.box, -move))) {
				pointers.scroll_started(*this, d->get_index()); // the page gets pointercancel
			}
			touch.velocity = d->get_velocity();
			touch.allowed = allowed;
			touch.add_sample(d->get_position(), pointers.now());
			accept_event();
		}
	}
}

// Scrolls the container the focus is in by a page, along the axis it snaps on (else the one it can scroll): the shoulder buttons.
bool HtmlView::_page_scroll(int p_direction) {
	NodeId start = _alive(focused) ? focused.id : (_top_modal() != INVALID_NODE ? _top_modal() : _root_element());
	BoxId first_scrollable = INVALID_BOX;
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(start);
	for (BoxId b = it ? it->value : INVALID_BOX; b != INVALID_BOX && b < layout_tree.boxes.size(); b = layout_tree.boxes[b].parent) {
		const Vector2 max_scroll = _max_scroll(b);
		const bool scrollable = max_scroll.x > 0.0f || max_scroll.y > 0.0f;
		if (!scrollable || (b != 0 && !(layout_tree.boxes[b].style && layout_tree.boxes[b].style->is_scroll_container()))) {
			continue;
		}
		if (first_scrollable == INVALID_BOX) {
			first_scrollable = b;
		}
		if (scroller.snaps(*this, b)) {
			first_scrollable = b;
			break;
		}
	}
	if (first_scrollable == INVALID_BOX) {
		return false;
	}
	const BoxId box = first_scrollable;
	const ComputedStyle *snap = HtmlUI::ScrollController::snap_style(*this, box);
	const Vector2 max_scroll = _max_scroll(box);
	const Vector2 port = _scrollport_size(box);
	const bool horizontal = snap ? (snap->snaps_x() && !snap->snaps_y()) || (snap->snaps_x() && max_scroll.y <= 0.0f) : max_scroll.y <= 0.0f;
	const Vector2 delta = horizontal ? Vector2(p_direction * port.x * 0.875f, 0) : Vector2(0, p_direction * port.y * 0.875f);
	return scroller.scroll_by(*this, box, delta, HtmlUI::ScrollController::SOURCE_PAGE);
}

bool HtmlView::_scroll_for_key(const Ref<InputEventKey> &p_event) {
	Vector2 delta;
	const float page = MAX(40.0f, get_size().y * 0.875f);
	switch (p_event->get_keycode()) {
		case Key::UP:
			delta = Vector2(0, -40);
			break;
		case Key::DOWN:
			delta = Vector2(0, 40);
			break;
		case Key::LEFT:
			delta = Vector2(-40, 0);
			break;
		case Key::RIGHT:
			delta = Vector2(40, 0);
			break;
		case Key::PAGEUP:
			delta = Vector2(0, -page);
			break;
		case Key::PAGEDOWN:
			delta = Vector2(0, page);
			break;
		case Key::HOME:
			delta = Vector2(0, -1e9f);
			break;
		case Key::END:
			delta = Vector2(0, 1e9f);
			break;
		default:
			return false;
	}
	NodeId start = _alive(focused) ? focused.id : (_alive(hovered) ? hovered.id : _root_element());
	bool contained = false;
	const BoxId box = _find_scroll_box(start, delta, &contained);
	if (box == INVALID_BOX) {
		return contained;
	}
	const bool paging = p_event->get_keycode() == Key::PAGEUP || p_event->get_keycode() == Key::PAGEDOWN;
	return scroller.scroll_by(*this, box, delta, paging ? HtmlUI::ScrollController::SOURCE_PAGE : HtmlUI::ScrollController::SOURCE_KEY);
}

// ---------------------------------------------------------------------------------------------------------------------
// Focus

bool HtmlView::_is_text_input(NodeId p_node) const {
	if (!dom.is_alive(p_node)) {
		return false;
	}
	const HtmlUI::Node &n = dom.get(p_node);
	if (n.tag == names().textarea) {
		return true;
	}
	if (n.tag != names().input) {
		return false;
	}
	const String *type = dom.get_attribute(p_node, names().type);
	if (!type) {
		return true;
	}
	const String t = type->to_lower();
	return t.is_empty() || t == "text" || t == "search" || t == "email" || t == "password" || t == "url" || t == "tel" || t == "number";
}

// HTML Standard 6.6.3 (tabindex) and the elements that are focusable by default.
int HtmlView::_tab_index(NodeId p_node) const {
	const HtmlUI::Node &n = dom.get(p_node);
	const String *ti = dom.get_attribute(p_node, names().tabindex);
	if (ti && ti->strip_edges().is_valid_int()) {
		return ti->strip_edges().to_int();
	}
	bool native = false;
	if (n.tag == names().a) {
		native = dom.has_attribute(p_node, names().href);
	} else if (n.tag == names().button || n.tag == names().select || n.tag == names().textarea || n.tag == names().summary) {
		native = true;
	} else if (n.tag == names().input) {
		const String *type = dom.get_attribute(p_node, names().type);
		native = !type || type->to_lower() != "hidden";
	} else if (dom.has_attribute(p_node, names().contenteditable)) {
		native = true;
	} else if (n.tag == SNAME("video")) {
		native = dom.has_attribute(p_node, SNAME("controls")); // the control bar takes the keyboard
	}
	return native ? 0 : INT32_MIN;
}

bool HtmlView::_is_focusable(NodeId p_node) const {
	if (p_node == INVALID_NODE || !dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return false;
	}
	if (_tab_index(p_node) == INT32_MIN) {
		return false;
	}
	if (dom.has_attribute(p_node, names().disabled) || (dom.get(p_node).state & STATE_DISABLED)) {
		return false;
	}
	if (_is_inert(p_node)) {
		return false;
	}
	// Being rendered: a box exists (display: none has none) and it is not visibility: hidden.
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_node);
	if (!it) {
		return false;
	}
	const ComputedStyle *st = layout_tree.boxes[it->value].style;
	if (st && st->visibility != VISIBILITY_VISIBLE) {
		return false;
	}
	// Inside content-visibility: hidden (hidden=until-found): the contents are skipped, so nothing in them takes focus.
	for (NodeId a = dom.get(p_node).parent; a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; a = dom.get(a).parent) {
		NodeBoxMap::ConstIterator ai = layout_tree.node_to_box.find(a);
		if (ai && layout_tree.boxes[ai->value].style && layout_tree.boxes[ai->value].style->used_content_visibility() == CONTENT_VISIBILITY_HIDDEN) {
			return false;
		}
	}
	return true;
}

NodeId HtmlView::_focusable_ancestor(NodeId p_node) const {
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		if (_is_focusable(n)) {
			return n;
		}
	}
	return INVALID_NODE;
}

void HtmlView::_collect_focusable(bool p_tab_order_only, LocalVector<NodeId> &r_nodes) const {
	LocalVector<NodeId> zero;
	LocalVector<Pair<int, NodeId>> positive;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (!_is_focusable(n) || (!player_focus.is_empty() && !_player_allows(n, active_player))) {
			continue;
		}
		const int ti = _tab_index(n);
		if (p_tab_order_only && ti < 0) {
			continue;
		}
		if (ti > 0 && p_tab_order_only) {
			positive.push_back(Pair<int, NodeId>(ti, n));
		} else {
			zero.push_back(n);
		}
	}
	// Stable insertion sort of the (rare) positive tabindex elements.
	for (uint32_t i = 1; i < positive.size(); i++) {
		Pair<int, NodeId> v = positive[i];
		int j = (int)i - 1;
		while (j >= 0 && positive[j].first > v.first) {
			positive[j + 1] = positive[j];
			j--;
		}
		positive[j + 1] = v;
	}
	for (const Pair<int, NodeId> &p : positive) {
		r_nodes.push_back(p.second);
	}
	for (NodeId n : zero) {
		r_nodes.push_back(n);
	}
}

// Files dropped on the window land on the file input under the pointer, if there is one (Chrome: not on a label or a hidden input, a field
// without `multiple` takes exactly one file, and `accept` does not filter a drop).
void HtmlView::_on_files_dropped(const Vector<String> &p_files) {
	if (p_files.is_empty() || !is_visible_in_tree()) {
		return;
	}
	// Where the pointer is: the window's own idea of it, else where the view last saw it (a window that has had no pointer event yet).
	Vector2 at = get_local_mouse_position();
	if (!Rect2(Vector2(), get_size()).has_point(at)) {
		at = last_mouse_pos;
	}
	if (!Rect2(Vector2(), get_size()).has_point(at)) {
		return;
	}
	NodeId node = _node_at(at);
	if (node != INVALID_NODE && _is_inert(node)) {
		return;
	}
	forms.drop_files(*this, node, p_files);
}

Rect2 HtmlView::_rect_of(NodeId p_node, bool p_apply_scroll) const {
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_node);
	if (!it) {
		return Rect2();
	}
	Rect2 r = layout_tree.boxes[it->value].border_rect;
	if (p_apply_scroll) {
		r.position -= _scroll_of_ancestors(it->value);
	}
	return r;
}

bool HtmlView::_visual_quad_of(NodeId p_node, bool p_apply_scroll, Vector2 *r_corners) const {
	Vector2 pts[4];
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_node);
	if (!it) {
		return false;
	}
	const Rect2 border = layout_tree.boxes[it->value].border_rect;
	pts[0] = border.position;
	pts[1] = border.position + Vector2(border.size.x, 0);
	pts[2] = border.position + border.size;
	pts[3] = border.position + Vector2(0, border.size.y);
	// From the box up: its matrix takes its coordinates to its parent's content; then the parent's scroll moves that content.
	bool scrolls = p_apply_scroll;
	for (BoxId b = it->value; b != INVALID_BOX && b < layout_tree.boxes.size(); b = layout_tree.boxes[b].parent) {
		const Box &bx = layout_tree.boxes[b];
		if (bx.style && !bx.anonymous) {
			Matrix4 m;
			bool has = false;
			if (transform_is_participant(layout_tree, b)) {
				// A plane of a 3D rendering context: its matrix holds everything up to the context root's parent, so go on from the
				// root (whose own matrix is in it).
				BoxId root = b;
				while (root != INVALID_BOX && transform_is_participant(layout_tree, root)) {
					root = transform_logical_parent(layout_tree, root);
				}
				if (root != INVALID_BOX) {
					LocalVector<TransformPlane> planes;
					transform_collect_planes(layout_tree, root, planes);
					for (const TransformPlane &pl : planes) {
						if (pl.box == b) {
							m = pl.matrix;
							has = true;
							break;
						}
					}
					b = root;
				}
			} else {
				m = transform_box_matrix(layout_tree, b, &has);
			}
			if (has) {
				for (Vector2 &pt : pts) {
					// Where the point lands, divided by w whatever its sign (a plane brought past the viewer's eye is mirrored, which is
					// what getBoundingClientRect() reports; only a point on the eye's own plane has no place).
					const double w = m.m[3] * pt.x + m.m[7] * pt.y + m.m[15];
					if (Math::abs(w) > 1e-9) {
						pt = Vector2((real_t)((m.m[0] * pt.x + m.m[4] * pt.y + m.m[12]) / w), (real_t)((m.m[1] * pt.x + m.m[5] * pt.y + m.m[13]) / w));
					}
				}
			}
			if (layout_tree.boxes[b].style && layout_tree.boxes[b].style->position == POSITION_FIXED) {
				scrolls = false;
			}
		}
		if (scrolls) {
			const BoxId parent = layout_tree.boxes[b].parent;
			if (parent != INVALID_BOX && layout_tree.boxes[parent].scroll_offset != Vector2()) {
				for (Vector2 &pt : pts) {
					pt -= layout_tree.boxes[parent].scroll_offset;
				}
			}
		}
	}
	for (int i = 0; i < 4; i++) {
		r_corners[i] = pts[i];
	}
	return true;
}

Rect2 HtmlView::_visual_rect_of(NodeId p_node, bool p_apply_scroll) const {
	Vector2 pts[4];
	if (!_visual_quad_of(p_node, p_apply_scroll, pts)) {
		return Rect2();
	}
	Rect2 out(pts[0], Vector2());
	for (int i = 1; i < 4; i++) {
		out.expand_to(pts[i]);
	}
	return out;
}

bool HtmlView::_view_point_to_box(NodeId p_node, const Vector2 &p_view_point, Vector2 &r_local) const {
	Vector2 q[4];
	if (!_visual_quad_of(p_node, true, q)) {
		return false;
	}
	const Rect2 border = layout_tree.boxes[layout_tree.node_to_box[p_node]].border_rect;
	if (border.size.x <= 0.0f || border.size.y <= 0.0f) {
		return false;
	}
	// The map from the unit square to the quad is a homography (Heckbert's square to quadrilateral); the point is where it comes from.
	const double x0 = q[0].x, y0 = q[0].y, x1 = q[1].x, y1 = q[1].y, x2 = q[2].x, y2 = q[2].y, x3 = q[3].x, y3 = q[3].y;
	const double dx1 = x1 - x2, dx2 = x3 - x2, dx3 = x0 - x1 + x2 - x3;
	const double dy1 = y1 - y2, dy2 = y3 - y2, dy3 = y0 - y1 + y2 - y3;
	double g = 0.0, h = 0.0;
	if (Math::abs(dx3) > 1e-9 || Math::abs(dy3) > 1e-9) {
		const double det = dx1 * dy2 - dy1 * dx2;
		if (Math::abs(det) < 1e-12) {
			return false;
		}
		g = (dx3 * dy2 - dy3 * dx2) / det;
		h = (dx1 * dy3 - dy1 * dx3) / det;
	}
	const double a = x1 - x0 + g * x1, b = x3 - x0 + h * x3, c = x0;
	const double d = y1 - y0 + g * y1, e = y3 - y0 + h * y3, f = y0;
	// (a - g X) u + (b - h X) v = X - c and (d - g Y) u + (e - h Y) v = Y - f
	const double X = p_view_point.x, Y = p_view_point.y;
	const double m00 = a - g * X, m01 = b - h * X, m10 = d - g * Y, m11 = e - h * Y;
	const double det = m00 * m11 - m01 * m10;
	if (Math::abs(det) < 1e-12) {
		return false;
	}
	const double r0 = X - c, r1 = Y - f;
	const double u = (r0 * m11 - m01 * r1) / det;
	const double v = (m00 * r1 - r0 * m10) / det;
	r_local = border.position + Vector2((real_t)(u * border.size.x), (real_t)(v * border.size.y));
	return true;
}

Rect2 HtmlView::_focus_rect(NodeId p_node) const {
	return _rect_of(p_node, true);
}

void HtmlView::_set_focus(NodeId p_node, bool p_visible) {
	if (p_node != INVALID_NODE && (!dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT)) {
		return;
	}
	const NodeRef target = _ref(p_node);
	const NodeId old = _alive(focused) ? focused.id : INVALID_NODE;
	if (old == p_node) {
		if (p_node != INVALID_NODE) {
			dom.set_state(p_node, STATE_FOCUS_VISIBLE, p_visible);
		}
		return;
	}
	if (old != INVALID_NODE) {
		HtmlUI::Widgets::focus_left(*this, old); // a splitter the pad had hold of is let go
		forms.ime_commit(*this, old); // a composition in progress becomes text before `change` is decided (LineEdit::unedit)
		// An input's `change` fires when it loses focus with an edited value.
		if (_is_text_input(old)) {
			const String *v = dom.get_attribute(old, names().value);
			if ((v ? *v : String()) != focus_value) {
				_fire("change", old, true, false);
			}
		}
		LocalVector<NodeId> chain;
		ancestor_chain(dom, old, chain);
		if (hold.active && !hold.mouse && hold.node.id == old) {
			_hold_cancel(true); // a held key does not follow the focus
		}
		// (another player may have the same element, or one inside it, focused: its state stays)
		if (!_other_players_focus_inside(old, true)) {
			dom.set_state(old, STATE_FOCUS | STATE_FOCUS_VISIBLE | STATE_GAMEPAD, false);
		}
		for (NodeId n : chain) {
			if (!_other_players_focus_inside(n)) {
				dom.set_state(n, STATE_FOCUS_WITHIN, false);
			}
		}
		focused = NodeRef();
		_fire("blur", old, false, false, p_node);
		_fire("focusout", old, true, false, p_node);
		if (_alive(focused)) {
			// A `blur` or `focusout` handler gave the focus to an element itself (and that was a whole focus change, with its own events).
			// Like Chrome the change that was under way is dropped: the element the handler focused keeps the focus, and this one does
			// not take it as well (two elements would both be `:focus`).
			return;
		}
	}
	if (p_node != INVALID_NODE && _alive(target)) {
		LocalVector<NodeId> chain;
		ancestor_chain(dom, p_node, chain);
		focused = _ref(p_node);
		remembered_focus = focused;
		dom.set_state(p_node, STATE_FOCUS, true);
		dom.set_state(p_node, STATE_FOCUS_VISIBLE, p_visible);
		dom.set_state(p_node, STATE_GAMEPAD, p_visible && (active_player != 0 || HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD));
		_remember_group_focus(p_node);
		for (NodeId n : chain) {
			if (n != p_node) {
				dom.set_state(n, STATE_FOCUS_WITHIN, true);
			}
		}
		if (keyboard_modality && !ui_sound.quiet_focus) {
			_ui_sound(ComputedStyle::SOUND_FOCUS, p_node); // the keyboard or the gamepad moved the focus
		}
		if (_is_text_input(p_node)) {
			const String *v = dom.get_attribute(p_node, names().value);
			focus_value = v ? *v : String();
		}
		_fire("focus", p_node, false, false, old);
		_fire("focusin", p_node, true, false, old);
	}
	if (!player_focus.is_empty()) {
		// More than one player: the paint cache repaints the one focused chunk it knows of, so each player's element is marked itself, and
		// the page can tell whose ring it is (data-focus-player).
		for (const NodeId n : { old, p_node }) {
			if (n != INVALID_NODE && dom.is_alive(n)) {
				dom.mark_dirty(n, DIRTY_PAINT);
				_mark_player_focus(n);
			}
		}
	}
	if (active_player == 0) {
		forms.focus_changed(*this, old, p_node); // forms: IME, virtual keyboard, select-all on tab (a pad's player has none)
	}
	queue_update();
}

void HtmlView::_show_focus_ring() {
	if (!_alive(focused) || (dom.get(focused.id).state & STATE_FOCUS_VISIBLE)) {
		return;
	}
	_set_focus(focused.id, true);
	dom.set_state(focused.id, STATE_GAMEPAD, active_player != 0 || HtmlInputDevice::get_device() == HtmlInputDevice::DEVICE_GAMEPAD);
	queue_update();
}

void HtmlView::focus_node(NodeId p_node, bool p_focus_visible) {
	_focus_node(p_node, p_focus_visible, true);
}

void HtmlView::_focus_node(NodeId p_node, bool p_focus_visible, bool p_update) {
	if (p_update) {
		_update_if_pending(); // not update_now(): that runs the whole pass again even when nothing changed (every click on a button went through it, about 1 ms on a small page and 20 ms on 5,000 rows, task 219)
	}
	if (!_is_focusable(p_node)) {
		// focus() on an element that cannot take focus does nothing, like the DOM method.
		return;
	}
	// Like Chrome: what takes keyboard input (a text field, a select) shows its ring however it was focused; a button or a link only after a key.
	const bool focus_visible = p_focus_visible || keyboard_modality || _is_text_input(p_node) || (dom.is_alive(p_node) && dom.get(p_node).tag == names().select);
	_set_focus(p_node, focus_visible);
	if (active_player == 0 && !has_focus() && is_inside_tree() && focus_on_click && get_focus_mode() != FOCUS_NONE) {
		grab_focus();
	}
}

void HtmlView::blur_node(NodeId p_node) {
	if (_alive(focused) && focused.id == p_node) {
		_set_focus(INVALID_NODE, false);
	}
}

bool HtmlView::navigate_tab(bool p_backward) {
	update_now();
	LocalVector<NodeId> order;
	_collect_focusable(true, order);
	if (order.is_empty()) {
		return false;
	}
	keyboard_modality = true;
	int idx = -1;
	if (_alive(focused)) {
		for (uint32_t i = 0; i < order.size(); i++) {
			if (order[i] == focused.id) {
				idx = (int)i;
				break;
			}
		}
		if (idx < 0) {
			// Focus is on an element outside the tab order (tabindex=-1): continue from its place in tree order.
			LocalVector<NodeId> all;
			_collect_focusable(false, all);
			bool passed = false;
			for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
				if (n == focused.id) {
					passed = true;
					continue;
				}
				for (uint32_t i = 0; i < order.size(); i++) {
					if (order[i] == n) {
						if (passed && !p_backward) {
							_set_focus(n, true);
							scroll_node_into_view(n);
							return true;
						}
						if (!passed && p_backward) {
							idx = (int)i + 1; // the last candidate before the focused element
						}
					}
				}
			}
			if (p_backward && idx > 0) {
				idx = idx - 1;
				_set_focus(order[idx], true);
				scroll_node_into_view(order[idx]);
				return true;
			}
			return false;
		}
	}
	int next = idx + (p_backward ? -1 : 1);
	if (idx < 0) {
		next = p_backward ? (int)order.size() - 1 : 0;
	}
	if (next < 0 || next >= (int)order.size()) {
		if (modals.is_empty()) {
			return false; // past either end: Godot's own focus navigation takes over
		}
		next = next < 0 ? (int)order.size() - 1 : 0; // a modal dialog keeps Tab inside it
	}
	const NodeId target = _entry_redirect(idx >= 0 ? order[idx] : INVALID_NODE, order[next]);
	_set_focus(target, true);
	scroll_node_into_view(target);
	return true;
}

// CSS Spatial Navigation's idea in a simple form (view/html_view_scopes.cpp, which adds focus groups, wrapping and remembered
// focus): among the focusable elements that lie in the direction of travel, the one with the smallest distance along that
// direction, plus a penalty for sideways offset, minus a bonus for overlapping the current element's extent.
bool HtmlView::navigate_spatial(Direction p_direction) {
	bool trapped = false;
	return _spatial_impl(p_direction, trapped);
}

void HtmlView::_reveal_ancestors(NodeId p_node) {
	LocalVector<NodeId> found;
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		const String *hidden = dom.get_attribute(n, SNAME("hidden"));
		if (hidden && hidden->to_lower() == "until-found") {
			found.push_back(n);
		}
	}
	for (NodeId n : found) {
		_fire("beforematch", n, true, false);
	}
	for (NodeId n : found) {
		const String *hidden = dom.is_alive(n) ? dom.get_attribute(n, SNAME("hidden")) : nullptr;
		if (hidden && hidden->to_lower() == "until-found") { // a handler may have changed it
			dom.remove_attribute(n, SNAME("hidden"));
		}
	}
	// A closed <details> shows only its summary: a target inside it opens it, nearest first (the <details> the target is in, then
	// the ones around that).
	static const StringName details_tag("details");
	static const StringName open_attr("open");
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		if (dom.get(n).tag == details_tag && !dom.has_attribute(n, open_attr)) {
			dom.set_attribute(n, open_attr, String());
			_fire("toggle", n, false, false);
		}
	}
}

bool HtmlView::scroll_to_fragment(const String &p_fragment) {
	String fragment = p_fragment.begins_with("#") ? p_fragment.substr(1) : p_fragment;
	NodeId target = INVALID_NODE;
	if (!fragment.is_empty()) {
		// HTML "find a potential indicated element": the id as written, then percent-decoded, then an <a name>, then (case-insensitively
		// for the ASCII "top") the top of the document.
		for (int attempt = 0; attempt < 2 && target == INVALID_NODE; attempt++) {
			const String name = attempt == 0 ? fragment : fragment.uri_decode();
			if (attempt == 1 && name == fragment) {
				break;
			}
			target = dom.get_element_by_id(StringName(name));
			for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); target == INVALID_NODE && n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
				if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == names().a) {
					const String *nm = dom.get_attribute(n, SNAME("name"));
					if (nm && *nm == name) {
						target = n;
					}
				}
			}
		}
	}
	for (NodeId t = dom.next_in_tree_order(dom.get_document(), dom.get_document()); t != INVALID_NODE; t = dom.next_in_tree_order(t, dom.get_document())) {
		if (dom.get(t).state & STATE_TARGET) {
			dom.set_state(t, STATE_TARGET, false);
		}
	}
	if (target == INVALID_NODE) {
		if (fragment.is_empty() || fragment.to_lower() == "top") {
			scroll_to(Vector2(document_scroll.x, 0.0f), SCROLL_BEHAVIOR_INSTANT);
			return true;
		}
		return false;
	}
	dom.set_state(target, STATE_TARGET, true);
	_reveal_ancestors(target); // a target inside hidden=until-found or a closed <details> shows it first
	scroll_node_into_view(target, true);
	return true;
}

void HtmlView::scroll_node_into_view(NodeId p_node, bool p_align_start) {
	update_now();
	cv_pinned = p_node; // content-visibility: what it is in stays laid out (the view is on its way there)
	_force_geometry(p_node);
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_node);
	if (!it) {
		return;
	}
	// `scroll-margin` grows the rectangle that has to be visible.
	Vector4 margin; // top, right, bottom, left
	if (const ComputedStyle *st = _style_of(p_node)) {
		margin = Vector4(st->scroll_anchor().scroll_margin[0], st->scroll_anchor().scroll_margin[1], st->scroll_anchor().scroll_margin[2], st->scroll_anchor().scroll_margin[3]);
	}
	// Innermost scroll container first, then outwards to the document. After each scroll the target's on-screen rectangle
	// is read again, because moving an inner container moves the target inside the outer ones too.
	for (BoxId b = layout_tree.boxes[it->value].parent; b != INVALID_BOX; b = layout_tree.boxes[b].parent) {
		const Vector2 max_scroll = _max_scroll(b);
		if (max_scroll.x <= 0.0f && max_scroll.y <= 0.0f) {
			continue;
		}
		if (b != 0 && !(layout_tree.boxes[b].style && layout_tree.boxes[b].style->is_scroll_container())) {
			continue;
		}
		Rect2 target = _rect_of(p_node, true);
		target.position -= Vector2(margin.w, margin.x);
		target.size += Vector2(margin.w + margin.y, margin.x + margin.z);
		Rect2 client = b == 0 ? Rect2(Vector2(), get_size()) : layout_tree.boxes[b].scrollport_rect();
		if (b != 0) {
			client.position -= _scroll_of_ancestors(b);
		}
		// What the virtual keyboard covers is not visible, whichever container it is that has to scroll.
		client.size.y = MAX(0.0f, MIN(client.position.y + client.size.y, get_size().y - vk_inset) - client.position.y);
		// scroll-padding shrinks the region the target has to lie in.
		const ComputedStyle *container_style = b == 0 ? _style_of(_root_element()) : layout_tree.boxes[b].style;
		if (container_style) {
			const float pad[4] = {
				container_style->scroll_anchor().scroll_padding.v[0].kind == Length::AUTO ? 0.0f : container_style->scroll_anchor().scroll_padding.v[0].resolve(client.size.y),
				container_style->scroll_anchor().scroll_padding.v[1].kind == Length::AUTO ? 0.0f : container_style->scroll_anchor().scroll_padding.v[1].resolve(client.size.x),
				container_style->scroll_anchor().scroll_padding.v[2].kind == Length::AUTO ? 0.0f : container_style->scroll_anchor().scroll_padding.v[2].resolve(client.size.y),
				container_style->scroll_anchor().scroll_padding.v[3].kind == Length::AUTO ? 0.0f : container_style->scroll_anchor().scroll_padding.v[3].resolve(client.size.x),
			};
			client.position += Vector2(pad[3], pad[0]);
			client.size -= Vector2(pad[3] + pad[1], pad[0] + pad[2]);
		}
		Vector2 delta;
		if (p_align_start) {
			// An in-page link puts the target at the start of the scrollport, as far as the scroll range allows.
			delta.y = target.position.y - client.position.y;
			if (target.position.x < client.position.x || target.position.x + target.size.x > client.position.x + client.size.x) {
				delta.x = target.position.x - client.position.x;
			}
		} else {
			if (target.position.y < client.position.y) {
				delta.y = target.position.y - client.position.y;
			} else if (target.position.y + target.size.y > client.position.y + client.size.y) {
				delta.y = MIN(target.position.y - client.position.y, target.position.y + target.size.y - (client.position.y + client.size.y));
			}
			if (target.position.x < client.position.x) {
				delta.x = target.position.x - client.position.x;
			} else if (target.position.x + target.size.x > client.position.x + client.size.x) {
				delta.x = MIN(target.position.x - client.position.x, target.position.x + target.size.x - (client.position.x + client.size.x));
			}
		}
		Vector2 goal = scroller.destination(*this, b) + delta;
		// A snap container puts the target (or the snap area it is in) at its alignment, not just in view.
		if (scroller.snap_style(*this, b)) {
			for (NodeId a = p_node; a != INVALID_NODE && dom.is_alive(a) && dom.get(a).type == NODE_ELEMENT; a = dom.get(a).parent) {
				bool found = false;
				for (int axis = 0; axis < 2; axis++) {
					float pos = 0.0f;
					if ((axis == 0 ? delta.x != 0.0f : delta.y != 0.0f) && scroller.snap_position_of(*this, b, a, axis, pos)) {
						goal[axis] = pos;
						found = true;
					}
				}
				if (found) {
					break;
				}
			}
		}
		if (delta == Vector2() && goal == scroller.destination(*this, b)) {
			continue;
		}
		scroller.scroll_to(*this, b, goal, HtmlUI::ScrollController::SOURCE_FOCUS);
	}
}

void HtmlView::notify_subtree_removed(NodeId p_root) {
	if (p_root == INVALID_NODE || !dom.is_alive(p_root)) {
		return;
	}
	components.subtree_removed(*this, p_root); // components
	bindings.subtree_removed(*this, p_root); // binding
	static const StringName style_tag("style"), link_tag("link");
	for (NodeId n = p_root; n != INVALID_NODE; n = dom.next_in_tree_order(n, p_root)) {
		_sound_close_if_open(n); // a dialog or popover that goes while open sounds its close, no event: Chrome fires none
		if (_alive(focused) && focused.id == n) {
			_set_focus(INVALID_NODE, false);
		}
		if (_alive(hovered) && hovered.id == n) {
			hovered = NodeRef();
		}
		if (_alive(active_chain) && active_chain.id == n) {
			active_chain = NodeRef();
		}
		if (_alive(remembered_focus) && remembered_focus.id == n) {
			remembered_focus = NodeRef();
		}
		if (hold.active && _alive(hold.node) && hold.node.id == n) {
			_hold_cancel(false);
		}
		if (!player_focus.is_empty()) {
			_players_node_removed(n);
		}
		if (rare.is_made()) {
			rare->group_memory.erase(n);
			rare->dialog_return_values.erase(n);
		}
		dialog_previous_focus.erase(n);
		prompt_states.erase(n);
		_drop_listeners(n);
		HtmlConsole::detach_handlers(get_instance_id());
		on_handlers.erase(n);
		if (rare.is_made()) {
			rare->drag_drop.node_removed(*this, n);
		}
		pointers.node_removed(*this, n);
		ElementMotions::element_removed(this, n); // follow()
		scroll_positions.erase(n);
		scroller.node_removed(n);
		if (dom.get(n).tag == style_tag || dom.get(n).tag == link_tag) {
			sheets_dirty.note_removed();
		}
	}
	queue_update_for_dom();
}

void HtmlView::_clear_interaction_state() {
	focused = NodeRef();
	remembered_focus = NodeRef();
	hovered = NodeRef();
	active_chain = NodeRef();
	for (int i = 0; i < 3; i++) {
		pressed_target[i] = NodeRef();
	}
	hidden_children.clear();
	forms.clear(); // forms
	if (rare.is_made()) {
		rare->drag_drop.clear(*this);
		rare->widgets.clear();
	}
	pointers.clear();
	modals.clear();
	inert_roots.clear();
	dialog_previous_focus.clear();
	if (rare.is_made()) {
		rare->dialog_return_values.clear();
		rare->group_memory.clear();
	}
	prompt_states.clear();
	prompts_seen_version = UINT64_MAX;
	scroller.clear();
	hold = Hold();
	mouse_hold_press = false;
	cursor_node = INVALID_NODE;
	cursor_style_pos = Vector2(-1e9f, -1e9f);
	device_serial_seen = 0;
}

// ---------------------------------------------------------------------------------------------------------------------
// Activation and form controls

void HtmlView::click_node(NodeId p_node) {
	update_now();
	if (p_node == INVALID_NODE || !dom.is_alive(p_node)) {
		return;
	}
	if (dom.has_attribute(p_node, names().disabled) || _is_disabled_control(p_node)) {
		return;
	}
	Ref<HtmlEvent> ev = _new_event("click", p_node, true, true);
	const Rect2 r = _rect_of(p_node, true);
	ev->position = r.get_center();
	ev->detail = 1;
	if (dispatch_event(ev, p_node)) {
		_default_click_action(p_node);
	}
}

void HtmlView::_set_checked(NodeId p_node, bool p_checked) {
	if (p_checked) {
		dom.set_attribute(p_node, names().checked, String());
	} else {
		dom.remove_attribute(p_node, names().checked);
	}
	dom.set_state(p_node, STATE_CHECKED, p_checked);
}

void HtmlView::_sync_form_state(NodeId p_node) {
	if (!dom.is_alive(p_node) || dom.get(p_node).type != NODE_ELEMENT) {
		return;
	}
	const HtmlUI::Node &n = dom.get(p_node);
	if (n.tag == names().input) {
		dom.set_state(p_node, STATE_CHECKED, dom.has_attribute(p_node, names().checked));
	}
	if (n.tag == names().input || n.tag == names().button || n.tag == names().select || n.tag == names().textarea) {
		dom.set_state(p_node, STATE_DISABLED, dom.has_attribute(p_node, names().disabled));
	}
}

void HtmlView::_default_click_action(NodeId p_node) {
	// Activation behaviour: the nearest ancestor (or self) that does something when clicked.
	for (NodeId n = p_node; n != INVALID_NODE && dom.is_alive(n) && dom.get(n).type == NODE_ELEMENT; n = dom.get(n).parent) {
		const HtmlUI::Node &node = dom.get(n);
		if (dom.has_attribute(n, names().disabled) || _is_disabled_control(n)) {
			return;
		}
		if (HtmlUI::Widgets::click(*this, n)) {
			return; // a tab selects, a menu item chooses (view/html_view_widgets.cpp)
		}
		if (node.tag == names().button || node.tag == names().input) {
			_popover_invoker_activate(n); // popovertarget; a button that also submits a form still does
		}
		if (node.tag == names().input) {
			const String *type_attr = dom.get_attribute(n, names().type);
			const String type = type_attr ? type_attr->to_lower() : String("text");
			if (type == "checkbox") {
				if (forms.take_switch_drag(n)) {
					return; // a switch dragged to its state: the drag has set it
				}
				_set_checked(n, !(node.state & STATE_CHECKED));
				_fire("input", n, true, false);
				_fire("change", n, true, false);
			} else if (type == "radio") {
				if (!(node.state & STATE_CHECKED)) {
					forms.check_radio(*this, n); // forms: the group is per form owner
					_fire("input", n, true, false);
					_fire("change", n, true, false);
				}
			} else if (type == "submit") {
				NodeId form = INVALID_NODE;
				for (NodeId f = dom.get(n).parent; f != INVALID_NODE; f = dom.get(f).parent) {
					if (dom.get(f).tag == names().form) {
						form = f;
						break;
					}
				}
				if (form != INVALID_NODE) {
					forms.request_submit(*this, form, n); // forms: not while a control is invalid
				} else {
					_fire("submit", n, true, true);
				}
			} else if (type == "reset") {
				const NodeId form = FormControls::find_form(dom, n);
				if (form != INVALID_NODE && !dom.reaches_out(n, form)) {
					forms.reset_form(*this, form);
				}
			}
			return;
		}
		if (node.tag == names().button) {
			const String *type_attr = dom.get_attribute(n, names().type);
			if (!type_attr || type_attr->to_lower() == "submit") {
				NodeId form = INVALID_NODE;
				for (NodeId f = dom.get(n).parent; f != INVALID_NODE; f = dom.get(f).parent) {
					if (dom.get(f).tag == names().form) {
						form = f;
						break;
					}
				}
				if (form != INVALID_NODE) {
					forms.request_submit(*this, form, n); // forms
				}
			} else if (type_attr && type_attr->to_lower() == "reset") {
				const NodeId form = FormControls::find_form(dom, n);
				if (form != INVALID_NODE && !dom.reaches_out(n, form)) {
					forms.reset_form(*this, form);
				}
			}
			return;
		}
		if (node.tag == names().summary) {
			// The first <summary> of a <details> toggles it (HTML 4.11.1) and fires `toggle` on the <details>.
			const NodeId details = node.parent;
			if (details != INVALID_NODE && dom.is_alive(details) && dom.get(details).tag == SNAME("details")) {
				NodeId first_summary = INVALID_NODE;
				for (NodeId s = dom.get(details).first_child; s != INVALID_NODE; s = dom.get(s).next_sibling) {
					if (dom.get(s).type == NODE_ELEMENT && dom.get(s).tag == names().summary) {
						first_summary = s;
						break;
					}
				}
				if (first_summary == n) {
					if (dom.has_attribute(details, SNAME("open"))) {
						dom.remove_attribute(details, SNAME("open"));
					} else {
						dom.set_attribute(details, SNAME("open"), String());
					}
					_ui_sound(dom.has_attribute(details, SNAME("open")) ? ComputedStyle::SOUND_OPEN : ComputedStyle::SOUND_CLOSE, details);
					_fire("toggle", details, false, false);
					return;
				}
			}
		}
		if (node.tag == names().label) {
			// A label forwards the click to its control (the `for` target, or the first input inside it).
			forms.activate_label(*this, n, p_node); // forms: focus or click the labelled control
			return;
		}
		if (node.tag == names().a) {
			const String *href = dom.get_attribute(n, names().href);
			if (href && href->begins_with("#")) {
				// In-page link: the target element is scrolled to (and gets :target).
				scroll_to_fragment(href->substr(1));
			} else if (href && !node.inert && !href->strip_edges().is_empty()) {
				// Any other link is the game's to follow (task 650): the engine never opens a page, a file or a program by itself, above all
				// not for a link in text a player or a server wrote. The signal carries the href as written.
				const String target = *href;
				emit_signal(SNAME("link_clicked"), target, get_element_handle(n));
			}
			return;
		}
	}
}

void HtmlView::_text_input(NodeId p_node, const Ref<InputEventKey> &p_event) {
	// Text entry (caret, selection, clipboard, IME, maxlength, events) lives in view/form_controls.cpp: forms.key_down()
	// ran before this and consumed what it handles; what is left (Tab, Escape, shortcuts) is not text.
}

void HtmlView::_activate(NodeId p_node, bool p_from_keyboard) {
	if (p_node == INVALID_NODE || _is_disabled_control(p_node)) {
		return;
	}
	keyboard_modality = p_from_keyboard || keyboard_modality;
	if (_hold_duration_of(p_node) > 0.0f) {
		// A hold-to-confirm element activates when the accept input has been held long enough (HtmlView::_hold_tick).
		if (!hold.active) {
			_hold_start(p_node, StringName(ACTION_ACCEPT_NAME), false);
		}
		return;
	}
	_ui_sound(ComputedStyle::SOUND_PRESS, p_node);
	_haptic_for(p_node);
	click_node(p_node);
}

// ---------------------------------------------------------------------------------------------------------------------
// Keyboard, gamepad and the entry point

// accesskey (HTML): Alt plus the key the attribute names, as Chrome does on Linux and Windows (Ctrl+Alt on macOS, where Alt types
// symbols). The element takes focus and, unless it is something typed into, is clicked; several with one key take turns. A page's own
// keydown listener has seen the key first and can prevent it.
bool HtmlView::_access_key(const Ref<InputEventKey> &p_event) {
	if (p_event->is_echo() || !p_event->is_alt_pressed() || p_event->is_meta_pressed()) {
		return false;
	}
#ifdef MACOS_ENABLED
	if (!p_event->is_ctrl_pressed()) {
		return false;
	}
#else
	if (p_event->is_ctrl_pressed()) { // Ctrl+Alt is AltGr on many layouts: it types
		return false;
	}
#endif
	const int code = (int)p_event->get_keycode();
	if (code < 0x21 || code > 0x7E) {
		return false;
	}
	const char32_t wanted = String::char_lowercase((char32_t)code);
	static const AttrName accesskey("accesskey");
	LocalVector<NodeId> matches;
	for (NodeId n = dom.next_in_tree_order(dom.get_document(), dom.get_document()); n != INVALID_NODE; n = dom.next_in_tree_order(n, dom.get_document())) {
		if (dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		const String *keys = dom.get_attribute(n, accesskey);
		if (!keys) {
			continue;
		}
		bool named = false;
		for (const String &k : keys->split_spaces()) {
			if (k.length() == 1 && String::char_lowercase(k[0]) == wanted) {
				named = true;
				break;
			}
		}
		// What can be pressed: focusable, or (a label, a div with a click listener) drawn, not inert and not disabled.
		if (named && !_is_inert(n) && !_is_disabled_control(n) && layout_tree.node_to_box.has(n)) {
			matches.push_back(n);
		}
	}
	if (matches.is_empty()) {
		return false;
	}
	NodeId target = matches[0];
	if (_alive(focused)) {
		for (uint32_t i = 0; i < matches.size(); i++) {
			if (matches[i] == focused.id) {
				target = matches[(i + 1) % matches.size()];
				break;
			}
		}
	}
	keyboard_modality = true;
	const bool typed = _is_text_input(target) || dom.get(target).tag == names().select || (dom.get(target).tag == names().input && dom.get_attribute(target, names().type) && dom.get_attribute(target, names().type)->to_lower() == "range");
	if (_is_focusable(target)) {
		_focus_node(target, true, true);
	}
	if (!typed) {
		_activate(target, true);
	}
	return true;
}

bool HtmlView::_key_shows_focus_ring(const Ref<InputEventKey> &p_event) const {
	const Key kc = p_event->get_keycode();
	if (p_event->is_ctrl_pressed() || p_event->is_alt_pressed() || p_event->is_meta_pressed() || kc == Key::CTRL || kc == Key::ALT || kc == Key::META) {
		return false;
	}
	if (focus_visible_keys == FOCUS_VISIBLE_KEYS_ANY) {
		return true;
	}
	switch (kc) { // not Space: it presses a button, but it is also the jump key of many a game
		case Key::TAB:
		case Key::UP:
		case Key::DOWN:
		case Key::LEFT:
		case Key::RIGHT:
		case Key::ENTER:
		case Key::KP_ENTER:
		case Key::ESCAPE:
		case Key::HOME:
		case Key::END:
			return true;
		default:
			return false;
	}
}

void HtmlView::_key_event(const Ref<InputEventKey> &p_event) {
	_update_if_pending(); // (not update_now(): a key press is no reason to run the whole pass again)
	// Like Chrome: a key that is not a shortcut's (nothing held with Ctrl, Alt or Meta, nor one of them) is the keyboard in use, and what has
	// the focus shows its ring from here on, however it got it. A Tab with nowhere to go (a page of one element) is such a key.
	if (p_event->is_pressed() && _key_shows_focus_ring(p_event)) {
		keyboard_modality = true;
		_show_focus_ring();
	}
	NodeId target = _alive(focused) ? focused.id : dom.get_body();
	if (target == INVALID_NODE) {
		target = _root_element();
	}
	if (target == INVALID_NODE) {
		return;
	}
	Ref<HtmlEvent> ev = _new_event(p_event->is_pressed() ? "keydown" : "keyup", target, true, true);
	ev->key = HtmlEvent::dom_key_for(p_event);
	ev->code = HtmlEvent::dom_code_for(p_event);
	ev->keycode = (int)p_event->get_keycode();
	ev->repeat = p_event->is_echo();
	ev->input_event = p_event;
	ev->set_modifiers_from(p_event);
	if (!dispatch_event(ev, target)) {
		accept_event();
		return;
	}
	const Key kc = p_event->get_keycode();
	const NodeId f = _alive(focused) ? focused.id : INVALID_NODE;
	if (p_event->is_pressed()) {
		if (_access_key(p_event)) {
			accept_event();
			return;
		}
		if (kc == Key::TAB) {
			HtmlUI::Widgets::tab_pressed(*this); // a menu the focus is in closes first
			if (navigate_tab(p_event->is_shift_pressed())) {
				accept_event();
			}
			return;
		}
		if (f != INVALID_NODE && forms.key_down(*this, f, p_event)) { // forms
			accept_event();
			return;
		}
		if (f != INVALID_NODE && video_controls.key_down(*this, f, p_event)) { // <video controls>
			accept_event();
			return;
		}
		if (f != INVALID_NODE && HtmlUI::Widgets::key_down(*this, f, p_event)) { // tabs, menus and splitters (view/html_view_widgets.cpp)
			accept_event();
			return;
		}
		if (kc == Key::ESCAPE && !p_event->is_echo() && cancel_handled_event != p_event.ptr() && _popover_cancel_target() != INVALID_NODE) {
			request_cancel(); // the top modal dialog gets `cancel` and closes unless the page prevents it
			accept_event();
			return;
		}
		if (f != INVALID_NODE && _is_text_input(f)) {
			_text_input(f, p_event);
			if (!(p_event->is_ctrl_pressed() || p_event->is_meta_pressed())) {
				accept_event();
			}
			return;
		}
		if (rare.is_made() && rare->touch_selection.copy_key(*this, p_event)) { // Ctrl+C with page text selected
			accept_event();
			return;
		}
		if ((kc == Key::ENTER || kc == Key::KP_ENTER) && f != INVALID_NODE) {
			_activate(f, true);
			accept_event();
			return;
		}
		if (kc == Key::SPACE && f != INVALID_NODE && !p_event->is_echo()) {
			// A button or checkbox activates on space (we do it on key down: there is no separate "key held" state to show).
			_activate(f, _key_shows_focus_ring(p_event));
			accept_event();
			return;
		}
		if (_scroll_for_key(p_event)) {
			accept_event();
			return;
		}
		// Arrow keys move the focus the way the D-pad does (the keys only scroll where there is something to scroll).
		// A select and a range slider own the arrow keys (they change their value), so focus stays on them.
		bool owns_arrows = false;
		if (f != INVALID_NODE && dom.is_alive(f)) {
			const HtmlUI::Node &fn = dom.get(f);
			const String *ft = dom.get_attribute(f, names().type);
			owns_arrows = fn.tag == names().select || (fn.tag == names().input && ft && ft->to_lower() == "range");
		}
		if (!owns_arrows && (kc == Key::UP || kc == Key::DOWN || kc == Key::LEFT || kc == Key::RIGHT)) {
			_handle_nav_action(p_event, true);
		}
	} else if (kc == Key::ENTER || kc == Key::KP_ENTER || kc == Key::SPACE) {
		_hold_release(false, StringName(ACTION_ACCEPT_NAME));
	}
}

// The engine's default ui_accept has no gamepad button, so the bottom face button (A, Cross) activates here directly.
static bool _is_joy_accept(const Ref<InputEvent> &p_event) {
	Ref<InputEventJoypadButton> jb = p_event;
	return jb.is_valid() && jb->is_pressed() && jb->get_button_index() == JoyButton::A;
}

static bool _is_joy_back(const Ref<InputEvent> &p_event) {
	Ref<InputEventJoypadButton> jb = p_event;
	return jb.is_valid() && jb->is_pressed() && !jb->is_echo() && jb->get_button_index() == JoyButton::B;
}

// The four directions a pad can hold: the action, the way the focus moves and the key a form control gets for it.
static const struct {
	const char *action;
	HtmlView::Direction direction;
	Key key;
} NAV_DIRS[4] = {
	{ "ui_up", HtmlView::DIR_UP, Key::UP },
	{ "ui_down", HtmlView::DIR_DOWN, Key::DOWN },
	{ "ui_left", HtmlView::DIR_LEFT, Key::LEFT },
	{ "ui_right", HtmlView::DIR_RIGHT, Key::RIGHT },
};

// 0 to 3 (up, down, left, right) when the event is a D-pad button or stick tilt that presses a direction, else -1. Keys echo by themselves.
int HtmlView::_pad_direction_of(const Ref<InputEvent> &p_event) const {
	if (!p_event->is_class("InputEventJoypadButton") && !p_event->is_class("InputEventJoypadMotion")) {
		return -1;
	}
	for (int i = 0; i < 4; i++) {
		if (p_event->is_action_pressed(NAV_DIRS[i].action, true)) {
			return i;
		}
	}
	return -1;
}

void HtmlView::_nav_reset() {
	nav_held = 0;
	nav_repeat_dir = -1;
	nav_repeat_event.unref();
}

// A pad event that lets a held direction go (the button up, or the stick back under its dead zone or across to the other side).
void HtmlView::_nav_release(const Ref<InputEvent> &p_event) {
	if (!nav_held) {
		return;
	}
	for (int i = 0; i < 4; i++) {
		if ((nav_held & (1 << i)) && p_event->is_action_released(NAV_DIRS[i].action)) {
			nav_held &= ~(1 << i);
			if (nav_repeat_dir == i) {
				nav_repeat_dir = -1;
				nav_repeat_event.unref();
			}
		}
	}
}

// A stick sends a stream of motion events while it is held over: the step is made on the first, then repeats on a timer (the same rate
// as a drag's, html_ui/input/pad_repeat_*), until the direction is let go. What no event reports (focus lost, the view hidden) is
// caught by asking the input map whether the action is still down.
void HtmlView::_nav_repeat_tick(double p_delta) {
	if (!nav_held) {
		return;
	}
	Input *input = Input::get_singleton();
	for (int i = 0; i < 4; i++) {
		if ((nav_held & (1 << i)) && (view_inert || !input || !input->is_action_pressed(NAV_DIRS[i].action))) {
			nav_held &= ~(1 << i);
			if (nav_repeat_dir == i) {
				nav_repeat_dir = -1;
				nav_repeat_event.unref();
			}
		}
	}
	if (nav_repeat_dir < 0 || nav_repeat_event.is_null()) {
		return;
	}
	nav_repeat_wait -= p_delta;
	if (nav_repeat_wait <= 0.0) {
		const double interval = interaction_setting("html_ui/input/gamepad_repeat_interval", 140.0f) / 1000.0;
		nav_repeat_wait = MAX(nav_repeat_wait + interval, 0.0);
		const Ref<InputEvent> event = nav_repeat_event; // the step may run script that lets go
		_nav_step(event, nav_repeat_dir);
	}
}

bool HtmlView::_handle_nav_action(const Ref<InputEvent> &p_event, bool p_allow_key) {
	if ((!p_allow_key && p_event->is_class("InputEventKey")) || p_event->is_class("InputEventMouse") || p_event->is_class("InputEventScreenTouch") || p_event->is_class("InputEventScreenDrag")) {
		return false;
	}
	Ref<InputEventJoypadButton> released = p_event;
	if (released.is_valid() && !released->is_pressed() && released->get_button_index() == JoyButton::A) {
		_hold_release(false, StringName(ACTION_ACCEPT_NAME));
	}
	_nav_release(p_event);
	if (!p_event->is_pressed() || !InputMap::get_singleton()) {
		return false;
	}
	ensure_input_actions();
	const int pad_dir = _pad_direction_of(p_event);
	if (pad_dir >= 0) {
		if (nav_held & (1 << pad_dir)) {
			accept_event(); // the stick is still over: this is one more of its stream of motion events, not another push
			return true;
		}
		// The left stick moves the virtual cursor, not the focus: nothing to repeat.
		Ref<InputEventJoypadMotion> jm = p_event;
		if (!(virtual_cursor_enabled && jm.is_valid() && (jm->get_axis() == JoyAxis::LEFT_X || jm->get_axis() == JoyAxis::LEFT_Y))) {
			nav_held |= 1 << pad_dir;
			nav_repeat_dir = pad_dir;
			nav_repeat_event = p_event;
			nav_repeat_wait = interaction_setting("html_ui/input/gamepad_repeat_delay", 400.0f) / 1000.0;
		}
	}
	if (_nav_step(p_event, pad_dir)) {
		accept_event();
		return true;
	}
	return false; // nothing further that way: Godot's own focus navigation may move on to the next Control
}

bool HtmlView::_nav_step(const Ref<InputEvent> &p_event, int p_direction) {
	if (forms.context_menu_nav(*this, p_event) || forms.popup_nav(*this, p_event)) { // forms: the open context menu or select picker owns up, down, accept and cancel
		return true;
	}
	if (virtual_cursor_enabled) {
		// The left stick moves the virtual cursor, not the focus.
		Ref<InputEventJoypadMotion> jm = p_event;
		if (jm.is_valid() && (jm->get_axis() == JoyAxis::LEFT_X || jm->get_axis() == JoyAxis::LEFT_Y)) {
			return true;
		}
	}
	if (_is_joy_back(p_event) && (HtmlUI::Widgets::pad_cancel(*this) || HtmlUI::Widgets::pad_back(*this))) {
		return true; // B lets a grabbed splitter go, or closes a menu
	}
	if (p_event->is_action_pressed("html_ui_page_previous", true) || p_event->is_action_pressed("html_ui_page_next", true)) {
		if (HtmlUI::Widgets::pad_shoulder(*this, p_event->is_action_pressed("html_ui_page_next", true))) {
			return true; // the shoulder buttons change tab where there is a tab list
		}
		return _page_scroll(p_event->is_action_pressed("html_ui_page_next", true) ? 1 : -1);
	}
	int dir = p_direction;
	if (dir < 0) { // a key (its own echoes repeat it)
		for (int i = 0; i < 4 && dir < 0; i++) {
			if (p_event->is_action_pressed(NAV_DIRS[i].action, true)) {
				dir = i;
			}
		}
	}
	if (dir < 0) {
		if (p_event->is_action_pressed("ui_accept") || _is_joy_accept(p_event)) {
			if (_alive(focused)) {
				_show_focus_ring(); // the pad's confirm says what it presses, as Enter does
				if (HtmlUI::Widgets::pad_accept(*this, focused.id)) {
					return true; // a splitter is grabbed, or let go
				}
				_activate(focused.id, true);
				return true;
			}
		}
		return false;
	}
	// A range slider and a drop-down select own the directions their keys use: the pad changes the value instead of leaving.
	if (p_event->is_class("InputEventJoypadButton") || p_event->is_class("InputEventJoypadMotion")) {
		if (_alive(focused) && (forms.pad_step(*this, focused.id, NAV_DIRS[dir].key) || HtmlUI::Widgets::pad_step(*this, focused.id, NAV_DIRS[dir].key))) {
			return true;
		}
	}
	bool trapped = false;
	if (_spatial_impl(NAV_DIRS[dir].direction, trapped)) {
		return true;
	}
	_show_focus_ring(); // nowhere to go (a page of one element): the push still shows where the focus is
	return trapped;
}

void HtmlView::gui_input(const Ref<InputEvent> &p_event) {
	Control::gui_input(p_event);
	ERR_FAIL_COND(p_event.is_null());
	_catch_up(); // (what it starts is timed from now)
	_rouse(); // (a press, a hold or a drag that needs ticks)
	pool_dirty |= POOL_INPUT; // (a pointer, a key or a touch reached the page: more than a reset undoes)
	if (device_players.is_empty() || _player_of_event(p_event) == 0) {
		note_input_event(p_event);
	}
	if (tooltips.is_showing() || tooltips.get_owner() != INVALID_NODE) {
		Ref<InputEventMouseButton> press = p_event;
		Ref<InputEventKey> key = p_event;
		if ((press.is_valid() && press->is_pressed()) || (key.is_valid() && key->is_pressed())) {
			tooltips.dismiss(*this); // a press, a key or the wheel (a wheel turn is a press of a wheel button)
		}
	}
	if (view_inert) {
		return; // a screen under another one, or a view the page made inert: no events at all
	}
	if (!device_players.is_empty() && _player_of_event(p_event) != 0) {
		return; // a pad that belongs to another player: input() has taken it for that player (and told a recorder of it)
	}
	if (input_tap) {
		input_tap(this, p_event);
	}
	if (rare.is_made() && rare->touch_selection.swallows_mouse(*this, p_event)) { // the mouse events Godot made of a touch the selection took
		accept_event();
		return;
	}
	// (a view with no drag state has only the pick up of a focused draggable element to start one)
	if ((rare.is_made() || (_alive(focused) && HtmlUI::DragDrop::is_pick_up_input(p_event) && HtmlUI::DragDrop::pickable_for(*this, focused.id) != INVALID_NODE)) && rare.make().drag_drop.nav_input(*this, p_event)) { // pick up, move, put down or cancel a drag with the keyboard or a pad
		accept_event();
		return;
	}
	if (_cursor_joy_click(p_event)) {
		accept_event();
		return;
	}
	if (!external_action_routing && _route_input_actions(p_event)) {
		accept_event();
		return;
	}
	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		_mouse_motion(mm);
		return;
	}
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		_mouse_button(mb);
		return;
	}
	Ref<InputEventKey> k = p_event;
	if (k.is_valid()) {
		_key_event(k);
		return;
	}
	if (p_event->is_class("InputEventScreenTouch") || p_event->is_class("InputEventScreenDrag")) {
		_touch_event(p_event);
		return;
	}
	if (p_event->is_class("InputEventMagnifyGesture") || p_event->is_class("InputEventPanGesture")) {
		if (pointers.gesture_input(*this, p_event)) { // -godot-pinch, -godot-pan
			accept_event();
		}
		return;
	}
	_handle_nav_action(p_event);
}
