/**************************************************************************/
/*  html_system_env.h                                                     */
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

#include "core/math/rect2.h"
#include "core/math/vector2i.h"
#include "core/math/vector3i.h"
#include "core/templates/hash_map.h"

class Window;

namespace HtmlUI {

// What the display server answers about the system, for every HtmlView of the process. Asking costs 0.8-1.1 ms (the colour scheme
// and high contrast are D-Bus calls on Linux, the screen's place an X11 round trip), so the answers are kept here, once, instead of
// by each view: a new view reads them and asks nothing, and nothing is asked on a timer per view.
//
// They are asked again when something says they changed (invalidate(): the theme variant and theme change notifications, a DPI
// change of a window) and, for what has no notification (high contrast, a screen's safe area), about every 10 seconds by the first
// view that ticks (tick()), one question a frame. get_serial() moves whenever the answers did, so a view that sees it move updates.
class SystemEnvironment {
public:
	struct Global {
		bool prefers_dark = false;
		bool prefers_reduced_motion = false;
		int prefers_contrast = 0; // 1 when the system asks for more contrast
		bool prefers_reduced_transparency = false;
		bool touch_only = false;
	};

	// What is known of the window a view is in (one entry for the main window, one for each other, one for a view outside a tree).
	struct WindowEnv {
		int window_id = 0;
		int screen = 0;
		float scale = 1.0f;
		Rect2 safe_area; // the screen's safe area, in screen pixels
		Rect2 screen_rect;
		Vector3i title_margins; // (left, right, height) of the title bar area
		Point2i key_position; // the window's place and size when this was asked: another place asks again
		Size2i key_size;
		uint32_t generation = 0;
	};

	static const Global &get_global();
	// p_window is the view's window, null for a view that is not in a tree.
	static const WindowEnv &get_window(const ::Window *p_window);

	// The answers are asked again the next time they are read (a notification that the system's settings changed).
	static void invalidate();
	// The slow poll of what has no notification, every poll interval: one question in each frame (p_frame is the frame's number; the other
	// views' calls in it ask nothing), because all of them together are a millisecond. Returns true when the last one was asked.
	static bool tick(uint64_t p_frame);
	// Moves whenever an answer is not the one a view saw before.
	static uint32_t get_serial();

	// For tests: how many times the display server was asked, and a shorter interval for the slow poll.
	static uint32_t get_poll_count();
	static void set_poll_interval_usec(uint64_t p_usec);
	static void reset_for_tests();
};

} // namespace HtmlUI
