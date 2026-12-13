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
};

State &state() {
	static State s;
	return s;
}

constexpr int NO_WINDOW = -1000;

SystemEnvironment::Global poll_global() {
	SystemEnvironment::Global g;
	DisplayServer *ds = DisplayServer::get_singleton();
	if (ds) {
		g.prefers_dark = ds->is_dark_mode_supported() && ds->is_dark_mode();
		g.prefers_reduced_motion = ds->accessibility_should_reduce_animation() > 0;
		g.prefers_contrast = ds->accessibility_should_increase_contrast() > 0 ? 1 : 0;
		g.prefers_reduced_transparency = ds->accessibility_should_reduce_transparency() > 0;
		g.touch_only = ds->has_feature(DisplayServerEnums::FEATURE_TOUCHSCREEN) && !ds->has_feature(DisplayServerEnums::FEATURE_MOUSE);
	}
	return g;
}

void poll_window(int p_key, SystemEnvironment::WindowEnv &r_env) {
	state().poll_count++;
	DisplayServer *ds = DisplayServer::get_singleton();
	r_env.window_id = p_key;
	r_env.screen = DisplayServerEnums::SCREEN_OF_MAIN_WINDOW;
	r_env.scale = 1.0f;
	r_env.safe_area = Rect2();
	r_env.screen_rect = Rect2();
	r_env.title_margins = Vector3i();
	if (!ds) {
		return;
	}
	if (p_key != NO_WINDOW) {
		r_env.screen = ds->window_get_current_screen((DisplayServerEnums::WindowID)p_key);
	}
	r_env.scale = ds->screen_get_scale(r_env.screen);
	r_env.safe_area = Rect2(ds->get_display_safe_area(r_env.screen));
	r_env.screen_rect = Rect2(ds->screen_get_position(r_env.screen), ds->screen_get_size(r_env.screen));
	r_env.title_margins = ds->window_get_safe_title_margins(p_key != NO_WINDOW ? (DisplayServerEnums::WindowID)p_key : DisplayServerEnums::MAIN_WINDOW_ID);
}

bool same(const SystemEnvironment::Global &a, const SystemEnvironment::Global &b) {
	return a.prefers_dark == b.prefers_dark && a.prefers_reduced_motion == b.prefers_reduced_motion && a.prefers_contrast == b.prefers_contrast && a.prefers_reduced_transparency == b.prefers_reduced_transparency && a.touch_only == b.touch_only;
}

bool same(const SystemEnvironment::WindowEnv &a, const SystemEnvironment::WindowEnv &b) {
	return a.screen == b.screen && a.scale == b.scale && a.safe_area == b.safe_area && a.screen_rect == b.screen_rect && a.title_margins == b.title_margins;
}

// Asks the display server for everything again; moves the serial when an answer differs.
void poll_all() {
	State &s = state();
	s.dirty = false;
	s.poll_count++;
	s.polled_usec = OS::get_singleton()->get_ticks_usec();
	bool changed = !s.global_valid;
	const SystemEnvironment::Global g = poll_global();
	if (!same(g, s.global)) {
		changed = true;
	}
	s.global = g;
	s.global_valid = true;
	// A window that is gone is forgotten (asking about its id is an error); one that is asked about again is asked afresh.
	if (DisplayServer *ds = DisplayServer::get_singleton()) {
		const Vector<DisplayServerEnums::WindowID> alive = ds->get_window_list();
		Vector<int> gone;
		for (const KeyValue<int, SystemEnvironment::WindowEnv> &kv : s.windows) {
			if (kv.key != NO_WINDOW && !alive.has((DisplayServerEnums::WindowID)kv.key)) {
				gone.push_back(kv.key);
			}
		}
		for (int key : gone) {
			s.windows.erase(key);
		}
	}
	for (KeyValue<int, SystemEnvironment::WindowEnv> &kv : s.windows) {
		SystemEnvironment::WindowEnv fresh = kv.value;
		poll_window(kv.key, fresh);
		if (!same(fresh, kv.value)) {
			changed = true;
		}
		fresh.key_position = kv.value.key_position;
		fresh.key_size = kv.value.key_size;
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

bool SystemEnvironment::tick() {
	State &s = state();
	if (!s.global_valid) {
		return false; // nobody asked yet: the first read polls
	}
	if (!s.dirty && OS::get_singleton()->get_ticks_usec() - s.polled_usec < s.interval_usec) {
		return false;
	}
	poll_all();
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
}

void SystemEnvironment::reset_for_tests() {
	State &s = state();
	s.windows.clear();
	s.global_valid = false;
	s.dirty = false;
	s.interval_usec = 10000000;
}

} // namespace HtmlUI
