/**************************************************************************/
/*  html_screens.cpp                                                      */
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

#include "html_screens.h"

#include "html_api_check.h"

#include "core/input/input_map.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"

static const char *const state_names[] = { "entering", "active", "inactive", "leaving" };
static const char *const state_classes[] = { "-godot-screen-entering", "-godot-screen-active", "-godot-screen-inactive", "-godot-screen-leaving" };

void HtmlScreenStack::_bind_methods() {
	ClassDB::bind_method(D_METHOD("push", "screen", "options"), &HtmlScreenStack::push, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("replace", "screen", "options"), &HtmlScreenStack::replace, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("pop", "result"), &HtmlScreenStack::pop, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("back"), &HtmlScreenStack::back);
	ClassDB::bind_method(D_METHOD("route_action", "action", "pressed", "strength", "echo", "player"), &HtmlScreenStack::route_action, DEFVAL(true), DEFVAL(1.0f), DEFVAL(false), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("clear"), &HtmlScreenStack::clear);
	ClassDB::bind_method(D_METHOD("get_top"), &HtmlScreenStack::get_top);
	ClassDB::bind_method(D_METHOD("get_depth"), &HtmlScreenStack::get_depth);
	ClassDB::bind_method(D_METHOD("get_screens"), &HtmlScreenStack::get_screens);
	ClassDB::bind_method(D_METHOD("get_screen_state", "screen"), &HtmlScreenStack::get_screen_state);
	ClassDB::bind_method(D_METHOD("set_transition_timeout", "msec"), &HtmlScreenStack::set_transition_timeout_msec);
	ClassDB::bind_method(D_METHOD("get_transition_timeout"), &HtmlScreenStack::get_transition_timeout_msec);
	ClassDB::bind_method(D_METHOD("set_allow_pop_root", "allow"), &HtmlScreenStack::set_allow_pop_root);
	ClassDB::bind_method(D_METHOD("get_allow_pop_root"), &HtmlScreenStack::get_allow_pop_root);
	ClassDB::bind_method(D_METHOD("set_handle_back", "handle"), &HtmlScreenStack::set_handle_back);
	ClassDB::bind_method(D_METHOD("get_handle_back"), &HtmlScreenStack::get_handle_back);
	ClassDB::bind_method(D_METHOD("set_stylesheets", "stylesheets"), &HtmlScreenStack::set_stylesheets);
	ClassDB::bind_method(D_METHOD("get_stylesheets"), &HtmlScreenStack::get_stylesheets);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transition_timeout", PROPERTY_HINT_RANGE, "0,10000,1,or_greater,suffix:ms"), "set_transition_timeout", "get_transition_timeout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "allow_pop_root"), "set_allow_pop_root", "get_allow_pop_root");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "handle_back"), "set_handle_back", "get_handle_back");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "stylesheets", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("CssStyleSheet")), "set_stylesheets", "get_stylesheets");

	ADD_SIGNAL(MethodInfo("screen_pushed", PropertyInfo(Variant::OBJECT, "screen", PROPERTY_HINT_NODE_TYPE, "HtmlView", PROPERTY_USAGE_DEFAULT, "HtmlView")));
	ADD_SIGNAL(MethodInfo("screen_popped", PropertyInfo(Variant::OBJECT, "screen", PROPERTY_HINT_NODE_TYPE, "HtmlView", PROPERTY_USAGE_DEFAULT, "HtmlView"), PropertyInfo(Variant::NIL, "result", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("screen_removed", PropertyInfo(Variant::OBJECT, "screen", PROPERTY_HINT_NODE_TYPE, "HtmlView", PROPERTY_USAGE_DEFAULT, "HtmlView")));
	ADD_SIGNAL(MethodInfo("back_requested", PropertyInfo(Variant::OBJECT, "screen", PROPERTY_HINT_NODE_TYPE, "HtmlView", PROPERTY_USAGE_DEFAULT, "HtmlView")));

	BIND_ENUM_CONSTANT(STATE_ENTERING);
	BIND_ENUM_CONSTANT(STATE_ACTIVE);
	BIND_ENUM_CONSTANT(STATE_INACTIVE);
	BIND_ENUM_CONSTANT(STATE_LEAVING);
}

void HtmlScreenStack::set_stylesheets(const TypedArray<CssStyleSheet> &p_sheets) {
	stylesheets.clear();
	for (int i = 0; i < p_sheets.size(); i++) {
		Ref<CssStyleSheet> s = p_sheets[i];
		if (s.is_valid()) {
			stylesheets.push_back(s);
		}
	}
}

TypedArray<CssStyleSheet> HtmlScreenStack::get_stylesheets() const {
	TypedArray<CssStyleSheet> r;
	for (const Ref<CssStyleSheet> &s : stylesheets) {
		r.push_back(s);
	}
	return r;
}

void HtmlScreenStack::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_internal(true);
			set_process_input(true);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_tick(get_process_delta_time());
		} break;
		case NOTIFICATION_WM_GO_BACK_REQUEST: {
			if (handle_back) {
				back(); // the Android back button
			}
		} break;
	}
}

HtmlView *HtmlScreenStack::_make_view(const Variant &p_screen) {
	HtmlView *view = nullptr;
	if (p_screen.get_type() == Variant::OBJECT) {
		Object *object = p_screen;
		view = Object::cast_to<HtmlView>(object);
		if (!view) {
			Ref<HtmlDocument> doc = p_screen;
			ERR_FAIL_COND_V_MSG(doc.is_null(), nullptr, "A screen is an HtmlView, an HtmlDocument, the path of a .html file or the tag of a registered component.");
			view = memnew(HtmlView);
			view->set_document(doc);
		}
	} else if (p_screen.get_type() == Variant::STRING || p_screen.get_type() == Variant::STRING_NAME) {
		const String text = p_screen;
		ERR_FAIL_COND_V_MSG(text.is_empty(), nullptr, "A screen needs a document path or a component tag.");
		view = memnew(HtmlView);
		if (text.contains("/") || text.ends_with(".html")) {
			Ref<HtmlDocument> doc = ResourceLoader::load(text, "HtmlDocument");
			if (doc.is_null()) {
				memdelete(view);
				ERR_FAIL_V_MSG(nullptr, vformat("Could not load the screen document '%s'.", text));
			}
			view->set_document(doc);
		} else {
			view->load_html_string(vformat("<%s></%s>", text, text));
		}
	} else {
		ERR_FAIL_V_MSG(nullptr, "A screen is an HtmlView, an HtmlDocument, the path of a .html file or the tag of a registered component.");
	}
	if (!stylesheets.is_empty()) {
		TypedArray<CssStyleSheet> sheets = view->get_stylesheets();
		for (const Ref<CssStyleSheet> &s : stylesheets) {
			sheets.push_back(s);
		}
		view->set_stylesheets(sheets);
	}
	view->set_external_action_routing(true);
	return view;
}

bool HtmlScreenStack::_is_live(const Screen &p_screen) const {
	HtmlView *view = p_screen.view();
	return view && !view->is_queued_for_deletion() && view->get_parent() == this;
}

int HtmlScreenStack::_find_screen(ObjectID p_id) const {
	for (int i = 0; i < screens.size(); i++) {
		if (screens[i].id == p_id) {
			return i;
		}
	}
	return -1;
}

// The game owns the screens' nodes: it may free one (`stack.get_top().free()`), queue it for deletion or take it out of the stack, with
// no word to the stack. A screen is gone for the stack as soon as that has happened; the screen under a top that went gets the focus
// and the input back (p_activate: not for a call that is about to cover it anyway).
void HtmlScreenStack::_prune(bool p_activate) {
	bool top_lost = !screens.is_empty() && !_is_live(screens[screens.size() - 1]);
	bool changed = top_lost;
	for (int i = 0; i < screens.size() && !changed; i++) {
		changed = !_is_live(screens[i]);
	}
	if (changed) {
		Vector<Screen> kept;
		for (const Screen &s : screens) {
			if (_is_live(s)) {
				kept.push_back(s);
			}
		}
		screens = kept;
	}
	bool leaving_changed = false;
	for (int i = 0; i < leaving.size() && !leaving_changed; i++) {
		leaving_changed = !_is_live(leaving[i]);
	}
	if (leaving_changed) {
		Vector<Screen> kept;
		for (const Screen &s : leaving) {
			if (_is_live(s)) {
				kept.push_back(s);
			}
		}
		leaving = kept;
	}
	if (changed) {
		_apply_hide_below();
		if (top_lost && p_activate) {
			_activate_top();
		}
	}
}

void HtmlScreenStack::_fire(HtmlView *p_view, const String &p_type) {
	Ref<HtmlElement> root = p_view->get_document_element();
	if (root.is_valid()) {
		Ref<HtmlEvent> ev = HtmlEvent::create(p_type, false, false);
		root->dispatch_event(ev);
	}
}

void HtmlScreenStack::_set_state(Screen &p_screen, State p_state) {
	p_screen.state = p_state;
	HtmlView *view = p_screen.view();
	if (!view) {
		return;
	}
	Ref<HtmlElement> root = view->get_document_element();
	if (root.is_null()) {
		return;
	}
	for (int i = 0; i < 4; i++) {
		if (i != p_state) {
			root->remove_class(state_classes[i]);
		}
	}
	root->add_class(state_classes[p_state]);
	root->set_attribute("data-state", state_names[p_state]);
}

// Makes the top screen the active one: input and focus come back to it, and it hears `screen-enter`. Each step can run a handler of the
// page (focus events, `screen-enter`) that frees or pushes screens, so the screen is looked up again after each.
void HtmlScreenStack::_activate_top() {
	if (screens.is_empty()) {
		return;
	}
	const ObjectID id = screens[screens.size() - 1].id;
	HtmlView *view = nullptr;
	{
		Screen &top = screens.write[screens.size() - 1];
		view = top.view();
		ERR_FAIL_NULL(view);
		view->set_inert(false);
		if (top.state != STATE_ENTERING) {
			_set_state(top, STATE_ACTIVE);
		}
	}
	if (view->is_inside_tree() && !view->has_focus()) {
		view->grab_focus();
	}
	view = ObjectDB::get_instance<HtmlView>(id);
	if (!view) {
		return;
	}
	view->focus_first(HtmlInputDevice::get_device() != HtmlInputDevice::DEVICE_KEYBOARD);
	view = ObjectDB::get_instance<HtmlView>(id);
	if (!view) {
		return;
	}
	_fire(view, "screen-enter");
}

// The screens under the topmost one that is past its enter transition and covers them are hidden (not drawn, not updated); the others
// show. A screen covers them when it was pushed with `hide_below: true`, or, when it did not say, when it takes input and paints an opaque
// page over the whole stack (`hide_below: false` keeps the screens below in either case).
void HtmlScreenStack::_apply_hide_below() {
	int cover = -1;
	const Rect2 area(Point2(), get_size());
	for (int i = screens.size() - 1; i >= 0 && cover < 0; i--) {
		const Screen &s = screens[i];
		if (s.state == STATE_ENTERING) {
			continue;
		}
		if (s.hide_mode == 1) {
			cover = i;
		} else if (s.hide_mode < 0 && s.blocks_input && i > 0) {
			const HtmlView *v = s.view();
			if (v && (v->is_visible() || s.hidden) && v->covers_opaquely(area)) { // (a screen the stack hid still covers: its page is as it was)
				cover = i;
			}
		}
	}
	for (int i = 0; i < screens.size(); i++) {
		Screen &s = screens.write[i];
		const bool hide = i < cover;
		if (hide != s.hidden) {
			s.hidden = hide;
			if (HtmlView *view = s.view()) {
				view->set_visible(!hide);
			}
		}
	}
}

// The keys push() and replace() read from their options (task 650: anything else is a misspelling, and used to be ignored without a word).
static const Vector<String> &_option_names() {
	static const Vector<String> names = { "blocks_input", "hide_below" };
	return names;
}

HtmlView *HtmlScreenStack::push(const Variant &p_screen, const Dictionary &p_options) {
	HtmlUI::api_check_option_keys("push", p_options, _option_names());
	_prune(false);
	HtmlView *view = _make_view(p_screen);
	ERR_FAIL_NULL_V(view, nullptr);
	const ObjectID view_id = view->get_instance_id();
	const bool blocks = p_options.get("blocks_input", true);
	if (!screens.is_empty()) {
		const ObjectID below_id = screens[screens.size() - 1].id;
		if (HtmlView *below_view = ObjectDB::get_instance<HtmlView>(below_id)) {
			_fire(below_view, "screen-leave"); // the page's handler may push, pop, clear or free: the screen is found again by its id
		}
		// Everything from the screen that was the top (a handler of its `screen-leave` may have pushed more) is covered now. If the handler
		// took that screen off, the top there is now is the one covered.
		_prune(false);
		int from = _find_screen(below_id);
		if (from < 0) {
			from = MAX(screens.size() - 1, 0);
		}
		for (int i = from; i < screens.size(); i++) {
			Screen &covered = screens.write[i];
			if (covered.state != STATE_ENTERING) {
				_set_state(covered, STATE_INACTIVE);
			}
			if (blocks) {
				if (HtmlView *covered_view = covered.view()) {
					covered_view->set_inert(true);
				}
			}
		}
	}
	view = ObjectDB::get_instance<HtmlView>(view_id);
	ERR_FAIL_NULL_V(view, nullptr);
	if (view->get_parent() != this) {
		if (view->get_parent()) {
			view->get_parent()->remove_child(view);
		}
		add_child(view);
	}
	view->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	Screen s;
	s.id = view_id;
	s.blocks_input = blocks;
	s.hide_mode = p_options.has("hide_below") ? ((bool)p_options["hide_below"] ? 1 : 0) : -1;
	screens.push_back(s);
	_set_state(screens.write[screens.size() - 1], STATE_ENTERING);
	view->update_now(); // the entering style is computed before the active one replaces it, so the transition has a start
	_activate_top();
	view = ObjectDB::get_instance<HtmlView>(view_id);
	if (view) {
		emit_signal(SNAME("screen_pushed"), view);
	}
	return ObjectDB::get_instance<HtmlView>(view_id);
}

void HtmlScreenStack::_begin_leave(Screen p_screen, const Variant &p_result) {
	HtmlView *view = p_screen.view();
	if (!view) {
		return;
	}
	_fire(view, "screen-leave");
	view = p_screen.view(); // the handler may have freed it
	if (!view) {
		return;
	}
	view->set_inert(true);
	view->set_mouse_filter(MOUSE_FILTER_IGNORE); // it is on top until its transition ends, and must not eat the clicks meant for what is under it
	_set_state(p_screen, STATE_LEAVING);
	view->update_now();
	if (!p_screen.view()) {
		return;
	}
	p_screen.frames = 0;
	p_screen.time = 0.0f;
	p_screen.result = p_result;
	leaving.push_back(p_screen);
	view = p_screen.view();
	if (view) {
		emit_signal(SNAME("screen_popped"), view, p_result);
	}
}

HtmlView *HtmlScreenStack::pop(const Variant &p_result) {
	_prune(false);
	ERR_FAIL_COND_V(screens.is_empty(), nullptr);
	const Screen top = screens[screens.size() - 1];
	screens.remove_at(screens.size() - 1);
	_begin_leave(top, p_result);
	_activate_top();
	_apply_hide_below(); // what the leaving screen covered shows again under it
	return top.view();
}

HtmlView *HtmlScreenStack::replace(const Variant &p_screen, const Dictionary &p_options) {
	_prune(false);
	if (screens.is_empty()) {
		return push(p_screen, p_options); // which checks the options
	}
	HtmlUI::api_check_option_keys("replace", p_options, _option_names());
	HtmlView *view = _make_view(p_screen);
	ERR_FAIL_NULL_V(view, nullptr);
	const ObjectID view_id = view->get_instance_id();
	const Screen top = screens[screens.size() - 1];
	screens.remove_at(screens.size() - 1);
	_begin_leave(top, Variant());
	view = ObjectDB::get_instance<HtmlView>(view_id);
	ERR_FAIL_NULL_V(view, nullptr);
	if (view->get_parent() != this) {
		if (view->get_parent()) {
			view->get_parent()->remove_child(view);
		}
		add_child(view);
	}
	view->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	Screen s;
	s.id = view_id;
	s.blocks_input = p_options.get("blocks_input", true);
	s.hide_mode = p_options.has("hide_below") ? ((bool)p_options["hide_below"] ? 1 : 0) : -1;
	screens.push_back(s);
	_set_state(screens.write[screens.size() - 1], STATE_ENTERING);
	view->update_now();
	_activate_top();
	view = ObjectDB::get_instance<HtmlView>(view_id);
	if (view) {
		emit_signal(SNAME("screen_pushed"), view);
	}
	return ObjectDB::get_instance<HtmlView>(view_id);
}

bool HtmlScreenStack::back() {
	_prune(true);
	if (screens.is_empty()) {
		return false;
	}
	const ObjectID top_id = screens[screens.size() - 1].id;
	HtmlView *top = ObjectDB::get_instance<HtmlView>(top_id);
	ERR_FAIL_NULL_V(top, false);
	if (top->request_cancel()) {
		return true; // a modal dialog took it, or the screen handles `cancel` itself
	}
	if (screens.is_empty() || screens[screens.size() - 1].id != top_id) {
		return true; // its `cancel` handler already did something to the stack (popped the screen, replaced it, freed it): not a second pop
	}
	if (screens.size() <= 1 && !allow_pop_root) {
		top = ObjectDB::get_instance<HtmlView>(top_id);
		if (top) {
			emit_signal(SNAME("back_requested"), top);
		}
		return false;
	}
	pop();
	return true;
}

bool HtmlScreenStack::route_action(const StringName &p_action, bool p_pressed, float p_strength, bool p_echo, int p_player) {
	actions_down[p_action] = p_pressed;
	return _route(p_action, p_pressed, p_echo, p_strength, Ref<InputEvent>(), p_player);
}

// A screen is cleared from the handler of one of its own buttons (the click that starts the game), so it must not be freed under that
// handler: with a main loop it goes at the end of the frame.
static void _dispose_screen(HtmlView *p_view) {
	if (SceneTree::get_singleton()) {
		p_view->queue_free();
	} else {
		memdelete(p_view);
	}
}

void HtmlScreenStack::clear() {
	// The lists are emptied first: taking a child out runs the page's exit handlers, which may call the stack again.
	const Vector<Screen> gone = screens;
	const Vector<Screen> gone_leaving = leaving;
	screens.clear();
	leaving.clear();
	for (const Vector<Screen> *list : { &gone, &gone_leaving }) {
		for (const Screen &s : *list) {
			HtmlView *view = s.view();
			if (!view) {
				continue;
			}
			if (view->get_parent() == this) {
				remove_child(view);
			}
			_dispose_screen(view);
		}
	}
}

HtmlView *HtmlScreenStack::get_top() const {
	for (int i = screens.size() - 1; i >= 0; i--) {
		if (_is_live(screens[i])) {
			return screens[i].view();
		}
	}
	return nullptr;
}

int HtmlScreenStack::get_depth() const {
	int depth = 0;
	for (const Screen &s : screens) {
		if (_is_live(s)) {
			depth++;
		}
	}
	return depth;
}

TypedArray<HtmlView> HtmlScreenStack::get_screens() const {
	TypedArray<HtmlView> r;
	for (const Screen &s : screens) {
		if (_is_live(s)) {
			r.push_back(s.view());
		}
	}
	return r;
}

HtmlScreenStack::State HtmlScreenStack::get_screen_state(HtmlView *p_view) const {
	if (!p_view) {
		return STATE_INACTIVE;
	}
	const ObjectID id = p_view->get_instance_id();
	for (const Screen &s : screens) {
		if (s.id == id) {
			return s.state;
		}
	}
	for (const Screen &s : leaving) {
		if (s.id == id) {
			return s.state;
		}
	}
	return STATE_INACTIVE;
}

void HtmlScreenStack::_tick_entering() {
	for (int i = 0; i < screens.size(); i++) {
		Screen &s = screens.write[i];
		if (s.state == STATE_ENTERING && ++s.frames >= 2) {
			_set_state(s, i == screens.size() - 1 ? STATE_ACTIVE : STATE_INACTIVE);
		}
	}
	_apply_hide_below();
}

void HtmlScreenStack::step_states_for_test() {
	_prune(true);
	_tick_entering();
}

void HtmlScreenStack::_tick(double p_delta) {
	_prune(true);
	_tick_entering();
	// What is done leaving comes off the list first: `screen_removed` is a signal, and its handler may push, pop or clear.
	Vector<ObjectID> done;
	for (int i = leaving.size() - 1; i >= 0; i--) {
		Screen &s = leaving.write[i];
		HtmlView *view = s.view();
		if (!view) {
			leaving.remove_at(i);
			continue;
		}
		s.time += (float)p_delta;
		s.frames++;
		if ((s.frames >= 2 && !view->is_animating()) || s.time >= transition_timeout) {
			done.push_back(s.id);
			leaving.remove_at(i);
		}
	}
	for (const ObjectID &id : done) {
		HtmlView *view = ObjectDB::get_instance<HtmlView>(id);
		if (!view) {
			continue;
		}
		emit_signal(SNAME("screen_removed"), view);
		view = ObjectDB::get_instance<HtmlView>(id);
		if (!view) {
			continue; // the handler freed it, or `clear()` did
		}
		if (view->get_parent() == this) {
			remove_child(view);
		}
		if (view->is_inside_tree()) {
			view->queue_free();
		} else {
			memdelete(view);
		}
	}
}

void HtmlScreenStack::process_for_test(double p_delta) {
	Vector<ObjectID> ids;
	for (const Screen &s : screens) {
		ids.push_back(s.id);
	}
	for (const Screen &s : leaving) {
		ids.push_back(s.id);
	}
	for (const ObjectID &id : ids) {
		if (HtmlView *view = ObjectDB::get_instance<HtmlView>(id)) {
			view->process_frame_for_test(p_delta);
		}
	}
	_tick(p_delta);
}

// Actions go to the top screen first and then down through the screens that are still active (a screen that blocks input leaves
// the ones below inert), until a handler stops one. What nobody took and is ui_cancel goes back. A handler may change the stack (a
// click that starts the game clears it): the screens are the ones there were when the action came, and one that has left the stack
// since is not asked.
bool HtmlScreenStack::_route(const StringName &p_action, bool p_pressed, bool p_echo, float p_strength, const Ref<InputEvent> &p_event, int p_player) {
	_prune(true);
	Vector<ObjectID> order;
	for (int i = screens.size() - 1; i >= 0; i--) {
		order.push_back(screens[i].id);
	}
	for (const ObjectID &id : order) {
		HtmlView *view = _find_screen(id) >= 0 ? ObjectDB::get_instance<HtmlView>(id) : nullptr;
		if (!view) {
			continue;
		}
		if (view->is_inert()) {
			break;
		}
		if (p_player == 0 ? view->dispatch_action(p_action, p_pressed, p_echo, p_strength, p_event) : view->route_action(p_action, p_pressed, p_strength, p_echo, p_player)) {
			return true;
		}
	}
	if (p_pressed && !p_echo && handle_back && String(p_action) == "ui_cancel") {
		return back();
	}
	return false;
}

void HtmlScreenStack::input(const Ref<InputEvent> &p_event) {
	if (p_event.is_null()) {
		return;
	}
	if (HtmlView::input_tap) {
		HtmlView::input_tap(this, p_event);
	}
	_prune(true);
	InputMap *map = InputMap::get_singleton();
	const bool relevant = p_event->is_class("InputEventKey") || p_event->is_class("InputEventJoypadButton") || p_event->is_class("InputEventJoypadMotion") || p_event->is_class("InputEventMouseButton") || p_event->is_class("InputEventScreenTouch") || p_event->is_class("InputEventAction");
	if (screens.is_empty() || !is_visible_in_tree()) {
		// Nothing to route to, but a key that closed the last screen is released now: remember that, or the action stays "held" and the next
		// real press is taken for a repeat and lost.
		if (map && relevant && !actions_down.is_empty()) {
			Vector<StringName> held;
			HtmlInputDevice::actions_for_event(p_event, held);
			for (const StringName &name : held) {
				const bool down = p_event->is_action(name) ? p_event->is_action_pressed(name, true) : p_event->is_pressed();
				if (!down && actions_down.has(name)) {
					actions_down[name] = false;
				}
			}
		}
		return;
	}
	Vector<ObjectID> ids;
	for (const Screen &s : screens) {
		ids.push_back(s.id);
	}
	for (const ObjectID &id : ids) {
		if (HtmlView *view = ObjectDB::get_instance<HtmlView>(id)) {
			view->note_input_event(p_event);
		}
	}
	if (!map || !relevant) {
		return;
	}
	bool consumed = false;
	Vector<StringName> names;
	HtmlInputDevice::actions_for_event(p_event, names);
	for (const StringName &name : names) {
		const bool now = p_event->is_action(name) ? p_event->is_action_pressed(name, true) : p_event->is_pressed();
		const bool was = actions_down.has(name) && actions_down[name];
		bool echo = false;
		if (now && was) {
			if (!p_event->is_echo()) {
				continue;
			}
			echo = true;
		} else if (!now && !was) {
			continue;
		}
		actions_down[name] = now;
		if (_route(name, now, echo, p_event->is_action(name) ? p_event->get_action_strength(name) : (now ? 1.0f : 0.0f), p_event)) {
			consumed = true;
		}
	}
	if (consumed && is_inside_tree()) {
		get_viewport()->set_input_as_handled();
	}
}
