/**************************************************************************/
/*  form_controls.h                                                       */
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
#include "../layout/layout_frame.h"
#include "../layout/layout_tree.h"
#include "../paint/display_list.h"
#include "../style/computed_style.h"

#include "core/input/input_event.h"
#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"
#include "scene/resources/font.h"

class HtmlView;

// The tag of an internal part of a control, made once at the place that asks (a part is looked for each time a control is laid out).
#define HTML_FORM_PART(m_name) SNAME("-godot-pe-" m_name)

namespace HtmlUI {

struct FindHighlights;

// The OS clipboard through the DisplayServer, or a process-wide stand-in where the platform has none (headless): form fields and the
// touch text selection (view/html_view_touch_selection.cpp) share it.
void clipboard_write(const String &p_text);
String clipboard_read();

// What the context menu of a text field keeps while it is open, and the paste it waits for on the web (view/form_context_menu.cpp). Most
// views never open one, so it lives in HtmlView::Rare, made on first use.
struct ContextMenuState {
	NodeId field = INVALID_NODE; // the field the menu is open on
	uint32_t generation = 0;
	NodeId highlight = INVALID_NODE; // the row the keyboard, the pad or the pointer is on
	Vector2 anchor; // where it opened, view coordinates
	String pointer; // "mouse", "touch", "keyboard" or "gamepad": which device asked, on the part as data-godot-pointer
	// A paste on the web: reading the clipboard is asynchronous there and clipboard_read() answers with the last text it saw, so the paste
	// waits for the text that arrives (or, when the clipboard did not change, for the answer it started with).
	NodeId paste_field = INVALID_NODE;
	uint32_t paste_generation = 0;
	String paste_baseline;
	uint64_t paste_started_ms = 0;
	uint64_t paste_polled_ms = 0;
	int async_clipboard = -1; // test seam: 1 or 0 stands in for "the clipboard is asynchronous (the web)"; -1 asks the platform
};

// Native form controls (HTML Standard section 4.10): the editing state, the input handling and the painting of
// <input> (text, password, number, email, search, url, tel, checkbox, radio, range, button types), <textarea>,
// <select>, <progress> and <meter>, plus <label> activation and implicit form submission.
//
// One FormControls belongs to one HtmlView (a friend of it). The DOM stays the single source of truth for a control's
// value (the `value` attribute, a textarea's text, `checked`, an option's `selected`), so :placeholder-shown, attribute
// selectors and serialisation keep working. What the DOM cannot hold (caret, selection, scroll, IME text, drag state)
// lives in a per-element State here.
//
// Text is drawn through the layout tree: prepare() shapes the value into the control's own Box (Box::text_fragments, one
// per visual line, and Box::paragraph), both owned and freed by the LayoutTree, and paint_control() emits the ops that
// draw them, the selection, the caret and the control chrome. See view/form_controls.cpp.
// The ValidityState of a control (HTML 4.10.15.2).
struct Validity {
	bool value_missing = false;
	bool type_mismatch = false;
	bool pattern_mismatch = false;
	bool too_long = false;
	bool too_short = false;
	bool range_underflow = false;
	bool range_overflow = false;
	bool step_mismatch = false;
	bool bad_input = false;
	bool custom_error = false;
	bool is_valid() const { return !(value_missing || type_mismatch || pattern_mismatch || too_long || too_short || range_underflow || range_overflow || step_mismatch || bad_input || custom_error); }
};

class FormControls {
public:
	enum Kind : uint8_t {
		KIND_NONE,
		KIND_TEXT, // input: text, password, number, email, search, url, tel
		KIND_TEXTAREA,
		KIND_CHECKBOX,
		KIND_RADIO,
		KIND_RANGE,
		KIND_BUTTON, // input: button, submit, reset
		KIND_SELECT,
		KIND_PROGRESS,
		KIND_METER,
		KIND_DATETIME, // input: date, time, datetime-local, month, week
		KIND_COLOR,
		KIND_FILE,
	};

private:
	struct Line {
		int32_t start = 0; // Range in the displayed string.
		int32_t end = 0;
		RID rid; // Owned by the box's text_fragments (a line is one fragment), or invalid for an empty control.
		float top = 0.0f; // Top of the line in view space, scroll applied.
		float x = 0.0f; // Left of the line's text in view space, scroll and alignment applied.
		float width = 0.0f;
	};

	struct State {
		uint32_t generation = 0;
		int32_t caret = 0; // In the value (not the displayed string).
		int32_t anchor = 0; // The other end of the selection; equal to caret when nothing is selected.
		float scroll_x = 0.0f;
		float scroll_y = 0.0f;
		bool want_scroll = true; // Scroll the caret into view at the next prepare().
		float preferred_x = -1.0f; // Vertical caret movement in a textarea keeps this x.
		double blink = 0.0;
		bool caret_on = true;
		bool dragging = false; // Selecting with the mouse.
		bool range_dragging = false;
		bool range_changed = false;
		int32_t click_count = 0;
		uint64_t last_press_ms = 0;
		Vector2 last_press_pos;
		int32_t word_anchor_start = 0; // Double-click drag keeps whole words.
		int32_t word_anchor_end = 0;
		struct Snapshot {
			String value;
			int32_t caret = 0;
		};
		Vector<Snapshot> undo;
		Vector<Snapshot> redo;
		bool last_edit_typing = false;
		uint64_t last_edit_ms = 0;
		int32_t last_edit_caret = -1;
		String ime_text; // The pre-edit string of the IME; shown at the caret, not in the value, until the IME commits it.
		Vector2i ime_selection; // (start, length) of the clause being converted, in ime_text.
		bool initialised = false;
		String custom_validity; // setCustomValidity()
		// Date and time fields (view/form_pickers.cpp): the value of each field (-1 empty), the active one and the digits typed in it.
		Vector<int> dt_fields;
		String dt_last_value; // The value the fields were made from or made.
		int dt_active = 0;
		String dt_typed;
		// The picker: the date its cursor is on, the month it shows, the time column the keys are in, the colour, the files.
		int pk_year = 2000, pk_month = 1, pk_day = 1, pk_hour = 12, pk_minute = 0, pk_column = 0;
		bool pk_months = false; // the date picker shows the year's months (the month drop-down of Chrome's calendar) instead of the days
		float col_h = 0.0f, col_s = 0.0f, col_v = 0.0f, col_a = 1.0f; // the colour picker's hue, saturation, value and opacity
		Vector<String> files;
		bool edited_since_focus = false; // `input` fired while it had the focus
		bool interacted = false; // The user changed it (or tried to submit): :user-invalid and :user-valid apply.
		// The IME position last given to the display server, so a frame that moved nothing sends nothing.
		bool ime_sent = false;
		Point2 ime_sent_pos;
		Rect2i ime_sent_rect;

		// Built by prepare(), read by paint_control() and the pointer handling.
		String shown; // The string that was shaped (value, bullets for a password, placeholder, IME text inserted).
		bool placeholder_shown = false;
		bool has_ime = false;
		float built_width = -1.0f;
		float built_ascent = 0.0f; // The unscrolled position of the first line, for hit testing.
		Rect2 content; // View space; in the control's own frame (to_logical) when it runs down the page.
		// The frame of a control with a vertical writing mode (layout/layout_frame.h): what lines, content, selection_rects, caret_rect and
		// ime_rects are measured in is its logical one, box-relative; to_page and to_logical turn that into the page's space and back.
		uint8_t flow = 0;
		FrameXf to_page;
		FrameXf to_logical;
		float line_height = 0.0f;
		float ascent = 0.0f;
		float text_height = 0.0f; // ascent + descent of the font; line_height may be larger (textarea line-height).
		float text_width = 0.0f; // Single-line: the width of the whole line.
		bool shaped_ok = false; // False when no font was available: nothing to draw.
		// text-overflow: ellipsis on a single-line control that is not being edited: only ell_clip of the line is drawn, and the
		// ellipsis is the fragment after the lines (Box::text_fragments[lines.size()]).
		// A textarea that does not wrap (wrap=off, white-space: pre or nowrap) has one for each line that is wider than the box:
		// ell_lines holds those lines and the clip each is drawn in, and the ellipses follow the lines in the same order.
		bool ell_active = false;
		Rect2 ell_clip;
		struct EllLine {
			int line = 0;
			Rect2 clip;
		};
		Vector<EllLine> ell_lines;
		Vector<Line> lines;
		RID full; // == Box::paragraph while the layout it was built for is alive.
		// What `full` was shaped with besides the text: the font chain and size, the line height and the writing mode. A layout does not
		// reshape a control (it is not text of the page); a change of one of these does, and is the only thing a layout can change.
		struct ShapeKey {
			Ref<Font> font;
			float font_size = 0.0f;
			float line_height = 0.0f;
			uint8_t writing_mode = 0;
			uint8_t text_orientation = 0;
			uint8_t text_wrap_mode = 0;
			bool nowrap = false;
			bool operator==(const ShapeKey &p_other) const {
				return font == p_other.font && font_size == p_other.font_size && line_height == p_other.line_height && writing_mode == p_other.writing_mode && text_orientation == p_other.text_orientation && text_wrap_mode == p_other.text_wrap_mode && nowrap == p_other.nowrap;
			}
		};
		ShapeKey shape_key;
		Vector<Rect2> selection_rects;
		Vector<Rect2> ime_rects;
		Rect2 caret_rect;
		bool focused = false;
		Color text_color;
		Color caret_color; // caret-color, or the text colour for auto
		Color placeholder_color;
		Color selection_bg;
		Color selection_fg;
		Color find_bg = Color(1, 1, 0); // ::search-text and ::search-text:current backgrounds (find in page)
		Color find_current_bg = Color(1, 0.588f, 0.196f);
		bool has_selection_fg = false;
		// StateMap: when something that can write to this state last asked for it, and when prepare() last built it (changed > built: build it).
		uint64_t changed = 1;
		uint64_t built = 0;
		Rect2 built_rect; // the box's border rectangle and style it was built for
		const ComputedStyle *built_style = nullptr;
	};

	// The states, with a note of which one a caller may have changed since prepare() last worked it out: every access that can write
	// (getptr(), operator[], a walk that is not const) stamps the state, and prepare() leaves a text control alone when nothing stamped it
	// (task 726). A read goes through the const overloads or peek(), which stamp nothing.
	struct StateMap {
		typedef HashMap<NodeId, State> Map;
		Map map;
		uint64_t serial = 1;
		uint64_t all_changed = 0; // a walk that could write to any of them
		State *getptr(NodeId p_node) {
			State *s = map.getptr(p_node);
			if (s) {
				s->changed = ++serial;
			}
			return s;
		}
		const State *getptr(NodeId p_node) const { return map.getptr(p_node); }
		State *peek(NodeId p_node) { return map.getptr(p_node); }
		void mark(NodeId p_node) {
			if (State *s = map.getptr(p_node)) {
				s->changed = ++serial;
			}
		}
		State &operator[](NodeId p_node) {
			State &s = map[p_node];
			s.changed = ++serial;
			return s;
		}
		void built(State &p_state) { p_state.built = ++serial; }
		bool is_stale(const State &p_state) const { return p_state.changed > p_state.built || all_changed > p_state.built; }
		bool erase(NodeId p_node) { return map.erase(p_node); }
		void clear() { map.clear(); }
		bool is_empty() const { return map.is_empty(); }
		Map::Iterator begin() {
			all_changed = ++serial;
			return map.begin();
		}
		Map::Iterator end() { return map.end(); }
		Map::ConstIterator begin() const { return map.begin(); }
		Map::ConstIterator end() const { return map.end(); }
	};
	StateMap states;
	// What prepare() worked out its controls from the last time: when none of it changed, a control nothing stamped is left as it is.
	bool prepared = false;
	uint64_t prepared_content_version = 0;
	uint32_t prepared_style_stamp = 0;
	NodeId prepared_focus = INVALID_NODE;
	const LayoutTree *prepared_tree = nullptr;
	// get_validity(): the radio buttons of each (form, name), found by one walk of the document while its content stays as it is.
	HashMap<String, LocalVector<NodeId>> radio_groups;
	uint64_t radio_groups_version = UINT64_MAX;
	const Dom *radio_groups_dom = nullptr;
	const LocalVector<NodeId> *_radio_group(const Dom &p_dom, NodeId p_form, const String &p_name, bool p_inert);
	// prepare(): the boxes of the text controls (text, textarea, button, select) found when the tree last changed, so a frame with no
	// layout does not look at every box of the page for them.
	LocalVector<BoxId> text_boxes;
	const LayoutTree *text_boxes_tree = nullptr;
	bool caret_blink_enabled = true;
	// What `reset` puts back: the value, checkedness and selection a control had when it first showed up.
	struct Defaults {
		uint32_t generation = 0;
		String value;
		bool checked = false;
		LocalVector<NodeId> selected;
	};
	HashMap<NodeId, Defaults> defaults;
	// The validation message that is showing, on one control.
	NodeId bubble_node = INVALID_NODE;
	uint32_t bubble_generation = 0;
	String bubble_message;
	uint64_t bubble_started_ms = 0;
	// The context menu of a text field (view/form_context_menu.cpp); its state is HtmlView::Rare::context_menu.
	void _menu_build(HtmlView &p_view, NodeId p_field, const String &p_pointer);
	void _menu_set_highlight(HtmlView &p_view, NodeId p_row);
	void _menu_move(HtmlView &p_view, int p_step, bool p_to_end);
	bool _menu_key(HtmlView &p_view, const Ref<InputEventKey> &p_event);
	bool _menu_activate(HtmlView &p_view, NodeId p_row);
	void _menu_perform(HtmlView &p_view, NodeId p_field, const String &p_action);
	void _menu_enabled(HtmlView &p_view, NodeId p_field, bool &r_undo, bool &r_redo, bool &r_cut, bool &r_copy, bool &r_paste, bool &r_all);
	NodeId _menu_row_of(const Dom &p_dom, NodeId p_node) const;
	void _paste_poll(HtmlView &p_view);
	// The open <select> picker (at most one: it is a popup, and light dismiss closes the one that was open).
	NodeId popup_node = INVALID_NODE;
	uint32_t popup_generation = 0;
	NodeId popup_highlight = INVALID_NODE; // The option the keyboard, the gamepad or the pointer is on.
	bool popup_scroll_pending = false; // Scroll the highlighted option into view after the next layout.
	NodeId list_cursor = INVALID_NODE; // A list box: the option the keyboard is on.
	NodeId list_anchor = INVALID_NODE; // A list box: where a shift selection starts.
	String type_buffer; // Type-ahead in a select.
	uint64_t type_ms = 0;
	bool parts_wanted = false; // a range got a value, which counts as no change of the Dom: the next sync_parts() places its thumb
	uint64_t parts_version = UINT64_MAX; // Dom::get_version() at the last sync_parts().
	// What sync_parts() scanned the last time the tree changed (insertions, removals, new nodes) and reuses while only attributes, text
	// and state do.
	LocalVector<NodeId> hosts_cache; // select, progress, meter and input elements
	LocalVector<NodeId> controls_cache; // input, textarea and select elements
	LocalVector<NodeId> forms_cache;
	bool parts_cache_valid = false;
	NodeId popup_synced = INVALID_NODE; // popup_node as the last sync_parts() saw it
	uint32_t sync_stats_hosts = 0;
	uint32_t sync_stats_full = 0;
	uint32_t sync_stats_incremental = 0;
	// Work counters for the tests (tasks 722 and 726): what the form layer did, so a change shows as a count and not only as a time.
	struct CostStats {
		uint32_t validity_refreshes = 0; // refresh_validity() calls (a control's validity and its form's)
		uint32_t text_builds = 0; // _build_text() runs: a text control's shaping, caret and selection worked out again
		uint32_t rescans = 0; // _rescan_controls() runs: the whole document walked for controls
	} cost_stats;
	static bool _touch_is_local(const Dom &p_dom, const Touch &p_touch, HashSet<NodeId> &r_dirty);
	void _sync_host(HtmlView &p_view, NodeId p_host);
	void _rescan_controls(const Dom &p_dom);
	LocalVector<NodeId> select_hosts; // The (non list box) selects sync_parts() saw.
	LocalVector<NodeId> list_hosts; // The list boxes.
	LocalVector<NodeId> resizer_hosts; // the elements that have a resize corner (place_resizers)
	double last_tick_ms = 0.0;
	int vk_height = 0; // The virtual keyboard's height last seen, in window pixels.
	NodeId vk_node = INVALID_NODE; // The field that was last scrolled clear of it.

	State &_state(const Dom &p_dom, NodeId p_node);
	const State *_find_state(const Dom &p_dom, NodeId p_node) const;

	// Values in the DOM.
	String _get_text_value(const Dom &p_dom, NodeId p_node) const;
	void _write_text_value(HtmlView &p_view, NodeId p_node, const String &p_value);
	static String _display_string(const Dom &p_dom, NodeId p_node, const String &p_value);

	// Editing.
	bool _replace_range(HtmlView &p_view, NodeId p_node, State &p_state, int p_from, int p_to, const String &p_insert, bool p_fire);
	void _set_caret(HtmlView &p_view, NodeId p_node, State &p_state, int p_caret, bool p_extend);
	int _line_of(const State &p_state, int p_index) const;
	float _x_of(const State &p_state, int p_index) const;
	int _index_at(const State &p_state, const Vector2 &p_view_pos) const;
	int _index_at_frame(const State &p_state, const Vector2 &p_frame_pos) const;
	int _move_horizontal(const Dom &p_dom, NodeId p_node, const String &p_value, int p_from, bool p_forward, bool p_word) const;
	bool _text_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event);
	bool _undo_redo(HtmlView &p_view, NodeId p_node, State &p_state, bool p_redo);
	void _touch(HtmlView &p_view, NodeId p_node);
	void _touch_caret(HtmlView &p_view, NodeId p_node); // only how the caret looks changed (a blink)
	void _commit_change(HtmlView &p_view, NodeId p_node);
	void _submit_implicitly(HtmlView &p_view, NodeId p_node);
	void _update_ime_position(HtmlView &p_view, NodeId p_node, State &p_state);
	void _close_ime(HtmlView &p_view, State *p_state);
	bool _is_editable(const Dom &p_dom, NodeId p_node) const;
	void _follow_virtual_keyboard(HtmlView &p_view, NodeId p_node);
	void _show_virtual_keyboard(HtmlView &p_view, NodeId p_node, const State &p_state);

	// Range and number.
	bool _range_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event);
	bool _number_step_key(HtmlView &p_view, NodeId p_node, State &p_state, int p_direction);
	bool _set_range_from_point(HtmlView &p_view, NodeId p_node, Vector2 p_point, bool p_fire);

	// Select (view/form_select.cpp).
	bool _select_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event);
	void _open_select_popup(HtmlView &p_view, NodeId p_node, bool p_by_keyboard = false);
	void _sync_select(HtmlView &p_view, NodeId p_node);
	void _set_highlight(HtmlView &p_view, NodeId p_option, bool p_scroll, bool p_visible = true); // p_visible: also :focus-visible
	void _move_highlight(HtmlView &p_view, NodeId p_select, int p_direction, bool p_absolute);
	bool _choose_highlighted(HtmlView &p_view);
	bool _type_ahead(HtmlView &p_view, NodeId p_select, char32_t p_char);
	bool _list_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event);
	// Date, time, colour and file inputs (view/form_pickers.cpp).
	void _sync_datetime(HtmlView &p_view, NodeId p_node);
	void _sync_color(HtmlView &p_view, NodeId p_node);
	void _sync_file(HtmlView &p_view, NodeId p_node);
	bool _datetime_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event);
	bool _color_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event);
	bool _picker_key(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event);
	void _open_picker(HtmlView &p_view, NodeId p_node);
	void _rebuild_picker(HtmlView &p_view, NodeId p_node);
	bool _picker_move(HtmlView &p_view, NodeId p_node, int p_dx, int p_dy);
	bool _picker_press(HtmlView &p_view, NodeId p_node, NodeId p_hit, const Vector2 &p_pos);
	void _set_datetime_value(HtmlView &p_view, NodeId p_node, const String &p_value);
	void _color_pointer(HtmlView &p_view, NodeId p_node, int p_part, const Vector2 &p_pos); // p_part: 0 area, 1 hue, 2 opacity
	void _color_commit(HtmlView &p_view, NodeId p_node, bool p_change);
	void _open_file_dialog(HtmlView &p_view, NodeId p_node);
	static bool _sandbox_path_ok(HtmlView &p_view, const String &p_path);
	static String _sandbox_start_dir(HtmlView &p_view);
	NodeId color_drag_node = INVALID_NODE;
	// textarea resize: the drag in progress (view/form_parts.cpp).
	NodeId resize_node = INVALID_NODE;
	Vector2 resize_press;
	Size2 resize_start; // the border box when the drag began
	void _sync_resizers(HtmlView &p_view);
	bool _start_resize(HtmlView &p_view, NodeId p_node, const Vector2 &p_pos);
	void _resize_to(HtmlView &p_view, const Vector2 &p_pos);
	// The number field's spin button (view/form_controls.cpp): a press steps once, then repeats while held, and `change` fires on release.
	NodeId spin_node = INVALID_NODE;
	int spin_dir = 0;
	double spin_clock = 0.0;
	double spin_next = 0.0;
	bool spin_stepped = false;
	NodeId spin_hover_part = INVALID_NODE;
	NodeId cancel_node = INVALID_NODE; // the search field whose cancel button is held down, and the button
	NodeId cancel_part = INVALID_NODE;
	bool _spin_press(HtmlView &p_view, NodeId p_control, NodeId p_part, const Vector2 &p_pos);
	int _spin_half(HtmlView &p_view, NodeId p_part, const Vector2 &p_pos) const;
	// A switch (<input type=checkbox switch>) dragged by its thumb: it follows the pointer, and lets go where it is past the middle.
	NodeId switch_node = INVALID_NODE;
	float switch_press_x = 0.0f;
	float switch_start = 0.0f; // the thumb's offset along the track when the press began
	float switch_offset = 0.0f;
	float switch_travel = 0.0f;
	bool switch_moved = false;
	NodeId switch_skip_click = INVALID_NODE; // the drag decided the state: the click that ends it must not toggle it again
	bool _switch_press(HtmlView &p_view, NodeId p_node, const Vector2 &p_pos);
	void _switch_drag(HtmlView &p_view, const Vector2 &p_pos);
	// <datalist> suggestions for a text field (view/form_parts.cpp): the picker part holds one row per match, popup_node is the field.
	NodeId dl_highlight = INVALID_NODE;
	NodeId _datalist_of(const Dom &p_dom, NodeId p_field) const;
	void _dl_candidates(const Dom &p_dom, NodeId p_field, bool p_filter, LocalVector<NodeId> &r_rows_options) const;
	void _dl_show(HtmlView &p_view, NodeId p_field, bool p_all);
	void _dl_refresh(HtmlView &p_view, NodeId p_field);
	void _dl_set_highlight(HtmlView &p_view, NodeId p_row);
	bool _dl_key(HtmlView &p_view, NodeId p_field, const Ref<InputEventKey> &p_event);
	void _dl_choose(HtmlView &p_view, NodeId p_field, NodeId p_row);
	NodeId _dl_row_of(const Dom &p_dom, NodeId p_node) const;
	int color_drag_part = 0; // 0 area, 1 hue, 2 opacity
	bool _list_press(HtmlView &p_view, NodeId p_select, NodeId p_hit, const Ref<InputEventMouseButton> &p_event);
	void _set_option_selected(HtmlView &p_view, NodeId p_select, NodeId p_option, bool p_on);
	void _select_range(HtmlView &p_view, NodeId p_select, const LocalVector<NodeId> &p_options, NodeId p_from, NodeId p_to);
	static bool _option_usable(const Dom &p_dom, NodeId p_option);
	// Parts: the internal elements of the controls (view/form_parts.cpp).
	struct PartSpec {
		const char *name; // The part's name; its tag is -godot-pe-<name>.
		int parent; // Index of the part it is a child of, or -1 for a child of the control.
	};
	void _ensure_parts(HtmlView &p_view, NodeId p_host, const PartSpec *p_specs, int p_count, LocalVector<NodeId> &r_ids);
	void _set_part_style(HtmlView &p_view, NodeId p_part, const String &p_style);
	void _set_part_number(HtmlView &p_view, NodeId p_part, const char *p_property, double p_value);
	void _sync_input(HtmlView &p_view, NodeId p_node);
	void _sync_range(HtmlView &p_view, NodeId p_node);
	void _sync_progress(HtmlView &p_view, NodeId p_node);
	void _sync_meter(HtmlView &p_view, NodeId p_node);
	static NodeId _find_part(const Dom &p_dom, NodeId p_host, const StringName &p_tag); // HTML_FORM_PART("slider-track")

	// Constraint validation (view/form_validation.cpp).
	void _controls_of(const Dom &p_dom, NodeId p_node, LocalVector<NodeId> &r_controls) const;
	void _remember_defaults(const Dom &p_dom, NodeId p_node);
	void _sync_bubble(HtmlView &p_view, NodeId p_node);

	// Painting helpers.
	void _paint_text(const Dom &p_dom, const LayoutTree &p_tree, BoxId p_box, Kind p_kind, Vector<PaintOp> &r_ops, const FindHighlights *p_find) const;

	void _apply_ellipsis(Box &p_box, State &p_state, const ComputedStyle &p_style, bool p_active);
	void _build_text(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &p_tree, BoxId p_box, NodeId p_node, Kind p_kind, State &p_state, NodeId p_focused);

public:
	static Kind kind_of(const Dom &p_dom, NodeId p_node);
	static bool is_text_field(const Dom &p_dom, NodeId p_node); // KIND_TEXT or KIND_TEXTAREA
	// The locale the fields of the date and time inputs are set out for ("en_AU"; empty: the operating system's, as Chrome follows its own).
	static void set_datetime_locale_override(const String &p_locale);
	// Chrome's English of the United States ("Choose File", "Fullscreen"), as against its other Englishes and the languages we have no words for.
	static bool is_us_english();
	static bool is_labelable(const Dom &p_dom, NodeId p_node);
	static NodeId find_form(const Dom &p_dom, NodeId p_node); // The form owner (the `form` attribute or the nearest ancestor form).

	// ---- Values (HtmlElement.value / checked) ----
	String get_value(HtmlView &p_view, NodeId p_node);
	void set_value(HtmlView &p_view, NodeId p_node, const String &p_value);
	bool get_checked(HtmlView &p_view, NodeId p_node) const;
	void set_checked(HtmlView &p_view, NodeId p_node, bool p_checked);
	// Checks a radio button and unchecks the others of its group (same name, same form owner).
	void check_radio(HtmlView &p_view, NodeId p_node);
	// <select>: the options in tree order, and the selected one (INVALID_NODE for a select without options).
	static void collect_options(const Dom &p_dom, NodeId p_select, LocalVector<NodeId> &r_options);
	static NodeId selected_option(const Dom &p_dom, NodeId p_select);
	static String option_value(const Dom &p_dom, NodeId p_option);
	static String option_label(const Dom &p_dom, NodeId p_option);
	// Selects the option and fires `input` and `change` when it changed and p_fire is set.
	bool select_option(HtmlView &p_view, NodeId p_select, NodeId p_option, bool p_fire);

	// ---- Constraint validation ----
	static bool will_validate(const Dom &p_dom, NodeId p_node);
	Validity get_validity(HtmlView &p_view, NodeId p_node);
	String validation_message(HtmlView &p_view, NodeId p_node);
	void set_custom_validity(HtmlView &p_view, NodeId p_node, const String &p_message);
	// A control or a form. checkValidity() fires `invalid` on the invalid controls; reportValidity() also focuses the first and
	// shows its message.
	bool check_validity(HtmlView &p_view, NodeId p_node);
	bool report_validity(HtmlView &p_view, NodeId p_node);
	// Submits p_form unless a control is invalid (then the first invalid control is shown), firing `submit`. True when it did.
	bool request_submit(HtmlView &p_view, NodeId p_form, NodeId p_submitter);
	void reset_form(HtmlView &p_view, NodeId p_form);
	void reset_control(HtmlView &p_view, NodeId p_node);
	// Sets :valid, :invalid, :out-of-range, :user-invalid of one control; the states of all of them (and of their forms) are set
	// by sync_parts() whenever the DOM changed.
	void update_validity(HtmlView &p_view, NodeId p_node);
	// update_validity() and the :valid / :invalid state of the form the control belongs to.
	void refresh_validity(HtmlView &p_view, NodeId p_node);
	void sync_validity(HtmlView &p_view, const LocalVector<NodeId> &p_controls, const LocalVector<NodeId> &p_forms);
	// `change` and `input` events: the control was interacted with, and its message goes.
	void note_event(HtmlView &p_view, const String &p_type, NodeId p_node);
	void show_bubble(HtmlView &p_view, NodeId p_node);
	void hide_bubble(HtmlView &p_view);
	bool place_bubble(HtmlView &p_view);
	static NodeId bubble_part(const Dom &p_dom, NodeId p_host);
	bool bubble_showing() const { return bubble_node != INVALID_NODE; }

	// ---- The context menu of a text field ----
	// The default action of a `contextmenu` event that nobody cancelled: p_target is the element it was fired at, p_pos where the pointer
	// is (view coordinates), p_pointer "mouse", "touch", "keyboard" or "gamepad". Opens the menu when p_target is (inside) an <input> or
	// <textarea> that can have one (not disabled, no data-godot-context-menu="off"). True when it opened.
	bool context_menu_show(HtmlView &p_view, NodeId p_target, const Vector2 &p_pos, const String &p_pointer);
	void context_menu_close(HtmlView &p_view);
	bool context_menu_is_open(const HtmlView &p_view) const;
	// Whether p_node (a node the pointer hit) is the menu or inside it.
	bool context_menu_owns(const HtmlView &p_view, NodeId p_node) const;
	NodeId context_menu_field(const HtmlView &p_view) const;
	static NodeId context_menu_part(const Dom &p_dom, NodeId p_host);
	// A left press on the menu: chooses the item under it. True when p_hit is in the menu (the press is the menu's).
	bool context_menu_press(HtmlView &p_view, NodeId p_hit);
	// The pointer is over p_node: the item under it is the highlighted one.
	void context_menu_hover(HtmlView &p_view, NodeId p_node);
	// ui_up, ui_down, ui_accept, ui_cancel (gamepad) while the menu is open. True when consumed.
	bool context_menu_nav(HtmlView &p_view, const Ref<InputEvent> &p_event);
	// After layout: puts the menu where it opened, inside the view. True when that changed a style (layout again).
	bool place_context_menu(HtmlView &p_view);
	// Test seam: stands in for the platform's clipboard being asynchronous (the web).
	void set_async_clipboard_for_test(HtmlView &p_view, bool p_async);

	// ---- Parts and the select picker ----
	// Makes the internal elements every control needs (and removes the ones it no longer does), and refreshes what they show.
	// Runs before the style pass when the DOM changed.
	// p_full scans every control whatever the DOM logged (the sheets or the environment changed).
	void sync_parts(HtmlView &p_view, bool p_full = false);
	// Counters for the tests: the controls the last sync_parts() looked at, and how many ran in full and incrementally.
	uint32_t get_sync_hosts() const { return sync_stats_hosts; }
	uint32_t get_sync_full_count() const { return sync_stats_full; }
	uint32_t get_sync_incremental_count() const { return sync_stats_incremental; }
	uint32_t get_validity_refresh_count() const { return cost_stats.validity_refreshes; }
	uint32_t get_text_build_count() const { return cost_stats.text_builds; }
	uint32_t get_rescan_count() const { return cost_stats.rescans; }
	// Process-wide: regular expressions compiled for a `pattern` attribute, and DOM nodes visited looking for the members of a radio group.
	static uint64_t get_pattern_parse_count();
	static uint64_t get_radio_visit_count();
	bool popup_open() const { return popup_node != INVALID_NODE; }
	// The open picker has a highlighted option to scroll into view, which needs the layout it has now.
	bool popup_needs_placing() const { return popup_node != INVALID_NODE && popup_scroll_pending; }
	NodeId popup_owner() const { return popup_node; }
	// Whether p_node (a node the pointer or a click hit) belongs to the open picker or its select.
	bool popup_owns(const Dom &p_dom, NodeId p_node) const;
	void close_popup(HtmlView &p_view);
	// After layout: puts the picker beside its select inside the view (flipped and clamped) and scrolls the highlighted option
	// into view. True when that changed a style, so the caller must restyle and lay out again.
	bool place_popup(HtmlView &p_view);
	static void set_picker_open(Dom &p_dom, NodeId p_part, bool p_open); // :open and the top layer
	// After layout: the width Blink gives a select is its widest option rounded up to a whole pixel; sets that on the sizer
	// part of each select. True when a style changed.
	bool fit_parts(HtmlView &p_view);
	// After layout: the resizer part of each textarea (made when `resize` allows it, put in the corner of the box).
	bool place_resizers(HtmlView &p_view);
	// The pointer moved over p_node: the option under it becomes the highlighted one.
	void popup_hover(HtmlView &p_view, NodeId p_node);
	// ui_up, ui_down, ui_accept, ui_cancel (gamepad, keyboard actions) while the picker is open. True when it was consumed.
	bool popup_nav(HtmlView &p_view, const Ref<InputEvent> &p_event);
	// The files a file input holds, for the script (the paths) and tests.
	Vector<String> get_files(NodeId p_node) const;
	// The value of a colour input as the page reads it: the attribute made valid for its `alpha` and `colorspace` (view/form_pickers.cpp).
	static String color_value(const Dom &p_dom, NodeId p_node);
	// The file dialog answered (a callback of the display server).
	// Files dropped with the pointer over p_node: they go to the file input there, and true says one took them.
	bool drop_files(HtmlView &p_view, NodeId p_node, const Vector<String> &p_paths);
	void files_chosen(ObjectID p_view, NodeId p_node, uint32_t p_generation, const Vector<String> &p_paths);
	void set_files(HtmlView &p_view, NodeId p_node, const Vector<String> &p_paths, bool p_fire);

	// Selection API for text fields (selectionStart / selectionEnd / select()).
	void set_selection(HtmlView &p_view, NodeId p_node, int p_start, int p_end);
	Vector2i get_selection(HtmlView &p_view, NodeId p_node);
	String get_selected_text(HtmlView &p_view, NodeId p_node);
	int get_caret(HtmlView &p_view, NodeId p_node);

	// What an assistive technology reads of a text field as it was last laid out (view/html_view_accessibility.cpp): the string the lines
	// were shaped from, each line's range, shaped text and place, and the caret and the other end of the selection as indices into that
	// string. A field that shows its placeholder has an empty text and the caret at 0. Index i of a line's shaped text is index i of `shown`.
	struct TextAccess {
		struct Line {
			int32_t start = 0;
			int32_t end = 0; // without the line break that ends a hard line
			Point2 origin; // top left of the line in view space
			float width = 0.0f;
		};
		String shown;
		RID full; // the paragraph the lines are cut from
		Vector<Line> lines;
		float line_height = 0.0f;
		int32_t caret = -1;
		int32_t anchor = -1;
		bool multiline = false;
		uint64_t signature = 0; // changes when the text, the lines or their places do
	};
	bool get_text_access(const Dom &p_dom, NodeId p_node, TextAccess &r_access) const;

	// ---- Hooks called by HtmlView ----
	void clear();
	// After layout, before the display list: shapes every text control, caret, selection and scroll. p_layout_fresh is
	// true when the box tree was rebuilt since the last call.
	// p_style_stamp is StyleEngine::get_computed_stamp(); p_force says the whole display is made again (a new raster scale, a theme).
	void prepare(const Dom &p_dom, const StyleResult &p_styles, LayoutTree &p_tree, NodeId p_focused, bool p_layout_fresh, uint32_t p_style_stamp = 0, bool p_force = true);
	// A control's value or attribute was written without the DOM saying so (a typed value): prepare() works its text out again.
	void note_changed(NodeId p_node) { states.mark(p_node); }
	// Ops for the content of a replaced form-control box. Returns false when p_box is not one of ours.
	// p_find: the find in page matches (a text field's matches are painted behind its text, as a text node's are).
	bool paint_control(const Dom &p_dom, const LayoutTree &p_tree, BoxId p_box, Vector<PaintOp> &r_ops, const FindHighlights *p_find = nullptr) const;
	// The text find in page looks in for a control: what a text field or a textarea shows, its value or, while that is empty, its
	// placeholder (Chrome finds it); the bullets of a password are not text. False for any other element.
	bool find_text(const Dom &p_dom, NodeId p_node, String &r_text) const;
	// Caret blink. Marks the focused field for repaint when the caret toggles.
	// (the caret blink of a focused field is the view's to ask: a focused view ticks)
	bool needs_tick() const { return spin_node != INVALID_NODE || bubble_node != INVALID_NODE; }
	void tick(HtmlView &p_view, double p_delta);
	// The caret blinks while a text field has focus. Off, it stays visible (tests and golden screenshots: HtmlUITester).
	void set_caret_blink_enabled(bool p_enabled) { caret_blink_enabled = p_enabled; }
	bool is_caret_blink_enabled() const { return caret_blink_enabled; }
	// A key press on the focused element. True when it was consumed.
	bool key_down(HtmlView &p_view, NodeId p_node, const Ref<InputEventKey> &p_event);
	// A D-pad or stick step (p_key: Key::UP, DOWN, LEFT or RIGHT) on the focused p_node. A range slider takes the directions along
	// its track and a closed drop-down select takes left and right, as their keys do; everything else (and the other directions)
	// is left to the focus, so a pad can always move on. True when it changed (or tried to change) the value.
	bool pad_step(HtmlView &p_view, NodeId p_node, Key p_key);
	// A left button press on p_node (after focus was handled). Returns true when it started an interaction.
	bool mouse_press(HtmlView &p_view, NodeId p_node, NodeId p_hit, const Ref<InputEventMouseButton> &p_event);
	void mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event);
	// The pointer is over p_node: the spin button's half under it is the one drawn darker (data-godot-half on the part).
	void hover_parts(HtmlView &p_view, NodeId p_node, const Vector2 &p_pos);
	void mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event);
	// True once when the click that ended a drag of a switch arrives (its state was set by the drag): the click then does nothing.
	bool take_switch_drag(NodeId p_node);
	// Wheel over a textarea whose text overflows. True when it scrolled.
	bool wheel(HtmlView &p_view, NodeId p_node, const Vector2 &p_delta);
	void focus_changed(HtmlView &p_view, NodeId p_old, NodeId p_new);
	// MainLoop::NOTIFICATION_OS_IME_UPDATE: the display server's pre-edit text and clause for the focused field.
	void ime_update(HtmlView &p_view);
	// Puts the pre-edit text of p_node into its value, as an IME commit does (a field that loses focus mid-composition).
	void ime_commit(HtmlView &p_view, NodeId p_node);
	// What the field of p_node is composing and the underline rectangles drawn for it (view space), for tests.
	String preedit_text(NodeId p_node) const;
	Vector<Rect2> preedit_underlines(NodeId p_node) const;
	// The text a virtual keyboard's input element holds, for the focused field (Viewport::push_text_input).
	void keyboard_text(HtmlView &p_view, const String &p_text, bool p_emit);
	// <label> activation (the click default action). p_clicked is the node the click landed on.
	void activate_label(HtmlView &p_view, NodeId p_label, NodeId p_clicked);

	~FormControls();
};

} // namespace HtmlUI
