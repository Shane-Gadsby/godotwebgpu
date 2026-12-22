/**************************************************************************/
/*  light_2d_editor_plugin.cpp                                            */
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

#include "light_2d_editor_plugin.h"

#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/scene/canvas_item_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"

PointLight2DEditor::PointLight2DEditor() {
	grab_threshold = EDITOR_GET("editors/polygon_editor/point_grab_radius");
}

void PointLight2DEditor::_node_removed(Node *p_node) {
	if (p_node == node) {
		node = nullptr;
		handles.clear();
	}
}

bool PointLight2DEditor::_is_active() const {
	return node && node->get_shape() != PointLight2D::SHAPE_TEXTURE && node->is_visible_in_tree();
}

// What the handles are made from, for noticing a change made in the inspector.
Variant PointLight2DEditor::_get_state() const {
	Array state;
	if (node) {
		state.push_back(node->get_shape());
		state.push_back(node->get_radius());
		state.push_back(node->get_inner_radius());
		state.push_back(node->get_cone_angle());
		state.push_back(node->get_cone_inner_angle());
		state.push_back(node->get_size());
		state.push_back(node->get_falloff_distance());
		state.push_back(node->get_length());
		state.push_back(node->get_width());
		state.push_back(node->get_polygon());
		state.push_back(node->get_texture_offset());
	}
	return state;
}

void PointLight2DEditor::_update_handles() {
	handles.clear();
	if (!_is_active()) {
		return;
	}
	const Vector2 offset = node->get_texture_offset();
	const auto add = [&](HandleKind p_kind, const Vector2 &p_position) {
		handles.push_back({ p_kind, p_position + offset });
	};
	switch (node->get_shape()) {
		case PointLight2D::SHAPE_RADIAL: {
			add(HANDLE_RADIUS, Vector2(node->get_radius(), 0));
			if (node->get_inner_radius() > 0) {
				add(HANDLE_INNER_RADIUS, Vector2(-node->get_inner_radius(), 0));
			}
		} break;
		case PointLight2D::SHAPE_SPOT: {
			const real_t half = Math::deg_to_rad(node->get_cone_angle()) / 2;
			const real_t half_inner = Math::deg_to_rad(node->get_cone_inner_angle()) / 2;
			add(HANDLE_RADIUS, Vector2(node->get_radius(), 0));
			add(HANDLE_CONE_ANGLE, Vector2(Math::cos(half), Math::sin(half)) * node->get_radius());
			add(HANDLE_CONE_INNER_ANGLE, Vector2(Math::cos(half_inner), -Math::sin(half_inner)) * node->get_radius() * 0.6);
			if (node->get_inner_radius() > 0) {
				add(HANDLE_INNER_RADIUS, Vector2(node->get_inner_radius(), 0));
			}
		} break;
		case PointLight2D::SHAPE_RECT: {
			const Size2 half = node->get_size() / 2;
			add(HANDLE_RECT_WIDTH, Vector2(half.x, 0));
			add(HANDLE_RECT_HEIGHT, Vector2(0, half.y));
			add(HANDLE_RECT_SIZE, half);
			add(HANDLE_FALLOFF_DISTANCE, Vector2(-(half.x + node->get_falloff_distance()), 0));
		} break;
		case PointLight2D::SHAPE_LINE: {
			add(HANDLE_LINE_LENGTH, Vector2(MAX(node->get_length(), node->get_width()) / 2, 0));
			add(HANDLE_LINE_WIDTH, Vector2(0, node->get_width() / 2));
		} break;
		case PointLight2D::SHAPE_POLYGON: {
			const Vector<Vector2> polygon = node->get_polygon();
			for (int i = 0; i < polygon.size(); i++) {
				handles.push_back({ HANDLE_POLYGON_POINT, polygon[i] + offset, i });
			}
			if (polygon.size() >= 3) {
				for (int i = 0; i < polygon.size(); i++) {
					handles.push_back({ HANDLE_POLYGON_EDGE, (polygon[i] + polygon[(i + 1) % polygon.size()]) / 2 + offset, i });
				}
			}
		} break;
		default:
			break;
	}
}

PackedStringArray PointLight2DEditor::_get_handle_properties(HandleKind p_kind) const {
	PackedStringArray names;
	switch (p_kind) {
		case HANDLE_RADIUS:
			names.push_back("radius");
			names.push_back("inner_radius"); // Kept inside the radius.
			break;
		case HANDLE_INNER_RADIUS:
			names.push_back("inner_radius");
			break;
		case HANDLE_CONE_ANGLE:
			names.push_back("cone_angle");
			names.push_back("cone_inner_angle"); // Kept inside the cone.
			break;
		case HANDLE_CONE_INNER_ANGLE:
			names.push_back("cone_inner_angle");
			break;
		case HANDLE_RECT_WIDTH:
		case HANDLE_RECT_HEIGHT:
		case HANDLE_RECT_SIZE:
			names.push_back("size");
			names.push_back("corner_radius");
			break;
		case HANDLE_FALLOFF_DISTANCE:
			names.push_back("falloff_distance");
			break;
		case HANDLE_LINE_LENGTH:
			names.push_back("length");
			break;
		case HANDLE_LINE_WIDTH:
			names.push_back("width");
			names.push_back("length");
			break;
		case HANDLE_POLYGON_POINT:
		case HANDLE_POLYGON_EDGE:
			names.push_back("polygon");
			break;
	}
	return names;
}

// p_local is the pointer in the light's local space, relative to the shape's centre (the texture offset is taken off).
void PointLight2DEditor::_set_handle(HandleKind p_kind, int p_index, const Vector2 &p_local) {
	switch (p_kind) {
		case HANDLE_RADIUS: {
			node->set_radius(Math::round(p_local.length()));
			node->set_inner_radius(MIN(node->get_inner_radius(), node->get_radius()));
		} break;
		case HANDLE_INNER_RADIUS: {
			node->set_inner_radius(CLAMP(Math::round(p_local.length()), (real_t)0, node->get_radius()));
		} break;
		case HANDLE_CONE_ANGLE: {
			const real_t angle = CLAMP(Math::round(Math::rad_to_deg(Math::abs(Math::atan2(p_local.y, p_local.x))) * 2 * 10) / 10, (real_t)1, (real_t)360);
			node->set_cone_angle(angle);
			node->set_cone_inner_angle(MIN(node->get_cone_inner_angle(), angle));
		} break;
		case HANDLE_CONE_INNER_ANGLE: {
			const real_t angle = Math::round(Math::rad_to_deg(Math::abs(Math::atan2(p_local.y, p_local.x))) * 2 * 10) / 10;
			node->set_cone_inner_angle(CLAMP(angle, (real_t)0, node->get_cone_angle()));
		} break;
		case HANDLE_RECT_WIDTH: {
			node->set_size(Size2(Math::round(Math::abs(p_local.x) * 2), node->get_size().y));
		} break;
		case HANDLE_RECT_HEIGHT: {
			node->set_size(Size2(node->get_size().x, Math::round(Math::abs(p_local.y) * 2)));
		} break;
		case HANDLE_RECT_SIZE: {
			node->set_size(Size2(Math::round(Math::abs(p_local.x) * 2), Math::round(Math::abs(p_local.y) * 2)));
		} break;
		case HANDLE_FALLOFF_DISTANCE: {
			node->set_falloff_distance(MAX(Math::round(Math::abs(p_local.x) - node->get_size().x / 2), (real_t)0));
		} break;
		case HANDLE_LINE_LENGTH: {
			node->set_length(Math::round(Math::abs(p_local.x) * 2));
		} break;
		case HANDLE_LINE_WIDTH: {
			node->set_width(Math::round(Math::abs(p_local.y) * 2));
			node->set_length(MAX(node->get_length(), node->get_width()));
		} break;
		case HANDLE_POLYGON_POINT: {
			Vector<Vector2> polygon = node->get_polygon();
			if (p_index >= 0 && p_index < polygon.size()) {
				polygon.write[p_index] = p_local.round();
				node->set_polygon(polygon);
			}
		} break;
		case HANDLE_POLYGON_EDGE:
			break;
	}
}

void PointLight2DEditor::_remove_polygon_point(int p_index) {
	Vector<Vector2> polygon = node->get_polygon();
	if (polygon.size() <= 3 || p_index < 0 || p_index >= polygon.size()) {
		return;
	}
	const Vector<Vector2> before = polygon;
	polygon.remove_at(p_index);
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Remove Light Polygon Point"));
	undo_redo->add_do_property(node, "polygon", polygon);
	undo_redo->add_undo_property(node, "polygon", before);
	undo_redo->commit_action();
	_update_handles();
	hover_handle = -1;
	canvas_item_editor->update_viewport();
}

void PointLight2DEditor::_update_hover(const Vector2 &p_mouse_pos) {
	const Transform2D xform = canvas_item_editor->get_canvas_transform() * node->get_screen_transform();
	int new_hover = -1;
	for (int i = 0; i < handles.size(); i++) {
		if (xform.xform(handles[i].position).distance_to(p_mouse_pos) < grab_threshold) {
			new_hover = i;
			break;
		}
	}
	if (new_hover != hover_handle) {
		hover_handle = new_hover;
		canvas_item_editor->update_viewport();
	}
}

void PointLight2DEditor::_begin_drag(const Vector2 &p_from_point) {
	original_mouse_pos = p_from_point;
	original_transform = node->get_global_transform();
	original.clear();
	drag_kind = handles[edit_handle].kind;
	drag_index = handles[edit_handle].index;
	for (const String &name : _get_handle_properties(drag_kind)) {
		original[name] = node->get(name);
	}
}

void PointLight2DEditor::_drag_handle(const Vector2 &p_to_point) {
	Vector2 point = canvas_item_editor->get_canvas_item_manipulator()->snap_point(canvas_item_editor->get_canvas_transform().affine_inverse().xform(p_to_point));
	point = (node->get_viewport()->get_popup_base_transform() * node->get_canvas_transform()).affine_inverse().xform(point);
	point = original_transform.affine_inverse().xform(point);
	if (drag_kind == HANDLE_POLYGON_EDGE) {
		// The first movement adds the point where the edge's middle was, and the drag goes on with it.
		Vector<Vector2> polygon = node->get_polygon();
		if (drag_index >= 0 && drag_index < polygon.size()) {
			polygon.insert(drag_index + 1, (polygon[drag_index] + polygon[(drag_index + 1) % polygon.size()]) / 2);
			node->set_polygon(polygon);
			drag_kind = HANDLE_POLYGON_POINT;
			drag_index++;
		}
	}
	_set_handle(drag_kind, drag_index, point - node->get_texture_offset());
	_update_handles();
	canvas_item_editor->update_viewport();
}

void PointLight2DEditor::_commit() {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(drag_kind == HANDLE_POLYGON_POINT && original.has("polygon") && node->get_polygon().size() > Vector<Vector2>(original["polygon"]).size() ? TTR("Add Light Polygon Point") : TTR("Set Light Handle"));
	for (const Variant &key : original.keys()) {
		const String name = key;
		undo_redo->add_do_property(node, name, node->get(name));
		undo_redo->add_undo_property(node, name, original[name]);
	}
	undo_redo->commit_action(false);
}

void PointLight2DEditor::_end_drag(bool p_commit) {
	if (p_commit) {
		_commit();
	}
	edit_handle = -1;
	pressed = false;
}

void PointLight2DEditor::_cancel_drag() {
	for (const Variant &key : original.keys()) {
		node->set(String(key), original[key]);
	}
	edit_handle = -1;
	pressed = false;
	_update_handles();
	canvas_item_editor->update_viewport();
}

bool PointLight2DEditor::forward_canvas_gui_input(const Ref<InputEvent> &p_event) {
	if (!_is_active()) {
		return false;
	}
	Viewport *vp = node->get_viewport();
	if (vp && !vp->is_visible_subviewport()) {
		return false;
	}
	_update_handles();

	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		if (mb->get_button_index() == MouseButton::LEFT) {
			if (mb->is_pressed()) {
				_update_hover(mb->get_position());
				edit_handle = hover_handle;
				if (edit_handle == -1) {
					pressed = false;
					return false;
				}
				_begin_drag(mb->get_position());
				pressed = true;
				return true;
			} else if (pressed) {
				_end_drag(original_mouse_pos != mb->get_position());
				return true;
			}
		} else if (pressed) {
			if (ED_IS_SHORTCUT("canvas_item_editor/cancel_transform", p_event) || (mb->is_pressed() && mb->get_button_index() == MouseButton::RIGHT)) {
				_cancel_drag();
				return true;
			}
		} else if (mb->is_pressed() && mb->get_button_index() == MouseButton::RIGHT && node->get_shape() == PointLight2D::SHAPE_POLYGON) {
			_update_hover(mb->get_position());
			if (hover_handle != -1 && handles[hover_handle].kind == HANDLE_POLYGON_POINT) {
				_remove_polygon_point(handles[hover_handle].index);
				return true;
			}
		}
		return false;
	}

	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid() && mm->get_device() != InputEvent::DEVICE_ID_EMULATION) {
		if (edit_handle == -1) {
			_update_hover(mm->get_position());
			return false;
		}
		if (!pressed) {
			return false;
		}
		_drag_handle(mm->get_position());
		return true;
	}

	Ref<InputEventKey> k = p_event;
	if (k.is_valid() && pressed && k->is_pressed() && ED_IS_SHORTCUT("canvas_item_editor/cancel_transform", p_event)) {
		_cancel_drag();
		return true;
	}
	return false;
}

void PointLight2DEditor::forward_canvas_draw_over_viewport(Control *p_overlay) {
	if (!_is_active()) {
		return;
	}
	Viewport *vp = node->get_viewport();
	if (vp && !vp->is_visible_subviewport()) {
		return;
	}
	_update_handles();
	shown_state = _get_state();

	const Transform2D gt = canvas_item_editor->get_canvas_transform() * node->get_screen_transform();
	const Color outline = Color(1, 0.9, 0.4, 0.9);
	const Color inner_outline = Color(1, 0.9, 0.4, 0.45);
	const Vector2 center = node->get_texture_offset();
	const auto line = [&](const Vector<Vector2> &p_points, bool p_closed, const Color &p_color) {
		Vector<Vector2> screen;
		for (const Vector2 &p : p_points) {
			screen.push_back(gt.xform(p + center));
		}
		if (p_closed && screen.size() > 0) {
			screen.push_back(screen[0]);
		}
		p_overlay->draw_polyline(screen, p_color, 1.0, true);
	};
	// An arc of a circle around the origin, from one angle to the other.
	const auto arc = [&](real_t p_radius, real_t p_from, real_t p_to) {
		Vector<Vector2> points;
		const int steps = 64;
		for (int i = 0; i <= steps; i++) {
			const real_t a = p_from + (p_to - p_from) * i / steps;
			points.push_back(Vector2(Math::cos(a), Math::sin(a)) * p_radius);
		}
		return points;
	};

	switch (node->get_shape()) {
		case PointLight2D::SHAPE_RADIAL: {
			line(arc(node->get_radius(), 0, Math::TAU), false, outline);
			if (node->get_inner_radius() > 0) {
				line(arc(node->get_inner_radius(), 0, Math::TAU), false, inner_outline);
			}
		} break;
		case PointLight2D::SHAPE_SPOT: {
			const real_t half = Math::deg_to_rad(node->get_cone_angle()) / 2;
			const real_t half_inner = Math::deg_to_rad(node->get_cone_inner_angle()) / 2;
			const real_t radius = node->get_radius();
			Vector<Vector2> outer = arc(radius, -half, half);
			outer.insert(0, Vector2());
			line(outer, true, outline);
			if (half_inner > 0 && half_inner < half) {
				for (const real_t s : { -1.0, 1.0 }) {
					line({ Vector2(), Vector2(Math::cos(half_inner), s * Math::sin(half_inner)) * radius }, false, inner_outline);
				}
			}
			if (node->get_inner_radius() > 0) {
				line(arc(node->get_inner_radius(), -half, half), false, inner_outline);
			}
		} break;
		case PointLight2D::SHAPE_RECT: {
			const Size2 half = node->get_size() / 2;
			line({ -half, Vector2(half.x, -half.y), half, Vector2(-half.x, half.y) }, true, outline);
			const real_t fd = node->get_falloff_distance();
			if (fd > 0) {
				const Size2 outer = half + Size2(fd, fd);
				line({ -outer, Vector2(outer.x, -outer.y), outer, Vector2(-outer.x, outer.y) }, true, inner_outline);
			}
		} break;
		case PointLight2D::SHAPE_LINE: {
			const real_t w = node->get_width() / 2;
			const real_t l = MAX(node->get_length(), node->get_width()) / 2;
			const real_t core = MAX(l - w, (real_t)0);
			Vector<Vector2> points = arc(w, -Math::PI / 2, Math::PI / 2);
			for (Vector2 &p : points) {
				p.x += core;
			}
			Vector<Vector2> back = arc(w, Math::PI / 2, Math::PI * 1.5);
			for (Vector2 &p : back) {
				p.x -= core;
			}
			points.append_array(back);
			line(points, true, outline);
		} break;
		case PointLight2D::SHAPE_POLYGON: {
			const Vector<Vector2> polygon = node->get_polygon();
			line(polygon, true, outline);
			if (node->get_falloff_distance() > 0 && polygon.size() >= 3) {
				for (const Vector<Vector2> &ring : Geometry2D::offset_polygon(polygon, node->get_falloff_distance(), Geometry2D::JOIN_ROUND)) {
					line(ring, true, inner_outline);
				}
			}
		} break;
		default:
			break;
	}

	Ref<Texture2D> h = get_editor_theme_icon(SNAME("EditorHandle"));
	Ref<Texture2D> add = get_editor_theme_icon(SNAME("EditorHandleAdd"));
	for (int i = 0; i < handles.size(); i++) {
		const Ref<Texture2D> &icon = handles[i].kind == HANDLE_POLYGON_EDGE ? add : h;
		p_overlay->draw_texture(icon, gt.xform(handles[i].position) - icon->get_size() * 0.5, i == hover_handle ? Color(1, 1, 0.6) : Color(1, 1, 1));
	}
}

void PointLight2DEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			get_tree()->connect("node_removed", callable_mp(this, &PointLight2DEditor::_node_removed));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			get_tree()->disconnect("node_removed", callable_mp(this, &PointLight2DEditor::_node_removed));
		} break;

		case NOTIFICATION_PROCESS: {
			// A change made in the inspector, or an undo, moves the handles.
			if (node && _get_state() != shown_state) {
				shown_state = _get_state();
				canvas_item_editor->update_viewport();
			}
		} break;

		case EditorSettings::NOTIFICATION_EDITOR_SETTINGS_CHANGED: {
			if (EditorSettings::get_singleton()->check_changed_settings_in_group("editors/polygon_editor")) {
				grab_threshold = EDITOR_GET("editors/polygon_editor/point_grab_radius");
			}
		} break;
	}
}

void PointLight2DEditor::edit(Node *p_node) {
	if (!canvas_item_editor) {
		canvas_item_editor = CanvasItemEditor::get_singleton();
	}
	if (pressed && node) {
		_cancel_drag();
	}
	edit_handle = -1;
	hover_handle = -1;
	node = Object::cast_to<PointLight2D>(p_node);
	set_process(node != nullptr);
	shown_state = Variant();
	_update_handles();
	canvas_item_editor->update_viewport();
}

void PointLight2DEditorPlugin::edit(Object *p_obj) {
	light_editor->edit(Object::cast_to<Node>(p_obj));
}

bool PointLight2DEditorPlugin::handles(Object *p_obj) const {
	return p_obj->is_class("PointLight2D");
}

void PointLight2DEditorPlugin::make_visible(bool p_visible) {
	if (!p_visible) {
		edit(nullptr);
	}
}

PointLight2DEditorPlugin::PointLight2DEditorPlugin() {
	light_editor = memnew(PointLight2DEditor);
	EditorNode::get_singleton()->get_gui_base()->add_child(light_editor);
}
