/**************************************************************************/
/*  html_element.h                                                        */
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

#include "../dom/html_dom.h"

#include "core/object/ref_counted.h"
#include "core/variant/typed_array.h"

#include "modules/html_ui/view/html_deprecation.h"

class HtmlView;
class Node2D;
class HtmlEvent;
class CanvasItemMotion;
class HtmlAnimation;
class HtmlCss;

// A script handle to one element of an HtmlView's DOM: (view, node index, generation). The DOM has no Object per element, so
// handles are created lazily and cached per node (the same element gives the same handle while a script holds it), and
// every method checks that the element is still alive.
class HtmlElement : public RefCounted {
	GDCLASS(HtmlElement, RefCounted);

	friend class HtmlView;

	ObjectID view_id;
	HtmlUI::NodeId node = HtmlUI::INVALID_NODE;
	uint32_t generation = 0;
	uint32_t epoch = 0;

	static bool _mod_on_game_element(const HtmlView &p_view, HtmlUI::NodeId p_node);
	HtmlView *_view() const; // nullptr when the view or the element is gone
	Ref<HtmlElement> _wrap(HtmlUI::NodeId p_node) const;
	void _warn_dead_write(const char *p_method) const; // a write on a handle whose element is gone: said once (task 650)
	String _class_string() const;
	void _set_classes(const Vector<String> &p_classes);

protected:
	static void _bind_methods();
#ifndef DISABLE_DEPRECATED
	void _set_canvas_viewport_bind_compat_1219(class SubViewport *p_viewport, bool p_resize_to_box);
	static void _bind_compatibility_methods();
#endif // DISABLE_DEPRECATED
	// css/<property> and style/<property>: the CSS properties as Object properties, so `tween_property(element, "css/opacity", ...)` works
	// (view/html_css.cpp). `element.css:opacity` goes through the HtmlCss proxy.
	bool _get(const StringName &p_name, Variant &r_ret) const;
	bool _set(const StringName &p_name, const Variant &p_value);

public:
	Ref<HtmlCss> get_css() const;
	void set_css(const Ref<HtmlCss> &p_css);
	HtmlUI::NodeId get_node() const { return node; }
	uint32_t get_generation() const { return generation; }
	HtmlView *get_view() const { return _view(); } // nullptr when the element or its view is gone

	bool is_valid() const;
	bool is_same(const Ref<HtmlElement> &p_other) const;
	String get_tag_name() const;
	String get_id() const;

	String get_attribute(const String &p_name) const;
	void set_attribute(const String &p_name, const String &p_value);
	void remove_attribute(const String &p_name);
	bool has_attribute(const String &p_name) const;

	void add_class(const String &p_class);
	void remove_class(const String &p_class);
	bool toggle_class(const String &p_class, const Variant &p_force = Variant());
	bool has_class(const String &p_class) const;

	void set_text_content(const String &p_text);
	String get_text_content() const;
	void set_inner_html(const String &p_html);
	void insert_adjacent_html(const String &p_position, const String &p_html);
	String get_inner_html() const;
	String get_outer_html() const;

	// Form controls (view/form_controls.cpp): the live value, `checked`, and the selection of text fields.
	void set_value(const String &p_value);
	// <input type=file>: the paths of the files chosen, and choosing some (what the page's own chooser answers with).
	PackedStringArray get_files() const;
	void set_files(const PackedStringArray &p_paths, bool p_emit_events = true);
	String get_value() const;
	void set_checked(bool p_checked);
	bool is_checked() const;
	// Constraint validation (view/form_validation.cpp).
	bool check_validity() const;
	bool report_validity();
	bool will_validate() const;
	String get_validation_message() const;
	void set_custom_validity(const String &p_message);
	Dictionary get_validity() const;
	void request_submit();
	void reset_form();
	void set_selection_range(int p_start, int p_end);
	Vector2i get_selection_range() const;
	String get_selected_text() const;

	// Moving to a place, effects and staying on something in the world (view/html_motion.cpp).
	Ref<CanvasItemMotion> translate_to(const Variant &p_target, const Dictionary &p_options = Dictionary());
	Ref<CanvasItemMotion> play_effect(const StringName &p_effect, const Dictionary &p_options = Dictionary());
	Node2D *burst(const Variant &p_look, const Dictionary &p_options = Dictionary());
	void follow(Object *p_target, const Dictionary &p_options = Dictionary());
	void stop_following();
	bool is_following() const;

	// Web Animations (view/html_animation.cpp): element.animate(keyframes, options) and getAnimations().
	Ref<HtmlAnimation> animate(const Variant &p_keyframes, const Variant &p_options = Variant());
	TypedArray<HtmlAnimation> get_animations(bool p_subtree = false) const;

	void set_style(const String &p_property, const String &p_value);
	// A script's number, colour or pair written as the value it is (html_css_typed_value(), StyleEngine::set_inline_typed()): true when it
	// went in with no text made. False: nothing was touched, and the caller writes the value as text with set_style().
	bool set_style_typed(const StringName &p_property, const Variant &p_value);
	String get_style(const String &p_property) const;
	void set_shader_parameter(const String &p_name, const Variant &p_value);
	Variant get_shader_parameter(const String &p_name) const;
	// Drawing inside the element with CanvasItem's calls (paint/element_draw.h): p_callback(draw: HtmlDrawContext) is called whenever the
	// element's chunk is painted; an empty Callable takes it back. queue_draw() asks for another call, as CanvasItem.queue_redraw().
	void on_draw(const Callable &p_callback);
	void queue_draw();
	String get_computed_style(const String &p_property) const;

	// The typewriter (-godot-typewriter, view/html_view_text_fx.cpp): on the element that has it.
	bool typewriter_restart();
	bool typewriter_skip();
	bool typewriter_continue();
	bool typewriter_advance();
	bool is_typewriter_running() const;
	bool is_typewriter_waiting() const;
	int get_typewriter_revealed() const;
	int get_typewriter_count() const;
	static void _bind_text_fx_methods();

	Ref<HtmlElement> get_parent() const;
	TypedArray<HtmlElement> get_children() const;
	int get_child_count() const;
	Ref<HtmlElement> get_first_child() const;
	Ref<HtmlElement> get_last_child() const;
	Ref<HtmlElement> get_next_sibling() const;
	Ref<HtmlElement> get_previous_sibling() const;
	void append_child(const Ref<HtmlElement> &p_child);
	void insert_before(const Ref<HtmlElement> &p_child, const Ref<HtmlElement> &p_reference);
	void remove();

	Ref<HtmlElement> query_selector(const String &p_selectors) const;
	TypedArray<HtmlElement> query_selector_all(const String &p_selectors) const;
	bool matches(const String &p_selector) const;
	Ref<HtmlElement> closest(const String &p_selector) const;
	Ref<RefCounted> get_component() const; // components: the script instance of an expanded host, or null

	// Data binding (view/html_binding.cpp): the model for this element's descendants, a path change announcement for the
	// bindings that read it, and the row variables (`item`, `index`, ...) visible here.
	void set_model(const Variant &p_model);
	Variant get_model() const;
	void notify_changed(const String &p_path = String());
	void notify_list_changed(const String &p_path);
	void notify_bound_changed(const String &p_attribute = String());
	Variant get_binding_variable(const String &p_name) const;

	void add_event_listener(const String &p_type, const Callable &p_callback, bool p_capture = false);
	void remove_event_listener(const String &p_type, const Callable &p_callback, bool p_capture = false);
	bool dispatch_event(const Ref<HtmlEvent> &p_event);

	Rect2 get_bounding_rect() const;
	// The border box where it ends up with the transforms of the element and of its ancestors applied (getBoundingClientRect()).
	Rect2 get_transformed_bounding_rect() const;
	void focus();
	void blur();
	void click();
	void scroll_into_view();
	// The scroll container of a bind:virtual list (task 631): scrolls so that item p_index is in view (p_align "start", "center", "end" or
	// "nearest"), the rows built so far (the first index and one past the last; (0, 0) when it is not a virtual list's container), and the
	// element of the row of item p_index (null when that row is not built).
	bool scroll_to_index(int p_index, const String &p_align = "start");
	Vector2i get_virtual_range() const;
	Ref<HtmlElement> get_virtual_row(int p_index) const;

	// <canvas>, <video> and <iframe> (view/html_media.cpp). A canvas shows a Texture2D, a SubViewport or an Image of its own; a
	// video plays through a VideoStreamPlayer; an iframe is a nested HtmlView.
	void set_canvas_texture(const Ref<class Texture2D> &p_texture);
	Ref<class Texture2D> get_canvas_texture() const;
	void set_canvas_viewport(class SubViewport *p_viewport, bool p_resize_to_box = false, const Vector2i &p_max_size = Vector2i());
	Ref<class Image> get_canvas_image();
	void update_canvas();
	void play();
	void pause();
	bool is_paused() const;
	bool has_ended() const;
	double get_current_time() const;
	void set_current_time(double p_seconds);
	double get_duration() const;
	// Script times are milliseconds (the calls above stay in seconds, for C++).
	double get_current_time_msec() const { return get_current_time() * 1000.0; }
	void set_current_time_msec(double p_msec) { set_current_time(p_msec / 1000.0); }
	double get_duration_msec() const { return get_duration() * 1000.0; }
	void set_preserves_pitch(bool p_preserves);
	bool get_preserves_pitch() const;
	void set_muted(bool p_muted);
	bool is_muted() const;
	void set_fullscreen(bool p_fullscreen); // a <video> fills the view (the top layer) or goes back; `fullscreenchange` follows
	bool is_fullscreen() const;
	void set_volume(float p_volume);
	float get_volume() const;
	class VideoStreamPlayer *get_video_player() const;
	// <lottie> and an <img> of a .json Lottie file (view/lottie_player.h). play(), pause(), is_paused(), has_ended(), the time and the
	// duration above work on them too; the time is in seconds into the segment. Frames are the animation's own (0 is its first).
	double get_current_frame() const;
	void set_current_frame(double p_frame);
	double get_frame_count() const;
	double get_frame_rate() const;
	double get_progress() const;
	void set_progress(double p_progress);
	String get_current_src() const;
	String can_play_type(const String &p_type) const;
	double get_playback_rate() const;
	void set_playback_rate(double p_rate);
	bool set_segment(double p_begin, double p_end);
	bool set_marker(const String &p_name);
	TypedArray<Dictionary> get_markers() const;
	// A <lottie>'s dotLottie state machine (view/dotlottie_state_machine.h).
	PackedStringArray get_state_machine_ids() const;
	bool state_machine_load(const String &p_id);
	bool state_machine_load_data(const String &p_json);
	bool state_machine_start();
	void state_machine_stop();
	String get_state_machine_state() const;
	String get_state_machine_status() const;
	Dictionary get_state_machine_inputs() const;
	bool state_machine_set_input(const String &p_name, const Variant &p_value);
	Variant state_machine_get_input(const String &p_name) const;
	bool state_machine_fire(const String &p_name);
	void state_machine_reset_input(const String &p_name);
	bool state_machine_override_state(const String &p_state, bool p_tick = false);
	void state_machine_post_pointer(const String &p_kind, const Vector2 &p_position);
	void state_machine_set_open_url_policy(const PackedStringArray &p_whitelist, bool p_require_user_interaction = true);
	class HtmlView *get_frame_view() const;

	// scrollTo, scrollBy, scrollLeft/scrollTop, scrollWidth/scrollHeight and clientWidth/clientHeight of a scroll container.
	void scroll_to(const Vector2 &p_position, int p_behavior = 0);
	void scroll_by(const Vector2 &p_delta, int p_behavior = 0);
	Vector2 get_scroll_position() const;
	Vector2 get_scroll_size() const;
	Vector2 get_client_size() const;
	void set_pointer_capture(int p_pointer_id);
	void release_pointer_capture(int p_pointer_id);
	// Plays the element's -godot-sound-<event> (UI sounds, view/html_view_sound.cpp).
	bool play_sound(const String &p_event);
	bool has_pointer_capture(int p_pointer_id) const;

	// <dialog> (view/html_view_scopes.cpp): show() opens it in place, show_modal() makes the rest of the page inert and traps
	// focus inside, close() closes it and returns focus to where it was before.
	void show();
	void show_modal();
	void close(const Variant &p_return_value = Variant());
	bool is_open() const;
	bool is_modal() const;
	void set_return_value(const String &p_value);
	String get_return_value() const;
	bool is_inert() const;

	// Popovers (view/html_view_popover.cpp): the `popover` attribute makes the element hidden until it is shown in the top layer.
	void show_popover(const Ref<HtmlElement> &p_source = Ref<HtmlElement>());
	void hide_popover();
	bool toggle_popover(const Variant &p_force = Variant(), const Ref<HtmlElement> &p_source = Ref<HtmlElement>());
	bool is_popover_open() const;
	void set_popover(const String &p_type);
	String get_popover() const;

	~HtmlElement();

public:
	// Deprecated names (html_deprecation.h).
	void set_scroll_offset(const Vector2 &p_offset) { scroll_to(p_offset, 1); }

public:
	// Deprecated names (html_deprecation.h).
	bool _deprecated_state_machine_load(const String &p_id) {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_load()", "load_state_machine()");
		return state_machine_load(p_id);
	}
	bool _deprecated_state_machine_load_data(const String &p_json) {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_load_data()", "load_state_machine_data()");
		return state_machine_load_data(p_json);
	}
	bool _deprecated_state_machine_start() {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_start()", "start_state_machine()");
		return state_machine_start();
	}
	void _deprecated_state_machine_stop() {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_stop()", "stop_state_machine()");
		state_machine_stop();
	}
	bool _deprecated_state_machine_set_input(const String &p_name, const Variant &p_value) {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_set_input()", "set_state_machine_input()");
		return state_machine_set_input(p_name, p_value);
	}
	Variant _deprecated_state_machine_get_input(const String &p_name) const {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_get_input()", "get_state_machine_input()");
		return state_machine_get_input(p_name);
	}
	bool _deprecated_state_machine_fire(const String &p_name) {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_fire()", "fire_state_machine_event()");
		return state_machine_fire(p_name);
	}
	void _deprecated_state_machine_reset_input(const String &p_name) {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_reset_input()", "reset_state_machine_input()");
		state_machine_reset_input(p_name);
	}
	bool _deprecated_state_machine_override_state(const String &p_state, bool p_tick) {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_override_state()", "override_state_machine_state()");
		return state_machine_override_state(p_state, p_tick);
	}
	void _deprecated_state_machine_post_pointer(const String &p_kind, const Vector2 &p_position) {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_post_pointer()", "post_pointer_event()");
		state_machine_post_pointer(p_kind, p_position);
	}
	void _deprecated_state_machine_set_open_url_policy(const PackedStringArray &p_whitelist, bool p_require_user_interaction) {
		HtmlUI::warn_deprecated("HtmlElement.state_machine_set_open_url_policy()", "set_state_machine_open_url_policy()");
		state_machine_set_open_url_policy(p_whitelist, p_require_user_interaction);
	}
	void _deprecated_queue_draw() {
		HtmlUI::warn_deprecated("HtmlElement.queue_draw()", "queue_redraw()");
		queue_draw();
	}
	bool _deprecated_play_sound(const String &p_event) {
		HtmlUI::warn_deprecated("HtmlElement.play_sound()", "play_ui_sound_for()");
		return play_sound(p_event);
	}
	Vector2 _deprecated_get_scroll_position() const {
		HtmlUI::warn_deprecated("HtmlElement.get_scroll_position()", "get_scroll_offset()");
		return get_scroll_position();
	}
	double _deprecated_get_current_frame() const {
		HtmlUI::warn_deprecated("HtmlElement.get_current_frame()", "get_frame()");
		return get_current_frame();
	}
	void _deprecated_set_current_frame(double p_frame) {
		HtmlUI::warn_deprecated("HtmlElement.set_current_frame()", "set_frame()");
		set_current_frame(p_frame);
	}
	bool _deprecated_get_preserves_pitch() const {
		HtmlUI::warn_deprecated("HtmlElement.get_preserves_pitch()", "is_preserves_pitch()");
		return get_preserves_pitch();
	}

public:
	// The style inspection calls, about this element (they were HtmlView's).
	Dictionary get_computed_styles();
	String get_part_computed_style(const String &p_part, const String &p_property);
	TypedArray<Dictionary> get_matched_declarations();
	TypedArray<Dictionary> get_inherited_declarations();
	PackedStringArray get_default_computed_properties();

public:
	// Bound with HtmlView::ScrollBehavior, which this header cannot name.
	template <typename T>
	void scroll_to_as(const Vector2 &p_position, T p_behavior) { scroll_to(p_position, (int)p_behavior); }
	template <typename T>
	void scroll_by_as(const Vector2 &p_delta, T p_behavior) { scroll_by(p_delta, (int)p_behavior); }
};
