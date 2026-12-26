/**************************************************************************/
/*  html_view_touch_selection.h                                           */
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
#include "../layout/layout_tree.h"
#include "../paint/display_list_builder.h"

#include "core/input/input_event.h"
#include "core/math/rect2.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/style_box_flat.h"

class HtmlView;

// Selecting page text by touch (HtmlView.touch_text_selection, off by default). A long press on text selects the word under the
// finger; two handles at its ends drag the selection (by character inside the first word, then word by word, as Android does), the
// view scrolls near the edges of the container under the finger, and a small bar near the selection copies it or selects all.
//
// The selection is a pair of positions in the page's text: a text node and an offset into the processed text of its box (the text the
// layout shaped, white space collapsed), the same unit find in page uses and `html_ui_text_range_rects()` turns into rectangles. The
// texts are walked in document order each time one is needed (a press, a drag step, a frame that draws): the page changes under a
// selection freely, so nothing but the two positions is kept. Text in a field, a button, a link's target and `user-select: none`
// is not page text here; fields have their own selection (view/form_controls.cpp). Highlighted text is painted by the display list
// builder like a find match (`DisplayListContext::selection`), the handles and the bar are drawn by this class on a canvas item over the
// page. See DESIGN.md "Selecting page text by touch".
//
// The mouse selects the same way when HtmlView.mouse_text_selection is on (off by default, task 638): a drag from text, a double click
// for a word, a triple click for the block, Shift+click to extend, Ctrl+C to copy, and `user-select: all` for an element at one click.
// The model, the hit test, the highlight and the copy are this class's; the handles and the bar are for fingers and are not drawn.
//
// HtmlView owns one TouchSelection and calls it from _touch_event() (a touch that lands on a handle or the bar never reaches the page),
// gui_input() (Godot's mouse events made of such a touch), Pointers::_long_press() and its own frame.

namespace HtmlUI {

class TouchSelection {
	friend class ::HtmlView;

public:
	// A place in the page's text: the n-th text run and an offset into its text. -1: none.
	struct Pos {
		int run = -1;
		int32_t offset = 0;
		bool valid() const { return run >= 0; }
		bool operator==(const Pos &p_other) const { return run == p_other.run && offset == p_other.offset; }
		bool operator<(const Pos &p_other) const { return run < p_other.run || (run == p_other.run && offset < p_other.offset); }
	};
	struct Run {
		NodeId node = INVALID_NODE; // the text node
		BoxId box = INVALID_BOX; // its BOX_TEXT
		NodeId block = INVALID_NODE; // the block container it is in: texts of two blocks are copied on two lines
		int32_t length = 0; // of the box's text
		bool space_before = false; // white space the layout dropped (at a line's end) lay between it and the run before, in the same block
	};
	// A position that survives the page changing: the text node, as it was, and the offset.
	struct Endpoint {
		NodeId node = INVALID_NODE;
		uint32_t generation = 0;
		int32_t offset = 0;
		bool operator==(const Endpoint &p_other) const { return node == p_other.node && generation == p_other.generation && offset == p_other.offset; }
	};
	enum Drag {
		DRAG_NONE,
		DRAG_HANDLE, // a finger that went down on a handle
		DRAG_CONTINUE, // the finger of the long press that made the selection, still down: moving it extends the selection
		DRAG_MOUSE_PENDING, // the left button went down on text and has not moved far enough to select (a click selects nothing)
		DRAG_MOUSE, // the left button is down and moving it extends the selection
	};
	// How far a mouse drag moves the end that follows it: a character, a word (after a double click), a block (after a triple click).
	enum Granularity {
		BY_CHAR,
		BY_WORD,
		BY_BLOCK,
	};
	static constexpr float MOUSE_DRAG_SLOP = 3.0f; // px the button has to move before a press on text becomes a selection
	static constexpr double MULTI_CLICK_TIME = 0.5; // s between presses that count as a double or a triple click
	static constexpr float MULTI_CLICK_DISTANCE = 4.0f;
	static constexpr float HANDLE_RADIUS = 11.0f;
	static constexpr float TOUCH_TARGET = 48.0f; // the square around a handle that takes the finger (44 px at the least)
	static constexpr float BAR_HEIGHT = 44.0f;

private:
	struct Runs {
		LocalVector<Run> runs;
		HashMap<NodeId, int> index;
	};

	bool active = false;
	Endpoint anchor; // the end that stays put while a handle drags
	Endpoint focus; // the end that moves
	bool has_word = false; // the selection began as a word: the one the first extension is by character inside of
	Endpoint word_lo, word_hi;
	Drag drag = DRAG_NONE;
	int drag_touch = -1;
	Vector2 grab_offset; // where the finger is from the line it drags (the handle hangs under the line)
	Vector2 finger; // the finger of the drag, view coordinates, for the auto-scroll
	bool drag_moved = false;
	// A press that is not on a handle or the bar: if it lifts as a tap, the selection goes.
	int pending_clear = -1;
	Vector2 pending_pos;
	double pending_time = 0.0;
	int bar_touch = -1;
	int bar_press = 0; // 1 Copy, 2 Select all
	bool mouse_swallow = false; // Godot's mouse events of a touch the selection took

	// The mouse's selection (task 638).
	bool by_mouse = false; // the selection was made with the mouse: no handles and no bar
	Granularity granularity = BY_CHAR;
	Endpoint press_endpoint; // where the button went down (the selection begins there once the pointer moves)
	Vector2 press_pos;
	double click_time = -1.0; // the last press, for counting a double and a triple click
	Vector2 click_pos;
	int click_count = 0;

	// Where things are, in the view's coordinates (compute_geometry()).
	bool geometry_valid = false;
	Vector2 handle_point[2]; // the end of the line each handle hangs under: [0] the start, [1] the end
	Vector2 handle_center[2];
	bool handle_shown[2] = { false, false };
	Rect2 bar_rect, copy_rect, all_rect;
	bool bar_shown = false;
	Rect2 first_rect, last_rect;

	// What is drawn.
	RID overlay;
	bool draw_dirty = true;
	String drawn_key;
	FindHighlights highlights;
	Ref<StyleBoxFlat> bar_style;

	Runs cache; // the texts of the page as of cache_key
	bool cache_valid = false;
	uint64_t cache_content = 0;
	uint32_t cache_layouts = 0;
	uint32_t cache_stamp = 0;
	const Runs &_runs(HtmlView &p_view);
	void _geometry(HtmlView &p_view);
	static bool _run_offset(HtmlView &p_view, NodeId p_text, Vector2 &r_offset);
	bool _resolve(HtmlView &p_view, const Runs &p_runs, const Endpoint &p_end, Pos &r_pos) const;
	Endpoint _endpoint(HtmlView &p_view, const Runs &p_runs, const Pos &p_pos) const;
	bool _hit(HtmlView &p_view, const Runs &p_runs, const Vector2 &p_point, bool p_nearest, Pos &r_pos) const;
	bool _word_at(HtmlView &p_view, const Runs &p_runs, const Pos &p_pos, Pos &r_lo, Pos &r_hi) const;
	void _selection_rects(HtmlView &p_view, const Runs &p_runs, const Pos &p_a, const Pos &p_b, Vector<Rect2> &r_rects) const;
	bool _ordered(HtmlView &p_view, const Runs &p_runs, Pos &r_a, Pos &r_b) const;
	String _text(HtmlView &p_view, const Runs &p_runs, const Pos &p_a, const Pos &p_b) const;
	void _changed(HtmlView &p_view);
	void _drag_to(HtmlView &p_view, const Vector2 &p_finger);
	void _apply_target(HtmlView &p_view, const Runs &p_runs, const Pos &p_target);
	int _handle_at(HtmlView &p_view, const Vector2 &p_pos);
	void _perform_bar(HtmlView &p_view, int p_button);
	void _draw(HtmlView &p_view);
	void _autoscroll(HtmlView &p_view, double p_delta);
	bool _tap_to_clear_ok(HtmlView &p_view, const Vector2 &p_pos, double p_time) const;
	bool _block_at(const Runs &p_runs, const Pos &p_pos, Pos &r_lo, Pos &r_hi) const;
	bool _all_extent(HtmlView &p_view, const Runs &p_runs, const Pos &p_pos, Pos &r_lo, Pos &r_hi) const;
	void _range_at(HtmlView &p_view, const Runs &p_runs, const Pos &p_pos, Granularity p_by, Pos &r_lo, Pos &r_hi) const;
	void _apply_mouse_target(HtmlView &p_view, const Runs &p_runs, const Pos &p_target);

public:
	bool is_active() const { return active; }
	// A long press at p_pos (touch p_touch_index went down there): selects the word under it. False when there is no selectable text
	// under it (the long press goes on as it does with the option off).
	bool begin_from_long_press(HtmlView &p_view, const Vector2 &p_pos, int p_touch_index);
	// A touch event. True when the selection took it (a handle, the bar, a finger that extends the selection): the page and the scroll never see it.
	bool touch_input(HtmlView &p_view, const Ref<InputEvent> &p_event);
	// The mouse events Godot makes of a touch the selection took are swallowed.
	bool swallows_mouse(HtmlView &p_view, const Ref<InputEvent> &p_event);
	// The left button went down at the event's position and the page did not cancel it. True when it began or extended a selection (or is
	// going to when the pointer moves); false when it was not on selectable text (a selection there was, is cleared unless Shift is held).
	bool mouse_press(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event);
	void mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event);
	void mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event);
	// Ctrl+C (Cmd+C) with text selected copies it. True when it did.
	bool copy_key(HtmlView &p_view, const Ref<InputEventKey> &p_event);
	void mouse_option_off(HtmlView &p_view); // HtmlView.mouse_text_selection was turned off
	bool needs_tick() const { return active || draw_dirty; }
	void tick(HtmlView &p_view, double p_delta);
	void clear(HtmlView &p_view);
	void select_all(HtmlView &p_view);
	String get_text(HtmlView &p_view);
	void copy(HtmlView &p_view);
	// The highlight for the display list builder (null: nothing selected). Built when asked.
	const FindHighlights *get_highlights(HtmlView &p_view);
	void exit_tree(HtmlView &p_view);
	void free_overlay();

	// Where the handles and the bar are now (for tests and for hand checks): view coordinates.
	Vector2 get_handle_center(HtmlView &p_view, bool p_end);
	bool is_handle_shown(HtmlView &p_view, bool p_end);
	Rect2 get_bar_rect(HtmlView &p_view);
	Rect2 get_copy_rect(HtmlView &p_view);
	Rect2 get_select_all_rect(HtmlView &p_view);
	bool is_bar_shown(HtmlView &p_view);
	Drag get_drag() const { return drag; }
};

} // namespace HtmlUI
