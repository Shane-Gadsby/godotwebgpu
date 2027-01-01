/**************************************************************************/
/*  html_view_3d_drag.cpp                                                 */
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

#ifndef _3D_DISABLED // a world panel is a 3D node: a build without 3D has none

#include "html_view_3d.h"

#include "scene/3d/camera_3d.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

// Drags through HtmlView3D panels. A panel's page lives in its own SubViewport, and Godot's drag and drop is per Viewport, so a
// drag that leaves the page (HtmlView hands it to its SubViewport) is invisible to other panels and to the Controls of the main
// viewport. The panel whose pointer carries the drag is the coordinator: each time the ray moves, it asks the other panels'
// pages and the viewport's Controls whether they take the drag, hands them the same HtmlDataTransfer, and carries the ghost on
// a quad in the world. DESIGN.md "Drags through HtmlView3D panels".

using namespace HtmlUI;

static constexpr uint32_t LEFT_BUTTON_BIT = (uint32_t)MouseButtonMask::LEFT;

bool HtmlView3D::_held_elsewhere(int p_id) const {
	for (const HtmlView3D *other : instances) {
		if (other == this || !other->is_inside_tree()) {
			continue;
		}
		const Pointer *p = other->pointers.getptr(p_id);
		if (p && p->inside && p->buttons != 0) {
			return true;
		}
	}
	return false;
}

Dictionary HtmlView3D::get_drag_route(int p_id) const {
	Dictionary d;
	const DragRoute *r = drag_routes.getptr(p_id);
	if (!r) {
		return d;
	}
	d["active"] = true;
	d["target_panel"] = ObjectDB::get_instance<HtmlView3D>(r->target_panel);
	d["target_control"] = ObjectDB::get_instance<Control>(r->target_control);
	d["ghost"] = ObjectDB::get_instance<Node3D>(r->ghost_root);
	d["ghost_quad"] = ObjectDB::get_instance<MeshInstance3D>(r->ghost_quad);
	d["screen"] = r->screen;
	return d;
}

// ---------------------------------------------------------------------------------------------------------------------
// The viewport's own drag

// The main viewport carries the drag too, from a Control of its own, so that its Controls see DRAG_BEGIN and DRAG_END, and a
// drop goes through Viewport::gui_perform_drop_at as for a drag that began there.
void HtmlView3D::_drag_start_viewport_drag(DragRoute &p_route, const Variant &p_data) {
	Viewport *vp = get_viewport();
	if (p_route.viewport_drag || !vp || vp->gui_is_dragging() || p_data.get_type() == Variant::NIL) {
		return;
	}
	Control *anchor = memnew(Control);
	anchor->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	anchor->set_focus_mode(Control::FOCUS_NONE);
	anchor->set_size(Size2());
	vp->add_child(anchor);
	anchor->force_drag(p_data, nullptr);
	p_route.anchor = anchor->get_instance_id();
	p_route.viewport_drag = true;
}

// Ends the viewport's drag as a cancel (a drop is gui_perform_drop_at, which ends it itself).
void HtmlView3D::_drag_end_viewport_drag(DragRoute &p_route, bool p_deferred) {
	Viewport *vp = get_viewport();
	if (p_route.viewport_drag && vp && vp->gui_is_dragging()) {
		vp->gui_cancel_drag();
	}
	p_route.viewport_drag = false;
	Control *anchor = ObjectDB::get_instance<Control>(p_route.anchor);
	if (anchor) {
		if (p_deferred) {
			anchor->queue_free(); // its parent may be in the middle of removing children
		} else {
			if (anchor->is_inside_tree()) {
				anchor->get_parent()->remove_child(anchor);
			}
			memdelete(anchor);
		}
	}
	p_route.anchor = ObjectID();
}

// The Control under the ray's screen position that takes the drag: from the one under it up its parents, as the Viewport's own
// drop does (a Control that stops the mouse ends the climb).
Control *HtmlView3D::_drag_find_control(DragRoute &p_route, const Variant &p_data, Point2 &r_local) {
	Viewport *vp = get_viewport();
	Camera3D *camera = _get_camera();
	if (!vp || !camera || !is_inside_tree()) {
		return nullptr;
	}
	const Vector3 point = p_route.origin + p_route.direction * MAX(p_route.distance, 0.01f);
	if (camera->is_position_behind(point)) {
		return nullptr;
	}
	const Point2 screen = camera->unproject_position(point);
	p_route.screen = screen;
	if (!vp->get_visible_rect().has_point(screen)) {
		return nullptr;
	}
	CanvasItem *ci = vp->gui_find_control(screen);
	while (ci) {
		Control *c = Object::cast_to<Control>(ci);
		if (c) {
			const Point2 local = c->get_global_transform_with_canvas().affine_inverse().xform(screen);
			if (c->can_drop_data(local, p_data)) {
				r_local = local;
				return c;
			}
			if (c->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP) {
				break;
			}
		}
		if (ci->is_set_as_top_level()) {
			break;
		}
		ci = ci->get_parent_item();
	}
	return nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// The ghost in the world

// As the page's own surface draws: the canvas output is premultiplied, the picked up item rides above the world, as a 2D ghost does.
static const char *const DRAG_GHOST_SHADER_CODE = R"(shader_type spatial;
render_mode unshaded, cull_disabled, depth_test_disabled, blend_premul_alpha;
uniform sampler2D ghost : source_color, filter_linear, repeat_disable;
void fragment() {
	vec4 c = texture(ghost, UV);
	ALBEDO = c.rgb;
	ALPHA = c.a;
}
)";

void HtmlView3D::get_drag_shader_codes(Vector<Pair<String, String>> &r_codes) {
	r_codes.push_back(Pair<String, String>("html_view_3d_drag_ghost", DRAG_GHOST_SHADER_CODE));
}

void HtmlView3D::_drag_make_ghost(DragRoute &p_route) {
	p_route.ghost_tried = true;
	if (!is_inside_tree()) {
		return;
	}
	GhostCopy *copy = nullptr;
	SubViewport *svp = memnew(SubViewport);
	svp->set_name("DragGhostViewport");
	svp->set_transparent_background(true);
	svp->set_disable_3d(true);
	Node3D *root = memnew(Node3D);
	root->set_name("DragGhost");
	root->set_as_top_level(true);
	root->add_child(svp);
	add_child(root, false, INTERNAL_MODE_BACK);
	copy = view->get_drag_drop().make_ghost_copy(*view, svp);
	if (!copy) {
		remove_child(root);
		memdelete(root);
		return;
	}
	const Vector2i px(CLAMP((int)Math::ceil(copy->size.x), 1, 1024), CLAMP((int)Math::ceil(copy->size.y), 1, 1024));
	svp->set_size(px);
	svp->set_update_mode(SubViewport::UPDATE_ONCE);

	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code(DRAG_GHOST_SHADER_CODE);
	Ref<ShaderMaterial> mat;
	mat.instantiate();
	mat->set_shader(shader);
	mat->set_shader_parameter("ghost", svp->get_texture());
	mat->set_render_priority(Material::RENDER_PRIORITY_MAX);
	Ref<QuadMesh> quad;
	quad.instantiate();
	quad->set_size(Vector2(1, 1));
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_name("DragGhostQuad");
	mi->set_mesh(quad);
	mi->set_material_override(mat);
	mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	root->add_child(mi);
	p_route.ghost = copy;
	p_route.ghost_root = root->get_instance_id();
	p_route.ghost_quad = mi->get_instance_id();
}

// Puts the ghost where the pointer is: on the page it is over (turned as that page is), else where the ray meets this panel's own
// plane, turned to the camera. The point the pointer holds stays on the ray.
void HtmlView3D::_drag_place_ghost(DragRoute &p_route, const Hit *p_hit, const HtmlView3D *p_over) {
	Node3D *root = ObjectDB::get_instance<Node3D>(p_route.ghost_root);
	MeshInstance3D *mi = ObjectDB::get_instance<MeshInstance3D>(p_route.ghost_quad);
	if (!root || !mi || !p_route.ghost) {
		return;
	}
	const Vector2 per_pixel(size.x / MAX(1, resolution.x), size.y / MAX(1, resolution.y));
	const Vector2 metres = p_route.ghost->size * per_pixel;
	Ref<QuadMesh> quad = mi->get_mesh();
	if (quad.is_valid() && quad->get_size() != metres) {
		quad->set_size(metres);
	}
	Basis basis;
	Vector3 point;
	if (p_hit && p_over) {
		basis = p_over->get_global_transform().basis.orthonormalized();
		point = p_route.origin + p_route.direction * p_hit->t;
	} else {
		Camera3D *camera = _get_camera();
		basis = (camera ? camera->get_global_transform().basis : get_global_transform().basis).orthonormalized();
		point = p_route.origin + p_route.direction * p_route.distance;
	}
	const Vector2 held = p_route.ghost->offset;
	const Vector2 from_centre((held.x - p_route.ghost->size.x * 0.5f) * per_pixel.x, -(held.y - p_route.ghost->size.y * 0.5f) * per_pixel.y);
	Transform3D t;
	t.basis = basis;
	t.origin = point - basis.xform(Vector3(from_centre.x, from_centre.y, 0.0f));
	root->set_global_transform(t);
	root->set_visible(true);
}

// p_deferred: the node is leaving the tree, where it cannot take its children away: they are freed at the end of the frame.
void HtmlView3D::_drag_free_route(DragRoute &p_route, bool p_deferred) {
	if (p_route.ghost) {
		memdelete(p_route.ghost); // its Control lives in the ghost's viewport
		p_route.ghost = nullptr;
	}
	Node3D *root = ObjectDB::get_instance<Node3D>(p_route.ghost_root);
	if (root) {
		if (p_deferred) {
			root->set_visible(false);
			root->queue_free();
		} else {
			if (root->get_parent()) {
				root->get_parent()->remove_child(root);
			}
			memdelete(root);
		}
	}
	p_route.ghost_root = ObjectID();
	p_route.ghost_quad = ObjectID();
	_drag_end_viewport_drag(p_route, p_deferred);
}

// ---------------------------------------------------------------------------------------------------------------------
// Routing

// Gives up what the ray was over: the other panel's page gets its dragleave, the viewport's drag is cancelled (its Controls get DRAG_END).
void HtmlView3D::_drag_leave_targets(DragRoute &p_route) {
	HtmlView3D *tp = ObjectDB::get_instance<HtmlView3D>(p_route.target_panel);
	if (tp && tp->view) {
		tp->view->get_drag_drop().route_leave(*tp->view);
	}
	p_route.target_panel = ObjectID();
	p_route.target_control = ObjectID();
}

void HtmlView3D::_drag_update(int p_id, const Vector3 &p_origin, const Vector3 &p_direction) {
	Pointer *p = pointers.getptr(p_id);
	DragDrop *drag = view->peek_drag_drop(); // (every ray motion comes here: a view that never had a drag has no state to make)
	DragRoute *route = drag_routes.getptr(p_id);
	const bool carrying = drag && p && p->inside && (p->buttons & LEFT_BUTTON_BIT) && drag->is_pointer_drag();
	if (!carrying) {
		if (route) {
			_drag_abort(p_id);
		}
		return;
	}
	DragDrop &dd = *drag;
	if (p->on_surface) {
		// Over its own page again: the page's own targets decide, and the Viewport's drag of this page carries on as before.
		if (route) {
			_drag_leave_targets(*route);
			_drag_end_viewport_drag(*route);
			Node3D *root = ObjectDB::get_instance<Node3D>(route->ghost_root);
			if (root) {
				root->set_visible(false);
			}
			dd.set_ghost_visible(*view, true);
		}
		return;
	}
	if (!dd.hand_over(*view)) {
		return;
	}
	if (!route) {
		route = &drag_routes[p_id];
	}
	route->origin = p_origin;
	route->direction = p_direction;
	{
		const Transform3D inverse = get_global_transform().affine_inverse();
		const Hit plane = _raycast_local(inverse.xform(p_origin), inverse.basis.xform(p_direction), true, p->last_tri);
		if (plane.hit) {
			route->distance = plane.t;
		}
	}
	dd.set_ghost_visible(*view, false);
	if (!route->ghost_tried) {
		_drag_make_ghost(*route);
	}
	const Ref<HtmlDataTransfer> transfer = dd.get_transfer();
	const Variant drag_data = Variant(transfer);
	_drag_start_viewport_drag(*route, drag_data);

	// 1. A Control of the viewport (the 2D UI is drawn over the world, so it comes first).
	Point2 local;
	Control *control = _drag_find_control(*route, drag_data, local);

	// 2. Else the nearest other panel under the ray.
	HtmlView3D *over = nullptr;
	Hit over_hit;
	if (!control) {
		float best = 1e30f;
		for (HtmlView3D *other : instances) {
			if (other == this || !other->mouse_input || !other->is_inside_tree() || !other->is_visible_in_tree() || other->get_viewport() != get_viewport()) {
				continue;
			}
			const Hit h = other->_pointer_hit(-1, p_origin, p_direction, false);
			if (h.hit && h.t < best) {
				best = h.t;
				over = other;
				over_hit = h;
			}
		}
	}

	HtmlView3D *previous = ObjectDB::get_instance<HtmlView3D>(route->target_panel);
	if (previous && previous != over) {
		previous->view->get_drag_drop().route_leave(*previous->view);
		route->target_panel = ObjectID();
	}
	if (over) {
		const Vector2 page = over_hit.uv * Vector2(over->resolution);
		route->target_page = page;
		route->target_control = ObjectID();
		// The page holds the drag as a foreign one until the ray leaves it, whether or not it accepts it right now.
		over->view->get_drag_drop().route_over(*over->view, page, drag_data);
		route->target_panel = over->get_instance_id();
	} else if (control) {
		route->target_control = control->get_instance_id();
		route->control_local = local;
	} else {
		route->target_control = ObjectID();
	}
	_drag_place_ghost(*route, over ? &over_hit : nullptr, over);
}

// The button goes up while the ray is off the page: the drag ends where it is. A page or a Control that takes it gets the drop, and
// this page's drag ends as accepted; anything else is a drag nobody took.
void HtmlView3D::_drag_release(int p_id) {
	DragRoute *route = drag_routes.getptr(p_id);
	Pointer *p = pointers.getptr(p_id);
	if (!route || !p || p->on_surface) {
		return;
	}
	DragDrop &dd = view->get_drag_drop();
	if (!dd.is_pointer_drag()) {
		_drag_abort(p_id);
		return;
	}
	bool taken = false;
	Viewport *vp = get_viewport();
	HtmlView3D *tp = ObjectDB::get_instance<HtmlView3D>(route->target_panel);
	Control *control = ObjectDB::get_instance<Control>(route->target_control);
	if (tp && tp->view->get_drag_drop().is_routed()) {
		taken = tp->view->get_drag_drop().route_drop(*tp->view, route->target_page);
		if (!taken) {
			tp->view->get_drag_drop().route_leave(*tp->view);
		}
	} else if (control && vp && vp->gui_is_dragging() && route->viewport_drag) {
		vp->gui_perform_drop_at(route->control_local, control); // ends the viewport's drag: DRAG_END to its Controls
		route->viewport_drag = false;
		taken = true;
	}
	dd.set_external_result(taken ? 1 : 0);
	route->target_panel = ObjectID();
	route->target_control = ObjectID();
	DragRoute done = *route;
	drag_routes.erase(p_id);
	_drag_free_route(done);
}

// The drag is over without a drop here (the page's own drag ended, the pointer went away): leave everything the ray was over.
void HtmlView3D::_drag_abort(int p_id, bool p_deferred) {
	DragRoute *route = drag_routes.getptr(p_id);
	if (!route) {
		return;
	}
	_drag_leave_targets(*route);
	DragRoute done = *route;
	drag_routes.erase(p_id);
	_drag_free_route(done, p_deferred);
	if (view && view->get_drag_drop().is_active()) {
		view->get_drag_drop().set_ghost_visible(*view, true);
	}
}

// Each frame: a drag that ended on its own (Escape, a pad's B, cancel_drag()) lets go of what it was over; one that goes on follows
// a camera or a panel that moved under a still pointer.
void HtmlView3D::_drag_tick() {
	Vector<int> ids;
	for (const KeyValue<int, DragRoute> &kv : drag_routes) {
		ids.push_back(kv.key);
	}
	for (int id : ids) {
		DragRoute *route = drag_routes.getptr(id);
		if (!route) {
			continue;
		}
		if (!view->get_drag_drop().is_pointer_drag()) {
			_drag_abort(id);
			continue;
		}
		const Vector3 o = route->origin, d = route->direction;
		_drag_update(id, o, d);
	}
}

#endif // _3D_DISABLED
