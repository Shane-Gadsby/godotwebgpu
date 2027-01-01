/**************************************************************************/
/*  html_system_env.cpp                                                   */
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

#include "html_system_env.h"

#include "core/os/os.h"
#include "core/templates/local_vector.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"

namespace HtmlUI {

namespace {

struct State {
	SystemEnvironment::Global global;
	HashMap<int, SystemEnvironment::WindowEnv> windows;
	bool global_valid = false;
	uint64_t polled_usec = 0;
	uint64_t interval_usec = 10000000;
	bool dirty = false; // invalidate() was called: the next read asks again
	uint32_t serial = 1;
	uint32_t poll_count = 0;
	// The slow poll under way: one question a frame (see tick()).
	int sweep_step = -1; // the next question, -1 while none is under way
	uint64_t clock_frame = UINT64_MAX; // the frame that last looked whether the interval has passed
	uint64_t sweep_frame = 0; // the frame that asked the last one
	SystemEnvironment::Global sweep_global;
	SystemEnvironment::WindowEnv sweep_window; // kept with its last question, so a view never reads half of it
	LocalVector<int> sweep_windows;
};

State &state() {
	static State s;
	return s;
}

constexpr int NO_WINDOW = -1000;

constexpr int GLOBAL_STEPS = 3;
constexpr int WINDOW_STEPS = 2;

// One question about the system, or a few that cost next to nothing. On Linux the colour scheme and the contrast are a D-Bus call each.
void poll_global_step(int p_step, SystemEnvironment::Global &r_global) {
	DisplayServer *ds = DisplayServer::get_singleton();
	if (!ds) {
		r_global = SystemEnvironment::Global();
		return;
	}
	switch (p_step) {
		case 0:
			r_global.prefers_dark = ds->is_dark_mode_supported() && ds->is_dark_mode();
			break;
		case 1:
			r_global.prefers_contrast = ds->accessibility_should_increase_contrast() > 0 ? 1 : 0;
			break;
		default:
			r_global.prefers_reduced_motion = ds->accessibility_should_reduce_animation() > 0;
			r_global.prefers_reduced_transparency = ds->accessibility_should_reduce_transparency() > 0;
			r_global.touch_only = ds->has_feature(DisplayServerEnums::FEATURE_TOUCHSCREEN) && !ds->has_feature(DisplayServerEnums::FEATURE_MOUSE);
			break;
	}
}

// The same for a window: its screen's safe area, then where it is.
void poll_window_step(int p_step, int p_key, SystemEnvironment::WindowEnv &r_env) {
	DisplayServer *ds = DisplayServer::get_singleton();
	if (!ds) {
		return;
	}
	if (p_step == 0) {
		r_env.screen = p_key != NO_WINDOW ? ds->window_get_current_screen((DisplayServerEnums::WindowID)p_key) : (int)DisplayServerEnums::SCREEN_OF_MAIN_WINDOW;
		r_env.safe_area = Rect2(ds->get_display_safe_area(r_env.screen));
	} else {
		r_env.scale = ds->screen_get_scale(r_env.screen);
		r_env.screen_rect = Rect2(ds->screen_get_position(r_env.screen), ds->screen_get_size(r_env.screen));
		r_env.title_margins = ds->window_get_safe_title_margins(p_key != NO_WINDOW ? (DisplayServerEnums::WindowID)p_key : DisplayServerEnums::MAIN_WINDOW_ID);
	}
}

void poll_window(int p_key, SystemEnvironment::WindowEnv &r_env) {
	state().poll_count++;
	r_env.window_id = p_key;
	r_env.screen = DisplayServerEnums::SCREEN_OF_MAIN_WINDOW;
	r_env.scale = 1.0f;
	r_env.safe_area = Rect2();
	r_env.screen_rect = Rect2();
	r_env.title_margins = Vector3i();
	for (int i = 0; i < WINDOW_STEPS; i++) {
		poll_window_step(i, p_key, r_env);
	}
}

bool same(const SystemEnvironment::Global &a, const SystemEnvironment::Global &b) {
	return a.prefers_dark == b.prefers_dark && a.prefers_reduced_motion == b.prefers_reduced_motion && a.prefers_contrast == b.prefers_contrast && a.prefers_reduced_transparency == b.prefers_reduced_transparency && a.touch_only == b.touch_only;
}

bool same(const SystemEnvironment::WindowEnv &a, const SystemEnvironment::WindowEnv &b) {
	return a.screen == b.screen && a.scale == b.scale && a.safe_area == b.safe_area && a.screen_rect == b.screen_rect && a.title_margins == b.title_margins;
}

// A window that is gone is forgotten: asking about its id is an error.
void forget_closed_windows() {
	State &s = state();
	DisplayServer *ds = DisplayServer::get_singleton();
	if (!ds) {
		return;
	}
	const Vector<DisplayServerEnums::WindowID> alive = ds->get_window_list();
	LocalVector<int> gone;
	for (const KeyValue<int, SystemEnvironment::WindowEnv> &kv : s.windows) {
		if (kv.key != NO_WINDOW && !alive.has((DisplayServerEnums::WindowID)kv.key)) {
			gone.push_back(kv.key);
		}
	}
	for (int key : gone) {
		s.windows.erase(key);
	}
}

// Keeps an answer about the system; moves the serial when it is another one.
void keep_global(const SystemEnvironment::Global &p_global) {
	State &s = state();
	if (!s.global_valid || !same(p_global, s.global)) {
		s.serial++;
	}
	s.global = p_global;
	s.global_valid = true;
}

// Asks the display server for everything again, at once; moves the serial when an answer differs.
void poll_all() {
	State &s = state();
	s.dirty = false;
	s.sweep_step = -1; // these answers are newer than those of a slow poll under way
	s.poll_count++;
	s.polled_usec = OS::get_singleton()->get_ticks_usec();
	SystemEnvironment::Global g;
	for (int i = 0; i < GLOBAL_STEPS; i++) {
		poll_global_step(i, g);
	}
	keep_global(g);
	forget_closed_windows();
	bool changed = false;
	for (KeyValue<int, SystemEnvironment::WindowEnv> &kv : s.windows) {
		SystemEnvironment::WindowEnv fresh = kv.value;
		poll_window(kv.key, fresh);
		changed = changed || !same(fresh, kv.value);
		kv.value = fresh;
	}
	if (changed) {
		s.serial++;
	}
}

} // namespace

const SystemEnvironment::Global &SystemEnvironment::get_global() {
	State &s = state();
	if (!s.global_valid || s.dirty) {
		poll_all();
	}
	return s.global;
}

const SystemEnvironment::WindowEnv &SystemEnvironment::get_window(const ::Window *p_window) {
	State &s = state();
	if (!s.global_valid || s.dirty) {
		poll_all();
	}
	// A view in an embedded window (the editor's Game tab) shows in the main window's screen.
	if (p_window && p_window->is_embedded()) {
		p_window = nullptr;
	}
	const int key = p_window ? (int)p_window->get_window_id() : NO_WINDOW;
	const Point2i position = p_window ? p_window->get_position() : Point2i();
	const Size2i size = p_window ? p_window->get_size() : Size2i();
	WindowEnv *entry = s.windows.getptr(key);
	const bool known = entry != nullptr;
	if (!entry) {
		entry = &s.windows.insert(key, WindowEnv())->value;
	} else if (entry->key_position == position && entry->key_size == size) {
		return *entry;
	} else if (entry->screen_rect.size.x > 0.0f && entry->screen_rect.encloses(Rect2(position, size))) {
		// Moved or resized inside the screen it was on: the same screen (a drag asks nothing on every frame).
		entry->key_position = position;
		entry->key_size = size;
		return *entry;
	}
	// A window nobody asked about, or one that left its screen (it may be on another one now).
	WindowEnv fresh;
	poll_window(key, fresh);
	if (known && !same(fresh, *entry)) {
		s.serial++; // (a window seen for the first time is nobody's change)
	}
	fresh.key_position = position;
	fresh.key_size = size;
	*entry = fresh;
	return *entry;
}

void SystemEnvironment::invalidate() {
	state().dirty = true;
}

bool SystemEnvironment::tick(uint64_t p_frame) {
	State &s = state();
	if (!s.global_valid) {
		return false; // nobody asked yet: the first read polls
	}
	if (s.dirty) {
		poll_all(); // told of a change: every answer now, not over the next frames
		return true;
	}
	if (s.sweep_step < 0) {
		if (s.clock_frame == p_frame) {
			return false; // another view looked at the clock in this frame
		}
		s.clock_frame = p_frame;
		if (OS::get_singleton()->get_ticks_usec() - s.polled_usec < s.interval_usec) {
			return false;
		}
		s.sweep_step = 0;
		s.sweep_global = s.global;
		s.sweep_windows.clear();
		for (const KeyValue<int, WindowEnv> &kv : s.windows) {
			s.sweep_windows.push_back(kv.key);
		}
	} else if (s.sweep_frame == p_frame) {
		return false; // another view asked this frame's question
	}
	s.sweep_frame = p_frame;
	s.poll_count++;
	const int step = s.sweep_step++;
	if (step < GLOBAL_STEPS) {
		poll_global_step(step, s.sweep_global);
		if (step == GLOBAL_STEPS - 1) {
			keep_global(s.sweep_global);
		}
	} else {
		const int at = step - GLOBAL_STEPS;
		forget_closed_windows();
		if (WindowEnv *entry = s.windows.getptr(s.sweep_windows[at / WINDOW_STEPS])) {
			const int part = at % WINDOW_STEPS;
			if (part == 0) {
				s.sweep_window = *entry;
			}
			poll_window_step(part, s.sweep_windows[at / WINDOW_STEPS], s.sweep_window);
			if (part == WINDOW_STEPS - 1) {
				if (!same(s.sweep_window, *entry)) {
					s.serial++;
				}
				s.sweep_window.key_position = entry->key_position;
				s.sweep_window.key_size = entry->key_size;
				*entry = s.sweep_window;
			}
		}
	}
	if (s.sweep_step < GLOBAL_STEPS + (int)s.sweep_windows.size() * WINDOW_STEPS) {
		return false;
	}
	s.sweep_step = -1;
	s.polled_usec = OS::get_singleton()->get_ticks_usec();
	return true;
}

uint32_t SystemEnvironment::get_serial() {
	return state().serial;
}

uint32_t SystemEnvironment::get_poll_count() {
	return state().poll_count;
}

void SystemEnvironment::set_poll_interval_usec(uint64_t p_usec) {
	state().interval_usec = p_usec;
	state().clock_frame = UINT64_MAX;
}

void SystemEnvironment::reset_for_tests() {
	State &s = state();
	s.windows.clear();
	s.global_valid = false;
	s.dirty = false;
	s.sweep_step = -1;
	s.interval_usec = 10000000;
}

} // namespace HtmlUI
