/**************************************************************************/
/*  html_screens.h                                                        */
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

#include "html_view.h"

#include "scene/gui/control.h"

// A stack of screens, each one an HtmlView (its own document, focus, scroll position and styles), the way an activatable
// widget stack works in a game UI: the top screen is the active one, the ones below it are inert and keep what they had
// focused, and popping the top gives the one below its focus back.
//
// Why a node of its own and not a role of HtmlView: a screen needs its own DOM, focus and scroll state and its own enter and
// leave transition. Separate views give all of that without teaching one document about nesting, screens built from
// documents and components work unchanged, and overlays compose with Godot's own draw order (a pause screen over the
// gameplay HUD is two controls). The stack only decides who is active, routes the input actions and runs the transitions.
//
// Each screen's document element carries `data-state` (entering, active, inactive or leaving) and a class of the same name
// (`-godot-screen-entering` ...), so a CSS transition on those is the enter and leave animation: the screen is removed when the
// transition has finished (or after `transition_timeout`). The document element receives `screen-enter` when the screen
// becomes the active one and `screen-leave` when it stops being it (covered, popped or replaced).
class HtmlScreenStack : public Control {
	GDCLASS(HtmlScreenStack, Control);

public:
	enum State {
		STATE_ENTERING,
		STATE_ACTIVE,
		STATE_INACTIVE,
		STATE_LEAVING,
	};

private:
	// A screen is held by the id of its view, never by a pointer: the game owns the node and may free it (`stack.get_top().free()`) or
	// `queue_free()` it, and a handler running inside the stack may clear or push. view() is null for a screen that is gone.
	struct Screen {
		ObjectID id;
		State state = STATE_ENTERING;
		int frames = 0;
		float time = 0.0f;
		bool blocks_input = true;
		int8_t hide_mode = -1; // push option `hide_below`: 1 once active the screens under it are not drawn, 0 they are, -1 not said (they are not when this one is opaque and covers the stack)
		bool hidden = false; // the stack hid it (a screen above hides_below)
		Variant result;

		HtmlView *view() const { return ObjectDB::get_instance<HtmlView>(id); }
	};

	Vector<Screen> screens; // bottom to top
	Vector<Screen> leaving;
	HashMap<StringName, bool> actions_down;
	Vector<Ref<CssStyleSheet>> stylesheets;
	double transition_timeout = 1.0; // seconds
	bool allow_pop_root = false;
	bool handle_back = true;

	HtmlView *_make_view(const Variant &p_screen);
	// Whether the screen can still be driven: its view exists, is not queued to be freed, and is still a child of the stack.
	bool _is_live(const Screen &p_screen) const;
	// Drops the screens the game freed (or took out of the stack) from both lists.
	void _prune(bool p_activate);
	int _find_screen(ObjectID p_id) const;
	void _set_state(Screen &p_screen, State p_state);
	void _fire(HtmlView *p_view, const String &p_type);
	void _activate_top();
	void _apply_hide_below();
	void _begin_leave(Screen p_screen, const Variant &p_result);
	void _tick(double p_delta);
	void _tick_entering();
	bool _route(const StringName &p_action, bool p_pressed, bool p_echo, float p_strength, const Ref<InputEvent> &p_event, int p_player = 0);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	virtual void input(const Ref<InputEvent> &p_event) override;

	// The stack itself takes no mouse input (a full rectangle stack with no screens on it must not block what is under it); its screens do.
	HtmlScreenStack() { set_mouse_filter(MOUSE_FILTER_IGNORE); }

	HtmlView *push(const Variant &p_screen, const Dictionary &p_options = Dictionary());
	HtmlView *replace(const Variant &p_screen, const Dictionary &p_options = Dictionary());
	HtmlView *pop(const Variant &p_result = Variant());
	bool back();
	// Routes an action as if the player pressed or released it: the top screen first, then down through the active ones; what
	// nothing handled and is `ui_cancel` goes back. True when something handled it.
	bool route_action(const StringName &p_action, bool p_pressed = true, float p_strength = 1.0f, bool p_echo = false, int p_player = 0);
	void clear();
	HtmlView *get_top() const;
	int get_depth() const;
	TypedArray<HtmlView> get_screens() const;
	State get_screen_state(HtmlView *p_view) const;

	void set_transition_timeout(double p_seconds) { transition_timeout = MAX(0.0, p_seconds); }
	double get_transition_timeout() const { return transition_timeout; }
	void set_transition_timeout_msec(double p_msec) { set_transition_timeout(p_msec / 1000.0); }
	double get_transition_timeout_msec() const { return transition_timeout * 1000.0; }
	void set_allow_pop_root(bool p_allow) { allow_pop_root = p_allow; }
	bool get_allow_pop_root() const { return allow_pop_root; }
	void set_handle_back(bool p_handle) { handle_back = p_handle; }
	bool get_handle_back() const { return handle_back; }
	void set_stylesheets(const TypedArray<CssStyleSheet> &p_sheets);
	TypedArray<CssStyleSheet> get_stylesheets() const;

	// Tests: advances every screen's view and the stack by p_delta, as a frame would.
	void process_for_test(double p_delta);
	// Tests: one frame of the stack's own state, for a screen the caller steps itself (HtmlUITester does): what is entering moves on,
	// as it does after two frames of a running game. Steps no view.
	void step_states_for_test();
	bool is_removing_screens() const { return !leaving.is_empty(); }
};

VARIANT_ENUM_CAST(HtmlScreenStack::State);
