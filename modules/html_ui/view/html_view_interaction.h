/**************************************************************************/
/*  html_view_interaction.h                                               */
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
#include "../paint/canvas_painter.h"
#include "../paint/display_list.h"
#include "html_data_transfer.h"
#include "html_event.h"

#include "core/input/input_event.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "scene/gui/control.h"

class HtmlView;
class Viewport;

// HtmlView, part three: drag and drop, pointer events with pointer capture, touch-action and gestures. HtmlView owns one
// DragDrop and one Pointers and calls them from its input handlers (view/html_view_input.cpp) at a few hook points; the
// work is in view/html_view_drag.cpp, view/html_view_pointer.cpp and view/html_view_gestures.cpp. Both classes are friends
// of HtmlView. See modules/html_ui/DESIGN.md "Drag and drop, pointers and gestures".

namespace HtmlUI {

// A project setting as a float, or the default when it is not registered.
float interaction_setting(const char *p_name, float p_default);
// The same for an integer or a flag (an enum setting, a bool): 0 when it is not registered.
int interaction_setting_int(const char *p_name, int p_default = 0);
// Tests: how many times a project setting was actually read from ProjectSettings by interaction_setting() and interaction_setting_int().
uint64_t interaction_setting_reads_for_test();

// A node and the generation it had when it was remembered.
struct DomRef {
	NodeId id = INVALID_NODE;
	uint32_t generation = 0;
};

// A second copy of a drag's ghost, drawn into a viewport of its own (the one on a world-space quad, HtmlView3D's drag routing).
struct GhostCopy {
	ObjectID control;
	CanvasPainter painter;
	RID holder;
	Size2 size; // page pixels
	Vector2 offset; // where the pointer holds it, from its top left, page pixels
	void free();
	~GhostCopy() { free(); }
};

// Drag and drop (HTML Standard section 6.11): the processing model for a pointer, a touch, a keyboard or gamepad, with the
// page's own drop targets and a hand-off to Godot's drag and drop where the pointer leaves the view.
class DragDrop {
public:
	enum Phase : uint8_t {
		PHASE_IDLE,
		PHASE_PENDING, // a button or finger went down on a draggable element; no drag until it moves or is held
		PHASE_ACTIVE,
	};
	enum Kind : uint8_t {
		KIND_MOUSE,
		KIND_TOUCH,
		KIND_KEYBOARD, // pick up, move between targets, put down: keyboard and gamepad, or a script
	};

private:
	Phase phase = PHASE_IDLE;
	Kind kind = KIND_MOUSE;
	bool foreign = false; // the drag came from a Control: this view is only a target
	bool native = false; // handed over to the Viewport's drag and drop (the pointer left the view)
	bool dropped_here = false; // native: the drop landed on this view, the Viewport's DRAG_END finishes the drag
	bool finishing = false;
	ObjectID ctrl_target; // keyboard or gamepad: the Control the drag is over (native: the Viewport's drag is the one in progress)
	bool fresh = false; // begun this frame: the next tick repeats nothing
	bool accepting = false; // the last dragover was cancelled and its drop effect is allowed
	bool only_over = false; // Chrome: the last update changed the target (dragenter, dragleave): the next one is a bare dragover, no drag
	DomRef source;
	DomRef over; // the element the pointer is over: dragenter and dragleave follow it
	DomRef accepted; // the element a listener cancelled dragover on (:-godot-drop-target)
	Vector2 press_pos; // pending: where it went down
	Vector2 pos; // the last pointer position, view space
	Vector2 canvas_pos; // the same in the canvas of the view's viewport (the ghost follows this)
	int touch_index = -1;
	bool needs_hold = false; // pending touch: waits for a long press (touch-action is not none)
	bool shift = false, ctrl = false, alt = false, meta = false;
	int buttons = 0;
	double since_over = 0.0;
	Ref<HtmlDataTransfer> transfer;
	Variant foreign_data; // what the Control dragged, to tell the same drag from another

	// The ghost: a top-level Control in the view's viewport that replays the source's part of the display list.
	ObjectID ghost_id;
	// The snapshot the ghost replays and the painter that draws it (a painter and a display list are over a kilobyte): made when a drag begins,
	// let go of when it ends, so a view that never drags carries a pointer.
	struct GhostImage {
		CanvasPainter painter;
		DisplayList list;
	};
	GhostImage *ghost_image = nullptr;
	GhostImage &_ghost_image() {
		if (!ghost_image) {
			ghost_image = memnew(GhostImage);
		}
		return *ghost_image;
	}
	RID ghost_holder;
	Vector2 ghost_offset;
	Size2 ghost_size;
	Vector2 ghost_origin; // the snapshot's top left in page space (the display list is in page space)
	int ghost_ops = 0;

	// How the picture moves, when the view or the drag asks for more than sitting under the pointer.
	Vector2 ghost_at; // where the hand holds it now, in the canvas: behind canvas_pos with weight, towards the slot with pull
	float ghost_tilt = 0.0f;
	bool has_land_at = false; // the middle of the slot that took it, read before the drop handler changes the page
	Vector2 land_at;
	struct Glide {
		GhostCopy *picture = nullptr;
		DomRef source; // refused: it goes back to where this is now
		bool back = false;
		Vector2 from; // the picture's middle, in the canvas
		Vector2 to;
		float tilt = 0.0f;
		double elapsed = 0.0;
		double duration = 0.0;
	};
	LocalVector<Glide> glides;
	float _feel(const HtmlView &p_view, float p_of_drag, float p_of_view) const;
	Vector2 _slot_middle(HtmlView &p_view, NodeId p_node) const;
	void _note_landing(HtmlView &p_view);
	void _swing_ghost(HtmlView &p_view, double p_delta);
	void _start_glide(HtmlView &p_view);
	void _step_glides(HtmlView &p_view, double p_delta);
	void _end_glide(HtmlView &p_view, uint32_t p_index);

	// A drag that HtmlView3D carries from one panel to another panel or to a Control (task 252).
	int external_result = -1; // how the drag ended, when the Viewport cannot say: 1 accepted somewhere, 0 refused, -1 the Viewport decides
	bool routed = false; // a foreign session a router drives: where the pointer is does not end it, the router does

	bool _start_pending(HtmlView &p_view, NodeId p_node, Kind p_kind, const Vector2 &p_pos, int p_touch_index, bool p_needs_hold);
	bool _begin(HtmlView &p_view, NodeId p_source, Kind p_kind, const Vector2 &p_pos);
	void _step(HtmlView &p_view, const Vector2 &p_pos);
	void _set_target(HtmlView &p_view, NodeId p_hit, const Vector2 &p_pos);
	void _dragover(HtmlView &p_view, const Vector2 &p_pos);
	void _set_accepted(HtmlView &p_view, NodeId p_node, bool p_accepting);
	void _finish(HtmlView &p_view, bool p_commit, const Vector2 &p_pos);
	void _reset(HtmlView &p_view);
	void _to_native(HtmlView &p_view);
	bool _autoscroll(HtmlView &p_view, double p_delta);
	Ref<HtmlEvent> _fire(HtmlView &p_view, const char *p_type, NodeId p_target, NodeId p_related, bool p_cancelable, const Vector2 &p_pos);
	NodeId _hit(HtmlView &p_view, const Vector2 &p_pos) const;
	void _build_ghost(HtmlView &p_view, NodeId p_source, const Vector2 &p_grab);
	void _free_ghost(HtmlView &p_view);
	void _move_ghost(HtmlView &p_view);
	void _read_modifiers(const Ref<InputEvent> &p_event);
	bool _kbd_navigate(HtmlView &p_view, int p_direction);
	int pad_repeat_dir = -1; // a pad's D-pad or stick held in a direction while a keyboard or gamepad drag is carried: it repeats
	double pad_repeat_wait = 0.0;
	void _pad_repeat(HtmlView &p_view, double p_delta);
	static bool _kbd_score(const Rect2 &p_cur, const Rect2 &p_c, float &r_score);
	static Rect2 _control_rect(HtmlView &p_view, Control *p_control);
	void _collect_controls(HtmlView &p_view, ::Node *p_node, LocalVector<Control *> &r_out, int &r_budget);
	void _leave_control();
	void _kbd_enter_control(HtmlView &p_view, Control *p_control, const Vector2 &p_center);
	Vector2 last_pushed; // the viewport position of the last mouse motion a touch drag made for the Viewport
	void _push_mouse(HtmlView &p_view, const Vector2 &p_pos, int p_what);
	static bool _emulating_mouse();

public:
	static NodeId draggable_for(HtmlView &p_view, NodeId p_node); // the draggable element at or above p_node, or none
	static NodeId pickable_for(HtmlView &p_view, NodeId p_node); // what pick_up() carries for p_node: draggable_for(), else the first draggable inside it
	static bool is_pick_up_input(const Ref<InputEvent> &p_event); // the key or button that picks the focused element up (ui_html_pick_up, else accept)
	int get_glide_count() const { return glides.size(); }
	bool is_active() const { return phase == PHASE_ACTIVE; }
	bool is_pending() const { return phase == PHASE_PENDING; }
	bool is_native() const { return native; }
	bool is_foreign() const { return foreign; }
	bool is_accepting() const { return accepting; }
	Kind get_kind() const { return kind; }
	int get_touch_index() const { return touch_index; }
	NodeId get_source() const { return source.id; }
	NodeId get_over() const { return over.id; }
	NodeId get_accepted() const { return accepted.id; }
	ObjectID get_control_target() const { return ctrl_target; } // keyboard and gamepad: the Control the drag is over
	Ref<HtmlDataTransfer> get_transfer() const { return transfer; }
	int get_ghost_op_count() const { return ghost_ops; } // tests
	const DisplayList &get_ghost_list() const { // tests
		static const DisplayList none;
		return ghost_image ? ghost_image->list : none;
	}
	bool has_ghost() const { return ghost_id.is_valid(); }
	Control *get_ghost(HtmlView &p_view) const;
	Control::CursorShape cursor() const { return accepting ? Control::CURSOR_CAN_DROP : Control::CURSOR_FORBIDDEN; }

	// Hooks from the mouse handlers. The motion and release hooks return true when the drag took the event.
	void mouse_press(HtmlView &p_view, NodeId p_node, const Ref<InputEventMouseButton> &p_event);
	bool mouse_motion(HtmlView &p_view, const Ref<InputEventMouseMotion> &p_event);
	bool mouse_release(HtmlView &p_view, const Ref<InputEventMouseButton> &p_event);
	// Hooks from the touch code (Pointers).
	void touch_down(HtmlView &p_view, NodeId p_node, int p_index, const Vector2 &p_pos, uint8_t p_touch_action);
	bool touch_move(HtmlView &p_view, int p_index, const Vector2 &p_pos); // true: the drag owns this touch (no scrolling)
	bool touch_up(HtmlView &p_view, int p_index, const Vector2 &p_pos, bool p_cancelled);
	bool touch_hold(HtmlView &p_view, int p_index); // a long press: pick the pending element up
	// Keyboard and gamepad: pick up the focused draggable, move between accepting targets, put down or cancel.
	bool nav_input(HtmlView &p_view, const Ref<InputEvent> &p_event);
	bool pick_up(HtmlView &p_view, NodeId p_node);
	bool put_down(HtmlView &p_view);
	void cancel(HtmlView &p_view);

	bool needs_tick() const { return phase != PHASE_IDLE || !glides.is_empty(); }
	void tick(HtmlView &p_view, double p_delta);
	void notification(HtmlView &p_view, int p_what);
	void mouse_exit(HtmlView &p_view);
	void node_removed(HtmlView &p_view, NodeId p_node);
	void clear(HtmlView &p_view); // the view is being torn down or reloaded: drop everything without events

	// Routing through HtmlView3D panels (view/html_view_3d_drag.cpp). The source side: a mouse (or ray) drag of this page, which a
	// router takes over once the ray leaves the page; the target side: another panel's page asked as a foreign drag target.
	bool is_pointer_drag() const { return phase == PHASE_ACTIVE && !foreign && kind == KIND_MOUSE; }
	bool hand_over(HtmlView &p_view); // as the pointer leaving the view does: dragleave, then the Viewport carries it. True once native.
	void set_external_result(int p_result) { external_result = p_result; }
	static Rect2 capture_element(HtmlView &p_view, NodeId p_node, bool p_drag_image, DisplayList &r_list);
	GhostCopy *make_ghost_copy(HtmlView &p_view, Viewport *p_into) const; // null without a ghost; free it with memdelete
	void set_ghost_visible(HtmlView &p_view, bool p_visible);
	bool route_over(HtmlView &p_view, const Point2 &p_point, const Variant &p_data); // can_drop for a router: dragenter, dragover; true when it accepts
	void route_leave(HtmlView &p_view); // dragleave, and the foreign session is over
	bool is_routed() const { return routed; }
	bool route_drop(HtmlView &p_view, const Point2 &p_point); // drop at the last route_over position; true when the page took it

	// A drag from a Control (or from this view, handed over) is above the page: Godot's drag and drop calls these.
	bool can_drop(HtmlView &p_view, const Point2 &p_point, const Variant &p_data);
	void drop(HtmlView &p_view, const Point2 &p_point, const Variant &p_data);

	~DragDrop();
};

// Pointer events, pointer capture, touch-action and the gestures. One pointer is the mouse (id 1), a touch is 2 + its index.
class Pointers {
public:
	struct Touch {
		int index = 0;
		Vector2 start, pos;
		double start_time = 0.0;
		DomRef down; // the element under the finger when it went down
		DomRef target; // where pointer events go (the capture element)
		uint8_t touch_action = 15; // ComputedStyle::TouchActionBits, auto
		bool moved = false; // beyond the slop: not a tap, not a hold
		bool cancelled = false; // the view took the touch for scrolling: pointercancel was sent
		bool long_press_done = false;
		bool ignored = false; // put down while another touch was dragging: it takes no part in anything
		bool primary = false;
		bool mouse_emulated = false; // Godot made mouse events of this touch (the setting as it went down: a tap can change it)
		Vector2 scroll_pending; // movement not yet used for scrolling (below the slop)
		bool scroll_started = false;
	};

private:
	// Capture.
	HashMap<int, DomRef> captured;
	HashMap<int, DomRef> requested; // set_pointer_capture() called, not yet announced
	HashSet<int> active; // pointers with a button or a finger down

	// Touches and the gestures they make.
	LocalVector<Touch> touches;
	double clock = 0.0;
	bool test_clock = false;

	bool pinch_started = false; // -godot-gesturestart was sent
	bool pinch_suppressed = false; // the page cancelled gesturestart
	bool pinch_moving = false; // the scale passed its threshold
	bool rotate_moving = false;
	DomRef gesture_target;
	float pinch_d0 = 0.0f;
	float pinch_a_prev = 0.0f;
	float pinch_scale = 1.0f; // since the gesture began
	float pinch_reported = 1.0f;
	float rotate_total = 0.0f;
	float rotate_reported = 0.0f;
	Vector2 pinch_center;
	bool tap_valid = false;
	Vector2 tap_pos;
	double tap_time = 0.0;

	// Trackpad gestures.
	double magnify_last = -1.0;
	bool magnify_started = false;
	bool magnify_moving = false;
	bool magnify_suppressed = false;
	float magnify_scale = 1.0f;
	float magnify_reported = 1.0f;
	Vector2 magnify_pos;

	Touch *_find(int p_index);
	Ref<HtmlEvent> _make(HtmlView &p_view, const char *p_type, NodeId p_target, int p_id, const char *p_pointer_type, const Vector2 &p_pos, float p_pressure, bool p_primary, bool p_bubbles, bool p_cancelable);
	void _fire_pointer(HtmlView &p_view, const char *p_type, NodeId p_target, int p_id, const Touch *p_touch, bool p_cancelable);
	void _announce_capture(HtmlView &p_view, int p_id);
	void _release_now(HtmlView &p_view, int p_id);
	uint8_t _effective_touch_action(HtmlView &p_view, NodeId p_node) const;
	NodeId _element_at(HtmlView &p_view, const Vector2 &p_pos) const;
	void _end_pinch(HtmlView &p_view);
	void _update_pinch(HtmlView &p_view);
	void _long_press(HtmlView &p_view, Touch &p_touch);
	void _touch_released_gestures(HtmlView &p_view, const Touch &p_touch, const Vector2 &p_pos);
	void _tap_as_mouse(HtmlView &p_view, const Touch &p_touch);
	Ref<HtmlEvent> _fire_gesture(HtmlView &p_view, const char *p_type, NodeId p_target, const Vector2 &p_pos, int p_touch_count, bool p_cancelable = true);

public:
	// Pointer 1 is the mouse. A mouse event that Godot made from a touch (device ID of the emulation) is not a mouse pointer:
	// the touch itself fires the pointer events.
	static bool is_emulated(const Ref<InputEventMouse> &p_event);
	void fill_mouse(const Ref<HtmlEvent> &p_event, const Ref<InputEventMouse> &p_mouse) const;

	void set_capture(HtmlView &p_view, NodeId p_node, int p_pointer_id);
	void release_capture(HtmlView &p_view, NodeId p_node, int p_pointer_id);
	bool has_capture(HtmlView &p_view, NodeId p_node, int p_pointer_id) const;
	// The element pointer events of this pointer go to: the capture element when there is one, else p_hit.
	NodeId retarget(HtmlView &p_view, int p_pointer_id, NodeId p_hit);
	void mouse_pressed(); // the mouse is a pointer with a button down: it may capture
	void mouse_down(HtmlView &p_view); // after the pointerdown listeners ran: announce a capture they asked for
	void mouse_up(HtmlView &p_view, bool p_last_button);

	// Touch: fires pointer events and gestures. Returns the touch-action bits that apply to this touch for scrolling (0 when the
	// page or a drag has it): TOUCH_PAN_X and TOUCH_PAN_Y of ComputedStyle.
	uint8_t touch_event(HtmlView &p_view, const Ref<InputEvent> &p_event);
	// The view scrolls with p_relative of a touch drag: the movement it may use now (the slop is held back, the axes
	// touch-action forbids are zeroed), which becomes zero while the touch is not scrolling.
	Vector2 scroll_movement(HtmlView &p_view, int p_index, const Vector2 &p_relative, uint8_t p_allowed);
	void scroll_started(HtmlView &p_view, int p_index);
	// A drag took the pointer: pointercancel, capture released.
	void cancel_pointer(HtmlView &p_view, int p_pointer_id);
	bool gesture_input(HtmlView &p_view, const Ref<InputEvent> &p_event);
	bool needs_tick() const { return !requested.is_empty() || !touches.is_empty() || magnify_started; }
	void tick(HtmlView &p_view, double p_delta);
	void clear();
	void node_removed(HtmlView &p_view, NodeId p_node);
	double now() const;
	void advance_test_clock(double p_delta) {
		test_clock = true;
		clock += p_delta;
	}
	int get_touch_count() const { return touches.size(); }
	bool is_pinching() const { return pinch_started; }
};

} // namespace HtmlUI
