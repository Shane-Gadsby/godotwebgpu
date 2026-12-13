/**************************************************************************/
/*  html_view_3d_gizmo_plugin.cpp                                         */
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


#include "html_view_3d_gizmo_plugin.h"

#include "html_view_3d_gizmo_geometry.h"

#include "core/math/geometry_3d.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/scene/3d/node_3d_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/3d/camera_3d.h"
#include "scene/resources/mesh.h"

#include "../view/html_view_3d.h"

using namespace HtmlUI;

static PanelGizmo::PanelShape panel_of(const HtmlView3D *p_panel) {
	PanelGizmo::PanelShape p;
	p.shape = (PanelGizmo::Shape)p_panel->get_shape();
	p.size = p_panel->get_size();
	p.curve_angle = p_panel->get_curve_angle();
	p.max_pointer_distance = p_panel->get_max_pointer_distance();
	p.double_sided = p_panel->is_double_sided();
	Ref<Mesh> mesh = p_panel->get_custom_mesh();
	if (mesh.is_valid()) {
		p.custom_bounds = mesh->get_aabb();
	}
	return p;
}

HtmlView3DGizmoPlugin::HtmlView3DGizmoPlugin() {
	create_material("outline", Color(0.35f, 0.75f, 1.0f, 0.9f));
	create_material("front", Color(1.0f, 0.75f, 0.3f, 0.9f));
	create_material("reach", Color(0.5f, 1.0f, 0.6f, 0.7f));
	create_handle_material("handles");
}

bool HtmlView3DGizmoPlugin::has_gizmo(Node3D *p_node) {
	return Object::cast_to<HtmlView3D>(p_node) != nullptr;
}

String HtmlView3DGizmoPlugin::get_gizmo_name() const {
	return "HtmlView3D";
}

int HtmlView3DGizmoPlugin::get_priority() const {
	return -1;
}

void HtmlView3DGizmoPlugin::redraw(EditorNode3DGizmo *p_gizmo) {
	HtmlView3D *panel = Object::cast_to<HtmlView3D>(p_gizmo->get_node_3d());
	p_gizmo->clear();
	if (!panel) {
		return;
	}
	const PanelGizmo::PanelShape p = panel_of(panel);
	p_gizmo->add_lines(PanelGizmo::outline(p), get_material("outline", Ref<EditorNode3DGizmo>(p_gizmo)));
	if (p_gizmo->is_selected()) {
		p_gizmo->add_lines(PanelGizmo::front_arrows(p), get_material("front", Ref<EditorNode3DGizmo>(p_gizmo)));
		const Vector<Vector3> reach = PanelGizmo::reach_lines(p);
		if (!reach.is_empty()) {
			p_gizmo->add_lines(reach, get_material("reach", Ref<EditorNode3DGizmo>(p_gizmo)));
		}
		Vector<int> ids;
		const Vector<Vector3> handles = PanelGizmo::handle_positions(p, ids);
		p_gizmo->add_handles(handles, get_material("handles", Ref<EditorNode3DGizmo>(p_gizmo)), ids);
	}
}

String HtmlView3DGizmoPlugin::get_handle_name(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary) const {
	return PanelGizmo::handle_name(p_id);
}

Variant HtmlView3DGizmoPlugin::get_handle_value(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary) const {
	const HtmlView3D *panel = Object::cast_to<HtmlView3D>(p_gizmo->get_node_3d());
	if (!panel) {
		return Variant();
	}
	if (p_id == PanelGizmo::HANDLE_REACH) {
		return panel->get_max_pointer_distance();
	}
	return panel->get_size();
}

static void local_ray(const EditorNode3DGizmo *p_gizmo, Camera3D *p_camera, const Point2 &p_point, Vector3 &r_from, Vector3 &r_to) {
	const Transform3D inverse = p_gizmo->get_node_3d()->get_global_transform().affine_inverse();
	const Vector3 from = p_camera->project_ray_origin(p_point);
	const Vector3 dir = p_camera->project_ray_normal(p_point);
	r_from = inverse.xform(from);
	r_to = inverse.xform(from + dir * 4096.0f);
}

void HtmlView3DGizmoPlugin::set_handle(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary, Camera3D *p_camera, const Point2 &p_point) {
	HtmlView3D *panel = Object::cast_to<HtmlView3D>(p_gizmo->get_node_3d());
	if (!panel) {
		return;
	}
	Vector3 from, to;
	local_ray(p_gizmo, p_camera, p_point, from, to);
	Node3DEditor *editor = Node3DEditor::get_singleton();
	const float snap = editor && editor->is_snap_enabled() ? (float)editor->get_translate_snap() : 0.0f;
	if (p_id == PanelGizmo::HANDLE_REACH) {
		panel->set_max_pointer_distance(PanelGizmo::reach_from_ray(from, to, snap));
	} else {
		panel->set_size(PanelGizmo::size_from_ray(panel_of(panel), p_id, from, to, snap));
	}
}

void HtmlView3DGizmoPlugin::commit_handle(const EditorNode3DGizmo *p_gizmo, int p_id, bool p_secondary, const Variant &p_restore, bool p_cancel) {
	HtmlView3D *panel = Object::cast_to<HtmlView3D>(p_gizmo->get_node_3d());
	if (!panel) {
		return;
	}
	const bool reach = p_id == PanelGizmo::HANDLE_REACH;
	if (p_cancel) {
		if (reach) {
			panel->set_max_pointer_distance(p_restore);
		} else {
			panel->set_size(p_restore);
		}
		return;
	}
	EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
	ur->create_action(reach ? TTR("Change Panel Pointer Reach") : TTR("Change Panel Size"));
	if (reach) {
		ur->add_do_property(panel, "max_pointer_distance", panel->get_max_pointer_distance());
		ur->add_undo_property(panel, "max_pointer_distance", p_restore);
	} else {
		ur->add_do_property(panel, "size", panel->get_size());
		ur->add_undo_property(panel, "size", p_restore);
	}
	ur->commit_action();
}
