/**************************************************************************/
/*  html_view.h                                                           */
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

#include "../layout/layout_tree.h"
#include "../paint/canvas_painter.h"
#include "../paint/display_list.h"
#include "../style/style_engine.h"
#include "css_style_sheet.h"
#include "form_controls.h"
#include "html_accessibility.h"
#include "html_binding.h" // binding
#include "html_component.h" // components
#include "html_document.h"
#include "html_element.h"
#include "html_event.h"

#include "core/templates/hash_map.h"
#include "scene/gui/control.h"

// The Godot-facing node: owns one Dom, StyleEngine, StyleResult, LayoutTree and DisplayList, runs them in stages
// (style -> layout -> display list -> canvas items) once per frame when something is dirty, and turns Godot input into DOM
// events. See modules/html_ui/DESIGN.md.
class HtmlView : public Control {
	GDCLASS(HtmlView, Control);

public:
	enum Direction {
		DIR_UP,
		DIR_DOWN,
		DIR_LEFT,
		DIR_RIGHT,
	};

	// Which glyphs draw text (paint/text_rendering.h). The values are those of the `-godot-text-rendering` keywords.
	enum TextRendering {
		TEXT_RENDERING_AUTO, // MSDF for text that is scaled, rotated, animated in size or very large; hinted bitmap glyphs otherwise
		TEXT_RENDERING_BITMAP, // always the text server's bitmap glyphs at the size they are drawn
		TEXT_RENDERING_MSDF, // always multichannel signed distance field glyphs
	};

	// Accessibility preferences (view/html_view_accessibility.cpp). Auto asks the project settings under
	// html_ui/accessibility/, and those the operating system.
	enum ColorScheme {
		COLOR_SCHEME_AUTO,
		COLOR_SCHEME_LIGHT,
		COLOR_SCHEME_DARK,
	};
	enum MotionPreference {
		MOTION_AUTO,
		MOTION_NO_PREFERENCE,
		MOTION_REDUCE,
	};
	enum ContrastPreference {
		CONTRAST_AUTO,
		CONTRAST_NO_PREFERENCE,
		CONTRAST_MORE,
		CONTRAST_LESS,
	};
	enum ForcedColors {
		FORCED_COLORS_AUTO,
		FORCED_COLORS_NONE,
		FORCED_COLORS_ACTIVE,
	};
	enum ColorVision {
		COLOR_VISION_NONE,
		COLOR_VISION_PROTANOPIA,
		COLOR_VISION_DEUTERANOPIA,
		COLOR_VISION_TRITANOPIA,
		COLOR_VISION_ACHROMATOPSIA,
	};

	struct NodeRef {
		HtmlUI::NodeId id = HtmlUI::INVALID_NODE;
		uint32_t generation = 0;
	};

private:
	friend class HtmlElement;
	friend class HtmlEvent;
	friend class HtmlUI::FormControls; // forms: native form controls
	friend class HtmlUI::ViewBindings; // binding: data binding reads the form and component state
	friend class HtmlUI::Accessibility; // accessibility: view/html_accessibility.cpp
	friend class HtmlUI::AccessibilityBuilder;

	struct Listener {
		StringName type;
		Callable callable;
		bool capture = false;
	};

	// An `on:<type>="method"` binding, resolved once and cached per element and type.
	struct OnHandler {
		String method; // The attribute value this was resolved from.
		Callable callable; // Invalid when the method was not found (warned once).
		ObjectID object;
		StringName method_name; // `_on_level(3)` -> `_on_level`
		Vector<Variant> literal_args; // ... and 3
	};

	// ---- Properties ----
	Ref<HtmlDocument> document;
	Vector<Ref<CssStyleSheet>> stylesheets;
	bool user_agent_stylesheet = true;
	bool focus_on_click = true;
	bool script_handlers_enabled = true;
	String base_path;

	// ---- The pipeline ----
	HtmlUI::Dom dom;
	HtmlUI::StyleEngine style_engine;
	HtmlUI::StyleResult style_result;
	HtmlUI::LayoutEngine layout_engine;
	HtmlUI::LayoutEngine measure_engine;
	HtmlUI::LayoutTree layout_tree;
	HtmlUI::LayoutTree measure_tree;
	HtmlUI::DisplayList display_list;
	HtmlUI::CanvasPainter painter;
	HtmlUI::FormControls forms; // forms: view/form_controls.cpp
	HtmlUI::ViewComponents components; // components: view/html_component.cpp
	HtmlUI::ViewBindings bindings; // binding: view/html_binding.cpp

	// Bumped whenever the DOM is replaced, so handles to the old one go invalid even when node ids repeat.
	uint32_t epoch = 1;

	Vector<Ref<CssStyleSheet>> string_sheets; // add_stylesheet_string()
	Vector<Ref<CssStyleSheet>> document_sheets; // <link> and <style>, document order
	Vector<HtmlUI::StyleSheetEntry> sheet_entries;
	bool sheets_dirty = true;

	bool style_full = true;
	bool layout_forced = true;
	bool paint_forced = true;
	// HtmlElement.set_shader_parameter: uniforms of an element's -godot-material set from script; they win over the CSS ones.
	HashMap<HtmlUI::NodeId, HashMap<StringName, Variant>> script_shader_params;
	bool update_queued = false;
	bool updating = false;
	struct UpdateTimings {
		uint64_t sheets = 0, style = 0, layout = 0, display_list = 0, paint = 0; // Microseconds, of the last _update().
	} update_timings;
	bool animating = false;
	double anim_time = 0.0;
	uint64_t seen_version = UINT64_MAX;
	bool min_size_requested = false;
	Size2 min_size_cache;
	HtmlUI::MediaEnvironment last_env;
	bool env_valid = false;
	bool gamepad_connected = false;
	Size2 laid_out_size = Size2(-1, -1);

	// ---- Scrolling ----
	HashMap<HtmlUI::NodeId, Vector2> scroll_positions;
	Vector2 document_scroll;
	struct TouchScroll {
		bool active = false;
		int index = -1;
		HtmlUI::BoxId box = HtmlUI::INVALID_BOX;
		Vector2 velocity; // px per second
		bool inertia = false;
	} touch;

	// ---- Elements handed to scripts ----
	HashMap<HtmlUI::NodeId, HtmlElement *> handles;

	// ---- Events ----
	HashMap<HtmlUI::NodeId, Vector<Listener>> listeners;
	HashMap<HtmlUI::NodeId, HashMap<StringName, OnHandler>> on_handlers;

	NodeRef hovered;
	NodeRef focused;
	NodeRef remembered_focus; // restored when the Godot control regains focus
	NodeRef pressed_target[3];
	NodeRef active_chain;
	Vector2 last_mouse_pos;
	HashSet<ObjectID> hidden_children; // child Controls this view hid because no <godot-slot> names them
	bool slots_checked = false;
	bool slots_dirty = false; // a child Control came, went or was renamed: re-place the slots even if layout stays as it is
	bool keyboard_modality = false;
	// The bottom strip of the view that the virtual keyboard covers, in view pixels (view/form_controls.cpp). The document's
	// scroll range ends that much higher up the page's own end, so a field at the very bottom can still be scrolled clear.
	float vk_inset = 0.0f;
	bool mouse_passthrough_empty = true;
	bool content_minimum_size = true;
	TextRendering text_rendering = TEXT_RENDERING_AUTO;
	float msdf_min_size = 64.0f;
	bool autofocus_pending = false;
	bool fonts_dirty = true;
	HashSet<ObjectID> warned_children;
	void _register_font_faces();
	void _apply_autofocus();
	bool last_press_double = false;
	String focus_value; // an input's value when it got focus: `change` fires on blur if it differs

	// ---- Accessibility ----
	HtmlUI::Accessibility a11y{ this };
	ColorScheme color_scheme = COLOR_SCHEME_AUTO;
	MotionPreference reduced_motion = MOTION_AUTO;
	ContrastPreference contrast = CONTRAST_AUTO;
	ForcedColors forced_colors = FORCED_COLORS_AUTO;
	float text_scale = 1.0f;
	float min_font_size = 0.0f;
	ColorVision color_vision = COLOR_VISION_NONE;
	bool color_vision_correction = false;
	Ref<ShaderMaterial> color_vision_material;
	class ColorRect *color_vision_rect = nullptr;
	struct ProjectAccessibility { // html_ui/accessibility/* as last read
		int color_scheme = 0, reduced_motion = 0, contrast = 0, forced_colors = 0, color_vision = 0;
		float text_scale = 1.0f, min_font_size = 0.0f;
		bool color_vision_correction = false;
	} project_a11y;
	void _refresh_accessibility_settings();
	void _apply_accessibility_environment(HtmlUI::MediaEnvironment &r_env) const;
	void _update_color_vision();
	void _a11y_frame();
	void _a11y_notification_update();
	static void _bind_accessibility_methods();

	// ---- Internals ----
	void _on_document_changed();
	void _on_sheet_changed();
	void _on_joy_changed(int p_device, bool p_connected);
	void _connect_sheet(const Ref<CssStyleSheet> &p_sheet);
	void _disconnect_sheet(const Ref<CssStyleSheet> &p_sheet);
	void _collect_document_sheets();
	void _rebuild_sheet_entries();
	HtmlUI::MediaEnvironment _make_environment() const;
	String _document_path() const;

	void _clear_interaction_state();
	void _update(bool p_force);
	void _frame(double p_delta);
	void _apply_scroll_offsets();
	void _position_slots();
	void _on_children_changed();
	void _on_child_renamed();
	void _update_min_size();
	static constexpr int MAX_CONTAINER_QUERY_PASSES = 16;
	bool _sync_container_sizes();
	void _scan_and_clear_dirty(uint8_t &r_flags, bool p_clear);

	bool _alive(const NodeRef &p_ref) const { return p_ref.id != HtmlUI::INVALID_NODE && dom.is_alive(p_ref.id, p_ref.generation); }
	NodeRef _ref(HtmlUI::NodeId p_node) const;
	HtmlUI::NodeId _node_at(const Vector2 &p_pos) const;
	HtmlUI::NodeId _element_of(HtmlUI::NodeId p_node) const; // text nodes -> their parent element
	HtmlUI::NodeId _root_element() const { return dom.get_document_element(); }

	// Events (html_view_input.cpp)
	Ref<HtmlEvent> _new_event(const String &p_type, HtmlUI::NodeId p_target, bool p_bubbles, bool p_cancelable) const;
	void _call_listener(const Callable &p_callable, const Ref<HtmlEvent> &p_event);
	void _call_on_handler(const OnHandler &p_handler, const Ref<HtmlEvent> &p_event);
	void _invoke_node_listeners(HtmlUI::NodeId p_node, const Ref<HtmlEvent> &p_event, const StringName &p_on_attr, int p_phase);
	OnHandler *_get_on_handler(HtmlUI::NodeId p_node, const StringName &p_attr, const String &p_method);
	bool _fire(const String &p_type, HtmlUI::NodeId p_target, bool p_bubbles, bool p_cancelable, HtmlUI::NodeId p_related = HtmlUI::INVALID_NODE);
	void _fill_mouse(const Ref<HtmlEvent> &p_event, const Ref<InputEventMouse> &p_mouse, int p_button) const;
	void _set_hover(HtmlUI::NodeId p_new, const Ref<InputEventMouse> &p_mouse);
	void _set_active_chain(HtmlUI::NodeId p_node, bool p_on);
	void _mouse_button(const Ref<InputEventMouseButton> &p_event);
	void _mouse_motion(const Ref<InputEventMouseMotion> &p_event);
	void _wheel(const Ref<InputEventMouseButton> &p_event);
	void _key_event(const Ref<InputEventKey> &p_event);
	void _touch_event(const Ref<InputEvent> &p_event);
	bool _handle_nav_action(const Ref<InputEvent> &p_event, bool p_allow_key = false);
	void _activate(HtmlUI::NodeId p_node, bool p_from_keyboard);
	void _default_click_action(HtmlUI::NodeId p_node);
	void _text_input(HtmlUI::NodeId p_node, const Ref<InputEventKey> &p_event);
	void _set_checked(HtmlUI::NodeId p_node, bool p_checked);

	// Focus
	bool _is_focusable(HtmlUI::NodeId p_node) const;
	int _tab_index(HtmlUI::NodeId p_node) const;
	HtmlUI::NodeId _focusable_ancestor(HtmlUI::NodeId p_node) const;
	void _collect_focusable(bool p_tab_order_only, LocalVector<HtmlUI::NodeId> &r_nodes) const;
	void _set_focus(HtmlUI::NodeId p_node, bool p_visible);
	Rect2 _focus_rect(HtmlUI::NodeId p_node) const;

	// Scroll helpers
	Vector2 _max_scroll(HtmlUI::BoxId p_box) const;
	HtmlUI::BoxId _find_scroll_box(HtmlUI::NodeId p_start, const Vector2 &p_delta) const;
	bool _scroll_box_by(HtmlUI::BoxId p_box, const Vector2 &p_delta);
	Vector2 _scroll_of_ancestors(HtmlUI::BoxId p_box) const;

	bool _fire_mouse(const String &p_type, HtmlUI::NodeId p_target, bool p_bubbles, bool p_cancelable, const Ref<InputEventMouse> &p_mouse, int p_button, HtmlUI::NodeId p_related = HtmlUI::INVALID_NODE, int p_detail = 0);
	Rect2 _rect_of(HtmlUI::NodeId p_node, bool p_apply_scroll) const;
	void _sync_form_state(HtmlUI::NodeId p_node);
	bool _is_text_input(HtmlUI::NodeId p_node) const;
	bool _has_listener(HtmlUI::NodeId p_node, const Listener &p_listener) const;
	bool _scroll_for_key(const Ref<InputEventKey> &p_event);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual Size2 get_minimum_size() const override;
	virtual CursorShape get_cursor_shape(const Point2 &p_pos = Point2()) const override;
	virtual bool has_point(const Point2 &p_point) const override;
	virtual RID get_focused_accessibility_element() const override;

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;

protected:
public:
	// ---- Script API ----
	void set_document(const Ref<HtmlDocument> &p_document);
	Ref<HtmlDocument> get_document() const { return document; }
	void set_stylesheets(const TypedArray<CssStyleSheet> &p_sheets);
	TypedArray<CssStyleSheet> get_stylesheets() const;
	void set_user_agent_stylesheet(bool p_enabled);
	bool get_user_agent_stylesheet() const { return user_agent_stylesheet; }
	void set_focus_on_click(bool p_enabled) { focus_on_click = p_enabled; }
	void set_mouse_passthrough_empty(bool p_enabled) { mouse_passthrough_empty = p_enabled; }
	bool get_mouse_passthrough_empty() const { return mouse_passthrough_empty; }
	void set_content_minimum_size(bool p_enabled);
	bool get_content_minimum_size() const { return content_minimum_size; }
	void set_text_rendering(TextRendering p_mode);
	TextRendering get_text_rendering() const { return text_rendering; }
	void set_msdf_min_size(float p_size);
	float get_msdf_min_size() const { return msdf_min_size; }
	Array get_matched_declarations(const Ref<HtmlElement> &p_element);
	bool get_focus_on_click() const { return focus_on_click; }
	void set_script_handlers_enabled(bool p_enabled) { script_handlers_enabled = p_enabled; }
	bool get_script_handlers_enabled() const { return script_handlers_enabled; }

	// Data binding (view/html_binding.cpp; DESIGN.md "Data binding").
	void set_model(const Variant &p_model);
	Variant get_model() const { return bindings.get_model(); }
	void set_bind_poll(bool p_poll) { bindings.set_poll(p_poll); }
	bool get_bind_poll() const { return bindings.get_poll(); }
	void set_bind_preview(bool p_preview) { bindings.set_preview(*this, p_preview); }
	bool get_bind_preview() const { return bindings.get_preview(); }
	void notify_changed(const String &p_path = String());
	Dictionary get_binding_stats() const;
	HtmlUI::ViewBindings &get_bindings() { return bindings; }
	void bound_object_changed(uint64_t p_object); // The `changed` signal of an Object a binding reads.
	// Clears focus, hover and the active chain when they sit in the subtree that is about to be detached (not destroyed).
	void drop_interaction(HtmlUI::NodeId p_root);

	// Components (view/html_component.cpp; DESIGN.md "Components"). The registry is process-wide.
	static void register_component(const String &p_tag, const String &p_html_path, const String &p_script_path = "");
	static void register_component_source(const String &p_tag, const String &p_html, const Ref<Script> &p_script = Ref<Script>());
	static void unregister_component(const String &p_tag);
	static void rescan_components();
	static PackedStringArray get_registered_components();

	void load_html_string(const String &p_html, const String &p_base_path = "");
	void add_stylesheet_string(const String &p_css);
	void clear_stylesheet_strings();

	Ref<HtmlElement> get_document_element();
	Ref<HtmlElement> get_body();
	Ref<HtmlElement> get_element_by_id(const String &p_id);
	Ref<HtmlElement> query_selector(const String &p_selectors);
	TypedArray<HtmlElement> query_selector_all(const String &p_selectors);
	Ref<HtmlElement> create_element(const String &p_tag);
	String get_computed_style(const Ref<HtmlElement> &p_element, const String &p_property);
	Dictionary dump_layout();
	void update_now();
	Dictionary get_update_timings() const;
	// Viewport::push_text_input() hands the text of a virtual keyboard's own input element to the focused control here.
	void _set_text(const String &p_text, bool p_emit_signal = false);
	// Tests (C++ and GDScript): play a composition into the focused field as the display server would report it, then send
	// MainLoop::NOTIFICATION_OS_IME_UPDATE (p_clause: where the clause being converted is, as (start, length) in the text);
	// an empty text (or _ime_test_end()) ends it. The display server is not asked again once either has been called.
	void _ime_test_set(const String &p_text, int p_clause_start = 0, int p_clause_length = 0);
	void _ime_test_end();
	// Pretends the virtual keyboard is p_height pixels tall (0: hidden, -1: ask the display server again).
	void _vk_test_set(int p_height);
	Ref<HtmlElement> get_focused_element();
	void set_scroll_offset(const Vector2 &p_offset);
	Vector2 get_scroll_offset() const { return document_scroll; }

	// ---- Accessibility (view/html_view_accessibility.cpp; DESIGN.md "Accessibility") ----
	void set_color_scheme(ColorScheme p_scheme);
	ColorScheme get_color_scheme() const { return color_scheme; }
	void set_reduced_motion(MotionPreference p_preference);
	MotionPreference get_reduced_motion() const { return reduced_motion; }
	void set_contrast(ContrastPreference p_preference);
	ContrastPreference get_contrast() const { return contrast; }
	void set_forced_colors(ForcedColors p_mode);
	ForcedColors get_forced_colors() const { return forced_colors; }
	void set_text_scale(float p_scale);
	float get_text_scale() const { return text_scale; }
	void set_min_font_size(float p_size);
	float get_min_font_size() const { return min_font_size; }
	void set_color_vision(ColorVision p_mode);
	ColorVision get_color_vision() const { return color_vision; }
	void set_color_vision_correction(bool p_correct);
	bool get_color_vision_correction() const { return color_vision_correction; }
	void refresh_accessibility_settings() { _refresh_accessibility_settings(); } // after changing html_ui/accessibility/* from script
	Array audit_accessibility();
	Dictionary get_accessibility_tree();
	String get_accessibility_tree_text();
	void announce(const String &p_text, bool p_assertive = false);
	HtmlUI::Accessibility &get_accessibility() { return a11y; }
	// What a screen reader asked an element to do (the callable behind each accessibility action).
	void _accessibility_action(const Variant &p_data, int64_t p_node, int64_t p_generation, int p_action);

	// ---- Native API (HtmlElement, tests, other packages) ----
	HtmlUI::Dom &get_dom() { return dom; }
	const HtmlUI::LayoutTree &get_layout_tree() const { return layout_tree; }
	const HtmlUI::DisplayList &get_display_list() const { return display_list; }
	HtmlUI::StyleEngine &get_style_engine() { return style_engine; }
	HtmlUI::FormControls &get_forms() { return forms; }
	HtmlUI::ViewComponents &get_components() { return components; }
	const HtmlUI::StyleResult &get_style_result() const { return style_result; }
	HtmlUI::CanvasPainter &get_painter() { return painter; }
	Size2 get_measured_min_size() const { return min_size_cache; } // what get_minimum_size() answers, without the Control's cache
	uint32_t get_epoch() const { return epoch; }
	String get_base_path() const { return base_path; }

	// Test seams: stand in for what the display server answers about the IME and the virtual keyboard
	// (modules/html_ui/tests/test_html_ui_ime.h). Never set outside tests.
	bool ime_test_override = false;
	String ime_test_text;
	Vector2i ime_test_selection;
	int vk_height_override = -1;

	// p_generation == UINT32_MAX means "the node's current generation" (a fresh lookup).
	Ref<HtmlElement> get_element_handle(HtmlUI::NodeId p_node, uint32_t p_generation = UINT32_MAX);
	bool is_handle_valid(HtmlUI::NodeId p_node, uint32_t p_generation, uint32_t p_epoch) const;

	// Dispatches a prepared event (DOM Standard section 2.9). Returns false when preventDefault() was called.
	bool dispatch_event(const Ref<HtmlEvent> &p_event, HtmlUI::NodeId p_target);
	void add_listener(HtmlUI::NodeId p_node, const StringName &p_type, const Callable &p_callable, bool p_capture);
	void remove_listener(HtmlUI::NodeId p_node, const StringName &p_type, const Callable &p_callable, bool p_capture);

	void focus_node(HtmlUI::NodeId p_node, bool p_focus_visible = false);
	void blur_node(HtmlUI::NodeId p_node);
	HtmlUI::NodeId get_focused_node() const { return _alive(focused) ? focused.id : HtmlUI::INVALID_NODE; }
	void click_node(HtmlUI::NodeId p_node);
	bool navigate_tab(bool p_backward);
	bool navigate_spatial(Direction p_direction);
	void scroll_node_into_view(HtmlUI::NodeId p_node);
	// Border box of the element's principal box, in the view's coordinates as drawn (scroll applied) or page space.
	Rect2 get_node_rect(HtmlUI::NodeId p_node, bool p_apply_scroll = true);
	// Call before destroying nodes from script: drops listeners, focus, hover and scroll state that refer to the subtree.
	void notify_subtree_removed(HtmlUI::NodeId p_root);
	// Marks a style/link element change: the sheets are collected again before the next update.
	void note_node_changed(HtmlUI::NodeId p_node);
	void queue_update();
	// Whether a mutation made through the API changed anything the sheets depend on.
	void invalidate_sheets() {
		sheets_dirty = true;
		queue_update();
	}
	void process_frame_for_test(double p_delta) { _frame(p_delta); }

	HtmlView();
	~HtmlView();
};

VARIANT_ENUM_CAST(HtmlView::Direction);
VARIANT_ENUM_CAST(HtmlView::TextRendering);
VARIANT_ENUM_CAST(HtmlView::ColorScheme);
VARIANT_ENUM_CAST(HtmlView::MotionPreference);
VARIANT_ENUM_CAST(HtmlView::ContrastPreference);
VARIANT_ENUM_CAST(HtmlView::ForcedColors);
VARIANT_ENUM_CAST(HtmlView::ColorVision);
