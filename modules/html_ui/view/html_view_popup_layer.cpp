/**************************************************************************/
/*  html_view_popup_layer.cpp                                             */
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

#include "html_view.h"

#include "core/input/input_event.h"
#include "scene/main/viewport.h"

using namespace HtmlUI;

// The viewport layer (task 632). A popup of the top layer (a select's list, a date picker, a menu, a tooltip, a popover placed against an
// anchor) is laid out against the viewport the view is in instead of against the view, so it flips and clamps at the screen's edge and
// is not cut off by a small view. The pieces:
// - the rectangle of the viewport in the view's own coordinates (_popup_layer_rect()), handed to the layout tree before each layout
//   (LayoutTree::layer_rect; the layout reads it for the boxes LayoutTree::in_viewport_layer() names);
// - while such a popup is open the view's own clip is off and the display list clips the page to the view instead (paint/display_list_builder.cpp),
//   so the popup, painted last, is not cut off; the hit test is bounded by the view for everything but the popup (LayoutTree::hit_test());
// - the viewport finds this view under the pointer where the popup is (has_point()), so the events come here in the view's own coordinates;
// - a press on the game outside the view and every popup closes them, as a press on empty page does (_popup_layer_outside_press()).
// A view in a SubViewport (and HtmlView3D's, which lives in one) has that SubViewport for its viewport, so its popups stay in the picture it makes.

Rect2 HtmlView::_popup_layer_rect(bool &r_available) const {
	r_available = false;
	const Rect2 own(Vector2(), get_size());
	if (!popups_leave_view || !is_inside_tree()) {
		return own;
	}
	const Viewport *vp = get_viewport();
	if (!vp) {
		return own;
	}
	const Transform2D t = get_global_transform_with_canvas();
	// Only a view that is not turned or skewed: a popup is a box with straight sides in the view's own coordinates.
	if (Math::abs(t.columns[0].y) > 0.0001f || Math::abs(t.columns[1].x) > 0.0001f || Math::abs(t.columns[0].x) < 0.0001f || Math::abs(t.columns[1].y) < 0.0001f) {
		return own;
	}
	const Rect2 screen = vp->get_visible_rect();
	if (screen.size.x <= 0.0f || screen.size.y <= 0.0f) {
		return own;
	}
	// Never smaller than the view: a view bigger than its viewport (or partly off it) keeps the room it has, so a popup is not squeezed into
	// the part that shows; the layer only gives a small view the room of the screen around it.
	const Rect2 r = t.affine_inverse().xform(screen).merge(own);
	r_available = true;
	return r;
}

void HtmlView::_popup_layer_prepare() {
	bool available = false;
	Rect2 r = _popup_layer_rect(available);
	if (!available) {
		r = Rect2();
	}
	if (available == layout_tree.layer_available && (!available || r == layout_tree.layer_rect)) {
		return;
	}
	layout_tree.layer_available = available;
	layout_tree.layer_rect = r;
	if (!layout_tree.top_layer.is_empty()) {
		layout_forced = true; // the popups are laid out against the other rectangle
	}
}

void HtmlView::_popup_layer_sync() {
	const bool active = layout_tree.layer_available && layout_tree.scan_viewport_layer(dom);
	layout_tree.layer_active = active;
	if (active && is_clipping_contents()) {
		set_clip_contents(false);
		clip_released_for_layer = true;
	} else if (!active && clip_released_for_layer) {
		set_clip_contents(true);
		clip_released_for_layer = false;
	}
}

void HtmlView::_popup_layer_frame() {
	if (!layout_tree.layer_active) {
		return;
	}
	bool available = false;
	const Rect2 r = _popup_layer_rect(available);
	if (available != layout_tree.layer_available || (available && r != layout_tree.layer_rect)) {
		queue_update(); // the view moved, or the viewport changed size: the popups are placed again
	}
}

Rect2 HtmlView::_popup_area(NodeId p_part) const {
	NodeBoxMap::ConstIterator it = layout_tree.node_to_box.find(p_part);
	if (it && it->value < layout_tree.boxes.size() && layout_tree.in_viewport_layer(dom, it->value)) {
		return layout_tree.layer_rect;
	}
	return Rect2(Vector2(), get_size());
}

void HtmlView::_popup_layer_outside_press(const Ref<InputEvent> &p_event) {
	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed() || mb->get_button_index() > MouseButton::MIDDLE) {
		return;
	}
	Ref<InputEventMouseButton> local = make_input_local(mb);
	if (local.is_null()) {
		return;
	}
	const Vector2 at = local->get_position();
	if (Rect2(Vector2(), get_size()).has_point(at) || has_point(at)) {
		return; // the view's own press handling does this one
	}
	_popover_hide_all_until(INVALID_NODE, false);
	if (forms.context_menu_is_open(*this)) {
		forms.context_menu_close(*this);
	}
	if (forms.popup_open()) {
		forms.close_popup(*this);
	}
}
