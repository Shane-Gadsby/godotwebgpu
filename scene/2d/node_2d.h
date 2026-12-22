/**************************************************************************/
/*  node_2d.h                                                             */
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

#include "core/templates/local_vector.h"
#include "scene/gui/control.h"
#include "scene/main/canvas_item.h"

class Walk2D;

class Node2D : public CanvasItem {
	GDCLASS(Node2D, CanvasItem);
	friend class Viewport; // The pointer target slot and hit rules.

public:
	enum LayoutMode {
		LAYOUT_MODE_POSITION,
		LAYOUT_MODE_ANCHORS,
	};

private:
	mutable MTFlag xform_dirty;
	mutable Point2 position;
	mutable real_t rotation = 0.0;
	mutable Size2 scale = Vector2(1, 1);
	mutable real_t skew = 0.0;

	Transform2D transform;

	// Only for nodes without content of their own, see _get_layout_content().
	Size2 layout_box_size;
	Vector2 layout_origin;

	Rect2 _get_layout_box() const;

	// The box is the extent of the children instead (layout_fit_children): those placed by their position, not anchored.
	bool layout_fit_children = false;
	mutable bool layout_fit_dirty = true;
	mutable Rect2 layout_fit_rect;
	Rect2 layout_fit_notified_rect;
	bool layout_fit_update_queued = false;
	Rect2 _compute_layout_fit_rect() const;
	void _layout_fit_update();
	bool _is_layout_box_used() const;
	// Measured by the pixels that can be seen instead of by rectangles (layout_fit_pixel_perfect).
	bool layout_fit_pixel_perfect = false;
	mutable bool layout_fit_waiting = false; // A texture's pixels are still on their way from the GPU (web): measure again.
	int layout_fit_retries = 0;
	// Nodes that fit their children: with none of them, nobody needs to hear that a child moved.
	static SafeNumeric<uint32_t> layout_fitting_nodes;
	Rect2 _get_layout_extent() const;
	void _add_layout_visible_bounds(const Transform2D &p_xform, Rect2 &r_extent, bool &r_found, bool &r_waiting) const;
	void _layout_fit_retry();
	void _set_layout_length(Vector2::Axis p_axis, real_t p_length);

	// Anchors, as a Control has, measured in the rectangle that align_in_parent() uses.
	LayoutMode layout_mode = LAYOUT_MODE_POSITION;
	real_t layout_anchor[4] = { 0.0, 0.0, 0.0, 0.0 };
	real_t layout_offset[4] = { 0.0, 0.0, 0.0, 0.0 };
	LayoutAspect layout_aspect = LAYOUT_ASPECT_STRETCH;
	real_t layout_aspect_ratio = 0.0;
	Vector2 layout_aspect_alignment = Vector2(0.5, 0.5);
	bool layout_anchors_applying = false;
	bool layout_anchors_connected = false;
	bool layout_anchors_enabled_notify_transform = false;
	LocalVector<ObjectID> layout_anchors_watched;

	// Pointer input (hover, clicks, touches) hit-tested against the layout rectangle; see Viewport::_pointer2d_*.
	// Ignore by default, which keeps the node out of the viewport's list, so it costs nothing.
	Control::MouseFilter pointer_filter = Control::MOUSE_FILTER_IGNORE;
	Control::CursorShape pointer_cursor_shape = Control::CURSOR_ARROW;
	String pointer_tooltip_text;
	// Keyboard and gamepad focus (Viewport::pointer2d.focus_node). Prefixed: scripts often declare focus_mode or has_focus.
	Control::FocusMode input_focus_mode = Control::FOCUS_NONE;
	NodePath input_focus_neighbor[4];
	NodePath input_focus_next;
	NodePath input_focus_previous;
	Viewport *focus_viewport = nullptr;
	void _input_focus_register();
	void _input_focus_unregister();
	Viewport *pointer_viewport = nullptr;
	uint32_t pointer_target_slot = 0; // Index in Viewport::pointer2d.targets while pointer_viewport is set.
	void _pointer_register();
	void _pointer_unregister();

	bool _get_layout_anchor_target(Rect2 &r_target) const;
	Rect2 _get_layout_placed_rect() const;
	void _layout_anchors_connect();
	void _layout_anchors_disconnect();
	void _layout_anchors_apply();
	void _layout_anchors_store_offsets();
	void _layout_set_offsets_preset(Control::LayoutPreset p_preset, real_t p_margin, const Size2 &p_size);
	static void _get_layout_preset_anchors(Control::LayoutPreset p_preset, real_t r_anchors[4]);
	void _set_layout_anchors_preset_property(int p_preset);
	int _get_layout_anchors_preset_property() const;
	void _set_layout_anchor_property(Side p_side, real_t p_anchor);

	_FORCE_INLINE_ bool _is_xform_dirty() const { return is_group_processing() ? xform_dirty.mt.is_set() : xform_dirty.st; }
	void _set_xform_dirty(bool p_dirty) const;

	virtual void _update_drawn_transform() override;
	void _update_transform();

	void _update_xform_values() const;

protected:
	enum LayoutContent {
		LAYOUT_CONTENT_NONE, // The node has a box, which the user sizes.
		LAYOUT_CONTENT_SCALED, // The node's content has a size, changed through the scale.
		LAYOUT_CONTENT_FIXED, // As above, but the size is changed through the node's own properties or resources.
	};

	// The local rectangle of what the node draws or covers, for the layout properties.
	virtual LayoutContent _get_layout_content(Rect2 &r_rect) const { return LAYOUT_CONTENT_NONE; }
	// The points around what can be seen of the content, in local coordinates. False: the content's rectangle will do.
	virtual bool _get_layout_outline(Vector<Point2> &r_points, bool &r_waiting) const { return false; }
	static bool _get_texture_outline(const Ref<Texture2D> &p_texture, const Rect2 &p_source, const Rect2 &p_rect, bool p_flip_h, bool p_flip_v, Vector<Point2> &r_points, bool &r_waiting);
	static void _forget_texture_outline(const Ref<Texture2D> &p_texture); // Its pixels changed.
	// Call when what _get_layout_content() measures has changed: redraws, and lets anchored Control children and the
	// editor follow the new rectangle.
	void _layout_content_changed();

	// What pointer_has_point() tests when no script overrides _pointer_has_point(): the layout rectangle.
	virtual bool _pointer_has_point_default(const Point2 &p_point) const;
	// True when every point _pointer_has_point_default() accepts lies inside get_layout_rect(), so the viewport's spatial
	// index may skip the node when the pointer is outside it. A C++ subclass with a hit shape that reaches outside its
	// rectangle overrides this to return false.
	virtual bool _pointer_hits_within_layout_rect() const;
	virtual void _pointer_bounds_changed() override;
	// For engine subclasses, called after the signal and the script's _pointer_input().
	virtual void pointer_input(const Ref<InputEvent> &p_event) {}

	GDVIRTUAL1(_pointer_input, RequiredParam<InputEvent>)
	GDVIRTUAL1RC(bool, _pointer_has_point, Vector2)
	GDVIRTUAL1RC(String, _get_pointer_tooltip, Vector2)
	GDVIRTUAL1R(Variant, _get_drag_data, Vector2)
	GDVIRTUAL2RC(bool, _can_drop_data, Vector2, Variant)
	GDVIRTUAL2(_drop_data, Vector2, Variant)
	GDVIRTUAL1(_focused_input, RequiredParam<InputEvent>)

	void _notification(int p_notification);
	void _validate_property(PropertyInfo &p_property) const;
	bool _property_can_revert(const StringName &p_name) const;
	bool _property_get_revert(const StringName &p_name, Variant &r_property) const;
	static void _bind_methods();

public:
	static constexpr AncestralClass static_ancestral_class = AncestralClass::NODE_2D;

#ifdef DEBUG_ENABLED
	virtual Dictionary _edit_get_state() const override;
	virtual void _edit_set_state(const Dictionary &p_state) override;

	virtual void _edit_set_position(const Point2 &p_position) override;
	virtual Point2 _edit_get_position() const override;

	virtual void _edit_set_scale(const Size2 &p_scale) override;
	virtual Size2 _edit_get_scale() const override;

	virtual void _edit_set_rotation(real_t p_rotation) override;
	virtual real_t _edit_get_rotation() const override;
	virtual bool _edit_use_rotation() const override;

	virtual void _edit_set_rect(const Rect2 &p_edit_rect) override;
	virtual Rect2 _edit_get_rect() const override;
	virtual bool _edit_use_rect() const override;
#endif // DEBUG_ENABLED

	virtual void reparent(RequiredParam<Node> p_parent, bool p_keep_global_transform = true) override;

	void set_position(const Point2 &p_pos);
	void set_rotation(real_t p_radians);
	void set_rotation_degrees(real_t p_degrees);
	void set_skew(real_t p_radians);
	void set_scale(const Size2 &p_scale);

	void rotate(real_t p_radians);
	void move_x(real_t p_delta, bool p_scaled = false);
	void move_y(real_t p_delta, bool p_scaled = false);
	void translate(const Vector2 &p_amount);
	void global_translate(const Vector2 &p_amount);
	void apply_scale(const Size2 &p_amount);

	Point2 get_position() const;
	real_t get_rotation() const;
	real_t get_rotation_degrees() const;
	real_t get_skew() const;
	Size2 get_scale() const;

	Point2 get_global_position() const;
	real_t get_global_rotation() const;
	real_t get_global_rotation_degrees() const;
	real_t get_global_skew() const;
	Size2 get_global_scale() const;

	Ref<Walk2D> walk_to(const Variant &p_target, const Dictionary &p_options = Dictionary());
	Ref<Walk2D> get_walk() const; // null while it stands

	void set_transform(const Transform2D &p_transform);
	void set_global_transform(const Transform2D &p_transform);
	void set_global_position(const Point2 &p_pos);
	void set_global_rotation(const real_t p_radians);
	void set_global_rotation_degrees(const real_t p_degrees);
	void set_global_skew(const real_t p_radians);
	void set_global_scale(const Size2 &p_scale);

	void look_at(const Vector2 &p_pos);
	real_t get_angle_to(const Vector2 &p_pos) const;

	Point2 to_local(const Point2 &p_global) const;
	Point2 to_global(const Point2 &p_local) const;

	Transform2D get_relative_transform_to_parent(RequiredParam<const Node> p_parent) const;

	Transform2D get_transform() const override;

	void set_layout_width(real_t p_width);
	real_t get_layout_width() const;
	void set_layout_height(real_t p_height);
	real_t get_layout_height() const;
	void set_layout_size(const Size2 &p_size);
	Size2 get_layout_size() const;

	void set_layout_box_size(const Size2 &p_size);
	Size2 get_layout_box_size() const;
	void set_layout_fit_children(bool p_enabled);
	bool is_layout_fit_children() const;
	void set_layout_fit_pixel_perfect(bool p_enabled);
	bool is_layout_fit_pixel_perfect() const;
	static void clear_texture_outlines();
	virtual bool is_layout_fitting_children() const override;
	virtual void _layout_child_changed() override;

	void set_layout_origin(const Vector2 &p_origin);
	Vector2 get_layout_origin() const;

	Rect2 get_layout_rect() const;
	// What the node and its children draw, in its local coordinates; no size when they draw nothing. Not for scripts.
	Rect2 get_layout_extent() const { return _get_layout_extent(); }
	virtual Rect2 get_anchorable_rect() const override;

	Point2 get_aligned_position(LayoutAlign p_horizontal, LayoutAlign p_vertical, const Vector2 &p_margin = Vector2()) const;
	void align_in_parent(LayoutAlign p_horizontal, LayoutAlign p_vertical, const Vector2 &p_margin = Vector2());

	void set_layout_mode(LayoutMode p_mode);
	LayoutMode get_layout_mode() const;
	void set_layout_anchor(Side p_side, real_t p_anchor, bool p_keep_offset = false);
	real_t get_layout_anchor(Side p_side) const;
	void set_layout_offset(Side p_side, real_t p_offset);
	real_t get_layout_offset(Side p_side) const;
	void set_layout_anchors_preset(Control::LayoutPreset p_preset, bool p_keep_offsets = false);
	void set_layout_offsets_preset(Control::LayoutPreset p_preset, real_t p_margin = 0.0);
	void set_layout_anchors_and_offsets_preset(Control::LayoutPreset p_preset, real_t p_margin = 0.0);
	void update_layout_anchors();

	void set_layout_aspect(LayoutAspect p_aspect);
	LayoutAspect get_layout_aspect() const;
	void set_layout_aspect_ratio(real_t p_ratio);
	real_t get_layout_aspect_ratio() const;
	void set_layout_aspect_alignment(const Vector2 &p_alignment);
	Vector2 get_layout_aspect_alignment() const;

	void set_pointer_filter(Control::MouseFilter p_filter);
	Control::MouseFilter get_pointer_filter() const;
	void set_pointer_cursor_shape(Control::CursorShape p_shape);
	Control::CursorShape get_pointer_cursor_shape() const;
	bool pointer_has_point(const Point2 &p_point) const;
	void set_pointer_tooltip_text(const String &p_text);
	String get_pointer_tooltip_text() const;
	virtual String get_pointer_tooltip(const Point2 &p_point) const;
	// Drag and drop, as on a Control (pointer_filter must not be Ignore).
	virtual Variant get_drag_data(const Point2 &p_point);
	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const;
	virtual void drop_data(const Point2 &p_point, const Variant &p_data);
	void set_drag_preview(Control *p_control);

	void set_input_focus_mode(Control::FocusMode p_mode);
	Control::FocusMode get_input_focus_mode() const;
	// Where ui_left, ui_up, ui_right, ui_down, ui_focus_next and ui_focus_prev move the focus: a Node2D or a Control, which
	// takes the place of the nearest one.
	void set_input_focus_neighbor(Side p_side, const NodePath &p_neighbor);
	NodePath get_input_focus_neighbor(Side p_side) const;
	void set_input_focus_next(const NodePath &p_next);
	NodePath get_input_focus_next() const;
	void set_input_focus_previous(const NodePath &p_previous);
	NodePath get_input_focus_previous() const;
	void grab_input_focus();
	void release_input_focus();
	bool has_input_focus() const;
	// Called by the viewport with the keys, gamepad buttons and actions the node gets while it has the focus.
	void _call_focused_input(const Ref<InputEvent> &p_event);
	bool is_pointer_hovered() const;
	// Called by the viewport: the signal, then _pointer_input(), then pointer_input().
	void _call_pointer_input(const Ref<InputEvent> &p_event);

	Node2D();
	~Node2D();
};

VARIANT_ENUM_CAST(Node2D::LayoutMode);
