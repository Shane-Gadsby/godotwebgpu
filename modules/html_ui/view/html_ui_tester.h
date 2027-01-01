/**************************************************************************/
/*  html_ui_tester.h                                                      */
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

#include "html_element.h"
#include "html_view.h"

#include "core/io/image.h"
#include "core/object/ref_counted.h"

#include "modules/html_ui/view/html_deprecation.h"

class HtmlScreenStack;

// Drives an HtmlView the way a player does, for the game's own tests (GUT, GdUnit, a plain script): finds elements by CSS
// selector, clicks, types, presses actions, drags, waits on a clock the test owns, asserts on the page, and compares pictures
// with goldens. The calls return true or false and keep a list of failures with what was looked for and what the page held, so
// they work under any assertion library. See modules/html_ui/DESIGN.md "Testing".
class HtmlUITester : public RefCounted {
	GDCLASS(HtmlUITester, RefCounted);

	ObjectID view_id;
	ObjectID stack_id; // create_for_stack(): the tester drives whichever screen is on top
	bool owns_view = false; // from_html() made the view: freed with the tester
	double frame_time = 1.0 / 60.0;
	double clock = 0.0; // virtual seconds the tester has advanced the view by
	Vector2 pointer;
	bool pointer_valid = false;
	bool pressed_button = false;
	bool strict_hit_test = true;
	bool print_failures = true;
	bool deterministic = true;
	Vector<String> failures;
	String last_error;

	// Pictures.
	String output_dir;
	bool update_goldens_flag = false;
	bool update_goldens_set = false;
	float channel_threshold = 2.0f / 255.0f;
	Dictionary last_comparison;

	HtmlView *_view() const;
	bool _fail(const String &p_message);
	HtmlUI::NodeId _resolve(const Variant &p_target, const char *p_what, bool p_report = true);
	// {"role": "button", "name": "Buy"}: the first element the accessibility tree gives that role and that name (the name as a whole, or just
	// a part of it when "contains" is true); INVALID_NODE when none.
	HtmlUI::NodeId _find_by_role(const Dictionary &p_target) const;
	// A tester made for a stack follows its top screen: called before anything that reads the view.
	void _sync_stack();
	bool _center_of(HtmlUI::NodeId p_node, Vector2 &r_point, const char *p_what);
	void _send_motion(const Vector2 &p_pos, MouseButtonMask p_mask);
	void _send_button(const Vector2 &p_pos, MouseButton p_button, bool p_pressed, bool p_double = false);
	void _send_key(Key p_key, char32_t p_unicode, bool p_pressed, bool p_shift = false, bool p_ctrl = false, bool p_alt = false);
	String _describe(HtmlUI::NodeId p_node) const;
	String _target_text(const Variant &p_target) const;
	bool _is_visible(HtmlUI::NodeId p_node) const;
	String _output_path(const String &p_name, const String &p_kind) const;

protected:
	static void _bind_methods();

public:
	// ---- Setting up ----
	static Ref<HtmlUITester> create(HtmlView *p_view);
	// A view of its own (not in a scene tree, so no pixels) holding p_html: for layout, style and DOM tests that need no window.
	static Ref<HtmlUITester> from_html(const String &p_html, const Vector2 &p_size = Vector2(800, 600), const String &p_base_path = "");
	// A tester for a whole HtmlScreenStack: it drives whichever screen is on top, and a script that opens and closes screens goes on
	// with the next one (wait_for_screen() waits for it).
	static Ref<HtmlUITester> create_for_stack(HtmlScreenStack *p_stack);
	void set_view(HtmlView *p_view);
	HtmlScreenStack *get_stack() const;
	HtmlView *get_view() const { return _view(); }

	// ---- Finding ----
	Ref<HtmlElement> query(const String &p_selector);
	TypedArray<HtmlElement> query_all(const String &p_selector);
	bool exists(const String &p_selector);
	int count(const String &p_selector);
	Ref<HtmlElement> get_focused();
	Rect2 get_rect(const Variant &p_target);

	// ---- Acting ----
	bool hover(const Variant &p_target);
	bool click(const Variant &p_target, int p_button = 1);
	bool double_click(const Variant &p_target);
	bool focus(const Variant &p_target);
	bool blur();
	bool type_text(const String &p_text, const Variant &p_target = Variant());
	bool press_key(Key p_key, bool p_shift = false, bool p_ctrl = false, bool p_alt = false);
	bool press_action(const StringName &p_action, double p_hold_seconds = 0.0, int p_player = 0);
	bool drag(const Variant &p_from, const Variant &p_to, int p_steps = 8);
	bool drag_by(const Variant &p_from, const Vector2 &p_offset, int p_steps = 8);
	bool scroll(const Variant &p_target, const Vector2 &p_delta);
	bool scroll_into_view(const Variant &p_target);
	bool pick_up(const Variant &p_target);
	bool put_down();
	bool cancel();

	// ---- The clock ----
	void set_frame_time(double p_seconds) { frame_time = MAX(p_seconds, 0.0001); }
	double get_frame_time() const { return frame_time; }
	double get_time() const { return clock; }
	void step(double p_delta = -1.0);
	void advance(double p_seconds);
	bool settle(double p_max_seconds = 10.0);
	bool wait_for(const Variant &p_condition, double p_timeout = 5.0);
	bool wait_until_gone(const String &p_selector, double p_timeout = 5.0);
	bool wait_for_text(const String &p_selector, const String &p_text, double p_timeout = 5.0);
	// A stack's top screen is p_document (the end of its document path, or its node name when it has no document) and has finished entering.
	bool wait_for_screen(const String &p_document, double p_timeout = 5.0);
	// Script times are milliseconds (the calls above stay in seconds, for C++).
	bool press_action_msec(const StringName &p_action, double p_hold_msec, int p_player) { return press_action(p_action, p_hold_msec / 1000.0, p_player); }
	void set_frame_time_msec(double p_msec) { set_frame_time(p_msec / 1000.0); }
	double get_frame_time_msec() const { return get_frame_time() * 1000.0; }
	double get_time_msec() const { return get_time() * 1000.0; }
	void step_msec(double p_delta_msec) { step(p_delta_msec / 1000.0); }
	void advance_msec(double p_msec) { advance(p_msec / 1000.0); }
	bool settle_msec(double p_max_msec) { return settle(p_max_msec / 1000.0); }
	bool wait_for_msec(const Variant &p_condition, double p_timeout_msec) { return wait_for(p_condition, p_timeout_msec / 1000.0); }
	bool wait_until_gone_msec(const String &p_selector, double p_timeout_msec) { return wait_until_gone(p_selector, p_timeout_msec / 1000.0); }
	bool wait_for_text_msec(const String &p_selector, const String &p_text, double p_timeout_msec) { return wait_for_text(p_selector, p_text, p_timeout_msec / 1000.0); }
	bool wait_for_screen_msec(const String &p_document, double p_timeout_msec) { return wait_for_screen(p_document, p_timeout_msec / 1000.0); }
	// What a screen is called to wait_for_screen(): its document path, or its node name when it has none.
	static String screen_name_of(HtmlView *p_view);
	String get_screen() const; // the document path (or name) of the top screen of a stack tester, else of the view

	// ---- Asserting ----
	bool assert_exists(const String &p_selector, int p_count = -1);
	bool assert_missing(const String &p_selector);
	bool assert_text(const Variant &p_target, const String &p_expected, bool p_contains = false);
	String get_shown_text(const Variant &p_target);
	bool assert_shown_text(const Variant &p_target, const String &p_expected, bool p_contains = false);
	bool assert_visible(const Variant &p_target, bool p_visible = true);
	bool assert_style(const Variant &p_target, const String &p_property, const String &p_expected);
	bool assert_attribute(const Variant &p_target, const String &p_name, const String &p_expected);
	bool assert_value(const Variant &p_target, const String &p_expected);
	bool assert_focused(const Variant &p_target);
	bool assert_screen(const String &p_document);
	bool assert_rect(const Variant &p_target, const Rect2 &p_expected, float p_tolerance = 0.5f);

	// ---- Failures ----
	PackedStringArray get_failures() const;
	int get_failure_count() const { return failures.size(); }
	String get_last_error() const { return last_error; }
	void clear_failures();
	void set_print_failures(bool p_print) { print_failures = p_print; }
	bool get_print_failures() const { return print_failures; }
	void set_strict_hit_test(bool p_strict) { strict_hit_test = p_strict; }
	bool get_strict_hit_test() const { return strict_hit_test; }
	// An indented outline of the page: tag#id.class "text", for a failure message or a print.
	String get_outline(int p_max_nodes = 300);

	// ---- Determinism ----
	void set_deterministic(bool p_deterministic);
	bool is_deterministic() const { return deterministic; }

	// ---- Pictures ----
	Ref<Image> capture(const Variant &p_target = Variant());
	// The pixels of a picture of the window that cover p_region (in the view's coordinates), given the transform from the view's
	// coordinates to the window's pixels. A static helper of capture(), public so that a test can check it without a window.
	static Rect2i capture_pixel_rect(const Transform2D &p_to_pixels, const Rect2 &p_region, const Size2i &p_image_size);
	bool compare_golden(const String &p_golden_path, double p_tolerance = 0.0, const Variant &p_target = Variant());
	bool compare_image_golden(const Ref<Image> &p_image, const String &p_golden_path, double p_tolerance = 0.0);
	static Dictionary diff_images(const Ref<Image> &p_expected, const Ref<Image> &p_actual, double p_channel_threshold = 0.01);
	Dictionary get_last_comparison() const { return last_comparison; }
	void set_output_dir(const String &p_dir) { output_dir = p_dir; }
	String get_output_dir() const;
	void set_update_goldens(bool p_update) {
		update_goldens_flag = p_update;
		update_goldens_set = true;
	}
	bool get_update_goldens() const;
	void set_channel_threshold(float p_threshold) { channel_threshold = CLAMP(p_threshold, 0.0f, 1.0f); }
	float get_channel_threshold() const { return channel_threshold; }

	HtmlUITester() {}
	~HtmlUITester();

public:
	// Deprecated names (html_deprecation.h).
	bool click_button(const Variant &p_target, MouseButton p_button) { return click(p_target, (int)p_button); }

public:
	// Deprecated names (html_deprecation.h).
	Ref<HtmlElement> _deprecated_query(const String &p_selector) {
		HtmlUI::warn_deprecated("HtmlUITester.query()", "query_selector()");
		return query(p_selector);
	}
	TypedArray<HtmlElement> _deprecated_query_all(const String &p_selector) {
		HtmlUI::warn_deprecated("HtmlUITester.query_all()", "query_selector_all()");
		return query_all(p_selector);
	}
};
